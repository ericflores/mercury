/*
  FILE...: ldpc_flat.c

  See ldpc_flat.h.  Every float operation below is the one run_ldpc_decoder_post()
  / init_c_v_nodes() / SumProductStall() does, in the same order and with
  the same types, so the results are bit for bit the stock ones; the test is
  tests/modem/test_ldpc_flat.c.

  Copyright (C) 2026 Rhizomatica
  SPDX-License-Identifier: LGPL-2.1-or-later
*/
#include "ldpc_flat.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "debug_alloc.h"
#include "ldpc_simd.h"
#include "phi0.h"
#if defined(__linux__) && defined(__arm__) && !defined(__aarch64__)
#include <sys/auxv.h>
#endif

/* The node structures of mpdecode_core.c, which keeps them private; they
 * must match it field for field, because ldpc_flat_new() hands them to the
 * stock init_c_v_nodes(). */
struct c_sub_node {
  uint16_t index;
  uint16_t socket;
  float message;
};
struct c_node {
  int degree;
  struct c_sub_node *subs;
};
struct v_sub_node {
  uint16_t index;
  uint16_t socket;
  float message;
  uint8_t sign;
};
struct v_node {
  int degree;
  float initial_value;
  struct v_sub_node *subs;
};

void init_c_v_nodes(struct c_node *c_nodes, int shift, int NumberParityBits,
                    int max_row_weight, uint16_t *H_rows, int H1,
                    int CodeLength, struct v_node *v_nodes, int NumberRowsHcols,
                    uint16_t *H_cols, int max_col_weight, int dec_type,
                    float *input);

/* The early-stop rule of SumProductStall(); keep in step with it. */
#define STALL_MIN_ITERS 15
#define STALL_ITERS 10
#define STALL_FRAC 0.80f
#define STALL_MIN_PARITY 2048

struct ldpc_flat {
  int N, M, E;
  int *cstart;  /* M+1: first edge of each check; edge = cstart[j] + position */
  int *vstart;  /* N+1: first slot of each variable in vedge[] */
  int *vedge;   /* E: the edge of each variable's k-th connection */
  float *vmsg;  /* E: variable-to-check message (phi domain) */
  uint8_t *vsign;
  float *cmsg;  /* E: check-to-variable message */
  const struct ldpc_simd_ops *ops; /* NULL: the scalar loop below */
  struct ldpc_simd *simd;
};

void ldpc_flat_free(struct ldpc_flat *f) {
  if (!f) return;
  ldpc_simd_destroy(f->simd);
  FREE(f->cstart);
  FREE(f->vstart);
  FREE(f->vedge);
  FREE(f->vmsg);
  FREE(f->vsign);
  FREE(f->cmsg);
  FREE(f);
}

static struct ldpc_flat *ldpc_flat_build(struct LDPC *ldpc);

/* The SIMD variants this build has and this CPU can run, best first. */
static const struct ldpc_simd_ops *simd_variant(const char *name) {
  const struct ldpc_simd_ops *o = NULL;
  if (!strcmp(name, "avx512")) {
    o = ldpc_simd_get_avx512();
#if defined(__x86_64__) || defined(__i386__)
    if (o && !__builtin_cpu_supports("avx512f")) o = NULL;
#endif
  } else if (!strcmp(name, "avx2")) {
    o = ldpc_simd_get_avx2();
#if defined(__x86_64__) || defined(__i386__)
    if (o && !__builtin_cpu_supports("avx2")) o = NULL;
#endif
  } else if (!strcmp(name, "avx2ng")) {
    o = ldpc_simd_get_avx2ng();
#if defined(__x86_64__) || defined(__i386__)
    if (o && !__builtin_cpu_supports("avx2")) o = NULL;
#endif
  } else if (!strcmp(name, "sse2")) {
    o = ldpc_simd_get_sse2();
#if defined(__x86_64__) || defined(__i386__)
    if (o && !__builtin_cpu_supports("sse2")) o = NULL;
#endif
  } else if (!strcmp(name, "avx512ng")) {
    o = ldpc_simd_get_avx512ng();
#if defined(__x86_64__) || defined(__i386__)
    if (o && !__builtin_cpu_supports("avx512f")) o = NULL;
#endif
  } else if (!strcmp(name, "sse2ng")) {
    o = ldpc_simd_get_sse2ng();
#if defined(__x86_64__) || defined(__i386__)
    if (o && !__builtin_cpu_supports("sse2")) o = NULL;
#endif
  } else if (!strcmp(name, "neon2")) {
    o = ldpc_simd_get_neon2();
#if defined(__linux__) && defined(__arm__) && !defined(__aarch64__)
    if (o && !(getauxval(AT_HWCAP) & HWCAP_NEON)) o = NULL;
#endif
  } else if (!strcmp(name, "neon")) {
    o = ldpc_simd_get_neon();
#if defined(__linux__) && defined(__arm__) && !defined(__aarch64__)
    if (o && !(getauxval(AT_HWCAP) & HWCAP_NEON)) o = NULL;
#endif
  }
  return o;
}

/* Preference order of "auto": set from the same-run timings in
 * docs/LDPC-SIMD-FINDINGS.md. */
static const char *const AUTO_ORDER[] = {"avx512", "avx2", "sse2", "neon"};

int ldpc_flat_variants(const char *names[], int max) {
  static const char *const all[] = {"scalar", "sse2", "sse2ng", "avx2", "avx2ng", "avx512", "avx512ng", "neon", "neon2"};
  int n = 0;
  for (unsigned i = 0; i < sizeof(all) / sizeof(all[0]) && n < max; i++)
    if (i == 0 || simd_variant(all[i])) names[n++] = all[i];
  return n;
}

int ldpc_flat_phi0_batch(const char *name, const float *in, float *out, int n) {
  if (!strcmp(name, "scalar")) {
    for (int i = 0; i < n; i++) out[i] = phi0(in[i]);
    return 1;
  }
  const struct ldpc_simd_ops *o = simd_variant(name);
  if (!o) return 0;
  o->phi0_batch(in, out, n);
  return 1;
}

const char *ldpc_flat_variant(const struct ldpc_flat *f) { return f && f->ops ? f->ops->name : "scalar"; }

struct ldpc_flat *ldpc_flat_new_variant(struct LDPC *ldpc, const char *name) {
  const struct ldpc_simd_ops *ops = NULL;
  if (name && strcmp(name, "auto") && strcmp(name, "scalar")) {
    ops = simd_variant(name);
    if (!ops) return NULL; /* asked for by name and not here */
  } else if (!name || !strcmp(name, "auto")) {
    const char *e = getenv("MERCURY_LDPC_SIMD");
    if (e && *e) {
      if (!strcmp(e, "scalar")) {
        name = "scalar";
      } else {
        ops = simd_variant(e); /* unknown or unavailable: auto */
      }
    }
    if (!ops && !(name && !strcmp(name, "scalar")))
      for (unsigned i = 0; i < sizeof(AUTO_ORDER) / sizeof(AUTO_ORDER[0]) && !ops; i++)
        ops = simd_variant(AUTO_ORDER[i]);
  }
  struct ldpc_flat *f = ldpc_flat_build(ldpc);
  if (f && ops) {
    struct ldpc_graph g = {f->N, f->M, f->E, f->cstart, f->vstart, f->vedge};
    f->simd = ldpc_simd_create(&g, ops->lanes);
    if (f->simd) f->ops = ops; /* else the scalar loop */
  }
  return f;
}

struct ldpc_flat *ldpc_flat_new(struct LDPC *ldpc) { return ldpc_flat_new_variant(ldpc, NULL); }

static struct ldpc_flat *ldpc_flat_build(struct LDPC *ldpc) {
  int N = ldpc->CodeLength, M = ldpc->NumberParityBits;
  int NumberRowsHcols = ldpc->NumberRowsHcols;
  int shift = (M + NumberRowsHcols) - N;
  int H1 = 1;
  if (NumberRowsHcols == N) {
    H1 = 0;
    shift = 0;
  }

  struct c_node *c_nodes = CALLOC(M, sizeof(struct c_node));
  struct v_node *v_nodes = CALLOC(N, sizeof(struct v_node));
  float *zeros = CALLOC(N, sizeof(float));
  struct ldpc_flat *f = CALLOC(1, sizeof(struct ldpc_flat));
  if (!c_nodes || !v_nodes || !zeros || !f) goto fail;

  init_c_v_nodes(c_nodes, shift, M, ldpc->max_row_weight, ldpc->H_rows, H1, N,
                 v_nodes, NumberRowsHcols, ldpc->H_cols, ldpc->max_col_weight,
                 ldpc->dec_type, zeros);

  f->N = N;
  f->M = M;
  f->cstart = CALLOC(M + 1, sizeof(int));
  f->vstart = CALLOC(N + 1, sizeof(int));
  if (!f->cstart || !f->vstart) goto fail;
  for (int j = 0; j < M; j++) f->cstart[j + 1] = f->cstart[j] + c_nodes[j].degree;
  for (int i = 0; i < N; i++) f->vstart[i + 1] = f->vstart[i] + v_nodes[i].degree;
  int E = f->cstart[M];
  if (f->vstart[N] != E) goto fail;
  f->E = E;
  f->vedge = CALLOC(E, sizeof(int));
  f->vmsg = CALLOC(E, sizeof(float));
  f->vsign = CALLOC(E, sizeof(uint8_t));
  f->cmsg = CALLOC(E, sizeof(float));
  uint8_t *seen = CALLOC(E, 1);
  if (!f->vedge || !f->vmsg || !f->vsign || !f->cmsg || !seen) {
    FREE(seen);
    goto fail;
  }

  /* The stock decoder reads a check's k-th message from variable
   * (index, socket) and a variable's messages from check (index, socket);
   * one array per edge is the same thing only if those two maps are
   * inverses of each other (true unless a check holds a variable twice). */
  int ok = 1;
  for (int i = 0; i < N && ok; i++)
    for (int k = 0; k < v_nodes[i].degree; k++) {
      struct v_sub_node *vp = &v_nodes[i].subs[k];
      int e = f->cstart[vp->index] + vp->socket;
      if (vp->socket >= c_nodes[vp->index].degree || seen[e]) { ok = 0; break; }
      seen[e] = 1;
      f->vedge[f->vstart[i] + k] = e;
    }
  for (int j = 0; j < M && ok; j++)
    for (int t = 0; t < c_nodes[j].degree; t++) {
      struct c_sub_node *cp = &c_nodes[j].subs[t];
      struct v_sub_node *vp = &v_nodes[cp->index].subs[cp->socket];
      if (cp->socket >= v_nodes[cp->index].degree || vp->index != j ||
          vp->socket != t) {
        ok = 0;
        break;
      }
    }
  FREE(seen);
  if (!ok) goto fail;

  for (int j = 0; j < M; j++) FREE(c_nodes[j].subs);
  for (int i = 0; i < N; i++) FREE(v_nodes[i].subs);
  FREE(c_nodes);
  FREE(v_nodes);
  FREE(zeros);
  return f;

fail:
  if (c_nodes) {
    for (int j = 0; j < M; j++) FREE(c_nodes[j].subs);
    FREE(c_nodes);
  }
  if (v_nodes) {
    for (int i = 0; i < N; i++) FREE(v_nodes[i].subs);
    FREE(v_nodes);
  }
  FREE(zeros);
  ldpc_flat_free(f);
  return NULL;
}

int ldpc_flat_decode(struct ldpc_flat *f, struct LDPC *ldpc, uint8_t out_char[],
                     float input[], int *parityCheckCount, float *posterior) {
  if (f->simd) return f->ops->decode(f->simd, ldpc, out_char, input, parityCheckCount, posterior);
  const int N = f->N, M = f->M, K = N - M;
  const int max_iter = ldpc->max_iter, dec_type = ldpc->dec_type;
  const int early_stop = ldpc->early_stop;
  const int *cstart = f->cstart, *vstart = f->vstart, *vedge = f->vedge;
  float *vmsg = f->vmsg, *cmsg = f->cmsg;
  uint8_t *vsign = f->vsign;
  int best_ssum = -1, best_iter = 0;
  int result = max_iter;

  /* init_c_v_nodes(): every message of a variable starts as its input */
  memset(cmsg, 0, sizeof(float) * (size_t)f->E);
  memset(vsign, 0, (size_t)f->E);
  for (int i = 0; i < N; i++) {
    float m = (dec_type == 1) ? (float)fabs(input[i]) : phi0(fabs(input[i]));
    uint8_t s = input[i] < 0;
    for (int k = vstart[i]; k < vstart[i + 1]; k++) {
      vmsg[vedge[k]] = m;
      vsign[vedge[k]] = s;
    }
  }
  memset(out_char, 0, (size_t)N);

  for (int iter = 0; iter < max_iter; iter++) {
    /* update r */
    int ssum = 0;
    for (int j = 0; j < M; j++) {
      const int s = cstart[j], e = cstart[j + 1];
      int sign = vsign[s];
      float phi_sum = vmsg[s];
      for (int t = s + 1; t < e; t++) {
        phi_sum += vmsg[t];
        sign ^= vsign[t];
      }
      if (sign == 0) ssum++;
      for (int t = s; t < e; t++) {
        if (sign ^ vsign[t])
          cmsg[t] = -phi0(phi_sum - vmsg[t]);
        else
          cmsg[t] = phi0(phi_sum - vmsg[t]);
      }
    }

    /* update q; out_char takes the hard decisions (every entry is assigned
     * on every iteration, as the stock decoder's clear-and-set does) */
    for (int i = 0; i < N; i++) {
      const int s = vstart[i], e = vstart[i + 1];
      float Qi = input[i];
      for (int k = s; k < e; k++) Qi += cmsg[vedge[k]];
      out_char[i] = Qi < 0;
      if (posterior) posterior[i] = Qi;
      for (int k = s; k < e; k++) {
        const int ed = vedge[k];
        float temp_sum = Qi - cmsg[ed];
        vmsg[ed] = phi0(fabs(temp_sum));
        vsign[ed] = temp_sum > 0 ? 0 : 1;
      }
    }

    /* halt if no data bit is decoded as 1 (the stock data[] is all zeros) */
    int bitErrors = 0;
    for (int i = 0; i < K; i++)
      if (out_char[i]) { bitErrors = 1; break; }
    if (bitErrors == 0) {
      result = iter + 1;
      break;
    }

    *parityCheckCount = ssum;
    if (ssum == M) {
      result = iter + 1;
      break;
    }

    if (early_stop && M >= STALL_MIN_PARITY) {
      static int tune_init, tune_min = STALL_MIN_ITERS, tune_stall = STALL_ITERS;
      static float tune_frac = STALL_FRAC;
      if (!tune_init) {
        tune_init = 1;
        if (getenv("LDPC_ES_MIN")) tune_min = atoi(getenv("LDPC_ES_MIN"));
        if (getenv("LDPC_ES_STALL")) tune_stall = atoi(getenv("LDPC_ES_STALL"));
        if (getenv("LDPC_ES_FRAC")) tune_frac = (float)atof(getenv("LDPC_ES_FRAC"));
      }
      if (ssum > best_ssum) {
        best_ssum = ssum;
        best_iter = iter;
      }
      if (iter + 1 >= tune_min && iter - best_iter >= tune_stall &&
          (float)best_ssum < tune_frac * (float)M) {
        result = iter + 1;
        break;
      }
    }
  }
  return result;
}
