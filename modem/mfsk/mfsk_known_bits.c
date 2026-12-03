/* Mercury MFSK -- known bits on the floor's control frames.  See
 * mfsk_known_bits.h.
 *
 * A control frame on the floor is 14 bytes in a 98-byte frame, the rest
 * zeros, so a receiver that assumes its type knows 695 to 776 of the 784
 * payload bits (arq_kb_floor_layout).  Pinned in the decoder's input, every
 * such frame that reached the decoder decoded on the bench where today's
 * decode takes 0-16 % of them (docs/MFSK-BICM-ID-FINDINGS.md, "Known
 * bits").  So a read whose decode fails its CRC is decoded again under each
 * hypothesis the instance holds (kb_set: the ARQ's, laid out as the floor
 * sends that type), in order, and a frame is taken only when
 *   - the decode converged.  mfsk_ldpc_decode_ws stops on the hard
 *     decisions of its posteriors, every bit's, satisfying every parity
 *     check; with this code's accumulator parity that means they are the
 *     codeword their information bits encode -- a codeword test, unlike the
 *     OFDM decoder's count from extrinsic signs (handbook, pitfall 21).
 *     test_known_bits_floor pins this down;
 *   - every pinned bit came out as pinned;
 *   - the CRC16 is of the hypothesis's class, under the seed and with the
 *     plain CRC accepted only where the stock path accepts it
 *     (mfsk_frame_crc_ok).
 * Each hypothesis tried is one more 2^-16 chance for a wrong frame at the
 * CRC: there are at most MODEM_KB_MAX_HYP a read.
 *
 * The pins go in the decoder only.  Removing the tones that disagree with
 * them in the demapper as well turns most of the right decodes this rule
 * refuses (4 % of them did not converge in 50 iterations) into converged
 * ones, for 3 % more frames recovered (1,331 against 1,292 in 3,200 bursts
 * at the cliff, the findings, "The demapper"); left to the demapper with
 * priors of proposal 38's loop, where the pins belong.  Their magnitude is
 * DATAC16's (freedv_redecode_known), far past mfsk_demod's clamp of 5.
 *
 * Copyright (C) 2026 Rhizomatica
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "mfsk_known_bits.h"

#include <string.h>

#include "freedv_api.h"   /* freedv_gen_crc16 -- codec-independent CRC16 */
#include "mfsk_iter.h"

#define MFSK_KB_PIN_LLR 100.0f

int mfsk_kb_decode(mfsk_kb_t *kb, const mfsk_ldpc_code_t *code, mfsk_ldpc_ws_t *ws, const float *llr,
                   const modem_kb_hyp_t *hy, uint16_t crc_seed, int crc_accept_plain,
                   uint8_t *bytes_out, mfsk_kb_result_t *r)
{
    mfsk_kb_result_t res = { 0, 0, 0 };
    int nb = hy->nbytes;
    size_t frame_bytes = (size_t)code->K / 8;
    if (r) *r = res;
    if ((hy->crc_class != 1 && hy->crc_class != 2) || nb <= 0 || nb > MODEM_KB_MAX_BYTES ||
        (size_t)nb > frame_bytes - 2)
        return 0;
    memcpy(kb->llr, llr, (size_t)code->N * sizeof(float));
    int npin = 0;
    for (int i = 0; i < nb * 8; i++)
    {
        int sh = 7 - (i & 7);
        if (!((hy->mask[i >> 3] >> sh) & 1)) continue;
        /* positive means 0 (mfsk_ldpc.h; test_known_bits_floor) */
        kb->llr[i] = ((hy->known[i >> 3] >> sh) & 1) ? -MFSK_KB_PIN_LLR : MFSK_KB_PIN_LLR;
        npin++;
    }
    if (!npin)
        return 0;                   /* that is the decode that failed */
    int out_bits[MFSK_LDPC_MAXK];   /* not static: decoders run side by side */
    res.converged = mfsk_ldpc_decode_ws(ws, code, kb->llr, out_bits, 50);
    res.pins_held = 1;
    for (int i = 0; i < nb * 8 && res.pins_held; i++)
    {
        int sh = 7 - (i & 7);
        if (((hy->mask[i >> 3] >> sh) & 1) && out_bits[i] != ((hy->known[i >> 3] >> sh) & 1))
            res.pins_held = 0;
    }
    size_t nbytes = frame_bytes;
    for (size_t by = 0; by < nbytes; by++)
    {
        uint8_t v = 0;
        for (int bit = 0; bit < 8; bit++)
            v = (uint8_t)((v << 1) | (out_bits[by * 8 + bit] & 1));
        bytes_out[by] = v;
    }
    uint16_t crc = freedv_gen_crc16(bytes_out, (int)(nbytes - 2));
    uint16_t got = (uint16_t)((bytes_out[nbytes - 2] << 8) | bytes_out[nbytes - 1]);
    if (hy->crc_class == 2)
        res.crc_ok = crc_seed && (uint16_t)(crc ^ crc_seed) == got;
    else
        res.crc_ok = (!crc_seed || crc_accept_plain) && crc == got;
    if (r) *r = res;
    return res.converged && res.pins_held && res.crc_ok;
}

int mfsk_kb_after_read(mfsk_kb_t *kb, const mfsk_ldpc_code_t *code, mfsk_ldpc_ws_t *ws, const float *llr,
                       const double *bins, int nsym, int ncar, int pass, uint16_t crc_seed,
                       int crc_accept_plain, uint8_t *bytes_out, int *rx_seeded)
{
    kb->hit_tag = 0;
    if (kb->tap)
        kb->tap(kb->tap_arg, llr, code->N, pass, bins, nsym, ncar);
    for (int i = 0; i < kb->n && !pass; i++)
    {
        if (!mfsk_kb_decode(kb, code, ws, llr, &kb->h[i], crc_seed, crc_accept_plain, bytes_out, NULL))
            continue;
        pass = 1;
        *rx_seeded = kb->h[i].crc_class == 2;
        kb->hit_tag = kb->h[i].tag;
        kb->hit_bits = kb->bits[i];
    }
    return pass;
}

/* The frame of K info bits packed into out; whether its CRC16 is of the
 * class asked for, as mfsk_kb_decode checks it. */
static int kb_crc_class_ok(const int *bits, size_t frame_bytes, int crc_class, uint16_t crc_seed,
                           int crc_accept_plain, uint8_t *out)
{
    for (size_t by = 0; by < frame_bytes; by++)
    {
        uint8_t v = 0;
        for (int bit = 0; bit < 8; bit++)
            v = (uint8_t)((v << 1) | (bits[by * 8 + bit] & 1));
        out[by] = v;
    }
    uint16_t crc = freedv_gen_crc16(out, (int)(frame_bytes - 2));
    uint16_t got = (uint16_t)((out[frame_bytes - 2] << 8) | out[frame_bytes - 1]);
    if (crc_class == 2)
        return crc_seed && (uint16_t)(crc ^ crc_seed) == got;
    return (!crc_seed || crc_accept_plain) && crc == got;
}

typedef struct {
    struct mfsk_iter *it;
    const modem_kb_hyp_t *hy;
    size_t frame_bytes;
    uint16_t crc_seed;
    int crc_accept_plain;
    uint8_t *out;
} kb_loop_ctx_t;

/* The loop's check under a hypothesis: converged, every pin held, the CRC. */
static int kb_loop_check(void *user, const int *info)
{
    kb_loop_ctx_t *c = (kb_loop_ctx_t *)user;
    if (!mfsk_iter_converged(c->it))
        return 0;
    const modem_kb_hyp_t *hy = c->hy;
    for (int i = 0; i < hy->nbytes * 8; i++)
    {
        int sh = 7 - (i & 7);
        if (((hy->mask[i >> 3] >> sh) & 1) && info[i] != ((hy->known[i >> 3] >> sh) & 1))
            return 0;
    }
    return kb_crc_class_ok(info, c->frame_bytes, hy->crc_class, c->crc_seed, c->crc_accept_plain, c->out);
}

int mfsk_kb_after_loop(mfsk_kb_t *kb, struct mfsk_iter *it, const mfsk_cplx *rb, const mfsk_ldpc_code_t *code,
                       int rounds, int iters, int pass, uint16_t crc_seed, int crc_accept_plain,
                       uint8_t *bytes_out, int *rx_seeded)
{
    if (pass || !it || !rb)
        return pass;
    kb_loop_ctx_t c = { it, NULL, (size_t)code->K / 8, crc_seed, crc_accept_plain, bytes_out };
    for (int i = 0; i < kb->n && !pass; i++)
    {
        const modem_kb_hyp_t *hy = &kb->h[i];
        if ((size_t)hy->nbytes > c.frame_bytes - 2)
            continue;
        /* kb->llr holds the pins here, per code position (mfsk_iter_decode) */
        memset(kb->llr, 0, (size_t)code->N * sizeof(float));
        for (int b = 0; b < hy->nbytes * 8; b++)
        {
            int sh = 7 - (b & 7);
            if ((hy->mask[b >> 3] >> sh) & 1)
                kb->llr[b] = ((hy->known[b >> 3] >> sh) & 1) ? -MFSK_ITER_PIN : MFSK_ITER_PIN;
        }
        c.hy = hy;
        if (mfsk_iter_decode(it, rb, kb->llr, rounds, iters, kb_loop_check, &c, NULL) <= 0)
            continue;
        pass = 1;
        *rx_seeded = hy->crc_class == 2;
        kb->hit_tag = hy->tag;
        kb->hit_bits = kb->bits[i];
    }
    return pass;
}

int mfsk_kb_set(mfsk_kb_t *kb, const modem_kb_hyp_t *hy, int n, size_t payload_bytes)
{
    kb->n = 0;
    kb->hit_tag = 0;
    for (int i = 0; hy && i < n && kb->n < MODEM_KB_MAX_HYP; i++)
    {
        if ((hy[i].crc_class != 1 && hy[i].crc_class != 2) || hy[i].nbytes <= 0 ||
            hy[i].nbytes > MODEM_KB_MAX_BYTES || (size_t)hy[i].nbytes > payload_bytes)
            continue;
        int bits = 0;
        for (int b = 0; b < hy[i].nbytes; b++) bits += __builtin_popcount(hy[i].mask[b]);
        if (!bits) continue;
        kb->h[kb->n] = hy[i];
        kb->bits[kb->n++] = bits;
    }
    return kb->n;
}

int mfsk_kb_hit(mfsk_kb_t *kb, int *npinned)
{
    int tag = kb->hit_tag;
    if (npinned) *npinned = tag ? kb->hit_bits : 0;
    kb->hit_tag = 0;
    return tag;
}
