/* MFSK modem backend — non-coherent 32-MFSK weak-signal mode behind the
 * modem_backend_t vtable.
 *
 * This is backend #2: a burst codec (preamble + LDPC-coded MFSK payload +
 * postamble) that reaches ~10 dB below the OFDM data modes.  It presents the
 * same frame contract as FreeDV (opaque payload + 2-byte CRC16 in/out, bytes
 * returned only on CRC-valid) so the datalink layer is unchanged; internally
 * the RX side keeps its own sliding sample window and runs the non-coherent
 * preamble correlator + energy demod + LDPC decode.
 *
 * Copyright (C) 2026 Rhizomatica
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef MERCURY_MODEM_MFSK_H
#define MERCURY_MODEM_MFSK_H

#include "modem_backend.h"
#include "mfsk/mfsk_known_bits.h"   /* the known-bits types of the test API below */

/* Mode integer for the MFSK fringe mode.  Chosen well clear of the FreeDV
 * mode enum (which currently tops out at QAM16C2=25) so it can never collide
 * with a codec2 mode; backend_for_mode() routes it to the MFSK backend. */
#define MERCURY_MODE_MFSK 100
/* 500 Hz geometries of the same burst (same code, frame and patterns' tone
 * lists):
 *   102  16 tones at 31.25 Hz (4 bits a 40 ms symbol), measurement only
 *   103  32 tones at 15.625 Hz (5 bits an 80 ms symbol), the floor of a
 *        BW500 session (arq_floor_mode) */
#define MERCURY_MODE_MFSK_N16 102
#define MERCURY_MODE_MFSK_N32 103
/* A 2 kHz geometry: 32 tones at 62.5 Hz (5 bits a 20 ms symbol), 531..2469
 * Hz -- the floor's burst in half its airtime, rung 1 of the BW2300 and
 * BW2750 ladders (between the floor and the OFDM rungs). */
#define MERCURY_MODE_MFSK_W2 104

/* Any of the MFSK backend's modes. */
static inline int mercury_mode_is_mfsk(int mode)
{
    return mode == MERCURY_MODE_MFSK || mode == MERCURY_MODE_MFSK_N16 || mode == MERCURY_MODE_MFSK_N32 ||
           mode == MERCURY_MODE_MFSK_W2;
}

extern const modem_backend_t modem_backend_mfsk;

/* ---- The demodulator-decoder loop (BICM-ID) on a failed read ----
 * When a payload read fails its CRC, the same read goes round a loop: an
 * exact log-MAP demapper on the Rayleigh likelihood, a sum-product decoder,
 * the decoder's extrinsic output back to the demapper as priors, the CRC after
 * every round (modem/mfsk/mfsk_iter.h; docs/MFSK-ITERATIVE-FINDINGS.md).
 * Receiver only, no wire change.  Off by default; with it off nothing of it
 * runs or is allocated. */

/* The ini value (audio:rx_mfsk_iterative), set at start-up before the
 * instances are opened.  MERCURY_MFSK_ITERATIVE, when set, wins: 1 on,
 * anything else off.  An instance reads the setting once, when it is opened. */
void modem_mfsk_set_iterative(int on);

/* One instance's loop on or off, whatever the setting (tests and bench
 * tools; not while the instance decodes).  Switching it on allocates its
 * workspace.  Returns whether it is on. */
int mfsk_be_set_iterative(void *ctx, int on);

/* The known-bits hypotheses through the loop as well (mfsk_known_bits.h,
 * mfsk_kb_after_loop), on a read every other decode failed: the ini value
 * (audio:rx_mfsk_kb_loop), MERCURY_MFSK_KB_LOOP=1 wins when set.  Nothing
 * unless the instance has the loop and known bits on too.  Off by default.
 * mfsk_be_set_kb_loop: one instance, whatever the setting (tests, bench). */
void modem_mfsk_set_kb_loop(int on);
int mfsk_be_set_kb_loop(void *ctx, int on);
int mfsk_be_get_iterative(void *ctx);

/* How the last frame the instance delivered was decoded: 0 its stock decode,
 * 1 the HARQ combination, MFSK_DECODE_PATH_ITERATIVE the loop.  The number
 * follows the OFDM receiver's decode paths (2-6), so a timing log's
 * "rx decode path" lines name it the same way. */
#define MFSK_DECODE_PATH_ITERATIVE 7
int mfsk_be_rx_decode_path(void *ctx);

/* For tests and bench tools: called after the stock decode of every payload
 * read with its bins (nsym x nc mfsk_cplx, as mfsk_demod takes them), its N
 * de-interleaved LLRs and the stock verdict, before the loop.  Non-zero
 * reports the read as failed (no loop, nothing delivered), so a tool can
 * have the receiver make every read a failing frame gets.  NULL (the
 * default) for none. */
typedef int (*mfsk_read_hook_fn)(void *user, const void *rb, int nsym, int nc,
                                 const float *llr, int n, int stock_pass);
void mfsk_be_set_read_hook(void *ctx, mfsk_read_hook_fn fn, void *user);

/* ---- Pattern ACK (Welch-Costas tone burst) helpers ----
 * A pattern ACK is a short tone burst — no preamble, no LDPC.  The datalink
 * layer (ARQ) emits one via send_pattern_ack() and detects incoming ones in
 * the RX baseband.  pattern_kind: 0 = plain ACK, 1 = ACK+TURN (break). */

/* The patterns at an MFSK mode's geometry (MERCURY_MODE_MFSK, the default,
 * _N16 or _N32), with its global lists until a session binds its own: a
 * session's floor sets it before its seed.  Safe while patterns are sent and
 * detected: each call works on one geometry, and a window that was detecting
 * at another starts over. */
void mfsk_pattern_set_geometry(int mode);
int  mfsk_pattern_geometry(void);

/* Number of pattern symbols (for buffer sizing / airtime). */
int mfsk_pattern_nsymb(void);

/* Max int16 passband samples a pattern TX produces (buffer sizing). */
int mfsk_pattern_max_tx_samples(void);

/* Generate the pattern as int16 passband; returns the sample count. */
int mfsk_pattern_tx(int16_t *out, int pattern_kind);

/* Bind the ACK and BREAK patterns to a session: from now on mfsk_pattern_tx()
 * sends, and the detectors look for, the session's lists (mfsk_session_patterns
 * of key), so another station's patterns -- every station's were the same --
 * are not taken for the peer's.  Key 0: the global lists.  Returns whether
 * session lists are in use. */
bool mfsk_pattern_set_session(uint32_t key);

/* Where the peer's patterns arrive: its carrier offset in Hz as this receiver
 * hears it (positive: above nominal), as its MFSK frames measured it.  The
 * detectors search +/-2.5 tone bins around it -- 78 Hz at the floor's 31.25 Hz
 * spacing, ~90 Hz with the half bin either side; 39 Hz, ~45, at the 500 Hz
 * floor's 15.625 Hz (MFSK_N32, BW500) -- where every MFSK frame decoder
 * searches +/-94 Hz and decodes to ~100.  Centred on 0, a link
 * 90-100 Hz off moved data and lost every pattern (on air, N3JXB and KG9NI,
 * 2026-11-23: about 100 Hz apart, 0 of 13 patterns heard).  0: centred, as
 * before.  Taken by every window at its next chunk. */
void  mfsk_pattern_set_rx_offset(float hz);
float mfsk_pattern_rx_offset(void);
/* The same with explicit lists (ack_pattern_len tones each; NULL: global). */
void mfsk_pattern_set_lists(const int *ack, const int *brk);

/* Detect a pattern ACK in an int16 passband chunk.  Returns 1 on a match and
 * sets *is_break (1 = break/ACK+TURN, 0 = plain ACK); 0 if none. */
int mfsk_pattern_detect(const int16_t *pb, int n, int *is_break);

/* ----------------------------------------------------------------------
 * Streaming detection, for a pattern arriving as a stream of chunks.
 *
 * mfsk_pattern_detect() scores every candidate start of a buffer with an FFT
 * per symbol under it, so its cost grows with the square of the window; run on
 * every chunk it once cost 4.5 s of CPU per second of audio, and then, paced
 * to a scan per burst, still about 7 % of real time, so it ran only inside
 * ACK windows.  The window now downmixes and filters each sample once and
 * feeds mfsk_stream_det (mfsk_sync.h), which does one FFT per step and scores
 * by lookup: the same scores, found as the audio arrives.
 *
 * A burst is reported once, as it ends (a few steps after its last symbol).
 * ---------------------------------------------------------------------- */
/* A pattern the window found: ACK, BREAK, or a NAV header of class k
 * (MFSK_PAT_NAV(k)); `start` is its first sample, counted from the window's
 * last reset (or creation), so a caller that knows the sample count of its
 * own last chunk knows how long ago it began. */
#define MFSK_PAT_ACK     0
#define MFSK_PAT_BREAK   1
#define MFSK_PAT_NAV(k)  (2 + (k))
typedef struct {
    int       kind;
    long long start;
    int       score;
} mfsk_pattern_ev_t;

struct mfsk_stream_det;
typedef struct {
    struct mfsk_stream_det *det;   /* created on the first push */
    const void *geom;              /* ...at this geometry (mfsk_pattern_set_geometry) */
    double  hist_re[64], hist_im[64]; /* the low-pass filter's last inputs, downmixed */
    int     hist_pos;
    long long n;                   /* samples pushed since the reset */
    unsigned gen;                  /* the pattern lists it scores (mfsk_pattern_set_session) */
    /* Events wait PAT_HOLD samples before they are reported, so that of
     * several overlapping ones -- a pattern can cross-read as another list,
     * at its threshold, a few steps apart -- only the strongest is. */
    mfsk_pattern_ev_t pend[8];
    long long pend_due[8];
    int     npend;
    long long last_start;          /* the last event reported, and its score */
    int     last_score;
    /* The rotation that brings a peer off frequency back to the tones the
     * detector expects (mfsk_pattern_set_rx_offset): its phasor and step. */
    float   rot_hz;
    double  rot_re, rot_im, rot_dre, rot_dim;
} mfsk_pattern_window_t;

/* Push `n` samples; up to maxev events are written.  Returns how many. */
int  mfsk_pattern_window_events(mfsk_pattern_window_t *w, const int16_t *pcm, int n,
                                mfsk_pattern_ev_t *ev, int maxev);
/* Samples pushed since the reset (the clock `start` runs on). */
long long mfsk_pattern_window_samples(const mfsk_pattern_window_t *w);

/* The NAV header of class k (mfsk.h), int16 passband; returns the sample
 * count (mfsk_pattern_max_tx_samples()). */
int  mfsk_nav_tx(int16_t *out, int cls);

/* Push `n` samples; returns 1 when an ACK or BREAK is found (is_break set),
 * ignoring NAV headers.  Never fails hard: without memory it cannot detect. */
int  mfsk_pattern_window_push(mfsk_pattern_window_t *w, const int16_t *pcm, int n,
                              int *is_break);

/* Discard buffered audio.  Call when a NEW pattern becomes due: the window
 * holds over a second, and a burst left unmatched by the previous exchange --
 * the gate closed first, or the scan had not come round -- would otherwise be
 * found by the next scan and reported as THIS frame's ACK, advancing the
 * sender past a frame the peer never received. */
void mfsk_pattern_window_reset(mfsk_pattern_window_t *w);

/* Free the window's buffer (safe on a zeroed or already-freed window). */
void mfsk_pattern_window_free(mfsk_pattern_window_t *w);

/* ---- Known bits on the floor (docs/KNOWN-BITS-FLOOR-FINDINGS.md) ----
 * The receive path is kb_set / kb_hit in the backend's vtable.  These two
 * are for the tests and the bench (utils/kb_bench floor).
 *
 * modem_mfsk_set_read_tap: call fn after every payload read the instance
 * makes, with the read's soft bits (n of them, in code order: payload bits
 * first, MSB first, then the parity; positive meaning 0), its stock verdict
 * (the CRC of the plain decode), before any hypothesis is tried, and the
 * depadded FFT bins mfsk_demod demapped them from (nsym symbols of ncar
 * bins, each bin its real and imaginary part).  fn NULL: none (the
 * default).  It changes nothing the receiver does.
 *
 * modem_mfsk_kb_decode: decode llr (soft bits as a read tap gets them)
 * under the hypothesis h exactly as a failed read is decoded again, with the
 * instance's seed and decoder; bytes_out gets the decode's frame (payload
 * and CRC16) whatever the verdict.  Returns 1 if the frame would be taken:
 * the decode converged (its hard decisions are a codeword), every pinned
 * bit came out as pinned, and the CRC16 is of h's class.  r, if not NULL,
 * gets each of the three apart, for the bench's alternative rules. */
typedef mfsk_kb_read_tap_fn modem_mfsk_read_tap_fn;
void modem_mfsk_set_read_tap(void *ctx, modem_mfsk_read_tap_fn fn, void *arg);
typedef mfsk_kb_result_t modem_mfsk_kb_result_t;
int  modem_mfsk_kb_decode(void *ctx, const float *llr, const modem_kb_hyp_t *h, uint8_t *bytes_out,
                          modem_mfsk_kb_result_t *r);

#endif /* MERCURY_MODEM_MFSK_H */
