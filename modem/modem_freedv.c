/* FreeDV modem backend — codec2/FreeDV behind the modem_backend_t vtable.
 *
 * Copyright (C) 2026 Rhizomatica
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "modem_freedv.h"
#include "freedv_api.h"
#include "ldpc_flat.h"
#include "codec2_ofdm.h"
#include "../common/hermes_log.h"
#include "../datalink_arq/arq_protocol.h" /* the rungs' decode thresholds, read only */
#include "chan_classify.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include <stdatomic.h>
#include <stdlib.h>

/* ctx is the struct freedv *. */
#define FDV(ctx) ((struct freedv *)(ctx))

/* The alternative channel estimate (docs/improvements/09): a second decode
 * attempt, from an estimate over more pilots, for packets whose stock decode
 * failed.  OFF unless asked for: audio:rx_chanest in the ini
 * (modem_freedv_set_chanest(), before the instances are opened) or
 * MERCURY_CHANEST=off|t4|t4f3|t4f5|auto.  "auto" is
 * time averaging alone on the modes of 3 or 4 carriers, where there is
 * nothing to smooth across, and 1-2-1 across carriers on the rest. */
#define CHANEST_AUTO (-1)
static int g_chanest = OFDM_CHANEST_OFF;

/* One switch for a trial: every receiver-only improvement on at its
 * recommended setting (audio:rx_improvements in the ini,
 * modem_freedv_set_rx_all(); MERCURY_RX_ALL=1 wins when set).  Each feature
 * keeps its own switch: its environment variable, when set, still decides
 * for that feature alone, on or off, and its ini key can switch it on
 * without this.  Transmit-side switches are not part of it. */
static int g_rx_all = 0;

void modem_freedv_set_rx_all(int on) { g_rx_all = on ? 1 : 0; }

int modem_freedv_rx_all(void)
{
    const char *e = getenv("MERCURY_RX_ALL");
    if (e && *e)
        return e[0] == '1';
    return g_rx_all;
}

void modem_freedv_set_chanest(int mode) { g_chanest = mode; }

/* The environment variable, when set, wins over the ini value: it is the
 * A/B switch for a bench or an on-air session. */
static int chanest_setting(void)
{
    const char *e = getenv("MERCURY_CHANEST");
    if (!e || !*e)
        return g_chanest != OFDM_CHANEST_OFF ? g_chanest
             : modem_freedv_rx_all() ? CHANEST_AUTO : OFDM_CHANEST_OFF;
    return !strcmp(e, "auto") ? CHANEST_AUTO
         : !strcmp(e, "t4")   ? OFDM_CHANEST_T4
         : !strcmp(e, "t4f3") ? OFDM_CHANEST_T4F3
         : !strcmp(e, "t4f5") ? OFDM_CHANEST_T4F5
         : OFDM_CHANEST_OFF;
}

static int chanest_for_mode(int mode)
{
    int c = chanest_setting();
    if (c != CHANEST_AUTO)
        return c;
    switch (mode)
    {
    case FREEDV_MODE_DATAC15: case FREEDV_MODE_DATAC16:
    case FREEDV_MODE_DATAC13: case FREEDV_MODE_DATAC14:
    case FREEDV_MODE_DATAC4:
        return OFDM_CHANEST_T4;
    default:
        return OFDM_CHANEST_T4F3;
    }
}

/* Cyclic-prefix recycling (docs/improvements/19): one more decode attempt,
 * after the others, from rows whose prefix samples were averaged with their
 * twins.  The value is the guard in samples at the head of the prefix; 0 is
 * off.  OFF unless asked for: audio:rx_cp_recycle in the ini
 * (modem_freedv_set_cp_recycle(), before the instances are opened) or
 * MERCURY_CP_RECYCLE=<samples>, which wins when set. */
static int g_cp_recycle = 0;

void modem_freedv_set_cp_recycle(int guard_samples)
{
    g_cp_recycle = guard_samples;
}

static int cp_recycle_setting(void)
{
    const char *e = getenv("MERCURY_CP_RECYCLE");
    if (!e || !*e)
        return g_cp_recycle ? g_cp_recycle : modem_freedv_rx_all() ? 4 : 0;
    return atoi(e);
}

/* Window placement from the pilots' delay profile (docs/improvements/26): one
 * more decode attempt, after the others, from the burst demodulated again
 * with the FFT window and the frame grid following the paths found in the
 * pilot rows.  Receiver only.  OFF unless asked for: audio:rx_profile_track
 * in the ini (modem_freedv_set_profile_track(), before the instances are
 * opened) or MERCURY_PROFILE_TRACK=1, which wins when set (any other value
 * switches it off).  Modes with fewer than 9 carriers ignore it. */
static int g_profile_track = 0;

void modem_freedv_set_profile_track(int on)
{
    g_profile_track = on ? 1 : 0;
}

static int profile_track_setting(void)
{
    const char *e = getenv("MERCURY_PROFILE_TRACK");
    if (!e || !*e)
        return g_profile_track || modem_freedv_rx_all();
    return e[0] == '1';
}

/* Noise-aware soft bits (docs/improvements/07): a per-carrier noise profile
 * from the pilots and, for a packet that failed while the profile singles out
 * carriers, one more decode attempt with those carriers scaled down.
 * Receiver only.  OFF unless asked for: audio:rx_noise_weight in the ini
 * (modem_freedv_set_noise_weight(), before the instances are opened) or
 * MERCURY_NOISE_WEIGHT=1, which wins when set (any other value switches it
 * off). */
static int g_noise_weight = 0;

void modem_freedv_set_noise_weight(int on)
{
    g_noise_weight = on ? 1 : 0;
}

static int noise_weight_setting(void)
{
    const char *e = getenv("MERCURY_NOISE_WEIGHT");
    if (!e || !*e)
        return g_noise_weight || modem_freedv_rx_all();
    return e[0] == '1';
}

/* Early termination of LDPC decodes that are going nowhere
 * (docs/LDPC-EARLY-STOP-FINDINGS.md): a frame that fails spends the decoder's
 * whole iteration limit finding that out.  With this on a DATAC1 decode whose
 * count of satisfied parity checks has stalled below 70 % is abandoned; the
 * flag reaches every instance, and the decoder ignores it on the other codes.
 * OFF unless asked for: audio:rx_early_stop in the ini
 * (modem_freedv_set_early_stop(), before the instances are opened) or
 * MERCURY_RX_EARLY_STOP, which wins when set ("1" switches it on, any other
 * value off).  Both are read here, when an instance is opened, never while
 * decoding. */
static atomic_int g_early_stop = 0;

void modem_freedv_set_early_stop(int on)
{
    atomic_store(&g_early_stop, on ? 1 : 0);
}

static int early_stop_setting(void)
{
    const char *e = getenv("MERCURY_RX_EARLY_STOP");
    if (!e || !*e)
        return atomic_load(&g_early_stop) || modem_freedv_rx_all();
    return e[0] == '1';
}

/* The flat-array LDPC decoder (docs/improvements/39-ldpc-speed.md): bit
 * for bit the stock decoder's results (tests/modem/test_ldpc_flat.c), 1.3-1.8x
 * faster on x86 and 2.6-2.8x on a Pi 3 for the long codes.  Nothing decoded
 * changes, only CPU, so it is part of MERCURY_RX_ALL like the other receiver
 * switches.  OFF unless asked for: audio:rx_ldpc_fast in the ini
 * (modem_freedv_set_ldpc_fast(), before the instances are opened) or
 * MERCURY_LDPC_FAST=1, which wins when set (any other value switches it
 * off). */
static int g_ldpc_fast = 0;

void modem_freedv_set_ldpc_fast(int on)
{
    g_ldpc_fast = on ? 1 : 0;
}

static int ldpc_fast_setting(void)
{
    /* MERCURY_LDPC_SIMD=<kernel> for benches: read here, once, and handed to
     * the decoder by a call (the decoder itself reads no environment).  A
     * kernel this CPU does not run falls back to the static order. */
    static int simd_read;
    if (!simd_read) {
        simd_read = 1;
        const char *s = getenv("MERCURY_LDPC_SIMD");
        if (s && *s && ldpc_flat_force(s) != 0)
            ldpc_flat_force("fixed");
    }
    const char *e = getenv("MERCURY_LDPC_FAST");
    if (!e || !*e)
        return g_ldpc_fast || modem_freedv_rx_all();
    return e[0] == '1';
}

/* Folded OFDM burst-acquisition search.  OFF by default: audio:rx_acq_fold in
 * the ini (modem_freedv_set_acq_fold(), before the instances are opened) or
 * MERCURY_ACQ_FOLD=1, which wins when set (any other non-empty value switches
 * it off).  Not part of MERCURY_RX_ALL because its decisions are the same only
 * up to floating-point rounding.
 *
 * Scope: every OFDM receiver instance opened through the FreeDV backend
 * (fdv_open below) -- the mode pool opened at start-up (DATAC16 through the
 * control backend, DATAC15, DATAC13, DATAC4, DATAC3, DATAC1, DATAC17, QAM16C2,
 * DATAC17W, QAM16C2W, DATAN1, QAM16N1, QAM16N2), the standalone start-up
 * instance when its mode is not in the pool, and the monitor workers.  It
 * applies only to the burst-mode search and, per instance, only when its
 * preconditions hold: a mode whose search grid is too small, whose transform
 * length is not a multiple of the coarse timing step of 4, or whose frequency
 * hypotheses do not all fall on bins of the transform, stays on the old path
 * and is counted as declined.  It does not apply to the MFSK and
 * PSK modes (no OFDM acquisition), to the FSK_LDPC instance, nor to instances
 * other code opens with freedv_open directly (such as the mode listing in
 * common/mercury_cli.c).  The per-mode test table is in
 * tests/modem/test_acq_fold_switch.c. */
static int g_acq_fold = 0;
static atomic_int g_acq_fold_active = 0;
static atomic_int g_acq_fold_declined = 0;
static atomic_size_t g_acq_fold_bytes = 0;

void modem_freedv_set_acq_fold(int on)
{
    g_acq_fold = on ? 1 : 0;
}

int modem_freedv_acq_fold_setting(void)
{
    const char *e = getenv("MERCURY_ACQ_FOLD");
    if (!e || !*e)
        return g_acq_fold;
    return e[0] == '1';
}

void modem_freedv_acq_fold_counts_reset(void)
{
    atomic_store(&g_acq_fold_active, 0);
    atomic_store(&g_acq_fold_declined, 0);
    atomic_store(&g_acq_fold_bytes, 0);
}

void modem_freedv_acq_fold_counts(int *active, int *declined, size_t *bytes)
{
    if (active)
        *active = atomic_load(&g_acq_fold_active);
    if (declined)
        *declined = atomic_load(&g_acq_fold_declined);
    if (bytes)
        *bytes = atomic_load(&g_acq_fold_bytes);
}

/* Decision-directed channel estimation (docs/improvements/20): the last
 * decode attempt, from a channel estimate that uses the decoder's own belief
 * about the data symbols as well as the pilots.  Receiver only.  OFF unless
 * asked for: audio:rx_decision_directed in the ini
 * (modem_freedv_set_decision_directed(), before the instances are opened) or
 * MERCURY_DD=1, which wins when set (any other value switches it off). */
static int g_decision_directed = 0;

void modem_freedv_set_decision_directed(int on)
{
    g_decision_directed = on ? 1 : 0;
}

static int decision_directed_setting(void)
{
    const char *e = getenv("MERCURY_DD");
    if (!e || !*e)
        return g_decision_directed || modem_freedv_rx_all();
    return e[0] == '1';
}

/* Known bits (docs/improvements/38, first stage): the control decoder keeps
 * the soft bits of a frame that failed every attempt, so that it can decode
 * it again with the bits the ARQ says it knows pinned (modem.c,
 * rx_decoder_consume_chunk).  Only the control mode's instances keep them:
 * the ARQ predicts control frames only.  Receiver only.  OFF unless asked
 * for: audio:rx_known_bits in the ini (modem_freedv_set_known_bits(), before
 * the instances are opened) or MERCURY_KNOWN_BITS=1, which wins when set
 * (any other value switches it off).  The same switch hands the
 * hypotheses to the MFSK floor's decoders, which try them on a failed read
 * themselves (modem.c, known_bits_floor_sync; docs/KNOWN-BITS-FLOOR-
 * FINDINGS.md).  Not part of MERCURY_RX_ALL: its measurements are its own
 * (docs/KNOWN-BITS-FINDINGS.md). */
static int g_known_bits = 0;

void modem_freedv_set_known_bits(int on)
{
    g_known_bits = on ? 1 : 0;
}

int modem_freedv_known_bits(void)
{
    const char *e = getenv("MERCURY_KNOWN_BITS");
    if (e && *e)
        return e[0] == '1';
    return g_known_bits;
}

/* The decode chain (docs/OSD-CHAIN-FINDINGS.md, proposal 38): on the control
 * mode's instances, a packet that failed every attempt is decoded again with
 * a capped sum-product and OSD order 2 behind the CRC: under each of the
 * ARQ's known-bits hypotheses (when that switch is on too) and once with
 * nothing known but the code's own unused bits.  Receiver only.  OFF unless
 * asked for: audio:rx_osd in the ini (modem_freedv_set_osd(), before the
 * instances are opened) or MERCURY_OSD=1, which wins when set (any other
 * value switches it off).  Read once at open, never in the decode path.  Not
 * part of MERCURY_RX_ALL until measured in sessions. */
static int g_osd = 0;

void modem_freedv_set_osd(int on)
{
    g_osd = on ? 1 : 0;
}

int modem_freedv_osd(void)
{
    const char *e = getenv("MERCURY_OSD");
    if (e && *e)
        return e[0] == '1';
    return g_osd;
}

/* The chain's OSD gate (docs/OSD-CHAIN-FINDINGS.md, "The OSD gate"): no OSD
 * on a failed packet whose capped sum-product left more than about half the
 * parity checks unsatisfied.  In the bench it saved about a tenth of the
 * chain's CPU and lost 1 recovery in 1,300 to 1,500.  OFF unless asked for: audio:rx_osd_gate
 * in the ini (modem_freedv_set_osd_gate()) or MERCURY_OSD_GATE=1, which wins
 * when set.  Read once at open. */
static int g_osd_gate = 0;

void modem_freedv_set_osd_gate(int on)
{
    g_osd_gate = on ? 1 : 0;
}

int modem_freedv_osd_gate(void)
{
    const char *e = getenv("MERCURY_OSD_GATE");
    if (e && *e)
        return e[0] == '1';
    return g_osd_gate;
}

/* Channel telemetry (docs/improvements/10, first part): one "chanstats:"
 * line in the timing log for every OFDM packet the receiver finishes,
 * decoded or not.  It changes nothing in what is decoded.  OFF unless asked
 * for: main:chanstats in the ini (modem_freedv_set_chanstats(), before the
 * instances are opened) or MERCURY_CHANSTATS=1, which wins when set. */
static int g_chanstats = 0;

void modem_freedv_set_chanstats(int on)
{
    g_chanstats = on ? 1 : 0;
}

/* The setting as the instances were opened with it: the receive path reads
 * this on every call and must not go to the environment each time. */
static int g_chanstats_on = 0;

/* The decode threshold of the rung a mode is (datalink_arq/arq_protocol.h);
 * NAN for a mode that is no rung, which switches the "noise" class off. */
static float chanstats_rung_thresh(int mode)
{
    switch (mode)
    {
    case FREEDV_MODE_DATAC4:  return ARQ_SNR_MIN_DATAC4_DB;
    case FREEDV_MODE_DATAC3:  return ARQ_SNR_MIN_DATAC3_DB;
    case FREEDV_MODE_DATAC1:  return ARQ_SNR_MIN_DATAC1_DB;
    case FREEDV_MODE_DATAC17: return ARQ_SNR_MIN_DATAC17_DB;
    case FREEDV_MODE_QAM16C2: return ARQ_SNR_MIN_QAM16C2_DB;
    default:                  return NAN;
    }
}

static int chanstats_setting(void)
{
    const char *e = getenv("MERCURY_CHANSTATS");
    if (e && *e)
        return e[0] == '1';
    return g_chanstats;
}

static void *fdv_open(int mode)
{
    /* FSK_LDPC needs an advanced open (was open_freedv_mode_locked in modem.c).
     * All OFDM data modes use the plain open. */
    if (mode == FREEDV_MODE_FSK_LDPC)
    {
        char codename[80] = "H_256_768_22";
        struct freedv_advanced adv = {0, 4, 50, 8000, 750, 250, codename};
        /* no early-stop setting: the rule applies to DATAC1's code only */
        return freedv_open_advanced(mode, &adv);
    }
    struct freedv *f = freedv_open(mode);
    if (f)
    {
        freedv_set_chanest_alt(f, chanest_for_mode(mode));
        freedv_set_cp_recycle(f, cp_recycle_setting());
        freedv_set_profile_track(f, profile_track_setting());
        freedv_set_noise_weight(f, noise_weight_setting());
        freedv_set_ldpc_early_stop(f, early_stop_setting());
        freedv_set_ldpc_fast(f, ldpc_fast_setting());
        if (modem_freedv_acq_fold_setting())
        {
            if (freedv_set_acq_fold_enable(f, 1))
            {
                atomic_fetch_add(&g_acq_fold_active, 1);
                atomic_fetch_add(&g_acq_fold_bytes, freedv_get_acq_fold_bytes(f));
            }
            else
            {
                atomic_fetch_add(&g_acq_fold_declined, 1);
            }
        }
        freedv_set_decision_directed(f, decision_directed_setting());
        if (mode == ARQ_CONTROL_MODE && modem_freedv_known_bits())
            freedv_set_known_bits(f, 1);
        if (mode == ARQ_CONTROL_MODE && modem_freedv_osd())
        {
            freedv_set_osd_gate(f, modem_freedv_osd_gate());
            freedv_set_osd(f, 1);
        }
        g_chanstats_on = chanstats_setting();
        freedv_set_noise_stats(f, g_chanstats_on);
    }
    return f;
}

static void fdv_close(void *ctx)                 { if (ctx) freedv_close(FDV(ctx)); }

static void fdv_configure(void *ctx, int frames_per_burst, int verbosity)
{
    freedv_set_frames_per_burst(FDV(ctx), frames_per_burst);
    freedv_set_verbose(FDV(ctx), verbosity);
}

static int fdv_bits_per_frame(void *ctx)   { return freedv_get_bits_per_modem_frame(FDV(ctx)); }
static int fdv_n_tx_samples(void *ctx)     { return freedv_get_n_tx_modem_samples(FDV(ctx)); }
static int fdv_n_max_rx_samples(void *ctx) { return freedv_get_n_max_modem_samples(FDV(ctx)); }
static int fdv_n_nom_samples(void *ctx)    { return freedv_get_n_nom_modem_samples(FDV(ctx)); }
static int fdv_sample_rate(void *ctx)      { return freedv_get_modem_sample_rate(FDV(ctx)); }

static int fdv_bandwidth_hz(void *ctx)
{
    /* nc carriers one symbol rate apart; see freedv_get_modem_bandwidth_hz. */
    return (int)(freedv_get_modem_bandwidth_hz(FDV(ctx)) + 0.5f);
}
static int fdv_get_mode(void *ctx)         { return freedv_get_mode(FDV(ctx)); }
static int fdv_frames_per_burst(void *ctx) { return freedv_get_frames_per_burst(FDV(ctx)); }

static int fdv_preamble_tx(void *ctx, int16_t *out)
{
    return freedv_rawdatapreambletx(FDV(ctx), out);
}

static int fdv_rawdata_tx(void *ctx, int16_t *out, const uint8_t *frame)
{
    freedv_rawdatatx(FDV(ctx), out, (unsigned char *)frame);
    return freedv_get_n_tx_modem_samples(FDV(ctx));
}

static int fdv_postamble_tx(void *ctx, int16_t *out)
{
    return freedv_rawdatapostambletx(FDV(ctx), out);
}

static int fdv_nin(void *ctx) { return freedv_nin(FDV(ctx)); }

static int fdv_rawdata_rx(void *ctx, uint8_t *bytes_out, const int16_t *demod_in)
{
    int n = (int)freedv_rawdatarx(FDV(ctx), bytes_out, (short *)demod_in);
    /* A frame delivered by one of the optional decode attempts (2 = the
     * alternative channel estimate, 3 = the recycled cyclic prefix, 4 = the
     * profile-tracker replay, 5 = the noise-weighted attempt, 6 = the
     * decision-directed attempt) says so in the timing log: it is the only way
     * to see, in a session, that a switch did something.  Paths 0 and 1 (the
     * stock decode and the HARQ combine) stay silent, so with the switches
     * off the log is what it was. */
    if (n > 0)
    {
        int path = freedv_get_rx_decode_path(FDV(ctx));
        if (path >= 2)
            HLOGT("modem-rx", "rx decode path %d (mode %d, %d bytes)", path,
                  freedv_get_mode(FDV(ctx)), n);
    }
    /* Telemetry: one line per packet finished, decoded or not.  key=value,
     * fixed prefix, so a script can gather a session (utils/onair_logs.py).
     * nvpk is the noisiest carrier against the median carrier in dB and nvhz
     * its audio frequency: a carrier or a narrow signal on the frequency
     * shows there. */
    if (g_chanstats_on)
    {
        int st = freedv_get_rx_status(FDV(ctx));
        struct freedv_rx_frame_stats fs;
        if ((st & (FREEDV_RX_BITS | FREEDV_RX_BIT_ERRORS)) && freedv_get_rx_frame_stats(FDV(ctx), &fs))
        {
            /* dopp (Hz) and dly (ms) are coarse: a 3 s burst of 0.11 s pilot
             * rows cannot resolve a Doppler spread under about 0.5 Hz or
             * over 5 Hz, and dly reads the two-path separation that has the
             * same decorrelation across carriers.  evm is the data symbols'
             * error in dB under their power, evmx over what the pilot noise
             * predicts, evmr over that and the mode's own transmitter floor.
             * A field that could not be formed reads 0.  limit= is the first
             * classification (modem/chan_classify.c), reported only. */
            chan_class_in_t ci = {.snr_db = fs.snr_db,
                                  .thresh_db = chanstats_rung_thresh(freedv_get_mode(FDV(ctx))),
                                  .nv_peak_db = fs.noise_peak_db,
                                  .have_spread = (fs.chan_valid & 7) == 7,
                                  .evm_resid_db = fs.evm_resid_db,
                                  .noise_evm_db = fs.evm_noise_db,
                                  .dly_ms = fs.dly_ms,
                                  .dopp_hz = fs.dopp_hz,
                                  .cp_ms = fs.cp_ms,
                                  /* not built yet: the blanker's fraction and the silent-gap statistics */
                                  .blank_frac = -1.0f,
                                  .gap_kurt = -1.0f,
                                  .gap_peaks = -1};
            HLOGT("modem-rx",
                  "chanstats: mode=%d ok=%d path=%d snr=%.1f foff=%.1f pcc=%d/%d it=%d nvpk=%.1f nvhz=%.0f nvflag=%d"
                  " dopp=%.1f dly=%.2f evm=%.1f evmx=%.1f evmr=%.1f limit=%s",
                  freedv_get_mode(FDV(ctx)), fs.ok, fs.path, (double)fs.snr_db, (double)fs.foff_hz, fs.pcc, fs.npc,
                  fs.iters, (double)fs.noise_peak_db, (double)fs.noise_peak_hz, fs.noise_flagged, (double)fs.dopp_hz,
                  (double)fs.dly_ms, (double)fs.evm_db, (double)fs.evm_excess_db, (double)fs.evm_resid_db,
                  chan_class_name(chan_classify(&ci)));
        }
    }
    return n;
}

static void fdv_get_stats(void *ctx, int *sync, float *snr)
{
    freedv_get_modem_stats(FDV(ctx), sync, snr);
}

static int  fdv_get_rx_status(void *ctx)      { return freedv_get_rx_status(FDV(ctx)); }
static void fdv_harq_reset(void *ctx)         { freedv_harq_reset(FDV(ctx)); }
static void fdv_set_harq(void *ctx, int on)   { freedv_set_harq(FDV(ctx), on); }
static void fdv_set_crc_seed(void *ctx, uint16_t seed, int accept_plain)
{ freedv_set_crc_seed(FDV(ctx), seed, accept_plain); }
static int  fdv_rx_crc_seeded(void *ctx)      { return freedv_get_rx_crc_seeded(FDV(ctx)); }
static void fdv_unsync(void *ctx)             { freedv_set_sync(FDV(ctx), FREEDV_SYNC_UNSYNC); }
static int  fdv_get_freq_offset(void *ctx, float *hz) { return freedv_get_freq_offset(FDV(ctx), hz); }
static int  fdv_kb_failed(void *ctx)          { return freedv_failed_available(FDV(ctx)); }
static int  fdv_kb_redecode(void *ctx, const uint8_t *known, const uint8_t *mask, int nbytes,
                            int crc_class, uint8_t *bytes_out)
{
    if (!freedv_redecode_known(FDV(ctx), known, mask, nbytes, crc_class, bytes_out))
        return 0;
    return freedv_get_bits_per_modem_frame(FDV(ctx)) / 8;
}

static long fdv_kb_crc_checks(void *ctx)
{
    long calls, bp, osd, crc = 0, hb, ho;
    freedv_get_osd_counts(FDV(ctx), &calls, &bp, &osd, &crc, &hb, &ho);
    return crc;
}

static int  fdv_kb_osd(void *ctx, uint8_t *bytes_out, int *crc_class)
{
    int cls = freedv_redecode_osd(FDV(ctx), bytes_out);
    if (!cls)
        return 0;
    if (crc_class)
        *crc_class = cls;
    return freedv_get_bits_per_modem_frame(FDV(ctx)) / 8;
}

const modem_backend_t modem_backend_freedv = {
    .name             = "freedv",
    .open             = fdv_open,
    .close            = fdv_close,
    .configure        = fdv_configure,
    .bits_per_frame   = fdv_bits_per_frame,
    .n_tx_samples     = fdv_n_tx_samples,
    .n_max_rx_samples = fdv_n_max_rx_samples,
    .n_nom_samples    = fdv_n_nom_samples,
    .sample_rate      = fdv_sample_rate,
    .bandwidth_hz     = fdv_bandwidth_hz,
    .get_mode         = fdv_get_mode,
    .frames_per_burst = fdv_frames_per_burst,
    .preamble_tx      = fdv_preamble_tx,
    .rawdata_tx       = fdv_rawdata_tx,
    .postamble_tx     = fdv_postamble_tx,
    .nin              = fdv_nin,
    .rawdata_rx       = fdv_rawdata_rx,
    .get_stats        = fdv_get_stats,
    .get_rx_status    = fdv_get_rx_status,
    .harq_reset       = fdv_harq_reset,
    .set_harq         = fdv_set_harq,
    .unsync           = fdv_unsync,
    .set_crc_seed     = fdv_set_crc_seed,
    .rx_crc_seeded    = fdv_rx_crc_seeded,
    .get_freq_offset  = fdv_get_freq_offset,
    .kb_failed        = fdv_kb_failed,
    .kb_redecode      = fdv_kb_redecode,
    .kb_osd           = fdv_kb_osd,
    .kb_crc_checks    = fdv_kb_crc_checks,
};
