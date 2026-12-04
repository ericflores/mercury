#include <stdio.h>
#include <stdint.h>
#include <string.h>
void init_model(void);
int arithmetic_encode(const char *msg, uint8_t *output);
int main(int argc, char **argv) {
  for (int i = 1; i < argc; i++) {
    uint8_t out[4096]; memset(out, 0, sizeof out);
    init_model();
    int n = arithmetic_encode(argv[i], out);
    printf("%-12s %2zu chars -> %d bytes:", argv[i], strlen(argv[i]), n);
    for (int k = 0; k < n; k++) printf(" %02x", out[k]);
    printf("\n");
  }
  return 0;
}
