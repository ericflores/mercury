/*
  FILE...: ldpc_flat.h

  The sum-product LDPC decoder of mpdecode_core.c on flat arrays (Mercury,
  docs/improvements/39-ldpc-speed.md, stage 1).  The same arithmetic in the
  same order, so out_char, the iteration count, *parityCheckCount and the
  posterior are bit-identical to run_ldpc_decoder_post(); only the memory
  layout changes: messages in arrays in check-node order, an index table for
  the variable-node side, and a workspace built once per LDPC instance
  instead of two allocations per node on every decode.

  Copyright (C) 2026 Rhizomatica
  SPDX-License-Identifier: LGPL-2.1-or-later
*/
#ifndef LDPC_FLAT_H
#define LDPC_FLAT_H

#include <stdint.h>

#include "mpdecode_core.h"

struct ldpc_flat;

/* Build the decoder's graph and workspace for this LDPC instance (the graph
 * is derived with the stock init_c_v_nodes(), so it is the stock graph).
 * Returns NULL if the graph is not one the flat layout reproduces exactly
 * (or on allocation failure); the caller then keeps the stock decoder. */
struct ldpc_flat *ldpc_flat_new(struct LDPC *ldpc);

/* The same, with the kernel named: "scalar", "scalar2" (ldpc_scalar2.c: plain
 * C laid out for CPUs without SIMD), "sse2", "sse2ng", "avx2",
 * "avx2ng", "avx512", "avx512ng", "neon", or "auto" (NULL = auto).
 * Auto takes the kernel set with ldpc_flat_force() if any, else times the
 * kernels this CPU runs on a short synthetic frame once per code per process
 * and caches the fastest.  Every kernel gives the same results bit for bit.
 * A kernel asked for by name that is not available gives NULL. */
struct ldpc_flat *ldpc_flat_new_variant(struct LDPC *ldpc, const char *name);
/* Which kernel every later "auto" build takes: a name from
 * ldpc_flat_variants(), "fixed" (the static preference order, no timing), or
 * NULL / "auto" to choose by timing again.  Returns 0, or -1 and changes
 * nothing when this CPU does not run that kernel.  The decoder reads no
 * environment variable: this call is how a test, a bench or the application
 * picks the path.  Call it before the decoders are built; it is not
 * synchronised with builds in other threads. */
int ldpc_flat_force(const char *name);
/* The kernels available here, "scalar" first; returns how many (<= max). */
int ldpc_flat_variants(const char *names[], int max);
const char *ldpc_flat_variant(const struct ldpc_flat *f);
const char *ldpc_flat_kernel_name(const struct ldpc_flat *f);
/* A kernel's phi0 over n floats (n a multiple of 16, arrays 64-byte aligned);
 * 0 if there is no such kernel here.  "scalar" runs phi0() itself.  Test hook. */
int ldpc_flat_phi0_batch(const char *name, const float *in, float *out, int n);
void ldpc_flat_free(struct ldpc_flat *f);

/* Same contract and results as run_ldpc_decoder_post(ldpc, ...), with the
 * same ldpc the flat decoder was built from.  Does not allocate.  Not
 * reentrant on one ldpc_flat (the workspace is shared). */
int ldpc_flat_decode(struct ldpc_flat *f, struct LDPC *ldpc, uint8_t out_char[],
                     float input[], int *parityCheckCount, float *posterior);

/* Graph metadata and resumable step primitive (used by ldpc_flat_bp). */
int ldpc_flat_n(const struct ldpc_flat *f);
int ldpc_flat_m(const struct ldpc_flat *f);
int ldpc_flat_edges(const struct ldpc_flat *f);
void ldpc_flat_rows(const struct ldpc_flat *f, int *start, int *cols);
int ldpc_flat_simd_p(const struct ldpc_flat *f);
int ldpc_flat_step(struct ldpc_flat *f, const struct LDPC *ldpc, uint8_t out_char[],
                   const float input[], int *parityCheckCount, float *posterior,
                   float *acc_perm, float *acc_out, int max_iter, int init,
                   int *converged);

#endif
