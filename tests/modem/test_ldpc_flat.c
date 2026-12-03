/* test_ldpc_flat -- the flat-array LDPC decoder, and each of its SIMD
 * kernels this CPU can run (scalar, sse2, avx2, avx512, neon), gives the
 * stock decoder's results bit for bit (docs/improvements/39-ldpc-speed.md,
 * docs/improvements/39-simd-research.md).
 *
 * For every code the OFDM modes use: decodes of pure noise (never converges),
 * of a random codeword over BPSK AWGN near the cliff (Eb/N0 1.5 dB) and clean
 * (5 dB), each with early_stop off and on, through run_ldpc_decoder_post()
 * and ldpc_flat_decode() on copies of the same input.  out_char, the
 * iteration count, *parityCheckCount and the posterior must match with
 * memcmp.  One ldpc_flat is reused for all decodes of a code, which also
 * checks that its workspace is reset on every call.  Also decodes of absurd
 * input (LLRs of 1e3..1e6, zeros, +-inf, NaN), where the arithmetic leaves
 * phi0()'s table, and the exhaustive check of every kernel's phi0 against
 * phi0() (every x = (int32)(xf * 65536) from -100000 to 800000, the floats
 * either side of each, and random bit patterns).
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
#include "ldpc_codes.h"
#include "ldpc_flat.h"
#include "mpdecode_core.h"
#include "phi0.h"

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

#define MAXV 8
static const char *g_name[MAXV];
static struct ldpc_flat *g_fl[MAXV];
static int g_nv;

static int bits_equal(const void *a, const void *b, size_t n) { return memcmp(a, b, n) == 0; }

/* Stock once, then every kernel on its own copy of the input. */
static void compare(struct LDPC *ldpc, float *llr, int use_post, const char *what, const char *code, int es)
{
    int n = ldpc->CodeLength;
    uint8_t *o1 = malloc((size_t)n), *o2 = malloc((size_t)n);
    float *p1 = malloc(sizeof(float) * (size_t)n), *p2 = malloc(sizeof(float) * (size_t)n);
    float *in1 = malloc(sizeof(float) * (size_t)n), *in2 = malloc(sizeof(float) * (size_t)n);
    memcpy(in1, llr, sizeof(float) * (size_t)n);
    memset(o1, 0xA5, (size_t)n);
    memset(p1, 0xA5, sizeof(float) * (size_t)n);
    int pc1 = -12345;
    ldpc->early_stop = es;
    int it1 = run_ldpc_decoder_post(ldpc, o1, in1, &pc1, use_post ? p1 : NULL);
    char msg[200];
    for (int v = 0; v < g_nv; v++) {
        memcpy(in2, llr, sizeof(float) * (size_t)n);
        memset(o2, 0xA5, (size_t)n);
        memset(p2, 0xA5, sizeof(float) * (size_t)n);
        int pc2 = -12345;
        int it2 = ldpc_flat_decode(g_fl[v], ldpc, o2, in2, &pc2, use_post ? p2 : NULL);
        if (!FP_EXACT) {   /* x87: fp_exact.h */
            snprintf(msg, sizeof(msg), "%s %s %s early_stop=%d: input modified", code, g_name[v], what, es);
            TEST_ASSERT_TRUE_MESSAGE(bits_equal(in1, in2, sizeof(float) * (size_t)n), msg);
            if (pc1 != ldpc->NumberParityBits) continue;
            snprintf(msg, sizeof(msg), "%s %s %s early_stop=%d (x87): iterations %d vs %d", code, g_name[v], what, es, it1, it2);
            TEST_ASSERT_TRUE_MESSAGE(abs(it1 - it2) <= 1, msg);
            TEST_ASSERT_EQUAL_INT_MESSAGE(pc1, pc2, msg);
            TEST_ASSERT_TRUE_MESSAGE(bits_equal(o1, o2, (size_t)n), msg);
            continue;
        }
        snprintf(msg, sizeof(msg), "%s %s %s early_stop=%d: iterations %d vs %d", code, g_name[v], what, es, it1, it2);
        TEST_ASSERT_EQUAL_INT_MESSAGE(it1, it2, msg);
        snprintf(msg, sizeof(msg), "%s %s %s early_stop=%d: parityCheckCount %d vs %d", code, g_name[v], what, es, pc1, pc2);
        TEST_ASSERT_EQUAL_INT_MESSAGE(pc1, pc2, msg);
        snprintf(msg, sizeof(msg), "%s %s %s early_stop=%d: out_char differs", code, g_name[v], what, es);
        TEST_ASSERT_TRUE_MESSAGE(bits_equal(o1, o2, (size_t)n), msg);
        snprintf(msg, sizeof(msg), "%s %s %s early_stop=%d: posterior differs", code, g_name[v], what, es);
        TEST_ASSERT_TRUE_MESSAGE(bits_equal(p1, p2, sizeof(float) * (size_t)n), msg);
        snprintf(msg, sizeof(msg), "%s %s %s early_stop=%d: input modified", code, g_name[v], what, es);
        TEST_ASSERT_TRUE_MESSAGE(bits_equal(in1, in2, sizeof(float) * (size_t)n), msg);
    }
    free(o1); free(o2); free(p1); free(p2); free(in1); free(in2);
}

static void open_variants(struct LDPC *ldpc)
{
    const char *names[MAXV];
    int nn = ldpc_flat_variants(names, MAXV);
    TEST_ASSERT_TRUE(nn >= 1);
    TEST_ASSERT_EQUAL_STRING("scalar", names[0]);
    g_nv = 0;
    for (int i = 0; i < nn; i++) {
        struct ldpc_flat *f = ldpc_flat_new_variant(ldpc, names[i]);
        TEST_ASSERT_NOT_NULL_MESSAGE(f, names[i]);
        TEST_ASSERT_EQUAL_STRING(names[i], ldpc_flat_variant(f));
        g_name[g_nv] = names[i];
        g_fl[g_nv++] = f;
    }
}

static void close_variants(void)
{
    for (int v = 0; v < g_nv; v++) ldpc_flat_free(g_fl[v]);
    g_nv = 0;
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
        open_variants(&ldpc);
        float *llr = malloc(sizeof(float) * (size_t)n);
        unsigned char *ib = malloc((size_t)k), *pb = malloc((size_t)m);
        double rate = (double)k / n;
        for (int t = 0; t < trials; t++) {
            for (int es = 0; es <= 1; es++) {
                for (int i = 0; i < n; i++) llr[i] = (float)(2.0 * gauss());
                compare(&ldpc, llr, t & 1 ? 0 : 1, "noise", CODES[c], es);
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
                    compare(&ldpc, llr, t & 1 ? 0 : 1, cs ? "clean" : "cliff", CODES[c], es);
                }
            }
        }
        /* inputs outside what the modem produces: the same results all the same */
        for (int cls = 0; cls < 3; cls++) {
            for (int i = 0; i < n; i++) {
                double u = uni();
                switch (cls) {
                case 0: llr[i] = (float)((u < 0.5 ? -1.0 : 1.0) * pow(10.0, 3.0 + 3.0 * uni())); break; /* 1e3..1e6 */
                case 1: llr[i] = u < 0.2 ? 0.0f : (float)(1e-6 * gauss()); break;                          /* zeros, tiny */
                default:
                    llr[i] = u < 0.02 ? INFINITY : u < 0.04 ? -INFINITY : u < 0.06 ? NAN : (float)(30.0 * gauss());
                }
            }
            compare(&ldpc, llr, 1, cls == 0 ? "huge" : cls == 1 ? "tiny" : "special", CODES[c], 0);
        }
        free(llr); free(ib); free(pb);
        close_variants();
    }
}

/* Every kernel's phi0 against phi0(): the function depends on x = (int32)(xf *
 * 65536) only, so every x in a range that holds all its steps, with the float
 * x / 65536 (exact) and its neighbours either side, plus random floats. */
#define NB 4096
static void check_phi0(const char *name)
{
    float *in = aligned_alloc(64, sizeof(float) * NB), *out = aligned_alloc(64, sizeof(float) * NB);
    int pos = 0;
    long bad = 0, total = 0;
    float xf = 0.0f;
    long x = -100000;
    unsigned long long rs = 0x123456789abcdefULL;
    for (;;) {
        /* fill: three floats per x (exact, below, above), then random bit patterns */
        pos = 0;
        while (pos + 3 <= NB && x <= 800000) {
            xf = (float)x / 65536.0f;
            in[pos++] = xf;
            in[pos++] = nextafterf(xf, -INFINITY);
            in[pos++] = nextafterf(xf, INFINITY);
            x++;
        }
        int fromx = pos;
        while (pos < NB && x > 800000 && total < 3000000) {
            rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17;
            uint32_t b = (uint32_t)rs;
            float f;
            memcpy(&f, &b, 4);
            in[pos++] = f; /* any float: NaN, inf, huge, tiny */
        }
        (void)fromx;
        if (pos == 0) break;
        while (pos < NB) in[pos++] = 1.0f;
        TEST_ASSERT_EQUAL_INT_MESSAGE(1, ldpc_flat_phi0_batch(name, in, out, NB), name);
        for (int i = 0; i < NB; i++) {
            float f = in[i]; /* out-of-int32-range inputs included: the platform's own scalar answers */
            float ref = phi0(f);
            total++;
            if (memcmp(&ref, &out[i], 4) != 0) {
                if (bad < 5) printf("# %s: phi0(%a) = %a, kernel %a\n", name, f, ref, out[i]);
                bad++;
            }
        }
        if (x > 800000 && total >= 3000000) break;
    }
    printf("# phi0 %s: %ld inputs, %ld differ\n", name, total, bad);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, (int)bad, name);
    free(in);
    free(out);
}

static void test_phi0_exhaustive(void)
{
    const char *names[MAXV];
    int nn = ldpc_flat_variants(names, MAXV);
    for (int i = 1; i < nn; i++) check_phi0(names[i]);
}

static void test_variant_selection(void)
{
    struct LDPC ldpc;
    ldpc_codes_setup(&ldpc, "H_128_256_5");
    TEST_ASSERT_NULL(ldpc_flat_new_variant(&ldpc, "no_such_isa"));
    struct ldpc_flat *f = ldpc_flat_new_variant(&ldpc, "scalar");
    TEST_ASSERT_EQUAL_STRING("scalar", ldpc_flat_variant(f));
    ldpc_flat_free(f);
    setenv("MERCURY_LDPC_SIMD", "scalar", 1);
    f = ldpc_flat_new(&ldpc);
    TEST_ASSERT_EQUAL_STRING("scalar", ldpc_flat_variant(f));
    ldpc_flat_free(f);
    unsetenv("MERCURY_LDPC_SIMD");
    const char *names[MAXV];
    int nn = ldpc_flat_variants(names, MAXV);
    for (int i = 1; i < nn; i++) {
        setenv("MERCURY_LDPC_SIMD", names[i], 1);
        f = ldpc_flat_new(&ldpc);
        TEST_ASSERT_EQUAL_STRING(names[i], ldpc_flat_variant(f));
        ldpc_flat_free(f);
    }
    unsetenv("MERCURY_LDPC_SIMD");
    f = ldpc_flat_new(&ldpc);
    printf("# kernels here:");
    for (int i = 0; i < nn; i++) printf(" %s", names[i]);
    printf("; auto picks %s\n", ldpc_flat_variant(f));
    ldpc_flat_free(f);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_variant_selection);
    RUN_TEST(test_phi0_exhaustive);
    RUN_TEST(test_identical_to_stock);
    return UNITY_END();
}
