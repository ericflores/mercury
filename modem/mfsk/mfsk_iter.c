/* Mercury MFSK -- a demodulator-decoder loop (BICM-ID) for a payload read
 * whose decode failed.  See mfsk_iter.h.
 *
 * Ported from the bench prototype of the measurement
 * (docs/bicm-id-results/tools/bicm_bench.c: demapper mode 2, decoder kernel
 * 1, messages restarted each round), in float.
 *
 * Copyright (C) 2026 Rhizomatica
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "mfsk_iter.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

struct mfsk_iter
{
    /* geometry */
    int M, nbits, nstreams, Nc, hop_step, nsym, nb;
    int offs[MFSK_MAX_STREAMS];
    unsigned char lab[MFSK_ITER_MAXM]; /* a tone's bits: the Gray code of its index */
    int *ilv;                 /* nb: slot -> code position (>= N: padding) */
    /* code: the Tanner graph, edges grouped by check */
    int N, K, P, ne;
    int *cstart;              /* P + 1: a check's first edge */
    int *ev;                  /* ne: edge -> variable */
    int *voff, *vedge;        /* N + 1, ne: a variable's edges */
    /* decoder messages */
    float *t_vc;              /* ne: tanh(variable-to-check / 2) */
    float *m_cv;              /* ne: check-to-variable */
    /* the read */
    float *mu;                /* nsym * nstreams * M: tone metrics, de-hopped */
    float *r;                 /* nsym: strongest bin / N0 - 1 */
    /* the loop */
    float *prior, *ls;        /* nb: slot order */
    float *lc, *post;         /* N: code order */
    int *info;                /* K */
};

void mfsk_iter_free(mfsk_iter_t *w)
{
    if (!w) return;
    free(w->ilv); free(w->cstart); free(w->ev); free(w->voff); free(w->vedge);
    free(w->t_vc); free(w->m_cv); free(w->mu); free(w->r);
    free(w->prior); free(w->ls); free(w->lc); free(w->post); free(w->info);
    free(w);
}

mfsk_iter_t *mfsk_iter_new(const mfsk_t *m, const mfsk_ldpc_code_t *c, const int *ilv, int nb, int nsym)
{
    if (!m || !c || !ilv || m->M < 2 || m->M > MFSK_ITER_MAXM || m->nStreams < 1 ||
        m->nStreams > MFSK_MAX_STREAMS || c->cwidth > MFSK_ITER_MAXCDEG ||
        nb != nsym * m->nBits * m->nStreams || nb < c->N)
        return NULL;
    mfsk_iter_t *w = (mfsk_iter_t *)calloc(1, sizeof(*w));
    if (!w) return NULL;
    w->M = m->M;
    w->nbits = m->nBits;
    w->nstreams = m->nStreams;
    w->Nc = m->Nc;
    w->hop_step = m->tone_hop_step;
    w->nsym = nsym;
    w->nb = nb;
    for (int st = 0; st < m->nStreams; st++) w->offs[st] = m->stream_offsets[st];
    for (int k = 0; k < m->M; k++) w->lab[k] = (unsigned char)(k ^ (k >> 1));
    w->N = c->N;
    w->K = c->K;
    w->P = c->P;
    int ne = 0;
    for (int i = 0; i < c->P * c->cwidth; i++)
        if (c->C[i] >= 0) ne++;
    w->ne = ne;
    w->ilv    = (int *)malloc((size_t)nb * sizeof(int));
    w->cstart = (int *)malloc((size_t)(c->P + 1) * sizeof(int));
    w->ev     = (int *)malloc((size_t)ne * sizeof(int));
    w->voff   = (int *)calloc((size_t)c->N + 1, sizeof(int));
    w->vedge  = (int *)malloc((size_t)ne * sizeof(int));
    w->t_vc   = (float *)malloc((size_t)ne * sizeof(float));
    w->m_cv   = (float *)malloc((size_t)ne * sizeof(float));
    w->mu     = (float *)malloc((size_t)nsym * m->nStreams * m->M * sizeof(float));
    w->r      = (float *)malloc((size_t)nsym * sizeof(float));
    w->prior  = (float *)malloc((size_t)nb * sizeof(float));
    w->ls     = (float *)malloc((size_t)nb * sizeof(float));
    w->lc     = (float *)malloc((size_t)c->N * sizeof(float));
    w->post   = (float *)malloc((size_t)c->N * sizeof(float));
    w->info   = (int *)malloc((size_t)c->K * sizeof(int));
    if (!w->ilv || !w->cstart || !w->ev || !w->voff || !w->vedge || !w->t_vc || !w->m_cv || !w->mu ||
        !w->r || !w->prior || !w->ls || !w->lc || !w->post || !w->info)
    {
        mfsk_iter_free(w);
        return NULL;
    }
    memcpy(w->ilv, ilv, (size_t)nb * sizeof(int));
    /* edges in check order, as the code lists them */
    int e = 0;
    for (int ch = 0; ch < c->P; ch++)
    {
        w->cstart[ch] = e;
        for (int j = 0; j < c->cwidth; j++)
        {
            int v = c->C[ch * c->cwidth + j];
            if (v < 0) continue;
            if (v >= c->N) { mfsk_iter_free(w); return NULL; }
            w->ev[e++] = v;
            w->voff[v + 1]++;
        }
    }
    w->cstart[c->P] = e;
    for (int v = 0; v < c->N; v++) w->voff[v + 1] += w->voff[v];
    int *fill = (int *)malloc((size_t)c->N * sizeof(int));
    if (!fill) { mfsk_iter_free(w); return NULL; }
    memcpy(fill, w->voff, (size_t)c->N * sizeof(int));
    for (e = 0; e < ne; e++) w->vedge[fill[w->ev[e]]++] = e;
    free(fill);
    return w;
}

/* ---- the read's tone metrics ---- */

void mfsk_iter_prepare(mfsk_iter_t *w, const mfsk_cplx *rb)
{
    const int M = w->M, S = w->nstreams;
    for (int s = 0; s < w->nsym; s++)
    {
        /* Noise as mfsk_demod: every stream's bins but its strongest. */
        double nsum = 0.0, rsum = 0.0;
        int nbins = 0;
        double emax_st[MFSK_MAX_STREAMS];
        for (int st = 0; st < S; st++)
        {
            double sum = 0.0, emax = 0.0;
            int n = 0;
            for (int k = 0; k < M; k++)
            {
                mfsk_cplx v = rb[s * w->Nc + w->offs[st] + k];
                double en = v.re * v.re + v.im * v.im;
                if (!isfinite(en)) continue;
                sum += en; n++;
                if (en > emax) emax = en;
            }
            if (n > 1) { nsum += sum - emax; nbins += n - 1; }
            emax_st[st] = emax;
        }
        double nv = nbins > 0 ? nsum / nbins : 1e-30;
        if (nv < 1e-30) nv = 1e-30;
        for (int st = 0; st < S; st++) rsum += emax_st[st] / nv - 1.0;
        w->r[s] = (float)(rsum / S);
        /* de-hopped energies over N0, kept in mu until g is known */
        int hop = (s * w->hop_step) % M;
        for (int st = 0; st < S; st++)
        {
            float *mu = &w->mu[(s * S + st) * M];
            for (int k = 0; k < M; k++)
            {
                mfsk_cplx v = rb[s * w->Nc + w->offs[st] + (k + hop) % M];
                double en = v.re * v.re + v.im * v.im;
                mu[k] = isfinite(en) ? (float)(en / nv) : 0.0f;
            }
        }
    }
    /* The tone SNR g of a symbol: the mean of r over +-MFSK_ITER_GWIN
     * symbols, a running sum.  The Rayleigh metric of a tone of energy E is
     * (E / N0) g / (1 + g): the log-likelihood ratio of "this tone carries
     * the signal" when its amplitude is Rayleigh with mean SNR g. */
    double run = 0.0;
    int lo = 0, hi = -1;
    for (int s = 0; s < w->nsym; s++)
    {
        int want_hi = s + MFSK_ITER_GWIN < w->nsym ? s + MFSK_ITER_GWIN : w->nsym - 1;
        int want_lo = s - MFSK_ITER_GWIN > 0 ? s - MFSK_ITER_GWIN : 0;
        while (hi < want_hi) run += w->r[++hi];
        while (lo < want_lo) run -= w->r[lo++];
        float g = (float)(run / (hi - lo + 1));
        if (!(g >= MFSK_ITER_GMIN)) g = MFSK_ITER_GMIN;
        float f = g / (1.0f + g);
        float *mu = &w->mu[s * S * M];
        for (int k = 0; k < S * M; k++) mu[k] *= f;
    }
}

/* ---- the demapper ---- */

void mfsk_iter_demap(mfsk_iter_t *w, const float *prior, float *out)
{
    const int M = w->M, nbits = w->nbits, S = w->nstreams;
    for (int s = 0; s < w->nsym; s++)
        for (int st = 0; st < S; st++)
        {
            const float *mu = &w->mu[(s * S + st) * M];
            int t0 = s * nbits * S + st * nbits;
            /* The prior of a tone: half of each of its bits' priors, signed
             * by the bit (the label of tone k is the Gray code of k, MSB
             * first, as mfsk_mod sends it). */
            float wt[MFSK_ITER_MAXM];
            for (int k = 0; k < M; k++)
            {
                float p = mu[k];
                if (prior)
                {
                    int lab = w->lab[k];
                    for (int b = 0; b < nbits; b++)
                    {
                        float la = 0.5f * prior[t0 + b];
                        p += ((lab >> (nbits - 1 - b)) & 1) ? -la : la;
                    }
                }
                wt[k] = p;
            }
            for (int b = 0; b < nbits; b++)
            {
                /* Bit b's own prior taken back out, then the exact
                 * log-sum-exp over each half of the tones, each against
                 * its own maximum: a large prior on another bit removes
                 * the tones that disagree (they underflow to 0) without
                 * ever underflowing a whole half. */
                float own = prior ? 0.5f * prior[t0 + b] : 0.0f;
                int sh = nbits - 1 - b;
                float v[MFSK_ITER_MAXM], m0 = -INFINITY, m1 = -INFINITY;
                for (int k = 0; k < M; k++)
                {
                    int bit = (w->lab[k] >> sh) & 1;
                    float x = wt[k] + (bit ? own : -own);
                    v[k] = x;
                    if (bit) { if (x > m1) m1 = x; }
                    else     { if (x > m0) m0 = x; }
                }
                float s0 = 0.0f, s1 = 0.0f;
                for (int k = 0; k < M; k++)
                {
                    if ((w->lab[k] >> sh) & 1) s1 += expf(v[k] - m1);
                    else                            s0 += expf(v[k] - m0);
                }
                float L = (m0 + logf(s0)) - (m1 + logf(s1));
                if (!isfinite(L)) L = isnan(L) ? 0.0f : (L > 0 ? 30.0f : -30.0f);
                else if (L > 30.0f) L = 30.0f;
                else if (L < -30.0f) L = -30.0f;
                out[t0 + b] = L;
            }
        }
}

/* ---- the decoder: sum-product, the exact tanh rule ---- */

/* tanh(x / 2), x clamped at +-40 as the bench did (it is 1 in float well
 * before that). */
static inline float half_tanh(float x)
{
    float a = fabsf(x);
    if (a > 40.0f) a = 40.0f;
    float e = expf(-a);
    float t = (1.0f - e) / (1.0f + e);
    return x < 0.0f ? -t : t;
}

/* 2 atanh(p), |p| held under 1.  In float the largest product under 1 is
 * 1 - 2^-24, so a check's message tops out at +-17.3 (the bench, in double,
 * at +-35): only messages that are already decisive are capped. */
#define P_MAX 0.99999994f
static inline float two_atanh(float p)
{
    if (p > P_MAX) p = P_MAX;
    else if (p < -P_MAX) p = -P_MAX;
    return logf((1.0f + p) / (1.0f - p));
}

int mfsk_iter_sp_decode(mfsk_iter_t *w, const float *llr, float *post, int max_iter, int *iters)
{
    const int ne = w->ne, N = w->N, P = w->P;
    const int *cstart = w->cstart, *ev = w->ev, *voff = w->voff, *vedge = w->vedge;
    float *t_vc = w->t_vc, *m_cv = w->m_cv;
    for (int e = 0; e < ne; e++) t_vc[e] = half_tanh(llr[ev[e]]);
    int converged = 0, it;
    for (it = 0; it < max_iter && !converged; it++)
    {
        /* checks: each output the product of the others, by forward and
         * backward partial products (no division, no cancellation) */
        for (int ch = 0; ch < P; ch++)
        {
            int e0 = cstart[ch], d = cstart[ch + 1] - e0;
            float fw[MFSK_ITER_MAXCDEG + 1], bw[MFSK_ITER_MAXCDEG + 1];
            const float *t = &t_vc[e0];
            fw[0] = 1.0f;
            for (int k = 0; k < d; k++) fw[k + 1] = fw[k] * t[k];
            bw[d] = 1.0f;
            for (int k = d - 1; k >= 0; k--) bw[k] = bw[k + 1] * t[k];
            for (int k = 0; k < d; k++) m_cv[e0 + k] = two_atanh(fw[k] * bw[k + 1]);
        }
        /* variables: posterior, and to each check everything but its own */
        for (int v = 0; v < N; v++)
        {
            float sum = llr[v];
            for (int i = voff[v]; i < voff[v + 1]; i++) sum += m_cv[vedge[i]];
            post[v] = sum;
            for (int i = voff[v]; i < voff[v + 1]; i++)
            {
                int e = vedge[i];
                t_vc[e] = half_tanh(sum - m_cv[e]);
            }
        }
        /* syndrome of the hard decisions */
        int bad = 0;
        for (int ch = 0; ch < P && !bad; ch++)
        {
            int par = 0;
            for (int e = cstart[ch]; e < cstart[ch + 1]; e++) par ^= post[ev[e]] < 0.0f;
            bad = par;
        }
        converged = !bad;
    }
    if (iters) *iters = it;
    return converged;
}

/* ---- the loop ---- */

float *mfsk_iter_metrics(mfsk_iter_t *w)
{
    return w->mu;
}

int mfsk_iter_decode(mfsk_iter_t *w, const mfsk_cplx *rb, const float *pin, int rounds, int iters,
                     mfsk_iter_check_fn check, void *user, int *info_out)
{
    mfsk_iter_prepare(w, rb);
    return mfsk_iter_run(w, pin, rounds, iters, check, user, info_out);
}

int mfsk_iter_run(mfsk_iter_t *w, const float *pin, int rounds, int iters, mfsk_iter_check_fn check, void *user,
                  int *info_out)
{
    const int nb = w->nb, N = w->N, K = w->K;
    const int *ilv = w->ilv;
    /* Round 1's priors: the pins alone. */
    for (int t = 0; t < nb; t++)
    {
        int j = ilv[t];
        w->prior[t] = (pin && j < N) ? pin[j] : 0.0f;
    }
    for (int r = 1; r <= rounds; r++)
    {
        mfsk_iter_demap(w, w->prior, w->ls);
        for (int t = 0; t < nb; t++)
        {
            int j = ilv[t];
            if (j < N) w->lc[j] = w->ls[t] + (pin ? pin[j] : 0.0f);
        }
        (void)mfsk_iter_sp_decode(w, w->lc, w->post, iters, NULL);
        for (int j = 0; j < K; j++) w->info[j] = w->post[j] < 0.0f;
        if (check(user, w->info))
        {
            if (info_out) memcpy(info_out, w->info, (size_t)K * sizeof(int));
            return r;
        }
        /* The decoder's extrinsic (its posterior less what it was given)
         * is the next round's prior, back in slot order. */
        if (r < rounds)
            for (int t = 0; t < nb; t++)
            {
                int j = ilv[t];
                w->prior[t] = j < N ? w->post[j] - w->lc[j] + (pin ? pin[j] : 0.0f) : 0.0f;
            }
    }
    return 0;
}
