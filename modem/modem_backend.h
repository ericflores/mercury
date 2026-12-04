/* Mercury modem-backend abstraction — a waveform-codec vtable.
 *
 * Mercury's datalink/ARQ layer is codec-agnostic: it hands the modem opaque
 * frames (payload + 2-byte CRC16) and gets frames back only when the CRC is
 * valid.  Historically the modem layer called codec2/FreeDV directly.  This
 * interface lets more than one modem architecture coexist behind one seam: a
 * backend turns frame bytes into int16 passband audio (TX) and audio back into
 * frame bytes + a sync/detect flag (RX).  FreeDV is one backend; the
 * non-coherent MFSK weak-signal mode is another.
 *
 * A backend is selected per mode (a plain mode int).  The two DSP funnels in
 * modem.c (send_modulated_data on TX, rx_decoder_consume_chunk on RX) dispatch
 * through the vtable; nothing above the modem layer knows which backend runs.
 *
 * Copyright (C) 2026 Rhizomatica
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef MERCURY_MODEM_BACKEND_H
#define MERCURY_MODEM_BACKEND_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

/* Per-mode codec instance: a backend + its opaque context (e.g. a struct
 * freedv * for the FreeDV backend, an mfsk_modem_t * for MFSK). */
typedef struct modem_backend modem_backend_t;

typedef struct {
    const modem_backend_t *be;
    void                  *ctx;
} modem_codec_t;

/* Known bits on a backend that reads a frame several times inside one
 * rawdata_rx() call (the MFSK floor; docs/KNOWN-BITS-FLOOR-FINDINGS.md): a
 * hypothesis about the next frame's payload, laid out as the whole frame.
 * MODEM_KB_MAX_HYP is the ARQ's ARQ_KB_MAX_HYP (each one tried is one more
 * 2^-16 chance for a wrong frame at the CRC); MODEM_KB_MAX_BYTES the floor's
 * payload (K = 800 bits, less the CRC16). */
#define MODEM_KB_MAX_HYP   2
#define MODEM_KB_MAX_BYTES 98
typedef struct {
    int     tag;                          /* the caller's name for it (kb_hit) */
    int     crc_class;                    /* 1 plain, 2 seeded with the instance's seed */
    int     nbytes;                       /* payload bytes described, from the frame's start */
    uint8_t known[MODEM_KB_MAX_BYTES];    /* the bits' values where mask is set */
    uint8_t mask[MODEM_KB_MAX_BYTES];     /* MSB first, as the frame's bytes */
} modem_kb_hyp_t;

/* Reads a backend's optional receive paths took and those they delivered
 * (rx_recovery).  A read is one decode of a frame's symbols that the stock
 * decode had failed; the MFSK receiver may read a frame more than once. */
typedef struct {
    unsigned long loop_reads, loop_ok;       /* the demodulator-decoder loop (rx_mfsk_iterative) */
    unsigned long kb_reads, kb_ok;           /* known bits on the floor (rx_known_bits) */
    unsigned long kbloop_reads, kbloop_ok;   /* known bits through the loop (rx_mfsk_kb_loop) */
} modem_rx_recovery_t;

/* Every function takes the instance context. TX builders write int16 passband
 * samples and return the sample count; rawdata_rx returns decoded frame bytes
 * (0 when no CRC-valid frame is available yet). All rates are 8 kHz passband.
 *
 * The RX contract mirrors FreeDV's streaming model so the RX funnel is codec-
 * agnostic: nin() reports how many samples the backend wants next, rawdata_rx()
 * is fed that many and may buffer internally (a burst codec accumulates a whole
 * preamble+payload+postamble window before returning bytes). */
struct modem_backend {
    const char *name;

    /* lifecycle */
    void *(*open)(int mode);                 /* create instance for mode, or NULL */
    void  (*close)(void *ctx);
    void  (*configure)(void *ctx, int frames_per_burst, int verbosity);

    /* geometry */
    int   (*bits_per_frame)(void *ctx);      /* payload+CRC bits (bytes = /8) */
    int   (*n_tx_samples)(void *ctx);        /* samples per data frame */
    int   (*n_max_rx_samples)(void *ctx);    /* RX demod buffer sizing */
    int   (*n_nom_samples)(void *ctx);       /* nominal samples (settle time) */
    int   (*sample_rate)(void *ctx);         /* Hz (8000) */
    /* Occupied bandwidth in Hz, for the UI to report.  OPTIONAL: leave NULL
     * when the backend cannot answer honestly -- the caller then reports no
     * bandwidth rather than a number nobody measured. */
    int   (*bandwidth_hz)(void *ctx);
    int   (*get_mode)(void *ctx);            /* the mode int */
    int   (*frames_per_burst)(void *ctx);

    /* TX: build int16 passband audio */
    int   (*preamble_tx)(void *ctx, int16_t *out);
    int   (*rawdata_tx)(void *ctx, int16_t *out, const uint8_t *frame);
    int   (*postamble_tx)(void *ctx, int16_t *out);

    /* RX */
    int   (*nin)(void *ctx);
    int   (*rawdata_rx)(void *ctx, uint8_t *bytes_out, const int16_t *demod_in);
    void  (*get_stats)(void *ctx, int *sync, float *snr);
    int   (*get_rx_status)(void *ctx);
    /* The mode of the frame rawdata_rx last returned, for a codec that
     * decodes more than one (optional; null-checked, the worker's mode
     * otherwise): the control codec's short frame is reported as itself
     * (modem_ctl.c).  Not get_mode, which the TX path reads on the same
     * instance. */
    int   (*rx_mode)(void *ctx);

    /* HARQ soft-combining across retransmissions (optional: leave NULL if
     * unsupported; the modem layer null-checks before calling). */
    void  (*harq_reset)(void *ctx);
    void  (*set_harq)(void *ctx, int enabled);

    /* Drop any sync the decoder currently holds, so the next burst is
     * acquired cold (optional; null-checked).  Used to release a sync the
     * payload plane picked up off a control burst -- see rx_worker_thread. */
    void  (*unsync)(void *ctx);

    /* Drop what a flush must drop that the codec keeps outside the sync
     * unsync releases (optional; null-checked): the control codec's short
     * frame receiver, whose frame our own keydown's end would complete
     * (modem_ctl.c).  Called on every flush that does not unsync. */
    void  (*flush)(void *ctx);

    /* Carousel session CRC seed (optional; null-checked): the CRC16 of every
     * frame is XORed with the seed, so an earlier or foreign session's frames
     * fail it.  accept_plain also accepts an unseeded CRC (the control plane
     * must still hear a CALL from outside the session).  rx_crc_seeded says
     * whether the last frame decoded matched the seed. */
    void  (*set_crc_seed)(void *ctx, uint16_t seed, int accept_plain);
    int   (*rx_crc_seeded)(void *ctx);

    /* The carrier offset the last frame decoded arrived at, in Hz: positive
     * when it was above nominal (the far radio's dial, plus whatever a
     * sample-clock error shifts the band's centre by).  Optional
     * (null-checked); returns 0 when the backend has no estimate. */
    int   (*get_freq_offset)(void *ctx, float *hz);

    /* Known bits (optional; null-checked; docs/improvements/38).
     * kb_failed: the last rawdata_rx() completed a frame that failed every
     * decode attempt, and the backend kept its soft bits.  kb_redecode:
     * decode that frame again with the bits set in mask (nbytes of the
     * frame, MSB first) pinned to their value in known; the frame bytes go
     * to bytes_out and their count is returned only when the decode
     * converged and the CRC16 is of crc_class (1 plain, 2 seeded), else 0.
     * Called right after rawdata_rx(), under the same instance lock. */
    int   (*kb_failed)(void *ctx);
    int   (*kb_redecode)(void *ctx, const uint8_t *known, const uint8_t *mask, int nbytes,
                         int crc_class, uint8_t *bytes_out);
    /* The decode chain (optional; null-checked; docs/OSD-CHAIN-FINDINGS.md).
     * With it on, kb_failed also reports a frame the instance kept for it,
     * kb_redecode runs the chain (pins, capped sum-product, OSD) instead of
     * a plain decode, and kb_osd is the case where nothing is known but the
     * code's own unused bits: the frame bytes go to bytes_out, the CRC class
     * that passed (1 plain, 2 seeded) to *crc_class, and their count is
     * returned, else 0.  Same calling rules as kb_redecode. */
    int   (*kb_osd)(void *ctx, uint8_t *bytes_out, int *crc_class);
    /* Known bits where the backend reads inside rawdata_rx() (optional;
     * null-checked).  kb_set: from the next read on, a read whose decode
     * fails its CRC is decoded again under each of these n hypotheses (at
     * most MODEM_KB_MAX_HYP, in order; n 0: none, the stock receiver), and a
     * frame is taken only when that decode converged, every pinned bit came
     * out as pinned and the CRC16 is of the hypothesis's class.  Copied;
     * returns how many the instance holds.  kb_hit: the tag of the
     * hypothesis that recovered the frame the last rawdata_rx() returned
     * (0: none did) and how many bits it pinned; the call clears it.  Both
     * under the instance lock. */
    int   (*kb_set)(void *ctx, const modem_kb_hyp_t *h, int n);
    int   (*kb_hit)(void *ctx, int *npinned);
    /* What the recovery switches did, for the one INFO line a session ends
     * with (modem.c, rx_recovery_report; both optional, under the instance
     * lock).  kb_crc_checks: the CRC tests the decode chain has made on
     * this instance since it was opened.  rx_recovery: add this instance's
     * counts of reads to *sum and zero them. */
    long  (*kb_crc_checks)(void *ctx);
    void  (*rx_recovery)(void *ctx, modem_rx_recovery_t *sum);
};

static inline bool modem_codec_valid(const modem_codec_t *c)
{
    return c && c->be && c->ctx;
}

#endif /* MERCURY_MODEM_BACKEND_H */
