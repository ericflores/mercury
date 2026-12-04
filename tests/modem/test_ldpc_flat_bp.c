/* test_ldpc_flat_bp -- bit-identity of ldpc_flat_bp against ldpc_bp_resume
 * across every LDPC code and every SIMD kernel this CPU supports.
 *
 *  - for each code in CODES and each available kernel from
 *    ldpc_flat_variants() (forced with ldpc_flat_force()), checks bit-for-bit
 *    identity of decisions, iteration count, converged flag, parity count,
 *    last posterior and accumulated posterior against ldpc_bp_resume on one
 *    run to 25, 10+15, 5x5, 25x1, and to 100, over pure noise, near-cliff
 *    AWGN, clean codewords, and all-zero data codewords (with and without
 *    shortening);
 *  - verifies restart isolation, n <= 0 / post-convergence no-op behaviour,
 *    early_stop ignoring (matching ldpc_bp_resume), auto variant selection,
 *    and graph row metadata equality with ldpc_bp_resume.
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
#include "ldpc_flat.h"
#include "ldpc_flat_bp.h"
#include "mpdecode_core.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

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

/* kind 0: noise only, 1: random codeword at ebn0 dB, 2: clean random codeword,
 * 3: clean all-zero data codeword (exercises the bitErrors == 0 halt rule). */
static void make_input(struct LDPC *l, float *in, int kind, double ebn0, int shortened)
{
    int N = l->CodeLength, M = l->NumberParityBits, K = N - M;
    unsigned char *ib = malloc((size_t)K), *pb = malloc((size_t)M);
    int used = shortened ? K / 2 : K;
    for (int i = 0; i < K; i++) {
        if (kind == 3)
            ib[i] = 0;
        else
            ib[i] = i < used ? (uni() < 0.5) : 1;
    }
    encode(l, ib, pb);
    double rate = (double)used / (double)(used + M);
    double sig = sqrt(1.0 / (2.0 * rate * pow(10.0, ebn0 / 10.0)));
    for (int i = 0; i < N; i++) {
        int bit = i < K ? ib[i] : pb[i - K];
        if (kind != 3 && shortened && i >= used && i < K) { in[i] = -100.0f; continue; }
        double y = kind == 0 ? sig * gauss()
                             : (bit ? -1.0 : 1.0) + (kind == 1 ? sig * gauss() : 0.0);
        in[i] = (float)(2.0 * y / (sig * sig));
    }
    free(ib);
    free(pb);
}

struct bp_snap {
    int iters, converged, pcc;
    uint8_t *dec;
    float *post, *acc;
};

static void snap_alloc(struct bp_snap *s, int N)
{
    s->dec = malloc((size_t)N);
    s->post = malloc(sizeof(float) * (size_t)N);
    s->acc = malloc(sizeof(float) * (size_t)N);
}

static void snap_free(struct bp_snap *s)
{
    free(s->dec);
    free(s->post);
    free(s->acc);
}

static void snap_take_ref(struct bp_snap *s, const ldpc_bp_t *ref, int N)
{
    s->iters = ldpc_bp_iterations(ref);
    s->converged = ldpc_bp_converged(ref);
    s->pcc = ldpc_bp_parity_count(ref);
    memcpy(s->dec, ldpc_bp_decisions(ref), (size_t)N);
    memcpy(s->post, ldpc_bp_posterior(ref), sizeof(float) * (size_t)N);
    memcpy(s->acc, ldpc_bp_accumulated(ref), sizeof(float) * (size_t)N);
}

static void assert_matches_snap(const ldpc_flat_bp_t *fbp, const struct bp_snap *s,
                                int N, const char *ctx)
{
    char msg[220];
    if (!FP_EXACT) {   /* x87: fp_exact.h -- where both converged, the same decision */
        if (!s->converged || !ldpc_flat_bp_converged(fbp)) return;
        snprintf(msg, sizeof(msg), "%s (x87): iterations", ctx);
        TEST_ASSERT_TRUE_MESSAGE(abs(s->iters - ldpc_flat_bp_iterations(fbp)) <= 1, msg);
        snprintf(msg, sizeof(msg), "%s (x87): parity_count", ctx);
        TEST_ASSERT_EQUAL_INT_MESSAGE(s->pcc, ldpc_flat_bp_parity_count(fbp), msg);
        snprintf(msg, sizeof(msg), "%s (x87): decisions", ctx);
        TEST_ASSERT_EQUAL_MEMORY_MESSAGE(s->dec, ldpc_flat_bp_decisions(fbp), (size_t)N, msg);
        return;
    }
    snprintf(msg, sizeof(msg), "%s: iterations", ctx);
    TEST_ASSERT_EQUAL_INT_MESSAGE(s->iters, ldpc_flat_bp_iterations(fbp), msg);
    snprintf(msg, sizeof(msg), "%s: converged", ctx);
    TEST_ASSERT_EQUAL_INT_MESSAGE(s->converged, ldpc_flat_bp_converged(fbp), msg);
    snprintf(msg, sizeof(msg), "%s: parity_count", ctx);
    TEST_ASSERT_EQUAL_INT_MESSAGE(s->pcc, ldpc_flat_bp_parity_count(fbp), msg);
    snprintf(msg, sizeof(msg), "%s: decisions", ctx);
    TEST_ASSERT_EQUAL_MEMORY_MESSAGE(s->dec, ldpc_flat_bp_decisions(fbp), (size_t)N, msg);
    snprintf(msg, sizeof(msg), "%s: posterior", ctx);
    TEST_ASSERT_EQUAL_MEMORY_MESSAGE(s->post, ldpc_flat_bp_posterior(fbp),
                                     sizeof(float) * (size_t)N, msg);
    snprintf(msg, sizeof(msg), "%s: accumulated", ctx);
    TEST_ASSERT_EQUAL_MEMORY_MESSAGE(s->acc, ldpc_flat_bp_accumulated(fbp),
                                     sizeof(float) * (size_t)N, msg);
}

#define ITERS_EQ(want, got, ctx) \
    do { if (FP_EXACT) TEST_ASSERT_EQUAL_INT_MESSAGE((want), (got), (ctx)); \
         else TEST_ASSERT_TRUE_MESSAGE(abs((want) - (got)) <= 1, (ctx)); } while (0)

static const char *CODES[] = { "H_128_256_5", "H_256_512_4", "H_256_768_22", "H_1024_2048_4f",
                               "H_IRA_3072_1536", "HRAb_396_504" };

#define MAX_VARIANTS 16

static void check_all_schedules(const char *cname, const char *vname, ldpc_flat_bp_t *fbp,
                                const float *in, int N,
                                const struct bp_snap *s10, const struct bp_snap *s25,
                                const struct bp_snap *s100, const char *tag)
{
    char ctx[180];

    /* 1. One run to 25 */
    ldpc_flat_bp_start(fbp, in);
    int r25 = ldpc_flat_bp_run(fbp, 25);
    snprintf(ctx, sizeof(ctx), "%s [%s] %s run(25)", cname, vname, tag);
    ITERS_EQ(s25->iters, r25, ctx);
    assert_matches_snap(fbp, s25, N, ctx);
    if (ldpc_flat_bp_converged(fbp))
        TEST_ASSERT_EQUAL_INT_MESSAGE(0, ldpc_flat_bp_run(fbp, 5), ctx);

    /* 2. 10 + 15 */
    ldpc_flat_bp_start(fbp, in);
    int r10 = ldpc_flat_bp_run(fbp, 10);
    snprintf(ctx, sizeof(ctx), "%s [%s] %s 10+15 @10", cname, vname, tag);
    ITERS_EQ(s10->iters, r10, ctx);
    assert_matches_snap(fbp, s10, N, ctx);
    int r15 = ldpc_flat_bp_run(fbp, 15);
    snprintf(ctx, sizeof(ctx), "%s [%s] %s 10+15 @25", cname, vname, tag);
    ITERS_EQ(s25->iters - s10->iters, r15, ctx);
    assert_matches_snap(fbp, s25, N, ctx);

    /* 3. 5 x 5 */
    ldpc_flat_bp_start(fbp, in);
    int sum5 = 0;
    for (int k = 0; k < 5; k++) sum5 += ldpc_flat_bp_run(fbp, 5);
    snprintf(ctx, sizeof(ctx), "%s [%s] %s 5x5", cname, vname, tag);
    ITERS_EQ(s25->iters, sum5, ctx);
    assert_matches_snap(fbp, s25, N, ctx);

    /* 4. 25 x 1 */
    ldpc_flat_bp_start(fbp, in);
    int sum1 = 0;
    for (int k = 0; k < 25; k++) sum1 += ldpc_flat_bp_run(fbp, 1);
    snprintf(ctx, sizeof(ctx), "%s [%s] %s 25x1", cname, vname, tag);
    ITERS_EQ(s25->iters, sum1, ctx);
    assert_matches_snap(fbp, s25, N, ctx);

    /* Continue 25 -> +75 = 100 */
    int r75 = ldpc_flat_bp_run(fbp, 75);
    snprintf(ctx, sizeof(ctx), "%s [%s] %s 25+75", cname, vname, tag);
    ITERS_EQ(s100->iters - s25->iters, r75, ctx);
    assert_matches_snap(fbp, s100, N, ctx);

    /* 5. One run to 100 */
    ldpc_flat_bp_start(fbp, in);
    int r100 = ldpc_flat_bp_run(fbp, 100);
    snprintf(ctx, sizeof(ctx), "%s [%s] %s run(100)", cname, vname, tag);
    ITERS_EQ(s100->iters, r100, ctx);
    assert_matches_snap(fbp, s100, N, ctx);
}

static void test_variants_bit_identical_to_resume(void)
{
    const char *vnames[MAX_VARIANTS];
    int nvar = ldpc_flat_variants(vnames, MAX_VARIANTS);
    TEST_ASSERT_TRUE(nvar >= 1);

    for (unsigned c = 0; c < sizeof(CODES) / sizeof(CODES[0]); c++) {
        struct LDPC l;
        ldpc_codes_setup(&l, (char *)CODES[c]);
        int N = l.CodeLength;

        ldpc_bp_t *ref = ldpc_bp_new(&l);
        TEST_ASSERT_NOT_NULL(ref);

        ldpc_flat_bp_t *fbp[MAX_VARIANTS];
        for (int v = 0; v < nvar; v++) {
            TEST_ASSERT_EQUAL_INT(0, ldpc_flat_force(vnames[v]));
            fbp[v] = ldpc_flat_bp_new(&l);
            TEST_ASSERT_NOT_NULL(fbp[v]);
            TEST_ASSERT_EQUAL_STRING(vnames[v], ldpc_flat_bp_variant(fbp[v]));
            TEST_ASSERT_EQUAL_INT(N, ldpc_flat_bp_n(fbp[v]));
            TEST_ASSERT_EQUAL_INT(l.NumberParityBits, ldpc_flat_bp_m(fbp[v]));
        }
        ldpc_flat_force(NULL);

        float *in = malloc(sizeof(float) * (size_t)N);
        struct bp_snap s10, s25, s100;
        snap_alloc(&s10, N);
        snap_alloc(&s25, N);
        snap_alloc(&s100, N);

        int big = N > 3000;
        for (int sh = 0; sh < 2; sh++) {
            for (int kind = 0; kind < 4; kind++) {
                if (kind == 3 && sh == 1) continue;
                int reps = (kind == 1) ? (big ? 2 : 4) : 1;
                for (int r = 0; r < reps; r++) {
                    double ebn0 = (kind == 1) ? (0.5 + 0.5 * r) : 1.0;
                    make_input(&l, in, kind, ebn0, sh);

                    ldpc_bp_start(ref, in);
                    ldpc_bp_run(ref, 10);
                    snap_take_ref(&s10, ref, N);
                    ldpc_bp_run(ref, 15);
                    snap_take_ref(&s25, ref, N);
                    ldpc_bp_run(ref, 75);
                    snap_take_ref(&s100, ref, N);

                    char tag[64];
                    snprintf(tag, sizeof(tag), "sh=%d kind=%d r=%d", sh, kind, r);
                    for (int v = 0; v < nvar; v++)
                        check_all_schedules(CODES[c], vnames[v], fbp[v], in, N,
                                            &s10, &s25, &s100, tag);
                }
            }
        }

        snap_free(&s10);
        snap_free(&s25);
        snap_free(&s100);
        free(in);
        for (int v = 0; v < nvar; v++) ldpc_flat_bp_free(fbp[v]);
        ldpc_bp_free(ref);
    }
}

static void test_restart_zero_iters_and_early_stop(void)
{
    const char *vnames[MAX_VARIANTS];
    int nvar = ldpc_flat_variants(vnames, MAX_VARIANTS);

    /* H_IRA_3072_1536 has M = 3072 >= 2048: verify early_stop = 1 is ignored
     * exactly as ldpc_bp_resume ignores it, and restart leaves no state. */
    struct LDPC l;
    ldpc_codes_setup(&l, "H_IRA_3072_1536");
    l.early_stop = 1;
    int N = l.CodeLength;

    ldpc_bp_t *ref = ldpc_bp_new(&l);
    float *in1 = malloc(sizeof(float) * (size_t)N);
    float *in2 = malloc(sizeof(float) * (size_t)N);
    float *in_copy = malloc(sizeof(float) * (size_t)N);
    make_input(&l, in1, 0, 1.0, 0); /* pure noise: must run all 30 iters despite early_stop=1 */
    make_input(&l, in2, 1, 0.75, 1);

    struct bp_snap s0, s_noise, s_restarted;
    snap_alloc(&s0, N);
    snap_alloc(&s_noise, N);
    snap_alloc(&s_restarted, N);

    ldpc_bp_start(ref, in1);
    snap_take_ref(&s0, ref, N);
    ldpc_bp_run(ref, 30);
    snap_take_ref(&s_noise, ref, N);
    TEST_ASSERT_EQUAL_INT(30, s_noise.iters);

    ldpc_bp_start(ref, in2);
    ldpc_bp_run(ref, 25);
    snap_take_ref(&s_restarted, ref, N);

    for (int v = 0; v < nvar; v++) {
        TEST_ASSERT_EQUAL_INT(0, ldpc_flat_force(vnames[v]));
        ldpc_flat_bp_t *fbp = ldpc_flat_bp_new(&l);
        TEST_ASSERT_NOT_NULL(fbp);

        /* Copy input to temp buffer and clobber it after start() to verify
         * start() saves channel LLRs and run(0) does nothing. */
        memcpy(in_copy, in1, sizeof(float) * (size_t)N);
        ldpc_flat_bp_start(fbp, in_copy);
        memset(in_copy, 0x7f, sizeof(float) * (size_t)N);
        TEST_ASSERT_EQUAL_INT(0, ldpc_flat_bp_run(fbp, 0));
        assert_matches_snap(fbp, &s0, N, vnames[v]);

        int ran = ldpc_flat_bp_run(fbp, 30);
        TEST_ASSERT_EQUAL_INT(30, ran);
        assert_matches_snap(fbp, &s_noise, N, vnames[v]);

        /* Restart on in2 forgets everything from in1. */
        ldpc_flat_bp_start(fbp, in2);
        ldpc_flat_bp_run(fbp, 10);
        ldpc_flat_bp_run(fbp, 15);
        assert_matches_snap(fbp, &s_restarted, N, vnames[v]);

        /* All-zero LLR vector halts on iter 1 via bitErrors==0 with pcc==0. */
        memset(in_copy, 0, sizeof(float) * (size_t)N);
        ldpc_bp_start(ref, in_copy);
        ldpc_bp_run(ref, 10);
        struct bp_snap sz;
        snap_alloc(&sz, N);
        snap_take_ref(&sz, ref, N);
        ldpc_flat_bp_start(fbp, in_copy);
        TEST_ASSERT_EQUAL_INT(sz.iters, ldpc_flat_bp_run(fbp, 10));
        assert_matches_snap(fbp, &sz, N, vnames[v]);
        snap_free(&sz);

        ldpc_flat_bp_free(fbp);
    }
    ldpc_flat_force(NULL);

    /* Default auto-selected kernel */
    ldpc_flat_bp_t *auto_bp = ldpc_flat_bp_new(&l);
    TEST_ASSERT_NOT_NULL(auto_bp);
    ldpc_flat_bp_start(auto_bp, in2);
    ldpc_flat_bp_run(auto_bp, 25);
    assert_matches_snap(auto_bp, &s_restarted, N, "auto");
    ldpc_flat_bp_free(auto_bp);

    snap_free(&s0);
    snap_free(&s_noise);
    snap_free(&s_restarted);
    free(in1);
    free(in2);
    free(in_copy);
    ldpc_bp_free(ref);
}

static void test_graph_rows_match_resume(void)
{
    TEST_ASSERT_NULL(ldpc_flat_bp_new(NULL));
    for (unsigned c = 0; c < sizeof(CODES) / sizeof(CODES[0]); c++) {
        struct LDPC l;
        ldpc_codes_setup(&l, (char *)CODES[c]);
        ldpc_bp_t *ref = ldpc_bp_new(&l);
        ldpc_flat_bp_t *fbp = ldpc_flat_bp_new(&l);
        TEST_ASSERT_NOT_NULL(ref);
        TEST_ASSERT_NOT_NULL(fbp);
        TEST_ASSERT_EQUAL_INT(ldpc_bp_n(ref), ldpc_flat_bp_n(fbp));
        TEST_ASSERT_EQUAL_INT(ldpc_bp_m(ref), ldpc_flat_bp_m(fbp));
        int m = ldpc_bp_m(ref), e = ldpc_bp_edges(ref);
        TEST_ASSERT_EQUAL_INT(e, ldpc_flat_bp_edges(fbp));

        int *st_ref = malloc(sizeof(int) * (size_t)(m + 1));
        int *cols_ref = malloc(sizeof(int) * (size_t)e);
        int *st_fbp = malloc(sizeof(int) * (size_t)(m + 1));
        int *cols_fbp = malloc(sizeof(int) * (size_t)e);
        ldpc_bp_rows(ref, st_ref, cols_ref);
        ldpc_flat_bp_rows(fbp, st_fbp, cols_fbp);
        TEST_ASSERT_EQUAL_MEMORY(st_ref, st_fbp, sizeof(int) * (size_t)(m + 1));
        TEST_ASSERT_EQUAL_MEMORY(cols_ref, cols_fbp, sizeof(int) * (size_t)e);

        free(st_ref);
        free(cols_ref);
        free(st_fbp);
        free(cols_fbp);
        ldpc_flat_bp_free(fbp);
        ldpc_bp_free(ref);
    }
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_graph_rows_match_resume);
    RUN_TEST(test_variants_bit_identical_to_resume);
    RUN_TEST(test_restart_zero_iters_and_early_stop);
    return UNITY_END();
}
