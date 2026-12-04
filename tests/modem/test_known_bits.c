/* test_known_bits -- decoding a failed packet again with the payload bits the
 * receiver already knows pinned (freedv_set_known_bits,
 * freedv_redecode_known; docs/improvements/05 and 38).
 *
 * What must hold:
 *  - it is off unless asked for, and off keeps nothing;
 *  - the kept soft bits are in the decoder's order with positive meaning 0,
 *    payload bits MSB first (the sign and the bit order a pin must use);
 *  - on, the receive path decodes exactly what it decodes off: same frames,
 *    same status, call by call (it only keeps a copy);
 *  - a DATAC16 packet at the cliff that fails the stock decode decodes with
 *    the bits a caller knows of an ACCEPT pinned (81 of 112, Part A of
 *    docs/OSD-KNOWN-BITS-FINDINGS.md), to the frame sent;
 *  - wrong pins never deliver a frame;
 *  - only the CRC class asked for is accepted.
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

#include "unity.h"
#include "freedv_api.h"
#include "modem_freedv.h"
#include "interldpc.h"
#include "ldpc_codes.h"
#include "mpdecode_core.h"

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

void setUp(void) {}
void tearDown(void) {}

static uint64_t rng_s, rng_w;
static double uni_from(uint64_t *st)
{
    *st ^= *st >> 12; *st ^= *st << 25; *st ^= *st >> 27;
    return (double)((*st * 2685821657736338717ULL) >> 11) / 9007199254740992.0;
}
/* the channel and the payloads */
static double uni(void) { return uni_from(&rng_s); }
/* the wrong pins: a stream of their own, so that how many are tried never
 * moves the bursts */
static double uni_w(void) { return uni_from(&rng_w); }
static double gauss(void)
{
    double u = uni(), v = uni();
    if (u < 1e-300) u = 1e-300;
    return sqrt(-2.0 * log(u)) * cos(2.0 * M_PI * v);
}

#define PEAK 4000.0
#define NB 16          /* DATAC16: 14 payload bytes and the CRC16 */

/* What a caller knows of an ACCEPT before it decodes one (Part A of
 * docs/OSD-KNOWN-BITS-FINDINGS.md: 81 bits). */
static const uint8_t ACCEPT81[14] = {0xec, 0xff, 0xff, 0xff, 0xff, 0xff, 0x00,
                                     0x00, 0xf0, 0x00, 0xff, 0xff, 0xff, 0xff};

/* A burst of `payload` (NB bytes, CRC included) at snr3k dB on white noise,
 * scaled to a peak of PEAK, with a lead and a tail of noise.  No noise at all
 * for snr3k >= 99. */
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

static struct freedv *open_rx(int kb)
{
    struct freedv *rx = freedv_open(FREEDV_MODE_DATAC16);
    TEST_ASSERT_NOT_NULL(rx);
    freedv_set_frames_per_burst(rx, 1);
    freedv_set_known_bits(rx, kb);
    return rx;
}

static void test_off_by_default(void)
{
    struct freedv *f = freedv_open(FREEDV_MODE_DATAC16);
    TEST_ASSERT_NOT_NULL(f);
    TEST_ASSERT_EQUAL_INT(0, freedv_get_known_bits(f));
    TEST_ASSERT_EQUAL_INT(0, freedv_failed_available(f));
    freedv_set_known_bits(f, 1);
    TEST_ASSERT_EQUAL_INT(1, freedv_get_known_bits(f));
    freedv_set_known_bits(f, 0);
    TEST_ASSERT_EQUAL_INT(0, freedv_get_known_bits(f));
    freedv_close(f);
}

/* The packet r just failed (its CRC XORed with 0x1234, r without a seed):
 * pinned right it decodes, and the CRC still refuses it, in either class --
 * a pin never stands in for the CRC.  With r taking that seed it is a seeded
 * frame, and only as one. */
static void check_pins(struct freedv *r, const unsigned char *p)
{
    uint8_t mask[14], out[64];
    memset(mask, 0xff, sizeof(mask));
    TEST_ASSERT_EQUAL_INT(0, freedv_redecode_known(r, p, mask, 14, 1, out));
    TEST_ASSERT_EQUAL_INT(0, freedv_redecode_known(r, p, mask, 14, 2, out));
    freedv_set_crc_seed(r, 0x1234, 1);
    TEST_ASSERT_EQUAL_INT(0, freedv_redecode_known(r, p, mask, 14, 1, out));
    TEST_ASSERT_EQUAL_INT(2, freedv_redecode_known(r, p, mask, 14, 2, out));
    TEST_ASSERT_EQUAL_MEMORY(p, out, NB);
    /* the payload pinned and one bit wrong: refused */
    uint8_t w[14];
    memcpy(w, p, 14);
    w[5] ^= 0x10;
    TEST_ASSERT_EQUAL_INT(0, freedv_redecode_known(r, w, mask, 14, 2, out));
    /* nothing pinned is the decode that failed: not run again */
    memset(mask, 0, sizeof(mask));
    TEST_ASSERT_EQUAL_INT(0, freedv_redecode_known(r, p, mask, 14, 2, out));
    freedv_set_crc_seed(r, 0, 0);
}

/* A clean burst whose CRC is wrong: the LDPC decode is perfect and the packet
 * still fails, so its soft bits are kept, and their signs are the codeword's
 * bits -- positive meaning 0, payload bits first and MSB first. */
static void test_sign_and_bit_order(void)
{
    struct freedv *tx = freedv_open(FREEDV_MODE_DATAC16);
    freedv_set_frames_per_burst(tx, 1);
    struct freedv *rx = open_rx(1), *rx_off = open_rx(0);
    struct LDPC L;
    ldpc_codes_setup(&L, "H_256_768_22");
    set_data_bits_per_frame(&L, NB * 8);
    TEST_ASSERT_EQUAL_INT(640, L.coded_bits_per_frame);

    rng_s = 7001ULL;
    unsigned char p[NB];
    fill_payload(p, 0x1234);           /* a CRC no receiver here accepts */
    int cap = 4 * freedv_get_n_tx_modem_samples(tx) + 16000;
    short *buf = malloc(sizeof(short) * (size_t)cap);
    int total = make_trial(tx, 99.0, buf, p);

    int failed = 0, failed_off = 0, after = 0;
    float llr[1024];
    unsigned char out[64];
    for (int k = 0; k < 2; k++) {
        struct freedv *r = k ? rx_off : rx;
        int pos = 0;
        while (pos < total) {
            int nin = freedv_nin(r);
            if (pos + nin > total) break;
            int nb = (int)freedv_rawdatarx(r, out, buf + pos);
            pos += nin;
            TEST_ASSERT_EQUAL_INT(0, nb);
            if (!freedv_failed_available(r)) {
                after += failed && !k;
                continue;
            }
            if (k) { failed_off++; continue; }
            failed++;
            TEST_ASSERT_EQUAL_INT(640, freedv_get_failed_llrs(r, llr, 1024));
            check_pins(r, p);
        }
    }
    TEST_ASSERT_EQUAL_INT(1, failed);
    TEST_ASSERT_TRUE(after > 0);               /* the next call drops it */
    TEST_ASSERT_EQUAL_INT(0, failed_off);      /* off: nothing kept */
    TEST_ASSERT_EQUAL_INT(0, freedv_get_failed_llrs(rx_off, llr, 1024));

    unsigned char bits[NB * 8];
    int cw[640];
    freedv_unpack(bits, p, NB * 8);
    ldpc_encode_frame(&L, cw, bits);
    for (int i = 0; i < NB * 8; i++) TEST_ASSERT_EQUAL_INT(bits[i], cw[i]);
    int wrong = 0;
    for (int i = 0; i < 640; i++) wrong += (llr[i] < 0.0f) != (cw[i] != 0);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wrong, "sign(llr) is not the codeword: positive must mean 0, MSB first");

    free(buf);
    freedv_close(tx); freedv_close(rx); freedv_close(rx_off);
}

typedef struct {
    int trials, stock, stock_off, failed, recovered, recovered_wrong, wrong_pins, wrong_accepts;
    int status_mismatch;
} tally_t;

/* ACCEPT-shaped frames (ACCEPT81 positions; the values are those sent, i.e.
 * a right prediction) at snr3k on white noise, to a receiver with known bits
 * and one without, the same samples.  Every packet the first fails is
 * decoded again with the right pins, and with `wrong_per` patterns of wrong
 * pins (at least one pinned bit flipped). */
static tally_t cliff(double snr3k, int trials, int wrong_per, uint64_t seed)
{
    struct freedv *tx = freedv_open(FREEDV_MODE_DATAC16);
    freedv_set_frames_per_burst(tx, 1);
    struct freedv *rx = open_rx(1), *rx_off = open_rx(0);
    int cap = 4 * freedv_get_n_tx_modem_samples(tx) + 16000;
    short *buf = malloc(sizeof(short) * (size_t)cap);
    unsigned char p[NB], out[64], out_off[64], wrong[14];
    tally_t t = {0};
    rng_s = seed;
    rng_w = seed ^ 0x5bd1e995ULL;
    for (int tr = 0; tr < trials; tr++) {
        fill_payload(p, 0);
        int total = make_trial(tx, snr3k, buf, p);
        freedv_set_sync(rx, FREEDV_SYNC_UNSYNC);
        freedv_set_sync(rx_off, FREEDV_SYNC_UNSYNC);
        int pos = 0, got = 0, got_off = 0;
        t.trials++;
        while (pos < total) {
            int nin = freedv_nin(rx);
            TEST_ASSERT_EQUAL_INT(nin, freedv_nin(rx_off));
            if (pos + nin > total) break;
            int nb = (int)freedv_rawdatarx(rx, out, buf + pos);
            int nb_off = (int)freedv_rawdatarx(rx_off, out_off, buf + pos);
            pos += nin;
            /* on and off decode the same, call by call */
            TEST_ASSERT_EQUAL_INT(nb_off, nb);
            if (freedv_get_rx_status(rx) != freedv_get_rx_status(rx_off)) t.status_mismatch++;
            if (nb > 0) TEST_ASSERT_EQUAL_MEMORY(out_off, out, (size_t)nb);
            if (nb > 0 && !memcmp(out, p, NB)) got = 1;
            if (nb_off > 0 && !memcmp(out_off, p, NB)) got_off = 1;
            if (!freedv_failed_available(rx)) continue;
            TEST_ASSERT_FALSE(freedv_failed_available(rx_off));
            t.failed++;
            int cls = freedv_redecode_known(rx, p, ACCEPT81, 14, 1, out);
            if (cls) {
                if (!memcmp(out, p, NB)) t.recovered++;
                else t.recovered_wrong++;
            }
            for (int w = 0; w < wrong_per; w++) {
                int flips = 0;
                for (int i = 0; i < 14; i++) {
                    uint8_t f = (uint8_t)(uni_w() * 256.0) & ACCEPT81[i];
                    if (uni_w() < 0.85) f = 0;    /* a few wrong bits, not half of them */
                    wrong[i] = p[i] ^ f;
                    flips += f != 0;
                }
                if (!flips) wrong[0] = p[0] ^ 0x80;
                t.wrong_pins++;
                if (freedv_redecode_known(rx, wrong, ACCEPT81, 14, 1, out) ||
                    freedv_redecode_known(rx, wrong, ACCEPT81, 14, 2, out))
                    t.wrong_accepts++;
            }
        }
        t.stock += got;
        t.stock_off += got_off;
    }
    free(buf);
    freedv_close(tx); freedv_close(rx); freedv_close(rx_off);
    return t;
}

/* DATAC16 at -13 dB SNR3k on white noise: Part B measured 784 BP failures in
 * 5000 bursts there, 78 % of them recovered with ACCEPT's 81 bits pinned
 * (docs/osd-known-bits-results/RESULTS.md).  The first 2 bursts of this seed
 * hold 2 failed packets, both recovered (x86-64): those alone under TSan. */
static void test_recovers_at_the_cliff(void)
{
    int trials = KB_TSAN ? 2 : 32;
    tally_t t = cliff(-13.0, trials, KB_TSAN ? 1 : 8, 3801ULL);
    printf("    DATAC16 -13 dB, %d bursts: stock %d, failed packets %d, recovered %d (wrong %d); "
           "wrong pins %d, accepted %d\n",
           t.trials, t.stock, t.failed, t.recovered, t.recovered_wrong, t.wrong_pins, t.wrong_accepts);
    TEST_ASSERT_EQUAL_INT(t.stock_off, t.stock);
    TEST_ASSERT_EQUAL_INT(0, t.status_mismatch);
    TEST_ASSERT_EQUAL_INT(0, t.recovered_wrong);
    TEST_ASSERT_EQUAL_INT(0, t.wrong_accepts);
    /* half of what x86-64 recovers leaves room for another platform's
     * arithmetic */
    TEST_ASSERT_TRUE_MESSAGE(t.recovered >= (KB_TSAN ? 1 : 2), "known bits recover too few packets");
}

/* Above the cliff nothing fails, so nothing is kept or decoded again. */
static void test_strong_signal_untouched(void)
{
    tally_t t = cliff(0.0, KB_TSAN ? 1 : 4, 1, 3802ULL);
    TEST_ASSERT_EQUAL_INT(t.trials, t.stock);
    TEST_ASSERT_EQUAL_INT(t.trials, t.stock_off);
    TEST_ASSERT_EQUAL_INT(0, t.failed);
    TEST_ASSERT_EQUAL_INT(0, t.status_mismatch);
}

/* The switch, through the FreeDV backend as the modem opens its instances:
 * off unless asked for (ini or MERCURY_KNOWN_BITS, which wins), and then
 * only on the control mode's instances, whose frames the ARQ predicts.  A
 * failed packet reaches kb_redecode only from an instance that kept it. */
static void test_backend_switch(void)
{
    const modem_backend_t *be = &modem_backend_freedv;
    TEST_ASSERT_NOT_NULL(be->kb_failed);
    TEST_ASSERT_NOT_NULL(be->kb_redecode);
    unsetenv("MERCURY_KNOWN_BITS");
    TEST_ASSERT_EQUAL_INT(0, modem_freedv_known_bits());
    void *c = be->open(FREEDV_MODE_DATAC16);
    TEST_ASSERT_EQUAL_INT(0, freedv_get_known_bits((struct freedv *)c));
    TEST_ASSERT_EQUAL_INT(0, be->kb_failed(c));
    be->close(c);

    modem_freedv_set_known_bits(1);
    TEST_ASSERT_EQUAL_INT(1, modem_freedv_known_bits());
    c = be->open(FREEDV_MODE_DATAC16);
    void *p = be->open(FREEDV_MODE_DATAC1);
    TEST_ASSERT_EQUAL_INT(1, freedv_get_known_bits((struct freedv *)c));
    TEST_ASSERT_EQUAL_INT(0, freedv_get_known_bits((struct freedv *)p));
    be->close(c);
    be->close(p);

    setenv("MERCURY_KNOWN_BITS", "0", 1);           /* the environment wins */
    TEST_ASSERT_EQUAL_INT(0, modem_freedv_known_bits());
    modem_freedv_set_known_bits(0);
    setenv("MERCURY_KNOWN_BITS", "1", 1);
    TEST_ASSERT_EQUAL_INT(1, modem_freedv_known_bits());
    unsetenv("MERCURY_KNOWN_BITS");
    TEST_ASSERT_EQUAL_INT(0, modem_freedv_known_bits());
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_off_by_default);
    RUN_TEST(test_backend_switch);
    RUN_TEST(test_sign_and_bit_order);
    RUN_TEST(test_recovers_at_the_cliff);
    RUN_TEST(test_strong_signal_untouched);
    return UNITY_END();
}
