# 39 — A faster LDPC decoder: the same results, less CPU (issue #39)

**Kind:** receiver only; no wire change; no change in what is decoded in
stages 1 and 2. **Depends on:** 23 (rx effort: the cost bench and the
budget); complements 38 (which recovers frames but spends more CPU on a
frame that fails). **Switch:** `[audio] rx_ldpc_fast` /
`MERCURY_LDPC_FAST=1`, default off.

## Goal

Decode the OFDM modes' LDPC codes in a fraction of today's CPU, first with
bit-identical results, so that Mercury and the receiver improvements fit on
the smallest target, the Raspberry Pi Zero 2 W (4 × Cortex-A53 at 1 GHz,
512 MB, NEON; handbook, "Test equipment on hand"). The owner's Pi 3 has the
same core and is where it is measured first.

## Facts

- The decoder is codec2's log-domain sum-product
  (`modem/freedv/mpdecode_core.c`: `run_ldpc_decoder_post()`,
  `init_c_v_nodes()`, `SumProduct()` / `SumProductStall()`), flooding
  schedule, 100 iterations (50 on the 16-QAM modes). It has no SIMD and is
  written so that a compiler cannot vectorize it:
  - every message is reached through two indices
    (`c_nodes[j].subs[i].index` / `.socket` into `v_nodes[]`, and back),
    not in memory order;
  - every decode allocates and frees every node's message array
    (`CALLOC` per check node and per variable node in `init_c_v_nodes()`,
    then `FREE` in `run_ldpc_decoder_post()`): about 12,000 allocations
    per DATAC1 decode;
  - `phi0()` (`modem/freedv/phi0.c`, 290 lines, 74 `case` labels) is a
    piecewise-constant table written as nested `switch` statements on a
    fixed-point conversion of its argument: a table lookup in disguise.
- The tree already has a precedent for NEON behind `__ARM_NEON`
  (`modem/freedv/cohpsk.c`). The build uses `-O2` without `-march`
  (`config.mk`, `COMMON_CFLAGS`), with `-mcpu` only for the Pi 4 and Pi 5
  on aarch64.
- Measured (`utils/ldpc_speed`, 2026-12-02, one core of a shared 2.1 GHz
  Xeon under load; CPU ms per decode):

  | code | modes | a frame that fails (100 iterations) | a frame that converges (Eb/N0 2.5 dB, 15-30 iterations) |
  |---|---|---|---|
  | H_256_768_22 | DATAC15, DATAC16 | 5.4-5.7 | 1.5-1.6 |
  | H_1024_2048_4f | DATAC3, DATAC4 | 24 | 6-9 |
  | H_IRA_3072_1536 | QAM16N1 | 24 | 5-6 |
  | H_4096_8192_3d | DATAC1 | 92-95 | 16-25 |
  | H_16200_9720 | DATAC17, QAM16C2 (and W) | 234-245 | 34-57 |

  A Cortex-A53 is several times slower per core: on a Pi Zero 2 W a
  DATAC17 frame that fails may cost on the order of a second (estimate, not
  measured). Every fallback attempt of the receiver improvements (09, 19,
  26, 07) is one more full decode on a frame that fails.
- On DATAC16 the decoder rarely meets its own stopping rule (all checks
  satisfied, counted from the signs of the extrinsic messages) and runs 100
  iterations even on frames it decodes (`docs/OSD-KNOWN-BITS-FINDINGS.md`,
  second measurement). A stopping test on the hard decisions, or a CRC
  checkpoint, saves that time; it changes when a decode stops, so it belongs
  to stage 3, not to the bit-identical stages.
- Upstream already sees CPU trouble on a Pi 4 (upstream issue 162: 100 %
  CPU and an RX backlog in an idle station; `utils/rxcost_bench`).

## Design

Three stages, each a separate PR, each behind the same switch.

1. **Memory laid out for the work, same arithmetic.** Messages in flat
   arrays in check-node order, an index table for the variable-node side,
   the workspace allocated once per LDPC instance (not per decode), `phi0`
   as an array indexed exactly as the `switch` computes it. The sums are
   done in the same order as today, so decisions, iteration counts, parity
   counts and posteriors are **bit-identical**. New file
   (`modem/freedv/ldpc_flat.{c,h}`); `run_ldpc_decoder_post()` calls it when
   the switch is on.
2. **NEON (and SSE on x86) over stage 1.** Several check nodes of the same
   degree processed at once, one per lane, each lane with the same
   operations in the same order as the scalar path, so still bit-identical.
   `phi0` stays a table (NEON has no gather; its lookups stay scalar, the
   sums and sign logic go wide). Behind `__ARM_NEON` / `__SSE2__` with the
   portable C path of stage 1 as the reference.
3. **Algorithm changes, measured as such.** Each changes what is decoded
   and needs the bench at every mode's cliff:
   - a stopping rule on the hard decisions (or a CRC checkpoint, as
     proposal 38 measured on DATAC16);
   - a layered schedule (often about half the iterations for the same
     result);
   - normalized min-sum in 8- or 16-bit fixed point, which suits NEON
     (`vmin`, `vabs`, saturating adds) and drops `phi0` altogether.

The MFSK floor's decoder (`mfsk_ldpc_decode_ws`, min-sum, 50 iterations,
`modem/mfsk/mfsk_ldpc.c`) is smaller and already min-sum; it gets the same
treatment only if the Pi measurement shows it matters.

## Steps

1. Baseline on the Pi 3 (`utils/ldpc_speed`, and `utils/rxcost_bench` for
   the whole receiver), 64-bit and, if the owner runs it, 32-bit OS.
2. Stage 1 with its bit-identity test; measure x86 and Pi 3.
3. Stage 2; measure again.
4. Stage 3, one change at a time, each with its bench table.

## Tests

- Stages 1 and 2: for every code the modes use, thousands of decodes (noise,
  near the cliff, clean) give the same decisions, iteration count, parity
  count and posteriors with the switch on and off, bit for bit, on x86 and
  on ARM (NEON path against the portable path).
- Off is identical (the usual test).
- Under TSan, fewer decodes, same assertions.
- Stage 3: the 50 % point of every mode on AWGN and CCIR Poor, on and off,
  paired seeds.

## Acceptance

- Stages 1-2: bit-identical, and at least twice as fast on the Pi 3 for a
  frame that fails on DATAC1 and DATAC17 (target; measure, then decide).
- Stage 3: each change no more than 0.1 dB worse at any mode's 50 % point,
  or it is not kept.
- Memory: the workspace of every instance the pool can open fits easily in
  the Zero 2 W's 512 MB (report the figure).

## Not in scope

Recovering more frames (that is 38); GPUs; the original Pi Zero (ARMv6,
no NEON; owner's decision, 2026-12-02).
