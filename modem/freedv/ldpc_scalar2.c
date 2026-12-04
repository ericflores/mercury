/*
  FILE...: ldpc_scalar2.c

  The flat sum-product decoder (ldpc_flat.c) written for CPUs without SIMD:
  plain C, no intrinsics.  Bit for bit the stock decoder's results (the
  variant "scalar2" of tests/modem/test_ldpc_flat.c: every code of the table
  at its cliff, noise, absurd inputs; clean under ASan/UBSan), at 2.6 to 3
  times the speed of ldpc_flat.c's scalar loop on x86-64 and about two thirds
  of the SSE2 kernel's (docs/LDPC-SIMD-FINDINGS.md, "A scalar kernel for CPUs
  without SIMD").  What it changes is where the data lies and how the loops
  are written, never the order of a float operation:

    - phi0 from a compact table indexed by the float's bit pattern, with no
      branch on the value, in place of phi0.c's nested ifs;
    - each edge's two messages side by side in one 8-byte slot, the sign
      kept in the float, so that the variable pass writes the cache line it
      has just read;
    - checks and variables grouped by degree, with one unrolled loop a
      degree; data and parity variables apart, and the outputs written once
      at the end.

  A graph it has no loop for, or a decoder type other than the default,
  goes to a reference path that is ldpc_flat.c's loop.  Built with
  -ffp-contract=off like the SIMD kernels.  Asked for by name
  (ldpc_flat_new_variant(), ldpc_flat_force()); the automatic choice does not
  take it yet (not measured on a CPU without SIMD).

  Copyright (C) 2026 Rhizomatica
  SPDX-License-Identifier: GPL-3.0-or-later
*/
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "ldpc_simd.h"
#include "phi0.h"

struct ldpc_scalar2;
struct ldpc_scalar2 *ldpc_scalar2_create(const struct ldpc_graph *g);
void ldpc_scalar2_destroy(struct ldpc_scalar2 *s);
int ldpc_scalar2_decode(struct ldpc_scalar2 *s, const struct LDPC *ldpc, uint8_t out_char[],
                        const float input[], int *parityCheckCount, float *posterior);

union ldpc_f32 {
  float f;
  uint32_t u;
};

/* Paired variable-to-check and check-to-variable messages per edge (8 bytes).
 * Pairing vm and cm in the same cache line cuts random gather+scatter cache
 * misses and dTLB misses in half during the variable-node pass, and uses a
 * single base+offset address per edge on ARMv6/RV64/MIPS. */
struct ldpc_emsg {
  union ldpc_f32 vm;
  union ldpc_f32 cm;
};

struct ldpc_vslot {
  float inp;
  float post;
};

struct ldpc_cgroup {
  int deg;
  int count;
  int pos;
};

struct ldpc_vgroup {
  int deg;
  int is_data;
  int count;
  int qbase;
  int ibase;
};

struct ldpc_scalar2 {
  struct ldpc_cw *cw, *cw_nat; /* the codeword test, on vq[] and on the plain decisions */
  int N, M, K, E;
  int maxdv;
  int use_ref;

  /* Opaque runtime constant 65536.0f: prevents compiler float-VRP from
   * assuming fabsf(x) * 65536.0f >= 0 across out-of-range float->int32 casts,
   * preserving exact platform behavior on +-inf, NaN, and 1e6. */
  float scale65536;

  /* Compact branchless phi0 table (5.35 KB active):
   * For u = clamp((int32_t)(xf * 65536.0f), 1, 655360) and
   * key = ((31 - clz(u)) << 6) + ((u << clz(u)) >> 25) - 64 (0 .. 1232),
   * phi_lut[key] packs (thr << 8) | base_idx.  Each bucket contains at most
   * one monotonic step of phi0(), so phi_val[base_idx + (u >= thr)] yields
   * the exact IEEE-754 bit pattern of phi0(xf) with zero branches and zero
   * FPU<->GPR round-trip on output. */
  uint32_t phi_lut[1280];
  uint32_t phi_val[256];

  int ncg, nvg;
  struct ldpc_cgroup *cg;
  struct ldpc_vgroup *vg;

  int *vperm; /* N: permuted variable index -> original variable index */
  int *gidx;  /* E: edge position in em[] for each variable's k-th edge */

  /* Reference graph copy for dec_type != 0 or degenerate graphs */
  int *cstart;
  int *vstart;
  int *vedge;

  /* 64-byte aligned workspace */
  void *raw_mem;
  struct ldpc_emsg *em;  /* E (or 1) */
  struct ldpc_vslot *vq; /* N (or 1) */
  float *cbuf;           /* maxdv (or 1), used only when var degree >= 14 */
};

static inline uint32_t f2u(float f) {
  uint32_t u;
  memcpy(&u, &f, sizeof(u));
  return u;
}

static inline uint32_t phi0_key_u32(uint32_t u) {
  int lz = __builtin_clz(u);
  return ((uint32_t)(31 - lz) << 6) + ((u << lz) >> 25) - 64u;
}

static float eval_phi0_at_u(uint32_t u) {
  /* For 1 <= u <= 655360 (< 2^20 < 2^24), (float)u and * 2^-16 are exact,
   * so phi0()'s (int32_t)(xf * 65536.0f) recovers exact integer u. */
  return phi0((float)u * (1.0f / 65536.0f));
}

static int build_phi0_tables(struct ldpc_scalar2 *s) {
  uint32_t nval = 0;
  for (int i = 0; i < 1280; i++) s->phi_lut[i] = 655361u << 8;
  memset(s->phi_val, 0, sizeof(s->phi_val));

  /* u = 1 .. 63: each integer maps to its own unique key < 384 */
  for (uint32_t u = 1; u < 64; u++) {
    uint32_t b = f2u(eval_phi0_at_u(u));
    if (nval == 0 || s->phi_val[nval - 1] != b) {
      if (nval >= 255) return -1;
      s->phi_val[nval++] = b;
    }
    s->phi_lut[phi0_key_u32(u)] = (655361u << 8) | (nval - 1u);
  }

  /* k = 384 .. 1231: contiguous integer intervals covering 64 .. 655359 */
  for (uint32_t k = 384; k <= 1231; k++) {
    uint32_t e = k >> 6;
    uint32_t m = k & 63u;
    uint32_t u_lo = (64u + m) << (e - 6u);
    uint32_t u_hi = ((65u + m) << (e - 6u)) - 1u;
    if (u_hi > 655359u) u_hi = 655359u;

    uint32_t b_lo = f2u(eval_phi0_at_u(u_lo));
    uint32_t b_hi = f2u(eval_phi0_at_u(u_hi));
    if (nval == 0 || s->phi_val[nval - 1] != b_lo) {
      if (nval >= 255) return -1;
      s->phi_val[nval++] = b_lo;
    }
    uint32_t idx = nval - 1u;
    if (b_lo == b_hi) {
      s->phi_lut[k] = (655361u << 8) | idx;
    } else {
      uint32_t lo = u_lo, hi = u_hi;
      while (hi - lo > 1u) {
        uint32_t mid = (lo + hi) >> 1;
        if (f2u(eval_phi0_at_u(mid)) == b_lo)
          lo = mid;
        else
          hi = mid;
      }
      if (nval >= 255) return -1;
      s->phi_val[nval++] = b_hi;
      s->phi_lut[k] = (hi << 8) | idx;
    }
  }

  /* k = 1232: u == 655360 (xf >= 10.0f -> 0.0f) */
  uint32_t b_top = f2u(eval_phi0_at_u(655360u));
  if (nval == 0 || s->phi_val[nval - 1] != b_top) {
    if (nval >= 255) return -1;
    s->phi_val[nval++] = b_top;
  }
  s->phi_lut[1232] = (655361u << 8) | (nval - 1u);
  return 0;
}

static inline uint32_t phi0_u1(const uint32_t *restrict phi_lut,
                               const uint32_t *restrict phi_val,
                               float xf, float scale) {
  int32_t x = (int32_t)(xf * scale);
  uint32_t u = (x < 1) ? 1u : ((x > 655360) ? 655360u : (uint32_t)x);
  int lz = __builtin_clz(u);
  uint32_t key = ((uint32_t)(31 - lz) << 6) + ((u << lz) >> 25) - 64u;
  uint32_t e = phi_lut[key];
  return phi_val[(e & 0xffu) + (uint32_t)(u >= (e >> 8))];
}

/* Software-pipelined dual lookup: overlaps FPU->int conversion, CLZ/bitfield
 * arithmetic, and both L1D table loads across two independent edges. */
static inline void phi0_u2(const uint32_t *restrict phi_lut,
                           const uint32_t *restrict phi_val,
                           float xfa, float xfb, float scale,
                           uint32_t sa, uint32_t sb,
                           uint32_t *outa, uint32_t *outb) {
  int32_t xa = (int32_t)(xfa * scale);
  int32_t xb = (int32_t)(xfb * scale);
  uint32_t ua = (xa < 1) ? 1u : ((xa > 655360) ? 655360u : (uint32_t)xa);
  uint32_t ub = (xb < 1) ? 1u : ((xb > 655360) ? 655360u : (uint32_t)xb);
  int lza = __builtin_clz(ua);
  int lzb = __builtin_clz(ub);
  uint32_t ka = ((uint32_t)(31 - lza) << 6) + ((ua << lza) >> 25) - 64u;
  uint32_t kb = ((uint32_t)(31 - lzb) << 6) + ((ub << lzb) >> 25) - 64u;
  uint32_t ea = phi_lut[ka];
  uint32_t eb = phi_lut[kb];
  *outa = phi_val[(ea & 0xffu) + (uint32_t)(ua >= (ea >> 8))] ^ sa;
  *outb = phi_val[(eb & 0xffu) + (uint32_t)(ub >= (eb >> 8))] ^ sb;
}

static size_t align_up64(size_t n) {
  return (n + 63u) & ~(size_t)63u;
}

void ldpc_scalar2_destroy(struct ldpc_scalar2 *s) {
  if (!s) return;
  ldpc_cw_destroy(s->cw);
  ldpc_cw_destroy(s->cw_nat);
  free(s->cg);
  free(s->vg);
  free(s->vperm);
  free(s->gidx);
  free(s->cstart);
  free(s->vstart);
  free(s->vedge);
  free(s->raw_mem);
  free(s);
}

struct ldpc_scalar2 *ldpc_scalar2_create(const struct ldpc_graph *g) {
  if (!g || g->N < 0 || g->M < 0 || g->E < 0) return NULL;

  struct ldpc_scalar2 *s = calloc(1, sizeof(*s));
  int *ccnt = NULL, *cnext = NULL, *cg_of_d = NULL;
  int *vcnt0 = NULL, *vcnt1 = NULL, *vnext0 = NULL, *vnext1 = NULL;
  int *vg_of_d0 = NULL, *vg_of_d1 = NULL;
  int *cpos = NULL;
  if (!s) return NULL;

  s->N = g->N;
  s->M = g->M;
  s->K = g->N - g->M;
  s->E = g->E;
  s->scale65536 = 65536.0f;

  if (build_phi0_tables(s) != 0) goto fail;

  /* Copy reference arrays for dec_type != 0 fallback */
  s->cstart = malloc(sizeof(int) * ((size_t)g->M + 1u));
  s->vstart = malloc(sizeof(int) * ((size_t)g->N + 1u));
  s->vedge = malloc(sizeof(int) * ((size_t)(g->E > 0 ? g->E : 1)));
  if (!s->cstart || !s->vstart || !s->vedge) goto fail;
  memcpy(s->cstart, g->cstart, sizeof(int) * ((size_t)g->M + 1u));
  memcpy(s->vstart, g->vstart, sizeof(int) * ((size_t)g->N + 1u));
  if (g->E > 0) memcpy(s->vedge, g->vedge, sizeof(int) * (size_t)g->E);

  int maxc = 0, maxv = 0;
  int bad_graph = (g->cstart[0] != 0 || g->cstart[g->M] != g->E || g->vstart[0] != 0);
  for (int j = 0; j < g->M; j++) {
    int d = g->cstart[j + 1] - g->cstart[j];
    if (d < 1) bad_graph = 1;
    if (d > maxc) maxc = d;
  }
  for (int i = 0; i < g->N; i++) {
    int d = g->vstart[i + 1] - g->vstart[i];
    if (d < 0) goto fail;
    if (d > maxv) maxv = d;
    for (int k = g->vstart[i]; k < g->vstart[i + 1]; k++) {
      if (g->vedge[k] < 0 || g->vedge[k] >= g->E) goto fail;
    }
  }
  s->maxdv = maxv;

  size_t sz_em = align_up64(sizeof(struct ldpc_emsg) * (size_t)(g->E > 0 ? g->E : 1));
  size_t sz_vq = align_up64(sizeof(struct ldpc_vslot) * (size_t)(g->N > 0 ? g->N : 1));
  size_t sz_cb = align_up64(sizeof(float) * (size_t)(maxv > 0 ? maxv : 1));
  size_t total = sz_em + sz_vq + sz_cb;
  s->raw_mem = malloc(total + 64u);
  if (!s->raw_mem) goto fail;
  uintptr_t base = ((uintptr_t)s->raw_mem + 63u) & ~(uintptr_t)63u;
  memset((void *)base, 0, total);
  s->em = (struct ldpc_emsg *)base;
  s->vq = (struct ldpc_vslot *)(base + sz_em);
  s->cbuf = (float *)(base + sz_em + sz_vq);

  s->cw_nat = ldpc_cw_create(g, NULL, 0);
  if (!s->cw_nat) goto fail;
  if (bad_graph) {
    s->use_ref = 1;
    return s;
  }

  ccnt = calloc((size_t)maxc + 1u, sizeof(int));
  cnext = calloc((size_t)maxc + 1u, sizeof(int));
  cg_of_d = calloc((size_t)maxc + 1u, sizeof(int));
  vcnt0 = calloc((size_t)maxv + 1u, sizeof(int));
  vcnt1 = calloc((size_t)maxv + 1u, sizeof(int));
  vnext0 = calloc((size_t)maxv + 1u, sizeof(int));
  vnext1 = calloc((size_t)maxv + 1u, sizeof(int));
  vg_of_d0 = calloc((size_t)maxv + 1u, sizeof(int));
  vg_of_d1 = calloc((size_t)maxv + 1u, sizeof(int));
  cpos = malloc(sizeof(int) * (size_t)(g->E > 0 ? g->E : 1));
  if (!ccnt || !cnext || !cg_of_d || !vcnt0 || !vcnt1 || !vnext0 || !vnext1 ||
      !vg_of_d0 || !vg_of_d1 || !cpos)
    goto fail;

  for (int j = 0; j < g->M; j++) ccnt[g->cstart[j + 1] - g->cstart[j]]++;
  for (int i = 0; i < g->N; i++) {
    int d = g->vstart[i + 1] - g->vstart[i];
    if (i < s->K)
      vcnt1[d]++;
    else
      vcnt0[d]++;
  }

  int ncg = 0;
  for (int d = 1; d <= maxc; d++) ncg += (ccnt[d] > 0);
  s->ncg = ncg;
  s->cg = calloc((size_t)(ncg > 0 ? ncg : 1), sizeof(*s->cg));
  if (!s->cg) goto fail;

  int gi = 0, pos = 0;
  for (int d = 1; d <= maxc; d++) {
    if (!ccnt[d]) continue;
    cg_of_d[d] = gi;
    s->cg[gi].deg = d;
    s->cg[gi].count = ccnt[d];
    s->cg[gi].pos = pos;
    pos += ccnt[d] * d;
    gi++;
  }

  for (int j = 0; j < g->M; j++) {
    int d = g->cstart[j + 1] - g->cstart[j];
    struct ldpc_cgroup *gr = &s->cg[cg_of_d[d]];
    int n = cnext[d]++;
    int p = gr->pos + n * d;
    for (int t = 0; t < d; t++) cpos[g->cstart[j] + t] = p + t;
  }

  int nvg = 0;
  for (int d = 0; d <= maxv; d++) {
    nvg += (vcnt1[d] > 0);
    nvg += (vcnt0[d] > 0);
  }
  s->nvg = nvg;
  s->vg = calloc((size_t)(nvg > 0 ? nvg : 1), sizeof(*s->vg));
  s->vperm = malloc(sizeof(int) * (size_t)(g->N > 0 ? g->N : 1));
  s->gidx = malloc(sizeof(int) * (size_t)(g->E > 0 ? g->E : 1));
  if (!s->vg || !s->vperm || !s->gidx) goto fail;

  gi = 0;
  int qb = 0, ib = 0;
  /* Data variables first (is_data = 1), then parity variables (is_data = 0) */
  for (int is_data = 1; is_data >= 0; is_data--) {
    const int *vcnt = is_data ? vcnt1 : vcnt0;
    int *vg_of_d = is_data ? vg_of_d1 : vg_of_d0;
    for (int d = 0; d <= maxv; d++) {
      if (!vcnt[d]) continue;
      vg_of_d[d] = gi;
      s->vg[gi].deg = d;
      s->vg[gi].is_data = is_data;
      s->vg[gi].count = vcnt[d];
      s->vg[gi].qbase = qb;
      s->vg[gi].ibase = ib;
      qb += vcnt[d];
      ib += vcnt[d] * d;
      gi++;
    }
  }

  for (int i = 0; i < g->N; i++) {
    int d = g->vstart[i + 1] - g->vstart[i];
    int is_data = (i < s->K);
    int gidx_group = is_data ? vg_of_d1[d] : vg_of_d0[d];
    int n = is_data ? vnext1[d]++ : vnext0[d]++;
    struct ldpc_vgroup *gr = &s->vg[gidx_group];
    s->vperm[gr->qbase + n] = i;
    int *dst = s->gidx + gr->ibase + n * d;
    const int *src = g->vedge + g->vstart[i];
    for (int k = 0; k < d; k++) dst[k] = cpos[src[k]];
  }

  free(ccnt);
  free(cnext);
  free(cg_of_d);
  free(vcnt0);
  free(vcnt1);
  free(vnext0);
  free(vnext1);
  free(vg_of_d0);
  free(vg_of_d1);
  free(cpos);
  s->cw = ldpc_cw_create(g, s->vperm, g->N);
  if (!s->cw) {
    ldpc_scalar2_destroy(s);
    return NULL;
  }
  return s;

fail:
  free(ccnt);
  free(cnext);
  free(cg_of_d);
  free(vcnt0);
  free(vcnt1);
  free(vnext0);
  free(vnext1);
  free(vg_of_d0);
  free(vg_of_d1);
  free(cpos);
  ldpc_scalar2_destroy(s);
  return NULL;
}

/* Exact reference fallback for dec_type != 0 or degenerate check graphs */
static int decode_ref_fallback(struct ldpc_scalar2 *f, const struct LDPC *ldpc,
                               uint8_t out_char[], const float input[],
                               int *parityCheckCount, float *posterior) {
  const int N = f->N, M = f->M, K = N - M, E = f->E;
  const int max_iter = ldpc->max_iter, dec_type = ldpc->dec_type;
  const int early_stop = ldpc->early_stop && ldpc->early_stop_code;
  const int *cstart = f->cstart, *vstart = f->vstart, *vedge = f->vedge;

  float *vmsg = malloc(sizeof(float) * (size_t)(E > 0 ? E : 1));
  float *cmsg = calloc((size_t)(E > 0 ? E : 1), sizeof(float));
  uint8_t *vsign = calloc((size_t)(E > 0 ? E : 1), 1u);
  if (!vmsg || !cmsg || !vsign) {
    free(vmsg);
    free(cmsg);
    free(vsign);
    return 0;
  }

  int stall_min = 0, stall_iters = 0;
  float stall_frac = 0.0f;
  if (early_stop) ldpc_simd_stall_params(&stall_min, &stall_iters, &stall_frac);

  int best_ssum = -1, best_iter = 0;
  int result = max_iter;

  for (int i = 0; i < N; i++) {
    float m = (dec_type == 1) ? (float)fabs(input[i]) : phi0(fabs(input[i]));
    uint8_t sg = input[i] < 0;
    for (int k = vstart[i]; k < vstart[i + 1]; k++) {
      vmsg[vedge[k]] = m;
      vsign[vedge[k]] = sg;
    }
  }
  memset(out_char, 0, (size_t)N);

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
      for (int k = s; k < e; k++) {
        const int ed = vedge[k];
        float temp_sum = Qi - cmsg[ed];
        vmsg[ed] = phi0(fabs(temp_sum));
        vsign[ed] = temp_sum > 0 ? 0 : 1;
      }
    }

    int bitErrors = 0;
    for (int i = 0; i < K; i++) {
      if (out_char[i]) {
        bitErrors = 1;
        break;
      }
    }
    if (bitErrors == 0) {
      result = iter + 1;
      break;
    }

    *parityCheckCount = ssum;
    if (ssum == M) {
      result = iter + 1;
      break;
    }
    if (ldpc_cw_bits(f->cw_nat, out_char)) { /* the stock decoder's second stop */
      *parityCheckCount = M;
      result = iter + 1;
      break;
    }

    if (early_stop) {
      if (ssum > best_ssum) {
        best_ssum = ssum;
        best_iter = iter;
      }
      if (iter + 1 >= stall_min && iter - best_iter >= stall_iters &&
          (float)best_ssum < stall_frac * (float)M) {
        result = iter + 1;
        break;
      }
    }
  }

  free(vmsg);
  free(cmsg);
  free(vsign);
  return result;
}

/* Specialized check-node helpers:
 * Pack all edge signs into a single uint32_t `signs` (1 GPR instead of D GPRs,
 * preventing stack spills on 32-bit ARMv6), accumulate `sum` strictly
 * left-to-right in FP registers without reloading vm[], and issue paired
 * branchless LUT lookups. */
#define CLD0()                                \
  float m0 = fabsf(ep[0].vm.f);               \
  uint32_t b0 = ep[0].vm.u;                   \
  float sum = m0;                             \
  uint32_t sg = b0;                           \
  uint32_t signs = b0 >> 31

#define CLD(T)                                \
  float m##T = fabsf(ep[T].vm.f);             \
  uint32_t b##T = ep[T].vm.u;                 \
  sum += m##T;                                \
  sg ^= b##T;                                 \
  signs |= (b##T >> 31) << (T)

#define CST_PAIR(A, B)                                                   \
  do {                                                                   \
    uint32_t s##A = ((signs << (31 - (A))) ^ sg) & 0x80000000u;          \
    uint32_t s##B = ((signs << (31 - (B))) ^ sg) & 0x80000000u;          \
    phi0_u2(phi_lut, phi_val, sum - m##A, sum - m##B, scale, s##A, s##B, \
            &ep[A].cm.u, &ep[B].cm.u);                                   \
  } while (0)

#define CST_ONE(A)                                                       \
  do {                                                                   \
    uint32_t s##A = ((signs << (31 - (A))) ^ sg) & 0x80000000u;          \
    ep[A].cm.u = phi0_u1(phi_lut, phi_val, sum - m##A, scale) ^ s##A;    \
  } while (0)

static int run_checks(struct ldpc_emsg *restrict em,
                      const struct ldpc_cgroup *restrict cg, int ncg,
                      const uint32_t *restrict phi_lut,
                      const uint32_t *restrict phi_val, float scale) {
  int ssum = 0;
  for (int gi = 0; gi < ncg; gi++) {
    const int d = cg[gi].deg;
    const int cnt = cg[gi].count;
    struct ldpc_emsg *ep = em + cg[gi].pos;

    switch (d) {
      case 3:
        for (int n = 0; n < cnt; n++, ep += 3) {
          CLD0(); CLD(1); CLD(2);
          ssum += (int)(~sg >> 31);
          CST_PAIR(0, 1); CST_ONE(2);
        }
        break;
      case 4:
        for (int n = 0; n < cnt; n++, ep += 4) {
          CLD0(); CLD(1); CLD(2); CLD(3);
          ssum += (int)(~sg >> 31);
          CST_PAIR(0, 1); CST_PAIR(2, 3);
        }
        break;
      case 5:
        for (int n = 0; n < cnt; n++, ep += 5) {
          CLD0(); CLD(1); CLD(2); CLD(3); CLD(4);
          ssum += (int)(~sg >> 31);
          CST_PAIR(0, 1); CST_PAIR(2, 3); CST_ONE(4);
        }
        break;
      case 6:
        for (int n = 0; n < cnt; n++, ep += 6) {
          CLD0(); CLD(1); CLD(2); CLD(3); CLD(4); CLD(5);
          ssum += (int)(~sg >> 31);
          CST_PAIR(0, 1); CST_PAIR(2, 3); CST_PAIR(4, 5);
        }
        break;
      case 7:
        for (int n = 0; n < cnt; n++, ep += 7) {
          CLD0(); CLD(1); CLD(2); CLD(3); CLD(4); CLD(5); CLD(6);
          ssum += (int)(~sg >> 31);
          CST_PAIR(0, 1); CST_PAIR(2, 3); CST_PAIR(4, 5); CST_ONE(6);
        }
        break;
      case 8:
        for (int n = 0; n < cnt; n++, ep += 8) {
          CLD0(); CLD(1); CLD(2); CLD(3); CLD(4); CLD(5); CLD(6); CLD(7);
          ssum += (int)(~sg >> 31);
          CST_PAIR(0, 1); CST_PAIR(2, 3); CST_PAIR(4, 5); CST_PAIR(6, 7);
        }
        break;
      case 9:
        for (int n = 0; n < cnt; n++, ep += 9) {
          CLD0(); CLD(1); CLD(2); CLD(3); CLD(4); CLD(5); CLD(6); CLD(7); CLD(8);
          ssum += (int)(~sg >> 31);
          CST_PAIR(0, 1); CST_PAIR(2, 3); CST_PAIR(4, 5); CST_PAIR(6, 7); CST_ONE(8);
        }
        break;
      case 10:
        for (int n = 0; n < cnt; n++, ep += 10) {
          CLD0(); CLD(1); CLD(2); CLD(3); CLD(4); CLD(5); CLD(6); CLD(7); CLD(8); CLD(9);
          ssum += (int)(~sg >> 31);
          CST_PAIR(0, 1); CST_PAIR(2, 3); CST_PAIR(4, 5); CST_PAIR(6, 7); CST_PAIR(8, 9);
        }
        break;
      case 11:
        for (int n = 0; n < cnt; n++, ep += 11) {
          CLD0(); CLD(1); CLD(2); CLD(3); CLD(4); CLD(5); CLD(6); CLD(7); CLD(8); CLD(9); CLD(10);
          ssum += (int)(~sg >> 31);
          CST_PAIR(0, 1); CST_PAIR(2, 3); CST_PAIR(4, 5); CST_PAIR(6, 7); CST_PAIR(8, 9); CST_ONE(10);
        }
        break;
      case 12:
        for (int n = 0; n < cnt; n++, ep += 12) {
          CLD0(); CLD(1); CLD(2); CLD(3); CLD(4); CLD(5); CLD(6); CLD(7); CLD(8); CLD(9); CLD(10); CLD(11);
          ssum += (int)(~sg >> 31);
          CST_PAIR(0, 1); CST_PAIR(2, 3); CST_PAIR(4, 5); CST_PAIR(6, 7); CST_PAIR(8, 9); CST_PAIR(10, 11);
        }
        break;
      default:
        for (int n = 0; n < cnt; n++, ep += d) {
          uint32_t sg = ep[0].vm.u;
          float sum = fabsf(ep[0].vm.f);
          for (int t = 1; t < d; t++) {
            sum += fabsf(ep[t].vm.f);
            sg ^= ep[t].vm.u;
          }
          ssum += (int)(~sg >> 31);
          int t = 0;
          for (; t + 1 < d; t += 2) {
            float ma = fabsf(ep[t].vm.f);
            float mb = fabsf(ep[t + 1].vm.f);
            uint32_t sa = (sg ^ ep[t].vm.u) & 0x80000000u;
            uint32_t sb = (sg ^ ep[t + 1].vm.u) & 0x80000000u;
            phi0_u2(phi_lut, phi_val, sum - ma, sum - mb, scale, sa, sb,
                    &ep[t].cm.u, &ep[t + 1].cm.u);
          }
          if (t < d) {
            float ma = fabsf(ep[t].vm.f);
            uint32_t sa = (sg ^ ep[t].vm.u) & 0x80000000u;
            ep[t].cm.u = phi0_u1(phi_lut, phi_val, sum - ma, scale) ^ sa;
          }
        }
        break;
    }
  }
  return ssum;
}

#define VSIGN_NGT0(x) ((x) > 0.0f ? 0u : 0x80000000u)

#define VLD(K) float c##K = em[ix[K]].cm.f
#define VADD(K) Q += c##K
#define VST_PAIR(A, B)                                                        \
  do {                                                                        \
    float t##A = Q - c##A;                                                    \
    float t##B = Q - c##B;                                                    \
    phi0_u2(phi_lut, phi_val, fabsf(t##A), fabsf(t##B), scale,                \
            VSIGN_NGT0(t##A), VSIGN_NGT0(t##B),                               \
            &em[ix[A]].vm.u, &em[ix[B]].vm.u);                                \
  } while (0)

#define VST_ONE(A)                                                            \
  do {                                                                        \
    float t##A = Q - c##A;                                                    \
    em[ix[A]].vm.u = phi0_u1(phi_lut, phi_val, fabsf(t##A), scale) ^          \
                     VSIGN_NGT0(t##A);                                        \
  } while (0)

static int run_vars(struct ldpc_emsg *restrict em,
                    struct ldpc_vslot *restrict vq,
                    const int *restrict gidx,
                    float *restrict cbuf,
                    const struct ldpc_vgroup *restrict vg, int nvg,
                    const uint32_t *restrict phi_lut,
                    const uint32_t *restrict phi_val, float scale) {
  int bitErrors = 0;

  for (int gi = 0; gi < nvg; gi++) {
    const int d = vg[gi].deg;
    const int is_data = vg[gi].is_data;
    const int cnt = vg[gi].count;
    struct ldpc_vslot *vqp = vq + vg[gi].qbase;
    const int *ix = gidx + vg[gi].ibase;

    switch (d) {
      case 0:
        if (is_data) {
          for (int n = 0; n < cnt; n++) {
            float Q = vqp[n].inp;
            vqp[n].post = Q;
            bitErrors |= (Q < 0.0f);
          }
        } else {
          for (int n = 0; n < cnt; n++) vqp[n].post = vqp[n].inp;
        }
        break;

      case 1: {
        int n = 0;
        for (; n + 1 < cnt; n += 2, vqp += 2, ix += 2) {
          struct ldpc_emsg *eA0 = em + ix[0];
          struct ldpc_emsg *eB0 = em + ix[1];
          float cA0 = eA0->cm.f;
          float cB0 = eB0->cm.f;
          float QA = vqp[0].inp + cA0;
          float QB = vqp[1].inp + cB0;
          vqp[0].post = QA;
          vqp[1].post = QB;
          if (is_data) bitErrors |= (QA < 0.0f) | (QB < 0.0f);
          float tA0 = QA - cA0;
          float tB0 = QB - cB0;
          phi0_u2(phi_lut, phi_val, fabsf(tA0), fabsf(tB0), scale,
                  VSIGN_NGT0(tA0), VSIGN_NGT0(tB0), &eA0->vm.u, &eB0->vm.u);
        }
        if (n < cnt) {
          struct ldpc_emsg *e0 = em + ix[0];
          float c0 = e0->cm.f;
          float Q = vqp[0].inp + c0;
          vqp[0].post = Q;
          if (is_data) bitErrors |= (Q < 0.0f);
          float t0 = Q - c0;
          e0->vm.u = phi0_u1(phi_lut, phi_val, fabsf(t0), scale) ^ VSIGN_NGT0(t0);
        }
        break;
      }

      case 2: {
        /* 2-node unrolling overlaps 4 cm gathers before QA/QB dependency chains */
        int n = 0;
        for (; n + 1 < cnt; n += 2, vqp += 2, ix += 4) {
          struct ldpc_emsg *eA0 = em + ix[0], *eA1 = em + ix[1];
          struct ldpc_emsg *eB0 = em + ix[2], *eB1 = em + ix[3];
          float cA0 = eA0->cm.f, cA1 = eA1->cm.f;
          float cB0 = eB0->cm.f, cB1 = eB1->cm.f;
          float QA = vqp[0].inp + cA0 + cA1;
          float QB = vqp[1].inp + cB0 + cB1;
          vqp[0].post = QA;
          vqp[1].post = QB;
          if (is_data) bitErrors |= (QA < 0.0f) | (QB < 0.0f);
          float tA0 = QA - cA0, tA1 = QA - cA1;
          float tB0 = QB - cB0, tB1 = QB - cB1;
          phi0_u2(phi_lut, phi_val, fabsf(tA0), fabsf(tA1), scale,
                  VSIGN_NGT0(tA0), VSIGN_NGT0(tA1), &eA0->vm.u, &eA1->vm.u);
          phi0_u2(phi_lut, phi_val, fabsf(tB0), fabsf(tB1), scale,
                  VSIGN_NGT0(tB0), VSIGN_NGT0(tB1), &eB0->vm.u, &eB1->vm.u);
        }
        if (n < cnt) {
          struct ldpc_emsg *e0 = em + ix[0], *e1 = em + ix[1];
          float c0 = e0->cm.f, c1 = e1->cm.f;
          float Q = vqp[0].inp + c0 + c1;
          vqp[0].post = Q;
          if (is_data) bitErrors |= (Q < 0.0f);
          float t0 = Q - c0, t1 = Q - c1;
          phi0_u2(phi_lut, phi_val, fabsf(t0), fabsf(t1), scale,
                  VSIGN_NGT0(t0), VSIGN_NGT0(t1), &e0->vm.u, &e1->vm.u);
        }
        break;
      }

      case 3: {
        /* 2-node unrolling turns two odd-degree (3) nodes into 3 full LUT pairs */
        int n = 0;
        for (; n + 1 < cnt; n += 2, vqp += 2, ix += 6) {
          struct ldpc_emsg *eA0 = em + ix[0], *eA1 = em + ix[1], *eA2 = em + ix[2];
          struct ldpc_emsg *eB0 = em + ix[3], *eB1 = em + ix[4], *eB2 = em + ix[5];
          float cA0 = eA0->cm.f, cA1 = eA1->cm.f, cA2 = eA2->cm.f;
          float cB0 = eB0->cm.f, cB1 = eB1->cm.f, cB2 = eB2->cm.f;
          float QA = vqp[0].inp + cA0 + cA1 + cA2;
          float QB = vqp[1].inp + cB0 + cB1 + cB2;
          vqp[0].post = QA;
          vqp[1].post = QB;
          if (is_data) bitErrors |= (QA < 0.0f) | (QB < 0.0f);
          float tA0 = QA - cA0, tA1 = QA - cA1, tA2 = QA - cA2;
          float tB0 = QB - cB0, tB1 = QB - cB1, tB2 = QB - cB2;
          phi0_u2(phi_lut, phi_val, fabsf(tA0), fabsf(tA1), scale,
                  VSIGN_NGT0(tA0), VSIGN_NGT0(tA1), &eA0->vm.u, &eA1->vm.u);
          phi0_u2(phi_lut, phi_val, fabsf(tA2), fabsf(tB0), scale,
                  VSIGN_NGT0(tA2), VSIGN_NGT0(tB0), &eA2->vm.u, &eB0->vm.u);
          phi0_u2(phi_lut, phi_val, fabsf(tB1), fabsf(tB2), scale,
                  VSIGN_NGT0(tB1), VSIGN_NGT0(tB2), &eB1->vm.u, &eB2->vm.u);
        }
        if (n < cnt) {
          VLD(0); VLD(1); VLD(2);
          float Q = vqp[0].inp;
          VADD(0); VADD(1); VADD(2);
          vqp[0].post = Q;
          if (is_data) bitErrors |= (Q < 0.0f);
          VST_PAIR(0, 1); VST_ONE(2);
        }
        break;
      }

      case 4:
        for (int n = 0; n < cnt; n++, vqp++, ix += 4) {
          VLD(0); VLD(1); VLD(2); VLD(3);
          float Q = vqp[0].inp;
          VADD(0); VADD(1); VADD(2); VADD(3);
          vqp[0].post = Q;
          if (is_data) bitErrors |= (Q < 0.0f);
          VST_PAIR(0, 1); VST_PAIR(2, 3);
        }
        break;

      case 5:
        for (int n = 0; n < cnt; n++, vqp++, ix += 5) {
          VLD(0); VLD(1); VLD(2); VLD(3); VLD(4);
          float Q = vqp[0].inp;
          VADD(0); VADD(1); VADD(2); VADD(3); VADD(4);
          vqp[0].post = Q;
          if (is_data) bitErrors |= (Q < 0.0f);
          VST_PAIR(0, 1); VST_PAIR(2, 3); VST_ONE(4);
        }
        break;

      case 6:
        for (int n = 0; n < cnt; n++, vqp++, ix += 6) {
          VLD(0); VLD(1); VLD(2); VLD(3); VLD(4); VLD(5);
          float Q = vqp[0].inp;
          VADD(0); VADD(1); VADD(2); VADD(3); VADD(4); VADD(5);
          vqp[0].post = Q;
          if (is_data) bitErrors |= (Q < 0.0f);
          VST_PAIR(0, 1); VST_PAIR(2, 3); VST_PAIR(4, 5);
        }
        break;

      case 7:
        for (int n = 0; n < cnt; n++, vqp++, ix += 7) {
          VLD(0); VLD(1); VLD(2); VLD(3); VLD(4); VLD(5); VLD(6);
          float Q = vqp[0].inp;
          VADD(0); VADD(1); VADD(2); VADD(3); VADD(4); VADD(5); VADD(6);
          vqp[0].post = Q;
          if (is_data) bitErrors |= (Q < 0.0f);
          VST_PAIR(0, 1); VST_PAIR(2, 3); VST_PAIR(4, 5); VST_ONE(6);
        }
        break;

      case 8:
        for (int n = 0; n < cnt; n++, vqp++, ix += 8) {
          VLD(0); VLD(1); VLD(2); VLD(3); VLD(4); VLD(5); VLD(6); VLD(7);
          float Q = vqp[0].inp;
          VADD(0); VADD(1); VADD(2); VADD(3); VADD(4); VADD(5); VADD(6); VADD(7);
          vqp[0].post = Q;
          if (is_data) bitErrors |= (Q < 0.0f);
          VST_PAIR(0, 1); VST_PAIR(2, 3); VST_PAIR(4, 5); VST_PAIR(6, 7);
        }
        break;

      case 12:
        for (int n = 0; n < cnt; n++, vqp++, ix += 12) {
          VLD(0); VLD(1); VLD(2); VLD(3); VLD(4); VLD(5);
          VLD(6); VLD(7); VLD(8); VLD(9); VLD(10); VLD(11);
          float Q = vqp[0].inp;
          VADD(0); VADD(1); VADD(2); VADD(3); VADD(4); VADD(5);
          VADD(6); VADD(7); VADD(8); VADD(9); VADD(10); VADD(11);
          vqp[0].post = Q;
          if (is_data) bitErrors |= (Q < 0.0f);
          VST_PAIR(0, 1); VST_PAIR(2, 3); VST_PAIR(4, 5);
          VST_PAIR(6, 7); VST_PAIR(8, 9); VST_PAIR(10, 11);
        }
        break;

      default:
        for (int n = 0; n < cnt; n++, vqp++, ix += d) {
          float Q = vqp[0].inp;
          for (int k = 0; k < d; k++) {
            float ck = em[ix[k]].cm.f;
            cbuf[k] = ck;
            Q += ck;
          }
          vqp[0].post = Q;
          if (is_data) bitErrors |= (Q < 0.0f);
          int k = 0;
          for (; k + 1 < d; k += 2) {
            float ta = Q - cbuf[k];
            float tb = Q - cbuf[k + 1];
            phi0_u2(phi_lut, phi_val, fabsf(ta), fabsf(tb), scale,
                    VSIGN_NGT0(ta), VSIGN_NGT0(tb),
                    &em[ix[k]].vm.u, &em[ix[k + 1]].vm.u);
          }
          if (k < d) {
            float ta = Q - cbuf[k];
            em[ix[k]].vm.u = phi0_u1(phi_lut, phi_val, fabsf(ta), scale) ^
                             VSIGN_NGT0(ta);
          }
        }
        break;
    }
  }
  return bitErrors;
}

int ldpc_scalar2_decode(struct ldpc_scalar2 *s, const struct LDPC *ldpc, uint8_t out_char[],
                        const float input[], int *parityCheckCount, float *posterior) {
  if (s->use_ref || ldpc->dec_type != 0)
    return decode_ref_fallback(s, ldpc, out_char, input, parityCheckCount, posterior);

  const int N = s->N, M = s->M;
  const int max_iter = ldpc->max_iter;
  const int early_stop = ldpc->early_stop && ldpc->early_stop_code;
  struct ldpc_emsg *restrict em = s->em;
  struct ldpc_vslot *restrict vq = s->vq;
  const int *restrict gidx = s->gidx;
  const int *restrict vperm = s->vperm;
  const uint32_t *restrict phi_lut = s->phi_lut;
  const uint32_t *restrict phi_val = s->phi_val;
  const float scale = s->scale65536;

  int stall_min = 0, stall_iters = 0;
  float stall_frac = 0.0f;
  if (early_stop) ldpc_simd_stall_params(&stall_min, &stall_iters, &stall_frac);

  /* Initialize inputs and variable-to-check messages in permuted group order */
  int edge_cur = 0;
  for (int p = 0; p < N; p++) {
    int i = vperm[p];
    float x = input[i];
    vq[p].inp = x;
    uint32_t msg = phi0_u1(phi_lut, phi_val, fabsf(x), scale) ^
                   (x < 0.0f ? 0x80000000u : 0u);
    int deg = s->vstart[i + 1] - s->vstart[i];
    for (int k = 0; k < deg; k++) em[gidx[edge_cur + k]].vm.u = msg;
    edge_cur += deg;
  }
  memset(out_char, 0, (size_t)N);

  int best_ssum = -1, best_iter = 0;
  int result = max_iter;
  int ran = 0;

  for (int iter = 0; iter < max_iter; iter++) {
    ran = 1;
    int ssum = run_checks(em, s->cg, s->ncg, phi_lut, phi_val, scale);
    int bitErrors = run_vars(em, vq, gidx, s->cbuf, s->vg, s->nvg,
                             phi_lut, phi_val, scale);

    if (bitErrors == 0) {
      result = iter + 1;
      break;
    }

    *parityCheckCount = ssum;
    if (ssum == M) {
      result = iter + 1;
      break;
    }
    /* the stock decoder's second stop: the decisions are a codeword */
    if (ldpc_cw_q(s->cw, &vq[0].post, sizeof(vq[0]))) {
      *parityCheckCount = M;
      result = iter + 1;
      break;
    }

    if (early_stop) {
      if (ssum > best_ssum) {
        best_ssum = ssum;
        best_iter = iter;
      }
      if (iter + 1 >= stall_min && iter - best_iter >= stall_iters &&
          (float)best_ssum < stall_frac * (float)M) {
        result = iter + 1;
        break;
      }
    }
  }

  if (ran) {
    if (posterior) {
      for (int p = 0; p < N; p++) {
        int i = vperm[p];
        float Q = vq[p].post;
        out_char[i] = Q < 0.0f;
        posterior[i] = Q;
      }
    } else {
      for (int p = 0; p < N; p++) {
        int i = vperm[p];
        out_char[i] = vq[p].post < 0.0f;
      }
    }
  }
  return result;
}
