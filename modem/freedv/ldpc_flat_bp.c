/* ldpc_flat_bp -- see ldpc_flat_bp.h. */
#include "ldpc_flat_bp.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "ldpc_flat.h"
#include "mpdecode_core.h"

struct ldpc_flat_bp {
  struct LDPC ldpc_cfg;
  struct ldpc_flat *flat;
  int N, M, P;
  float *in;          /* N: saved channel LLRs */
  uint8_t *dec_u8;    /* N: hard decisions (0/1) */
  float *post;        /* N: last posterior */
  float *acc;         /* N: accumulated posterior */
  void *acc_perm_mem; /* raw block backing 64-byte-aligned acc_perm */
  float *acc_perm;    /* P: SIMD permuted accumulator (NULL when scalar) */
  int pcc, iters, converged;
};

ldpc_flat_bp_t *ldpc_flat_bp_new_variant(struct LDPC *ldpc, const char *name) {
  if (ldpc == NULL) return NULL;
  ldpc_flat_bp_t *bp = calloc(1, sizeof(*bp));
  if (bp == NULL) return NULL;
  bp->flat = ldpc_flat_new_variant(ldpc, name);
  if (bp->flat == NULL) {
    ldpc_flat_bp_free(bp);
    return NULL;
  }
  bp->ldpc_cfg = *ldpc;
  bp->ldpc_cfg.early_stop = 0;
  int N = ldpc_flat_n(bp->flat);
  int M = ldpc_flat_m(bp->flat);
  int P = ldpc_flat_simd_p(bp->flat);
  bp->N = N;
  bp->M = M;
  bp->P = P;
  size_t n_alloc = N > 0 ? (size_t)N : 1u;
  bp->in = calloc(n_alloc, sizeof(float));
  bp->dec_u8 = calloc(n_alloc, sizeof(uint8_t));
  bp->post = calloc(n_alloc, sizeof(float));
  bp->acc = calloc(n_alloc, sizeof(float));
  if (P > 0) {
    bp->acc_perm_mem = calloc(1, sizeof(float) * (size_t)P + 64u);
    if (bp->acc_perm_mem == NULL) {
      ldpc_flat_bp_free(bp);
      return NULL;
    }
    bp->acc_perm = (float *)(((uintptr_t)bp->acc_perm_mem + 63u) & ~(uintptr_t)63u);
  }
  if (!bp->in || !bp->dec_u8 || !bp->post || !bp->acc) {
    ldpc_flat_bp_free(bp);
    return NULL;
  }
  return bp;
}

ldpc_flat_bp_t *ldpc_flat_bp_new(struct LDPC *ldpc) {
  return ldpc_flat_bp_new_variant(ldpc, NULL);
}

const char *ldpc_flat_bp_variant(const ldpc_flat_bp_t *bp) {
  return bp ? ldpc_flat_variant(bp->flat) : "scalar";
}

void ldpc_flat_bp_free(ldpc_flat_bp_t *bp) {
  if (bp == NULL) return;
  ldpc_flat_free(bp->flat);
  free(bp->in);
  free(bp->dec_u8);
  free(bp->post);
  free(bp->acc);
  free(bp->acc_perm_mem);
  free(bp);
}

int ldpc_flat_bp_n(const ldpc_flat_bp_t *bp) { return bp->N; }
int ldpc_flat_bp_m(const ldpc_flat_bp_t *bp) { return bp->M; }

int ldpc_flat_bp_edges(const ldpc_flat_bp_t *bp) {
  return ldpc_flat_edges(bp->flat);
}

void ldpc_flat_bp_rows(const ldpc_flat_bp_t *bp, int *start, int *cols) {
  ldpc_flat_rows(bp->flat, start, cols);
}

void ldpc_flat_bp_start(ldpc_flat_bp_t *bp, const float *input) {
  memcpy(bp->in, input, sizeof(float) * (size_t)bp->N);
  memset(bp->dec_u8, 0, (size_t)bp->N);
  memset(bp->post, 0, sizeof(float) * (size_t)bp->N);
  memset(bp->acc, 0, sizeof(float) * (size_t)bp->N);
  if (bp->acc_perm) memset(bp->acc_perm, 0, sizeof(float) * (size_t)bp->P);
  bp->pcc = 0;
  bp->iters = 0;
  bp->converged = 0;
  ldpc_flat_step(bp->flat, &bp->ldpc_cfg, bp->dec_u8, bp->in, &bp->pcc,
                 NULL, NULL, NULL, 0, 1, NULL);
}

int ldpc_flat_bp_run(ldpc_flat_bp_t *bp, int n) {
  if (n <= 0 || bp->converged) return 0;
  int done = ldpc_flat_step(bp->flat, &bp->ldpc_cfg, bp->dec_u8, bp->in,
                            &bp->pcc, bp->post, bp->acc_perm, bp->acc, n, 0,
                            &bp->converged);
  bp->iters += done;
  return done;
}

int ldpc_flat_bp_iterations(const ldpc_flat_bp_t *bp) { return bp->iters; }
int ldpc_flat_bp_converged(const ldpc_flat_bp_t *bp) { return bp->converged; }
int ldpc_flat_bp_parity_count(const ldpc_flat_bp_t *bp) { return bp->pcc; }
const uint8_t *ldpc_flat_bp_decisions(const ldpc_flat_bp_t *bp) { return bp->dec_u8; }
const float *ldpc_flat_bp_posterior(const ldpc_flat_bp_t *bp) { return bp->post; }
const float *ldpc_flat_bp_accumulated(const ldpc_flat_bp_t *bp) { return bp->acc; }
