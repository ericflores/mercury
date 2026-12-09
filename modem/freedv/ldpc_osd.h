#ifndef LDPC_OSD_H
#define LDPC_OSD_H

#include <stdint.h>

typedef struct ldpc_osd ldpc_osd_t;

/* Build OSD workspace for a code given by parity-check H (list-of-rows form).
 *   N columns, M rows; row r covers columns row_cols[row_start[r] .. row_start[r+1]).
 * Returns NULL on failure. Allocates all decode-time memory here. */
ldpc_osd_t *ldpc_osd_new(int N, int M, const int *row_start, const int *row_cols);
void        ldpc_osd_free(ldpc_osd_t *o);

/* Order-statistics decode.
 *   reliab[N] : ordering confidence; sign = hard decision, positive => bit 0
 *   llr[N]    : channel LLR; metric = sum |llr[i]| over positions where candidate != hard(llr)
 *   pinned[N] : optional, 1 => bit is known (from sign(reliab)) and must never be flipped
 *   order     : 0, 1, or 2
 *   max_out   : capacity of out[] and metric_out[]
 * Writes up to max_out codewords (N bytes each) sorted by ascending metric.
 * Returns count written. */
int ldpc_osd_decode(ldpc_osd_t *o,
                    const float *reliab, const float *llr, const unsigned char *pinned,
                    int order, int max_out,
                    unsigned char *out, float *metric_out);

/* The SIMD path the decoder uses ("scalar", "avx2", "avx512" or "neon").
 * force != NULL selects one ("scalar" always works; a path the CPU lacks
 * falls back to the best it has) for tests and benches; NULL only reports.
 * Not thread-safe while forcing. */
const char *ldpc_osd_simd(const char *force);

#endif
