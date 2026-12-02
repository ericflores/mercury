# The MFSK demodulator-decoder loop, built: measured on the modem

Measured 2026-12-02 on `wip/mfsk-iterative` (from the development branch at
d7ce764d), for proposal 38 (`docs/improvements/38-decode-chain.md`). The
bench measurement this implements is `docs/MFSK-BICM-ID-FINDINGS.md`. Raw
summaries, scripts and how to regenerate: `docs/mfsk-iterative-results/`.

## Question

The bench found that a loop between the 32-FSK demapper and the decoder,
run on a payload read whose decode failed, moves the floor's 50 % point by
+0.90 dB on CCIR Poor, +0.88 dB on the 7 ms NVIS preset and +0.36 dB on
AWGN, with a Rayleigh log-MAP demapper and a sum-product decoder in double
precision (`rlsp25k.R3`). Built into the modem in float, behind a switch:
does it deliver the same, end to end with the real receiver, at what CPU,
and does the receiver keep up with real time? And does a metric that adapts
to the channel (phase 2) do better than the fixed Rayleigh one?

## Answer

**Yes: the modem's loop delivers exactly what the bench's did, on the same
reads, and the receiver with it on loses no frame.**

- On the bench's reads (same seeds, same bursts, same receiver: every count
  of the stock decode and of the bench's loop reproduced exactly), the
  modem's float implementation (`it25.R3`) gave the same verdict as the
  bench's double-precision loop with restarted messages (`rlsp25r.R3`) on
  **every one of 3,594 frames that reached the decoder**. 50 % point among
  those frames: **+0.36 dB** [0.32, 0.40] AWGN, **+0.91 dB** [0.83, 1.01]
  CCIR Poor, **+0.89 dB** [0.71, 1.05] NVIS.
- End to end, two real receivers fed the same samples (switch off, switch
  on), 8,440 bursts: the switch on delivered every frame the stock receiver
  did (lost 0) and 920 more, no wrong frame. 50 % point of the bursts
  sent: **+0.15 dB** [0.11, 0.22] AWGN, **+0.77 dB** [0.61, 0.95] CCIR
  Poor, **+0.65 dB** [0.53, 0.74] NVIS; 25 % point +0.25 / +0.81 / +0.72 dB
  (the bench's +0.25 / +0.81 / +0.72). End to end the floor is still
  acquisition-limited: at AWGN -12.5 dB two bursts in three give the
  decoder no read, and the loop cannot help those.
- CPU (thread time, a shared x86 VM under load): **7.8 ms per failed read**
  for the loop, against 4.1 ms for the stock decode of that read and about
  40 ms for the whole stock read; 10-14 ms per burst that fails everything
  (1.3-1.8 reads). The float implementation is about 3 times faster than
  the bench's double one (11-16 against 31-45 ms per hopeless frame, the
  same runs). Noise alone: no read in 1800 s, so the loop never ran and the
  idle CPU did not move (0.33 % and 0.32 % of a core).
- Real time: the decode runs in the receive worker, whose ring holds 30 s;
  the longest single receive call was already 0.40-0.55 s with the stock
  receiver (a failed burst read five or six times in one call) and the loop
  added at most 0.1 s to one burst's longest call (0.16 s on the 2 kHz
  rung; the 500 Hz floor's stock receiver holds a call up to 1.4 s). A
  frame the loop
  delivers comes out 9-10 ms later (median; at most 35 ms). Scaled to a
  Raspberry Pi 4 (an estimate, factor 4, see section 4): about 30 ms per
  failed read, at most about 0.4 s more on the worst burst, at most about
  0.15 s later delivery, inside the floor's 4.5 s decode allowance.
- Phase 2, a metric that adapts to the channel (a Rician one with the
  K-factor estimated per read): +0.53 dB on AWGN, like the steady metric,
  and 0.04-0.05 dB less than the Rayleigh metric on CCIR Poor and NVIS
  among reached frames (fresh seeds), inside the 0.05 dB bar; end to end
  0.08 dB [0.03, 0.13] worse than Rayleigh on CCIR Poor at the 50 % point
  of bursts sent and only 0.02 dB better on AWGN. **Not adopted**; kept as
  a patch with its measurements.

## What was built

Three files of one job each, and call sites in `modem/modem_mfsk.c`:
`modem/mfsk/mfsk_logmap.{c,h}` (the read's tone metrics and the exact
log-MAP demapper with priors), `modem/mfsk/mfsk_ldpc_sp.{c,h}` (the float
sum-product decoder), `modem/mfsk/mfsk_iter.{c,h}` (the loop between them
and its workspace); in `modem_mfsk.c` the switch, the backend wiring, an
adapter to the modem's CRC and one call in `mfsk_decode_at`.

- When a payload read's stock decode (max-log soft bits, normalized
  min-sum, 50 iterations) fails its CRC, and only then, the same read (its
  320 x 32 tone energies) goes round the loop. Each round demaps every
  symbol with the exact log-MAP rule on the Rayleigh likelihood
  ((E/N0) g/(1+g), g the tone SNR estimated from the read: the mean over
  +-8 symbols of strongest bin / N0 - 1, floor 0.3), with the decoder's
  extrinsic output of the round before as a prior on each bit (used for the
  other four bits of its symbol, never for its own output); decodes with
  sum-product (exact tanh rule, forward-backward products), 25 iterations,
  messages started afresh; checks the CRC exactly as the stock path does
  (`mfsk_frame_crc_ok`, session seed and all); stops at the first pass.
  3 rounds. `MFSK_ITER_ROUNDS` and `MFSK_ITER_ITERS` are compile-time
  constants whose comments cite the bench.
- Float throughout. Every buffer is allocated when the switch is on for an
  instance (about 170 kB, flat arrays: the Tanner graph in check order, a
  variable-to-edge index, the edge messages, the read's tone metrics); a
  decode allocates nothing. No static or global is written in the decode
  path.
- The demapper takes priors in slot order; a prior of +-500
  (`MFSK_ITER_PIN`) removes the tones that disagree (exp(-500) is 0 in
  float), so known bits can plug in (`mfsk_iter_decode`'s `pin`, per code
  position). Known-bit prediction itself is not here (`feat/known-bits`).
- The stock LLRs (`llr_di`) are left as they were, so HARQ combines what it
  did; the loop runs on single reads only, before the HARQ combination.
  A frame the loop delivered sets decode path 7, and `modem.c` writes
  `rx decode path 7 (mode 100, 100 bytes)` in the timing log, as the OFDM
  receiver's optional attempts do (paths 2-6).
- It acts on every MFSK mode the backend opens (the 1 kHz floor 100, the
  500 Hz floor 103, the 2 kHz rung 104; the measurement-only 16-tone 102
  too): they share the code, the read and the demapper. Measured on the
  floor (100) in full; on 103 and 104 a paired spot check, one point per
  channel near each cliff (`modes.md`): delivered per burst sent, off / on,
  mode 104 AWGN -9.5 dB 66 / 153 of 200, CCIR Poor -6.6 dB 98 / 137 of 200;
  mode 103 AWGN -15.25 dB 43 / 84 of 120, CCIR Poor -12.4 dB 55 / 97 of
  120; lost 0, no wrong frame. Mode 103's stock receiver already holds a
  call for up to 1.4 s on a failed burst; the loop added at most 0.11 s.

**The switch**: `[audio] rx_mfsk_iterative = true|false` and
`MERCURY_MFSK_ITERATIVE=1`, the environment winning when set (anything but
`1` switches it off). Off by default. Read once when an instance is opened
(`mfsk_be_open`) and kept in it; `mfsk_be_set_iterative()` sets one
instance (tests and bench tools). It is part of `MERCURY_RX_ALL` /
`rx_improvements`, like every receiver-only switch: it only adds attempts
on reads the stock decode failed, works against any peer (no wire change),
lost no frame in 8,440 paired bursts and costs about 8 ms of CPU per
failed read on x86, nothing on noise alone. Because `modem_mfsk.c`
does not link the OFDM backend, where the trial switch is resolved, the two
are combined in `mercury_engine.c` at start-up.

**With the switch off** nothing of it is allocated or runs; the only change
on the receive path is a NULL test per read (`h->iter`, and the test hook
`h->read_hook`). `tests/modem/test_mfsk_iterative.c` proves it on a fixed
set of bursts: with the switch off every payload read's verdict is the
stock demapper's and decoder's on that read's bins, recomputed in the test,
its LLRs bit for bit, and a frame comes out exactly when one of them
passed; with it on the receiver makes the same reads up to its first pass
and never loses a frame the stock one delivers.

## Method

`utils/mfsk_iter_bench` (built on demand):

- **`reads`**: the bench's method and generator, draw for draw
  (`docs/bicm-id-results/tools/bicm_bench.c`): per trial one floor burst
  (random 98-byte payload, plain CRC), peak 4000, AWGN in the real domain
  or one continuous Watterson process per run (`utils/chanutil`), a fresh
  stock receiver fed in `nin()` chunks; every payload read it makes handed
  to the tool through `mfsk_be_set_read_hook` and reported as failed, so
  the receiver makes every read a failing frame gets. Schedules applied to
  the reads in the receiver's order, each stopping at its first CRC pass:
  the stock verdict (`ms50k.R1`), the bench's loop ported unchanged in
  double (`rlsp25k`: messages kept, `rlsp25r`: restarted), the modem's
  loop (`it25`) and the modem as it runs with the switch on (`st+it25.R3`:
  per read the stock decode, then the loop). Same seeds as the bench:
  281-381 reached frames a point. A shuffled-symbol control on every
  reached frame (3,594). The bench's `summarize.py`, `crossings.py` and
  `false_accepts.py` read the output unchanged.
- **`e2e`**: the same bursts to two fresh receivers, the switch off and
  on, not force-failed, each fed the same samples in `nin()` chunks as
  `modem.c` does: delivered (bytes equal to those sent), reads, loop runs,
  thread CPU of each `rawdata_rx` call. The bench's points and seeds plus
  three points above them (AWGN -11.5 and -11.75, CCIR Poor -8 dB) to
  bracket the 50 % point of bursts sent; 8,440 bursts.
- **`noise`**: white noise alone, both receivers.
- 50 % and 25 % points: linear interpolation in dB between bracketing
  points; 95 % intervals from 400 paired bootstrap resamples of the trials
  within each point; the SNR of a point is the mean SNR3k of its reached
  frames, as the bench's.

## Results

### 1. The modem's loop against the bench's, on the same reads

Delivered among the frames that reached the decoder (a read of the burst
with raw BER < 0.35), %. `rlsp25k.R3` is the bench's headline schedule;
every number in its column and in the stock column equals
`docs/bicm-id-results/RESULTS.md`.

| channel, SNR3k (dB) | trials | reached | stock `ms50k.R1` | bench `rlsp25k.R3` (double, kept) | bench `rlsp25r.R3` (double, restarted) | modem `it25.R3` (float) | modem, switch on `st+it25.R3` |
|---|---|---|---|---|---|---|---|
| AWGN -12.00 | 500 | 281 | 240 (85.4) | 277 (98.6) | 277 (98.6) | 277 (98.6) | 277 (98.6) |
| AWGN -12.25 | 600 | 283 | 146 (51.6) | 262 (92.6) | 262 (92.6) | 262 (92.6) | 262 (92.6) |
| AWGN -12.50 | 920 | 312 | 57 (18.3) | 225 (72.1) | 224 (71.8) | 224 (71.8) | 224 (71.8) |
| AWGN -12.75 | 1100 | 308 | 9 (2.9) | 85 (27.6) | 84 (27.3) | 84 (27.3) | 84 (27.3) |
| CCIR Poor -9.01 | 400 | 309 | 217 (70.2) | 289 (93.5) | 289 (93.5) | 289 (93.5) | 289 (93.5) |
| CCIR Poor -9.94 | 450 | 314 | 83 (26.4) | 215 (68.5) | 220 (70.1) | 220 (70.1) | 220 (70.1) |
| CCIR Poor -10.95 | 550 | 297 | 11 (3.7) | 66 (22.2) | 62 (20.9) | 62 (20.9) | 62 (20.9) |
| CCIR Poor -11.92 | 650 | 282 | 2 (0.7) | 6 (2.1) | 6 (2.1) | 6 (2.1) | 6 (2.1) |
| NVIS -7.99 | 350 | 293 | 267 (91.1) | 285 (97.3) | 285 (97.3) | 285 (97.3) | 285 (97.3) |
| NVIS -8.98 | 400 | 293 | 170 (58.0) | 249 (85.0) | 248 (84.6) | 248 (84.6) | 248 (84.6) |
| NVIS -9.95 | 500 | 312 | 80 (25.6) | 173 (55.4) | 175 (56.1) | 175 (56.1) | 175 (56.1) |
| NVIS -10.94 | 620 | 310 | 9 (2.9) | 63 (20.3) | 60 (19.4) | 60 (19.4) | 60 (19.4) |

- **Float against double**: `it25.R3` and `rlsp25r.R3` differ on **0 of
  3,594** reached frames (and per round: R1, R2 and R3 identical
  everywhere). Kept against restarted messages, in double: 31 frames differ
  either way, net within a frame or two per point, as the bench found.
- **The stock decode first changes nothing here**: `st+it25.R3` delivers
  what `it25.R3` does at every point (the loop's round 1 alone is worse
  than the stock decode on AWGN, -0.14 dB, but the modem runs it only on
  reads the stock decode failed).

50 % point among reached frames, shift against the stock decode, 95 %
bootstrap:

| schedule | AWGN | CCIR Poor | NVIS (itur-mdv) |
|---|---|---|---|
| stock `ms50k.R1` | -12.26 dB | -9.44 dB | -9.22 dB |
| modem loop, 1 round (`it25.R1`) | -0.14 [-0.17, -0.10] | +0.15 [+0.10, +0.21] | +0.16 [+0.10, +0.26] |
| 2 rounds (`it25.R2`) | +0.20 [+0.16, +0.26] | +0.71 [+0.61, +0.80] | +0.68 [+0.52, +0.88] |
| 3 rounds (`it25.R3`) | **+0.36** [+0.32, +0.40] | **+0.91** [+0.83, +1.01] | **+0.89** [+0.71, +1.05] |
| switch on (`st+it25.R3`) | +0.36 [+0.32, +0.40] | +0.91 [+0.83, +1.01] | +0.89 [+0.71, +1.05] |
| bench `rlsp25k.R3` | +0.36 [+0.32, +0.41] | +0.90 [+0.81, +1.00] | +0.88 [+0.70, +1.05] |

### 2. End to end, real receivers, paired

The same bursts to a receiver with the switch off and one with it on.
Delivered per burst sent (and among reached). Burst by burst, on all
7,040 bursts at the bench's seeds, the switch-on receiver delivered exactly
what `st+it25.R3` predicts from the force-failed reads, and the switch-off
one what the stock decode does.

| channel, SNR3k (dB) | bursts | reached | off | on | gained / lost | wrong |
|---|---|---|---|---|---|---|
| AWGN -11.50 | 500 | 367 | 360 (72.0 %) | 363 (72.6 %) | +3 / -0 | 0 |
| AWGN -11.75 | 500 | 313 | 303 (60.6 %) | 307 (61.4 %) | +4 / -0 | 0 |
| AWGN -12.00 | 500 | 281 | 240 (48.0 %) | 277 (55.4 %) | +37 / -0 | 0 |
| AWGN -12.25 | 600 | 283 | 146 (24.3 %) | 262 (43.7 %) | +116 / -0 | 0 |
| AWGN -12.50 | 920 | 312 | 57 (6.2 %) | 224 (24.3 %) | +167 / -0 | 0 |
| AWGN -12.75 | 1100 | 308 | 9 (0.8 %) | 84 (7.6 %) | +75 / -0 | 0 |
| CCIR Poor -7.99 | 400 | 340 | 324 (81.0 %) | 336 (84.0 %) | +12 / -0 | 0 |
| CCIR Poor -9.01 | 400 | 309 | 217 (54.2 %) | 289 (72.2 %) | +72 / -0 | 0 |
| CCIR Poor -9.94 | 450 | 314 | 83 (18.4 %) | 220 (48.9 %) | +137 / -0 | 0 |
| CCIR Poor -10.95 | 550 | 297 | 11 (2.0 %) | 62 (11.3 %) | +51 / -0 | 0 |
| CCIR Poor -11.92 | 650 | 282 | 2 (0.3 %) | 6 (0.9 %) | +4 / -0 | 0 |
| NVIS -7.99 | 350 | 293 | 267 (76.3 %) | 285 (81.4 %) | +18 / -0 | 0 |
| NVIS -8.98 | 400 | 293 | 170 (42.5 %) | 248 (62.0 %) | +78 / -0 | 0 |
| NVIS -9.95 | 500 | 312 | 80 (16.0 %) | 175 (35.0 %) | +95 / -0 | 0 |
| NVIS -10.94 | 620 | 310 | 9 (1.5 %) | 60 (9.7 %) | +51 / -0 | 0 |

| level | AWGN | CCIR Poor | NVIS |
|---|---|---|---|
| 50 % of bursts sent, off / on | -11.96 / -12.12 dB | -9.12 / -9.90 dB | -8.76 / -9.41 dB |
| shift, 95 % bootstrap | **+0.15** [+0.11, +0.22] | **+0.77** [+0.61, +0.95] | **+0.65** [+0.53, +0.74] |
| 25 % of bursts sent, shift | +0.25 [+0.20, +0.29] | +0.81 [+0.72, +0.89] | +0.72 [+0.60, +0.82] |
| 50 % of reached, shift | +0.36 [+0.32, +0.41] | +0.91 [+0.82, +1.01] | +0.89 [+0.72, +1.07] |

The shift per burst sent is smaller than among reached frames because at
the floor's cliff acquisition, which the loop does not touch, removes a
large share of the bursts (AWGN: 44 % of bursts give no read at -12 dB,
66 % at -12.5 dB): the loop moves the decoder's curve, and the delivered
curve is the product of the two. On AWGN the stock receiver's 50 % point
per burst sent (-11.96 dB) lies where acquisition is still losing a third
of the bursts, so the decoder's +0.36 dB shows as +0.15 there.

### 3. CPU

Thread CPU time (`CLOCK_THREAD_CPUTIME_ID`) on a 4-vCPU Xeon VM at 2.1 GHz
shared with another job's benches and sessions (load 4-7), one process of
this measurement at a time (`tools/run_cpu.sh`, `cpu.md`): relative, not
absolute.

| what | AWGN -12.75 dB | CCIR Poor -10.95 dB |
|---|---|---|
| loop, per failed read | 7.81 ms | 7.85 ms |
| stock min-sum decode, per read | 4.16 ms | 4.11 ms |
| loop, per burst that fails everything (reads a burst) | 11.6 ms (1.48) | 11.8 ms (1.51) |
| a frame the loop delivered: stock and loop CPU up to the pass, median / max | 10.4 / 21.6 ms | 9.1 / 34.8 ms |

The stock decode is the smaller part of a read: the call that decoded a
burst at AWGN -8 dB (one read, no loop) took 42 ms (median of 100, max 74),
most of it the dial-offset refinement and the 320 symbol FFTs. So the loop
adds about a fifth to the cost of a read that fails.

Per burst, end to end (switch off / on, the same bursts): AWGN -12.5 dB
85.8 / 69.1 ms, CCIR Poor -9.94 dB 143.2 / 92.2 ms, NVIS -8.98 dB
130.4 / 90.5 ms, AWGN -8 dB 63.3 / 63.8 ms. **At the cliff the receiver
with the loop spends less**: a frame it decodes ends that burst's reads,
where the stock receiver goes on reading a burst it failed (the clock
search, the postamble anchor, the gap search). On bursts both fail, each
loop run added 5-11 ms on average.

Noise alone (white, at the level a -12 dB burst meets, 1800 s): no payload
read at all, with the loop off or on, so it never ran; receiver CPU 0.33 %
and 0.32 % of a core.

### 4. Real time

- **Where the time goes.** The MFSK decode runs inside `rawdata_rx` in the
  plane's receive worker (`modem.c`, `rx_worker_thread`), whose ring holds
  the ladder's longest burst plus 3 s (30 s). A long call delays the
  worker; the ring absorbs it; audio is dropped only if a call outlasts the
  ring.
- **Longest single call** (the time the worker is held), over the bursts
  of the CPU runs: stock 395-550 ms (a failed burst read five or six times
  in one call by the gap search), with the loop 247-489 ms (it decodes
  more bursts, which ends their reads); the largest increase of one burst's
  longest call, paired, was 105 ms (NVIS). Nothing was late enough to
  matter against a 30 s ring, and nothing was dropped (the tool feeds the
  receiver directly; `modem.c`'s ring was not exercised here, see
  section 6 for sessions).
- **Delivery delay.** A frame the loop delivers comes out after the stock
  decode and the loop on the reads before it and on its own: 9-10 ms of CPU
  (median), at most 35 ms here. The floor's turn timing allows a decode to
  end 4.5 s after the keydown (`D_MFSK_MS`, carousel.c), measured on the
  air at about 3.7 s.
- **The instance lock.** A transmission on the same MFSK mode waits for a
  decode in progress on the pooled instance; in a session a station
  answers only after it has decoded (or failed) the peer's burst anyway.
- **On a Raspberry Pi 4 (an estimate, not a measurement).** The Pi 4 has
  been timed decoding a 1 kHz floor frame in 0.16 s
  (`docs/CAROUSEL-ARQ.md`); the same call here took 42 ms (median), a
  factor of about 4 (2.2 against this run's slowest decode call). Scaled by
  4: about 30 ms per failed read; a frame the loop delivers at most about
  0.15 s later, still inside the 0.8 s between 3.7 s and the allowance;
  the worst burst's longest call up to about 0.4 s longer, against a 30 s
  ring. The loop is float transcendental arithmetic (expf, logf: about a
  million a failed read), which the Pi's Cortex-A72 may do relatively
  slower than the FFT work the factor was taken from; a factor of 5 does
  not change the conclusion. It should be timed on a Pi before the switch
  is recommended there.

### 5. False accepts

- **Real reads**: no wrong frame passed in any schedule over 3,607 frames
  with reads (reads mode) or 8,440 bursts each way (end to end).
- **Shuffled-symbol controls** (the best read's symbols permuted: its
  energy statistics, no codeword): 3,594 controls, 10,782 CRC checks per
  loop family (3 rounds each): **one wrong pass**, the same word for every
  loop family on one CCIR Poor control at -11.92 dB, double and float
  alike: the control the bench reported. Expected at 2^-16 a check: 0.16
  per family. The stock decode: 0 in 3,594 checks.
- A failed read now costs 1 + 3 CRC checks instead of 1, so the
  false-accept exposure of a read that fails everything rises about four
  times (about 1.5e-5 to 6e-5 per such read at 2^-16 a check, the session
  seed included); every frame the modem hands up still carries the CRC-16,
  and the carousel's block CRC-32 behind it. These controls resolve about
  3e-4 per read, not 1e-5. Noise alone (section 3) gave the decoder no read
  in 1800 s, so no check at all.

### 6. Sessions and tests

- **Integration suite** (`make integration-test`, two real stations over
  simulated audio): with the switch off, ok, 48 passed, 8 skipped, 1541 s
  (the build of the first commit, d598b4a3, before the move into files of
  their own); with `MERCURY_MFSK_ITERATIVE=1` in both stations, ok, 48
  passed, 8 skipped, 1539 s (the final build). The suite's floor tests
  (connects on the MFSK floor at both bandwidths, aborts and disconnects
  on the floor) ran with the loop on.
- **Floor sessions with a mixed peer** (`sessions.md`,
  `tools/run_sessions.sh`): 300 bytes A to B, the forward path CCIR Poor
  near the floor's cliff, the reverse clean, the loop on in one station
  only, two seeds each way: **4 of 4 completed** (134-393 s). In one of
  them (seed 2, the loop on in the receiving station, the 1 kHz floor at
  -9.0 to -9.6 dB by B's estimate) the loop delivered one of B's six data
  frames, `rx decode path 7 (mode 100, 100 bytes)` in its timing log; in
  the seed-1 sessions the connect fell to the 500 Hz floor, which at that
  level is 3 dB above its own cliff, and the stock decode took every frame.
  The tests/sim simulator does not run the modem (it delivers frames from
  an SNR model), so it cannot exercise the loop: the integration harness is
  where a floor session runs it.
- **Unit tests**, on the final code: `make -C tests test` passed (69
  binaries, 0 failures); `make -C tests SANITIZE_ASAN_UBSAN=1 test` passed
  (0 failures, no sanitizer report); `test_mfsk_iterative` under
  ThreadSanitizer: 8 tests passed in 22.8 s of CPU with the lighter trial
  counts, no report (`test_mfsk_modem`, unchanged, 3 min 11 s there).

## Phase 2: a metric that adapts to the channel

The bench found each fixed metric losing on the other kind of channel: the
steady (Rician, K infinite) one +0.55 dB on AWGN and -0.13 / -0.17 dB on
fading, the Rayleigh one +0.36 / +0.90 / +0.88 dB. The bar set for an
adaptive one: within 0.05 dB of the better of the two on every channel.

**Built**: a Rician metric whose K-factor is estimated per read from the
moments of the strongest bins (`read_kfactor` in the patch): for a
Rician tone of mean SNR g the strongest-bin energy over N0 has mean 1 + g
and variance (1 + d)(1 + 2g - d), d = g/(K+1) the fading power, so the
read's mean and variance give d and K; then per symbol, with the windowed
g, the metric (E/N0)(1 - 1/v) + log I0(2 sqrt((E/N0) s2)/v), s2 = gK/(K+1),
v = 1 + g/(K+1) (Rayleigh at K = 0, steady at K infinite). The K costs one
pass over 320 numbers and a log I0 per tone, once per read: the loop's CPU
did not move (`it25` and `ia25` within the noise of the runs). It is kept
as a patch, `docs/mfsk-iterative-results/phase2_k_metric.diff` (the metric
in `mfsk_logmap.c` as the loop's default, `MFSK_LOGMAP_RAYLEIGH` selectable,
and a unit test: K large on a steady tone, small under Rayleigh fades, the
LLRs against the definition in double), because it was **not adopted**.

**How it was chosen.** The first version normalised each symbol's energy
by its own window's 1 + g before taking the moments. On 60 trials of three
main points (AWGN -12.5, CCIR Poor -9.9, NVIS -9.9 dB) it read CCIR Poor as
K 5-10 and delivered 21 of 39 there against the Rayleigh loop's 29; taking
the whole read's moments instead (the slow fading the window follows is
fading too) gave 29 of 39, and 13 of 16 on AWGN (Rayleigh 11, steady 13).
Those 180 trials are part of the main-seed runs below, so the choice was
then checked on fresh seeds, by a rule written down before their results
were looked at (`phase2_fresh_crossings.md`): adopt only if, on the fresh
seeds alone, the K metric's 50 % point is within 0.05 dB of the better of
the Rayleigh and the steady metric (both 25 iterations) on every channel.

**Main seeds** (the bench's reads, `phase2_main_*.md`; the K metrics
computed by the tool in double): 50 % point among reached frames, shift
against the stock decode.

| metric (3 rounds) | AWGN | CCIR Poor | NVIS |
|---|---|---|---|
| Rayleigh (`it25`, phase 1) | +0.36 [+0.32, +0.40] | **+0.91** [+0.82, +1.01] | **+0.89** [+0.71, +1.05] |
| steady, 25 iterations (`lm25`) | **+0.53** [+0.48, +0.58] | -0.15 [-0.21, -0.10] | -0.22 [-0.31, -0.11] |
| steady, 50 iterations (`lm50`, the bench's `lmsp50k`) | +0.55 [+0.50, +0.59] | -0.17 [-0.23, -0.11] | -0.20 [-0.30, -0.10] |
| K per read, window-normalised (`ad25`) | +0.53 [+0.48, +0.58] | +0.45 [+0.35, +0.58] | +0.48 [+0.36, +0.63] |
| K per read, the read's moments (`ag25`) | +0.53 [+0.48, +0.58] | +0.86 [+0.77, +0.97] | +0.86 [+0.68, +1.02] |
| `ag25` against the better fixed metric, paired | 0.00 (steady 25; -0.01 [-0.03, +0.00] against steady 50) | -0.05 [-0.09, -0.01] | -0.03 [-0.08, +0.01] |

**Fresh seeds** (402-405, 421-423, 431-434, the main points' trial counts,
3,235 reached frames; `ia25` is the modem's float implementation, which
gave `ag25`'s verdict on every one of them):

| metric | AWGN | CCIR Poor | NVIS |
|---|---|---|---|
| stock, 50 % point | -12.25 dB | -9.47 dB | -9.29 dB |
| Rayleigh (`it25`) | +0.35 [+0.31, +0.37] | **+0.85** [+0.76, +0.94] | **+0.82** [+0.69, +0.96] |
| steady (`lm25`) | **+0.53** [+0.47, +0.55] | -0.21 [-0.31, -0.14] | -0.15 [-0.23, -0.08] |
| K per read (`ia25`) | +0.53 [+0.47, +0.55] | +0.81 [+0.72, +0.91] | +0.77 [+0.65, +0.90] |
| `ia25` against the better, paired | **0.00** | **-0.04** [-0.07, -0.01] | **-0.05** (-0.045) [-0.08, -0.01] |

By that rule it passes, narrowly: within 0.05 dB on every channel (0.000,
0.040, 0.045 dB). It is a trade, not a free gain: +0.17 dB on AWGN against
the Rayleigh loop ([+0.14, +0.21], both seed sets), and 0.03-0.05 dB lost
on the two fading presets. **End to end it fails the bar on CCIR Poor.**
The same bursts as section 2 through a build with the patch, the switch on
(`e2e_k_tables.md`, 4,820 bursts, lost 0, no wrong frame), against the
Rayleigh build, 50 % point of the bursts sent, paired:

| channel | K metric | Rayleigh | K minus Rayleigh, 95 % bootstrap |
|---|---|---|---|
| AWGN | -12.13 dB | -12.12 dB | **-0.02** [-0.05, -0.00] (K better) |
| CCIR Poor | -9.82 dB | -9.90 dB | **+0.08** [+0.03, +0.13] (K worse) |
| NVIS | -9.40 dB | -9.42 dB | **+0.03** [+0.00, +0.06] (K worse) |

Per burst sent the AWGN gain nearly vanishes (at that 50 % point both loops
already decode almost every frame that reaches them: what is lost is
acquisition), and the same few frames lost on fading weigh more against a
flatter curve. The loss on fading is systematic: at every fading point of
both seed sets the K metric delivered 2-10 frames fewer than the Rayleigh
one and never more (`phase2_main_tables.md`, `phase2_fresh_tables.md`).
**Not adopted**: the brief's condition is a necessary one and the
end-to-end check, run after the rule was written, does not meet it on
CCIR Poor; the floor works mostly on fading paths, where the fixed Rayleigh
metric is the better one by every measure here; and the one wrong frame a
loop passed on real reads in phase 2 came from it (below). The loop keeps
the Rayleigh metric. A metric that adapts would have to read a faded
symbol's tone better than the strongest bin does (below) before it is
worth another try. What the K estimate saw (first read of each burst): on AWGN 90-93 % of
the reads came out at K infinite (the steady metric exactly) and the rest
above 3; on CCIR Poor and NVIS 89-94 % under 3 and 36-41 % under 1. The
strongest bin of a faded symbol is often a noise peak, which reads the
channel a little steadier than it is: the likely cause of the small loss
there.

False accepts with the K metric: no wrong pass on 1,722 shuffled-symbol
controls (every fourth reached frame, 5,166 checks); on real reads one
wrong frame in 6,957 frames with reads (CCIR Poor -11.0 dB, main seeds),
where the Rayleigh loop had none in the same reads, and the stock decode
itself passed one wrong frame on the fresh seeds (NVIS -9.4 dB) that the
switch-on receiver then delivered too, stock first. The steady metric at
50 iterations also passed one (NVIS -11.4 dB). These are at the CRC-16's
expected rate (a few checks per failed read, 2^-16 each), not a sign of a
weaker check; each is a single event.



## Caveats

- Bench and simulator only, on x86-64; nothing on the air, nothing on a
  Raspberry Pi (the Pi figures are scaled estimates, labelled).
- One seed per point (two at three points), the bench's; the bootstrap
  intervals cover frame sampling within points, not the interpolation
  between points 0.25 dB (AWGN) or about 1 dB (fading) apart.
- HARQ off, plain CRC (a session seed changes nothing in the check's
  strength); no carrier offset, clock error, impulse noise or clipping
  injected; bursts at peak 4000.
- Measured in full on the 1 kHz floor (mode 100). On the 500 Hz floor
  (103) and the 2 kHz rung (104), on which the loop also acts, one point a
  channel, 120-200 bursts: it added frames and lost none, but no 50 % point
  was measured there.
- The read hook (`mfsk_be_set_read_hook`) is a NULL-checked per-instance
  callback for tests and bench tools; the "reads" mode depends on it, the
  end-to-end mode only counts with it.
- CPU is thread time on a 4-vCPU VM shared with another job (load 2-7):
  relative. The Pi 4 figures are scaled from one documented Pi decode
  time, not measured.
- The measurements were made on the code of the first commit (d598b4a3,
  the loop in one file); the demapper and decoder then moved into files
  of their own (4353279f) with no change in what is computed: the unit
  test prints the same numbers and the tool gives the same verdict on
  every schedule of 150 reads-mode trials and the same delivery on 150
  end-to-end bursts.
- The loop runs on single reads; a HARQ combination of repeated copies
  (CALLs) is still decoded by the stock decoder alone.
- False accepts: the controls resolve about 3e-4 per read; real
  noise-only reads never occurred (no read in 1800 s of noise), and a
  wrong-session control was not run.
- Phase 2's metric was chosen after a small exploration on data that is
  part of the main-seed runs; the fresh-seed check and the end-to-end
  check were made after it.

## Reproducing

`docs/mfsk-iterative-results/README.md`.
