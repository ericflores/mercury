# BICM-ID, known bits and OSD on the MFSK floor: first measurement

Measurement and bench prototype only, 2026-12-02, for proposal 38
(`docs/improvements/38-decode-chain.md`). Scratch worktree of the development
branch at ccdcf314 (`tree/`, detached, removed at the end). Nothing in
`/home/user/mercury` was changed, nothing was committed or pushed. The only
change to the modem is an 11-line scratch hook in the worktree's
`modem/modem_mfsk.c` (`scratch_instrumentation.diff`, every line marked
`BICM scratch`).

## Short answer

- **BICM-ID clears the spec's bar on the 32-FSK floor, but only with a
  log-MAP demapper fed by a sum-product decoder, and only if the demapper's
  metric fits the channel.** At the 50 % point of frames that reach the
  decoder, 3 rounds: AWGN **+0.55 dB** [0.50, 0.60] (Rician metric, 50
  inner iterations, `lmsp50k.R3`); CCIR Poor **+0.90 dB** [0.81, 1.00] and
  NVIS (itur-mdv) **+0.88 dB** [0.70, 1.05] (Rayleigh metric, 25 inner
  iterations, `rlsp25k.R3`). Each metric does worse on the other channel
  kind (Rician on fading -0.13/-0.17 dB; Rayleigh on AWGN +0.36 dB, under
  the bar); run the Rayleigh loop and then, if it fails, the Rician one
  (`rlsp25k.R3|lmsp50k.R3`): +0.55 / +0.90 / +0.88 dB.
- With **the modem's own soft bits and decoder** (max-log on its square-law
  metric, normalized min-sum) the loop gives only +0.29 (AWGN), +0.31 (CCIR)
  and +0.39 dB (NVIS): under the bar. A log-MAP Rayleigh demapper with the
  modem's min-sum (`rlms25k.R3`) gives +0.39 / +0.69 / +0.67 dB for about
  twice today's CPU on a failing frame.
- The gain is mostly the **loop**, not the better demapper or decoder alone:
  round 1 of the same schedules gives -0.35 to +0.25 dB (the Rayleigh one
  +0.24/+0.25 dB on fading), sum-product on today's soft bits -0.20 to
  +0.10 dB. The receiver's own SNR estimate costs little: with the tone SNR
  read off the tones sent (genie, labelled) the recommended loops change by
  -2 to +4.5 points of delivery at one point per channel.
- **Rounds**: 2 rounds give 0.2-0.7 dB, the third adds 0.15-0.2 dB more,
  and the loop has not saturated: a 4th and 5th round add 3-11 points of
  delivery more at the one point per channel tried (5 rounds were not in the
  spec; no 50 % point measured for them).
  **Inner iterations**: 15-25 per round are enough (50 adds <= 0.06 dB).
  **Keep or restart** the decoder's messages between rounds: no difference
  (within 0.01 dB everywhere); keeping them is not needed.
- **CPU** (thread CPU time on a shared, oversubscribed 4-vCPU VM: compare
  within this table only): a frame that fails everything costs 6.5-7 ms of
  decoding today, 30-38 ms with `rlsp25k.R3`, 94-118 ms with the
  Rayleigh-then-Rician chain, 118-160 ms with OSD-2 at K = 800 on top.
- **OSD-2** (accumulated-posterior basis, CRC as the check) is affordable at
  K = 800 (72 ms a run here, under the 200 ms bar) but recovers only the
  frames with <= 2 errors in an 800-position basis (median 15-24): +0.03 dB
  after today's decoder on AWGN, +0.27/+0.29 dB on CCIR/NVIS, +0.0-0.1 dB
  after the best loop.
- **Known bits**: control frames on the floor are 14 bytes zero-padded to 98,
  so a receiver that assumes "ACCEPT" knows 753 of 784 payload bits (POLL to
  a control-deaf peer: 709). Pinned in the demapper and the decoder, every
  such frame that reached the decoder decoded (ACCEPT 997 of 997, 996 in
  round 1; POLL 721 of 721, 720 in round 1; ~0.6-0.9 ms, 3-8 iterations)
  at AWGN -12.5/-13, CCIR Poor -12 and NVIS -11 dB, where today decodes
  0-16 % of them: their 50 % point is below the floor's acquisition
  limit, so delivery becomes acquisition (22-51 % of bursts there).
- **End to end the floor is acquisition-limited**: at AWGN -12.5 dB 66 % of
  bursts never give the decoder a read. The 25 % point of delivery per burst
  moves 0.35 dB (AWGN), 0.81 dB (CCIR) and 0.72 dB (NVIS) with the chain.

## The floor, checked

- **One code for every floor frame.** `mfsk_be_open` (`modem/modem_mfsk.c`)
  sets `h->code = &mfsk_ldpc_8_16` for every MFSK mode: N = 1600, K = 800,
  rate 1/2, a 100-byte frame (98 bytes and the CRC16, CCITT-FALSE over the 98
  bytes, XORed with the session seed). Data and control frames use it; there
  is no per-frame rate. Rate 1/16 (K = 100, `mfsk_ldpc_1_16`) is in the tree
  but unused; it was measured through a scratch switch (`BICM_CODE=1`, read
  by the scratch modem and the tool): 12-byte frame, 10 payload bytes.
- **Modulation.** 32 tones, 5 bits a symbol, Gray labels, 320 payload
  symbols, tones hopped 13 a symbol, a pseudo-random interleaver over the
  1600 slots (`mfsk_interleave_init`). `mfsk_demod`: per symbol the noise
  variance N0 = mean of the 31 weaker bins; bit LLR = (strongest tone with
  the bit 0 - strongest with 1) / (2 N0), clamped at +-5: **max-log on a
  square-law metric**. Its scale is a true LLR's only near a tone SNR of
  0 dB, while the cliff sits at about +7.5 to +10.5 dB per 31.25 Hz bin
  (SNR3k + 19.8 dB): harmless for min-sum, which is scale-invariant, not for
  sum-product (`sp50ml.R1` below). `mfsk_ldpc_decode_ws`: normalized min-sum, alpha
  0.75, 50 iterations, stops when the syndrome is zero; the CRC decides.
- **Code.** Info nodes of degree 3-8, the parity part an accumulator
  (degree 2), checks of degree 3-12, 6049 edges.
- **Control frames on the floor.** CALL and ACCEPT are DATAC16's 14 bytes,
  zero-padded to the 98 (`arq_fsm.c` `send_frame`); POLL, REQ and STATUS to a
  control-deaf peer go as `CTL_FLOOR_MARK` (0x07), the 14 bytes, then zeros
  (`carousel.c` `put_ctl`). With the certain bits of
  `docs/osd-known-bits-results/` (ACCEPT 81 of 112, mask
  `ecffffffffff0000f000ffffffff`; POLL's 37 always-right bits, mask
  `010000006c000007bfff001cff34`): ACCEPT 81 + 672 zero bits = **753 of 784**
  payload bits known (31 + 16 CRC bits free); POLL 8 + 37 + 664 = **709**
  (75 + 16 free). Data frames: none.

## Method

`tools/bicm_bench.c` (built by `tools/Makefile` against the scratch tree,
which carries the hook):

- **Frames.** Per trial one burst from the real backend (`preamble_tx`,
  `rawdata_tx`, `postamble_tx`), random payload with a correct plain CRC,
  scaled to peak 4000; 0.5 s plus 0-4 symbols of lead, 2 s of tail.
  Types: `data` (98 random bytes), `ctl` (14 random bytes in the ACCEPT
  layout, zeros), `poll` (0x07, 14 random bytes, zeros).
- **Channels.** AWGN added in the real domain at the burst's SNR3k (as
  `utils/rx_bench`); CCIR Poor (`ccir-poor`, 2 ms, 1 Hz) and the 7 ms NVIS
  preset (`itur-mdv`) through `utils/chanutil` with **one continuous fading
  process per run** (seeded), the whole buffer faded and noised, SNR3k the
  model's measurement corrected to the burst's span (SNR3k ~ -No - 25.9 dB
  at this scaling).
- **Receiver.** A fresh stock MFSK receiver per trial, fed in `nin` chunks.
  The hook hands the tool every payload read the receiver makes in
  `mfsk_decode_at` (the 320 x 50 depadded bins: the receiver's own timing,
  dial offset, sample-clock ratio and noise estimate) with the stock decode's
  verdict, and reports every read as failed, so the receiver makes every read
  it would make for a frame that fails (preamble, clock search, postamble).
  Each schedule is applied to the reads **in the receiver's order** and stops
  at its first CRC pass: what the modem would deliver with that schedule in
  `mfsk_decode_at`. A read is "of the burst" if the hard decisions of its
  LLRs have a raw BER < 0.35 against the codeword sent; a frame **reached
  the decoder** if it has such a read, **no read** = not acquired, **garbage
  only** = reads, none of the burst. Decoder statistics are over reached
  frames; schedules still run on every read (garbage reads included).
  Baseline check: the tool's `ms50k.R1` matched the stock receiver's
  verdict on every read of every run (0 mismatches; same functions, same
  floats).
- **Demappers** (exact bit LLRs over the 32 tones; a prior on a bit is used
  for the other four bits of its symbol, never for its own output):
  `ms` max-log on the modem's metric E/(2 N0), clamp 5 (round 1 = `mfsk_demod`
  itself); `lm` exact log-MAP on the non-coherent AWGN (Rician) likelihood
  log I0(2 sqrt(g E/N0)); `rl` exact log-MAP on the Rayleigh likelihood
  (E/N0) g/(1+g). g is the tone SNR **estimated by the receiver**: mean over
  +-8 symbols of (strongest bin / N0 - 1), floor 0.3.
- **Decoders**: the modem's min-sum (`ms`, `rlms`), or sum-product with the
  exact tanh rule (`sp`, `lmsp`, `rlsp`). Names: `rlsp25k.R3` = Rayleigh
  log-MAP, sum-product, 25 iterations a round, messages **k**ept between
  rounds (**r** = restarted), 3 rounds; `.R1` is the plain decode; `+osd` =
  OSD-2 after the last round; `A|B` = schedule A, then B if A fails. After a
  failed round the decoder's extrinsic (posterior minus the LLR it was given
  that round) goes back through the interleaver as the priors of the next
  demapping; the CRC is checked after every round.
- **OSD-2**: basis = the most reliable independent positions by the
  posteriors summed over every iteration of the rounds before it; candidates
  of order <= 2 scored by correlation discrepancy on the round-1 LLRs; the
  best one is accepted only if its CRC passes. Known bits are taken out of
  the code (K = 800 - known).
- **Known bits** pinned as certain: tones that disagree removed in the
  demapper, +-500 in the decoder, values those sent (a right prediction).
- **False-accept controls**: on every reached frame (every second one in the
  control-frame and rate-1/16 runs, none in the genie reruns) the best read's 320 symbols shuffled
  (the frame's own energy statistics, no codeword), every schedule run on it.
- **CPU**: `CLOCK_THREAD_CPUTIME_ID` around each schedule (demapping,
  decoding, CRC, OSD), -O2, on a 4-vCPU VM shared with another measurement
  job (load 3-7): **relative comparisons within these runs only**.
- **50 % points**: linear interpolation in dB between the bracketing points;
  95 % intervals from 400 paired bootstrap resamples of the frames within
  each point (`tools/crossings.py`). The SNR of a fading point is the mean
  measured SNR3k of its reached frames.

## Results

### Delivered among frames that reached the decoder (%)

| channel, SNR3k (dB) | trials | no read | reached | `ms50k.R1` | `ms50k.R1+osd` | `ms50k.R3` | `rlms25k.R3` | `lmsp50k.R3` | `rlsp25k.R3` | `rlsp25k.R3+osd` | `rlsp25k.R3\|lmsp50k.R3` |
|---|---|---|---|---|---|---|---|---|---|---|---|
| awgn -12.00 | 500 | 219 | 281 | 85.4 | 88.3 | 97.5 | 98.2 | 98.6 | 98.6 | 98.6 | 98.9 |
| awgn -12.25 | 600 | 316 | 283 | 51.6 | 56.5 | 86.6 | 93.6 | 96.5 | 92.6 | 92.6 | 96.8 |
| awgn -12.50 | 920 | 608 | 312 | 18.3 | 20.8 | 59.0 | 77.6 | 87.2 | 72.1 | 72.8 | 88.5 |
| awgn -12.75 | 1100 | 791 | 308 | 2.9 | 4.2 | 17.9 | 33.4 | 58.8 | 27.6 | 27.9 | 59.4 |
| awgn -13.00 | 1800 | 1418 | 381 | 0.0 | 0.0 | 2.1 | 6.6 | 23.1 | 2.6 | 2.6 | 23.1 |
| ccir-poor -9.01 | 400 | 89 | 309 | 70.2 | 81.6 | 83.8 | 91.6 | 63.8 | 93.5 | 94.8 | 93.5 |
| ccir-poor -9.94 | 450 | 134 | 314 | 26.4 | 39.8 | 41.1 | 58.6 | 20.4 | 68.5 | 73.9 | 68.5 |
| ccir-poor -10.95 | 550 | 253 | 297 | 3.7 | 6.7 | 8.1 | 14.1 | 4.0 | 22.2 | 24.9 | 22.2 |
| ccir-poor -11.92 | 650 | 367 | 282 | 0.7 | 1.1 | 1.1 | 1.4 | 1.1 | 2.1 | 2.1 | 2.1 |
| itur-mdv -7.99 | 350 | 56 | 293 | 91.1 | 94.2 | 94.9 | 96.2 | 85.0 | 97.3 | 97.6 | 97.3 |
| itur-mdv -8.98 | 400 | 106 | 293 | 58.0 | 70.6 | 73.0 | 81.2 | 52.2 | 85.0 | 88.1 | 85.0 |
| itur-mdv -9.95 | 500 | 187 | 312 | 25.6 | 32.7 | 37.5 | 48.1 | 20.8 | 55.4 | 59.9 | 55.4 |
| itur-mdv -10.94 | 620 | 307 | 310 | 2.9 | 5.2 | 7.1 | 13.9 | 3.2 | 20.3 | 22.6 | 20.3 |

Trials per point and counts of every schedule: `tables_main.md` (selected
schedules) and `tables_full.md` (all 58 data-frame schedules).

### 50 % point among reached frames, shift against today

| schedule | AWGN: 50 % point dB (shift [95 %]) | CCIR Poor | NVIS (itur-mdv) | end-to-end 25 % point shift, AWGN / CCIR / NVIS |
|---|---|---|---|---|
| `ms50k.R1` | -12.26 (+0.00 [+0.00, +0.00]) | -9.44 (+0.00 [+0.00, +0.00]) | -9.22 (+0.00 [+0.00, +0.00]) | +0.00 / +0.00 / +0.00 |
| `sp50ml.R1` | -12.06 (-0.20 [-0.24, -0.16]) | -9.55 (+0.10 [+0.07, +0.15]) | -9.31 (+0.09 [+0.05, +0.15]) | -0.15 / +0.08 / +0.07 |
| `lmsp50k.R1` | -12.36 (+0.10 [+0.07, +0.13]) | -9.23 (-0.22 [-0.29, -0.16]) | -8.87 (-0.35 [-0.44, -0.24]) | +0.09 / -0.18 / -0.28 |
| `rlsp50k.R1` | -12.16 (-0.10 [-0.13, -0.07]) | -9.68 (+0.24 [+0.18, +0.31]) | -9.47 (+0.25 [+0.18, +0.35]) | -0.07 / +0.23 / +0.19 |
| `ms50k.R1+osd` | -12.30 (+0.03 [+0.02, +0.05]) | -9.72 (+0.27 [+0.20, +0.35]) | -9.51 (+0.29 [+0.20, +0.40]) | +0.03 / +0.29 / +0.18 |
| `ms10k.R3` | -12.49 (+0.23 [+0.18, +0.28]) | -9.69 (+0.24 [+0.18, +0.31]) | -9.47 (+0.25 [+0.17, +0.36]) | +0.16 / +0.24 / +0.19 |
| `ms25k.R3` | -12.53 (+0.27 [+0.22, +0.32]) | -9.74 (+0.30 [+0.22, +0.38]) | -9.56 (+0.34 [+0.24, +0.46]) | +0.18 / +0.31 / +0.22 |
| `ms50k.R2` | -12.46 (+0.20 [+0.15, +0.25]) | -9.65 (+0.21 [+0.15, +0.27]) | -9.50 (+0.28 [+0.19, +0.40]) | +0.15 / +0.18 / +0.20 |
| `ms50k.R3` | -12.55 (+0.29 [+0.25, +0.34]) | -9.75 (+0.31 [+0.24, +0.39]) | -9.61 (+0.39 [+0.28, +0.52]) | +0.20 / +0.32 / +0.27 |
| `ms50r.R3` | -12.55 (+0.29 [+0.24, +0.33]) | -9.74 (+0.30 [+0.22, +0.38]) | -9.61 (+0.39 [+0.29, +0.52]) | +0.20 / +0.31 / +0.29 |
| `ms50k.R3+osd` | -12.56 (+0.30 [+0.26, +0.35]) | -10.06 (+0.62 [+0.51, +0.71]) | -9.84 (+0.62 [+0.46, +0.82]) | +0.21 / +0.60 / +0.50 |
| `rlms25k.R3` | -12.66 (+0.39 [+0.35, +0.44]) | -10.14 (+0.69 [+0.59, +0.80]) | -9.89 (+0.67 [+0.50, +0.85]) | +0.28 / +0.65 / +0.54 |
| `lmsp50k.R2` | -12.67 (+0.41 [+0.37, +0.46]) | -9.30 (-0.14 [-0.21, -0.09]) | -9.03 (-0.19 [-0.27, -0.11]) | +0.28 / -0.12 / -0.14 |
| `lmsp50k.R3` | -12.81 (+0.55 [+0.50, +0.60]) | -9.31 (-0.13 [-0.20, -0.09]) | -9.05 (-0.17 [-0.26, -0.09]) | +0.35 / -0.11 / -0.13 |
| `lmsp50k.R3+osd` | -12.82 (+0.56 [+0.51, +0.60]) | -9.93 (+0.49 [+0.37, +0.60]) | -9.74 (+0.52 [+0.40, +0.72]) | +0.35 / +0.52 / +0.41 |
| `rlsp10k.R3` | -12.58 (+0.31 [+0.27, +0.35]) | -10.26 (+0.82 [+0.73, +0.91]) | -10.02 (+0.80 [+0.62, +0.97]) | +0.22 / +0.74 / +0.65 |
| `rlsp15k.R3` | -12.61 (+0.35 [+0.30, +0.39]) | -10.29 (+0.85 [+0.76, +0.94]) | -10.10 (+0.88 [+0.71, +1.04]) | +0.24 / +0.77 / +0.71 |
| `rlsp25k.R2` | -12.47 (+0.21 [+0.16, +0.27]) | -10.17 (+0.72 [+0.62, +0.81]) | -9.92 (+0.70 [+0.54, +0.89]) | +0.16 / +0.67 / +0.56 |
| `rlsp25k.R3` | -12.62 (+0.36 [+0.32, +0.40]) | -10.34 (+0.90 [+0.81, +1.00]) | -10.10 (+0.88 [+0.70, +1.05]) | +0.25 / +0.81 / +0.72 |
| `rlsp25r.R3` | -12.62 (+0.36 [+0.32, +0.40]) | -10.35 (+0.91 [+0.83, +1.01]) | -10.11 (+0.89 [+0.71, +1.05]) | +0.25 / +0.81 / +0.72 |
| `rlsp50k.R3` | -12.63 (+0.37 [+0.33, +0.41]) | -10.37 (+0.93 [+0.84, +1.03]) | -10.16 (+0.94 [+0.78, +1.10]) | +0.26 / +0.83 / +0.77 |
| `rlsp50r.R3` | -12.63 (+0.37 [+0.33, +0.41]) | -10.38 (+0.93 [+0.84, +1.03]) | -10.16 (+0.94 [+0.78, +1.11]) | +0.26 / +0.84 / +0.76 |
| `rlsp25k.R3+osd` | -12.63 (+0.36 [+0.32, +0.41]) | -10.43 (+0.99 [+0.90, +1.09]) | -10.21 (+0.99 [+0.82, +1.15]) | +0.26 / +0.87 / +0.80 |
| `rlsp50k.R3+osd` | -12.63 (+0.37 [+0.33, +0.41]) | -10.43 (+0.99 [+0.91, +1.09]) | -10.22 (+1.00 [+0.84, +1.16]) | +0.26 / +0.87 / +0.81 |
| `rlsp25k.R3` then `lmsp50k.R3` | -12.81 (+0.55 [+0.51, +0.60]) | -10.34 (+0.90 [+0.81, +1.00]) | -10.10 (+0.88 [+0.70, +1.05]) | +0.35 / +0.81 / +0.72 |

### CPU and iterations at today's 50 % point

At the points nearest today's 50 % point: AWGN -12.25 dB (283 reached, 9
fail every schedule), CCIR Poor -9.94 dB (314, 75), NVIS -8.98 dB (293, 34).
Decode CPU per reached frame in ms (all reads the schedule processed), CPU
over the frames that every schedule failed, and decoder iterations per
reached frame (a sum-product iteration costs about 3-4 min-sum ones here).
Thread CPU time on the shared VM: compare within the table only.

| schedule | AWGN: CPU mean / failing all / iterations | CCIR Poor | NVIS |
|---|---|---|---|
| `ms50k.R1` (today) | 4.0 / 6.5 / 47 | 6.3 / 6.5 / 72 | 5.3 / 7.2 / 61 |
| `ms50k.R1+osd` | 56.9 / 118.1 / 47 | 100.5 / 118.0 / 69 | 70.8 / 129.8 / 54 |
| `ms50k.R3` | 6.7 / 20.4 / 75 | 16.6 / 20.5 / 181 | 12.0 / 22.6 / 133 |
| `rlms25k.R3` | 4.7 / 13.2 / 37 | 9.2 / 13.6 / 75 | 6.7 / 14.8 / 54 |
| `lmsp50k.R3` | 14.5 / 63.2 / 47 | 72.5 / 71.8 / 223 | 60.1 / 79.6 / 188 |
| `rlsp15k.R3` | 9.5 / 20.1 / 29 | 14.0 / 22.5 / 40 | 11.0 / 25.1 / 32 |
| `rlsp25k.R3` | 12.5 / 30.6 / 41 | 19.8 / 34.7 / 61 | 14.0 / 38.0 / 44 |
| `rlsp50k.R3` | 19.6 / 59.7 / 71 | 32.5 / 65.2 / 108 | 23.0 / 70.8 / 78 |
| `rlsp25k.R3+osd` | 23.5 / 142.8 / 41 | 54.1 / 145.8 / 57 | 38.6 / 159.5 / 44 |
| `rlsp25k.R3` then `lmsp50k.R3` | 16.1 / 93.8 / 54 | 43.6 / 106.5 / 136 | 26.7 / 117.7 / 85 |

A failed fading frame has 2-3 reads (the receiver's clock search and
postamble anchor), an AWGN one usually 1, so a frame's cost is the
schedule's cost per read times that.

### OSD-2 at K = 800

Every OSD-2 run at K = 800 was enumerated (C(800,2) = 319,600 candidates):
71-74 ms per run (per-run means of the main runs, 18,006 runs), under the spec's 200 ms
bar on this machine (Pi 4 not measured, expect several times slower). One
run per failed read. Over every reached frame of the main runs:

| OSD-2 after | channel | frames failing before OSD | recovered by OSD-2 | median basis errors (best read) | 50 % shift without / with OSD |
|---|---|---|---|---|---|
| `ms50k.R1` (today) | AWGN | 1113 | 34 (3.1 %) | 21 | 0 / +0.03 dB |
| | CCIR Poor | 889 | 87 (9.8 %) | 22 | 0 / +0.27 dB |
| | NVIS | 682 | 75 (11.0 %) | 15 | 0 / +0.29 dB |
| `ms50k.R3` | AWGN / CCIR / NVIS | 799 / 787 / 577 | 14 / 80 / 66 | 20 / 22 / 15 | +0.29 / +0.31 / +0.39 -> +0.30 / +0.62 / +0.62 dB |
| `rlsp25k.R3` | AWGN / CCIR / NVIS | 706 / 626 / 438 | 3 / 29 / 31 | 23 / 24 / 17 | +0.36 / +0.90 / +0.88 -> +0.36 / +0.99 / +0.99 dB |
| `lmsp50k.R3` | AWGN / CCIR / NVIS | 474 / 925 / 731 | 9 / 184 / 198 | 22 / 15 / 9 | +0.55 / -0.13 / -0.17 -> +0.56 / +0.49 / +0.52 dB |

OSD-2 recovered exactly the frames with <= 2 errors in the basis (its best
candidate was the frame sent every time) and never accepted a wrong one
itself (0 in all OSD schedules, real reads and controls). It
pays on fading after today's decoder (+0.3 dB) or after a loop whose metric
does not fit (the Rician loop on fading), and adds 0-0.1 dB after the right
loop. At K = 100 (rate 1/16) OSD-2 costs 2.5 ms.

### Known bits (control frames)

Control frames in the floor layouts (`ctl`: ACCEPT, 14 random bytes then
zeros; `poll`: 0x07, 14 random bytes, zeros), the certain bits pinned in the
demapper (disagreeing tones removed) and the decoder, values as sent (a right
prediction). Unpinned schedules are run on the same frames for comparison.

| frame, channel, SNR3k (dB) | trials | no read | reached | today `ms50k.R1` | `ms50k.R3` | `rlsp25k.R3` | pinned, round 1 (`*-ms50k.R1`) | pinned chain (`*-ms50k.R3+osd`) | pinned CPU ms / iterations, round 1 | end to end: today / pinned |
|---|---|---|---|---|---|---|---|---|---|---|
| ACCEPT (753 known), awgn -12.50 | 800 | 514 | 285 | 45 (15.8 %) | 150 (52.6 %) | 192 (67.4 %) | 285 (100.0 %) | 285 (100.0 %) | 0.60 / 3 | 5.6 / 35.6 % |
| ACCEPT (753 known), awgn -13.00 | 900 | 705 | 195 | 0 (0.0 %) | 3 (1.5 %) | 4 (2.1 %) | 194 (99.5 %) | 195 (100.0 %) | 0.72 / 5 | 0.0 / 21.7 % |
| ACCEPT (753 known), ccir-poor -11.95 | 650 | 387 | 263 | 0 (0.0 %) | 2 (0.8 %) | 4 (1.5 %) | 263 (100.0 %) | 263 (100.0 %) | 0.79 / 6 | 0.0 / 40.5 % |
| ACCEPT (753 known), itur-mdv -11.02 | 500 | 245 | 254 | 6 (2.4 %) | 13 (5.1 %) | 36 (14.2 %) | 254 (100.0 %) | 254 (100.0 %) | 0.76 / 6 | 1.2 / 50.8 % |
| POLL (709 known), awgn -13.00 | 900 | 706 | 194 | 1 (0.5 %) | 10 (5.2 %) | 9 (4.6 %) | 194 (100.0 %) | 194 (100.0 %) | 0.68 / 4 | 0.1 / 21.6 % |
| POLL (709 known), ccir-poor -11.90 | 650 | 372 | 278 | 0 (0.0 %) | 1 (0.4 %) | 12 (4.3 %) | 277 (99.6 %) | 278 (100.0 %) | 0.87 / 8 | 0.0 / 42.8 % |
| POLL (709 known), itur-mdv -10.98 | 500 | 249 | 249 | 7 (2.8 %) | 17 (6.8 %) | 41 (16.5 %) | 249 (100.0 %) | 249 (100.0 %) | 0.78 / 6 | 1.4 / 49.8 % |

The pinned code is effectively K = 47 (ACCEPT) or 91 (POLL) information bits
in 1600 coded: every reached frame decodes, nearly always in round 1, so
neither the loop nor OSD has anything left to do. The 50 % point among
reached frames lies below every SNR at which the receiver still acquires
bursts here; it was not located. A wrong frame-type hypothesis (pinning
ACCEPT bits on a data frame) was not simulated; each hypothesis tried is one
more CRC check.

### Rate 1/16

Rate 1/16 (K = 100, 12-byte frame) through the scratch switch, data frames,
one point per channel where acquisition still works (controls on every
second reached frame):

| channel, SNR3k (dB) | trials | no read | reached | `ms50k.R1` | `ms50k.R1+osd` | `ms25k.R3` | `rlms25k.R3` | `rlsp25k.R3` | `lmsp50k.R3` |
|---|---|---|---|---|---|---|---|---|---|
| awgn -14.00 | 1200 | 1151 | 49 | 48 (98.0 %) | 49 (100.0 %) | 49 (100.0 %) | 49 (100.0 %) | 49 (100.0 %) | 49 (100.0 %) |
| ccir-poor -13.82 | 600 | 484 | 116 | 100 (86.2 %) | 116 (100.0 %) | 116 (100.0 %) | 116 (100.0 %) | 116 (100.0 %) | 116 (100.0 %) |
| itur-mdv -13.82 | 600 | 502 | 92 | 64 (69.6 %) | 92 (100.0 %) | 92 (100.0 %) | 92 (100.0 %) | 92 (100.0 %) | 92 (100.0 %) |

At rate 1/16 the decoder is not the limit: 70-98 % of the reached frames
decode today and any second stage (OSD-2 at 2.5 ms, or any loop) takes the
rest, while only 4-19 % of the bursts give the decoder a read. A 50 % point
among reached frames lies below the acquisition limit and was not reached;
BICM-ID cannot change delivery at this rate.

### Genie (labelled): tone SNR from the tones sent

**GENIE, not a receiver**: modes 3 and 4 of the demapper take the tone SNR g
from the energy of the tone that was sent (the bench's knowledge) instead of
the strongest bin. Same seeds as three main points, so the frames, the
reads and every shared schedule are identical (checked: 0 differences in
47,595 outcomes). Also here: 4 and 5 rounds. Delivered among reached, %:

| channel, SNR3k (dB), reached | `ms50k.R1` | `lmsp50k.R3` | `GENIE-lmsp50k.R3` | `rlsp25k.R3` | `GENIE-rlsp25k.R3` | `rlsp25k5.R4` | `rlsp25k5.R5` | `lmsp50k5.R4` | `lmsp50k5.R5` |
|---|---|---|---|---|---|---|---|---|---|
| awgn -12.50, 272 | 18.4 | 86.8 | 88.6 | 72.8 | 70.6 | 80.5 | 83.5 | 89.3 | 91.9 |
| ccir-poor -10.95, 297 | 3.7 | 4.0 | 5.4 | 22.2 | 22.2 | 24.9 | 26.6 | 4.0 | 4.0 |
| itur-mdv -9.95, 266 | 25.6 | 19.9 | 27.1 | 55.3 | 59.8 | 60.2 | 62.0 | 19.9 | 19.9 |

The receiver's own estimate costs -2 to +4.5 points for the loops that fit
the channel (up to 7 for the Rician loop on NVIS, which even with the true
SNR stays at today's level); the choice of metric costs far more.
More rounds keep paying on AWGN (Rician loop 86.8 -> 91.9 %) and a little
on fading with the Rayleigh loop (+4-7 points); the Rician loop on fading
gains nothing from rounds 4-5.

### False accepts

A wrong frame passing the CRC, from `tools/false_accepts.py` (a family's
R1..R3 and +osd schedules share their decodes and count once):

- **Shuffled-symbol controls** (main runs, 3,975 controls, every family to
  its last round): 226,572 distinct CRC checks, **3 independent wrong
  passes** (one `ms50r` decode at AWGN -12.75 dB; one `sp50ml`; one word that
  all six `rlsp` families converged to on the same CCIR control) against
  3.5 expected at 2^-16 per check. Control-frame, POLL and rate-1/16 runs:
  985 controls, 22,043 checks, none (0.3 expected).
- **Real reads** (3,989 frames with reads in the main runs): 3 wrong frames
  passed, all in the dense low-SNR runs: `lmsp50k` once (CCIR -12.3 dB),
  `ms10k`/`ms10r` once (NVIS -10.5 dB, both families on the same read),
  `ms10k` once more (NVIS -10.0 dB). Today's decoder and the recommended
  `rlsp25k`: none. Known-bit runs: none (1,722 frames).
- Reading: the integrity is the CRC-16's, 2^-16 per decoded word checked,
  and nothing here suggests the loop does worse than that. But a loop checks
  the CRC once per round, so a 3-round loop makes 3 checks per failed read
  where today makes 1 (the two-loop chain 6, +1 with OSD): the false-accept
  rate per failed read rises in proportion (about 1.5e-5 -> 4.6e-5 for 3
  rounds; 9e-5 for the chain). These controls resolve ~1e-3 per frame, not
  1e-5; real noise-only and wrong-session windows were not run.

## Conclusion

**BICM-ID is worth building on the 32-FSK floor, as an exact log-MAP
demapper with priors plus a sum-product decoder, not as a loop around
today's soft bits.** With today's max-log metric and min-sum decoder the loop
gives 0.3-0.4 dB at the 50 % point, below the spec's 0.5 dB. With a
Rayleigh-metric log-MAP demapper and sum-product, 3 rounds of 15-25
iterations, CRC after each round, it gives +0.88 to +0.90 dB on CCIR Poor and
NVIS; AWGN needs the Rician metric for its +0.55 dB (lower bound of the
interval at the bar). A chain that runs the Rayleigh loop and, if it fails,
the Rician one meets the bar on all three channels (+0.55 / +0.90 / +0.88
dB; end to end, at the 25 % delivery point, +0.35 / +0.81 / +0.72 dB) for
about 100-120 ms of CPU per hopeless frame here against 7 ms today. Keeping
or restarting the decoder's messages makes no difference: restart, it is
simpler. A cheaper intermediate, the log-MAP Rayleigh demapper with today's
min-sum (`rlms25k.R3`), gives +0.39 / +0.69 / +0.67 dB at about 2x today's
CPU. More rounds than 3 still pay a little; that and a metric that adapts to
the channel (instead of running two loops) are the obvious next measurements.

**Known bits** are the larger lever for the floor's control frames: a
receiver that assumes "ACCEPT" or "POLL" knows 709-753 of the 784 payload
bits (the zero padding), and every such frame that reached the decoder
decoded, where today decodes 0-16 % of them; delivery then equals
acquisition. **OSD-2** at K = 800 is affordable (~72 ms a read here) but
recovers only frames with <= 2 basis errors: +0.3 dB after today's decoder
on fading, ~0 on AWGN, 0-0.1 dB after the right loop; not worth it behind
the loop. At **rate 1/16** the decoder is not the limit at all. What limits
the floor at its cliff is acquisition (44-79 % of bursts give no read at
the AWGN points measured, -12 to -13 dB), as on DATAC16.

## Caveats

- Bench, not the modem: the decodes run offline on the reads the stock
  receiver made (force-failed, so it made every read a failing frame gets);
  the order and the stop-at-first-pass are the modem's, but CPU spent in a
  long decode does not delay the receiver here. HARQ (Chase combining of
  repeated CALLs) off; plain CRC (the session seed changes nothing in the
  check's strength); no carrier offset, clock error, filter, impulse noise or
  clipping injected; burst at peak 4000.
- Not genie: timing, dial offset, clock ratio, noise and tone SNR are the
  receiver's own. The truth is used only to split statistics ("reached":
  some read with raw BER < 0.35) and to score. One genie variant, labelled.
- One seed per point (two at AWGN -13 and at the three topped-up points),
  each fading seed one continuous Watterson process; 281-381 reached frames a
  data point (control frames 194-285, rate 1/16 49-116). Fading SNR3k is the
  mean of the model's per-burst measurements; frames in a point spread around
  it. The bootstrap intervals cover frame sampling within points only, not
  the interpolation between points 0.25 dB (AWGN) or ~1 dB (fading) apart.
- The demapper's SNR estimate (+-8 symbols, floor 0.3) and the metrics were
  chosen once, not tuned; the Rayleigh metric was added after the first
  cliff search showed the Rician one failing on fading (40 trials a point,
  not part of the tables). Every number in the tables is from runs made
  after that choice.
- Sum-product in double precision on x86; no fixed point, no Pi 4. CPU is
  thread CPU time on a 4-vCPU VM shared with another job (load 3-7):
  relative within these runs only.
- False accepts: shuffled-symbol controls resolve ~1e-3 per frame, not the
  1e-5 the spec asks; real noise-only and wrong-session windows not run.
- Known bits: values from the payload sent (a right prediction), masks from
  the DATAC16 study (`docs/osd-known-bits-results/`, one build, test
  callsigns), not re-derived on MFSK sessions; a wrong frame-type hypothesis
  not simulated. CALL, STATUS, REQ, DISCONNECT on the floor not measured.
- Rate 1/16: no 50 % point (acquisition), small counts.

## Files

Made in a scratch directory; in the repository (`docs/bicm-id-results/`) are
the report, the tables, the hook and the tool sources and scripts. The
binaries and the raw per-run TSVs and logs (`cliff/`, `probe2/`,
`k100probe/`, `main/`, `ctl/`, `poll/`, `k100/`, `genie/`, about 8 MB) are
not committed; the run scripts regenerate them from the seeds in the
tables. As made:

- `tools/bicm_bench.c` (+ `tools/Makefile`; `BICM_TREE` = a worktree with
  `scratch_instrumentation.diff` applied): `selftest` (generator, min-sum
  bit-identical to the library, demapper identical to `mfsk_demod`, OSD) and
  `run CHAN X TRIALS SEED data|ctl|poll OUT.tsv`; environment `BICM_CODE=1`
  (rate 1/16, modem and tool), `BICM_CTRL=n` (a control every n-th reached
  frame), `BICM_OSD800` (enumerated OSD runs at K > 200), `BICM_GENIE=1`
  (genie and 5-round families). The source as it stands builds every
  variant. Binaries kept: `bicm_bench` (main runs and top-ups, built before
  the `poll` type, the genie and the 5-round families were added; the
  data-frame paths did not change after), `bicm_bench.main` (control-frame,
  POLL and rate-1/16 runs), `bicm_bench.genie` (= the final source; its
  reruns of three main points reproduce them exactly), `bicm_bench.dbg` /
  `bicm_dbg.c` (dumps the word a control passed with; used once).
- To rebuild: `git -C /home/user/mercury worktree add --detach <dir> ccdcf314`,
  `git -C <dir> apply scratch_instrumentation.diff`,
  `make -C <dir>/modem/freedv libfreedvdata.a`, `make -C tools BICM_TREE=<dir>`.
- `tools/run_cliff.sh`, `run_main.sh`, `run_topup.sh`, `run_extra.sh`,
  `run_k100.sh`, `run_tail.sh`: the runs, in that order.
- `tools/summarize.py`, `tools/crossings.py`, `tools/false_accepts.py`,
  `tools/make_tables.sh`, `tools/fill_results.py`: the analysis.
- `cliff/`, `probe2/`, `k100probe/` (exploration, 40-80 trials a point,
  earlier schedule sets), `main/`, `ctl/`, `poll/`,
  `k100/`, `genie/`: one TSV per run (a line per trial: SNR, reads, reached,
  best raw BER, the modem's verdict, and per schedule status:CPU us:
  iterations:read:basis errors; `#C` lines the controls) and its log.
- `tables_main.md` (crossings and per-point tables, selected schedules),
  `tables_full.md` (every schedule, every run), `shift_table.md`.
- `scratch_instrumentation.diff`: the 11-line hook (removed with the
  worktree).
