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
void ldpc_flat_free(struct ldpc_flat *f);

/* Same contract and results as run_ldpc_decoder_post(ldpc, ...), with the
 * same ldpc the flat decoder was built from.  Does not allocate.  Not
 * reentrant on one ldpc_flat (the workspace is shared). */
int ldpc_flat_decode(struct ldpc_flat *f, struct LDPC *ldpc, uint8_t out_char[],
                     float input[], int *parityCheckCount, float *posterior);

#endif
