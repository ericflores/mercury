# CPU and decode times

`tools/run_cpu.sh`, one process at a time, 2026-12-02, on a shared 4-vCPU VM (Xeon 2.1 GHz) where another job's benches and integration sessions were running (load 4-7): thread CPU time, relative only.

## End to end, the switch off and on, the same bursts (`tools/cpu_summary.py`)

| run | bursts | CPU per burst off / on (ms) | both failed: bursts, loop runs, extra CPU per loop run (ms, mean / max) | longest call off: median / max (ms) | on: median / max (ms) | largest paired increase of the longest call (ms) |
|---|---|---|---|---|---|---|
| cpu_awgn_-12.5 | 300 | 85.8 / 69.1 | 30, 39, 4.9 / 33.0 | 4 / 395 | 4 / 247 | 29 |
| cpu_ccir-poor_-15.9 | 300 | 143.2 / 92.2 | 56, 87, 9.8 / 96.2 | 82 / 550 | 45 / 417 | 71 |
| cpu_itur-mdv_-16.9 | 300 | 130.4 / 90.5 | 33, 58, 11.3 / 64.9 | 45 / 475 | 44 / 489 | 105 |
| cpu_awgn_-8 | 100 | 63.3 / 63.8 | 0, 0, 0.0 / 0.0 | 42 / 74 | 42 / 70 | 24 |

    e2e chan awgn x -12.50 seed 103 mode 100 trials 300: reached 99, delivered off 24 on 69 (gained 45 lost 0), wrong frames 0; receiver CPU per trial off 85.8 ms on 69.1 ms, longest call on 247.3 ms
    e2e chan awgn x -8.00 seed 7 mode 100 trials 100: reached 100, delivered off 100 on 100 (gained 0 lost 0), wrong frames 0; receiver CPU per trial off 63.3 ms on 63.8 ms, longest call on 70.0 ms
    e2e chan ccir-poor x -15.90 seed 122 mode 100 trials 300: reached 209, delivered off 54 on 154 (gained 100 lost 0), wrong frames 0; receiver CPU per trial off 143.2 ms on 92.2 ms, longest call on 416.6 ms
    e2e chan itur-mdv x -16.90 seed 132 mode 100 trials 300: reached 218, delivered off 127 on 185 (gained 58 lost 0), wrong frames 0; receiver CPU per trial off 130.4 ms on 90.5 ms, longest call on 488.7 ms

## Reads mode on hopeless frames (MITER_REF=0, no controls)

    chan awgn x -12.75 seed 104 mode 100 trials 400 | no reads 288, reached 112, controls 0, reads over cap 0; it25.R3 vs rlsp25r.R3 differ on 0 reached frames, rlsp25k.R3 vs rlsp25r.R3 on 0
      ms50k.R1     ok    6/112 (5.4%)  ctrl passes 0/0  cpu on frames failing all 6.16 ms
      it25.R1      ok    0/112 (0.0%)  ctrl passes 0/0  cpu on frames failing all 3.86 ms
      it25.R2      ok   16/112 (14.3%)  ctrl passes 0/0  cpu on frames failing all 7.71 ms
      it25.R3      ok   33/112 (29.5%)  ctrl passes 0/0  cpu on frames failing all 11.57 ms
      st+it25.R3   ok   33/112 (29.5%)  ctrl passes 0/0  cpu on frames failing all 17.82 ms
    chan ccir-poor x -14.90 seed 123 mode 100 trials 300 | no reads 137, reached 163, controls 0, reads over cap 0; it25.R3 vs rlsp25r.R3 differ on 0 reached frames, rlsp25k.R3 vs rlsp25r.R3 on 0
      ms50k.R1     ok    7/163 (4.3%)  ctrl passes 0/0  cpu on frames failing all 6.19 ms
      it25.R1      ok   10/163 (6.1%)  ctrl passes 0/0  cpu on frames failing all 3.94 ms
      it25.R2      ok   18/163 (11.0%)  ctrl passes 0/0  cpu on frames failing all 7.89 ms
      it25.R3      ok   27/163 (16.6%)  ctrl passes 0/0  cpu on frames failing all 11.83 ms
      st+it25.R3   ok   27/163 (16.6%)  ctrl passes 0/0  cpu on frames failing all 17.98 ms

## Noise alone, 1800 s

    noise 1800 s seed 11 mode 100 loop off: reads 0, loop runs 0, frames 0, receiver CPU 5.941 s (0.33 % of real time), longest call 5.6 ms
    noise 1800 s seed 11 mode 100 loop on: reads 0, loop runs 0, frames 0, receiver CPU 5.721 s (0.32 % of real time), longest call 3.1 ms

Per read, from the two reads-mode runs (frames that failed everything; the
loop's CPU over the reads it ran on):

| run | frames failing everything | reads | loop per failed read | stock min-sum decode per read | frames the loop delivered: stock + loop CPU up to the pass, median / max |
|---|---|---|---|---|---|
| AWGN -12.75 dB | 79 | 117 (1.48 a frame) | 7.81 ms | 4.16 ms | 10.4 / 21.6 ms (27 frames) |
| CCIR Poor -10.95 dB | 136 | 205 (1.51 a frame) | 7.85 ms | 4.11 ms | 9.1 / 34.8 ms (20 frames) |

A whole stock read (dial-offset refinement, 320 FFTs, demapper, decoder)
costs more than its decode: the receiver's call that decodes a burst at
AWGN -8 dB took 42 ms (median, 100 bursts, max 74 ms).
