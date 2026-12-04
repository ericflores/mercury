/* test_ldpc_fast_switch -- the flat LDPC decoder behind its switch
 * (modem_freedv_set_ldpc_fast / MERCURY_LDPC_FAST, docs/improvements/39).
 *
 * What must hold:
 *  - off unless asked for, and with it off an instance never builds a flat
 *    decoder (the stock path is exactly the code that was there before);
 *  - the switch reaches instances opened through the FreeDV backend, the
 *    environment wins over the ini setter, and MERCURY_RX_ALL turns it on
 *    unless MERCURY_LDPC_FAST=0;
 *  - on, real bursts of DATAC1 and DATAC16 near their cliffs come out of
 *    freedv_rawdatarx() with the same bytes, the same status, parity-check
 *    count and LDPC iteration count as with it off, frame for frame.
 *
 * Both receivers of a trial are fed the same samples; noise is a seeded
 * generator, so the counts are the same on every run.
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
#include "fp_exact.h"
#include "freedv_api.h"
#include "modem_freedv.h"
#include "modem_backend.h"

void setUp(void) {}
void tearDown(void) {}

static uint64_t rng_s = 20261202ULL;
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

static int make_burst(struct freedv *tx, double snr3k, short *buf)
{
    int nbytes = freedv_get_bits_per_modem_frame(tx) / 8;
    int ntx = freedv_get_n_tx_modem_samples(tx);
    unsigned char payload[2048];
    short *b = malloc(sizeof(short) * (size_t)(4 * ntx));
    for (int i = 0; i < nbytes - 2; i++) payload[i] = (unsigned char)(uni() * 256.0);
    uint16_t crc = freedv_gen_crc16(payload, nbytes - 2);
    payload[nbytes - 2] = (unsigned char)(crc >> 8);
    payload[nbytes - 1] = (unsigned char)(crc & 0xff);
    int n = freedv_rawdatapreambletx(tx, b);
    freedv_rawdatatx(tx, b + n, payload);
    n += ntx;
    n += freedv_rawdatapostambletx(tx, b + n);
    double ps = 0.0, pk = 0.0;
    for (int i = 0; i < n; i++) {
        ps += (double)b[i] * b[i];
        if (fabs((double)b[i]) > pk) pk = fabs((double)b[i]);
    }
    double g = PEAK / pk;
    ps = ps / n * g * g;
    double sigma = sqrt(ps / (pow(10.0, snr3k / 10.0) * (3000.0 / 4000.0)));
    int lead = 3200, total = lead + n + n;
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

struct result {
    int frames;          /* packets finished (decoded or not) */
    int ok;              /* CRC valid */
    int sum_iters, sum_pcc;
    unsigned long hash;  /* of every delivered byte, status and stat */
    unsigned long okhash; /* of the frames that passed: their bytes only */
};

static void mix(struct result *r, unsigned long v) { r->hash = r->hash * 1099511628211UL + v + 1; }

static void run_rx(struct freedv *rx, const short *buf, int total, struct result *r)
{
    unsigned char out[2048];
    short chunk[8192];
    int pos = 0;
    freedv_set_sync(rx, FREEDV_SYNC_UNSYNC);
    while (pos < total) {
        int nin = freedv_nin(rx);
        if (nin > 8192) break;
        for (int i = 0; i < nin; i++) chunk[i] = pos + i < total ? buf[pos + i] : 0;
        pos += nin;
        int nb = (int)freedv_rawdatarx(rx, out, chunk);
        int st = freedv_get_rx_status(rx);
        if (st & (FREEDV_RX_BITS | FREEDV_RX_BIT_ERRORS)) {
            struct freedv_rx_frame_stats fs;
            memset(&fs, 0, sizeof(fs));
            freedv_get_rx_frame_stats(rx, &fs);
            r->frames++;
            r->ok += fs.ok;
            r->sum_iters += fs.iters;
            r->sum_pcc += fs.pcc;
            mix(r, (unsigned long)st);
            mix(r, (unsigned long)fs.iters);
            mix(r, (unsigned long)fs.pcc);
            mix(r, (unsigned long)fs.path);
            mix(r, (unsigned long)nb);
            for (int i = 0; i < nb; i++) mix(r, out[i]);
            if (fs.ok) {
                unsigned long h = r->hash;
                r->hash = r->okhash;
                mix(r, (unsigned long)nb);
                for (int i = 0; i < nb; i++) mix(r, out[i]);
                r->okhash = r->hash;
                r->hash = h;
            }
        }
    }
}

static const modem_backend_t *BE;

static void test_default_off_and_never_built(void)
{
    unsetenv("MERCURY_LDPC_FAST");
    unsetenv("MERCURY_RX_ALL");
    void *c = BE->open(FREEDV_MODE_DATAC16);
    TEST_ASSERT_NOT_NULL(c);
    struct freedv *f = (struct freedv *)c;
    TEST_ASSERT_EQUAL_INT(0, freedv_get_ldpc_fast(f));
    /* decode noise through it: off, the flat decoder is never built */
    short buf[64000];
    int nin = freedv_nin(f);
    for (int i = 0; i < 40; i++) {
        for (int k = 0; k < nin && k < 8192; k++) buf[k] = (short)(300.0 * gauss());
        freedv_rawdatarx(f, (unsigned char[2048]){0}, buf);
        nin = freedv_nin(f);
    }
    TEST_ASSERT_EQUAL_INT(0, freedv_ldpc_flat_built(f));
    BE->close(c);
}

static void test_switch_reaches_backend_instances(void)
{
    unsetenv("MERCURY_LDPC_FAST");
    unsetenv("MERCURY_RX_ALL");
    modem_freedv_set_ldpc_fast(1);
    int modes[] = { FREEDV_MODE_DATAC16, FREEDV_MODE_DATAC1, FREEDV_MODE_DATAC3,
                    FREEDV_MODE_DATAC17 };
    for (unsigned i = 0; i < sizeof(modes) / sizeof(modes[0]); i++) {
        void *c = BE->open(modes[i]);
        TEST_ASSERT_NOT_NULL(c);
        TEST_ASSERT_EQUAL_INT(1, freedv_get_ldpc_fast((struct freedv *)c));
        TEST_ASSERT_EQUAL_INT(0, freedv_ldpc_flat_built((struct freedv *)c)); /* lazy */
        BE->close(c);
    }
    setenv("MERCURY_LDPC_FAST", "0", 1); /* the environment wins */
    void *c = BE->open(FREEDV_MODE_DATAC1);
    TEST_ASSERT_EQUAL_INT(0, freedv_get_ldpc_fast((struct freedv *)c));
    BE->close(c);
    modem_freedv_set_ldpc_fast(0);
    setenv("MERCURY_LDPC_FAST", "1", 1);
    c = BE->open(FREEDV_MODE_DATAC1);
    TEST_ASSERT_EQUAL_INT(1, freedv_get_ldpc_fast((struct freedv *)c));
    BE->close(c);
    unsetenv("MERCURY_LDPC_FAST");
    c = BE->open(FREEDV_MODE_DATAC1);
    TEST_ASSERT_EQUAL_INT(0, freedv_get_ldpc_fast((struct freedv *)c));
    BE->close(c);
    /* MERCURY_RX_ALL turns it on, MERCURY_LDPC_FAST=0 still wins */
    setenv("MERCURY_RX_ALL", "1", 1);
    c = BE->open(FREEDV_MODE_DATAC1);
    TEST_ASSERT_EQUAL_INT(1, freedv_get_ldpc_fast((struct freedv *)c));
    BE->close(c);
    setenv("MERCURY_LDPC_FAST", "0", 1);
    c = BE->open(FREEDV_MODE_DATAC1);
    TEST_ASSERT_EQUAL_INT(0, freedv_get_ldpc_fast((struct freedv *)c));
    BE->close(c);
    unsetenv("MERCURY_LDPC_FAST");
    unsetenv("MERCURY_RX_ALL");
}

/* Bursts of `mode` at each SNR in snrs[], decoded with the switch off and on. */
static void identical_on_bursts(int mode, const double *snrs, int nsnr, int per_snr)
{
    struct freedv *tx = freedv_open(mode);
    struct freedv *a = freedv_open(mode);
    struct freedv *b = freedv_open(mode);
    TEST_ASSERT_NOT_NULL(tx);
    TEST_ASSERT_NOT_NULL(a);
    TEST_ASSERT_NOT_NULL(b);
    freedv_set_frames_per_burst(a, 1);
    freedv_set_frames_per_burst(b, 1);
    freedv_set_ldpc_early_stop(a, 0);
    freedv_set_ldpc_early_stop(b, 0);
    freedv_set_ldpc_fast(a, 0);
    freedv_set_ldpc_fast(b, 1);
    short *buf = malloc(sizeof(short) * 400000);
    struct result ra, rb;
    memset(&ra, 0, sizeof(ra));
    memset(&rb, 0, sizeof(rb));
    for (int s = 0; s < nsnr; s++)
        for (int t = 0; t < per_snr; t++) {
            int total = make_burst(tx, snrs[s], buf);
            run_rx(a, buf, total, &ra);
            run_rx(b, buf, total, &rb);
        }
    char msg[200];
    snprintf(msg, sizeof(msg), "mode %d: frames %d vs %d, ok %d vs %d, iters %d vs %d, pcc %d vs %d", mode,
             ra.frames, rb.frames, ra.ok, rb.ok, ra.sum_iters, rb.sum_iters, ra.sum_pcc, rb.sum_pcc);
    printf("# %s\n", msg);
    TEST_ASSERT_TRUE_MESSAGE(ra.frames > 0, msg);
    TEST_ASSERT_EQUAL_INT_MESSAGE(ra.frames, rb.frames, msg);
    TEST_ASSERT_EQUAL_INT_MESSAGE(ra.ok, rb.ok, msg);
    if (FP_EXACT) {
        TEST_ASSERT_EQUAL_INT_MESSAGE(ra.sum_iters, rb.sum_iters, msg);
        TEST_ASSERT_EQUAL_INT_MESSAGE(ra.sum_pcc, rb.sum_pcc, msg);
        TEST_ASSERT_TRUE_MESSAGE(ra.hash == rb.hash, msg);
    } else {   /* x87 (fp_exact.h): the same frames delivered, iterations within one a frame */
        TEST_ASSERT_TRUE_MESSAGE(ra.okhash == rb.okhash, msg);
        TEST_ASSERT_TRUE_MESSAGE(abs(ra.sum_iters - rb.sum_iters) <= ra.frames, msg);
    }
    /* near the cliff: some frames are right and the decode needed iterations */
    TEST_ASSERT_TRUE_MESSAGE(ra.ok > 0, msg);
    TEST_ASSERT_TRUE_MESSAGE(ra.sum_iters > ra.frames, msg);
    TEST_ASSERT_EQUAL_INT(0, freedv_ldpc_flat_built(a));
    TEST_ASSERT_EQUAL_INT(1, freedv_ldpc_flat_built(b));
    free(buf);
    freedv_close(tx);
    freedv_close(a);
    freedv_close(b);
}

static void test_datac1_near_cliff(void)
{
#if defined(__SANITIZE_THREAD__)
    static const double snr[] = { 2.0 };
    identical_on_bursts(FREEDV_MODE_DATAC1, snr, 1, 2);
#else
    static const double snr[] = { 0.5, 1.5, 2.5 };
    identical_on_bursts(FREEDV_MODE_DATAC1, snr, 3, 3);
#endif
}

static void test_datac16_near_cliff(void)
{
#if defined(__SANITIZE_THREAD__)
    static const double snr[] = { -9.0 };
    identical_on_bursts(FREEDV_MODE_DATAC16, snr, 1, 3);
#else
    static const double snr[] = { -10.5, -9.0, -7.5 };
    identical_on_bursts(FREEDV_MODE_DATAC16, snr, 3, 6);
#endif
}

int main(void)
{
    BE = &modem_backend_freedv;
    UNITY_BEGIN();
    RUN_TEST(test_default_off_and_never_built);
    RUN_TEST(test_switch_reaches_backend_instances);
    RUN_TEST(test_datac1_near_cliff);
    RUN_TEST(test_datac16_near_cliff);
    return UNITY_END();
}
