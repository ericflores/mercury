/*
  FILE...: ldpc_neon4.c

  A NEON kernel of the flat LDPC decoder that joins two designs
  (docs/LDPC-SIMD-FINDINGS.md, "NEON, second round"):

  - from ldpc_neon3.c: phi0() as ONE table load per edge, the index worked out
    in the vector registers (a fixed-point conversion and two bit lengths, no
    per-lane branch, no threshold load), the sign folded into the index; one
    32-bit word per edge, overwritten in place; gathers by lane loads, never
    through an array on the stack; the parity count kept in a vector; a
    scalar path with phi0() itself for the frames whose numbers leave the
    table's domain;
  - from the plain C kernels (ldpc_scalar2.c, ldpc_scalar3.c): phi0 applied
    where the value is produced, so each pass visits its memory once (no
    separate conversion passes over the messages), and a straight-line loop
    for every node degree from 1 to 12, the edges' index arithmetic written
    stage by stage across up to four edges, so an in-order core (Cortex-A53)
    always has independent work between an instruction and its use.

  Optionally (the "neon4p" variant) the variable pass prefetches the message
  words of the next vectors: on the long codes the messages do not fit in a
  32 KB L1 cache and an in-order core waits for every gather that misses.

  The arithmetic is the reference loop's, operation for operation and in the
  same order, four nodes of equal degree at a time; tests/modem/test_ldpc_flat.c
  compares every output with the stock decoder's.  The layout is the vector
  kernels' (ldpc_simd_layout.c, four lanes).

  Speed: not measured where this was written (no ARM hardware; under an
  emulator only the results can be checked).  utils/pi_ldpc_simd.sh times it.

  Copyright (C) 2026 Rhizomatica
  SPDX-License-Identifier: LGPL-2.1-or-later
*/
#include "ldpc_simd.h"
#include "phi0.h"

struct ldpc_neon4;
struct ldpc_neon4 *ldpc_neon4_create(const struct ldpc_graph *g, int prefetch);
void ldpc_neon4_destroy(struct ldpc_neon4 *s);
int ldpc_neon4_decode(struct ldpc_neon4 *s, const struct LDPC *ldpc, uint8_t out_char[],
                      const float input[], int *parityCheckCount, float *posterior);
int ldpc_neon4_phi0_batch(const float *in, float *out, int n);

#if defined(__ARM_NEON) || defined(__aarch64__)

#include <arm_neon.h>
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#ifndef __aarch64__
#include <fenv.h>
#endif

typedef uint32x4_t U;
typedef float32x4_t F;

#define SG UINT32_C(0x80000000)
#define MAG UINT32_C(0x7fffffff)
#define AI static inline __attribute__((always_inline))
#define N4_BASE 64 /* the table is indexed from -64: see n4_index() */

struct ldpc_neon4 {
  struct ldpc_simd *l;
  uint32_t delay;
  uint32_t value[512]; /* phi0 by index; the same with the sign bit set from 256 */
  int *ndata;          /* per variable group: its data bits are the first ndata */
  int big_degree;
  int prefetch;
};

static inline float n4_float(uint32_t u) {
  float x;
  memcpy(&x, &u, 4);
  return x;
}
static inline uint32_t n4_word(float x) {
  uint32_t u;
  memcpy(&u, &x, 4);
  return u;
}
AI F fw(U x) { return vreinterpretq_f32_u32(x); }

/* ---- the table ---------------------------------------------------------
 * q is the argument in 1/65536ths, truncated: exactly the integer phi0.c
 * works on.  Below 1.0 phi0 changes value near the powers of two and near
 * powers of two times sqrt(2): the bit length of q (less one where the change
 * comes one unit after the power of two: the mask `delay`) plus the bit
 * length of q * 46341 tell the steps apart.  From 1.0 up phi0.c itself works
 * on q >> 12.  Nothing here is trusted: n4_build() computes the index of
 * every q below 65536 and of every bin above, and refuses the kernel if two
 * arguments with different phi0() values share an index. */
static unsigned n4_zcount(uint32_t x) { return x ? (unsigned)__builtin_clz((unsigned)x) : 32u; }

static unsigned n4_table_index(uint32_t q, uint32_t delay) {
  uint32_t y = q < 65536u ? q : 65536u;
  uint32_t a = y - ((y & delay) != 0);
  uint32_t bin = q >> 12;
  if (bin > 160) bin = 160;
  return 64u - n4_zcount(a) - n4_zcount(y * 46341u) + bin;
}

static float n4_at(uint32_t q) { return phi0((float)q * 0x1p-16f); }

static int n4_install(struct ldpc_neon4 *s, uint32_t q, float x) {
  unsigned k = n4_table_index(q, s->delay);
  uint32_t w = n4_word(x);
  if (k >= 256 || !(x >= 0 && x <= 10) || (w & SG)) return 0;
  if (s->value[k] != UINT32_MAX && s->value[k] != w) return 0;
  s->value[k] = w;
  s->value[k + 256] = w | SG;
  return 1;
}

static int n4_build(struct ldpc_neon4 *s) {
  memset(s->value, 0xff, sizeof(s->value));
  s->delay = 0;
  for (unsigned p = 1; p < 65536; p *= 2)
    if (n4_at(p) != n4_at(p + 1)) s->delay |= p;
  for (unsigned q = 0; q < 65536; ++q)
    if (!n4_install(s, q, n4_at(q))) return 0;
  /* from 1.0: one value per bin of 4096 (phi0.c shifts by 12 or by 15 there) */
  for (unsigned b = 16; b < 160; ++b) {
    unsigned q = b << 12;
    float x = n4_at(q);
    if (n4_at(q + 4095) != x || n4_at(q + 2048) != x || !n4_install(s, q, x)) return 0;
  }
  if (n4_at(160u << 12) != 0 || phi0(0x1.fffffep14f) != 0) return 0;
  return n4_install(s, 160u << 12, 0.0f);
}

/* The signed index of the table for a non-negative argument below 32768:
 * (index - 64) + s, s being 0 or 256; the caller indexes value + 64. */
struct n4_consts {
  U dm, c65536, c46341, c160, c256;
};
AI struct n4_consts n4_consts(uint32_t delay) {
  struct n4_consts c = {vdupq_n_u32(delay), vdupq_n_u32(65536), vdupq_n_u32(46341), vdupq_n_u32(160),
                        vdupq_n_u32(256)};
  return c;
}
AI U n4_index(F a, U s, const struct n4_consts c) {
  const U q = vcvtq_n_u32_f32(a, 16);
  const U y = vminq_u32(q, c.c65536);
  const U b = vminq_u32(vshrq_n_u32(q, 12), c.c160);
  const U e = vaddq_u32(y, vtstq_u32(y, c.dm)); /* vtst is -1 where the bits meet */
  const U g = vmulq_u32(y, c.c46341);
  const U z = vaddq_u32(vclzq_u32(e), vclzq_u32(g));
  return vaddq_u32(vsubq_u32(b, z), s);
}

/* The same, written a stage at a time for the straight-line loops below:
 * a##T is the argument, s##T the sign term, kb the key buffer. */
#define I1(T) const U q##T = vcvtq_n_u32_f32(a##T, 16);
#define I2(T)                                \
  const U y##T = vminq_u32(q##T, k.c65536); \
  const U b##T = vminq_u32(vshrq_n_u32(q##T, 12), k.c160);
#define I3(T)                                            \
  const U e##T = vaddq_u32(y##T, vtstq_u32(y##T, k.dm)); \
  const U g##T = vmulq_u32(y##T, k.c46341);
#define I4(T) const U z##T = vaddq_u32(vclzq_u32(e##T), vclzq_u32(g##T));
#define I5(T) vst1q_u32(kb + 4 * (T), vaddq_u32(vsubq_u32(b##T, z##T), s##T));

#define G1(M, A) M(A)
#define G2(M, A, B) M(A) M(B)
#define G3(M, A, B, C) M(A) M(B) M(C)
#define G4(M, A, B, C, D) M(A) M(B) M(C) M(D)

AI U n4_gather(const uint32_t *p, const int *i) {
  U x = vld1q_dup_u32(p + i[0]);
  x = vld1q_lane_u32(p + i[1], x, 1);
  x = vld1q_lane_u32(p + i[2], x, 2);
  return vld1q_lane_u32(p + i[3], x, 3);
}

/* ---- checks ------------------------------------------------------------
 * Four checks of degree d: p[4 * t + lane] is edge t of the lane's check.
 * The magnitudes summed left to right, the signs XORed, then each edge's word
 * replaced by the reply to it: phi0(sum - own magnitude), signed by the
 * other edges. */
#define CX(T) const U x##T = vld1q_u32(p + 4 * (T));
#define CS(T)                                    \
  sum = vaddq_f32(sum, vabsq_f32(fw(x##T)));     \
  sg = veorq_u32(sg, x##T);
#define CA(T)                                                  \
  const F a##T = vsubq_f32(sum, vabsq_f32(fw(x##T)));          \
  const U s##T = vandq_u32(vshrq_n_u32(veorq_u32(sg, x##T), 23), k.c256);
#define CO(T)                                                                  \
  {                                                                            \
    const uint32_t r0 = vb[(int32_t)kb[4 * (T)]], r1 = vb[(int32_t)kb[4 * (T) + 1]]; \
    const uint32_t r2 = vb[(int32_t)kb[4 * (T) + 2]], r3 = vb[(int32_t)kb[4 * (T) + 3]]; \
    p[4 * (T)] = r0;                                                           \
    p[4 * (T) + 1] = r1;                                                       \
    p[4 * (T) + 2] = r2;                                                       \
    p[4 * (T) + 3] = r3;                                                       \
  }
#define CK1(A) G1(CA, A) G1(I1, A) G1(I2, A) G1(I3, A) G1(I4, A) G1(I5, A) G1(CO, A)
#define CK2(A, B) G2(CA, A, B) G2(I1, A, B) G2(I2, A, B) G2(I3, A, B) G2(I4, A, B) G2(I5, A, B) G2(CO, A, B)
#define CK3(A, B, C)                                                                         \
  G3(CA, A, B, C) G3(I1, A, B, C) G3(I2, A, B, C) G3(I3, A, B, C) G3(I4, A, B, C) G3(I5, A, B, C) \
  G3(CO, A, B, C)
#define CK4(A, B, C, D)                                                                    \
  G4(CA, A, B, C, D) G4(I1, A, B, C, D) G4(I2, A, B, C, D) G4(I3, A, B, C, D) G4(I4, A, B, C, D) \
  G4(I5, A, B, C, D) G4(CO, A, B, C, D)

#define CFUN(D, LOADS, SUMS, CHUNKS)                                                        \
  static U n4_checks_##D(const uint32_t *restrict vb, uint32_t *restrict p, int nvec, U bad, \
                         const struct n4_consts k) {                                        \
    _Alignas(16) uint32_t kb[4 * (D)];                                                      \
    for (int v = 0; v < nvec; ++v, p += 4 * (D)) {                                          \
      LOADS                                                                                 \
      F sum = vabsq_f32(fw(x0));                                                            \
      U sg = x0;                                                                            \
      SUMS                                                                                  \
      bad = vaddq_u32(bad, vshrq_n_u32(sg, 31));                                            \
      CHUNKS                                                                                \
    }                                                                                       \
    return bad;                                                                             \
  }

CFUN(1, CX(0), , CK1(0))
CFUN(2, CX(0) CX(1), CS(1), CK2(0, 1))
CFUN(3, CX(0) CX(1) CX(2), CS(1) CS(2), CK3(0, 1, 2))
CFUN(4, CX(0) CX(1) CX(2) CX(3), CS(1) CS(2) CS(3), CK4(0, 1, 2, 3))
CFUN(5, CX(0) CX(1) CX(2) CX(3) CX(4), CS(1) CS(2) CS(3) CS(4), CK3(0, 1, 2) CK2(3, 4))
CFUN(6, CX(0) CX(1) CX(2) CX(3) CX(4) CX(5), CS(1) CS(2) CS(3) CS(4) CS(5), CK3(0, 1, 2) CK3(3, 4, 5))
CFUN(7, CX(0) CX(1) CX(2) CX(3) CX(4) CX(5) CX(6), CS(1) CS(2) CS(3) CS(4) CS(5) CS(6),
     CK4(0, 1, 2, 3) CK3(4, 5, 6))
CFUN(8, CX(0) CX(1) CX(2) CX(3) CX(4) CX(5) CX(6) CX(7), CS(1) CS(2) CS(3) CS(4) CS(5) CS(6) CS(7),
     CK4(0, 1, 2, 3) CK4(4, 5, 6, 7))
CFUN(9, CX(0) CX(1) CX(2) CX(3) CX(4) CX(5) CX(6) CX(7) CX(8),
     CS(1) CS(2) CS(3) CS(4) CS(5) CS(6) CS(7) CS(8), CK3(0, 1, 2) CK3(3, 4, 5) CK3(6, 7, 8))
CFUN(10, CX(0) CX(1) CX(2) CX(3) CX(4) CX(5) CX(6) CX(7) CX(8) CX(9),
     CS(1) CS(2) CS(3) CS(4) CS(5) CS(6) CS(7) CS(8) CS(9), CK4(0, 1, 2, 3) CK3(4, 5, 6) CK3(7, 8, 9))
CFUN(11, CX(0) CX(1) CX(2) CX(3) CX(4) CX(5) CX(6) CX(7) CX(8) CX(9) CX(10),
     CS(1) CS(2) CS(3) CS(4) CS(5) CS(6) CS(7) CS(8) CS(9) CS(10),
     CK4(0, 1, 2, 3) CK4(4, 5, 6, 7) CK3(8, 9, 10))
CFUN(12, CX(0) CX(1) CX(2) CX(3) CX(4) CX(5) CX(6) CX(7) CX(8) CX(9) CX(10) CX(11),
     CS(1) CS(2) CS(3) CS(4) CS(5) CS(6) CS(7) CS(8) CS(9) CS(10) CS(11),
     CK4(0, 1, 2, 3) CK4(4, 5, 6, 7) CK4(8, 9, 10, 11))

/* any other degree: the same arithmetic, the words read twice */
static U n4_checks_any(const uint32_t *restrict vb, uint32_t *restrict p, int d, int nvec, U bad,
                       const struct n4_consts k) {
  _Alignas(16) uint32_t kb[4];
  for (int v = 0; v < nvec; ++v, p += 4 * d) {
    U x = vld1q_u32(p);
    F sum = vabsq_f32(fw(x));
    U sg = x;
    for (int t = 1; t < d; ++t) {
      x = vld1q_u32(p + 4 * t);
      sum = vaddq_f32(sum, vabsq_f32(fw(x)));
      sg = veorq_u32(sg, x);
    }
    bad = vaddq_u32(bad, vshrq_n_u32(sg, 31));
    for (int t = 0; t < d; ++t) {
      x = vld1q_u32(p + 4 * t);
      const F a = vsubq_f32(sum, vabsq_f32(fw(x)));
      const U s = vandq_u32(vshrq_n_u32(veorq_u32(sg, x), 23), k.c256);
      vst1q_u32(kb, n4_index(a, s, k));
      const uint32_t r0 = vb[(int32_t)kb[0]], r1 = vb[(int32_t)kb[1]];
      const uint32_t r2 = vb[(int32_t)kb[2]], r3 = vb[(int32_t)kb[3]];
      p[4 * t] = r0;
      p[4 * t + 1] = r1;
      p[4 * t + 2] = r2;
      p[4 * t + 3] = r3;
    }
  }
  return bad;
}

/* The count of satisfied checks.  A padded lane holds +0 words that no
 * variable writes: its words stay non-negative, so it never counts as bad. */
static int n4_checks(const struct ldpc_neon4 *s, uint32_t *msg) {
  const struct ldpc_simd *l = s->l;
  const uint32_t *vb = s->value + N4_BASE;
  const struct n4_consts k = n4_consts(s->delay);
  U bad = vdupq_n_u32(0);
  for (int gi = 0; gi < l->ncg; ++gi) {
    const struct ldpc_simd_group *g = l->cg + gi;
    uint32_t *p = msg + g->pos;
    switch (g->deg) {
#define CC(D) \
  case D:     \
    bad = n4_checks_##D(vb, p, g->nvec, bad, k); \
    break
      CC(1);
      CC(2);
      CC(3);
      CC(4);
      CC(5);
      CC(6);
      CC(7);
      CC(8);
      CC(9);
      CC(10);
      CC(11);
      CC(12);
#undef CC
      default:
        bad = n4_checks_any(vb, p, g->deg, g->nvec, bad, k);
        break;
    }
  }
#ifdef __aarch64__
  unsigned fail = vaddvq_u32(bad);
#else
  uint32x2_t h = vadd_u32(vget_low_u32(bad), vget_high_u32(bad));
  unsigned fail = vget_lane_u32(vpadd_u32(h, h), 0);
#endif
  return l->M - (int)fail;
}

/* ---- variables ---------------------------------------------------------
 * Four variables of degree d: ix[4 * t + lane] is the message word of edge t
 * of the lane's variable.  The input plus the replies in edge order; then
 * each reply's word replaced by the message back: phi0(|Q - reply|), signed
 * as the reference's "temp > 0 ? 0 : 1" (zero gives sign 1).  A padded lane
 * reads and writes the spare word after the messages. */
#define VG(T) const U c##T = n4_gather(msg, ix + 4 * (T));
#define VQ(T) Q = vaddq_f32(Q, fw(c##T));
#define VA(T)                                            \
  const F t##T = vsubq_f32(Q, fw(c##T));                 \
  const F a##T = vabsq_f32(t##T);                        \
  const U s##T = vbicq_u32(k.c256, vcgtq_f32(t##T, zero));
#define VO(T)                                                                  \
  {                                                                            \
    const uint32_t r0 = vb[(int32_t)kb[4 * (T)]], r1 = vb[(int32_t)kb[4 * (T) + 1]]; \
    const uint32_t r2 = vb[(int32_t)kb[4 * (T) + 2]], r3 = vb[(int32_t)kb[4 * (T) + 3]]; \
    msg[ix[4 * (T)]] = r0;                                                     \
    msg[ix[4 * (T) + 1]] = r1;                                                 \
    msg[ix[4 * (T) + 2]] = r2;                                                 \
    msg[ix[4 * (T) + 3]] = r3;                                                 \
  }
#define VP(T)                                     \
  __builtin_prefetch(msg + nx[4 * (T)]);          \
  __builtin_prefetch(msg + nx[4 * (T) + 1]);      \
  __builtin_prefetch(msg + nx[4 * (T) + 2]);      \
  __builtin_prefetch(msg + nx[4 * (T) + 3]);
#define VK1(A) G1(VA, A) G1(I1, A) G1(I2, A) G1(I3, A) G1(I4, A) G1(I5, A) G1(VO, A)
#define VK2(A, B) G2(VA, A, B) G2(I1, A, B) G2(I2, A, B) G2(I3, A, B) G2(I4, A, B) G2(I5, A, B) G2(VO, A, B)
#define VK3(A, B, C)                                                                         \
  G3(VA, A, B, C) G3(I1, A, B, C) G3(I2, A, B, C) G3(I3, A, B, C) G3(I4, A, B, C) G3(I5, A, B, C) \
  G3(VO, A, B, C)
#define VK4(A, B, C, D)                                                                    \
  G4(VA, A, B, C, D) G4(I1, A, B, C, D) G4(I2, A, B, C, D) G4(I3, A, B, C, D) G4(I4, A, B, C, D) \
  G4(I5, A, B, C, D) G4(VO, A, B, C, D)

#define N4_AHEAD 2 /* vectors: far enough for an L2 hit to arrive, near enough to stay in L1 */

#define VFUN(D, GATHERS, SUMS, CHUNKS, FETCH)                                                    \
  static void n4_vars_##D(const uint32_t *restrict vb, uint32_t *restrict msg,                  \
                          const int *restrict ix, const float *restrict in, float *restrict post, \
                          int nvec, int pf, const struct n4_consts k) {                         \
    _Alignas(16) uint32_t kb[4 * (D)];                                                          \
    const F zero = vdupq_n_f32(0.0f);                                                           \
    for (int v = 0; v < nvec; ++v, ix += 4 * (D), in += 4, post += 4) {                         \
      if (pf && v + N4_AHEAD < nvec) {                                                          \
        const int *nx = ix + N4_AHEAD * 4 * (D);                                                \
        FETCH                                                                                   \
      }                                                                                         \
      GATHERS                                                                                   \
      F Q = vld1q_f32(in);                                                                      \
      SUMS                                                                                      \
      vst1q_f32(post, Q);                                                                       \
      CHUNKS                                                                                    \
    }                                                                                           \
  }

VFUN(1, VG(0), VQ(0), VK1(0), VP(0))
VFUN(2, VG(0) VG(1), VQ(0) VQ(1), VK2(0, 1), VP(0) VP(1))
VFUN(3, VG(0) VG(1) VG(2), VQ(0) VQ(1) VQ(2), VK3(0, 1, 2), VP(0) VP(1) VP(2))
VFUN(4, VG(0) VG(1) VG(2) VG(3), VQ(0) VQ(1) VQ(2) VQ(3), VK4(0, 1, 2, 3), VP(0) VP(1) VP(2) VP(3))
VFUN(5, VG(0) VG(1) VG(2) VG(3) VG(4), VQ(0) VQ(1) VQ(2) VQ(3) VQ(4), VK3(0, 1, 2) VK2(3, 4),
     VP(0) VP(1) VP(2) VP(3) VP(4))
VFUN(6, VG(0) VG(1) VG(2) VG(3) VG(4) VG(5), VQ(0) VQ(1) VQ(2) VQ(3) VQ(4) VQ(5),
     VK3(0, 1, 2) VK3(3, 4, 5), VP(0) VP(1) VP(2) VP(3) VP(4) VP(5))
VFUN(7, VG(0) VG(1) VG(2) VG(3) VG(4) VG(5) VG(6), VQ(0) VQ(1) VQ(2) VQ(3) VQ(4) VQ(5) VQ(6),
     VK4(0, 1, 2, 3) VK3(4, 5, 6), VP(0) VP(1) VP(2) VP(3) VP(4) VP(5) VP(6))
VFUN(8, VG(0) VG(1) VG(2) VG(3) VG(4) VG(5) VG(6) VG(7),
     VQ(0) VQ(1) VQ(2) VQ(3) VQ(4) VQ(5) VQ(6) VQ(7), VK4(0, 1, 2, 3) VK4(4, 5, 6, 7),
     VP(0) VP(1) VP(2) VP(3) VP(4) VP(5) VP(6) VP(7))
VFUN(9, VG(0) VG(1) VG(2) VG(3) VG(4) VG(5) VG(6) VG(7) VG(8),
     VQ(0) VQ(1) VQ(2) VQ(3) VQ(4) VQ(5) VQ(6) VQ(7) VQ(8), VK3(0, 1, 2) VK3(3, 4, 5) VK3(6, 7, 8),
     VP(0) VP(1) VP(2) VP(3) VP(4) VP(5) VP(6) VP(7) VP(8))
VFUN(10, VG(0) VG(1) VG(2) VG(3) VG(4) VG(5) VG(6) VG(7) VG(8) VG(9),
     VQ(0) VQ(1) VQ(2) VQ(3) VQ(4) VQ(5) VQ(6) VQ(7) VQ(8) VQ(9),
     VK4(0, 1, 2, 3) VK3(4, 5, 6) VK3(7, 8, 9),
     VP(0) VP(1) VP(2) VP(3) VP(4) VP(5) VP(6) VP(7) VP(8) VP(9))
VFUN(11, VG(0) VG(1) VG(2) VG(3) VG(4) VG(5) VG(6) VG(7) VG(8) VG(9) VG(10),
     VQ(0) VQ(1) VQ(2) VQ(3) VQ(4) VQ(5) VQ(6) VQ(7) VQ(8) VQ(9) VQ(10),
     VK4(0, 1, 2, 3) VK4(4, 5, 6, 7) VK3(8, 9, 10),
     VP(0) VP(1) VP(2) VP(3) VP(4) VP(5) VP(6) VP(7) VP(8) VP(9) VP(10))
VFUN(12, VG(0) VG(1) VG(2) VG(3) VG(4) VG(5) VG(6) VG(7) VG(8) VG(9) VG(10) VG(11),
     VQ(0) VQ(1) VQ(2) VQ(3) VQ(4) VQ(5) VQ(6) VQ(7) VQ(8) VQ(9) VQ(10) VQ(11),
     VK4(0, 1, 2, 3) VK4(4, 5, 6, 7) VK4(8, 9, 10, 11),
     VP(0) VP(1) VP(2) VP(3) VP(4) VP(5) VP(6) VP(7) VP(8) VP(9) VP(10) VP(11))

/* any other degree (zero included): the replies gathered twice */
static void n4_vars_any(const uint32_t *restrict vb, uint32_t *restrict msg, const int *restrict ix,
                        const float *restrict in, float *restrict post, int d, int nvec,
                        const struct n4_consts k) {
  _Alignas(16) uint32_t kb[4];
  const F zero = vdupq_n_f32(0.0f);
  for (int v = 0; v < nvec; ++v, ix += 4 * d, in += 4, post += 4) {
    F Q = vld1q_f32(in);
    for (int t = 0; t < d; ++t) Q = vaddq_f32(Q, fw(n4_gather(msg, ix + 4 * t)));
    vst1q_f32(post, Q);
    for (int t = 0; t < d; ++t) {
      const int *j = ix + 4 * t;
      const F tt = vsubq_f32(Q, fw(n4_gather(msg, j)));
      const U s = vbicq_u32(k.c256, vcgtq_f32(tt, zero));
      vst1q_u32(kb, n4_index(vabsq_f32(tt), s, k));
      const uint32_t r0 = vb[(int32_t)kb[0]], r1 = vb[(int32_t)kb[1]];
      const uint32_t r2 = vb[(int32_t)kb[2]], r3 = vb[(int32_t)kb[3]];
      msg[j[0]] = r0;
      msg[j[1]] = r1;
      msg[j[2]] = r2;
      msg[j[3]] = r3;
    }
  }
}

static void n4_variables(const struct ldpc_neon4 *s, uint32_t *msg) {
  const struct ldpc_simd *l = s->l;
  const uint32_t *vb = s->value + N4_BASE;
  const struct n4_consts k = n4_consts(s->delay);
  for (int gi = 0; gi < l->nvg; ++gi) {
    const struct ldpc_simd_group *g = l->vg + gi;
    const int *ix = l->gidx + g->ibase;
    float *q = l->q + g->qbase;
    const float *in = l->inp + g->qbase;
    switch (g->deg) {
#define VV(D) \
  case D:     \
    n4_vars_##D(vb, msg, ix, in, q, g->nvec, s->prefetch, k); \
    break
      VV(1);
      VV(2);
      VV(3);
      VV(4);
      VV(5);
      VV(6);
      VV(7);
      VV(8);
      VV(9);
      VV(10);
      VV(11);
      VV(12);
#undef VV
      default:
        n4_vars_any(vb, msg, ix, in, q, g->deg, g->nvec, k);
        break;
    }
  }
}

static int n4_negative_data(const struct ldpc_neon4 *s) {
  const struct ldpc_simd *l = s->l;
  for (int g = 0; g < l->nvg; ++g) {
    const float *q = l->q + l->vg[g].qbase;
    for (int k = 0; k < s->ndata[g]; ++k)
      if (q[k] < 0) return 1;
  }
  return 0;
}

/* ---- the frames outside the table's domain: scalar, with phi0() itself --- */
static int n4_slow_checks(struct ldpc_simd *l, uint32_t *msg) {
  int good = 0;
  for (int gi = 0; gi < l->ncg; ++gi) {
    const struct ldpc_simd_group *g = l->cg + gi;
    int d = g->deg;
    uint32_t *p = msg + g->pos;
    for (int v = 0; v < g->nvec; ++v, p += 4 * d) {
      int lanes = v + 1 == g->nvec ? g->nlast : 4;
      for (int h = 0; h < lanes; ++h) {
        uint32_t sg = p[h];
        float sum = n4_float(sg & MAG);
        for (int t = 1; t < d; ++t) {
          uint32_t x = p[4 * t + h];
          sum += n4_float(x & MAG);
          sg ^= x;
        }
        good += (sg & SG) == 0;
        for (int t = 0; t < d; ++t) {
          uint32_t x = p[4 * t + h];
          float m = phi0(sum - n4_float(x & MAG));
          p[4 * t + h] = n4_word(m) ^ ((sg ^ x) & SG);
        }
      }
    }
  }
  return good;
}

static void n4_slow_variables(struct ldpc_simd *l, uint32_t *msg) {
  for (int gi = 0; gi < l->nvg; ++gi) {
    const struct ldpc_simd_group *g = l->vg + gi;
    int d = g->deg;
    const int *ix = l->gidx + g->ibase;
    int base = g->qbase;
    for (int v = 0; v < g->nvec; ++v, base += 4, ix += 4 * d) {
      int lanes = v + 1 == g->nvec ? g->nlast : 4;
      for (int h = 0; h < lanes; ++h) {
        float q = l->inp[base + h];
        for (int t = 0; t < d; ++t) q += n4_float(msg[ix[4 * t + h]]);
        l->q[base + h] = q;
        for (int t = 0; t < d; ++t) {
          int j = ix[4 * t + h];
          float a = q - n4_float(msg[j]);
          msg[j] = n4_word(phi0(fabsf(a))) | (a > 0 ? 0u : SG);
        }
      }
    }
  }
}

/* The sizes the layout builder's int arithmetic holds, and every edge used
 * by exactly one variable (what updating the words in place relies on). */
static int n4_graph_ok(const struct ldpc_graph *g) {
  if (!g || !g->cstart || !g->vstart || !g->vedge || g->M <= 0 || g->N < g->M || g->E <= 0 ||
      g->N > INT_MAX / 256 || g->E > INT_MAX / 256)
    return 0;
  if (g->cstart[0] || g->vstart[0] || g->cstart[g->M] != g->E || g->vstart[g->N] != g->E) return 0;
  for (int j = 0; j < g->M; ++j)
    if (g->cstart[j + 1] <= g->cstart[j]) return 0;
  for (int i = 0; i < g->N; ++i)
    if (g->vstart[i + 1] < g->vstart[i]) return 0;
  unsigned char *seen = calloc((size_t)g->E, 1);
  if (!seen) return 0;
  int ok = 1;
  for (int k = 0; k < g->E; ++k) {
    int j = g->vedge[k];
    if ((unsigned)j >= (unsigned)g->E || seen[j]) {
      ok = 0;
      break;
    }
    seen[j] = 1;
  }
  free(seen);
  return ok;
}

void ldpc_neon4_destroy(struct ldpc_neon4 *s) {
  if (!s) return;
  ldpc_simd_destroy(s->l);
  free(s->ndata);
  free(s);
}

struct ldpc_neon4 *ldpc_neon4_create(const struct ldpc_graph *g, int prefetch) {
  if (!n4_graph_ok(g)) return NULL;
  struct ldpc_neon4 *s = calloc(1, sizeof(*s));
  if (!s) return NULL;
  s->prefetch = prefetch;
  s->l = ldpc_simd_create(g, 4);
  if (!s->l || !n4_build(s)) goto fail;
  struct ldpc_simd *l = s->l;
  s->ndata = calloc((size_t)l->nvg, sizeof(*s->ndata));
  if (!s->ndata) goto fail;
  /* the table's domain is argued for degrees up to 1024 (see decode) */
  s->big_degree = l->maxdv > 1024;
  for (int j = 0; j < l->ncg; ++j)
    if (l->cg[j].deg > 1024) s->big_degree = 1;
  for (int j = 0; j < l->nvg; ++j) {
    const struct ldpc_simd_group *v = l->vg + j;
    int n = 0;
    for (int k = 0; k < v->nvec * 4; ++k) {
      int i = l->vperm[v->qbase + k];
      if (i >= 0 && i < l->K) {
        if (n != k) goto fail; /* the data bits are not the group's first: not this kernel's layout */
        ++n;
      }
    }
    s->ndata[j] = n;
  }
  return s;
fail:
  ldpc_neon4_destroy(s);
  return NULL;
}

int ldpc_neon4_decode(struct ldpc_neon4 *s, const struct LDPC *ldpc, uint8_t out_char[],
                      const float input[], int *parityCheckCount, float *posterior) {
  if (!s || ldpc->dec_type != 0) return -1;
  struct ldpc_simd *l = s->l;
  int result = ldpc->max_iter;
  if (result <= 0) {
    memset(out_char, 0, (size_t)l->N);
    return result;
  }

  /* The layout's vm array, used as words: one per edge, the phi-domain
   * magnitude with the message's sign in the top bit, in both directions. */
  uint32_t *msg = (uint32_t *)(void *)l->vm;
  int slow = s->big_degree;
#ifndef __aarch64__
  /* AArch32 Advanced SIMD always rounds to nearest and flushes subnormals */
  if (fegetround() != FE_TONEAREST) slow = 1;
#endif
  for (int p = 0; p < l->P; ++p) {
    int i = l->vperm[p];
    float x = i < 0 ? 0.0f : input[i];
    l->inp[p] = x;
    uint32_t m = n4_word(x) & MAG;
    if (m >= UINT32_C(0x46800000)) slow = 1; /* 16384 and up, infinities and NaN */
#ifndef __aarch64__
    if (m && m < UINT32_C(0x00800000)) slow = 1;
#endif
  }

  /* Padding starts at +0; a padded variable lane uses the spare word. */
  memset(msg, 0, ((size_t)l->Ecp + 1) * sizeof(*msg));
  for (int i = 0; i < l->N; ++i) {
    float x = input[i];
    uint32_t w = n4_word(phi0(fabsf(x)));
    if (x < 0) w |= SG;
    for (int k = l->vstart[i]; k < l->vstart[i + 1]; ++k) msg[l->vcp[k]] = w;
  }

  /* The table's domain: every phi0 value is at most 10, so with degrees up to
   * 1024 a check's argument is below 10240, and with |input| < 16384 a
   * variable's |Q| and |Q - reply| are below 32768, where the fixed-point
   * conversion is exact and the table was checked.  Anything else runs the
   * scalar loops. */
  int early = ldpc->early_stop && ldpc->early_stop_code;
  int tmin = 0, tstall = 0;
  float frac = 0;
  if (early) ldpc_simd_stall_params(&tmin, &tstall, &frac);
  int best = -1, best_iter = 0;
  for (int iter = 0; iter < ldpc->max_iter; ++iter) {
    int good;
    if (slow) {
      good = n4_slow_checks(l, msg);
      n4_slow_variables(l, msg);
    } else {
      good = n4_checks(s, msg);
      n4_variables(s, msg);
    }
    if (!n4_negative_data(s)) {
      result = iter + 1;
      break;
    }
    *parityCheckCount = good;
    if (good == l->M) {
      result = iter + 1;
      break;
    }
    /* the stock decoder's second stop: the decisions are a codeword */
    if (ldpc_cw_q(l->cw, l->q, sizeof(float))) {
      *parityCheckCount = l->M;
      result = iter + 1;
      break;
    }
    if (early) {
      if (good > best) {
        best = good;
        best_iter = iter;
      }
      if (iter + 1 >= tmin && iter - best_iter >= tstall && (float)best < frac * (float)l->M) {
        result = iter + 1;
        break;
      }
    }
  }
  for (int p = 0; p < l->P; ++p) {
    int i = l->vperm[p];
    if (i >= 0) {
      out_char[i] = l->q[p] < 0;
      if (posterior) posterior[i] = l->q[p];
    }
  }
  return result;
}

/* A test hook: the kernel's table form of phi0 over n floats (n a multiple of
 * four).  The kernel uses the table for non-negative arguments below 32768
 * and phi0() itself for any frame that could go beyond; so does this. */
int ldpc_neon4_phi0_batch(const float *in, float *out, int n) {
  struct ldpc_neon4 *s = calloc(1, sizeof(*s));
  if (!s || !n4_build(s)) {
    free(s);
    return 0;
  }
  const uint32_t *vb = s->value + N4_BASE;
  const struct n4_consts k = n4_consts(s->delay);
  for (int j = 0; j + 4 <= n; j += 4) {
    uint32_t w[4], kb[4];
    memcpy(w, in + j, 16);
    vst1q_u32(kb, n4_index(vld1q_f32(in + j), vdupq_n_u32(0), k));
    for (int h = 0; h < 4; ++h)
      out[j + h] = w[h] < UINT32_C(0x47000000) ? n4_float(vb[(int32_t)kb[h]]) : phi0(in[j + h]);
  }
  free(s);
  return 1;
}

#else

struct ldpc_neon4 *ldpc_neon4_create(const struct ldpc_graph *g, int prefetch) {
  (void)g;
  (void)prefetch;
  return NULL;
}
void ldpc_neon4_destroy(struct ldpc_neon4 *s) { (void)s; }
int ldpc_neon4_decode(struct ldpc_neon4 *s, const struct LDPC *ldpc, uint8_t out_char[],
                      const float input[], int *parityCheckCount, float *posterior) {
  (void)s;
  (void)ldpc;
  (void)out_char;
  (void)input;
  (void)parityCheckCount;
  (void)posterior;
  return -1;
}
int ldpc_neon4_phi0_batch(const float *in, float *out, int n) {
  (void)in;
  (void)out;
  (void)n;
  return 0;
}

#endif
