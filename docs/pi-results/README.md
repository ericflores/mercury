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
