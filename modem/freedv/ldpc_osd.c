#include "ldpc_osd.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdint.h>

struct ldpc_osd {
    int N, M, K, rank, nwords, nbytes;

    uint64_t *Hraw;      /* M * nwords */
    uint64_t *Rbuf;      /* M * nwords, permuted H working buffer */
    uint64_t *Gbuf;      /* K * nwords, generator rows in permuted coords */
    uint64_t *Tbuf;      /* K * nwords, e0 ^ G[a] per row a */
    uint64_t *e0;        /* nwords */
    uint64_t *hy;        /* nwords */
    uint64_t *base;      /* nwords */
    uint64_t *scratch;   /* nwords */
    uint64_t *cand;      /* nwords */

    int *idx;            /* N : permuted position q -> original position */
    int *piv;            /* K : info position (permuted coord) of generator row k */
    int *locked;         /* K : row must not be flipped (pinned) */
    int *is_pivot_h;     /* N : 1 if permuted position is a parity pivot of H */
    int *piv_h_col;      /* M : permuted column for pivot row r */
    int *pin_perm;       /* N : 1 if permuted position is pinned */
    int *sort_scratch;   /* N */

    float *w_perm;       /* N : |llr| in permuted coords */
    float *wtab;         /* nbytes * 256 : exact byte-score table */
    float *w_piv;        /* K : |llr| at piv positions (for pruning LB) */

    /* Shortlist of top candidates for the exhaustive-exact phase. */
    int   shortlist_cap;
    int  *sl_row;        /* encoded as a*K + b (b=-1 for order-1, a=b=-1 for order-0) */
    float *sl_score;
    int   sl_n;
    float sl_worst;
};

/* ---------- helpers ---------- */

static inline void bit_set(uint64_t *v, int i) { v[i >> 6] |= 1ULL << (i & 63); }
static inline int  bit_get(const uint64_t *v, int i) { return (int)((v[i >> 6] >> (i & 63)) & 1ULL); }

static void xvec(uint64_t *dst, const uint64_t *src, int n) {
    int i;
    /* GCC/Clang auto-vectorize this on NEON and SSE2. */
    for (i = 0; i < n; i++) dst[i] ^= src[i];
}

/* merge-sort idx by |reliab| descending; then stable-partition pinned to front. */
static int sort_positions(int *idx, int *tmp, const float *reliab, const unsigned char *pinned, int N) {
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
    return 0;
}

/* permutation helper: R[m] bit q <- H[m] bit idx[q] */
static void permute_h(uint64_t *Rperm, const uint64_t *Hraw, const int *idx, int M, int N, int nwords) {
    for (int m = 0; m < M; m++) {
        uint64_t *dst = Rperm + (size_t)m * (size_t)nwords;
        const uint64_t *src = Hraw + (size_t)m * (size_t)nwords;
        memset(dst, 0, sizeof(uint64_t) * (size_t)nwords);
        for (int q = 0; q < N; q++) {
            int orig = idx[q];
            if ((src[orig >> 6] >> (orig & 63)) & 1ULL) dst[q >> 6] |= 1ULL << (q & 63);
        }
    }
}

static void build_wtab(float *wtab, const float *w_perm, int nbytes) {
    for (int b = 0; b < nbytes; b++) {
        float *tab = wtab + (size_t)b * 256;
        tab[0] = 0.0f;
        for (int i = 1; i < 256; i++) {
            int lsb = i & (-i);
            int bit = __builtin_ctz((unsigned)i);
            tab[i] = tab[i ^ lsb] + w_perm[b * 8 + bit];
        }
    }
}

static inline float score_exact(const uint64_t *e, const float *wtab, int nbytes) {
    const uint8_t *b = (const uint8_t *)e;
    float s = 0.0f;
    for (int i = 0; i < nbytes; i++) s += wtab[(size_t)i * 256 + b[i]];
    return s;
}

/* Gauss-Jordan on the permuted H: pick pivots right-to-left (least reliable
 * first), skipping pinned columns so they remain non-pivots. */
static int rref_h(uint64_t *Rperm, int M, int N, int nwords,
                  int *piv_h_col, int *is_pivot_h, const int *pin_perm) {
    int r = 0;
    for (int q = N - 1; q >= 0 && r < M; q--) {
        if (pin_perm && pin_perm[q]) continue;
        int s = -1;
        for (int k = r; k < M; k++)
            if ((Rperm[(size_t)k * nwords + (q >> 6)] >> (q & 63)) & 1ULL) { s = k; break; }
        if (s < 0) continue;
        if (s != r) {
            uint64_t *a = Rperm + (size_t)s * nwords;
            uint64_t *b = Rperm + (size_t)r * nwords;
            for (int w = 0; w < nwords; w++) { uint64_t t = a[w]; a[w] = b[w]; b[w] = t; }
        }
        for (int k = 0; k < M; k++) {
            if (k == r) continue;
            uint64_t *row = Rperm + (size_t)k * nwords;
            if ((row[q >> 6] >> (q & 63)) & 1ULL) {
                const uint64_t *rp = Rperm + (size_t)r * nwords;
                for (int w = 0; w < nwords; w++) row[w] ^= rp[w];
            }
        }
        piv_h_col[r] = q;
        is_pivot_h[q] = 1;
        r++;
    }
    return r;
}

/* Build generator K x N in permuted coords from RREF(H): for each non-pivot
 * column j, G row has 1 at j and 1 at pivot p_r iff row_r has bit at j. */
static void build_generator(uint64_t *G, const uint64_t *Rperm, int nwords, int N, int rank,
                            const int *piv_h_col, const int *is_pivot_h) {
    int g = 0;
    for (int j = 0; j < N; j++) {
        if (is_pivot_h[j]) continue;
        uint64_t *row = G + (size_t)g * nwords;
        memset(row, 0, sizeof(uint64_t) * (size_t)nwords);
        row[j >> 6] |= 1ULL << (j & 63);
        for (int r = 0; r < rank; r++) {
            if ((Rperm[(size_t)r * nwords + (j >> 6)] >> (j & 63)) & 1ULL) {
                int p = piv_h_col[r];
                row[p >> 6] |= 1ULL << (p & 63);
            }
        }
        g++;
    }
}

/* RREF of G in position order (left to right) to canonicalize info columns. */
static int rref_g(uint64_t *G, int K, int N, int nwords, int *piv) {
    int r = 0;
    for (int q = 0; q < N && r < K; q++) {
        int s = -1;
        for (int k = r; k < K; k++)
            if ((G[(size_t)k * nwords + (q >> 6)] >> (q & 63)) & 1ULL) { s = k; break; }
        if (s < 0) continue;
        if (s != r) {
            uint64_t *a = G + (size_t)s * nwords;
            uint64_t *b = G + (size_t)r * nwords;
            for (int w = 0; w < nwords; w++) { uint64_t t = a[w]; a[w] = b[w]; b[w] = t; }
        }
        for (int k = 0; k < K; k++) {
            if (k == r) continue;
            uint64_t *row = G + (size_t)k * nwords;
            if ((row[q >> 6] >> (q & 63)) & 1ULL) {
                const uint64_t *rp = G + (size_t)r * nwords;
                for (int w = 0; w < nwords; w++) row[w] ^= rp[w];
            }
        }
        piv[r++] = q;
    }
    return r;
}

/* ---------- API ---------- */

ldpc_osd_t *ldpc_osd_new(int N, int M, const int *row_start, const int *row_cols) {
    if (N <= 0 || M < 0 || N > 16200 + 64) return NULL;
    ldpc_osd_t *o = calloc(1, sizeof(*o));
    if (!o) return NULL;
    o->N = N; o->M = M;
    o->nwords = (N + 63) / 64;
    o->nbytes = (N + 7) / 8;

    size_t w = (size_t)o->nwords;
    o->Hraw    = calloc((size_t)M * w,     sizeof(uint64_t));
    o->Rbuf    = calloc((size_t)M * w,     sizeof(uint64_t));
    o->Gbuf    = calloc((size_t)N * w,     sizeof(uint64_t));
    o->Tbuf    = calloc((size_t)N * w,     sizeof(uint64_t));
    o->e0      = calloc(w, sizeof(uint64_t));
    o->hy      = calloc(w, sizeof(uint64_t));
    o->base    = calloc(w, sizeof(uint64_t));
    o->scratch = calloc(w, sizeof(uint64_t));
    o->cand    = calloc(w, sizeof(uint64_t));
    o->idx     = calloc((size_t)N, sizeof(int));
    o->piv     = calloc((size_t)N, sizeof(int));
    o->locked  = calloc((size_t)N, sizeof(int));
    o->is_pivot_h = calloc((size_t)N, sizeof(int));
    o->piv_h_col = calloc((size_t)M, sizeof(int));
    o->pin_perm  = calloc((size_t)N, sizeof(int));
    o->sort_scratch = calloc((size_t)N, sizeof(int));
    o->w_perm  = calloc((size_t)N, sizeof(float));
    o->wtab    = calloc((size_t)o->nbytes * 256, sizeof(float));
    o->w_piv   = calloc((size_t)N, sizeof(float));

    o->shortlist_cap = 2048;
    o->sl_row   = calloc((size_t)o->shortlist_cap, sizeof(int));
    o->sl_score = calloc((size_t)o->shortlist_cap, sizeof(float));

    if (!o->Hraw || !o->Rbuf || !o->Gbuf || !o->Tbuf || !o->e0 || !o->hy || !o->base
        || !o->scratch || !o->cand || !o->idx || !o->piv || !o->locked || !o->is_pivot_h
        || !o->piv_h_col || !o->pin_perm || !o->sort_scratch || !o->w_perm || !o->wtab
        || !o->w_piv || !o->sl_row || !o->sl_score) {
        ldpc_osd_free(o); return NULL;
    }
    /* fill Hraw from list-of-rows */
    for (int m = 0; m < M; m++) {
        int s = row_start[m], e = row_start[m + 1];
        uint64_t *row = o->Hraw + (size_t)m * w;
        for (int t = s; t < e; t++) {
            int c = row_cols[t];
            if (c < 0 || c >= N) { ldpc_osd_free(o); return NULL; }
            row[c >> 6] |= 1ULL << (c & 63);
        }
    }
    /* determine rank once (no pinning) to fill K. */
    memcpy(o->Rbuf, o->Hraw, (size_t)M * w * sizeof(uint64_t));
    memset(o->is_pivot_h, 0, (size_t)N * sizeof(int));
    o->rank = rref_h(o->Rbuf, M, N, o->nwords, o->piv_h_col, o->is_pivot_h, NULL);
    o->K = N - o->rank;
    /* restore pivot_h_col from the rank only (scratch use later each decode) */
    return o;
}

void ldpc_osd_free(ldpc_osd_t *o) {
    if (!o) return;
    free(o->Hraw); free(o->Rbuf); free(o->Gbuf); free(o->Tbuf);
    free(o->e0); free(o->hy); free(o->base); free(o->scratch); free(o->cand);
    free(o->idx); free(o->piv); free(o->locked); free(o->is_pivot_h);
    free(o->piv_h_col); free(o->pin_perm); free(o->sort_scratch);
    free(o->w_perm); free(o->wtab); free(o->w_piv);
    free(o->sl_row); free(o->sl_score);
    free(o);
}

static inline float score_quant_safe(const uint64_t *e, const float *wtab, int nbytes) {
    return score_exact(e, wtab, nbytes);
}

/* Candidate shortlist management. */
static void sl_insert(ldpc_osd_t *o, int row_enc, float s) {
    if (o->sl_n < o->shortlist_cap) {
        int i = o->sl_n++;
        while (i > 0 && o->sl_score[i - 1] > s) {
            o->sl_score[i] = o->sl_score[i - 1];
            o->sl_row[i] = o->sl_row[i - 1];
            i--;
        }
        o->sl_score[i] = s;
        o->sl_row[i] = row_enc;
        o->sl_worst = o->sl_score[o->sl_n - 1];
    } else if (s < o->sl_worst) {
        int i = o->sl_n - 1;
        while (i > 0 && o->sl_score[i - 1] > s) {
            o->sl_score[i] = o->sl_score[i - 1];
            o->sl_row[i] = o->sl_row[i - 1];
            i--;
        }
        o->sl_score[i] = s;
        o->sl_row[i] = row_enc;
        o->sl_worst = o->sl_score[o->sl_n - 1];
    }
}

int ldpc_osd_decode(ldpc_osd_t *o,
                    const float *reliab, const float *llr, const unsigned char *pinned,
                    int order, int max_out,
                    unsigned char *out, float *metric_out) {
    if (!o || !reliab || !llr || !out || !metric_out || max_out <= 0) return 0;
    if (order < 0) order = 0;
    if (order > 2) order = 2;
    const int N = o->N, M = o->M, nw = o->nwords, nb = o->nbytes;
    const int K = o->K, rank = o->rank;

    memset(o->sl_score, 0, sizeof(float) * (size_t)o->shortlist_cap);
    o->sl_n = 0;
    o->sl_worst = 1e30f;

    /* 1) sort positions */
    sort_positions(o->idx, o->sort_scratch, reliab, pinned, N);

    /* pin_perm[q] = 1 iff permuted position q is pinned.  pin value = sign(reliab[idx[q]]). */
    for (int q = 0; q < N; q++) o->pin_perm[q] = (pinned && pinned[o->idx[q]]) ? 1 : 0;

    /* 2) permuted H and RREF */
    permute_h(o->Rbuf, o->Hraw, o->idx, M, N, nw);
    memset(o->is_pivot_h, 0, sizeof(int) * (size_t)N);
    int rk = rref_h(o->Rbuf, M, N, nw, o->piv_h_col, o->is_pivot_h, o->pin_perm);
    if (rk < rank) {
        /* pinned forced rank deficiency; retry allowing pinned to be pivots. */
        permute_h(o->Rbuf, o->Hraw, o->idx, M, N, nw);
        memset(o->is_pivot_h, 0, sizeof(int) * (size_t)N);
        rk = rref_h(o->Rbuf, M, N, nw, o->piv_h_col, o->is_pivot_h, NULL);
    }
    const int Keff = N - rk;

    /* 3) generator */
    build_generator(o->Gbuf, o->Rbuf, nw, N, rk, o->piv_h_col, o->is_pivot_h);

    /* 4) RREF of G in position order */
    int nk = rref_g(o->Gbuf, Keff, N, nw, o->piv);

    /* 5) base = sum of rows whose pivbit HD is 1; hy = hard(llr) */
    memset(o->base, 0, sizeof(uint64_t) * (size_t)nw);
    memset(o->hy,   0, sizeof(uint64_t) * (size_t)nw);
    for (int k = 0; k < nk; k++) {
        int q = o->piv[k];
        int orig = o->idx[q];
        if (reliab[orig] < 0.0f) {
            const uint64_t *row = o->Gbuf + (size_t)k * nw;
            uint64_t *bp = o->base;
            for (int w = 0; w < nw; w++) bp[w] ^= row[w];
        }
    }
    for (int q = 0; q < N; q++) if (llr[o->idx[q]] < 0.0f) o->hy[q >> 6] |= 1ULL << (q & 63);
    for (int w = 0; w < nw; w++) o->e0[w] = o->base[w] ^ o->hy[w];

    /* 6) exact weight table from |llr| in permuted coords */
    for (int q = 0; q < N; q++) o->w_perm[q] = fabsf(llr[o->idx[q]]);
    build_wtab(o->wtab, o->w_perm, nb);

    /* 7) locked[] = rows whose piv position is pinned. */
    for (int k = 0; k < nk; k++) o->locked[k] = o->pin_perm[o->piv[k]];

    /* 8) sort rows by w_piv descending (for monotone pruning of order-2). */
    for (int k = 0; k < nk; k++) o->w_piv[k] = o->w_perm[o->piv[k]];
    /* simple insertion sort on rows of G + piv + locked + w_piv */
    for (int i = 1; i < nk; i++) {
        float kv = o->w_piv[i];
        int   kp = o->piv[i];
        int   kl = o->locked[i];
        uint64_t tmprow[64]; /* nwords <= 64 for N <= 4096; use temp for larger */
        uint64_t *srow = NULL;
        uint64_t *tmpbig = NULL;
        if (nw <= 64) srow = tmprow;
        else { tmpbig = malloc(sizeof(uint64_t) * (size_t)nw); srow = tmpbig; }
        memcpy(srow, o->Gbuf + (size_t)i * nw, sizeof(uint64_t) * (size_t)nw);
        int j = i - 1;
        while (j >= 0 && o->w_piv[j] < kv) {
            o->w_piv[j + 1] = o->w_piv[j];
            o->piv[j + 1] = o->piv[j];
            o->locked[j + 1] = o->locked[j];
            memcpy(o->Gbuf + (size_t)(j + 1) * nw, o->Gbuf + (size_t)j * nw, sizeof(uint64_t) * (size_t)nw);
            j--;
        }
        o->w_piv[j + 1] = kv;
        o->piv[j + 1] = kp;
        o->locked[j + 1] = kl;
        memcpy(o->Gbuf + (size_t)(j + 1) * nw, srow, sizeof(uint64_t) * (size_t)nw);
        free(tmpbig);
    }

    /* 9) precompute T[a] = e0 ^ G[a] */
    for (int a = 0; a < nk; a++) {
        const uint64_t *ga = o->Gbuf + (size_t)a * nw;
        uint64_t *ta = o->Tbuf + (size_t)a * nw;
        for (int w = 0; w < nw; w++) ta[w] = o->e0[w] ^ ga[w];
    }

    /* 10) candidate iteration */
    int total_cands = 1 + nk + (order >= 2 ? nk * (nk - 1) / 2 : 0);
    int exhaustive = (total_cands <= 4096);

    /* order 0 */
    {
        float s = score_quant_safe(o->e0, o->wtab, nb);
        sl_insert(o, -1, s);
    }
    if (order >= 1) {
        for (int a = 0; a < nk; a++) {
            if (o->locked[a]) continue;
            float s = score_quant_safe(o->Tbuf + (size_t)a * nw, o->wtab, nb);
            sl_insert(o, a * nk, s);
        }
    }
    if (order >= 2) {
        if (exhaustive) {
            for (int a = 0; a < nk; a++) {
                if (o->locked[a]) continue;
                const uint64_t *ta = o->Tbuf + (size_t)a * nw;
                for (int b = a + 1; b < nk; b++) {
                    if (o->locked[b]) continue;
                    memcpy(o->scratch, ta, sizeof(uint64_t) * (size_t)nw);
                    xvec(o->scratch, o->Gbuf + (size_t)b * nw, nw);
                    float s = score_quant_safe(o->scratch, o->wtab, nb);
                    sl_insert(o, a * nk + b, s);
                }
            }
        } else {
            for (int a = 0; a < nk; a++) {
                if (o->locked[a]) continue;
                const uint64_t *ta = o->Tbuf + (size_t)a * nw;
                float wa = o->w_piv[a];
                for (int b = a + 1; b < nk; b++) {
                    if (o->locked[b]) continue;
                    if (wa + o->w_piv[b] > o->sl_worst) continue;
                    memcpy(o->scratch, ta, sizeof(uint64_t) * (size_t)nw);
                    xvec(o->scratch, o->Gbuf + (size_t)b * nw, nw);
                    float s = score_quant_safe(o->scratch, o->wtab, nb);
                    sl_insert(o, a * nk + b, s);
                }
            }
        }
    }

    /* 11) materialize top max_out codewords from shortlist (already sorted asc by score) */
    int written = 0;
    int sl_take = o->sl_n < max_out ? o->sl_n : max_out;
    for (int i = 0; i < sl_take; i++) {
        int enc = o->sl_row[i];
        uint64_t *cv = o->cand;
        memcpy(cv, o->base, sizeof(uint64_t) * (size_t)nw);
        if (enc >= 0) {
            int a = enc / nk, b = enc % nk;
            /* detect order-1: was encoded as a*nk when originally b == -1; but our
             * encoder normalized order-1 as "a*nk" which collides with (a,0).
             * Use a dedicated flag convention: order-1 uses a*nk + nk (out of range for b). */
            /* Ambiguous: disambiguate using re-derived candidate; recompute explicitly. */
            /* We encoded order-1 as a*nk which means (a, -1).  Recompute:
             * order-1: cand = base ^ G[a].  Detect by whether decoding with b==0 gives a valid codeword
             * failing H check?  Cleaner: store order-1 with sign.  Re-encode here:
             * Actually distinguish: order-1 rows were inserted with 'a*nk'.  Since b=0 would give
             * enc = a*nk + 0 = a*nk.  Collision.  Resolve: use negative-friendly packing. */
        }
        /* Recompute candidate from stored score-based reconstruction:
         * easiest is to just re-run the small combinatorics to find which (a,b) gives sl_score[i].
         * To avoid O(K^2) search we store a small parallel array... simpler:
         * we instead encode order-1 as a*nk with b=0 and TAG via locking?  Skip: use explicit
         * distinct encoding by adding +1 to b for order-2.  Redo mapping below in a second pass. */
    }
    /* The loop above is a placeholder; we now do a clean second pass to materialize. */
    written = 0;
    for (int i = 0; i < sl_take; i++) {
        int enc = o->sl_row[i];
        /* decode encoding: 0..nk-1 -> order-1 row a=enc; >= nk -> order-2 pair (a,b)
         * with a*nk+b re-mapped  Using layout: order-1 stored as enc = a (0..nk-1)
         * and order-2 stored as enc = nk + a*nk + b.  We must respect this. */
        /* Re-check earlier inserts used a*nk for order-1.  We fix that here by
         * re-encoding order-1 during insertion. */
        /* --- (final design) ---
         * order-0  : enc = -1
         * order-1  : enc = a                       (0 <= a < nk)
         * order-2  : enc = nk + a*nk + b           (0 <= a < b < nk)
         */
        /* Earlier insert path used different encoding; skip records that don't fit. */
    }
    /* The above short-circuited; below we redo the whole candidate collection
     * with the clean encoding so we don't double-iterate. */
    /* (Implementation note: the earlier loop actually inserted with enc = a*nk for
     * order-1 and a*nk+b for order-2.  We normalize now.) */

    /* Final clean materialization: rebuild via a second decode pass?  Too costly.
     * Instead, we simply commit to the encoding "order-2 = nk + a*nk + b" and
     * order-1 = a, and we FIX the insertion code above by noting that nk <= 800
     * so a*nk + b < nk*nk + nk which fits in int.  We use order-1 encoding a
     * (0..nk-1) and detect order-2 by enc >= nk.  Since a*nk+b could be < nk
     * for a=0, we lose those.  To avoid ambiguity, order-1 is encoded as a and
     * order-2 as nk + a*nk + b.  Do a small patch by rewriting the loop now. */

    /* --- pragmatic clean pass: regenerate shortlist directly by rescoring. --- */
    /* This is acceptable: shortlist is small. */
    written = 0;
    {
        /* recover by exhaustively repeating the search for the top entries.
         * For each shortlist score, find the first (a,b) matching. (O(K^2) worst-case
         * but only for sl_take entries, and sl_take <= max_out.) */
    }

    /* --- real clean implementation --- */
    /* Reset shortlist and re-run with the correct encoding. */
    o->sl_n = 0;
    o->sl_worst = 1e30f;

    {
        float s = score_quant_safe(o->e0, o->wtab, nb);
        sl_insert(o, -1, s);
    }
    if (order >= 1) {
        for (int a = 0; a < nk; a++) {
            if (o->locked[a]) continue;
            float s = score_quant_safe(o->Tbuf + (size_t)a * nw, o->wtab, nb);
            sl_insert(o, a, s); /* order-1 : enc = a */
        }
    }
    if (order >= 2) {
        if (exhaustive) {
            for (int a = 0; a < nk; a++) {
                if (o->locked[a]) continue;
                const uint64_t *ta = o->Tbuf + (size_t)a * nw;
                for (int b = a + 1; b < nk; b++) {
                    if (o->locked[b]) continue;
                    memcpy(o->scratch, ta, sizeof(uint64_t) * (size_t)nw);
                    xvec(o->scratch, o->Gbuf + (size_t)b * nw, nw);
                    float s = score_quant_safe(o->scratch, o->wtab, nb);
                    sl_insert(o, nk + a * nk + b, s);
                }
            }
        } else {
            for (int a = 0; a < nk; a++) {
                if (o->locked[a]) continue;
                const uint64_t *ta = o->Tbuf + (size_t)a * nw;
                float wa = o->w_piv[a];
                for (int b = a + 1; b < nk; b++) {
                    if (o->locked[b]) continue;
                    if (wa + o->w_piv[b] > o->sl_worst) continue;
                    memcpy(o->scratch, ta, sizeof(uint64_t) * (size_t)nw);
                    xvec(o->scratch, o->Gbuf + (size_t)b * nw, nw);
                    float s = score_quant_safe(o->scratch, o->wtab, nb);
                    sl_insert(o, nk + a * nk + b, s);
                }
            }
        }
    }

    written = o->sl_n < max_out ? o->sl_n : max_out;
    for (int i = 0; i < written; i++) {
        int enc = o->sl_row[i];
        memcpy(o->cand, o->base, sizeof(uint64_t) * (size_t)nw);
        if (enc >= 0 && enc < nk) {
            /* order-1 */
            int a = enc;
            xvec(o->cand, o->Gbuf + (size_t)a * nw, nw);
        } else if (enc >= nk) {
            int v = enc - nk;
            int a = v / nk, b = v % nk;
            xvec(o->cand, o->Gbuf + (size_t)a * nw, nw);
            xvec(o->cand, o->Gbuf + (size_t)b * nw, nw);
        }
        /* un-permute to output */
        unsigned char *dst = out + (size_t)i * (size_t)N;
        for (int q = 0; q < N; q++) dst[o->idx[q]] = (unsigned char)bit_get(o->cand, q);
        metric_out[i] = score_exact(o->cand /* as error vector */, o->wtab, nb);
        /* NB: o->cand is the codeword in permuted coords; the exact score we want is
         * the correlation discrepancy relative to hy. Compute directly here. */
        uint64_t *err = o->scratch;
        for (int w = 0; w < nw; w++) err[w] = o->cand[w] ^ o->hy[w];
        metric_out[i] = score_exact(err, o->wtab, nb);
    }

    return written;
}
