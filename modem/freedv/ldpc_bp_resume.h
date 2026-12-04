/* ldpc_bp_resume -- sum-product decoding in instalments (docs/OSD-CHAIN-
 * FINDINGS.md).
 *
 * The stock decoder (run_ldpc_decoder_post, mpdecode_core.c) runs its
 * iterations in one call and gives back the last iteration's posterior.  A
 * decode chain wants two things it does not give: to stop after N iterations
 * and, if the next stage fails, to go on from where it stopped; and the
 * posterior of every bit summed over the iterations (the reliability that
 * orders an OSD's basis: ordered by the channel LLRs OSD recovers almost
 * nothing, docs/OSD-KNOWN-BITS-FINDINGS.md).
 *
 * This file builds the same message graph with the stock init_c_v_nodes() and
 * runs the stock SumProduct() one iteration at a time, so that the messages
 * stay between calls; it adds the sums.  mpdecode_core.c is not changed.  Run
 * without interruption to the same number of iterations, it decodes bit for
 * bit what the stock decoder decodes (hard decisions, parity count,
 * iteration count and the last posterior; tests/modem/test_ldpc_bp_resume.c),
 * and N iterations then M more are the same as N+M at once.
 *
 * One instance is not thread safe.  Everything is allocated in
 * ldpc_bp_new(); starting and running allocate nothing.
 *
 * Copyright (C) 2026 Rhizomatica
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef LDPC_BP_RESUME_H
#define LDPC_BP_RESUME_H

#include <stdint.h>

struct LDPC;
typedef struct ldpc_bp ldpc_bp_t;

/* A decoder for ldpc's graph (every code the stock decoder takes).  NULL on
 * failure.  ldpc must outlive it and keep its tables. */
ldpc_bp_t *ldpc_bp_new(struct LDPC *ldpc);
void       ldpc_bp_free(ldpc_bp_t *bp);

/* Number of coded bits (CodeLength) and of parity checks. */
int ldpc_bp_n(const ldpc_bp_t *bp);
int ldpc_bp_m(const ldpc_bp_t *bp);

/* The parity-check matrix as rows of column indices: row r covers
 * cols[start[r] .. start[r+1]).  start has m+1 entries, cols
 * ldpc_bp_edges() (what ldpc_osd_new() takes). */
int ldpc_bp_edges(const ldpc_bp_t *bp);
void ldpc_bp_rows(const ldpc_bp_t *bp, int *start, int *cols);

/* Begin a decode of input[0 .. N) (CodeLength channel LLRs in the decoder's
 * order, positive means 0, as run_ldpc_decoder takes them): messages,
 * decisions, sums and counters back to the start. */
void ldpc_bp_start(ldpc_bp_t *bp, const float *input);

/* Up to n more iterations from where the last call stopped.  Stops early,
 * as the stock decoder does, once every parity check is satisfied (or every
 * data bit decodes 0, its other halting rule); a decode that has stopped
 * runs no more.  Returns the iterations run by this call. */
int ldpc_bp_run(ldpc_bp_t *bp, int n);

/* Iterations run since ldpc_bp_start(); 1 if the decoder has stopped on its
 * own rule (converged), else 0. */
int ldpc_bp_iterations(const ldpc_bp_t *bp);
int ldpc_bp_converged(const ldpc_bp_t *bp);

/* Satisfied parity checks as the stock decoder counts them (at the start of
 * the last iteration, from the signs of the messages: not a test that the
 * decisions are a codeword, handbook pitfall 21). */
int ldpc_bp_parity_count(const ldpc_bp_t *bp);

/* After the last iteration: the hard decisions (N bytes, 0/1), the posterior
 * LLR of every bit (what posterior[] of run_ldpc_decoder_post gives) and its
 * sum over every iteration run since the start.  Valid until the next
 * start. */
const uint8_t *ldpc_bp_decisions(const ldpc_bp_t *bp);
const float   *ldpc_bp_posterior(const ldpc_bp_t *bp);
const float   *ldpc_bp_accumulated(const ldpc_bp_t *bp);

#endif
