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

#include "datalink_arq/arq_fsm.h"
#include "datalink_arq/arq_known_bits.h"
#include "datalink_arq/arq_protocol.h"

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
                                  (uint16_t)(bench_rng_uniform(r) * 65536.0), tx_mfsk);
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

int main(int argc, char **argv)
{
    init_model();
    ldpc_codes_setup(&L, "H_256_768_22");
    set_data_bits_per_frame(&L, 128);
    if (argc >= 7 && !strcmp(argv[1], "deliver")) {
        int ty = type_from_name(argv[6]);
        if (!ty) { fprintf(stderr, "bad type %s\n", argv[6]); return 1; }
        return deliver(argv[2], atof(argv[3]), atoi(argv[4]), strtoull(argv[5], NULL, 10), ty,
                       argc >= 8 && !strcmp(argv[7], "wrongseed"));
    }
    if (argc >= 4 && !strcmp(argv[1], "noise"))
        return noise_only(atoi(argv[2]), strtoull(argv[3], NULL, 10));
    fprintf(stderr,
            "usage: kb_bench deliver CHAN X TRIALS SEED TYPE [wrongseed]\n"
            "       kb_bench noise TRIALS SEED\n");
    return 1;
}
