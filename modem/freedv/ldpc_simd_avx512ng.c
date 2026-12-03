/*
  FILE...: ldpc_simd_avx512ng.c

  AVX-512F without gather/scatter, 16 lanes, of the decoder in
  ldpc_simd_kernel.h.  Built with -mavx512f and -ffp-contract=off.  Only
  AVX512F is used (no DQ), replacing hardware gather/scatter with scalar
  loads/stores and 16-byte row loads + quad 4x4 in-lane transposes for CPUs
  where gather/scatter throughput is limited (e.g., AMD Zen 4/5).

  Copyright (C) 2026 Rhizomatica
  SPDX-License-Identifier: LGPL-2.1-or-later
*/
#include "ldpc_simd.h"

#if defined(__AVX512F__)
#include <immintrin.h>

#define W 16
#define KNAME(x) avx512ng_##x
typedef __m512 V;

static inline __m512i bits(V v) { return _mm512_castps_si512(v); }
static inline V fl(__m512i v) { return _mm512_castsi512_ps(v); }

static inline V v_load(const float *p) { return _mm512_load_ps(p); }
static inline void v_store(float *p, V v) { _mm512_store_ps(p, v); }
static inline V v_add(V a, V b) { return _mm512_add_ps(a, b); }
static inline V v_sub(V a, V b) { return _mm512_sub_ps(a, b); }
static inline V v_xor(V a, V b) { return fl(_mm512_xor_si512(bits(a), bits(b))); }
static inline V v_and(V a, V b) { return fl(_mm512_and_si512(bits(a), bits(b))); }
static inline V v_or(V a, V b) { return fl(_mm512_or_si512(bits(a), bits(b))); }
static inline V v_sign(void) { return fl(_mm512_set1_epi32((int)0x80000000u)); }
static inline V v_abs(V a) { return fl(_mm512_andnot_si512(bits(v_sign()), bits(a))); }
static inline unsigned v_signbits(V a) { return (unsigned)_mm512_test_epi32_mask(bits(a), bits(v_sign())); }
static inline unsigned v_lt0bits(V a) { return (unsigned)_mm512_cmp_ps_mask(a, _mm512_setzero_ps(), _CMP_LT_OQ); }
static inline V v_ngt0sign(V a) {
  __mmask16 m = _mm512_cmp_ps_mask(a, _mm512_setzero_ps(), _CMP_NGT_UQ);
  return fl(_mm512_maskz_mov_epi32(m, bits(v_sign())));
}

static inline __m512 pack4x128(__m128 q0, __m128 q1, __m128 q2, __m128 q3) {
  __m512 lo = _mm512_insertf32x4(_mm512_castps128_ps512(q0), q1, 1);
  __m512 hi = _mm512_insertf32x4(_mm512_castps128_ps512(q2), q3, 1);
  return _mm512_shuffle_f32x4(lo, hi, 0x44);
}

static inline V v_gather(const float *base, const int *i) {
  __m128 q0 = _mm_set_ps(base[i[3]], base[i[2]], base[i[1]], base[i[0]]);
  __m128 q1 = _mm_set_ps(base[i[7]], base[i[6]], base[i[5]], base[i[4]]);
  __m128 q2 = _mm_set_ps(base[i[11]], base[i[10]], base[i[9]], base[i[8]]);
  __m128 q3 = _mm_set_ps(base[i[15]], base[i[14]], base[i[13]], base[i[12]]);
  return pack4x128(q0, q1, q2, q3);
}
static inline void v_scatter(float *base, const int *i, V v) {
  float t[16] __attribute__((aligned(64)));
  _mm512_store_ps(t, v);
  for (int l = 0; l < 16; l++) base[i[l]] = t[l];
}

static inline V v_phi0(V a) {
  __m512i xi = _mm512_cvttps_epi32(_mm512_mul_ps(a, _mm512_set1_ps(65536.0f)));
  /* x >= SI16(10.0f), as integers: see ldpc_simd_sse2.c */
  __mmask16 big = _mm512_cmp_epi32_mask(xi, _mm512_set1_epi32(655360), _MM_CMPINT_GE);
  xi = _mm512_min_epi32(_mm512_max_epi32(xi, _mm512_set1_epi32(1)), _mm512_set1_epi32(655359));
  __m512i key = _mm512_sub_epi32(
      _mm512_srli_epi32(bits(_mm512_cvtepi32_ps(xi)), LDPC_PHI0_KEY_SHIFT),
      _mm512_set1_epi32(LDPC_PHI0_KEY_BIAS));

  int k[16] __attribute__((aligned(64)));
  _mm512_store_si512((void *)k, key);

  __m512 r0 = pack4x128(_mm_loadu_ps((const float *)&ldpc_phi0_lut[k[0]]),
                        _mm_loadu_ps((const float *)&ldpc_phi0_lut[k[4]]),
                        _mm_loadu_ps((const float *)&ldpc_phi0_lut[k[8]]),
                        _mm_loadu_ps((const float *)&ldpc_phi0_lut[k[12]]));
  __m512 r1 = pack4x128(_mm_loadu_ps((const float *)&ldpc_phi0_lut[k[1]]),
                        _mm_loadu_ps((const float *)&ldpc_phi0_lut[k[5]]),
                        _mm_loadu_ps((const float *)&ldpc_phi0_lut[k[9]]),
                        _mm_loadu_ps((const float *)&ldpc_phi0_lut[k[13]]));
  __m512 r2 = pack4x128(_mm_loadu_ps((const float *)&ldpc_phi0_lut[k[2]]),
                        _mm_loadu_ps((const float *)&ldpc_phi0_lut[k[6]]),
                        _mm_loadu_ps((const float *)&ldpc_phi0_lut[k[10]]),
                        _mm_loadu_ps((const float *)&ldpc_phi0_lut[k[14]]));
  __m512 r3 = pack4x128(_mm_loadu_ps((const float *)&ldpc_phi0_lut[k[3]]),
                        _mm_loadu_ps((const float *)&ldpc_phi0_lut[k[7]]),
                        _mm_loadu_ps((const float *)&ldpc_phi0_lut[k[11]]),
                        _mm_loadu_ps((const float *)&ldpc_phi0_lut[k[15]]));

  /* Quad 4x4 transpose across the four 128-bit lanes: thr, lo, hi */
  __m512 t0 = _mm512_unpacklo_ps(r0, r1);
  __m512 t1 = _mm512_unpackhi_ps(r0, r1);
  __m512 t2 = _mm512_unpacklo_ps(r2, r3);
  __m512 t3 = _mm512_unpackhi_ps(r2, r3);
  __m512 thr = _mm512_shuffle_ps(t0, t2, _MM_SHUFFLE(1, 0, 1, 0));
  __m512 lo  = _mm512_shuffle_ps(t0, t2, _MM_SHUFFLE(3, 2, 3, 2));
  __m512 hi  = _mm512_shuffle_ps(t1, t3, _MM_SHUFFLE(1, 0, 1, 0));

  __mmask16 ge = _mm512_cmp_epi32_mask(xi, bits(thr), _MM_CMPINT_GE);
  V res = _mm512_mask_blend_ps(ge, lo, hi);
  return _mm512_maskz_mov_ps((__mmask16)~big, res);
}

#include "ldpc_simd_kernel.h"

static const struct ldpc_simd_ops ops = {"avx512ng", W, avx512ng_phi0_batch, avx512ng_decode};
const struct ldpc_simd_ops *ldpc_simd_get_avx512ng(void) { return &ops; }

#else
const struct ldpc_simd_ops *ldpc_simd_get_avx512ng(void) { return NULL; }
#endif
