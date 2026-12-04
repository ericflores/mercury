/* Build from the repository root:
 *   gcc -O2 -o tail docs/connection-audit-results/caps/tail.c datalink_arq/arith.c
 *
 * Does the callsign's arithmetic decoder ignore bytes after the code?  For
 * each callsign: encode, pad the 10-byte field with random bytes, decode,
 * compare.  Prints the code length and how many random tails decoded right. */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
int arithmetic_encode(const char *msg, uint8_t *output);
int arithmetic_decode(uint8_t *input, int max_len, char *output, int max_output);
void init_model(void);
int main(void)
{
    const char *calls[] = { "K1A", "W1AW", "WP4AB", "W7ABC", "PY2ABC", "WP4AB-10", "EA8/W1ABC",
                            "VE3ABC-15", "W1ABC/MM", "PU2UIT-7", "DL1ABC/P", "9A1ABC", "ZS6ABC-3" };
    srand(1);
    for (unsigned c = 0; c < sizeof calls / sizeof *calls; c++) {
        uint8_t enc[4096]; char out[64];
        init_model();
        int n = arithmetic_encode(calls[c], enc);
        int ok0 = 0, ok = 0, trials = 20000;
        /* the frame as built today: zero tail */
        uint8_t f[10]; memset(f, 0, 10); memcpy(f, enc, n > 10 ? 10 : n);
        init_model(); memset(out, 0, sizeof out);
        ok0 = arithmetic_decode(f, 10, out, 32) >= 0 && !strcmp(out, calls[c]);
        for (int t = 0; t < trials && n < 10; t++) {
            for (int i = n; i < 10; i++) f[i] = (uint8_t)rand();
            init_model(); memset(out, 0, sizeof out);
            if (arithmetic_decode(f, 10, out, 32) >= 0 && !strcmp(out, calls[c])) ok++;
        }
        printf("%-10s code %d bytes, free %d bytes; zero tail %s; random tails right %d of %d\n",
               calls[c], n, 10 - n, ok0 ? "ok" : "WRONG", ok, n < 10 ? trials : 0);
    }
    return 0;
}
