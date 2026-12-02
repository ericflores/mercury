# BP iteration cap, resumed BP and OSD-2 on DATAC16 control frames

Measurement only, 2026-12-02, on a scratch worktree of the development branch
at ccdcf314 (detached, `tree/`, removed afterwards) with the previous
measurement's `scratch_instrumentation.diff` applied. Nothing in
`/home/user/mercury` was changed; nothing was committed or pushed. The modem
code is the same as at 3bab1c67, where the previous measurement
(`docs/osd-known-bits-results/RESULTS.md`) ran.

## Short answer

1. **A cap of 20-30 sum-product iterations followed by one OSD-2 delivers as
   many frames as 100 iterations + OSD-2 (within about one point either way)
   and far more than today's 100 iterations without OSD, for less CPU than
   either.** No known bits, share of frames reaching the decoder that are
   delivered: AWGN -12/-13/-14 dB 77.9/29.3/3.7 % today, 90.2/61.4/11.3 %
   with 100 + OSD, 90.3/60.3/11.3 % with 30 + OSD, 89.7/60.8/10.7 % with
   20 + OSD; CCIR Poor -9.2/-11.3/-13.2 dB 83.0/59.4/26.7 %,
   90.2/73.3/44.0 %, 89.9/73.0/43.7 %, 90.2/72.8/44.2 %. CPU per frame (three
   points pooled): today 6.9 ms mean, 10.2 ms on a frame that fails; 100 +
   OSD 7.5 / 11.7 ms; 30 + OSD 3.3 / 4.4 ms; 20 + OSD 2.7 / 3.3 ms (AWGN;
   CCIR: 5.0 / 10.1, 5.4 / 11.5, 2.4 / 4.3, 2.0 / 3.3 ms). A cap of 10 loses
   0-6 points at the lowest SNRs without known bits, a cap of 5 up to 18
   points; with ACCEPT's 81 bits pinned a cap of 10 already gives everything
   (C10 + OSD: 99.1/97.7/94.5 % AWGN, 98.8/98.0/96.4 % CCIR, about 1.0 ms
   mean, 1.5 ms failing; a cap of 5 loses up to 1.6 points).
2. **Resuming BP between OSD attempts is strictly better in delivery and
   about the same in mean CPU, but costs more on hopeless frames and more CRC
   checks.** (10 + OSD) x 3 contains every frame 30 + OSD delivers (its third
   attempt is the same OSD on the same state) plus 45 more of 2 927 AWGN
   frames and 40 more of 3 486 CCIR frames (no pins): AWGN 90.5/63.5/13.2 %,
   CCIR 90.7/74.8/44.9 %; mean CPU 3.4 vs 3.3 ms (AWGN), 2.6 vs 2.4 ms
   (CCIR); a failing frame 6.7 vs 4.4 ms; 1.4 vs 0.6 OSD runs per frame
   (AWGN; CCIR 1.0 vs 0.4), 6 vs 2 CRC checks on a frame that fails. (5 + OSD) x 6 delivers the most
   (AWGN 91.0/65.1/14.4 %, CCIR 90.9/75.5/45.6 %; +73 and +54 frames over
   30 + OSD) but a failing frame costs 10.1 ms (as much as today's BP) and
   12 CRC checks. (15 + OSD) x 2 sits between (+35 / +25 frames, 5.5 ms
   failing). With pins the extra rounds add 0-2 points (ACCEPT81) and 1-4
   points (POLL37) at the lowest SNR.

The 20-iteration cap is cheap partly for a reason unrelated to OSD: the
stock BP almost never stops by itself on this code (all 512 parity checks
satisfied), so it runs 100 iterations even on frames it decodes: at AWGN
-12 dB 931 of the 1 163 frames BP decodes ran all 100 iterations. Any
checkpoint with the CRC (the C-schedules' first check) saves that time.

## Method

**Frames.** `osdm_bench collect2` = the previous tool's `collect` with the
same RNG use, writing every capture the stock receiver hands to LDPC (not
only BP failures). Same points, seeds and trial counts as before: AWGN
SNR3k -12 dB (seed 101, 2 700 trials + seed 103, 500), -13 dB (102, 5 000),
-14 dB (104, 4 500); CCIR Poor No -20 / -18 / -16 dB/Hz (seeds 201, 202,
203; 3 300, 2 400, 3 600 trials; channel seed 1234 + seed; mean SNR3k -9.20,
-11.29, -13.24 dB). The no-LDPC / garbage / attempted / BP-ok / BP-fail
counts are identical to the previous run, and the payloads and channel LLRs
of the BP failures are bit-identical to the previous run's `partB/*.bin`
(`tools/cmpprev.py`: 329, 784, 314, 321, 378, 486 of 329, 784, 314, 321,
378, 486). Frames reaching the decoder (best capture with raw BER <= 35 %):
1 492 / 1 109 / 326 (AWGN), 1 893 / 930 / 663 (CCIR), 6 413 in all. Every
trial had at most one capture. The garbage captures (best capture with raw
BER > 35 %, a packet decoded from the wrong place; 65 / 118 / 81 and 187 /
186 / 333) are run through every schedule too, as real wrong-window
false-accept controls; they are not in the denominators.

**Schedules** (`osdm_bench sched`), each run separately on every frame,
order rotated per frame:

| name | what it does |
|---|---|
| BP100 | today: 100 iterations, CRC of BP's decisions (no OSD) |
| C*c*+OSD | *c* iterations, CRC of BP's decisions; if it fails, one OSD-2, CRC of its best candidate |
| (*s*+OSD)x*k* | *s* iterations, CRC, OSD-2, CRC; if both fail, *s* more iterations **continuing the same BP** (messages kept), CRC, OSD-2, CRC; up to *k* rounds |

BP stops by itself when all parity checks are satisfied (stock rule); a
round whose BP has converged to a word that fails the CRC is the last one
(more iterations cannot change it). A CRC check on BP's decisions at each
stop is what the stock path does at its one stop.

**OSD-2** as in the previous tool (`osd_run`, unchanged): basis ordered by
|accumulated posterior| = the **sum of the posteriors over every iteration
run so far** (the previous tool's accumulation via the scratch hook in
`SumProductStall`; it has **no decay**, none added), all 1 + K + K(K-1)/2
patterns, correlation-discrepancy metric on the channel LLRs, the
minimum-distance candidate accepted only if its CRC16 passes (CRC kept as the
check, not as parity equations). K = 128 (no pins), 91 (POLL37), 47
(ACCEPT81).

**Known bits** (POLL37 `010000006c000007bfff001cff34`, ACCEPT81
`ecffffffffff0000f000ffffffff`, values from the payload sent, i.e. a right
prediction): pinned at +-100 **from the first iteration**, so BP runs once,
with the pins. The previous measurement ran BP without pins first (100
iterations), then, on a failure, BP again from scratch with the pins (100
iterations), then OSD-2 on that second run's accumulated posteriors. At 100
iterations the two chains deliver exactly the same frames at all six points
(0-3 frames per point that BP without pins decodes and BP with pins does not
are all recovered by the OSD that follows; table "Cross-checks"); pinning from
the start saves the first BP run (about 10 ms on a failing frame). In the
pinned tables the BP100 row is BP with pins and no OSD (proposal 05 alone);
today's receiver is the BP100 row of the no-pin table.

**Resumable BP.** `run_ldpc_decoder` allocates and frees its node state on
every call, so it cannot resume. The tool drives the library's own exported
`init_c_v_nodes` and `SumProduct` (`mpdecode_core.c`; node structs copied
verbatim) and keeps the c-node and v-node arrays (check-to-variable messages,
variable-to-check messages and signs) between calls; the accumulated sum
keeps running. `osdm_bench resumecheck`, against the stock
`run_ldpc_decoder_post` run uninterrupted: 10+10+10, 5x6, 15+15, 1x30 and
30 in one call vs 30 iterations, 50+50 and 100 vs 100: **decisions (768
bits), accumulated posteriors (bitwise float compare), parity count and
iteration count identical on every input**: 2 454 inputs (AWGN -13 dB, every
capture and one sign-randomised copy) and 1 992 (CCIR -13.2 dB)
(`raw/resumecheck_*.txt`). Stock and resumable 100 iterations cost the same
(9.24 vs 9.25 ms, 9.49 vs 9.51 ms).

**CPU.** `CLOCK_THREAD_CPUTIME_ID` around the whole schedule on one frame:
node allocation and init, BP, CRC checks, OSD (sort, elimination, metric
table, candidates), node free. The affine constant of the pinned code
(one LDPC encode) is outside. Single-threaded processes, three at a time on
a shared 4-core 2.1 GHz Xeon VM on which other users' jobs were also running
(load average 6.5-7.7). A rerun of AWGN -13 dB (no pins, no controls) with
none of my other jobs running gave per-schedule means 2-3 % lower. Least
squares over all runs: per BP iteration 0.097 ms (0.094 POLL37, 0.084
ACCEPT81), per OSD-2 run 1.20 ms (K 128), 0.85 ms (K 91), 0.55 ms (K 47),
fixed about 0.05 ms. The previous run measured OSD-2 at 1.03 / 0.69 / 0.38
ms: absolute times on this VM vary by tens of percent; compare schedules
within a table.

**False accepts.** (i) Real frames: a delivered word that is not the
codeword sent. (ii) Controls: the previous tool's sign-randomised LLRs (the
frame's LLR magnitudes, random signs; pins from the payload sent in the
pinned variants), **4 per frame** (seeds 7777 + 100 000 (c-1) + frame
index), each run through every schedule, so a schedule with more OSD
attempts and more CRC checks is charged its own exposure: 25 652 control
trials per schedule and variant, 76 956 per schedule. Any CRC pass on a
control is a false accept. (iii) The 970 garbage captures per variant.

## Results per condition

Delivered = right frames (CRC passes and the word is the one sent), in % of
the frames that reached the decoder, at the three points (AWGN -12 / -13 /
-14 dB; CCIR Poor -9.2 / -11.3 / -13.2 dB). By OSD % and the CPU, OSD and
false-accept columns pool the three points. CPU in ms per frame: mean over
all frames / mean over the frames the schedule fails to deliver. Wrong acc.:
real frames delivered wrong; then false accepts / sign-randomised control
trials. Per-point CPU, deliveries by round, paired counts and the
false-accept cases are in the full tables below.

**AWGN, none**

| schedule | delivered % (3 pts) | by OSD % | CPU ms mean / failing | OSD/frame | wrong acc.: real; ctl |
|---|---|---|---|---|---|
| BP100 | 77.9/29.3/3.7 | 0.0 | 6.9 / 10.2 | 0.00 | 0; 0/11708 |
| C5+OSD | 84.9/43.5/5.2 | 57.7 | 1.7 / 1.8 | 0.97 | 0; 1/11708 |
| C10+OSD | 88.0/55.3/8.9 | 47.5 | 2.0 / 2.3 | 0.81 | 0; 0/11708 |
| C20+OSD | 89.7/60.8/10.7 | 33.2 | 2.7 / 3.3 | 0.63 | 0; 0/11708 |
| C30+OSD | 90.3/60.3/11.3 | 25.9 | 3.3 / 4.4 | 0.56 | 0; 0/11708 |
| C50+OSD | 90.3/61.0/11.3 | 21.9 | 4.5 / 6.5 | 0.51 | 0; 0/11708 |
| C100+OSD | 90.2/61.4/11.3 | 19.3 | 7.5 / 11.7 | 0.49 | 0; 0/11708 |
| (15+OSD)x2 | 90.6/62.5/13.2 | 41.3 | 3.2 / 5.5 | 1.01 | 0; 0/11708 |
| (10+OSD)x3 | 90.5/63.5/13.2 | 52.4 | 3.4 / 6.7 | 1.43 | 0; 0/11708 |
| (5+OSD)x6 | 91.0/65.1/14.4 | 70.1 | 4.3 / 10.1 | 2.55 | 1; 1/11708 |

**AWGN, ACCEPT81**

| schedule | delivered % (3 pts) | by OSD % | CPU ms mean / failing | OSD/frame | wrong acc.: real; ctl |
|---|---|---|---|---|---|
| BP100 | 94.2/84.5/58.0 | 0.0 | 3.6 / 6.9 | 0.00 | 0; 0/11708 |
| C5+OSD | 98.8/96.8/92.3 | 57.0 | 0.8 / 1.0 | 0.60 | 0; 1/11708 |
| C10+OSD | 99.1/97.7/94.5 | 27.1 | 1.0 / 1.5 | 0.29 | 0; 0/11708 |
| C20+OSD | 98.9/97.6/94.2 | 15.3 | 1.5 / 2.4 | 0.17 | 0; 1/11708 |
| C30+OSD | 98.9/97.5/95.1 | 12.5 | 1.8 / 3.4 | 0.15 | 0; 0/11708 |
| C50+OSD | 98.9/97.3/94.2 | 11.8 | 2.4 / 5.0 | 0.14 | 0; 1/11708 |
| C100+OSD | 99.1/97.2/93.9 | 11.3 | 3.7 / 8.7 | 0.14 | 0; 1/11708 |
| (15+OSD)x2 | 99.0/97.8/95.4 | 18.4 | 1.3 / 3.8 | 0.22 | 0; 1/11708 |
| (10+OSD)x3 | 99.1/97.8/96.0 | 27.3 | 1.1 / 4.2 | 0.33 | 0; 1/11708 |
| (5+OSD)x6 | 99.1/97.8/96.0 | 57.9 | 0.9 / 5.5 | 0.70 | 0; 2/11708 |

**AWGN, POLL37**

| schedule | delivered % (3 pts) | by OSD % | CPU ms mean / failing | OSD/frame | wrong acc.: real; ctl |
|---|---|---|---|---|---|
| BP100 | 88.8/63.8/18.4 | 0.0 | 5.1 / 9.2 | 0.00 | 0; 0/11708 |
| C5+OSD | 94.1/81.1/38.3 | 72.2 | 1.3 / 1.4 | 0.89 | 0; 0/11708 |
| C10+OSD | 95.0/84.4/48.5 | 45.0 | 1.5 / 1.9 | 0.59 | 0; 0/11708 |
| C20+OSD | 95.4/85.7/52.5 | 25.7 | 2.0 / 2.9 | 0.39 | 0; 1/11708 |
| C30+OSD | 95.3/86.1/52.8 | 20.8 | 2.5 / 3.9 | 0.34 | 0; 0/11708 |
| C50+OSD | 95.5/86.4/52.5 | 17.2 | 3.3 / 5.9 | 0.30 | 0; 1/11708 |
| C100+OSD | 95.5/86.1/53.7 | 15.8 | 5.3 / 10.8 | 0.29 | 0; 0/11708 |
| (15+OSD)x2 | 95.6/86.4/54.9 | 32.6 | 2.0 / 4.7 | 0.58 | 0; 1/11708 |
| (10+OSD)x3 | 95.6/86.7/54.6 | 46.8 | 2.0 / 5.4 | 0.86 | 0; 1/11708 |
| (5+OSD)x6 | 95.7/87.1/56.7 | 77.4 | 2.1 / 7.7 | 1.57 | 0; 1/11708 |

**CCIR Poor, none**

| schedule | delivered % (3 pts) | by OSD % | CPU ms mean / failing | OSD/frame | wrong acc.: real; ctl |
|---|---|---|---|---|---|
| BP100 | 83.0/59.4/26.7 | 0.0 | 5.0 / 10.1 | 0.00 | 0; 2/13944 |
| C5+OSD | 88.3/69.8/39.4 | 41.9 | 1.4 / 1.8 | 0.68 | 0; 0/13944 |
| C10+OSD | 90.0/72.5/42.2 | 27.2 | 1.6 / 2.3 | 0.51 | 0; 1/13944 |
| C20+OSD | 90.2/72.8/44.2 | 17.2 | 2.0 / 3.3 | 0.40 | 0; 0/13944 |
| C30+OSD | 89.9/73.0/43.7 | 14.1 | 2.4 / 4.3 | 0.37 | 0; 1/13944 |
| C50+OSD | 90.1/73.2/44.2 | 12.0 | 3.3 / 6.4 | 0.35 | 0; 0/13944 |
| C100+OSD | 90.2/73.3/44.0 | 10.9 | 5.4 / 11.5 | 0.34 | 0; 2/13944 |
| (15+OSD)x2 | 90.5/74.1/44.3 | 20.7 | 2.4 / 5.5 | 0.67 | 0; 1/13944 |
| (10+OSD)x3 | 90.7/74.8/44.9 | 28.8 | 2.6 / 6.6 | 0.97 | 0; 2/13944 |
| (5+OSD)x6 | 90.9/75.5/45.6 | 46.0 | 3.3 / 10.0 | 1.83 | 0; 2/13944 |

**CCIR Poor, ACCEPT81**

| schedule | delivered % (3 pts) | by OSD % | CPU ms mean / failing | OSD/frame | wrong acc.: real; ctl |
|---|---|---|---|---|---|
| BP100 | 93.4/85.9/65.8 | 0.0 | 3.0 / 7.0 | 0.00 | 0; 0/13944 |
| C5+OSD | 98.7/97.1/95.8 | 39.2 | 0.7 / 1.0 | 0.41 | 0; 0/13944 |
| C10+OSD | 98.8/98.0/96.4 | 21.9 | 0.9 / 1.5 | 0.24 | 0; 0/13944 |
| C20+OSD | 98.9/98.0/96.4 | 14.8 | 1.2 / 2.4 | 0.17 | 0; 1/13944 |
| C30+OSD | 98.8/97.7/96.8 | 13.0 | 1.5 / 3.2 | 0.15 | 0; 0/13944 |
| C50+OSD | 98.7/97.6/96.8 | 12.3 | 2.0 / 4.9 | 0.14 | 0; 0/13944 |
| C100+OSD | 98.7/97.6/96.8 | 11.9 | 3.0 / 8.8 | 0.14 | 0; 0/13944 |
| (15+OSD)x2 | 98.9/98.2/97.0 | 17.3 | 1.1 / 3.8 | 0.21 | 0; 0/13944 |
| (10+OSD)x3 | 99.0/98.1/97.3 | 22.2 | 1.0 / 4.1 | 0.27 | 0; 1/13944 |
| (5+OSD)x6 | 99.0/98.3/97.4 | 40.0 | 0.8 / 5.4 | 0.50 | 0; 1/13944 |

**CCIR Poor, POLL37**

| schedule | delivered % (3 pts) | by OSD % | CPU ms mean / failing | OSD/frame | wrong acc.: real; ctl |
|---|---|---|---|---|---|
| BP100 | 89.2/72.4/42.7 | 0.0 | 4.0 / 9.3 | 0.00 | 0; 0/13944 |
| C5+OSD | 94.5/85.8/62.4 | 44.4 | 1.0 / 1.4 | 0.58 | 0; 0/13944 |
| C10+OSD | 94.5/86.8/65.8 | 26.3 | 1.2 / 1.9 | 0.39 | 0; 0/13944 |
| C20+OSD | 94.8/87.2/68.0 | 17.3 | 1.6 / 2.9 | 0.30 | 0; 0/13944 |
| C30+OSD | 94.9/87.0/68.5 | 15.0 | 2.0 / 3.9 | 0.27 | 0; 0/13944 |
| C50+OSD | 95.0/87.6/68.6 | 13.3 | 2.6 / 5.9 | 0.25 | 0; 0/13944 |
| C100+OSD | 95.0/87.4/68.6 | 12.1 | 4.2 / 10.8 | 0.24 | 0; 0/13944 |
| (15+OSD)x2 | 95.1/87.4/69.7 | 20.7 | 1.7 / 4.7 | 0.45 | 0; 0/13944 |
| (10+OSD)x3 | 95.2/87.8/70.6 | 27.9 | 1.7 / 5.4 | 0.64 | 0; 0/13944 |
| (5+OSD)x6 | 95.4/88.3/70.9 | 47.2 | 1.8 / 7.7 | 1.19 | 0; 0/13944 |

## Question 2 in paired counts

Frames delivered by one schedule and not the other, three points pooled
(first schedule only / second only):

| condition | C30 vs (10+OSD)x3 | C30 vs (5+OSD)x6 | C30 vs (15+OSD)x2 | C30 vs C100+OSD | BP100 vs C30 |
|---|---|---|---|---|---|
| AWGN, none | 0 / 45 | 0 / 73 | 0 / 35 | 27 / 38 | 0 / 553 |
| AWGN, ACCEPT81 | 0 / 9 | 0 / 9 | 0 / 6 | 8 / 4 | 0 / 336 |
| AWGN, POLL37 | 0 / 16 | 0 / 30 | 0 / 14 | 10 / 16 | 0 / 457 |
| CCIR, none | 0 / 40 | 0 / 54 | 0 / 25 | 18 / 28 | 0 / 370 |
| CCIR, ACCEPT81 | 0 / 9 | 0 / 12 | 0 / 7 | 9 / 5 | 0 / 418 |
| CCIR, POLL37 | 0 / 29 | 0 / 37 | 0 / 17 | 11 / 19 | 0 / 415 |

The resumed schedules contain the 30 + OSD attempt (their last OSD runs on
the same BP state and the same accumulated sum), so they can only add frames,
unless an earlier round accepts a wrong word (it did not happen here). Most of
what they add comes from the earlier OSD points: in (10 + OSD) x 3 without
pins (AWGN, three points), 1 390 frames were delivered by the OSD after 10
iterations, 114 after 20 and 29 after 30; in (5 + OSD) x 6, 1 690 after 5,
212 after 10, then 80, 40, 16, 13. More BP before the OSD is not always
better: C30 and C100 + OSD each deliver 4-38 frames per condition that the
other does not.

## False accepts

Sign-randomised controls (4 per frame) and garbage captures. Expected = CRC checks x 2^-16. A false accept seen at one BP checkpoint is counted by every schedule that checks there.

| schedule | control trials | CRC checks (BP + OSD) | expected false accepts | observed (by BP's decisions / by OSD) | garbage captures | garbage CRC checks | garbage false accepts | real frames: wrong frames passing CRC |
|---|---|---|---|---|---|---|---|---|
| BP100 | 76956 | 76956 | 1.2 | 2 / 0 | 2910 | 2910 | 0 | 0 |
| C5+OSD | 76956 | 153910 | 2.3 | 2 / 0 | 2910 | 5820 | 0 | 0 |
| C10+OSD | 76956 | 153912 | 2.3 | 0 / 1 | 2910 | 5820 | 0 | 0 |
| C20+OSD | 76956 | 153911 | 2.3 | 1 / 2 | 2910 | 5820 | 0 | 0 |
| C30+OSD | 76956 | 153912 | 2.3 | 0 / 1 | 2910 | 5820 | 0 | 0 |
| C50+OSD | 76956 | 153911 | 2.3 | 1 / 1 | 2910 | 5820 | 0 | 0 |
| C100+OSD | 76956 | 153910 | 2.3 | 2 / 1 | 2910 | 5820 | 0 | 0 |
| (15+OSD)x2 | 76956 | 307820 | 4.7 | 0 / 3 | 2910 | 11456 | 0 | 0 |
| (10+OSD)x3 | 76956 | 461725 | 7.0 | 1 / 4 | 2910 | 17104 | 0 | 0 |
| (5+OSD)x6 | 76956 | 923423 | 14.1 | 3 / 4 | 2910 | 33952 | 0 | 1 |

Distinct control trials with a false accept in any schedule: 10 of 76956.

- Real frames: 1 wrong frame passed the CRC in 3 variants x 6 413 frames x
  10 schedules:
  AWGN -12 dB, no pins, (5 + OSD) x 6, BP's own decisions at the round-5
  checkpoint (25 iterations); a checkpoint no other schedule has. CRC checks
  on wrong words, real frames, all variants: 5 167 (BP100), 8 433 (C30),
  7 758 (C100), 22 056 ((10 + OSD) x 3), 42 151 ((5 + OSD) x 6); expected
  false accepts at 2^-16 per check 0.08, 0.13, 0.12, 0.34, 0.64.
- Controls: 10 of the 76 956 control trials had a false accept in some
  schedule: 6 through BP's decisions (at 5, 5, 20, 50, 100 and 100
  iterations) and 4 through OSD (at 10; 15, 20, 50 and 100; 15 and 20; 25
  and 30 iterations).
  A wrong word found at one checkpoint is often found again at the next ones
  (the same OSD candidate at 15, 20, 50 and 100 iterations), so the exposure
  grows less than in proportion to the CRC checks: observed 2 (BP100), 1-3
  (single-OSD schedules), 3 ((15+OSD)x2), 5 ((10+OSD)x3), 7 ((5+OSD)x6)
  against 1.2, 2.3, 4.7, 7.0 and 14.1 expected if every check were
  independent. All consistent with CRC16's 2^-16 per distinct check; 76 956
  trials cannot resolve the difference between schedules beyond "more
  checkpoints, more exposure, at most in proportion".
- Garbage captures (real wrong-place packets): 0 false accepts in 2 910
  captures per schedule (up to 33 952 CRC checks for (5 + OSD) x 6).

## Caveats

- Bench channel and stock receiver, DATAC16 only, one seed per point (two at
  AWGN -12 dB), the same frames as the previous measurement. Delivered shares
  are of frames that reach the decoder; acquisition, the larger loss at these
  SNRs (3 773 of 5 000 trials at AWGN -13 dB never reach it), is unchanged.
- Known bits are a right prediction from the payload sent, at Part A's fixed
  positions; wrong predictions are not simulated (they should fail the CRC,
  each extra hypothesis adding its own 2^-16).
- The false-accept controls are sign-randomised LLRs and the garbage
  captures of these runs; with 76 956 control trials a rate near 2^-16 per
  check is only roughly resolved. Real noise-only and wrong-session windows
  are still to be run.
- CPU on a shared VM with other users' jobs running; per-schedule ratios are
  meaningful, absolute milliseconds vary by tens of percent between runs
  (OSD-2 here 1.2 ms against 1.0 ms in the previous run). No Raspberry Pi.
- OSD order 2 only; no decay on the accumulated sum (the previous tool had
  none); BP's own stopping rule unchanged. A CRC check at the cap is part of
  every C-schedule; part of their CPU saving over BP100 would also come from
  a CRC check every few iterations without OSD (not measured as a schedule;
  BP's own decisions pass the CRC at 30 iterations for 70.6 / 21.3 / 1.8 %
  of the frames at AWGN -12 / -13 / -14 dB, against 77.9 / 29.3 / 3.7 % at
  100; CCIR 80.1 / 55.2 / 22.6 % against 83.0 / 59.4 / 26.7 %).

## Files

- `tools/osdm_bench.c`, `tools/Makefile`: the previous tool with `collect2`,
  `resumecheck` and `sched` added; `tools/osdm_bench.diff`: the change
  against `docs/osd-known-bits-results/tools/osdm_bench.c`
  (`tools/osdm_bench.orig.c`, a copy). Built against the scratch worktree with
  `scratch_instrumentation.diff` applied (`make OSDM_TREE=<tree>`).
- `tools/run_collect.sh`, `tools/run_sched.sh 4`: the runs. `tools/sumsched.py`
  (one or more TSVs), `tools/tables.py raw` (all tables below),
  `tools/compact.py raw`, `tools/cpufit.py`, `tools/cmpprev.py` (bit identity
  with the previous run's failed frames).
- `raw/*.collect.txt` (collection summaries), `raw/*.frm` (every capture:
  SNR, raw BER, class, trial, stock result, BP-100 result, payload, 640
  channel LLRs; `awgn_m12.frm` = `awgn_m12a.frm` + `awgn_m12b.frm`),
  `raw/sched_<point>_<variant>.tsv` (one line per frame, control and
  schedule: outcome B/O right by BP/OSD, b/o wrong, X none; round; BP
  iterations; OSD runs; CRC checks; CPU microseconds),
  `raw/resumecheck_*.txt`, `raw/calib_alone_awgn_m13_none.tsv` (timing
  rerun), `raw/tables.md`, `raw/compact.md`, `raw/masks.txt`.

In the repository: the tools without the binary and without
`osdm_bench.orig.c` (it is `docs/osd-known-bits-results/tools/osdm_bench.c`),
and from `raw/` only the summaries (`*.collect.txt`, `resumecheck_*.txt`,
`tables.md`, `compact.md`, `masks.txt`). The captures (`*.frm`) and the
per-frame schedule files (`*.tsv`), 67 MB, are not committed; `run_collect.sh`
and `run_sched.sh` regenerate them bit for bit from the seeds above.

## Full tables

Generated by `tools/tables.py raw`.

### AWGN, no known bits

SNR3k -12 / -13 / -14 dB; frames reaching the decoder 1492 / 1109 / 326. Delivered and by-OSD in % of those frames, per point. CPU, OSD runs and CRC checks: per frame, all three points pooled. Controls: sign-randomised LLRs, pooled; garbage: wrong-place captures, pooled.

| schedule | delivered % | by OSD % | CPU ms/frame mean | CPU ms, frames failing all | OSD runs/frame | wrong frames passing CRC (real) | control: false acc./trials | control: OSD runs, CRC checks per trial | garbage: false acc./captures |
|---|---|---|---|---|---|---|---|---|---|
| BP100 | 77.9 / 29.3 / 3.7 | 0.0 / 0.0 / 0.0 | 6.90 | 10.17 | 0.00 | 0 | 0/11708 | 0, 1 | 0/264 |
| C5+OSD | 84.9 / 43.5 / 5.2 | 79.9 / 43.4 / 5.2 | 1.71 | 1.77 | 0.97 | 0 | 1/11708 | 1, 2 | 0/264 |
| C10+OSD | 88.0 / 55.3 / 8.9 | 52.7 / 51.8 / 8.6 | 2.01 | 2.28 | 0.81 | 0 | 0/11708 | 1, 2 | 0/264 |
| C20+OSD | 89.7 / 60.8 / 10.7 | 26.8 / 48.6 / 10.1 | 2.66 | 3.35 | 0.63 | 0 | 0/11708 | 1, 2 | 0/264 |
| C30+OSD | 90.3 / 60.3 / 11.3 | 19.6 / 39.0 / 9.5 | 3.29 | 4.39 | 0.56 | 0 | 0/11708 | 1, 2 | 0/264 |
| C50+OSD | 90.3 / 61.0 / 11.3 | 15.0 / 35.0 / 8.9 | 4.51 | 6.47 | 0.51 | 0 | 0/11708 | 1, 2 | 0/264 |
| C100+OSD | 90.2 / 61.4 / 11.3 | 12.3 / 32.1 / 7.7 | 7.46 | 11.67 | 0.49 | 0 | 0/11708 | 1, 2 | 0/264 |
| (15+OSD)x2 | 90.6 / 62.5 / 13.2 | 37.5 / 54.6 / 12.9 | 3.18 | 5.55 | 1.01 | 0 | 0/11708 | 2, 4 | 0/264 |
| (10+OSD)x3 | 90.5 / 63.5 / 13.2 | 55.3 / 60.1 / 12.9 | 3.37 | 6.67 | 1.43 | 0 | 0/11708 | 3, 6 | 0/264 |
| (5+OSD)x6 | 91.0 / 65.1 / 14.4 | 86.0 / 65.0 / 14.4 | 4.34 | 10.10 | 2.55 | 1 | 1/11708 | 6, 12 | 0/264 |

Per point, CPU ms/frame mean (failing all) and mean BP iterations:

| schedule | -12 dB | -13 dB | -14 dB |
|---|---|---|---|
| BP100 | 4.79 (9.44), 88 it | 8.70 (10.31), 98 it | 10.43 (10.61), 100 it |
| C5+OSD | 1.65 (1.74), 5 it | 1.77 (1.78), 5 it | 1.77 (1.77), 5 it |
| C10+OSD | 1.77 (2.24), 10 it | 2.24 (2.29), 10 it | 2.30 (2.30), 10 it |
| C20+OSD | 2.16 (3.30), 20 it | 3.13 (3.35), 20 it | 3.35 (3.36), 20 it |
| C30+OSD | 2.56 (4.32), 28 it | 3.95 (4.40), 30 it | 4.38 (4.41), 30 it |
| C50+OSD | 3.29 (6.31), 45 it | 5.60 (6.50), 49 it | 6.43 (6.51), 50 it |
| C100+OSD | 5.03 (11.40), 88 it | 9.53 (11.71), 98 it | 11.53 (11.77), 100 it |
| (15+OSD)x2 | 2.24 (5.46), 17 it | 3.84 (5.56), 21 it | 5.26 (5.57), 28 it |
| (10+OSD)x3 | 2.24 (6.57), 12 it | 4.06 (6.69), 18 it | 6.23 (6.69), 28 it |
| (5+OSD)x6 | 2.55 (9.96), 8 it | 5.30 (10.14), 16 it | 9.26 (10.13), 27 it |

Deliveries by round (B = BP's decisions pass the CRC, O = OSD's candidate does; summed over the three points): (15+OSD)x2 {'B1': 880, 'O1': 1139, 'O2': 69}; (10+OSD)x3 {'B1': 565, 'O1': 1390, 'O2': 114, 'O3': 29}; (5+OSD)x6 {'B1': 75, 'O1': 1690, 'O2': 212, 'O3': 80, 'O4': 40, 'O5': 16, 'O6': 13}

Control false accepts (file, frame, control#, schedule, b = BP's decisions / o = OSD's candidate, round): [('sched_awgn_m12_none.tsv', 179, 4, '(5+OSD)x6', 'b', 1), ('sched_awgn_m12_none.tsv', 179, 4, 'C5+OSD', 'b', 1)]

Real-frame false accepts (file, frame, class 0 frame / 1 garbage capture, schedule, b/o, round): [('sched_awgn_m12_none.tsv', 969, 0, '(5+OSD)x6', 'b', 5)]

Paired, frames delivered by one schedule and not the other (three points pooled): BP100 vs C5+OSD: 51 / 316; BP100 vs C10+OSD: 7 / 462; BP100 vs C30+OSD: 0 / 553; C30+OSD vs (10+OSD)x3: 0 / 45; C30+OSD vs (5+OSD)x6: 0 / 73; C30+OSD vs (15+OSD)x2: 0 / 35; C30+OSD vs C100+OSD: 27 / 38; C50+OSD vs C100+OSD: 17 / 19; (10+OSD)x3 vs C100+OSD: 58 / 24; BP100 vs C100+OSD: 0 / 564; (10+OSD)x3 vs (5+OSD)x6: 0 / 28; (5+OSD)x6 vs C100+OSD: 77 / 15

### AWGN, ACCEPT81 pinned from the start of BP

SNR3k -12 / -13 / -14 dB; frames reaching the decoder 1492 / 1109 / 326. Delivered and by-OSD in % of those frames, per point. CPU, OSD runs and CRC checks: per frame, all three points pooled. Controls: sign-randomised LLRs, pooled; garbage: wrong-place captures, pooled.

| schedule | delivered % | by OSD % | CPU ms/frame mean | CPU ms, frames failing all | OSD runs/frame | wrong frames passing CRC (real) | control: false acc./trials | control: OSD runs, CRC checks per trial | garbage: false acc./captures |
|---|---|---|---|---|---|---|---|---|---|
| BP100 | 94.2 / 84.5 / 58.0 | 0.0 / 0.0 / 0.0 | 3.64 | 6.93 | 0.00 | 0 | 0/11708 | 0, 1 | 0/264 |
| C5+OSD | 98.8 / 96.8 / 92.3 | 38.9 / 71.4 / 90.5 | 0.82 | 1.03 | 0.60 | 0 | 1/11708 | 1, 2 | 0/264 |
| C10+OSD | 99.1 / 97.7 / 94.5 | 11.4 / 35.3 / 70.9 | 1.05 | 1.53 | 0.29 | 0 | 0/11708 | 1, 2 | 0/264 |
| C20+OSD | 98.9 / 97.6 / 94.2 | 5.8 / 18.3 / 48.5 | 1.46 | 2.44 | 0.17 | 0 | 1/11708 | 1, 2 | 0/264 |
| C30+OSD | 98.9 / 97.5 / 95.1 | 5.0 / 14.7 / 39.3 | 1.79 | 3.37 | 0.15 | 0 | 0/11708 | 1, 2 | 0/264 |
| C50+OSD | 98.9 / 97.3 / 94.2 | 4.8 / 13.4 / 37.7 | 2.37 | 5.00 | 0.14 | 0 | 1/11708 | 1, 2 | 0/264 |
| C100+OSD | 99.1 / 97.2 / 93.9 | 5.0 / 12.7 / 35.9 | 3.71 | 8.70 | 0.14 | 0 | 1/11708 | 1, 2 | 0/264 |
| (15+OSD)x2 | 99.0 / 97.8 / 95.4 | 7.0 / 22.7 / 55.8 | 1.32 | 3.77 | 0.22 | 0 | 1/11708 | 2, 4 | 0/264 |
| (10+OSD)x3 | 99.1 / 97.8 / 96.0 | 11.4 / 35.4 / 72.4 | 1.10 | 4.24 | 0.33 | 0 | 1/11708 | 3, 6 | 0/264 |
| (5+OSD)x6 | 99.1 / 97.8 / 96.0 | 39.1 / 72.5 / 94.2 | 0.90 | 5.47 | 0.70 | 0 | 2/11708 | 6, 12 | 0/264 |

Per point, CPU ms/frame mean (failing all) and mean BP iterations:

| schedule | -12 dB | -13 dB | -14 dB |
|---|---|---|---|
| BP100 | 2.95 (6.47), 86 it | 4.01 (6.74), 97 it | 5.58 (7.46), 100 it |
| C5+OSD | 0.72 (1.01), 5 it | 0.90 (1.04), 5 it | 1.00 (1.02), 5 it |
| C10+OSD | 0.93 (1.49), 10 it | 1.12 (1.55), 10 it | 1.34 (1.53), 10 it |
| C20+OSD | 1.23 (2.35), 19 it | 1.60 (2.49), 20 it | 1.99 (2.43), 20 it |
| C30+OSD | 1.49 (3.27), 27 it | 1.98 (3.43), 30 it | 2.56 (3.36), 30 it |
| C50+OSD | 1.93 (4.86), 44 it | 2.62 (4.96), 49 it | 3.56 (5.17), 50 it |
| C100+OSD | 2.99 (8.90), 86 it | 4.07 (8.20), 97 it | 5.79 (9.34), 100 it |
| (15+OSD)x2 | 1.13 (3.79), 15 it | 1.43 (3.71), 15 it | 1.80 (3.83), 16 it |
| (10+OSD)x3 | 0.94 (4.12), 10 it | 1.19 (4.32), 10 it | 1.49 (4.21), 11 it |
| (5+OSD)x6 | 0.76 (5.36), 5 it | 1.00 (5.53), 6 it | 1.24 (5.48), 6 it |

Deliveries by round (B = BP's decisions pass the CRC, O = OSD's candidate does; summed over the three points): (15+OSD)x2 {'B1': 2335, 'O1': 532, 'O2': 6}; (10+OSD)x3 {'B1': 2077, 'O1': 793, 'O2': 3, 'O3': 3}; (5+OSD)x6 {'B1': 1181, 'O1': 1667, 'O2': 24, 'O4': 1, 'O5': 1, 'O6': 2}

Control false accepts (file, frame, control#, schedule, b = BP's decisions / o = OSD's candidate, round): [('sched_awgn_m12_ACCEPT81.tsv', 1171, 2, '(10+OSD)x3', 'o', 2), ('sched_awgn_m12_ACCEPT81.tsv', 1171, 2, '(15+OSD)x2', 'o', 1), ('sched_awgn_m12_ACCEPT81.tsv', 1171, 2, '(5+OSD)x6', 'o', 3), ('sched_awgn_m12_ACCEPT81.tsv', 1171, 2, 'C100+OSD', 'o', 1), ('sched_awgn_m12_ACCEPT81.tsv', 1171, 2, 'C20+OSD', 'o', 1), ('sched_awgn_m12_ACCEPT81.tsv', 1171, 2, 'C50+OSD', 'o', 1), ('sched_awgn_m13_ACCEPT81.tsv', 7, 2, '(5+OSD)x6', 'b', 1), ('sched_awgn_m13_ACCEPT81.tsv', 7, 2, 'C5+OSD', 'b', 1)]

Real-frame false accepts (file, frame, class 0 frame / 1 garbage capture, schedule, b/o, round): []

Paired, frames delivered by one schedule and not the other (three points pooled): BP100 vs C5+OSD: 0 / 317; BP100 vs C10+OSD: 0 / 339; BP100 vs C30+OSD: 0 / 336; C30+OSD vs (10+OSD)x3: 0 / 9; C30+OSD vs (5+OSD)x6: 0 / 9; C30+OSD vs (15+OSD)x2: 0 / 6; C30+OSD vs C100+OSD: 8 / 4; C50+OSD vs C100+OSD: 3 / 4; (10+OSD)x3 vs C100+OSD: 17 / 4; BP100 vs C100+OSD: 0 / 332; (10+OSD)x3 vs (5+OSD)x6: 0 / 0; (5+OSD)x6 vs C100+OSD: 17 / 4

### AWGN, POLL37 pinned from the start of BP

SNR3k -12 / -13 / -14 dB; frames reaching the decoder 1492 / 1109 / 326. Delivered and by-OSD in % of those frames, per point. CPU, OSD runs and CRC checks: per frame, all three points pooled. Controls: sign-randomised LLRs, pooled; garbage: wrong-place captures, pooled.

| schedule | delivered % | by OSD % | CPU ms/frame mean | CPU ms, frames failing all | OSD runs/frame | wrong frames passing CRC (real) | control: false acc./trials | control: OSD runs, CRC checks per trial | garbage: false acc./captures |
|---|---|---|---|---|---|---|---|---|---|
| BP100 | 88.8 / 63.8 / 18.4 | 0.0 / 0.0 / 0.0 | 5.10 | 9.16 | 0.00 | 0 | 0/11708 | 0, 1 | 0/264 |
| C5+OSD | 94.1 / 81.1 / 38.3 | 74.5 / 79.3 / 38.0 | 1.27 | 1.37 | 0.89 | 0 | 0/11708 | 1, 2 | 0/264 |
| C10+OSD | 95.0 / 84.4 / 48.5 | 30.4 / 64.1 / 46.9 | 1.47 | 1.88 | 0.59 | 0 | 0/11708 | 1, 2 | 0/264 |
| C20+OSD | 95.4 / 85.7 / 52.5 | 11.6 / 38.7 / 46.0 | 1.98 | 2.90 | 0.39 | 0 | 1/11708 | 1, 2 | 0/264 |
| C30+OSD | 95.3 / 86.1 / 52.8 | 8.4 / 31.3 / 41.4 | 2.46 | 3.91 | 0.34 | 0 | 0/11708 | 1, 2 | 0/264 |
| C50+OSD | 95.5 / 86.4 / 52.5 | 7.0 / 25.3 / 36.2 | 3.31 | 5.92 | 0.30 | 0 | 1/11708 | 1, 2 | 0/264 |
| C100+OSD | 95.5 / 86.1 / 53.7 | 6.7 / 22.4 / 35.3 | 5.30 | 10.81 | 0.29 | 0 | 0/11708 | 1, 2 | 0/264 |
| (15+OSD)x2 | 95.6 / 86.4 / 54.9 | 16.6 / 48.7 / 51.2 | 2.04 | 4.68 | 0.58 | 0 | 1/11708 | 2, 4 | 0/264 |
| (10+OSD)x3 | 95.6 / 86.7 / 54.6 | 31.0 / 66.4 / 53.1 | 1.95 | 5.42 | 0.86 | 0 | 1/11708 | 3, 6 | 0/264 |
| (5+OSD)x6 | 95.7 / 87.1 / 56.7 | 76.1 / 85.3 / 56.4 | 2.12 | 7.73 | 1.57 | 0 | 1/11708 | 6, 12 | 0/264 |

Per point, CPU ms/frame mean (failing all) and mean BP iterations:

| schedule | -12 dB | -13 dB | -14 dB |
|---|---|---|---|
| BP100 | 3.62 (8.24), 87 it | 5.95 (9.12), 97 it | 8.96 (9.80), 100 it |
| C5+OSD | 1.18 (1.37), 5 it | 1.35 (1.37), 5 it | 1.36 (1.37), 5 it |
| C10+OSD | 1.24 (1.87), 10 it | 1.68 (1.89), 10 it | 1.85 (1.86), 10 it |
| C20+OSD | 1.59 (2.91), 19 it | 2.27 (2.92), 20 it | 2.78 (2.87), 20 it |
| C30+OSD | 1.89 (3.90), 28 it | 2.86 (3.91), 30 it | 3.70 (3.91), 30 it |
| C50+OSD | 2.42 (5.90), 45 it | 3.88 (5.94), 49 it | 5.42 (5.90), 50 it |
| C100+OSD | 3.69 (10.81), 87 it | 6.22 (10.81), 97 it | 9.55 (10.81), 100 it |
| (15+OSD)x2 | 1.53 (4.61), 16 it | 2.31 (4.69), 17 it | 3.46 (4.70), 22 it |
| (10+OSD)x3 | 1.40 (5.37), 11 it | 2.21 (5.43), 13 it | 3.61 (5.44), 20 it |
| (5+OSD)x6 | 1.47 (7.67), 6 it | 2.30 (7.74), 9 it | 4.49 (7.75), 17 it |

Deliveries by round (B = BP's decisions pass the CRC, O = OSD's candidate does; summed over the three points): (15+OSD)x2 {'B1': 1609, 'O1': 929, 'O2': 25}; (10+OSD)x3 {'B1': 1194, 'O1': 1317, 'O2': 42, 'O3': 12}; (5+OSD)x6 {'B1': 314, 'O1': 2114, 'O2': 98, 'O3': 33, 'O4': 9, 'O5': 8, 'O6': 3}

Control false accepts (file, frame, control#, schedule, b = BP's decisions / o = OSD's candidate, round): [('sched_awgn_m12_POLL37.tsv', 137, 1, 'C50+OSD', 'b', 1), ('sched_awgn_m14_POLL37.tsv', 65, 2, '(10+OSD)x3', 'o', 2), ('sched_awgn_m14_POLL37.tsv', 65, 2, '(15+OSD)x2', 'o', 1), ('sched_awgn_m14_POLL37.tsv', 65, 2, '(5+OSD)x6', 'o', 3), ('sched_awgn_m14_POLL37.tsv', 65, 2, 'C20+OSD', 'o', 1)]

Real-frame false accepts (file, frame, class 0 frame / 1 garbage capture, schedule, b/o, round): []

Paired, frames delivered by one schedule and not the other (three points pooled): BP100 vs C5+OSD: 11 / 347; BP100 vs C10+OSD: 1 / 420; BP100 vs C30+OSD: 0 / 457; C30+OSD vs (10+OSD)x3: 0 / 16; C30+OSD vs (5+OSD)x6: 0 / 30; C30+OSD vs (15+OSD)x2: 0 / 14; C30+OSD vs C100+OSD: 10 / 16; C50+OSD vs C100+OSD: 8 / 9; (10+OSD)x3 vs C100+OSD: 23 / 13; BP100 vs C100+OSD: 0 / 463; (10+OSD)x3 vs (5+OSD)x6: 0 / 14; (5+OSD)x6 vs C100+OSD: 35 / 11

### CCIR Poor, no known bits

SNR3k -9.2 / -11.3 / -13.2 dB; frames reaching the decoder 1893 / 930 / 663. Delivered and by-OSD in % of those frames, per point. CPU, OSD runs and CRC checks: per frame, all three points pooled. Controls: sign-randomised LLRs, pooled; garbage: wrong-place captures, pooled.

| schedule | delivered % | by OSD % | CPU ms/frame mean | CPU ms, frames failing all | OSD runs/frame | wrong frames passing CRC (real) | control: false acc./trials | control: OSD runs, CRC checks per trial | garbage: false acc./captures |
|---|---|---|---|---|---|---|---|---|---|
| BP100 | 83.0 / 59.4 / 26.7 | 0.0 / 0.0 / 0.0 | 4.98 | 10.09 | 0.00 | 0 | 2/13944 | 0, 1 | 0/706 |
| C5+OSD | 88.3 / 69.8 / 39.4 | 39.2 / 51.8 / 35.6 | 1.35 | 1.76 | 0.68 | 0 | 0/13944 | 1, 2 | 0/706 |
| C10+OSD | 90.0 / 72.5 / 42.2 | 21.4 / 36.1 / 31.4 | 1.55 | 2.27 | 0.51 | 0 | 1/13944 | 1, 2 | 0/706 |
| C20+OSD | 90.2 / 72.8 / 44.2 | 11.8 / 22.4 / 25.6 | 2.00 | 3.30 | 0.40 | 0 | 0/13944 | 1, 2 | 0/706 |
| C30+OSD | 89.9 / 73.0 / 43.7 | 9.8 / 17.8 / 21.1 | 2.45 | 4.33 | 0.37 | 0 | 1/13944 | 1, 2 | 0/706 |
| C50+OSD | 90.1 / 73.2 / 44.2 | 8.0 / 15.4 / 18.9 | 3.30 | 6.41 | 0.35 | 0 | 0/13944 | 1, 2 | 0/706 |
| C100+OSD | 90.2 / 73.3 / 44.0 | 7.1 / 14.0 / 17.3 | 5.38 | 11.53 | 0.34 | 0 | 2/13944 | 1, 2 | 0/706 |
| (15+OSD)x2 | 90.5 / 74.1 / 44.3 | 14.4 / 27.6 / 28.8 | 2.41 | 5.49 | 0.67 | 0 | 1/13944 | 2, 4 | 0/706 |
| (10+OSD)x3 | 90.7 / 74.8 / 44.9 | 22.1 / 38.5 / 34.1 | 2.56 | 6.63 | 0.97 | 0 | 2/13944 | 3, 6 | 0/706 |
| (5+OSD)x6 | 90.9 / 75.5 / 45.6 | 41.8 / 57.5 / 41.8 | 3.27 | 10.05 | 1.83 | 0 | 2/13944 | 6, 12 | 0/706 |

Per point, CPU ms/frame mean (failing all) and mean BP iterations:

| schedule | -9.2 dB | -11.3 dB | -13.2 dB |
|---|---|---|---|
| BP100 | 3.32 (9.75), 58 it | 5.90 (10.24), 81 it | 8.42 (10.21), 93 it |
| C5+OSD | 1.13 (1.72), 5 it | 1.55 (1.77), 5 it | 1.71 (1.76), 5 it |
| C10+OSD | 1.25 (2.22), 10 it | 1.77 (2.29), 10 it | 2.12 (2.27), 10 it |
| C20+OSD | 1.52 (3.25), 16 it | 2.31 (3.32), 19 it | 2.95 (3.32), 20 it |
| C30+OSD | 1.79 (4.24), 21 it | 2.83 (4.35), 26 it | 3.78 (4.37), 29 it |
| C50+OSD | 2.30 (6.27), 32 it | 3.87 (6.48), 42 it | 5.36 (6.43), 47 it |
| C100+OSD | 3.51 (11.26), 58 it | 6.39 (11.67), 81 it | 9.28 (11.57), 93 it |
| (15+OSD)x2 | 1.65 (5.37), 14 it | 2.77 (5.53), 18 it | 4.09 (5.52), 23 it |
| (10+OSD)x3 | 1.66 (6.47), 11 it | 2.95 (6.70), 15 it | 4.59 (6.66), 21 it |
| (5+OSD)x6 | 1.92 (9.82), 7 it | 3.76 (10.17), 12 it | 6.40 (10.08), 19 it |

Deliveries by round (B = BP's decisions pass the CRC, O = OSD's candidate does; summed over the three points): (15+OSD)x2 {'B1': 1976, 'O1': 690, 'O2': 30}; (10+OSD)x3 {'B1': 1708, 'O1': 949, 'O2': 45, 'O3': 9}; (5+OSD)x6 {'B1': 1121, 'O1': 1460, 'O2': 95, 'O3': 24, 'O4': 18, 'O5': 6, 'O6': 1}

Control false accepts (file, frame, control#, schedule, b = BP's decisions / o = OSD's candidate, round): [('sched_ccir_n16_none.tsv', 161, 1, '(10+OSD)x3', 'o', 1), ('sched_ccir_n16_none.tsv', 161, 1, '(5+OSD)x6', 'o', 2), ('sched_ccir_n16_none.tsv', 161, 1, 'C10+OSD', 'o', 1), ('sched_ccir_n16_none.tsv', 504, 3, 'BP100', 'b', 1), ('sched_ccir_n16_none.tsv', 504, 3, 'C100+OSD', 'b', 1), ('sched_ccir_n16_none.tsv', 606, 4, '(10+OSD)x3', 'o', 3), ('sched_ccir_n16_none.tsv', 606, 4, '(15+OSD)x2', 'o', 2), ('sched_ccir_n16_none.tsv', 606, 4, '(5+OSD)x6', 'o', 5), ('sched_ccir_n16_none.tsv', 606, 4, 'C30+OSD', 'o', 1), ('sched_ccir_n20_none.tsv', 1398, 1, 'BP100', 'b', 1), ('sched_ccir_n20_none.tsv', 1398, 1, 'C100+OSD', 'b', 1)]

Real-frame false accepts (file, frame, class 0 frame / 1 garbage capture, schedule, b/o, round): []

Paired, frames delivered by one schedule and not the other (three points pooled): BP100 vs C5+OSD: 6 / 286; BP100 vs C10+OSD: 0 / 356; BP100 vs C30+OSD: 0 / 370; C30+OSD vs (10+OSD)x3: 0 / 40; C30+OSD vs (5+OSD)x6: 0 / 54; C30+OSD vs (15+OSD)x2: 0 / 25; C30+OSD vs C100+OSD: 18 / 28; C50+OSD vs C100+OSD: 16 / 18; (10+OSD)x3 vs C100+OSD: 49 / 19; BP100 vs C100+OSD: 0 / 380; (10+OSD)x3 vs (5+OSD)x6: 0 / 14; (5+OSD)x6 vs C100+OSD: 58 / 14

### CCIR Poor, ACCEPT81 pinned from the start of BP

SNR3k -9.2 / -11.3 / -13.2 dB; frames reaching the decoder 1893 / 930 / 663. Delivered and by-OSD in % of those frames, per point. CPU, OSD runs and CRC checks: per frame, all three points pooled. Controls: sign-randomised LLRs, pooled; garbage: wrong-place captures, pooled.

| schedule | delivered % | by OSD % | CPU ms/frame mean | CPU ms, frames failing all | OSD runs/frame | wrong frames passing CRC (real) | control: false acc./trials | control: OSD runs, CRC checks per trial | garbage: false acc./captures |
|---|---|---|---|---|---|---|---|---|---|
| BP100 | 93.4 / 85.9 / 65.8 | 0.0 / 0.0 / 0.0 | 2.96 | 7.03 | 0.00 | 0 | 0/13944 | 0, 1 | 0/706 |
| C5+OSD | 98.7 / 97.1 / 95.8 | 22.3 / 48.1 / 75.1 | 0.71 | 1.00 | 0.41 | 0 | 0/13944 | 1, 2 | 0/706 |
| C10+OSD | 98.8 / 98.0 / 96.4 | 10.2 / 23.9 / 52.5 | 0.92 | 1.46 | 0.24 | 0 | 0/13944 | 1, 2 | 0/706 |
| C20+OSD | 98.9 / 98.0 / 96.4 | 6.3 / 15.8 / 37.6 | 1.24 | 2.35 | 0.17 | 0 | 1/13944 | 1, 2 | 0/706 |
| C30+OSD | 98.8 / 97.7 / 96.8 | 5.7 / 13.1 / 33.6 | 1.50 | 3.22 | 0.15 | 0 | 0/13944 | 1, 2 | 0/706 |
| C50+OSD | 98.7 / 97.6 / 96.8 | 5.4 / 12.2 / 32.1 | 1.96 | 4.88 | 0.14 | 0 | 0/13944 | 1, 2 | 0/706 |
| C100+OSD | 98.7 / 97.6 / 96.8 | 5.2 / 11.7 / 31.1 | 3.03 | 8.81 | 0.14 | 0 | 0/13944 | 1, 2 | 0/706 |
| (15+OSD)x2 | 98.9 / 98.2 / 97.0 | 7.4 / 19.1 / 42.8 | 1.14 | 3.77 | 0.21 | 0 | 0/13944 | 2, 4 | 0/706 |
| (10+OSD)x3 | 99.0 / 98.1 / 97.3 | 10.4 / 24.0 / 53.4 | 0.97 | 4.14 | 0.27 | 0 | 1/13944 | 3, 6 | 0/706 |
| (5+OSD)x6 | 99.0 / 98.3 / 97.4 | 22.6 / 49.2 / 76.8 | 0.78 | 5.38 | 0.50 | 0 | 1/13944 | 6, 12 | 0/706 |

Per point, CPU ms/frame mean (failing all) and mean BP iterations:

| schedule | -9.2 dB | -11.3 dB | -13.2 dB |
|---|---|---|---|
| BP100 | 2.14 (6.54), 56 it | 3.41 (7.28), 79 it | 4.66 (7.17), 92 it |
| C5+OSD | 0.61 (0.98), 5 it | 0.77 (1.00), 5 it | 0.91 (1.00), 5 it |
| C10+OSD | 0.78 (1.42), 9 it | 0.99 (1.47), 10 it | 1.20 (1.48), 10 it |
| C20+OSD | 0.99 (2.31), 15 it | 1.38 (2.40), 18 it | 1.73 (2.35), 19 it |
| C30+OSD | 1.17 (3.12), 20 it | 1.69 (3.32), 25 it | 2.20 (3.22), 28 it |
| C50+OSD | 1.46 (4.70), 30 it | 2.23 (5.01), 41 it | 3.01 (4.95), 47 it |
| C100+OSD | 2.18 (8.35), 56 it | 3.48 (9.22), 79 it | 4.82 (8.94), 92 it |
| (15+OSD)x2 | 0.94 (3.80), 12 it | 1.25 (3.79), 14 it | 1.56 (3.73), 15 it |
| (10+OSD)x3 | 0.82 (4.13), 9 it | 1.06 (4.20), 10 it | 1.29 (4.09), 11 it |
| (5+OSD)x6 | 0.65 (5.32), 5 it | 0.86 (5.50), 5 it | 1.04 (5.33), 6 it |

Deliveries by round (B = BP's decisions pass the CRC, O = OSD's candidate does; summed over the three points): (15+OSD)x2 {'B1': 2827, 'O1': 596, 'O2': 6}; (10+OSD)x3 {'B1': 2657, 'O1': 764, 'O2': 8, 'O3': 2}; (5+OSD)x6 {'B1': 2040, 'O1': 1367, 'O2': 20, 'O3': 5, 'O4': 1, 'O6': 1}

Control false accepts (file, frame, control#, schedule, b = BP's decisions / o = OSD's candidate, round): [('sched_ccir_n20_ACCEPT81.tsv', 104, 1, '(10+OSD)x3', 'b', 2), ('sched_ccir_n20_ACCEPT81.tsv', 104, 1, '(5+OSD)x6', 'b', 4), ('sched_ccir_n20_ACCEPT81.tsv', 104, 1, 'C20+OSD', 'b', 1)]

Real-frame false accepts (file, frame, class 0 frame / 1 garbage capture, schedule, b/o, round): []

Paired, frames delivered by one schedule and not the other (three points pooled): BP100 vs C5+OSD: 0 / 403; BP100 vs C10+OSD: 0 / 417; BP100 vs C30+OSD: 0 / 418; C30+OSD vs (10+OSD)x3: 0 / 9; C30+OSD vs (5+OSD)x6: 0 / 12; C30+OSD vs (15+OSD)x2: 0 / 7; C30+OSD vs C100+OSD: 9 / 5; C50+OSD vs C100+OSD: 3 / 2; (10+OSD)x3 vs C100+OSD: 15 / 2; BP100 vs C100+OSD: 0 / 414; (10+OSD)x3 vs (5+OSD)x6: 0 / 3; (5+OSD)x6 vs C100+OSD: 18 / 2

### CCIR Poor, POLL37 pinned from the start of BP

SNR3k -9.2 / -11.3 / -13.2 dB; frames reaching the decoder 1893 / 930 / 663. Delivered and by-OSD in % of those frames, per point. CPU, OSD runs and CRC checks: per frame, all three points pooled. Controls: sign-randomised LLRs, pooled; garbage: wrong-place captures, pooled.

| schedule | delivered % | by OSD % | CPU ms/frame mean | CPU ms, frames failing all | OSD runs/frame | wrong frames passing CRC (real) | control: false acc./trials | control: OSD runs, CRC checks per trial | garbage: false acc./captures |
|---|---|---|---|---|---|---|---|---|---|
| BP100 | 89.2 / 72.4 / 42.7 | 0.0 / 0.0 / 0.0 | 4.03 | 9.27 | 0.00 | 0 | 0/13944 | 0, 1 | 0/706 |
| C5+OSD | 94.5 / 85.8 / 62.4 | 34.0 / 57.6 / 55.8 | 1.00 | 1.36 | 0.58 | 0 | 0/13944 | 1, 2 | 0/706 |
| C10+OSD | 94.5 / 86.8 / 65.8 | 16.1 / 34.2 / 44.5 | 1.21 | 1.87 | 0.39 | 0 | 0/13944 | 1, 2 | 0/706 |
| C20+OSD | 94.8 / 87.2 / 68.0 | 8.9 / 22.9 / 33.5 | 1.60 | 2.86 | 0.30 | 0 | 0/13944 | 1, 2 | 0/706 |
| C30+OSD | 94.9 / 87.0 / 68.5 | 7.5 / 19.2 / 30.3 | 1.96 | 3.86 | 0.27 | 0 | 0/13944 | 1, 2 | 0/706 |
| C50+OSD | 95.0 / 87.6 / 68.6 | 6.4 / 17.1 / 27.5 | 2.63 | 5.85 | 0.25 | 0 | 0/13944 | 1, 2 | 0/706 |
| C100+OSD | 95.0 / 87.4 / 68.6 | 5.9 / 15.1 / 25.9 | 4.21 | 10.79 | 0.24 | 0 | 0/13944 | 1, 2 | 0/706 |
| (15+OSD)x2 | 95.1 / 87.4 / 69.7 | 10.9 / 26.6 / 40.1 | 1.71 | 4.66 | 0.45 | 0 | 0/13944 | 2, 4 | 0/706 |
| (10+OSD)x3 | 95.2 / 87.8 / 70.6 | 16.9 / 35.3 / 49.3 | 1.65 | 5.43 | 0.64 | 0 | 0/13944 | 3, 6 | 0/706 |
| (5+OSD)x6 | 95.4 / 88.3 / 70.9 | 34.9 / 60.1 / 64.3 | 1.77 | 7.74 | 1.19 | 0 | 0/13944 | 6, 12 | 0/706 |

Per point, CPU ms/frame mean (failing all) and mean BP iterations:

| schedule | -9.2 dB | -11.3 dB | -13.2 dB |
|---|---|---|---|
| BP100 | 2.68 (8.80), 57 it | 4.68 (9.22), 80 it | 6.97 (9.56), 92 it |
| C5+OSD | 0.83 (1.33), 5 it | 1.13 (1.37), 5 it | 1.30 (1.37), 5 it |
| C10+OSD | 0.98 (1.82), 9 it | 1.34 (1.87), 10 it | 1.66 (1.89), 10 it |
| C20+OSD | 1.23 (2.79), 15 it | 1.81 (2.88), 18 it | 2.36 (2.89), 20 it |
| C30+OSD | 1.45 (3.77), 21 it | 2.25 (3.88), 26 it | 3.03 (3.90), 29 it |
| C50+OSD | 1.84 (5.67), 31 it | 3.03 (5.88), 41 it | 4.32 (5.92), 47 it |
| C100+OSD | 2.77 (10.41), 57 it | 4.88 (10.84), 80 it | 7.41 (10.94), 92 it |
| (15+OSD)x2 | 1.24 (4.53), 13 it | 1.89 (4.66), 16 it | 2.79 (4.72), 20 it |
| (10+OSD)x3 | 1.17 (5.28), 10 it | 1.81 (5.50), 12 it | 2.82 (5.47), 16 it |
| (5+OSD)x6 | 1.14 (7.53), 6 it | 1.93 (7.81), 8 it | 3.37 (7.81), 13 it |

Deliveries by round (B = BP's decisions pass the CRC, O = OSD's candidate does; summed over the three points): (15+OSD)x2 {'B1': 2356, 'O1': 697, 'O2': 23}; (10+OSD)x3 {'B1': 2114, 'O1': 918, 'O2': 43, 'O3': 13}; (5+OSD)x6 {'B1': 1451, 'O1': 1549, 'O2': 55, 'O3': 23, 'O4': 10, 'O5': 3, 'O6': 5}

Control false accepts (file, frame, control#, schedule, b = BP's decisions / o = OSD's candidate, round): []

Real-frame false accepts (file, frame, class 0 frame / 1 garbage capture, schedule, b/o, round): []

Paired, frames delivered by one schedule and not the other (three points pooled): BP100 vs C5+OSD: 4 / 360; BP100 vs C10+OSD: 2 / 390; BP100 vs C30+OSD: 0 / 415; C30+OSD vs (10+OSD)x3: 0 / 29; C30+OSD vs (5+OSD)x6: 0 / 37; C30+OSD vs (15+OSD)x2: 0 / 17; C30+OSD vs C100+OSD: 11 / 19; C50+OSD vs C100+OSD: 10 / 9; (10+OSD)x3 vs C100+OSD: 32 / 11; BP100 vs C100+OSD: 0 / 423; (10+OSD)x3 vs (5+OSD)x6: 0 / 8; (5+OSD)x6 vs C100+OSD: 37 / 8

### Cross-checks and the previous chain

| point | frames | BP100 ok | BP100 fail | C100+OSD: OSD recovers (% of BP fails) | prev chain POLL37: BP, then BP with pins, then OSD (% of BP fails) | same, ACCEPT81 | pins from start, C100+OSD POLL37 (% of BP fails) | same, ACCEPT81 | frames unpinned BP decodes but pinned BP100 does not (POLL37, ACCEPT81) |
|---|---|---|---|---|---|---|---|---|---|
| AWGN -12 | 1492 | 1163 | 329 | 55.6 | 79.6 | 96.0 | 79.6 (net) | 96.0 (net) | 3, 1 |
| AWGN -13 | 1109 | 325 | 784 | 45.4 | 80.4 | 96.0 | 80.4 (net) | 96.0 (net) | 2, 0 |
| AWGN -14 | 326 | 12 | 314 | 8.0 | 51.9 | 93.6 | 51.9 (net) | 93.6 (net) | 0, 0 |
| CCIR Poor -9.2 | 1893 | 1572 | 321 | 42.1 | 70.7 | 92.2 | 70.7 (net) | 92.2 (net) | 2, 1 |
| CCIR Poor -11.3 | 930 | 552 | 378 | 34.4 | 69.0 | 94.2 | 69.0 (net) | 94.2 (net) | 1, 0 |
| CCIR Poor -13.2 | 663 | 177 | 486 | 23.7 | 57.2 | 95.7 | 57.2 (net) | 95.7 (net) | 2, 0 |

### False-accept exposure, all conditions pooled

Sign-randomised controls (4 per frame) and garbage captures. Expected = CRC checks x 2^-16. A false accept seen at one BP checkpoint is counted by every schedule that checks there.

| schedule | control trials | CRC checks (BP + OSD) | expected false accepts | observed (by BP's decisions / by OSD) | garbage captures | garbage CRC checks | garbage false accepts | real frames: wrong frames passing CRC |
|---|---|---|---|---|---|---|---|---|
| BP100 | 76956 | 76956 | 1.2 | 2 / 0 | 2910 | 2910 | 0 | 0 |
| C5+OSD | 76956 | 153910 | 2.3 | 2 / 0 | 2910 | 5820 | 0 | 0 |
| C10+OSD | 76956 | 153912 | 2.3 | 0 / 1 | 2910 | 5820 | 0 | 0 |
| C20+OSD | 76956 | 153911 | 2.3 | 1 / 2 | 2910 | 5820 | 0 | 0 |
| C30+OSD | 76956 | 153912 | 2.3 | 0 / 1 | 2910 | 5820 | 0 | 0 |
| C50+OSD | 76956 | 153911 | 2.3 | 1 / 1 | 2910 | 5820 | 0 | 0 |
| C100+OSD | 76956 | 153910 | 2.3 | 2 / 1 | 2910 | 5820 | 0 | 0 |
| (15+OSD)x2 | 76956 | 307820 | 4.7 | 0 / 3 | 2910 | 11456 | 0 | 0 |
| (10+OSD)x3 | 76956 | 461725 | 7.0 | 1 / 4 | 2910 | 17104 | 0 | 0 |
| (5+OSD)x6 | 76956 | 923423 | 14.1 | 3 / 4 | 2910 | 33952 | 0 | 1 |

Distinct control trials with a false accept in any schedule: 10 of 76956.
