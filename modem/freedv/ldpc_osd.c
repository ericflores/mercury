#include "ldpc_osd.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdint.h>
#if defined(__ARM_NEON) || defined(__aarch64__)
#include <arm_neon.h>
#endif
#if defined(__x86_64__) || defined(_M_X64)
#include <immintrin.h>
#endif

struct ldpc_osd {
    int N, M, K, rank, nwords;

    uint64_t *Hraw;        /* M * nwords */
    uint64_t *Rbuf;        /* M * nwords, permuted H working buffer */
    uint64_t *Gbuf;        /* N * nwords, generator rows in permuted coords */
    uint64_t *Gred;        /* N * nwords, redundant-only packed generator rows for free basis */
    uint64_t *Tred;        /* nwords, scratch e0_red ^ Gred[a] */
    uint64_t *e0_red;      /* nwords, order-0 error on redundant positions */
    uint64_t *hy;          /* nwords */
    uint64_t *base;        /* nwords */
    uint64_t *cand;        /* nwords */
    uint64_t *bp;          /* 4 * nwords, 4-bit weight bit-planes for redundant positions */

    int *idx;              /* N : permuted position q -> original position */
    int *piv;              /* N : info position (permuted coord) of generator row k */
    int *is_pivot_h;       /* N */
    int *is_piv_g;         /* N : 1 if permuted position is in MRB */
    int *piv_h_col;        /* M */
    int *pin_perm;         /* N */
    int *sort_scratch;     /* N */
    int *free_rows;        /* N : indices into Gbuf for non-pinned basis rows */
    int *red_pos;          /* N : permuted coords of redundant positions */

    float *w_perm;         /* N : |llr| in permuted coords */
    float *w_red;          /* N : |llr| at redundant positions */
    float *b_base;         /* N : signed basis contribution for free rows */
    int   *q_base;         /* N : lower-bound quantized contribution for free rows */

    int    out_cap;
    int   *best_enc;
    float *best_sc;
};

static inline int bit_get(const uint64_t *v, int i) {
    return (int)((v[i >> 6] >> (i & 63)) & 1ULL);
}

#if defined(__x86_64__) && (defined(__GNUC__) || defined(__clang__))
#define OSD_X86_DISPATCH 1
#endif
#if defined(__ARM_NEON) || defined(__aarch64__)
#define OSD_NEON 1
#endif

/* The path the bit-matrix loops take: 0 scalar (the reference), 1 NEON or
 * AVX2, 2 AVX-512 with VPOPCNTDQ.  Every path returns the same candidates in
 * the same order with the same metrics (tests/modem/test_ldpc_osd.c checks
 * each one against the scalar path).  Detected once; MERCURY_OSD_SIMD=scalar
 * (or avx2) forces a lower path, never one the CPU lacks. */
static int g_osd_path = -1;

static int osd_detect(void) {
#if defined(OSD_X86_DISPATCH)
    __builtin_cpu_init();
    if (__builtin_cpu_supports("avx512f") && __builtin_cpu_supports("avx512vpopcntdq")) return 2;
    if (__builtin_cpu_supports("avx2")) return 1;
    return 0;
#elif defined(OSD_NEON)
    return 1;
#else
    return 0;
#endif
}

static int osd_force(const char *f, int best) {
    if (f == NULL || f[0] == 0) return best;
    if (!strcmp(f, "scalar")) return 0;
    if ((!strcmp(f, "avx2") || !strcmp(f, "neon")) && best > 1) return 1;
    return best;
}

static inline int osd_path(void) {
    if (__builtin_expect(g_osd_path < 0, 0)) g_osd_path = osd_force(getenv("MERCURY_OSD_SIMD"), osd_detect());
    return g_osd_path;
}

const char *ldpc_osd_simd(const char *force) {
    if (force) g_osd_path = osd_force(force, osd_detect());
    int p = osd_path();
#if defined(OSD_X86_DISPATCH)
    return p == 2 ? "avx512" : p == 1 ? "avx2" : "scalar";
#else
    return p ? "neon" : "scalar";
#endif
}

#if defined(OSD_X86_DISPATCH)
__attribute__((target("avx512f")))
static inline void xvec_avx512(uint64_t * restrict dst, const uint64_t * restrict src, int n) {
    int i = 0;
    for (; i + 8 <= n; i += 8)
        _mm512_storeu_si512(dst + i, _mm512_xor_si512(_mm512_loadu_si512(dst + i), _mm512_loadu_si512(src + i)));
    for (; i < n; i++) dst[i] ^= src[i];
}

__attribute__((target("avx2")))
static inline void xvec_avx2(uint64_t * restrict dst, const uint64_t * restrict src, int n) {
    int i = 0;
    for (; i + 4 <= n; i += 4) {
        __m256i d = _mm256_loadu_si256((const __m256i *)(dst + i));
        __m256i s = _mm256_loadu_si256((const __m256i *)(src + i));
        _mm256_storeu_si256((__m256i *)(dst + i), _mm256_xor_si256(d, s));
    }
    for (; i < n; i++) dst[i] ^= src[i];
}
#endif

static inline void xvec(uint64_t * restrict dst, const uint64_t * restrict src, int n) {
    int i = 0;
#if defined(OSD_NEON)
    if (osd_path() >= 1) {
    for (; i + 4 <= n; i += 4) {
        uint64x2_t d0 = vld1q_u64(dst + i),     s0 = vld1q_u64(src + i);
        uint64x2_t d1 = vld1q_u64(dst + i + 2), s1 = vld1q_u64(src + i + 2);
        vst1q_u64(dst + i,     veorq_u64(d0, s0));
        vst1q_u64(dst + i + 2, veorq_u64(d1, s1));
    }
    for (; i + 2 <= n; i += 2)
        vst1q_u64(dst + i, veorq_u64(vld1q_u64(dst + i), vld1q_u64(src + i)));
    }
#elif defined(OSD_X86_DISPATCH)
    int xm = osd_path();
    if (xm == 2) { xvec_avx512(dst, src, n); return; }
    if (xm == 1) { xvec_avx2(dst, src, n); return; }
#endif
    for (; i < n; i++) dst[i] ^= src[i];
}

/* Merge-sort idx by |reliab| descending; then stable-partition pinned to front. */
static void sort_positions(int *idx, int *tmp, const float *reliab, const unsigned char *pinned, int N) {
    for (int i = 0; i < N; i++) idx[i] = i;
    for (int width = 1; width < N; width <<= 1) {
        for (int l = 0; l < N; l += 2 * width) {
            int m = l + width < N ? l + width : N;
            int r = l + 2 * width < N ? l + 2 * width : N;
            int p = l, q = m, k = l;
            while (p < m && q < r) {
                float ap = fabsf(reliab[idx[p]]);
                float aq = fabsf(reliab[idx[q]]);
                if (ap >= aq) tmp[k++] = idx[p++];
                else          tmp[k++] = idx[q++];
            }
            while (p < m) tmp[k++] = idx[p++];
            while (q < r) tmp[k++] = idx[q++];
        }
        memcpy(idx, tmp, sizeof(int) * (size_t)N);
    }
    if (pinned) {
        int np = 0;
        for (int i = 0; i < N; i++) if (pinned[idx[i]]) tmp[np++] = idx[i];
        for (int i = 0; i < N; i++) if (!pinned[idx[i]]) tmp[np++] = idx[i];
        memcpy(idx, tmp, sizeof(int) * (size_t)N);
    }
}

static void permute_h(uint64_t *Rperm, const uint64_t *Hraw, const int *idx, int M, int N, int nwords) {
    memset(Rperm, 0, sizeof(uint64_t) * (size_t)M * (size_t)nwords);
    for (int q = 0; q < N; q++) {
        int orig = idx[q];
        int ow = orig >> 6;
        uint64_t omask = 1ULL << (orig & 63);
        int qw = q >> 6;
        uint64_t qmask = 1ULL << (q & 63);
        const uint64_t *src = Hraw + ow;
        uint64_t *dst = Rperm + qw;
        for (int m = 0; m < M; m++) {
            if (*src & omask) *dst |= qmask;
            src += nwords;
            dst += nwords;
        }
    }
}

#define RREF_H_LOOP(XOR_FN) do { \
    int r = 0; \
    for (int q = N - 1; q >= 0 && r < M; q--) { \
        if (pin_perm && pin_perm[q]) continue; \
        int qw = q >> 6; \
        uint64_t qm = 1ULL << (q & 63); \
        int s = -1; \
        for (int k = r; k < M; k++) { \
            if (Rperm[(size_t)k * nwords + qw] & qm) { s = k; break; } \
        } \
        if (s < 0) continue; \
        if (s != r) { \
            uint64_t *a = Rperm + (size_t)s * nwords; \
            uint64_t *b = Rperm + (size_t)r * nwords; \
            for (int w = 0; w < nwords; w++) { uint64_t t = a[w]; a[w] = b[w]; b[w] = t; } \
        } \
        const uint64_t *rp = Rperm + (size_t)r * nwords; \
        for (int k = 0; k < M; k++) { \
            if (k == r) continue; \
            uint64_t *row = Rperm + (size_t)k * nwords; \
            if (row[qw] & qm) XOR_FN(row, rp, nwords); \
        } \
        piv_h_col[r] = q; \
        is_pivot_h[q] = 1; \
        r++; \
    } \
    return r; \
} while (0)

#if defined(OSD_X86_DISPATCH)
__attribute__((target("avx512f")))
static int rref_h_avx512(uint64_t *Rperm, int M, int N, int nwords,
                         int *piv_h_col, int *is_pivot_h, const int *pin_perm) {
    RREF_H_LOOP(xvec_avx512);
}
__attribute__((target("avx2")))
static int rref_h_avx2(uint64_t *Rperm, int M, int N, int nwords,
                       int *piv_h_col, int *is_pivot_h, const int *pin_perm) {
    RREF_H_LOOP(xvec_avx2);
}
#endif

static int rref_h(uint64_t *Rperm, int M, int N, int nwords,
                  int *piv_h_col, int *is_pivot_h, const int *pin_perm) {
#if defined(OSD_X86_DISPATCH)
    int xm = osd_path();
    if (xm == 2) return rref_h_avx512(Rperm, M, N, nwords, piv_h_col, is_pivot_h, pin_perm);
    if (xm == 1) return rref_h_avx2(Rperm, M, N, nwords, piv_h_col, is_pivot_h, pin_perm);
#endif
    RREF_H_LOOP(xvec);
}

/* Note: when non-pivots j are strictly to the left of all H-pivots p_r ( standard case ),
 * the resulting G is already in canonical RREF! We check and skip rref_g when true. */
static int build_generator(uint64_t *G, const uint64_t *Rperm, int nwords, int N, int rank,
                           const int *piv_h_col, const int *is_pivot_h, int *piv) {
    int g = 0;
    int min_hpiv = N;
    for (int r = 0; r < rank; r++) {
        if (piv_h_col[r] < min_hpiv) min_hpiv = piv_h_col[r];
    }
    int max_nonpiv = -1;
    for (int j = 0; j < N; j++) {
        if (is_pivot_h[j]) continue;
        if (j > max_nonpiv) max_nonpiv = j;
        piv[g] = j;
        uint64_t *row = G + (size_t)g * nwords;
        memset(row, 0, sizeof(uint64_t) * (size_t)nwords);
        row[j >> 6] |= 1ULL << (j & 63);
        int jw = j >> 6;
        uint64_t jm = 1ULL << (j & 63);
        for (int r = 0; r < rank; r++) {
            if (Rperm[(size_t)r * nwords + jw] & jm) {
                int p = piv_h_col[r];
                row[p >> 6] |= 1ULL << (p & 63);
            }
        }
        g++;
    }
    return (max_nonpiv < min_hpiv); /* 1 if already canonical RREF */
}

static int rref_g(uint64_t *G, int K, int N, int nwords, int *piv) {
    int r = 0;
    for (int q = 0; q < N && r < K; q++) {
        int qw = q >> 6;
        uint64_t qm = 1ULL << (q & 63);
        int s = -1;
        for (int k = r; k < K; k++) {
            if (G[(size_t)k * nwords + qw] & qm) { s = k; break; }
        }
        if (s < 0) continue;
        if (s != r) {
            uint64_t *a = G + (size_t)s * nwords;
            uint64_t *b = G + (size_t)r * nwords;
            for (int w = 0; w < nwords; w++) { uint64_t t = a[w]; a[w] = b[w]; b[w] = t; }
        }
        const uint64_t *rp = G + (size_t)r * nwords;
        for (int k = 0; k < K; k++) {
            if (k == r) continue;
            uint64_t *row = G + (size_t)k * nwords;
            if (row[qw] & qm) xvec(row, rp, nwords);
        }
        piv[r++] = q;
    }
    return r;
}

ldpc_osd_t *ldpc_osd_new(int N, int M, const int *row_start, const int *row_cols) {
    if (N <= 0 || M < 0 || N > 16200 + 64) return NULL;
    ldpc_osd_t *o = calloc(1, sizeof(*o));
    if (!o) return NULL;
    o->N = N;
    o->M = M;
    o->nwords = (N + 63) / 64;
    o->out_cap = N + 64;

    size_t w = (size_t)o->nwords;
    o->Hraw         = calloc((size_t)M * w, sizeof(uint64_t));
    o->Rbuf         = calloc((size_t)M * w, sizeof(uint64_t));
    o->Gbuf         = calloc((size_t)N * w, sizeof(uint64_t));
    o->Gred         = calloc((size_t)N * w, sizeof(uint64_t));
    o->Tred         = calloc(w, sizeof(uint64_t));
    o->e0_red       = calloc(w, sizeof(uint64_t));
    o->hy           = calloc(w, sizeof(uint64_t));
    o->base         = calloc(w, sizeof(uint64_t));
    o->cand         = calloc(w, sizeof(uint64_t));
    o->bp           = calloc(4 * w, sizeof(uint64_t));

    o->idx          = calloc((size_t)N, sizeof(int));
    o->piv          = calloc((size_t)N, sizeof(int));
    o->is_pivot_h   = calloc((size_t)N, sizeof(int));
    o->is_piv_g     = calloc((size_t)N, sizeof(int));
    o->piv_h_col    = calloc((size_t)M, sizeof(int));
    o->pin_perm     = calloc((size_t)N, sizeof(int));
    o->sort_scratch = calloc((size_t)N, sizeof(int));
    o->free_rows    = calloc((size_t)N, sizeof(int));
    o->red_pos      = calloc((size_t)N, sizeof(int));

    o->w_perm       = calloc((size_t)N, sizeof(float));
    o->w_red        = calloc((size_t)N, sizeof(float));
    o->b_base       = calloc((size_t)N, sizeof(float));
    o->q_base       = calloc((size_t)N, sizeof(int));

    o->best_enc     = calloc((size_t)o->out_cap, sizeof(int));
    o->best_sc      = calloc((size_t)o->out_cap, sizeof(float));

    if (!o->Hraw || !o->Rbuf || !o->Gbuf || !o->Gred || !o->Tred || !o->e0_red
        || !o->hy || !o->base || !o->cand || !o->bp || !o->idx || !o->piv
        || !o->is_pivot_h || !o->is_piv_g || !o->piv_h_col || !o->pin_perm
        || !o->sort_scratch || !o->free_rows || !o->red_pos || !o->w_perm
        || !o->w_red || !o->b_base || !o->q_base || !o->best_enc || !o->best_sc) {
        ldpc_osd_free(o);
        return NULL;
    }

    for (int m = 0; m < M; m++) {
        int s = row_start[m], e = row_start[m + 1];
        uint64_t *row = o->Hraw + (size_t)m * w;
        for (int t = s; t < e; t++) {
            int c = row_cols[t];
            if (c < 0 || c >= N) { ldpc_osd_free(o); return NULL; }
            row[c >> 6] |= 1ULL << (c & 63);
        }
    }

    memcpy(o->Rbuf, o->Hraw, (size_t)M * w * sizeof(uint64_t));
    memset(o->is_pivot_h, 0, (size_t)N * sizeof(int));
    o->rank = rref_h(o->Rbuf, M, N, o->nwords, o->piv_h_col, o->is_pivot_h, NULL);
    o->K = N - o->rank;
    return o;
}

void ldpc_osd_free(ldpc_osd_t *o) {
    if (!o) return;
    free(o->Hraw); free(o->Rbuf); free(o->Gbuf); free(o->Gred);
    free(o->Tred); free(o->e0_red); free(o->hy); free(o->base);
    free(o->cand); free(o->bp);
    free(o->idx); free(o->piv); free(o->is_pivot_h); free(o->is_piv_g);
    free(o->piv_h_col); free(o->pin_perm); free(o->sort_scratch);
    free(o->free_rows); free(o->red_pos);
    free(o->w_perm); free(o->w_red); free(o->b_base); free(o->q_base);
    free(o->best_enc); free(o->best_sc);
    free(o);
}

static inline void topk_insert(int *best_enc, float *best_sc, int *n, int cap,
                               float *worst, int enc, float sc) {
    if (*n < cap) {
        int i = (*n)++;
        while (i > 0 && best_sc[i - 1] > sc) {
            best_sc[i] = best_sc[i - 1];
            best_enc[i] = best_enc[i - 1];
            i--;
        }
        best_sc[i] = sc;
        best_enc[i] = enc;
        *worst = (*n == cap) ? best_sc[cap - 1] : 1e30f;
    } else if (sc < *worst) {
        int i = cap - 1;
        while (i > 0 && best_sc[i - 1] > sc) {
            best_sc[i] = best_sc[i - 1];
            best_enc[i] = best_enc[i - 1];
            i--;
        }
        best_sc[i] = sc;
        best_enc[i] = enc;
        *worst = best_sc[cap - 1];
    }
}

static inline float exact_red_score(const uint64_t *e_red, const float *w_red, int rwords,
                                    float base_sc, float cutoff) {
    float s = base_sc;
    for (int w = 0; w < rwords; w++) {
        uint64_t v = e_red[w];
        const float *wb = w_red + (w << 6);
        while (v) {
            s += wb[__builtin_ctzll(v)];
            v &= v - 1;
        }
        if (s >= cutoff) return s;
    }
    return s;
}

static inline float exact_red_xor_score(const uint64_t *ta, const uint64_t *gb,
                                        const float *w_red, int rwords,
                                        float base_sc, float cutoff) {
    float s = base_sc;
    for (int w = 0; w < rwords; w++) {
        uint64_t v = ta[w] ^ gb[w];
        const float *wb = w_red + (w << 6);
        while (v) {
            s += wb[__builtin_ctzll(v)];
            v &= v - 1;
        }
        if (s >= cutoff) return s;
    }
    return s;
}

static inline void order2_search_scalar(ldpc_osd_t *o, int nfree, int rwords, int max_out,
                                        float mrb_e0, float scale, int *best_n, float *worst) {
    const uint64_t *bp0 = o->bp, *bp1 = bp0 + rwords, *bp2 = bp0 + 2 * rwords, *bp3 = bp0 + 3 * rwords;
    int q_mrb0 = (int)floorf(mrb_e0 * scale);
    int q_thresh = (scale > 0.0f && *worst < 1e29f) ? ((int)(*worst * scale) + 1) : 0x3fffffff;

    for (int a = 0; a < nfree - 1; a++) {
        float ba = mrb_e0 + o->b_base[a];
        if (ba + o->b_base[a + 1] >= *worst) break;

        const uint64_t *ga = o->Gred + (size_t)a * rwords;
        for (int w = 0; w < rwords; w++) o->Tred[w] = o->e0_red[w] ^ ga[w];
        int qa = q_mrb0 + o->q_base[a];

        for (int b = a + 1; b < nfree; b++) {
            float bab = ba + o->b_base[b];
            if (bab >= *worst) break;

            const uint64_t *gb = o->Gred + (size_t)b * rwords;
            int qs = qa + o->q_base[b];
            int w = 0;
            for (; w + 3 < rwords; w += 4) {
                uint64_t v0 = o->Tred[w] ^ gb[w], v1 = o->Tred[w + 1] ^ gb[w + 1];
                uint64_t v2 = o->Tred[w + 2] ^ gb[w + 2], v3 = o->Tred[w + 3] ^ gb[w + 3];
                int p0 = __builtin_popcountll(v0 & bp0[w]) + __builtin_popcountll(v1 & bp0[w + 1])
                       + __builtin_popcountll(v2 & bp0[w + 2]) + __builtin_popcountll(v3 & bp0[w + 3]);
                int p1 = __builtin_popcountll(v0 & bp1[w]) + __builtin_popcountll(v1 & bp1[w + 1])
                       + __builtin_popcountll(v2 & bp1[w + 2]) + __builtin_popcountll(v3 & bp1[w + 3]);
                int p2 = __builtin_popcountll(v0 & bp2[w]) + __builtin_popcountll(v1 & bp2[w + 1])
                       + __builtin_popcountll(v2 & bp2[w + 2]) + __builtin_popcountll(v3 & bp2[w + 3]);
                int p3 = __builtin_popcountll(v0 & bp3[w]) + __builtin_popcountll(v1 & bp3[w + 1])
                       + __builtin_popcountll(v2 & bp3[w + 2]) + __builtin_popcountll(v3 & bp3[w + 3]);
                qs += p0 + (p1 << 1) + (p2 << 2) + (p3 << 3);
                if (qs > q_thresh) goto next_b;
            }
            for (; w < rwords; w++) {
                uint64_t v = o->Tred[w] ^ gb[w];
                qs += __builtin_popcountll(v & bp0[w]) + (__builtin_popcountll(v & bp1[w]) << 1)
                    + (__builtin_popcountll(v & bp2[w]) << 2) + (__builtin_popcountll(v & bp3[w]) << 3);
            }
            if (qs > q_thresh) continue;

            float s = exact_red_xor_score(o->Tred, gb, o->w_red, rwords, bab, *worst);
            if (s < *worst || *best_n < max_out) {
                topk_insert(o->best_enc, o->best_sc, best_n, max_out, worst, nfree + a * nfree + b, s);
                if (scale > 0.0f && *worst < 1e29f) q_thresh = (int)(*worst * scale) + 1;
            }
        next_b:;
        }
    }
}

#if defined(__ARM_NEON) || defined(__aarch64__)
static inline void order2_search_neon(ldpc_osd_t *o, int nfree, int rwords, int max_out,
                                      float mrb_e0, float scale, int *best_n, float *worst) {
    const uint64_t *bp0 = o->bp, *bp1 = bp0 + rwords, *bp2 = bp0 + 2 * rwords, *bp3 = bp0 + 3 * rwords;
    int q_mrb0 = (int)floorf(mrb_e0 * scale);
    int q_thresh = (scale > 0.0f && *worst < 1e29f) ? ((int)(*worst * scale) + 1) : 0x3fffffff;

    for (int a = 0; a < nfree - 1; a++) {
        float ba = mrb_e0 + o->b_base[a];
        if (ba + o->b_base[a + 1] >= *worst) break;

        const uint64_t *ga = o->Gred + (size_t)a * rwords;
        int w0 = 0;
        for (; w0 + 2 <= rwords; w0 += 2)
            vst1q_u64(o->Tred + w0, veorq_u64(vld1q_u64(o->e0_red + w0), vld1q_u64(ga + w0)));
        for (; w0 < rwords; w0++) o->Tred[w0] = o->e0_red[w0] ^ ga[w0];
        int qa = q_mrb0 + o->q_base[a];

        for (int b = a + 1; b < nfree; b++) {
            float bab = ba + o->b_base[b];
            if (bab >= *worst) break;

            const uint64_t *gb = o->Gred + (size_t)b * rwords;
            int qs = qa + o->q_base[b];
            int w = 0;
            /* Per-byte weighted popcount <= 15*8 = 120; 2 vectors (4 words) <= 240 fits in uint8_t! */
            for (; w + 4 <= rwords; w += 4) {
                uint8x16_t v0 = vreinterpretq_u8_u64(veorq_u64(vld1q_u64(o->Tred + w),     vld1q_u64(gb + w)));
                uint8x16_t v1 = vreinterpretq_u8_u64(veorq_u64(vld1q_u64(o->Tred + w + 2), vld1q_u64(gb + w + 2)));
                uint8x16_t c0 = vaddq_u8(vcntq_u8(vandq_u8(v0, vreinterpretq_u8_u64(vld1q_u64(bp0 + w)))),
                                         vcntq_u8(vandq_u8(v1, vreinterpretq_u8_u64(vld1q_u64(bp0 + w + 2)))));
                uint8x16_t c1 = vaddq_u8(vcntq_u8(vandq_u8(v0, vreinterpretq_u8_u64(vld1q_u64(bp1 + w)))),
                                         vcntq_u8(vandq_u8(v1, vreinterpretq_u8_u64(vld1q_u64(bp1 + w + 2)))));
                uint8x16_t c2 = vaddq_u8(vcntq_u8(vandq_u8(v0, vreinterpretq_u8_u64(vld1q_u64(bp2 + w)))),
                                         vcntq_u8(vandq_u8(v1, vreinterpretq_u8_u64(vld1q_u64(bp2 + w + 2)))));
                uint8x16_t c3 = vaddq_u8(vcntq_u8(vandq_u8(v0, vreinterpretq_u8_u64(vld1q_u64(bp3 + w)))),
                                         vcntq_u8(vandq_u8(v1, vreinterpretq_u8_u64(vld1q_u64(bp3 + w + 2)))));
                uint8x16_t ws = vaddq_u8(vaddq_u8(c0, vshlq_n_u8(c1, 1)),
                                         vaddq_u8(vshlq_n_u8(c2, 2), vshlq_n_u8(c3, 3)));
#if defined(__aarch64__)
                qs += (int)vaddlvq_u8(ws);
#else
                uint64x2_t s64 = vpaddlq_u32(vpaddlq_u16(vpaddlq_u8(ws)));
                qs += (int)(vgetq_lane_u64(s64, 0) + vgetq_lane_u64(s64, 1));
#endif
                if (qs > q_thresh) goto next_b;
            }
            for (; w + 2 <= rwords; w += 2) {
                uint8x16_t v0 = vreinterpretq_u8_u64(veorq_u64(vld1q_u64(o->Tred + w), vld1q_u64(gb + w)));
                uint8x16_t c0 = vcntq_u8(vandq_u8(v0, vreinterpretq_u8_u64(vld1q_u64(bp0 + w))));
                uint8x16_t c1 = vcntq_u8(vandq_u8(v0, vreinterpretq_u8_u64(vld1q_u64(bp1 + w))));
                uint8x16_t c2 = vcntq_u8(vandq_u8(v0, vreinterpretq_u8_u64(vld1q_u64(bp2 + w))));
                uint8x16_t c3 = vcntq_u8(vandq_u8(v0, vreinterpretq_u8_u64(vld1q_u64(bp3 + w))));
                uint8x16_t ws = vaddq_u8(vaddq_u8(c0, vshlq_n_u8(c1, 1)),
                                         vaddq_u8(vshlq_n_u8(c2, 2), vshlq_n_u8(c3, 3)));
#if defined(__aarch64__)
                qs += (int)vaddlvq_u8(ws);
#else
                uint64x2_t s64 = vpaddlq_u32(vpaddlq_u16(vpaddlq_u8(ws)));
                qs += (int)(vgetq_lane_u64(s64, 0) + vgetq_lane_u64(s64, 1));
#endif
            }
            for (; w < rwords; w++) {
                uint64_t v = o->Tred[w] ^ gb[w];
                qs += __builtin_popcountll(v & bp0[w]) + (__builtin_popcountll(v & bp1[w]) << 1)
                    + (__builtin_popcountll(v & bp2[w]) << 2) + (__builtin_popcountll(v & bp3[w]) << 3);
            }
            if (qs > q_thresh) continue;

            float s = exact_red_xor_score(o->Tred, gb, o->w_red, rwords, bab, *worst);
            if (s < *worst || *best_n < max_out) {
                topk_insert(o->best_enc, o->best_sc, best_n, max_out, worst, nfree + a * nfree + b, s);
                if (scale > 0.0f && *worst < 1e29f) q_thresh = (int)(*worst * scale) + 1;
            }
        next_b:;
        }
    }
}
#endif

#if defined(OSD_X86_DISPATCH)
__attribute__((target("avx512f,avx512vpopcntdq")))
static void order2_search_avx512(ldpc_osd_t *o, int nfree, int rwords, int max_out,
                                 float mrb_e0, float scale, int *best_n, float *worst) {
    const uint64_t *bp0 = o->bp, *bp1 = bp0 + rwords, *bp2 = bp0 + 2 * rwords, *bp3 = bp0 + 3 * rwords;
    int q_mrb0 = (int)floorf(mrb_e0 * scale);
    int q_thresh = (scale > 0.0f && *worst < 1e29f) ? ((int)(*worst * scale) + 1) : 0x3fffffff;

    for (int a = 0; a < nfree - 1; a++) {
        float ba = mrb_e0 + o->b_base[a];
        if (ba + o->b_base[a + 1] >= *worst) break;

        const uint64_t *ga = o->Gred + (size_t)a * rwords;
        for (int w = 0; w < rwords; w++) o->Tred[w] = o->e0_red[w] ^ ga[w];
        int qa = q_mrb0 + o->q_base[a];

        for (int b = a + 1; b < nfree; b++) {
            float bab = ba + o->b_base[b];
            if (bab >= *worst) break;

            const uint64_t *gb = o->Gred + (size_t)b * rwords;
            int qs = qa + o->q_base[b];
            int w = 0;
            for (; w + 8 <= rwords; w += 8) {
                __m512i v = _mm512_xor_si512(_mm512_loadu_si512(o->Tred + w), _mm512_loadu_si512(gb + w));
                __m512i c0 = _mm512_popcnt_epi64(_mm512_and_si512(v, _mm512_loadu_si512(bp0 + w)));
                __m512i c1 = _mm512_popcnt_epi64(_mm512_and_si512(v, _mm512_loadu_si512(bp1 + w)));
                __m512i c2 = _mm512_popcnt_epi64(_mm512_and_si512(v, _mm512_loadu_si512(bp2 + w)));
                __m512i c3 = _mm512_popcnt_epi64(_mm512_and_si512(v, _mm512_loadu_si512(bp3 + w)));
                __m512i acc = _mm512_add_epi64(_mm512_add_epi64(c0, _mm512_slli_epi64(c1, 1)),
                                               _mm512_add_epi64(_mm512_slli_epi64(c2, 2), _mm512_slli_epi64(c3, 3)));
                qs += (int)_mm512_reduce_add_epi64(acc);
                if (qs > q_thresh) goto next_b;
            }
            for (; w < rwords; w++) {
                uint64_t v = o->Tred[w] ^ gb[w];
                qs += __builtin_popcountll(v & bp0[w]) + (__builtin_popcountll(v & bp1[w]) << 1)
                    + (__builtin_popcountll(v & bp2[w]) << 2) + (__builtin_popcountll(v & bp3[w]) << 3);
            }
            if (qs > q_thresh) continue;

            float s = exact_red_xor_score(o->Tred, gb, o->w_red, rwords, bab, *worst);
            if (s < *worst || *best_n < max_out) {
                topk_insert(o->best_enc, o->best_sc, best_n, max_out, worst, nfree + a * nfree + b, s);
                if (scale > 0.0f && *worst < 1e29f) q_thresh = (int)(*worst * scale) + 1;
            }
        next_b:;
        }
    }
}

__attribute__((target("avx2")))
static inline __m256i popcnt256_u8(__m256i v, __m256i lut, __m256i low_mask) {
    __m256i lo = _mm256_and_si256(v, low_mask);
    __m256i hi = _mm256_and_si256(_mm256_srli_epi16(v, 4), low_mask);
    return _mm256_add_epi8(_mm256_shuffle_epi8(lut, lo), _mm256_shuffle_epi8(lut, hi));
}

__attribute__((target("avx2")))
static void order2_search_avx2(ldpc_osd_t *o, int nfree, int rwords, int max_out,
                               float mrb_e0, float scale, int *best_n, float *worst) {
    const uint64_t *bp0 = o->bp, *bp1 = bp0 + rwords, *bp2 = bp0 + 2 * rwords, *bp3 = bp0 + 3 * rwords;
    const __m256i lut = _mm256_setr_epi8(0,1,1,2,1,2,2,3,1,2,2,3,2,3,3,4, 0,1,1,2,1,2,2,3,1,2,2,3,2,3,3,4);
    const __m256i low_mask = _mm256_set1_epi8(0x0f), zero = _mm256_setzero_si256();
    int q_mrb0 = (int)floorf(mrb_e0 * scale);
    int q_thresh = (scale > 0.0f && *worst < 1e29f) ? ((int)(*worst * scale) + 1) : 0x3fffffff;

    for (int a = 0; a < nfree - 1; a++) {
        float ba = mrb_e0 + o->b_base[a];
        if (ba + o->b_base[a + 1] >= *worst) break;

        const uint64_t *ga = o->Gred + (size_t)a * rwords;
        for (int w = 0; w < rwords; w++) o->Tred[w] = o->e0_red[w] ^ ga[w];
        int qa = q_mrb0 + o->q_base[a];

        for (int b = a + 1; b < nfree; b++) {
            float bab = ba + o->b_base[b];
            if (bab >= *worst) break;

            const uint64_t *gb = o->Gred + (size_t)b * rwords;
            int qs = qa + o->q_base[b];
            int w = 0;
            for (; w + 4 <= rwords; w += 4) {
                __m256i v = _mm256_xor_si256(_mm256_loadu_si256((const __m256i *)(o->Tred + w)),
                                             _mm256_loadu_si256((const __m256i *)(gb + w)));
                __m256i c0 = popcnt256_u8(_mm256_and_si256(v, _mm256_loadu_si256((const __m256i *)(bp0 + w))), lut, low_mask);
                __m256i c1 = popcnt256_u8(_mm256_and_si256(v, _mm256_loadu_si256((const __m256i *)(bp1 + w))), lut, low_mask);
                __m256i c2 = popcnt256_u8(_mm256_and_si256(v, _mm256_loadu_si256((const __m256i *)(bp2 + w))), lut, low_mask);
                __m256i c3 = popcnt256_u8(_mm256_and_si256(v, _mm256_loadu_si256((const __m256i *)(bp3 + w))), lut, low_mask);
                /* Max byte value <= 8 + 16 + 32 + 64 = 120: no byte overflow, shift epi16 is exact */
                __m256i ws = _mm256_add_epi8(_mm256_add_epi8(c0, _mm256_slli_epi16(c1, 1)),
                                             _mm256_add_epi8(_mm256_slli_epi16(c2, 2), _mm256_slli_epi16(c3, 3)));
                __m256i sad = _mm256_sad_epu8(ws, zero);
                __m128i s128 = _mm_add_epi64(_mm256_castsi256_si128(sad), _mm256_extracti128_si256(sad, 1));
                qs += (int)(_mm_cvtsi128_si64(s128) + _mm_extract_epi64(s128, 1));
                if (qs > q_thresh) goto next_b;
            }
            for (; w < rwords; w++) {
                uint64_t v = o->Tred[w] ^ gb[w];
                qs += __builtin_popcountll(v & bp0[w]) + (__builtin_popcountll(v & bp1[w]) << 1)
                    + (__builtin_popcountll(v & bp2[w]) << 2) + (__builtin_popcountll(v & bp3[w]) << 3);
            }
            if (qs > q_thresh) continue;

            float s = exact_red_xor_score(o->Tred, gb, o->w_red, rwords, bab, *worst);
            if (s < *worst || *best_n < max_out) {
                topk_insert(o->best_enc, o->best_sc, best_n, max_out, worst, nfree + a * nfree + b, s);
                if (scale > 0.0f && *worst < 1e29f) q_thresh = (int)(*worst * scale) + 1;
            }
        next_b:;
        }
    }
}
#endif

int ldpc_osd_decode(ldpc_osd_t *o,
                    const float *reliab, const float *llr, const unsigned char *pinned,
                    int order, int max_out,
                    unsigned char *out, float *metric_out) {
    if (!o || !reliab || !llr || !out || !metric_out || max_out <= 0) return 0;
    if (order < 0) order = 0;
    if (order > 2) order = 2;
    if (max_out > o->out_cap) max_out = o->out_cap;

    const int N = o->N, M = o->M, nw = o->nwords, rank = o->rank;

    /* 1) Sort positions by |reliab| desc, pinned first */
    sort_positions(o->idx, o->sort_scratch, reliab, pinned, N);
    for (int q = 0; q < N; q++) {
        int orig = o->idx[q];
        o->pin_perm[q] = (pinned && pinned[orig]) ? 1 : 0;
        o->w_perm[q] = fabsf(llr[orig]);
    }

    /* 2) Permute H and eliminate right-to-left */
    permute_h(o->Rbuf, o->Hraw, o->idx, M, N, nw);
    memset(o->is_pivot_h, 0, sizeof(int) * (size_t)N);
    int rk = rref_h(o->Rbuf, M, N, nw, o->piv_h_col, o->is_pivot_h, o->pin_perm);
    if (rk < rank) {
        permute_h(o->Rbuf, o->Hraw, o->idx, M, N, nw);
        memset(o->is_pivot_h, 0, sizeof(int) * (size_t)N);
        rk = rref_h(o->Rbuf, M, N, nw, o->piv_h_col, o->is_pivot_h, NULL);
    }
    const int Keff = N - rk;

    /* 3) Build generator G; skip rref_g if already canonical */
    int canonical = build_generator(o->Gbuf, o->Rbuf, nw, N, rk, o->piv_h_col, o->is_pivot_h, o->piv);
    int nk = canonical ? Keff : rref_g(o->Gbuf, Keff, N, nw, o->piv);

    /* 4) Compute base codeword, channel hard-decision hy, and MRB error base */
    memset(o->base, 0, sizeof(uint64_t) * (size_t)nw);
    memset(o->hy, 0, sizeof(uint64_t) * (size_t)nw);
    memset(o->is_piv_g, 0, sizeof(int) * (size_t)N);

    for (int q = 0; q < N; q++) {
        if (llr[o->idx[q]] < 0.0f) o->hy[q >> 6] |= 1ULL << (q & 63);
    }

    float mrb_e0 = 0.0f;
    int nfree = 0;
    for (int k = 0; k < nk; k++) {
        int q = o->piv[k];
        o->is_piv_g[q] = 1;
        int hd_rel = (reliab[o->idx[q]] < 0.0f) ? 1 : 0;
        int hd_llr = (llr[o->idx[q]] < 0.0f) ? 1 : 0;
        if (hd_rel) {
            xvec(o->base, o->Gbuf + (size_t)k * nw, nw);
        }
        int e_bit = hd_rel ^ hd_llr;
        if (e_bit) mrb_e0 += o->w_perm[q];

        if (!o->pin_perm[q]) {
            o->free_rows[nfree] = k;
            o->b_base[nfree] = e_bit ? -o->w_perm[q] : o->w_perm[q];
            nfree++;
        }
    }

    /* Sort free basis rows by ascending b_base so w[a]+w[b] is monotonically non-decreasing */
    for (int i = 1; i < nfree; i++) {
        float kb = o->b_base[i];
        int kr = o->free_rows[i];
        int j = i - 1;
        while (j >= 0 && o->b_base[j] > kb) {
            o->b_base[j + 1] = o->b_base[j];
            o->free_rows[j + 1] = o->free_rows[j];
            j--;
        }
        o->b_base[j + 1] = kb;
        o->free_rows[j + 1] = kr;
    }

    /* 5) Identify redundant positions (non-MRB) and pack e0_red, Gred, w_red */
    int nred = 0;
    float wmax = 0.0f;
    for (int q = 0; q < N; q++) {
        if (!o->is_piv_g[q]) {
            o->red_pos[nred] = q;
            float wq = o->w_perm[q];
            o->w_red[nred] = wq;
            if (wq > wmax) wmax = wq;
            nred++;
        }
    }
    const int rwords = (nred + 63) / 64;
    memset(o->e0_red, 0, sizeof(uint64_t) * (size_t)rwords);
    for (int r = 0; r < nred; r++) {
        int q = o->red_pos[r];
        uint64_t ebit = ((o->base[q >> 6] ^ o->hy[q >> 6]) >> (q & 63)) & 1ULL;
        if (ebit) o->e0_red[r >> 6] |= 1ULL << (r & 63);
    }

    /* Pack Gred[f] for each free row f */
    int need_rows = (order >= 1) ? nfree : 0;
    if (need_rows > 0) {
        /* If G was already canonical, Gbuf rows only have 1s at piv[k] (ignored) and H-pivots!
         * Pack redundant positions cleanly word-by-word when contiguous, else bit-by-bit. */
        int contiguous_red = (nred > 0 && o->red_pos[0] == nk && o->red_pos[nred - 1] == N - 1);
        for (int f = 0; f < need_rows; f++) {
            const uint64_t *src = o->Gbuf + (size_t)o->free_rows[f] * nw;
            uint64_t *dst = o->Gred + (size_t)f * rwords;
            memset(dst, 0, sizeof(uint64_t) * (size_t)rwords);
            if (contiguous_red) {
                int shift = nk & 63;
                int word_off = nk >> 6;
                if (shift == 0) {
                    for (int w = 0; w < rwords; w++) dst[w] = src[w + word_off];
                } else {
                    for (int w = 0; w < rwords; w++) {
                        uint64_t lo = src[w + word_off] >> shift;
                        uint64_t hi = (w + word_off + 1 < nw) ? (src[w + word_off + 1] << (64 - shift)) : 0ULL;
                        dst[w] = lo | hi;
                    }
                }
                if (nred & 63) dst[rwords - 1] &= (1ULL << (nred & 63)) - 1ULL;
            } else {
                for (int r = 0; r < nred; r++) {
                    int q = o->red_pos[r];
                    if ((src[q >> 6] >> (q & 63)) & 1ULL) dst[r >> 6] |= 1ULL << (r & 63);
                }
            }
        }
    }

    /* 6) Build 4-bit quantized bit-planes (guaranteed lower bound via floor) */
    uint64_t *bp0 = o->bp;
    uint64_t *bp1 = o->bp + rwords;
    uint64_t *bp2 = o->bp + 2 * rwords;
    uint64_t *bp3 = o->bp + 3 * rwords;
    memset(o->bp, 0, sizeof(uint64_t) * 4 * (size_t)rwords);

    float scale = (wmax > 1e-20f) ? (15.0f / wmax) : 0.0f;
    for (int r = 0; r < nred; r++) {
        int qw = (int)(o->w_red[r] * scale); /* truncation = floor for >= 0 */
        if (qw > 15) qw = 15;
        if (qw) {
            int rw = r >> 6;
            uint64_t rm = 1ULL << (r & 63);
            if (qw & 1) bp0[rw] |= rm;
            if (qw & 2) bp1[rw] |= rm;
            if (qw & 4) bp2[rw] |= rm;
            if (qw & 8) bp3[rw] |= rm;
        }
    }
    for (int f = 0; f < need_rows; f++) {
        /* floor(x * scale) so integer sum is always <= float sum * scale */
        o->q_base[f] = (int)floorf(o->b_base[f] * scale);
    }

    /* 7) Candidate search (exact top-max_out shortlist)
     * Encoding:
     *   -1               : order 0
     *   0 .. nfree-1     : order 1 (free row a)
     *   nfree + a*nfree+b: order 2 (free rows a < b)
     */
    int best_n = 0;
    float worst = 1e30f;

    /* Order 0 */
    {
        float s0 = exact_red_score(o->e0_red, o->w_red, rwords, mrb_e0, worst);
        topk_insert(o->best_enc, o->best_sc, &best_n, max_out, &worst, -1, s0);
    }

    /* Order 1 */
    if (order >= 1) {
        int q_mrb0 = (int)floorf(mrb_e0 * scale);
        for (int a = 0; a < nfree; a++) {
            float ba = mrb_e0 + o->b_base[a];
            if (ba >= worst) break; /* monotone early break! */

            const uint64_t *ga = o->Gred + (size_t)a * rwords;
            for (int w = 0; w < rwords; w++) o->Tred[w] = o->e0_red[w] ^ ga[w];

            if (scale > 0.0f && worst < 1e29f) {
                /* Safe quantized threshold: any exact score < worst must have q_score <= q_thresh */
                int q_thresh = (int)(worst * scale) + 1;
                int qs = q_mrb0 + o->q_base[a];
                for (int w = 0; w < rwords; w++) {
                    uint64_t v = o->Tred[w];
                    qs += __builtin_popcountll(v & bp0[w])
                        + (__builtin_popcountll(v & bp1[w]) << 1)
                        + (__builtin_popcountll(v & bp2[w]) << 2)
                        + (__builtin_popcountll(v & bp3[w]) << 3);
                    if (qs > q_thresh) goto skip_o1;
                }
            }
            {
                float s = exact_red_score(o->Tred, o->w_red, rwords, ba, worst);
                if (s < worst || best_n < max_out) {
                    topk_insert(o->best_enc, o->best_sc, &best_n, max_out, &worst, a, s);
                }
            }
        skip_o1:;
        }
    }

    /* Order 2 */
    if (order >= 2 && nfree >= 2) {
#if defined(OSD_NEON)
        if (osd_path() >= 1) order2_search_neon(o, nfree, rwords, max_out, mrb_e0, scale, &best_n, &worst);
        else order2_search_scalar(o, nfree, rwords, max_out, mrb_e0, scale, &best_n, &worst);
#elif defined(OSD_X86_DISPATCH)
        int xm = osd_path();
        if (xm == 2) order2_search_avx512(o, nfree, rwords, max_out, mrb_e0, scale, &best_n, &worst);
        else if (xm == 1) order2_search_avx2(o, nfree, rwords, max_out, mrb_e0, scale, &best_n, &worst);
        else order2_search_scalar(o, nfree, rwords, max_out, mrb_e0, scale, &best_n, &worst);
#else
        order2_search_scalar(o, nfree, rwords, max_out, mrb_e0, scale, &best_n, &worst);
#endif
    }

    /* 8) Materialize best_n <= max_out codewords and exact metrics */
    for (int i = 0; i < best_n; i++) {
        int enc = o->best_enc[i];
        memcpy(o->cand, o->base, sizeof(uint64_t) * (size_t)nw);
        if (enc >= 0 && enc < nfree) {
            int r0 = o->free_rows[enc];
            xvec(o->cand, o->Gbuf + (size_t)r0 * nw, nw);
        } else if (enc >= nfree) {
            int v = enc - nfree;
            int a = v / nfree, b = v % nfree;
            int r0 = o->free_rows[a], r1 = o->free_rows[b];
            xvec(o->cand, o->Gbuf + (size_t)r0 * nw, nw);
            xvec(o->cand, o->Gbuf + (size_t)r1 * nw, nw);
        }
        unsigned char *dst = out + (size_t)i * (size_t)N;
        float exact_m = 0.0f;
        for (int q = 0; q < N; q++) {
            int bit = bit_get(o->cand, q);
            int orig = o->idx[q];
            dst[orig] = (unsigned char)bit;
            if (bit != ((llr[orig] < 0.0f) ? 1 : 0)) {
                exact_m += o->w_perm[q];
            }
        }
        metric_out[i] = exact_m;
    }

    return best_n;
}
