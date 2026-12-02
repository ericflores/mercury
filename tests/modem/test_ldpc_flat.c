/* test_ldpc_flat -- the flat-array LDPC decoder gives the stock decoder's
 * results bit for bit (docs/improvements/39-ldpc-speed.md, stage 1).
 *
 * For every code the OFDM modes use: decodes of pure noise (never converges),
 * of a random codeword over BPSK AWGN near the cliff (Eb/N0 1.5 dB) and clean
 * (5 dB), each with early_stop off and on, through run_ldpc_decoder_post()
 * and ldpc_flat_decode() on copies of the same input.  out_char, the
 * iteration count, *parityCheckCount and the posterior must match with
 * memcmp.  One ldpc_flat is reused for all decodes of a code, which also
 * checks that its workspace is reset on every call.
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
#include "ldpc_codes.h"
#include "ldpc_flat.h"
#include "mpdecode_core.h"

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

static const char *CODES[] = { "H_128_256_5", "H_256_512_4", "H_256_768_22", "H_1024_2048_4f",
                               "H_IRA_3072_1536", "H_4096_8192_3d", "H_16200_9720" };

static void compare(struct LDPC *ldpc, struct ldpc_flat *fl, float *llr, int use_post, const char *what,
                    const char *code, int es)
{
    int n = ldpc->CodeLength;
    uint8_t *o1 = malloc((size_t)n), *o2 = malloc((size_t)n);
    float *p1 = malloc(sizeof(float) * (size_t)n), *p2 = malloc(sizeof(float) * (size_t)n);
    float *in1 = malloc(sizeof(float) * (size_t)n), *in2 = malloc(sizeof(float) * (size_t)n);
    memcpy(in1, llr, sizeof(float) * (size_t)n);
    memcpy(in2, llr, sizeof(float) * (size_t)n);
    memset(o1, 0xA5, (size_t)n); memset(o2, 0xA5, (size_t)n);
    memset(p1, 0xA5, sizeof(float) * (size_t)n); memset(p2, 0xA5, sizeof(float) * (size_t)n);
    int pc1 = -12345, pc2 = -12345;
    ldpc->early_stop = es;
    int it1 = run_ldpc_decoder_post(ldpc, o1, in1, &pc1, use_post ? p1 : NULL);
    int it2 = ldpc_flat_decode(fl, ldpc, o2, in2, &pc2, use_post ? p2 : NULL);
    char msg[160];
    snprintf(msg, sizeof(msg), "%s %s early_stop=%d: iterations %d vs %d", code, what, es, it1, it2);
    TEST_ASSERT_EQUAL_INT_MESSAGE(it1, it2, msg);
    snprintf(msg, sizeof(msg), "%s %s early_stop=%d: parityCheckCount %d vs %d", code, what, es, pc1, pc2);
    TEST_ASSERT_EQUAL_INT_MESSAGE(pc1, pc2, msg);
    snprintf(msg, sizeof(msg), "%s %s early_stop=%d: out_char differs", code, what, es);
    TEST_ASSERT_TRUE_MESSAGE(memcmp(o1, o2, (size_t)n) == 0, msg);
    snprintf(msg, sizeof(msg), "%s %s early_stop=%d: posterior differs", code, what, es);
    TEST_ASSERT_TRUE_MESSAGE(memcmp(p1, p2, sizeof(float) * (size_t)n) == 0, msg);
    snprintf(msg, sizeof(msg), "%s %s early_stop=%d: input modified", code, what, es);
    TEST_ASSERT_TRUE_MESSAGE(memcmp(in1, in2, sizeof(float) * (size_t)n) == 0, msg);
    free(o1); free(o2); free(p1); free(p2); free(in1); free(in2);
}

static void test_identical_to_stock(void)
{
    for (unsigned c = 0; c < sizeof(CODES) / sizeof(CODES[0]); c++) {
        struct LDPC ldpc;
        ldpc_codes_setup(&ldpc, (char *)CODES[c]);
        int n = ldpc.CodeLength, m = ldpc.NumberParityBits, k = n - m;
#if defined(__SANITIZE_THREAD__)
        int trials = n > 8000 ? 1 : 2;
#else
        int trials = n > 8000 ? 4 : 20;
#endif
        struct ldpc_flat *fl = ldpc_flat_new(&ldpc);
        TEST_ASSERT_NOT_NULL_MESSAGE(fl, CODES[c]);
        float *llr = malloc(sizeof(float) * (size_t)n);
        unsigned char *ib = malloc((size_t)k), *pb = malloc((size_t)m);
        double rate = (double)k / n;
        for (int t = 0; t < trials; t++) {
            for (int es = 0; es <= 1; es++) {
                for (int i = 0; i < n; i++) llr[i] = (float)(2.0 * gauss());
                compare(&ldpc, fl, llr, t & 1 ? 0 : 1, "noise", CODES[c], es);
                for (int cs = 0; cs < 2; cs++) {
                    double ebn0 = cs ? 5.0 : 1.5;
                    double sig = sqrt(1.0 / (2.0 * rate * pow(10.0, ebn0 / 10.0)));
                    for (int i = 0; i < k; i++) ib[i] = uni() < 0.5;
                    encode(&ldpc, ib, pb);
                    for (int i = 0; i < n; i++) {
                        int b = i < k ? ib[i] : pb[i - k];
                        double y = (b ? -1.0 : 1.0) + sig * gauss();
                        llr[i] = (float)(2.0 * y / (sig * sig));
                    }
                    compare(&ldpc, fl, llr, t & 1 ? 0 : 1, cs ? "clean" : "cliff", CODES[c], es);
                }
            }
        }
        free(llr); free(ib); free(pb);
        ldpc_flat_free(fl);
    }
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_identical_to_stock);
    return UNITY_END();
}
