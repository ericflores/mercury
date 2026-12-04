/* test_ldpc_bp_resume -- sum-product in instalments (modem/freedv/
 * ldpc_bp_resume.c): run without interruption it is the stock decoder bit
 * for bit, and N iterations then M more are N+M at once.
 *
 *  - the hard decisions, the iteration count, the parity count and the last
 *    posterior of ldpc_bp_run(bp, max_iter) equal run_ldpc_decoder_post()'s
 *    at that max_iter, memcmp, for pure noise (never converges), a random
 *    codeword over BPSK AWGN near the cliff and clean, on every code below
 *    (which cover the staircase-tail and the plain graphs of init_c_v_nodes)
 *    and with the shortening DATAC16 uses (128 unused data bits pinned);
 *  - the accumulated posteriors equal the sum, iteration by iteration, of
 *    the stock decoder's last posterior run to 1, 2, ... iterations;
 *  - 10 + 15 and 5 x 5 equal 25 (everything above, memcmp), also on a
 *    converging input, where the later calls do nothing;
 *  - starting again on another input leaves nothing of the first;
 *  - the rows ldpc_bp_rows() gives are the code's parity checks.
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
#include "interldpc.h"
#include "ldpc_bp_resume.h"
#include "ldpc_codes.h"
#include "mpdecode_core.h"

void setUp(void) {}
void tearDown(void) {}

static uint64_t rng_s = 0x2545F4914F6CDD1DULL;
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

/* A codeword of the code, BPSK over AWGN at ebn0 dB (rate of the whole
 * code); kind 0: noise only, 1: the codeword at ebn0, 2: clean. */
static void make_input(struct LDPC *l, float *in, int kind, double ebn0, int shortened)
{
    int N = l->CodeLength, M = l->NumberParityBits, K = N - M;
    unsigned char *ib = malloc((size_t)K), *pb = malloc((size_t)M);
    int used = shortened ? K / 2 : K;
    for (int i = 0; i < K; i++) ib[i] = i < used ? (uni() < 0.5) : 1;
    encode(l, ib, pb);
    double rate = (double)used / (double)(used + M);
    double sig = sqrt(1.0 / (2.0 * rate * pow(10.0, ebn0 / 10.0)));
    for (int i = 0; i < N; i++) {
        int bit = i < K ? ib[i] : pb[i - K];
        if (shortened && i >= used && i < K) { in[i] = -100.0f; continue; }
        double y = kind == 0 ? sig * gauss() : (bit ? -1.0 : 1.0) + (kind == 1 ? sig * gauss() : 0.0);
        in[i] = (float)(2.0 * y / (sig * sig));
    }
    free(ib); free(pb);
}

static void check_equal_to_stock(struct LDPC *l, ldpc_bp_t *bp, const float *in, int max_iter, const char *what)
{
    int N = l->CodeLength;
    char msg[160];
    uint8_t *os = malloc((size_t)N);
    float *ps = malloc(sizeof(float) * (size_t)N), *inc = malloc(sizeof(float) * (size_t)N);
    memcpy(inc, in, sizeof(float) * (size_t)N);
    memset(os, 0xA5, (size_t)N);
    int pcc_s = -12345;
    int keep = l->max_iter;
    l->max_iter = max_iter;
    int it_s = run_ldpc_decoder_post(l, os, inc, &pcc_s, ps);
    l->max_iter = keep;

    ldpc_bp_start(bp, in);
    int ran = ldpc_bp_run(bp, max_iter);
    snprintf(msg, sizeof(msg), "%s %s max_iter %d: iterations", l->name, what, max_iter);
    TEST_ASSERT_EQUAL_INT_MESSAGE(it_s, ran, msg);
    TEST_ASSERT_EQUAL_INT(it_s, ldpc_bp_iterations(bp));
    snprintf(msg, sizeof(msg), "%s %s max_iter %d: decisions", l->name, what, max_iter);
    TEST_ASSERT_EQUAL_MEMORY_MESSAGE(os, ldpc_bp_decisions(bp), (size_t)N, msg);
    snprintf(msg, sizeof(msg), "%s %s max_iter %d: posterior", l->name, what, max_iter);
    TEST_ASSERT_EQUAL_MEMORY_MESSAGE(ps, ldpc_bp_posterior(bp), sizeof(float) * (size_t)N, msg);
    if (pcc_s != -12345) {
        snprintf(msg, sizeof(msg), "%s %s max_iter %d: parity count", l->name, what, max_iter);
        TEST_ASSERT_EQUAL_INT_MESSAGE(pcc_s, ldpc_bp_parity_count(bp), msg);
    } else {
        /* stopped on "every data bit decodes 0": the count was never set */
        TEST_ASSERT_TRUE(ldpc_bp_converged(bp));
    }
    /* stopped before the cap exactly when the stock decoder did */
    if (it_s < max_iter) TEST_ASSERT_TRUE(ldpc_bp_converged(bp));
    free(os); free(ps); free(inc);
}

static const char *CODES[] = { "H_128_256_5", "H_256_512_4", "H_256_768_22", "H_1024_2048_4f",
                               "H_IRA_3072_1536", "HRAb_396_504" };

static void test_uninterrupted_is_stock(void)
{
    for (unsigned c = 0; c < sizeof(CODES) / sizeof(CODES[0]); c++) {
        struct LDPC l;
        ldpc_codes_setup(&l, (char *)CODES[c]);
        ldpc_bp_t *bp = ldpc_bp_new(&l);
        TEST_ASSERT_NOT_NULL(bp);
        TEST_ASSERT_EQUAL_INT(l.CodeLength, ldpc_bp_n(bp));
        TEST_ASSERT_EQUAL_INT(l.NumberParityBits, ldpc_bp_m(bp));
        float *in = malloc(sizeof(float) * (size_t)l.CodeLength);
        int big = l.CodeLength > 3000;
        for (int sh = 0; sh < 2; sh++)
            for (int kind = 0; kind < 3; kind++) {
                int reps = big ? 1 : 6;
                for (int r = 0; r < reps; r++) {
                    make_input(&l, in, kind, kind == 1 ? 1.0 + 0.25 * r : 1.0, sh);
                    check_equal_to_stock(&l, bp, in, 100, "uninterrupted");
                    check_equal_to_stock(&l, bp, in, 25, "capped");
                    check_equal_to_stock(&l, bp, in, 1, "one");
                }
            }
        free(in);
        ldpc_bp_free(bp);
    }
}

/* The sum of the stock decoder's last posterior at 1, 2, ... n iterations. */
static void test_accumulated_is_the_sum(void)
{
    struct LDPC l;
    ldpc_codes_setup(&l, "H_256_768_22");
    set_data_bits_per_frame(&l, 128);
    int N = l.CodeLength;
    ldpc_bp_t *bp = ldpc_bp_new(&l);
    float *in = malloc(sizeof(float) * (size_t)N), *sum = calloc((size_t)N, sizeof(float));
    float *ps = malloc(sizeof(float) * (size_t)N), *inc = malloc(sizeof(float) * (size_t)N);
    uint8_t *os = malloc((size_t)N);
    for (int rep = 0; rep < 6; rep++) {
        make_input(&l, in, 1, 0.5 + 0.5 * rep, 1);
        ldpc_bp_start(bp, in);
        int n = ldpc_bp_run(bp, 30);
        memset(sum, 0, sizeof(float) * (size_t)N);
        int keep = l.max_iter;
        for (int k = 1; k <= n; k++) {
            l.max_iter = k;
            int pcc = 0;
            memcpy(inc, in, sizeof(float) * (size_t)N);
            run_ldpc_decoder_post(&l, os, inc, &pcc, ps);
            for (int i = 0; i < N; i++) sum[i] += ps[i];
        }
        l.max_iter = keep;
        if (FP_EXACT) {
            TEST_ASSERT_EQUAL_MEMORY(sum, ldpc_bp_accumulated(bp), sizeof(float) * (size_t)N);
        } else if (ldpc_bp_converged(bp)) {   /* x87: fp_exact.h */
            const float *acc = ldpc_bp_accumulated(bp);
            for (int i = 0; i < N; i++) {
                TEST_ASSERT_TRUE((sum[i] < 0) == (acc[i] < 0));
                TEST_ASSERT_FLOAT_WITHIN(1e-3f * (fabsf(sum[i]) + 1.0f), sum[i], acc[i]);
            }
        }
    }
    free(in); free(sum); free(ps); free(inc); free(os);
    ldpc_bp_free(bp);
}

static void snapshot_equal(ldpc_bp_t *a, ldpc_bp_t *b, int N, const char *what)
{
    TEST_ASSERT_EQUAL_INT_MESSAGE(ldpc_bp_iterations(a), ldpc_bp_iterations(b), what);
    TEST_ASSERT_EQUAL_INT_MESSAGE(ldpc_bp_converged(a), ldpc_bp_converged(b), what);
    TEST_ASSERT_EQUAL_INT_MESSAGE(ldpc_bp_parity_count(a), ldpc_bp_parity_count(b), what);
    TEST_ASSERT_EQUAL_MEMORY_MESSAGE(ldpc_bp_decisions(a), ldpc_bp_decisions(b), (size_t)N, what);
    TEST_ASSERT_EQUAL_MEMORY_MESSAGE(ldpc_bp_posterior(a), ldpc_bp_posterior(b), sizeof(float) * (size_t)N, what);
    TEST_ASSERT_EQUAL_MEMORY_MESSAGE(ldpc_bp_accumulated(a), ldpc_bp_accumulated(b), sizeof(float) * (size_t)N, what);
}

static void test_instalments_equal_whole(void)
{
    struct LDPC l;
    ldpc_codes_setup(&l, "H_256_768_22");
    set_data_bits_per_frame(&l, 128);
    int N = l.CodeLength;
    ldpc_bp_t *a = ldpc_bp_new(&l), *b = ldpc_bp_new(&l);
    float *in = malloc(sizeof(float) * (size_t)N);
    int conv = 0, notconv = 0;
    for (int rep = 0; rep < 24; rep++) {
        make_input(&l, in, rep % 4 == 3 ? 2 : 1, 0.25 * rep, 1);   /* some converge, some not */
        ldpc_bp_start(a, in);
        ldpc_bp_run(a, 25);
        if (ldpc_bp_converged(a)) conv++; else notconv++;
        ldpc_bp_start(b, in);
        ldpc_bp_run(b, 10);
        ldpc_bp_run(b, 15);
        snapshot_equal(a, b, N, "10+15 vs 25");
        ldpc_bp_start(b, in);
        for (int k = 0; k < 5; k++) ldpc_bp_run(b, 5);
        snapshot_equal(a, b, N, "5x5 vs 25");
        ldpc_bp_start(b, in);
        for (int k = 0; k < 25; k++) ldpc_bp_run(b, 1);
        snapshot_equal(a, b, N, "25x1 vs 25");
        /* 25 then 75 more is 100 at once */
        ldpc_bp_run(a, 75);
        ldpc_bp_start(b, in);
        ldpc_bp_run(b, 100);
        snapshot_equal(a, b, N, "25+75 vs 100");
        /* a converged decode runs no more */
        if (ldpc_bp_converged(b)) TEST_ASSERT_EQUAL_INT(0, ldpc_bp_run(b, 10));
    }
    TEST_ASSERT_TRUE_MESSAGE(conv > 0 && notconv > 0, "the inputs must include both kinds");
    free(in);
    ldpc_bp_free(a); ldpc_bp_free(b);
}

/* Starting again forgets the last decode, including its messages. */
static void test_restart_forgets(void)
{
    struct LDPC l;
    ldpc_codes_setup(&l, "H_256_768_22");
    set_data_bits_per_frame(&l, 128);
    int N = l.CodeLength;
    ldpc_bp_t *a = ldpc_bp_new(&l), *b = ldpc_bp_new(&l);
    float *in1 = malloc(sizeof(float) * (size_t)N), *in2 = malloc(sizeof(float) * (size_t)N);
    make_input(&l, in1, 1, 0.5, 1);
    make_input(&l, in2, 1, 1.5, 1);
    ldpc_bp_start(a, in1);
    ldpc_bp_run(a, 40);
    ldpc_bp_start(a, in2);
    ldpc_bp_run(a, 25);
    ldpc_bp_start(b, in2);
    ldpc_bp_run(b, 25);
    snapshot_equal(a, b, N, "restart vs fresh");
    free(in1); free(in2);
    ldpc_bp_free(a); ldpc_bp_free(b);
}

static void test_graph_rows(void)
{
    struct LDPC l;
    ldpc_codes_setup(&l, "H_256_768_22");
    ldpc_bp_t *bp = ldpc_bp_new(&l);
    int m = ldpc_bp_m(bp), e = ldpc_bp_edges(bp);
    int *st = malloc(sizeof(int) * (size_t)(m + 1)), *cols = malloc(sizeof(int) * (size_t)e);
    ldpc_bp_rows(bp, st, cols);
    TEST_ASSERT_EQUAL_INT(0, st[0]);
    TEST_ASSERT_EQUAL_INT(e, st[m]);
    for (int i = 0; i < e; i++) TEST_ASSERT_TRUE(cols[i] >= 0 && cols[i] < l.CodeLength);
    /* a codeword satisfies every row: the rows are the code's checks */
    unsigned char ib[256], pb[512], cw[768];
    for (int t = 0; t < 20; t++) {
        for (int i = 0; i < 256; i++) ib[i] = uni() < 0.5;
        encode(&l, ib, pb);
        for (int i = 0; i < 768; i++) cw[i] = i < 256 ? ib[i] : pb[i - 256];
        for (int r = 0; r < m; r++) {
            int p = 0;
            for (int k = st[r]; k < st[r + 1]; k++) p ^= cw[cols[k]];
            TEST_ASSERT_EQUAL_INT(0, p);
        }
    }
    free(st); free(cols);
    ldpc_bp_free(bp);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_uninterrupted_is_stock);
    RUN_TEST(test_accumulated_is_the_sum);
    RUN_TEST(test_instalments_equal_whole);
    RUN_TEST(test_restart_forgets);
    RUN_TEST(test_graph_rows);
    return UNITY_END();
}
