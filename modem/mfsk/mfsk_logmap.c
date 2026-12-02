/* Mercury MFSK -- the exact log-MAP demapper with priors.  See mfsk_logmap.h.
 *
 * Ported from the bench prototype of the measurement
 * (docs/bicm-id-results/tools/bicm_bench.c, demapper mode 2), in float.
 *
 * Copyright (C) 2026 Rhizomatica
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "mfsk_logmap.h"

#include <math.h>
#include <stdlib.h>

struct mfsk_logmap
{
    int M, nbits, nstreams, Nc, hop_step, nsym;
    int offs[MFSK_MAX_STREAMS];
    unsigned char lab[MFSK_LOGMAP_MAXM]; /* a tone's bits: the Gray code of its index */
    float *mu;                /* nsym * nstreams * M: tone metrics, de-hopped */
    float *r;                 /* nsym: strongest bin / N0 - 1 */
};

void mfsk_logmap_free(mfsk_logmap_t *w)
{
    if (!w) return;
    free(w->mu); free(w->r);
    free(w);
}

mfsk_logmap_t *mfsk_logmap_new(const mfsk_t *m, int nsym)
{
    if (!m || m->M < 2 || m->M > MFSK_LOGMAP_MAXM || m->nStreams < 1 || m->nStreams > MFSK_MAX_STREAMS ||
        nsym < 1)
        return NULL;
    mfsk_logmap_t *w = (mfsk_logmap_t *)calloc(1, sizeof(*w));
    if (!w) return NULL;
    w->M = m->M;
    w->nbits = m->nBits;
    w->nstreams = m->nStreams;
    w->Nc = m->Nc;
    w->hop_step = m->tone_hop_step;
    w->nsym = nsym;
    for (int st = 0; st < m->nStreams; st++) w->offs[st] = m->stream_offsets[st];
    for (int k = 0; k < m->M; k++) w->lab[k] = (unsigned char)(k ^ (k >> 1));
    w->mu = (float *)malloc((size_t)nsym * m->nStreams * m->M * sizeof(float));
    w->r  = (float *)malloc((size_t)nsym * sizeof(float));
    if (!w->mu || !w->r)
    {
        mfsk_logmap_free(w);
        return NULL;
    }
    return w;
}

float *mfsk_logmap_metrics(mfsk_logmap_t *w)
{
    return w->mu;
}

/* ---- the read's tone metrics ---- */

void mfsk_logmap_prepare(mfsk_logmap_t *w, const mfsk_cplx *rb)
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
    /* The tone SNR g of a symbol: the mean of r over +-MFSK_LOGMAP_GWIN
     * symbols, a running sum.  The Rayleigh metric of a tone of energy E is
     * (E / N0) g / (1 + g): the log-likelihood ratio of "this tone carries
     * the signal" when its amplitude is Rayleigh with mean SNR g. */
    double run = 0.0;
    int lo = 0, hi = -1;
    for (int s = 0; s < w->nsym; s++)
    {
        int want_hi = s + MFSK_LOGMAP_GWIN < w->nsym ? s + MFSK_LOGMAP_GWIN : w->nsym - 1;
        int want_lo = s - MFSK_LOGMAP_GWIN > 0 ? s - MFSK_LOGMAP_GWIN : 0;
        while (hi < want_hi) run += w->r[++hi];
        while (lo < want_lo) run -= w->r[lo++];
        float g = (float)(run / (hi - lo + 1));
        if (!(g >= MFSK_LOGMAP_GMIN)) g = MFSK_LOGMAP_GMIN;
        float f = g / (1.0f + g);
        float *mu = &w->mu[s * S * M];
        for (int k = 0; k < S * M; k++) mu[k] *= f;
    }
}

/* ---- the demapper ---- */

void mfsk_logmap_demap(mfsk_logmap_t *w, const float *prior, float *out)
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
            float wt[MFSK_LOGMAP_MAXM];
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
                float v[MFSK_LOGMAP_MAXM], m0 = -INFINITY, m1 = -INFINITY;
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
