# Phase 2, fresh seeds (`tools/run_phase2.sh OUT fresh`)

The decision rule, written before these results were looked at:

    Written 2026-12-02T07:36:47Z, before any fresh-seed result was looked at.
    Adopt the per-read K metric (ia25, mfsk_iter MFSK_ITER_RICIAN_K) only if,
    on the fresh seeds alone (run_phase2.sh fresh), its 50 % point among
    reached frames is within 0.05 dB of the better of it25 (Rayleigh) and lm25
    (steady), both 25 iterations, on each of AWGN, CCIR Poor and NVIS.
    Main-seed result (ag25, tool metric in double; chosen after a 60-trial
    exploration on three main points): AWGN = lm25 (0.000), CCIR Poor 0.046
    [0.013, 0.086] behind it25, NVIS 0.033 [-0.008, 0.076] behind it25.

# awgn: points -13.00 dB (202 reached of 900), -12.75 dB (305 reached of 1100), -12.50 dB (332 reached of 920), -12.25 dB (271 reached of 600)
| schedule | 50 % point (dB) | shift vs ms50k.R1 (dB), 95 % bootstrap | 10 % point | e2e 25 % | e2e 10 % |
|---|---|---|---|---|---|
| ms50k.R1 | -12.25 | +0.00 [+0.00, +0.00] (253/400) | -12.60 | >-12.25 | -12.44 |
| it25.R3 | -12.61 | +0.35 [+0.31, +0.37] (253/400) | -12.91 | -12.50 | -12.70 |
| st+it25.R3 | -12.61 | +0.35 [+0.31, +0.37] (253/400) | -12.91 | -12.50 | -12.70 |
| lm25.R3 | -12.78 | +0.53 [+0.47, +0.55] (253/400) | <-13.00 | -12.59 | -12.87 |
| ag25.R3 | -12.78 | +0.53 [+0.47, +0.55] (253/400) | <-13.00 | -12.59 | -12.87 |
| ia25.R3 | -12.78 | +0.53 [+0.47, +0.55] (253/400) | <-13.00 | -12.59 | -12.87 |

# ccir-poor: points -10.93 dB (295 reached of 550), -9.96 dB (279 reached of 450), -9.00 dB (298 reached of 400)
| schedule | 50 % point (dB) | shift vs ms50k.R1 (dB), 95 % bootstrap | 10 % point | e2e 25 % | e2e 10 % |
|---|---|---|---|---|---|
| ms50k.R1 | -9.47 | +0.00 [+0.00, +0.00] (400/400) | -10.69 | -9.77 | -10.45 |
| it25.R3 | -10.33 | +0.85 [+0.76, +0.94] (400/400) | <-10.93 | -10.48 | -10.92 |
| st+it25.R3 | -10.33 | +0.85 [+0.76, +0.94] (400/400) | <-10.93 | -10.48 | -10.92 |
| lm25.R3 | -9.26 | -0.21 [-0.31, -0.14] (400/400) | -10.61 | -9.63 | -10.30 |
| ag25.R3 | -10.29 | +0.81 [+0.72, +0.91] (400/400) | <-10.93 | -10.45 | -10.88 |
| ia25.R3 | -10.29 | +0.81 [+0.72, +0.91] (400/400) | <-10.93 | -10.45 | -10.88 |

# itur-mdv: points -10.86 dB (315 reached of 620), -9.96 dB (348 reached of 500), -8.97 dB (297 reached of 400), -7.90 dB (293 reached of 350)
| schedule | 50 % point (dB) | shift vs ms50k.R1 (dB), 95 % bootstrap | 10 % point | e2e 25 % | e2e 10 % |
|---|---|---|---|---|---|
| ms50k.R1 | -9.29 | +0.00 [+0.00, +0.00] (400/400) | -10.56 | -9.64 | -10.30 |
| it25.R3 | -10.10 | +0.82 [+0.69, +0.96] (400/400) | <-10.86 | -10.39 | -10.86 |
| st+it25.R3 | -10.10 | +0.81 [+0.68, +0.95] (400/400) | <-10.86 | -10.39 | -10.86 |
| lm25.R3 | -9.14 | -0.15 [-0.23, -0.08] (400/400) | -10.47 | -9.55 | -10.19 |
| ag25.R3 | -10.06 | +0.77 [+0.65, +0.90] (400/400) | <-10.86 | -10.36 | -10.83 |
| ia25.R3 | -10.06 | +0.77 [+0.65, +0.90] (400/400) | <-10.86 | -10.36 | -10.83 |

## Paired differences at the 50 % point (`tools/pairdiff.py`)

- awgn: 50% point ia25.R3 -12.783, it25.R3 -12.608; ia25.R3 - it25.R3 = -0.174 dB (positive: ia25.R3 needs more SNR) 95% [-0.208, -0.138] (1000 resamples)
- awgn: 50% point ia25.R3 -12.783, lm25.R3 -12.783; ia25.R3 - lm25.R3 = +0.000 dB (positive: ia25.R3 needs more SNR) 95% [+0.000, +0.000] (1000 resamples)
- awgn: 50% point ia25.R3 -12.783, ag25.R3 -12.783; ia25.R3 - ag25.R3 = +0.000 dB (positive: ia25.R3 needs more SNR) 95% [+0.000, +0.000] (1000 resamples)
- ccir-poor: 50% point ia25.R3 -10.287, it25.R3 -10.327; ia25.R3 - it25.R3 = +0.040 dB (positive: ia25.R3 needs more SNR) 95% [+0.013, +0.069] (1000 resamples)
- ccir-poor: 50% point ia25.R3 -10.287, lm25.R3 -9.263; ia25.R3 - lm25.R3 = -1.024 dB (positive: ia25.R3 needs more SNR) 95% [-1.159, -0.906] (1000 resamples)
- ccir-poor: 50% point ia25.R3 -10.287, ag25.R3 -10.287; ia25.R3 - ag25.R3 = +0.000 dB (positive: ia25.R3 needs more SNR) 95% [+0.000, +0.000] (1000 resamples)
- itur-mdv: 50% point ia25.R3 -10.058, it25.R3 -10.103; ia25.R3 - it25.R3 = +0.045 dB (positive: ia25.R3 needs more SNR) 95% [+0.012, +0.082] (1000 resamples)
- itur-mdv: 50% point ia25.R3 -10.058, lm25.R3 -9.141; ia25.R3 - lm25.R3 = -0.917 dB (positive: ia25.R3 needs more SNR) 95% [-1.078, -0.775] (1000 resamples)
- itur-mdv: 50% point ia25.R3 -10.058, ag25.R3 -10.058; ia25.R3 - ag25.R3 = +0.000 dB (positive: ia25.R3 needs more SNR) 95% [+0.000, +0.000] (1000 resamples)

## K estimates (`#K` lines: the global-moment estimate of ag25 / ia25)

- awgn: 1114 bursts with reads; K infinite 1035, 3 to infinite 79, 1 to 3 0, under 1 0
- ccir-poor: 877 bursts with reads; K infinite 1, 3 to infinite 50, 1 to 3 479, under 1 347
- itur-mdv: 1260 bursts with reads; K infinite 1, 3 to infinite 125, 1 to 3 680, under 1 454
