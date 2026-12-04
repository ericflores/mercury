/* Mercury MFSK -- the exact log-MAP demapper with priors, for the
 * demodulator-decoder loop (mfsk_iter.h).
 *
 * From a read's depadded bins (nsym symbols of m->Nc bins, as mfsk_demod
 * takes them): per symbol the noise variance N0 (the mean of each stream's
 * bins but its strongest, as mfsk_demod), the tone SNR g estimated from the
 * read itself (the mean over +-MFSK_LOGMAP_GWIN symbols of strongest bin /
 * N0 - 1, floored at MFSK_LOGMAP_GMIN), and each tone's Rayleigh
 * log-likelihood ratio of carrying the signal, (E / N0) g / (1 + g); then
 * the bit LLRs of every transmitted slot, exact log-MAP over the tones.
 *
 * A prior on a bit is used for the other bits of its symbol, never for the
 * bit's own output (the output is extrinsic).  A prior of +-500 removes the
 * tones that disagree with it (exp(-500) is 0 in float): that is how a bit
 * known in advance is pinned.
 *
 * Float; every buffer is allocated by mfsk_logmap_new, a read allocates
 * nothing.  One workspace serves one decoder at a time.
 *
 * Copyright (C) 2026 Rhizomatica
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef MERCURY_MFSK_LOGMAP_H
#define MERCURY_MFSK_LOGMAP_H

#include "mfsk.h"

/* Largest alphabet the workspace is built for. */
#define MFSK_LOGMAP_MAXM 64
#define MFSK_LOGMAP_GWIN 8
#define MFSK_LOGMAP_GMIN 0.3f

typedef struct mfsk_logmap mfsk_logmap_t;

/* A workspace for reads of nsym symbols of geometry m; NULL on failure or
 * for an alphabet over MFSK_LOGMAP_MAXM. */
mfsk_logmap_t *mfsk_logmap_new(const mfsk_t *m, int nsym);
void mfsk_logmap_free(mfsk_logmap_t *d);

/* The read's tone metrics, kept in d until the next call. */
void mfsk_logmap_prepare(mfsk_logmap_t *d, const mfsk_cplx *rb);

/* The metrics prepare left, for a tool to write others over: nsym x
 * streams x M floats, symbol-major, tones de-hopped, a tone's
 * log-likelihood ratio of carrying the signal. */
float *mfsk_logmap_metrics(mfsk_logmap_t *d);

/* Bit LLRs of every transmitted slot (nsym x bits per symbol of them,
 * positive favours 0), exact log-MAP, clamped at +-30.  prior (or NULL): an
 * a priori LLR per slot, used for the other bits of its symbol only. */
void mfsk_logmap_demap(mfsk_logmap_t *d, const float *prior, float *out);

#endif /* MERCURY_MFSK_LOGMAP_H */
