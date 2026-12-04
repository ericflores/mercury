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
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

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

/* The early-stop rule of SumProductStall(); keep in step with it (the
 * identity tests in tests/modem/test_ldpc_flat.c compare the two with it on).
 * It applies only where ldpc->early_stop_code is set: DATAC1's code. */
#define STALL_MIN_ITERS 15
#define STALL_ITERS 10
#define STALL_FRAC 0.70f

struct ldpc_flat {
  struct ldpc_cw *cw; /* the codeword test on the decisions (ldpc_simd.h) */
  int N, M, E;
  int *cstart;  /* M+1: first edge of each check; edge = cstart[j] + position */
  int *vstart;  /* N+1: first slot of each variable in vedge[] */
  int *vedge;   /* E: the edge of each variable's k-th connection */
  float *vmsg;  /* E: variable-to-check message (phi domain) */
  uint8_t *vsign;
  float *cmsg;  /* E: check-to-variable message */
  const struct ldpc_simd_ops *ops; /* NULL: the scalar loop below */
  struct ldpc_simd *simd;
  struct ldpc_scalar2 *s2; /* the "scalar2" variant: plain C, laid out for CPUs without SIMD */
  struct ldpc_scalar3 *s3; /* "scalar3": the same aim, one message word per edge (ldpc_scalar3.c) */
  struct ldpc_neon3 *n3;   /* "neon3": NEON with phi0 as a pass of its own (ldpc_neon3.c) */
  struct ldpc_neon4 *n4;   /* "neon4", "neon4p": NEON, phi0 where the value is made (ldpc_neon4.c) */
  int n4_prefetch;
  struct ldpc_neon5 *n5;   /* "neon5": NEON, phi0 from the float-keyed tables (ldpc_neon5.c) */
};

struct ldpc_scalar2;
struct ldpc_scalar2 *ldpc_scalar2_create(const struct ldpc_graph *g);
void ldpc_scalar2_destroy(struct ldpc_scalar2 *s);
int ldpc_scalar2_decode(struct ldpc_scalar2 *s, const struct LDPC *ldpc, uint8_t out_char[],
                        const float input[], int *parityCheckCount, float *posterior);
struct ldpc_scalar3;
struct ldpc_scalar3 *ldpc_scalar3_create(const struct ldpc_graph *g);
void ldpc_scalar3_destroy(struct ldpc_scalar3 *s);
int ldpc_scalar3_decode(struct ldpc_scalar3 *s, const struct LDPC *ldpc, uint8_t out_char[],
                        const float input[], int *parityCheckCount, float *posterior);

struct ldpc_neon3;
struct ldpc_neon3 *ldpc_neon3_create(const struct ldpc_graph *g);
void ldpc_neon3_destroy(struct ldpc_neon3 *s);
int ldpc_neon3_decode(struct ldpc_neon3 *s, const struct LDPC *ldpc, uint8_t out_char[],
                      const float input[], int *parityCheckCount, float *posterior);
int ldpc_neon3_phi0_batch(const float *in, float *out, int n);
struct ldpc_neon4;
struct ldpc_neon4 *ldpc_neon4_create(const struct ldpc_graph *g, int prefetch);
void ldpc_neon4_destroy(struct ldpc_neon4 *s);
int ldpc_neon4_decode(struct ldpc_neon4 *s, const struct LDPC *ldpc, uint8_t out_char[],
                      const float input[], int *parityCheckCount, float *posterior);
int ldpc_neon4_phi0_batch(const float *in, float *out, int n);
struct ldpc_neon5;
struct ldpc_neon5 *ldpc_neon5_create(const struct ldpc_graph *g);
void ldpc_neon5_destroy(struct ldpc_neon5 *s);
int ldpc_neon5_decode(struct ldpc_neon5 *s, const struct LDPC *ldpc, uint8_t out_char[],
                      const float input[], int *parityCheckCount, float *posterior);
int ldpc_neon5_phi0_batch(const float *in, float *out, int n);

static const struct ldpc_simd_ops *simd_variant(const char *name);

/* The kernels that keep their own state rather than a struct ldpc_simd:
 * 2 or 3 for the plain C ones asked for by name; 4 to 7 for "neon3",
 * "neon4", "neon4p", "neon5" where the CPU has NEON; else 0. */
static int scalar_kernel(const char *name) {
  if (!name) return 0;
  if (!strcmp(name, "scalar2")) return 2;
  if (!strcmp(name, "scalar3")) return 3;
  if (!strcmp(name, "neon3")) return simd_variant("neon") ? 4 : 0;
  if (!strcmp(name, "neon4")) return simd_variant("neon") ? 5 : 0;
  if (!strcmp(name, "neon4p")) return simd_variant("neon") ? 6 : 0;
  if (!strcmp(name, "neon5")) return simd_variant("neon") ? 7 : 0;
  return 0;
}

void ldpc_flat_free(struct ldpc_flat *f) {
  if (!f) return;
  ldpc_simd_destroy(f->simd);
  ldpc_scalar2_destroy(f->s2);
  ldpc_scalar3_destroy(f->s3);
  ldpc_neon3_destroy(f->n3);
  ldpc_neon4_destroy(f->n4);
  ldpc_neon5_destroy(f->n5);
  ldpc_cw_destroy(f->cw);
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
  } else if (!strcmp(name, "neon")) {
    o = ldpc_simd_get_neon();
#if defined(__linux__) && defined(__arm__) && !defined(__aarch64__)
    /* 32-bit ARM: glibc names the bit HWCAP_ARM_NEON, the kernel's header
     * HWCAP_NEON; it is bit 12 either way. */
#if defined(HWCAP_ARM_NEON)
    if (o && !(getauxval(AT_HWCAP) & HWCAP_ARM_NEON)) o = NULL;
#elif defined(HWCAP_NEON)
    if (o && !(getauxval(AT_HWCAP) & HWCAP_NEON)) o = NULL;
#else
    if (o && !(getauxval(AT_HWCAP) & (1UL << 12))) o = NULL;
#endif
#endif
  }
  return o;
}

/* Fallback static order (and MERCURY_LDPC_SIMD=fixed): set from the same-run
 * timings in docs/LDPC-SIMD-FINDINGS.md. */
static const char *const AUTO_ORDER[] = {"avx512", "avx2", "sse2", "neon"};

static const struct ldpc_simd_ops *fixed_variant(void) {
  const struct ldpc_simd_ops *ops = NULL;
  for (unsigned i = 0; i < sizeof(AUTO_ORDER) / sizeof(AUTO_ORDER[0]) && !ops; i++)
    ops = simd_variant(AUTO_ORDER[i]);
  return ops;
}

#define CAL_CACHE_MAX 64
struct cal_entry {
  char name[64];
  int N, M;
  const struct ldpc_simd_ops *ops;
};
static struct cal_entry cal_cache[CAL_CACHE_MAX];
static int cal_cache_len;
static pthread_mutex_t cal_mu = PTHREAD_MUTEX_INITIALIZER;

/* Time every SIMD variant this CPU runs on a deterministic low-SNR noise frame
 * of g and pick the minimum-time winner.  Narrower ISAs run before AVX-512 so
 * frequency-license hangover does not skew SSE2/AVX2.  Layouts of equal lane
 * width share one ldpc_simd, and the winning layout is returned in *out_simd. */
static int calibrate_code(const struct LDPC *ldpc, const struct ldpc_graph *g,
                          const struct ldpc_simd_ops **out_ops,
                          struct ldpc_simd **out_simd) {
  static const char *const CAL_NAMES[] = {
      "sse2", "sse2ng", "avx2", "avx2ng", "avx512", "avx512ng", "neon"
  };
  const struct ldpc_simd_ops *cands[sizeof(CAL_NAMES) / sizeof(CAL_NAMES[0])];
  int ncand = 0;
  for (unsigned i = 0; i < sizeof(CAL_NAMES) / sizeof(CAL_NAMES[0]); i++) {
    const struct ldpc_simd_ops *o = simd_variant(CAL_NAMES[i]);
    if (o) cands[ncand++] = o;
  }
  if (ncand == 0) {
    *out_ops = NULL;
    *out_simd = NULL;
    return 1;
  }
  if (ncand == 1) {
    *out_ops = cands[0];
    *out_simd = NULL;
    return 1;
  }
  if (g->N <= 0 || g->M <= 0 || g->E <= 0) return 0;

  float *input = CALLOC((size_t)g->N, sizeof(float));
  uint8_t *out_char = CALLOC((size_t)g->N, sizeof(uint8_t));
  if (!input || !out_char) {
    FREE(input);
    FREE(out_char);
    return 0;
  }

  uint32_t rng = 0x9e3779b9u;
  for (int i = 0; i < g->N; i++) {
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    float u = (float)(int32_t)rng * (1.5f / 2147483648.0f);
    input[i] = (fabsf(u) < 0.05f) ? (u < 0.0f ? -0.25f : 0.25f) : u;
  }
  if (g->N > g->M) input[0] = -6.0f;

  const int E = g->E;
  const int iters = (E >= 131072) ? 1 : (E >= 32768) ? 2 : (E >= 8192) ? 3 : 5;
  int batch = 1;
  while (batch < 16 && (int64_t)batch * iters * E < 24576) batch++;
  const int reps = (E >= 32768) ? 3 : (E >= 8192) ? 4 : 5;

  struct LDPC cal_ldpc = *ldpc;
  cal_ldpc.max_iter = iters;
  cal_ldpc.early_stop = 0;

  struct {
    int lanes;
    struct ldpc_simd *s;
  } slots[8];
  memset(slots, 0, sizeof(slots));
  int nslots = 0;

  const struct ldpc_simd_ops *best_ops = NULL;
  int best_slot = -1;
  uint64_t best_ns = UINT64_MAX;
  volatile int sink = 0;
  int ok = 1;

  for (int c = 0; c < ncand; c++) {
    const struct ldpc_simd_ops *o = cands[c];
    int sl = -1;
    for (int k = 0; k < nslots; k++) {
      if (slots[k].lanes == o->lanes) {
        sl = k;
        break;
      }
    }
    if (sl < 0) {
      struct ldpc_simd *s = ldpc_simd_create(g, o->lanes);
      if (!s) {
        ok = 0;
        break;
      }
      sl = nslots;
      slots[nslots].lanes = o->lanes;
      slots[nslots].s = s;
      nslots++;
    }

    uint64_t min_ns = UINT64_MAX;
    for (int r = 0; r < reps; r++) {
      struct timespec t0, t1;
      if (clock_gettime(CLOCK_MONOTONIC, &t0) != 0) {
        ok = 0;
        break;
      }
      int acc = 0;
      for (int b = 0; b < batch; b++) {
        int pcc = 0;
        acc += o->decode(slots[sl].s, &cal_ldpc, out_char, input, &pcc, NULL,
                         NULL, NULL, cal_ldpc.max_iter, 1, NULL) + pcc;
      }
      if (clock_gettime(CLOCK_MONOTONIC, &t1) != 0) {
        ok = 0;
        break;
      }
      sink = acc;
      int64_t dt = ((int64_t)t1.tv_sec - (int64_t)t0.tv_sec) * 1000000000LL +
                   ((int64_t)t1.tv_nsec - (int64_t)t0.tv_nsec);
      if (dt <= 0) {
        ok = 0;
        break;
      }
      if ((uint64_t)dt < min_ns) min_ns = (uint64_t)dt;
    }
    if (!ok) break;

    if (min_ns < best_ns) {
      best_ns = min_ns;
      best_ops = o;
      best_slot = sl;
    }
  }
  (void)sink;

  FREE(input);
  FREE(out_char);
  if (ok && best_ops && best_slot >= 0) {
    *out_ops = best_ops;
    *out_simd = slots[best_slot].s;
    slots[best_slot].s = NULL;
  } else {
    ok = 0;
  }
  for (int k = 0; k < nslots; k++)
    if (slots[k].s) ldpc_simd_destroy(slots[k].s);
  return ok;
}

static const struct ldpc_simd_ops *auto_variant(const struct LDPC *ldpc,
                                                const struct ldpc_graph *g,
                                                struct ldpc_simd **out_simd) {
  const char *cname = ldpc->name;
  if (!cname) cname = "";
  char key[64];
  snprintf(key, sizeof(key), "%s", cname);

  pthread_mutex_lock(&cal_mu);
  for (int i = 0; i < cal_cache_len; i++) {
    if (!strcmp(cal_cache[i].name, key) && cal_cache[i].N == g->N &&
        cal_cache[i].M == g->M) {
      const struct ldpc_simd_ops *ops = cal_cache[i].ops;
      pthread_mutex_unlock(&cal_mu);
      return ops;
    }
  }

  const struct ldpc_simd_ops *ops = NULL;
  if (calibrate_code(ldpc, g, &ops, out_simd)) {
    if (cal_cache_len < CAL_CACHE_MAX) {
      struct cal_entry *e = &cal_cache[cal_cache_len++];
      memcpy(e->name, key, sizeof(e->name));
      e->N = g->N;
      e->M = g->M;
      e->ops = ops;
    }
  } else {
    ops = fixed_variant();
  }
  pthread_mutex_unlock(&cal_mu);
  return ops;
}

int ldpc_flat_variants(const char *names[], int max) {
  static const char *const all[] = {"scalar", "scalar2", "scalar3", "sse2",     "sse2ng", "avx2",
                                    "avx2ng", "avx512",  "avx512ng", "neon",    "neon3",
                                    "neon4",  "neon4p",  "neon5"};
  int n = 0;
  for (unsigned i = 0; i < sizeof(all) / sizeof(all[0]) && n < max; i++)
    if (i == 0 || scalar_kernel(all[i]) || simd_variant(all[i])) names[n++] = all[i];
  return n;
}

int ldpc_flat_phi0_batch(const char *name, const float *in, float *out, int n) {
  if (scalar_kernel(name) == 4) return ldpc_neon3_phi0_batch(in, out, n);
  if (scalar_kernel(name) == 7) return ldpc_neon5_phi0_batch(in, out, n);
  if (scalar_kernel(name) >= 5) return ldpc_neon4_phi0_batch(in, out, n);
  if (!strcmp(name, "scalar") || scalar_kernel(name)) {
    for (int i = 0; i < n; i++) out[i] = phi0(in[i]);
    return 1;
  }
  const struct ldpc_simd_ops *o = simd_variant(name);
  if (!o) return 0;
  o->phi0_batch(in, out, n);
  return 1;
}

const char *ldpc_flat_variant(const struct ldpc_flat *f) {
  return f && f->ops ? f->ops->name : f && f->s2 ? "scalar2" : f && f->s3 ? "scalar3" : f && f->n3 ? "neon3" : f && f->n4 ? (f->n4_prefetch ? "neon4p" : "neon4") : f && f->n5 ? "neon5" : "scalar";
}

const char *ldpc_flat_kernel_name(const struct ldpc_flat *f) { return ldpc_flat_variant(f); }

/* The kernel an "auto" build takes: "" = time them and take the fastest.
 * Set by a call, never read from the environment here: the tests force each
 * path through ldpc_flat_force() or ldpc_flat_new_variant(), and whoever
 * wants an environment override reads it in the application. */
static char g_force[16];

int ldpc_flat_force(const char *name) {
  if (!name || !*name || !strcmp(name, "auto")) {
    g_force[0] = 0;
    return 0;
  }
  if (strlen(name) >= sizeof(g_force)) return -1;
  if (strcmp(name, "scalar") && !scalar_kernel(name) && strcmp(name, "fixed") && !simd_variant(name))
    return -1; /* not a kernel this CPU runs: nothing changes */
  strcpy(g_force, name);
  return 0;
}

struct ldpc_flat *ldpc_flat_new_variant(struct LDPC *ldpc, const char *name) {
  if (!ldpc) return NULL;
  const struct ldpc_simd_ops *ops = NULL;
  struct ldpc_simd *cal_simd = NULL;
  int want_auto = !name || !strcmp(name, "auto");
  int want_s2 = scalar_kernel(name); /* 0, 2 or 3 */
  int want_scalar = (name && !strcmp(name, "scalar")) || want_s2;

  if (!want_auto && !want_scalar) {
    ops = simd_variant(name);
    if (!ops) return NULL; /* asked for by name and not here */
  }

  struct ldpc_flat *f = ldpc_flat_build(ldpc);
  if (!f) return NULL;

  if (want_auto) {
    const char *e = g_force;
    if (*e) {
      if (!strcmp(e, "scalar")) {
        want_scalar = 1;
      } else if (scalar_kernel(e)) {
        want_scalar = 1;
        want_s2 = scalar_kernel(e);
      } else if (!strcmp(e, "fixed")) {
        ops = fixed_variant();
      } else {
        ops = simd_variant(e); /* ldpc_flat_force() checked it runs here */
      }
    } else if (scalar_kernel("neon4")) {
      /* NEON here: neon4, with no timing at start-up.  On a Pi 3B+ it was
       * 1.9 to 2.5 times faster than "neon" on all seven codes of the OFDM
       * modes and ahead of every other kernel (docs/LDPC-SIMD-FINDINGS.md,
       * docs/pi-results/pi3b+-ldpc-neon-round2-2026-12-04.txt). */
      struct ldpc_graph g = {f->N, f->M, f->E, f->cstart, f->vstart, f->vedge};
      f->n4 = ldpc_neon4_create(&g, 0);
      if (!f->n4) ops = fixed_variant(); /* a graph neon4 does not take: "neon" */
    } else {
      struct ldpc_graph g = {f->N, f->M, f->E, f->cstart, f->vstart, f->vedge};
      ops = auto_variant(ldpc, &g, &cal_simd);
    }
  }

  /* No SIMD kernel here (an ARMv6, a 32-bit ARM build without NEON, RISC-V,
   * MIPS...): scalar3, not the flat loop.  It executes 2.0 to 2.5 times
   * fewer instructions than the stock decoder on seven architectures and
   * never more, where scalar2 needs a count-leading-zeros instruction and
   * executes more than stock without one (RV64GC); on the one in-order core
   * timed (Cortex-A53) it is at most 26 % behind scalar2 and 2.8 to 5.5
   * times the stock decoder (docs/LDPC-SIMD-FINDINGS.md). */
  if (want_auto && !*g_force && !ops && !f->n4) {
    want_scalar = 1;
    want_s2 = 3;
  }

  if (ops && !want_scalar) {
    if (cal_simd) {
      f->simd = cal_simd;
      f->ops = ops;
    } else {
      struct ldpc_graph g = {f->N, f->M, f->E, f->cstart, f->vstart, f->vedge};
      f->simd = ldpc_simd_create(&g, ops->lanes);
      if (f->simd) f->ops = ops; /* else the scalar loop */
    }
  }
  if (want_s2) {
    struct ldpc_graph g = {f->N, f->M, f->E, f->cstart, f->vstart, f->vedge};
    if (want_s2 == 2)
      f->s2 = ldpc_scalar2_create(&g); /* NULL: the scalar loop */
    else if (want_s2 == 3)
      f->s3 = ldpc_scalar3_create(&g);
    else if (want_s2 == 4)
      f->n3 = ldpc_neon3_create(&g);
    else if (want_s2 == 7)
      f->n5 = ldpc_neon5_create(&g);
    else {
      f->n4_prefetch = want_s2 == 6;
      f->n4 = ldpc_neon4_create(&g, f->n4_prefetch);
    }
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
  {
    struct ldpc_graph g = {f->N, f->M, f->E, f->cstart, f->vstart, f->vedge};
    f->cw = ldpc_cw_create(&g, NULL, 0);
    if (!f->cw) goto fail;
  }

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

int ldpc_flat_n(const struct ldpc_flat *f) { return f->N; }
int ldpc_flat_m(const struct ldpc_flat *f) { return f->M; }
int ldpc_flat_edges(const struct ldpc_flat *f) { return f->E; }
int ldpc_flat_simd_p(const struct ldpc_flat *f) { return f->simd ? f->simd->P : 0; }

void ldpc_flat_rows(const struct ldpc_flat *f, int *start, int *cols) {
  memcpy(start, f->cstart, sizeof(int) * (size_t)(f->M + 1));
  for (int i = 0; i < f->N; i++)
    for (int k = f->vstart[i]; k < f->vstart[i + 1]; k++)
      cols[f->vedge[k]] = i;
}

int ldpc_flat_step(struct ldpc_flat *f, const struct LDPC *ldpc, uint8_t out_char[],
                   const float input[], int *parityCheckCount, float *posterior,
                   float *acc_perm, float *acc_out, int max_iter, int init,
                   int *converged) {
  if (f->simd) {
    struct LDPC step_ldpc = *ldpc;
    step_ldpc.early_stop = 0;
    return f->ops->decode(f->simd, &step_ldpc, out_char, input, parityCheckCount,
                          posterior, acc_perm, acc_out, max_iter, init, converged);
  }

  const int N = f->N, M = f->M, K = N - M;
  const int dec_type = ldpc->dec_type;
  const int *cstart = f->cstart, *vstart = f->vstart, *vedge = f->vedge;
  float *vmsg = f->vmsg, *cmsg = f->cmsg;
  uint8_t *vsign = f->vsign;
  int result = max_iter;

  if (init) {
    memset(cmsg, 0, sizeof(float) * (size_t)f->E);
    memset(vsign, 0, (size_t)f->E);
    for (int i = 0; i < N; i++) {
      float m = (dec_type == 1) ? (float)fabs(input[i]) : phi0(fabs(input[i]));
      uint8_t sign_bit = input[i] < 0;
      for (int k = vstart[i]; k < vstart[i + 1]; k++) {
        vmsg[vedge[k]] = m;
        vsign[vedge[k]] = sign_bit;
      }
    }
    memset(out_char, 0, (size_t)N);
  }

  for (int iter = 0; iter < max_iter; iter++) {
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

    for (int i = 0; i < N; i++) {
      const int s = vstart[i], e = vstart[i + 1];
      float Qi = input[i];
      for (int k = s; k < e; k++) Qi += cmsg[vedge[k]];
      out_char[i] = Qi < 0;
      if (posterior) posterior[i] = Qi;
      if (acc_out) acc_out[i] += Qi;
      for (int k = s; k < e; k++) {
        const int ed = vedge[k];
        float temp_sum = Qi - cmsg[ed];
        vmsg[ed] = phi0(fabs(temp_sum));
        vsign[ed] = temp_sum > 0 ? 0 : 1;
      }
    }

    int bitErrors = 0;
    for (int i = 0; i < K; i++)
      if (out_char[i]) { bitErrors = 1; break; }
    if (bitErrors == 0) {
      if (converged) *converged = 1;
      result = iter + 1;
      break;
    }

    *parityCheckCount = ssum;
    if (ssum == M) {
      if (converged) *converged = 1;
      result = iter + 1;
      break;
    }
    if (ldpc_cw_bits(f->cw, out_char)) { /* the stock decoder's second stop */
      *parityCheckCount = M;
      if (converged) *converged = 1;
      result = iter + 1;
      break;
    }
  }
  return result;
}

int ldpc_flat_decode(struct ldpc_flat *f, struct LDPC *ldpc, uint8_t out_char[],
                     float input[], int *parityCheckCount, float *posterior) {
  if (f->simd)
    return f->ops->decode(f->simd, ldpc, out_char, input, parityCheckCount,
                          posterior, NULL, NULL, ldpc->max_iter, 1, NULL);
  if (f->s2) return ldpc_scalar2_decode(f->s2, ldpc, out_char, input, parityCheckCount, posterior);
  if (f->s3) return ldpc_scalar3_decode(f->s3, ldpc, out_char, input, parityCheckCount, posterior);
  if (f->n3 && ldpc->dec_type == 0)
    return ldpc_neon3_decode(f->n3, ldpc, out_char, input, parityCheckCount, posterior);
  if (f->n4 && ldpc->dec_type == 0)
    return ldpc_neon4_decode(f->n4, ldpc, out_char, input, parityCheckCount, posterior);
  if (f->n5 && ldpc->dec_type == 0)
    return ldpc_neon5_decode(f->n5, ldpc, out_char, input, parityCheckCount, posterior);
  const int N = f->N, M = f->M, K = N - M;
  const int max_iter = ldpc->max_iter, dec_type = ldpc->dec_type;
  const int early_stop = ldpc->early_stop && ldpc->early_stop_code;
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
    /* the stock decoder's second stop (mpdecode_core.c,
     * decisions_are_codeword): this iteration's decisions are a codeword */
    if (ldpc_cw_bits(f->cw, out_char)) {
      *parityCheckCount = M;
      result = iter + 1;
      break;
    }

    if (early_stop) {
      if (ssum > best_ssum) {
        best_ssum = ssum;
        best_iter = iter;
      }
      if (iter + 1 >= STALL_MIN_ITERS && iter - best_iter >= STALL_ITERS &&
          (float)best_ssum < STALL_FRAC * (float)M) {
        result = iter + 1;
        break;
      }
    }
  }
  return result;
}
