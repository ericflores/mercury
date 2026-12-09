<!-- Post as a comment on the fast LDPC decoder pull request. Head at measurement: 99500ed. -->

I ran the requested measurement on a Raspberry Pi 3B+ (I have no Pi 4) with `utils/ldpc_fast_measure.sh`, already in the branch, at commit 99500ed.

- Whole-process RSS, stock -> fast: 24320 kB -> 34328 kB (+10008 kB); mercury idle CPU: 60.3 % -> 59.3 % of one core.
- Receive CPU in CPU-s per audio-s, stock -> fast (stock/fast ratio): 10 dB: DATAC1 0.030 -> 0.025 (1.2x), DATAC17 0.041 -> 0.027 (1.5x), QAM16C2 0.139 -> 0.054 (2.6x); 0 dB: DATAC1 0.183 -> 0.053 (3.5x), DATAC17 0.515 -> 0.112 (4.6x), QAM16C2 0.576 -> 0.200 (2.9x).
- The other four modes (DATAC3, DATAC16, DATAC15, DATAC4) are unchanged within 0.002 CPU-s per audio-s; the listening control is unchanged (about 19.9 % with either decoder, identical false syncs).

Conditions: one script run, simulated AWGN channel, 40 frames per mode; the CPU ran at 1.2 GHz at both samples with the soft temperature limit active, so the absolute figures are those of a 3B+ held at 1.2 GHz, not at its maximum; the since-boot under-voltage flags cannot be attributed to this run. The three 0 dB rows above are failing decodes (0 of 40 frames delivered with both decoders), so every decode runs to the iteration limit. This is not a Pi 4, and nothing is claimed about one.

Which kernel ran: the same build on the same Pi logs `LDPC fast decoder on: neon, 13 of 13 OFDM instances` at pool open. I checked that after the run, by starting `mercury` once more with `MERCURY_RX_LDPC_FAST=1`; the script does not print that line in its output yet.

<details><summary>Output of the script's summary block</summary>

```
== summary
mercury idle, null backend: whole-process resident memory (RSS) 24320 -> 34328 kB (+10008 kB), peak 24320 -> 34328 kB, CPU 60.3 -> 59.3 %
The heap figure in the findings document (ldpc_flat_bytes()) is lower than this RSS growth because of allocator overhead and whole pages touched.
receive CPU, CPU-s per audio-s, 10 dB (stock -> fast; frames delivered of 40, stock / fast):
  DATAC3    0.025 ->  0.024   (40 / 40)
  DATAC1    0.030 ->  0.025   (40 / 40)
  DATAC17   0.041 ->  0.027   (40 / 40)
  QAM16C2   0.139 ->  0.054   (40 / 40)
  DATAC16   0.037 ->  0.036   (40 / 40)
  DATAC15   0.034 ->  0.034   (40 / 40)
  DATAC4    0.032 ->  0.031   (40 / 40)
receive CPU, CPU-s per audio-s, 0 dB (stock -> fast; frames delivered of 40, stock / fast):
  DATAC3    0.026 ->  0.024   (40 / 40)
  DATAC1    0.183 ->  0.053   (0 / 0)
  DATAC17   0.515 ->  0.112   (0 / 0)
  QAM16C2   0.576 ->  0.200   (0 / 0)
  DATAC16   0.037 ->  0.037   (40 / 40)
  DATAC15   0.034 ->  0.034   (40 / 40)
  DATAC4    0.032 ->  0.031   (40 / 40)
listening control, minimum CPU % of 3 alternating runs (stock / fast):
control: the LDPC decoder barely runs here, differences are noise
  False syncs are from the run that produced each CPU minimum.
  threshold                 minimum CPU %       false syncs
  0.40 (stock threshold)      19.8 / 19.9     0 / 0
  0.40                        19.9 / 19.8     0 / 0
  0.35                        19.9 / 19.8     0 / 0
  0.30                        19.6 / 19.6     5 / 5
  0.25                        18.5 / 18.5     45 / 45
```
</details>

Could a maintainer with a Pi 4 run `sh utils/ldpc_fast_measure.sh` (about 25 minutes on the 3B+, expected shorter on a Pi 4) and paste the summary block? The findings document in the branch now carries these figures (commit e47f84a6).
