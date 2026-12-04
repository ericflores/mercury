/* Mercury MFSK -- a sum-product LDPC decoder in float.  See mfsk_ldpc_sp.h.
 *
 * Ported from the bench prototype of the measurement
 * (docs/bicm-id-results/tools/bicm_bench.c, decoder kernel 1, messages
 * restarted), in float.
 *
 * Copyright (C) 2026 Rhizomatica
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "mfsk_ldpc_sp.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

struct mfsk_ldpc_sp
{
    /* the Tanner graph, edges grouped by check */
    int N, P, ne;
    int *cstart;              /* P + 1: a check's first edge */
    int *ev;                  /* ne: edge -> variable */
    int *voff, *vedge;        /* N + 1, ne: a variable's edges */
    /* messages */
    float *t_vc;              /* ne: tanh(variable-to-check / 2) */
    float *m_cv;              /* ne: check-to-variable */
};

void mfsk_ldpc_sp_free(mfsk_ldpc_sp_t *w)
{
    if (!w) return;
    free(w->cstart); free(w->ev); free(w->voff); free(w->vedge);
    free(w->t_vc); free(w->m_cv);
    free(w);
}

mfsk_ldpc_sp_t *mfsk_ldpc_sp_new(const mfsk_ldpc_code_t *c)
{
    if (!c || c->cwidth > MFSK_LDPC_SP_MAXCDEG)
        return NULL;
    mfsk_ldpc_sp_t *w = (mfsk_ldpc_sp_t *)calloc(1, sizeof(*w));
    if (!w) return NULL;
    w->N = c->N;
    w->P = c->P;
    int ne = 0;
    for (int i = 0; i < c->P * c->cwidth; i++)
        if (c->C[i] >= 0) ne++;
    w->ne = ne;
    w->cstart = (int *)malloc((size_t)(c->P + 1) * sizeof(int));
    w->ev     = (int *)malloc((size_t)ne * sizeof(int));
    w->voff   = (int *)calloc((size_t)c->N + 1, sizeof(int));
    w->vedge  = (int *)malloc((size_t)ne * sizeof(int));
    w->t_vc   = (float *)malloc((size_t)ne * sizeof(float));
    w->m_cv   = (float *)malloc((size_t)ne * sizeof(float));
    if (!w->cstart || !w->ev || !w->voff || !w->vedge || !w->t_vc || !w->m_cv)
    {
        mfsk_ldpc_sp_free(w);
        return NULL;
    }
    /* edges in check order, as the code lists them */
    int e = 0;
    for (int ch = 0; ch < c->P; ch++)
    {
        w->cstart[ch] = e;
        for (int j = 0; j < c->cwidth; j++)
        {
            int v = c->C[ch * c->cwidth + j];
            if (v < 0) continue;
            if (v >= c->N) { mfsk_ldpc_sp_free(w); return NULL; }
            w->ev[e++] = v;
            w->voff[v + 1]++;
        }
    }
    w->cstart[c->P] = e;
    for (int v = 0; v < c->N; v++) w->voff[v + 1] += w->voff[v];
    int *fill = (int *)malloc((size_t)c->N * sizeof(int));
    if (!fill) { mfsk_ldpc_sp_free(w); return NULL; }
    memcpy(fill, w->voff, (size_t)c->N * sizeof(int));
    for (e = 0; e < ne; e++) w->vedge[fill[w->ev[e]]++] = e;
    free(fill);
    return w;
}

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

int mfsk_ldpc_sp_decode(mfsk_ldpc_sp_t *w, const float *llr, float *post, int max_iter, int *iters)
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
            float fw[MFSK_LDPC_SP_MAXCDEG + 1], bw[MFSK_LDPC_SP_MAXCDEG + 1];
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
