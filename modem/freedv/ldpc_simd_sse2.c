/*
  FILE...: ldpc_simd_sse2.c

  SSE2, 4 lanes, of the decoder in ldpc_simd_kernel.h.  Built with
  -ffp-contract=off (no FMA exists at SSE2, but the rule is the same for all).

  Copyright (C) 2026 Rhizomatica
  SPDX-License-Identifier: LGPL-2.1-or-later
*/
#include "ldpc_simd.h"

#if defined(__SSE2__)
#include <emmintrin.h>
#include <xmmintrin.h>

#define W 4
#define KNAME(x) sse2_##x
typedef __m128 V;

static inline V v_load(const float *p) { return _mm_load_ps(p); }
static inline void v_store(float *p, V v) { _mm_store_ps(p, v); }
static inline V v_add(V a, V b) { return _mm_add_ps(a, b); }
static inline V v_sub(V a, V b) { return _mm_sub_ps(a, b); }
static inline V v_xor(V a, V b) { return _mm_xor_ps(a, b); }
static inline V v_and(V a, V b) { return _mm_and_ps(a, b); }
static inline V v_or(V a, V b) { return _mm_or_ps(a, b); }
static inline V v_sign(void) { return _mm_set1_ps(-0.0f); }
static inline V v_abs(V a) { return _mm_andnot_ps(v_sign(), a); }
static inline unsigned v_signbits(V a) { return (unsigned)_mm_movemask_ps(a); }
static inline unsigned v_lt0bits(V a) { return (unsigned)_mm_movemask_ps(_mm_cmplt_ps(a, _mm_setzero_ps())); }
static inline V v_ngt0sign(V a) { return _mm_and_ps(_mm_cmpngt_ps(a, _mm_setzero_ps()), v_sign()); }

static inline V v_gather(const float *base, const int *i) {
  return _mm_set_ps(base[i[3]], base[i[2]], base[i[1]], base[i[0]]);
}
static inline void v_scatter(float *base, const int *i, V v) {
  float t[4] __attribute__((aligned(16)));
  _mm_store_ps(t, v);
  base[i[0]] = t[0];
  base[i[1]] = t[1];
  base[i[2]] = t[2];
  base[i[3]] = t[3];
}

/* phi0 exactly: see ldpc_simd.h.  x*65536 and the truncation are phi0.c's
 * (int32_t)(f * (1 << 16)); x < 1 is read as 1 (phi0 is 10 below x = 6). */
static inline V v_phi0(V a) {
  __m128i xi = _mm_cvttps_epi32(_mm_mul_ps(a, _mm_set1_ps(65536.0f)));
  /* x >= SI16(10.0f): 0.  Compared as integers, as phi0.c does, so that an
   * input too big for int32 behaves as the scalar's cvttss2si does (INT_MIN,
   * then the table's 10.0): this is the platform's own scalar result. */
  __m128 big = _mm_castsi128_ps(_mm_cmpgt_epi32(xi, _mm_set1_epi32(655359)));
  /* clamp to the table's rows, 1 .. 655359 (the lanes at 10 and over are
   * zeroed below, but must not index outside the table) */
  __m128i one = _mm_set1_epi32(1), top = _mm_set1_epi32(655359);
  __m128i pos = _mm_cmpgt_epi32(xi, _mm_setzero_si128());
  xi = _mm_or_si128(_mm_and_si128(pos, xi), _mm_andnot_si128(pos, one));
  __m128i over = _mm_cmpgt_epi32(xi, top);
  xi = _mm_or_si128(_mm_and_si128(over, top), _mm_andnot_si128(over, xi));
  __m128i key = _mm_sub_epi32(_mm_srli_epi32(_mm_castps_si128(_mm_cvtepi32_ps(xi)), LDPC_PHI0_KEY_SHIFT),
                              _mm_set1_epi32(LDPC_PHI0_KEY_BIAS));
  int k[4] __attribute__((aligned(16)));
  _mm_store_si128((__m128i *)k, key);
  __m128 r0 = _mm_load_ps((const float *)&ldpc_phi0_lut[k[0]]);
  __m128 r1 = _mm_load_ps((const float *)&ldpc_phi0_lut[k[1]]);
  __m128 r2 = _mm_load_ps((const float *)&ldpc_phi0_lut[k[2]]);
  __m128 r3 = _mm_load_ps((const float *)&ldpc_phi0_lut[k[3]]);
  _MM_TRANSPOSE4_PS(r0, r1, r2, r3); /* r0 thr, r1 lo, r2 hi */
  __m128 lt = _mm_castsi128_ps(_mm_cmpgt_epi32(_mm_castps_si128(r0), xi)); /* thr > x: below the step */
  __m128 res = _mm_or_ps(_mm_and_ps(lt, r1), _mm_andnot_ps(lt, r2));
  return _mm_andnot_ps(big, res);
}

#include "ldpc_simd_kernel.h"

static const struct ldpc_simd_ops ops = {"sse2", W, sse2_phi0_batch, sse2_decode};
const struct ldpc_simd_ops *ldpc_simd_get_sse2(void) { return &ops; }

#else
const struct ldpc_simd_ops *ldpc_simd_get_sse2(void) { return NULL; }
#endif
