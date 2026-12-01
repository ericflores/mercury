# The receiver switches on the 1.9.26 geometry of DATAC17 and QAM16C2

Measured 2026-11-30 with `utils/rx_bench` on this branch after the merge of
upstream 1.9.26. Bench only, one seed, 30 to 60 trials a point. Raw output:
`docs/remeasure-1.9.26-results/`.

## Question

Upstream moved DATAC17 and QAM16C2 to a new geometry in 1.9.25: 36
carriers, a 4 ms cyclic prefix (DATAC17 had 6 ms), a pilot row in eight
(it was one in five), QAM16C2 clipped. Every figure this programme had for
those two rungs was measured on the old one. Do the receiver switches
still work there, and by how much?

## Answer

**They work, and on white noise they are worth more than before: about
2 dB on both rungs.** With pilots further apart the stock estimate has
less to go on, and the estimate over more pilots (09) with the recycled
prefix (19) gains accordingly.

**The stock receiver does not take the 7 ms NVIS preset on either
geometry; what the new one lost is most of what proposal 26 recovered.**
With the 6 ms prefix of 1.9.23 the stock receiver delivered 2 of 40 DATAC17
frames at +16 dB and 3 of 40 at +12 dB, and proposal 26 delivered 40 and 37
(`docs/PROFILE-TRACKING-FINDINGS.md`). With the 4 ms prefix the stock
receiver delivers no DATAC17 or QAM16C2 frame at any level tried (to +14
and +22 dB), proposal 26 brings DATAC17 back only in part (19 of 60 at
+14 dB) and QAM16C2 not at all. The wide rung that kept its 6 ms prefix is
DATAC1 (stock 12 of 60 at +7.8 dB on this preset, 55 with proposal 26;
measured on 1.9.23, not again).

| | stock | 09 + 19 | 09 + 19 + 26 |
|---|---|---|---|
| DATAC17, white noise, half the frames at | +3.5 dB | **+1.4 dB** | |
| QAM16C2, white noise, half the frames at | +9.6 dB | **+7.8 dB** | |
| DATAC17, CCIR Poor +6.2 dB, per 60 | 26 | **40** | 40 |
| DATAC17, CCIR Poor +4.2 dB | 1 | **21** | 21 |
| QAM16C2, CCIR Poor +12.5 dB, per 60 | 14 | **22** | 22 |
| QAM16C2, CCIR Poor +20.5 dB | 55 | 57 | 59 |
| DATAC17, NVIS +14.2 dB, per 60 | **0** | 0 | 19 |
| DATAC17, NVIS +10.2 dB | 0 | 0 | 9 |
| QAM16C2, NVIS +14.6 to +22.6 dB, per 40 | **0** | 0 | 0 |

Interference, the same switches as before:

| | stock | with the switch |
|---|---|---|
| DATAC17 +8 dB, carrier 10 dB over the burst (notch), per 40 | 0 | **40** |
| DATAC17 +8 dB, impulses 25 dB over, 5 a second (blanker at 8) | 0 | **40** |
| DATAC17 +8 dB, RTTY-like signal 10 dB over (band-stop) | 0 | **40** |
| QAM16C2 +15 dB, RTTY-like signal 10 dB over (band-stop), per 30 | 0 | 0; **30** with 09 + 19 and the weights |

Early termination (proposal 23), CPU seconds per trial where every frame
fails, stock / with it, and with the attempts of 09 + 19 / with it:
DATAC17 at +1 dB 0.34 / 0.14 and 0.81 / 0.24; QAM16C2 at +7 dB 0.19 / 0.11
and 0.46 / 0.21 (upstream now stops the 16-QAM decodes at 50 iterations;
the rule still halves what is left). No frame lost in these runs (36 of 36
and 40 of 40 delivered with and without it).

## Caveats

- One seed, 30 to 60 trials; the NVIS preset is one two-path channel.
- DATAC3 and DATAC1 did not change upstream and were not measured again.
- The BW2750 rungs (44 carriers), the BW500 rungs, and what the notch, the
  blanker and the band-stop do to the new PSK and 2 kHz MFSK rungs were
  measured afterwards: `docs/LADDER-1.9.26-FINDINGS.md`.
- No sessions on the new ladder with the switches on beyond the
  integration suite, which passes with them off and with `MERCURY_RX_ALL=1`.

## Reproducing

```sh
make -C modem/freedv libfreedvdata.a && make -C utils rx_bench
cd utils
V=stock,t4f3+cp4,t4f3+cp4+pt,t4f3+cp4+pt+nw+es
./rx_bench DATAC17 60 0 6 0.5 awgn $V
./rx_bench DATAC17 60 -42 -34 2 ccir-poor $V
./rx_bench DATAC17 60 -44 -36 2 itur-mdv $V
./rx_bench QAM16C2 60 6 12 0.5 awgn $V
./rx_bench QAM16C2 60 -50 -42 2 ccir-poor $V
./rx_bench QAM16C2 40 -52 -44 2 itur-mdv $V
```
