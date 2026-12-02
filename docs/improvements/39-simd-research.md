<!-- External report written by DeepSeek (deepseek-v4.1-flash via OpenRouter) on 2026-12-02 from ldpc_flat.c and phi0.c; reviewed but NOT verified by measurement. Estimates in it are the model's, not this programme's. -->
# Engineering report: speeding up `ldpc_flat.c` on ARM/x86/Apple

## Summary

The hot work is the two flooding-schedule passes:

1. **Check-node update** over `j=0..M-1`: sum `vmsg`, XOR signs, then compute `cmsg[t] = ±phi0(phi_sum - vmsg[t])`.
2. **Variable-node update** over `i=0..N-1`: sum `cmsg`, make hard decision, then compute `vmsg[ed] = phi0(fabs(Qi - cmsg[ed]))` and sign.

The inner loops over a node’s edges are short and data-dependent. The practical SIMD strategy is **not** to vectorize one check/variable internally, but to **group nodes of equal degree and vectorize across independent nodes**. For NEON that means 4 check/variable nodes per vector on A53; for AVX2, 8; AVX-512, 16.

`phi0()` is the awkward part: it is a piecewise-constant table lookup. NEON has no general gather. Exact bit-identical vectorization of `phi0()` is possible only with vector index computation plus scalar loads, or with a carefully split `vqtbl` scheme; approximate/float/min-sum alternatives are faster but change decoder results.

My honest estimate, without profiling this exact frame: exact float NEON across nodes gives roughly **1.3–2.2× overall** on Cortex-A53, possibly **1.5–2.5×** if `phi0` is converted to a branchless scalar LUT and the vector arithmetic is clean. Fixed-point/min-sum or a layered schedule can give more, but changes results. Profile first: the cost split between check update, variable update, and `phi0` determines the real ceiling.

---

## 0. Profile before choosing the final path

I have not profiled this exact failing frame. Before large changes, instrument:

- check-update time,
- variable-update time,
- `phi0()` time / call count,
- early-stop iteration count,
- cache misses and branch misses on the Pi.

On A53, branches in `phi0()` and scalar loads can dominate. Replacing the nested `switch` with a generated flat LUT and a branchless fixed-point index may be a useful scalar win even before SIMD.

Keep the scalar path as the reference and as the fallback for small codes or unsupported CPUs.

---

## 1. NEON on Cortex-A53: aarch64 and armhf

### 1.1 What to vectorize

Vectorize **across nodes**, not within a node:

- **Check update:** group checks by degree `d`. Process 4 checks of the same degree per NEON vector. For each edge position `t=0..d-1`, load 4 `vmsg` values, add them lane-wise, XOR 4 sign bits lane-wise. Then for each `t`, subtract the `t`-th `vmsg` vector from the accumulated sum, apply `phi0` lane-wise, apply sign, store 4 `cmsg` values.
- **Variable update:** group variables by degree `e`. Process 4 variables of the same degree per vector. Accumulate `Qi = input[i] + sum_k cmsg[...]` lane-wise in the original `k` order. Then for each `k`, compute `temp = Qi - cmsg_k`, `phi0(fabs(temp))`, sign, store `vmsg`.

Do **not** use a horizontal NEON reduction for `phi_sum` or `Qi` if you claim bit identity: that reassociates the sum. Keep the loop over `t`/`k` sequential and use `vaddq_f32` across lanes. Each lane then performs exactly the same addition order as the scalar code.

### 1.2 Data layout

The current edge-order arrays are good for the scalar code but bad for NEON: check edges are contiguous per check, variable edges are gathered through `vedge[]`. NEON has no gather. Use degree buckets and SoA.

For check degree buckets:

```c
struct check_bucket {
    int degree;       // d
    int n;            // number of checks, padded to multiple of SIMD width
    int stride;       // >= n, padded/aligned
    float   *vmsg;    // [d][stride], lane = check
    int32_t *vsign;   // [d][stride], 0/1; int32_t is easier for NEON
    float   *cmsg;    // [d][stride]
};
```

For variable degree buckets:

```c
struct variable_bucket {
    int degree;       // e
    int n;
    int stride;
    float   *input;   // [stride]
    float   *cmsg;    // [e][stride], lane = variable
    float   *vmsg;    // [e][stride]
    int32_t *vsign;   // [e][stride]
    uint8_t *out;     // [stride]
    float   *post;    // optional [stride]
};
```

The original `cstart[]`, `vstart[]`, `vedge[]` can remain for the scalar fallback and for building the buckets once in `ldpc_flat_new()`.

Because check update naturally produces `cmsg` in check-bucket order, while variable update naturally consumes `cmsg` in variable-bucket order, you have two practical choices:

1. **Maintain two copies** of `vmsg`/`cmsg`: one check-ordered, one variable-ordered. After each half-iteration, do a permutation pass over all `E` edges. This pass is scalar but simple: `cmsg_var[var_slot[e]] = cmsg_chk[chk_slot[e]]`. For `E` up to a few hundred thousand and 100 iterations, this is noticeable but probably not dominant compared with `phi0`.
2. **Use edge order everywhere and do gathers/scatters with scalar loads/stores.** Simpler, but the 4 scalar loads/stores per vector will eat much of the SIMD gain.

I would try option 1 first for the 16200-bit code. For very small codes, bucket sizes may be too small; fall back to scalar or 2-wide code.

Grouping by degree is essential. Check degree up to ~22 and variable degree up to ~13 means the inner loop length varies a lot. Buckets make the hot loops regular and allow padding to SIMD width.

### 1.3 Core check-node update sketch

This is the shape I would implement. `phi0_vec()` is discussed below. `n` is padded to a multiple of 4; padding lanes use zero `vmsg`/`vsign` and their `cmsg` is ignored.

```c
#include <arm_neon.h>

typedef struct {
    int d;
    int n;
    int stride;
    float   *vmsg;   // [d][stride]
    int32_t *vsign;  // [d][stride]
    float   *cmsg;   // [d][stride]
} cbucket;

static inline float32x4_t phi0_vec(float32x4_t x); /* exact LUT or approximate */

static void check_update_neon(const cbucket *b)
{
    for (int g = 0; g < b->n; g += 4) {
        float32x4_t phi = vld1q_f32(&b->vmsg[0 * b->stride + g]);
        int32x4_t   sgn = vld1q_s32(&b->vsign[0 * b->stride + g]);

        for (int t = 1; t < b->d; t++) {
            phi = vaddq_f32(phi, vld1q_f32(&b->vmsg[t * b->stride + g]));
            sgn = veorq_s32(sgn, vld1q_s32(&b->vsign[t * b->stride + g]));
        }

        for (int t = 0; t < b->d; t++) {
            float32x4_t vt  = vld1q_f32(&b->vmsg[t * b->stride + g]);
            float32x4_t arg = vsubq_f32(phi, vt);
            float32x4_t mag = phi0_vec(arg); /* arg is sum of other positive vmsg */

            int32x4_t st = veorq_s32(sgn, vld1q_s32(&b->vsign[t * b->stride + g]));
            uint32x4_t neg = vceqq_s32(st, vdupq_n_s32(1));
            float32x4_t out = vbslq_f32(neg, vnegq_f32(mag), mag);

            vst1q_f32(&b->cmsg[t * b->stride + g], out);
        }
    }
}
```

The variable update is analogous. Important sign detail: scalar code uses

```c
out_char[i] = Qi < 0;
vsign[ed] = temp_sum > 0 ? 0 : 1;
```

So zero maps to `out_char=0` but `vsign=1`. Use `vcltq_f32(Qi, zero)` for `out_char`, and `vcleq_f32(temp_sum, zero)` for `vsign`.

Also count `ssum` with a vector compare against zero on `sgn`, then sum lanes. `ssum` is just a count, so integer reduction does not affect float identity.

### 1.4 Vectorizing `phi0()`

`phi0()` is a generated piecewise-constant function. It first does:

```c
int32_t x = (int32_t)(xf * 65536.0f);
```

Then compares `x` against fixed thresholds and returns one of ~100 float constants.

NEON options:

1. **Exact, vector index + scalar constant loads.**
   Compute four fixed-point indices with NEON:
   ```c
   int32x4_t x = vcvtq_s32_f32(vmulq_n_f32(xf, 65536.0f));
   ```
   For nonnegative finite `xf` in the decoder range, multiplication by `65536.0f` is exact (power of two), and `vcvtq_s32_f32` truncates toward zero like the C cast. Then compute the four table indices and do four scalar loads into a temporary array, followed by `vld1q_f32()`.
   This is bit-identical if the index computation and constants are generated from the same `phi0.c` thresholds. The scalar loads are the cost.

2. **Exact `vqtbl` lookup.**
   AArch64 has `vqtbl4q_u8`, which can gather bytes from a 64-byte table. To return four floats you need four bytes per lane. A 64-byte table holds only 16 floats. Since `phi0()` has ~100 constants, exact lookup needs several tables and blends based on high index bits. This is possible but fiddly and probably not faster than four scalar loads on A53. On armhf, `vtbl` tables are smaller, so even less attractive. I would not start here.

3. **Approximate float-domain `phi0`.**
   Replace the table with an approximation of
   \[
   \phi(x)=\log\frac{1+e^{-x}}{1-e^{-x}}
   \]
   or a polynomial/rational approximation. This removes the table but changes results. `expf`/`logf`/`tanhf` per edge are too slow on A53 unless you have a good low-degree approximation. This path must be validated by frame-error-rate, not bit identity.

4. **Fixed-point min-sum.**
   This is the big SIMD win: eliminate `phi0()` entirely and use min-sum. See section 4.

Practical exact recommendation: generate a flat `phi0_from_fixed(int32_t x)` LUT from `gen_phi0`, use NEON to compute the index vector, then do four scalar constant loads per vector. This keeps bit identity and still vectorizes the sums, sign handling, subtracts, and stores. If profiling shows `phi0` dominates even after this, then consider approximate/min-sum with FER testing.

A code sketch for the exact-but-scalar-LUT helper:

```c
static inline float32x4_t phi0_vec(float32x4_t xf)
{
    int32x4_t x = vcvtq_s32_f32(vmulq_n_f32(xf, 65536.0f));
    int32_t xi[4];
    vst1q_s32(xi, x);

    float r[4];
    for (int l = 0; l < 4; l++)
        r[l] = phi0_from_fixed(xi[l]); /* exact generated LUT */

    return vld1q_f32(r);
}
```

Do not use `vcvtnq_s32_f32` (round-to-nearest); the scalar cast truncates. For the decoder, `phi0()` is called with nonnegative values (`fabs` in variable update, and sum-of-other-positive messages in check update), so truncation behavior is unambiguous.

### 1.5 Can results stay bit-identical?

Yes, if you are disciplined:

- **Vectorize across independent nodes**, not across a reduction. For each lane, keep the same `t`/`k` addition order as the scalar code.
- Use `vaddq_f32` sequentially over `t` or `k`. Do **not** use horizontal pairwise reductions such as `vaddvq_f32` for `phi_sum` or `Qi`; those reassociate.
- Do not use FMA contraction. The core loops are add/sub, but the compiler may contract `a*b+c` elsewhere. Compile both scalar and SIMD paths with:
  ```sh
  -O3 -ffp-contract=off
  ```
  and avoid `-ffast-math`, `-Ofast`, `-fassociative-math`, `-funsafe-math-optimizations`.
- Avoid `vfmaq_f32` in intrinsics. On x86 avoid `_mm256_fmadd_ps`/`_mm512_fmadd_ps`.
- Keep `phi0()` exact: same thresholds, same constants, same truncating conversion. If you approximate `phi0`, bit identity is gone.
- Preserve each node’s internal edge order. Grouping checks/variables by degree reorders nodes, which is fine, but do not reorder the edges within a check or the `k` slots within a variable.
- Use the same rounding mode. Default round-to-nearest is fine; do not change FPCR/FCSR.

On x86-64, SSE2 is the baseline and uses IEEE single precision. Cross-architecture bit identity between NEON and SSE2 is usually achievable with the above, but test it; if the scalar reference is built with x87 or different flags, it may not match.

### 1.6 Detection: aarch64 and armhf

Compile-time:

```c
#if defined(__aarch64__)
    /* AArch64: NEON/ASIMD is mandatory. Include arm_neon.h. */
#elif defined(__ARM_NEON)
    /* armhf built with NEON enabled. Still check runtime HWCAP before calling. */
#endif
```

Runtime on armhf:

```c
#include <sys/auxv.h>
#include <asm/hwcap.h>

static int have_neon_runtime(void)
{
#if defined(__aarch64__)
    return 1;
#elif defined(__ARM_NEON)
    unsigned long hwcap = getauxval(AT_HWCAP);
    return (hwcap & HWCAP_NEON) != 0;
#else
    return 0;
#endif
}
```

For a portable armhf binary, do not compile the whole program with `-mfpu=neon` if it must run on non-NEON CPUs. Put NEON functions in a separate translation unit compiled with `-mfpu=neon-vfpv4 -mfloat-abi=hard -mcpu=cortex-a53` (or appropriate Pi flags), and call them only after the HWCAP check. On aarch64 no runtime check is needed; NEON is architectural.

### 1.7 Expected A53 speedup

Cortex-A53 is in-order, dual-issue, with a 128-bit NEON unit but limited load/store and no gather. The theoretical 4× from 128-bit floats is not reachable because of:

- scalar `phi0` table loads if exact,
- scatter/permutation between check-ordered and variable-ordered messages,
- short degree buckets and padding waste,
- memory bandwidth and in-order stalls.

My estimate:

- Exact float NEON across nodes: **1.3–2.2× overall**.
- Same plus a branchless scalar `phi0` LUT: **1.5–2.5×**.
- Approximate `phi0` or min-sum: potentially **2–5×**, but not bit-identical.
- On the 16200-bit failing decode, that is the difference between roughly 2.55 s and something in the low-to-mid 1 s range; do not commit to a number without measurement.
- On the 256-bit code, buckets may be too small for 4-wide grouping; expect much less benefit.

If the permutation pass dominates, consider vectorizing within high-degree checks instead, but that is a different design and usually less regular.

---

## 2. x86: SSE2, AVX2, AVX-512

### 2.1 What each buys

- **SSE2:** baseline on x86-64. 4 floats per vector, same strategy as NEON. This is the safe fallback. It is worth having because it is simple once the SoA bucket code exists.
- **AVX2:** 8 floats per vector. Usually the best practical target for this decoder. Enough width for 16200-bit codes, less frequency/complexity risk than AVX-512. No mask registers, so handle tails with scalar or padded buckets.
- **AVX-512:** 16 floats per vector, mask registers for clean tails, better gather if you ever need it. Useful if you have enough nodes per bucket and the CPU runs it well. On older Intel server chips it can reduce frequency; on AMD Zen 4 it is double-pumped 256-bit, so not a true 2× over AVX2, but mask registers and fewer instructions still help.

Because the algorithm is latency-sensitive and one frame arrives every few seconds, AVX2 is likely the sweet spot. AVX-512 is optional; benchmark before shipping a separate path.

### 2.2 Intel vs AMD differences that matter here

- **AVX-512 frequency:** older Intel Skylake-X/Cascade Lake and some others downclock for sustained 512-bit work. For a short decode burst the effect may be small, but it can matter if the decode lasts hundreds of milliseconds. AMD Zen 4 does not have the same AVX-512 frequency penalty, but its 512-bit instructions are double-pumped 256-bit.
- **Gather:** Intel has hardware gather; AMD Zen 1–3 gather is relatively slow/microcoded, Zen 4 improved but still not free. The SoA bucket layout avoids gather entirely, which is the right choice for portability.
- **AVX-512 availability:** not universal; Alder Lake client disabled it, many older CPUs lack it. Dispatch is mandatory.

### 2.3 Runtime dispatch

Use manual function pointers for the hot kernels:

```c
typedef void (*check_update_fn)(const cbucket *);

static check_update_fn check_update;

static void init_dispatch(void)
{
#if defined(__x86_64__) || defined(__i386__)
    __builtin_cpu_init();
    if (__builtin_cpu_supports("avx512f"))
        check_update = check_update_avx512;
    else if (__builtin_cpu_supports("avx2"))
        check_update = check_update_avx2;
    else
        check_update = check_update_sse2;
#else
    check_update = check_update_scalar;
#endif
}
```

Define the AVX2/AVX-512 functions with target attributes:

```c
__attribute__((target("avx2")))
static void check_update_avx2(const cbucket *b) { ... }

__attribute__((target("avx512f")))
static void check_update_avx512(const cbucket *b) { ... }
```

GCC `target_clones("default","avx2","avx512f")` is an alternative if the function body can be compiled for all targets, but manual intrinsics usually need separate functions. Also, IFUNC dispatch can be awkward in static or unusual builds; manual dispatch is simpler and safer.

Use unaligned loads (`_mm256_loadu_ps`, `_mm512_loadu_ps`) unless you guarantee alignment. Padded buckets make tails easy; AVX-512 can use masked loads/stores for the remainder.

Expected x86 gain over scalar: SSE2 roughly **1.5–2.5×**, AVX2 **2–4×**, AVX-512 **2.5–5×** on favorable CPUs. Exact `phi0` scalar loads and the permutation pass limit all of these. Fixed-point/min-sum can go much higher.

---

## 3. Apple Silicon, Accelerate/vDSP, Metal

Apple Silicon is aarch64, so the NEON design in section 1 applies directly. There is no separate ARM32 runtime check; `__aarch64__` is enough. Apple’s CPUs are much wider and out-of-order compared with A53, so the same NEON code should perform well, though the exact speedup depends on memory and `phi0`.

**Accelerate/vDSP:** not a good fit. `vDSP` is useful for vectorized arithmetic on large arrays, but this decoder’s hot operation is a piecewise-constant table lookup with short per-node loops. The SoA NEON code is more appropriate.

**Metal GPU:** honest answer: not worth it for one short decode every few seconds. A GPU kernel launch and command-buffer synchronization are on the order of tens to hundreds of microseconds; a full iterative decode needs either many kernel launches or a persistent kernel with grid-wide synchronization, which is complex. The work per frame is small, and the data-dependent early stop is awkward on GPU. If you could batch many frames, a GPU might make sense; with one frame every few seconds, CPU NEON is the right choice. If the decoder were already fully on GPU for other reasons, maybe; otherwise no.

---

## 4. Other options: worth it or not

### 4.1 OpenMP across check nodes

Potentially worth it on the Pi 3 B+ (4 cores), after SIMD. Check updates are independent across checks, and variable updates are independent across variables. Use a persistent parallel region around the iteration loop and `#pragma omp for` inside; avoid creating/destroying threads per iteration.

Expected additional gain: **1.3–2×** on the parallel portions, maybe less overall if memory bandwidth or the permutation pass dominates. Risks: barrier overhead per half-iteration, load imbalance across degree buckets, and nondeterminism if reductions are not done carefully. `ssum` can be reduced as an integer sum; `best_ssum`/early-stop logic must remain deterministic. This is a reasonable second-stage optimization on Pi, less compelling on a fast single-core x86/Apple CPU.

### 4.2 Layered schedule

A row-layered schedule can reduce the number of iterations substantially, often 30–50% fewer for similar FER, and improves locality. But it changes the intermediate messages and final results; it is not bit-identical to the current flooding schedule. It also changes the early-stop/stall behavior, so `LDPC_ES_*` tuning must be revisited. Worth considering if FER-equivalent results are acceptable. Vectorizing layered updates is more complex because check and variable updates are interleaved.

### 4.3 Fixed-point int16/int8 min-sum

This is the biggest SIMD win. Replace `phi0()` with min-sum:

```text
check update: min1 = min(|vmsg|), min2 = second min, sign = XOR
              cmsg[t] = sign * (|vmsg[t]| == min1 ? min2 : min1)
variable update: Qi = input + sum cmsg
```

Use int16 first; int8 is faster but has saturation/dynamic-range risk. Int16 gives 8 lanes on NEON, 16 on AVX2, 32 on AVX-512. The min-sum reduction per check is still a short loop, but vectorizing across checks works well. Expected gain over scalar float: roughly **3–6×** on A53, more on x86. The cost: results change. Use offset/normalized min-sum and validate frame-error-rate against the float reference over many frames. Do not claim bit identity.

### 4.4 Auto-vectorization hints

Add `restrict` and `const` to hot pointers, use SoA, compile with `-O3`. On Pi use `-mcpu=cortex-a53`; on x86 use a generic baseline plus target functions. `-march=native` is fine for local benchmarks but not for a distributed binary. Do not use `-ffast-math` if you claim bit identity; it permits reassociation and other changes. `-fno-math-errno` is generally safe here because there are no math-library calls in the hot path. The nested `switch` in `phi0()` will not auto-vectorize into anything good; generate a LUT or use explicit SIMD.

### 4.5 Portable plan

A sensible portable structure:

- Keep the current scalar `ldpc_flat_decode()` as the reference and fallback.
- Build degree buckets once in `ldpc_flat_new()`.
- Implement one NEON kernel for aarch64 and one for armhf-with-runtime-check.
- Implement SSE2 baseline and AVX2 (and optional AVX-512) kernels for x86.
- Use function pointers initialized once at startup.
- Keep exact float and fixed-point paths behind compile-time/runtime options.
- For exact float, compile with `-O3 -ffp-contract=off`; for fixed-point/min-sum, use a separate path and FER tests.

---

## 5. Prioritized plan, expected gains, risks, and tests

### Priority 1: Profile and scalar `phi0` cleanup

- Profile check update vs variable update vs `phi0`.
- Generate a flat `phi0_from_fixed()` LUT