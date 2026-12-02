#include "unity.h"
#include "ldpc_osd.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdint.h>

void setUp(void) {}
void tearDown(void) {}

#define TEST_N 128
#define TEST_M 64
#define TEST_K (TEST_N - TEST_M)
#define ROW_W_A 5   /* entries in the A part of H, total row weight 6 */

static int g_row_start[TEST_M + 1];
static int g_row_cols[TEST_M * 6];
static int g_A[TEST_M][ROW_W_A];   /* A part, for encoding */

static void build_code(void) {
    srand(1234567);
    int t = 0;
    for (int m = 0; m < TEST_M; m++) {
        g_row_start[m] = t;
        int picks[ROW_W_A] = {-1,-1,-1,-1,-1};
        for (int j = 0; j < ROW_W_A; j++) {
            int c, dup;
            do {
                c = rand() % TEST_K;
                dup = 0;
                for (int k = 0; k < j; k++) if (picks[k] == c) dup = 1;
            } while (dup);
            picks[j] = c;
        }
        for (int j = 0; j < ROW_W_A; j++) {
            g_A[m][j] = picks[j];
            g_row_cols[t++] = picks[j];
        }
        g_row_cols[t++] = TEST_K + m; /* identity part */
    }
    g_row_start[TEST_M] = t;
}

static void encode(const unsigned char *info, unsigned char *cw) {
    memcpy(cw, info, TEST_K);
    for (int m = 0; m < TEST_M; m++) {
        int p = 0;
        for (int j = 0; j < ROW_W_A; j++) p ^= info[g_A[m][j]];
        cw[TEST_K + m] = (unsigned char)p;
    }
}

static int check_codeword(const unsigned char *cw) {
    for (int m = 0; m < TEST_M; m++) {
        int p = 0;
        for (int t = g_row_start[m]; t < g_row_start[m+1]; t++) p ^= cw[g_row_cols[t]];
        if (p != 0) return 0;
    }
    return 1;
}

/* Set reliab/llr from hard bits: bit=0 -> +mag, bit=1 -> -mag. */
static void build_inputs(const unsigned char *hard, float *reliab, float *llr, float mag) {
    for (int i = 0; i < TEST_N; i++) {
        float v = hard[i] ? -mag : mag;
        reliab[i] = v;
        llr[i] = v;
    }
}

/* Exhaustive order-2 with exact float metric. */
static void exhaustive_best(const unsigned char *hard, const float *llr, int K,
                            unsigned char *out_cw, float *out_m) {
    /* hard is met RELEVANT only through our simplified code structure:
     * we enumerate candidate codewords assuming info bits are positions 0..K-1
     * and parity is computed from info.  This matches the test code H=[A|I]. */
    unsigned char best_cw[TEST_N];
    float best = 1e30f;
    for (int dim = 0; dim <= 2; dim++) {
        if (dim == 0) {
            unsigned char info[TEST_K];
            memcpy(info, hard, TEST_K);
            unsigned char cw[TEST_N];
            encode(info, cw);
            float m = 0;
            for (int i = 0; i < TEST_N; i++) if (cw[i] != hard[i]) m += fabsf(llr[i]);
            if (m < best) { best = m; memcpy(best_cw, cw, TEST_N); }
        } else if (dim == 1) {
            for (int a = 0; a < K; a++) {
                unsigned char info[TEST_K];
                memcpy(info, hard, TEST_K);
                info[a] ^= 1;
                unsigned char cw[TEST_N];
                encode(info, cw);
                float m = 0;
                for (int i = 0; i < TEST_N; i++) if (cw[i] != hard[i]) m += fabsf(llr[i]);
                if (m < best) { best = m; memcpy(best_cw, cw, TEST_N); }
            }
        } else {
            for (int a = 0; a < K; a++)
                for (int b = a + 1; b < K; b++) {
                    unsigned char info[TEST_K];
                    memcpy(info, hard, TEST_K);
                    info[a] ^= 1; info[b] ^= 1;
                    unsigned char cw[TEST_N];
                    encode(info, cw);
                    float m = 0;
                    for (int i = 0; i < TEST_N; i++) if (cw[i] != hard[i]) m += fabsf(llr[i]);
                    if (m < best) { best = m; memcpy(best_cw, cw, TEST_N); }
                }
        }
    }
    memcpy(out_cw, best_cw, TEST_N);
    *out_m = best;
}

static void test_order0_clean(void) {
    build_code();
    ldpc_osd_t *o = ldpc_osd_new(TEST_N, TEST_M, g_row_start, g_row_cols);
    TEST_ASSERT_NOT_NULL(o);

    unsigned char info[TEST_K];
    for (int i = 0; i < TEST_K; i++) info[i] = (unsigned char)(rand() & 1);
    unsigned char cw[TEST_N];
    encode(info, cw);

    float reliab[TEST_N], llr[TEST_N];
    build_inputs(cw, reliab, llr, 1.0f);

    unsigned char out[TEST_N];
    float m;
    int n = ldpc_osd_decode(o, reliab, llr, NULL, 0, 1, out, &m);
    TEST_ASSERT_EQUAL_INT(1, n);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, m);
    TEST_ASSERT_EQUAL_MEMORY(cw, out, TEST_N);
    TEST_ASSERT_TRUE(check_codeword(out));

    ldpc_osd_free(o);
}

static void test_order1_fix(void) {
    build_code();
    ldpc_osd_t *o = ldpc_osd_new(TEST_N, TEST_M, g_row_start, g_row_cols);
    TEST_ASSERT_NOT_NULL(o);

    unsigned char info[TEST_K];
    for (int i = 0; i < TEST_K; i++) info[i] = (unsigned char)(rand() & 1);
    unsigned char cw[TEST_N];
    encode(info, cw);

    /* flip one bit in the info part; it is a basis position */
    int err_pos = rand() % TEST_K;
    unsigned char hard[TEST_N];
    memcpy(hard, cw, TEST_N);
    hard[err_pos] ^= 1;

    float reliab[TEST_N], llr[TEST_N];
    build_inputs(hard, reliab, llr, 1.0f);
    /* amplify so the erroneous bit is ranked first */
    reliab[err_pos] *= 10.0f;

    unsigned char out[TEST_N * 4];
    float m[4];
    int n = ldpc_osd_decode(o, reliab, llr, NULL, 1, 4, out, m);
    TEST_ASSERT_GREATER_THAN_INT(0, n);
    int found = 0;
    for (int k = 0; k < n; k++) {
        if (memcmp(out + (size_t)k * TEST_N, cw, TEST_N) == 0) found = 1;
    }
    TEST_ASSERT_TRUE(found);
    ldpc_osd_free(o);
}

static void test_order2_fix(void) {
    build_code();
    ldpc_osd_t *o = ldpc_osd_new(TEST_N, TEST_M, g_row_start, g_row_cols);
    TEST_ASSERT_NOT_NULL(o);

    unsigned char info[TEST_K];
    for (int i = 0; i < TEST_K; i++) info[i] = (unsigned char)(rand() & 1);
    unsigned char cw[TEST_N];
    encode(info, cw);

    int e1 = rand() % TEST_K;
    int e2 = rand() % TEST_K;
    while (e2 == e1) e2 = rand() % TEST_K;

    unsigned char hard[TEST_N];
    memcpy(hard, cw, TEST_N);
    hard[e1] ^= 1;
    hard[e2] ^= 1;

    float reliab[TEST_N], llr[TEST_N];
    build_inputs(hard, reliab, llr, 1.0f);
    reliab[e1] *= 10.0f;
    reliab[e2] *= 10.0f;

    unsigned char out[TEST_N * 8];
    float m[8];
    int n = ldpc_osd_decode(o, reliab, llr, NULL, 2, 8, out, m);
    TEST_ASSERT_GREATER_THAN_INT(0, n);
    int found = 0;
    for (int k = 0; k < n; k++)
        if (memcmp(out + (size_t)k * TEST_N, cw, TEST_N) == 0) found = 1;
    TEST_ASSERT_TRUE(found);
    ldpc_osd_free(o);
}

static void test_pinned_respected(void) {
    build_code();
    ldpc_osd_t *o = ldpc_osd_new(TEST_N, TEST_M, g_row_start, g_row_cols);
    TEST_ASSERT_NOT_NULL(o);

    unsigned char info[TEST_K];
    for (int i = 0; i < TEST_K; i++) info[i] = (unsigned char)(rand() & 1);
    unsigned char cw[TEST_N];
    encode(info, cw);

    float reliab[TEST_N], llr[TEST_N];
    build_inputs(cw, reliab, llr, 1.0f);

    /* pin a few positions; verify decode output bit matches pin value */
    unsigned char pinned[TEST_N];
    memset(pinned, 0, TEST_N);
    int pin_positions[4] = {1, 5, 27, 40};
    for (int i = 0; i < 4; i++) pinned[pin_positions[i]] = 1;

    unsigned char out[TEST_N * 4];
    float m[4];
    int n = ldpc_osd_decode(o, reliab, llr, pinned, 2, 4, out, m);
    TEST_ASSERT_GREATER_THAN_INT(0, n);
    for (int k = 0; k < n; k++) {
        unsigned char *c = out + (size_t)k * TEST_N;
        for (int i = 0; i < 4; i++) {
            int p = pin_positions[i];
            int expect = (reliab[p] < 0) ? 1 : 0;
            TEST_ASSERT_EQUAL_INT(expect, c[p]);
        }
    }
    ldpc_osd_free(o);
}

static void test_codeword_validity(void) {
    build_code();
    ldpc_osd_t *o = ldpc_osd_new(TEST_N, TEST_M, g_row_start, g_row_cols);
    TEST_ASSERT_NOT_NULL(o);

    unsigned char info[TEST_K];
    for (int i = 0; i < TEST_K; i++) info[i] = (unsigned char)(rand() & 1);
    unsigned char cw[TEST_N];
    encode(info, cw);

    /* corrupt 3 bits to make ambiguity, then ensure outputs are codewords */
    unsigned char hard[TEST_N];
    memcpy(hard, cw, TEST_N);
    int e1 = rand() % TEST_N, e2 = rand() % TEST_N, e3 = rand() % TEST_N;
    hard[e1] ^= 1; hard[e2] ^= 1; hard[e3] ^= 1;

    float reliab[TEST_N], llr[TEST_N];
    build_inputs(hard, reliab, llr, 1.0f);

    unsigned char out[TEST_N * 32];
    float m[32];
    int n = ldpc_osd_decode(o, reliab, llr, NULL, 2, 32, out, m);
    TEST_ASSERT_GREATER_THAN_INT(0, n);
    for (int k = 0; k < n; k++) {
        TEST_ASSERT_TRUE(check_codeword(out + (size_t)k * TEST_N));
        if (k > 0) TEST_ASSERT_TRUE(m[k] >= m[k - 1]);
    }
    ldpc_osd_free(o);
}

static void test_shortlist_matches_exhaustive(void) {
    build_code();
    ldpc_osd_t *o = ldpc_osd_new(TEST_N, TEST_M, g_row_start, g_row_cols);
    TEST_ASSERT_NOT_NULL(o);

    int trials = 200;
    int mismatches = 0;
    for (int t = 0; t < trials; t++) {
        unsigned char info[TEST_K];
        for (int i = 0; i < TEST_K; i++) info[i] = (unsigned char)(rand() & 1);
        unsigned char cw[TEST_N];
        encode(info, cw);

        /* corrupt 0..2 random bit flips */
        int nflip = rand() % 3;
        unsigned char hard[TEST_N];
        memcpy(hard, cw, TEST_N);
        for (int i = 0; i < nflip; i++) {
            int p = rand() % TEST_N;
            hard[p] ^= 1;
        }

        float reliab[TEST_N], llr[TEST_N];
        for (int i = 0; i < TEST_N; i++) {
            float mag = 1.0f + (float)(rand() % 100) / 100.0f;
            float v = hard[i] ? -mag : mag;
            reliab[i] = v;
            llr[i] = v + 0.01f * ((float)(rand() % 100) - 50.0f) / 100.0f;
        }

        unsigned char out[TEST_N * 8];
        float m[8];
        int n = ldpc_osd_decode(o, reliab, llr, NULL, 2, 4, out, m);
        TEST_ASSERT_GREATER_THAN_INT(0, n);

        unsigned char exp_cw[TEST_N];
        float exp_m;
        exhaustive_best(hard, llr, TEST_K, exp_cw, &exp_m);

        /* our best should match exhaustive best */
        if (memcmp(out, exp_cw, TEST_N) != 0) {
            /* allow if metric ties */
            if (fabsf(m[0] - exp_m) > 1e-3f) mismatches++;
        }
    }
    TEST_ASSERT_LESS_THAN_INT(5, mismatches);
    ldpc_osd_free(o);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_order0_clean);
    RUN_TEST(test_order1_fix);
    RUN_TEST(test_order2_fix);
    RUN_TEST(test_pinned_respected);
    RUN_TEST(test_codeword_validity);
    RUN_TEST(test_shortlist_matches_exhaustive);
    return UNITY_END();
}
