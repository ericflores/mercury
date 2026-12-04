/* kb_bench -- known bits on DATAC16 control frames (docs/improvements/38,
 * first stage; docs/KNOWN-BITS-FINDINGS.md).
 *
 *   kb_bench deliver CHAN X TRIALS SEED TYPE [wrongseed]
 *       CHAN awgn (X = SNR3k dB) or a watterson preset (X = No dB/Hz; the
 *       SNR3k is measured per burst by the model, as utils/rx_bench does).
 *       TYPE accept | call | status | poll | req | disconnect.
 *       Real control frames of TYPE (CALL, ACCEPT and DISCONNECT built by
 *       arq_protocol.c with every field the receiver cannot know drawn at
 *       random; STATUS, POLL and REQ with the bits their type fixes and the
 *       rest random), one burst each, to a DATAC16 receiver with known bits
 *       on (freedv_set_known_bits).  Every packet that fails is decoded
 *       again under the hypotheses the receiving station's state holds
 *       (arq_kb_predict: the state that expects TYPE), in order, until one
 *       is accepted -- what modem.c does.  The stock column is the same
 *       receiver's own decode (keeping the soft bits changes nothing it
 *       decodes: tests/modem/test_known_bits.c).
 *       Then, on the same failed packet, the false-accept control: every
 *       hypothesis of every other type, and the right type with a wrong
 *       session id or callsign, each decoded and counted: converged (a
 *       codeword with every pin as pinned) and accepted (CRC of its class
 *       too).  Any frame accepted that is not the one sent is a false
 *       accept.  wrongseed: the frames carry another session's seed (the
 *       wrong-session control; for the seeded types every accept is false).
 *   kb_bench noise TRIALS SEED
 *       Noise-only windows the length of a trial; every packet the receiver
 *       completes is decoded again under every type's hypothesis (more than
 *       a station ever holds at once).
 *
 *   kb_bench floor CHAN X TRIALS SEED TYPE [wrongseed]
 *       The same on the 1 kHz MFSK floor (docs/KNOWN-BITS-FLOOR-FINDINGS.md):
 *       real floor frames of TYPE, laid out as the floor sends them (CALL,
 *       ACCEPT and DISCONNECT from arq_protocol.c padded as arq_fsm.c's
 *       send_frame pads them; STATUS, REQ and POLL behind put_ctl's mark),
 *       one burst a trial built as docs/bicm-id-results/tools/bicm_bench.c
 *       builds it (peak 4000, 0.5 s and 0-4 symbols of lead, 2 s of tail;
 *       AWGN by SNR3k, a Watterson preset through chanutil over the whole
 *       buffer with the SNR3k corrected to the burst's span), to two fresh
 *       stock receivers: one holding the expecting station's hypotheses as
 *       modem.c hands them over (kb_set), one holding none.  Delivered off
 *       and on are what each gave.  Every read the off receiver made is
 *       then decoded again under the station's hypotheses
 *       (modem_mfsk_kb_decode, the receiver's own code) to count which
 *       acceptance rule would take what, and under every wrong hypothesis
 *       (every other type, the right type with a wrong session id or
 *       callsign) for the false-accept control.  A read is "real" when its
 *       hard decisions are within a raw error rate of 35 % of the codeword
 *       sent, as bicm_bench counts it; a burst "reached the decoder" when
 *       it has a real read.
 *   kb_bench floornoise TRIALS SEED
 *       Reads of nothing: bursts whose payload is faded out (the preamble
 *       and postamble at -6 dB SNR3k), and noise alone, to receivers holding
 *       every pair of hypotheses; every read decoded under every type's.
 *
 *   kb_bench chain CHAN X TRIALS SEED TYPE [wrongseed]
 *       The decode chain (docs/OSD-CHAIN-FINDINGS.md), on the bursts and the
 *       failed packets of `deliver`: two receivers on the same samples, one
 *       with known bits (the re-decode of docs/KNOWN-BITS-FINDINGS.md), one
 *       with known bits and the chain (freedv_set_osd).  Per burst: the
 *       stock decode; known bits alone ("kb"); the hypotheses through the
 *       chain ("kb+chain": pins, sum-product capped at 25, OSD-2, the CRC);
 *       the chain with nothing known but the code's own unused bits
 *       ("osd0", both CRC classes the instance accepts); and what the modem
 *       does with the switch on, hypotheses then osd0 ("full").  Frames
 *       delivered, wrong frames accepted, CRC checks, CPU per failed packet.
 *       Controls on the same failed packets: every wrong hypothesis through
 *       the chain; the frames' magnitudes with random signs (no codeword
 *       underneath) through the chain with and without the right
 *       hypothesis; with wrongseed every accept is false.
 *   kb_bench chainnoise TRIALS SEED
 *       Noise-only windows through a receiver with the chain on: every
 *       packet it completes decoded again under every type's hypothesis and
 *       with nothing known.
 *
 *   kb_bench fa POP TRIALS SEED [nodisc]
 *       The false-accept measurement at the decoder's input, at a scale the
 *       bursts cannot reach (docs/FALSE-ACCEPT-FINDINGS.md): soft bits made
 *       here, no receiver in front.  POP is what they hold:
 *         noise   no codeword: Gaussian soft bits, their mean magnitude drawn
 *                 in 1.5..6 (failed packets of the real receiver show 3..6);
 *         other   a real control frame of another session (other callsigns,
 *                 session id and CRC seed; every type), BPSK over AWGN at an
 *                 Eb/N0 drawn in -4..+2 dB, either side of the code's cliff;
 *         clean   another session's seeded frame (STATUS, REQ, POLL) at
 *                 8 dB: it decodes at once and only its CRC is wrong;
 *         own     the frame the state expects, of this session, at -4..+2
 *                 dB: what the recovery is for (the frames it must keep).
 *       The receiver is a station in a state drawn per attempt (the one that
 *       expects each type in turn), with that state's hypotheses and CRC
 *       rule.  The stock decode comes first; a frame it accepts is not a
 *       failed frame (counted apart, wrong ones too: the stock decoder's own
 *       rate).  Each failed frame then gets what modem.c gives it with
 *       rx_known_bits and rx_osd on: every hypothesis through the chain, then
 *       the chain with nothing known, both CRC classes.  Counted: failed
 *       frames, calls of the CRC function, frames accepted, and those of
 *       them that are not the frame sent (all of them, on noise).  nodisc:
 *       the DISCONNECT hypothesis left out.  KB_OSD_GATE=1: the OSD gate.
 *       KB_OSD_MARGIN=x: the chain's margin rule (also in `chain`).
 *       HIST lines: for every word offered to the CRC, and for the frames
 *       accepted right and wrong, its soft distance from what was received
 *       (the magnitudes of the soft bits it contradicts over the sum of all
 *       640, in steps of 0.005): what an acceptance gate on that distance
 *       would keep of the one and of the other.  And the margin: how much
 *       further the OSD list's second word is than its first (steps of
 *       0.002), for every OSD run and for the frames accepted from the first
 *       word; the FROM line counts those accepted from the sum-product's
 *       own word and from a later word of the list.
 * Prints one summary line per run.  Not part of the modem: a bench tool.
 *
 * Copyright (C) 2026 Rhizomatica
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "bench_common.h"
#include "chanutil.h"
#include "freedv_api.h"
#include "interldpc.h"
#include "ldpc_codes.h"
#include "mpdecode_core.h"

#include "decode_chain.h"

#include "datalink_arq/arq.h"
#include "datalink_arq/arq_fsm.h"
#include "datalink_arq/arq_known_bits.h"
#include "datalink_arq/arq_protocol.h"
#include "datalink_arq/carousel.h"
#include "framer.h"
#include "mfsk.h"
#include "mfsk_ldpc.h"
#include "modem_mfsk.h"

extern void init_model(void);

/* arq_protocol.c and carousel.c reach into the ARQ runtime for a few things
 * the bench never calls; these keep the link whole. */
int arq_reported_bandwidth_hz(void) { return ARQ_BANDWIDTH_FULL_HZ; }
int arq_get_bw(void) { return ARQ_BANDWIDTH_FULL_HZ; }
void arq_conn_get_calls(char *my_call, char *src, char *dst, size_t n)
{
    if (my_call && n) my_call[0] = 0;
    if (src && n) src[0] = 0;
    if (dst && n) dst[0] = 0;
}

#define FS 8000.0
#define HEADROOM_PEAK 4000.0
#define NB 16              /* DATAC16: 14 payload bytes and the CRC16 */
#define NTYPES 7

static double cpu_s(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts);
    return (double)ts.tv_sec + 1e-9 * (double)ts.tv_nsec;
}

static int type_from_name(const char *s)
{
    for (int t = 1; t < NTYPES; t++) {
        char low[16];
        const char *n = arq_kb_type_name(t);
        int i = 0;
        for (; n[i] && i < 15; i++) low[i] = (char)(n[i] >= 'A' && n[i] <= 'Z' ? n[i] + 32 : n[i]);
        low[i] = 0;
        if (!strcmp(s, low)) return t;
    }
    return 0;
}

static void random_call(bench_rng *r, char *out)
{
    static const char A[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
    int n = 4 + (int)(bench_rng_uniform(r) * 3);
    for (int i = 0; i < n; i++) out[i] = A[(int)(bench_rng_uniform(r) * 36)];
    out[n] = 0;
}

/* One trial's world: who we are, whom we called, the session. */
typedef struct {
    char me[16], peer[16];
    uint8_t sid;
    uint16_t seed;
} world_t;

/* A frame of type ty (14 bytes) and the state of the station that expects
 * it.  Returns the CRC class the frame carries. */
static int make_frame(int ty, const world_t *w, bench_rng *r, uint8_t *f, arq_kb_in_t *in)
{
    static const int bws[] = { ARQ_BANDWIDTH_NARROW_HZ, ARQ_BANDWIDTH_FULL_HZ, ARQ_BANDWIDTH_TACTICAL_HZ };
    int bw = bws[(int)(bench_rng_uniform(r) * 3)];
    bool tx_mfsk = bench_rng_uniform(r) < 0.1;
    memset(f, 0, NB);
    memset(in, 0, sizeof(*in));
    in->session_id = w->sid;
    in->my_call = w->me;
    in->remote_call = w->peer;
    arq_kb_hyp_t h;
    int cls = ARQ_KB_CRC_PLAIN;
    switch (ty) {
    case ARQ_KB_ACCEPT:
        arq_protocol_build_accept(f, NB, w->sid, w->peer, w->me, bw, (int)(bench_rng_uniform(r) * 7),
                                  bench_rng_uniform(r) < 0.2, (float)(bench_rng_uniform(r) * 40.0 - 20.0),
                                  (uint16_t)(bench_rng_uniform(r) * 65536.0), tx_mfsk, false);
        in->state = ARQ_CONN_CALLING;
        break;
    case ARQ_KB_CALL:
        arq_protocol_build_call(f, NB, w->sid, w->peer, w->me, bw, tx_mfsk);
        in->state = ARQ_CONN_LISTENING;
        break;
    case ARQ_KB_DISCONNECT:
        arq_protocol_build_disconnect(f, NB, w->sid, (uint8_t)(100 + bench_rng_uniform(r) * 40));
        in->state = ARQ_CONN_CONNECTED;            /* the caller: STATUS, then DISCONNECT */
        in->seeded = in->car_active = in->master = true;
        in->opened_block = true;
        break;
    default:                                       /* the carousel's: fixed bits, the rest random */
        arq_kb_carousel(&h, ty);
        for (int i = 0; i < 14; i++)
            f[i] = (uint8_t)((h.value[i] & h.mask[i]) | ((uint8_t)(bench_rng_uniform(r) * 256.0) & ~h.mask[i]));
        cls = ARQ_KB_CRC_SEEDED;
        in->state = ARQ_CONN_CONNECTED;
        in->seeded = in->car_active = true;
        in->master = ty == ARQ_KB_STATUS;          /* a STATUS goes to the caller */
        in->opened_block = ty == ARQ_KB_REQ;       /* a REQ to a callee with blocks; a POLL of 64 to one without */
        break;
    }
    uint16_t crc = freedv_gen_crc16(f, 14) ^ (cls == ARQ_KB_CRC_SEEDED ? w->seed : 0);
    f[14] = (uint8_t)(crc >> 8);
    f[15] = (uint8_t)crc;
    return cls;
}

/* ---- the decode again, with statistics (the same steps as
 * freedv_redecode_known, which the bench checks it agrees with) ---- */
static struct LDPC L;
static FILE *g_dump;
/* KB_OSD_GATE=1: the chain's OSD gate on (decode_chain.h, DCHAIN_OSD_GATE) */
static int osd_gate_env(void) { const char *e = getenv("KB_OSD_GATE"); return e && e[0] == '1'; }
/* KB_OSD_MARGIN=x: the chain's margin rule (decode_chain.h, DCHAIN_OSD_MARGIN is 0.008); unset or 0: off */
static float osd_margin_env(void) { const char *e = getenv("KB_OSD_MARGIN"); return e ? (float)atof(e) : 0.0f; }   /* KB_DUMP: per-hypothesis signals of chain_bench */

typedef struct { long tried, converged, accepted; } hstat_t;

/* What one decode under a hypothesis came to, for the rule each acceptance
 * gate would apply: a codeword (ldpc_codeword_ok, the rule the modem uses),
 * the decoder's own count of satisfied checks complete or at 90 % (the HARQ
 * path's gate), every pin held, the CRC of the hypothesis's class. */
typedef struct { bool cw, pcc_full, pcc90, pins, crc; int mm; } dflags_t;
typedef struct {
    long n, cw, pins_crc, pins_crc_cw, pins_crc_full, pins_crc_90;   /* accepted under each rule */
    long pins_crc_mm8, pins_crc_mm32;
    long right, right_cw, right_full, right_90, right_crc, right_mm8, right_mm32;   /* ...of them, the frame sent */
    int  min_mm_other;                  /* the fewest parity mismatches of an output not the frame sent */
} gate_t;
static gate_t g_right = {.min_mm_other = 9999}, g_wrong = {.min_mm_other = 9999};

static void gate_note(gate_t *g, const dflags_t *d, bool right)
{
    g->n++;
    g->cw += d->cw;
    bool pc = d->pins && d->crc;
    g->pins_crc += pc;
    g->pins_crc_cw += pc && d->cw;
    g->pins_crc_full += pc && d->pcc_full;
    g->pins_crc_90 += pc && d->pcc90;
    g->pins_crc_mm8 += pc && d->mm <= 8;
    g->pins_crc_mm32 += pc && d->mm <= 32;
    if (!right && d->pins && d->mm < g->min_mm_other) g->min_mm_other = d->mm;
    if (right) {
        g->right++;
        g->right_cw += d->cw;
        g->right_full += d->pcc_full;
        g->right_90 += d->pcc90;
        g->right_crc += d->crc;
        g->right_mm8 += d->mm <= 8;
        g->right_mm32 += d->mm <= 32;
    }
}

/* 0 not converged, 1 converged (a codeword, pins held) but the CRC of its
 * class fails, 2 accepted; out: the frame; d: the flags. */
static int redecode_d(const float *llr0, const arq_kb_hyp_t *h, uint16_t rx_seed, uint8_t *out, dflags_t *d)
{
    float llr[640];
    memcpy(llr, llr0, sizeof(llr));
    for (int i = 0; i < 112; i++)
        if ((h->mask[i / 8] >> (7 - i % 8)) & 1)
            llr[i] = ((h->value[i / 8] >> (7 - i % 8)) & 1) ? -100.0f : 100.0f;
    uint8_t cw[768];
    int pcc = 0, it;
    ldpc_decode_frame(&L, &pcc, &it, cw, llr);
    d->cw = ldpc_codeword_ok(&L, cw);
    {   /* the hard decisions' distance, on the parity bits, from the codeword
         * their data part defines: 0 for a codeword */
        unsigned char ib[256], pb[512];
        for (int i = 0; i < 256; i++) ib[i] = cw[i] & 1;
        encode(&L, ib, pb);
        d->mm = 0;
        for (int i = 0; i < 512; i++) d->mm += pb[i] != (cw[256 + i] & 1);
    }
    d->pcc_full = pcc == L.NumberParityBits;
    d->pcc90 = pcc >= (int)(0.9 * L.NumberParityBits);
    d->pins = true;
    for (int i = 0; i < 112; i++)
        if (((h->mask[i / 8] >> (7 - i % 8)) & 1) && cw[i] != ((h->value[i / 8] >> (7 - i % 8)) & 1)) d->pins = false;
    freedv_pack(out, cw, 128);
    uint16_t sent = (uint16_t)(out[14] << 8 | out[15]), calc = freedv_gen_crc16(out, 14);
    d->crc = h->crc_class == ARQ_KB_CRC_SEEDED ? rx_seed && (uint16_t)(calc ^ rx_seed) == sent : calc == sent;
    if (!d->cw || !d->pins) return 0;
    return d->crc ? 2 : 1;
}

static int redecode(const float *llr0, const arq_kb_hyp_t *h, uint16_t rx_seed, uint8_t *out)
{
    dflags_t d;
    return redecode_d(llr0, h, rx_seed, out, &d);
}

/* Every hypothesis a station could hold that is wrong for this frame: each
 * other type, and the frame's own type with a wrong session id or
 * callsign. */
static int wrong_hyps(int ty, const world_t *w, arq_kb_hyp_t *hs)
{
    int n = 0;
    char other[20];
    snprintf(other, sizeof(other), "%sQ", w->me);
    if (ty != ARQ_KB_ACCEPT) arq_kb_accept(&hs[n++], w->sid, w->me, w->peer);
    else arq_kb_accept(&hs[n++], (uint8_t)(w->sid ^ 0x02), w->me, w->peer);
    if (ty != ARQ_KB_CALL) arq_kb_call(&hs[n++], w->me);
    else arq_kb_call(&hs[n++], other);
    if (ty != ARQ_KB_STATUS) arq_kb_carousel(&hs[n++], ARQ_KB_STATUS);
    if (ty != ARQ_KB_REQ) arq_kb_carousel(&hs[n++], ARQ_KB_REQ);
    if (ty != ARQ_KB_POLL) arq_kb_carousel(&hs[n++], ARQ_KB_POLL);
    if (ty != ARQ_KB_DISCONNECT) arq_kb_disconnect(&hs[n++], w->sid);
    else arq_kb_disconnect(&hs[n++], (uint8_t)(w->sid ^ 0x02));
    return n;
}

static double zero_noise(void *ctx) { (void)ctx; return 0.0; }

static int deliver(const char *chan_name, double x, int trials, unsigned long long seed, int ty, bool wrongseed)
{
    int chan = chanutil_preset_from_name(chan_name);
    if (chan < 0) { fprintf(stderr, "bad channel %s\n", chan_name); return 1; }
    bench_rng rng;
    bench_rng_seed(&rng, seed);
    struct freedv *tx = freedv_open(FREEDV_MODE_DATAC16), *rx = freedv_open(FREEDV_MODE_DATAC16);
    freedv_set_frames_per_burst(tx, 1);
    freedv_set_frames_per_burst(rx, 1);
    freedv_set_known_bits(rx, 1);
    int nburst = freedv_get_n_tx_preamble_modem_samples(tx) + freedv_get_n_tx_modem_samples(tx) +
                 freedv_get_n_tx_postamble_modem_samples(tx);
    int lead = (int)(0.4 * FS), tail = 8000, ntot = lead + nburst + tail;
    short *burst = malloc(sizeof(short) * (size_t)(nburst + 4)), *buf = malloc(sizeof(short) * (size_t)ntot);
    chanutil_t *ch = chan != CHAN_AWGN ? chanutil_open(chan, (float)x, (unsigned)(1234u + seed)) : NULL;
    long n_acq = 0, n_stock = 0, n_stock_wrong = 0, n_failed = 0, n_rec = 0, n_rec_wrong = 0, n_disagree = 0;
    long n_rec_by[ARQ_KB_MAX_HYP] = {0};
    long n_garbage = 0, n_real_rec = 0;   /* failed packets read from the wrong place; real ones recovered */
    hstat_t wrong = {0}, right_tries = {0};
    double snr_sum = 0.0, t_redecode = 0.0;
    long n_redecode = 0;
    for (int t = 0; t < trials; t++) {
        world_t w;
        random_call(&rng, w.me);
        random_call(&rng, w.peer);
        w.sid = (uint8_t)(((int)(bench_rng_uniform(&rng) * 63) + 1) << 1);
        w.seed = (uint16_t)(1 + bench_rng_uniform(&rng) * 65534.0);
        uint8_t f[NB];
        arq_kb_in_t in;
        int cls = make_frame(ty, &w, &rng, f, &in);
        uint16_t rx_seed = in.seeded ? w.seed : 0;
        if (wrongseed) {
            /* the frame is another session's: re-seal its CRC with another seed */
            uint16_t other = (uint16_t)(w.seed ^ (1 + (int)(bench_rng_uniform(&rng) * 65534.0)));
            if (cls == ARQ_KB_CRC_SEEDED) {
                uint16_t crc = freedv_gen_crc16(f, 14) ^ other;
                f[14] = (uint8_t)(crc >> 8);
                f[15] = (uint8_t)crc;
            }
            if (!rx_seed) rx_seed = w.seed;     /* a plain frame into a session receiver */
        }
        freedv_set_crc_seed(rx, rx_seed, 1);
        arq_kb_set_t set;
        arq_kb_predict(&in, &set);

        int n = bench_make_burst(tx, burst, f);
        double ps = 0.0, pk = 0.0;
        for (int i = 0; i < n; i++) {
            ps += (double)burst[i] * burst[i];
            if (fabs((double)burst[i]) > pk) pk = fabs((double)burst[i]);
        }
        ps /= n;
        double gn = HEADROOM_PEAK / pk;
        for (int i = 0; i < n; i++) burst[i] = (short)lrint(burst[i] * gn);
        ps *= gn * gn;
        double snr = x;
        if (ch) {
            float m = 0.0f;
            chanutil_run(ch, (int16_t *)burst, n, &m);
            snr = m;
        }
        snr_sum += snr;
        double sigma = sqrt(ps / (pow(10.0, snr / 10.0) * (3000.0 / (FS / 2.0))));
        for (int i = 0; i < ntot; i++) {
            double s = 0.0;
            int bi = i - lead;
            if (bi >= 0 && bi < n) s = burst[bi];
            if (!ch || bi < 0 || bi >= n) s += sigma * bench_rng_gauss(&rng);
            else (void)bench_rng_gauss(&rng);
            if (s > 32767.0) s = 32767.0;
            if (s < -32768.0) s = -32768.0;
            buf[i] = (short)lrint(s);
        }

        freedv_set_sync(rx, FREEDV_SYNC_UNSYNC);
        int pos = 0, got = 0, rec = 0, acq = 0;
        uint8_t out[64], out2[64];
        while (pos < ntot) {
            int nin = freedv_nin(rx);
            if (pos + nin > ntot) break;
            int nb = (int)freedv_rawdatarx(rx, out, buf + pos);
            pos += nin;
            if (freedv_get_rx_status(rx) & FREEDV_RX_SYNC && !(freedv_get_rx_status(rx) & FREEDV_RX_TRIAL_SYNC)) acq = 1;
            if (nb > 0) {
                if (!memcmp(out, f, NB) && !wrongseed) got = 1;
                else n_stock_wrong++;
                continue;
            }
            if (!freedv_failed_available(rx)) continue;
            n_failed++;
            float llr[640];
            if (freedv_get_failed_llrs(rx, llr, 640) != 640) { fprintf(stderr, "no LLRs\n"); exit(1); }
            /* A packet decoded from the wrong place (a false or slipped
             * sync) is not a failed frame: random hard decisions are half
             * wrong.  Part B of docs/OSD-KNOWN-BITS-FINDINGS.md left those
             * out at a raw error rate over 35 %; counted apart here. */
            unsigned char bits[128];
            int cw[640], raw = 0;
            freedv_unpack(bits, f, 128);
            ldpc_encode_frame(&L, cw, bits);
            for (int i = 0; i < 640; i++) raw += (llr[i] < 0.0f) != (cw[i] != 0);
            bool garbage = raw > 0.35 * 640;
            n_garbage += garbage;
            /* the station's hypotheses, in order, as modem.c tries them */
            for (int k = 0; k < set.n && !rec; k++) {
                double t0 = cpu_s();
                int cl = freedv_redecode_known(rx, set.h[k].value, set.h[k].mask, 14, set.h[k].crc_class, out);
                t_redecode += cpu_s() - t0;
                n_redecode++;
                dflags_t df;
                int st = redecode_d(llr, &set.h[k], rx_seed, out2, &df);
                gate_note(&g_right, &df, !wrongseed && !memcmp(out2, f, NB));
                right_tries.tried++;
                if (st >= 1) right_tries.converged++;
                if (st == 2) right_tries.accepted++;
                if ((cl != 0) != (st == 2) || (cl && memcmp(out, out2, NB))) n_disagree++;
                if (!cl) continue;
                if (!memcmp(out, f, NB) && !wrongseed) { rec = 1; n_rec_by[k]++; n_real_rec += !garbage; }
                else n_rec_wrong++;
            }
            /* the false-accept control on the same packet */
            arq_kb_hyp_t hs[8];
            int nh = wrong_hyps(ty, &w, hs);
            for (int k = 0; k < nh; k++) {
                dflags_t df;
                int st = redecode_d(llr, &hs[k], rx_seed, out2, &df);
                gate_note(&g_wrong, &df, false);
                wrong.tried++;
                if (st >= 1) wrong.converged++;
                if (st == 2) wrong.accepted++;
            }
        }
        n_acq += acq;
        n_stock += got;
        if (!got && rec) n_rec++;
    }
    printf("deliver chan %s x %.2f type %s%s seed %llu trials %d meanSNR3k %.2f | acquired %ld  stock %ld (%.1f%%)  "
           "known-bits %ld (%.1f%%, +%ld)  failed packets %ld (garbage %ld; real %ld, recovered %ld = %.1f%%)  "
           "recovered by hyp1/hyp2 %ld/%ld  "
           "wrong accepted: stock %ld, known-bits %ld | right hyps tried %ld converged %ld accepted %ld | "
           "control: wrong hyps tried %ld converged %ld accepted %ld | redecode %.2f ms (%ld) | api/bench disagree %ld\n",
           chan_name, x, arq_kb_type_name(ty), wrongseed ? " wrongseed" : "", seed, trials, snr_sum / trials, n_acq,
           n_stock, 100.0 * n_stock / trials, n_stock + n_rec, 100.0 * (n_stock + n_rec) / trials, n_rec, n_failed,
           n_garbage, n_failed - n_garbage, n_real_rec,
           n_failed - n_garbage > 0 ? 100.0 * n_real_rec / (n_failed - n_garbage) : 0.0, n_rec_by[0], n_rec_by[1], n_stock_wrong, n_rec_wrong, right_tries.tried, right_tries.converged,
           right_tries.accepted, wrong.tried, wrong.converged, wrong.accepted,
           n_redecode ? 1000.0 * t_redecode / n_redecode : 0.0, n_redecode, n_disagree);
    printf("  gates, the station's hypotheses: decodes %ld codeword %ld | accepted by pins+CRC %ld, +codeword %ld, "
           "+mm<=8 %ld, +mm<=32 %ld, +count 100%% %ld, +count 90%% %ld | the frame sent %ld: codeword %ld, mm<=8 %ld, "
           "mm<=32 %ld, count 100%% %ld, 90%% %ld, CRC %ld | fewest mismatches of another output %d\n",
           g_right.n, g_right.cw, g_right.pins_crc, g_right.pins_crc_cw, g_right.pins_crc_mm8, g_right.pins_crc_mm32,
           g_right.pins_crc_full, g_right.pins_crc_90, g_right.right, g_right.right_cw, g_right.right_mm8,
           g_right.right_mm32, g_right.right_full, g_right.right_90, g_right.right_crc, g_right.min_mm_other);
    printf("  gates, wrong hypotheses: decodes %ld codeword %ld | accepted by pins+CRC %ld, +codeword %ld, "
           "+mm<=8 %ld, +mm<=32 %ld, +count 100%% %ld, +count 90%% %ld | fewest mismatches with the pins held %d\n",
           g_wrong.n, g_wrong.cw, g_wrong.pins_crc, g_wrong.pins_crc_cw, g_wrong.pins_crc_mm8, g_wrong.pins_crc_mm32,
           g_wrong.pins_crc_full, g_wrong.pins_crc_90, g_wrong.min_mm_other);
    fflush(stdout);
    (void)zero_noise;
    if (ch) chanutil_close(ch);
    free(burst); free(buf);
    freedv_close(tx); freedv_close(rx);
    return 0;
}

static int noise_only(int trials, unsigned long long seed)
{
    bench_rng rng;
    bench_rng_seed(&rng, seed);
    struct freedv *tx = freedv_open(FREEDV_MODE_DATAC16), *rx = freedv_open(FREEDV_MODE_DATAC16);
    freedv_set_frames_per_burst(rx, 1);
    freedv_set_known_bits(rx, 1);
    int nburst = freedv_get_n_tx_preamble_modem_samples(tx) + freedv_get_n_tx_modem_samples(tx) +
                 freedv_get_n_tx_postamble_modem_samples(tx);
    int ntot = (int)(0.4 * FS) + nburst + 8000;
    short *buf = malloc(sizeof(short) * (size_t)ntot);
    long n_sync = 0, n_failed = 0, n_stock = 0;
    hstat_t all = {0};
    for (int t = 0; t < trials; t++) {
        world_t w;
        random_call(&rng, w.me);
        random_call(&rng, w.peer);
        w.sid = (uint8_t)(((int)(bench_rng_uniform(&rng) * 63) + 1) << 1);
        w.seed = (uint16_t)(1 + bench_rng_uniform(&rng) * 65534.0);
        freedv_set_crc_seed(rx, w.seed, 1);
        for (int i = 0; i < ntot; i++) {
            double s = 1000.0 * bench_rng_gauss(&rng);
            buf[i] = (short)lrint(s > 32767.0 ? 32767.0 : s < -32768.0 ? -32768.0 : s);
        }
        freedv_set_sync(rx, FREEDV_SYNC_UNSYNC);
        int pos = 0, sync = 0;
        uint8_t out[64];
        while (pos < ntot) {
            int nin = freedv_nin(rx);
            if (pos + nin > ntot) break;
            int nb = (int)freedv_rawdatarx(rx, out, buf + pos);
            pos += nin;
            if (freedv_get_rx_status(rx) & FREEDV_RX_SYNC && !(freedv_get_rx_status(rx) & FREEDV_RX_TRIAL_SYNC)) sync = 1;
            if (nb > 0) n_stock++;
            if (!freedv_failed_available(rx)) continue;
            n_failed++;
            float llr[640];
            freedv_get_failed_llrs(rx, llr, 640);
            arq_kb_hyp_t hs[8];
            int nh = wrong_hyps(ARQ_KB_NONE, &w, hs);
            for (int k = 0; k < nh; k++) {
                int st = redecode(llr, &hs[k], w.seed, out);
                all.tried++;
                if (st >= 1) all.converged++;
                if (st == 2) all.accepted++;
            }
        }
        n_sync += sync;
    }
    printf("noise trials %d seed %llu | windows with full sync %ld  packets completed and failed %ld  stock accepted %ld | "
           "hypotheses tried %ld converged %ld accepted %ld\n",
           trials, seed, n_sync, n_failed, n_stock, all.tried, all.converged, all.accepted);
    free(buf);
    freedv_close(tx); freedv_close(rx);
    return 0;
}

/* ======================================================================
 * The MFSK floor
 * ====================================================================== */
#define FL_FB   100          /* the floor's frame: 98 payload bytes and the CRC16 */
#define FL_NPL  98
#define FL_N    1600
#define FL_K    800
#define FL_MAXREADS 48

static const modem_backend_t *fbe = &modem_backend_mfsk;

#define FL_NSYM 320
#define FL_NCAR 50
typedef struct {
    int n, over;
    int pass[FL_MAXREADS];
    float llr[FL_MAXREADS][FL_N];
    double bins[FL_MAXREADS][FL_NSYM * FL_NCAR * 2];   /* KB_DEMAP=1 only */
} fl_reads_t;

static int g_demap;   /* KB_DEMAP=1: also the demapper variant (fl_demap) */

static void fl_tap(void *arg, const float *llr, int n, int pass, const double *bins, int nsym, int ncar)
{
    fl_reads_t *r = arg;
    if (n != FL_N || nsym != FL_NSYM || ncar != FL_NCAR) { fprintf(stderr, "read of %d soft bits\n", n); exit(1); }
    if (r->n >= FL_MAXREADS) { r->over++; return; }
    r->pass[r->n] = pass;
    memcpy(r->llr[r->n], llr, sizeof(float) * FL_N);
    if (g_demap) memcpy(r->bins[r->n], bins, sizeof(double) * FL_NSYM * FL_NCAR * 2);
    r->n++;
}

/* The demapper variant (KB_DEMAP=1): mfsk_demod's max-log on its own
 * metric, with the tones whose Gray label disagrees with a pinned bit of
 * their symbol removed before the maxima are taken, then the pins in the
 * decoder as the receiver puts them, the modem's min-sum, the receiver's
 * acceptance rule.  With nothing pinned it reproduces mfsk_demod (checked
 * on every read, fl_demap_check).  r gets what the decode came to. */
static mfsk_t fl_m;
static int fl_ilv[FL_NSYM * 5];
static mfsk_ldpc_ws_t *fl_ws;

static void fl_demap_llr(const double *bins, const modem_kb_hyp_t *hy, float *llr_di)
{
    static float llr[FL_NSYM * 5];
    int M = fl_m.M, nbit = fl_m.nBits, off = fl_m.stream_offsets[0];
    for (int s = 0; s < FL_NSYM; s++) {
        double Er[64], sum = 0.0, emax = 0.0, E[64];
        int n = 0;
        for (int mm = 0; mm < M; mm++) {
            const double *v = &bins[2 * (s * FL_NCAR + off + mm)];
            double e = v[0] * v[0] + v[1] * v[1];
            if (!isfinite(e)) { Er[mm] = 0.0; continue; }
            Er[mm] = e; sum += e; n++;
            if (e > emax) emax = e;
        }
        double nv = n > 1 ? (sum - emax) / (n - 1) : 1e-30;
        if (nv < 1e-30) nv = 1e-30;
        double scale = 1.0 / (2.0 * nv);
        int hop = (s * fl_m.tone_hop_step) % M;
        for (int mm = 0; mm < M; mm++) E[mm] = Er[(mm + hop) % M];
        int allowed[64];
        for (int mm = 0; mm < M; mm++) {
            int g = mm ^ (mm >> 1);
            allowed[mm] = 1;
            for (int k = 0; hy && k < nbit; k++) {
                int j = fl_ilv[s * nbit + k];
                if (j >= hy->nbytes * 8) continue;
                int sh = 7 - (j & 7);
                if (!((hy->mask[j >> 3] >> sh) & 1)) continue;
                if (((g >> (nbit - 1 - k)) & 1) != ((hy->known[j >> 3] >> sh) & 1)) allowed[mm] = 0;
            }
        }
        for (int k = 0; k < nbit; k++) {
            int mask = 1 << (nbit - 1 - k);
            double m0 = -1e30, m1 = -1e30;
            for (int mm = 0; mm < M; mm++) {
                if (!allowed[mm]) continue;
                int g = mm ^ (mm >> 1);
                if (g & mask) { if (E[mm] > m1) m1 = E[mm]; }
                else if (E[mm] > m0) m0 = E[mm];
            }
            double L = (m0 - m1) * scale;
            if (!isfinite(L)) L = 0.0;
            else if (L > 5.0) L = 5.0;
            else if (L < -5.0) L = -5.0;
            llr[s * nbit + k] = (float)L;
        }
    }
    for (int t = 0; t < FL_NSYM * nbit; t++)
        if (fl_ilv[t] < FL_N) llr_di[fl_ilv[t]] = llr[t];
}

static long g_demap_mismatch;
static void fl_demap_check(const double *bins, const float *llr_di)
{
    float l[FL_N];
    fl_demap_llr(bins, NULL, l);
    for (int i = 0; i < FL_N; i++)
        if (l[i] != llr_di[i]) { g_demap_mismatch++; return; }
}

static int fl_demap(const double *bins, const modem_kb_hyp_t *hy, uint16_t seed, int accept_plain,
                    uint8_t *out, modem_mfsk_kb_result_t *r)
{
    float l[FL_N];
    fl_demap_llr(bins, hy, l);
    for (int i = 0; i < hy->nbytes * 8; i++) {
        int sh = 7 - (i & 7);
        if ((hy->mask[i >> 3] >> sh) & 1) l[i] = ((hy->known[i >> 3] >> sh) & 1) ? -100.0f : 100.0f;
    }
    int bits[FL_K];
    r->converged = mfsk_ldpc_decode_ws(fl_ws, &mfsk_ldpc_8_16, l, bits, 50);
    r->pins_held = 1;
    for (int i = 0; i < hy->nbytes * 8; i++) {
        int sh = 7 - (i & 7);
        if (((hy->mask[i >> 3] >> sh) & 1) && bits[i] != ((hy->known[i >> 3] >> sh) & 1)) r->pins_held = 0;
    }
    for (int by = 0; by < FL_FB; by++) {
        uint8_t v = 0;
        for (int b = 0; b < 8; b++) v = (uint8_t)(v << 1 | (bits[by * 8 + b] & 1));
        out[by] = v;
    }
    uint16_t crc = freedv_gen_crc16(out, FL_NPL), got = (uint16_t)(out[FL_NPL] << 8 | out[FL_NPL + 1]);
    r->crc_ok = hy->crc_class == 2 ? seed && (uint16_t)(crc ^ seed) == got : (!seed || accept_plain) && crc == got;
    return r->converged && r->pins_held && r->crc_ok;
}

/* The floor frame of type ty and the state of the station that expects it
 * (the unknown fields random, as make_frame); returns its CRC class. */
static int fl_frame(int ty, const world_t *w, bench_rng *r, uint8_t *f, arq_kb_in_t *in)
{
    uint8_t c[NB];
    int cls = make_frame(ty, w, r, c, in);
    memset(f, 0, FL_FB);
    if (cls == ARQ_KB_CRC_SEEDED) {
        f[0] = CAR_CTL_FLOOR_MARK;                  /* put_ctl */
        memcpy(f + 1, c, 14);
    } else {
        int n = ty == ARQ_KB_DISCONNECT ? ARQ_FRAME_HDR_SIZE : 14;
        int ptype = ty == ARQ_KB_DISCONNECT ? PACKET_TYPE_ARQ_CONTROL : PACKET_TYPE_ARQ_CALL2;
        memcpy(f, c, (size_t)n);                    /* send_frame */
        write_frame_header(f, ptype, frame_header_extension(c[0]));
    }
    uint16_t crc = freedv_gen_crc16(f, FL_NPL) ^ (cls == ARQ_KB_CRC_SEEDED ? w->seed : 0);
    f[FL_NPL] = (uint8_t)(crc >> 8);
    f[FL_NPL + 1] = (uint8_t)crc;
    return cls;
}

static int fl_hyp(const arq_kb_hyp_t *h, modem_kb_hyp_t *hy)
{
    if (arq_kb_floor_layout(h, FL_NPL, hy->known, hy->mask) <= 0) return 0;
    hy->tag = h->type;
    hy->crc_class = h->crc_class;
    hy->nbytes = FL_NPL;
    return 1;
}

static int fl_hyps(const arq_kb_set_t *set, modem_kb_hyp_t *hy)
{
    int n = 0;
    for (int i = 0; i < set->n; i++) n += fl_hyp(&set->h[i], &hy[n]);
    return n;
}

static double thread_cpu_s(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
    return (double)ts.tv_sec + 1e-9 * (double)ts.tv_nsec;
}

static int16_t *fl_pre, *fl_dat, *fl_pst;
static void *fl_tx;

/* One burst of f through the channel into buf (malloc'd); returns its
 * length; *snr the burst's SNR3k.  fade: the payload's signal off over
 * [fade_from, fade_to) of it (equal: none). */
static int fl_burst(const uint8_t *f, int chan, chanutil_t *ch, double x, bench_rng *rng, double fade_from,
                    double fade_to, int16_t **buf, double *snr)
{
    if (!fl_tx) {
        fl_tx = fbe->open(MERCURY_MODE_MFSK);
        int cap = fbe->n_tx_samples(fl_tx) * 2 + 40000;
        fl_pre = calloc((size_t)cap, 2); fl_dat = calloc((size_t)cap, 2); fl_pst = calloc((size_t)cap, 2);
    }
    int np = fbe->preamble_tx(fl_tx, fl_pre);
    int nd = fbe->rawdata_tx(fl_tx, fl_dat, f);
    int ns = fbe->postamble_tx(fl_tx, fl_pst);
    int nb = np + nd + ns;
    int lead = (int)(0.5 * FS) + (int)(bench_rng_uniform(rng) * 4 * 320), tail = (int)(2.0 * FS);
    int ntot = lead + nb + tail;
    double *b = malloc(sizeof(double) * (size_t)nb), pk = 0.0, ps = 0.0;
    for (int i = 0; i < np; i++) b[i] = fl_pre[i];
    for (int i = 0; i < nd; i++) b[np + i] = fl_dat[i];
    for (int i = 0; i < ns; i++) b[np + nd + i] = fl_pst[i];
    int f0 = np + (int)(fade_from * nd), f1 = np + (int)(fade_to * nd);
    for (int i = 0; i < nb; i++) { if (fabs(b[i]) > pk) pk = fabs(b[i]); ps += b[i] * b[i]; }
    double gn = HEADROOM_PEAK / pk;
    ps = ps / nb * gn * gn;
    for (int i = f0; i < f1; i++) b[i] = 0.0;
    *buf = malloc(sizeof(int16_t) * (size_t)ntot);
    if (chan != CHAN_AWGN) {
        for (int i = 0; i < ntot; i++) {
            int bi = i - lead;
            (*buf)[i] = (bi >= 0 && bi < nb) ? (int16_t)lrint(b[bi] * gn) : 0;
        }
        float m = 0.0f;
        chanutil_run(ch, *buf, ntot, &m);
        /* the model averages the signal's power over the whole buffer (and
         * its Hilbert filter's span): the burst holds all of it */
        *snr = m + 10.0 * log10((double)(ntot + 257) / (double)nb);
    } else {
        double sigma = sqrt(ps / (pow(10.0, x / 10.0) * (3000.0 / (FS / 2.0))));
        for (int i = 0; i < ntot; i++) {
            int bi = i - lead;
            double v = (bi >= 0 && bi < nb) ? b[bi] * gn : 0.0;
            v += sigma * bench_rng_gauss(rng);
            if (v > 32767.0) v = 32767.0;
            if (v < -32768.0) v = -32768.0;
            (*buf)[i] = (int16_t)lrint(v);
        }
        *snr = x;
    }
    free(b);
    return ntot;
}

static int fl_run_rx(void *rx, const int16_t *buf, int ntot, uint8_t *out, int *tag)
{
    int nin = fbe->nin(rx), frames = 0;
    uint8_t o[FL_FB];
    *tag = 0;
    for (int off = 0; off + nin <= ntot; off += nin) {
        int nb = fbe->rawdata_rx(rx, o, buf + off);
        if (nb <= 0) continue;
        frames++;
        memcpy(out, o, FL_FB);
        int t = fbe->kb_hit(rx, NULL);
        if (!*tag) *tag = t;
    }
    return frames;
}

/* The acceptance rules, on the decodes under the station's hypotheses:
 * what each takes, of the frame sent and of anything else. */
enum { R_BUILT, R_PINS_CRC, R_CONV_CRC, R_CRC, R_N };
static const char *rule_name[R_N] = { "codeword+pins+CRC (built)", "pins+CRC", "codeword+CRC", "CRC alone" };
static bool rule_takes(int rule, const modem_mfsk_kb_result_t *r)
{
    switch (rule) {
    case R_BUILT:    return r->converged && r->pins_held && r->crc_ok;
    case R_PINS_CRC: return r->pins_held && r->crc_ok;
    case R_CONV_CRC: return r->converged && r->crc_ok;
    default:         return r->crc_ok;
    }
}

static int floor_deliver(const char *chan_name, double x, int trials, unsigned long long seed, int ty, bool wrongseed)
{
    int chan = chanutil_preset_from_name(chan_name);
    if (chan < 0) { fprintf(stderr, "bad channel %s\n", chan_name); return 1; }
    bench_rng rng;
    bench_rng_seed(&rng, seed);
    chanutil_t *ch = chan != CHAN_AWGN ? chanutil_open(chan, (float)x, (unsigned)(1234u + seed)) : NULL;
    static fl_reads_t r_off, r_on;
    static int info[FL_K], cw[FL_N];
    long n_stock = 0, n_on = 0, n_on_wrong = 0, n_stock_wrong = 0, n_reached = 0, n_noread = 0, n_garbonly = 0;
    long n_reads = 0, n_failed = 0, n_failed_real = 0, n_failed_garb = 0, n_reads_over = 0;
    long n_rec_by[ARQ_KB_MAX_HYP] = {0}, n_on_by_tag[8] = {0};
    long rule_right[R_N] = {0}, rule_other[R_N] = {0}, rule_burst[R_N] = {0}, rule_burst_wrong[R_N] = {0};
    long right_decodes = 0, right_unconverged = 0, right_pins_broken = 0;
    long n_predict_disagree = 0;
    long w_tried = 0, w_conv = 0, w_acc = 0, w_crc = 0, w_pins_crc = 0;
    long h_tried = 0, h_conv = 0;
    double t_right = 0.0, t_wrong = 0.0, snr_sum = 0.0;
    long n_t_right = 0, n_t_wrong = 0;
    /* KB_DEMAP=1: the same decodes with the disagreeing tones removed */
    long dm_right = 0, dm_right_unconv = 0, dm_taken_right = 0, dm_taken_other = 0, dm_burst = 0, dm_burst_wrong = 0;
    double t_dm = 0.0;
    long n_dm = 0;
    for (int t = 0; t < trials; t++) {
        world_t w;
        random_call(&rng, w.me);
        random_call(&rng, w.peer);
        w.sid = (uint8_t)(((int)(bench_rng_uniform(&rng) * 63) + 1) << 1);
        w.seed = (uint16_t)(1 + bench_rng_uniform(&rng) * 65534.0);
        uint8_t f[FL_FB];
        arq_kb_in_t in;
        int cls = fl_frame(ty, &w, &rng, f, &in);
        uint16_t rx_seed = in.seeded ? w.seed : 0;
        if (wrongseed) {
            uint16_t other = (uint16_t)(w.seed ^ (1 + (int)(bench_rng_uniform(&rng) * 65534.0)));
            if (cls == ARQ_KB_CRC_SEEDED) {
                uint16_t crc = freedv_gen_crc16(f, FL_NPL) ^ other;
                f[FL_NPL] = (uint8_t)(crc >> 8);
                f[FL_NPL + 1] = (uint8_t)crc;
            }
            if (!rx_seed) rx_seed = w.seed;         /* a plain frame into a session receiver */
        }
        for (int i = 0; i < FL_K; i++) info[i] = (f[i >> 3] >> (7 - (i & 7))) & 1;
        mfsk_ldpc_encode(&mfsk_ldpc_8_16, info, cw);
        arq_kb_set_t set;
        arq_kb_predict(&in, &set);
        modem_kb_hyp_t hy[ARQ_KB_MAX_HYP];
        int nh = fl_hyps(&set, hy);

        int16_t *buf;
        double snr;
        int ntot = fl_burst(f, chan, ch, x, &rng, 0.0, 0.0, &buf, &snr);
        snr_sum += snr;
        void *off = fbe->open(MERCURY_MODE_MFSK), *on = fbe->open(MERCURY_MODE_MFSK);
        fbe->set_crc_seed(off, rx_seed, 1);
        fbe->set_crc_seed(on, rx_seed, 1);
        if (fbe->kb_set(on, hy, nh) != nh) { fprintf(stderr, "kb_set refused\n"); return 1; }
        memset(&r_off, 0, sizeof(r_off));
        memset(&r_on, 0, sizeof(r_on));
        modem_mfsk_set_read_tap(off, fl_tap, &r_off);
        modem_mfsk_set_read_tap(on, fl_tap, &r_on);
        uint8_t o_off[FL_FB], o_on[FL_FB];
        int tag_off, tag_on;
        int k_off = fl_run_rx(off, buf, ntot, o_off, &tag_off);
        int k_on = fl_run_rx(on, buf, ntot, o_on, &tag_on);
        free(buf);
        bool got_off = k_off && !memcmp(o_off, f, FL_FB) && !wrongseed;
        bool got_on = k_on && !memcmp(o_on, f, FL_FB) && !wrongseed;
        n_stock += got_off;
        n_on += got_on;
        n_stock_wrong += k_off && !got_off;
        n_on_wrong += k_on && !got_on;
        if (got_on && !got_off && tag_on > 0 && tag_on < 8) n_on_by_tag[tag_on]++;
        n_reads_over += r_off.over;

        /* the off receiver's reads, in order */
        bool reached = false, any = r_off.n > 0;
        int first_rule[R_N];
        for (int q = 0; q < R_N; q++) first_rule[q] = -1;
        int stock_at = -1, built_hyp = -1, dm_first = -1;
        for (int k = 0; k < r_off.n; k++) {
            int e = 0;
            for (int i = 0; i < FL_N; i++) e += (r_off.llr[k][i] < 0.0f) != (cw[i] != 0);
            bool real = e < 0.35 * FL_N;
            reached |= real;
            n_reads++;
            if (r_off.pass[k]) { if (stock_at < 0) stock_at = k; continue; }
            n_failed++;
            n_failed_real += real;
            n_failed_garb += !real;
            /* the station's hypotheses, in order, as the receiver tries them */
            for (int j = 0; j < nh; j++) {
                modem_mfsk_kb_result_t res;
                uint8_t o[FL_FB];
                double t0 = thread_cpu_s();
                modem_mfsk_kb_decode(off, r_off.llr[k], &hy[j], o, &res);
                double dt = thread_cpu_s() - t0;
                bool right = !wrongseed && !memcmp(o, f, FL_FB);
                h_tried++;
                h_conv += res.converged;
                if (hy[j].tag == ty) { t_right += dt; n_t_right++; } else { t_wrong += dt; n_t_wrong++; }
                if (right) {
                    right_decodes++;
                    right_unconverged += !res.converged;
                    right_pins_broken += !res.pins_held;
                }
                for (int q = 0; q < R_N; q++) {
                    if (!rule_takes(q, &res)) continue;
                    if (right) rule_right[q]++; else rule_other[q]++;
                    if (first_rule[q] < 0 && stock_at < 0) first_rule[q] = right ? 1 : 0;
                }
                if (rule_takes(R_BUILT, &res) && stock_at < 0 && built_hyp < 0) {
                    built_hyp = j;
                    if (right) n_rec_by[j]++;
                }
            }
            if (g_demap) {
                fl_demap_check(r_off.bins[k], r_off.llr[k]);
                for (int j = 0; j < nh; j++) {
                    modem_mfsk_kb_result_t res;
                    uint8_t o[FL_FB];
                    double t0 = thread_cpu_s();
                    int acc = fl_demap(r_off.bins[k], &hy[j], rx_seed, 1, o, &res);
                    t_dm += thread_cpu_s() - t0;
                    n_dm++;
                    bool right = !wrongseed && !memcmp(o, f, FL_FB);
                    dm_right += right;
                    dm_right_unconv += right && !res.converged;
                    if (acc) { if (right) dm_taken_right++; else dm_taken_other++; }
                    if (acc && dm_first < 0) dm_first = right ? 1 : 0;
                }
            }
            /* the false-accept control on the same read */
            arq_kb_hyp_t hs[8];
            int nw = wrong_hyps(ty, &w, hs);
            for (int j = 0; j < nw; j++) {
                modem_kb_hyp_t one;
                if (!fl_hyp(&hs[j], &one)) continue;
                modem_mfsk_kb_result_t res;
                uint8_t o[FL_FB];
                double t0 = thread_cpu_s();
                modem_mfsk_kb_decode(off, r_off.llr[k], &one, o, &res);
                t_wrong += thread_cpu_s() - t0;
                n_t_wrong++;
                w_tried++;
                w_conv += res.converged && res.pins_held;
                w_acc += rule_takes(R_BUILT, &res);
                w_crc += res.crc_ok;
                w_pins_crc += res.pins_held && res.crc_ok;
            }
        }
        for (int q = 0; q < R_N; q++) {
            if (first_rule[q] < 0) continue;
            if (first_rule[q] == 1 && !got_off) rule_burst[q]++;
            if (first_rule[q] == 0) rule_burst_wrong[q]++;
        }
        if (dm_first == 1 && !got_off) dm_burst++;
        if (dm_first == 0) dm_burst_wrong++;
        /* what the bench predicts the on receiver delivered, against what it did */
        bool pred_on = got_off || (built_hyp >= 0 && first_rule[R_BUILT] == 1);
        if (pred_on != got_on) n_predict_disagree++;
        n_reached += reached;
        n_noread += !any;
        n_garbonly += any && !reached;
        fbe->close(off);
        fbe->close(on);
    }
    printf("floor chan %s x %.2f type %s%s seed %llu trials %d meanSNR3k %.2f | no read %ld, garbage only %ld, "
           "reached %ld | stock %ld (%.1f%%)  known-bits %ld (%.1f%%, +%ld)  by CALL/ACCEPT/STATUS/REQ/POLL/DISC "
           "%ld/%ld/%ld/%ld/%ld/%ld | wrong frames: stock %ld, known-bits %ld | reads %ld (overflow %ld), failed %ld "
           "(real %ld, garbage %ld) | right hyps tried %ld converged %ld, recovered by hyp1/hyp2 %ld/%ld | "
           "control: wrong hyps tried %ld converged %ld accepted %ld (CRC alone would %ld, pins+CRC %ld) | "
           "redecode ms: own type %.2f (%ld), other %.2f (%ld) | bench/receiver disagree %ld\n",
           chan_name, x, arq_kb_type_name(ty), wrongseed ? " wrongseed" : "", seed, trials, snr_sum / trials,
           n_noread, n_garbonly, n_reached, n_stock, 100.0 * n_stock / trials, n_on, 100.0 * n_on / trials,
           n_on - n_stock, n_on_by_tag[ARQ_KB_CALL], n_on_by_tag[ARQ_KB_ACCEPT], n_on_by_tag[ARQ_KB_STATUS],
           n_on_by_tag[ARQ_KB_REQ], n_on_by_tag[ARQ_KB_POLL], n_on_by_tag[ARQ_KB_DISCONNECT], n_stock_wrong,
           n_on_wrong, n_reads, n_reads_over, n_failed, n_failed_real, n_failed_garb, h_tried, h_conv, n_rec_by[0],
           n_rec_by[1], w_tried, w_conv, w_acc, w_crc, w_pins_crc, n_t_right ? 1000.0 * t_right / n_t_right : 0.0,
           n_t_right, n_t_wrong ? 1000.0 * t_wrong / n_t_wrong : 0.0, n_t_wrong, n_predict_disagree);
    printf("  rules, the station's hypotheses on the failed reads: decodes that came out as the frame sent %ld "
           "(not converged %ld, a pin broken %ld)",
           right_decodes, right_unconverged, right_pins_broken);
    for (int q = 0; q < R_N; q++)
        printf(" | %s: takes %ld of them and %ld others; bursts it would add %ld (wrong %ld)", rule_name[q],
               rule_right[q], rule_other[q], rule_burst[q], rule_burst_wrong[q]);
    printf("\n");
    if (g_demap)
        printf("  demapper, tones that disagree with a pin removed: decodes that came out as the frame sent %ld "
               "(not converged %ld); the rule built takes %ld of them and %ld others; bursts it would add %ld "
               "(wrong %ld); %.2f ms a decode (%ld); without pins it reproduced mfsk_demod on every read but %ld\n",
               dm_right, dm_right_unconv, dm_taken_right, dm_taken_other, dm_burst, dm_burst_wrong,
               n_dm ? 1000.0 * t_dm / n_dm : 0.0, n_dm, g_demap_mismatch);
    fflush(stdout);
    if (ch) chanutil_close(ch);
    return 0;
}

static int floor_noise(int trials, unsigned long long seed)
{
    bench_rng rng;
    bench_rng_seed(&rng, seed);
    static fl_reads_t r;
    long frames = 0, reads = 0, tries = 0, conv = 0, acc = 0, crc = 0, pins_crc = 0, nsec = 0;
    long frames_stock = 0, frames_kb = 0;
    for (int t = 0; t < trials; t++) {
        world_t w;
        random_call(&rng, w.me);
        random_call(&rng, w.peer);
        w.sid = (uint8_t)(((int)(bench_rng_uniform(&rng) * 63) + 1) << 1);
        w.seed = (uint16_t)(1 + bench_rng_uniform(&rng) * 65534.0);
        arq_kb_hyp_t hs[8];
        int nw = wrong_hyps(ARQ_KB_NONE, &w, hs);
        modem_kb_hyp_t all[8];
        int na = 0;
        for (int j = 0; j < nw; j++) na += fl_hyp(&hs[j], &all[na]);
        int16_t *buf;
        int ntot;
        if (t & 1) {
            /* noise alone, the length of a burst and its margins */
            ntot = (int)(18.0 * FS);
            buf = malloc(sizeof(int16_t) * (size_t)ntot);
            for (int i = 0; i < ntot; i++) buf[i] = (int16_t)lrint(1000.0 * bench_rng_gauss(&rng));
        } else {
            uint8_t f[FL_FB];
            arq_kb_in_t in;
            fl_frame(ARQ_KB_ACCEPT, &w, &rng, f, &in);
            double snr;
            ntot = fl_burst(f, CHAN_AWGN, NULL, -6.0, &rng, 0.0, 1.0, &buf, &snr);
        }
        nsec += ntot / (int)FS;
        int p = (t / 2) % ((na + 1) / 2);
        void *rx = fbe->open(MERCURY_MODE_MFSK);
        fbe->set_crc_seed(rx, w.seed, 1);
        fbe->kb_set(rx, &all[2 * p], 2 * p + 1 < na ? 2 : 1);
        memset(&r, 0, sizeof(r));
        modem_mfsk_set_read_tap(rx, fl_tap, &r);
        uint8_t o[FL_FB];
        int tag;
        int nf = fl_run_rx(rx, buf, ntot, o, &tag);
        frames += nf;
        if (nf) {
            /* a frame out of nothing: say whose decode it was */
            int stock_pass = 0;
            for (int k = 0; k < r.n; k++) stock_pass |= r.pass[k];
            if (tag) frames_kb += nf; else frames_stock += nf;
            fprintf(stderr, "floornoise trial %d (%s): %d frame(s), %s, first bytes %02x %02x %02x %02x\n", t,
                    (t & 1) ? "noise" : "payload faded out", nf,
                    tag ? "known bits" : stock_pass ? "the stock decode" : "?", o[0], o[1], o[2], o[3]);
        }
        free(buf);
        reads += r.n;
        for (int k = 0; k < r.n; k++)
            for (int j = 0; j < na; j++) {
                modem_mfsk_kb_result_t res;
                tries++;
                acc += modem_mfsk_kb_decode(rx, r.llr[k], &all[j], o, &res);
                conv += res.converged && res.pins_held;
                crc += res.crc_ok;
                pins_crc += res.pins_held && res.crc_ok;
            }
        fbe->close(rx);
    }
    printf("floornoise trials %d seed %llu (%ld s) | frames delivered %ld (stock %ld, known bits %ld) | reads %ld, "
           "decodes under every hypothesis %ld: converged with their pins %ld, accepted %ld (CRC alone would %ld, "
           "pins+CRC %ld)\n",
           trials, seed, nsec, frames, frames_stock, frames_kb, reads, tries, conv, acc, crc, pins_crc);
    fflush(stdout);
    return 0;
}


/* ======================================================================
 * The decode chain
 * ====================================================================== */
static int cmp_double(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

static double cpu_thread_s(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
    return (double)ts.tv_sec + 1e-9 * (double)ts.tv_nsec;
}

/* the CRC rule of freedv_redecode_known / freedv_redecode_osd, for the
 * controls that call the chain on soft bits of their own */
typedef struct { uint16_t seed; int accept_plain; } crc_rule_t;
static int rule_crc(void *u, const uint8_t *cw, int cls)
{
    const crc_rule_t *r = u;
    uint8_t p[16];
    freedv_pack(p, (unsigned char *)cw, 128);
    uint16_t sent = (uint16_t)(p[14] << 8 | p[15]), calc = freedv_gen_crc16(p, 14);
    if (cls == 2) return r->seed && (uint16_t)(calc ^ r->seed) == sent;
    if (cls == 1) return (!r->seed || r->accept_plain) && calc == sent;
    return 0;
}

/* One burst of frame f into buf (lead of noise, the burst, 1 s of tail):
 * the same as deliver() builds it. */
static void render_burst(struct freedv *tx, bench_rng *rng, chanutil_t *ch, double x, const uint8_t *f, short *burst,
                         short *buf, int lead, int ntot, double *snr_out)
{
    int n = bench_make_burst(tx, burst, (uint8_t *)f);
    double ps = 0.0, pk = 0.0;
    for (int i = 0; i < n; i++) {
        ps += (double)burst[i] * burst[i];
        if (fabs((double)burst[i]) > pk) pk = fabs((double)burst[i]);
    }
    ps /= n;
    double gn = HEADROOM_PEAK / pk;
    for (int i = 0; i < n; i++) burst[i] = (short)lrint(burst[i] * gn);
    ps *= gn * gn;
    double snr = x;
    if (ch) {
        float m = 0.0f;
        chanutil_run(ch, (int16_t *)burst, n, &m);
        snr = m;
    }
    *snr_out = snr;
    double sigma = sqrt(ps / (pow(10.0, snr / 10.0) * (3000.0 / (FS / 2.0))));
    for (int i = 0; i < ntot; i++) {
        double s = 0.0;
        int bi = i - lead;
        if (bi >= 0 && bi < n) s = burst[bi];
        if (!ch || bi < 0 || bi >= n) s += sigma * bench_rng_gauss(rng);
        else (void)bench_rng_gauss(rng);
        if (s > 32767.0) s = 32767.0;
        if (s < -32768.0) s = -32768.0;
        buf[i] = (short)lrint(s);
    }
}

typedef struct {
    long right, wrong;          /* bursts delivered right / frames accepted that are not the one sent */
    long checks;                /* CRC checks */
    double cpu;                 /* CPU seconds on failed packets */
    long calls;                 /* decodes tried */
} var_t;

static long osd_checks(struct freedv *f)
{
    long c;
    freedv_get_osd_counts(f, NULL, NULL, NULL, &c, NULL, NULL);
    return c;
}

static int chain_bench(const char *chan_name, double x, int trials, unsigned long long seed, int ty, bool wrongseed)
{
    int chan = chanutil_preset_from_name(chan_name);
    if (chan < 0) { fprintf(stderr, "bad channel %s\n", chan_name); return 1; }
    bench_rng rng;
    bench_rng_seed(&rng, seed);
    struct freedv *tx = freedv_open(FREEDV_MODE_DATAC16), *r_kb = freedv_open(FREEDV_MODE_DATAC16),
                  *r_ch = freedv_open(FREEDV_MODE_DATAC16);
    freedv_set_frames_per_burst(tx, 1);
    freedv_set_frames_per_burst(r_kb, 1);
    freedv_set_frames_per_burst(r_ch, 1);
    freedv_set_known_bits(r_kb, 1);
    freedv_set_known_bits(r_ch, 1);
    freedv_set_osd(r_ch, 1);
    freedv_set_osd_gate(r_ch, osd_gate_env());   /* KB_OSD_GATE=1: the chain's OSD gate */
    freedv_set_osd_margin(r_ch, osd_margin_env());   /* KB_OSD_MARGIN=x: the margin rule */
    if (!freedv_get_osd(r_ch)) { fprintf(stderr, "the chain is not available\n"); return 1; }
    decode_chain_t *dc = decode_chain_new(&L, NULL);   /* for the controls: soft bits of our own */
    decode_chain_set_osd_gate(dc, osd_gate_env() ? DCHAIN_OSD_GATE(decode_chain_checks(dc)) : 0);
    decode_chain_set_osd_margin(dc, osd_margin_env());
    if (getenv("KB_DUMP") && !g_dump) {
        g_dump = fopen(getenv("KB_DUMP"), "a");
        if (g_dump) fprintf(g_dump, "# chan x type trial garbage raw_errors hyp(-1 none) true npinned nconflict sconflict spinned mean_abs_llr bp_unsat bp_iters hit_bp hit_osd accepted right ms\n");
    }
    int nburst = freedv_get_n_tx_preamble_modem_samples(tx) + freedv_get_n_tx_modem_samples(tx) +
                 freedv_get_n_tx_postamble_modem_samples(tx);
    int lead = (int)(0.4 * FS), tail = 8000, ntot = lead + nburst + tail;
    short *burst = malloc(sizeof(short) * (size_t)(nburst + 4)), *buf = malloc(sizeof(short) * (size_t)ntot);
    chanutil_t *ch = chan != CHAN_AWGN ? chanutil_open(chan, (float)x, (unsigned)(1234u + seed)) : NULL;

    long n_acq = 0, n_stock = 0, n_failed = 0, n_garbage = 0, n_status_mismatch = 0, n_off_mismatch = 0;
    var_t kb = {0}, kc = {0}, o0 = {0}, full = {0};
    long kb_conv_checks = 0;                 /* known bits alone: decodes that reached the CRC */
    long full_hit_hyp = 0, only_osd0 = 0, only_chain_hyp = 0;
    long ctl_wrong_hyp_tried = 0, ctl_wrong_hyp_acc = 0, ctl_wrong_hyp_checks = 0;
    long ctl_rand_tried = 0, ctl_rand_acc = 0, ctl_rand_checks = 0, ctl_rand_hyp_tried = 0, ctl_rand_hyp_acc = 0,
         ctl_rand_hyp_checks = 0;
    long real_failed = 0, real_kb = 0, real_kc = 0, real_o0 = 0, real_full = 0;   /* real failed packets recovered right */
    double cpu_kb = 0, cpu_kc = 0, cpu_o0 = 0, cpu_full = 0;
    long n_cpu = 0;
    /* per failed packet, for the distribution (min, median, p95, max) */
    double *dist_kb = malloc(sizeof(double) * (size_t)(trials * 4 + 16));
    double *dist_full = malloc(sizeof(double) * (size_t)(trials * 4 + 16));
    double snr_sum = 0.0;
    bench_rng ctl;
    bench_rng_seed(&ctl, seed ^ 0xC0FFEEULL);

    for (int t = 0; t < trials; t++) {
        world_t w;
        random_call(&rng, w.me);
        random_call(&rng, w.peer);
        w.sid = (uint8_t)(((int)(bench_rng_uniform(&rng) * 63) + 1) << 1);
        w.seed = (uint16_t)(1 + bench_rng_uniform(&rng) * 65534.0);
        uint8_t f[NB];
        arq_kb_in_t in;
        int cls = make_frame(ty, &w, &rng, f, &in);
        uint16_t rx_seed = in.seeded ? w.seed : 0;
        if (wrongseed) {
            uint16_t other = (uint16_t)(w.seed ^ (1 + (int)(bench_rng_uniform(&rng) * 65534.0)));
            if (cls == ARQ_KB_CRC_SEEDED) {
                uint16_t crc = freedv_gen_crc16(f, 14) ^ other;
                f[14] = (uint8_t)(crc >> 8);
                f[15] = (uint8_t)crc;
            }
            if (!rx_seed) rx_seed = w.seed;
        }
        freedv_set_crc_seed(r_kb, rx_seed, 1);
        freedv_set_crc_seed(r_ch, rx_seed, 1);
        crc_rule_t rule = { rx_seed, 1 };
        arq_kb_set_t set;
        arq_kb_predict(&in, &set);
        double snr;
        render_burst(tx, &rng, ch, x, f, burst, buf, lead, ntot, &snr);
        snr_sum += snr;

        freedv_set_sync(r_kb, FREEDV_SYNC_UNSYNC);
        freedv_set_sync(r_ch, FREEDV_SYNC_UNSYNC);
        int pos = 0, got = 0, acq = 0;
        int d_kb = 0, d_kc = 0, d_o0 = 0, d_full = 0;
        uint8_t out[64], out2[64], out3[64];
        while (pos < ntot) {
            int nin = freedv_nin(r_ch);
            if (nin != freedv_nin(r_kb)) n_off_mismatch++;
            if (pos + nin > ntot) break;
            int nb = (int)freedv_rawdatarx(r_ch, out, buf + pos);
            int nb2 = (int)freedv_rawdatarx(r_kb, out2, buf + pos);
            pos += nin;
            if (freedv_get_rx_status(r_ch) != freedv_get_rx_status(r_kb) || nb != nb2) n_status_mismatch++;
            if (freedv_get_rx_status(r_ch) & FREEDV_RX_SYNC && !(freedv_get_rx_status(r_ch) & FREEDV_RX_TRIAL_SYNC)) acq = 1;
            if (nb > 0) {
                if (!memcmp(out, f, NB) && !wrongseed) got = 1;
                continue;
            }
            if (!freedv_failed_available(r_ch)) continue;
            n_failed++;
            float llr[640];
            if (freedv_get_failed_llrs(r_ch, llr, 640) != 640) { fprintf(stderr, "no LLRs\n"); exit(1); }
            unsigned char bits[128];
            int cw[640], raw = 0;
            freedv_unpack(bits, f, 128);
            ldpc_encode_frame(&L, cw, bits);
            for (int i = 0; i < 640; i++) raw += (llr[i] < 0.0f) != (cw[i] != 0);
            bool garbage = raw > 0.35 * 640;
            n_garbage += garbage;
            real_failed += !garbage;

            /* kb: today's known bits */
            int r_kbd = 0;
            double t0 = cpu_thread_s();
            for (int k = 0; k < set.n && !r_kbd; k++) {
                int c = freedv_redecode_known(r_kb, set.h[k].value, set.h[k].mask, 14, set.h[k].crc_class, out);
                kb.calls++;
                if (c) {
                    if (!wrongseed && !memcmp(out, f, NB)) r_kbd = 1; else kb.wrong++;
                }
            }
            double c_kb = cpu_thread_s() - t0;
            for (int k = 0; k < set.n; k++) {            /* the CRC checks it made: decodes that reached it */
                uint8_t o[64];
                dflags_t df;
                (void)redecode_d(llr, &set.h[k], rx_seed, o, &df);
                kb_conv_checks += df.cw && df.pins;
                if (r_kbd && !memcmp(o, f, NB)) break;
            }

            /* kb+chain: the hypotheses through the chain */
            int r_kcd = 0;
            long ck0 = osd_checks(r_ch);
            t0 = cpu_thread_s();
            for (int k = 0; k < set.n && !r_kcd; k++) {
                int c = freedv_redecode_known(r_ch, set.h[k].value, set.h[k].mask, 14, set.h[k].crc_class, out);
                kc.calls++;
                if (c) {
                    if (!wrongseed && !memcmp(out, f, NB)) r_kcd = 1; else kc.wrong++;
                }
            }
            double c_kc = cpu_thread_s() - t0;
            long ck_kc = osd_checks(r_ch) - ck0;
            kc.checks += ck_kc;

            /* osd0: nothing known */
            int r_o0 = 0;
            ck0 = osd_checks(r_ch);
            t0 = cpu_thread_s();
            int c0 = freedv_redecode_osd(r_ch, out3);
            double c_o0 = cpu_thread_s() - t0;
            o0.calls++;
            long ck_o0 = osd_checks(r_ch) - ck0;
            o0.checks += ck_o0;
            if (c0) {
                if (!wrongseed && !memcmp(out3, f, NB)) r_o0 = 1; else o0.wrong++;
            }

            /* full: what the modem does: hypotheses, then osd0 if none took it */
            int r_fd = r_kcd || r_o0;
            double c_full = c_kc + (r_kcd ? 0.0 : c_o0);
            full.checks += ck_kc + (r_kcd ? 0 : ck_o0);

            kb.cpu += c_kb; kc.cpu += c_kc; o0.cpu += c_o0; full.cpu += c_full;
            cpu_kb += c_kb; cpu_kc += c_kc; cpu_o0 += c_o0; cpu_full += c_full;
            if (n_cpu < trials * 4 + 16) { dist_kb[n_cpu] = c_kb; dist_full[n_cpu] = c_full; }
            n_cpu++;
            d_kb |= r_kbd; d_kc |= r_kcd; d_o0 |= r_o0; d_full |= r_fd;
            if (!garbage) { real_kb += r_kbd; real_kc += r_kcd; real_o0 += r_o0; real_full += r_fd; }
            full_hit_hyp += r_kcd;
            only_osd0 += !r_kcd && r_o0;
            only_chain_hyp += r_kcd && !r_o0;

            /* KB_DUMP=file: per hypothesis, the signals a criterion for running OSD could use */
            if (g_dump) {
                arq_kb_hyp_t wh[8];
                int nw = wrong_hyps(ty, &w, wh);   /* k >= 10: the controls' wrong hypotheses */
                for (int k = -1; k < 10 + nw; k++) {
                    if (k >= set.n && k < 10) { k = 9; continue; }
                    const arq_kb_hyp_t *h = k >= 10 ? &wh[k - 10] : k >= 0 ? &set.h[k] : NULL;
                    int npin = 0, nconf = 0, truth = h != NULL;
                    double sconf = 0.0, spin = 0.0;
                    for (int i = 0; h && i < 112; i++) {
                        int sh = 7 - (i % 8);
                        if (!((h->mask[i / 8] >> sh) & 1)) continue;
                        int b = (h->value[i / 8] >> sh) & 1;
                        npin++;
                        spin += fabsf(llr[i]);
                        if ((llr[i] < 0.0f) != (b != 0)) { nconf++; sconf += fabsf(llr[i]); }
                        if (b != ((f[i / 8] >> sh) & 1)) truth = 0;
                    }
                    int cl[2], ncl = 0;
                    if (h) cl[ncl++] = h->crc_class;
                    else { if (rx_seed) cl[ncl++] = 2; cl[ncl++] = 1; }
                    decode_chain_stats_t st;
                    uint8_t cwo[768], by[NB];
                    double td = cpu_thread_s();
                    int rc = decode_chain_run(dc, llr, h ? h->value : NULL, h ? h->mask : NULL, h ? 14 : 0, cl, ncl,
                                              rule_crc, &rule, cwo, &st);
                    td = cpu_thread_s() - td;
                    int right = 0;
                    if (rc) {
                        memset(by, 0, sizeof(by));
                        for (int i = 0; i < NB * 8; i++) by[i / 8] |= (uint8_t)((cwo[i] & 1) << (7 - i % 8));
                        right = !wrongseed && !memcmp(by, f, NB);
                    }
                    double sall = 0.0;
                    for (int i = 0; i < 640; i++) sall += fabsf(llr[i]);
                    fprintf(g_dump, "%s %.2f %s %d %d %d %d %d %d %d %.3f %.3f %.3f %d %ld %ld %ld %d %d %.4f\n", chan_name, x,
                            arq_kb_type_name(ty), t, (int)garbage, raw, k, truth, npin, nconf, sconf, spin, sall / 640.0,
                            st.bp_unsat, st.bp_iters, st.hit_bp, st.hit_osd, rc != 0, right, 1e3 * td);
                }
            }

            /* controls: every wrong hypothesis through the chain */
            arq_kb_hyp_t hs[8];
            int nh = wrong_hyps(ty, &w, hs);
            for (int k = 0; k < nh; k++) {
                ck0 = osd_checks(r_ch);
                int c = freedv_redecode_known(r_ch, hs[k].value, hs[k].mask, 14, hs[k].crc_class, out);
                ctl_wrong_hyp_tried++;
                ctl_wrong_hyp_acc += c != 0;
                ctl_wrong_hyp_checks += osd_checks(r_ch) - ck0;
            }
            /* controls: the frame's magnitudes with random signs: no codeword underneath */
            {
                for (int rep = 0; rep < 4; rep++) {
                    float g[640];
                    for (int i = 0; i < 640; i++) g[i] = (bench_rng_uniform(&ctl) < 0.5 ? -1.0f : 1.0f) * fabsf(llr[i]);
                    decode_chain_stats_t st;
                    uint8_t cwo[768];
                    int cl[2], ncl = 0;
                    if (rx_seed) cl[ncl++] = 2;
                    cl[ncl++] = 1;
                    ctl_rand_tried++;
                    ctl_rand_acc += decode_chain_run(dc, g, NULL, NULL, 0, cl, ncl, rule_crc, &rule, cwo, &st) != 0;
                    ctl_rand_checks += st.crc_checks;
                    for (int k = 0; k < set.n; k++) {
                        int cl1 = set.h[k].crc_class;
                        ctl_rand_hyp_tried++;
                        ctl_rand_hyp_acc += decode_chain_run(dc, g, set.h[k].value, set.h[k].mask, 14, &cl1, 1, rule_crc,
                                                             &rule, cwo, &st) != 0;
                        ctl_rand_hyp_checks += st.crc_checks;
                    }
                }
            }
        }
        n_acq += acq;
        n_stock += got;
        kb.right += got || d_kb;
        kc.right += got || d_kc;
        o0.right += got || d_o0;
        full.right += got || d_full;
    }
    long calls, it, runs, checks, hbp, hosd;
    freedv_get_osd_counts(r_ch, &calls, &it, &runs, &checks, &hbp, &hosd);
    printf("chain chan %s x %.2f type %s%s seed %llu trials %d meanSNR3k %.2f | acquired %ld  stock %ld (%.1f%%)  "
           "failed packets %ld (garbage %ld, real %ld)  receivers disagree %ld/%ld\n",
           chan_name, x, arq_kb_type_name(ty), wrongseed ? " wrongseed" : "", seed, trials, snr_sum / trials, n_acq, n_stock,
           100.0 * n_stock / trials, n_failed, n_garbage, real_failed, n_status_mismatch, n_off_mismatch);
    printf("  delivered bursts (stock + recovered): kb %ld (%.1f%%)  kb+chain %ld (%.1f%%)  osd0 %ld (%.1f%%)  full %ld (%.1f%%) | "
           "real failed packets recovered: kb %ld  kb+chain %ld  osd0 %ld  full %ld | by the chain: from hypotheses %ld, "
           "only from osd0 %ld, hypotheses but not osd0 %ld\n",
           kb.right, 100.0 * kb.right / trials, kc.right, 100.0 * kc.right / trials, o0.right, 100.0 * o0.right / trials,
           full.right, 100.0 * full.right / trials, real_kb, real_kc, real_o0, real_full, full_hit_hyp, only_osd0, only_chain_hyp);
    printf("  wrong frames accepted: kb %ld  kb+chain %ld  osd0 %ld | CRC checks: kb %ld  kb+chain %ld  osd0 %ld  full %ld | "
           "the chain receiver: %ld calls, %ld BP iterations, %ld OSD runs, delivered from BP %ld, from OSD %ld\n",
           kb.wrong, kc.wrong, o0.wrong, kb_conv_checks, kc.checks, o0.checks, full.checks, calls, it, runs, hbp, hosd);
    printf("  CPU ms per failed packet (all %ld): kb %.2f  kb+chain %.2f  osd0 %.2f  full %.2f | per hypothesis tried: kb %.2f (%ld)  "
           "chain %.2f (%ld) | per osd0 %.2f\n",
           n_cpu, n_cpu ? 1e3 * cpu_kb / n_cpu : 0.0, n_cpu ? 1e3 * cpu_kc / n_cpu : 0.0, n_cpu ? 1e3 * cpu_o0 / n_cpu : 0.0,
           n_cpu ? 1e3 * cpu_full / n_cpu : 0.0, kb.calls ? 1e3 * kb.cpu / kb.calls : 0.0, kb.calls,
           kc.calls ? 1e3 * kc.cpu / kc.calls : 0.0, kc.calls, o0.calls ? 1e3 * o0.cpu / o0.calls : 0.0);
    {
        long nd = n_cpu < trials * 4 + 16 ? n_cpu : trials * 4 + 16;
        if (nd > 0) {
            qsort(dist_kb, (size_t)nd, sizeof(double), cmp_double);
            qsort(dist_full, (size_t)nd, sizeof(double), cmp_double);
            printf("  CPU ms per failed packet, distribution over %ld: known bits min %.2f median %.2f p95 %.2f max %.2f | "
                   "full chain min %.2f median %.2f p95 %.2f max %.2f\n",
                   nd, 1e3 * dist_kb[0], 1e3 * dist_kb[nd / 2], 1e3 * dist_kb[(nd * 95) / 100], 1e3 * dist_kb[nd - 1],
                   1e3 * dist_full[0], 1e3 * dist_full[nd / 2], 1e3 * dist_full[(nd * 95) / 100], 1e3 * dist_full[nd - 1]);
        }
        free(dist_kb);
        free(dist_full);
    }
    printf("  controls: wrong hypotheses through the chain: %ld decodes, %ld CRC checks, accepted %ld | magnitudes with random signs: "
           "no hypothesis %ld decodes, %ld CRC checks, accepted %ld; the right hypothesis %ld decodes, %ld CRC checks, accepted %ld\n",
           ctl_wrong_hyp_tried, ctl_wrong_hyp_checks, ctl_wrong_hyp_acc, ctl_rand_tried, ctl_rand_checks, ctl_rand_acc,
           ctl_rand_hyp_tried, ctl_rand_hyp_checks, ctl_rand_hyp_acc);
    fflush(stdout);
    if (ch) chanutil_close(ch);
    decode_chain_free(dc);
    free(burst); free(buf);
    freedv_close(tx); freedv_close(r_kb); freedv_close(r_ch);
    return 0;
}


static int chain_noise(int trials, unsigned long long seed)
{
    bench_rng rng;
    bench_rng_seed(&rng, seed);
    struct freedv *tx = freedv_open(FREEDV_MODE_DATAC16), *rx = freedv_open(FREEDV_MODE_DATAC16);
    freedv_set_frames_per_burst(rx, 1);
    freedv_set_known_bits(rx, 1);
    freedv_set_osd(rx, 1);
    freedv_set_osd_gate(rx, osd_gate_env());
    int nburst = freedv_get_n_tx_preamble_modem_samples(tx) + freedv_get_n_tx_modem_samples(tx) +
                 freedv_get_n_tx_postamble_modem_samples(tx);
    int ntot = (int)(0.4 * FS) + nburst + 8000;
    short *buf = malloc(sizeof(short) * (size_t)ntot);
    long n_sync = 0, n_failed = 0, n_stock = 0, tried = 0, acc = 0;
    for (int t = 0; t < trials; t++) {
        world_t w;
        random_call(&rng, w.me);
        random_call(&rng, w.peer);
        w.sid = (uint8_t)(((int)(bench_rng_uniform(&rng) * 63) + 1) << 1);
        w.seed = (uint16_t)(1 + bench_rng_uniform(&rng) * 65534.0);
        freedv_set_crc_seed(rx, w.seed, 1);
        for (int i = 0; i < ntot; i++) {
            double s = 1000.0 * bench_rng_gauss(&rng);
            buf[i] = (short)lrint(s > 32767.0 ? 32767.0 : s < -32768.0 ? -32768.0 : s);
        }
        freedv_set_sync(rx, FREEDV_SYNC_UNSYNC);
        int pos = 0, sync = 0;
        uint8_t out[64];
        while (pos < ntot) {
            int nin = freedv_nin(rx);
            if (pos + nin > ntot) break;
            int nb = (int)freedv_rawdatarx(rx, out, buf + pos);
            pos += nin;
            if (freedv_get_rx_status(rx) & FREEDV_RX_SYNC && !(freedv_get_rx_status(rx) & FREEDV_RX_TRIAL_SYNC)) sync = 1;
            if (nb > 0) n_stock++;
            if (!freedv_failed_available(rx)) continue;
            n_failed++;
            arq_kb_hyp_t hs[8];
            int nh = wrong_hyps(ARQ_KB_NONE, &w, hs);
            for (int k = 0; k < nh; k++) {
                tried++;
                acc += freedv_redecode_known(rx, hs[k].value, hs[k].mask, 14, hs[k].crc_class, out) != 0;
            }
            tried++;
            acc += freedv_redecode_osd(rx, out) != 0;
        }
        n_sync += sync;
    }
    long calls, it, runs, checks;
    freedv_get_osd_counts(rx, &calls, &it, &runs, &checks, NULL, NULL);
    printf("chainnoise trials %d seed %llu | windows with full sync %ld  packets completed and failed %ld  stock accepted %ld | "
           "chain decodes %ld (CRC checks %ld, OSD runs %ld) accepted %ld\n",
           trials, seed, n_sync, n_failed, n_stock, tried, checks, runs, acc);
    free(buf);
    freedv_close(tx); freedv_close(rx);
    return 0;
}

/* ---- false accepts at the decoder's input (kb_bench fa) ---- */
#define FA_BINS 140
#define FA_BIN_W 0.005
typedef struct {
    crc_rule_t rule;
    const float *llr;      /* the 640 soft bits as received (no pins) */
    double sumabs;
    long *tested;          /* histogram of every word offered */
    int last_bin;
} fa_crc_t;

/* The word's soft distance from what was received, then the CRC rule.  The
 * 640 sent bits are the 128 data bits and the 512 parity bits of the 768. */
static int fa_crc(void *u, const uint8_t *cw, int cls)
{
    fa_crc_t *x = u;
    double d = 0.0;
    for (int i = 0; i < 640; i++) {
        int b = cw[i < 128 ? i : i + 128] & 1;
        if ((x->llr[i] < 0.0f) != (b != 0)) d += fabsf(x->llr[i]);
    }
    int bin = x->sumabs > 0.0 ? (int)(d / x->sumabs / FA_BIN_W) : 0;
    if (bin >= FA_BINS) bin = FA_BINS - 1;
    x->last_bin = bin;
    x->tested[bin]++;
    return rule_crc(&x->rule, cw, cls);
}

static void fa_hist(const char *pop, int gate, bool nodisc, float margin, const char *kind, const long *h)
{
    printf("HIST %s gate %d nodisc %d margin %.3f %s", pop, gate, nodisc ? 1 : 0, margin, kind);
    for (int i = 0; i < FA_BINS; i++)
        if (h[i]) printf(" %d:%ld", i, h[i]);
    printf("\n");
}

static int false_accept(const char *pop, long trials, unsigned long long seed, bool nodisc)
{
    enum { P_NOISE, P_OTHER, P_CLEAN, P_OWN };
    int p = !strcmp(pop, "noise") ? P_NOISE : !strcmp(pop, "other") ? P_OTHER : !strcmp(pop, "clean") ? P_CLEAN
            : !strcmp(pop, "own") ? P_OWN : -1;
    if (p < 0) { fprintf(stderr, "bad population %s\n", pop); return 1; }
    static const int types[6] = { ARQ_KB_CALL, ARQ_KB_ACCEPT, ARQ_KB_STATUS, ARQ_KB_REQ, ARQ_KB_POLL, ARQ_KB_DISCONNECT };
    static const int seeded_types[3] = { ARQ_KB_STATUS, ARQ_KB_REQ, ARQ_KB_POLL };
    bench_rng rng;
    bench_rng_seed(&rng, seed);
    decode_chain_t *dc = decode_chain_new(&L, NULL);
    if (!dc) { fprintf(stderr, "the chain is not available\n"); return 1; }
    int gate = osd_gate_env();
    decode_chain_set_osd_gate(dc, gate ? DCHAIN_OSD_GATE(decode_chain_checks(dc)) : 0);
    float margin = osd_margin_env();
    decode_chain_set_osd_margin(dc, margin);

    long n_failed = 0, n_stock = 0, n_stock_wrong = 0, n_right = 0, n_wrong = 0, wrong_hyp = 0, wrong_osd0 = 0;
    long decodes = 0, checks = 0, osd_runs = 0, gated = 0, hyps_held = 0;
    long failed_by[NTYPES] = {0}, wrong_by[NTYPES] = {0};
    static long h_tested[FA_BINS], h_right[FA_BINS], h_wrong[FA_BINS];
    /* the margin: how much further from the input the list's second word is
     * than its first, over the sum of the 640 magnitudes, in steps of 0.002.
     * m_runs: every OSD run, by its margin and by the CRC classes its first
     * word was offered to (1 or 2); m_right, m_wrong: the frames accepted
     * from the list's first word.  Accepted elsewhere: the sum-product's own
     * word (bp), a later word of the list (rank). */
    static long m_runs1[FA_BINS], m_runs2[FA_BINS], m_right[FA_BINS], m_wrong[FA_BINS];
    long right_bp = 0, right_rank = 0, wrong_bp = 0, wrong_rank = 0, bp_words = 0;
    double t0 = cpu_thread_s();
    for (long t = 0; t < trials; t++) {
        /* the receiving station and the state it is in */
        world_t w;
        random_call(&rng, w.me);
        random_call(&rng, w.peer);
        w.sid = (uint8_t)(((int)(bench_rng_uniform(&rng) * 63) + 1) << 1);
        w.seed = (uint16_t)(1 + bench_rng_uniform(&rng) * 65534.0);
        int expects = types[(int)(bench_rng_uniform(&rng) * 6)];
        uint8_t f[NB];
        arq_kb_in_t in;
        (void)make_frame(expects, &w, &rng, f, &in);       /* for the state; the frame is not sent */
        arq_kb_set_t set;
        arq_kb_predict(&in, &set);
        if (nodisc) {
            int n = 0;
            for (int k = 0; k < set.n; k++)
                if (set.h[k].type != ARQ_KB_DISCONNECT) set.h[n++] = set.h[k];
            set.n = n;
        }
        crc_rule_t rule = { in.seeded ? w.seed : 0, 1 };

        /* what arrives */
        float llr[640];
        bool have_frame = p != P_NOISE;
        double ebn0 = 8.0;
        if (!have_frame) {
            double sd = (1.5 + 4.5 * bench_rng_uniform(&rng)) / 0.7978845608;   /* E|N(0,sd)| = 0.798 sd */
            for (int i = 0; i < 640; i++) llr[i] = (float)(sd * bench_rng_gauss(&rng));
        } else {
            world_t o;
            random_call(&rng, o.me);
            random_call(&rng, o.peer);
            o.sid = (uint8_t)(((int)(bench_rng_uniform(&rng) * 63) + 1) << 1);
            do o.seed = (uint16_t)(1 + bench_rng_uniform(&rng) * 65534.0); while (o.seed == w.seed);
            int ty = p == P_CLEAN ? seeded_types[(int)(bench_rng_uniform(&rng) * 3)]
                                  : types[(int)(bench_rng_uniform(&rng) * 6)];
            arq_kb_in_t in2;
            if (p != P_OWN) (void)make_frame(ty, &o, &rng, f, &in2);   /* own: f is already the frame expected */
            unsigned char bits[NB * 8];
            int cw[768];
            freedv_unpack(bits, f, NB * 8);
            ldpc_encode_frame(&L, cw, bits);
            ebn0 = p == P_CLEAN ? 8.0 : -4.0 + 6.0 * bench_rng_uniform(&rng);
            double sig = sqrt(1.0 / (2.0 * (128.0 / 640.0) * pow(10.0, ebn0 / 10.0)));
            for (int i = 0; i < 640; i++) {
                double y = (cw[i] ? -1.0 : 1.0) + sig * bench_rng_gauss(&rng);
                llr[i] = (float)(2.0 * y / (sig * sig));
            }
        }

        fa_crc_t fx = { rule, llr, 0.0, h_tested, 0 };
        for (int i = 0; i < 640; i++) fx.sumabs += fabsf(llr[i]);

        /* the stock decode: the hard decisions and the CRC, as the receiver judges them */
        uint8_t cwo[768], by[NB];
        {
            float l2[640];
            memcpy(l2, llr, sizeof(l2));
            int pcc = 0, it = 0;
            ldpc_decode_frame(&L, &pcc, &it, cwo, l2);
            if (rule_crc(&rule, cwo, 2) || rule_crc(&rule, cwo, 1)) {
                freedv_pack(by, cwo, NB * 8);
                n_stock++;
                if (!have_frame || memcmp(by, f, NB)) {
                    n_stock_wrong++;
                    printf("WRONG stock pop %s seed %llu trial %ld\n", pop, seed, t);
                }
                continue;
            }
        }

        /* a failed frame: the hypotheses in order, then nothing known (modem.c, known_bits_try) */
        n_failed++;
        failed_by[expects]++;
        hyps_held += set.n;
        int rc = 0, src = -1, mbin = 0;
        decode_chain_stats_t st;
#define FA_NOTE(ncls)                                                                             \
    do {                                                                                          \
        decodes++; checks += st.crc_checks; osd_runs += st.osd_runs; gated += st.osd_gated;       \
        bp_words += st.bp_codeword;                                                               \
        if (st.osd_runs) {                                                                        \
            double m = st.osd_n >= 2 ? (st.osd_metric[1] - st.osd_metric[0]) / fx.sumabs : 1.0;   \
            mbin = (int)(m / 0.002);                                                              \
            if (mbin >= FA_BINS) mbin = FA_BINS - 1;                                              \
            if (mbin < 0) mbin = 0;                                                               \
            ((ncls) == 2 ? m_runs2 : m_runs1)[mbin]++;                                            \
        }                                                                                         \
    } while (0)
        for (int k = 0; k < set.n && !rc; k++) {
            int cls = set.h[k].crc_class;
            rc = decode_chain_run(dc, llr, set.h[k].value, set.h[k].mask, ARQ_KB_BYTES, &cls, 1, fa_crc, &fx, cwo, &st);
            FA_NOTE(1);
            if (rc) src = set.h[k].type;
        }
        if (!rc) {
            int cl[2], ncl = 0;
            if (rule.seed) cl[ncl++] = 2;
            cl[ncl++] = 1;
            rc = decode_chain_run(dc, llr, NULL, NULL, 0, cl, ncl, fa_crc, &fx, cwo, &st);
            FA_NOTE(ncl);
            if (rc) src = 0;
        }
#undef FA_NOTE
        if (!rc) continue;
        freedv_pack(by, cwo, NB * 8);
        if (have_frame && !memcmp(by, f, NB)) {   /* the frame as sent: ours, or another station's plain one */
            n_right++;
            h_right[fx.last_bin]++;
            if (st.hit_bp) right_bp++;
            else if (st.hit_rank[0]) m_right[mbin]++;
            else right_rank++;
            continue;
        }
        n_wrong++;
        h_wrong[fx.last_bin]++;
        if (st.hit_bp) wrong_bp++;
        else if (st.hit_rank[0]) m_wrong[mbin]++;
        else wrong_rank++;
        wrong_by[expects]++;
        if (src) wrong_hyp++; else wrong_osd0++;
        printf("WRONG chain pop %s seed %llu trial %ld state-expects %s by %s class %d from %s distance %.3f margin %.3f ebn0 %.1f "
               "bytes ", pop, seed, t, arq_kb_type_name(expects), src ? arq_kb_type_name(src) : "osd0", rc,
               st.hit_bp ? "bp" : st.hit_rank[0] ? "list1" : "list2+", (fx.last_bin + 0.5) * FA_BIN_W,
               st.hit_bp ? -1.0 : (mbin + 0.5) * 0.002, have_frame ? ebn0 : -99.0);
        for (int i = 0; i < NB; i++) printf("%02x", by[i]);
        printf("\n");
    }
    double cpu = cpu_thread_s() - t0;
    printf("FA pop %s trials %ld seed %llu gate %d nodisc %d margin %.3f | stock accepted %ld wrong %ld | failed %ld hyps %ld decodes %ld "
           "crc_checks %ld osd_runs %ld gated %ld | accepted right %ld wrong %ld (hyp %ld osd0 %ld) | cpu_s %.1f | failed/wrong by state",
           pop, trials, seed, gate, nodisc ? 1 : 0, margin, n_stock, n_stock_wrong, n_failed, hyps_held, decodes, checks, osd_runs, gated,
           n_right, n_wrong, wrong_hyp, wrong_osd0, cpu);
    for (int k = 0; k < 6; k++) printf(" %s %ld/%ld", arq_kb_type_name(types[k]), failed_by[types[k]], wrong_by[types[k]]);
    printf("\n");
    fa_hist(pop, gate, nodisc, margin, "tested", h_tested);
    fa_hist(pop, gate, nodisc, margin, "right", h_right);
    fa_hist(pop, gate, nodisc, margin, "wrong", h_wrong);
    fa_hist(pop, gate, nodisc, margin, "margin_runs_1class", m_runs1);
    fa_hist(pop, gate, nodisc, margin, "margin_runs_2classes", m_runs2);
    fa_hist(pop, gate, nodisc, margin, "margin_right_list1", m_right);
    fa_hist(pop, gate, nodisc, margin, "margin_wrong_list1", m_wrong);
    printf("FROM pop %s gate %d nodisc %d margin %.3f | sum-product words that were codewords holding their pins %ld | "
           "accepted right: bp %ld list2+ %ld | accepted wrong: bp %ld list2+ %ld\n", pop, gate, nodisc ? 1 : 0, margin, bp_words,
           right_bp, right_rank, wrong_bp, wrong_rank);
    decode_chain_free(dc);
    return 0;
}

int main(int argc, char **argv)
{
    init_model();
    g_demap = getenv("KB_DEMAP") && getenv("KB_DEMAP")[0] == '1';
    mfsk_init(&fl_m, 32, FL_NCAR, 1);
    mfsk_interleave_init(fl_ilv, FL_NSYM * 5);
    fl_ws = mfsk_ldpc_ws_new();
    ldpc_codes_setup(&L, "H_256_768_22");
    set_data_bits_per_frame(&L, 128);
    if (argc >= 7 && !strcmp(argv[1], "deliver")) {
        int ty = type_from_name(argv[6]);
        if (!ty) { fprintf(stderr, "bad type %s\n", argv[6]); return 1; }
        return deliver(argv[2], atof(argv[3]), atoi(argv[4]), strtoull(argv[5], NULL, 10), ty,
                       argc >= 8 && !strcmp(argv[7], "wrongseed"));
    }
    if (argc >= 7 && !strcmp(argv[1], "chain")) {
        int ty = type_from_name(argv[6]);
        if (!ty) { fprintf(stderr, "bad type %s\n", argv[6]); return 1; }
        return chain_bench(argv[2], atof(argv[3]), atoi(argv[4]), strtoull(argv[5], NULL, 10), ty,
                           argc >= 8 && !strcmp(argv[7], "wrongseed"));
    }
    if (argc >= 4 && !strcmp(argv[1], "chainnoise"))
        return chain_noise(atoi(argv[2]), strtoull(argv[3], NULL, 10));
    if (argc >= 4 && !strcmp(argv[1], "noise"))
        return noise_only(atoi(argv[2]), strtoull(argv[3], NULL, 10));
    if (argc >= 7 && !strcmp(argv[1], "floor")) {
        int ty = type_from_name(argv[6]);
        if (!ty) { fprintf(stderr, "bad type %s\n", argv[6]); return 1; }
        return floor_deliver(argv[2], atof(argv[3]), atoi(argv[4]), strtoull(argv[5], NULL, 10), ty,
                             argc >= 8 && !strcmp(argv[7], "wrongseed"));
    }
    if (argc >= 5 && !strcmp(argv[1], "fa"))
        return false_accept(argv[2], atol(argv[3]), strtoull(argv[4], NULL, 10), argc >= 6 && !strcmp(argv[5], "nodisc"));
    if (argc >= 4 && !strcmp(argv[1], "floornoise"))
        return floor_noise(atoi(argv[2]), strtoull(argv[3], NULL, 10));
    fprintf(stderr,
            "usage: kb_bench deliver CHAN X TRIALS SEED TYPE [wrongseed]\n"
            "       kb_bench fa noise|other|clean|own TRIALS SEED [nodisc]\n"
            "       kb_bench chain CHAN X TRIALS SEED TYPE [wrongseed]\n"
            "       kb_bench chainnoise TRIALS SEED\n"
            "       kb_bench noise TRIALS SEED\n"
            "       kb_bench floor CHAN X TRIALS SEED TYPE [wrongseed]\n"
            "       kb_bench floornoise TRIALS SEED\n");
    return 1;
}
