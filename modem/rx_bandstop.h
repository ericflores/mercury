/* rx_bandstop -- find a narrow keyed foreign signal inside the passband and
 * cut its stretch out of the audio the payload decoder of a WIDE mode gets.
 *
 * A narrow signal that is not ours (RTTY, FT8, a beacon) inside the 1.7 kHz
 * of DATAC1, DATAC17 or QAM16C2 stops the stock receiver even when it is
 * weaker than Mercury: it captures acquisition and the frequency tracker.
 * With the stretch it occupies taken out before the decoder DATAC1 at +5 dB
 * delivered 36 to 40 of 40 under an RTTY-like signal 20 dB over the burst,
 * where the stock receiver delivers 0 (docs/improvements/TRANSMIT-SIDE-
 * RESEARCH.md section 4.2, the bench's `bs` probe, which knew where the
 * signal was).  This module finds it: docs/improvements/30-spectrum-sharing.md,
 * phase 1.  The automatic notch (rx_notch) cannot: it looks for steady lines
 * and a keyed signal has none.
 *
 * Two halves, so the caller decides what audio each is given:
 *   analyse()  the detector, fed the audio as captured (never modifies it);
 *   filter()   the cut: a linear-phase FIR band-stop over the engaged
 *              stretches, 200 samples (25 ms) of delay while engaged, a
 *              bit-for-bit copy while not.
 *
 * Clock-free, no globals, no dependencies beyond rx_notch's FFT: unit-
 * testable alone, usable by the bench tools.
 *
 * Copyright (C) 2026 Rhizomatica
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef RX_BANDSTOP_H
#define RX_BANDSTOP_H

#include <stdbool.h>
#include <stdint.h>

#define RX_BANDSTOP_NFFT    1024   /* 128 ms at 8 kHz: 7.8 Hz bins              */
#define RX_BANDSTOP_HOP     512    /* a spectrum every 64 ms                    */
#define RX_BANDSTOP_NBANDS  38     /* 62.5 Hz each, 312.5 to 2687.5 Hz          */
#define RX_BANDSTOP_RING    160    /* accepted spectra kept per band: 10.2 s    */
#define RX_BANDSTOP_EVAL    8      /* evaluate every this many accepted spectra */
#define RX_BANDSTOP_MAX     2      /* stretches engaged at once                 */
#define RX_BANDSTOP_TAPS    401
#define RX_BANDSTOP_TRACKS  6      /* candidates followed, pending or engaged   */

typedef struct {
    bool used, engaged;
    int  lo, hi;             /* bands, inclusive                              */
    int  run;                /* consecutive evaluations as a candidate        */
    int  miss;               /* consecutive evaluations without (engaged)     */
    int  plo, phi, prun;     /* an engaged stretch's narrower candidate       */
    bool seen;
} rx_bandstop_track_t;

/* The cut as applied: up to two merged ranges, in Hz, margins included. */
typedef struct {
    int    n;
    double f1[RX_BANDSTOP_MAX], f2[RX_BANDSTOP_MAX];
} rx_bandstop_cfg_t;

typedef struct {
    bool on;
    int  fs;

    /* detector */
    float    win[RX_BANDSTOP_NFFT];
    float    frame[RX_BANDSTOP_NFFT];
    int      fill;
    uint64_t nsamp;
    uint64_t narrow_until;     /* samples up to here carry an own-narrow flag */
    float    pw[RX_BANDSTOP_NBANDS][RX_BANDSTOP_RING];
    int      wpos, wcount, since_eval;
    rx_bandstop_track_t trk[RX_BANDSTOP_TRACKS];
    uint64_t engaged, released, changed;   /* counters, for logging           */
    uint64_t accepted, rejected;           /* spectra, for the tests          */

    /* filter */
    int16_t           hist[512];           /* the input, as a ring            */
    uint32_t          hn;
    rx_bandstop_cfg_t applied;
    float             hh[RX_BANDSTOP_TAPS / 2 + 1]; /* half of the symmetric taps */
} rx_bandstop_t;

/* on = false: analyse() returns at once and filter() copies. */
void rx_bandstop_init(rx_bandstop_t *b, bool on, int fs);

/* Feed the detector.  own_narrow: the caller says a narrow Mercury mode is in
 * sync on these samples (its own signal, which is narrow and may stay put for
 * seconds); spectra that contain such samples are left out of the statistics.
 * Never modifies x. */
void rx_bandstop_analyse(rx_bandstop_t *b, const int16_t *x, int n, bool own_narrow);

/* The cut audio.  in and out may be the same buffer.  With nothing engaged
 * (or applied) out is in, bit for bit, with no delay.  Engaged: the filtered
 * audio, delayed by RX_BANDSTOP_TAPS / 2 samples.  The filter changes (none,
 * A, B) only in a call with may_switch true; otherwise the state of the last
 * call is kept, so a burst in progress never sees its timing jump. */
void rx_bandstop_filter(rx_bandstop_t *b, const int16_t *in, int16_t *out, int n, bool may_switch);

/* The engaged stretches as the detector holds them, margins NOT included,
 * lowest first; returns how many (at most max are stored). */
int rx_bandstop_active(const rx_bandstop_t *b, float *lo_hz, float *hi_hz, int max);

#endif
