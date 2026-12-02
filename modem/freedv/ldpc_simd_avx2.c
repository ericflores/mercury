/*
  FILE...: ldpc_simd_avx2.c

  AVX2, 8 lanes, of the decoder in ldpc_simd_kernel.h.  Built with -mavx2
  and without -mfma, and with -ffp-contract=off.  Only entered when the CPU
  says it has AVX2 (ldpc_flat.c).

  Copyright (C) 2026 Rhizomatica
  SPDX-License-Identifier: LGPL-2.1-or-later
*/
#include "ldpc_simd.h"

#if defined(__AVX2__)
#include <immintrin.h>

#define W 8
#define KNAME(x) avx2_##x
typedef __m256 V;

static inline V v_load(const float *p) { return _mm256_load_ps(p); }
static inline void v_store(float *p, V v) { _mm256_store_ps(p, v); }
static inline V v_add(V a, V b) { return _mm256_add_ps(a, b); }
static inline V v_sub(V a, V b) { return _mm256_sub_ps(a, b); }
static inline V v_xor(V a, V b) { return _mm256_xor_ps(a, b); }
static inline V v_and(V a, V b) { return _mm256_and_ps(a, b); }
static inline V v_or(V a, V b) { return _mm256_or_ps(a, b); }
static inline V v_sign(void) { return _mm256_set1_ps(-0.0f); }
static inline V v_abs(V a) { return _mm256_andnot_ps(v_sign(), a); }
static inline unsigned v_signbits(V a) { return (unsigned)_mm256_movemask_ps(a); }
static inline unsigned v_lt0bits(V a) {
  return (unsigned)_mm256_movemask_ps(_mm256_cmp_ps(a, _mm256_setzero_ps(), _CMP_LT_OQ));
}
static inline V v_ngt0sign(V a) {
  return _mm256_and_ps(_mm256_cmp_ps(a, _mm256_setzero_ps(), _CMP_NGT_UQ), v_sign());
}

static inline V v_gather(const float *base, const int *i) {
  return _mm256_i32gather_ps(base, _mm256_loadu_si256((const __m256i *)i), 4);
}
static inline void v_scatter(float *base, const int *i, V v) {
  float t[8] __attribute__((aligned(32)));
  _mm256_store_ps(t, v);
  for (int l = 0; l < 8; l++) base[i[l]] = t[l];
}

static inline V v_phi0(V a) {
  __m256i xi = _mm256_cvttps_epi32(_mm256_mul_ps(a, _mm256_set1_ps(65536.0f)));
  /* x >= SI16(10.0f), as integers: see ldpc_simd_sse2.c */
  __m256 big = _mm256_castsi256_ps(_mm256_cmpgt_epi32(xi, _mm256_set1_epi32(655359)));
  xi = _mm256_min_epi32(_mm256_max_epi32(xi, _mm256_set1_epi32(1)), _mm256_set1_epi32(655359));
  __m256i key = _mm256_sub_epi32(
      _mm256_srli_epi32(_mm256_castps_si256(_mm256_cvtepi32_ps(xi)), LDPC_PHI0_KEY_SHIFT),
      _mm256_set1_epi32(LDPC_PHI0_KEY_BIAS));
  __m256i ix = _mm256_slli_epi32(key, 2); /* row = 4 words */
  const float *lf = (const float *)ldpc_phi0_lut;
  __m256i thr = _mm256_i32gather_epi32((const int *)lf, ix, 4);
  __m256 lo = _mm256_i32gather_ps(lf + 1, ix, 4);
  __m256 hi = _mm256_i32gather_ps(lf + 2, ix, 4);
  __m256 lt = _mm256_castsi256_ps(_mm256_cmpgt_epi32(thr, xi));
  __m256 res = _mm256_blendv_ps(hi, lo, lt);
  return _mm256_andnot_ps(big, res);
}

#include "ldpc_simd_kernel.h"

static const struct ldpc_simd_ops ops = {"avx2", W, avx2_phi0_batch, avx2_decode};
const struct ldpc_simd_ops *ldpc_simd_get_avx2(void) { return &ops; }

#else
const struct ldpc_simd_ops *ldpc_simd_get_avx2(void) { return NULL; }
#endif
