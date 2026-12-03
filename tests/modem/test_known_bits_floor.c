/* test_known_bits_floor -- known bits on the MFSK floor's control frames
 * (docs/KNOWN-BITS-FLOOR-FINDINGS.md): a floor read whose decode fails its
 * CRC is decoded again under the hypotheses the instance holds (kb_set),
 * laid out as the floor sends each type (arq_kb_floor_layout).
 *
 * What must hold:
 *  - the decoder's stop rule is a codeword test on the hard decisions of
 *    every bit, which the acceptance relies on: not a count from extrinsic
 *    signs (handbook, pitfall 21), not the information bits alone;
 *  - a read's soft bits are in code order with positive meaning 0, payload
 *    bits first and MSB first (the sign and the order a pin must use);
 *  - a fresh instance holds nothing; the hooks keep at most
 *    MODEM_KB_MAX_HYP and refuse what they cannot use; kb_hit clears;
 *  - off is identical: an instance that holds no hypothesis decodes what it
 *    always did (a read tap changes nothing), and one that holds them
 *    decodes a floor data frame, or a control frame the stock decode takes,
 *    exactly as one without, read by read;
 *  - on: a burst of each control type whose stock decode fails (a fade over
 *    most of its payload) is recovered under the receiving station's
 *    hypotheses, to the frame sent;
 *  - every other type's hypothesis, the right type of another session, the
 *    wrong CRC class, noise alone and reads of nothing but noise never
 *    deliver a frame;
 *  - the hypotheses through the demapper-decoder loop (mfsk_be_set_kb_loop)
 *    only add frames to the loop and known bits, none wrong, nothing without
 *    the loop, and no frame from reads of nothing.
 *
 * Lighter under ThreadSanitizer (fewer bursts, the same assertions): the
 * single-threaded DSP tests run 9 to 17 times slower there (handbook,
 * pitfall 26).
 *
 * Copyright (C) 2026 Rhizomatica
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "unity.h"
#include "freedv_api.h"
#include "modem_mfsk.h"
#include "mfsk/mfsk_ldpc.h"
#include "framer.h"

#include "arq.h"
#include "arq_fsm.h"
#include "arq_known_bits.h"
#include "arq_protocol.h"
#include "carousel.h"

#if defined(__SANITIZE_THREAD__)
#define KB_TSAN 1
#elif defined(__has_feature)
#if __has_feature(thread_sanitizer)
#define KB_TSAN 1
#endif
#endif
#ifndef KB_TSAN
#define KB_TSAN 0
#endif

extern void init_model(void);

/* arq_protocol.c and carousel.c reach into the ARQ runtime for a few things
 * this test never calls; these keep the link whole (as utils/kb_bench). */
int arq_reported_bandwidth_hz(void) { return ARQ_BANDWIDTH_FULL_HZ; }
int arq_get_bw(void) { return ARQ_BANDWIDTH_FULL_HZ; }
void arq_conn_get_calls(char *my_call, char *src, char *dst, size_t n)
{
    if (my_call && n) my_call[0] = 0;
    if (src && n) src[0] = 0;
    if (dst && n) dst[0] = 0;
}

void setUp(void) {}
void tearDown(void) {}

static const modem_backend_t *be = &modem_backend_mfsk;

/* 64-bit xorshift on every build (an unsigned long is 32 bits on i386). */
static uint64_t rng_s;
static double uni(void)
{
    rng_s ^= rng_s >> 12; rng_s ^= rng_s << 25; rng_s ^= rng_s >> 27;
    return (double)((rng_s * 2685821657736338717ULL) >> 11) / 9007199254740992.0;
}
static double gauss(void)
{
    double u = uni(), v = uni();
    if (u < 1e-300) u = 1e-300;
    return sqrt(-2.0 * log(u)) * cos(2.0 * M_PI * v);
}

#define PEAK 4000.0
#define FB   100            /* the floor's frame: 98 payload bytes and the CRC16 */
#define NPL  98
#define NN   1600
#define KK   800
#define MAXREADS 64

/* ---- the reads a receiver makes (its read tap) ---- */
typedef struct {
    int n, over;
    int pass[MAXREADS];
    float llr[MAXREADS][NN];
} reads_t;

static void read_tap(void *arg, const float *llr, int n, int pass, const double *bins, int nsym, int ncar)
{
    (void)bins;
    TEST_ASSERT_EQUAL_INT(320, nsym);
    TEST_ASSERT_EQUAL_INT(50, ncar);
    reads_t *r = arg;
    TEST_ASSERT_EQUAL_INT(NN, n);
    if (r->n >= MAXREADS) { r->over++; return; }
    r->pass[r->n] = pass;
    memcpy(r->llr[r->n], llr, sizeof(float) * NN);
    r->n++;
}

/* ---- frames and their station ---- */
typedef struct {
    char me[16], peer[16];
    uint8_t sid;
    uint16_t seed;
} world_t;

static void random_call(char *out)
{
    static const char A[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
    int n = 4 + (int)(uni() * 3);
    for (int i = 0; i < n; i++) out[i] = A[(int)(uni() * 36)];
    out[n] = 0;
}

static void random_world(world_t *w)
{
    random_call(w->me);
    random_call(w->peer);
    w->sid = (uint8_t)(((int)(uni() * 63) + 1) << 1);
    w->seed = (uint16_t)(1 + uni() * 65534.0);
}

/* The floor frame of type ty (FB bytes, its CRC sealed as the air seals it)
 * and the state of the station that expects it; the unknown fields drawn at
 * random.  CALL, ACCEPT and DISCONNECT are built by arq_protocol.c and padded
 * as arq_fsm.c's send_frame pads them; STATUS, REQ and POLL are the bits
 * their type fixes, the rest random, behind put_ctl's mark.  ty NONE: a
 * floor data frame (98 random bytes, seeded), expected by a callee. */
static int floor_frame(int ty, const world_t *w, uint8_t *f, arq_kb_in_t *in)
{
    uint8_t c[32];
    memset(f, 0, FB);
    memset(c, 0, sizeof(c));
    memset(in, 0, sizeof(*in));
    in->session_id = w->sid;
    in->my_call = w->me;
    in->remote_call = w->peer;
    int cls = ARQ_KB_CRC_PLAIN, n = 0, ptype = PACKET_TYPE_ARQ_CALL2;
    arq_kb_hyp_t h;
    switch (ty) {
    case ARQ_KB_ACCEPT:
        n = arq_protocol_build_accept(c, sizeof(c), w->sid, w->peer, w->me, ARQ_BANDWIDTH_FULL_HZ,
                                      (int)(uni() * 7), uni() < 0.5, (float)(uni() * 40.0 - 30.0),
                                      (uint16_t)(uni() * 65536.0), false, false);
        in->state = ARQ_CONN_CALLING;
        break;
    case ARQ_KB_CALL:
        n = arq_protocol_build_call(c, sizeof(c), w->sid, w->peer, w->me, ARQ_BANDWIDTH_FULL_HZ, false);
        in->state = ARQ_CONN_LISTENING;
        break;
    case ARQ_KB_DISCONNECT:
        n = arq_protocol_build_disconnect(c, sizeof(c), w->sid, (uint8_t)(100 + uni() * 40));
        ptype = PACKET_TYPE_ARQ_CONTROL;
        in->state = ARQ_CONN_CONNECTED;           /* the caller: STATUS, then DISCONNECT */
        in->seeded = in->car_active = in->master = in->opened_block = true;
        break;
    case ARQ_KB_NONE:
        for (int i = 0; i < NPL; i++) f[i] = (uint8_t)(uni() * 256.0);
        if (f[0] == CAR_CTL_FLOOR_MARK) f[0] ^= 0x10;
        cls = ARQ_KB_CRC_SEEDED;
        in->state = ARQ_CONN_CONNECTED;           /* a callee with no block: POLL, DISCONNECT */
        in->seeded = in->car_active = true;
        break;
    default:
        TEST_ASSERT_TRUE(arq_kb_carousel(&h, ty));
        f[0] = CAR_CTL_FLOOR_MARK;
        for (int i = 0; i < ARQ_KB_BYTES; i++)
            f[1 + i] = (uint8_t)((h.value[i] & h.mask[i]) | ((uint8_t)(uni() * 256.0) & ~h.mask[i]));
        cls = ARQ_KB_CRC_SEEDED;
        in->state = ARQ_CONN_CONNECTED;
        in->seeded = in->car_active = true;
        in->master = ty == ARQ_KB_STATUS;         /* a STATUS goes to the caller */
        in->opened_block = ty == ARQ_KB_REQ;      /* a REQ to a callee with blocks */
        break;
    }
    if (n > 0) {
        /* send_frame: the builder's bytes, zeros to the slot, the header again */
        memcpy(f, c, (size_t)n);
        write_frame_header(f, ptype, frame_header_extension(c[0]));
    }
    uint16_t crc = freedv_gen_crc16(f, NPL) ^ (cls == ARQ_KB_CRC_SEEDED ? w->seed : 0);
    f[NPL] = (uint8_t)(crc >> 8);
    f[NPL + 1] = (uint8_t)crc;
    return cls;
}

/* What modem.c hands a floor instance (known_bits_floor_sync): the station's
 * hypotheses, each laid out as the floor sends its type. */
static int floor_hyps(const arq_kb_set_t *set, modem_kb_hyp_t *hy)
{
    int n = 0;
    for (int i = 0; i < set->n; i++) {
        if (arq_kb_floor_layout(&set->h[i], NPL, hy[n].known, hy[n].mask) <= 0) continue;
        hy[n].tag = set->h[i].type;
        hy[n].crc_class = set->h[i].crc_class;
        hy[n].nbytes = NPL;
        n++;
    }
    return n;
}

static int one_hyp(const arq_kb_hyp_t *h, modem_kb_hyp_t *hy)
{
    arq_kb_set_t s = { .n = 1 };
    s.h[0] = *h;
    return floor_hyps(&s, hy);
}

/* ---- bursts ---- */
static int16_t *g_pre, *g_dat, *g_pst;
static void *g_tx;

/* One burst of frame f at snr3k dB on white noise (no noise at all for
 * snr3k >= 99), scaled to a peak of PEAK, with 0.5 s of lead and 2 s of
 * tail; the signal faded out over [fade_from, fade_to) of the payload
 * (fractions; equal: no fade), the noise left on.  Returns the samples
 * written to buf (malloc'd). */
static int make_burst(const uint8_t *f, double snr3k, double fade_from, double fade_to, int16_t **buf)
{
    if (!g_tx) {
        g_tx = be->open(MERCURY_MODE_MFSK);
        int cap = be->n_tx_samples(g_tx) * 2 + 40000;
        g_pre = calloc((size_t)cap, 2); g_dat = calloc((size_t)cap, 2); g_pst = calloc((size_t)cap, 2);
    }
    int np = be->preamble_tx(g_tx, g_pre);
    int nd = be->rawdata_tx(g_tx, g_dat, f);
    int ns = be->postamble_tx(g_tx, g_pst);
    int nb = np + nd + ns, lead = 4000, tail = 16000, ntot = lead + nb + tail;
    double *b = malloc(sizeof(double) * (size_t)nb), pk = 0.0, ps = 0.0;
    for (int i = 0; i < np; i++) b[i] = g_pre[i];
    for (int i = 0; i < nd; i++) b[np + i] = g_dat[i];
    for (int i = 0; i < ns; i++) b[np + nd + i] = g_pst[i];
    for (int i = 0; i < nb; i++) { if (fabs(b[i]) > pk) pk = fabs(b[i]); ps += b[i] * b[i]; }
    double g = PEAK / pk;
    ps = ps / nb * g * g;
    double sigma = snr3k >= 99.0 ? 0.0 : sqrt(ps / (pow(10.0, snr3k / 10.0) * (3000.0 / 4000.0)));
    int f0 = np + (int)(fade_from * nd), f1 = np + (int)(fade_to * nd);
    *buf = malloc(sizeof(int16_t) * (size_t)ntot);
    for (int i = 0; i < ntot; i++) {
        int bi = i - lead;
        double s = (bi >= 0 && bi < nb && !(bi >= f0 && bi < f1)) ? b[bi] * g : 0.0;
        if (sigma > 0.0) s += sigma * gauss();
        if (s > 32767.0) s = 32767.0;
        if (s < -32768.0) s = -32768.0;
        (*buf)[i] = (int16_t)lrint(s);
    }
    free(b);
    return ntot;
}

/* Feed buf to rx in nin chunks.  Returns the frames it delivered; the last
 * in out, kb_hit's tag of it in *tag.  out_calls (or NULL): every call's
 * byte count, in order, up to ncalls. */
static int run_rx(void *rx, const int16_t *buf, int ntot, uint8_t *out, int *tag, int *out_calls, int ncalls)
{
    int nin = be->nin(rx), frames = 0, k = 0;
    uint8_t o[FB];
    if (tag) *tag = 0;
    for (int off = 0; off + nin <= ntot; off += nin, k++) {
        int nb = be->rawdata_rx(rx, o, buf + off);
        if (out_calls && k < ncalls) out_calls[k] = nb;
        if (nb > 0) {
            TEST_ASSERT_EQUAL_INT(FB, nb);
            frames++;
            memcpy(out, o, FB);
            int t = be->kb_hit(rx, NULL);
            if (tag) *tag = t;
        }
    }
    return frames;
}

/* ---- the decoder's stop rule ---- */

/* The syndrome of a whole word over the code's parity checks. */
static int syndrome_bad(const mfsk_ldpc_code_t *c, const int *cw)
{
    int bad = 0;
    for (int ch = 0; ch < c->P; ch++) {
        int par = 0;
        for (int j = 0; j < c->cwidth; j++) {
            int v = c->C[ch * c->cwidth + j];
            if (v >= 0) par ^= cw[v] & 1;
        }
        bad += par;
    }
    return bad;
}

/* mfsk_ldpc_decode_ws's convergence -- what the acceptance calls "a
 * codeword" -- is the syndrome of the hard decisions of every bit's
 * posterior: one word whose bits are all right but for one, held wrong far
 * beyond what the other bits can say about it, does not converge in an
 * iteration although every check's messages are right (a count from
 * extrinsic signs would call it converged), whether that bit is a parity
 * bit or an information bit (a test of the information bits alone would
 * call it converged in the first case). */
static void test_stop_rule_is_a_codeword(void)
{
    const mfsk_ldpc_code_t *c = &mfsk_ldpc_8_16;
    TEST_ASSERT_EQUAL_INT(NN, c->N);
    TEST_ASSERT_EQUAL_INT(KK, c->K);
    mfsk_ldpc_ws_t *ws = mfsk_ldpc_ws_new();
    TEST_ASSERT_NOT_NULL(ws);
    static int info[KK], cw[NN], out[KK];
    static float llr[NN];
    rng_s = 0x51A7E5ULL;
    for (int t = 0; t < 20; t++) {
        for (int i = 0; i < KK; i++) info[i] = uni() < 0.5;
        mfsk_ldpc_encode(c, info, cw);
        TEST_ASSERT_EQUAL_INT(0, syndrome_bad(c, cw));       /* the checks are the encoder's */
        for (int i = 0; i < NN; i++) llr[i] = cw[i] ? -4.0f : 4.0f;
        TEST_ASSERT_EQUAL_INT(1, mfsk_ldpc_decode_ws(ws, c, llr, out, 1));
        for (int i = 0; i < KK; i++) TEST_ASSERT_EQUAL_INT(info[i], out[i]);
        int p = KK + (int)(uni() * (NN - KK)), q = (int)(uni() * KK);
        cw[p] ^= 1;
        TEST_ASSERT_TRUE(syndrome_bad(c, cw) > 0);
        cw[p] ^= 1;
        llr[p] = cw[p] ? 900.0f : -900.0f;                    /* a parity bit held wrong */
        TEST_ASSERT_EQUAL_INT(0, mfsk_ldpc_decode_ws(ws, c, llr, out, 1));
        for (int i = 0; i < KK; i++) TEST_ASSERT_EQUAL_INT(info[i], out[i]);   /* the data all right */
        llr[p] = cw[p] ? -4.0f : 4.0f;
        llr[q] = cw[q] ? 900.0f : -900.0f;                    /* an information bit held wrong */
        TEST_ASSERT_EQUAL_INT(0, mfsk_ldpc_decode_ws(ws, c, llr, out, 1));
        TEST_ASSERT_EQUAL_INT(!info[q], out[q]);
    }
    mfsk_ldpc_ws_free(ws);
}

/* ---- sign and order, through the receiver ---- */

/* A clean floor burst whose CRC no instance here accepts (its CRC XORed
 * with 0x1234): every read fails, and the read's soft bits are the
 * codeword's -- positive meaning 0, payload first, MSB first.  Pinned with
 * the frame's own bits, the decode converges and the CRC still refuses it
 * in either class: a pin never stands in for the CRC.  With the instance
 * taking that seed it is a seeded frame, and only as one. */
static void test_sign_and_bit_order(void)
{
    static uint8_t f[FB];
    rng_s = 7001ULL;
    for (int i = 0; i < NPL; i++) f[i] = (uint8_t)(uni() * 256.0);
    uint16_t crc = freedv_gen_crc16(f, NPL) ^ 0x1234;
    f[NPL] = (uint8_t)(crc >> 8);
    f[NPL + 1] = (uint8_t)crc;
    int16_t *buf;
    int ntot = make_burst(f, 99.0, 0, 0, &buf);
    void *rx = be->open(MERCURY_MODE_MFSK);
    static reads_t r;
    memset(&r, 0, sizeof(r));
    modem_mfsk_set_read_tap(rx, read_tap, &r);
    uint8_t out[FB];
    TEST_ASSERT_EQUAL_INT(0, run_rx(rx, buf, ntot, out, NULL, NULL, 0));
    TEST_ASSERT_TRUE(r.n >= 1);

    static int info[KK], cw[NN];
    for (int i = 0; i < KK; i++) info[i] = (f[i >> 3] >> (7 - (i & 7))) & 1;
    mfsk_ldpc_encode(&mfsk_ldpc_8_16, info, cw);
    int wrong = 0;
    for (int i = 0; i < NN; i++) wrong += (r.llr[0][i] < 0.0f) != (cw[i] != 0);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wrong, "sign(llr) is not the codeword: positive must mean 0, MSB first");
    for (int k = 0; k < r.n; k++) TEST_ASSERT_EQUAL_INT(0, r.pass[k]);

    modem_kb_hyp_t hy;
    memset(&hy, 0, sizeof(hy));
    hy.nbytes = NPL;
    memcpy(hy.known, f, NPL);
    memset(hy.mask, 0xFF, NPL);
    hy.mask[3] = 0;                         /* not all: the decode must still work */
    modem_mfsk_kb_result_t res;
    uint8_t o[FB];
    hy.crc_class = 1;
    TEST_ASSERT_EQUAL_INT(0, modem_mfsk_kb_decode(rx, r.llr[0], &hy, o, &res));
    TEST_ASSERT_TRUE(res.converged && res.pins_held && !res.crc_ok);
    TEST_ASSERT_EQUAL_MEMORY(f, o, FB);     /* the decode is the frame; the CRC refuses it */
    hy.crc_class = 2;
    TEST_ASSERT_EQUAL_INT(0, modem_mfsk_kb_decode(rx, r.llr[0], &hy, o, &res));
    be->set_crc_seed(rx, 0x1234, 1);
    hy.crc_class = 1;
    TEST_ASSERT_EQUAL_INT(0, modem_mfsk_kb_decode(rx, r.llr[0], &hy, o, &res));
    hy.crc_class = 2;
    TEST_ASSERT_EQUAL_INT(1, modem_mfsk_kb_decode(rx, r.llr[0], &hy, o, &res));
    TEST_ASSERT_EQUAL_MEMORY(f, o, FB);
    /* one pinned bit wrong: refused */
    hy.known[40] ^= 0x04;
    TEST_ASSERT_EQUAL_INT(0, modem_mfsk_kb_decode(rx, r.llr[0], &hy, o, &res));
    TEST_ASSERT_TRUE(!res.converged || !res.pins_held);
    hy.known[40] ^= 0x04;
    /* nothing pinned is the decode that failed: not run again */
    memset(hy.mask, 0, NPL);
    TEST_ASSERT_EQUAL_INT(0, modem_mfsk_kb_decode(rx, r.llr[0], &hy, o, &res));
    TEST_ASSERT_FALSE(res.converged);

    /* The same burst to receivers holding that hypothesis: without the seed
     * nothing (the CRC refuses it in its class, plain); with it the stock
     * decode takes the frame and the hypothesis is never tried (kb_hit 0). */
    memset(hy.mask, 0xFF, NPL);
    hy.mask[3] = 0;
    hy.tag = 77;
    hy.crc_class = 1;
    void *rx2 = be->open(MERCURY_MODE_MFSK);
    TEST_ASSERT_EQUAL_INT(1, be->kb_set(rx2, &hy, 1));
    int tag = 0;
    TEST_ASSERT_EQUAL_INT(0, run_rx(rx2, buf, ntot, out, &tag, NULL, 0));
    be->close(rx2);
    rx2 = be->open(MERCURY_MODE_MFSK);
    be->set_crc_seed(rx2, 0x1234, 1);
    hy.crc_class = 2;
    TEST_ASSERT_EQUAL_INT(1, be->kb_set(rx2, &hy, 1));
    TEST_ASSERT_EQUAL_INT(1, run_rx(rx2, buf, ntot, out, &tag, NULL, 0));
    TEST_ASSERT_EQUAL_MEMORY(f, out, FB);
    TEST_ASSERT_EQUAL_INT(0, tag);
    TEST_ASSERT_EQUAL_INT(1, be->rx_crc_seeded(rx2));
    be->close(rx2);
    be->close(rx);
    free(buf);
}

/* ---- the hooks ---- */
static void test_hooks(void)
{
    TEST_ASSERT_NOT_NULL(be->kb_set);
    TEST_ASSERT_NOT_NULL(be->kb_hit);
    void *rx = be->open(MERCURY_MODE_MFSK);
    int bits = -1;
    TEST_ASSERT_EQUAL_INT(0, be->kb_hit(rx, &bits));      /* a fresh instance holds nothing */
    TEST_ASSERT_EQUAL_INT(0, bits);
    modem_kb_hyp_t hy[4];
    memset(hy, 0, sizeof(hy));
    for (int i = 0; i < 4; i++) {
        hy[i].tag = i + 1;
        hy[i].crc_class = 2;
        hy[i].nbytes = NPL;
        memset(hy[i].mask, 0xFF, NPL);
    }
    TEST_ASSERT_EQUAL_INT(MODEM_KB_MAX_HYP, be->kb_set(rx, hy, 4));   /* at most two */
    hy[0].crc_class = 3;                                  /* no such class */
    hy[1].nbytes = NPL + 1;                               /* past the payload: the CRC is never pinned */
    memset(hy[2].mask, 0, NPL);                           /* pins nothing */
    TEST_ASSERT_EQUAL_INT(1, be->kb_set(rx, hy, 4));
    TEST_ASSERT_EQUAL_INT(0, be->kb_set(rx, hy, 0));
    TEST_ASSERT_EQUAL_INT(0, be->kb_set(rx, NULL, 2));
    be->close(rx);
}

/* ---- off is identical; data frames and stock decodes untouched ---- */

typedef struct { int frames_off, frames_on, reads, failed_reads, data_bursts, ctl_bursts; } same_t;

/* bursts of floor data frames (at the cliff and above) and of control frames
 * the stock decode takes, to a receiver holding the station's hypotheses
 * and to one holding none: the same byte counts call by call, the same
 * frames, the same reads with the same verdicts and soft bits; and an
 * instance with no tap at all decodes the same as one with. */
static same_t off_identical(int nburst, uint64_t seed)
{
    /* data frames faded over 45 % of the payload (every read fails: the
     * hypotheses are tried on each), clean, and at the cliff */
    static const double snr[] = { -6.0, 99.0, -11.0, -12.5 }, fade[] = { 0.45, 0.0, 0.0, 0.0 };
    static reads_t r_off, r_on;
    same_t s = {0};
    rng_s = seed;
    int ncalls = 2000;
    int *c_off = malloc(sizeof(int) * (size_t)ncalls), *c_on = malloc(sizeof(int) * (size_t)ncalls),
        *c_bare = malloc(sizeof(int) * (size_t)ncalls);
    for (int b = 0; b < nburst; b++) {
        world_t w;
        random_world(&w);
        int ty = (b % 3) ? ARQ_KB_NONE : (int)(1 + uni() * 6);
        int sel = s.data_bursts % 4;
        double x = ty == ARQ_KB_NONE ? snr[sel] : 99.0, fw = ty == ARQ_KB_NONE ? fade[sel] : 0.0;
        static uint8_t f[FB];
        arq_kb_in_t in;
        int cls = floor_frame(ty, &w, f, &in);
        uint16_t rx_seed = in.seeded ? w.seed : 0;
        (void)cls;
        int16_t *buf;
        int ntot = make_burst(f, x, 0.3, 0.3 + fw, &buf);
        TEST_ASSERT_TRUE(ntot / be->nin(g_tx) < ncalls);
        void *off = be->open(MERCURY_MODE_MFSK), *on = be->open(MERCURY_MODE_MFSK),
             *bare = be->open(MERCURY_MODE_MFSK);
        be->set_crc_seed(off, rx_seed, 1);
        be->set_crc_seed(on, rx_seed, 1);
        be->set_crc_seed(bare, rx_seed, 1);
        arq_kb_set_t set;
        arq_kb_predict(&in, &set);
        modem_kb_hyp_t hy[ARQ_KB_MAX_HYP];
        int nh = floor_hyps(&set, hy);
        TEST_ASSERT_EQUAL_INT(nh, be->kb_set(on, hy, nh));
        TEST_ASSERT_TRUE(nh > 0);
        memset(&r_off, 0, sizeof(r_off));
        memset(&r_on, 0, sizeof(r_on));
        modem_mfsk_set_read_tap(off, read_tap, &r_off);
        modem_mfsk_set_read_tap(on, read_tap, &r_on);
        memset(c_off, 0, sizeof(int) * (size_t)ncalls);
        memset(c_on, 0, sizeof(int) * (size_t)ncalls);
        memset(c_bare, 0, sizeof(int) * (size_t)ncalls);
        uint8_t o_off[FB], o_on[FB], o_bare[FB];
        int tag = 0;
        int n_off = run_rx(off, buf, ntot, o_off, NULL, c_off, ncalls);
        int n_on = run_rx(on, buf, ntot, o_on, &tag, c_on, ncalls);
        int n_bare = run_rx(bare, buf, ntot, o_bare, NULL, c_bare, ncalls);
        TEST_ASSERT_EQUAL_INT(n_off, n_on);
        TEST_ASSERT_EQUAL_INT(n_off, n_bare);
        TEST_ASSERT_EQUAL_INT_ARRAY(c_off, c_on, ncalls);
        TEST_ASSERT_EQUAL_INT_ARRAY(c_off, c_bare, ncalls);
        if (n_off) {
            TEST_ASSERT_EQUAL_MEMORY(o_off, o_on, FB);
            TEST_ASSERT_EQUAL_MEMORY(o_off, o_bare, FB);
        }
        TEST_ASSERT_EQUAL_INT(0, tag);                    /* nothing recovered */
        TEST_ASSERT_EQUAL_INT(0, r_off.over);
        TEST_ASSERT_EQUAL_INT(r_off.n, r_on.n);
        for (int k = 0; k < r_off.n; k++) {
            s.failed_reads += !r_off.pass[k];
            TEST_ASSERT_EQUAL_INT(r_off.pass[k], r_on.pass[k]);
            TEST_ASSERT_EQUAL_MEMORY(r_off.llr[k], r_on.llr[k], sizeof(float) * NN);
        }
        if (ty != ARQ_KB_NONE) {
            TEST_ASSERT_EQUAL_INT(1, n_off);              /* a control frame stock decodes */
            TEST_ASSERT_EQUAL_MEMORY(f, o_off, FB);
            s.ctl_bursts++;
        } else
            s.data_bursts++;
        s.frames_off += n_off;
        s.frames_on += n_on;
        s.reads += r_off.n;
        be->close(off); be->close(on); be->close(bare);
        free(buf);
    }
    free(c_off); free(c_on); free(c_bare);
    return s;
}

static void test_off_identical_and_data_untouched(void)
{
    same_t s = off_identical(KB_TSAN ? 3 : 15, 4242ULL);
    printf("    %d data bursts, %d control bursts: frames %d off, %d on; %d reads (%d failed, the hypotheses tried "
           "on each), verdicts and soft bits identical\n",
           s.data_bursts, s.ctl_bursts, s.frames_off, s.frames_on, s.reads, s.failed_reads);
    TEST_ASSERT_TRUE(s.data_bursts > 0 && s.ctl_bursts > 0);
    TEST_ASSERT_TRUE(s.failed_reads > 0);
}

/* ---- on: each control type recovered ---- */

typedef struct {
    int bursts, stock, recovered, recovered_wrong, failed_reads;
    int wrong_tries, wrong_accepts, wrong_converged, class_tries, class_accepts;
} rec_t;

/* Every hypothesis wrong for a frame of type ty in world w: each other
 * type's, and the frame's own type with another session id or callsign. */
static int wrong_hyps(int ty, const world_t *w, arq_kb_hyp_t *hs)
{
    int n = 0;
    char other[24];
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

/* Bursts of type ty faded out over 45 % of their payload, at -6 dB SNR3k
 * elsewhere: the preamble and the postamble are clean, so the receiver
 * reads the burst; the rate-1/2 code does not carry a frame through it
 * (the faded symbols are not erasures to it but confident noise), the
 * pinned code (695 to 776 of 800 information bits known) does: 60 of 60
 * bursts, 10 of each type, with every read's pinned decode converged.  At
 * 55 % 8 of 10 CALLs: two decodes came out right with the CRC good but did
 * not converge in 50 iterations, and the rule refuses those (the
 * findings, "The acceptance rule").  An off and an on receiver on the same
 * samples; then every failed read of the off one decoded under every wrong
 * hypothesis, and under the right one with the other CRC class. */
static rec_t recover(int ty, int nburst, uint64_t seed)
{
    static reads_t r;
    rec_t t = {0};
    rng_s = seed;
    for (int b = 0; b < nburst; b++) {
        world_t w;
        random_world(&w);
        static uint8_t f[FB];
        arq_kb_in_t in;
        floor_frame(ty, &w, f, &in);
        uint16_t rx_seed = in.seeded ? w.seed : 0;
        double from = 0.2 + 0.2 * uni();
        int16_t *buf;
        int ntot = make_burst(f, -6.0, from, from + 0.45, &buf);
        void *off = be->open(MERCURY_MODE_MFSK), *on = be->open(MERCURY_MODE_MFSK);
        be->set_crc_seed(off, rx_seed, 1);
        be->set_crc_seed(on, rx_seed, 1);
        arq_kb_set_t set;
        arq_kb_predict(&in, &set);
        modem_kb_hyp_t hy[ARQ_KB_MAX_HYP];
        int nh = floor_hyps(&set, hy);
        TEST_ASSERT_EQUAL_INT(nh, be->kb_set(on, hy, nh));
        memset(&r, 0, sizeof(r));
        modem_mfsk_set_read_tap(off, read_tap, &r);
        uint8_t o_off[FB], o_on[FB];
        int tag = 0;
        int n_off = run_rx(off, buf, ntot, o_off, NULL, NULL, 0);
        int n_on = run_rx(on, buf, ntot, o_on, &tag, NULL, 0);
        t.bursts++;
        bool got_off = n_off && !memcmp(o_off, f, FB), got_on = n_on && !memcmp(o_on, f, FB);
        t.stock += got_off;
        if (n_on && !got_on) t.recovered_wrong++;
        if (!got_off && got_on) {
            t.recovered++;
            TEST_ASSERT_EQUAL_INT(ty, tag);               /* and only once: run_rx read it */
            TEST_ASSERT_EQUAL_INT(0, be->kb_hit(on, NULL));
            TEST_ASSERT_EQUAL_INT(in.seeded && ty != ARQ_KB_DISCONNECT, be->rx_crc_seeded(on));
        }
        /* the false-accept controls, on the reads that failed */
        arq_kb_hyp_t hs[8];
        int nw = wrong_hyps(ty, &w, hs);
        for (int k = 0; k < r.n; k++) {
            if (r.pass[k]) continue;
            t.failed_reads++;
            uint8_t o[FB];
            modem_mfsk_kb_result_t res;
            for (int j = 0; j < nw; j++) {
                modem_kb_hyp_t one;
                TEST_ASSERT_EQUAL_INT(1, one_hyp(&hs[j], &one));
                t.wrong_tries++;
                t.wrong_accepts += modem_mfsk_kb_decode(off, r.llr[k], &one, o, &res);
                t.wrong_converged += res.converged && res.pins_held;
            }
            for (int j = 0; j < nh; j++) {
                modem_kb_hyp_t other = hy[j];
                other.crc_class = 3 - other.crc_class;
                t.class_tries++;
                t.class_accepts += modem_mfsk_kb_decode(off, r.llr[k], &other, o, &res);
            }
        }
        be->close(off); be->close(on);
        free(buf);
    }
    return t;
}

static void test_recovers_every_type(void)
{
    static const int T[] = { ARQ_KB_CALL, ARQ_KB_ACCEPT, ARQ_KB_DISCONNECT, ARQ_KB_STATUS, ARQ_KB_REQ, ARQ_KB_POLL };
    int nb = KB_TSAN ? 1 : 3;
    for (size_t i = 0; i < sizeof(T) / sizeof(T[0]); i++) {
        rec_t t = recover(T[i], nb, 9100ULL + (uint64_t)i);
        printf("    %-10s %d bursts faded over 45 %%: stock %d, recovered %d (wrong %d); failed reads %d; "
               "wrong hypotheses %d tried, %d converged with their pins, %d accepted; other CRC class %d, accepted %d\n",
               arq_kb_type_name(T[i]), t.bursts, t.stock, t.recovered, t.recovered_wrong, t.failed_reads,
               t.wrong_tries, t.wrong_converged, t.wrong_accepts, t.class_tries, t.class_accepts);
        TEST_ASSERT_EQUAL_INT(0, t.stock);
        TEST_ASSERT_EQUAL_INT_MESSAGE(t.bursts, t.recovered, arq_kb_type_name(T[i]));
        TEST_ASSERT_EQUAL_INT(0, t.recovered_wrong);
        TEST_ASSERT_TRUE(t.failed_reads > 0);
        TEST_ASSERT_EQUAL_INT(0, t.wrong_accepts);
        TEST_ASSERT_EQUAL_INT(0, t.class_accepts);
    }
}

/* ---- noise, and reads of no frame ---- */

typedef struct { int frames, reads, tries, converged, accepts; } garb_t;

/* buf to receivers holding every pair of hypotheses a station can hold (in
 * world w): no frame may come out.  Every read made is decoded again under
 * every type's hypothesis: none may be taken. */
static void garbage_run(const int16_t *buf, int ntot, const world_t *w, garb_t *g)
{
    static reads_t r;
    arq_kb_hyp_t hs[8];
    int nw = wrong_hyps(ARQ_KB_NONE, w, hs);
    modem_kb_hyp_t all[8];
    for (int j = 0; j < nw; j++) TEST_ASSERT_EQUAL_INT(1, one_hyp(&hs[j], &all[j]));
    for (int p = 0; p + 1 < nw; p += 2) {
        void *rx = be->open(MERCURY_MODE_MFSK);
        be->set_crc_seed(rx, w->seed, 1);
        TEST_ASSERT_EQUAL_INT(2, be->kb_set(rx, &all[p], 2));
        memset(&r, 0, sizeof(r));
        modem_mfsk_set_read_tap(rx, read_tap, &r);
        uint8_t o[FB];
        g->frames += run_rx(rx, buf, ntot, o, NULL, NULL, 0);
        g->reads += r.n;
        for (int k = 0; k < r.n; k++)
            for (int j = 0; j < nw; j++) {
                modem_mfsk_kb_result_t res;
                g->tries++;
                g->accepts += modem_mfsk_kb_decode(rx, r.llr[k], &all[j], o, &res);
                g->converged += res.converged && res.pins_held;
            }
        be->close(rx);
        if (KB_TSAN) break;
    }
}

/* Noise alone gives this receiver no read at all; a burst whose payload is
 * faded out entirely, its preamble and postamble clean, gives reads of
 * nothing but noise -- the garbage reads a receiver makes at a false or
 * misplaced sync.  Neither delivers a frame under any hypothesis. */
static void test_garbage_never_accepts(void)
{
    rng_s = 31337ULL;
    world_t w;
    random_world(&w);
    garb_t gn = {0}, gb = {0};
    int ntot = (KB_TSAN ? 20 : 60) * 8000;
    int16_t *buf = malloc(sizeof(int16_t) * (size_t)ntot);
    for (int i = 0; i < ntot; i++) buf[i] = (int16_t)lrint(1000.0 * gauss());
    garbage_run(buf, ntot, &w, &gn);
    free(buf);
    for (int b = 0; b < (KB_TSAN ? 1 : 4); b++) {
        static uint8_t f[FB];
        arq_kb_in_t in;
        floor_frame(ARQ_KB_ACCEPT, &w, f, &in);
        ntot = make_burst(f, -6.0, 0.0, 1.0, &buf);
        garbage_run(buf, ntot, &w, &gb);
        free(buf);
    }
    printf("    noise, %d s: %d reads, %d frames; payloads faded out: %d reads, %d frames, "
           "%d decodes under every hypothesis, %d converged with their pins, %d accepted\n",
           (KB_TSAN ? 20 : 60), gn.reads, gn.frames, gb.reads, gb.frames, gb.tries, gb.converged, gb.accepts);
    TEST_ASSERT_EQUAL_INT(0, gn.frames + gn.accepts);
    TEST_ASSERT_EQUAL_INT(0, gb.frames + gb.accepts);
    TEST_ASSERT_TRUE(gb.reads > 0);
}

/* ---- the hypotheses through the demapper-decoder loop (rx_mfsk_kb_loop) ---- */

static double cpu_s(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
    return (double)ts.tv_sec + 1e-9 * (double)ts.tv_nsec;
}

/* Bursts faded over 55 % of their payload, where the pins in the decoder
 * alone leave some right decodes unconverged (recover()'s comment), to
 * three receivers on the same samples, each with the hypotheses: the loop
 * and known bits; the same and the hypotheses through the loop; and the
 * hypotheses through the loop switched on without the loop, which must
 * decode exactly what an instance with known bits alone does. */
static void test_kb_loop(void)
{
    static const int T[] = { ARQ_KB_CALL, ARQ_KB_ACCEPT, ARQ_KB_DISCONNECT, ARQ_KB_STATUS, ARQ_KB_REQ, ARQ_KB_POLL };
    int nb = KB_TSAN ? 1 : 4, loop_only = 0, pins = 0, both = 0, wrong = 0, bursts = 0, lost = 0, noloop_diff = 0;
    double cpu[2] = {0.0, 0.0};
    for (size_t i = 0; i < sizeof(T) / sizeof(T[0]); i++) {
        rng_s = 9300ULL + (uint64_t)i;
        for (int b = 0; b < nb; b++) {
            world_t w;
            random_world(&w);
            static uint8_t f[FB];
            arq_kb_in_t in;
            floor_frame(T[i], &w, f, &in);
            uint16_t rx_seed = in.seeded ? w.seed : 0;
            double from = 0.2 + 0.2 * uni();
            int16_t *buf;
            int ntot = make_burst(f, -6.0, from, from + 0.55, &buf);
            arq_kb_set_t set;
            arq_kb_predict(&in, &set);
            modem_kb_hyp_t hy[ARQ_KB_MAX_HYP];
            int nh = floor_hyps(&set, hy);
            void *rx[4];
            uint8_t o[4][FB];
            int n[4];
            for (int k = 0; k < 4; k++) {
                rx[k] = be->open(MERCURY_MODE_MFSK);
                be->set_crc_seed(rx[k], rx_seed, 1);
                TEST_ASSERT_EQUAL_INT(nh, be->kb_set(rx[k], hy, nh));
            }
            TEST_ASSERT_EQUAL_INT(1, mfsk_be_set_iterative(rx[0], 1));
            TEST_ASSERT_EQUAL_INT(1, mfsk_be_set_iterative(rx[1], 1));
            TEST_ASSERT_EQUAL_INT(1, mfsk_be_set_kb_loop(rx[1], 1));
            TEST_ASSERT_EQUAL_INT(1, mfsk_be_set_kb_loop(rx[2], 1));    /* no loop: nothing */
            for (int k = 0; k < 4; k++) {
                double c0 = cpu_s();
                n[k] = run_rx(rx[k], buf, ntot, o[k], NULL, NULL, 0);
                if (k < 2) cpu[k] += cpu_s() - c0;
            }
            noloop_diff += n[2] != n[3] || (n[2] && memcmp(o[2], o[3], FB));
            bool g0 = n[0] && !memcmp(o[0], f, FB), g1 = n[1] && !memcmp(o[1], f, FB);
            wrong += (n[0] && !g0) + (n[1] && !g1);
            pins += g0;
            both += g1;
            loop_only += g1 && !g0;
            lost += g0 && !g1;
            bursts++;
            for (int k = 0; k < 4; k++) be->close(rx[k]);
            free(buf);
        }
    }
    printf("    %d bursts faded over 55 %%: the loop and the hypotheses in the decoder %d, with the hypotheses "
           "through the loop too %d (%d more, %d lost), wrong %d; switched on without the loop: %d differences\n",
           bursts, pins, both, loop_only, lost, wrong, noloop_diff);
    printf("    CPU a burst (the receiver's whole work on it): %.1f ms without, %.1f ms with the hypotheses through the loop\n",
           1e3 * cpu[0] / bursts, 1e3 * cpu[1] / bursts);
    TEST_ASSERT_EQUAL_INT(0, wrong);
    TEST_ASSERT_EQUAL_INT(0, lost);
    TEST_ASSERT_EQUAL_INT(0, noloop_diff);
    TEST_ASSERT_TRUE(both >= pins);

    /* reads of nothing: a payload faded out entirely, every pair of
     * hypotheses, the loop and the hypotheses through it on */
    rng_s = 31338ULL;
    world_t w;
    random_world(&w);
    arq_kb_hyp_t hs[8];
    int nw = wrong_hyps(ARQ_KB_NONE, &w, hs);
    modem_kb_hyp_t all[8];
    for (int j = 0; j < nw; j++) TEST_ASSERT_EQUAL_INT(1, one_hyp(&hs[j], &all[j]));
    int frames = 0, gruns = 0;
    double gcpu[2] = {0.0, 0.0};
    for (int b = 0; b < (KB_TSAN ? 1 : 3); b++) {
        static uint8_t f[FB];
        arq_kb_in_t in;
        floor_frame(ARQ_KB_ACCEPT, &w, f, &in);
        int16_t *buf;
        int ntot = make_burst(f, -6.0, 0.0, 1.0, &buf);
        for (int p = 0; p + 1 < nw; p += 2) {
            void *rx = be->open(MERCURY_MODE_MFSK);
            be->set_crc_seed(rx, w.seed, 1);
            TEST_ASSERT_EQUAL_INT(2, be->kb_set(rx, &all[p], 2));
            mfsk_be_set_iterative(rx, 1);
            /* the worst case: every read fails every decode; without and with */
            void *rx0 = be->open(MERCURY_MODE_MFSK);
            be->set_crc_seed(rx0, w.seed, 1);
            be->kb_set(rx0, &all[p], 2);
            mfsk_be_set_iterative(rx0, 1);
            mfsk_be_set_kb_loop(rx, 1);
            uint8_t o[FB];
            double c0 = cpu_s();
            frames += run_rx(rx0, buf, ntot, o, NULL, NULL, 0);
            double c1 = cpu_s();
            frames += run_rx(rx, buf, ntot, o, NULL, NULL, 0);
            gcpu[0] += c1 - c0;
            gcpu[1] += cpu_s() - c1;
            gruns++;
            be->close(rx0);
            be->close(rx);
        }
        free(buf);
    }
    printf("    payloads faded out, every pair of hypotheses through the loop: %d frames; CPU a burst %.1f ms "
           "without, %.1f ms with\n", frames, 1e3 * gcpu[0] / gruns, 1e3 * gcpu[1] / gruns);
    TEST_ASSERT_EQUAL_INT(0, frames);
}

int main(void)
{
    init_model();
    UNITY_BEGIN();
    RUN_TEST(test_stop_rule_is_a_codeword);
    RUN_TEST(test_hooks);
    RUN_TEST(test_sign_and_bit_order);
    RUN_TEST(test_off_identical_and_data_untouched);
    RUN_TEST(test_recovers_every_type);
    RUN_TEST(test_garbage_never_accepts);
    RUN_TEST(test_kb_loop);
    if (g_tx) {
        be->close(g_tx);
        free(g_pre); free(g_dat); free(g_pst);
    }
    return UNITY_END();
}
