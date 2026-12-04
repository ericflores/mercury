/* Mercury MFSK -- a sum-product LDPC decoder in float, for the
 * demodulator-decoder loop (mfsk_iter.h).
 *
 * The exact tanh rule, each check's outputs from forward and backward
 * partial products; messages started afresh at every call; stops when every
 * check is satisfied.  The stock receiver keeps its normalized min-sum
 * (mfsk_ldpc.h): sum-product needs LLRs on a true scale, which the loop's
 * log-MAP demapper gives and the stock max-log soft bits do not
 * (docs/MFSK-BICM-ID-FINDINGS.md: sum-product on the stock soft bits
 * -0.20 to +0.10 dB).
 *
 * Every buffer (the code's Tanner graph in check order, a variable-to-edge
 * index, the edge messages) is allocated by mfsk_ldpc_sp_new; a decode
 * allocates nothing.  One workspace serves one decoder at a time.
 *
 * Copyright (C) 2026 Rhizomatica
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef MERCURY_MFSK_LDPC_SP_H
#define MERCURY_MFSK_LDPC_SP_H

#include "mfsk_ldpc.h"

/* Largest check degree the workspace is built for. */
#define MFSK_LDPC_SP_MAXCDEG 32

typedef struct mfsk_ldpc_sp mfsk_ldpc_sp_t;

/* A workspace for code c; NULL on failure or for a check of more than
 * MFSK_LDPC_SP_MAXCDEG bits. */
mfsk_ldpc_sp_t *mfsk_ldpc_sp_new(const mfsk_ldpc_code_t *c);
void mfsk_ldpc_sp_free(mfsk_ldpc_sp_t *w);

/* Decode N channel LLRs (code order, positive favours 0); post gets the N
 * posteriors.  Returns 1 if every check was satisfied; *iters (or NULL)
 * the iterations run. */
int mfsk_ldpc_sp_decode(mfsk_ldpc_sp_t *w, const float *llr, float *post, int max_iter, int *iters);

#endif /* MERCURY_MFSK_LDPC_SP_H */
