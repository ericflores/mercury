/* Mercury MFSK -- known bits on the floor's control frames
 * (docs/KNOWN-BITS-FLOOR-FINDINGS.md).
 *
 * A floor read whose decode fails its CRC is decoded again under each
 * hypothesis the decoder holds (the ARQ's predictions of the next control
 * frame, laid out as the floor sends each type: arq_kb_floor_layout), and a
 * frame is taken only if that decode converged, every pinned bit came out as
 * pinned and the CRC16 is of the hypothesis's class.  modem_mfsk.c keeps one
 * mfsk_kb_t per instance and calls mfsk_kb_after_read() after each read's
 * stock decode; everything else is here.
 *
 * Copyright (C) 2026 Rhizomatica
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef MERCURY_MFSK_KNOWN_BITS_H
#define MERCURY_MFSK_KNOWN_BITS_H

#include <stddef.h>
#include <stdint.h>

#include "mfsk_ldpc.h"
#include "mfsk.h"           /* mfsk_cplx */
#include "../modem_backend.h"   /* modem_kb_hyp_t, MODEM_KB_MAX_HYP */

/* What one decode under a hypothesis came to (each of the three apart, for
 * the bench's alternative rules). */
typedef struct { int converged, pins_held, crc_ok; } mfsk_kb_result_t;

/* Called after every read with the read's soft bits (n, code order, positive
 * meaning 0), its stock verdict and the bins they were demapped from (nsym
 * symbols of ncar bins, each its real and imaginary part).  Tests and bench
 * only. */
typedef void (*mfsk_kb_read_tap_fn)(void *arg, const float *llr, int n, int pass,
                                    const double *bins, int nsym, int ncar);

/* A floor decoder's hypotheses (n 0: none -- always, with the switch off),
 * the bits each pins, the decoder input for those decodes, which hypothesis
 * recovered the last frame, and the read tap.  Part of the instance: zeroed
 * with it at open, nothing allocated after. */
typedef struct {
    int             n;
    modem_kb_hyp_t  h[MODEM_KB_MAX_HYP];
    int             bits[MODEM_KB_MAX_HYP];
    float           llr[MFSK_LDPC_MAXN];
    int             hit_tag, hit_bits;
    mfsk_kb_read_tap_fn tap;
    void           *tap_arg;
} mfsk_kb_t;

/* The hypotheses for every read from now on: at most MODEM_KB_MAX_HYP of h
 * (copied), those of a known CRC class that fit payload_bytes and pin
 * something.  Returns how many are held. */
int  mfsk_kb_set(mfsk_kb_t *kb, const modem_kb_hyp_t *h, int n, size_t payload_bytes);

/* The tag of the hypothesis that recovered the last frame (0: none) and the
 * bits it pinned; cleared by the call. */
int  mfsk_kb_hit(mfsk_kb_t *kb, int *npinned);

/* Decode llr (code order) under h, with the decoder code/ws and the CRC as
 * the instance checks it (crc_seed, crc_accept_plain).  bytes_out gets the
 * decode's frame (code->K / 8 bytes, payload and CRC16) whatever the
 * verdict; returns 1 when it is taken.  r, if not NULL, gets the parts. */
int  mfsk_kb_decode(mfsk_kb_t *kb, const mfsk_ldpc_code_t *code, mfsk_ldpc_ws_t *ws, const float *llr,
                    const modem_kb_hyp_t *h, uint16_t crc_seed, int crc_accept_plain,
                    uint8_t *bytes_out, mfsk_kb_result_t *r);

/* After a read's stock decode (verdict pass): the tap, then, if the read
 * failed, each hypothesis in turn.  On a recovery bytes_out holds the frame,
 * *rx_seeded its class (1 seeded) and mfsk_kb_hit() names it.  Returns the
 * read's verdict. */
int  mfsk_kb_after_read(mfsk_kb_t *kb, const mfsk_ldpc_code_t *code, mfsk_ldpc_ws_t *ws, const float *llr,
                        const double *bins, int nsym, int ncar, int pass, uint16_t crc_seed,
                        int crc_accept_plain, uint8_t *bytes_out, int *rx_seeded);

/* The hypotheses through the demapper-decoder loop (mfsk_iter.h), for a read
 * that failed every decode before (pass 0; with it set, nothing is done):
 * each hypothesis's bits pinned as priors of +-MFSK_ITER_PIN, which removes
 * the tones that disagree with them in the demapper, and in the decoder's
 * input, then the loop's rounds on the read's bins rb.  A round's frame is
 * taken under the same rule as mfsk_kb_decode's: the decode converged, every
 * pinned bit held, the CRC of the hypothesis's class.  it is the instance's
 * loop (an opaque struct mfsk_iter).  As mfsk_kb_after_read on a recovery.
 * Returns the read's verdict. */
struct mfsk_iter;
int  mfsk_kb_after_loop(mfsk_kb_t *kb, struct mfsk_iter *it, const mfsk_cplx *rb, const mfsk_ldpc_code_t *code,
                        int rounds, int iters, int pass, uint16_t crc_seed, int crc_accept_plain,
                        uint8_t *bytes_out, int *rx_seeded);

#endif /* MERCURY_MFSK_KNOWN_BITS_H */
