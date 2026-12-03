/*
  FILE...: ldpc_simd.h

  The SIMD kernels of the flat LDPC decoder (Mercury,
  docs/improvements/39-simd-research.md, stage 2).  Internal to ldpc_flat.c
  and the ldpc_simd_*.c files.

  The arithmetic is the scalar flat decoder's, operation for operation and in
  the same order, applied to W nodes of equal degree at a time (one per vector
  lane), so out_char, the iteration count, *parityCheckCount and the
  posterior are bit-identical to ldpc_flat_decode() and so to
  run_ldpc_decoder_post().  What makes that possible:

  - no fused multiply-add, no reassociation: every kernel file is built with
    -ffp-contract=off and each lane adds its node's edges in the scalar order;
  - phi0() is evaluated by an exact table (ldpc_phi0_lut.c, generated from
    phi0.c and checked against it over every input it can see), not by an
    approximation;
  - check nodes and variable nodes are grouped by degree, padded to a whole
    number of vectors with nodes that are never counted or written back.

  Copyright (C) 2026 Rhizomatica
  SPDX-License-Identifier: LGPL-2.1-or-later
*/
#ifndef LDPC_SIMD_H
#define LDPC_SIMD_H

#include <stddef.h>
#include <stdint.h>

#include "mpdecode_core.h"

/* phi0() as a table: with x = (int32)(xf * 65536) clamped to >= 1 and
 * key = (float_bits((float)x) >> 17) - (127 << 6), phi0(xf) is
 * x >= row.thr ? row.hi : row.lo for xf < 10, and 0 for xf >= 10. */
#define LDPC_PHI0_ROWS 1280
#define LDPC_PHI0_KEY_SHIFT 17
#define LDPC_PHI0_KEY_BIAS (127 << 6)
struct ldpc_phi0_row {
  int32_t thr;
  float lo, hi;
  int32_t pad;
};
extern const struct ldpc_phi0_row ldpc_phi0_lut[LDPC_PHI0_ROWS];

/* The scalar flat decoder's graph (ldpc_flat.c). */
struct ldpc_graph {
  int N, M, E;
  const int *cstart; /* M+1 */
  const int *vstart; /* N+1 */
  const int *vedge;  /* E */
};

/* A group of nodes of one degree: nvec vectors of W lanes, the last one with
 * nlast real lanes.  A check group's message of vector v, edge t, lane l is at
 * pos + (v * deg + t) * W + l; a variable group's lane l of vector v sits at
 * q (permuted index) qbase + v * W + l, its edge k at gidx[ibase + (v * deg + k) * W + l]. */
struct ldpc_simd_group {
  int deg, nvec, nlast;
  int pos;   /* checks: first message position */
  int qbase; /* variables: first permuted index */
  int ibase; /* variables: first index in gidx */
};

struct ldpc_simd {
  int W, N, M, K, E;
  int ncg, nvg;
  struct ldpc_simd_group *cg, *vg;
  int Ecp;          /* message positions, padding included; the dummy slot is Ecp */
  int P;            /* permuted variable count, padding included */
  int maxdv;
  int *cpos;        /* E: message position of every scalar-flat edge */
  int *vstart;      /* N+1: as the graph's, and vcp[vstart[i] + k] is the */
  int *vcp;         /* E: message position of variable i's k-th edge */
  int *vperm;       /* P: variable of each permuted index, -1 for padding */
  int *gidx;        /* gather/scatter positions */
  unsigned *databits; /* per variable vector: lanes that are data bits (< K) */
  /* workspace (aligned) */
  float *vm;        /* Ecp + 1: variable-to-check, sign in the sign bit */
  float *cm;        /* Ecp + 1: check-to-variable; cm[Ecp] stays 0 */
  float *q;         /* P: posterior in permuted order */
  float *inp;       /* P: input in permuted order */
  float *cbuf;      /* maxdv * W */
  void *mem;        /* the aligned block holding the arrays above */
};

struct ldpc_simd_ops {
  const char *name;
  int lanes;
  /* v_phi0 over n floats (n a multiple of lanes, arrays aligned to 64): a
   * test hook for the exhaustive check of the table against phi0() */
  void (*phi0_batch)(const float *in, float *out, int n);
  int (*decode)(struct ldpc_simd *s, const struct LDPC *ldpc, uint8_t out_char[],
                const float input[], int *parityCheckCount, float *posterior,
                float *acc_perm, float *acc_out, int max_iter, int init,
                int *converged);
};

/* Build / free the layout and workspace for W lanes; NULL on failure. */
struct ldpc_simd *ldpc_simd_create(const struct ldpc_graph *g, int W);
void ldpc_simd_destroy(struct ldpc_simd *s);

/* The early-stop rule's constants, those of mpdecode_core.c (DATAC1's code
 * only: the kernels test ldpc->early_stop_code as the stock decoder does). */
void ldpc_simd_stall_params(int *min_iters, int *stall_iters, float *frac);

/* Each returns its kernel set, or NULL when this build lacks that ISA. */
const struct ldpc_simd_ops *ldpc_simd_get_sse2(void);
const struct ldpc_simd_ops *ldpc_simd_get_avx2(void);
const struct ldpc_simd_ops *ldpc_simd_get_avx2ng(void); /* AVX2 without gathers (slow on AMD Zen 1-3) */
const struct ldpc_simd_ops *ldpc_simd_get_avx512(void);
const struct ldpc_simd_ops *ldpc_simd_get_neon(void);
const struct ldpc_simd_ops *ldpc_simd_get_avx512ng(void); /* AVX-512 without gathers */
const struct ldpc_simd_ops *ldpc_simd_get_sse2ng(void);   /* SSE2, row loads */

#endif
