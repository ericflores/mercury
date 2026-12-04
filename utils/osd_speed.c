/* osd_speed -- CPU time of ldpc_osd_decode (order 1-2, the decode chain's
 * OSD stage), the scalar path against the SIMD path this CPU has, on the
 * same inputs, and a check that both return the same candidates.
 *   usage: osd_speed [code [trials]]   (default H_256_768_22, DATAC16; 300)
 * Inputs: noisy codewords at 0.5-2.5 dB Eb/N0, none / a quarter / half of
 * the data bits pinned, orders 1 and 2, lists of 1-4.  Thread CPU time.
 * Copyright (C) 2026 Rhizomatica
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "ldpc_codes.h"
#include "ldpc_flat_bp.h"
#include "ldpc_osd.h"
#include "mpdecode_core.h"
static unsigned long long s = 12345;
static double ur(void) { s ^= s << 13; s ^= s >> 7; s ^= s << 17; return (double)(s >> 11) / 9007199254740992.0; }
static double ga(void) { return sqrt(-2 * log(ur() + 1e-300)) * cos(2 * M_PI * ur()); }
static double cpu(void) { struct timespec t; clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t); return t.tv_sec + 1e-9 * t.tv_nsec; }
int main(int argc, char **argv) {
  const char *code = argc > 1 ? argv[1] : "H_256_768_22";
  int trials = argc > 2 ? atoi(argv[2]) : 300;
  struct LDPC l; ldpc_codes_setup(&l, (char *)code);
  ldpc_flat_bp_t *bp = ldpc_flat_bp_new(&l);
  int N = l.CodeLength, M = ldpc_flat_bp_m(bp), E = ldpc_flat_bp_edges(bp), K = N - l.NumberParityBits;
  int *st = malloc(sizeof(int) * (M + 1)), *co = malloc(sizeof(int) * E);
  ldpc_flat_bp_rows(bp, st, co);
  ldpc_osd_t *a = ldpc_osd_new(N, M, st, co), *b = a;
  const char *best = ldpc_osd_simd(NULL);
  float *llr = malloc(4 * N), *rel = malloc(4 * N), ma[8], mb[8];
  unsigned char *pin = malloc(N), *oa = malloc(8 * N), *ob = malloc(8 * N), *ib = malloc(K), *pb = malloc(N);
  double ta = 0, tb = 0; int bad = 0, tot = 0;
  for (int t = 0; t < trials; t++) {
    double ebn0 = 0.5 + 2.0 * ur(), rate = (double)K / N, sig = sqrt(1 / (2 * rate * pow(10, ebn0 / 10)));
    for (int i = 0; i < K; i++) ib[i] = ur() < 0.5;
    int npin = (t % 3 == 0) ? 0 : (t % 3 == 1 ? K / 4 : K / 2);
    for (int i = 0; i < npin; i++) ib[i] = 0;
    encode(&l, ib, pb);
    for (int i = 0; i < N; i++) {
      int bit = i < K ? ib[i] : pb[i - K];
      double y = (bit ? -1 : 1) + sig * ga();
      llr[i] = 2 * y / (sig * sig);
      rel[i] = llr[i] * (1 + 0.5 * ur()) + 0.3 * ga();
      pin[i] = i < npin;
      if (pin[i]) rel[i] = 100;
    }
    int order = t % 5 == 0 ? 1 : 2, mo = 1 + t % 4;
    const unsigned char *pp = (t % 7 == 0) ? NULL : pin;
    ldpc_osd_simd("scalar");
    double t0 = cpu(); int na = ldpc_osd_decode(a, rel, llr, pp, order, mo, oa, ma); ta += cpu() - t0;
    ldpc_osd_simd(best);
    t0 = cpu(); int nb = ldpc_osd_decode(b, rel, llr, pp, order, mo, ob, mb); tb += cpu() - t0;
    tot++;
    if (na != nb || memcmp(oa, ob, (size_t)na * N) || memcmp(ma, mb, sizeof(float) * na)) bad++;
  }
  printf("%-14s N=%d M=%d: %d trials, %d differ | scalar %.3f ms, %s %.3f ms per decode (%.2fx)\n", code, N, M, tot,
         bad, 1e3 * ta / tot, best, 1e3 * tb / tot, ta / tb);
  return bad != 0;
}
