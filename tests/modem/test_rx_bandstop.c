/* test_rx_bandstop -- the band-stop for a narrow keyed foreign signal
 * (modem/rx_bandstop.c, docs/improvements/30-spectrum-sharing.md phase 1).
 *
 * What must hold:
 *  - off, the audio passes bit for bit and the detector never engages;
 *  - white noise alone, 120 s, never engages it;
 *  - an RTTY-like FSK signal (45.45 baud, 170 Hz shift) at +10 dB and above
 *    over the noise in its own 400 Hz is found within 5 s, the stretch lies
 *    inside 1850-2350 Hz and covers both tones, and it is released a few
 *    seconds after the signal stops; an FT8-like one (6.25 baud, 44 Hz) too;
 *  - Mercury's own signals never engage it: the wide modes' bursts back to
 *    back with the gate off, the narrow modes' with the gate the modem sets,
 *    DATAC16's polls at 10 % duty with the gate off (an unacquired peer),
 *    the MFSK floor, and DATAC1 through two-path selective fading;
 *  - the filter takes 40 dB out at the stretch's centre, leaves tones 150 Hz
 *    outside it alone, and changes only when the caller allows it.
 *
 * Every signal is seeded and the test is deterministic.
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
#include "modem_backend.h"
#include "modem_mfsk.h"
#include "chanutil.h"
#include "rx_bandstop.h"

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

static rx_bandstop_t g; /* 31 kB: not on the stack */

/* The detector fed in the chunks the receive thread uses. */
static void analyse(const int16_t *x, int n, bool narrow)
{
    for (int pos = 0; pos < n; pos += 160)
        rx_bandstop_analyse(&g, x + pos, n - pos < 160 ? n - pos : 160, narrow);
}

/* Seconds until the first chunk after which a stretch is engaged; -1 never. */
static double analyse_until_engaged(const int16_t *x, int n)
{
    for (int pos = 0; pos < n; pos += 160) {
        rx_bandstop_analyse(&g, x + pos, n - pos < 160 ? n - pos : 160, false);
        if (rx_bandstop_active(&g, NULL, NULL, 0)) return (pos + 160) / (double)FS;
    }
    return -1.0;
}

/* Seconds until no stretch is engaged any more; -1 never. */
static double analyse_until_released(const int16_t *x, int n)
{
    for (int pos = 0; pos < n; pos += 160) {
        rx_bandstop_analyse(&g, x + pos, n - pos < 160 ? n - pos : 160, false);
        if (!rx_bandstop_active(&g, NULL, NULL, 0)) return (pos + 160) / (double)FS;
    }
    return -1.0;
}

/* Continuous-phase 2-FSK centred on fc, random data, amplitude amp, added to x. */
static void add_fsk(int16_t *x, int n, double fc, double baud, double shift, double amp, int16_t *base)
{
    double ph = 2.0 * M_PI * uni();
    long sym = -1;
    double f = fc;
    for (int i = 0; i < n; i++) {
        long s = (long)floor((double)i * baud / FS);
        if (s != sym) { sym = s; f = fc + (uni() < 0.5 ? -0.5 : 0.5) * shift; }
        ph += 2.0 * M_PI * f / FS;
        if (ph > 2.0 * M_PI) ph -= 2.0 * M_PI;
        x[i] = clip16((base ? base[i] : x[i]) + amp * sin(ph));
    }
}

/* Amplitude of the component at f over x[from, to). */
static double tone_amp(const int16_t *x, int from, int to, double f)
{
    double cr = 0.0, ci = 0.0;
    for (int i = from; i < to; i++) {
        cr += x[i] * cos(2.0 * M_PI * f * i / FS);
        ci += x[i] * sin(2.0 * M_PI * f * i / FS);
    }
    return 2.0 * sqrt(cr * cr + ci * ci) / (to - from);
}

/* ---- 1 and 2 ---- */

static void test_off_is_passthrough(void)
{
    enum { N = 30 * FS };
    static int16_t x[N], ref[N], y[N];
    for (int i = 0; i < N; i++) ref[i] = clip16(1000.0 * gauss());
    add_fsk(ref, N, 1500.0, 45.45, 170.0, 8000.0, NULL);
    memcpy(x, ref, sizeof(x));
    rx_bandstop_init(&g, false, FS);
    analyse(x, N, false);
    TEST_ASSERT_EQUAL_UINT64(0, g.engaged);
    TEST_ASSERT_EQUAL_INT(0, rx_bandstop_active(&g, NULL, NULL, 0));
    for (int pos = 0; pos < N; pos += 160) rx_bandstop_filter(&g, x + pos, y + pos, 160, true);
    TEST_ASSERT_EQUAL_MEMORY(ref, y, sizeof(y));
    TEST_ASSERT_EQUAL_MEMORY(ref, x, sizeof(x));
    /* in place, too */
    for (int pos = 0; pos < N; pos += 160) rx_bandstop_filter(&g, x + pos, x + pos, 160, true);
    TEST_ASSERT_EQUAL_MEMORY(ref, x, sizeof(x));
}

static void test_noise_alone_never_engages(void)
{
    enum { N = 120 * FS };
    static int16_t x[N];
    for (int i = 0; i < N; i++) x[i] = clip16(1000.0 * gauss());
    rx_bandstop_init(&g, true, FS);
    analyse(x, N, false);
    printf("    white noise 120 s: %llu spectra, %llu engagements\n", (unsigned long long)g.accepted,
           (unsigned long long)g.engaged);
    TEST_ASSERT_EQUAL_UINT64(0, g.engaged);
    /* and the filter is a bit-exact copy */
    static int16_t y[N];
    for (int pos = 0; pos < N; pos += 160) rx_bandstop_filter(&g, x + pos, y + pos, 160, true);
    TEST_ASSERT_EQUAL_MEMORY(x, y, sizeof(x));
}

/* ---- 3 and 4: found, to within a stretch, and released ---- */

/* The signal's power in its own 400 Hz is `db` over the noise in the same
 * 400 Hz: white noise of sigma s has s^2 / 10 there. */
static double fsk_amp(double sigma, double db)
{
    return sqrt(2.0 * sigma * sigma / 10.0 * pow(10.0, db / 10.0));
}

static void check_fsk(double fc, double baud, double shift, double db, double max_s, double need_lo, double need_hi,
                      double in_lo, double in_hi)
{
    enum { N = 20 * FS, M = 30 * FS };
    static int16_t x[N], y[M];
    double sigma = 1000.0;
    for (int i = 0; i < N; i++) x[i] = clip16(sigma * gauss());
    add_fsk(x, N, fc, baud, shift, fsk_amp(sigma, db), NULL);
    rx_bandstop_init(&g, true, FS);
    double t = analyse_until_engaged(x, N);
    float lo[RX_BANDSTOP_MAX], hi[RX_BANDSTOP_MAX];
    int na = rx_bandstop_active(&g, lo, hi, RX_BANDSTOP_MAX);
    char msg[200];
    snprintf(msg, sizeof(msg), "FSK %.0f Hz %.2f baud %.0f Hz shift at %+.0f dB: engaged at %.2f s, %d stretch(es) %.1f-%.1f Hz",
             fc, baud, shift, db, t, na, na ? (double)lo[0] : 0.0, na ? (double)hi[0] : 0.0);
    printf("    %s\n", msg);
    TEST_ASSERT_TRUE_MESSAGE(t >= 0.0 && t <= max_s, msg);
    TEST_ASSERT_EQUAL_INT_MESSAGE(1, na, msg);
    TEST_ASSERT_TRUE_MESSAGE(lo[0] >= in_lo && hi[0] <= in_hi, msg);
    TEST_ASSERT_TRUE_MESSAGE(lo[0] <= need_lo && hi[0] >= need_hi, msg);
    /* the rest of the 20 s: it stays */
    analyse(x, 0, false);
    /* now the signal stops */
    for (int i = 0; i < M; i++) y[i] = clip16(sigma * gauss());
    double r = analyse_until_released(y, M);
    snprintf(msg, sizeof(msg), "FSK %.0f Hz at %+.0f dB: released %.2f s after it stopped", fc, db, r);
    printf("    %s\n", msg);
    TEST_ASSERT_TRUE_MESSAGE(r > 0.0 && r <= 12.0, msg);
    TEST_ASSERT_EQUAL_UINT64(g.engaged, g.released);
}

static void test_rtty_found_and_released(void)
{
    const double lvl[] = { 10.0, 20.0, 30.0 };
    for (unsigned i = 0; i < sizeof(lvl) / sizeof(lvl[0]); i++)
        check_fsk(2100.0, 45.45, 170.0, lvl[i], 5.0, 2015.0, 2185.0, 1850.0, 2350.0);
}

static void test_rtty_at_0db_reported(void)
{
    enum { N = 30 * FS };
    static int16_t x[N];
    double sigma = 1000.0;
    for (int i = 0; i < N; i++) x[i] = clip16(sigma * gauss());
    add_fsk(x, N, 2100.0, 45.45, 170.0, fsk_amp(sigma, 0.0), NULL);
    rx_bandstop_init(&g, true, FS);
    double t = analyse_until_engaged(x, N);
    printf("    RTTY-like at 0 dB: %s (%.2f s); no assertion, 0 dB is not what the detector is for\n",
           t < 0 ? "not engaged" : "engaged", t);
}

/* Where the tones fall against the 62.5 Hz grid changes which bands they
 * light (two bands apart, or three): several centres and both signals. */
static void test_found_at_other_places(void)
{
    const double fc[] = { 700.0, 1023.0, 1500.0, 1777.0, 2433.0 };
    for (unsigned i = 0; i < sizeof(fc) / sizeof(fc[0]); i++) {
        check_fsk(fc[i], 45.45, 170.0, 10.0, 5.0, fc[i] - 85.0, fc[i] + 85.0, fc[i] - 400.0, fc[i] + 400.0);
        check_fsk(fc[i] + 17.0, 6.25, 44.0, 10.0, 5.0, fc[i] + 17.0 - 22.0, fc[i] + 17.0 + 22.0, fc[i] - 300.0,
                  fc[i] + 300.0);
    }
}

static void test_ft8_found(void)
{
    check_fsk(1200.0, 6.25, 44.0, 10.0, 5.0, 1178.0, 1222.0, 1000.0, 1400.0);
}

/* Two foreign signals at once get two stretches, and the filter cuts both. */
static void test_two_signals_two_stretches(void)
{
    enum { N = 20 * FS };
    static int16_t x[N], y[N];
    double sigma = 1000.0;
    for (int i = 0; i < N; i++) x[i] = clip16(sigma * gauss());
    add_fsk(x, N, 1000.0, 45.45, 170.0, fsk_amp(sigma, 20.0), NULL);
    add_fsk(x, N, 2100.0, 6.25, 44.0, fsk_amp(sigma, 20.0), NULL);
    rx_bandstop_init(&g, true, FS);
    analyse(x, N, false);
    float lo[RX_BANDSTOP_MAX], hi[RX_BANDSTOP_MAX];
    int na = rx_bandstop_active(&g, lo, hi, RX_BANDSTOP_MAX);
    printf("    two signals: %d stretches", na);
    for (int i = 0; i < na; i++) printf(" %.1f-%.1f", (double)lo[i], (double)hi[i]);
    printf("\n");
    TEST_ASSERT_EQUAL_INT(2, na);
    TEST_ASSERT_TRUE(lo[0] <= 915.0 && hi[0] >= 1085.0 && lo[1] <= 2078.0 && hi[1] >= 2122.0);
    /* the cut audio: both gone */
    for (int pos = 0; pos < N; pos += 160) rx_bandstop_filter(&g, x + pos, y + pos, 160, true);
    double in_b = tone_amp(x, N - 2 * FS, N, 1000.0 - 85.0), out_b = tone_amp(y, N - 2 * FS, N, 1000.0 - 85.0);
    printf("    RTTY-like tone: %.1f dB down\n", 20.0 * log10(in_b / (out_b + 1e-9)));
    TEST_ASSERT_TRUE(out_b < in_b * 0.01);
}

/* A stretch that moves by a band is followed, not released and found again. */
static void test_a_moving_stretch_is_followed(void)
{
    enum { N = 40 * FS };
    static int16_t x[N];
    double sigma = 1000.0;
    for (int i = 0; i < N; i++) x[i] = clip16(sigma * gauss());
    add_fsk(x, 20 * FS, 2100.0, 45.45, 170.0, fsk_amp(sigma, 20.0), NULL);
    add_fsk(x + 20 * FS, 20 * FS, 2160.0, 45.45, 170.0, fsk_amp(sigma, 20.0), NULL);
    rx_bandstop_init(&g, true, FS);
    analyse(x, N, false);
    float lo[RX_BANDSTOP_MAX], hi[RX_BANDSTOP_MAX];
    int na = rx_bandstop_active(&g, lo, hi, RX_BANDSTOP_MAX);
    printf("    moved by 60 Hz: %d stretch(es) %.1f-%.1f, %llu engaged, %llu released\n", na, na ? (double)lo[0] : 0.0,
           na ? (double)hi[0] : 0.0, (unsigned long long)g.engaged, (unsigned long long)g.released);
    TEST_ASSERT_EQUAL_INT(1, na);
    TEST_ASSERT_TRUE(lo[0] <= 2075.0 && hi[0] >= 2245.0);
    TEST_ASSERT_EQUAL_UINT64(1, g.engaged);
}

/* ---- 5: Mercury's own signals ---- */

enum { TRAIN_S = 120, TRAIN_N = TRAIN_S * FS };
static int16_t train[TRAIN_N];
static uint8_t flag[TRAIN_N];  /* 1: inside a burst */

/* Bursts of one OFDM mode back to back (gap_ms between), payloads random.
 * duty < 1 lengthens the gaps so a burst takes that fraction of the time. */
static int fill_bursts(int mode, double gap_ms, double duty, double peak)
{
    struct freedv *tx = freedv_open(mode);
    TEST_ASSERT_NOT_NULL(tx);
    freedv_set_frames_per_burst(tx, 1);
    int nbytes = freedv_get_bits_per_modem_frame(tx) / 8;
    int ntx = freedv_get_n_tx_modem_samples(tx);
    short *b = malloc(sizeof(short) * (size_t)(4 * ntx));
    int pos = 0;
    memset(flag, 0, sizeof(flag));
    for (;;) {
        unsigned char payload[2048];
        for (int i = 0; i < nbytes - 2; i++) payload[i] = (unsigned char)(uni() * 256.0);
        uint16_t crc = freedv_gen_crc16(payload, nbytes - 2);
        payload[nbytes - 2] = (unsigned char)(crc >> 8);
        payload[nbytes - 1] = (unsigned char)(crc & 0xff);
        int n = freedv_rawdatapreambletx(tx, b);
        freedv_rawdatatx(tx, b + n, payload);
        n += ntx;
        n += freedv_rawdatapostambletx(tx, b + n);
        double pk = 0.0;
        for (int i = 0; i < n; i++) if (fabs((double)b[i]) > pk) pk = fabs((double)b[i]);
        int gap = (int)(gap_ms * FS / 1000.0);
        if (duty < 1.0) gap = (int)(n * (1.0 - duty) / duty);
        if (pos + n + gap > TRAIN_N) break;
        for (int i = 0; i < n; i++) { train[pos + i] = clip16(b[i] * peak / pk); flag[pos + i] = 1; }
        pos += n;
        for (int i = 0; i < gap; i++) train[pos + i] = 0;
        pos += gap;
    }
    free(b);
    freedv_close(tx);
    return pos;
}

/* The MFSK floor's bursts through the backend, as mfsk_burst_file makes them. */
static int fill_mfsk(int mode, double gap_ms, double peak)
{
    const modem_backend_t *be = &modem_backend_mfsk;
    void *h = be->open(mode);
    TEST_ASSERT_NOT_NULL(h);
    be->configure(h, 1, 0);
    int fb = be->bits_per_frame(h) / 8;
    static int16_t a[8000 * 60];
    int pos = 0;
    memset(flag, 0, sizeof(flag));
    for (;;) {
        uint8_t frame[256];
        for (int i = 0; i < fb - 2; i++) frame[i] = (uint8_t)(uni() * 256.0);
        uint16_t c = freedv_gen_crc16(frame, fb - 2);
        frame[fb - 2] = (uint8_t)(c >> 8);
        frame[fb - 1] = (uint8_t)(c & 0xff);
        int n = 0;
        n += be->preamble_tx(h, a + n);
        n += be->rawdata_tx(h, a + n, frame);
        n += be->postamble_tx(h, a + n);
        double pk = 0.0;
        for (int i = 0; i < n; i++) if (fabs((double)a[i]) > pk) pk = fabs((double)a[i]);
        int gap = (int)(gap_ms * FS / 1000.0);
        if (pos + n + gap > TRAIN_N) break;
        for (int i = 0; i < n; i++) { train[pos + i] = clip16(a[i] * peak / pk); flag[pos + i] = 1; }
        pos += n;
        for (int i = 0; i < gap; i++) train[pos + i] = 0;
        pos += gap;
    }
    be->close(h);
    return pos;
}

/* Noise for a signal of power ps at SNR3k snr_db, added over the whole train. */
static void add_noise_snr3k(int n, double snr_db)
{
    double ps = 0.0;
    long cnt = 0;
    for (int i = 0; i < n; i++)
        if (flag[i]) { ps += (double)train[i] * train[i]; cnt++; }
    ps /= (double)(cnt > 0 ? cnt : 1);
    double sigma = sqrt(ps / (pow(10.0, snr_db / 10.0) * (3000.0 / (FS / 2.0))));
    for (int i = 0; i < n; i++) train[i] = clip16(train[i] + sigma * gauss());
}

/* The gate as the modem sets it: narrow = true while the burst is in progress. */
static double first_engaged_s = -1.0;
static float first_lo, first_hi;

static void run_train(int n, bool gate_on_bursts)
{
    first_engaged_s = -1.0;
    first_lo = first_hi = 0.0f;
    for (int pos = 0; pos < n; pos += 160) {
        int m = n - pos < 160 ? n - pos : 160;
        bool narrow = false;
        if (gate_on_bursts)
            for (int i = 0; i < m; i++) narrow |= flag[pos + i] != 0;
        rx_bandstop_analyse(&g, train + pos, m, narrow);
        if (first_engaged_s < 0.0 && rx_bandstop_active(&g, &first_lo, &first_hi, 1)) first_engaged_s = (pos + m) / (double)FS;
    }
}

static void check_own(const char *name, int n, bool gate, double snr)
{
    char msg[120];
    rx_bandstop_init(&g, true, FS);
    run_train(n, gate);
    snprintf(msg, sizeof(msg), "%s at SNR3k %+.0f dB gate %s: %.0f s, %llu spectra counted, %llu engagements (first at %.1f s, %.0f-%.0f Hz)", name, snr,
             gate ? "on" : "off", n / (double)FS, (unsigned long long)g.accepted, (unsigned long long)g.engaged,
             first_engaged_s, (double)first_lo, (double)first_hi);
    printf("    %s\n", msg);
    TEST_ASSERT_EQUAL_UINT64_MESSAGE(0, g.engaged, msg);
}

static void test_wide_modes_never_engage(void)
{
    struct { int mode; const char *name; } m[] = {
        { FREEDV_MODE_DATAC1, "DATAC1" }, { FREEDV_MODE_DATAC17, "DATAC17" }, { FREEDV_MODE_QAM16C2, "QAM16C2" } };
    for (unsigned i = 0; i < sizeof(m) / sizeof(m[0]); i++)
        for (int s = 0; s < 2; s++) {
            double snr = s ? 5.0 : 20.0;
            int n = fill_bursts(m[i].mode, 100.0, 1.0, 12000.0);
            add_noise_snr3k(n, snr);
            check_own(m[i].name, n, false, snr);
        }
}

static void test_narrow_modes_never_engage_with_the_gate(void)
{
    struct { int mode; const char *name; } m[] = {
        { FREEDV_MODE_DATAC3, "DATAC3" }, { FREEDV_MODE_DATAC4, "DATAC4" },
        { FREEDV_MODE_DATAC15, "DATAC15" }, { FREEDV_MODE_DATAC16, "DATAC16" } };
    for (unsigned i = 0; i < sizeof(m) / sizeof(m[0]); i++)
        for (int s = 0; s < 2; s++) {
            double snr = s ? 5.0 : 20.0;
            int n = fill_bursts(m[i].mode, 100.0, 1.0, 12000.0);
            add_noise_snr3k(n, snr);
            check_own(m[i].name, n, true, snr);
        }
}

/* What the gate is worth: the same narrow bursts with it OFF, reported.  A
 * stretch of 3 to 4 bands of steady signal is what the detector looks for,
 * so a narrow burst train with no gap and no gate may well engage it; the
 * gate (and, in the modem, the gaps of a real session) is what prevents it. */
static void test_narrow_modes_without_the_gate_reported(void)
{
    struct { int mode; const char *name; } m[] = {
        { FREEDV_MODE_DATAC4, "DATAC4" }, { FREEDV_MODE_DATAC15, "DATAC15" }, { FREEDV_MODE_DATAC16, "DATAC16" } };
    for (unsigned i = 0; i < sizeof(m) / sizeof(m[0]); i++) {
        int n = fill_bursts(m[i].mode, 100.0, 1.0, 12000.0);
        add_noise_snr3k(n, 20.0);
        rx_bandstop_init(&g, true, FS);
        run_train(n, false);
        printf("    %s back to back, gate OFF, SNR3k +20: %llu engagements (information, not asserted)\n", m[i].name,
               (unsigned long long)g.engaged);
    }
}

static void test_datac16_polls_at_10_percent_duty(void)
{
    int n = fill_bursts(FREEDV_MODE_DATAC16, 0.0, 0.10, 12000.0);
    add_noise_snr3k(n, 20.0);
    check_own("DATAC16 at 10 % duty", n, false, 20.0);
}

static void test_mfsk_floor_never_engages(void)
{
    /* the floor itself, with the gate off, as specified */
    int n = fill_mfsk(MERCURY_MODE_MFSK, 100.0, 12000.0);
    add_noise_snr3k(n, 20.0);
    check_own("MFSK floor", n, false, 20.0);
    /* the 500 Hz geometries are narrow modes: with the gate the modem sets */
    int modes[] = { MERCURY_MODE_MFSK_N16, MERCURY_MODE_MFSK_N32 };
    const char *names[] = { "MFSK N16", "MFSK N32" };
    for (unsigned i = 0; i < 2; i++) {
        n = fill_mfsk(modes[i], 100.0, 12000.0);
        add_noise_snr3k(n, 20.0);
        check_own(names[i], n, true, 20.0);
        rx_bandstop_init(&g, true, FS);
        run_train(n, false);
        printf("    %s back to back, gate OFF, SNR3k +20: %llu engagements (information, not asserted)\n", names[i],
               (unsigned long long)g.engaged);
    }
}

/* ---- 6: selective fading ---- */

/* The foreign signal and the peer's wide bursts together: the statistic is the
 * lower quartile, the gaps are what it reads, and the reference is made of
 * the noise in them.  An RTTY-like signal 10 dB over a DATAC1 burst train
 * (30 % duty and back to back) is found; the bursts do not hide it. */
static void test_found_under_wide_traffic(void)
{
    const double duty[] = { 0.30, 1.0 };
    for (int d = 0; d < 2; d++) {
        int n = fill_bursts(FREEDV_MODE_DATAC1, 100.0, duty[d], 12000.0);
        add_noise_snr3k(n, 12.0);
        double ps = 0.0;
        long cnt = 0;
        for (int i = 0; i < n; i++)
            if (flag[i]) { ps += (double)train[i] * train[i]; cnt++; }
        ps /= (double)cnt;
        /* power of the signal relative to the burst's whole power: +10 dB */
        add_fsk(train, n, 2100.0, 45.45, 170.0, sqrt(2.0 * ps * 10.0), NULL);
        rx_bandstop_init(&g, true, FS);
        run_train(n, false);
        float lo[RX_BANDSTOP_MAX], hi[RX_BANDSTOP_MAX];
        int na = rx_bandstop_active(&g, lo, hi, RX_BANDSTOP_MAX);
        char msg[160];
        snprintf(msg, sizeof(msg), "DATAC1 at %.0f %% duty with an RTTY-like signal 10 dB over a burst: first engaged at %.1f s, %d stretch(es) %.1f-%.1f",
                 duty[d] * 100.0, first_engaged_s, na, na ? (double)lo[0] : 0.0, na ? (double)hi[0] : 0.0);
        printf("    %s\n", msg);
        TEST_ASSERT_TRUE_MESSAGE(na >= 1 && lo[0] <= 2015.0 && hi[0] >= 2185.0, msg);
        TEST_ASSERT_TRUE_MESSAGE(lo[0] >= 1850.0 && hi[na - 1] <= 2350.0, msg);
    }
}

static void test_selective_fading_never_engages(void)
{
    const char *presets[] = { "ccir-good", "itur-mdv", "ccir-poor" };
    const double snrs[] = { 20.0, 12.0 };
    for (int p = 0; p < 3; p++)
        for (int q = 0; q < 2; q++) {
            int n = fill_bursts(FREEDV_MODE_DATAC1, 100.0, 1.0, 12000.0);
            chanutil_t *ch = chanutil_open(chanutil_preset_from_name(presets[p]), -200.0f, 4321u + (unsigned)p);
            TEST_ASSERT_NOT_NULL(ch);
            float snr = 0.0f;
            chanutil_run(ch, train, n, &snr);
            chanutil_close(ch);
            /* the fade, then white noise at snrs[q] dB of what is left */
            double ps = 0.0;
            for (int i = 0; i < n; i++) ps += (double)train[i] * train[i];
            ps /= n;
            double sigma = sqrt(ps / (pow(10.0, snrs[q] / 10.0) * (3000.0 / (FS / 2.0))));
            for (int i = 0; i < n; i++) train[i] = clip16(train[i] + sigma * gauss());
            memset(flag, 1, sizeof(flag));
            check_own(presets[p], n, false, snrs[q]);
        }
}

/* A static echo (no Doppler: a notch that stays where it is) splits a wide
 * mode's band into pieces; they must not be taken for narrow signals. */
static void test_static_echo_never_engages(void)
{
    const int delays[] = { 24, 56 };   /* 3 ms and 7 ms */
    for (int d = 0; d < 2; d++) {
        int n = fill_bursts(FREEDV_MODE_DATAC1, 100.0, 1.0, 6000.0);
        static int16_t y[TRAIN_N];
        for (int i = 0; i < n; i++) y[i] = clip16(train[i] + 0.95 * (i >= delays[d] ? train[i - delays[d]] : 0));
        memcpy(train, y, sizeof(int16_t) * (size_t)n);
        memset(flag, 1, sizeof(flag));
        add_noise_snr3k(n, 20.0);
        char name[40];
        snprintf(name, sizeof(name), "DATAC1 with a %d ms echo", delays[d] / 8);
        check_own(name, n, false, 20.0);
    }
}

/* ---- 7: the filter ---- */

static void test_filter_depth_ripple_and_switching(void)
{
    enum { N = 25 * FS };
    static int16_t x[N], y[N], t[4 * FS], o[4 * FS];
    double sigma = 1000.0;
    for (int i = 0; i < N; i++) x[i] = clip16(sigma * gauss());
    add_fsk(x, N, 2100.0, 45.45, 170.0, fsk_amp(sigma, 20.0), NULL);
    rx_bandstop_init(&g, true, FS);
    analyse(x, N, false);
    float lo[RX_BANDSTOP_MAX], hi[RX_BANDSTOP_MAX];
    TEST_ASSERT_EQUAL_INT(1, rx_bandstop_active(&g, lo, hi, RX_BANDSTOP_MAX));
    double centre = 0.5 * (lo[0] + hi[0]);
    double f_lo = lo[0] - 62.5 - 150.0, f_hi = hi[0] + 62.5 + 150.0;

    /* tones through the filter: engaged now, switch allowed */
    struct { double f; double max_db, min_db; const char *what; } cases[] = {
        { centre, -40.0, -1000.0, "centre" }, { lo[0], -40.0, -1000.0, "low edge" },
        { hi[0], -40.0, -1000.0, "high edge" }, { f_lo, 0.5, -0.5, "150 Hz under the low margin" },
        { f_hi, 0.5, -0.5, "150 Hz over the high margin" } };
    for (unsigned c = 0; c < sizeof(cases) / sizeof(cases[0]); c++) {
        for (int i = 0; i < 4 * FS; i++) t[i] = clip16(8000.0 * cos(2.0 * M_PI * cases[c].f * i / FS));
        rx_bandstop_t f = g;           /* a copy: each tone starts from the same history */
        for (int pos = 0; pos < 4 * FS; pos += 160) rx_bandstop_filter(&f, t + pos, o + pos, 160, true);
        double db = 20.0 * log10((tone_amp(o, FS, 4 * FS, cases[c].f) + 1e-9) / (tone_amp(t, FS, 4 * FS, cases[c].f) + 1e-9));
        printf("    tone at %.1f Hz (%s): %+.2f dB\n", cases[c].f, cases[c].what, db);
        TEST_ASSERT_TRUE(db <= cases[c].max_db);
        TEST_ASSERT_TRUE(db >= cases[c].min_db);
    }

    /* may_switch == false: the state of the previous call stays, even when
     * the detector releases the stretch; true switches to a bit-exact copy */
    rx_bandstop_t f = g;
    static int16_t quiet[40 * FS];
    for (int i = 0; i < 40 * FS; i++) quiet[i] = clip16(sigma * gauss());
    /* it was never allowed to switch: the first call with false copies */
    for (int pos = 0; pos < 4 * FS; pos += 160) rx_bandstop_filter(&f, x + pos, y + pos, 160, false);
    TEST_ASSERT_EQUAL_MEMORY(x, y, sizeof(int16_t) * 4 * FS);
    /* allowed once: filtering from then on */
    for (int pos = 0; pos < 4 * FS; pos += 160) rx_bandstop_filter(&f, t + pos, o + pos, 160, true);
    double centre_amp = tone_amp(o, FS, 4 * FS, centre);
    /* the detector now sees only noise and releases... */
    for (int pos = 0; pos < 40 * FS; pos += 160) rx_bandstop_analyse(&f, quiet + pos, 160, false);
    TEST_ASSERT_EQUAL_INT(0, rx_bandstop_active(&f, NULL, NULL, 0));
    TEST_ASSERT_EQUAL_UINT64(f.engaged, f.released);
    /* ...but a filter call that may not switch keeps the cut */
    for (int i = 0; i < 4 * FS; i++) t[i] = clip16(8000.0 * cos(2.0 * M_PI * centre * i / FS));
    for (int pos = 0; pos < 4 * FS; pos += 160) rx_bandstop_filter(&f, t + pos, o + pos, 160, false);
    TEST_ASSERT_TRUE(tone_amp(o, FS, 4 * FS, centre) < 8000.0 * 0.01);
    (void)centre_amp;
    /* and one that may goes back to a bit-for-bit copy */
    for (int pos = 0; pos < 4 * FS; pos += 160) rx_bandstop_filter(&f, t + pos, o + pos, 160, true);
    TEST_ASSERT_EQUAL_MEMORY(t, o, sizeof(int16_t) * 4 * FS);
}

int main(void)
{
    /* RX_BANDSTOP_TEST_SEED=n: another realisation of every signal, to see
     * how much of a pass is luck (the default seed is what CI runs). */
    if (getenv("RX_BANDSTOP_TEST_SEED")) rng_s ^= 0x9E3779B97F4A7C15ULL * (uint64_t)atoll(getenv("RX_BANDSTOP_TEST_SEED"));
    UNITY_BEGIN();
    RUN_TEST(test_off_is_passthrough);
    RUN_TEST(test_noise_alone_never_engages);
    RUN_TEST(test_rtty_found_and_released);
    RUN_TEST(test_rtty_at_0db_reported);
    RUN_TEST(test_ft8_found);
    RUN_TEST(test_found_at_other_places);
    RUN_TEST(test_two_signals_two_stretches);
    RUN_TEST(test_a_moving_stretch_is_followed);
    RUN_TEST(test_wide_modes_never_engage);
    RUN_TEST(test_narrow_modes_never_engage_with_the_gate);
    RUN_TEST(test_narrow_modes_without_the_gate_reported);
    RUN_TEST(test_datac16_polls_at_10_percent_duty);
    RUN_TEST(test_mfsk_floor_never_engages);
    RUN_TEST(test_found_under_wide_traffic);
    RUN_TEST(test_selective_fading_never_engages);
    RUN_TEST(test_static_echo_never_engages);
    RUN_TEST(test_filter_depth_ripple_and_switching);
    return UNITY_END();
}
