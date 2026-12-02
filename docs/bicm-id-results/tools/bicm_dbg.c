/* bicm_bench -- scratch measurement tool (not for upstream).
 *
 * Iterative demodulation-decoding (BICM-ID) on Mercury's 1 kHz 32-FSK floor
 * (MERCURY_MODE_MFSK), with known bits and OSD as later stages
 * (docs/improvements/38-decode-chain.md).
 *
 *   bicm_bench selftest
 *   bicm_bench run CHAN X TRIALS SEED TYPE OUT.tsv
 *       CHAN awgn (X = SNR3k dB) or a watterson preset name (X = No dB/Hz;
 *       one continuous fading process per run, the burst's SNR3k measured by
 *       the model).  TYPE data (random 98-byte payload, or 10 bytes at
 *       BICM_CODE=1), ctl (a 14-byte CALL/ACCEPT zero-padded to the frame,
 *       as arq_fsm.c send_frame pads it for the floor; ACCEPT's 81 certain
 *       bits) or poll (CTL_FLOOR_MARK, then a 14-byte POLL, then zeros, as
 *       carousel.c put_ctl sends it to a control-deaf peer; POLL's 37 bits).
 *
 * Every trial: one burst (preamble, payload, postamble) from the real MFSK
 * backend, scaled to peak 4000, 0.5 s (+0..4 symbols) of lead and 2 s of
 * tail, through the channel, into a FRESH stock receiver fed in nin chunks.
 * A scratch hook in mfsk_decode_at (tree/modem/modem_mfsk.c) hands the tool
 * the depadded bins of every payload read the receiver makes, with the
 * stock decode's verdict, and (bicm_force_fail) reports every read as failed,
 * so the receiver makes every read it would make for a frame that fails:
 * acquisition, timing, dial offset and sample clock are the receiver's own.
 * Each decoding schedule is then applied to the reads in the order the
 * receiver made them, and stops at the first CRC pass -- what the modem
 * would do with that schedule inside mfsk_decode_at.
 *
 * BICM_CODE=1 (read by the modem too) switches the floor to rate 1/16.
 * Positive LLR means bit 0 (mfsk_ldpc.h).
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "bench_common.h"
#include "chanutil.h"
#include "mfsk.h"
#include "mfsk_ldpc.h"
#include "modem_backend.h"
#include "modem_mfsk.h"

extern void (*bicm_hook)(const mfsk_cplx *rb, int npay, int ncar, const float *llr_di, int n, int pass,
                         long key, double rate, double hb);
extern int bicm_force_fail;

#define NN 1600
#define NPAY 320
#define NCAR 50
#define MM 32
#define NBIT 5
#define MAXCAP 40
#define FS 8000.0
#define PEAK 4000.0
#define NW 25 /* 64-bit words per 1600-bit vector */
#define MAXEDGE 17000
#define MAXVDEG 24
#define PIN 500.0f

static const mfsk_ldpc_code_t *C;
static int K, FB; /* info bits, frame bytes (payload + CRC) */
static int ilv[NN];
static mfsk_t gm;
static int stream_off;

static double now_cpu(void) {
  struct timespec t;
  clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
  return (double)t.tv_sec + 1e-9 * (double)t.tv_nsec;
}

/* ------------------------------------------------------------------ graph */
static int ne, ec[MAXEDGE], ev[MAXEDGE], vdeg[NN], vedge[NN][MAXVDEG];
static int ncheck, cstart[NN + 1];

static void build_graph(void) {
  ne = 0;
  memset(vdeg, 0, sizeof(vdeg));
  ncheck = C->P;
  for (int ch = 0; ch < C->P; ch++) {
    cstart[ch] = ne;
    for (int j = 0; j < C->cwidth; j++) {
      int v = C->C[ch * C->cwidth + j];
      if (v < 0) continue;
      int e = ne++;
      ec[e] = ch;
      ev[e] = v;
      if (vdeg[v] < MAXVDEG) vedge[v][vdeg[v]++] = e;
    }
  }
  cstart[C->P] = ne;
}

/* --------------------------------------------------------------- decoder */
typedef struct { double mvc[MAXEDGE], mcv[MAXEDGE]; } dst_t;

/* kernel 0: the modem's normalized min-sum (alpha 0.75), bit-identical to
 * mfsk_ldpc_decode_ws from a fresh state; 1: sum-product (tanh rule, exact
 * with forward-backward products).  keep: continue from the check messages
 * the previous call left in st (the variable messages are rebuilt from the
 * new channel LLRs); otherwise start fresh.  Stops when every check is
 * satisfied, as the modem's does.  total: posteriors; acc (or NULL): the
 * posteriors summed over the iterations. */
static int decode(const float *llr, int kernel, int keep, int max_iter, dst_t *st, double *total, int *iters,
                  double *acc) {
  const double alpha = 0.75;
  double *m_vc = st->mvc, *m_cv = st->mcv;
  if (!keep) {
    for (int e = 0; e < ne; e++) { m_vc[e] = llr[ev[e]]; m_cv[e] = 0.0; }
  } else {
    for (int v = 0; v < NN; v++) {
      double sum = llr[v];
      for (int i = 0; i < vdeg[v]; i++) sum += m_cv[vedge[v][i]];
      for (int i = 0; i < vdeg[v]; i++) {
        double t = sum - m_cv[vedge[v][i]];
        if (t > 1e3) t = 1e3; else if (t < -1e3) t = -1e3;
        m_vc[vedge[v][i]] = t;
      }
    }
  }
  int converged = 0, it;
  for (it = 0; it < max_iter && !converged; it++) {
    if (kernel == 0) {
      int e = 0;
      while (e < ne) {
        int ch = ec[e], e0 = e;
        double sign = 1.0, min1 = 1e300, min2 = 1e300;
        while (e < ne && ec[e] == ch) {
          double a = fabs(m_vc[e]);
          if (m_vc[e] < 0) sign = -sign;
          if (a < min1) { min2 = min1; min1 = a; }
          else if (a < min2) min2 = a;
          e++;
        }
        for (int k = e0; k < e; k++) {
          double a = fabs(m_vc[k]);
          double s = (m_vc[k] < 0) ? -sign : sign;
          double mag = (a <= min1) ? min2 : min1;
          double v = alpha * s * mag;
          if (v > 1e3) v = 1e3; else if (v < -1e3) v = -1e3;
          m_cv[k] = v;
        }
      }
    } else {
      for (int ch = 0; ch < ncheck; ch++) {
        int e0 = cstart[ch], d = cstart[ch + 1] - e0;
        double t[32], fw[33], bw[33];
        for (int k = 0; k < d; k++) {
          double x = m_vc[e0 + k];
          if (x > 40) x = 40; else if (x < -40) x = -40;
          t[k] = tanh(0.5 * x);
        }
        fw[0] = 1.0;
        for (int k = 0; k < d; k++) fw[k + 1] = fw[k] * t[k];
        bw[d] = 1.0;
        for (int k = d - 1; k >= 0; k--) bw[k] = bw[k + 1] * t[k];
        for (int k = 0; k < d; k++) {
          double p = fw[k] * bw[k + 1];
          if (p > 1.0 - 1e-15) p = 1.0 - 1e-15; else if (p < -(1.0 - 1e-15)) p = -(1.0 - 1e-15);
          m_cv[e0 + k] = 2.0 * atanh(p);
        }
      }
    }
    for (int v = 0; v < NN; v++) {
      double sum = llr[v];
      for (int i = 0; i < vdeg[v]; i++) sum += m_cv[vedge[v][i]];
      total[v] = sum;
      for (int i = 0; i < vdeg[v]; i++) {
        double t = sum - m_cv[vedge[v][i]];
        if (t > 1e3) t = 1e3; else if (t < -1e3) t = -1e3;
        m_vc[vedge[v][i]] = t;
      }
    }
    if (acc)
      for (int v = 0; v < NN; v++) acc[v] += total[v];
    int bad = 0, ee = 0;
    while (ee < ne) {
      int ch = ec[ee], par = 0;
      while (ee < ne && ec[ee] == ch) {
        if (total[ev[ee]] < 0) par ^= 1;
        ee++;
      }
      if (par) { bad = 1; break; }
    }
    if (!bad) converged = 1;
  }
  *iters = it;
  return converged;
}

/* ----------------------------------------------------------------- demod */
static double logI0(double x) {
  if (x < 3.75) {
    double t = x / 3.75;
    t *= t;
    return log(1.0 + t * (3.5156229 + t * (3.0899424 + t * (1.2067492 + t * (0.2659732 + t * (0.0360768 + t * 0.0045813))))));
  }
  double t = 3.75 / x;
  return x - 0.5 * log(x) +
         log(0.39894228 + t * (0.01328592 + t * (0.00225319 + t * (-0.00157565 + t * (0.00916281 + t * (-0.02057706 + t * (0.02635537 + t * (-0.01647633 + t * 0.00392377))))))));
}

static int g_true_tone[NPAY]; /* GENIE: the de-hopped tone each symbol carried */
static int g_lm_win = 8;     /* symbols either side for the SNR estimate (mode 1) */
static float g_ml_clamp = 5.0f; /* the modem's clamp (mode 0) */

/* Bit LLRs of every transmitted slot from the payload bins.
 * mode 0: the modem's metric (tone energy / (2 x the symbol's noise
 *   variance)), max-log, clamped at g_ml_clamp: with no prior and no known
 *   bit this is mfsk_demod.
 * mode 1: the non-coherent AWGN log-likelihood log I0(2 sqrt(g E / N0)),
 *   g the tone SNR estimated from the receiver's own bins over +-g_lm_win
 *   symbols (mean of max-bin / noise, minus 1, floored at 0.3); exact
 *   log-MAP over the 32 tones, clamped at 30.
 * mode 2: the Rayleigh-fading log-likelihood (E / N0) g / (1 + g), g as
 *   in mode 1; exact log-MAP, clamped at 30.
 * modes 3 and 4 (GENIE, labelled as such): 1 and 2 with g averaged from the
 *   energy of the tone that was SENT (the bench's knowledge), not the
 *   strongest one.
 * La[t] (or NULL): a priori LLR of slot t, applied to the OTHER bits of its
 * symbol, never to the bit's own output (extrinsic demapper).  kn[t] (or
 * NULL): -1 unknown, 0/1 known for certain: tones that disagree are removed
 * and the bit itself gets +-PIN. */
static void demod(const mfsk_cplx *rb, int mode, const float *La, const signed char *kn, float *out) {
  static double E[NPAY][MM], N0[NPAY], R[NPAY], G[NPAY];
  for (int s = 0; s < NPAY; s++) {
    double Er[MM], sum = 0.0, emax = 0.0;
    int n = 0;
    for (int mm = 0; mm < MM; mm++) {
      mfsk_cplx v = rb[s * NCAR + stream_off + mm];
      double e = v.re * v.re + v.im * v.im;
      if (!isfinite(e)) { Er[mm] = 0.0; continue; }
      Er[mm] = e;
      sum += e; n++;
      if (e > emax) emax = e;
    }
    double nv = n > 1 ? (sum - emax) / (n - 1) : 1e-30;
    if (nv < 1e-30) nv = 1e-30;
    N0[s] = nv;
    int hop = (s * gm.tone_hop_step) % MM;
    for (int mm = 0; mm < MM; mm++) E[s][mm] = Er[(mm + hop) % MM];
    R[s] = emax / nv - 1.0;
  }
  if (mode >= 3) /* GENIE: the tone SNR read off the tone that was sent */
    for (int s = 0; s < NPAY; s++) R[s] = E[s][g_true_tone[s]] / N0[s] - 1.0;
  if (mode >= 1) {
    for (int s = 0; s < NPAY; s++) {
      double a = 0.0;
      int n = 0;
      for (int q = s - g_lm_win; q <= s + g_lm_win; q++)
        if (q >= 0 && q < NPAY) { a += R[q]; n++; }
      a /= n;
      G[s] = a < 0.3 ? 0.3 : a;
    }
  }
  for (int s = 0; s < NPAY; s++) {
    double mu[MM], P[MM];
    int allowed[MM], lab[MM];
    double scale = 1.0 / (2.0 * N0[s]);
    for (int mm = 0; mm < MM; mm++) {
      lab[mm] = mm ^ (mm >> 1);
      mu[mm] = mode == 0 ? E[s][mm] * scale
             : (mode == 1 || mode == 3) ? logI0(2.0 * sqrt(G[s] * E[s][mm] / N0[s]))
                         : E[s][mm] / N0[s] * G[s] / (1.0 + G[s]); /* Rayleigh, mean SNR G */
      allowed[mm] = 1;
      P[mm] = 0.0;
      for (int k = 0; k < NBIT; k++) {
        int t = s * NBIT + k, b = (lab[mm] >> (NBIT - 1 - k)) & 1;
        if (kn && kn[t] >= 0 && kn[t] != b) allowed[mm] = 0;
        if (La) P[mm] += b ? -0.5 * La[t] : 0.5 * La[t];
      }
    }
    for (int k = 0; k < NBIT; k++) {
      int t = s * NBIT + k;
      if (kn && kn[t] >= 0) { out[t] = kn[t] ? -PIN : PIN; continue; }
      double m0 = -1e300, m1 = -1e300;
      double l0[MM], l1[MM];
      int n0 = 0, n1 = 0;
      for (int mm = 0; mm < MM; mm++) {
        if (!allowed[mm]) continue;
        int b = (lab[mm] >> (NBIT - 1 - k)) & 1;
        double own = La ? (b ? -0.5 * La[t] : 0.5 * La[t]) : 0.0;
        double v = mu[mm] + P[mm] - own;
        if (b) { l1[n1++] = v; if (v > m1) m1 = v; }
        else { l0[n0++] = v; if (v > m0) m0 = v; }
      }
      double L;
      if (mode == 0) {
        L = m0 - m1;
        if (!isfinite(L)) L = 0.0;
        if (L > g_ml_clamp) L = g_ml_clamp; else if (L < -g_ml_clamp) L = -g_ml_clamp;
      } else {
        double s0 = 0.0, s1 = 0.0;
        for (int i = 0; i < n0; i++) s0 += exp(l0[i] - m0);
        for (int i = 0; i < n1; i++) s1 += exp(l1[i] - m1);
        L = (m0 + log(s0)) - (m1 + log(s1));
        if (!isfinite(L)) L = 0.0;
        if (L > 30) L = 30; else if (L < -30) L = -30;
      }
      out[t] = (float)L;
    }
  }
}

/* slots -> code order */
static void deint(const float *slot, float *code) {
  for (int t = 0; t < NN; t++) code[ilv[t]] = slot[t];
}

/* ------------------------------------------------------------------- CRC */
static int crc_bits(const int *bits, uint8_t *bytes) {
  for (int by = 0; by < FB; by++) {
    uint8_t v = 0;
    for (int b = 0; b < 8; b++) v = (uint8_t)((v << 1) | (bits[by * 8 + b] & 1));
    bytes[by] = v;
  }
  uint16_t c = freedv_gen_crc16(bytes, FB - 2);
  return c == (uint16_t)(bytes[FB - 2] << 8 | bytes[FB - 1]);
}

/* ------------------------------------------------------------------- OSD */
static uint64_t Gp[MFSK_LDPC_MAXK][NW];
static inline int vget(const uint64_t *v, int i) { return (int)((v[i >> 6] >> (i & 63)) & 1); }
static inline void vset(uint64_t *v, int i) { v[i >> 6] |= 1ULL << (i & 63); }

static void build_gen(void) {
  int info[MFSK_LDPC_MAXK], cw[NN];
  for (int j = 0; j < K; j++) {
    memset(info, 0, sizeof(int) * K);
    info[j] = 1;
    mfsk_ldpc_encode(C, info, cw);
    memset(Gp[j], 0, sizeof(Gp[j]));
    for (int i = 0; i < NN; i++)
      if (cw[i]) vset(Gp[j], i);
  }
}

static const double *g_ord;
static int cmp_ord(const void *a, const void *b) {
  double x = fabs(g_ord[*(const int *)a]), y = fabs(g_ord[*(const int *)b]);
  if (x > y) return -1;
  if (x < y) return 1;
  return *(const int *)a - *(const int *)b;
}

static float wtab[NN / 8][256];
static inline float wgt(const uint8_t *by) {
  float s = 0.0f;
  for (int i = 0; i < NN / 8; i++) s += wtab[i][by[i]];
  return s;
}

/* OSD after BP: basis = the most reliable independent positions by |ord|
 * (posteriors accumulated over the decoder's iterations), hard decisions
 * there from ord; metric = correlation discrepancy on the channel LLRs
 * `metric`; the minimum-discrepancy candidate of order <= `order` is taken
 * and accepted only if its CRC passes (the CRC is the check, never parity
 * equations).  kinfo[j]: -1 free, 0/1 known (pinned out of the code).
 * enumerate 0: only the basis and its error count (no candidates).
 * Returns 1 if the accepted candidate passes the CRC; *correct if it is the
 * frame sent; *mrb_err = errors of the hard decisions inside the basis. */
static int osd_run(const float *metric, const double *ord, const signed char *kinfo, int order, int enumerate,
                   const int *truth_cw, const uint8_t *truth_bytes, int *correct, int *mrb_err) {
  static int idx[NN], rows[MFSK_LDPC_MAXK], piv[MFSK_LDPC_MAXK];
  static uint64_t Rr[MFSK_LDPC_MAXK][NW];
  static int cst[NN];
  int Kf = 0;
  for (int j = 0; j < K; j++)
    if (!kinfo || kinfo[j] < 0) rows[Kf++] = j;
  {
    int info[MFSK_LDPC_MAXK];
    for (int j = 0; j < K; j++) info[j] = (kinfo && kinfo[j] > 0) ? 1 : 0;
    mfsk_ldpc_encode(C, info, cst);
  }
  for (int i = 0; i < NN; i++) idx[i] = i;
  g_ord = ord;
  qsort(idx, NN, sizeof(int), cmp_ord);
  for (int k = 0; k < Kf; k++) {
    memset(Rr[k], 0, sizeof(Rr[k]));
    const uint64_t *g = Gp[rows[k]];
    for (int q = 0; q < NN; q++)
      if (vget(g, idx[q])) vset(Rr[k], q);
  }
  int r = 0;
  for (int q = 0; q < NN && r < Kf; q++) {
    int s = -1;
    for (int k = r; k < Kf; k++)
      if (vget(Rr[k], q)) { s = k; break; }
    if (s < 0) continue;
    if (s != r) {
      uint64_t tmp[NW];
      memcpy(tmp, Rr[s], sizeof(tmp));
      memcpy(Rr[s], Rr[r], sizeof(tmp));
      memcpy(Rr[r], tmp, sizeof(tmp));
    }
    for (int k = 0; k < Kf; k++)
      if (k != r && vget(Rr[k], q))
        for (int w = 0; w < NW; w++) Rr[k][w] ^= Rr[r][w];
    piv[r++] = q;
  }
  if (r < Kf) { fprintf(stderr, "OSD rank %d < %d\n", r, Kf); exit(1); }
  int err = 0;
  for (int k = 0; k < Kf; k++) {
    int p = idx[piv[k]];
    err += (ord[p] < 0) != truth_cw[p];
  }
  *mrb_err = err;
  *correct = 0;
  if (!enumerate) return 0;
  uint64_t hy[NW], base[NW], e0[NW], bestv[NW];
  memset(hy, 0, sizeof(hy));
  memset(base, 0, sizeof(base));
  for (int q = 0; q < NN; q++)
    if ((metric[idx[q]] < 0) ^ cst[idx[q]]) vset(hy, q);
  for (int k = 0; k < Kf; k++) {
    int p = idx[piv[k]];
    if ((ord[p] < 0) ^ cst[p])
      for (int w = 0; w < NW; w++) base[w] ^= Rr[k][w];
  }
  for (int i = 0; i < NN / 8; i++)
    for (int b = 0; b < 256; b++) {
      float s = 0.0f;
      for (int j = 0; j < 8; j++)
        if (b & (1 << j)) s += fabsf(metric[idx[i * 8 + j]]);
      wtab[i][b] = s;
    }
  for (int w = 0; w < NW; w++) e0[w] = base[w] ^ hy[w];
  float best = 1e30f;
  int ba = -1, bb = -1;
#define WGT(E) wgt((const uint8_t *)(E))
  {
    float d = WGT(e0);
    if (d < best) { best = d; ba = bb = -1; }
  }
  uint64_t ea[NW], eab[NW];
  if (order >= 1)
    for (int a = 0; a < Kf; a++) {
      for (int w = 0; w < NW; w++) ea[w] = e0[w] ^ Rr[a][w];
      float d = WGT(ea);
      if (d < best) { best = d; ba = a; bb = -1; }
      if (order >= 2)
        for (int b = a + 1; b < Kf; b++) {
          for (int w = 0; w < NW; w++) eab[w] = ea[w] ^ Rr[b][w];
          float d2 = WGT(eab);
          if (d2 < best) { best = d2; ba = a; bb = b; }
        }
    }
  memcpy(bestv, base, sizeof(bestv));
  if (ba >= 0) for (int w = 0; w < NW; w++) bestv[w] ^= Rr[ba][w];
  if (bb >= 0) for (int w = 0; w < NW; w++) bestv[w] ^= Rr[bb][w];
  static int cw[NN];
  for (int q = 0; q < NN; q++) cw[idx[q]] = vget(bestv, q) ^ cst[idx[q]];
  uint8_t bytes[MFSK_LDPC_MAXK / 8 + 2];
  int pass = crc_bits(cw, bytes);
  *correct = pass && !memcmp(bytes, truth_bytes, (size_t)FB);
  return pass;
}

/* --------------------------------------------------------------- captures */
typedef struct {
  mfsk_cplx rb[NPAY * NCAR];
  float llr[NN];
  int pass;
  long key;
  double rate, hb;
  float ber;
} cap_t;
static cap_t *caps;
static int ncap, ncap_over;

static void hook(const mfsk_cplx *rb, int npay, int ncar, const float *llr_di, int n, int pass, long key,
                 double rate, double hb) {
  if (npay != NPAY || ncar != NCAR || n != NN) { fprintf(stderr, "hook geometry %d %d %d\n", npay, ncar, n); exit(1); }
  if (ncap >= MAXCAP) { ncap_over++; return; }
  cap_t *c = &caps[ncap++];
  memcpy(c->rb, rb, sizeof(c->rb));
  memcpy(c->llr, llr_di, sizeof(c->llr));
  c->pass = pass;
  c->key = key;
  c->rate = rate;
  c->hb = hb;
}

/* ------------------------------------------------------------- schedules */
enum { MASK_NONE = -1, MASK_ACC81 = 0, MASK_POLL37 = 1 };
static const char *mask_hex[2] = {"ecffffffffff0000f000ffffffff", "010000006c000007bfff001cff34"};
static const char *mask_name[2] = {"acc81", "poll37"};

typedef struct {
  char name[32];
  int dmode, kernel, I, keep, maxR, mask;
  int osd_after; /* bit R-1 set: an OSD-2 chain after R rounds */
} fam_t;

#define MAXFAM 24
#define MAXSCH 128
static fam_t fam[MAXFAM];
static int nfam;
typedef struct { int f, R, osd; char name[48]; } sch_t;
static sch_t sch[MAXSCH];
static int nsch;

static void add_fam(const char *name, int dmode, int kernel, int I, int keep, int maxR, int mask, int osd_after) {
  fam_t *f = &fam[nfam];
  snprintf(f->name, sizeof(f->name), "%s", name);
  f->dmode = dmode; f->kernel = kernel; f->I = I; f->keep = keep; f->maxR = maxR; f->mask = mask;
  f->osd_after = osd_after;
  for (int R = 1; R <= maxR; R++) {
    sch_t *s = &sch[nsch++];
    s->f = nfam; s->R = R; s->osd = 0;
    snprintf(s->name, sizeof(s->name), "%s.R%d", name, R);
    if (osd_after & (1 << (R - 1))) {
      s = &sch[nsch++];
      s->f = nfam; s->R = R; s->osd = 1;
      snprintf(s->name, sizeof(s->name), "%s.R%d+osd", name, R);
    }
  }
  nfam++;
}

static int g_type_ctl;
static int g_osd_enum_budget; /* real OSD-2 runs left when K > 200 */

static void setup_families(void) {
  nfam = nsch = 0;
  if (!g_type_ctl) {
    int Is[4] = {10, 15, 25, 50};
    char nm[32];
    for (int i = 0; i < 4; i++)
      for (int keep = 1; keep >= 0; keep--) {
        if (K <= 200 && (Is[i] == 10 || Is[i] == 15)) continue;
        snprintf(nm, sizeof(nm), "ms%d%s", Is[i], keep ? "k" : "r");
        add_fam(nm, 0, 0, Is[i], keep, 3, MASK_NONE, Is[i] == 50 ? (keep ? 0x5 : 0x0) : 0);
      }
    add_fam("sp50ml", 0, 1, 50, 1, 1, MASK_NONE, 0);
    add_fam("lmsp50k", 1, 1, 50, 1, 3, MASK_NONE, 0x4);
    for (int i = 0; i < 4; i++)
      for (int keep = 1; keep >= 0; keep--) {
        if (!keep && Is[i] < 25) continue;
        snprintf(nm, sizeof(nm), "rlsp%d%s", Is[i], keep ? "k" : "r");
        add_fam(nm, 2, 1, Is[i], keep, 3, MASK_NONE, (Is[i] == 50 && keep) ? 0x4 : (Is[i] == 25 && keep) ? 0x4 : 0);
      }
    add_fam("rlms25k", 2, 0, 25, 1, 3, MASK_NONE, 0);
    add_fam("rlms50k", 2, 0, 50, 1, 3, MASK_NONE, 0);
    if (getenv("BICM_GENIE")) {
      add_fam("GENIE-lmsp50k", 3, 1, 50, 1, 3, MASK_NONE, 0);
      add_fam("GENIE-rlsp25k", 4, 1, 25, 1, 3, MASK_NONE, 0);
    }
  } else {
    add_fam("ms50k", 0, 0, 50, 1, 3, MASK_NONE, 0);
    add_fam("rlsp25k", 2, 1, 25, 1, 3, MASK_NONE, 0);
    for (int mk = 0; mk < 2; mk++) {
      if (mk != (g_type_ctl == 2 ? MASK_POLL37 : MASK_ACC81)) continue;
      char nm[32];
      snprintf(nm, sizeof(nm), "%s-ms50k", mask_name[mk]);
      add_fam(nm, 0, 0, 50, 1, 3, mk, 0x5);
      snprintf(nm, sizeof(nm), "%s-lmsp50k", mask_name[mk]);
      add_fam(nm, 1, 1, 50, 1, 3, mk, 0x4);
      snprintf(nm, sizeof(nm), "%s-rlsp50k", mask_name[mk]);
      add_fam(nm, 2, 1, 50, 1, 3, mk, 0x4);
    }
  }
}

/* known bits per info position for a frame: -1 free, else the bit sent */
static void known_info(int mask, const int *info, signed char *kinfo) {
  for (int j = 0; j < K; j++) kinfo[j] = -1;
  if (mask < 0) return;
  /* CALL/ACCEPT: the 14-byte frame, zero-padded (arq_fsm.c send_frame).
   * POLL/REQ/STATUS to a control-deaf peer: CTL_FLOOR_MARK (0x07) first,
   * the 14 bytes after it, then zeros (carousel.c put_ctl). */
  int off = mask == MASK_POLL37 ? 8 : 0;
  for (int j = 0; j < off; j++) kinfo[j] = (signed char)info[j];
  const char *hx = mask_hex[mask];
  for (int j = 0; j < 112; j++) {
    int nib = hx[j / 4];
    nib = nib <= '9' ? nib - '0' : nib - 'a' + 10;
    if ((nib >> (3 - (j % 4))) & 1) kinfo[off + j] = (signed char)info[off + j];
  }
  /* the zero padding after the control frame, up to the CRC */
  for (int j = off + 112; j < (FB - 2) * 8; j++) kinfo[j] = (signed char)info[j];
}

/* One family on one capture: up to rneed rounds, stopping at a CRC pass.
 * Round 1 is the plain demod (mode 0 without pins: mfsk_demod itself) and
 * a decode; round r > 1 feeds the decoder's extrinsic (posterior minus the
 * LLR it was given that round) back to the demod as priors. */
typedef struct {
  int rounds, pass_round, correct;
  double cpu[4];
  int its[4];
  double acc[4][NN]; /* accumulated posteriors after each round (OSD) */
  float L1[NN];      /* round-1 demod LLRs, code order (OSD metric) */
} fres_t;

static dst_t g_st;
static int g_in_ctrl;

static void run_family(const fam_t *f, const cap_t *c, const signed char *kinfo, int rneed,
                       const uint8_t *truth_bytes, fres_t *res) {
  static float Ls[NN], Lc[NN], La_s[NN];
  static double total[NN], acc[NN];
  static signed char kslot[NN];
  int have_k = 0;
  if (kinfo) {
    for (int t = 0; t < NN; t++) {
      int j = ilv[t];
      kslot[t] = (j < K) ? kinfo[j] : -1;
      if (kslot[t] >= 0) have_k = 1;
    }
  }
  memset(acc, 0, sizeof(acc));
  res->rounds = 0;
  res->pass_round = 0;
  res->correct = 0;
  for (int r = 1; r <= rneed; r++) {
    double t0 = now_cpu();
    if (r == 1) {
      if (f->dmode == 0 && !have_k) {
        mfsk_demod(&gm, c->rb, NN, Ls);
      } else {
        demod(c->rb, f->dmode, NULL, have_k ? kslot : NULL, Ls);
      }
    } else {
      for (int t = 0; t < NN; t++) {
        int j = ilv[t];
        La_s[t] = (float)(total[j] - (double)Lc[j]); /* extrinsic */
      }
      demod(c->rb, f->dmode, La_s, have_k ? kslot : NULL, Ls);
    }
    deint(Ls, Lc);
    if (have_k)
      for (int j = 0; j < K; j++)
        if (kinfo[j] >= 0) Lc[j] = kinfo[j] ? -PIN : PIN;
    if (r == 1) memcpy(res->L1, Lc, sizeof(Lc));
    int it;
    decode(Lc, f->kernel, r > 1 && f->keep, f->I, &g_st, total, &it, acc);
    int bits[MFSK_LDPC_MAXK];
    for (int j = 0; j < K; j++) bits[j] = total[j] < 0;
    uint8_t bytes[MFSK_LDPC_MAXK / 8 + 2];
    int pass = crc_bits(bits, bytes);
    res->cpu[r - 1] = now_cpu() - t0;
    res->its[r - 1] = it;
    memcpy(res->acc[r - 1], acc, sizeof(acc));
    res->rounds = r;
    if (pass) {
      res->pass_round = r;
      res->correct = !memcmp(bytes, truth_bytes, (size_t)FB);
      if (g_in_ctrl && getenv("BICM_DUMP")) { printf("CTRLPASS %s round %d its %d:", f->name, r, it); for (int q = 0; q < FB; q++) printf("%02x", bytes[q]); printf("\n"); }
      break;
    }
  }
}

/* per-schedule outcome of a frame */
typedef struct { int status; double cpu; long its; int cap; int mrb; } out_t; /* status 0 fail, 1 ok, 2 false */

static int g_osd_enum_k; /* enumerate OSD-2 candidates (cheap code, or budget left) */

/* Apply every schedule to the captures in order (lazily: a family runs on a
 * capture only as many rounds as an undecided schedule of it still needs). */
static void eval_frame(cap_t *cs, int nc, const int *info, const int *cw, const uint8_t *bytes, out_t *out,
                       long *osd_runs, double *osd_cpu_sum, long *osd_enum_runs, double *osd_enum_cpu) {
  static fres_t res;
  for (int s = 0; s < nsch; s++) { out[s].status = 0; out[s].cpu = 0; out[s].its = 0; out[s].cap = -1; out[s].mrb = -1; }
  for (int fi = 0; fi < nfam; fi++) {
    const fam_t *f = &fam[fi];
    signed char kinfo[MFSK_LDPC_MAXK];
    known_info(f->mask, info, kinfo);
    for (int c = 0; c < nc; c++) {
      int rneed = 0;
      for (int s = 0; s < nsch; s++)
        if (sch[s].f == fi && out[s].cap < 0 && sch[s].R > rneed) rneed = sch[s].R;
      if (!rneed) break;
      run_family(f, &cs[c], f->mask >= 0 ? kinfo : NULL, rneed, bytes, &res);
      int osd_done[4] = {0}, osd_pass[4] = {0}, osd_ok[4] = {0}, osd_mrb[4] = {0};
      double osd_t[4] = {0};
      for (int s = 0; s < nsch; s++) {
        if (sch[s].f != fi || out[s].cap >= 0) continue;
        int R = sch[s].R;
        if (res.pass_round && res.pass_round <= R) {
          for (int r = 0; r < res.pass_round; r++) { out[s].cpu += res.cpu[r]; out[s].its += res.its[r]; }
          out[s].status = res.correct ? 1 : 2;
          out[s].cap = c;
          continue;
        }
        for (int r = 0; r < R; r++) { out[s].cpu += res.cpu[r]; out[s].its += res.its[r]; }
        if (sch[s].osd) {
          if (!osd_done[R - 1]) {
            int enumerate = g_osd_enum_k || g_osd_enum_budget > 0;
            double t0 = now_cpu();
            osd_pass[R - 1] = osd_run(res.L1, res.acc[R - 1], f->mask >= 0 ? kinfo : NULL, 2, enumerate, cw, bytes,
                                      &osd_ok[R - 1], &osd_mrb[R - 1]);
            osd_t[R - 1] = now_cpu() - t0;
            osd_done[R - 1] = 1 + enumerate;
            (*osd_runs)++;
            *osd_cpu_sum += osd_t[R - 1];
            if (enumerate) {
              (*osd_enum_runs)++;
              *osd_enum_cpu += osd_t[R - 1];
              if (!g_osd_enum_k) g_osd_enum_budget--;
            }
          }
          out[s].cpu += osd_t[R - 1];
          if (out[s].mrb < 0 || osd_mrb[R - 1] < out[s].mrb) out[s].mrb = osd_mrb[R - 1];
          if (osd_done[R - 1] == 2) {
            if (osd_pass[R - 1]) { out[s].status = osd_ok[R - 1] ? 1 : 2; out[s].cap = c; }
          } else if (osd_mrb[R - 1] <= 2) {
            /* not enumerated (K = 800 past the budget): count as recovered
             * when the truth is a candidate; flagged with status 3 */
            out[s].status = 3; out[s].cap = c;
          }
        }
      }
    }
  }
}

/* ------------------------------------------------------------- selftest */
static void setup_code(void) {
  const char *bc = getenv("BICM_CODE");
  C = (bc && atoi(bc) == 1) ? &mfsk_ldpc_1_16 : &mfsk_ldpc_8_16;
  K = C->K;
  FB = K / 8;
  mfsk_init(&gm, MM, NCAR, 1);
  stream_off = gm.stream_offsets[0];
  mfsk_interleave_init(ilv, NN);
  build_graph();
  build_gen();
}

static int selftest(void) {
  bench_rng r;
  bench_rng_seed(&r, 7);
  int bad = 0;
  static dst_t st;
  for (int t = 0; t < 200; t++) {
    int info[MFSK_LDPC_MAXK], cw[NN];
    for (int j = 0; j < K; j++) info[j] = bench_rng_uniform(&r) < 0.5;
    mfsk_ldpc_encode(C, info, cw);
    /* generator rows reproduce the encoder */
    uint64_t v[NW] = {0};
    for (int j = 0; j < K; j++)
      if (info[j]) for (int w = 0; w < NW; w++) v[w] ^= Gp[j][w];
    for (int i = 0; i < NN; i++) if (vget(v, i) != cw[i]) { bad++; break; }
    /* noisy LLRs: our min-sum == the library's */
    float llr[NN];
    for (int i = 0; i < NN; i++) {
      double x = (cw[i] ? -1.0 : 1.0) * 1.2 + 1.6 * bench_rng_gauss(&r);
      if (x > 5) x = 5; if (x < -5) x = -5;
      llr[i] = (float)x;
    }
    int lib[MFSK_LDPC_MAXK];
    mfsk_ldpc_decode(C, llr, lib, 50);
    double total[NN];
    int it;
    decode(llr, 0, 0, 50, &st, total, &it, NULL);
    for (int j = 0; j < K; j++) if ((total[j] < 0) != lib[j]) { bad++; break; }
  }
  /* demod: mode 0 without priors == mfsk_demod */
  static mfsk_cplx rb[NPAY * NCAR];
  float a[NN], b[NN];
  double maxd = 0;
  for (int i = 0; i < NPAY * NCAR; i++) { rb[i].re = bench_rng_gauss(&r); rb[i].im = bench_rng_gauss(&r); }
  for (int s = 0; s < NPAY; s++) rb[s * NCAR + stream_off + (s * 7) % MM].re += 3.0;
  mfsk_demod(&gm, rb, NN, a);
  demod(rb, 0, NULL, NULL, b);
  for (int i = 0; i < NN; i++) if (fabs(a[i] - b[i]) > maxd) maxd = fabs(a[i] - b[i]);
  /* demod: zero priors change nothing */
  float z[NN] = {0}, c2[NN];
  demod(rb, 0, z, NULL, c2);
  for (int i = 0; i < NN; i++) if (c2[i] != b[i]) { bad++; break; }
  /* OSD on a lightly noisy frame finds it */
  {
    int info[MFSK_LDPC_MAXK], cw[NN];
    for (int j = 0; j < K; j++) info[j] = bench_rng_uniform(&r) < 0.5;
    /* a valid CRC */
    uint8_t by[MFSK_LDPC_MAXK / 8 + 2];
    for (int j = 0; j < (FB - 2) * 8; j++) by[j / 8] = (uint8_t)((by[j / 8] << 1) | info[j]);
    uint16_t cc = freedv_gen_crc16(by, FB - 2);
    by[FB - 2] = (uint8_t)(cc >> 8); by[FB - 1] = (uint8_t)cc;
    for (int j = 0; j < FB * 8; j++) info[j] = (by[j / 8] >> (7 - j % 8)) & 1;
    mfsk_ldpc_encode(C, info, cw);
    float llr[NN];
    double ord[NN];
    for (int i = 0; i < NN; i++) { llr[i] = (cw[i] ? -1.0f : 1.0f) * (float)(1.0 + bench_rng_uniform(&r)); ord[i] = llr[i]; }
    llr[5] = -llr[5]; ord[5] = 0.01 * ord[5]; /* one wrong, weak */
    int ok, mrb;
    double t0 = now_cpu();
    int p = osd_run(llr, ord, NULL, 2, 1, cw, by, &ok, &mrb);
    printf("selftest OSD-2 K=%d: pass %d correct %d mrb_err %d, %.1f ms\n", K, p, ok, mrb, 1e3 * (now_cpu() - t0));
    if (!p || !ok) bad++;
  }
  printf("selftest K=%d edges %d: %d failures (generator, min-sum vs library x200, priors 0); demod max |diff| vs mfsk_demod %.3g\n",
         K, ne, bad, maxd);
  return bad != 0 || maxd > 1e-5;
}

/* ------------------------------------------------------------------ run */
static double zero_noise(void *ctx) { (void)ctx; return 0.0; }

static int run(const char *chan_name, double x, int trials, unsigned long long seed, const char *out_path) {
  int chan = chanutil_preset_from_name(chan_name);
  if (chan < 0) { fprintf(stderr, "bad channel %s\n", chan_name); return 1; }
  const char *ec = getenv("BICM_CTRL");
  int ctrl_every = ec ? atoi(ec) : 1;
  const char *eo = getenv("BICM_OSD800");
  g_osd_enum_budget = eo ? atoi(eo) : 30;
  g_osd_enum_k = K <= 200;
  setup_families();
  caps = malloc(sizeof(cap_t) * MAXCAP);
  const modem_backend_t *be = &modem_backend_mfsk;
  void *tx = be->open(MERCURY_MODE_MFSK);
  if (be->bits_per_frame(tx) != K) { fprintf(stderr, "modem K %d, tool K %d (BICM_CODE?)\n", be->bits_per_frame(tx), K); return 1; }
  int ncap_tx = be->n_tx_samples(tx) * 2 + 40000;
  int16_t *pre = calloc((size_t)ncap_tx, 2), *dat = calloc((size_t)ncap_tx, 2), *pst = calloc((size_t)ncap_tx, 2);
  bench_rng rng, rng2;
  bench_rng_seed(&rng, seed);
  bench_rng_seed(&rng2, seed * 7919ULL + 17ULL);
  chanutil_t *ch = chan != CHAN_AWGN ? chanutil_open(chan, (float)x, (unsigned)(1234u + seed)) : NULL;
  FILE *fo = fopen(out_path, "w");
  if (!fo) { perror(out_path); return 1; }
  fprintf(fo, "#trial\tsnr\tncap\tnreach\tfirst_reach\tbest_ber\tmodem_ok");
  for (int s = 0; s < nsch; s++) fprintf(fo, "\t%s", sch[s].name);
  fprintf(fo, "\n");
  long n_noacq = 0, n_garb = 0, n_reach = 0, n_modem = 0, n_mismatch = 0, n_ctrl = 0, n_over = 0;
  long fa_ctrl[MAXSCH] = {0}, ok_reach[MAXSCH] = {0}, fa_reach[MAXSCH] = {0}, fa_garb[MAXSCH] = {0};
  double cpu_reach[MAXSCH] = {0};
  long osd_runs = 0, osd_enum = 0;
  double osd_cpu = 0, osd_enum_cpu = 0;
  double snr_sum = 0;
  static out_t out[MAXSCH], outc[MAXSCH];
  uint8_t *frame = calloc(256, 1);
  int lead0 = (int)(0.5 * FS), tail = (int)(2.0 * FS);
  for (int t = 0; t < trials; t++) {
    /* payload */
    memset(frame, 0, 256);
    int nrand = g_type_ctl ? 14 : FB - 2, at = g_type_ctl == 2 ? 1 : 0;
    if (g_type_ctl == 2) frame[0] = 0x07; /* CTL_FLOOR_MARK */
    for (int i = 0; i < nrand; i++) frame[at + i] = (uint8_t)(bench_rng_uniform(&rng) * 256.0);
    uint16_t crc = freedv_gen_crc16(frame, FB - 2);
    frame[FB - 2] = (uint8_t)(crc >> 8);
    frame[FB - 1] = (uint8_t)crc;
    int info[MFSK_LDPC_MAXK], cw[NN];
    for (int j = 0; j < K; j++) info[j] = (frame[j >> 3] >> (7 - (j & 7))) & 1;
    mfsk_ldpc_encode(C, info, cw);
    for (int sy = 0; sy < NPAY; sy++) { /* GENIE only: the tone sent */
      int lab = 0;
      for (int k = 0; k < NBIT; k++) lab = lab << 1 | cw[ilv[sy * NBIT + k]];
      int tone = lab;
      for (int sh = 1; sh < NBIT; sh++) tone ^= lab >> sh;
      g_true_tone[sy] = tone;
    }
    /* burst */
    int np = be->preamble_tx(tx, pre);
    int nd = be->rawdata_tx(tx, dat, frame);
    int ns = be->postamble_tx(tx, pst);
    int nb = np + nd + ns;
    int lead = lead0 + (int)(bench_rng_uniform(&rng) * 4 * 320);
    int ntot = lead + nb + tail;
    double *burst = malloc(sizeof(double) * (size_t)nb);
    for (int i = 0; i < np; i++) burst[i] = pre[i];
    for (int i = 0; i < nd; i++) burst[np + i] = dat[i];
    for (int i = 0; i < ns; i++) burst[np + nd + i] = pst[i];
    double pk = 0, ps = 0;
    for (int i = 0; i < nb; i++) { if (fabs(burst[i]) > pk) pk = fabs(burst[i]); ps += burst[i] * burst[i]; }
    double gn = PEAK / pk;
    ps = ps / nb * gn * gn;
    int16_t *buf = malloc(sizeof(int16_t) * (size_t)ntot);
    double snr = x;
    if (ch) {
      for (int i = 0; i < ntot; i++) {
        int bi = i - lead;
        buf[i] = (bi >= 0 && bi < nb) ? (int16_t)lrint(burst[bi] * gn) : 0;
      }
      float m = 0;
      chanutil_run(ch, buf, ntot, &m);
      /* the model averages signal power over the whole buffer (plus the
       * Hilbert filter's span); the burst holds all of it */
      snr = m + 10.0 * log10((double)(ntot + 257) / (double)nb);
    } else {
      double sigma = sqrt(ps / (pow(10.0, x / 10.0) * (3000.0 / (FS / 2.0))));
      for (int i = 0; i < ntot; i++) {
        int bi = i - lead;
        double s = (bi >= 0 && bi < nb) ? burst[bi] * gn : 0.0;
        s += sigma * bench_rng_gauss(&rng);
        if (s > 32767) s = 32767; if (s < -32768) s = -32768;
        buf[i] = (int16_t)lrint(s);
      }
    }
    free(burst);
    snr_sum += snr;
    /* receive */
    void *rx = be->open(MERCURY_MODE_MFSK);
    ncap = 0; ncap_over = 0;
    bicm_hook = hook;
    bicm_force_fail = 1;
    int nin = be->nin(rx);
    uint8_t ob[256];
    for (int off = 0; off + nin <= ntot; off += nin) be->rawdata_rx(rx, ob, buf + off);
    bicm_hook = NULL;
    bicm_force_fail = 0;
    be->close(rx);
    free(buf);
    if (ncap_over) n_over++;
    /* classify the reads */
    int nreach = 0, first_reach = -1, modem_ok = 0, modem_first = -1;
    float best_ber = 1.0f;
    for (int c = 0; c < ncap; c++) {
      int e = 0;
      for (int i = 0; i < NN; i++) e += (caps[c].llr[i] < 0) != cw[i];
      caps[c].ber = (float)e / NN;
      if (caps[c].ber < best_ber) best_ber = caps[c].ber;
      if (caps[c].ber < 0.35f) { nreach++; if (first_reach < 0) first_reach = c; }
      if (caps[c].pass && modem_first < 0) modem_first = c;
    }
    if (modem_first >= 0) {
      /* the modem would have delivered the frame it decoded first */
      int bits[MFSK_LDPC_MAXK];
      mfsk_ldpc_decode(C, caps[modem_first].llr, bits, 50);
      uint8_t by[MFSK_LDPC_MAXK / 8 + 2];
      crc_bits(bits, by);
      modem_ok = !memcmp(by, frame, (size_t)FB) ? 1 : 2;
    }
    if (!ncap) {
      n_noacq++;
      fprintf(fo, "%d\t%.3f\t0\t0\t-1\t1\t0", t, snr);
      for (int s = 0; s < nsch; s++) fprintf(fo, "\t-");
      fprintf(fo, "\n");
      continue;
    }
    eval_frame(caps, ncap, info, cw, frame, out, &osd_runs, &osd_cpu, &osd_enum, &osd_enum_cpu);
    /* baseline must reproduce the modem: schedule 0 is ms50k.R1 / ms10k.R1;
     * check with the family that is the modem's decoder (I 50, R1) */
    for (int s = 0; s < nsch; s++) {
      const fam_t *f = &fam[sch[s].f];
      if (f->dmode == 0 && f->kernel == 0 && f->I == 50 && f->mask < 0 && sch[s].R == 1 && !sch[s].osd) {
        int ms = out[s].status == 0 ? 0 : (out[s].cap == modem_first ? out[s].status : -1);
        if (ms != modem_ok) n_mismatch++;
        break;
      }
    }
    if (nreach) {
      n_reach++;
      if (modem_ok == 1) n_modem++;
      for (int s = 0; s < nsch; s++) {
        if (out[s].status == 1 || out[s].status == 3) ok_reach[s]++;
        if (out[s].status == 2) fa_reach[s]++;
        cpu_reach[s] += out[s].cpu;
      }
    } else {
      n_garb++;
      for (int s = 0; s < nsch; s++) if (out[s].status == 2) fa_garb[s]++;
    }
    fprintf(fo, "%d\t%.3f\t%d\t%d\t%d\t%.4f\t%d", t, snr, ncap, nreach, first_reach, best_ber, modem_ok);
    for (int s = 0; s < nsch; s++)
      fprintf(fo, "\t%d:%.0f:%ld:%d:%d", out[s].status, out[s].cpu * 1e6, out[s].its, out[s].cap, out[s].mrb);
    fprintf(fo, "\n");
    /* false-accept control: the best read's symbols shuffled (the frame's
     * energy statistics, no codeword), every schedule */
    if (nreach && ctrl_every > 0 && n_reach % ctrl_every == 0) {
      int bc = 0;
      for (int c = 1; c < ncap; c++) if (caps[c].ber < caps[bc].ber) bc = c;
      static cap_t cc;
      int perm[NPAY];
      for (int s = 0; s < NPAY; s++) perm[s] = s;
      for (int s = NPAY - 1; s > 0; s--) {
        int j = (int)(bench_rng_uniform(&rng2) * (s + 1));
        int tmp = perm[s]; perm[s] = perm[j]; perm[j] = tmp;
      }
      for (int s = 0; s < NPAY; s++) memcpy(&cc.rb[s * NCAR], &caps[bc].rb[perm[s] * NCAR], sizeof(mfsk_cplx) * NCAR);
      mfsk_demod(&gm, cc.rb, NN, cc.llr);
      long d1 = 0, d3 = 0; double d2 = 0, d4 = 0;
      int save_budget = g_osd_enum_budget;
      g_in_ctrl = 1;
      eval_frame(&cc, 1, info, cw, frame, outc, &d1, &d2, &d3, &d4);
      g_in_ctrl = 0;
      g_osd_enum_budget = save_budget;
      n_ctrl++;
      for (int s = 0; s < nsch; s++) if (outc[s].status == 1 || outc[s].status == 2) fa_ctrl[s]++;
      fprintf(fo, "#C\t%d", t);
      for (int s = 0; s < nsch; s++) fprintf(fo, "\t%d", outc[s].status);
      fprintf(fo, "\n");
    }
    fflush(fo);
  }
  fclose(fo);
  printf("chan %s x %.2f seed %llu type %s K %d trials %d meanSNR3k %.2f | no reads %ld, garbage only %ld, "
         "reached %ld (modem delivered %ld), modem/tool mismatch %ld, reads over cap %ld, controls %ld\n",
         chan_name, x, seed, g_type_ctl == 2 ? "poll" : g_type_ctl ? "ctl" : "data", K, trials, snr_sum / trials, n_noacq, n_garb, n_reach,
         n_modem, n_mismatch, n_over, n_ctrl);
  printf("OSD runs %ld (%.1f ms mean), enumerated %ld (%.1f ms mean)\n", osd_runs, osd_runs ? 1e3 * osd_cpu / osd_runs : 0.0,
         osd_enum, osd_enum ? 1e3 * osd_enum_cpu / osd_enum : 0.0);
  for (int s = 0; s < nsch; s++)
    printf("  %-22s ok %4ld/%ld (%.1f%%)  false reach %ld garbage %ld ctrl %ld/%ld  cpu %.2f ms\n", sch[s].name,
           ok_reach[s], n_reach, n_reach ? 100.0 * ok_reach[s] / n_reach : 0.0, fa_reach[s], fa_garb[s], fa_ctrl[s],
           n_ctrl, n_reach ? 1e3 * cpu_reach[s] / n_reach : 0.0);
  if (ch) chanutil_close(ch);
  be->close(tx);
  free(pre); free(dat); free(pst); free(frame); free(caps);
  (void)zero_noise;
  return 0;
}

int main(int argc, char **argv) {
  setup_code();
  if (argc >= 2 && !strcmp(argv[1], "selftest")) return selftest();
  if (argc == 8 && !strcmp(argv[1], "run")) {
    g_type_ctl = !strcmp(argv[6], "ctl") ? 1 : !strcmp(argv[6], "poll") ? 2 : 0;
    if (g_type_ctl && K != 800) { fprintf(stderr, "ctl frames are on the floor's code (K 800)\n"); return 2; }
    return run(argv[2], atof(argv[3]), atoi(argv[4]), strtoull(argv[5], NULL, 10), argv[7]);
  }
  fprintf(stderr, "usage: %s selftest | run CHAN X TRIALS SEED data|ctl OUT.tsv\n", argv[0]);
  return 2;
}
