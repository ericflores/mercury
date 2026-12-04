/*
  FILE...: ldpc_scalar3.c

  A second plain C sum-product kernel for CPUs without SIMD, the variant
  "scalar3" (docs/LDPC-SIMD-FINDINGS.md, "Two designs joined").  It joins the
  two designs that were tried:
    - one 4-byte word per edge, in check order, that each pass overwrites in
      place (a variable's messages, sign in the sign bit, then the checks'
      replies): the variable pass writes the words it has just read, and the
      working set is half of ldpc_scalar2.c's;
    - phi0 from a table of 1.7 kB keyed by the bit pattern of the float
      argument itself: no float-to-integer conversion and no count of
      leading zeros.  Its claims are checked against phi0() when the kernel
      is built, and it was compared with phi0() on every non-negative float
      below 32768 (1,191,182,336 inputs, 0 differ);
    - from ldpc_scalar2.c: checks and variables grouped by degree with one
      unrolled loop a degree, data and parity variables apart, and the
      outputs written once at the end.
  The order of every float operation is ldpc_flat.c's: the same results bit
  for bit (tests/modem/test_ldpc_flat.c).  Built with -ffp-contract=off.
  Asked for by name; the automatic choice does not take it yet (not measured
  on a CPU without SIMD).

  Copyright (C) 2026 Rhizomatica
  SPDX-License-Identifier: GPL-3.0-or-later
*/
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "ldpc_simd.h"
#include "phi0.h"

#define S3_SIGN 0x80000000u
#define S3_ONE 0x3f800000u  /* 1.0 */
#define S3_TINY 0x38800000u /* 2^-14: below it (int32)(x * 65536) < 4 */
#define S3_16 0x41800000u   /* 16.0 */
#define S3_32K 0x47000000u  /* 32768.0: from here phi0() itself answers */
#define S3_SMALL (14 * 4)   /* 4 bins a binary exponent, 2^-14 .. 1 */
#define S3_LARGE (4 * 64)   /* 64 bins a binary exponent, 1 .. 16 */

static inline uint32_t s3_bits(float f) {
  uint32_t u;
  memcpy(&u, &f, sizeof u);
  return u;
}
static inline float s3_float(uint32_t u) {
  float f;
  memcpy(&f, &u, sizeof f);
  return f;
}

struct s3_step {
  uint32_t cut;  /* the first bit pattern of the bin that gives v[1] */
  uint32_t v[2]; /* phi0 below the cut and from it, as bit patterns */
};

struct s3_cgroup {
  int deg, count, pos;
};
struct s3_vgroup {
  int deg, is_data, count, qbase, ibase;
};
struct s3_vslot {
  float inp, post;
};

struct ldpc_scalar3 {
  struct ldpc_cw *cw; /* the codeword test on vq[] */
  int N, M, K, E;
  int ncg, nvg;
  struct s3_cgroup *cg;
  struct s3_vgroup *vg;
  int *vperm;   /* N: permuted position -> variable */
  int *vdeg;    /* N: degree of the variable at each permuted position */
  int *gidx;    /* E: message position of each variable's k-th edge */
  uint32_t *msg; /* E: variable messages (sign bit + phi magnitude), then check replies */
  struct s3_vslot *vq;
  uint32_t ten;                         /* phi0 below 2^-14 */
  struct s3_step small[S3_SMALL + 1];   /* [0]: everything below 2^-14 */
  uint32_t large[S3_LARGE + 1];         /* [S3_LARGE]: 16 and over, 0.0 */
};

/* Builds the table from phi0() and checks every claim it rests on at the
 * edges of each bin; phi0 does not rise with its argument, so equal ends mean
 * a constant bin.  Returns 0 when a claim does not hold (the caller then has
 * no kernel and the reference loop runs). */
static int s3_build_table(struct ldpc_scalar3 *s) {
  s->ten = s3_bits(phi0(s3_float(S3_TINY - 1)));
  if (s3_bits(phi0(0.0f)) != s->ten || s3_bits(phi0(s3_float(1))) != s->ten) return 0;
  s->small[0].cut = 0xffffffffu;
  s->small[0].v[0] = s->small[0].v[1] = s->ten;
  for (unsigned i = 0; i < S3_SMALL; i++) {
    uint32_t first = S3_TINY + ((uint32_t)i << 21), last = first + (1u << 21) - 1;
    struct s3_step *r = &s->small[i + 1];
    uint32_t a = s3_bits(phi0(s3_float(first))), b = s3_bits(phi0(s3_float(last)));
    r->v[0] = a;
    r->v[1] = b;
    r->cut = 0xffffffffu;
    if (a != b) {
      uint32_t l = first, h = last;
      while (h - l > 1) {
        uint32_t mid = l + (h - l) / 2;
        if (s3_bits(phi0(s3_float(mid))) == a)
          l = mid;
        else
          h = mid;
      }
      if (s3_bits(phi0(s3_float(h))) != b) return 0; /* two steps in one bin */
      r->cut = h;
    }
  }
  for (unsigned i = 0; i < S3_LARGE; i++) {
    uint32_t first = S3_ONE + ((uint32_t)i << 17), last = first + (1u << 17) - 1;
    s->large[i] = s3_bits(phi0(s3_float(first)));
    if (s3_bits(phi0(s3_float(last))) != s->large[i]) return 0;
  }
  s->large[S3_LARGE] = s3_bits(phi0(16.0f));
  if (s->large[S3_LARGE] != 0 || s3_bits(phi0(s3_float(S3_32K - 1))) != 0) return 0;
  return 1;
}

/* phi0(f) as a bit pattern, f not negative (the callers pass magnitudes and
 * differences that cannot be negative; a NaN with its sign bit set, like any
 * value from 32768 up, goes to phi0() itself, which answers as the platform's
 * float-to-integer conversion does). */
static inline uint32_t s3_phi(const struct ldpc_scalar3 *restrict s, float f) {
  uint32_t u = s3_bits(f);
#ifdef S3_BRANCHLESS
  if (__builtin_expect(u >= S3_32K, 0)) return s3_bits(phi0(f));
  uint32_t us = u < S3_TINY - (1u << 21) ? S3_TINY - (1u << 21) : u;
  uint32_t is = (us - (S3_TINY - (1u << 21))) >> 21;
  if (is > S3_SMALL) is = S3_SMALL;
  uint32_t ul = u < S3_ONE ? S3_ONE : u;
  uint32_t il = (ul - S3_ONE) >> 17;
  if (il > S3_LARGE) il = S3_LARGE;
  const struct s3_step *r = &s->small[is];
  uint32_t vs = r->v[u >= r->cut];
  uint32_t vl = s->large[il];
  return u < S3_ONE ? vs : vl;
#else
  if (u < S3_ONE) {
    if (u < S3_TINY) return s->ten;
    const struct s3_step *r = &s->small[((u - S3_TINY) >> 21) + 1];
    return r->v[u >= r->cut];
  }
  if (u < S3_16) return s->large[(u - S3_ONE) >> 17];
  if (u < S3_32K) return 0;
  return s3_bits(phi0(f));
#endif
}

void ldpc_scalar3_destroy(struct ldpc_scalar3 *s) {
  if (!s) return;
  ldpc_cw_destroy(s->cw);
  free(s->cg);
  free(s->vg);
  free(s->vperm);
  free(s->vdeg);
  free(s->gidx);
  free(s->msg);
  free(s->vq);
  free(s);
}

struct ldpc_scalar3 *ldpc_scalar3_create(const struct ldpc_graph *g) {
  if (!g || g->N <= 0 || g->M <= 0 || g->M > g->N || g->E <= 0) return NULL;
  const int N = g->N, M = g->M, E = g->E, K = N - M;
  if (g->cstart[0] != 0 || g->cstart[M] != E || g->vstart[0] != 0 || g->vstart[N] != E) return NULL;
  int maxc = 0, maxv = 0;
  for (int j = 0; j < M; j++) {
    int d = g->cstart[j + 1] - g->cstart[j];
    if (d < 1) return NULL; /* the reference loop's reading of an empty check is not reproduced */
    if (d > maxc) maxc = d;
  }
  for (int i = 0; i < N; i++) {
    int d = g->vstart[i + 1] - g->vstart[i];
    if (d < 0) return NULL;
    if (d > maxv) maxv = d;
  }
  for (int k = 0; k < E; k++)
    if (g->vedge[k] < 0 || g->vedge[k] >= E) return NULL;

  struct ldpc_scalar3 *s = calloc(1, sizeof(*s));
  if (!s) return NULL;
  s->N = N, s->M = M, s->K = K, s->E = E;
  int *ccnt = calloc((size_t)maxc + 1, sizeof(int)), *cgi = calloc((size_t)maxc + 1, sizeof(int));
  int *cnext = calloc((size_t)maxc + 1, sizeof(int));
  int *vcnt = calloc(2 * ((size_t)maxv + 1), sizeof(int)), *vgi = calloc(2 * ((size_t)maxv + 1), sizeof(int));
  int *vnext = calloc(2 * ((size_t)maxv + 1), sizeof(int));
  int *cpos = malloc(sizeof(int) * (size_t)E);
  s->vperm = malloc(sizeof(int) * (size_t)N);
  s->vdeg = malloc(sizeof(int) * (size_t)N);
  s->gidx = malloc(sizeof(int) * (size_t)E);
  s->msg = malloc(sizeof(uint32_t) * (size_t)E);
  s->vq = malloc(sizeof(struct s3_vslot) * (size_t)N);
  int ok = ccnt && cgi && cnext && vcnt && vgi && vnext && cpos && s->vperm && s->vdeg && s->gidx && s->msg && s->vq;
  if (ok) ok = s3_build_table(s);
  if (ok) {
    for (int j = 0; j < M; j++) ccnt[g->cstart[j + 1] - g->cstart[j]]++;
    for (int d = 1; d <= maxc; d++) s->ncg += ccnt[d] > 0;
    /* data variables first, then parity; each by degree */
    for (int i = 0; i < N; i++) vcnt[(i < K ? 0 : maxv + 1) + g->vstart[i + 1] - g->vstart[i]]++;
    for (int x = 0; x < 2 * (maxv + 1); x++) s->nvg += vcnt[x] > 0;
    s->cg = calloc((size_t)s->ncg, sizeof(*s->cg));
    s->vg = calloc((size_t)s->nvg, sizeof(*s->vg));
    ok = s->cg && s->vg;
  }
  if (ok) {
    int gi = 0, pos = 0;
    for (int d = 1; d <= maxc; d++) {
      if (!ccnt[d]) continue;
      cgi[d] = gi;
      s->cg[gi].deg = d, s->cg[gi].count = ccnt[d], s->cg[gi].pos = pos;
      pos += ccnt[d] * d;
      gi++;
    }
    for (int j = 0; j < M; j++) {
      int d = g->cstart[j + 1] - g->cstart[j];
      int p = s->cg[cgi[d]].pos + cnext[d]++ * d;
      for (int t = 0; t < d; t++) cpos[g->cstart[j] + t] = p + t;
    }
    gi = 0;
    int qb = 0, ib = 0;
    for (int x = 0; x < 2 * (maxv + 1); x++) {
      if (!vcnt[x]) continue;
      int d = x % (maxv + 1);
      vgi[x] = gi;
      s->vg[gi].deg = d, s->vg[gi].is_data = x <= maxv, s->vg[gi].count = vcnt[x];
      s->vg[gi].qbase = qb, s->vg[gi].ibase = ib;
      qb += vcnt[x];
      ib += vcnt[x] * d;
      gi++;
    }
    for (int i = 0; i < N; i++) {
      int d = g->vstart[i + 1] - g->vstart[i];
      int x = (i < K ? 0 : maxv + 1) + d;
      const struct s3_vgroup *gr = &s->vg[vgi[x]];
      int n = vnext[x]++;
      s->vperm[gr->qbase + n] = i;
      s->vdeg[gr->qbase + n] = d;
      for (int k = 0; k < d; k++) s->gidx[gr->ibase + n * d + k] = cpos[g->vedge[g->vstart[i] + k]];
    }
  }
  free(ccnt), free(cgi), free(cnext), free(vcnt), free(vgi), free(vnext), free(cpos);
  if (ok) {
    s->cw = ldpc_cw_create(g, s->vperm, N);
    ok = s->cw != NULL;
  }
  if (!ok) {
    ldpc_scalar3_destroy(s);
    return NULL;
  }
  return s;
}

/* A check: the magnitudes summed left to right, the signs XORed, then each
 * edge's word replaced by the reply to it. */
#define CL0                          \
  uint32_t u0 = ep[0];               \
  float m0 = fabsf(s3_float(u0));    \
  float sum = m0;                    \
  uint32_t par = u0
#define CL(T)                        \
  uint32_t u##T = ep[T];             \
  float m##T = fabsf(s3_float(u##T)); \
  sum += m##T;                       \
  par ^= u##T
#define CS(T) ep[T] = s3_phi(s, sum - m##T) ^ ((par ^ u##T) & S3_SIGN)
#define CEND ssum += (int)(~par >> 31)
#define CLOOP(D, LOADS, STORES)               \
  case D:                                     \
    for (int n = 0; n < cnt; n++, ep += D) {  \
      LOADS;                                  \
      CEND;                                   \
      STORES;                                 \
    }                                         \
    break

static int s3_checks(const struct ldpc_scalar3 *restrict s, uint32_t *restrict msg) {
  int ssum = 0;
  for (int gi = 0; gi < s->ncg; gi++) {
    const int d = s->cg[gi].deg, cnt = s->cg[gi].count;
    uint32_t *ep = msg + s->cg[gi].pos;
    switch (d) {
      CLOOP(2, CL0; CL(1), CS(0); CS(1));
      CLOOP(3, CL0; CL(1); CL(2), CS(0); CS(1); CS(2));
      CLOOP(4, CL0; CL(1); CL(2); CL(3), CS(0); CS(1); CS(2); CS(3));
      CLOOP(5, CL0; CL(1); CL(2); CL(3); CL(4), CS(0); CS(1); CS(2); CS(3); CS(4));
      CLOOP(6, CL0; CL(1); CL(2); CL(3); CL(4); CL(5), CS(0); CS(1); CS(2); CS(3); CS(4); CS(5));
      CLOOP(7, CL0; CL(1); CL(2); CL(3); CL(4); CL(5); CL(6), CS(0); CS(1); CS(2); CS(3); CS(4); CS(5); CS(6));
      CLOOP(8, CL0; CL(1); CL(2); CL(3); CL(4); CL(5); CL(6); CL(7),
            CS(0); CS(1); CS(2); CS(3); CS(4); CS(5); CS(6); CS(7));
      CLOOP(9, CL0; CL(1); CL(2); CL(3); CL(4); CL(5); CL(6); CL(7); CL(8),
            CS(0); CS(1); CS(2); CS(3); CS(4); CS(5); CS(6); CS(7); CS(8));
      CLOOP(10, CL0; CL(1); CL(2); CL(3); CL(4); CL(5); CL(6); CL(7); CL(8); CL(9),
            CS(0); CS(1); CS(2); CS(3); CS(4); CS(5); CS(6); CS(7); CS(8); CS(9));
      CLOOP(11, CL0; CL(1); CL(2); CL(3); CL(4); CL(5); CL(6); CL(7); CL(8); CL(9); CL(10),
            CS(0); CS(1); CS(2); CS(3); CS(4); CS(5); CS(6); CS(7); CS(8); CS(9); CS(10));
      CLOOP(12, CL0; CL(1); CL(2); CL(3); CL(4); CL(5); CL(6); CL(7); CL(8); CL(9); CL(10); CL(11),
            CS(0); CS(1); CS(2); CS(3); CS(4); CS(5); CS(6); CS(7); CS(8); CS(9); CS(10); CS(11));
      default:
        for (int n = 0; n < cnt; n++, ep += d) {
          uint32_t par = ep[0];
          float sum = fabsf(s3_float(par));
          for (int t = 1; t < d; t++) {
            sum += fabsf(s3_float(ep[t]));
            par ^= ep[t];
          }
          CEND;
          for (int t = 0; t < d; t++) {
            uint32_t u = ep[t];
            ep[t] = s3_phi(s, sum - fabsf(s3_float(u))) ^ ((par ^ u) & S3_SIGN);
          }
        }
        break;
    }
  }
  return ssum;
}

/* A variable: the input plus its replies in edge order, then each reply's
 * word replaced by the message back.  Zero and unordered give sign 1, as
 * the reference's "temp_sum > 0 ? 0 : 1". */
#define VL(T)                    \
  const int i##T = ix[T];        \
  const float c##T = s3_float(msg[i##T]); \
  Q += c##T
#define VS(T)                                                        \
  do {                                                               \
    float t_ = Q - c##T;                                             \
    msg[i##T] = s3_phi(s, fabsf(t_)) | (t_ > 0.0f ? 0u : S3_SIGN);   \
  } while (0)
#define VLOOP(D, LOADS, STORES)                        \
  case D:                                              \
    for (int n = 0; n < cnt; n++, ix += D) {           \
      float Q = vqp[n].inp;                            \
      LOADS;                                           \
      vqp[n].post = Q;                                 \
      neg |= Q < 0.0f;                                 \
      STORES;                                          \
    }                                                  \
    break

static int s3_vars(const struct ldpc_scalar3 *restrict s, uint32_t *restrict msg) {
  int bitErrors = 0;
  for (int gi = 0; gi < s->nvg; gi++) {
    const int d = s->vg[gi].deg, cnt = s->vg[gi].count;
    struct s3_vslot *vqp = s->vq + s->vg[gi].qbase;
    const int *ix = s->gidx + s->vg[gi].ibase;
    int neg = 0;
    switch (d) {
      VLOOP(1, VL(0), VS(0));
      VLOOP(2, VL(0); VL(1), VS(0); VS(1));
      VLOOP(3, VL(0); VL(1); VL(2), VS(0); VS(1); VS(2));
      VLOOP(4, VL(0); VL(1); VL(2); VL(3), VS(0); VS(1); VS(2); VS(3));
      VLOOP(5, VL(0); VL(1); VL(2); VL(3); VL(4), VS(0); VS(1); VS(2); VS(3); VS(4));
      VLOOP(6, VL(0); VL(1); VL(2); VL(3); VL(4); VL(5), VS(0); VS(1); VS(2); VS(3); VS(4); VS(5));
      VLOOP(7, VL(0); VL(1); VL(2); VL(3); VL(4); VL(5); VL(6), VS(0); VS(1); VS(2); VS(3); VS(4); VS(5); VS(6));
      VLOOP(8, VL(0); VL(1); VL(2); VL(3); VL(4); VL(5); VL(6); VL(7),
            VS(0); VS(1); VS(2); VS(3); VS(4); VS(5); VS(6); VS(7));
      default:
        for (int n = 0; n < cnt; n++, ix += d) {
          float Q = vqp[n].inp;
          for (int k = 0; k < d; k++) Q += s3_float(msg[ix[k]]);
          vqp[n].post = Q;
          neg |= Q < 0.0f;
          for (int k = 0; k < d; k++) {
            float t_ = Q - s3_float(msg[ix[k]]);
            msg[ix[k]] = s3_phi(s, fabsf(t_)) | (t_ > 0.0f ? 0u : S3_SIGN);
          }
        }
        break;
    }
    if (s->vg[gi].is_data) bitErrors |= neg;
  }
  return bitErrors;
}

int ldpc_scalar3_decode(struct ldpc_scalar3 *s, const struct LDPC *ldpc, uint8_t out_char[],
                        const float input[], int *parityCheckCount, float *posterior) {
  const int N = s->N, M = s->M;
  const int max_iter = ldpc->max_iter;
  const int early_stop = ldpc->early_stop && ldpc->early_stop_code;
  uint32_t *restrict msg = s->msg;
  int stall_min = 0, stall_iters = 0;
  float stall_frac = 0.0f;
  if (early_stop) ldpc_simd_stall_params(&stall_min, &stall_iters, &stall_frac);

  const int *ix = s->gidx;
  for (int p = 0; p < N; p++) {
    float x = input[s->vperm[p]];
    s->vq[p].inp = x;
    float mag = (float)fabs(x);
    uint32_t w = (ldpc->dec_type == 1 ? s3_bits(mag) : s3_phi(s, mag)) | (x < 0.0f ? S3_SIGN : 0u);
    for (int k = 0; k < s->vdeg[p]; k++) msg[*ix++] = w;
  }
  memset(out_char, 0, (size_t)N);

  int best_ssum = -1, best_iter = 0, result = max_iter, ran = 0;
  for (int iter = 0; iter < max_iter; iter++) {
    ran = 1;
    int ssum = s3_checks(s, msg);
    int bitErrors = s3_vars(s, msg);
    if (bitErrors == 0) {
      result = iter + 1;
      break;
    }
    *parityCheckCount = ssum;
    if (ssum == M) {
      result = iter + 1;
      break;
    }
    /* the stock decoder's second stop: the decisions are a codeword */
    if (ldpc_cw_q(s->cw, &s->vq[0].post, sizeof(s->vq[0]))) {
      *parityCheckCount = M;
      result = iter + 1;
      break;
    }
    if (early_stop) {
      if (ssum > best_ssum) {
        best_ssum = ssum;
        best_iter = iter;
      }
      if (iter + 1 >= stall_min && iter - best_iter >= stall_iters && (float)best_ssum < stall_frac * (float)M) {
        result = iter + 1;
        break;
      }
    }
  }
  if (ran) {
    for (int p = 0; p < N; p++) {
      const int i = s->vperm[p];
      const float Q = s->vq[p].post;
      out_char[i] = Q < 0.0f;
      if (posterior) posterior[i] = Q;
    }
  }
  return result;
}
