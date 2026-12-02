# BICM-ID, known bits and OSD on the MFSK floor: first measurement

Measured 2026-12-02 on the development branch (ccdcf314) with a bench tool
and an 11-line scratch hook in `mfsk_decode_at`. Full report, tables per
point, the hook and the tool: `docs/bicm-id-results/` (`RESULTS.md` first).
Nothing in the modem was changed.

## Question

Proposal 38 (`docs/improvements/38-decode-chain.md`) puts a demodulator-
decoder loop (BICM-ID) on the 32-FSK floor: when the CRC fails, the
decoder's extrinsic output becomes a prior for each bit, the demodulator
recomputes the bit LLRs over the 32 tones with those priors, and the decoder
runs again. The literature gives 0.7-1 dB for noncoherent M-FSK. Does it
give at least 0.5 dB at the 50 % point on AWGN and CCIR Poor here, with the
receiver's own estimates, and at what CPU? And what do known bits and OSD-2
add on the floor?

## Method in one paragraph

A fresh stock MFSK receiver per trial; the hook hands the bench every
payload read the receiver makes (its own timing, dial offset, clock ratio,
noise and tone-SNR estimates) and reports each read as failed, so the
receiver makes every read a failing frame would get. Each schedule is
applied to those reads in the receiver's order and stops at the first CRC
pass. The baseline reproduced the stock decoder's verdict on every read.
AWGN, CCIR Poor and the 7 ms NVIS preset (itur-mdv), 4-5 points each,
281-381 frames reaching the decoder a point; 50 % points with 95 % bootstrap
intervals over frames.

## Answer

**Yes, but only with an exact log-MAP demapper and a sum-product decoder.**
Every floor frame, data and control, uses the N = 1600, K = 800 rate-1/2
code. Shift of the 50 % point among frames that reach the decoder, against
today (max-log soft bits, normalized min-sum, 50 iterations), and CPU for a
frame that fails everything (shared VM, relative only):

| schedule | AWGN | CCIR Poor | NVIS | CPU, ms |
|---|---|---|---|---|
| today | −12.26 dB | −9.44 dB | −9.22 dB | 6.5-7 |
| today + OSD-2 | +0.03 | +0.27 | +0.29 | 118-130 |
| loop on today's soft bits and min-sum, 3 × 50 | +0.29 | +0.31 | +0.39 | 20-23 |
| Rayleigh log-MAP demapper, today's min-sum, 3 × 25 | +0.39 | +0.69 | +0.67 | 13-15 |
| Rician log-MAP, sum-product, 3 × 50 | **+0.55** [0.50, 0.60] | −0.13 | −0.17 | 63-80 |
| Rayleigh log-MAP, sum-product, 3 × 25 | +0.36 | **+0.90** [0.81, 1.00] | **+0.88** [0.70, 1.05] | 31-38 |
| Rayleigh loop, then the Rician loop if it fails | +0.55 | +0.90 | +0.88 | 94-118 |

- **The gain is the loop**, not the better demapper or decoder alone: one
  round of the same schedules gives −0.35 to +0.25 dB.
- **The demapper's metric must fit the channel**: the Rician (steady
  amplitude) metric wins on AWGN and loses on fading; the Rayleigh one the
  other way round. Running both costs about 15 times today's CPU on a
  hopeless frame. A metric that adapts to the measured fading is the next
  measurement.
- **Rounds and iterations**: 2 rounds give 0.2-0.7 dB, the third
  0.15-0.2 dB more, and a 4th and 5th still added 3-11 points of delivery
  at one point per channel. 15-25 sum-product iterations a round are enough.
  Keeping the decoder's messages between rounds or restarting them gives the
  same result within 0.01 dB: restart.
- **The receiver's estimates are good enough**: with the true tone SNR
  instead of the receiver's estimate (genie, labelled) delivery changes by
  −2 to +4.5 points.
- **End to end the floor is acquisition-limited**: 44-79 % of AWGN bursts at
  −12 to −13 dB give the decoder no read. The 25 % point of delivery,
  counting every burst sent, moves 0.35 / 0.81 / 0.72 dB with the two-loop
  chain.

**Known bits are the larger lever for the floor's control frames.** CALL
and ACCEPT are DATAC16's 14 bytes zero-padded to 98 (`arq_fsm.c`
`send_frame`); POLL, REQ and STATUS to a control-deaf peer are a 0x07
marker, the 14 bytes and zeros (`carousel.c` `put_ctl`). A receiver that
assumes "ACCEPT" knows 753 of the 784 payload bits; "POLL", 709. Pinned in
the demapper and the decoder, every such frame that reached the decoder
decoded (ACCEPT 997 of 997, POLL 721 of 721, all but 2 in the first round,
about 0.7 ms), where today decodes 0-16 % of them at those SNRs. Their
delivery then equals acquisition.

**OSD-2 does not pay behind the loop at K = 800**: about 72 ms a run, and
it recovers only frames with at most 2 errors in an 800-position basis
(median 15-24): 3-11 % of today's failures, 0-0.1 dB after the right loop.
At the unused rate-1/16 code (K = 100) the decoder is not the limit at all.

**False accepts**: on shuffled-symbol controls 3 independent wrong passes in
226,572 distinct CRC checks (3.5 expected at 2^-16); on about 4,000 real
frames 3 wrong frames passed, none from today's decoder or the Rayleigh
loop; none from OSD or the known-bit runs. Each round is one more CRC check,
so a 3-round loop roughly triples the false-accept exposure of a failed
read, the two-loop chain about six times.

## What to build

In order: known bits on the floor's control frames (the padding), then the
loop with a Rayleigh log-MAP demapper and sum-product, 3 rounds of 15-25
iterations, CRC after each round, behind a switch that is off by default;
then measure a metric that adapts to the channel instead of the two-loop
chain. Not OSD on the floor.

## Caveats

- Bench, offline decodes on the reads the stock receiver made: the CPU of a
  long decode does not delay the receiver here. HARQ off, plain CRC; no
  carrier offset, clock error, impulse noise or clipping injected.
- One seed per point (two at four points); intervals cover frame sampling
  only.
- The Rayleigh metric was added after a 40-trial cliff search showed the
  Rician one failing on fading; every number above comes from runs after
  that choice.
- Sum-product in double precision on x86; no fixed point, no Raspberry Pi;
  CPU on a shared 4-vCPU VM (load 3-7).
- The controls resolve about 1e-3 per frame, not 1e-5; real noise-only and
  wrong-session windows not run.
- Known-bit values are a right prediction; masks from the DATAC16 study; a
  wrong frame-type hypothesis not simulated; CALL, STATUS, REQ and
  DISCONNECT on the floor not measured.

## Reproducing

`docs/bicm-id-results/RESULTS.md`, section "Files": a detached worktree at
ccdcf314 with `scratch_instrumentation.diff` applied, the library built,
`make -C tools BICM_TREE=<dir>`, then the run scripts in the order listed.
