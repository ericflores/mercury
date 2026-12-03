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
 * The demapper is mfsk_logmap.h, the decoder mfsk_ldpc_sp.h; this file is
 * the loop between them.  Everything is float and every buffer is allocated
 * once, by mfsk_iter_new: a decode allocates nothing.  One workspace serves
 * one decoder; two decodes must not share one at the same time.
 *
 * Copyright (C) 2026 Rhizomatica
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef MERCURY_MFSK_ITER_H
#define MERCURY_MFSK_ITER_H

#include "mfsk.h"
#include "mfsk_ldpc.h"
#include "mfsk_logmap.h"
#include "mfsk_ldpc_sp.h"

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

typedef struct mfsk_iter mfsk_iter_t;

/* A workspace for reads of nsym symbols of geometry m, the code c, and the
 * interleaver ilv (nb transmitted bit slots, slot t carries coded bit
 * ilv[t]; slots with ilv[t] >= c->N are padding).  ilv is copied.  NULL on
 * failure or for a geometry it does not support (M > MFSK_LOGMAP_MAXM, a
 * check of more than MFSK_LDPC_SP_MAXCDEG bits). */
mfsk_iter_t *mfsk_iter_new(const mfsk_t *m, const mfsk_ldpc_code_t *c, const int *ilv, int nb, int nsym);
void mfsk_iter_free(mfsk_iter_t *w);

/* A decoder's loop switched on (*w made, as mfsk_iter_new, if NULL) or off
 * (*w freed and NULL).  Returns whether it is on. */
int mfsk_iter_switch(mfsk_iter_t **w, int on, const mfsk_t *m, const mfsk_ldpc_code_t *c, const int *ilv, int nb,
                     int nsym);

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

/* The loop on the metrics the demapper holds (mfsk_iter_decode prepares
 * them from the read first), for a tool that wrote others over them
 * (mfsk_logmap_metrics of mfsk_iter_demapper). */
int mfsk_iter_run(mfsk_iter_t *w, const float *pin, int rounds, int iters, mfsk_iter_check_fn check, void *user,
                  int *info_out);
mfsk_logmap_t *mfsk_iter_demapper(mfsk_iter_t *w);

/* Whether the round just run (the one the check is called for) decoded to a
 * word satisfying every parity check: the known-bits rule needs it
 * (mfsk_known_bits.h). */
int mfsk_iter_converged(const mfsk_iter_t *w);

#endif /* MERCURY_MFSK_ITER_H */
