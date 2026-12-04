/* ldpc_bp_resume -- see ldpc_bp_resume.h. */
#include "ldpc_bp_resume.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "mpdecode_core.h"
#include "phi0.h"

/* The node structures of mpdecode_core.c, which keeps them out of its
 * header.  They must match it field for field: test_ldpc_bp_resume decodes
 * against the stock decoder and fails if they do not. */
struct c_sub_node { uint16_t index; uint16_t socket; float message; };
struct c_node { int degree; struct c_sub_node *subs; };
struct v_sub_node { uint16_t index; uint16_t socket; float message; uint8_t sign; };
struct v_node { int degree; float initial_value; struct v_sub_node *subs; };

void init_c_v_nodes(struct c_node *c_nodes, int shift, int NumberParityBits,
                    int max_row_weight, uint16_t *H_rows, int H1, int CodeLength,
                    struct v_node *v_nodes, int NumberRowsHcols, uint16_t *H_cols,
                    int max_col_weight, int dec_type, float *input);
int SumProduct(int *parityCheckCount, char DecodedBits[], struct c_node c_nodes[],
               struct v_node v_nodes[], int CodeLength, int NumberParityBits,
               int max_iter, float r_scale_factor, float q_scale_factor,
               int data[]);

struct ldpc_bp {
  struct LDPC *ldpc;
  int N, M, dec_type;
  struct c_node *c;
  struct v_node *v;
  char *dec;          /* N, what SumProduct writes */
  uint8_t *dec_u8;    /* N, the same as bytes */
  int *zero_data;     /* the stock call's data[]: all zero */
  float *post, *acc;  /* N */
  int pcc, iters, converged;
};

ldpc_bp_t *ldpc_bp_new(struct LDPC *ldpc) {
  if (ldpc == NULL) return NULL;
  ldpc_bp_t *bp = calloc(1, sizeof(*bp));
  if (bp == NULL) return NULL;
  int N = ldpc->CodeLength, M = ldpc->NumberParityBits;
  bp->ldpc = ldpc;
  bp->N = N;
  bp->M = M;
  bp->dec_type = ldpc->dec_type;
  bp->c = calloc((size_t)M, sizeof(struct c_node));
  bp->v = calloc((size_t)N, sizeof(struct v_node));
  bp->dec = calloc((size_t)N, 1);
  bp->dec_u8 = calloc((size_t)N, 1);
  bp->zero_data = calloc((size_t)(N - M > 0 ? N - M : 1), sizeof(int));
  bp->post = calloc((size_t)N, sizeof(float));
  bp->acc = calloc((size_t)N, sizeof(float));
  float *zero = calloc((size_t)N, sizeof(float));
  if (!bp->c || !bp->v || !bp->dec || !bp->dec_u8 || !bp->zero_data || !bp->post ||
      !bp->acc || !zero) {
    free(zero);
    ldpc_bp_free(bp);
    return NULL;
  }
  /* the graph, exactly as the stock decode builds it; the channel values
   * are put in by ldpc_bp_start() */
  int shift = (M + ldpc->NumberRowsHcols) - N, H1 = 1;
  if (ldpc->NumberRowsHcols == N) {
    H1 = 0;
    shift = 0;
  }
  init_c_v_nodes(bp->c, shift, M, ldpc->max_row_weight, ldpc->H_rows, H1, N, bp->v,
                 ldpc->NumberRowsHcols, ldpc->H_cols, ldpc->max_col_weight,
                 ldpc->dec_type, zero);
  free(zero);
  return bp;
}

void ldpc_bp_free(ldpc_bp_t *bp) {
  if (bp == NULL) return;
  if (bp->c)
    for (int i = 0; i < bp->M; i++) free(bp->c[i].subs);
  if (bp->v)
    for (int i = 0; i < bp->N; i++) free(bp->v[i].subs);
  free(bp->c);
  free(bp->v);
  free(bp->dec);
  free(bp->dec_u8);
  free(bp->zero_data);
  free(bp->post);
  free(bp->acc);
  free(bp);
}

int ldpc_bp_n(const ldpc_bp_t *bp) { return bp->N; }
int ldpc_bp_m(const ldpc_bp_t *bp) { return bp->M; }

int ldpc_bp_edges(const ldpc_bp_t *bp) {
  int e = 0;
  for (int j = 0; j < bp->M; j++) e += bp->c[j].degree;
  return e;
}

void ldpc_bp_rows(const ldpc_bp_t *bp, int *start, int *cols) {
  int e = 0;
  for (int j = 0; j < bp->M; j++) {
    start[j] = e;
    for (int i = 0; i < bp->c[j].degree; i++) cols[e++] = bp->c[j].subs[i].index;
  }
  start[bp->M] = e;
}

/* What init_c_v_nodes() puts in the messages for a channel value, and what
 * calloc leaves in the rest. */
void ldpc_bp_start(ldpc_bp_t *bp, const float *input) {
  for (int i = 0; i < bp->N; i++) {
    struct v_node *vn = &bp->v[i];
    float x = input[i];
    vn->initial_value = x;
    float msg = bp->dec_type == 1 ? fabsf(x) : phi0(fabsf(x));
    for (int j = 0; j < vn->degree; j++) {
      vn->subs[j].message = msg;
      vn->subs[j].sign = x < 0 ? 1 : 0;
    }
  }
  for (int j = 0; j < bp->M; j++)
    for (int i = 0; i < bp->c[j].degree; i++) bp->c[j].subs[i].message = 0.0f;
  memset(bp->dec, 0, (size_t)bp->N);
  memset(bp->dec_u8, 0, (size_t)bp->N);
  memset(bp->post, 0, sizeof(float) * (size_t)bp->N);
  memset(bp->acc, 0, sizeof(float) * (size_t)bp->N);
  bp->pcc = 0;
  bp->iters = 0;
  bp->converged = 0;
}

int ldpc_bp_run(ldpc_bp_t *bp, int n) {
  int done = 0;
  while (done < n && !bp->converged) {
    /* One stock iteration.  SumProduct() sets the parity count only when it
     * has not stopped on "every data bit decodes 0"; the sentinel tells. */
    int pcc = -1;
    SumProduct(&pcc, bp->dec, bp->c, bp->v, bp->N, bp->M, 1,
               (float)bp->ldpc->r_scale_factor, (float)bp->ldpc->q_scale_factor,
               bp->zero_data);
    done++;
    bp->iters++;
    if (pcc >= 0) bp->pcc = pcc;
    if (pcc < 0 || pcc == bp->M) bp->converged = 1;
    /* The posterior the iteration just formed, from the check messages it
     * left, in the stock order of additions. */
    for (int i = 0; i < bp->N; i++) {
      const struct v_node *vn = &bp->v[i];
      float q = vn->initial_value;
      for (int j = 0; j < vn->degree; j++) {
        const struct v_sub_node *vp = &vn->subs[j];
        q += bp->c[vp->index].subs[vp->socket].message;
      }
      bp->post[i] = q;
      bp->acc[i] += q;
    }
  }
  for (int i = 0; i < bp->N; i++) bp->dec_u8[i] = (uint8_t)bp->dec[i];
  return done;
}

int ldpc_bp_iterations(const ldpc_bp_t *bp) { return bp->iters; }
int ldpc_bp_converged(const ldpc_bp_t *bp) { return bp->converged; }
int ldpc_bp_parity_count(const ldpc_bp_t *bp) { return bp->pcc; }
const uint8_t *ldpc_bp_decisions(const ldpc_bp_t *bp) { return bp->dec_u8; }
const float *ldpc_bp_posterior(const ldpc_bp_t *bp) { return bp->post; }
const float *ldpc_bp_accumulated(const ldpc_bp_t *bp) { return bp->acc; }
