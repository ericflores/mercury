/* decode_chain -- see decode_chain.h. */
#include "decode_chain.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "interldpc.h"
#include "ldpc_flat_bp.h"
#include "ldpc_osd.h"
#include "mpdecode_core.h"

/* The magnitude a known bit is pinned at: the one the code's own unused data
 * bits are pinned at (interldpc.c), and the one the measurement this rests on
 * pinned at. */
#define PIN_LLR 100.0f
/* OSD's ordering value for a pinned bit: only its sign is used (pinned bits
 * are never flipped), this keeps it clear of every posterior. */
#define PIN_RELIAB 1.0e6f

#define DEFAULT_BP_ITERS 25

struct decode_chain {
  struct LDPC *ldpc;
  decode_chain_cfg_t cfg;
  int N, K, ndata, nsent, unused;  /* code length, LDPC data bits, data bits sent, coded bits sent, unused data bits */
  ldpc_flat_bp_t *bp;
  ldpc_osd_t *osd;
  float *in;             /* N: the decoder's input, pins applied */
  float *rel;            /* N: OSD's ordering values */
  unsigned char *pinned; /* N */
  uint8_t *pinbit;       /* N: the value of a pinned bit */
  uint8_t *out;          /* DCHAIN_MAX_LIST * N */
  float metric[DCHAIN_MAX_LIST];
  decode_chain_stats_t total;
};

decode_chain_t *decode_chain_new(struct LDPC *ldpc, const decode_chain_cfg_t *cfg) {
  if (ldpc == NULL ||
      (ldpc->protection_mode != LDPC_PROT_2020 && ldpc->protection_mode != LDPC_PROT_EQUAL))
    return NULL;
  decode_chain_t *c = calloc(1, sizeof(*c));
  if (c == NULL) return NULL;
  c->ldpc = ldpc;
  if (cfg) c->cfg = *cfg;
  if (c->cfg.bp_iters <= 0) c->cfg.bp_iters = DEFAULT_BP_ITERS;
  if (c->cfg.osd_order <= 0 || c->cfg.osd_order > 2) c->cfg.osd_order = 2;
  if (c->cfg.osd_list <= 0 || c->cfg.osd_list > DCHAIN_MAX_LIST)
    c->cfg.osd_list = DCHAIN_MAX_LIST;
  if (c->cfg.osd_max_unsat < 0) c->cfg.osd_max_unsat = 0;
  c->N = ldpc->CodeLength;
  c->K = ldpc->ldpc_data_bits_per_frame;
  c->ndata = ldpc->data_bits_per_frame;
  c->nsent = ldpc->coded_bits_per_frame;
  c->unused = c->K - c->ndata;
  c->bp = ldpc_flat_bp_new(ldpc);
  if (c->bp == NULL) goto fail;
  int e = ldpc_flat_bp_edges(c->bp), m = ldpc_flat_bp_m(c->bp);
  int *start = malloc(sizeof(int) * (size_t)(m + 1)), *cols = malloc(sizeof(int) * (size_t)e);
  if (start && cols) {
    ldpc_flat_bp_rows(c->bp, start, cols);
    c->osd = ldpc_osd_new(c->N, m, start, cols);
  }
  free(start);
  free(cols);
  c->in = malloc(sizeof(float) * (size_t)c->N);
  c->rel = malloc(sizeof(float) * (size_t)c->N);
  c->pinned = malloc((size_t)c->N);
  c->pinbit = malloc((size_t)c->N);
  c->out = malloc((size_t)DCHAIN_MAX_LIST * (size_t)c->N);
  if (!c->osd || !c->in || !c->rel || !c->pinned || !c->pinbit || !c->out) goto fail;
  return c;
fail:
  decode_chain_free(c);
  return NULL;
}

void decode_chain_free(decode_chain_t *c) {
  if (c == NULL) return;
  ldpc_flat_bp_free(c->bp);
  ldpc_osd_free(c->osd);
  free(c->in);
  free(c->rel);
  free(c->pinned);
  free(c->pinbit);
  free(c->out);
  free(c);
}

int decode_chain_cw_bytes(const decode_chain_t *c) { return c->N; }

void decode_chain_set_osd_gate(decode_chain_t *c, int max_unsat) {
  if (c) c->cfg.osd_max_unsat = max_unsat > 0 ? max_unsat : 0;
}

void decode_chain_set_osd_margin(decode_chain_t *c, float min_margin) {
  if (c) c->cfg.osd_min_margin = min_margin > 0.0f ? min_margin : 0.0f;
}

int decode_chain_checks(const decode_chain_t *c) { return c ? ldpc_flat_bp_m(c->bp) : 0; }

void decode_chain_totals(const decode_chain_t *c, decode_chain_stats_t *st) {
  *st = c->total;
}

/* Does the word hold every pin (the unused data bits are pins at 1)? */
static int pins_held(const decode_chain_t *c, const uint8_t *cw) {
  for (int i = 0; i < c->N; i++)
    if (c->pinned[i] && (cw[i] & 1) != c->pinbit[i]) return 0;
  return 1;
}

/* Ask the CRC function, class by class; the class that passes, or 0. */
static int crc_judge(decode_chain_t *c, const uint8_t *cw, const int *classes,
                     int nclasses, decode_chain_crc_fn crc, void *user,
                     decode_chain_stats_t *st) {
  for (int k = 0; k < nclasses; k++) {
    st->crc_checks++;
    if (crc(user, cw, classes[k])) return classes[k];
  }
  (void)c;
  return 0;
}

int decode_chain_run(decode_chain_t *c, const float *llr, const uint8_t *known,
                     const uint8_t *mask, int nbytes, const int *classes,
                     int nclasses, decode_chain_crc_fn crc, void *user,
                     uint8_t *cw_out, decode_chain_stats_t *st_out) {
  decode_chain_stats_t st;
  memset(&st, 0, sizeof(st));
  st.calls = 1;
  int result = 0;
  int N = c->N, K = c->K, ndata = c->ndata, unused = c->unused;
  if (nclasses < 1 || crc == NULL || llr == NULL || nbytes * 8 > ndata) goto done;

  /* the decoder's input, in its layout, and the pins */
  memset(c->pinned, 0, (size_t)N);
  memset(c->pinbit, 0, (size_t)N);
  for (int i = 0; i < ndata; i++) c->in[i] = llr[i];
  for (int i = ndata; i < K; i++) {  /* unused data bits: sent as 1, not sent */
    c->in[i] = -PIN_LLR;
    c->pinned[i] = 1;
    c->pinbit[i] = 1;
  }
  for (int i = K; i < N; i++) c->in[i] = llr[i - unused];
  if (known != NULL && mask != NULL) {
    for (int i = 0; i < nbytes * 8; i++) {
      int sh = 7 - (i % 8);
      if (!((mask[i / 8] >> sh) & 1)) continue;
      int b = (known[i / 8] >> sh) & 1;
      c->in[i] = b ? -PIN_LLR : PIN_LLR;  /* positive means 0 */
      c->pinned[i] = 1;
      c->pinbit[i] = (uint8_t)b;
    }
  }

  /* sum-product, capped */
  ldpc_flat_bp_start(c->bp, c->in);
  ldpc_flat_bp_run(c->bp, c->cfg.bp_iters);
  st.bp_iters = ldpc_flat_bp_iterations(c->bp);
  st.bp_unsat = ldpc_flat_bp_m(c->bp) - ldpc_flat_bp_parity_count(c->bp);
  const uint8_t *dec = ldpc_flat_bp_decisions(c->bp);
  int bp_checked = 0;
  if (ldpc_codeword_ok(c->ldpc, dec) && pins_held(c, dec)) {
    st.bp_codeword = 1;
    bp_checked = 1;
    int cls = crc_judge(c, dec, classes, nclasses, crc, user, &st);
    if (cls) {
      memcpy(cw_out, dec, (size_t)N);
      st.hit_bp = 1;
      result = cls;
      goto done;
    }
  }

  /* the gate: a sum-product that left more checks unsatisfied than this made
   * nothing of the word, and in the bench the OSD on such a word recovered
   * almost nothing (decode_chain.h) */
  if (c->cfg.osd_max_unsat > 0 && st.bp_unsat > c->cfg.osd_max_unsat) {
    st.osd_gated = 1;
    goto done;
  }

  /* OSD on the posteriors summed over the iterations; a converged BP that
   * the CRC refused is still a frame the list may correct */
  const float *acc = ldpc_flat_bp_accumulated(c->bp);
  for (int i = 0; i < N; i++)
    c->rel[i] = c->pinned[i] ? (c->pinbit[i] ? -PIN_RELIAB : PIN_RELIAB) : acc[i];
  int n = ldpc_osd_decode(c->osd, c->rel, c->in, c->pinned, c->cfg.osd_order,
                          c->cfg.osd_list, c->out, c->metric);
  st.osd_runs = 1;
  st.osd_n = n;
  for (int k = 0; k < n && k < DCHAIN_MAX_LIST; k++) st.osd_metric[k] = c->metric[k];
  if (c->cfg.osd_min_margin > 0.0f) {
    /* the margin rule: the first word only, and only when it stands out */
    double sum = 0.0;
    for (int i = 0; i < N - unused; i++) sum += fabsf(llr[i]);
    if (n < 2 || (double)c->metric[1] - (double)c->metric[0] < (double)c->cfg.osd_min_margin * sum) {
      st.osd_margin_refused = 1;
      goto done;
    }
    n = 1;
  }
  for (int k = 0; k < n; k++) {
    const uint8_t *cand = c->out + (size_t)k * (size_t)N;
    if (!pins_held(c, cand)) continue;
    if (bp_checked && memcmp(cand, dec, (size_t)N) == 0) continue;  /* judged */
    int cls = crc_judge(c, cand, classes, nclasses, crc, user, &st);
    if (cls) {
      memcpy(cw_out, cand, (size_t)N);
      st.hit_osd = 1;
      st.hit_rank[k] = 1;
      result = cls;
      goto done;
    }
  }
done:
  c->total.calls += st.calls;
  c->total.bp_iters += st.bp_iters;
  c->total.bp_codeword += st.bp_codeword;
  c->total.osd_runs += st.osd_runs;
  c->total.crc_checks += st.crc_checks;
  c->total.hit_bp += st.hit_bp;
  c->total.hit_osd += st.hit_osd;
  c->total.osd_gated += st.osd_gated;
  c->total.osd_margin_refused += st.osd_margin_refused;
  for (int k = 0; k < DCHAIN_MAX_LIST; k++) c->total.hit_rank[k] += st.hit_rank[k];
  if (st_out) *st_out = st;
  return result;
}
