# Raspberry Pi timings

`utils/pi_bench.sh` output, one file per run. Smallest target class: the Pi
Zero 2 W (Cortex-A53, 1 GHz); the owner's Pi 3 B+ has the same core.

- `pi3b+-2026-12-02.txt`: Pi 3 B+, 64-bit Debian 13, gcc 14.2, at 1.2 GHz
  under load (soft temperature limit; `throttled=0xd0008`, an earlier
  under-voltage cleared by a new supply). An earlier run on a weak supply
  (600 MHz) is not kept. Headlines: a failing LDPC decode costs 26 ms
  (DATAC16), 125 ms (DATAC3), 670 ms (DATAC1), 2.55 s (DATAC17); an idle
  station's two decoders take 35 % of one core; DATAC17 at its cliff takes
  3.5 s of CPU per 5.4 s burst stock, 5.0 s with 09 + 19, 1.6 s with early
  termination; the MFSK loop lowered CPU per burst (1.03 -> 0.73 s) and
  gained 9 of 40 bursts.
- `pi3b+-ldpc-flat-2026-12-02.txt`: proposal 39 stage 1 (`ldpc_flat`, bit-identical)
  against the stock decoder, two runs each, same inputs, 1.4 GHz at the end.
  A failing decode: DATAC16's code 25.0 -> 16.0 ms (1.6x), DATAC3's 117 -> 69 ms
  (1.7x), DATAC1's 643 -> 229 ms (2.8x), DATAC17's 2530 -> 938-992 ms (2.6-2.7x);
  converging decodes the same ratios. The long codes gain most on the A53,
  where the stock decoder's scattered nodes miss the cache; on x86 the gain was
  1.3-1.8x. Stage 1's acceptance (2x on the Pi for DATAC1 and DATAC17) is met.
- Stage 2 (SIMD kernels, `utils/pi_ldpc_simd.sh`, output `~/mercury-pi-simd.txt`):
  not run yet. It runs the NEON identity test against the stock decoder on the
  Pi, then `ldpc_speed` stock / flat / neon.
- `pi3b+-ldpc-neon-2026-12-02.txt`: proposal 39 stage 2 on ARM for the first
  time. `test_ldpc_flat` passes on the Pi: the NEON kernel is bit-identical to
  the stock decoder on all 7 codes, and its phi0 table equals phi0() on
  3,002,368 inputs. A failing decode, stock -> flat -> NEON: DATAC16's code
  26-28 -> 17-18 -> 7.9-8.1 ms (3.3-3.5x), DATAC3's 124-131 -> 74-78 -> 37-39 ms
  (3.4x), DATAC1's 654-684 -> 230-252 -> 117-126 ms (5.4-5.6x), DATAC17's
  2543-2614 -> 987-1052 -> 466-473 ms (5.5x). The automatic choice picks NEON.
  1.2 GHz (soft temperature limit) at the end.
