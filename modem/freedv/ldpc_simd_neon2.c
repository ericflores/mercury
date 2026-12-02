/*
  FILE...: ldpc_simd_neon2.c

  NEON, 4 lanes (float32x4_t), of the decoder in ldpc_simd_kernel.h, tuned
  for in-order Cortex-A53 / ARMv7+NEON: direct lane load/store for gather and
  scatter (no stack bounce), integer CLZ+shift key (no int->float->int round
  trip), and 16-byte row loads + 4x4 transpose for phi0.  Built with
  -ffp-contract=off.

  Copyright (C) 2026 Rhizomatica
  SPDX-License-Identifier: LGPL-2.1-or-later
*/
#include "ldpc_simd.h"

#if defined(__ARM_NEON) || defined(__aarch64__)
#include <arm_neon.h>

#define W 4
#define KNAME(x) neon2_##x
typedef float32x4_t V;

static inline uint32x4_t u(V v) { return vreinterpretq_u32_f32(v); }
static inline V f(uint32x4_t v) { return vreinterpretq_f32_u32(v); }

static inline V v_load(const float *p) { return vld1q_f32(p); }
static inline void v_store(float *p, V v) { vst1q_f32(p, v); }
static inline V v_add(V a, V b) { return vaddq_f32(a, b); }
static inline V v_sub(V a, V b) { return vsubq_f32(a, b); }
static inline V v_xor(V a, V b) { return f(veorq_u32(u(a), u(b))); }
static inline V v_and(V a, V b) { return f(vandq_u32(u(a), u(b))); }
static inline V v_or(V a, V b) { return f(vorrq_u32(u(a), u(b))); }
static inline V v_sign(void) { return f(vdupq_n_u32(0x80000000u)); }
static inline V v_abs(V a) { return f(vbicq_u32(u(a), vdupq_n_u32(0x80000000u))); }

static inline unsigned lanebits(uint32x4_t m) {
  static const uint32_t b[4] = {1u, 2u, 4u, 8u};
  uint32x4_t t = vandq_u32(m, vld1q_u32(b));
#if defined(__aarch64__)
  return vaddvq_u32(t);
#else
  uint32x2_t s = vadd_u32(vget_low_u32(t), vget_high_u32(t));
  return vget_lane_u32(vpadd_u32(s, s), 0);
#endif
}
static inline unsigned v_signbits(V a) {
  return lanebits( vreinterpretq_u32_s32(vshrq_n_s32(vreinterpretq_s32_f32(a), 31)) );
}
static inline unsigned v_lt0bits(V a) { return lanebits(vcltq_f32(a, vdupq_n_f32(0.0f))); }
static inline V v_ngt0sign(V a) {
  return f(vbicq_u32(vdupq_n_u32(0x80000000u), vcgtq_f32(a, vdupq_n_f32(0.0f))));
}

static inline V v_gather(const float *base, const int *i) {
  int i0 = i[0], i1 = i[1], i2 = i[2], i3 = i[3];
  const float *p0 = base + i0, *p1 = base + i1;
  const float *p2 = base + i2, *p3 = base + i3;
  float32x2_t lo = vld1_dup_f32(p0);
  float32x2_t hi = vld1_dup_f32(p2);
  lo = vld1_lane_f32(p1, lo, 1);
  hi = vld1_lane_f32(p3, hi, 1);
  return vcombine_f32(lo, hi);
}
static inline void v_scatter(float *base, const int *i, V v) {
  int i0 = i[0], i1 = i[1], i2 = i[2], i3 = i[3];
  float *p0 = base + i0, *p1 = base + i1;
  float *p2 = base + i2, *p3 = base + i3;
  float32x2_t lo = vget_low_f32(v);
  float32x2_t hi = vget_high_f32(v);
  vst1_lane_f32(p0, lo, 0);
  vst1_lane_f32(p1, lo, 1);
  vst1_lane_f32(p2, hi, 0);
  vst1_lane_f32(p3, hi, 1);
}

/* For x in [1, 655359] (< 2^20), (float)x is exact (no mantissa rounding).
 * With z = clz32(x) in [12, 31], exp = 31 - z, and top 6 mantissa bits =
 * ((x << z) >> 25) & 63 = ((x << z) >> 25) - 64:
 *   key = (exp << 6) + mant6 = ((30 - z) << 6) + ((x << z) >> 25)
 *       = (1920 + ((x << z) >> 25)) - (z << 6), bit-for-bit identical to
 * (float_bits((float)x) >> 17) - (127 << 6) over the entire clamped range. */
static inline V v_phi0(V a) {
  int32x4_t xi = vcvtq_s32_f32(vmulq_f32(a, vdupq_n_f32(65536.0f)));
  /* x >= SI16(10.0f), as integers (vcvtq saturates, as the scalar fcvtzs does) */
  uint32x4_t big = vcgeq_s32(xi, vdupq_n_s32(655360));
  xi = vminq_s32(vmaxq_s32(xi, vdupq_n_s32(1)), vdupq_n_s32(655359));

  uint32x4_t ux = vreinterpretq_u32_s32(xi);
  int32x4_t z = vclzq_s32(xi);
  uint32x4_t norm = vshlq_u32(ux, z);
  uint32x4_t m = vsraq_n_u32(vdupq_n_u32(1920u), norm, 25);
  uint32x4_t boff = vshlq_n_u32(vsubq_u32(m, vshlq_n_u32(vreinterpretq_u32_s32(z), 6)), 4);

  const char *lut = (const char *)ldpc_phi0_lut;
#if defined(__aarch64__)
  uint64x2_t b01 = vpaddlq_u32(vuzp1q_u32(boff, vdupq_n_u32(0)));
  uint64x2_t b23 = vpaddlq_u32(vuzp2q_u32(boff, vdupq_n_u32(0)));
  const float *p0 = (const float *)(lut + vgetq_lane_u64(b01, 0));
  const float *p2 = (const float *)(lut + vgetq_lane_u64(b01, 1));
  const float *p1 = (const float *)(lut + vgetq_lane_u64(b23, 0));
  const float *p3 = (const float *)(lut + vgetq_lane_u64(b23, 1));
#else
  const float *p0 = (const float *)(lut + vgetq_lane_u32(boff, 0));
  const float *p1 = (const float *)(lut + vgetq_lane_u32(boff, 1));
  const float *p2 = (const float *)(lut + vgetq_lane_u32(boff, 2));
  const float *p3 = (const float *)(lut + vgetq_lane_u32(boff, 3));
#endif
  float32x4_t r0 = vld1q_f32(p0);
  float32x4_t r1 = vld1q_f32(p1);
  float32x4_t r2 = vld1q_f32(p2);
  float32x4_t r3 = vld1q_f32(p3);

#if defined(__aarch64__)
  float32x4_t a0 = vtrn1q_f32(r0, r1);
  float32x4_t a1 = vtrn2q_f32(r0, r1);
  float32x4_t a2 = vtrn1q_f32(r2, r3);
  float32x4_t a3 = vtrn2q_f32(r2, r3);
  int32x4_t thr = vreinterpretq_s32_f64(vtrn1q_f64(vreinterpretq_f64_f32(a0), vreinterpretq_f64_f32(a2)));
  float32x4_t lo = vreinterpretq_f32_f64(vtrn1q_f64(vreinterpretq_f64_f32(a1), vreinterpretq_f64_f32(a3)));
  float32x4_t hi = vreinterpretq_f32_f64(vtrn2q_f64(vreinterpretq_f64_f32(a0), vreinterpretq_f64_f32(a2)));
#else
  float32x4x2_t t01 = vtrnq_f32(r0, r1);
  float32x4x2_t t23 = vtrnq_f32(r2, r3);
  int32x4_t thr = vreinterpretq_s32_f32(vcombine_f32(vget_low_f32(t01.val[0]), vget_low_f32(t23.val[0])));
  float32x4_t lo = vcombine_f32(vget_low_f32(t01.val[1]), vget_low_f32(t23.val[1]));
  float32x4_t hi = vcombine_f32(vget_high_f32(t01.val[0]), vget_high_f32(t23.val[0]));
#endif

  uint32x4_t ge = vcgeq_s32(xi, thr);
  V res = vbslq_f32(ge, hi, lo);
  return f(vbicq_u32(u(res), big));
}

#include "ldpc_simd_kernel.h"

static const struct ldpc_simd_ops ops = {"neon2", W, neon2_phi0_batch, neon2_decode};
const struct ldpc_simd_ops *ldpc_simd_get_neon2(void) { return &ops; }

#else
const struct ldpc_simd_ops *ldpc_simd_get_neon2(void) { return NULL; }
#endif
