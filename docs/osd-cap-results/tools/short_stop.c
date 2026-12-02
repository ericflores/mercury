/* Does BP stop by itself on H_256_768_22 when 128 data bits are shortened
 * Build: gcc -O2 -std=gnu11 -Imodem/freedv -o short_stop short_stop.c modem/freedv/libfreedvdata.a -lm
 * Run: ./short_stop 0.8; ./short_stop 0.6 (BPSK noise sigma); 2026-12-02 results
 * in docs/OSD-KNOWN-BITS-FINDINGS.md.
 * (set to 1, LLR -100) as in DATAC16?  Compare with the full code. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "mpdecode_core.h"
#include "ldpc_codes.h"
static uint64_t s = 88172645463325252ULL;
static double urand(void) { s ^= s << 13; s ^= s >> 7; s ^= s << 17; return (s >> 11) * (1.0 / 9007199254740992.0); }
static double gauss(void) { double u = urand() + 1e-300, v = urand(); return sqrt(-2 * log(u)) * cos(2 * M_PI * v); }
int main(int argc, char **argv) {
  struct LDPC ldpc; ldpc_codes_setup(&ldpc, "H_256_768_22");
  int N = ldpc.CodeLength, M = ldpc.NumberParityBits, K = N - M, used = 128;
  double sig = argc > 1 ? atof(argv[1]) : 0.8;
  for (int shortened = 0; shortened < 2; shortened++) {
    int it100 = 0, okdata = 0, pccfull = 0, reps = 300; double itsum = 0;
    for (int r = 0; r < reps; r++) {
      unsigned char ib[256], pb[512]; float llr[768]; uint8_t out[768]; int pcc;
      for (int i = 0; i < K; i++) ib[i] = (shortened && i >= used) ? 1 : urand() < 0.5;
      encode(&ldpc, ib, pb);
      for (int i = 0; i < N; i++) {
        int b = i < K ? ib[i] : pb[i - K];
        double y = (b ? -1.0 : 1.0) + sig * gauss();
        llr[i] = (float)(2 * y / (sig * sig));
        if (shortened && i >= used && i < K) llr[i] = -100.0f;
      }
      int it = run_ldpc_decoder(&ldpc, out, llr, &pcc);
      int derr = 0; for (int i = 0; i < K; i++) derr += out[i] != ib[i];
      itsum += it; it100 += it == ldpc.max_iter; okdata += derr == 0; pccfull += pcc == M;
    }
    printf("%s: data right %d/%d, all checks met %d, ran all %d iterations %d, mean iters %.1f\n",
           shortened ? "shortened 128 (DATAC16)" : "full code", okdata, reps, pccfull, ldpc.max_iter, it100, itsum / reps);
  }
}
