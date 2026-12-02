/* Mercury MFSK -- a demodulator-decoder loop (BICM-ID) for a payload read
 * whose decode failed.
 *
 * The stock receiver demaps each symbol once (max-log on the tone energies,
 * mfsk_demod) and decodes once (normalized min-sum, mfsk_ldpc_decode_ws).
 * When that fails its CRC, this runs on the same read, the same 32-tone
 * energies:
 *
 *   round r: demap every symbol with the exact log-MAP rule on the Rayleigh
 *   likelihood, using as a prior on each bit the decoder's extrinsic output
 *   from round r-1 (none in round 1); decode with sum-product (the exact tanh
 *   rule); check the CRC; stop at the first pass.
 *
 * A prior on a bit is used for the other bits of its symbol, never for the
 * bit's own output (the demapper's output is extrinsic).  A prior of
 * +-MFSK_ITER_PIN removes the tones that disagree with it: that is how a bit
 * known in advance (a known-bit predictor, not part of this file) is pinned.
 *
 * Measured (docs/MFSK-BICM-ID-FINDINGS.md, bench, 281-381 frames reaching
 * the decoder a point): +0.90 dB at the 50 % point on CCIR Poor, +0.88 dB on
 * the 7 ms NVIS preset, +0.36 dB on AWGN, against the stock decoder.  The
 * loop is the gain: one round of the same demapper and decoder gives -0.10
 * to +0.25 dB.
 *
 * Everything is float and every buffer is allocated once, by mfsk_iter_new:
 * a decode allocates nothing.  One workspace serves one decoder; two decodes
 * must not share one at the same time.
 *
 * Copyright (C) 2026 Rhizomatica
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef MERCURY_MFSK_ITER_H
#define MERCURY_MFSK_ITER_H

#include "mfsk.h"
#include "mfsk_ldpc.h"

/* Rounds of the loop.  2 rounds gave 0.2-0.7 dB, the third 0.15-0.2 dB more
 * (AWGN +0.21 -> +0.36, CCIR Poor +0.72 -> +0.90, NVIS +0.70 -> +0.88 dB at
 * 25 iterations).  A 4th and 5th added 3-11 points of delivery at one point
 * per channel, not measured at the 50 % point: left for a later measurement. */
#define MFSK_ITER_ROUNDS 3
/* Sum-product iterations a round.  15 gave +0.35 / +0.85 / +0.88 dB, 25
 * +0.36 / +0.90 / +0.88, 50 +0.37 / +0.93 / +0.94 (AWGN / CCIR Poor / NVIS)
 * at about twice the CPU of 25 on a frame that fails. */
#define MFSK_ITER_ITERS 25
/* A prior this large removes the tones that disagree (exp(-500) is 0 in
 * float); the decoder then sees the bit as certain. */
#define MFSK_ITER_PIN 500.0f
/* Largest alphabet and check degree the workspace is built for. */
#define MFSK_ITER_MAXM 64
#define MFSK_ITER_MAXCDEG 32

typedef struct mfsk_iter mfsk_iter_t;

/* A workspace for reads of nsym symbols of geometry m, the code c, and the
 * interleaver ilv (nb transmitted bit slots, slot t carries coded bit
 * ilv[t]; slots with ilv[t] >= c->N are padding).  ilv is copied.  NULL on
 * failure or for a geometry it does not support (M > MFSK_ITER_MAXM, a
 * check of more than MFSK_ITER_MAXCDEG bits). */
mfsk_iter_t *mfsk_iter_new(const mfsk_t *m, const mfsk_ldpc_code_t *c, const int *ilv, int nb, int nsym);
void mfsk_iter_free(mfsk_iter_t *w);

/* Called after each round with the round's K info bits; returns non-zero if
 * the frame passes (the modem's CRC, with its session seed). */
typedef int (*mfsk_iter_check_fn)(void *user, const int *info);

/* The loop on one read: rb holds nsym x m->Nc depadded bins (the receiver's
 * read, as mfsk_demod takes them).  pin (or NULL): per CODE position, 0 for
 * a free bit, +-MFSK_ITER_PIN for a bit known to be 0 (+) or 1 (-).  Runs up
 * to `rounds` rounds of `iters` iterations and stops at the first round the
 * check passes; info_out (or NULL) gets that round's K info bits.  Returns
 * the round that passed (1..rounds), or 0. */
int mfsk_iter_decode(mfsk_iter_t *w, const mfsk_cplx *rb, const float *pin, int rounds, int iters,
                     mfsk_iter_check_fn check, void *user, int *info_out);

/* ---- the parts, for tests and bench tools ---- */

/* The read's tone metrics (kept in w until the next call): per symbol the
 * noise variance N0 (the mean of each stream's bins but its strongest, as
 * mfsk_demod), the tone SNR g estimated from the read itself (the mean over
 * +-MFSK_ITER_GWIN symbols of strongest bin / N0 - 1, floored at
 * MFSK_ITER_GMIN), and each tone's Rayleigh log-likelihood
 * (E / N0) g / (1 + g). */
#define MFSK_ITER_GWIN 8
#define MFSK_ITER_GMIN 0.3f
void mfsk_iter_prepare(mfsk_iter_t *w, const mfsk_cplx *rb);

/* Bit LLRs of every transmitted slot (nb of them, positive favours 0) from
 * the prepared metrics, exact log-MAP over the tones, clamped at +-30.
 * prior (or NULL): an a priori LLR per slot, used for the other bits of its
 * symbol only. */
void mfsk_iter_demap(mfsk_iter_t *w, const float *prior, float *out);

/* The loop on the metrics mfsk_iter_prepare left (mfsk_iter_decode is the
 * two), or on metrics a tool wrote over them (mfsk_iter_metrics: nsym x
 * streams x M floats, symbol-major, tones de-hopped, a tone's
 * log-likelihood ratio of carrying the signal). */
int mfsk_iter_run(mfsk_iter_t *w, const float *pin, int rounds, int iters, mfsk_iter_check_fn check, void *user,
                  int *info_out);
float *mfsk_iter_metrics(mfsk_iter_t *w);

/* Sum-product decode of N channel LLRs (code order), messages started
 * afresh; post gets the N posteriors.  Stops when every check is satisfied.
 * Returns 1 if it did; *iters (or NULL) the iterations run. */
int mfsk_iter_sp_decode(mfsk_iter_t *w, const float *llr, float *post, int max_iter, int *iters);

#endif /* MERCURY_MFSK_ITER_H */
