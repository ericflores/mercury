/* test_decode_chain -- the decode chain (modem/freedv/decode_chain.c): known
 * bits pinned, a capped sum-product, OSD, and the CRC the only judge, on
 * DATAC16's code (H_256_768_22 with 128 unused data bits pinned, 640 coded
 * bits sent) over BPSK AWGN near the cliff, deterministic.
 *
 *  - it recovers frames the stock decode (100 iterations of sum-product, a
 *    codeword, the CRC) fails, and frames that stock decode with the known
 *    bits pinned (what freedv_redecode_known did before the chain) fails;
 *    everything it delivers is the frame sent;
 *  - wrong pins (a pinned bit the frame does not have) never deliver;
 *  - sign-randomised soft bits (no codeword underneath) and pure noise never
 *    deliver, and the CRC is asked for at most the bound the header gives
 *    (the BP word and a list of 4, times the classes);
 *  - the CRC is the only judge: a function that refuses everything gets
 *    nothing, a frame sent with a wrong CRC is not delivered though its
 *    codeword is found, and a function that accepts everything is offered
 *    only words that are codewords holding every pin;
 *  - both CRC classes, in order, and the class that passed comes back;
 *  - a chain keeps nothing between calls (the same input, the same answer).
 *
 * Lighter under ThreadSanitizer (fewer frames, the same assertions).
 *
 * Copyright (C) 2026 Rhizomatica
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "unity.h"
#include "decode_chain.h"
#include "freedv_api.h"
#include "interldpc.h"
#include "ldpc_codes.h"
#include "mpdecode_core.h"

#if defined(__SANITIZE_THREAD__)
#define DC_TSAN 1
#elif defined(__has_feature)
#if __has_feature(thread_sanitizer)
#define DC_TSAN 1
#endif
#endif
#ifndef DC_TSAN
#define DC_TSAN 0
#endif

void setUp(void) {}
void tearDown(void) {}

static uint64_t rng_s = 0x9E3779B97F4A7C15ULL;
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

#define NB 16      /* 14 payload bytes and the CRC16 */
#define NSENT 640

/* What a caller knows of an ACCEPT: 81 of the 112 payload bits
 * (docs/OSD-KNOWN-BITS-FINDINGS.md, Part A). */
static const uint8_t ACCEPT81[14] = {0xec, 0xff, 0xff, 0xff, 0xff, 0xff, 0x00,
                                     0x00, 0xf0, 0x00, 0xff, 0xff, 0xff, 0xff};

static struct LDPC L;
static decode_chain_t *chain;

static void setup_code(void)
{
    ldpc_codes_setup(&L, "H_256_768_22");
    set_data_bits_per_frame(&L, NB * 8);
    TEST_ASSERT_EQUAL_INT(LDPC_PROT_2020, L.protection_mode);
    TEST_ASSERT_EQUAL_INT(NSENT, L.coded_bits_per_frame);
    chain = decode_chain_new(&L, NULL);
    TEST_ASSERT_NOT_NULL(chain);
}

static void frame(uint8_t *p, uint16_t crc_xor)
{
    for (int i = 0; i < NB - 2; i++) p[i] = (uint8_t)(uni() * 256.0);
    uint16_t crc = freedv_gen_crc16(p, NB - 2) ^ crc_xor;
    p[NB - 2] = (uint8_t)(crc >> 8);
    p[NB - 1] = (uint8_t)crc;
}

/* the 640 coded bits of a frame */
static void encode_frame(const uint8_t *p, int *cw)
{
    unsigned char bits[NB * 8];
    freedv_unpack(bits, (unsigned char *)p, NB * 8);
    ldpc_encode_frame(&L, cw, bits);
}

/* BPSK over AWGN at ebn0 dB (rate 128/640), the decoder's sign: positive 0 */
static void channel(const int *cw, double ebn0, float *llr)
{
    double sig = sqrt(1.0 / (2.0 * (128.0 / 640.0) * pow(10.0, ebn0 / 10.0)));
    for (int i = 0; i < NSENT; i++) {
        double y = (cw[i] ? -1.0 : 1.0) + sig * gauss();
        llr[i] = (float)(2.0 * y / (sig * sig));
    }
}

typedef struct { uint16_t seed; long calls; } crcctx_t;

/* the CRC of class cls of the frame in cw (data bits first, a bit a byte) */
static int crc_is(void *user, const uint8_t *cw, int cls)
{
    crcctx_t *x = user;
    x->calls++;
    uint8_t p[NB];
    freedv_pack(p, (unsigned char *)cw, NB * 8);
    uint16_t sent = (uint16_t)(p[NB - 2] << 8 | p[NB - 1]), calc = freedv_gen_crc16(p, NB - 2);
    if (cls == 2) return x->seed && (uint16_t)(calc ^ x->seed) == sent;
    return cls == 1 && calc == sent;
}

static int never(void *u, const uint8_t *cw, int c) { (void)cw; (void)c; ((crcctx_t *)u)->calls++; return 0; }
static int always(void *u, const uint8_t *cw, int c) { (void)cw; (void)c; ((crcctx_t *)u)->calls++; return 1; }

/* stock: 100 iterations of the stock decoder, a codeword, the CRC (with the
 * known bits pinned when mask is given: what the chain's predecessor did) */
static int stock_decodes(const float *llr, const uint8_t *known, const uint8_t *mask, uint8_t *out)
{
    float l[NSENT];
    memcpy(l, llr, sizeof(l));
    if (mask)
        for (int i = 0; i < 112; i++)
            if ((mask[i / 8] >> (7 - i % 8)) & 1) l[i] = ((known[i / 8] >> (7 - i % 8)) & 1) ? -100.0f : 100.0f;
    uint8_t cw[768];
    int pcc, it;
    ldpc_decode_frame(&L, &pcc, &it, cw, l);
    if (!ldpc_codeword_ok(&L, cw)) return 0;
    crcctx_t x = {0, 0};
    if (mask)
        for (int i = 0; i < 112; i++)
            if (((mask[i / 8] >> (7 - i % 8)) & 1) && cw[i] != ((known[i / 8] >> (7 - i % 8)) & 1)) return 0;
    if (!crc_is(&x, cw, 1)) return 0;
    freedv_pack(out, cw, NB * 8);
    return 1;
}

static void test_recovers_what_stock_and_known_bits_fail(void)
{
    int trials = DC_TSAN ? 30 : 200;
    rng_s = 0x1234567ULL;
    int stock_ok = 0, stock_fail = 0, chain_nokb = 0, chain_wrong = 0, kb_alone = 0, kb_chain = 0;
    int kb_stock_fail_chain_ok = 0, stock_lost = 0, rec_of_failed = 0;
    long checks_max = 0;
    for (int t = 0; t < trials; t++) {
        uint8_t p[NB], out[NB];
        int cw[NSENT];
        float llr[NSENT];
        frame(p, 0);
        encode_frame(p, cw);
        channel(cw, 0.75, llr);
        int s = stock_decodes(llr, NULL, NULL, out);
        stock_ok += s;
        stock_fail += !s;
        /* no hypothesis: both classes asked for */
        crcctx_t x = {0, 0};
        int cls[2] = {2, 1};
        uint8_t cwo[768];
        decode_chain_stats_t st;
        int r = decode_chain_run(chain, llr, NULL, NULL, 0, cls, 2, crc_is, &x, cwo, &st);
        TEST_ASSERT_EQUAL_INT(x.calls, st.crc_checks);
        TEST_ASSERT_TRUE(st.osd_runs <= 1);      /* one OSD a call */
        if (st.crc_checks > checks_max) checks_max = st.crc_checks;
        if (r) {
            freedv_pack(out, cwo, NB * 8);
            if (memcmp(out, p, NB)) chain_wrong++; else chain_nokb++;
            TEST_ASSERT_EQUAL_INT(1, r);   /* the frame carries the plain CRC */
        }
        stock_lost += s && r != 1;
        rec_of_failed += !s && r == 1;
        /* ACCEPT's 81 bits known, at a point where that alone still fails
         * often */
        channel(cw, -1.75, llr);
        int a = stock_decodes(llr, p, ACCEPT81, out);
        kb_alone += a;
        int one = 1;
        crcctx_t x2 = {0, 0};
        int r2 = decode_chain_run(chain, llr, p, ACCEPT81, 14, &one, 1, crc_is, &x2, cwo, &st);
        if (st.crc_checks > checks_max) checks_max = st.crc_checks;
        if (r2) {
            freedv_pack(out, cwo, NB * 8);
            if (memcmp(out, p, NB)) chain_wrong++; else kb_chain++;
        }
        kb_stock_fail_chain_ok += !a && r2;
    }
    printf("    %d frames at Eb/N0 0.75 dB: stock %d (failed %d); chain with nothing known %d; "
           "known bits alone %d, chain with ACCEPT's 81 bits %d (+%d over known bits alone); wrong %d; "
           "most CRC checks in one call %ld; stock frames the chain missed %d, stock failures it recovered %d\n",
           trials, stock_ok, stock_fail, chain_nokb, kb_alone, kb_chain, kb_stock_fail_chain_ok, chain_wrong, checks_max, stock_lost, rec_of_failed);
    TEST_ASSERT_EQUAL_INT(0, chain_wrong);
    TEST_ASSERT_TRUE_MESSAGE(stock_fail > trials / 10, "the point must be at the cliff");
    /* x86-64 gives about 40 % of the failures without hypotheses and 70-80 %
     * with ACCEPT's bits (docs/OSD-CHAIN-FINDINGS.md): half of that leaves
     * room for another platform's arithmetic */
    /* the chain runs only on a packet the stock decode failed; the cap of 25
     * iterations may miss a frame 100 would decode (stock_lost), which does
     * not matter there.  x86-64: 40-50 % of the failures at this point */
    TEST_ASSERT_TRUE_MESSAGE(rec_of_failed >= stock_fail / 5, "the chain does not recover enough with nothing known");
    TEST_ASSERT_TRUE_MESSAGE(kb_chain > kb_alone, "the chain does not beat known bits alone");
    TEST_ASSERT_TRUE_MESSAGE(kb_stock_fail_chain_ok >= trials / 40, "too few frames beyond known bits alone");
    /* the BP word and a list of 4, in the classes asked for */
    TEST_ASSERT_TRUE(checks_max <= 2 * (1 + DCHAIN_MAX_LIST));
}

static void test_wrong_pins_never_deliver(void)
{
    int trials = DC_TSAN ? 30 : 150;
    rng_s = 0x7654321ULL;
    int accepted = 0, tried = 0;
    long checks = 0;
    for (int t = 0; t < trials; t++) {
        uint8_t p[NB], w[14], cwo[768];
        int cw[NSENT];
        float llr[NSENT];
        frame(p, 0);
        encode_frame(p, cw);
        channel(cw, 1.5, llr);
        for (int k = 0; k < 3; k++) {
            int flips = 0;
            for (int i = 0; i < 14; i++) {
                uint8_t f = (uint8_t)(uni() * 256.0) & ACCEPT81[i];
                if (uni() < 0.85) f = 0;
                w[i] = p[i] ^ f;
                flips += f != 0;
            }
            if (!flips) w[0] = p[0] ^ 0x80;
            crcctx_t x = {0, 0};
            int one = 1;
            decode_chain_stats_t st;
            tried++;
            if (decode_chain_run(chain, llr, w, ACCEPT81, 14, &one, 1, crc_is, &x, cwo, &st)) accepted++;
            checks += st.crc_checks;
        }
    }
    printf("    wrong pins: %d decodes, %ld CRC checks, accepted %d\n", tried, checks, accepted);
    TEST_ASSERT_EQUAL_INT(0, accepted);
}

static void test_garbage_never_delivers(void)
{
    int trials = DC_TSAN ? 30 : 300;
    rng_s = 0xABCDEF1ULL;
    int accepted = 0;
    long checks = 0, calls = 0;
    for (int t = 0; t < trials; t++) {
        uint8_t p[NB], cwo[768];
        int cw[NSENT];
        float llr[NSENT], g[NSENT];
        frame(p, 0);
        encode_frame(p, cw);
        channel(cw, 1.0, llr);
        int cls[2] = {2, 1};
        for (int k = 0; k < 3; k++) {
            /* the frame's magnitudes with random signs; and pure noise */
            for (int i = 0; i < NSENT; i++) g[i] = k < 2 ? (uni() < 0.5 ? -1.0f : 1.0f) * fabsf(llr[i]) : (float)(4.0 * gauss());
            crcctx_t x = {0x5a5a, 0};
            decode_chain_stats_t st;
            calls++;
            if (decode_chain_run(chain, g, NULL, NULL, 0, cls, 2, crc_is, &x, cwo, &st)) accepted++;
            checks += st.crc_checks;
            TEST_ASSERT_TRUE(st.crc_checks <= 2 * (1 + DCHAIN_MAX_LIST));
        }
    }
    printf("    garbage: %ld decodes, %ld CRC checks, accepted %d (2^-16 per check: %.3f expected)\n", calls, checks, accepted,
           (double)checks / 65536.0);
    /* at 2^-16 a check, a few false accepts in 1e5 checks would still be
     * chance; this run is deterministic and has none */
    TEST_ASSERT_EQUAL_INT(0, accepted);
}

static void test_crc_is_the_only_judge(void)
{
    rng_s = 0x1111ULL;
    uint8_t p[NB], q[NB], cwo[768];
    int cw[NSENT];
    float llr[NSENT];
    frame(p, 0);
    encode_frame(p, cw);
    channel(cw, 20.0, llr);               /* clean */
    int cls[2] = {2, 1};
    crcctx_t x = {0x1234, 0};
    TEST_ASSERT_EQUAL_INT(1, decode_chain_run(chain, llr, NULL, NULL, 0, cls, 2, crc_is, &x, cwo, NULL));
    freedv_pack(q, cwo, NB * 8);
    TEST_ASSERT_EQUAL_MEMORY(p, q, NB);
    /* a function that refuses everything */
    crcctx_t n = {0, 0};
    TEST_ASSERT_EQUAL_INT(0, decode_chain_run(chain, llr, NULL, NULL, 0, cls, 2, never, &n, cwo, NULL));
    TEST_ASSERT_TRUE(n.calls > 0 && n.calls <= 2 * (1 + DCHAIN_MAX_LIST));
    /* a frame with a wrong CRC: its codeword is found and refused */
    frame(p, 0xbeef);
    encode_frame(p, cw);
    channel(cw, 20.0, llr);
    crcctx_t y = {0x1234, 0};
    TEST_ASSERT_EQUAL_INT(0, decode_chain_run(chain, llr, NULL, NULL, 0, cls, 2, crc_is, &y, cwo, NULL));
    TEST_ASSERT_TRUE(y.calls > 0);
    /* the class that passed comes back: a seeded frame is class 2, and with
     * the other seed neither */
    frame(p, 0x1234);
    encode_frame(p, cw);
    channel(cw, 20.0, llr);
    crcctx_t z = {0x1234, 0};
    TEST_ASSERT_EQUAL_INT(2, decode_chain_run(chain, llr, NULL, NULL, 0, cls, 2, crc_is, &z, cwo, NULL));
    crcctx_t z2 = {0x4321, 0};
    TEST_ASSERT_EQUAL_INT(0, decode_chain_run(chain, llr, NULL, NULL, 0, cls, 2, crc_is, &z2, cwo, NULL));
    /* only the class asked for */
    int only1 = 1;
    TEST_ASSERT_EQUAL_INT(0, decode_chain_run(chain, llr, NULL, NULL, 0, &only1, 1, crc_is, &z, cwo, NULL));
}

/* A function that accepts everything is offered the BP word, if it is a
 * codeword that holds the pins, else the OSD list: and what it takes is a
 * codeword that holds every pin, whatever the input. */
static void test_only_codewords_that_hold_the_pins_are_offered(void)
{
    int trials = DC_TSAN ? 20 : 200;
    rng_s = 0x2222ULL;
    int taken = 0;
    for (int t = 0; t < trials; t++) {
        uint8_t p[NB], w[14], cwo[768];
        int cw[NSENT];
        float llr[NSENT];
        frame(p, 0);
        encode_frame(p, cw);
        channel(cw, t % 2 ? 0.5 : 3.0, llr);
        for (int i = 0; i < 14; i++) w[i] = p[i] ^ (uni() < 0.1 ? 0x01 : 0);
        crcctx_t x = {0, 0};
        int one = 1;
        decode_chain_stats_t st;
        if (decode_chain_run(chain, llr, w, ACCEPT81, 14, &one, 1, always, &x, cwo, &st)) {
            taken++;
            TEST_ASSERT_EQUAL_INT(1, x.calls);       /* the first candidate offered */
            TEST_ASSERT_TRUE(ldpc_codeword_ok(&L, cwo));
            for (int i = 0; i < 112; i++)
                if ((ACCEPT81[i / 8] >> (7 - i % 8)) & 1)
                    TEST_ASSERT_EQUAL_INT((w[i / 8] >> (7 - i % 8)) & 1, cwo[i]);
            for (int i = 128; i < 256; i++) TEST_ASSERT_EQUAL_INT(1, cwo[i]);
        }
    }
    TEST_ASSERT_TRUE(taken > trials / 2);
}

/* Nothing is kept between calls, and the totals add up. */
static void test_no_state_between_calls(void)
{
    rng_s = 0x3333ULL;
    decode_chain_t *c2 = decode_chain_new(&L, NULL);
    uint8_t p[NB], cwo[768], cwo2[768];
    int cw[NSENT];
    float llr[NSENT], other[NSENT];
    frame(p, 0);
    encode_frame(p, cw);
    channel(cw, 0.75, llr);
    for (int i = 0; i < NSENT; i++) other[i] = (float)(3.0 * gauss());
    int cls[2] = {2, 1};
    crcctx_t x = {0, 0};
    decode_chain_stats_t a, b;
    int r1 = decode_chain_run(c2, llr, NULL, NULL, 0, cls, 2, crc_is, &x, cwo, &a);
    for (int k = 0; k < 5; k++) decode_chain_run(c2, other, ACCEPT81, ACCEPT81, 14, cls, 1, never, &x, cwo2, NULL);
    int r2 = decode_chain_run(c2, llr, NULL, NULL, 0, cls, 2, crc_is, &x, cwo2, &b);
    TEST_ASSERT_EQUAL_INT(r1, r2);
    TEST_ASSERT_EQUAL_MEMORY(&a, &b, sizeof(a));
    if (r1) TEST_ASSERT_EQUAL_MEMORY(cwo, cwo2, 768);
    decode_chain_stats_t t;
    decode_chain_totals(c2, &t);
    TEST_ASSERT_EQUAL_INT(7, t.calls);
    decode_chain_free(c2);
    /* a code the chain does not take */
    struct LDPC e;
    ldpc_codes_setup(&e, "H_256_768_22");
    e.protection_mode = LDPC_PROT_2020B;
    TEST_ASSERT_NULL(decode_chain_new(&e, NULL));
}

/* The OSD gate (cfg.osd_max_unsat): off, the chain is the one the tests
 * above check; on, the sum-product stage is the same, a call whose BP left
 * no more checks unsatisfied than the gate runs exactly as without it, and
 * one that left more gets no OSD and no CRC check beyond the BP word's.
 * What it costs in frames is measured in the bench (docs/OSD-CHAIN-
 * FINDINGS.md); here it may lose only a few. */
static void test_osd_gate(void)
{
    TEST_ASSERT_EQUAL_INT(512, decode_chain_checks(chain));
    TEST_ASSERT_EQUAL_INT(270, DCHAIN_OSD_GATE(512));
    decode_chain_cfg_t cfg = {0, 0, 0, DCHAIN_OSD_GATE(512)};
    decode_chain_t *g = decode_chain_new(&L, &cfg);
    TEST_ASSERT_NOT_NULL(g);
    int trials = DC_TSAN ? 30 : 200;
    rng_s = 0x6a7e5ULL;
    int below = 0, above = 0, rec_off = 0, rec_on = 0, lost = 0, noise_gated = 0;
    for (int t = 0; t < trials; t++) {
        uint8_t p[NB], c0[768], c1[768];
        int cw[NSENT];
        float llr[NSENT];
        frame(p, 0);
        encode_frame(p, cw);
        for (int k = 0; k < 3; k++) {
            /* nothing known at the cliff, ACCEPT's bits further down, pure noise */
            if (k == 0) channel(cw, 0.75, llr);
            else if (k == 1) channel(cw, -1.75, llr);
            else for (int i = 0; i < NSENT; i++) llr[i] = (float)(4.0 * gauss());
            int cls[2] = {2, 1}, one = 1;
            crcctx_t x0 = {0, 0}, x1 = {0, 0};
            decode_chain_stats_t s0, s1;
            int r0 = decode_chain_run(chain, llr, k == 1 ? p : NULL, k == 1 ? ACCEPT81 : NULL, k == 1 ? 14 : 0,
                                      k == 1 ? &one : cls, k == 1 ? 1 : 2, crc_is, &x0, c0, &s0);
            int r1 = decode_chain_run(g, llr, k == 1 ? p : NULL, k == 1 ? ACCEPT81 : NULL, k == 1 ? 14 : 0,
                                      k == 1 ? &one : cls, k == 1 ? 1 : 2, crc_is, &x1, c1, &s1);
            TEST_ASSERT_EQUAL_INT(s0.bp_iters, s1.bp_iters);
            TEST_ASSERT_EQUAL_INT(s0.bp_unsat, s1.bp_unsat);
            TEST_ASSERT_EQUAL_INT(0, s0.osd_gated);
            if (s1.bp_unsat <= 270 || s0.hit_bp) {
                below++;
                TEST_ASSERT_EQUAL_INT(r0, r1);
                TEST_ASSERT_EQUAL_INT(s0.osd_runs, s1.osd_runs);
                TEST_ASSERT_EQUAL_INT(s0.crc_checks, s1.crc_checks);
                TEST_ASSERT_EQUAL_INT(0, s1.osd_gated);
                if (r0) TEST_ASSERT_EQUAL_MEMORY(c0, c1, 768);
            } else {
                above++;
                TEST_ASSERT_EQUAL_INT(0, r1);
                TEST_ASSERT_EQUAL_INT(0, s1.osd_runs);
                TEST_ASSERT_EQUAL_INT(1, s1.osd_gated);
                TEST_ASSERT_EQUAL_INT(s0.bp_codeword ? (k == 1 ? 1 : 2) : 0, s1.crc_checks);
                noise_gated += k == 2;
            }
            if (k < 2) {
                rec_off += r0 != 0;
                rec_on += r1 != 0;
                lost += r0 && !r1;
            }
        }
    }
    decode_chain_stats_t tot;
    decode_chain_totals(g, &tot);
    TEST_ASSERT_EQUAL_INT(above, tot.osd_gated);
    printf("    gate 270 of 512: %d calls as without it, %d gated (pure noise %d of %d); "
           "recovered %d without, %d with (lost %d)\n", below, above, noise_gated, trials, rec_off, rec_on, lost);
    /* x86-64: the gate takes about a fifth of pure-noise calls and loses no
     * frame here; a tenth and a few frames leave room for another platform's
     * arithmetic */
    TEST_ASSERT_TRUE_MESSAGE(noise_gated >= trials / 10, "the gate does not take pure noise");
    TEST_ASSERT_TRUE_MESSAGE(lost <= rec_off / 50 + 1, "the gate loses too many frames");
    /* off again: the chain as it was */
    decode_chain_set_osd_gate(g, 0);
    {
        float llr[NSENT];
        for (int i = 0; i < NSENT; i++) llr[i] = (float)(4.0 * gauss());
        int cls[2] = {2, 1};
        crcctx_t x = {0, 0};
        uint8_t c[768];
        decode_chain_stats_t s;
        decode_chain_run(g, llr, NULL, NULL, 0, cls, 2, crc_is, &x, c, &s);
        TEST_ASSERT_EQUAL_INT(0, s.osd_gated);
        TEST_ASSERT_EQUAL_INT(1, s.osd_runs);
    }
    decode_chain_free(g);
}

/* The margin rule (decode_chain.h, osd_min_margin): only the OSD list's
 * first word reaches the CRC, and only when the second is further from the
 * input by the margin.  Anything the sum-product's own word delivers is
 * untouched; a frame delivered with the rule is the frame delivered without
 * it; pure noise is almost never offered to the CRC. */
static void test_osd_margin(void)
{
    decode_chain_cfg_t cfg = {0};
    cfg.osd_min_margin = DCHAIN_OSD_MARGIN;
    decode_chain_t *g = decode_chain_new(&L, &cfg);
    TEST_ASSERT_NOT_NULL(g);
    int trials = DC_TSAN ? 30 : 200;
    rng_s = 0x3a961ULL;
    int rec_off = 0, rec_on = 0, refused = 0, noise_calls = 0;
    long noise_checks_off = 0, noise_checks_on = 0;
    for (int t = 0; t < trials; t++) {
        uint8_t p[NB], c0[768], c1[768];
        int cw[NSENT];
        float llr[NSENT];
        frame(p, 0);
        encode_frame(p, cw);
        for (int k = 0; k < 3; k++) {
            /* nothing known at the cliff, ACCEPT's bits further down, pure noise */
            if (k == 0) channel(cw, 0.75, llr);
            else if (k == 1) channel(cw, -1.75, llr);
            else for (int i = 0; i < NSENT; i++) llr[i] = (float)(4.0 * gauss());
            int cls[2] = {2, 1}, one = 1, ncl = k == 1 ? 1 : 2;
            crcctx_t x0 = {0, 0}, x1 = {0, 0};
            decode_chain_stats_t s0, s1;
            int r0 = decode_chain_run(chain, llr, k == 1 ? p : NULL, k == 1 ? ACCEPT81 : NULL, k == 1 ? 14 : 0,
                                      k == 1 ? &one : cls, ncl, crc_is, &x0, c0, &s0);
            int r1 = decode_chain_run(g, llr, k == 1 ? p : NULL, k == 1 ? ACCEPT81 : NULL, k == 1 ? 14 : 0,
                                      k == 1 ? &one : cls, ncl, crc_is, &x1, c1, &s1);
            /* the same sum-product and the same OSD list */
            TEST_ASSERT_EQUAL_INT(s0.bp_iters, s1.bp_iters);
            TEST_ASSERT_EQUAL_INT(s0.hit_bp, s1.hit_bp);
            TEST_ASSERT_EQUAL_INT(0, s0.osd_margin_refused);
            if (s0.hit_bp) {
                TEST_ASSERT_EQUAL_INT(r0, r1);
                TEST_ASSERT_EQUAL_MEMORY(c0, c1, 768);
                TEST_ASSERT_EQUAL_INT(s0.crc_checks, s1.crc_checks);
            } else {
                TEST_ASSERT_EQUAL_INT(1, s1.osd_runs);
                TEST_ASSERT_EQUAL_INT(s0.osd_n, s1.osd_n);
                TEST_ASSERT_TRUE(s1.osd_n >= 2);
                TEST_ASSERT_EQUAL_FLOAT(s0.osd_metric[0], s1.osd_metric[0]);
                TEST_ASSERT_EQUAL_FLOAT(s0.osd_metric[1], s1.osd_metric[1]);
                TEST_ASSERT_TRUE(s1.osd_metric[0] <= s1.osd_metric[1]);
                double sum = 0.0;
                for (int i = 0; i < NSENT; i++) sum += fabsf(llr[i]);
                int stands_out = (double)s1.osd_metric[1] - (double)s1.osd_metric[0] >= (double)DCHAIN_OSD_MARGIN * sum;
                TEST_ASSERT_EQUAL_INT(!stands_out, s1.osd_margin_refused);
                /* at most the sum-product's word and the list's first, in the classes asked for */
                TEST_ASSERT_TRUE(s1.crc_checks <= (s1.bp_codeword + (stands_out ? 1 : 0)) * ncl);
                if (r1) {                         /* delivered with the rule: the list's first word, as without it */
                    TEST_ASSERT_TRUE(stands_out);
                    TEST_ASSERT_EQUAL_INT(1, s1.hit_rank[0]);
                    TEST_ASSERT_EQUAL_INT(r0, r1);
                    TEST_ASSERT_EQUAL_MEMORY(c0, c1, 768);
                }
                refused += s1.osd_margin_refused;
            }
            if (k < 2) {
                rec_off += r0 != 0;
                rec_on += r1 != 0;
            } else {
                noise_calls++;
                noise_checks_off += s0.crc_checks;
                noise_checks_on += s1.crc_checks;
            }
        }
    }
    decode_chain_stats_t tot;
    decode_chain_totals(g, &tot);
    TEST_ASSERT_EQUAL_INT(refused, tot.osd_margin_refused);
    printf("    margin %.3f: recovered %d without, %d with; pure noise: %ld CRC checks in %d calls without, %ld with\n",
           (double)DCHAIN_OSD_MARGIN, rec_off, rec_on, noise_checks_off, noise_calls, noise_checks_on);
    /* x86-64: three quarters or more of the frames kept, and of 1,600 CRC
     * checks on noise about 20 left; half and a tenth leave room for another
     * platform's arithmetic */
    TEST_ASSERT_TRUE_MESSAGE(rec_on * 2 >= rec_off, "the margin rule loses too many frames");
    TEST_ASSERT_TRUE_MESSAGE(noise_checks_on * 10 <= noise_checks_off, "the margin rule does not keep noise from the CRC");
    /* off again: the chain as it was */
    decode_chain_set_osd_margin(g, 0.0f);
    {
        float llr[NSENT];
        for (int i = 0; i < NSENT; i++) llr[i] = (float)(4.0 * gauss());
        int cls[2] = {2, 1};
        crcctx_t x = {0, 0};
        uint8_t c[768];
        decode_chain_stats_t s;
        decode_chain_run(g, llr, NULL, NULL, 0, cls, 2, crc_is, &x, c, &s);
        TEST_ASSERT_EQUAL_INT(0, s.osd_margin_refused);
        TEST_ASSERT_EQUAL_INT(8, s.crc_checks);
    }
    decode_chain_free(g);
}

int main(void)
{
    UNITY_BEGIN();
    setup_code();
    RUN_TEST(test_recovers_what_stock_and_known_bits_fail);
    RUN_TEST(test_wrong_pins_never_deliver);
    RUN_TEST(test_garbage_never_delivers);
    RUN_TEST(test_crc_is_the_only_judge);
    RUN_TEST(test_only_codewords_that_hold_the_pins_are_offered);
    RUN_TEST(test_no_state_between_calls);
    RUN_TEST(test_osd_gate);
    RUN_TEST(test_osd_margin);
    decode_chain_free(chain);
    return UNITY_END();
}
