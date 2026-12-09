/* The receive-side audio filters (notch, impulse blanker, band-stop detector)
 * against the signals the 1.9.26 ladders added.
 *
 * Each filter's own test proves "Mercury's own signals never engage it" for
 * the signals that existed when it was written (DATAC1/3/4/15/16/17, QAM16C2
 * and the MFSK floor).  1.9.26 added rungs none of them had seen:
 *
 *   BW2300/BW2750  PSK3      three differential-QPSK carriers at 900, 1500 and
 *                            2100 Hz, 100 baud each (modem/psk): three narrow
 *                            humps in a wide passband, the very shape the
 *                            band-stop detector looks for
 *                  MFSK_W2   the 2 kHz MFSK rung
 *   BW500          DATAN1, QAM16N1, QAM16N2
 *   BW2750         DATAC17W, QAM16C2W (44 carriers)
 *
 * This file runs all three filters over back-to-back bursts of each, and of
 * the three older MFSK geometries through their backend (the notch's own test
 * only has synthetic hopping tones, the blanker's has no MFSK at all):
 *
 *  - notch: never engages; the audio comes out bit for bit;
 *  - blanker, at threshold 6 and at the recommended 8: fewer than 0.01 % of a
 *    burst's samples blanked, never suspended;
 *  - band-stop detector: never engages with the gate the modem applies
 *    (modem.c, rx_thread()): the wide OFDM rungs run ungated; the narrow OFDM
 *    rungs and the MFSK geometries are kept out while their decoder is in
 *    sync; PSK3 is kept out for as long as the payload decoder is bound to
 *    it, because its backend never reports sync (modem_psk.c: a frame is
 *    found only once it has ended).  What each gate is worth is printed, not
 *    asserted, as in test_rx_bandstop.c: ungated, back-to-back PSK3 engages
 *    the detector on its 900 Hz carrier within 5 s, which is why the modem
 *    gates it by mode.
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

#include "unity.h"
#include "freedv_api.h"
#include "modem_backend.h"
#include "modem_mfsk.h"
#include "modem_psk.h"
#include "rx_bandstop.h"
#include "rx_blanker.h"
#include "rx_notch.h"

void setUp(void) {}
void tearDown(void) {}

#define FS 8000

static uint64_t rng_s = 88172645463325252ULL;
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
static int16_t clip16(double v)
{
    if (v > 32767.0) v = 32767.0;
    if (v < -32768.0) v = -32768.0;
    return (int16_t)lrint(v);
}

/* ---- the signals ---- */

typedef struct {
    const char *name;
    int mode;
    int kind;        /* 0: OFDM through freedv, 1: MFSK backend, 2: PSK backend */
    int gate;        /* how modem.c keeps it out of the detector */
} own_sig_t;

enum { GATE_NONE,   /* a wide OFDM rung (bandstop_wide_mode()): the detector runs on it */
       GATE_SYNC,   /* out while its decoder is in sync: here, while a burst is on */
       GATE_MODE }; /* out while the payload decoder is bound to it: here, always */

static const own_sig_t sigs[] = {
    { "PSK3", MERCURY_MODE_PSK3, 2, GATE_MODE },
    { "MFSK_W2", MERCURY_MODE_MFSK_W2, 1, GATE_SYNC },
    { "MFSK", MERCURY_MODE_MFSK, 1, GATE_SYNC },
    { "MFSK_N16", MERCURY_MODE_MFSK_N16, 1, GATE_SYNC },
    { "MFSK_N32", MERCURY_MODE_MFSK_N32, 1, GATE_SYNC },
    { "DATAN1", FREEDV_MODE_DATAN1, 0, GATE_SYNC },
    { "QAM16N1", FREEDV_MODE_QAM16N1, 0, GATE_SYNC },
    { "QAM16N2", FREEDV_MODE_QAM16N2, 0, GATE_SYNC },
    { "DATAC17W", FREEDV_MODE_DATAC17W, 0, GATE_NONE },
    { "QAM16C2W", FREEDV_MODE_QAM16C2W, 0, GATE_NONE },
};
#define NSIG (sizeof(sigs) / sizeof(sigs[0]))

enum { TRAIN_S = 60, TRAIN_N = TRAIN_S * FS, BURST_CAP = 60 * FS };
static int16_t burst[BURST_CAP];
static int16_t train[TRAIN_N], work[TRAIN_N + FS];
static uint8_t flag[TRAIN_N]; /* 1: inside a burst */

/* One burst (preamble, one frame, postamble) with a random payload. */
static int one_burst(const own_sig_t *s, void *h)
{
    int n = 0;
    if (s->kind == 0) {
        struct freedv *tx = h;
        int nbytes = freedv_get_bits_per_modem_frame(tx) / 8;
        unsigned char payload[2048];
        for (int i = 0; i < nbytes - 2; i++) payload[i] = (unsigned char)(uni() * 256.0);
        uint16_t crc = freedv_gen_crc16(payload, nbytes - 2);
        payload[nbytes - 2] = (unsigned char)(crc >> 8);
        payload[nbytes - 1] = (unsigned char)(crc & 0xff);
        n = freedv_rawdatapreambletx(tx, burst);
        freedv_rawdatatx(tx, burst + n, payload);
        n += freedv_get_n_tx_modem_samples(tx);
        n += freedv_rawdatapostambletx(tx, burst + n);
    } else {
        const modem_backend_t *be = s->kind == 1 ? &modem_backend_mfsk : &modem_backend_psk;
        int fb = be->bits_per_frame(h) / 8;
        uint8_t frame[2048];
        for (int i = 0; i < fb - 2; i++) frame[i] = (uint8_t)(uni() * 256.0);
        uint16_t c = freedv_gen_crc16(frame, fb - 2);
        frame[fb - 2] = (uint8_t)(c >> 8);
        frame[fb - 1] = (uint8_t)(c & 0xff);
        n += be->preamble_tx(h, burst + n);
        n += be->rawdata_tx(h, burst + n, frame);
        n += be->postamble_tx(h, burst + n);
    }
    TEST_ASSERT_TRUE(n > 0 && n <= BURST_CAP);
    return n;
}

/* Back-to-back bursts (100 ms gaps) at `peak`, for up to `seconds`; noise of
 * standard deviation `sigma` over everything.  Returns the samples filled. */
static int fill_train(const own_sig_t *s, double peak, double sigma, int seconds)
{
    void *h;
    const modem_backend_t *be = s->kind == 1 ? &modem_backend_mfsk : &modem_backend_psk;
    if (s->kind == 0) {
        h = freedv_open(s->mode);
        TEST_ASSERT_NOT_NULL_MESSAGE(h, s->name);
        freedv_set_frames_per_burst(h, 1);
    } else {
        h = be->open(s->mode);
        TEST_ASSERT_NOT_NULL_MESSAGE(h, s->name);
        be->configure(h, 1, 0);
    }
    int cap = seconds * FS, pos = 0, gap = FS / 10, nb = 0;
    memset(flag, 0, sizeof(flag));
    for (;;) {
        int n = one_burst(s, h);
        if (pos + n + gap > cap) break;
        double pk = 0.0;
        for (int i = 0; i < n; i++) if (fabs((double)burst[i]) > pk) pk = fabs((double)burst[i]);
        for (int i = 0; i < n; i++) { train[pos + i] = clip16(burst[i] * peak / pk); flag[pos + i] = 1; }
        pos += n;
        for (int i = 0; i < gap; i++) train[pos + i] = 0;
        pos += gap;
        nb++;
    }
    if (s->kind == 0) freedv_close(h); else be->close(h);
    TEST_ASSERT_TRUE_MESSAGE(nb >= 1, s->name); /* the longest burst here (MFSK_N16) is 16 s */
    for (int i = 0; i < pos; i++) train[i] = clip16(train[i] + sigma * gauss());
    return pos;
}

/* The noise deviation that puts the bursts at SNR3k snr_db. */
static double sigma_for(int n, double snr_db)
{
    double ps = 0.0;
    long cnt = 0;
    for (int i = 0; i < n; i++)
        if (flag[i]) { ps += (double)train[i] * train[i]; cnt++; }
    ps /= (double)(cnt > 0 ? cnt : 1);
    return sqrt(ps / (pow(10.0, snr_db / 10.0) * (3000.0 / (FS / 2.0))));
}

/* ---- 1: the notch ---- */

static void test_notch_never_engages(void)
{
    static rx_notch_t g;
    for (unsigned k = 0; k < NSIG; k++) {
        int n = fill_train(&sigs[k], 12000.0, 30.0, 40);
        memcpy(work, train, sizeof(int16_t) * (size_t)n);
        rx_notch_init(&g, true, FS);
        for (int pos = 0; pos < n; pos += 160) rx_notch_process(&g, work + pos, n - pos < 160 ? n - pos : 160);
        char msg[96];
        snprintf(msg, sizeof(msg), "%s: %.1f s of bursts engaged the notch", sigs[k].name, n / (double)FS);
        TEST_ASSERT_EQUAL_UINT64_MESSAGE(0, g.engaged, msg);
        TEST_ASSERT_EQUAL_MEMORY_MESSAGE(train, work, sizeof(int16_t) * (size_t)n, msg);
    }
}

/* ---- 2: the blanker ---- */

/* A second of noise 40 dB under the bursts, then the train: the sudden start
 * and each burst's own peaks must not be blanked (as check_clean_burst in
 * test_rx_blanker.c, over a train instead of one burst). */
static void blanker_over(const own_sig_t *s, double peak, float k)
{
    int n = fill_train(s, peak, 0.0, 40);
    double rms = 0.0;
    long cnt = 0;
    for (int i = 0; i < n; i++)
        if (flag[i]) { rms += (double)train[i] * train[i]; cnt++; }
    rms = sqrt(rms / (double)cnt);
    double sigma = rms * 0.01;
    int lead = FS, total = lead + n;
    for (int i = 0; i < total; i++) {
        double v = sigma * gauss();
        if (i >= lead) v += train[i - lead];
        work[i] = clip16(v);
    }
    rx_blanker_t b;
    rx_blanker_init(&b, k, FS);
    int z = 0;
    for (int pos = 0; pos < total; pos += 160) z += rx_blanker_process(&b, work + pos, total - pos < 160 ? total - pos : 160);
    char msg[160];
    snprintf(msg, sizeof(msg), "%s at peak %.0f, threshold %.0f: %d of %ld burst samples blanked, %llu suspensions", s->name, peak,
             (double)k, z, cnt, (unsigned long long)b.suspensions);
    /* fewer than 0.01 % */
    TEST_ASSERT_TRUE_MESSAGE((double)z < 1e-4 * (double)cnt + 1.0, msg);
    TEST_ASSERT_EQUAL_UINT64_MESSAGE(0, b.suspensions, msg);
}

static void test_blanker_leaves_clean_bursts(void)
{
    for (unsigned k = 0; k < NSIG; k++) {
        blanker_over(&sigs[k], 30000.0, 6.0f);
        blanker_over(&sigs[k], 1000.0, 6.0f);
        blanker_over(&sigs[k], 30000.0, 8.0f);
    }
}

/* ---- 3: the band-stop detector ---- */

static rx_bandstop_t bs; /* 31 kB: not on the stack */

static unsigned long long run_detector(int n, int gate, double *first_s, float *lo, float *hi)
{
    rx_bandstop_init(&bs, true, FS);
    *first_s = -1.0;
    *lo = *hi = 0.0f;
    for (int pos = 0; pos < n; pos += 160) {
        int m = n - pos < 160 ? n - pos : 160;
        bool narrow = gate == GATE_MODE;
        if (gate == GATE_SYNC)
            for (int i = 0; i < m; i++) narrow |= flag[pos + i] != 0;
        rx_bandstop_analyse(&bs, train + pos, m, narrow);
        if (*first_s < 0.0 && rx_bandstop_active(&bs, lo, hi, 1)) *first_s = (pos + m) / (double)FS;
    }
    return (unsigned long long)bs.engaged;
}

static void test_bandstop_never_engages_as_the_modem_gates_it(void)
{
    const double snrs[] = { 20.0, 5.0 };
    for (unsigned k = 0; k < NSIG; k++)
        for (unsigned s = 0; s < 2; s++) {
            int n = fill_train(&sigs[k], 12000.0, 0.0, TRAIN_S);
            double sigma = sigma_for(n, snrs[s]);
            for (int i = 0; i < n; i++) train[i] = clip16(train[i] + sigma * gauss());
            int gate = sigs[k].gate;
            static const char *const gname[] = { "off", "by sync", "by mode" };
            double first;
            float lo, hi;
            unsigned long long e = run_detector(n, gate, &first, &lo, &hi);
            char msg[200];
            snprintf(msg, sizeof(msg), "%s at SNR3k %+.0f dB, gate %s: %.0f s, %llu spectra counted, %llu engagements (first at %.1f s, %.0f-%.0f Hz)",
                     sigs[k].name, snrs[s], gname[gate], n / (double)FS, (unsigned long long)bs.accepted, e, first,
                     (double)lo, (double)hi);
            printf("    %s\n", msg);
            TEST_ASSERT_EQUAL_UINT64_MESSAGE(0, e, msg);
            if (gate != GATE_NONE) {
                /* what the gate is worth: the same train with it off, reported */
                e = run_detector(n, GATE_NONE, &first, &lo, &hi);
                printf("    %s at SNR3k %+.0f dB, gate OFF: %llu engagements", sigs[k].name, snrs[s], e);
                if (e) printf(" (first at %.1f s, %.0f-%.0f Hz)", first, (double)lo, (double)hi);
                printf(" (information, not asserted)\n");
            }
        }
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_notch_never_engages);
    RUN_TEST(test_blanker_leaves_clean_bursts);
    RUN_TEST(test_bandstop_never_engages_as_the_modem_gates_it);
    return UNITY_END();
}
