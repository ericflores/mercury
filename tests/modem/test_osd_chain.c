/* test_osd_chain -- the decode chain in the receiver (freedv_set_osd,
 * freedv_redecode_known, freedv_redecode_osd; modem/freedv/decode_chain.c,
 * docs/OSD-CHAIN-FINDINGS.md).
 *
 * What must hold:
 *  - it is off unless asked for, and off keeps nothing and builds nothing;
 *  - the switch through the FreeDV backend as the modem opens its
 *    instances: off unless MERCURY_OSD or the ini says so, the environment
 *    wins, and only the control mode's instances take it;
 *  - on, the receive path decodes exactly what it decodes off: same frames,
 *    same status, call by call (the chain only keeps a copy, and works
 *    after the stock decode has failed);
 *  - a DATAC16 packet at the cliff that fails the stock decode is recovered
 *    with nothing known (freedv_redecode_osd) and, with ACCEPT's 81 bits
 *    pinned, more often than the plain re-decode of known bits does
 *    (freedv_redecode_known on an instance without the chain), to the frame
 *    sent, and never a wrong one: wrong pins, another session's frames
 *    (the CRC of another seed) and the other CRC class are refused;
 *  - the classes: a plain frame is class 1, a seeded one class 2, and an
 *    instance that takes only its seed does not take a plain frame;
 *  - the OSD gate (freedv_set_osd_gate) is off unless asked for, through
 *    audio:rx_osd_gate or MERCURY_OSD_GATE (the environment wins), and only
 *    on the instances the chain is on.
 *
 * Lighter under ThreadSanitizer (fewer bursts, the same assertions).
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
#include "freedv_api.h"
#include "modem_freedv.h"

#if defined(__SANITIZE_THREAD__)
#define OC_TSAN 1
#elif defined(__has_feature)
#if __has_feature(thread_sanitizer)
#define OC_TSAN 1
#endif
#endif
#ifndef OC_TSAN
#define OC_TSAN 0
#endif

void setUp(void) {}
void tearDown(void) {}

static uint64_t rng_s, rng_w;
static double uni_from(uint64_t *st)
{
    *st ^= *st >> 12; *st ^= *st << 25; *st ^= *st >> 27;
    return (double)((*st * 2685821657736338717ULL) >> 11) / 9007199254740992.0;
}
static double uni(void) { return uni_from(&rng_s); }
static double uni_w(void) { return uni_from(&rng_w); }
static double gauss(void)
{
    double u = uni(), v = uni();
    if (u < 1e-300) u = 1e-300;
    return sqrt(-2.0 * log(u)) * cos(2.0 * M_PI * v);
}

#define PEAK 4000.0
#define NB 16

static const uint8_t ACCEPT81[14] = {0xec, 0xff, 0xff, 0xff, 0xff, 0xff, 0x00,
                                     0x00, 0xf0, 0x00, 0xff, 0xff, 0xff, 0xff};

static int make_trial(struct freedv *tx, double snr3k, short *buf, const unsigned char *payload)
{
    int ntx = freedv_get_n_tx_modem_samples(tx);
    short *b = malloc(sizeof(short) * (size_t)(4 * ntx));
    int n = freedv_rawdatapreambletx(tx, b);
    freedv_rawdatatx(tx, b + n, (unsigned char *)payload);
    n += ntx;
    n += freedv_rawdatapostambletx(tx, b + n);
    double ps = 0.0, pk = 0.0;
    for (int i = 0; i < n; i++) {
        ps += (double)b[i] * b[i];
        if (fabs((double)b[i]) > pk) pk = fabs((double)b[i]);
    }
    double g = PEAK / pk;
    ps = ps / n * g * g;
    double sigma = snr3k >= 99.0 ? 0.0 : sqrt(ps / (pow(10.0, snr3k / 10.0) * (3000.0 / 4000.0)));
    int lead = 3200, total = lead + n + 8000;
    for (int i = 0; i < total; i++) {
        double s = sigma * gauss();
        if (i >= lead && i < lead + n) s += b[i - lead] * g;
        if (s > 32767.0) s = 32767.0;
        if (s < -32768.0) s = -32768.0;
        buf[i] = (short)lrint(s);
    }
    free(b);
    return total;
}

static void fill_payload(unsigned char *p, uint16_t crc_xor)
{
    for (int i = 0; i < NB - 2; i++) p[i] = (unsigned char)(uni() * 256.0);
    uint16_t crc = freedv_gen_crc16(p, NB - 2) ^ crc_xor;
    p[NB - 2] = (unsigned char)(crc >> 8);
    p[NB - 1] = (unsigned char)crc;
}

static struct freedv *open_rx(int kb, int osd)
{
    struct freedv *rx = freedv_open(FREEDV_MODE_DATAC16);
    TEST_ASSERT_NOT_NULL(rx);
    freedv_set_frames_per_burst(rx, 1);
    freedv_set_known_bits(rx, kb);
    freedv_set_osd(rx, osd);
    return rx;
}

static void test_off_by_default(void)
{
    struct freedv *f = freedv_open(FREEDV_MODE_DATAC16);
    TEST_ASSERT_NOT_NULL(f);
    TEST_ASSERT_EQUAL_INT(0, freedv_get_osd(f));
    TEST_ASSERT_EQUAL_INT(0, freedv_failed_available(f));
    uint8_t out[32];
    TEST_ASSERT_EQUAL_INT(0, freedv_redecode_osd(f, out));
    long calls = -1;
    freedv_get_osd_counts(f, &calls, NULL, NULL, NULL, NULL, NULL);
    TEST_ASSERT_EQUAL_INT(0, calls);
    freedv_set_osd(f, 1);
    TEST_ASSERT_EQUAL_INT(1, freedv_get_osd(f));
    TEST_ASSERT_EQUAL_INT(0, freedv_get_known_bits(f));     /* a switch of its own */
    freedv_set_osd(f, 0);
    TEST_ASSERT_EQUAL_INT(0, freedv_get_osd(f));
    freedv_close(f);
    /* a long code is refused: the OSD's tables grow with it */
    struct freedv *d = freedv_open(FREEDV_MODE_DATAC1);
    TEST_ASSERT_NOT_NULL(d);
    freedv_set_osd(d, 1);
    TEST_ASSERT_EQUAL_INT(0, freedv_get_osd(d));
    freedv_close(d);
}

static void test_backend_switch(void)
{
    const modem_backend_t *be = &modem_backend_freedv;
    TEST_ASSERT_NOT_NULL(be->kb_osd);
    unsetenv("MERCURY_OSD");
    modem_freedv_set_osd(0);
    TEST_ASSERT_EQUAL_INT(0, modem_freedv_osd());
    void *c = be->open(FREEDV_MODE_DATAC16);
    TEST_ASSERT_EQUAL_INT(0, freedv_get_osd((struct freedv *)c));
    TEST_ASSERT_EQUAL_INT(0, be->kb_failed(c));
    be->close(c);

    modem_freedv_set_osd(1);
    TEST_ASSERT_EQUAL_INT(1, modem_freedv_osd());
    c = be->open(FREEDV_MODE_DATAC16);
    void *p = be->open(FREEDV_MODE_DATAC1);
    TEST_ASSERT_EQUAL_INT(1, freedv_get_osd((struct freedv *)c));
    TEST_ASSERT_EQUAL_INT(0, freedv_get_osd((struct freedv *)p));
    be->close(c);
    be->close(p);

    setenv("MERCURY_OSD", "0", 1);           /* the environment wins */
    TEST_ASSERT_EQUAL_INT(0, modem_freedv_osd());
    c = be->open(FREEDV_MODE_DATAC16);
    TEST_ASSERT_EQUAL_INT(0, freedv_get_osd((struct freedv *)c));
    be->close(c);
    modem_freedv_set_osd(0);
    setenv("MERCURY_OSD", "1", 1);
    TEST_ASSERT_EQUAL_INT(1, modem_freedv_osd());
    unsetenv("MERCURY_OSD");
    TEST_ASSERT_EQUAL_INT(0, modem_freedv_osd());
}

static void test_gate_switch(void)
{
    const modem_backend_t *be = &modem_backend_freedv;
    struct freedv *f = freedv_open(FREEDV_MODE_DATAC16);
    TEST_ASSERT_EQUAL_INT(0, freedv_get_osd_gate(f));
    freedv_set_osd_gate(f, 1);               /* kept across the chain's switch */
    freedv_set_osd(f, 1);
    TEST_ASSERT_EQUAL_INT(1, freedv_get_osd_gate(f));
    freedv_set_osd_gate(f, 0);
    TEST_ASSERT_EQUAL_INT(0, freedv_get_osd_gate(f));
    freedv_close(f);

    unsetenv("MERCURY_OSD");
    unsetenv("MERCURY_OSD_GATE");
    modem_freedv_set_osd_gate(0);
    TEST_ASSERT_EQUAL_INT(0, modem_freedv_osd_gate());
    modem_freedv_set_osd(1);
    void *c = be->open(FREEDV_MODE_DATAC16);
    TEST_ASSERT_EQUAL_INT(1, freedv_get_osd((struct freedv *)c));
    TEST_ASSERT_EQUAL_INT(0, freedv_get_osd_gate((struct freedv *)c));
    be->close(c);
    modem_freedv_set_osd_gate(1);
    c = be->open(FREEDV_MODE_DATAC16);
    TEST_ASSERT_EQUAL_INT(1, freedv_get_osd_gate((struct freedv *)c));
    be->close(c);
    setenv("MERCURY_OSD_GATE", "0", 1);      /* the environment wins */
    TEST_ASSERT_EQUAL_INT(0, modem_freedv_osd_gate());
    c = be->open(FREEDV_MODE_DATAC16);
    TEST_ASSERT_EQUAL_INT(0, freedv_get_osd_gate((struct freedv *)c));
    be->close(c);
    modem_freedv_set_osd_gate(0);
    setenv("MERCURY_OSD_GATE", "1", 1);
    TEST_ASSERT_EQUAL_INT(1, modem_freedv_osd_gate());
    modem_freedv_set_osd(0);                 /* nothing without the chain */
    c = be->open(FREEDV_MODE_DATAC16);
    TEST_ASSERT_EQUAL_INT(0, freedv_get_osd((struct freedv *)c));
    TEST_ASSERT_EQUAL_INT(0, freedv_get_osd_gate((struct freedv *)c));
    be->close(c);
    unsetenv("MERCURY_OSD_GATE");
    TEST_ASSERT_EQUAL_INT(0, modem_freedv_osd_gate());
}

typedef struct {
    int trials, stock, stock_off, failed;
    int kb_plain, kb_chain, osd_alone, either;
    int wrong_frames, wrong_pins, wrong_pin_accepts, other_session_accepts, other_class_accepts;
    int status_mismatch;
    long crc_checks;
} tally_t;

/* ACCEPT-shaped frames at snr3k on white noise, to three receivers on the
 * same samples: none of the switches, known bits only (the plain re-decode),
 * and known bits and the chain.  Every packet the stock decode fails is
 * decoded again every way. */
static tally_t cliff(double snr3k, int trials, int wrong_per, uint64_t seed)
{
    struct freedv *tx = freedv_open(FREEDV_MODE_DATAC16);
    freedv_set_frames_per_burst(tx, 1);
    struct freedv *r_off = open_rx(0, 0), *r_kb = open_rx(1, 0), *r_osd = open_rx(1, 1);
    int cap = 4 * freedv_get_n_tx_modem_samples(tx) + 16000;
    short *buf = malloc(sizeof(short) * (size_t)cap);
    unsigned char p[NB], out[64], out_off[64], out_kb[64], wrong[14];
    tally_t t = {0};
    rng_s = seed;
    rng_w = seed ^ 0x5bd1e995ULL;
    for (int tr = 0; tr < trials; tr++) {
        fill_payload(p, 0);
        int total = make_trial(tx, snr3k, buf, p);
        freedv_set_sync(r_off, FREEDV_SYNC_UNSYNC);
        freedv_set_sync(r_kb, FREEDV_SYNC_UNSYNC);
        freedv_set_sync(r_osd, FREEDV_SYNC_UNSYNC);
        int pos = 0, got = 0, got_off = 0;
        t.trials++;
        while (pos < total) {
            int nin = freedv_nin(r_osd);
            TEST_ASSERT_EQUAL_INT(nin, freedv_nin(r_off));
            TEST_ASSERT_EQUAL_INT(nin, freedv_nin(r_kb));
            if (pos + nin > total) break;
            int nb = (int)freedv_rawdatarx(r_osd, out, buf + pos);
            int nb_off = (int)freedv_rawdatarx(r_off, out_off, buf + pos);
            int nb_kb = (int)freedv_rawdatarx(r_kb, out_kb, buf + pos);
            pos += nin;
            /* on and off decode the same, call by call */
            TEST_ASSERT_EQUAL_INT(nb_off, nb);
            TEST_ASSERT_EQUAL_INT(nb_off, nb_kb);
            if (freedv_get_rx_status(r_osd) != freedv_get_rx_status(r_off)) t.status_mismatch++;
            if (nb > 0) TEST_ASSERT_EQUAL_MEMORY(out_off, out, (size_t)nb);
            if (nb > 0 && !memcmp(out, p, NB)) got = 1;
            if (nb_off > 0 && !memcmp(out_off, p, NB)) got_off = 1;
            if (!freedv_failed_available(r_osd)) {
                TEST_ASSERT_FALSE(freedv_failed_available(r_off));
                continue;
            }
            TEST_ASSERT_FALSE(freedv_failed_available(r_off));
            TEST_ASSERT_TRUE(freedv_failed_available(r_kb));
            t.failed++;
            int a = freedv_redecode_known(r_kb, p, ACCEPT81, 14, 1, out);
            int b = freedv_redecode_known(r_osd, p, ACCEPT81, 14, 1, out_off);
            int c = freedv_redecode_osd(r_osd, out_kb);
            t.kb_plain += a != 0;
            if (b) { if (!memcmp(out_off, p, NB)) t.kb_chain++; else t.wrong_frames++; }
            if (c) { if (!memcmp(out_kb, p, NB)) t.osd_alone++; else t.wrong_frames++; }
            t.either += (a || b || c) != 0;
            /* the other class: this frame's CRC is plain, so it is not seeded */
            if (freedv_redecode_known(r_osd, p, ACCEPT81, 14, 2, out)) t.other_class_accepts++;
            for (int w = 0; w < wrong_per; w++) {
                int flips = 0;
                for (int i = 0; i < 14; i++) {
                    uint8_t f = (uint8_t)(uni_w() * 256.0) & ACCEPT81[i];
                    if (uni_w() < 0.85) f = 0;
                    wrong[i] = p[i] ^ f;
                    flips += f != 0;
                }
                if (!flips) wrong[0] = p[0] ^ 0x80;
                t.wrong_pins++;
                if (freedv_redecode_known(r_osd, wrong, ACCEPT81, 14, 1, out) ||
                    freedv_redecode_known(r_osd, wrong, ACCEPT81, 14, 2, out))
                    t.wrong_pin_accepts++;
            }
            /* another session's frame, seen by a receiver with a seed that
             * takes only seeded frames: this plain frame is not its */
            freedv_set_crc_seed(r_osd, 0x1234, 0);
            if (freedv_redecode_osd(r_osd, out) || freedv_redecode_known(r_osd, p, ACCEPT81, 14, 1, out))
                t.other_session_accepts++;
            freedv_set_crc_seed(r_osd, 0, 0);
        }
        t.stock += got;
        t.stock_off += got_off;
    }
    long calls, it, runs, checks;
    freedv_get_osd_counts(r_osd, &calls, &it, &runs, &checks, NULL, NULL);
    t.crc_checks = checks;
    free(buf);
    freedv_close(tx); freedv_close(r_off); freedv_close(r_kb); freedv_close(r_osd);
    return t;
}

/* DATAC16 at -13 dB on white noise: docs/OSD-KNOWN-BITS-FINDINGS.md Part B
 * has 784 BP failures in 5000 bursts there. */
static void test_recovers_at_the_cliff(void)
{
    int trials = OC_TSAN ? 3 : 48;
    tally_t t = cliff(-13.0, trials, OC_TSAN ? 1 : 4, 3801ULL);
    printf("    DATAC16 -13 dB, %d bursts: stock %d, failed packets %d; known bits (plain re-decode) %d, "
           "chain with ACCEPT's 81 bits %d, chain with nothing known %d; wrong frames %d; wrong pins %d accepted %d; "
           "other class accepted %d; another session's frame accepted %d; CRC checks %ld\n",
           t.trials, t.stock, t.failed, t.kb_plain, t.kb_chain, t.osd_alone, t.wrong_frames, t.wrong_pins,
           t.wrong_pin_accepts, t.other_class_accepts, t.other_session_accepts, t.crc_checks);
    TEST_ASSERT_EQUAL_INT(t.stock_off, t.stock);
    TEST_ASSERT_EQUAL_INT(0, t.status_mismatch);
    TEST_ASSERT_EQUAL_INT(0, t.wrong_frames);
    TEST_ASSERT_EQUAL_INT(0, t.wrong_pin_accepts);
    TEST_ASSERT_EQUAL_INT(0, t.other_class_accepts);
    TEST_ASSERT_EQUAL_INT(0, t.other_session_accepts);
    TEST_ASSERT_TRUE_MESSAGE(t.failed >= (OC_TSAN ? 1 : 6), "too few failed packets to say anything");
    TEST_ASSERT_TRUE_MESSAGE(t.kb_chain >= t.kb_plain, "the chain recovers fewer than the plain known-bits decode");
    TEST_ASSERT_TRUE_MESSAGE(t.kb_chain >= (OC_TSAN ? 1 : 4), "the chain recovers too few packets");
    if (!OC_TSAN) TEST_ASSERT_TRUE_MESSAGE(t.osd_alone >= 1, "nothing recovered with nothing known");
}

/* Above the cliff nothing fails, so nothing is kept or decoded again. */
static void test_strong_signal_untouched(void)
{
    tally_t t = cliff(0.0, OC_TSAN ? 1 : 4, 1, 3802ULL);
    TEST_ASSERT_EQUAL_INT(t.trials, t.stock);
    TEST_ASSERT_EQUAL_INT(0, t.failed);
    TEST_ASSERT_EQUAL_INT(0, (int)t.crc_checks);
    TEST_ASSERT_EQUAL_INT(0, t.status_mismatch);
}

/* The CRC classes with a seed: a seeded frame at the cliff is class 2; a
 * plain one is class 1 only if the instance takes plain frames. */
static void test_classes(void)
{
    struct freedv *tx = freedv_open(FREEDV_MODE_DATAC16);
    freedv_set_frames_per_burst(tx, 1);
    struct freedv *rx = open_rx(0, 1);
    int cap = 4 * freedv_get_n_tx_modem_samples(tx) + 16000;
    short *buf = malloc(sizeof(short) * (size_t)cap);
    unsigned char p[NB], out[64], o2[64];
    rng_s = 5151ULL;
    int seen[2] = {0, 0};
    for (int k = 0; k < 2; k++) {
        /* the frame's CRC is XORed with 0x1234 (seeded) the first time, plain the second */
        fill_payload(p, k == 0 ? 0x1234 : 0);
        int total = make_trial(tx, 99.0, buf, p);
        /* a receiver whose seed is another one: the stock decode refuses
         * the frame, and the chain decodes it again by its own rule */
        freedv_set_crc_seed(rx, k == 0 ? 0x4321 : 0x1234, 0);
        freedv_set_sync(rx, FREEDV_SYNC_UNSYNC);
        int pos = 0;
        while (pos < total) {
            int nin = freedv_nin(rx);
            if (pos + nin > total) break;
            int nb = (int)freedv_rawdatarx(rx, out, buf + pos);
            pos += nin;
            TEST_ASSERT_EQUAL_INT(0, nb);
            if (!freedv_failed_available(rx)) continue;
            seen[k]++;
            TEST_ASSERT_EQUAL_INT(0, freedv_redecode_osd(rx, o2));          /* neither class is its own */
            freedv_set_crc_seed(rx, k == 0 ? 0x1234 : 0x4321, 1);            /* now the frame's seed */
            int cls = freedv_redecode_osd(rx, o2);
            TEST_ASSERT_EQUAL_INT(k == 0 ? 2 : 1, cls);                       /* plain frames count as class 1 */
            TEST_ASSERT_EQUAL_MEMORY(p, o2, NB);
            freedv_set_crc_seed(rx, 0, 0);
        }
    }
    TEST_ASSERT_TRUE(seen[0] >= 1 && seen[1] >= 1);
    free(buf);
    freedv_close(tx); freedv_close(rx);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_off_by_default);
    RUN_TEST(test_backend_switch);
    RUN_TEST(test_gate_switch);
    RUN_TEST(test_strong_signal_untouched);
    RUN_TEST(test_classes);
    RUN_TEST(test_recovers_at_the_cliff);
    return UNITY_END();
}
