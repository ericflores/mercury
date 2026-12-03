# End to end with the K metric (phase 2), not adopted

`tools/run_e2e_k.sh` with `phase2_k_metric.diff` applied: the receiver with the loop on uses the K metric. The same bursts as `e2e_tables.md` (one seed a point). Paired against the Rayleigh build on the same bursts (`e2e_tables.md`), 50 % of bursts sent, the switch on:

- awgn: 50 % of bursts sent, on: e2e_k -12.134 dB, e2e -12.115 dB; e2e_k - e2e = -0.019 [-0.054, -0.002] (1000)
- ccir-poor: 50 % of bursts sent, on: e2e_k -9.816 dB, e2e -9.898 dB; e2e_k - e2e = +0.082 [+0.028, +0.128] (681)
- itur-mdv: 50 % of bursts sent, on: e2e_k -9.395 dB, e2e -9.422 dB; e2e_k - e2e = +0.027 [+0.001, +0.056] (1000)

(e2e_k minus e2e: negative means the K metric needs less SNR.)

### awgn

| point | SNR3k of reached (dB) | trials | reached | delivered off | on | gained / lost | wrong | among reached off / on (%) | loop runs | receiver CPU per trial off / on (ms) | CPU per loop run, both failed (ms) | longest call off / on (ms) |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| awgn_-12.5 | -12.50 | 800 | 272 | 50 (6.2 %) | 236 (29.5 %) | +186 / -0 | 0 | 18.4 / 86.8 | 265 | 91.6 / 64.8 | 10.0 | 488.7 / 567.1 |
| awgn_-12.25 | -12.25 | 600 | 283 | 146 (24.3 %) | 272 (45.3 %) | +126 / -0 | 0 | 51.6 / 96.1 | 162 | 88.7 / 62.4 | 7.8 | 507.7 / 260.1 |
| awgn_-12 | -12.00 | 500 | 281 | 240 (48.0 %) | 277 (55.4 %) | +37 / -0 | 0 | 85.4 / 98.6 | 66 | 72.5 / 60.8 | 3.5 | 344.5 / 181.8 |
| awgn_-11.75 | -11.75 | 500 | 313 | 303 (60.6 %) | 308 (61.6 %) | +5 / -0 | 0 | 96.8 / 98.4 | 32 | 65.7 / 59.5 | 14.5 | 180.1 / 218.0 |

| level | off (dB) | on (dB) | shift (dB), 95 % bootstrap |
|---|---|---|---|
| 50 % of bursts sent | -11.96 | -12.13 | +0.17 [+0.11, +0.27] (400/400) |
| 25 % of bursts sent | -12.24 | None | not bracketed |
| 50 % of reached | -12.26 | None | not bracketed |

### ccir-poor

| point | SNR3k of reached (dB) | trials | reached | delivered off | on | gained / lost | wrong | among reached off / on (%) | loop runs | receiver CPU per trial off / on (ms) | CPU per loop run, both failed (ms) | longest call off / on (ms) |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| ccir-poor_-15.9 | -9.94 | 450 | 314 | 83 (18.4 %) | 210 (46.7 %) | +127 / -0 | 0 | 26.4 / 66.9 | 321 | 152.3 / 106.4 | 9.0 | 588.1 / 443.3 |
| ccir-poor_-16.9 | -9.01 | 400 | 309 | 217 (54.2 %) | 285 (71.2 %) | +68 / -0 | 0 | 70.2 / 92.2 | 144 | 111.5 / 78.5 | 3.8 | 585.3 / 400.0 |
| ccir-poor_-17.9 | -7.99 | 400 | 340 | 324 (81.0 %) | 336 (84.0 %) | +12 / -0 | 0 | 95.3 / 98.8 | 31 | 71.7 / 64.6 | 1.9 | 464.0 / 369.1 |

| level | off (dB) | on (dB) | shift (dB), 95 % bootstrap |
|---|---|---|---|
| 50 % of bursts sent | -9.12 | -9.82 | +0.69 [+0.55, +0.83] (366/400) |
| 25 % of bursts sent | -9.77 | None | not bracketed |
| 50 % of reached | -9.44 | None | not bracketed |

### itur-mdv

| point | SNR3k of reached (dB) | trials | reached | delivered off | on | gained / lost | wrong | among reached off / on (%) | loop runs | receiver CPU per trial off / on (ms) | CPU per loop run, both failed (ms) | longest call off / on (ms) |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| itur-mdv_-15.9 | -9.95 | 420 | 266 | 68 (16.2 %) | 146 (34.8 %) | +78 / -0 | 0 | 25.6 / 54.9 | 363 | 157.4 / 129.1 | 8.7 | 617.4 / 644.3 |
| itur-mdv_-16.9 | -8.98 | 400 | 293 | 170 (42.5 %) | 245 (61.2 %) | +75 / -0 | 0 | 58.0 / 83.6 | 212 | 124.6 / 88.4 | 7.5 | 512.1 / 421.3 |
| itur-mdv_-17.9 | -7.99 | 350 | 293 | 267 (76.3 %) | 283 (80.9 %) | +16 / -0 | 0 | 91.1 / 96.6 | 71 | 85.6 / 73.3 | 5.1 | 554.0 / 570.9 |

| level | off (dB) | on (dB) | shift (dB), 95 % bootstrap |
|---|---|---|---|
| 50 % of bursts sent | -8.76 | -9.39 | +0.63 [+0.51, +0.75] (400/400) |
| 25 % of bursts sent | -9.63 | None | not bracketed |
| 50 % of reached | -9.22 | None | not bracketed |

## Logs

    e2e chan awgn x -11.75 seed 99 mode 100 trials 500: reached 313, delivered off 303 on 308 (gained 5 lost 0), wrong frames 0; receiver CPU per trial off 65.7 ms on 59.5 ms, longest call on 218.0 ms
    e2e chan awgn x -12.25 seed 102 mode 100 trials 600: reached 283, delivered off 146 on 272 (gained 126 lost 0), wrong frames 0; receiver CPU per trial off 88.7 ms on 62.4 ms, longest call on 260.1 ms
    e2e chan awgn x -12.50 seed 103 mode 100 trials 800: reached 272, delivered off 50 on 236 (gained 186 lost 0), wrong frames 0; receiver CPU per trial off 91.6 ms on 64.8 ms, longest call on 567.1 ms
    e2e chan awgn x -12.00 seed 101 mode 100 trials 500: reached 281, delivered off 240 on 277 (gained 37 lost 0), wrong frames 0; receiver CPU per trial off 72.5 ms on 60.8 ms, longest call on 181.8 ms
    e2e chan ccir-poor x -15.90 seed 122 mode 100 trials 450: reached 314, delivered off 83 on 210 (gained 127 lost 0), wrong frames 0; receiver CPU per trial off 152.3 ms on 106.4 ms, longest call on 443.3 ms
    e2e chan ccir-poor x -16.90 seed 121 mode 100 trials 400: reached 309, delivered off 217 on 285 (gained 68 lost 0), wrong frames 0; receiver CPU per trial off 111.5 ms on 78.5 ms, longest call on 400.0 ms
    e2e chan ccir-poor x -17.90 seed 125 mode 100 trials 400: reached 340, delivered off 324 on 336 (gained 12 lost 0), wrong frames 0; receiver CPU per trial off 71.7 ms on 64.6 ms, longest call on 369.1 ms
    e2e chan itur-mdv x -15.90 seed 133 mode 100 trials 420: reached 266, delivered off 68 on 146 (gained 78 lost 0), wrong frames 0; receiver CPU per trial off 157.4 ms on 129.1 ms, longest call on 644.3 ms
    e2e chan itur-mdv x -16.90 seed 132 mode 100 trials 400: reached 293, delivered off 170 on 245 (gained 75 lost 0), wrong frames 0; receiver CPU per trial off 124.6 ms on 88.4 ms, longest call on 421.3 ms
    e2e chan itur-mdv x -17.90 seed 131 mode 100 trials 350: reached 293, delivered off 267 on 283 (gained 16 lost 0), wrong frames 0; receiver CPU per trial off 85.6 ms on 73.3 ms, longest call on 570.9 ms
