/* ldpc_flat_bp -- sum-product decoding in instalments on the flat/SIMD decoder.
 *
 * Implements the exact API and semantics of ldpc_bp_resume.h on top of
 * ldpc_flat and its selected SIMD kernel: hard decisions, iteration count,
 * converged flag, parity count, last posterior and accumulated posterior are
 * bit-for-bit identical to ldpc_bp_resume for any input and any split of
 * iterations into instalments.
 *
 * One instance is not thread safe.  Everything is allocated in
 * ldpc_flat_bp_new(); starting and running allocate nothing.
 *
 * Copyright (C) 2026 Rhizomatica
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef LDPC_FLAT_BP_H
#define LDPC_FLAT_BP_H

#include <stdint.h>

struct LDPC;
typedef struct ldpc_flat_bp ldpc_flat_bp_t;

/* A decoder for ldpc's graph (NULL if the graph cannot be represented by
 * ldpc_flat or on allocation failure).  ldpc must outlive it. */
ldpc_flat_bp_t *ldpc_flat_bp_new(struct LDPC *ldpc);
ldpc_flat_bp_t *ldpc_flat_bp_new_variant(struct LDPC *ldpc, const char *name);
const char     *ldpc_flat_bp_variant(const ldpc_flat_bp_t *bp);
void            ldpc_flat_bp_free(ldpc_flat_bp_t *bp);

/* Number of coded bits (CodeLength) and of parity checks. */
int ldpc_flat_bp_n(const ldpc_flat_bp_t *bp);
int ldpc_flat_bp_m(const ldpc_flat_bp_t *bp);

/* The parity-check matrix as rows of column indices: row r covers
 * cols[start[r] .. start[r+1]).  start has m+1 entries, cols
 * ldpc_flat_bp_edges() (what ldpc_osd_new() takes). */
int  ldpc_flat_bp_edges(const ldpc_flat_bp_t *bp);
void ldpc_flat_bp_rows(const ldpc_flat_bp_t *bp, int *start, int *cols);

/* Begin a decode of input[0 .. N) (CodeLength channel LLRs in the decoder's
 * order, positive means 0, as run_ldpc_decoder takes them): messages,
 * decisions, sums and counters back to the start. */
void ldpc_flat_bp_start(ldpc_flat_bp_t *bp, const float *input);

/* Up to n more iterations from where the last call stopped.  Stops early,
 * as the stock decoder does, once every parity check is satisfied (or every
 * data bit decodes 0, its other halting rule); a decode that has stopped
 * runs no more.  Returns the iterations run by this call. */
int ldpc_flat_bp_run(ldpc_flat_bp_t *bp, int n);

/* Iterations run since ldpc_flat_bp_start(); 1 if the decoder has stopped on
 * its own rule (converged), else 0. */
int ldpc_flat_bp_iterations(const ldpc_flat_bp_t *bp);
int ldpc_flat_bp_converged(const ldpc_flat_bp_t *bp);

/* Satisfied parity checks as the stock decoder counts them (at the start of
 * the last iteration, from the signs of the messages). */
int ldpc_flat_bp_parity_count(const ldpc_flat_bp_t *bp);

/* After the last iteration: the hard decisions (N bytes, 0/1), the posterior
 * LLR of every bit (what posterior[] of run_ldpc_decoder_post gives) and its
 * sum over every iteration run since the start.  Valid until the next
 * start. */
const uint8_t *ldpc_flat_bp_decisions(const ldpc_flat_bp_t *bp);
const float   *ldpc_flat_bp_posterior(const ldpc_flat_bp_t *bp);
const float   *ldpc_flat_bp_accumulated(const ldpc_flat_bp_t *bp);

#endif
