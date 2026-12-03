/* test_ldpc_osd_simd -- every SIMD path of ldpc_osd (NEON, AVX2, AVX-512)
 * returns exactly what the scalar path returns: the same number of
 * candidates, the same codewords in the same order, the same metrics.
 * Real codes (DATAC16's H_256_768_22, DATAC0's H_128_256_5, DATAC13's
 * H_256_512_4), noisy codewords from 0.5 to 2.5 dB Eb/N0, with none, a
 * quarter or half of the data bits pinned, orders 1 and 2, lists of 1-4. */
#include "unity.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "ldpc_codes.h"
#include "ldpc_flat_bp.h"
#include "ldpc_osd.h"
#include "mpdecode_core.h"

void setUp(void) {}
void tearDown(void) { ldpc_osd_simd("auto"); }

static unsigned long long g_s = 12345;
static double ur(void) { g_s ^= g_s << 13; g_s ^= g_s >> 7; g_s ^= g_s << 17; return (double)(g_s >> 11) / 9007199254740992.0; }
static double ga(void) { return sqrt(-2 * log(ur() + 1e-300)) * cos(2 * M_PI * ur()); }

static void check_code(const char *code, int trials) {
  struct LDPC l;
  ldpc_codes_setup(&l, (char *)code);
  ldpc_flat_bp_t *bp = ldpc_flat_bp_new(&l);
  TEST_ASSERT_NOT_NULL(bp);
  int N = l.CodeLength, M = ldpc_flat_bp_m(bp), E = ldpc_flat_bp_edges(bp), K = N - l.NumberParityBits;
  int *st = malloc(sizeof(int) * (size_t)(M + 1)), *co = malloc(sizeof(int) * (size_t)E);
  ldpc_flat_bp_rows(bp, st, co);
  ldpc_osd_t *o = ldpc_osd_new(N, M, st, co);
  TEST_ASSERT_NOT_NULL(o);
  float *llr = malloc(sizeof(float) * (size_t)N), *rel = malloc(sizeof(float) * (size_t)N), ma[4], mb[4];
  unsigned char *pin = malloc((size_t)N), *oa = malloc(4 * (size_t)N), *ob = malloc(4 * (size_t)N);
  unsigned char *ib = malloc((size_t)K), *pb = malloc((size_t)N);
  const char *best = ldpc_osd_simd("auto");
  for (int t = 0; t < trials; t++) {
    double ebn0 = 0.5 + 2.0 * ur(), rate = (double)K / N, sig = sqrt(1 / (2 * rate * pow(10, ebn0 / 10)));
    int npin = t % 3 == 0 ? 0 : t % 3 == 1 ? K / 4 : K / 2;
    for (int i = 0; i < K; i++) ib[i] = i < npin ? 0 : ur() < 0.5;
    encode(&l, ib, pb);
    for (int i = 0; i < N; i++) {
      int bit = i < K ? ib[i] : pb[i - K];
      llr[i] = (float)(2 * ((bit ? -1 : 1) + sig * ga()) / (sig * sig));
      rel[i] = (float)(llr[i] * (1 + 0.5 * ur()) + 0.3 * ga());
      pin[i] = i < npin;
      if (pin[i]) rel[i] = 100.0f;
    }
    int order = t % 5 == 0 ? 1 : 2, mo = 1 + t % 4;
    const unsigned char *pp = t % 7 == 0 ? NULL : pin;
    ldpc_osd_simd("scalar");
    int na = ldpc_osd_decode(o, rel, llr, pp, order, mo, oa, ma);
    ldpc_osd_simd(best);
    int nb = ldpc_osd_decode(o, rel, llr, pp, order, mo, ob, mb);
    TEST_ASSERT_EQUAL_INT(na, nb);
    TEST_ASSERT_EQUAL_MEMORY(oa, ob, (size_t)na * (size_t)N);
    TEST_ASSERT_EQUAL_MEMORY(ma, mb, sizeof(float) * (size_t)na);
  }
  ldpc_osd_free(o);
  ldpc_flat_bp_free(bp);
  free(st); free(co); free(llr); free(rel); free(pin); free(oa); free(ob); free(ib); free(pb);
}

static void test_datac16(void) { check_code("H_256_768_22", 150); }
static void test_datac0(void) { check_code("H_128_256_5", 150); }
static void test_datac13(void) { check_code("H_256_512_4", 150); }

int main(void) {
  UNITY_BEGIN();
  printf("ldpc_osd path here: %s\n", ldpc_osd_simd(NULL));
  RUN_TEST(test_datac16);
  RUN_TEST(test_datac0);
  RUN_TEST(test_datac13);
  return UNITY_END();
}
