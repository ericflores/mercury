/* osdm_bench -- scratch measurement tool (not for upstream).
 *
 * Does ordered-statistics decoding (OSD) after BP, with the CRC and with
 * bits the receiver already knows, have a chance on the DATAC16 frames BP
 * fails?
 *
 *   osdm_bench selftest
 *   osdm_bench collect CHAN X TRIALS SEED OUT.bin
 *       CHAN awgn (X = SNR3k dB) or a watterson preset (X = No dB/Hz, the
 *       achieved SNR3k is measured per burst, as utils/rx_bench does).
 *       Sends DATAC16 bursts with random 14-byte payloads (plain CRC16),
 *       demodulates with the stock receiver (freedv_open, every optional
 *       attempt off), captures the de-interleaved channel LLRs the stock
 *       path hands to LDPC (scratch hook in freedv_700.c), re-runs the same
 *       BP (100 iterations, pinned bits -100) to get the final posteriors
 *       and the sum of posteriors over iterations (scratch hook in
 *       mpdecode_core.c), and writes every BP-failed frame to OUT.bin.
 *   osdm_bench analyze IN.bin MASKFILE [osd_frames] [maxorder]
 *       Most-reliable-basis error counts for every variant, and real OSD
 *       (orders 0..maxorder) on the first osd_frames frames for timing and
 *       for "is the best candidate the codeword sent".
 *   osdm_bench collect2 CHAN X TRIALS SEED OUT.frm
 *       As collect (same RNG use, same frames), but writes every capture:
 *       class 0 = the trial's best capture with raw BER <= 35 % (a frame
 *       that reaches LDPC), 1 = best capture but garbage, 2 = another
 *       capture of the same trial.  Channel LLRs and payload only.
 *   osdm_bench resumecheck IN.frm
 *       Resumable BP (the library's init_c_v_nodes + SumProduct, node state
 *       kept between calls) against the stock run_ldpc_decoder_post: 10+10+10,
 *       5x6, 15+15 and 30 vs stock at 30 iterations, 50+50 vs stock at 100;
 *       decisions, accumulated posteriors, parity count, iterations.
 *   osdm_bench sched IN.frm MASKFILE MASKNAME|none NCTRL
 *       Runs every decode schedule (BP cap + OSD-2, BP resumed + OSD
 *       repeated) on every capture, and NCTRL sign-randomised controls per
 *       class-0 frame; one TSV line per (capture, schedule) with outcome,
 *       iterations, OSD runs, CRC checks and CPU time.
 *
 * Positive LLR means bit 0 (interldpc.c, mpdecode_core.c).
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "bench_common.h"
#include "chanutil.h"
#include "freedv_api.h"
#include "interldpc.h"
#include "ldpc_codes.h"
#include "mpdecode_core.h"

extern void (*osdm_llr_hook)(const float *llr, int n);
extern float *osdm_post_accum;
unsigned short freedv_gen_crc16(unsigned char *data_p, int length);
void freedv_unpack(unsigned char *bits, unsigned char *bytes, int nbits);

#define N 640    /* transmitted coded bits */
#define KD 128   /* data bits sent (112 payload + 16 CRC) */
#define KP 112   /* payload bits */
#define NW 10    /* 64-bit words per 640-bit vector */
#define FS 8000.0
#define HEADROOM_PEAK 4000.0
#define MAXCAP 16

typedef struct {
  float snr;            /* SNR3k of this burst (dB) */
  float rawber;         /* hard-decision errors of the channel LLRs / N */
  int iters, pcc;
  uint8_t payload[16];
  uint8_t cw[N];        /* transmitted coded bits */
  float llr[N];         /* channel LLRs, codeword order */
  float post[N];        /* BP posteriors at the last iteration */
  float acc[N];         /* sum over iterations of the posteriors */
} rec_t;

static struct LDPC L;
static uint8_t G[KD][N];   /* linear generator rows (pinned bits 0) */
static uint8_t C0[N];      /* encoding of the pinned bits (affine constant) */
static uint16_t CRCL[KP];  /* linear part of the CRC16 of payload bit j */

static void setup_code(void) {
  ldpc_codes_setup(&L, "H_256_768_22");
  set_data_bits_per_frame(&L, KD);
  if (L.protection_mode != LDPC_PROT_2020 || L.coded_bits_per_frame != N) {
    fprintf(stderr, "unexpected LDPC setup %d %d\n", L.protection_mode, L.coded_bits_per_frame);
    exit(1);
  }
  unsigned char pad[256], pb[512];
  for (int j = 0; j < KD; j++) {
    memset(pad, 0, sizeof(pad));
    pad[j] = 1;
    encode(&L, pad, pb);
    memset(G[j], 0, N);
    G[j][j] = 1;
    for (int i = 0; i < 512; i++) G[j][KD + i] = pb[i];
  }
  memset(pad, 0, sizeof(pad));
  for (int i = KD; i < 256; i++) pad[i] = 1;
  encode(&L, pad, pb);
  memset(C0, 0, N);
  for (int i = 0; i < 512; i++) C0[KD + i] = pb[i];
  unsigned char z[14] = {0}, e[14];
  uint16_t c0 = freedv_gen_crc16(z, 14);
  for (int j = 0; j < KP; j++) {
    memset(e, 0, 14);
    e[j / 8] = (unsigned char)(0x80 >> (j % 8));
    CRCL[j] = freedv_gen_crc16(e, 14) ^ c0;
  }
}

/* payload bytes (16, CRC included) -> 128 data bits -> 640 coded bits */
static void encode_payload(const uint8_t *payload, uint8_t *cw) {
  unsigned char bits[KD];
  int cwi[N];
  freedv_unpack(bits, (unsigned char *)payload, KD);
  ldpc_encode_frame(&L, cwi, bits);
  for (int i = 0; i < N; i++) cw[i] = (uint8_t)cwi[i];
}

/* ---- BP, the stock decoder, with posteriors and their sum ---- */
static int bp_decode(const float *llr, const int8_t *pin, uint8_t *bits128, float *post, float *acc,
                     int *iters, int *pcc) {
  float full[768], postf[768], accf[768];
  uint8_t outc[768];
  for (int i = 0; i < KD; i++) full[i] = llr[i];
  for (int i = KD; i < 256; i++) full[i] = -100.0f;
  for (int i = 256; i < 768; i++) full[i] = llr[i - 128];
  if (pin)  /* known payload bits pinned like the shortened ones: +-100 */
    for (int i = 0; i < KP; i++)
      if (pin[i] >= 0) full[i] = pin[i] ? -100.0f : 100.0f;
  memset(accf, 0, sizeof(accf));
  osdm_post_accum = accf;
  *iters = run_ldpc_decoder_post(&L, outc, full, pcc, postf);
  osdm_post_accum = NULL;
  for (int i = 0; i < KD; i++) bits128[i] = outc[i];
  if (post) {
    for (int i = 0; i < KD; i++) post[i] = postf[i];
    for (int i = 256; i < 768; i++) post[i - 128] = postf[i];
  }
  if (acc) {
    for (int i = 0; i < KD; i++) acc[i] = accf[i];
    for (int i = 256; i < 768; i++) acc[i - 128] = accf[i];
  }
  return 0;
}

static int bits_match(const uint8_t *bits128, const uint8_t *cw) {
  for (int i = 0; i < KD; i++)
    if (bits128[i] != cw[i]) return 0;
  return 1;
}

/* ---- selftest: generator == encoder, CRC linear, sign convention ---- */
static int selftest(void) {
  bench_rng r;
  bench_rng_seed(&r, 99);
  int bad = 0;
  for (int t = 0; t < 200; t++) {
    uint8_t p[16], cw[N], c2[N];
    bench_fill_payload(p, 16, &r);
    encode_payload(p, cw);
    unsigned char bits[KD];
    freedv_unpack(bits, p, KD);
    memcpy(c2, C0, N);
    for (int j = 0; j < KD; j++)
      if (bits[j])
        for (int i = 0; i < N; i++) c2[i] ^= G[j][i];
    if (memcmp(c2, cw, N)) bad++;
    /* CRC affine: crc(d) = XOR_j d_j L_j ^ crc(0) */
    unsigned char z[14] = {0};
    uint16_t c = freedv_gen_crc16(z, 14);
    for (int j = 0; j < KP; j++)
      if (bits[j]) c ^= CRCL[j];
    if (c != (uint16_t)(p[14] << 8 | p[15])) bad++;
    /* clean LLRs with positive meaning 0 decode */
    float llr[N];
    for (int i = 0; i < N; i++) llr[i] = cw[i] ? -5.0f : 5.0f;
    uint8_t out[KD];
    int it, pcc;
    bp_decode(llr, NULL, out, NULL, NULL, &it, &pcc);
    if (!bits_match(out, cw) || pcc != 512) bad++;
  }
  printf("selftest: %d failures (generator vs encoder, CRC linearity, clean decode, 200 payloads)\n", bad);
  return bad != 0;
}

/* ---- collect ---- */
static float cap[MAXCAP][N];
static int ncap;
static void hook(const float *llr, int n) {
  if (n == N && ncap < MAXCAP) memcpy(cap[ncap++], llr, sizeof(float) * N);
}
static double zero_noise(void *ctx) { (void)ctx; return 0.0; }

static int collect(const char *chan_name, double x, int trials, unsigned long long seed, const char *out) {
  int chan = chanutil_preset_from_name(chan_name);
  if (chan < 0) { fprintf(stderr, "bad channel\n"); return 1; }
  bench_rng rng;
  bench_rng_seed(&rng, seed);
  struct freedv *tx = freedv_open(FREEDV_MODE_DATAC16), *rx = freedv_open(FREEDV_MODE_DATAC16);
  freedv_set_frames_per_burst(tx, 1);
  freedv_set_frames_per_burst(rx, 1);
  int nbytes = freedv_get_bits_per_modem_frame(tx) / 8;
  if (nbytes != 16) { fprintf(stderr, "nbytes %d\n", nbytes); return 1; }
  int nburst = freedv_get_n_tx_preamble_modem_samples(tx) + freedv_get_n_tx_modem_samples(tx) +
               freedv_get_n_tx_postamble_modem_samples(tx);
  int lead = (int)(0.4 * FS), tail = nburst, ntot = lead + nburst + tail;
  short *burst = malloc(sizeof(short) * (size_t)(nburst + 4)), *buf = malloc(sizeof(short) * (size_t)ntot);
  uint8_t payload[16], outb[32];
  chanutil_t *ch = chan != CHAN_AWGN ? chanutil_open(chan, (float)x, (unsigned)(1234u + seed)) : NULL;
  FILE *fo = fopen(out, "wb");
  if (!fo) { perror(out); return 1; }
  osdm_llr_hook = hook;
  int n_noldpc = 0, n_garbage = 0, n_ok = 0, n_fail = 0, n_stock = 0, n_mismatch = 0, n_acq = 0;
  double snr_sum = 0.0, ber_fail = 0.0, ber_ok = 0.0;
  rec_t *rec = calloc(1, sizeof(rec_t));
  for (int t = 0; t < trials; t++) {
    bench_fill_payload(payload, nbytes, &rng);
    int n = bench_make_burst(tx, burst, payload);
    double ps = 0.0, pk = 0.0;
    for (int i = 0; i < n; i++) {
      ps += (double)burst[i] * burst[i];
      if (fabs((double)burst[i]) > pk) pk = fabs((double)burst[i]);
    }
    ps /= n;
    double gn = HEADROOM_PEAK / pk;
    for (int i = 0; i < n; i++) burst[i] = (short)lrint(burst[i] * gn);
    ps *= gn * gn;
    double snr = x;
    if (ch) {
      float m = 0.0f;
      chanutil_run(ch, (int16_t *)burst, n, &m);
      snr = m;
    }
    snr_sum += snr;
    double sigma = sqrt(ps / (pow(10.0, snr / 10.0) * (3000.0 / (FS / 2.0))));
    for (int i = 0; i < ntot; i++) {
      double s = 0.0;
      int bi = i - lead;
      if (bi >= 0 && bi < n) s = burst[bi];
      if (!ch || bi < 0 || bi >= n) s += sigma * bench_rng_gauss(&rng);
      else (void)bench_rng_gauss(&rng);
      if (s > 32767.0) s = 32767.0;
      if (s < -32768.0) s = -32768.0;
      buf[i] = (short)lrint(s);
    }
    ncap = 0;
    int ss = 0, got = 0;
    bench_run_burst(rx, buf, ntot, 0, 0.0, outb, zero_noise, NULL, &ss, &got, NULL, NULL);
    if (got && memcmp(outb, payload, 14)) got = 0;
    n_stock += got;
    n_acq += ss;
    uint8_t cw[N];
    encode_payload(payload, cw);
    if (!ncap) { n_noldpc++; continue; }
    int best = -1, be = N + 1;
    for (int k = 0; k < ncap; k++) {
      int e = 0;
      for (int i = 0; i < N; i++) e += (cap[k][i] < 0) != cw[i];
      if (e < be) { be = e; best = k; }
    }
    /* a packet decoded from the wrong place (false or slipped sync) is not
     * an LDPC failure: random hard decisions are ~50 % wrong */
    if (be > 0.35 * N) { n_garbage++; continue; }
    uint8_t bits[KD];
    bp_decode(cap[best], NULL, bits, rec->post, rec->acc, &rec->iters, &rec->pcc);
    int ok = bits_match(bits, cw);
    if (ok != got) n_mismatch++;
    if (ok) { n_ok++; ber_ok += (double)be / N; continue; }
    n_fail++;
    ber_fail += (double)be / N;
    rec->snr = (float)snr;
    rec->rawber = (float)be / N;
    memcpy(rec->payload, payload, 16);
    memcpy(rec->cw, cw, N);
    memcpy(rec->llr, cap[best], sizeof(float) * N);
    fwrite(rec, sizeof(rec_t), 1, fo);
  }
  fclose(fo);
  if (ch) chanutil_close(ch);
  printf("chan %s x %.2f seed %llu trials %d meanSNR3k %.2f | acq(full sync) %d  no-LDPC %d  garbage %d  "
         "LDPC-attempted %d  BP-ok %d (%.1f%% of attempted, %.1f%% of trials)  BP-fail %d  stock-delivered %d  "
         "bp/stock-mismatch %d  rawBER ok %.3f fail %.3f\n",
         chan_name, x, seed, trials, snr_sum / trials, n_acq, n_noldpc, n_garbage, n_ok + n_fail, n_ok,
         100.0 * n_ok / (n_ok + n_fail > 0 ? n_ok + n_fail : 1), 100.0 * n_ok / trials, n_fail, n_stock, n_mismatch,
         n_ok ? ber_ok / n_ok : 0.0, n_fail ? ber_fail / n_fail : 0.0);
  free(rec); free(burst); free(buf);
  freedv_close(tx); freedv_close(rx);
  return 0;
}

/* ---- analysis ---- */
typedef struct { uint64_t w[2]; } col_t;   /* up to 128-bit column */

/* info rows of a working code: kind 0 = 128 data bits free (CRC bits as
 * information), kind 1 = CRC as 16 parity equations (112 payload bits).
 * known[i] (payload bit i) removes that row: it is a constant. */
static int build_rows(int kind, const uint8_t *known, uint8_t rows[][N]) {
  int K = 0;
  for (int j = 0; j < (kind ? KP : KD); j++) {
    if (j < KP && known && known[j]) continue;
    memcpy(rows[K], G[j], N);
    if (kind)
      for (int k = 0; k < 16; k++)
        if (CRCL[j] & (1u << (15 - k)))
          for (int i = 0; i < N; i++) rows[K][i] ^= G[KP + k][i];
    K++;
  }
  return K;
}

static void build_cols(uint8_t rows[][N], int K, col_t *cols) {
  for (int p = 0; p < N; p++) {
    cols[p].w[0] = cols[p].w[1] = 0;
    for (int k = 0; k < K; k++)
      if (rows[k][p]) cols[p].w[k >> 6] |= 1ULL << (k & 63);
  }
}

static const float *g_sort_rel;
static int cmp_rel(const void *a, const void *b) {
  float x = fabsf(g_sort_rel[*(const int *)a]), y = fabsf(g_sort_rel[*(const int *)b]);
  if (x > y) return -1;
  if (x < y) return 1;
  return *(const int *)a - *(const int *)b;
}

static int hibit(const col_t *v) {
  if (v->w[1]) return 64 + 63 - __builtin_clzll(v->w[1]);
  if (v->w[0]) return 63 - __builtin_clzll(v->w[0]);
  return -1;
}

/* errors of the hard decisions inside the most reliable basis */
static int mrb_errors(const col_t *cols, int K, const float *rel, const uint8_t *truth, int *mrb_pos) {
  int idx[N];
  for (int i = 0; i < N; i++) idx[i] = i;
  g_sort_rel = rel;
  qsort(idx, N, sizeof(int), cmp_rel);
  col_t basis[128];
  int have[128] = {0}, rank = 0, err = 0;
  for (int q = 0; q < N && rank < K; q++) {
    int p = idx[q];
    col_t v = cols[p];
    int h;
    while ((h = hibit(&v)) >= 0 && have[h]) {
      v.w[0] ^= basis[h].w[0];
      v.w[1] ^= basis[h].w[1];
    }
    if (h < 0) continue;
    basis[h] = v;
    have[h] = 1;
    if (mrb_pos) mrb_pos[rank] = p;
    rank++;
    err += (rel[p] < 0) != truth[p];
  }
  if (rank < K) { fprintf(stderr, "rank %d < K %d\n", rank, K); exit(1); }
  return err;
}

/* ---- real OSD (bit-packed), for timing and ML-correctness ---- */
typedef struct { uint64_t w[NW]; } vec_t;

static inline void vset(vec_t *v, int i) { v->w[i >> 6] |= 1ULL << (i & 63); }
static inline int vget(const vec_t *v, int i) { return (v->w[i >> 6] >> (i & 63)) & 1; }

/* weights table: per byte of the 640-bit error vector, sum of |llr| */
static float wtab[N / 8][256];

static inline float vweight(const vec_t *e) {
  const uint8_t *b = (const uint8_t *)e->w;
  float s = 0.0f;
  for (int i = 0; i < N / 8; i++) s += wtab[i][b[i]];
  return s;
}

/* rows: K info rows (linear part); cst: affine constant; ord_rel: values
 * that order positions and give the MRB hard decisions; llr: the channel
 * LLRs (metric).  Returns 1 if the best candidate is `truth`; *found = 1 if
 * truth was among the candidates. */
static int osd_run(uint8_t rows[][N], int K, const uint8_t *cst, const float *ord_rel, const float *llr,
                   const uint8_t *truth, int order, int *found, float *dbest, float *dsecond, double *secs,
                   uint8_t *best_cw) {
  struct timespec t0, t1;
  clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t0);
  int idx[N];
  for (int i = 0; i < N; i++) idx[i] = i;
  g_sort_rel = ord_rel;
  qsort(idx, N, sizeof(int), cmp_rel);
  /* rows in permuted order, bit-packed; position q of vec = original idx[q] */
  static vec_t R[128];
  for (int k = 0; k < K; k++) {
    memset(&R[k], 0, sizeof(vec_t));
    for (int q = 0; q < N; q++)
      if (rows[k][idx[q]]) vset(&R[k], q);
  }
  int piv[128], r = 0;
  for (int q = 0; q < N && r < K; q++) {
    int s = -1;
    for (int k = r; k < K; k++)
      if (vget(&R[k], q)) { s = k; break; }
    if (s < 0) continue;
    if (s != r) { vec_t tmp = R[s]; R[s] = R[r]; R[r] = tmp; }
    for (int k = 0; k < K; k++)
      if (k != r && vget(&R[k], q))
        for (int w = 0; w < NW; w++) R[k].w[w] ^= R[r].w[w];
    piv[r++] = q;
  }
  /* channel hard decisions xor affine constant, in permuted order; the
   * candidates live in the linear code, so compare against that */
  vec_t hy, base, e0;
  memset(&hy, 0, sizeof(hy));
  memset(&base, 0, sizeof(base));
  for (int q = 0; q < N; q++)
    if (((llr[idx[q]] < 0) ^ cst[idx[q]])) vset(&hy, q);
  /* order-0: the ordering values' hard decisions on the MRB */
  for (int k = 0; k < K; k++) {
    int q = piv[k];
    if ((ord_rel[idx[q]] < 0) ^ cst[idx[q]])
      for (int w = 0; w < NW; w++) base.w[w] ^= R[k].w[w];
  }
  for (int i = 0; i < N / 8; i++)
    for (int b = 0; b < 256; b++) {
      float s = 0.0f;
      for (int j = 0; j < 8; j++)
        if (b & (1 << j)) s += fabsf(llr[idx[i * 8 + j]]);
      wtab[i][b] = s;
    }
  vec_t tv;
  memset(&tv, 0, sizeof(tv));
  for (int q = 0; q < N; q++)
    if (truth[idx[q]] ^ cst[idx[q]]) vset(&tv, q);
  for (int w = 0; w < NW; w++) e0.w[w] = base.w[w] ^ hy.w[w];
  float best = 1e30f, second = 1e30f;
  vec_t bestv = base;
  *found = 0;
#define CAND(EXPR_E, EXPR_C)                                              \
  {                                                                       \
    vec_t e;                                                              \
    for (int w = 0; w < NW; w++) e.w[w] = EXPR_E;                         \
    float d = vweight(&e);                                                \
    if (d < best) { second = best; best = d; for (int w = 0; w < NW; w++) bestv.w[w] = EXPR_C; } \
    else if (d < second) second = d;                                      \
  }
  CAND(e0.w[w], base.w[w]);
  if (order >= 1)
    for (int a = 0; a < K; a++) CAND(e0.w[w] ^ R[a].w[w], base.w[w] ^ R[a].w[w]);
  if (order >= 2)
    for (int a = 0; a < K; a++)
      for (int b = a + 1; b < K; b++)
        CAND(e0.w[w] ^ R[a].w[w] ^ R[b].w[w], base.w[w] ^ R[a].w[w] ^ R[b].w[w]);
  if (order >= 3)
    for (int a = 0; a < K; a++)
      for (int b = a + 1; b < K; b++) {
        vec_t ab;
        for (int w = 0; w < NW; w++) ab.w[w] = e0.w[w] ^ R[a].w[w] ^ R[b].w[w];
        for (int c = b + 1; c < K; c++)
          CAND(ab.w[w] ^ R[c].w[w], base.w[w] ^ R[a].w[w] ^ R[b].w[w] ^ R[c].w[w]);
      }
  clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t1);
  *secs = (double)(t1.tv_sec - t0.tv_sec) + 1e-9 * (double)(t1.tv_nsec - t0.tv_nsec);
  /* was truth a candidate: errors of the ordering hard decisions on the MRB */
  int err = 0;
  for (int k = 0; k < K; k++) {
    int q = piv[k];
    err += ((ord_rel[idx[q]] < 0) ^ cst[idx[q]]) != vget(&tv, q);
  }
  *found = err <= order;
  *dbest = best;
  *dsecond = second;
  if (best_cw)
    for (int q = 0; q < N; q++) best_cw[idx[q]] = (uint8_t)(vget(&bestv, q) ^ cst[idx[q]]);
  return memcmp(&bestv, &tv, sizeof(vec_t)) == 0;
}

/* the affine constant of a working code: the codeword whose free
 * information bits are all 0 (known bits at their values, CRC computed when
 * the CRC is a constraint, pinned bits 1) */
static void affine_const(int kind, const uint8_t *known, const uint8_t *payload, uint8_t *cst) {
  uint8_t p[16] = {0};
  unsigned char bits[KD];
  freedv_unpack(bits, (unsigned char *)payload, KD);
  for (int j = 0; j < KP; j++)
    if (known && known[j] && bits[j]) p[j / 8] |= (uint8_t)(0x80 >> (j % 8));
  if (kind) {
    uint16_t c = freedv_gen_crc16(p, 14);
    p[14] = (uint8_t)(c >> 8);
    p[15] = (uint8_t)c;
  }
  encode_payload(p, cst);
}

static int read_mask(const char *path, uint8_t masks[][KP], char names[][32], int maxm) {
  FILE *f = fopen(path, "r");
  if (!f) { perror(path); exit(1); }
  char line[512], name[64], hex[64];
  int n = 0;
  while (fgets(line, sizeof(line), f) && n < maxm) {
    if (line[0] == '#' || sscanf(line, "%63s %63s", name, hex) != 2) continue;
    if (strlen(hex) != 28) { fprintf(stderr, "mask %s: want 28 hex digits\n", name); exit(1); }
    for (int i = 0; i < 14; i++) {
      unsigned v;
      sscanf(hex + 2 * i, "%2x", &v);
      for (int b = 0; b < 8; b++) masks[n][i * 8 + b] = (v >> (7 - b)) & 1;
    }
    snprintf(names[n], 32, "%s", name);
    n++;
  }
  fclose(f);
  return n;
}

static int cmp_int(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }

static void report(const char *label, int *e, int n, int K) {
  int s[n];
  memcpy(s, e, sizeof(int) * (size_t)n);
  qsort(s, (size_t)n, sizeof(int), cmp_int);
  double mean = 0.0;
  int c0 = 0, c1 = 0, c2 = 0, c3 = 0;
  for (int i = 0; i < n; i++) {
    mean += s[i];
    c0 += s[i] == 0; c1 += s[i] <= 1; c2 += s[i] <= 2; c3 += s[i] <= 3;
  }
  double med = n % 2 ? s[n / 2] : 0.5 * (s[n / 2 - 1] + s[n / 2]);
  printf("  %-34s K=%3d  median %5.1f  mean %6.2f  =0 %5.1f%%  <=1 %5.1f%%  <=2 %5.1f%%  <=3 %5.1f%%  (n=%d)\n", label, K,
         med, mean / n, 100.0 * c0 / n, 100.0 * c1 / n, 100.0 * c2 / n, 100.0 * c3 / n, n);
}

static uint8_t RW[KD][N];

static int analyze(const char *in, const char *maskfile, int osd_frames, int maxorder) {
  FILE *f = fopen(in, "rb");
  if (!f) { perror(in); return 1; }
  fseek(f, 0, SEEK_END);
  long sz = ftell(f);
  fseek(f, 0, SEEK_SET);
  int n = (int)(sz / (long)sizeof(rec_t));
  rec_t *R = malloc(sizeof(rec_t) * (size_t)n);
  if (fread(R, sizeof(rec_t), (size_t)n, f) != (size_t)n) { fprintf(stderr, "short read\n"); return 1; }
  fclose(f);
  uint8_t masks[8][KP];
  char names[8][32];
  int nm = maskfile && strcmp(maskfile, "-") ? read_mask(maskfile, masks, names, 8) : 0;
  double snr = 0.0, ber = 0.0;
  for (int i = 0; i < n; i++) { snr += R[i].snr; ber += R[i].rawber; }
  printf("%s: %d BP-failed frames, mean SNR3k %.2f dB, mean raw BER %.3f\n", in, n, snr / n, ber / n);
  {
    /* the cheapest trick: hard decisions of the 128 data bits from the
     * final posterior / the accumulated one, checked by the CRC */
    int okp = 0, oka = 0, itmax = 0;
    for (int i = 0; i < n; i++) {
      int ep = 0, ea = 0;
      for (int j = 0; j < KD; j++) { ep += (R[i].post[j] < 0) != R[i].cw[j]; ea += (R[i].acc[j] < 0) != R[i].cw[j]; }
      okp += ep == 0; oka += ea == 0;
      if (R[i].iters > itmax) itmax = R[i].iters;
    }
    printf("  data bits right as they stand: final posterior %d/%d, accumulated %d/%d (BP iterations max %d)\n", okp, n, oka, n,
           itmax);
  }
  static col_t cols[N];
  int *e = malloc(sizeof(int) * (size_t)n);
  const char *src_name[3] = {"channel LLR", "BP final posterior", "BP accumulated"};
  /* variants: kind (0 no CRC, 1 CRC), mask (-1 none) */
  for (int m = -1; m < nm; m++) {
    for (int kind = 0; kind < 2; kind++) {
      int K = build_rows(kind, m >= 0 ? masks[m] : NULL, RW);
      build_cols(RW, K, cols);
      /* for the known-bit variants the posteriors come from BP run again
       * with those bits pinned (what a receiver would do first); a frame
       * that pinned BP decodes counts as recovered (0 errors) */
      int pinned_ok = 0;
      static float pp[4096][N], pa[4096][N];
      static int pin_ok[4096];
      if (m >= 0 && kind == 0) {
        struct timespec bt0, bt1;
        clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &bt0);
        for (int i = 0; i < n && i < 4096; i++) {
          int8_t pin[KP];
          unsigned char bits[KD];
          freedv_unpack(bits, R[i].payload, KD);
          for (int j = 0; j < KP; j++) pin[j] = masks[m][j] ? (int8_t)bits[j] : -1;
          uint8_t out[KD];
          int it, pcc;
          float llrp[N];
          memcpy(llrp, R[i].llr, sizeof(llrp));
          bp_decode(llrp, pin, out, pp[i], pa[i], &it, &pcc);
          pin_ok[i] = bits_match(out, R[i].cw);
          pinned_ok += pin_ok[i];
        }
        clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &bt1);
        double bsec = (double)(bt1.tv_sec - bt0.tv_sec) + 1e-9 * (double)(bt1.tv_nsec - bt0.tv_nsec);
        printf(" pinned BP (100 iterations at most): %.2f ms per frame\n", 1e3 * bsec / n);
        int nk = 0;
        for (int j = 0; j < KP; j++) nk += masks[m][j];
        printf(" known bits %s (%d of 112 pinned): BP with them pinned recovers %d of %d (%.1f%%)\n", names[m],
               nk, pinned_ok, n, 100.0 * pinned_ok / n);
      } else if (m >= 0) {
        for (int i = 0; i < n && i < 4096; i++) pinned_ok += pin_ok[i];
      }
      for (int s = 0; s < 3; s++) {
        for (int i = 0; i < n; i++) {
          const float *rel = s == 0 ? R[i].llr : s == 1 ? R[i].post : R[i].acc;
          if (m >= 0 && s > 0) {
            if (pin_ok[i]) { e[i] = 0; continue; }
            rel = s == 1 ? pp[i] : pa[i];
          }
          e[i] = mrb_errors(cols, K, rel, R[i].cw, NULL);
        }
        char label[96];
        snprintf(label, sizeof(label), "%s%s%s%s", src_name[s], kind ? " +CRC" : "", m >= 0 ? " +known " : "",
                 m >= 0 ? names[m] : "");
        report(label, e, n, K);
      }
      /* real OSD on the first osd_frames frames, ordering by the BP
       * accumulated reliability and by the channel LLRs */
      if (osd_frames > 0) {
        for (int s = 0; s < 3; s += 2) {
          for (int ord = 0; ord <= maxorder; ord++) {
            int nf = osd_frames < n ? osd_frames : n, ml = 0, fd = 0;
            double tsum = 0.0, tmax = 0.0;
            int gate = s == 2 && ord == (maxorder < 2 ? maxorder : 2);
            float rc[4096], rw[4096], rn[4096];
            int nrc = 0, nrw = 0, nrn = 0, ctrl_bp = 0, ok_crc[4096];
            for (int i = 0; i < nf; i++) {
              uint8_t cst[N], bcw[N];
              affine_const(kind, m >= 0 ? masks[m] : NULL, R[i].payload, cst);
              const float *rel = s == 0 ? R[i].llr : (m >= 0 ? pa[i] : R[i].acc);
              int found;
              float db, d2;
              double secs;
              int ok = osd_run(RW, K, cst, rel, R[i].llr, R[i].cw, ord, &found, &db, &d2, &secs, bcw);
              if (m >= 0 && s > 0 && pin_ok[i]) { ok = 1; found = 1; }
              ml += ok; fd += found;
              tsum += secs;
              if (secs > tmax) tmax = secs;
              if (gate && !(m >= 0 && pin_ok[i])) {
                float sl = 0.0f;
                for (int j = 0; j < N; j++) sl += fabsf(R[i].llr[j]);
                uint8_t pk[16];
                memset(pk, 0, 16);
                for (int j = 0; j < KD; j++) if (bcw[j]) pk[j / 8] |= (uint8_t)(0x80 >> (j % 8));
                int crc = freedv_gen_crc16(pk, 14) == (uint16_t)(pk[14] << 8 | pk[15]);
                ok_crc[nrc + nrw] = crc;
                if (ok) rc[nrc++] = crc ? db / sl : 1e9f;
                else rw[nrw++] = crc ? db / sl : 1e9f;
                /* control: the same frame's LLR magnitudes with random
                 * signs (no codeword of the working code underneath),
                 * through the same pipeline */
                float llrn[N], accn[N];
                bench_rng cr;
                bench_rng_seed(&cr, 7777ULL + (unsigned long long)i);
                float sn = 0.0f;
                for (int j = 0; j < N; j++) {
                  llrn[j] = (bench_rng_uniform(&cr) < 0.5 ? -1.0f : 1.0f) * R[i].llr[j];
                  sn += fabsf(llrn[j]);
                }
                int8_t pin[KP];
                unsigned char bits[KD];
                freedv_unpack(bits, R[i].payload, KD);
                for (int j = 0; j < KP; j++) pin[j] = m >= 0 && masks[m][j] ? (int8_t)bits[j] : -1;
                uint8_t outb[KD];
                int it, pcc;
                bp_decode(llrn, m >= 0 ? pin : NULL, outb, NULL, accn, &it, &pcc);
                memset(pk, 0, 16);
                for (int j = 0; j < KD; j++) if (outb[j]) pk[j / 8] |= (uint8_t)(0x80 >> (j % 8));
                if (freedv_gen_crc16(pk, 14) == (uint16_t)(pk[14] << 8 | pk[15])) ctrl_bp++;
                (void)osd_run(RW, K, cst, accn, llrn, R[i].cw, ord, &found, &db, &d2, &secs, bcw);
                memset(pk, 0, 16);
                for (int j = 0; j < KD; j++) if (bcw[j]) pk[j / 8] |= (uint8_t)(0x80 >> (j % 8));
                crc = freedv_gen_crc16(pk, 14) == (uint16_t)(pk[14] << 8 | pk[15]);
                rn[nrn++] = crc ? db / sn : 1e9f;
              }
            }
            printf("    OSD order %d, order by %-12s: truth among candidates %5.1f%%, best candidate is truth %5.1f%%, "
                   "time mean %.2f ms max %.2f ms (n=%d)\n",
                   ord, s == 0 ? "channel" : "BP accum", 100.0 * fd / nf, 100.0 * ml / nf, 1e3 * tsum / nf,
                   1e3 * tmax, nf);
            if (gate && nrn) {
              float tmin = 1e9f;
              for (int i = 0; i < nrn; i++) if (rn[i] < tmin) tmin = rn[i];
              int ac = 0, aw = 0, ncrc_ctrl = 0;
              for (int i = 0; i < nrc; i++) ac += rc[i] < tmin;
              for (int i = 0; i < nrw; i++) aw += rw[i] < tmin;
              for (int i = 0; i < nrn; i++) ncrc_ctrl += rn[i] < 1e8f;
              float mc = 0, mw = 0, mn = 0;
              for (int i = 0; i < nrc; i++) mc += rc[i] < 1e8f ? rc[i] : 0;
              for (int i = 0; i < nrw; i++) mw += rw[i] < 1e8f ? rw[i] : 0;
              for (int i = 0; i < nrn; i++) mn += rn[i] < 1e8f ? rn[i] : 0;
              printf("      gate (D_best/sum|LLR| below the smallest of %d sign-randomised controls, %.3f; CRC must pass): "
                     "accepts %d/%d right decodes (%.1f%% of the %d frames OSD ran on) and %d/%d wrong ones; "
                     "controls passing CRC %d/%d, BP on controls passing CRC %d; mean ratio right %.3f wrong %.3f control %.3f\n",
                     nrn, tmin, ac, nrc, 100.0 * ac / (nrc + nrw), nrc + nrw, aw, nrw, ncrc_ctrl, nrn, ctrl_bp,
                     nrc ? mc / nrc : 0, nrw ? mw / nrw : 0, mn / nrn);
            }
            (void)ok_crc;
          }
        }
      }
    }
  }
  free(e);
  free(R);
  return 0;
}


/* ======== osdcap: BP iteration cap, resumed BP, OSD-2 schedules ======== */

/* Node structures of mpdecode_core.c (not in its header), copied verbatim so
 * the library's own init_c_v_nodes and SumProduct can be driven with state
 * kept between calls. */
struct c_sub_node { uint16_t index; uint16_t socket; float message; };
struct c_node { int degree; struct c_sub_node *subs; };
struct v_sub_node { uint16_t index; uint16_t socket; float message; uint8_t sign; };
struct v_node { int degree; float initial_value; struct v_sub_node *subs; };
void init_c_v_nodes(struct c_node *c_nodes, int shift, int NumberParityBits, int max_row_weight, uint16_t *H_rows,
                    int H1, int CodeLength, struct v_node *v_nodes, int NumberRowsHcols, uint16_t *H_cols,
                    int max_col_weight, int dec_type, float *input);
int SumProduct(int *parityCheckCount, char DecodedBits[], struct c_node c_nodes[], struct v_node v_nodes[],
               int CodeLength, int NumberParityBits, int max_iter, float r_scale_factor, float q_scale_factor,
               int data[]);

typedef struct {
  struct c_node *c;
  struct v_node *v;
  char dec[768];
  float acc[768];   /* sum of the posteriors over every iteration run so far (no decay) */
  int pcc, iters, converged;
} bps_t;
static int zero_data[256];

/* exactly what run_ldpc_decoder_post does before SumProductStall */
static void bps_begin(bps_t *s, float *full) {
  int CL = L.CodeLength, NPB = L.NumberParityBits, NR = L.NumberRowsHcols;
  int shift = (NPB + NR) - CL, H1 = 1;
  if (NR == CL) { H1 = 0; shift = 0; }
  s->c = calloc((size_t)NPB, sizeof(struct c_node));
  s->v = calloc((size_t)CL, sizeof(struct v_node));
  init_c_v_nodes(s->c, shift, NPB, L.max_row_weight, L.H_rows, H1, CL, s->v, NR, L.H_cols, L.max_col_weight,
                 L.dec_type, full);
  memset(s->dec, 0, sizeof(s->dec));
  memset(s->acc, 0, sizeof(s->acc));
  s->pcc = 0; s->iters = 0; s->converged = 0;
}
/* n more iterations from where the last call stopped (messages kept) */
static int bps_more(bps_t *s, int n) {
  osdm_post_accum = s->acc;
  int r = SumProduct(&s->pcc, s->dec, s->c, s->v, L.CodeLength, L.NumberParityBits, n, (float)L.r_scale_factor,
                     (float)L.q_scale_factor, zero_data);
  osdm_post_accum = NULL;
  s->iters += r;
  s->converged = s->pcc == L.NumberParityBits;
  return r;
}
static void bps_end(bps_t *s) {
  for (int i = 0; i < L.NumberParityBits; i++) free(s->c[i].subs);
  for (int i = 0; i < L.CodeLength; i++) free(s->v[i].subs);
  free(s->c); free(s->v);
}

/* 640 channel LLRs (+ optional pins on payload bits) -> 768 decoder inputs */
static void full_input(const float *llr, const int8_t *pin, float *full) {
  for (int i = 0; i < KD; i++) full[i] = llr[i];
  for (int i = KD; i < 256; i++) full[i] = -100.0f;
  for (int i = 256; i < 768; i++) full[i] = llr[i - 128];
  if (pin)
    for (int i = 0; i < KP; i++)
      if (pin[i] >= 0) full[i] = pin[i] ? -100.0f : 100.0f;
}

static int crc_ok_bits(const uint8_t *b128) {
  uint8_t pk[16];
  memset(pk, 0, 16);
  for (int j = 0; j < KD; j++) if (b128[j]) pk[j / 8] |= (uint8_t)(0x80 >> (j % 8));
  return freedv_gen_crc16(pk, 14) == (uint16_t)(pk[14] << 8 | pk[15]);
}

typedef struct {
  float snr, rawber;
  int32_t cls, trial, stock_got, bp_ok;
  uint8_t payload[16];
  float llr[N];
} frm_t;

static int collect2(const char *chan_name, double x, int trials, unsigned long long seed, const char *out) {
  int chan = chanutil_preset_from_name(chan_name);
  if (chan < 0) { fprintf(stderr, "bad channel\n"); return 1; }
  bench_rng rng;
  bench_rng_seed(&rng, seed);
  struct freedv *tx = freedv_open(FREEDV_MODE_DATAC16), *rx = freedv_open(FREEDV_MODE_DATAC16);
  freedv_set_frames_per_burst(tx, 1);
  freedv_set_frames_per_burst(rx, 1);
  int nbytes = freedv_get_bits_per_modem_frame(tx) / 8;
  if (nbytes != 16) { fprintf(stderr, "nbytes %d\n", nbytes); return 1; }
  int nburst = freedv_get_n_tx_preamble_modem_samples(tx) + freedv_get_n_tx_modem_samples(tx) +
               freedv_get_n_tx_postamble_modem_samples(tx);
  int lead = (int)(0.4 * FS), tail = nburst, ntot = lead + nburst + tail;
  short *burst = malloc(sizeof(short) * (size_t)(nburst + 4)), *buf = malloc(sizeof(short) * (size_t)ntot);
  uint8_t payload[16], outb[32];
  chanutil_t *ch = chan != CHAN_AWGN ? chanutil_open(chan, (float)x, (unsigned)(1234u + seed)) : NULL;
  FILE *fo = fopen(out, "wb");
  if (!fo) { perror(out); return 1; }
  osdm_llr_hook = hook;
  int n_noldpc = 0, n_garbage = 0, n_ok = 0, n_fail = 0, n_stock = 0, n_mismatch = 0, n_acq = 0, n_extra = 0,
      n_extra_near = 0, hist[MAXCAP + 1] = {0};
  double snr_sum = 0.0;
  frm_t *fr = calloc(1, sizeof(frm_t));
  for (int t = 0; t < trials; t++) {
    bench_fill_payload(payload, nbytes, &rng);
    int n = bench_make_burst(tx, burst, payload);
    double ps = 0.0, pk = 0.0;
    for (int i = 0; i < n; i++) {
      ps += (double)burst[i] * burst[i];
      if (fabs((double)burst[i]) > pk) pk = fabs((double)burst[i]);
    }
    ps /= n;
    double gn = HEADROOM_PEAK / pk;
    for (int i = 0; i < n; i++) burst[i] = (short)lrint(burst[i] * gn);
    ps *= gn * gn;
    double snr = x;
    if (ch) {
      float m = 0.0f;
      chanutil_run(ch, (int16_t *)burst, n, &m);
      snr = m;
    }
    snr_sum += snr;
    double sigma = sqrt(ps / (pow(10.0, snr / 10.0) * (3000.0 / (FS / 2.0))));
    for (int i = 0; i < ntot; i++) {
      double s = 0.0;
      int bi = i - lead;
      if (bi >= 0 && bi < n) s = burst[bi];
      if (!ch || bi < 0 || bi >= n) s += sigma * bench_rng_gauss(&rng);
      else (void)bench_rng_gauss(&rng);
      if (s > 32767.0) s = 32767.0;
      if (s < -32768.0) s = -32768.0;
      buf[i] = (short)lrint(s);
    }
    ncap = 0;
    int ss = 0, got = 0;
    bench_run_burst(rx, buf, ntot, 0, 0.0, outb, zero_noise, NULL, &ss, &got, NULL, NULL);
    if (got && memcmp(outb, payload, 14)) got = 0;
    n_stock += got;
    n_acq += ss;
    hist[ncap]++;
    uint8_t cw[N];
    encode_payload(payload, cw);
    if (!ncap) { n_noldpc++; continue; }
    int best = -1, be = N + 1, ek[MAXCAP];
    for (int k = 0; k < ncap; k++) {
      int e = 0;
      for (int i = 0; i < N; i++) e += (cap[k][i] < 0) != cw[i];
      ek[k] = e;
      if (e < be) { be = e; best = k; }
    }
    for (int k = 0; k < ncap; k++) {
      int garbage = ek[k] > 0.35 * N;
      fr->cls = k == best ? (garbage ? 1 : 0) : 2;
      fr->snr = (float)snr;
      fr->rawber = (float)ek[k] / N;
      fr->trial = t;
      fr->stock_got = got;
      memcpy(fr->payload, payload, 16);
      memcpy(fr->llr, cap[k], sizeof(float) * N);
      uint8_t bits[KD];
      int it, pcc;
      bp_decode(cap[k], NULL, bits, NULL, NULL, &it, &pcc);
      fr->bp_ok = bits_match(bits, cw);
      fwrite(fr, sizeof(frm_t), 1, fo);
      if (k != best) { n_extra++; n_extra_near += !garbage; }
      else if (garbage) n_garbage++;
      else {
        if (fr->bp_ok != got) n_mismatch++;
        if (fr->bp_ok) n_ok++; else n_fail++;
      }
    }
  }
  fclose(fo);
  if (ch) chanutil_close(ch);
  printf("chan %s x %.2f seed %llu trials %d meanSNR3k %.2f | acq(full sync) %d  no-LDPC %d  garbage %d  "
         "LDPC-attempted %d  BP-ok %d (%.1f%% of attempted, %.1f%% of trials)  BP-fail %d  stock-delivered %d  "
         "bp/stock-mismatch %d  extra captures %d (raw BER <= 35%%: %d)  captures/trial:",
         chan_name, x, seed, trials, snr_sum / trials, n_acq, n_noldpc, n_garbage, n_ok + n_fail, n_ok,
         100.0 * n_ok / (n_ok + n_fail > 0 ? n_ok + n_fail : 1), 100.0 * n_ok / trials, n_fail, n_stock, n_mismatch,
         n_extra, n_extra_near);
  for (int k = 0; k <= MAXCAP; k++) if (hist[k]) printf(" %d:%d", k, hist[k]);
  printf("\n");
  free(fr); free(burst); free(buf);
  freedv_close(tx); freedv_close(rx);
  return 0;
}

static frm_t *load_frm(const char *in, int *nout) {
  FILE *f = fopen(in, "rb");
  if (!f) { perror(in); exit(1); }
  fseek(f, 0, SEEK_END);
  long sz = ftell(f);
  fseek(f, 0, SEEK_SET);
  int n = (int)(sz / (long)sizeof(frm_t));
  frm_t *R = malloc(sizeof(frm_t) * (size_t)(n ? n : 1));
  if (fread(R, sizeof(frm_t), (size_t)n, f) != (size_t)n) { fprintf(stderr, "short read\n"); exit(1); }
  fclose(f);
  *nout = n;
  return R;
}

static double tnow(void) {
  struct timespec t;
  clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
  return (double)t.tv_sec + 1e-9 * (double)t.tv_nsec;
}

/* run the library decoder uninterrupted for max_iter, with the sum hook */
static void stock_run(float *full, int max_iter, uint8_t *dec, float *acc, int *pcc, int *it) {
  int keep = L.max_iter;
  L.max_iter = max_iter;
  memset(acc, 0, sizeof(float) * 768);
  osdm_post_accum = acc;
  *it = run_ldpc_decoder_post(&L, dec, full, pcc, NULL);
  osdm_post_accum = NULL;
  L.max_iter = keep;
}

/* resumed: `rounds` calls of `step` iterations, stopping once converged */
static void resumed_run(float *full, int step, int rounds, uint8_t *dec, float *acc, int *pcc, int *it) {
  bps_t s;
  bps_begin(&s, full);
  for (int r = 0; r < rounds; r++) {
    bps_more(&s, step);
    if (s.converged) break;
  }
  for (int i = 0; i < 768; i++) dec[i] = (uint8_t)s.dec[i];
  memcpy(acc, s.acc, sizeof(float) * 768);
  *pcc = s.pcc;
  *it = s.iters;
  bps_end(&s);
}

static int resumecheck(const char *in) {
  int n;
  frm_t *R = load_frm(in, &n);
  struct { int step, rounds, total; const char *name; } tests[] = {
      {10, 3, 30, "10+10+10"}, {5, 6, 30, "5x6"}, {15, 2, 30, "15+15"}, {30, 1, 30, "30 (one call)"},
      {50, 2, 100, "50+50"}, {100, 1, 100, "100 (one call)"}, {1, 30, 30, "1x30"}};
  int nt = (int)(sizeof(tests) / sizeof(tests[0]));
  int mism[8][4] = {{0}}, ntested = 0, nconv30 = 0;
  double t_stock = 0.0, t_res = 0.0;
  for (int i = 0; i < n; i++) {
    for (int ctl = 0; ctl < 2; ctl++) {
      float llr[N], full[768], acc_s[768], acc_r[768];
      uint8_t dec_s[768], dec_r[768];
      int pcc_s, pcc_r, it_s, it_r;
      memcpy(llr, R[i].llr, sizeof(llr));
      if (ctl) {
        bench_rng cr;
        bench_rng_seed(&cr, 4242ULL + (unsigned long long)i);
        for (int j = 0; j < N; j++) llr[j] = (bench_rng_uniform(&cr) < 0.5 ? -1.0f : 1.0f) * fabsf(llr[j]);
      }
      full_input(llr, NULL, full);
      ntested++;
      for (int k = 0; k < nt; k++) {
        double t0 = tnow();
        stock_run(full, tests[k].total, dec_s, acc_s, &pcc_s, &it_s);
        double t1 = tnow();
        resumed_run(full, tests[k].step, tests[k].rounds, dec_r, acc_r, &pcc_r, &it_r);
        double t2 = tnow();
        if (tests[k].total == 100 && tests[k].rounds == 1) { t_stock += t1 - t0; t_res += t2 - t1; }
        if (k == 0 && pcc_s == L.NumberParityBits) nconv30++;
        mism[k][0] += memcmp(dec_s, dec_r, 768) != 0;
        mism[k][1] += memcmp(acc_s, acc_r, sizeof(acc_s)) != 0;
        mism[k][2] += pcc_s != pcc_r;
        mism[k][3] += it_s != it_r;
      }
    }
  }
  printf("resumecheck %s: %d inputs (%d captures + as many sign-randomised), %d converged within 30\n", in, ntested,
         n, nconv30);
  for (int k = 0; k < nt; k++)
    printf("  %-16s vs uninterrupted %3d: decisions differ %d, accumulated posteriors differ (bitwise) %d, "
           "parity count differs %d, iterations differ %d\n",
           tests[k].name, tests[k].total, mism[k][0], mism[k][1], mism[k][2], mism[k][3]);
  printf("  CPU, 100 iterations: stock run_ldpc_decoder_post %.3f ms, resumable %.3f ms per input\n",
         1e3 * t_stock / ntested, 1e3 * t_res / ntested);
  free(R);
  return 0;
}

typedef struct { const char *name; int step, rounds, osd; } sched_t;
static const sched_t SCHED[] = {
    {"BP100", 100, 1, 0}, {"C5+OSD", 5, 1, 1},   {"C10+OSD", 10, 1, 1}, {"C20+OSD", 20, 1, 1},
    {"C30+OSD", 30, 1, 1}, {"C50+OSD", 50, 1, 1}, {"C100+OSD", 100, 1, 1}, {"(15+OSD)x2", 15, 2, 1},
    {"(10+OSD)x3", 10, 3, 1}, {"(5+OSD)x6", 5, 6, 1}};
#define NSCHED ((int)(sizeof(SCHED) / sizeof(SCHED[0])))

typedef struct {
  char outcome;   /* B: right by BP, O: right by OSD, b/o: wrong but CRC passed (BP/OSD), X: nothing */
  int stage;      /* round (1-based) that delivered, 0 if none */
  int iters, osd, crc;
  double secs;
} sres_t;

/* One schedule on one input.  truth: the codeword sent (NULL: control). */
static void run_sched(const sched_t *sc, const float *llr, const int8_t *pin, uint8_t rows[][N], int K,
                      const uint8_t *cst, const uint8_t *truth, sres_t *res) {
  float full[768], acc640[N];
  uint8_t bcw[N];
  static const uint8_t zero_truth[N];
  res->outcome = 'X'; res->stage = 0; res->iters = 0; res->osd = 0; res->crc = 0;
  double t0 = tnow();
  bps_t s;
  full_input(llr, pin, full);
  bps_begin(&s, full);
  for (int r = 0; r < sc->rounds; r++) {
    bps_more(&s, sc->step);
    res->crc++;
    uint8_t d[KD];
    for (int i = 0; i < KD; i++) d[i] = (uint8_t)s.dec[i];
    if (crc_ok_bits(d)) {
      int right = truth && !memcmp(d, truth, KD);
      res->outcome = right ? 'B' : 'b';
      res->stage = r + 1;
      break;
    }
    if (sc->osd) {
      for (int i = 0; i < KD; i++) acc640[i] = s.acc[i];
      for (int i = 256; i < 768; i++) acc640[i - 128] = s.acc[i];
      int found;
      float db, d2;
      double secs;
      (void)osd_run(rows, K, cst, acc640, llr, truth ? truth : zero_truth, 2, &found, &db, &d2, &secs, bcw);
      res->osd++;
      res->crc++;
      if (crc_ok_bits(bcw)) {
        int right = truth && !memcmp(bcw, truth, KD);
        res->outcome = right ? 'O' : 'o';
        res->stage = r + 1;
        break;
      }
    }
    if (s.converged) break;   /* converged to a word that fails the CRC: more BP changes nothing */
  }
  res->iters = s.iters;
  bps_end(&s);
  res->secs = tnow() - t0;
}

static int sched_main(const char *in, const char *maskfile, const char *maskname, int nctrl) {
  int n;
  frm_t *R = load_frm(in, &n);
  uint8_t masks[8][KP], *mask = NULL;
  char names[8][32];
  if (strcmp(maskname, "none")) {
    int nm = read_mask(maskfile, masks, names, 8);
    for (int m = 0; m < nm; m++) if (!strcmp(names[m], maskname)) mask = masks[m];
    if (!mask) { fprintf(stderr, "mask %s not found\n", maskname); return 1; }
  }
  int K = build_rows(0, mask, RW);
  printf("# sched %s mask %s K %d frames %d nctrl %d\n", in, maskname, K, n, nctrl);
  printf("kind\tidx\tcls\ttrial\tsnr\tsched\toutcome\tstage\titers\tosd\tcrc\tus\n");
  for (int i = 0; i < n; i++) {
    uint8_t cw[N], cst[N];
    encode_payload(R[i].payload, cw);
    affine_const(0, mask, R[i].payload, cst);
    int8_t pin[KP];
    unsigned char bits[KD];
    freedv_unpack(bits, R[i].payload, KD);
    for (int j = 0; j < KP; j++) pin[j] = mask && mask[j] ? (int8_t)bits[j] : -1;
    for (int c = 0; c <= (R[i].cls == 0 ? nctrl : 0); c++) {
      float llr[N];
      memcpy(llr, R[i].llr, sizeof(llr));
      if (c) {   /* the previous tool's control: same magnitudes, random signs */
        bench_rng cr;
        bench_rng_seed(&cr, 7777ULL + 100000ULL * (unsigned long long)(c - 1) + (unsigned long long)i);
        for (int j = 0; j < N; j++) llr[j] = (bench_rng_uniform(&cr) < 0.5 ? -1.0f : 1.0f) * fabsf(llr[j]);
      }
      for (int t = 0; t < NSCHED; t++) {
        int k = (i + t) % NSCHED;   /* rotate the order, so no schedule always runs first */
        sres_t r;
        run_sched(&SCHED[k], llr, mask ? pin : NULL, RW, K, cst, c ? NULL : cw, &r);
        printf("%s\t%d\t%d\t%d\t%.2f\t%s\t%c\t%d\t%d\t%d\t%d\t%.1f\n", c ? "C" : "R", i, R[i].cls, R[i].trial,
               R[i].snr, SCHED[k].name, r.outcome, r.stage, r.iters, r.osd, r.crc, 1e6 * r.secs);
      }
    }
  }
  free(R);
  return 0;
}

int main(int argc, char **argv) {
  setup_code();
  if (argc >= 2 && !strcmp(argv[1], "selftest")) return selftest();
  if (argc >= 7 && !strcmp(argv[1], "collect"))
    return collect(argv[2], atof(argv[3]), atoi(argv[4]), strtoull(argv[5], NULL, 10), argv[6]);
  if (argc >= 7 && !strcmp(argv[1], "collect2"))
    return collect2(argv[2], atof(argv[3]), atoi(argv[4]), strtoull(argv[5], NULL, 10), argv[6]);
  if (argc >= 3 && !strcmp(argv[1], "resumecheck")) return resumecheck(argv[2]);
  if (argc >= 6 && !strcmp(argv[1], "sched")) return sched_main(argv[2], argv[3], argv[4], atoi(argv[5]));
  if (argc >= 4 && !strcmp(argv[1], "analyze"))
    return analyze(argv[2], argv[3], argc > 4 ? atoi(argv[4]) : 0, argc > 5 ? atoi(argv[5]) : 2);
  fprintf(stderr, "usage: osdm_bench selftest | collect CHAN X TRIALS SEED OUT | analyze IN MASKFILE [osd_frames] [maxorder]"
                  " | collect2 CHAN X TRIALS SEED OUT | resumecheck IN | sched IN MASKFILE MASKNAME|none NCTRL\n");
  return 1;
}
