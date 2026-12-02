# The loop on the 2 kHz rung (mode 104) and the 500 Hz floor (mode 103)

`tools/run_modes.sh`: end to end, paired (the loop off and on, the same bursts), one point near each cliff, found with 30-60 trial probes of the reads mode (not kept). Delivered per burst sent; "reached": the receiver made a read of the burst.

| mode, channel | SNR3k (dB) | bursts | reached | off | on | gained / lost | wrong |
|---|---|---|---|---|---|---|---|
| m103_awgn_-15.25_s13 | -15.25 | 120 | 106 | 43 (35.8 %) | 84 (70.0 %) | +41 / -0 | 0 |
| m103_ccir-poor_-13.4_s14 | -12.41 | 120 | 107 | 55 (45.8 %) | 97 (80.8 %) | +42 / -0 | 0 |
| m104_awgn_-9.5_s11 | -9.50 | 200 | 192 | 66 (33.0 %) | 153 (76.5 %) | +87 / -0 | 0 |
| m104_ccir-poor_-19.4_s12 | -6.64 | 200 | 181 | 98 (49.0 %) | 137 (68.5 %) | +39 / -0 | 0 |

## CPU and longest receive calls (`tools/cpu_summary.py`, shared VM under load: relative)

| run | bursts | CPU per burst off / on (ms) | both failed: bursts, loop runs, extra CPU per loop run (ms, mean / max) | longest call off: median / max (ms) | on: median / max (ms) | largest paired increase of the longest call (ms) |
|---|---|---|---|---|---|---|
| m103_awgn_-15.25_s13 | 120 | 505.1 / 280.4 | 22, 64, 1.6 / 63.0 | 282 / 1414 | 138 / 1354 | 100 |
| m103_ccir-poor_-13.4_s14 | 120 | 391.9 / 217.1 | 11, 26, 7.1 / 105.0 | 191 / 1261 | 129 / 991 | 107 |
| m104_awgn_-9.5_s11 | 200 | 123.1 / 82.7 | 39, 103, 8.5 / 48.0 | 62 / 267 | 28 / 292 | 70 |
| m104_ccir-poor_-19.4_s12 | 200 | 96.0 / 78.5 | 47, 136, 11.5 / 38.9 | 38 / 292 | 26 / 358 | 159 |

## Logs

    e2e chan awgn x -15.25 seed 13 mode 103 trials 120: reached 106, delivered off 43 on 84 (gained 41 lost 0), wrong frames 0; receiver CPU per trial off 505.1 ms on 280.4 ms, longest call on 1354.3 ms
    e2e chan ccir-poor x -13.40 seed 14 mode 103 trials 120: reached 107, delivered off 55 on 97 (gained 42 lost 0), wrong frames 0; receiver CPU per trial off 391.9 ms on 217.1 ms, longest call on 990.5 ms
    e2e chan awgn x -9.50 seed 11 mode 104 trials 200: reached 192, delivered off 66 on 153 (gained 87 lost 0), wrong frames 0; receiver CPU per trial off 123.1 ms on 82.7 ms, longest call on 292.3 ms
    e2e chan ccir-poor x -19.40 seed 12 mode 104 trials 200: reached 181, delivered off 98 on 137 (gained 39 lost 0), wrong frames 0; receiver CPU per trial off 96.0 ms on 78.5 ms, longest call on 358.3 ms
