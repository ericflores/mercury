/* test_mfsk_iterative -- the demodulator-decoder loop on an MFSK read whose
 * decode failed (modem/mfsk/mfsk_iter.c, MERCURY_MFSK_ITERATIVE,
 * docs/improvements/38-decode-chain.md).
 *
 * What must hold:
 *  - it is off unless asked for (ini value or MERCURY_MFSK_ITERATIVE=1, the
 *    environment winning), and an instance keeps what it was opened with;
 *  - off, the receiver is the stock one: on a fixed set of bursts every
 *    payload read's verdict is the stock demapper's and decoder's on that
 *    read, recomputed here, and a frame comes out exactly when one of them
 *    passed, with the bytes sent;
 *  - on, the receiver makes the same reads up to its first pass, never loses
 *    a frame the stock one delivers, and says which frames the loop gave;
 *  - the demapper with no prior is the exact log-MAP over the tones,
 *    computed here directly in double; with priors each bit's output is
 *    extrinsic (its own prior has no effect on it); a pinned bit removes the
 *    tones that disagree;
 *  - the float sum-product decoder agrees with a double one;
 *  - on reads where the stock decode fails the loop decodes some, every one
 *    the frame sent; shuffled and noise-only reads never pass; the loop stops
 *    at the first round whose check passes.
 *
 * Under ThreadSanitizer (single-threaded DSP runs 9-17 times slower there)
 * the trial counts are cut, never the assertions.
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
#include "modem_mfsk.h"
#include "mfsk.h"
#include "mfsk_iter.h"
#include "mfsk_ldpc.h"

#if defined(__SANITIZE_THREAD__)
#define LIGHT 1
#elif defined(__has_feature)
#if __has_feature(thread_sanitizer)
#define LIGHT 1
#endif
#endif
#ifndef LIGHT
#define LIGHT 0
#endif

#define NCAR 50
#define NN 1600
#define NSYM 320

void setUp(void) { unsetenv("MERCURY_MFSK_ITERATIVE"); modem_mfsk_set_iterative(0); }
void tearDown(void) { unsetenv("MERCURY_MFSK_ITERATIVE"); modem_mfsk_set_iterative(0); }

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

/* ---- the floor's geometry, as modem_mfsk.c builds it ---- */
static mfsk_t gm;
static int ilv[NN];
static const mfsk_ldpc_code_t *code = &mfsk_ldpc_8_16;

static void geometry(void)
{
    mfsk_init(&gm, 32, NCAR, 1);
    mfsk_interleave_init(ilv, NN);
}

/* A random 100-byte frame with its CRC16, its codeword. */
static void make_frame(uint8_t *frame, int *info, int *cw)
{
    for (int i = 0; i < 98; i++) frame[i] = (uint8_t)(uni() * 256.0);
    uint16_t crc = freedv_gen_crc16(frame, 98);
    frame[98] = (uint8_t)(crc >> 8);
    frame[99] = (uint8_t)crc;
    for (int j = 0; j < code->K; j++) info[j] = (frame[j >> 3] >> (7 - (j & 7))) & 1;
    mfsk_ldpc_encode(code, info, cw);
}

/* A read as the receiver hands it over: per symbol 50 bins of complex noise
 * (unit variance), the tone sent snr times stronger in power, under a
 * Rayleigh fade that changes every `fade` symbols (0: no fading). */
static void make_read(const int *cw, double snr, int fade, mfsk_cplx *rb)
{
    static int slot[NN];
    static mfsk_cplx syms[NSYM * NCAR];
    for (int t = 0; t < NN; t++) slot[t] = cw[ilv[t]];
    mfsk_mod(&gm, slot, NN, syms);
    double hr = 1.0, hi = 0.0;
    for (int s = 0; s < NSYM; s++) {
        if (fade && s % fade == 0) { hr = gauss() * M_SQRT1_2; hi = gauss() * M_SQRT1_2; }
        for (int k = 0; k < NCAR; k++) {
            mfsk_cplx v = { gauss() * M_SQRT1_2, gauss() * M_SQRT1_2 };
            if (syms[s * NCAR + k].re != 0.0) {
                v.re += sqrt(snr) * hr;
                v.im += sqrt(snr) * hi;
            }
            rb[s * NCAR + k] = v;
        }
    }
}

static int crc_ok(const int *bits, uint8_t *bytes)
{
    for (int by = 0; by < 100; by++) {
        uint8_t v = 0;
        for (int b = 0; b < 8; b++) v = (uint8_t)((v << 1) | (bits[by * 8 + b] & 1));
        bytes[by] = v;
    }
    uint16_t c = freedv_gen_crc16(bytes, 98);
    return c == (uint16_t)(bytes[98] << 8 | bytes[99]);
}

/* The stock decode of a read: mfsk_demod, de-interleave, min-sum 50. */
static int stock_decode(const mfsk_cplx *rb, float *llr_di, uint8_t *bytes)
{
    float llr[NN];
    int bits[MFSK_LDPC_MAXK];
    mfsk_demod(&gm, rb, NN, llr);
    for (int t = 0; t < NN; t++) llr_di[ilv[t]] = llr[t];
    mfsk_ldpc_decode(code, llr_di, bits, 50);
    return crc_ok(bits, bytes);
}

/* The loop's check: the CRC; counts the calls and whether the frame passing
 * is the one sent. */
typedef struct { const uint8_t *sent; int calls, pass_at, right; } check_t;
static int check_crc(void *user, const int *info)
{
    check_t *k = (check_t *)user;
    uint8_t bytes[100];
    k->calls++;
    int ok = crc_ok(info, bytes);
    if (ok && !k->pass_at) { k->pass_at = k->calls; k->right = k->sent && !memcmp(bytes, k->sent, 100); }
    return ok;
}

/* ------------------------------------------------------------ the switch */

static void test_off_by_default_and_the_environment_wins(void)
{
    const modem_backend_t *be = &modem_backend_mfsk;
    void *a = be->open(MERCURY_MODE_MFSK);
    TEST_ASSERT_NOT_NULL(a);
    TEST_ASSERT_EQUAL_INT(0, mfsk_be_get_iterative(a));
    modem_mfsk_set_iterative(1);                  /* the ini key */
    void *b = be->open(MERCURY_MODE_MFSK);
    TEST_ASSERT_EQUAL_INT(1, mfsk_be_get_iterative(b));
    TEST_ASSERT_EQUAL_INT(0, mfsk_be_get_iterative(a));   /* read at open, kept */
    setenv("MERCURY_MFSK_ITERATIVE", "0", 1);     /* the environment wins */
    void *c = be->open(MERCURY_MODE_MFSK);
    TEST_ASSERT_EQUAL_INT(0, mfsk_be_get_iterative(c));
    modem_mfsk_set_iterative(0);
    setenv("MERCURY_MFSK_ITERATIVE", "1", 1);
    void *d = be->open(MERCURY_MODE_MFSK);
    TEST_ASSERT_EQUAL_INT(1, mfsk_be_get_iterative(d));
    TEST_ASSERT_EQUAL_INT(0, mfsk_be_set_iterative(d, 0));
    TEST_ASSERT_EQUAL_INT(1, mfsk_be_set_iterative(a, 1));
    TEST_ASSERT_EQUAL_INT(0, mfsk_be_rx_decode_path(a));
    be->close(a); be->close(b); be->close(c); be->close(d);
}

/* ---------------------------------------------------------- the demapper */

/* Bit LLRs of one symbol straight from the definition, in double: for bit
 * b, log of the sum over the tones whose label has b = 0 of
 * exp(metric + the priors of the OTHER bits), less the same over b = 1. */
static void direct_symbol(const double *mu, const float *prior, const int *allowed, double *out)
{
    for (int b = 0; b < 5; b++) {
        double s0 = 0.0, s1 = 0.0;
        for (int k = 0; k < 32; k++) {
            if (allowed && !allowed[k]) continue;
            int lab = k ^ (k >> 1);
            double p = mu[k];
            for (int j = 0; j < 5; j++) {
                if (j == b || !prior) continue;
                p += ((lab >> (4 - j)) & 1) ? -0.5 * prior[j] : 0.5 * prior[j];
            }
            if ((lab >> (4 - b)) & 1) s1 += exp(p); else s0 += exp(p);
        }
        out[b] = log(s0) - log(s1);
    }
}

/* The read's Rayleigh metrics in double, from the definition. */
static void direct_metrics(const mfsk_cplx *rb, double (*mu)[32])
{
    static double E[NSYM][32], N0[NSYM], R[NSYM];
    int off = gm.stream_offsets[0];
    for (int s = 0; s < NSYM; s++) {
        double sum = 0.0, emax = 0.0, Er[32];
        for (int k = 0; k < 32; k++) {
            mfsk_cplx v = rb[s * NCAR + off + k];
            Er[k] = v.re * v.re + v.im * v.im;
            sum += Er[k];
            if (Er[k] > emax) emax = Er[k];
        }
        N0[s] = (sum - emax) / 31.0;
        R[s] = emax / N0[s] - 1.0;
        for (int k = 0; k < 32; k++) E[s][k] = Er[(k + s * gm.tone_hop_step) % 32];
    }
    for (int s = 0; s < NSYM; s++) {
        double a = 0.0;
        int n = 0;
        for (int q = s - MFSK_LOGMAP_GWIN; q <= s + MFSK_LOGMAP_GWIN; q++)
            if (q >= 0 && q < NSYM) { a += R[q]; n++; }
        double g = a / n < MFSK_LOGMAP_GMIN ? MFSK_LOGMAP_GMIN : a / n;
        for (int k = 0; k < 32; k++) mu[s][k] = E[s][k] / N0[s] * g / (1.0 + g);
    }
}

static void test_demapper_is_the_exact_log_map(void)
{
    geometry();
    mfsk_iter_t *w = mfsk_iter_new(&gm, code, ilv, NN, NSYM);
    TEST_ASSERT_NOT_NULL(w);
    static mfsk_cplx rb[NSYM * NCAR];
    static double mu[NSYM][32];
    uint8_t frame[100];
    int info[MFSK_LDPC_MAXK], cw[NN];
    static float out[NN], out0[NN], prior[NN], out_p[NN], out_q[NN];
    rng_s = 0x5eed1;
    double maxd = 0.0, maxd_p = 0.0;
    for (int rep = 0; rep < 3; rep++) {
        make_frame(frame, info, cw);
        make_read(cw, rep == 0 ? 4.0 : rep == 1 ? 12.0 : 40.0, rep == 1 ? 8 : 0, rb);
        direct_metrics(rb, mu);
        mfsk_logmap_prepare(mfsk_iter_demapper(w), rb);
        mfsk_logmap_demap(mfsk_iter_demapper(w), NULL, out);
        memset(prior, 0, sizeof(prior));
        mfsk_logmap_demap(mfsk_iter_demapper(w), prior, out0);
        TEST_ASSERT_EQUAL_MEMORY(out, out0, sizeof(out));   /* zero priors change nothing */
        for (int t = 0; t < NN; t++) prior[t] = (float)(20.0 * (uni() - 0.5));
        mfsk_logmap_demap(mfsk_iter_demapper(w), prior, out_p);
        for (int s = 0; s < NSYM; s++) {
            double d[5], dp[5];
            direct_symbol(mu[s], NULL, NULL, d);
            direct_symbol(mu[s], &prior[s * 5], NULL, dp);
            for (int b = 0; b < 5; b++) {
                double ref = d[b] > 30 ? 30 : d[b] < -30 ? -30 : d[b];
                double refp = dp[b] > 30 ? 30 : dp[b] < -30 ? -30 : dp[b];
                double e = fabs(out[s * 5 + b] - ref), ep = fabs(out_p[s * 5 + b] - refp);
                if (e / (1.0 + fabs(ref)) > maxd) maxd = e / (1.0 + fabs(ref));
                if (ep / (1.0 + fabs(refp)) > maxd_p) maxd_p = ep / (1.0 + fabs(refp));
            }
        }
        /* extrinsic: a bit's own prior does not move its own output */
        memcpy(out_q, prior, sizeof(prior));
        for (int s = 0; s < NSYM; s++) out_q[s * 5 + 2] += 37.0f;
        static float out_r[NN];
        mfsk_logmap_demap(mfsk_iter_demapper(w), out_q, out_r);
        int moved_own = 0, moved_other = 0;
        for (int s = 0; s < NSYM; s++) {
            if (fabsf(out_r[s * 5 + 2] - out_p[s * 5 + 2]) > 1e-3f * (1.0f + fabsf(out_p[s * 5 + 2]))) moved_own++;
            if (out_r[s * 5] != out_p[s * 5]) moved_other++;
        }
        TEST_ASSERT_EQUAL_INT(0, moved_own);
        if (rep == 0) TEST_ASSERT_TRUE(moved_other > NSYM / 2);
    }
    printf("    demapper against the definition in double: max error %.2g (no prior), %.2g (priors), relative\n", maxd,
           maxd_p);
    TEST_ASSERT_TRUE(maxd < 1e-4);
    TEST_ASSERT_TRUE(maxd_p < 1e-4);
    mfsk_iter_free(w);
}

/* A prior of +-MFSK_ITER_PIN on a bit removes the tones that disagree: the
 * other bits come out as from the agreeing half of the tones alone. */
static void test_a_pinned_bit_removes_the_tones_that_disagree(void)
{
    geometry();
    mfsk_iter_t *w = mfsk_iter_new(&gm, code, ilv, NN, NSYM);
    TEST_ASSERT_NOT_NULL(w);
    static mfsk_cplx rb[NSYM * NCAR];
    static double mu[NSYM][32];
    static float prior[NN], out[NN];
    uint8_t frame[100];
    int info[MFSK_LDPC_MAXK], cw[NN];
    rng_s = 0x5eed2;
    make_frame(frame, info, cw);
    make_read(cw, 6.0, 0, rb);
    direct_metrics(rb, mu);
    mfsk_logmap_prepare(mfsk_iter_demapper(w), rb);
    memset(prior, 0, sizeof(prior));
    for (int s = 0; s < NSYM; s++) {
        int bit = cw[ilv[s * 5 + 1]];
        prior[s * 5 + 1] = bit ? -MFSK_ITER_PIN : MFSK_ITER_PIN;
    }
    mfsk_logmap_demap(mfsk_iter_demapper(w), prior, out);
    double maxd = 0.0;
    for (int s = 0; s < NSYM; s++) {
        int bit = cw[ilv[s * 5 + 1]], allowed[32];
        for (int k = 0; k < 32; k++) allowed[k] = (((k ^ (k >> 1)) >> 3) & 1) == bit;
        double d[5];
        direct_symbol(mu[s], NULL, allowed, d);
        for (int b = 0; b < 5; b++) {
            if (b == 1) continue;
            double ref = d[b] > 30 ? 30 : d[b] < -30 ? -30 : d[b];
            double e = fabs(out[s * 5 + b] - ref) / (1.0 + fabs(ref));
            if (e > maxd) maxd = e;
        }
    }
    TEST_ASSERT_TRUE_MESSAGE(maxd < 1e-4, "the pinned bit's disagreeing tones still count");
    mfsk_iter_free(w);
}

/* ------------------------------------------------------------ the decoder */

/* The bench's sum-product (bicm_bench.c, kernel 1), double. */
static int ref_sp(const float *llr, double *post, int max_iter)
{
    static int built, ne, ev[17000], cst[1601], vdeg[NN], ved[NN][24];
    static double mvc[17000], mcv[17000];
    if (!built) {
        for (int ch = 0; ch < code->P; ch++) {
            cst[ch] = ne;
            for (int j = 0; j < code->cwidth; j++) {
                int v = code->C[ch * code->cwidth + j];
                if (v < 0) continue;
                ev[ne] = v;
                ved[v][vdeg[v]++] = ne++;
            }
        }
        cst[code->P] = ne;
        built = 1;
    }
    for (int e = 0; e < ne; e++) { mvc[e] = llr[ev[e]]; mcv[e] = 0.0; }
    int it, conv = 0;
    for (it = 0; it < max_iter && !conv; it++) {
        for (int ch = 0; ch < code->P; ch++) {
            int e0 = cst[ch], d = cst[ch + 1] - e0;
            double t[32], fw[33], bw[33];
            for (int k = 0; k < d; k++) {
                double x = mvc[e0 + k];
                if (x > 40) x = 40; else if (x < -40) x = -40;
                t[k] = tanh(0.5 * x);
            }
            fw[0] = 1.0;
            for (int k = 0; k < d; k++) fw[k + 1] = fw[k] * t[k];
            bw[d] = 1.0;
            for (int k = d - 1; k >= 0; k--) bw[k] = bw[k + 1] * t[k];
            for (int k = 0; k < d; k++) {
                double p = fw[k] * bw[k + 1];
                if (p > 1.0 - 1e-15) p = 1.0 - 1e-15; else if (p < -(1.0 - 1e-15)) p = -(1.0 - 1e-15);
                mcv[e0 + k] = 2.0 * atanh(p);
            }
        }
        for (int v = 0; v < NN; v++) {
            double sum = llr[v];
            for (int i = 0; i < vdeg[v]; i++) sum += mcv[ved[v][i]];
            post[v] = sum;
            for (int i = 0; i < vdeg[v]; i++) mvc[ved[v][i]] = sum - mcv[ved[v][i]];
        }
        int bad = 0;
        for (int ch = 0; ch < code->P && !bad; ch++) {
            int par = 0;
            for (int e = cst[ch]; e < cst[ch + 1]; e++) par ^= post[ev[e]] < 0;
            bad = par;
        }
        conv = !bad;
    }
    return conv;
}

static void test_float_decoder_agrees_with_double(void)
{
    geometry();
    mfsk_ldpc_sp_t *w = mfsk_ldpc_sp_new(code);
    TEST_ASSERT_NOT_NULL(w);
    static float llr[NN], post[NN];
    static double dpost[NN];
    uint8_t frame[100];
    int info[MFSK_LDPC_MAXK], cw[NN];
    rng_s = 0x5eed3;
    int trials = LIGHT ? 12 : 60, same_conv = 0, conv = 0, dec_diff = 0, close = 0, cmp = 0;
    for (int t = 0; t < trials; t++) {
        make_frame(frame, info, cw);
        double sigma = 0.80 + 0.25 * uni();        /* around the code's threshold */
        for (int i = 0; i < NN; i++)
            llr[i] = (float)((cw[i] ? -1.0 : 1.0) * 2.0 / (sigma * sigma) + 2.0 / sigma * gauss());
        int a = mfsk_ldpc_sp_decode(w, llr, post, MFSK_ITER_ITERS, NULL);
        int b = ref_sp(llr, dpost, MFSK_ITER_ITERS);
        same_conv += a == b;
        conv += b;
        for (int i = 0; i < NN; i++) {
            dec_diff += (post[i] < 0) != (dpost[i] < 0);
            if (fabs(dpost[i]) < 10.0) { cmp++; close += fabs(post[i] - dpost[i]) < 0.05 * (1.0 + fabs(dpost[i])); }
        }
    }
    printf("    sum-product float vs double, %d frames near the threshold: %d converged (double), same outcome %d, "
           "%d decisions differ in %d, %d of %d small posteriors within 5 %%\n",
           trials, conv, same_conv, dec_diff, trials * NN, close, cmp);
    TEST_ASSERT_TRUE(conv > trials / 4 && conv < trials);  /* the test is at the threshold */
    TEST_ASSERT_TRUE(same_conv >= trials - trials / 10);
    TEST_ASSERT_TRUE(dec_diff <= trials * NN / 200);
    mfsk_ldpc_sp_free(w);
}

/* --------------------------------------------------------------- the loop */

static int check_round2(void *user, const int *info) { (void)info; return ++*(int *)user == 2; }
static int check_never(void *user, const int *info) { (void)info; ++*(int *)user; return 0; }

static void test_the_loop_stops_at_the_first_pass(void)
{
    geometry();
    mfsk_iter_t *w = mfsk_iter_new(&gm, code, ilv, NN, NSYM);
    TEST_ASSERT_NOT_NULL(w);
    static mfsk_cplx rb[NSYM * NCAR];
    uint8_t frame[100];
    int info[MFSK_LDPC_MAXK], cw[NN], out[MFSK_LDPC_MAXK];
    rng_s = 0x5eed4;
    make_frame(frame, info, cw);
    make_read(cw, 30.0, 0, rb);                  /* clean: round 1 decodes */
    check_t k = { frame, 0, 0, 0 };
    TEST_ASSERT_EQUAL_INT(1, mfsk_iter_decode(w, rb, NULL, 3, 25, check_crc, &k, out));
    TEST_ASSERT_EQUAL_INT(1, k.calls);
    TEST_ASSERT_TRUE(k.right);
    TEST_ASSERT_EQUAL_INT_ARRAY(info, out, code->K);
    int n = 0;
    TEST_ASSERT_EQUAL_INT(2, mfsk_iter_decode(w, rb, NULL, 3, 25, check_round2, &n, NULL));
    TEST_ASSERT_EQUAL_INT(2, n);
    n = 0;
    TEST_ASSERT_EQUAL_INT(0, mfsk_iter_decode(w, rb, NULL, 3, 25, check_never, &n, NULL));
    TEST_ASSERT_EQUAL_INT(3, n);
    mfsk_iter_free(w);
}

/* Reads at the floor's cliff, faded and not: the loop decodes reads the
 * stock decode fails, always the frame sent; and later rounds are where its
 * gain is (the first alone is not the point). */
static void sweep_reads(double snr, int fade, int trials, uint64_t seed, int *stock, int *loop, int *wrong,
                        int *round1)
{
    geometry();
    mfsk_iter_t *w = mfsk_iter_new(&gm, code, ilv, NN, NSYM);
    TEST_ASSERT_NOT_NULL(w);
    static mfsk_cplx rb[NSYM * NCAR];
    static float llr_di[NN];
    uint8_t frame[100], bytes[100];
    int info[MFSK_LDPC_MAXK], cw[NN];
    rng_s = seed;
    *stock = *loop = *wrong = *round1 = 0;
    for (int t = 0; t < trials; t++) {
        make_frame(frame, info, cw);
        make_read(cw, snr, fade, rb);
        if (stock_decode(rb, llr_di, bytes)) {
            *stock += 1;
            *wrong += memcmp(bytes, frame, 100) != 0;
            continue;
        }
        check_t k = { frame, 0, 0, 0 };
        int r = mfsk_iter_decode(w, rb, NULL, MFSK_ITER_ROUNDS, MFSK_ITER_ITERS, check_crc, &k, NULL);
        TEST_ASSERT_EQUAL_INT(r ? r : MFSK_ITER_ROUNDS, k.calls);
        if (r) {
            *loop += 1;
            *wrong += !k.right;
            *round1 += r == 1;
        }
    }
    mfsk_iter_free(w);
}

static void test_the_loop_decodes_reads_the_stock_decode_fails(void)
{
    int trials = LIGHT ? 16 : 60;
    int st, lp, wr, r1;
    sweep_reads(5.5, 0, trials, 0xa11ce, &st, &lp, &wr, &r1);
    printf("    unfaded, tone 7.4 dB over a bin's noise, %d reads: stock %d, the loop %d more (%d in round 1), wrong %d\n",
           trials, st, lp, r1, wr);
    TEST_ASSERT_EQUAL_INT(0, wr);
    TEST_ASSERT_TRUE(st < trials * 3 / 4);
    TEST_ASSERT_TRUE_MESSAGE(lp >= trials / 8, "the loop adds too few frames without fading");
    sweep_reads(9.0, 8, trials, 0xfade5, &st, &lp, &wr, &r1);
    printf("    Rayleigh fades of 8 symbols, mean 9.5 dB, %d reads: stock %d, the loop %d more (%d in round 1), wrong %d\n",
           trials, st, lp, r1, wr);
    TEST_ASSERT_EQUAL_INT(0, wr);
    TEST_ASSERT_TRUE(st < trials * 3 / 4);
    TEST_ASSERT_TRUE_MESSAGE(lp >= trials / 8, "the loop adds too few frames on fading");
    TEST_ASSERT_TRUE_MESSAGE(lp > r1, "nothing came from the rounds after the first");
}

/* Garbage never comes out as a frame: a read's symbols shuffled (its energy
 * statistics, no codeword) and noise alone. */
static void test_garbage_never_passes(void)
{
    geometry();
    mfsk_iter_t *w = mfsk_iter_new(&gm, code, ilv, NN, NSYM);
    TEST_ASSERT_NOT_NULL(w);
    static mfsk_cplx rb[NSYM * NCAR], sh[NSYM * NCAR];
    uint8_t frame[100];
    int info[MFSK_LDPC_MAXK], cw[NN], perm[NSYM];
    rng_s = 0x9a7ba9e;
    int trials = LIGHT ? 10 : 100, passes = 0, checks = 0;
    for (int t = 0; t < trials; t++) {
        make_frame(frame, info, cw);
        make_read(cw, t % 2 ? 0.0 : 8.0, t % 4 == 2 ? 8 : 0, rb);
        for (int s = 0; s < NSYM; s++) perm[s] = s;
        for (int s = NSYM - 1; s > 0; s--) {
            int j = (int)(uni() * (s + 1));
            int x = perm[s]; perm[s] = perm[j]; perm[j] = x;
        }
        for (int s = 0; s < NSYM; s++) memcpy(&sh[s * NCAR], &rb[perm[s] * NCAR], sizeof(mfsk_cplx) * NCAR);
        check_t k = { NULL, 0, 0, 0 };
        passes += mfsk_iter_decode(w, sh, NULL, MFSK_ITER_ROUNDS, MFSK_ITER_ITERS, check_crc, &k, NULL) != 0;
        checks += k.calls;
    }
    printf("    %d shuffled or noise-only reads, %d CRC checks: %d passed\n", trials, checks, passes);
    TEST_ASSERT_EQUAL_INT(trials * MFSK_ITER_ROUNDS, checks);
    TEST_ASSERT_EQUAL_INT(0, passes);
    mfsk_iter_free(w);
}

/* ------------------------------------------------------ the whole receiver */

/* What a receiver did with a burst: its reads, in order, each with a hash
 * of its bins and LLRs and the stock verdict, and whether that verdict is
 * what the stock demapper and decoder give on those bins, recomputed here. */
#define MAXREADS 24
typedef struct {
    int n, consistent;
    uint64_t h[MAXREADS];
    int pass[MAXREADS];
} reads_t;

static uint64_t fnv(const void *p, size_t n, uint64_t h)
{
    const unsigned char *c = (const unsigned char *)p;
    for (size_t i = 0; i < n; i++) { h ^= c[i]; h *= 1099511628211ULL; }
    return h;
}

static int read_hook(void *user, const void *rbv, int nsym, int nc, const float *llr, int n, int pass)
{
    reads_t *r = (reads_t *)user;
    const mfsk_cplx *rb = (const mfsk_cplx *)rbv;
    if (r->n < MAXREADS) {
        r->h[r->n] = fnv(llr, sizeof(float) * (size_t)n, fnv(rb, sizeof(mfsk_cplx) * (size_t)nsym * nc, 1469598103934665603ULL));
        r->pass[r->n] = pass;
        r->n++;
    }
    static float mine[NN];
    uint8_t bytes[100];
    int p = stock_decode(rb, mine, bytes);
    if (p != pass || memcmp(mine, llr, sizeof(float) * NN)) r->consistent = 0;
    return 0;
}

static int run_burst(void *rx, const int16_t *buf, int n, const uint8_t *frame, reads_t *r, int *path)
{
    const modem_backend_t *be = &modem_backend_mfsk;
    memset(r, 0, sizeof(*r));
    r->consistent = 1;
    mfsk_be_set_read_hook(rx, read_hook, r);
    int nin = be->nin(rx), got = 0;
    uint8_t out[128];
    for (int off = 0; off + nin <= n; off += nin)
        if (be->rawdata_rx(rx, out, buf + off) > 0 && !got) {
            got = memcmp(out, frame, 100) ? 2 : 1;
            *path = mfsk_be_rx_decode_path(rx);
        }
    return got;
}

/* One floor burst, peak 4000, in white noise at snr3k (dB), 0.5 s of lead
 * and 2 s of tail. */
static int make_burst(void *tx, double snr3k, uint8_t *frame, int16_t *buf)
{
    const modem_backend_t *be = &modem_backend_mfsk;
    int info[MFSK_LDPC_MAXK], cw[NN];
    make_frame(frame, info, cw);
    static int16_t pre[60000], dat[120000], pst[60000];
    int np = be->preamble_tx(tx, pre), nd = be->rawdata_tx(tx, dat, frame), ns = be->postamble_tx(tx, pst);
    int nb = np + nd + ns, lead = 4000 + (int)(uni() * 1280), n = lead + nb + 16000;
    double pk = 0.0, ps = 0.0;
    for (int i = 0; i < nb; i++) {
        double v = i < np ? pre[i] : i < np + nd ? dat[i - np] : pst[i - np - nd];
        if (fabs(v) > pk) pk = fabs(v);
        ps += v * v;
    }
    double g = 4000.0 / pk, sigma = sqrt(ps / nb * g * g / (pow(10.0, snr3k / 10.0) * (3000.0 / 4000.0)));
    for (int i = 0; i < n; i++) {
        int b = i - lead;
        double v = b < 0 || b >= nb ? 0.0 : (b < np ? pre[b] : b < np + nd ? dat[b - np] : pst[b - np - nd]) * g;
        v += sigma * gauss();
        buf[i] = (int16_t)lrint(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
    }
    return n;
}

static void test_off_is_the_stock_receiver_and_on_only_adds(void)
{
    const modem_backend_t *be = &modem_backend_mfsk;
    geometry();
    void *tx = be->open(MERCURY_MODE_MFSK);
    void *off = be->open(MERCURY_MODE_MFSK);   /* the default: off */
    void *on = be->open(MERCURY_MODE_MFSK);
    TEST_ASSERT_EQUAL_INT(0, mfsk_be_get_iterative(off));
    TEST_ASSERT_EQUAL_INT(1, mfsk_be_set_iterative(on, 1));
    static int16_t buf[200000];
    uint8_t frame[100];
    static reads_t ra, rb;
    /* around the floor's AWGN cliff (-12.3 dB), above it, and noise alone */
    const double snrs[] = { -12.6, -12.4, -12.2, -11.5, 0.0, -99.0 };
    int per = LIGHT ? 1 : 4, n_off = 0, n_on = 0, by_loop = 0, reads_off = 0;
    rng_s = 0xb0057;
    for (unsigned i = 0; i < sizeof(snrs) / sizeof(snrs[0]); i++)
        for (int k = 0; k < per; k++) {
            int n = make_burst(tx, snrs[i], frame, buf);
            if (snrs[i] < -90) for (int j = 0; j < n; j++) buf[j] = (int16_t)lrint(800.0 * gauss());
            int pa = -1, pb = -1;
            int ga = run_burst(off, buf, n, frame, &ra, &pa);
            int gb = run_burst(on, buf, n, frame, &rb, &pb);
            /* off: every read the stock decode's, and a frame exactly when
             * one passed, the bytes sent */
            TEST_ASSERT_TRUE_MESSAGE(ra.consistent, "a read's verdict is not the stock decode's");
            int any = 0;
            for (int j = 0; j < ra.n; j++) any |= ra.pass[j];
            TEST_ASSERT_EQUAL_INT(any, ga != 0);
            TEST_ASSERT_TRUE(ga != 2 && gb != 2);
            if (ga) TEST_ASSERT_EQUAL_INT(0, pa);
            /* on: the same reads up to its first pass, never a frame lost */
            TEST_ASSERT_TRUE(rb.consistent);
            int m = ra.n < rb.n ? ra.n : rb.n;
            for (int j = 0; j < m; j++) {
                TEST_ASSERT_EQUAL_UINT64(ra.h[j], rb.h[j]);
                TEST_ASSERT_EQUAL_INT(ra.pass[j], rb.pass[j]);
            }
            if (ga) TEST_ASSERT_EQUAL_INT(1, gb);
            if (gb && !ga) { TEST_ASSERT_EQUAL_INT(MFSK_DECODE_PATH_ITERATIVE, pb); by_loop++; }
            if (gb && pb == 0) TEST_ASSERT_EQUAL_INT(1, ga);
            n_off += ga == 1;
            n_on += gb == 1;
            reads_off += ra.n;
        }
    printf("    %d bursts, %d reads: off delivers %d, on %d (%d through the loop)\n",
           per * (int)(sizeof(snrs) / sizeof(snrs[0])), reads_off, n_off, n_on, by_loop);
    TEST_ASSERT_EQUAL_INT(n_off + by_loop, n_on);
    TEST_ASSERT_TRUE(n_off >= per);     /* at least the clean bursts */
    be->close(tx); be->close(off); be->close(on);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_off_by_default_and_the_environment_wins);
    RUN_TEST(test_demapper_is_the_exact_log_map);
    RUN_TEST(test_a_pinned_bit_removes_the_tones_that_disagree);
    RUN_TEST(test_float_decoder_agrees_with_double);
    RUN_TEST(test_the_loop_stops_at_the_first_pass);
    RUN_TEST(test_the_loop_decodes_reads_the_stock_decode_fails);
    RUN_TEST(test_garbage_never_passes);
    RUN_TEST(test_off_is_the_stock_receiver_and_on_only_adds);
    return UNITY_END();
}
