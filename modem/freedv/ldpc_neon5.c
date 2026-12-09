/*
  FILE...: ldpc_neon5.c

  A NEON kernel of the flat LDPC decoder written to the same specification as
  ldpc_neon3.c by another outside author, and taken as it was received but
  for the test hook before the #else (docs/LDPC-SIMD-FINDINGS.md, "NEON,
  second round").  Its ideas:

  - phi0() from ldpc_scalar3.c's tables keyed by the float's own bits (no
    conversion): one lane load per edge when all four arguments of a vector
    are 1.0 or more, which is tested with a branch per vector; otherwise the
    four 16-byte step records are loaded and transposed;
  - phi0 where the value is made (no pass of its own), one float per edge
    overwritten in place, gathers and scatters by lane loads and stores;
  - its own layout, the data bits' variables apart from the parity bits', and
    a straight-line loop for check degrees 2 to 12 and variable degrees 1 to 8.

  The results are bit-identical to the stock decoder's
  (tests/modem/test_ldpc_flat.c).

  Copyright (C) 2026 Rhizomatica
  SPDX-License-Identifier: LGPL-2.1-or-later
*/
#include "ldpc_simd.h"
#include "phi0.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#if defined(__ARM_NEON) || defined(__aarch64__)
#include <arm_neon.h>

#define N5_W 4
#define N5_ALIGN 64

#define N5_SIGN 0x80000000u
#define N5_ONE  0x3f800000u /* 1.0f */
#define N5_TINY 0x38800000u /* 2^-14: below this (int32)(x * 65536) < 4 */
#define N5_16   0x41800000u /* 16.0f */
#define N5_32K  0x47000000u /* 32768.0f: >= 32768 or NaN goes to phi0() */
#define N5_SMALL (14 * 4)   /* 56 bins in [2^-14, 1.0) */
#define N5_LARGE (4 * 64)   /* 256 bins in [1.0, 16.0) */

static inline uint32_t n5_bits(float f) {
  uint32_t u;
  memcpy(&u, &f, sizeof(u));
  return u;
}

static inline float n5_float(uint32_t u) {
  float f;
  memcpy(&f, &u, sizeof(f));
  return f;
}

static void *n5_alloc(size_t align, size_t sz) {
  void *p = NULL;
  if (sz == 0) sz = align;
#ifdef _WIN32
  p = _aligned_malloc(sz, align);
#else
  if (posix_memalign(&p, align, sz) != 0) p = NULL;
#endif
  return p;
}

static void n5_free(void *p) {
#ifdef _WIN32
  _aligned_free(p);
#else
  free(p);
#endif
}

/* 16-byte aligned step record so index scaling is (idx << 4), no multiply */
struct n5_step {
  uint32_t cut;
  uint32_t v0;
  uint32_t v1;
  uint32_t pad;
};

struct n5_cgroup {
  int deg;
  int nvec;
  int pos;            /* offset in msg (multiple of 4) */
  uint32_t last_mask[4]; /* 0xffffffffu for real lanes in last vector, else 0 */
};

struct n5_vgroup {
  int deg;
  int is_data;
  int nvec;
  int qbase;          /* offset in inp / post (multiple of 4) */
  int ibase;          /* offset in gidx (multiple of 4) */
  uint32_t last_mask[4]; /* 0xffffffffu for real data lanes in last vector */
};

struct ldpc_neon5 {
  struct ldpc_cw *cw; /* the codeword test on post[] */
  int N, M, K, E;
  int Ecp;            /* padded message slots; dummy slot is at Ecp */
  int P;              /* padded variable slots */
  int ncg, nvg;
  struct n5_cgroup *cg;
  struct n5_vgroup *vg;
  int *vperm;         /* P: original variable index, -1 for padding */
  int *vstart;        /* N + 1: copy of graph vstart */
  int *vcp;           /* E: position in msg for initial fill */
  int *gidx;          /* variable gather/scatter indices into msg */
  float *msg;         /* Ecp + 4: in-place messages (aligned) */
  float *inp;         /* P: permuted channel LLRs (aligned) */
  float *post;        /* P: permuted posteriors (aligned) */
  void *mem;          /* single aligned allocation for workspace */

  /* Exact float-bit phi0 lookup tables */
  uint32_t ten;
  struct n5_step small[N5_SMALL + 1];
  uint32_t large[N5_LARGE + 1];
};

/* Build and self-verify the float-bit phi0 table against phi0() */
static int n5_build_table(struct ldpc_neon5 *s) {
  s->ten = n5_bits(phi0(n5_float(N5_TINY - 1)));
  if (n5_bits(phi0(0.0f)) != s->ten || n5_bits(phi0(n5_float(1))) != s->ten) return 0;

  s->small[0].cut = 0xffffffffu;
  s->small[0].v0 = s->ten;
  s->small[0].v1 = s->ten;
  s->small[0].pad = 0;

  for (unsigned i = 0; i < N5_SMALL; i++) {
    uint32_t first = N5_TINY + (i << 21);
    uint32_t last = first + (1u << 21) - 1u;
    struct n5_step *r = &s->small[i + 1];
    uint32_t a = n5_bits(phi0(n5_float(first)));
    uint32_t b = n5_bits(phi0(n5_float(last)));
    r->v0 = a;
    r->v1 = b;
    r->cut = 0xffffffffu;
    r->pad = 0;
    if (a != b) {
      uint32_t l = first, h = last;
      while (h - l > 1u) {
        uint32_t mid = l + ((h - l) >> 1);
        if (n5_bits(phi0(n5_float(mid))) == a)
          l = mid;
        else
          h = mid;
      }
      if (n5_bits(phi0(n5_float(h))) != b) return 0;
      r->cut = h;
    }
  }

  for (unsigned i = 0; i < N5_LARGE; i++) {
    uint32_t first = N5_ONE + (i << 17);
    uint32_t last = first + (1u << 17) - 1u;
    uint32_t val = n5_bits(phi0(n5_float(first)));
    if (n5_bits(phi0(n5_float(last))) != val) return 0;
    s->large[i] = val;
  }
  s->large[N5_LARGE] = n5_bits(phi0(16.0f));
  if (s->large[N5_LARGE] != 0u || n5_bits(phi0(n5_float(N5_32K - 1u))) != 0u) return 0;
  return 1;
}

static inline uint32_t n5_phi_scalar(const struct ldpc_neon5 *restrict s, uint32_t u) {
  if (u < N5_ONE) {
    if (u < N5_TINY) return s->ten;
    const struct n5_step *r = &s->small[((u - N5_TINY) >> 21) + 1u];
    return (u >= r->cut) ? r->v1 : r->v0;
  }
  if (u < N5_16) return s->large[(u - N5_ONE) >> 17];
  if (u < N5_32K) return 0u;
  return n5_bits(phi0(n5_float(u)));
}

static inline uint32_t n5_reduce_add_u32(uint32x4_t v) {
#ifdef __aarch64__
  return vaddvq_u32(v);
#else
  uint32x2_t s = vadd_u32(vget_low_u32(v), vget_high_u32(v));
  s = vpadd_u32(s, s);
  return vget_lane_u32(s, 0);
#endif
}

static inline uint32_t n5_any_nonzero_u32(uint32x4_t v) {
#ifdef __aarch64__
  return vmaxvq_u32(v);
#else
  uint32x2_t m = vorr_u32(vget_low_u32(v), vget_high_u32(v));
  m = vpmax_u32(m, m);
  return vget_lane_u32(m, 0);
#endif
}

/* Direct lane-load gather: avoids narrow-store to wide-load forwarding stalls */
static inline float32x4_t n5_gather(const float *restrict base, const int *restrict ix) {
  float32x4_t v = vld1q_dup_f32(base + ix[0]);
  v = vld1q_lane_f32(base + ix[1], v, 1);
  v = vld1q_lane_f32(base + ix[2], v, 2);
  v = vld1q_lane_f32(base + ix[3], v, 3);
  return v;
}

/* Direct lane-store scatter */
static inline void n5_scatter(float *restrict base, const int *restrict ix, float32x4_t v) {
  vst1q_lane_f32(base + ix[0], v, 0);
  vst1q_lane_f32(base + ix[1], v, 1);
  vst1q_lane_f32(base + ix[2], v, 2);
  vst1q_lane_f32(base + ix[3], v, 3);
}

/*
 * Exact vector phi0 for non-negative float inputs (|x| or sum - |x|; note NaN
 * with sign bit cleared has u >= 0x7fc00000 >= N5_32K, and if sum - |x| is -0.0f
 * we clear the sign bit before calling, or note check pass passes sum - |x| >= 0
 * except when NaN or +inf - +inf = NaN; -0.0f cannot arise from x - x in
 * round-to-nearest-even, and variable pass passes vbicq_u32(..., SIGN)).
 * Just to be completely immune to signed -0.0f or negative NaN in check pass,
 * callers pass magnitudes or we handle negative/huge via slow path!
 * Wait: in check pass, reference does `phi0(phi_sum - vmsg[t])`. What if `vmsg`
 * had `+inf`? Then `phi_sum` is `+inf`, and `phi_sum - vmsg[t]` is `-NaN` (sign bit 1)!
 * With unsigned comparison, `-NaN` has `u >= 0xff800000u >= N5_32K`!
 * What if `vmsg` somehow made `phi_sum - vmsg[t]` negative finite? `vmsg[t] >= 0`
 * and `phi_sum = ((vmsg[0] + vmsg[1]) + ...)`. In IEEE-754, since all `vmsg[t] >= 0`,
 * `phi_sum >= vmsg[t]` ALWAYS holds for finite/inf numbers! Thus `phi_sum - vmsg[t]`
 * is NEVER negative finite (at worst +0.0f, or +-NaN which has `u >= 0x7fc00000 >= N5_32K`).
 * Even if rounding mode were round-toward-minus-infinity (-0.0f, u = 0x80000000 >= N5_32K),
 * `u >= N5_32K` catches it and sends it straight to `phi0()`!
 */
__attribute__((noinline)) static float32x4_t n5_phi0_slow(const struct ldpc_neon5 *restrict s,
                                                          uint32x4_t u) {
  uint32_t r0 = n5_phi_scalar(s, vgetq_lane_u32(u, 0));
  uint32_t r1 = n5_phi_scalar(s, vgetq_lane_u32(u, 1));
  uint32_t r2 = n5_phi_scalar(s, vgetq_lane_u32(u, 2));
  uint32_t r3 = n5_phi_scalar(s, vgetq_lane_u32(u, 3));
  uint32x4_t res = vdupq_n_u32(r0);
  res = vsetq_lane_u32(r1, res, 1);
  res = vsetq_lane_u32(r2, res, 2);
  res = vsetq_lane_u32(r3, res, 3);
  return vreinterpretq_f32_u32(res);
}

static inline float32x4_t n5_phi0_vec(const struct ldpc_neon5 *restrict s, float32x4_t x) {
  uint32x4_t u = vreinterpretq_u32_f32(x);

  /* Rare slow path: any lane >= 32768.0f, NaN, Inf, or negative */
  uint32x4_t huge = vcgeq_u32(u, vdupq_n_u32(N5_32K));
  if (__builtin_expect(n5_any_nonzero_u32(huge) != 0, 0)) {
    return n5_phi0_slow(s, u);
  }

  /* Fast common case check: all 4 lanes >= 1.0f (covers vast majority of edges) */
  uint32x4_t lt_one = vcltq_u32(u, vdupq_n_u32(N5_ONE));
  if (__builtin_expect(n5_any_nonzero_u32(lt_one) == 0, 1)) {
    /* Clamp to N5_16 so [16.0, 32768.0) maps to s->large[N5_LARGE] == 0.0f */
    uint32x4_t uc = vminq_u32(u, vdupq_n_u32(N5_16));
    uint32x4_t idx = vshrq_n_u32(vsubq_u32(uc, vdupq_n_u32(N5_ONE)), 17);
    const uint32_t *base = s->large;
    uint32x4_t res = vld1q_dup_u32(base + vgetq_lane_u32(idx, 0));
    res = vld1q_lane_u32(base + vgetq_lane_u32(idx, 1), res, 1);
    res = vld1q_lane_u32(base + vgetq_lane_u32(idx, 2), res, 2);
    res = vld1q_lane_u32(base + vgetq_lane_u32(idx, 3), res, 3);
    return vreinterpretq_f32_u32(res);
  }

  /* Mixed or all < 1.0f: evaluate per-lane directly into NEON lanes */
  const uint32_t *lbase = s->large;
  const struct n5_step *sbase = s->small;

  /* Compute large indices (clamped to [1.0, 16.0]) and small indices (clamped >= TINY - step) */
  uint32x4_t ul = vminq_u32(vmaxq_u32(u, vdupq_n_u32(N5_ONE)), vdupq_n_u32(N5_16));
  uint32x4_t il = vshrq_n_u32(vsubq_u32(ul, vdupq_n_u32(N5_ONE)), 17);

  uint32x4_t us = vminq_u32(vmaxq_u32(u, vdupq_n_u32(N5_TINY - (1u << 21))),
                            vdupq_n_u32(N5_ONE - 1u));
  uint32x4_t is = vshrq_n_u32(vsubq_u32(us, vdupq_n_u32(N5_TINY - (1u << 21))), 21);

  uint32x4_t vl = vld1q_dup_u32(lbase + vgetq_lane_u32(il, 0));
  vl = vld1q_lane_u32(lbase + vgetq_lane_u32(il, 1), vl, 1);
  vl = vld1q_lane_u32(lbase + vgetq_lane_u32(il, 2), vl, 2);
  vl = vld1q_lane_u32(lbase + vgetq_lane_u32(il, 3), vl, 3);

  /* Load 4 step structs (16B each) and transpose cut, v0, v1 with vuzpq */
  uint32x4_t r0 = vld1q_u32((const uint32_t *)(sbase + vgetq_lane_u32(is, 0)));
  uint32x4_t r1 = vld1q_u32((const uint32_t *)(sbase + vgetq_lane_u32(is, 1)));
  uint32x4_t r2 = vld1q_u32((const uint32_t *)(sbase + vgetq_lane_u32(is, 2)));
  uint32x4_t r3 = vld1q_u32((const uint32_t *)(sbase + vgetq_lane_u32(is, 3)));

  uint32x4x2_t p01 = vuzpq_u32(r0, r1); /* .val[0]={c0,v1_0,c1,v1_1}, .val[1]={v0_0,p,v0_1,p} */
  uint32x4x2_t p23 = vuzpq_u32(r2, r3);
  uint32x4x2_t cuts_v1 = vuzpq_u32(p01.val[0], p23.val[0]); /* .val[0]=cut, .val[1]=v1 */
  uint32x4_t v0 = vuzpq_u32(p01.val[1], p23.val[1]).val[0];

  uint32x4_t ge_cut = vcgeq_u32(u, cuts_v1.val[0]);
  uint32x4_t vs = vbslq_u32(ge_cut, cuts_v1.val[1], v0);
  return vreinterpretq_f32_u32(vbslq_u32(lt_one, vs, vl));
}

void ldpc_neon5_destroy(struct ldpc_neon5 *s) {
  if (!s) return;
  ldpc_cw_destroy(s->cw);
  free(s->cg);
  free(s->vg);
  free(s->vperm);
  free(s->vstart);
  free(s->vcp);
  n5_free(s->gidx);
  n5_free(s->mem);
  free(s);
}

static size_t n5_align_up(size_t n) {
  return (n + (N5_ALIGN - 1u)) & ~(size_t)(N5_ALIGN - 1u);
}

struct ldpc_neon5 *ldpc_neon5_create(const struct ldpc_graph *g) {
  if (!g || g->N <= 0 || g->M <= 0 || g->M > g->N || g->E <= 0) return NULL;
  const int N = g->N, M = g->M, E = g->E, K = N - M;
  if (g->cstart[0] != 0 || g->cstart[M] != E || g->vstart[0] != 0 || g->vstart[N] != E)
    return NULL;

  int maxc = 0, maxv = 0;
  for (int j = 0; j < M; j++) {
    int d = g->cstart[j + 1] - g->cstart[j];
    if (d < 1) return NULL;
    if (d > maxc) maxc = d;
  }
  for (int i = 0; i < N; i++) {
    int d = g->vstart[i + 1] - g->vstart[i];
    if (d < 0) return NULL;
    if (d > maxv) maxv = d;
  }
  for (int k = 0; k < E; k++) {
    if (g->vedge[k] < 0 || g->vedge[k] >= E) return NULL;
  }

  struct ldpc_neon5 *s = calloc(1, sizeof(*s));
  if (!s) return NULL;
  s->N = N;
  s->M = M;
  s->K = K;
  s->E = E;

  if (!n5_build_table(s)) {
    ldpc_neon5_destroy(s);
    return NULL;
  }

  int *ccnt = calloc((size_t)maxc + 1u, sizeof(int));
  int *cgi = calloc((size_t)maxc + 1u, sizeof(int));
  int *cnext = calloc((size_t)maxc + 1u, sizeof(int));
  int *vcnt = calloc(2u * ((size_t)maxv + 1u), sizeof(int));
  int *vgi = calloc(2u * ((size_t)maxv + 1u), sizeof(int));
  int *vnext = calloc(2u * ((size_t)maxv + 1u), sizeof(int));
  int *cpos = malloc(sizeof(int) * (size_t)E);

  if (!ccnt || !cgi || !cnext || !vcnt || !vgi || !vnext || !cpos) goto fail;

  for (int j = 0; j < M; j++) ccnt[g->cstart[j + 1] - g->cstart[j]]++;
  for (int d = 1; d <= maxc; d++) s->ncg += (ccnt[d] > 0);

  /* Separate data bits (< K) and parity bits (>= K), grouped by degree */
  for (int i = 0; i < N; i++) {
    int d = g->vstart[i + 1] - g->vstart[i];
    vcnt[(i < K ? 0 : (maxv + 1)) + d]++;
  }
  for (int x = 0; x < 2 * (maxv + 1); x++) s->nvg += (vcnt[x] > 0);

  s->cg = calloc((size_t)(s->ncg > 0 ? s->ncg : 1), sizeof(*s->cg));
  s->vg = calloc((size_t)(s->nvg > 0 ? s->nvg : 1), sizeof(*s->vg));
  s->vstart = malloc(sizeof(int) * ((size_t)N + 1u));
  s->vcp = malloc(sizeof(int) * (size_t)E);
  if (!s->cg || !s->vg || !s->vstart || !s->vcp) goto fail;
  memcpy(s->vstart, g->vstart, sizeof(int) * ((size_t)N + 1u));

  /* Layout check groups */
  int gi = 0, pos = 0;
  for (int d = 1; d <= maxc; d++) {
    if (!ccnt[d]) continue;
    cgi[d] = gi;
    struct n5_cgroup *gr = &s->cg[gi++];
    gr->deg = d;
    gr->nvec = (ccnt[d] + N5_W - 1) / N5_W;
    int nlast = ccnt[d] - (gr->nvec - 1) * N5_W;
    for (int l = 0; l < N5_W; l++) gr->last_mask[l] = (l < nlast) ? 0xffffffffu : 0u;
    gr->pos = pos;
    pos += gr->nvec * d * N5_W;
  }
  s->Ecp = pos;

  for (int j = 0; j < M; j++) {
    int d = g->cstart[j + 1] - g->cstart[j];
    const struct n5_cgroup *gr = &s->cg[cgi[d]];
    int n = cnext[d]++;
    int v = n / N5_W, l = n % N5_W;
    for (int t = 0; t < d; t++) {
      cpos[g->cstart[j] + t] = gr->pos + (v * d + t) * N5_W + l;
    }
  }

  /* Layout variable groups */
  gi = 0;
  int qb = 0, ib = 0;
  for (int x = 0; x < 2 * (maxv + 1); x++) {
    if (!vcnt[x]) continue;
    int d = x % (maxv + 1);
    int is_data = (x <= maxv);
    vgi[x] = gi;
    struct n5_vgroup *gr = &s->vg[gi++];
    gr->deg = d;
    gr->is_data = is_data;
    gr->nvec = (vcnt[x] + N5_W - 1) / N5_W;
    int nlast = vcnt[x] - (gr->nvec - 1) * N5_W;
    for (int l = 0; l < N5_W; l++)
      gr->last_mask[l] = (is_data && l < nlast) ? 0xffffffffu : 0u;
    gr->qbase = qb;
    gr->ibase = ib;
    qb += gr->nvec * N5_W;
    ib += gr->nvec * d * N5_W;
  }
  s->P = qb;

  s->vperm = malloc(sizeof(int) * (size_t)(qb > 0 ? qb : 1));
  s->gidx = n5_alloc(N5_ALIGN, n5_align_up(sizeof(int) * (size_t)(ib > 0 ? ib : 1)));
  if (!s->vperm || !s->gidx) goto fail;

  for (int q = 0; q < qb; q++) s->vperm[q] = -1;
  for (int k = 0; k < ib; k++) s->gidx[k] = s->Ecp; /* dummy padding slot */

  for (int i = 0; i < N; i++) {
    int d = g->vstart[i + 1] - g->vstart[i];
    int x = (i < K ? 0 : (maxv + 1)) + d;
    const struct n5_vgroup *gr = &s->vg[vgi[x]];
    int n = vnext[x]++;
    int v = n / N5_W, l = n % N5_W;
    int q = gr->qbase + v * N5_W + l;
    s->vperm[q] = i;
    for (int k = 0; k < d; k++) {
      int ed = g->vedge[g->vstart[i] + k];
      s->gidx[gr->ibase + (v * d + k) * N5_W + l] = cpos[ed];
      s->vcp[g->vstart[i] + k] = cpos[ed];
    }
  }

  size_t sz_msg = n5_align_up(sizeof(float) * ((size_t)s->Ecp + 4u));
  size_t sz_q = n5_align_up(sizeof(float) * (size_t)(s->P > 0 ? s->P : 4));
  size_t total = sz_msg + 2u * sz_q;
  s->mem = n5_alloc(N5_ALIGN, total);
  if (!s->mem) goto fail;
  memset(s->mem, 0, total);

  char *ptr = (char *)s->mem;
  s->msg = (float *)ptr;
  ptr += sz_msg;
  s->inp = (float *)ptr;
  ptr += sz_q;
  s->post = (float *)ptr;

  free(ccnt);
  free(cgi);
  free(cnext);
  free(vcnt);
  free(vgi);
  free(vnext);
  free(cpos);
  s->cw = ldpc_cw_create(g, s->vperm, s->P);
  if (!s->cw) {
    ldpc_neon5_destroy(s);
    return NULL;
  }
  return s;

fail:
  free(ccnt);
  free(cgi);
  free(cnext);
  free(vcnt);
  free(vgi);
  free(vnext);
  free(cpos);
  ldpc_neon5_destroy(s);
  return NULL;
}

/*
 * Check node pass: degree-specialised macros.
 * Keeps all d edge vectors in registers, accumulates left-to-right magnitudes
 * and sign XOR, and writes replies in-place to msg[].
 */
#define N5_CL0                                    \
  float32x4_t x0 = vld1q_f32(ep + 0 * N5_W);      \
  uint32x4_t par = vreinterpretq_u32_f32(x0);     \
  float32x4_t m0 = vreinterpretq_f32_u32(vbicq_u32(par, SIGN)); \
  float32x4_t sum = m0

#define N5_CL(T)                                  \
  float32x4_t x##T = vld1q_f32(ep + (T) * N5_W);  \
  uint32x4_t u##T = vreinterpretq_u32_f32(x##T);  \
  par = veorq_u32(par, u##T);                     \
  float32x4_t m##T = vreinterpretq_f32_u32(vbicq_u32(u##T, SIGN)); \
  sum = vaddq_f32(sum, m##T)

#define N5_CS0                                    \
  do {                                            \
    float32x4_t ph = n5_phi0_vec(s, vsubq_f32(sum, m0)); \
    uint32x4_t sgn = vandq_u32(veorq_u32(par, vreinterpretq_u32_f32(x0)), SIGN); \
    vst1q_f32(ep + 0 * N5_W, vreinterpretq_f32_u32(veorq_u32(vreinterpretq_u32_f32(ph), sgn))); \
  } while (0)

#define N5_CS(T)                                  \
  do {                                            \
    float32x4_t ph = n5_phi0_vec(s, vsubq_f32(sum, m##T)); \
    uint32x4_t sgn = vandq_u32(veorq_u32(par, u##T), SIGN); \
    vst1q_f32(ep + (T) * N5_W, vreinterpretq_f32_u32(veorq_u32(vreinterpretq_u32_f32(ph), sgn))); \
  } while (0)

#define N5_CACC_FULL  vacc = vaddq_u32(vacc, vshrq_n_u32(vmvnq_u32(par), 31))
#define N5_CACC_TAIL  vacc = vaddq_u32(vacc, vandq_u32(vshrq_n_u32(vmvnq_u32(par), 31), lmask))

#define N5_CLOOP(D, LOADS, STORES)                                   \
  case D: {                                                          \
    int v = 0;                                                       \
    for (; v < nvec - 1; v++, ep += (D) * N5_W) {                    \
      __builtin_prefetch(ep + 4 * (D) * N5_W, 1, 1);                 \
      LOADS;                                                         \
      N5_CACC_FULL;                                                  \
      STORES;                                                        \
    }                                                                \
    if (v < nvec) {                                                  \
      LOADS;                                                         \
      N5_CACC_TAIL;                                                  \
      STORES;                                                        \
    }                                                                \
    break;                                                           \
  }

static int n5_checks(const struct ldpc_neon5 *restrict s, float *restrict msg) {
  const uint32x4_t SIGN = vdupq_n_u32(N5_SIGN);
  int ssum = 0;

  for (int gi = 0; gi < s->ncg; gi++) {
    const struct n5_cgroup *gr = &s->cg[gi];
    const int d = gr->deg;
    const int nvec = gr->nvec;
    float *ep = msg + gr->pos;
    const uint32x4_t lmask = vld1q_u32(gr->last_mask);
    uint32x4_t vacc = vdupq_n_u32(0);

    switch (d) {
      case 1: {
        const float32x4_t zph = n5_phi0_vec(s, vdupq_n_f32(0.0f));
        for (int v = 0; v < nvec; v++, ep += N5_W) {
          uint32x4_t par = vreinterpretq_u32_f32(vld1q_f32(ep));
          if (v < nvec - 1)
            N5_CACC_FULL;
          else
            N5_CACC_TAIL;
          vst1q_f32(ep, zph);
        }
        break;
      }
      N5_CLOOP(2, N5_CL0; N5_CL(1), N5_CS0; N5_CS(1))
      N5_CLOOP(3, N5_CL0; N5_CL(1); N5_CL(2), N5_CS0; N5_CS(1); N5_CS(2))
      N5_CLOOP(4, N5_CL0; N5_CL(1); N5_CL(2); N5_CL(3), N5_CS0; N5_CS(1); N5_CS(2); N5_CS(3))
      N5_CLOOP(5, N5_CL0; N5_CL(1); N5_CL(2); N5_CL(3); N5_CL(4),
               N5_CS0; N5_CS(1); N5_CS(2); N5_CS(3); N5_CS(4))
      N5_CLOOP(6, N5_CL0; N5_CL(1); N5_CL(2); N5_CL(3); N5_CL(4); N5_CL(5),
               N5_CS0; N5_CS(1); N5_CS(2); N5_CS(3); N5_CS(4); N5_CS(5))
      N5_CLOOP(7, N5_CL0; N5_CL(1); N5_CL(2); N5_CL(3); N5_CL(4); N5_CL(5); N5_CL(6),
               N5_CS0; N5_CS(1); N5_CS(2); N5_CS(3); N5_CS(4); N5_CS(5); N5_CS(6))
      N5_CLOOP(8, N5_CL0; N5_CL(1); N5_CL(2); N5_CL(3); N5_CL(4); N5_CL(5); N5_CL(6); N5_CL(7),
               N5_CS0; N5_CS(1); N5_CS(2); N5_CS(3); N5_CS(4); N5_CS(5); N5_CS(6); N5_CS(7))
      N5_CLOOP(9, N5_CL0; N5_CL(1); N5_CL(2); N5_CL(3); N5_CL(4); N5_CL(5); N5_CL(6); N5_CL(7);
               N5_CL(8),
               N5_CS0; N5_CS(1); N5_CS(2); N5_CS(3); N5_CS(4); N5_CS(5); N5_CS(6); N5_CS(7);
               N5_CS(8))
      N5_CLOOP(10, N5_CL0; N5_CL(1); N5_CL(2); N5_CL(3); N5_CL(4); N5_CL(5); N5_CL(6); N5_CL(7);
               N5_CL(8); N5_CL(9),
               N5_CS0; N5_CS(1); N5_CS(2); N5_CS(3); N5_CS(4); N5_CS(5); N5_CS(6); N5_CS(7);
               N5_CS(8); N5_CS(9))
      N5_CLOOP(11, N5_CL0; N5_CL(1); N5_CL(2); N5_CL(3); N5_CL(4); N5_CL(5); N5_CL(6); N5_CL(7);
               N5_CL(8); N5_CL(9); N5_CL(10),
               N5_CS0; N5_CS(1); N5_CS(2); N5_CS(3); N5_CS(4); N5_CS(5); N5_CS(6); N5_CS(7);
               N5_CS(8); N5_CS(9); N5_CS(10))
      N5_CLOOP(12, N5_CL0; N5_CL(1); N5_CL(2); N5_CL(3); N5_CL(4); N5_CL(5); N5_CL(6); N5_CL(7);
               N5_CL(8); N5_CL(9); N5_CL(10); N5_CL(11),
               N5_CS0; N5_CS(1); N5_CS(2); N5_CS(3); N5_CS(4); N5_CS(5); N5_CS(6); N5_CS(7);
               N5_CS(8); N5_CS(9); N5_CS(10); N5_CS(11))
      default: {
        for (int v = 0; v < nvec; v++, ep += d * N5_W) {
          float32x4_t x = vld1q_f32(ep);
          uint32x4_t par = vreinterpretq_u32_f32(x);
          float32x4_t sum = vreinterpretq_f32_u32(vbicq_u32(par, SIGN));
          for (int t = 1; t < d; t++) {
            x = vld1q_f32(ep + t * N5_W);
            uint32x4_t u = vreinterpretq_u32_f32(x);
            par = veorq_u32(par, u);
            sum = vaddq_f32(sum, vreinterpretq_f32_u32(vbicq_u32(u, SIGN)));
          }
          if (v < nvec - 1)
            N5_CACC_FULL;
          else
            N5_CACC_TAIL;
          for (int t = 0; t < d; t++) {
            x = vld1q_f32(ep + t * N5_W);
            uint32x4_t u = vreinterpretq_u32_f32(x);
            float32x4_t mag = vreinterpretq_f32_u32(vbicq_u32(u, SIGN));
            float32x4_t ph = n5_phi0_vec(s, vsubq_f32(sum, mag));
            uint32x4_t sgn = vandq_u32(veorq_u32(par, u), SIGN);
            vst1q_f32(ep + t * N5_W,
                      vreinterpretq_f32_u32(veorq_u32(vreinterpretq_u32_f32(ph), sgn)));
          }
        }
        break;
      }
    }
    ssum += (int)n5_reduce_add_u32(vacc);
  }
  return ssum;
}

/*
 * Variable node pass: degree-specialised macros.
 * Gathers check replies into registers c0..c_{d-1}, sums into Q in exact order,
 * stores posterior Q, accumulates data-bit < 0 mask, and scatters new messages
 * back into the exact same msg[] slots (hot in L1 cache).
 */
#define N5_VL(K)                                      \
  float32x4_t c##K = n5_gather(msg, ix + (K) * N5_W); \
  Q = vaddq_f32(Q, c##K)

/* temp_sum > 0 ? 0 : 1  <=>  !(temp_sum > 0.0f) sets sign bit (handles 0 and NaN identically) */
#define N5_VS(K)                                                          \
  do {                                                                    \
    float32x4_t tmp = vsubq_f32(Q, c##K);                                 \
    float32x4_t mag = vreinterpretq_f32_u32(                              \
        vbicq_u32(vreinterpretq_u32_f32(tmp), SIGN));                     \
    float32x4_t ph = n5_phi0_vec(s, mag);                                 \
    uint32x4_t sgn = vbicq_u32(SIGN, vcgtq_f32(tmp, ZERO));               \
    float32x4_t out = vreinterpretq_f32_u32(                              \
        vorrq_u32(vreinterpretq_u32_f32(ph), sgn));                       \
    n5_scatter(msg, ix + (K) * N5_W, out);                                \
  } while (0)

#define N5_VLOOP(D, LOADS, STORES)                                        \
  case D: {                                                               \
    int v = 0;                                                            \
    for (; v < nvec - 1; v++, ix += (D) * N5_W, qp += N5_W, ip += N5_W) { \
      __builtin_prefetch(ix + 4 * (D) * N5_W, 0, 1);                      \
      float32x4_t Q = vld1q_f32(ip);                                      \
      LOADS;                                                              \
      vst1q_f32(qp, Q);                                                   \
      if (is_data) vneg = vorrq_u32(vneg, vcltq_f32(Q, ZERO));            \
      STORES;                                                             \
    }                                                                     \
    if (v < nvec) {                                                       \
      float32x4_t Q = vld1q_f32(ip);                                      \
      LOADS;                                                              \
      vst1q_f32(qp, Q);                                                   \
      if (is_data)                                                        \
        vneg = vorrq_u32(vneg, vandq_u32(vcltq_f32(Q, ZERO), lmask));     \
      STORES;                                                             \
    }                                                                     \
    break;                                                                \
  }

static int n5_vars(const struct ldpc_neon5 *restrict s, float *restrict msg) {
  const uint32x4_t SIGN = vdupq_n_u32(N5_SIGN);
  const float32x4_t ZERO = vdupq_n_f32(0.0f);
  uint32x4_t data_neg = vdupq_n_u32(0);

  for (int gi = 0; gi < s->nvg; gi++) {
    const struct n5_vgroup *gr = &s->vg[gi];
    const int d = gr->deg;
    const int is_data = gr->is_data;
    const int nvec = gr->nvec;
    const int *ix = s->gidx + gr->ibase;
    const float *ip = s->inp + gr->qbase;
    float *qp = s->post + gr->qbase;
    const uint32x4_t lmask = vld1q_u32(gr->last_mask);
    uint32x4_t vneg = vdupq_n_u32(0);

    switch (d) {
      case 0: {
        for (int v = 0; v < nvec; v++, qp += N5_W, ip += N5_W) {
          float32x4_t Q = vld1q_f32(ip);
          vst1q_f32(qp, Q);
          if (is_data) {
            uint32x4_t lt = vcltq_f32(Q, ZERO);
            if (v == nvec - 1) lt = vandq_u32(lt, lmask);
            vneg = vorrq_u32(vneg, lt);
          }
        }
        break;
      }
      N5_VLOOP(1, N5_VL(0), N5_VS(0))
      N5_VLOOP(2, N5_VL(0); N5_VL(1), N5_VS(0); N5_VS(1))
      N5_VLOOP(3, N5_VL(0); N5_VL(1); N5_VL(2), N5_VS(0); N5_VS(1); N5_VS(2))
      N5_VLOOP(4, N5_VL(0); N5_VL(1); N5_VL(2); N5_VL(3),
               N5_VS(0); N5_VS(1); N5_VS(2); N5_VS(3))
      N5_VLOOP(5, N5_VL(0); N5_VL(1); N5_VL(2); N5_VL(3); N5_VL(4),
               N5_VS(0); N5_VS(1); N5_VS(2); N5_VS(3); N5_VS(4))
      N5_VLOOP(6, N5_VL(0); N5_VL(1); N5_VL(2); N5_VL(3); N5_VL(4); N5_VL(5),
               N5_VS(0); N5_VS(1); N5_VS(2); N5_VS(3); N5_VS(4); N5_VS(5))
      N5_VLOOP(7, N5_VL(0); N5_VL(1); N5_VL(2); N5_VL(3); N5_VL(4); N5_VL(5); N5_VL(6),
               N5_VS(0); N5_VS(1); N5_VS(2); N5_VS(3); N5_VS(4); N5_VS(5); N5_VS(6))
      N5_VLOOP(8, N5_VL(0); N5_VL(1); N5_VL(2); N5_VL(3); N5_VL(4); N5_VL(5); N5_VL(6); N5_VL(7),
               N5_VS(0); N5_VS(1); N5_VS(2); N5_VS(3); N5_VS(4); N5_VS(5); N5_VS(6); N5_VS(7))
      default: {
        for (int v = 0; v < nvec; v++, ix += d * N5_W, qp += N5_W, ip += N5_W) {
          float32x4_t Q = vld1q_f32(ip);
          for (int k = 0; k < d; k++) {
            Q = vaddq_f32(Q, n5_gather(msg, ix + k * N5_W));
          }
          vst1q_f32(qp, Q);
          if (is_data) {
            uint32x4_t lt = vcltq_f32(Q, ZERO);
            if (v == nvec - 1) lt = vandq_u32(lt, lmask);
            vneg = vorrq_u32(vneg, lt);
          }
          /* Read msg[ix] before overwriting; note padding lanes all point to
           * s->Ecp which holds 0.0f, so keep s->msg[s->Ecp] == 0.0f! */
          for (int k = 0; k < d; k++) {
            float32x4_t ck = n5_gather(msg, ix + k * N5_W);
            float32x4_t tmp = vsubq_f32(Q, ck);
            float32x4_t mag = vreinterpretq_f32_u32(
                vbicq_u32(vreinterpretq_u32_f32(tmp), SIGN));
            float32x4_t ph = n5_phi0_vec(s, mag);
            uint32x4_t sgn = vbicq_u32(SIGN, vcgtq_f32(tmp, ZERO));
            float32x4_t out = vreinterpretq_f32_u32(
                vorrq_u32(vreinterpretq_u32_f32(ph), sgn));
            n5_scatter(msg, ix + k * N5_W, out);
            msg[s->Ecp] = 0.0f; /* restore dummy slot in case a padded lane wrote it */
          }
        }
        break;
      }
    }
    if (is_data) data_neg = vorrq_u32(data_neg, vneg);
  }
  /* Restore dummy slot once if any specialized degree loop scattered to it (not needed
   * for specialized loops since they read all c0..c_{d-1} before scattering, and
   * check pass never reads msg[Ecp], while next iter's check pass overwrites real edges
   * and msg[Ecp] is read by padded variable lanes in next iter!) */
  msg[s->Ecp] = 0.0f;

  return n5_any_nonzero_u32(data_neg) != 0;
}

int ldpc_neon5_decode(struct ldpc_neon5 *s, const struct LDPC *ldpc, uint8_t out_char[],
                      const float input[], int *parityCheckCount, float *posterior) {
  if (!s || !ldpc) return -1;
  if (ldpc->dec_type != 0) return -1; /* Sum-product only; caller falls back for min-sum */

  const int N = s->N, M = s->M;
  const int max_iter = ldpc->max_iter;
  const int early_stop = ldpc->early_stop && ldpc->early_stop_code;
  float *restrict msg = s->msg;

  int stall_min = 0, stall_iters = 0;
  float stall_frac = 0.0f;
  if (early_stop) ldpc_simd_stall_params(&stall_min, &stall_iters, &stall_frac);

  /* Permute channel inputs and initialize variable-to-check messages */
  for (int p = 0; p < s->P; p++) {
    int i = s->vperm[p];
    s->inp[p] = (i >= 0) ? input[i] : 0.0f;
  }
  for (int i = 0; i < N; i++) {
    float x = input[i];
    float mag = (float)fabs((double)x); /* matches reference fabs(input[i]) */
    uint32_t w = n5_phi_scalar(s, n5_bits(mag)) | (x < 0.0f ? N5_SIGN : 0u);
    float wf = n5_float(w);
    const int st = s->vstart[i], en = s->vstart[i + 1];
    for (int k = st; k < en; k++) msg[s->vcp[k]] = wf;
  }
  msg[s->Ecp] = 0.0f;
  memset(out_char, 0, (size_t)N);

  int best_ssum = -1, best_iter = 0;
  int result = max_iter;
  int ran = 0;

  for (int iter = 0; iter < max_iter; iter++) {
    ran = 1;
    int ssum = n5_checks(s, msg);
    int bitErrors = n5_vars(s, msg);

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
    if (ldpc_cw_q(s->cw, s->post, sizeof(float))) {
      *parityCheckCount = M;
      result = iter + 1;
      break;
    }

    if (early_stop) {
      if (ssum > best_ssum) {
        best_ssum = ssum;
        best_iter = iter;
      }
      if (iter + 1 >= stall_min && iter - best_iter >= stall_iters &&
          (float)best_ssum < stall_frac * (float)M) {
        result = iter + 1;
        break;
      }
    }
  }

  if (ran) {
    for (int p = 0; p < s->P; p++) {
      int i = s->vperm[p];
      if (i < 0) continue;
      float Q = s->post[p];
      out_char[i] = Q < 0.0f;
      if (posterior) posterior[i] = Q;
    }
  }

  return result;
}

/* A test hook: the kernel's vector form of phi0 over n floats (n a multiple
 * of four), as the passes call it. */
int ldpc_neon5_phi0_batch(const float *in, float *out, int n) {
  struct ldpc_neon5 *s = calloc(1, sizeof(*s));
  if (!s || !n5_build_table(s)) {
    free(s);
    return 0;
  }
  for (int j = 0; j + 4 <= n; j += 4) vst1q_f32(out + j, n5_phi0_vec(s, vld1q_f32(in + j)));
  free(s);
  return 1;
}

#else /* !(__ARM_NEON || __aarch64__) */

int ldpc_neon5_phi0_batch(const float *in, float *out, int n) {
  (void)in;
  (void)out;
  (void)n;
  return 0;
}

struct ldpc_neon5;

struct ldpc_neon5 *ldpc_neon5_create(const struct ldpc_graph *g) {
  (void)g;
  return NULL;
}

void ldpc_neon5_destroy(struct ldpc_neon5 *s) {
  (void)s;
}

int ldpc_neon5_decode(struct ldpc_neon5 *s, const struct LDPC *ldpc, uint8_t out_char[],
                      const float input[], int *parityCheckCount, float *posterior) {
  (void)s;
  (void)ldpc;
  (void)out_char;
  (void)input;
  (void)parityCheckCount;
  (void)posterior;
  return -1;
}

#endif
