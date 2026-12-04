/*
  FILE...: ldpc_neon3.c

  A NEON kernel of the flat LDPC decoder written to a specification (the
  reference loop, the kernels of ldpc_simd_neon.c and ldpc_scalar3.c, and the
  Cortex-A53 as the target) and taken as it was received, but for the test
  hook at the end (docs/LDPC-SIMD-FINDINGS.md, "NEON, second round").  Its
  ideas:

  - phi0() as one table load per edge: the index is worked out in the vector
    registers from a fixed-point conversion and two bit lengths, and the sign
    is part of the index (build_values() checks the index against phi0() for
    every argument and refuses the kernel otherwise);
  - phi0 as a pass of its own over a tile of the messages, before and after
    the checks of that tile, so the table loads run over consecutive words
    and no vector is ever loaded from words just stored one by one; the
    variable pass stores arguments, not phi0 values;
  - one 32-bit word per edge, overwritten in place; gathers by lane loads;
  - the frames whose numbers could leave the table's domain (an input of
    16384 or more, infinities, NaN) run scalar loops with phi0() itself.

  ldpc_neon4.c joins this with the plain C kernels' ideas.  The results are
  bit-identical to the stock decoder's (tests/modem/test_ldpc_flat.c).

  Copyright (C) 2026 Rhizomatica
  SPDX-License-Identifier: LGPL-2.1-or-later
*/
#if defined(__ARM_NEON) || defined(__aarch64__)

#include "ldpc_simd.h"
#include "phi0.h"

#include <arm_neon.h>
#include <limits.h>
#include <math.h>
#include <stdint.h>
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

struct ldpc_neon3 {
    struct ldpc_simd *l;
    uint32_t delay;
    uint32_t value[512];       /* positive index | (negative ? 256 : 0) */
    int *ndata;                /* length of each variable group's data prefix */
    int big_degree;
};

static inline float asfloat(uint32_t u)
{
    float x;
    memcpy(&x, &u, 4);
    return x;
}

static inline uint32_t asword(float x)
{
    uint32_t u;
    memcpy(&u, &x, 4);
    return u;
}

AI U uw(F x) { return vreinterpretq_u32_f32(x); }
AI F fw(U x) { return vreinterpretq_f32_u32(x); }

static unsigned zcount(uint32_t x)
{
    return x ? (unsigned)__builtin_clz((unsigned)x) : 32u;
}

/* Only used in construction. q is the nonnegative integer Q16 argument. */
static unsigned table_index(uint32_t q, uint32_t delay)
{
    uint32_t y = q < 65536u ? q : 65536u;
    uint32_t a = y - ((y & delay) != 0);
    uint32_t bin = q >> 12;
    if (bin > 160) bin = 160;
    return 64u - zcount(a) - zcount(y * 46341u) + bin;
}

static float at_q16(uint32_t q)
{
    return phi0((float)q * 0x1p-16f);
}

static int install_value(struct ldpc_neon3 *s, uint32_t q, float x)
{
    unsigned k = table_index(q, s->delay);
    uint32_t w = asword(x);
    if (k >= 256 || !(x >= 0 && x <= 10) || (w & SG)) return 0;
    if (s->value[k] != UINT32_MAX && s->value[k] != w) return 0;
    s->value[k] = w;
    s->value[k + 256] = w | SG;
    return 1;
}

static int build_values(struct ldpc_neon3 *s)
{
    memset(s->value, 0xff, sizeof(s->value));
    s->delay = 0;
    for (unsigned p = 1; p < 65536; p *= 2)
        if (at_q16(p) != at_q16(p + 1)) s->delay |= p;

    for (unsigned q = 0; q < 65536; ++q)
        if (!install_value(s, q, at_q16(q))) return 0;

    /* Here y is constant and only bin can change. The generated
       function is monotone on this domain. */
    for (unsigned b = 16; b < 160; ++b) {
        unsigned q = b << 12;
        float x = at_q16(q);
        if (at_q16(q + 4095) != x || !install_value(s, q, x)) return 0;
    }
    if (at_q16(160u << 12) != 0 || phi0(0x1.fffffep14f) != 0)
        return 0;
    return install_value(s, 160u << 12, 0.0f);
}

AI U signed_index(U w, U delay)
{
    U mag = vbicq_u32(w, vdupq_n_u32(SG));
    U q = vcvtq_n_u32_f32(fw(mag), 16);
    U y = vminq_u32(q, vdupq_n_u32(65536));
    /* vtst is -1 for a nonzero bit intersection. Subtracting 1 from
       a non-power doesn't change its bit length; subtracting 1 from a
       selected power delays that transition by one unit. */
    U a = vaddq_u32(y, vtstq_u32(y, delay));
    U z = vaddq_u32(vclzq_u32(a), vclzq_u32(vmulq_n_u32(y, 46341)));
    U b = vminq_u32(vshrq_n_u32(q, 12), vdupq_n_u32(160));
    U k = vsubq_u32(vaddq_u32(b, vdupq_n_u32(64)), z);
    U sign = vandq_u32(vshrq_n_u32(w, 23), vdupq_n_u32(256));
    return vorrq_u32(k, sign);
}

/* n is a multiple of four. Keep keys in a small forward stream. In
   particular don't construct float vectors by going through float[4]. */
static void map_words(uint32_t *restrict p, size_t n,
                      const uint32_t *restrict val, uint32_t delay)
{
    enum { CHUNK = 128 };
    _Alignas(16) uint32_t keys[CHUNK];
    U dm = vdupq_n_u32(delay);
    while (n) {
        unsigned m = n < CHUNK ? (unsigned)n : CHUNK;
        for (unsigned j = 0; j < m; j += 4)
            vst1q_u32(keys + j, signed_index(vld1q_u32(p + j), dm));
        for (unsigned j = 0; j < m; j += 4) {
            uint32_t a = val[keys[j]],     b = val[keys[j+1]];
            uint32_t c = val[keys[j+2]],   d = val[keys[j+3]];
            p[j] = a; p[j+1] = b; p[j+2] = c; p[j+3] = d;
        }
        n -= m;
        p += m;
    }
}

AI U gather4(const uint32_t *p, const int *i)
{
    U x = vld1q_dup_u32(p + i[0]);
    x = vld1q_lane_u32(p + i[1], x, 1);
    x = vld1q_lane_u32(p + i[2], x, 2);
    return vld1q_lane_u32(p + i[3], x, 3);
}

AI void scatter4(uint32_t *p, const int *i, U x)
{
    vst1q_lane_u32(p + i[0], x, 0);
    vst1q_lane_u32(p + i[1], x, 1);
    vst1q_lane_u32(p + i[2], x, 2);
    vst1q_lane_u32(p + i[3], x, 3);
}

/* fixed is only set for compile-time d <= 8. The other loop can handle
   any d without a degree-sized stack allocation. */
AI U check4(uint32_t *p, int d, int fixed, U bad)
{
    U keep[8];
    U x = vld1q_u32(p);
    if (fixed) keep[0] = x;
    U sg = x;
    F sum = vabsq_f32(fw(x));
    for (int t = 1; t < d; ++t) {
        x = vld1q_u32(p + 4*t);
        if (fixed) keep[t] = x;
        sum = vaddq_f32(sum, vabsq_f32(fw(x)));
        sg = veorq_u32(sg, x);
    }
    bad = vaddq_u32(bad, vshrq_n_u32(sg, 31));
    for (int t = 0; t < d; ++t) {
        x = fixed ? keep[t] : vld1q_u32(p + 4*t);
        F arg = vsubq_f32(sum, vabsq_f32(fw(x)));
        U w = vbslq_u32(vdupq_n_u32(SG), veorq_u32(sg, x), uw(arg));
        vst1q_u32(p + 4*t, w);
    }
    return bad;
}

static int checks(const struct ldpc_neon3 *s, uint32_t *msg)
{
    const struct ldpc_simd *l = s->l;
    U bad = vdupq_n_u32(0);
    for (int gi = 0; gi < l->ncg; ++gi) {
        const struct ldpc_simd_group *g = l->cg + gi;
        int d = g->deg;
        int step = 4*d;
        int tile = 1024 / step;    /* usually just under 4 KiB */
        if (!tile) tile = 1;
        uint32_t *p = msg + g->pos;
        for (int left = g->nvec; left; ) {
            int nv = left < tile ? left : tile;
            size_t words = (size_t)step * nv;
            map_words(p, words, s->value, s->delay);
#define CC(D) case D:                                                    \
            for (int v = 0; v < nv; ++v)                                \
                bad = check4(p + (size_t)v*4*(D), D, 1, bad);           \
            break
            switch (d) {
                CC(3); CC(4); CC(5); CC(6); CC(8);
                default:
                    for (int v = 0; v < nv; ++v)
                        bad = check4(p + (size_t)v*step, d, 0, bad);
                    break;
            }
#undef CC
            map_words(p, words, s->value, s->delay);
            p += words;
            left -= nv;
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

AI void variable4(uint32_t *msg, const int *ix, int d, int fixed,
                  const float *input, float *post)
{
    U keep[8];
    F q = vld1q_f32(input);
    for (int t = 0; t < d; ++t) {
        U c = gather4(msg, ix + 4*t);
        if (fixed) keep[t] = c;
        q = vaddq_f32(q, fw(c));
    }
    vst1q_f32(post, q);
    for (int t = 0; t < d; ++t) {
        U c = fixed ? keep[t] : gather4(msg, ix + 4*t);
        F a = vsubq_f32(q, fw(c));
        U neg = vmvnq_u32(vcgtq_f32(a, vdupq_n_f32(0)));
        scatter4(msg, ix + 4*t, vbslq_u32(vdupq_n_u32(SG), neg, uw(a)));
    }
}

static void variables(struct ldpc_simd *l, uint32_t *msg)
{
    for (int gi = 0; gi < l->nvg; ++gi) {
        const struct ldpc_simd_group *g = l->vg + gi;
        const int *ix = l->gidx + g->ibase;
        float *q = l->q + g->qbase;
        const float *in = l->inp + g->qbase;
        int d = g->deg, nv = g->nvec;
#define VV(D) case D:                                                     \
        for (int v = 0; v < nv; ++v)                                     \
            variable4(msg, ix + (size_t)v*4*(D), D, 1, in+4*v, q+4*v);  \
        break
        switch (d) {
            VV(1); VV(2); VV(3); VV(4); VV(5); VV(6); VV(8);
            default:
                for (int v = 0; v < nv; ++v)
                    variable4(msg, ix + (size_t)v*4*d, d, 0,
                              in+4*v, q+4*v);
                break;
        }
#undef VV
    }
}

static int negative_data(const struct ldpc_neon3 *s)
{
    const struct ldpc_simd *l = s->l;
    for (int g = 0; g < l->nvg; ++g) {
        const float *q = l->q + l->vg[g].qbase;
        for (int k = 0; k < s->ndata[g]; ++k)
            if (q[k] < 0) return 1;
    }
    return 0;
}

/* Scalar exceptional-frame loops. The representation in this mode is
   signed phi VALUES at both iteration boundaries, not signed arguments. */
static int slow_checks(struct ldpc_simd *l, uint32_t *msg)
{
    int good = 0;
    for (int gi = 0; gi < l->ncg; ++gi) {
        const struct ldpc_simd_group *g = l->cg + gi;
        int d = g->deg;
        uint32_t *p = msg + g->pos;
        for (int v = 0; v < g->nvec; ++v, p += 4*d) {
            int lanes = v+1 == g->nvec ? g->nlast : 4;
            for (int h = 0; h < lanes; ++h) {
                uint32_t sg = p[h];
                float sum = asfloat(sg & MAG);
                for (int t = 1; t < d; ++t) {
                    uint32_t x = p[4*t+h];
                    sum += asfloat(x & MAG);
                    sg ^= x;
                }
                good += (sg & SG) == 0;
                for (int t = 0; t < d; ++t) {
                    uint32_t x = p[4*t+h];
                    float m = phi0(sum - asfloat(x & MAG));
                    p[4*t+h] = asword(m) ^ ((sg ^ x) & SG);
                }
            }
        }
    }
    return good;
}

static void slow_variables(struct ldpc_simd *l, uint32_t *msg)
{
    for (int gi = 0; gi < l->nvg; ++gi) {
        const struct ldpc_simd_group *g = l->vg + gi;
        int d = g->deg;
        const int *ix = l->gidx + g->ibase;
        int base = g->qbase;
        for (int v = 0; v < g->nvec; ++v, base += 4, ix += 4*d) {
            int lanes = v+1 == g->nvec ? g->nlast : 4;
            for (int h = 0; h < lanes; ++h) {
                float q = l->inp[base+h];
                for (int t = 0; t < d; ++t)
                    q += asfloat(msg[ix[4*t+h]]);
                l->q[base+h] = q;
                for (int t = 0; t < d; ++t) {
                    int j = ix[4*t+h];
                    float a = q - asfloat(msg[j]);
                    msg[j] = asword(phi0(fabsf(a))) | (a > 0 ? 0u : SG);
                }
            }
        }
    }
}

/* Bound the int arithmetic and workspace sizes in the supplied W=4
   layout builder, and check the unique-edge invariant used by in-place
   gather/update. */
static int graph_ok(const struct ldpc_graph *g)
{
    if (!g || !g->cstart || !g->vstart || !g->vedge ||
        g->M <= 0 || g->N < g->M || g->E <= 0 ||
        g->N > INT_MAX/256 || g->E > INT_MAX/256)
        return 0;
    if (g->cstart[0] || g->vstart[0] ||
        g->cstart[g->M] != g->E || g->vstart[g->N] != g->E)
        return 0;
    for (int j = 0; j < g->M; ++j)
        if (g->cstart[j+1] <= g->cstart[j]) return 0;
    for (int i = 0; i < g->N; ++i)
        if (g->vstart[i+1] < g->vstart[i]) return 0;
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

void ldpc_neon3_destroy(struct ldpc_neon3 *s)
{
    if (s) {
        ldpc_simd_destroy(s->l);
        free(s->ndata);
        free(s);
    }
}

struct ldpc_neon3 *ldpc_neon3_create(const struct ldpc_graph *g)
{
    if (!graph_ok(g)) return NULL;
    struct ldpc_neon3 *s = calloc(1, sizeof(*s));
    if (!s) return NULL;
    s->l = ldpc_simd_create(g, 4);
    if (!s->l || !build_values(s)) goto fail;
    struct ldpc_simd *l = s->l;
    s->ndata = calloc((size_t)l->nvg, sizeof(*s->ndata));
    if (!s->ndata) goto fail;
    s->big_degree = l->maxdv > 1024;
    for (int j = 0; j < l->ncg; ++j)
        if (l->cg[j].deg > 1024) s->big_degree = 1;

    for (int j = 0; j < l->nvg; ++j) {
        const struct ldpc_simd_group *v = l->vg+j;
        int n = 0;
        for (int k = 0; k < v->nvec*4; ++k) {
            int i = l->vperm[v->qbase+k];
            if (i >= 0 && i < l->K) {
                if (n != k) goto fail;   /* not a prefix */
                ++n;
            }
        }
        s->ndata[j] = n;
    }
    return s;
fail:
    ldpc_neon3_destroy(s);
    return NULL;
}

int ldpc_neon3_decode(struct ldpc_neon3 *s, const struct LDPC *ldpc,
                      uint8_t out_char[], const float input[],
                      int *parityCheckCount, float *posterior)
{
    if (!s || ldpc->dec_type != 0) return -1;
    struct ldpc_simd *l = s->l;
    int result = ldpc->max_iter;
    if (result <= 0) {
        memset(out_char, 0, (size_t)l->N);
        return result;
    }

    /* vm is part of malloc'ed raw workspace in ldpc_simd_create. Use
       only uint32_t lvalues for its message slots in this kernel. No
       accesses to cm or cbuf; their reservation is just layout reuse. */
    uint32_t *msg = (uint32_t *)(void *)l->vm;
    int slow = s->big_degree;
#ifndef __aarch64__
    /* AArch32 Advanced SIMD uses round-to-nearest. */
    if (fegetround() != FE_TONEAREST) slow = 1;
#endif
    for (int p = 0; p < l->P; ++p) {
        int i = l->vperm[p];
        float x = i < 0 ? 0.0f : input[i];
        l->inp[p] = x;
        uint32_t m = asword(x) & MAG;
        if (m >= UINT32_C(0x46800000)) slow = 1; /* 16384, incl Inf/NaN */
#ifndef __aarch64__
        if (m && m < UINT32_C(0x00800000)) slow = 1;
#endif
    }

    /* Padding starts +0. No real variable ever addresses a padded
       check lane. All variable padding instead uses the extra Ecp slot. */
    memset(msg, 0, ((size_t)l->Ecp+1)*sizeof(*msg));
    for (int i = 0; i < l->N; ++i) {
        float x = input[i];
        uint32_t w = slow ? asword(phi0(fabsf(x))) : (asword(x) & MAG);
        if (x < 0) w |= SG;
        for (int k = l->vstart[i]; k < l->vstart[i+1]; ++k)
            msg[l->vcp[k]] = w;
    }

    /* Fast path domain: each term's magnitude is <=10. With degrees
       <=1024, |input| < 16384 bounds both |Q| and |Q-c| below 32768.
       Check magnitudes are zero or normal and all nonzero ones are
       >= the smallest positive generated phi value. On ARMv7, without
       subnormal input, adding/subtracting such terms cannot generate
       a nonzero subnormal by cancellation. */
    int early = ldpc->early_stop && ldpc->early_stop_code;
    int tmin = 0, tstall = 0;
    float frac = 0;
    if (early) ldpc_simd_stall_params(&tmin, &tstall, &frac);
    int best = -1, best_iter = 0;
    for (int iter = 0; iter < ldpc->max_iter; ++iter) {
        int good;
        if (slow) {
            good = slow_checks(l, msg);
            slow_variables(l, msg);
        } else {
            good = checks(s, msg);
            variables(l, msg);
        }
        if (!negative_data(s)) {
            result = iter+1;
            break;
        }
        *parityCheckCount = good;
        if (good == l->M) {
            result = iter+1;
            break;
        }
        /* the stock decoder's second stop: the decisions are a codeword */
        if (ldpc_cw_q(l->cw, l->q, sizeof(float))) {
            *parityCheckCount = l->M;
            result = iter+1;
            break;
        }
        if (early) {
            if (good > best) {
                best = good;
                best_iter = iter;
            }
            if (iter+1 >= tmin && iter-best_iter >= tstall &&
                (float)best < frac*(float)l->M) {
                result = iter+1;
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
   four).  The kernel uses the table for non-negative arguments below 32768
   and calls phi0() for any frame that could go beyond; so does this. */
int ldpc_neon3_phi0_batch(const float *in, float *out, int n)
{
    struct ldpc_neon3 *s = calloc(1, sizeof(*s));
    if (!s || !build_values(s)) {
        free(s);
        return 0;
    }
    U dm = vdupq_n_u32(s->delay);
    for (int j = 0; j + 4 <= n; j += 4) {
        uint32_t w[4], k[4];
        memcpy(w, in + j, 16);
        vst1q_u32(k, signed_index(vld1q_u32(w), dm));
        for (int h = 0; h < 4; ++h)
            out[j+h] = w[h] < UINT32_C(0x47000000) ? asfloat(s->value[k[h]]) : phi0(in[j+h]);
    }
    free(s);
    return 1;
}

#else

#include "ldpc_simd.h"
#include "phi0.h"

struct ldpc_neon3;

int ldpc_neon3_phi0_batch(const float *in, float *out, int n)
{
    (void)in; (void)out; (void)n;
    return 0;
}

struct ldpc_neon3 *ldpc_neon3_create(const struct ldpc_graph *g)
{
    (void)g;
    return NULL;
}

void ldpc_neon3_destroy(struct ldpc_neon3 *s)
{
    (void)s;
}

int ldpc_neon3_decode(struct ldpc_neon3 *s, const struct LDPC *ldpc,
                      uint8_t out_char[], const float input[],
                      int *parityCheckCount, float *posterior)
{
    (void)s; (void)ldpc; (void)out_char; (void)input;
    (void)parityCheckCount; (void)posterior;
    return -1;
}

#endif
