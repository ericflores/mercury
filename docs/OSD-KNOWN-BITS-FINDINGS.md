# OSD and known bits on DATAC16 control frames: first measurement

Measured 2026-12-02 on the development branch, with a scratch bench tool and
14 integration sessions. Full results, tables per condition, the tools and
the 24-line scratch instrumentation: `docs/osd-known-bits-results/`
(`RESULTS.md` first). Nothing in the modem was changed.

## Question

The fork's owner proposed a decode chain for control frames: bits the
receiver already knows pinned first, then the normal sum-product, then
ordered-statistics decoding (OSD) only when the CRC fails (proposals 05 and
12). Before writing it: how many bits of each control frame does a receiver
know, and how many errors are left in the most reliable basis of the frames
BP fails, i.e. what share would OSD of order 1 to 3 recover?

## Answer

- **DATAC16 is an effective (640,128) code**, not (384,128) as an outside
  report said: H_256_768_22 (N=768, K=256) with 128 unused data bits set to
  1, not sent, and pinned at the receiver (`interldpc.c`, LDPC_PROT_2020).
  Mercury already uses prior knowledge for those 128 bits.
- **Known bits** (143 decoded control frames, 14 sessions; no bit classed as
  certain was ever wrong in 4,107 checks): ACCEPT, as the caller receives it,
  81 of 112 payload bits certain; STATUS 92; DISCONNECT 56 certain and 48
  more predicted; CALL 23 certain; POLL none certain, but 37 bits were right
  in every POLL of the run and about 101 of 112 on average after the first.
- **OSD works on frames that reach the decoder, under two conditions.**
  Order the basis by the BP posteriors accumulated over the iterations (by
  the channel LLRs it recovers almost nothing: median 11 errors in the
  basis). Keep the CRC-16 as the acceptance check: used as 16 extra parity
  equations it let 102 of 294 wrong decodes past a distance gate at AWGN
  −13 dB, while as a check none of 2,832 wrong OSD outputs passed.
- **Share of BP failures recovered by OSD order 2** (AWGN at −12/−13 dB and
  CCIR Poor, 314 to 784 BP-failed frames a point): no known bits 45-56 %
  (AWGN), 24-42 % (CCIR Poor); with the 37 safe POLL bits pinned 80 % and
  57-71 %; with ACCEPT's 81 certain bits 96 % and 92-96 %. A second BP run
  with the bits pinned (proposal 05 alone) recovers 50-78 % and 32-65 %;
  OSD adds 18-47 points on top.
- **Cost** (one core of a shared 2.1 GHz Xeon): OSD-2 about 1 ms at K=128,
  0.3-0.7 ms with known bits; order 3 about 20 times more for 6-11 more
  points; the extra BP run with pins 4.5-8.7 ms.
- **End to end the gain is small, because acquisition dominates.** At AWGN
  −13 dB, 3,773 of 5,000 frames never reached the decoder, against 784 BP
  failures. Among frames that reach it, the 50 % point moves 0.7 dB (AWGN)
  and 1.0 dB (CCIR Poor) with OSD-2 alone and more than 1.5 dB with ACCEPT's
  known bits; total delivery moves 0.1-0.4 dB with OSD-2 alone and 0.25-1 dB
  with ACCEPT's known bits.

So the chain known bits → sum-product → OSD-2 with the CRC as the check is
cheap and recovers most control frames that reach the decoder, above all
those whose content the receiver can predict (ACCEPT, STATUS, DISCONNECT).
What limits control frames at the cliff is acquisition, before the decoder.

## Second measurement: cap the sum-product, then OSD-2

Question: does BP need 100 iterations before OSD, and is it better to
resume BP between OSD attempts? Same frames, seeds and trial counts as
above (6,413 frames reaching the decoder); BP resumed with its message
arrays kept, checked bit-identical against uninterrupted runs on 4,446
inputs; known bits pinned from the first iteration (one BP run). Shares
are of frames that reach the decoder. Full tables:
`docs/osd-cap-results/RESULTS.md`.

| No known bits | AWGN −12/−13/−14 dB | CCIR Poor −9.2/−11.3/−13.2 dB | CPU ms, mean / failing frame (AWGN) |
|---|---|---|---|
| BP 100 (today) | 77.9 / 29.3 / 3.7 % | 83.0 / 59.4 / 26.7 % | 6.9 / 10.2 |
| BP 10 + OSD-2 | 88.0 / 55.3 / 8.9 % | 90.0 / 72.5 / 42.2 % | 2.0 / 2.3 |
| BP 20 + OSD-2 | 89.7 / 60.8 / 10.7 % | 90.2 / 72.8 / 44.2 % | 2.7 / 3.3 |
| BP 30 + OSD-2 | 90.3 / 60.3 / 11.3 % | 89.9 / 73.0 / 43.7 % | 3.3 / 4.4 |
| BP 100 + OSD-2 | 90.2 / 61.4 / 11.3 % | 90.2 / 73.3 / 44.0 % | 7.5 / 11.7 |
| (BP 10 + OSD-2) × 3 | 90.5 / 63.5 / 13.2 % | 90.7 / 74.8 / 44.9 % | 3.4 / 6.7 |
| (BP 5 + OSD-2) × 6 | 91.0 / 65.1 / 14.4 % | 90.9 / 75.5 / 45.6 % | 4.3 / 10.1 |

- **A cap of 20-30 iterations then one OSD-2 delivers as much as 100 + OSD
  (within about one point) for less than half the mean CPU** and about a
  third on a failing frame. A cap of 10 loses up to 6 points without known
  bits; with ACCEPT's 81 bits pinned, 10 + OSD already gives everything
  (99.1 / 97.7 / 94.5 % AWGN, 98.8 / 98.0 / 96.4 % CCIR, 1.0 ms mean).
- **Resuming BP between OSD attempts never delivers less**: (10 + OSD) × 3
  delivers every frame 30 + OSD does plus 45 (AWGN) and 40 (CCIR) more, at
  about the same mean CPU, but a hopeless frame costs 6.7 instead of 4.4 ms
  and 6 CRC checks instead of 2. (5 + OSD) × 6 delivers the most and costs
  as much as today's BP on a hopeless frame. With known bits the extra
  rounds add 0-4 points.
- **False accepts**: 10 in 76,956 sign-randomised control trials over all
  schedules, in line with 2^-16 per CRC check; one wrong real frame passed
  the CRC, in (5 + OSD) × 6 through BP's own decisions (0.64 expected from
  its 42,151 checks on wrong words); 0 in 2,910 wrong-place captures per
  schedule. More checkpoints mean more exposure, roughly in proportion.
- **Part of the saving is not OSD**: on this code BP rarely meets its own
  stopping rule (every parity check satisfied, computed from the signs of
  the extrinsic messages), so it runs 100 iterations even on frames it
  decodes: 931 of 1,163 at AWGN −12 dB. Even well above the cliff it
  happens: in a separate check (`docs/osd-cap-results/tools/short_stop.c`,
  300 BPSK frames per case at σ = 0.8 and 0.6, every frame's data bits
  decoded right), 4-9 % of the frames ran all 100 iterations with the code
  shortened as in DATAC16 and 6-11 % on the full code. A CRC check at a
  checkpoint saves that time; BP's decisions
  alone at 30 iterations pass the CRC on fewer frames than at 100 (70.6
  against 77.9 % at AWGN −12 dB), so the cap needs the OSD behind it.

## Caveats

- Known-bit values are those actually sent: a correct prediction is
  modelled, a wrong one is not. A wrong pin should fail the CRC; each extra
  hypothesis tried adds a 2^-16 chance of a false accept.
- The false-accept controls are randomised LLRs, about 300 a point, so a
  rate under ~3e-3 is not resolved; real noise-only and wrong-session
  windows are still to be run.
- Part A: both stations the same build, test callsigns, the same session id
  and nonce in every seed, transfers mostly one way, only 2 REQ frames.
- One seed per Part B point; timings on a shared VM; no Raspberry Pi.

## Reproducing

`docs/osd-known-bits-results/RESULTS.md`, sections "Files" and the
appendix; the tools read `OSDM_TREE` (a scratch worktree of this repository
with `tools/scratch_instrumentation.diff` applied) and `OSDM_OUT`.
