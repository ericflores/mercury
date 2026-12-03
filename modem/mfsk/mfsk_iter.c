/* Mercury MFSK -- a demodulator-decoder loop (BICM-ID) for a payload read
 * whose decode failed.  See mfsk_iter.h; the demapper is mfsk_logmap.c, the
 * decoder mfsk_ldpc_sp.c.
 *
 * Ported from the bench prototype of the measurement
 * (docs/bicm-id-results/tools/bicm_bench.c, messages restarted each round).
 *
 * Copyright (C) 2026 Rhizomatica
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "mfsk_iter.h"

#include <stdlib.h>
#include <string.h>

struct mfsk_iter
{
    mfsk_logmap_t *dm;        /* the demapper */
    mfsk_ldpc_sp_t *dec;      /* the decoder */
    int nb, N, K;
    int *ilv;                 /* nb: slot -> code position (>= N: padding) */
    float *prior, *ls;        /* nb: slot order */
    float *lc, *post;         /* N: code order */
    int *info;                /* K */
    int converged;            /* the last round's decode satisfied every check */
};

void mfsk_iter_free(mfsk_iter_t *w)
{
    if (!w) return;
    mfsk_logmap_free(w->dm); mfsk_ldpc_sp_free(w->dec);
    free(w->ilv); free(w->prior); free(w->ls); free(w->lc); free(w->post); free(w->info);
    free(w);
}

mfsk_iter_t *mfsk_iter_new(const mfsk_t *m, const mfsk_ldpc_code_t *c, const int *ilv, int nb, int nsym)
{
    if (!m || !c || !ilv || nb != nsym * m->nBits * m->nStreams || nb < c->N)
        return NULL;
    mfsk_iter_t *w = (mfsk_iter_t *)calloc(1, sizeof(*w));
    if (!w) return NULL;
    w->nb = nb;
    w->N = c->N;
    w->K = c->K;
    w->dm     = mfsk_logmap_new(m, nsym);
    w->dec    = mfsk_ldpc_sp_new(c);
    w->ilv    = (int *)malloc((size_t)nb * sizeof(int));
    w->prior  = (float *)malloc((size_t)nb * sizeof(float));
    w->ls     = (float *)malloc((size_t)nb * sizeof(float));
    w->lc     = (float *)malloc((size_t)c->N * sizeof(float));
    w->post   = (float *)malloc((size_t)c->N * sizeof(float));
    w->info   = (int *)malloc((size_t)c->K * sizeof(int));
    if (!w->dm || !w->dec || !w->ilv || !w->prior || !w->ls || !w->lc || !w->post || !w->info)
    {
        mfsk_iter_free(w);
        return NULL;
    }
    memcpy(w->ilv, ilv, (size_t)nb * sizeof(int));
    return w;
}

int mfsk_iter_switch(mfsk_iter_t **w, int on, const mfsk_t *m, const mfsk_ldpc_code_t *c, const int *ilv, int nb,
                     int nsym)
{
    if (on && !*w)
        *w = mfsk_iter_new(m, c, ilv, nb, nsym);
    else if (!on && *w)
    {
        mfsk_iter_free(*w);
        *w = NULL;
    }
    return *w != NULL;
}

int mfsk_iter_converged(const mfsk_iter_t *w)
{
    return w ? w->converged : 0;
}

mfsk_logmap_t *mfsk_iter_demapper(mfsk_iter_t *w)
{
    return w->dm;
}

int mfsk_iter_decode(mfsk_iter_t *w, const mfsk_cplx *rb, const float *pin, int rounds, int iters,
                     mfsk_iter_check_fn check, void *user, int *info_out)
{
    mfsk_logmap_prepare(w->dm, rb);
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
        mfsk_logmap_demap(w->dm, w->prior, w->ls);
        for (int t = 0; t < nb; t++)
        {
            int j = ilv[t];
            if (j < N) w->lc[j] = w->ls[t] + (pin ? pin[j] : 0.0f);
        }
        w->converged = mfsk_ldpc_sp_decode(w->dec, w->lc, w->post, iters, NULL);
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
