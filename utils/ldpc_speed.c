/* ldpc_speed -- CPU time of the OFDM modes' LDPC decoder, per code.
 *
 * Proposal 39 (docs/improvements/39-ldpc-speed.md): the baseline that a
 * faster decoder is measured against, first on the smallest target class
 * (a Cortex-A53: Raspberry Pi Zero 2 W, Pi 3).  For each code it times
 *   - a decode of pure noise, which never converges and runs max_iter
 *     iterations: the cost of a frame that fails, the expensive case;
 *   - a decode of a random codeword sent as BPSK over AWGN at a given
 *     Eb/N0, which usually converges: the cost of an ordinary frame.
 * CPU time of this process (CLOCK_PROCESS_CPUTIME_ID), one thread.
 *
 * Usage: ldpc_speed [EbN0_dB [reps_scale [flat]]]
 *   EbN0_dB    for the converging decodes (default 2.5)
 *   reps_scale multiplies the number of decodes per code (default 1;
 *              use 0.2 for a quick look, 3 for a steadier figure)
 *   flat       time ldpc_flat_decode() instead of the stock decoder, same inputs
 *
 * The codes are those the OFDM modes open (modem/freedv/ofdm_mode.c):
 * H_128_256_5 DATAC0, H_256_512_4 DATAC13, H_256_768_22 DATAC15/DATAC16
 * (decoded here as the full code, not shortened), H_1024_2048_4f
 * DATAC3/DATAC4, H_IRA_3072_1536 QAM16N1, H_4096_8192_3d DATAC1,
 * H_16200_9720 DATAC17/QAM16C2 (and their W variants).
 *
 * Copyright (C) 2026 Rhizomatica
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "ldpc_codes.h"
#include "ldpc_flat.h"
#include "mpdecode_core.h"

static uint64_t g_s = 88172645463325252ULL;

static double urand(void)
{
  g_s ^= g_s << 13;
  g_s ^= g_s >> 7;
  g_s ^= g_s << 17;
  return (double)(g_s >> 11) * (1.0 / 9007199254740992.0);
}

static double gauss(void)
{
  double u = urand() + 1e-300, v = urand();
  return sqrt(-2.0 * log(u)) * cos(2.0 * M_PI * v);
}

static double now_cpu(void)
{
  struct timespec t;
  clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t);
  return (double)t.tv_sec + 1e-9 * (double)t.tv_nsec;
}

int main(int argc, char **argv)
{
  static const char *names[] = {"H_128_256_5",    "H_256_512_4",     "H_256_768_22",
                                "H_1024_2048_4f", "H_IRA_3072_1536", "H_4096_8192_3d",
                                "H_16200_9720"};
  const int ncodes = (int)(sizeof(names) / sizeof(names[0]));
  double ebn0_db = argc > 1 ? atof(argv[1]) : 2.5;
  double scale = argc > 2 ? atof(argv[2]) : 1.0;
  if (scale <= 0.0) scale = 1.0;
  int flat = argc > 3 && strcmp(argv[3], "flat") == 0;

  printf("# ldpc_speed (%s): Eb/N0 %.2f dB for the converging decodes; CPU ms per decode\n", flat ? "flat" : "stock", ebn0_db);
  printf("%-16s %6s %6s %5s | %9s %9s | %9s %6s %8s\n", "code", "N", "M", "maxit", "fail ms",
         "us/iter", "conv ms", "iters", "ok");
  for (int c = 0; c < ncodes; c++) {
    struct LDPC ldpc;
    ldpc_codes_setup(&ldpc, (char *)names[c]);
    int N = ldpc.CodeLength, M = ldpc.NumberParityBits, K = N - M;
    float *llr = malloc(sizeof(float) * (size_t)N);
    uint8_t *out = malloc((size_t)N);
    unsigned char *ib = malloc((size_t)K), *pb = malloc((size_t)M);
    if (!llr || !out || !ib || !pb) return 1;
    struct ldpc_flat *fl = flat ? ldpc_flat_new(&ldpc) : NULL;
    if (flat && !fl) return 1;
    int reps = (int)((N > 8000 ? 6 : N > 2000 ? 20 : 100) * scale);
    if (reps < 2) reps = 2;

    /* a frame that fails: noise only, the decoder runs to max_iter */
    int pcc = 0, itsum = 0;
    double t0 = now_cpu();
    for (int r = 0; r < reps; r++) {
      for (int i = 0; i < N; i++) llr[i] = (float)(2.0 * gauss());
      itsum += flat ? ldpc_flat_decode(fl, &ldpc, out, llr, &pcc, NULL)
                    : run_ldpc_decoder(&ldpc, out, llr, &pcc);
    }
    double t_fail = (now_cpu() - t0) / reps;
    double it_fail = (double)itsum / reps;

    /* an ordinary frame: random codeword, BPSK, AWGN; LLR positive = 0 */
    double rate = (double)K / N;
    double sig = sqrt(1.0 / (2.0 * rate * pow(10.0, ebn0_db / 10.0)));
    int ok = 0;
    itsum = 0;
    t0 = now_cpu();
    for (int r = 0; r < reps; r++) {
      for (int i = 0; i < K; i++) ib[i] = urand() < 0.5;
      encode(&ldpc, ib, pb);
      for (int i = 0; i < N; i++) {
        int b = i < K ? ib[i] : pb[i - K];
        double y = (b ? -1.0 : 1.0) + sig * gauss();
        llr[i] = (float)(2.0 * y / (sig * sig));
      }
      itsum += flat ? ldpc_flat_decode(fl, &ldpc, out, llr, &pcc, NULL)
                    : run_ldpc_decoder(&ldpc, out, llr, &pcc);
      ok += pcc == M;
    }
    double t_conv = (now_cpu() - t0) / reps;

    printf("%-16s %6d %6d %5d | %9.2f %9.1f | %9.2f %6.1f %4d/%-3d\n", names[c], N, M,
           ldpc.max_iter, 1e3 * t_fail, 1e6 * t_fail / it_fail, 1e3 * t_conv,
           (double)itsum / reps, ok, reps);
    ldpc_flat_free(fl);
    free(llr);
    free(out);
    free(ib);
    free(pb);
  }
  return 0;
}
