# OSD after BP, with the CRC and known bits, on DATAC16 control frames

Measurement only, 2026-12-02, on a scratch worktree of the development branch
at 3bab1c67 (`osdm/`, detached). Nothing in `/home/user/mercury` was changed;
nothing was committed or pushed. Scratch instrumentation (24 lines, all marked
`OSDM scratch`) is in `tools/scratch_instrumentation.diff`: a log line per
DATAC16 frame sent and decoded (`modem/modem.c`), a hook that hands the stock
path's de-interleaved channel LLRs to a tool (`freedv_700.c`), and an optional
running sum of the posteriors over iterations (`mpdecode_core.c`). With the
hooks NULL nothing changes.

## Short answer

Yes for the frames that reach LDPC, with two conditions: order the basis by
the **accumulated BP posteriors** (by channel LLRs OSD is useless here), and
keep the **CRC as the check**, not as 16 more parity equations. With no known
bits, OSD order 2 recovers 45-56 % of BP failures on AWGN at -12/-13 dB and
24-42 % on CCIR Poor; with a receiver's known bits pinned (BP run again with
them pinned, then OSD-2) it recovers 80 % (POLL, 37 safe bits) to 96 %
(ACCEPT, 81 certain bits) on AWGN, 57-71 % and 92-96 % on CCIR Poor. Cost: ~1 ms for OSD-2 at K = 128, 0.3-0.7 ms with
known bits, against 5-9 ms for the one extra BP run. But at DATAC16's cliff
most lost frames never reach LDPC (acquisition): the 50 % point of
"decoded given acquired" moves 0.7 dB (AWGN) and 1.0 dB (CCIR) with OSD-2
alone and more than 1.5 dB with ACCEPT's known bits, while end-to-end delivery
moves only 0.1-0.4 dB with OSD-2 alone (0.25-1 dB with ACCEPT's known bits).

## The code (checked)

- `ofdm_mode.c` `datac16`: ns 5, np 28, nc 3, QPSK, 32 UW bits: 28 x 4 x 3 x 2
  = 672 bits per packet, 640 after the UW. Code `H_256_768_22` (N 768, K 256,
  512 parity, staircase parity part). `ldpc_mode_specific_setup` gives
  `data_bits_per_frame` = 672 - 32 - 0 - 512 = **128**. In `LDPC_PROT_2020`
  `ldpc_encode_frame` sets data bits 128-255 to 1 and does not send them;
  `ldpc_decode_frame` / `_post` pin them at LLR -100. Sent: 128 data + 512
  parity = **640**: the working code is **(640, 128), rate 0.2**. The
  "(384, 128)" claim is wrong. Confirmed at run time: the stock path hands
  LDPC 640 LLRs per packet; a generator built from `encode()` re-encodes 200
  random payloads exactly as `ldpc_encode_frame` (`osdm_bench selftest`).
- The 128 data bits are 14 payload bytes and a CRC16 (CCITT-FALSE: poly
  0x1021, init 0xFFFF, `freedv_gen_crc16`), big-endian in bytes 14-15, XORed
  with the session seed on transmit (`modem.c` `append_burst_audio`:
  `freedv_gen_crc16(frame, 14) ^ crc_seed`). The seed is a CRC16 over the
  session id, the callee's nonce, the piece size and both callsigns
  (`arq_fsm.c`, 0x5A5A if zero). `freedv_crc16_class` accepts seeded (2) and,
  where allowed, plain (1); DATAC16 accepts both in a session (`modem.c`
  `modem_apply_crc_seed`): CALL, ACCEPT and DISCONNECT are plain, POLL, REQ
  and STATUS seeded. The CRC is affine in the data, so it is 16 linear parity
  equations once the seed is known (checked on 200 payloads).
- Sign: positive LLR = bit 0 (`SumProduct`: `Qi < 0` -> 1; the pinned
  unused bits are 1 at -100). Checked: noise-free decode, and raw hard
  decisions of the captured LLRs have 0 errors at 0 dB.
- BP: sum-product (`mpdecode_core.c`), 100 iterations, early stop off for
  this code (it needs >= 2048 checks). Default Mercury enables no other
  receive attempt for DATAC16 (`modem_freedv.c`: all switches off unless
  `MERCURY_RX_ALL`), so the stock receiver is the normal one.

## Part A: bits a receiver knows before it decodes a control frame

Fourteen `TestMercuryARQTransfer` sessions (sock transport, Watterson engine,
gain 0.3, random payload), all passed:
the two asked for (4 KB, seed 1: white noise No -33; CCIR Poor No -30) and
twelve more for a larger sample (16 KB, seeds 2-4 at No -33 and CCIR Poor
No -30, seeds 2-3 at No -27 and CCIR Poor No -26; 8 KB with B replying 4 KB,
seed 5, at No -33 and CCIR Poor No -30). Each station logged every DATAC16
frame it sent and decoded; `tools/partA.py` predicts each decoded frame from
what that station had at that moment (its callsign, its CALL, the frames it
sent and decoded before). The frame type is a hypothesis the receiver tries;
"certain" means fixed once the type is assumed. No "certain" bit was ever
wrong (0 of 4 107 certain-bit checks over 143 decoded frames).

| frame (receiver) | n | certain | predicted (right/of) mean, min-max | known = certain + predicted right, mean (min-max) |
|---|---|---|---|---|
| CALL (callee) | 15 | 23 | 35/35 | 58 |
| ACCEPT (caller) | 12 | **81** | 4/4 | 85 |
| POLL, first from the peer | 26 | 0, or 64 when the receiver never had data | 69.9 (31-102) | 97.0 (93-102) |
| POLL, a previous one heard | 62 | 0 | 101.0 (77-107) of 112 | 101.0 (77-107) |
| STATUS | 13 | 92 | 14.0 (11-16) of 20 | 106.0 (103-108) |
| REQ (handover ask) | 2 | 81 | 19.5 of 31 | 100.5 |
| DISCONNECT | 13 | 56 | 48/48 | 104 |

The CRC's 16 bits are never "known" here (no frame had all 112 payload bits
known), but with the seed known they are 16 parity equations; used that way
in Part B.

A receiver must pin a **fixed** set of bits. Over the 62 steady-state POLLs
only **37** bits were right every time (`POLL37`: mask
`010000006c000007bfff001cff34`); the 71 bits right in >= 95 % of POLLs
(`POLL71`, `d1100801ffffffffffff001cfff4`) were all right in only 50 of 62
frames; 85 bits at >= 90 %: all right in 32 of 62. Part B uses POLL37,
POLL71 and ACCEPT's 81 certain bits (`ecffffffffff0000f000ffffffff`).

Field by field (byte.bits as in docs/CAROUSEL-ARQ.md):

- **CALL**, heard by a listener. Certain: type CALL2 (0.7-5) and minor 3
  (0.3-2), which is all a minor-3 station takes; 1.7 = 0 (a CALL); 1.0, the
  encryption offer, reserved and sent 0; bytes 2-3, CRC16 of the called
  callsign = the listener's own (one hypothesis per secondary callsign).
  Predictable: bandwidth token (0.1-0, usually the listener's own), TX-MFSK
  bit (0.4, usually 0), the zero bytes after the caller's arithmetic-coded
  callsign (10-13 for callsigns up to 7 characters: TESTA, K7EK, KG9NI 4
  bytes, EA4ABC 5, N3MEL-7 6, LU1ABC-10 7, DL1ABCD-15 8). Unknown: session
  id (1.6-1), the caller's callsign. A repeat CALL is fully predictable from
  the first, if the first was decoded.
- **ACCEPT**, heard by the caller. Certain: type and minor (5 bits); byte 1
  (accept flag and the session id the caller chose); bytes 2-3 (CRC of the
  caller's callsign); 4-5 (CRC of the callsign it called); 8.7-4 (3 zero bits
  and the reserved encryption answer, `arq_protocol_parse_accept` drops the
  frame otherwise); 10-13 zero (same). Predictable: bandwidth token, TX-MFSK,
  control-deaf. Unknown: the nonce (6-7), the start rung (8.2-0), the SNR
  byte (9). 81 certain, 27 unknown.
- **STATUS** (`send_status`): only poll id, has-data, control-deaf, SNR,
  highest block, unopened and the backlog hint are set; level, frames, loss,
  base, the eight need counts, the gap, the handover rung and byte 12 are
  zero: 92 certain bits. Poll id: the id of the receiver's own last POLL.
- **REQ** (`send_req`): loss, base, needs, gap, handover rung and h_n zero:
  81 certain. Level, frames and id are the sender's last round's, which the
  receiver may have heard part of.
- **POLL** (`fill_poll`, `send_poll_ex`): nothing certain in general (type 0,
  or 3 when the sender's application has hung up). If the receiver never had
  data to send, the eight need counts are 127 and the gap 255 (64 certain).
  Otherwise, per-bit accuracy of a last-value predictor (poll ids counting up
  across both ends) over 62 POLLs: type, control-deaf, byte 12 and the need
  counts of blocks 1-7 98-100 %; has-data and poll id 90-98 %; window base
  82-98 %; SNR high bits 85-100 %; rung 72-92 %; frames asked 48-66 %; loss
  64-94 %; need of block 0 21-98 %; gap 37-85 %.
- **DISCONNECT** (`arq_protocol_build_disconnect`): framer byte 0, subtype 4,
  flags 0, session id, seq/ack 0, delay 0 certain (56); bytes 8-13 zero in
  every frame seen (padding, predicted); SNR byte unknown.

Caveats: both stations are TESTA/TESTB at 2300 Hz on the same build, and the
harness gives the same session id (0x34) and nonce in every seed, so the
CALL/ACCEPT sample is narrow (the certain bits do not depend on it). Mostly
one-way transfers: 62 steady POLLs, 2 REQs. Control frames sent on MFSK
(control-deaf peer) are not covered.

## Part B: errors in the most reliable basis of frames BP fails

`tools/osdm_bench.c` (links `libfreedvdata.a`, `utils/bench_common.c`,
`utils/chanutil.c`): random 14-byte payloads with plain CRC16, burst built and
scaled as `utils/rx_bench` does (peak 4000, 0.4 s lead, a burst-length tail),
AWGN set by SNR3k (noise sigma from the burst's power and 3000/4000 of the
band, as rx_bench), CCIR Poor through `chanutil_open` (one continuous fading
process per point, seed 1234+run seed, SNR3k measured per burst by the
model). Stock receiver `freedv_open(FREEDV_MODE_DATAC16)`. Per trial the hook
captures the LLRs of every packet the receiver hands to LDPC; the capture
nearest the codeword sent is kept. No capture = **no LDPC** (no acquisition,
sync lost before the packet ended); best capture with raw BER > 35 % =
**garbage** (a packet decoded from the wrong place); both are excluded from
Part B and counted. On the rest the tool runs the same BP (`run_ldpc_decoder_post`,
pinned bits -100, 100 iterations) and keeps channel LLRs, final posteriors
and the sum of the posteriors over all iterations ("accumulated", free from
the BP run). Its success matched the stock receiver's delivery on every frame
of every run (0 mismatches).

### The cliff

| channel | SNR3k (dB) | trials | no LDPC | garbage | LDPC attempted | BP ok (% of attempted) | BP fail | delivered (% of trials) |
|---|---|---|---|---|---|---|---|---|
| AWGN | -9 | 100 | 1 | 1 | 98 | 100 % | 0 | 98 % |
| AWGN | -10 | 100 | 6 | 1 | 93 | 100 % | 0 | 93 % |
| AWGN | -11 | 100 | 26 | 1 | 73 | 97.3 % | 2 | 71 % |
| AWGN | **-12** | 3200 | 1643 | 65 | 1492 | 77.9 % | **329** | 36.3 % |
| AWGN | **-13** | 5000 | 3773 | 118 | 1109 | 29.3 % | **784** | 6.5 % |
| AWGN | **-14** | 4500 | 4093 | 81 | 326 | 3.7 % | **314** | 0.3 % |
| CCIR Poor | -5.3 | 100 | 18 | 2 | 80 | 92.5 % | 6 | 74 % |
| CCIR Poor | -7.3 | 100 | 22 | 5 | 73 | 87.7 % | 9 | 64 % |
| CCIR Poor | **-9.2** | 3300 | 1220 | 187 | 1893 | 83.0 % | **321** | 47.6 % |
| CCIR Poor | **-11.3** | 2400 | 1284 | 186 | 930 | 59.4 % | **378** | 23.0 % |
| CCIR Poor | **-13.2** | 3600 | 2604 | 333 | 663 | 26.7 % | **486** | 4.9 % |

End to end (delivered per trial) 50 % / 10 %: AWGN about -11.6 / -12.9 dB,
CCIR Poor about -8.9 / -12.7 dB (linear interpolation on the rows below). BP given LDPC attempted, 50 %: AWGN -12.6 dB,
CCIR Poor -11.8 dB. The 100-trial rows are the cliff search (seeds 11, 12);
the bold rows are the Part B runs (seeds 101+103, 102, 104; CCIR 201, 202,
203; CCIR No -20, -18, -16 dB/Hz). The failed frames' own mean SNR3k under
CCIR is lower than the run's (-10.3, -11.7, -12.6 dB): they are the faded
ones.

### Basis errors and real OSD

MRB computed exactly: positions sorted by |value|, columns of the working
generator taken greedily by GF(2) elimination until rank K. Pinned bits are
not in the working code (perfectly reliable). Known payload bits are taken
out of the information set (their values from the payload sent, i.e. a right
prediction); for the posterior variants BP is first run again with them
pinned (+-100), and a frame that pinned BP decodes counts as recovered (0
errors). "OSD-w" columns: share of BP failures with <= w errors in the basis
= what OSD of order w could recover before any gate. Full tables, every
variant (channel LLR, final posterior, accumulated; with/without CRC; three
masks; median, mean, = 0 / <= 1 / <= 2 / <= 3) are in the appendix.

Ordering values compared, no known bits, K = 128, AWGN -13 dB (784 frames):
channel LLRs median 11 errors (<= 3 in 0.3 %), final posterior median 5
(<= 3: 39 %), accumulated median 3 (<= 3: 58 %). Channel LLRs are useless at
a raw BER of 27 %; the rest of the tables use the accumulated posteriors.

Accumulated posteriors, share of BP failures with <= 0/1/2/3 errors in the basis:

| condition | none, K 128 | +CRC, K 112 | POLL37, K 91 | POLL37+CRC, K 75 | ACCEPT81, K 47 | ACCEPT81+CRC, K 31 |
|---|---|---|---|---|---|---|
| AWGN -12 (329) | 30/47/57/63 | 38/56/63/69 | 71/76/80/83 | 75/82/86/89 | 89/94/96/99 | 96/98/99/100 |
| AWGN -13 (784) | 18/34/47/58 | 31/49/63/69 | 69/77/82/86 | 77/84/88/91 | 91/95/96/99 | 95/98/99/100 |
| AWGN -14 (314) | 3/5/8/16 | 5/12/20/27 | 28/43/54/66 | 43/60/70/81 | 85/91/95/98 | 94/98/99/100 |
| CCIR -9.2 (321) | 21/35/43/54 | 31/46/56/63 | 56/65/72/75 | 64/71/77/82 | 84/90/92/95 | 90/95/98/98 |
| CCIR -11.3 (378) | 16/25/35/46 | 27/38/50/58 | 55/63/70/75 | 64/74/80/85 | 88/92/95/98 | 94/97/99/100 |
| CCIR -13.2 (486) | 11/18/25/32 | 18/28/36/43 | 40/50/60/66 | 49/64/71/79 | 83/93/97/99 | 92/98/100/100 |

Median basis errors (accumulated): none 2/3/8 (AWGN -12/-13/-14) and 3/4/7
(CCIR); +CRC 1/2/6 and 2/2.5/5; with known bits 0 everywhere except POLL37 at
AWGN -14 (2; 1 with the CRC) and CCIR -13.2 (1). Means are in the appendix.

**Real OSD, order 2, accumulated ordering, metric = channel LLRs, CRC kept as
the check** (the minimum-distance candidate is accepted only if its CRC16
passes): % of BP failures recovered. In brackets, BP run again with the known
bits pinned, before OSD.

| condition | OSD-2 alone | POLL37 | POLL71 | ACCEPT81 |
|---|---|---|---|---|
| AWGN -12 | 55.6 | 79.6 (50.2) | 92.4 (69.3) | 96.0 (73.9) |
| AWGN -13 | 45.4 | 80.4 (49.0) | 93.6 (73.1) | 96.0 (78.1) |
| AWGN -14 | 8.0 | 51.9 (15.3) | 89.2 (42.7) | 93.6 (56.4) |
| CCIR -9.2 | 42.1 | 70.7 (36.8) | 86.9 (57.6) | 92.2 (61.7) |
| CCIR -11.3 | 34.4 | 69.0 (32.3) | 88.4 (55.8) | 94.2 (65.3) |
| CCIR -13.2 | 23.7 | 57.2 (22.2) | 90.5 (47.3) | 95.7 (53.3) |

Not one wrong decode passed the CRC in these runs (0 of 2 832 wrong OSD
outputs across conditions and masks; 0 of the sign-randomised controls
either): the integrity is CRC16's, one check per
OSD run, the same 2^-16 as a BP decode. POLL71 applies only when all 71
predictions are right (50 of 62 frames in Part A); a wrong prediction makes
the pinned decode fail its CRC rather than deliver a wrong frame, but each
extra hypothesis tried adds another 2^-16 chance.

**The CRC as 16 parity equations** raises the candidate rate (e.g. AWGN -13,
no known bits, 46.7 -> 62.5 % within order 2) but leaves no check: every
candidate passes. A gate on D_best / sum|LLR| set just below the smallest
value of sign-randomised controls (the frame's LLR magnitudes with random
signs, same pipeline) accepted 102 of 294 wrong decodes there, 141 of 251 at
-14 dB, and 2-87 of the wrong ones with known bits. Not usable as tested;
only a much stronger gate (proposal 12's T1/T2 on real noise-only and
wrong-session windows) could rescue it.

Cheapest trick checked and rejected: the hard decisions of the accumulated
posteriors on the 128 data bits were right in 0-6 frames per condition (of
314-784).

### Cost (one core, Intel Xeon 2.1 GHz shared VM, -O2 -march=native, CPU time; Pi 4 not measured)

| working K | case | patterns, order 1 / 2 / 3 | ms per frame, order 0 / 1 / 2 / 3 |
|---|---|---|---|
| 128 | none | 129 / 8 257 / 349 633 | 0.77 / 0.74 / 1.05 / 21.9 |
| 112 | +CRC | 113 / 6 329 / 234 249 | 0.67 / 0.67 / 0.98 / 14.9 |
| 91 | POLL37 | 92 / 4 187 / 125 672 | 0.48 / 0.48 / 0.69 / 8.2 |
| 75 | POLL37+CRC | 76 / 2 851 / 70 376 | 0.49 / 0.49 / 0.63 / 4.8 |
| 57 | POLL71 | 58 / 1 654 / 30 914 | 0.34 / 0.34 / 0.54 / 3.1 |
| 47 | ACCEPT81 | 48 / 1 129 / 17 344 | 0.42 / 0.39 / 0.38 / 1.4 |
| 41 | POLL71+CRC | 42 / 862 / 11 522 | 0.34 / 0.34 / 0.39 / 1.0 |
| 31 | ACCEPT81+CRC | 32 / 497 / 4 992 | 0.30 / 0.30 / 0.32 / 0.6 |

Times include the sort, the elimination and the metric table (0.3-0.7 ms
fixed), from 40 frames at AWGN -13 dB (`partB/timing_order3_final.txt`);
order-2 times over all frames agree (`partB/anal_*.txt`). The extra BP run
with known bits pinned costs 4.5-8.7 ms per failed frame (100 iterations at
most), more than OSD-2. Order 3 adds 6-12 points over order 2 without known
bits (6-11 points; AWGN -13: 47 -> 58 %) for 20x the time; with known bits order 1-2 is
enough.

### What it buys in SNR

Share decoded among frames that reached LDPC = BP + (BP failures x recovered):

| | AWGN -12 / -13 / -14 | 50 % point | CCIR -9.2 / -11.3 / -13.2 | 50 % point |
|---|---|---|---|---|
| BP | 77.9 / 29.3 / 3.7 | -12.6 | 83.0 / 59.4 / 26.7 | -11.8 |
| + OSD-2 | 90.2 / 61.4 / 11.4 | -13.2 (+0.7 dB) | 90.2 / 73.3 / 44.1 | -12.8 (+1.0 dB) |
| POLL37 pinned + OSD-2 | 95.5 / 86.1 / 53.7 | < -14 | 95.0 / 87.4 / 68.6 | < -13.2 |
| ACCEPT81 pinned + OSD-2 | 99.1 / 97.2 / 93.8 | << -14 | 98.7 / 97.6 / 96.8 | << -13.2 |

End to end (per trial) the gain is capped by acquisition: AWGN -13 dB 6.5 ->
13.6 % (OSD-2), 19.1 % (POLL37), 21.6 % (ACCEPT81); CCIR -11.3 dB 23.0 ->
28.4 / 33.9 / 37.8 %. The 10 % end-to-end point moves about 0.4 dB with OSD-2
alone (AWGN -12.9 -> -13.3, CCIR -12.7 -> -13.1) and about 0.9 dB with
ACCEPT's known bits on AWGN (-13.8; beyond -13.2 on CCIR); the 50 % point
moves about 0.1 dB on AWGN and 0.4 dB on CCIR with OSD-2 (0.25 and 1.0 dB
with ACCEPT's bits; the AWGN 50 % point uses the 100-trial -11 dB row). At
-13 dB AWGN 3 773 of 5 000 frames never reached LDPC against 784 BP failures.

## Conclusion

OSD of order 1-2, ordered by the accumulated BP posteriors and with the CRC
kept as the acceptance check, recovers a meaningful share of the DATAC16
frames BP fails: about half on AWGN near the cliff (25-40 % on CCIR Poor)
with no prior, and 80-96 % once the receiver pins the bits it knows (most of
that from BP run again with the pins, which is proposal 05; OSD adds 18-47
points on top). Per frame that reached LDPC it is worth 0.7-1 dB with no
known bits and well over 1.5 dB with an ACCEPT's 81 certain bits. Using the
CRC as parity equations, ordering by channel LLRs, and order 3 do not pay.
The ceiling is acquisition: end to end the gain is 0.1-0.4 dB at the
cliff without known bits, up to ~1 dB with an ACCEPT's, so it is worth
most together with better acquisition (proposals 03/21) and for frames whose
content the receiver can predict (ACCEPT, STATUS, DISCONNECT, repeated CALLs).

## Caveats

- Bench channel, stock receiver, DATAC16 only. Trial counts per point in the
  cliff table; >= 314 BP failures per Part B point. Fading: one continuous
  Watterson process per point; CCIR SNR3k is the model's per-burst
  measurement, averaged.
- Known bits take their values from the payload sent (a right prediction);
  their positions are Part A's fixed masks, on random payloads. Mispredictions
  are not simulated beyond Part A's "all right in 50 of 62" for POLL71.
- False accepts: controls are sign-randomised LLRs, not real noise-only or
  wrong-session windows (those rarely reach LDPC); with ~300 per point a rate
  below ~3e-3 is not resolved. The CRC-as-check variant's integrity rests on
  CRC16 alone, as BP's does; the gate thresholds of proposal 12 were not
  derived here.
- OSD metric: correlation discrepancy on channel LLRs; ordering and the
  order-0 hard decisions from the accumulated posteriors.
- Timing on a shared 4-vCPU VM with other jobs running; a Pi 4 will be
  several times slower (not measured).
- The accumulated posterior needs a 2-line change in `SumProductStall` (a
  running sum of `Qi`); it costs one add per bit per iteration.
- Part A: one build on both ends, test callsigns, few REQs; see its caveats.

## Files (all under osdm-results/)

- `tools/osdm_bench.c` (+ `Makefile`): selftest / collect / analyze.
- `tools/partA.py`, `tools/run_sessions.sh`, `tools/run_reply.sh`,
  `tools/summarize.py`, `tools/arith_len.c` (callsign code lengths).
- `tools/scratch_instrumentation.diff`: the scratch changes.
- `partA_awgn/`, `partA_ccir/` (the two asked-for sessions), `partA_extra/*`
  (twelve more): station logs with the `OSDM` lines.
- `partA_summary.txt`, `partA_frames.tsv`, `partA_masks.json`.
- `cliff/awgn.txt`, `cliff/ccir.txt`; `partB/*.txt` (collection summaries),
  `partB/*.bin` (failed frames: SNR, payload, codeword, LLRs, posteriors,
  accumulated), `partB/anal_*.txt` (analysis output), `partB/masks_final.txt`,
  `partB/timing_order3_final.txt`, `partB/tables_full.md`.
- Scratch worktree: `osdm/` (remove with
  `git -C /home/user/mercury worktree remove --force <path>`).

## Appendix: full tables per condition

Generated by `tools/summarize.py` from `partB/anal_*.txt`. With known bits,
the posterior rows and the BP-accum OSD rows use BP run again with the bits
pinned, and a frame that run decodes counts as recovered; the gate columns
count only the frames OSD actually ran on (the rest pinned BP decoded). Rows
without "+CRC" accept a candidate only if its CRC16 passes; "+CRC" rows have
the CRC inside the code, so the gate there is the D_best/sum|LLR| threshold
alone. Each "wrong acc." is a false accept of that variant.

### AWGN SNR3k -12 dB: 329 BP-failed frames, SNR3k -12.00 dB, raw BER of the failed frames 0.259

- known bits POLL37 (37 of 112 pinned): BP run again with them pinned recovers 165 of 329 (50.2 %)
- known bits POLL71 (71 of 112 pinned): BP run again with them pinned recovers 228 of 329 (69.3 %)
- known bits ACCEPT81 (81 of 112 pinned): BP run again with them pinned recovers 243 of 329 (73.9 %)

Errors of the hard decisions inside the most reliable basis (fraction with 0 / <=1 / <=2 / <=3 = what OSD of order 0/1/2/3 could recover, before any gate):

| ordering values | K | median | mean | =0 | <=1 | <=2 | <=3 |
|---|---|---|---|---|---|---|---|
| channel LLR | 128 | 10.0 | 11.64 | 0.0 % | 0.0 % | 1.5 % | 2.1 % |
| BP final posterior | 128 | 4.0 | 6.65 | 21.0 % | 34.0 % | 42.9 % | 48.9 % |
| BP accumulated | 128 | 2.0 | 4.75 | 29.8 % | 47.1 % | 56.8 % | 63.2 % |
| channel LLR +CRC | 112 | 9.0 | 9.54 | 0.0 % | 0.3 % | 3.0 % | 6.4 % |
| BP final posterior +CRC | 112 | 2.0 | 4.90 | 28.6 % | 44.4 % | 52.6 % | 59.3 % |
| BP accumulated +CRC | 112 | 1.0 | 3.67 | 38.3 % | 56.2 % | 63.2 % | 69.3 % |
| channel LLR +known POLL37 | 91 | 6.0 | 7.28 | 0.3 % | 1.8 % | 8.2 % | 14.9 % |
| BP final posterior +known POLL37 | 91 | 0.0 | 2.11 | 67.5 % | 73.9 % | 77.8 % | 79.9 % |
| BP accumulated +known POLL37 | 91 | 0.0 | 1.64 | 71.1 % | 76.0 % | 79.9 % | 83.0 % |
| channel LLR +CRC +known POLL37 | 75 | 5.0 | 5.48 | 1.5 % | 7.9 % | 18.2 % | 30.4 % |
| BP final posterior +CRC +known POLL37 | 75 | 0.0 | 1.37 | 72.3 % | 77.8 % | 84.2 % | 85.7 % |
| BP accumulated +CRC +known POLL37 | 75 | 0.0 | 1.09 | 74.8 % | 81.5 % | 85.7 % | 89.4 % |
| channel LLR +known POLL71 | 57 | 3.0 | 3.98 | 4.0 % | 16.7 % | 35.6 % | 51.1 % |
| BP final posterior +known POLL71 | 57 | 0.0 | 0.56 | 85.1 % | 88.8 % | 91.2 % | 93.0 % |
| BP accumulated +known POLL71 | 57 | 0.0 | 0.45 | 84.2 % | 90.6 % | 93.0 % | 94.2 % |
| channel LLR +CRC +known POLL71 | 41 | 2.0 | 2.46 | 13.1 % | 37.7 % | 62.9 % | 76.0 % |
| BP final posterior +CRC +known POLL71 | 41 | 0.0 | 0.25 | 88.8 % | 93.9 % | 96.4 % | 98.2 % |
| BP accumulated +CRC +known POLL71 | 41 | 0.0 | 0.19 | 91.8 % | 94.2 % | 97.6 % | 98.5 % |
| channel LLR +known ACCEPT81 | 47 | 2.0 | 2.97 | 8.5 % | 30.4 % | 50.8 % | 66.3 % |
| BP final posterior +known ACCEPT81 | 47 | 0.0 | 0.27 | 88.4 % | 92.4 % | 95.4 % | 98.5 % |
| BP accumulated +known ACCEPT81 | 47 | 0.0 | 0.23 | 89.4 % | 93.6 % | 96.4 % | 98.8 % |
| channel LLR +CRC +known ACCEPT81 | 31 | 1.0 | 1.62 | 26.1 % | 56.2 % | 79.3 % | 89.4 % |
| BP final posterior +CRC +known ACCEPT81 | 31 | 0.0 | 0.11 | 94.2 % | 97.3 % | 99.1 % | 99.4 % |
| BP accumulated +CRC +known ACCEPT81 | 31 | 0.0 | 0.07 | 95.7 % | 98.2 % | 99.1 % | 100.0 % |

Real OSD on the same frames (metric: channel LLRs; "best = truth": the minimum-distance candidate is the codeword sent; gate column for order 2 / BP-accum ordering: right decodes accepted / wrong decodes accepted):

| variant (MRB ordering) | order | by | truth among candidates | best = truth | ms/frame | gate: right acc. | gate: wrong acc. |
|---|---|---|---|---|---|---|---|
| plain | 0 | channel | 0.0 % | 0.0 % | 0.66 |  |  |
| plain | 1 | channel | 0.0 % | 0.0 % | 0.67 |  |  |
| plain | 2 | channel | 1.5 % | 1.5 % | 1.06 |  |  |
| plain | 0 | BP accum | 29.8 % | 29.8 % | 0.68 |  |  |
| plain | 1 | BP accum | 47.1 % | 47.1 % | 0.64 |  |  |
| plain | 2 | BP accum | 56.8 % | 55.6 % | 1.03 | 183/183 | 0/146 |
| +CRC | 0 | channel | 0.0 % | 0.0 % | 0.68 |  |  |
| +CRC | 1 | channel | 0.3 % | 0.3 % | 0.68 |  |  |
| +CRC | 2 | channel | 3.0 % | 3.0 % | 0.98 |  |  |
| +CRC | 0 | BP accum | 38.3 % | 38.3 % | 0.66 |  |  |
| +CRC | 1 | BP accum | 56.2 % | 56.2 % | 0.67 |  |  |
| +CRC | 2 | BP accum | 63.2 % | 63.2 % | 0.97 | 208/208 | 59/121 |
| +known POLL37 | 0 | channel | 0.3 % | 0.3 % | 0.51 |  |  |
| +known POLL37 | 1 | channel | 1.8 % | 1.8 % | 0.51 |  |  |
| +known POLL37 | 2 | channel | 8.2 % | 8.2 % | 0.72 |  |  |
| +known POLL37 | 0 | BP accum | 71.1 % | 71.1 % | 0.53 |  |  |
| +known POLL37 | 1 | BP accum | 76.0 % | 75.7 % | 0.48 |  |  |
| +known POLL37 | 2 | BP accum | 79.9 % | 79.6 % | 0.68 | 97/97 | 0/67 |
| +CRC +known POLL37 | 0 | channel | 1.5 % | 1.5 % | 0.50 |  |  |
| +CRC +known POLL37 | 1 | channel | 7.9 % | 7.9 % | 0.51 |  |  |
| +CRC +known POLL37 | 2 | channel | 18.2 % | 18.2 % | 0.64 |  |  |
| +CRC +known POLL37 | 0 | BP accum | 74.8 % | 74.8 % | 0.48 |  |  |
| +CRC +known POLL37 | 1 | BP accum | 81.5 % | 81.5 % | 0.48 |  |  |
| +CRC +known POLL37 | 2 | BP accum | 85.7 % | 85.7 % | 0.63 | 117/117 | 16/47 |
| +known POLL71 | 0 | channel | 4.0 % | 4.0 % | 0.37 |  |  |
| +known POLL71 | 1 | channel | 16.7 % | 16.7 % | 0.37 |  |  |
| +known POLL71 | 2 | channel | 35.6 % | 35.6 % | 0.45 |  |  |
| +known POLL71 | 0 | BP accum | 84.2 % | 84.2 % | 0.35 |  |  |
| +known POLL71 | 1 | BP accum | 90.6 % | 90.3 % | 0.36 |  |  |
| +known POLL71 | 2 | BP accum | 93.0 % | 92.4 % | 0.44 | 76/76 | 0/25 |
| +CRC +known POLL71 | 0 | channel | 13.1 % | 13.1 % | 0.35 |  |  |
| +CRC +known POLL71 | 1 | channel | 37.7 % | 37.7 % | 0.42 |  |  |
| +CRC +known POLL71 | 2 | channel | 62.9 % | 62.9 % | 0.48 |  |  |
| +CRC +known POLL71 | 0 | BP accum | 91.8 % | 91.8 % | 0.34 |  |  |
| +CRC +known POLL71 | 1 | BP accum | 94.2 % | 94.2 % | 0.34 |  |  |
| +CRC +known POLL71 | 2 | BP accum | 97.6 % | 97.6 % | 0.38 | 93/93 | 7/8 |
| +known ACCEPT81 | 0 | channel | 8.5 % | 8.5 % | 0.35 |  |  |
| +known ACCEPT81 | 1 | channel | 30.4 % | 30.4 % | 0.36 |  |  |
| +known ACCEPT81 | 2 | channel | 50.8 % | 50.8 % | 0.40 |  |  |
| +known ACCEPT81 | 0 | BP accum | 89.4 % | 89.4 % | 0.32 |  |  |
| +known ACCEPT81 | 1 | BP accum | 93.6 % | 93.3 % | 0.33 |  |  |
| +known ACCEPT81 | 2 | BP accum | 96.4 % | 96.0 % | 0.38 | 73/73 | 0/13 |
| +CRC +known ACCEPT81 | 0 | channel | 26.1 % | 26.1 % | 0.31 |  |  |
| +CRC +known ACCEPT81 | 1 | channel | 56.2 % | 56.2 % | 0.31 |  |  |
| +CRC +known ACCEPT81 | 2 | channel | 79.3 % | 79.3 % | 0.33 |  |  |
| +CRC +known ACCEPT81 | 0 | BP accum | 95.7 % | 95.7 % | 0.30 |  |  |
| +CRC +known ACCEPT81 | 1 | BP accum | 98.2 % | 98.2 % | 0.35 |  |  |
| +CRC +known ACCEPT81 | 2 | BP accum | 99.1 % | 99.1 % | 0.33 | 83/83 | 3/3 |

### AWGN SNR3k -13 dB: 784 BP-failed frames, SNR3k -13.00 dB, raw BER of the failed frames 0.266

- known bits POLL37 (37 of 112 pinned): BP run again with them pinned recovers 384 of 784 (49.0 %)
- known bits POLL71 (71 of 112 pinned): BP run again with them pinned recovers 573 of 784 (73.1 %)
- known bits ACCEPT81 (81 of 112 pinned): BP run again with them pinned recovers 612 of 784 (78.1 %)

Errors of the hard decisions inside the most reliable basis (fraction with 0 / <=1 / <=2 / <=3 = what OSD of order 0/1/2/3 could recover, before any gate):

| ordering values | K | median | mean | =0 | <=1 | <=2 | <=3 |
|---|---|---|---|---|---|---|---|
| channel LLR | 128 | 11.0 | 12.12 | 0.0 % | 0.0 % | 0.0 % | 0.3 % |
| BP final posterior | 128 | 5.0 | 7.08 | 9.6 % | 20.4 % | 31.0 % | 39.4 % |
| BP accumulated | 128 | 3.0 | 4.88 | 17.6 % | 33.7 % | 46.7 % | 58.4 % |
| channel LLR +CRC | 112 | 9.0 | 9.81 | 0.0 % | 0.1 % | 0.5 % | 2.3 % |
| BP final posterior +CRC | 112 | 3.0 | 5.05 | 19.5 % | 34.4 % | 45.0 % | 54.0 % |
| BP accumulated +CRC | 112 | 2.0 | 3.49 | 30.5 % | 48.7 % | 62.5 % | 69.1 % |
| channel LLR +known POLL37 | 91 | 7.0 | 7.40 | 0.1 % | 0.6 % | 2.2 % | 8.7 % |
| BP final posterior +known POLL37 | 91 | 0.0 | 1.97 | 63.4 % | 71.7 % | 76.8 % | 80.7 % |
| BP accumulated +known POLL37 | 91 | 0.0 | 1.50 | 69.0 % | 76.8 % | 81.6 % | 85.7 % |
| channel LLR +CRC +known POLL37 | 75 | 5.0 | 5.50 | 0.5 % | 2.8 % | 11.2 % | 27.6 % |
| BP final posterior +CRC +known POLL37 | 75 | 0.0 | 1.19 | 72.6 % | 79.5 % | 83.5 % | 87.5 % |
| BP accumulated +CRC +known POLL37 | 75 | 0.0 | 0.92 | 77.2 % | 83.7 % | 87.8 % | 90.9 % |
| channel LLR +known POLL71 | 57 | 3.0 | 3.83 | 2.7 % | 12.8 % | 31.0 % | 54.1 % |
| BP final posterior +known POLL71 | 57 | 0.0 | 0.42 | 87.0 % | 92.0 % | 93.4 % | 95.2 % |
| BP accumulated +known POLL71 | 57 | 0.0 | 0.33 | 88.3 % | 92.6 % | 95.0 % | 96.9 % |
| channel LLR +CRC +known POLL71 | 41 | 2.0 | 2.35 | 11.2 % | 35.1 % | 61.7 % | 79.8 % |
| BP final posterior +CRC +known POLL71 | 41 | 0.0 | 0.20 | 91.6 % | 95.2 % | 97.3 % | 98.1 % |
| BP accumulated +CRC +known POLL71 | 41 | 0.0 | 0.17 | 93.1 % | 96.0 % | 97.3 % | 98.3 % |
| channel LLR +known ACCEPT81 | 47 | 3.0 | 2.93 | 5.9 % | 23.9 % | 49.4 % | 70.0 % |
| BP final posterior +known ACCEPT81 | 47 | 0.0 | 0.26 | 89.8 % | 93.2 % | 95.7 % | 98.0 % |
| BP accumulated +known ACCEPT81 | 47 | 0.0 | 0.22 | 90.9 % | 94.6 % | 96.4 % | 98.5 % |
| channel LLR +CRC +known ACCEPT81 | 31 | 1.0 | 1.61 | 20.8 % | 56.8 % | 78.8 % | 90.8 % |
| BP final posterior +CRC +known ACCEPT81 | 31 | 0.0 | 0.11 | 93.9 % | 97.1 % | 99.0 % | 99.5 % |
| BP accumulated +CRC +known ACCEPT81 | 31 | 0.0 | 0.09 | 95.0 % | 97.7 % | 99.1 % | 99.6 % |

Real OSD on the same frames (metric: channel LLRs; "best = truth": the minimum-distance candidate is the codeword sent; gate column for order 2 / BP-accum ordering: right decodes accepted / wrong decodes accepted):

| variant (MRB ordering) | order | by | truth among candidates | best = truth | ms/frame | gate: right acc. | gate: wrong acc. |
|---|---|---|---|---|---|---|---|
| plain | 0 | channel | 0.0 % | 0.0 % | 0.67 |  |  |
| plain | 1 | channel | 0.0 % | 0.0 % | 0.67 |  |  |
| plain | 2 | channel | 0.0 % | 0.0 % | 1.11 |  |  |
| plain | 0 | BP accum | 17.6 % | 17.6 % | 0.64 |  |  |
| plain | 1 | BP accum | 33.7 % | 33.5 % | 0.66 |  |  |
| plain | 2 | BP accum | 46.7 % | 45.4 % | 1.05 | 356/356 | 0/428 |
| +CRC | 0 | channel | 0.0 % | 0.0 % | 0.68 |  |  |
| +CRC | 1 | channel | 0.1 % | 0.1 % | 0.72 |  |  |
| +CRC | 2 | channel | 0.5 % | 0.5 % | 0.98 |  |  |
| +CRC | 0 | BP accum | 30.5 % | 30.5 % | 0.67 |  |  |
| +CRC | 1 | BP accum | 48.7 % | 48.7 % | 0.68 |  |  |
| +CRC | 2 | BP accum | 62.5 % | 62.5 % | 0.99 | 490/490 | 102/294 |
| +known POLL37 | 0 | channel | 0.1 % | 0.1 % | 0.51 |  |  |
| +known POLL37 | 1 | channel | 0.6 % | 0.6 % | 0.52 |  |  |
| +known POLL37 | 2 | channel | 2.2 % | 2.2 % | 0.72 |  |  |
| +known POLL37 | 0 | BP accum | 69.0 % | 69.0 % | 0.48 |  |  |
| +known POLL37 | 1 | BP accum | 76.8 % | 76.3 % | 0.48 |  |  |
| +known POLL37 | 2 | BP accum | 81.6 % | 80.4 % | 0.69 | 246/246 | 0/154 |
| +CRC +known POLL37 | 0 | channel | 0.5 % | 0.5 % | 0.51 |  |  |
| +CRC +known POLL37 | 1 | channel | 2.8 % | 2.8 % | 0.51 |  |  |
| +CRC +known POLL37 | 2 | channel | 11.2 % | 11.2 % | 0.64 |  |  |
| +CRC +known POLL37 | 0 | BP accum | 77.2 % | 77.2 % | 0.48 |  |  |
| +CRC +known POLL37 | 1 | BP accum | 83.7 % | 83.7 % | 0.48 |  |  |
| +CRC +known POLL37 | 2 | BP accum | 87.8 % | 87.6 % | 0.63 | 303/303 | 83/97 |
| +known POLL71 | 0 | channel | 2.7 % | 2.7 % | 0.38 |  |  |
| +known POLL71 | 1 | channel | 12.8 % | 12.8 % | 0.37 |  |  |
| +known POLL71 | 2 | channel | 31.0 % | 31.0 % | 0.45 |  |  |
| +known POLL71 | 0 | BP accum | 88.3 % | 88.3 % | 0.35 |  |  |
| +known POLL71 | 1 | BP accum | 92.6 % | 92.1 % | 0.35 |  |  |
| +known POLL71 | 2 | BP accum | 95.0 % | 93.6 % | 0.43 | 161/161 | 0/50 |
| +CRC +known POLL71 | 0 | channel | 11.2 % | 11.2 % | 0.35 |  |  |
| +CRC +known POLL71 | 1 | channel | 35.1 % | 35.1 % | 0.35 |  |  |
| +CRC +known POLL71 | 2 | channel | 61.7 % | 61.7 % | 0.39 |  |  |
| +CRC +known POLL71 | 0 | BP accum | 93.1 % | 93.1 % | 0.34 |  |  |
| +CRC +known POLL71 | 1 | BP accum | 96.0 % | 96.0 % | 0.34 |  |  |
| +CRC +known POLL71 | 2 | BP accum | 97.3 % | 97.3 % | 0.39 | 190/190 | 21/21 |
| +known ACCEPT81 | 0 | channel | 5.9 % | 5.9 % | 0.35 |  |  |
| +known ACCEPT81 | 1 | channel | 23.9 % | 23.9 % | 0.39 |  |  |
| +known ACCEPT81 | 2 | channel | 49.4 % | 49.4 % | 0.41 |  |  |
| +known ACCEPT81 | 0 | BP accum | 90.9 % | 90.9 % | 0.33 |  |  |
| +known ACCEPT81 | 1 | BP accum | 94.6 % | 94.6 % | 0.33 |  |  |
| +known ACCEPT81 | 2 | BP accum | 96.4 % | 96.0 % | 0.40 | 141/141 | 0/31 |
| +CRC +known ACCEPT81 | 0 | channel | 20.8 % | 20.8 % | 0.38 |  |  |
| +CRC +known ACCEPT81 | 1 | channel | 56.8 % | 56.8 % | 0.32 |  |  |
| +CRC +known ACCEPT81 | 2 | channel | 78.8 % | 78.8 % | 0.34 |  |  |
| +CRC +known ACCEPT81 | 0 | BP accum | 95.0 % | 95.0 % | 0.30 |  |  |
| +CRC +known ACCEPT81 | 1 | BP accum | 97.7 % | 97.7 % | 0.30 |  |  |
| +CRC +known ACCEPT81 | 2 | BP accum | 99.1 % | 99.1 % | 0.33 | 165/165 | 7/7 |

### AWGN SNR3k -14 dB: 314 BP-failed frames, SNR3k -14.00 dB, raw BER of the failed frames 0.288

- known bits POLL37 (37 of 112 pinned): BP run again with them pinned recovers 48 of 314 (15.3 %)
- known bits POLL71 (71 of 112 pinned): BP run again with them pinned recovers 134 of 314 (42.7 %)
- known bits ACCEPT81 (81 of 112 pinned): BP run again with them pinned recovers 177 of 314 (56.4 %)

Errors of the hard decisions inside the most reliable basis (fraction with 0 / <=1 / <=2 / <=3 = what OSD of order 0/1/2/3 could recover, before any gate):

| ordering values | K | median | mean | =0 | <=1 | <=2 | <=3 |
|---|---|---|---|---|---|---|---|
| channel LLR | 128 | 15.0 | 15.25 | 0.0 % | 0.0 % | 0.0 % | 0.0 % |
| BP final posterior | 128 | 12.0 | 12.17 | 1.6 % | 3.2 % | 5.4 % | 8.9 % |
| BP accumulated | 128 | 8.0 | 9.03 | 2.5 % | 4.8 % | 8.3 % | 15.6 % |
| channel LLR +CRC | 112 | 12.0 | 12.56 | 0.0 % | 0.0 % | 0.0 % | 0.0 % |
| BP final posterior +CRC | 112 | 9.0 | 9.11 | 3.2 % | 5.7 % | 11.5 % | 16.6 % |
| BP accumulated +CRC | 112 | 6.0 | 6.83 | 4.8 % | 12.4 % | 20.1 % | 27.4 % |
| channel LLR +known POLL37 | 91 | 9.0 | 9.62 | 0.0 % | 0.0 % | 1.0 % | 3.2 % |
| BP final posterior +known POLL37 | 91 | 3.0 | 4.22 | 24.5 % | 33.4 % | 45.2 % | 53.5 % |
| BP accumulated +known POLL37 | 91 | 2.0 | 3.07 | 27.7 % | 43.0 % | 53.8 % | 66.2 % |
| channel LLR +CRC +known POLL37 | 75 | 7.0 | 7.21 | 0.0 % | 0.6 % | 3.2 % | 9.6 % |
| BP final posterior +CRC +known POLL37 | 75 | 1.5 | 2.56 | 36.0 % | 50.0 % | 60.2 % | 70.1 % |
| BP accumulated +CRC +known POLL37 | 75 | 1.0 | 1.84 | 43.0 % | 59.9 % | 70.4 % | 80.6 % |
| channel LLR +known POLL71 | 57 | 5.0 | 5.06 | 0.6 % | 5.1 % | 12.7 % | 28.0 % |
| BP final posterior +known POLL71 | 57 | 0.0 | 0.71 | 74.2 % | 83.4 % | 90.4 % | 93.6 % |
| BP accumulated +known POLL71 | 57 | 0.0 | 0.56 | 76.4 % | 86.3 % | 91.1 % | 95.5 % |
| channel LLR +CRC +known POLL71 | 41 | 3.0 | 3.13 | 3.8 % | 20.1 % | 41.4 % | 61.1 % |
| BP final posterior +CRC +known POLL71 | 41 | 0.0 | 0.36 | 82.5 % | 91.1 % | 96.5 % | 96.8 % |
| BP accumulated +CRC +known POLL71 | 41 | 0.0 | 0.26 | 85.7 % | 93.6 % | 97.5 % | 98.4 % |
| channel LLR +known ACCEPT81 | 47 | 4.0 | 3.88 | 1.9 % | 10.2 % | 26.4 % | 48.4 % |
| BP final posterior +known ACCEPT81 | 47 | 0.0 | 0.39 | 81.8 % | 89.8 % | 95.2 % | 97.5 % |
| BP accumulated +known ACCEPT81 | 47 | 0.0 | 0.32 | 84.7 % | 91.1 % | 94.6 % | 98.4 % |
| channel LLR +CRC +known ACCEPT81 | 31 | 2.0 | 2.15 | 11.8 % | 36.9 % | 64.3 % | 83.1 % |
| BP final posterior +CRC +known ACCEPT81 | 31 | 0.0 | 0.13 | 90.8 % | 97.1 % | 99.0 % | 100.0 % |
| BP accumulated +CRC +known ACCEPT81 | 31 | 0.0 | 0.09 | 93.6 % | 98.1 % | 99.4 % | 100.0 % |

Real OSD on the same frames (metric: channel LLRs; "best = truth": the minimum-distance candidate is the codeword sent; gate column for order 2 / BP-accum ordering: right decodes accepted / wrong decodes accepted):

| variant (MRB ordering) | order | by | truth among candidates | best = truth | ms/frame | gate: right acc. | gate: wrong acc. |
|---|---|---|---|---|---|---|---|
| plain | 0 | channel | 0.0 % | 0.0 % | 0.68 |  |  |
| plain | 1 | channel | 0.0 % | 0.0 % | 0.70 |  |  |
| plain | 2 | channel | 0.0 % | 0.0 % | 1.07 |  |  |
| plain | 0 | BP accum | 2.5 % | 2.5 % | 0.65 |  |  |
| plain | 1 | BP accum | 4.8 % | 4.5 % | 0.66 |  |  |
| plain | 2 | BP accum | 8.3 % | 8.0 % | 1.05 | 25/25 | 0/289 |
| +CRC | 0 | channel | 0.0 % | 0.0 % | 0.79 |  |  |
| +CRC | 1 | channel | 0.0 % | 0.0 % | 0.68 |  |  |
| +CRC | 2 | channel | 0.0 % | 0.0 % | 0.98 |  |  |
| +CRC | 0 | BP accum | 4.8 % | 4.8 % | 0.67 |  |  |
| +CRC | 1 | BP accum | 12.4 % | 12.4 % | 0.67 |  |  |
| +CRC | 2 | BP accum | 20.1 % | 20.1 % | 0.97 | 63/63 | 141/251 |
| +known POLL37 | 0 | channel | 0.0 % | 0.0 % | 0.51 |  |  |
| +known POLL37 | 1 | channel | 0.0 % | 0.0 % | 0.52 |  |  |
| +known POLL37 | 2 | channel | 1.0 % | 1.0 % | 0.71 |  |  |
| +known POLL37 | 0 | BP accum | 27.7 % | 27.7 % | 0.48 |  |  |
| +known POLL37 | 1 | BP accum | 43.0 % | 42.4 % | 0.49 |  |  |
| +known POLL37 | 2 | BP accum | 53.8 % | 51.9 % | 0.71 | 115/115 | 0/151 |
| +CRC +known POLL37 | 0 | channel | 0.0 % | 0.0 % | 0.51 |  |  |
| +CRC +known POLL37 | 1 | channel | 0.6 % | 0.6 % | 0.60 |  |  |
| +CRC +known POLL37 | 2 | channel | 3.2 % | 3.2 % | 0.64 |  |  |
| +CRC +known POLL37 | 0 | BP accum | 43.0 % | 43.0 % | 0.49 |  |  |
| +CRC +known POLL37 | 1 | BP accum | 59.9 % | 59.9 % | 0.49 |  |  |
| +CRC +known POLL37 | 2 | BP accum | 70.4 % | 70.4 % | 0.66 | 173/173 | 87/93 |
| +known POLL71 | 0 | channel | 0.6 % | 0.6 % | 0.38 |  |  |
| +known POLL71 | 1 | channel | 5.1 % | 5.1 % | 0.38 |  |  |
| +known POLL71 | 2 | channel | 12.7 % | 12.7 % | 0.45 |  |  |
| +known POLL71 | 0 | BP accum | 76.4 % | 76.4 % | 0.35 |  |  |
| +known POLL71 | 1 | BP accum | 86.3 % | 85.4 % | 0.35 |  |  |
| +known POLL71 | 2 | BP accum | 91.1 % | 89.2 % | 0.43 | 146/146 | 0/34 |
| +CRC +known POLL71 | 0 | channel | 3.8 % | 3.8 % | 0.35 |  |  |
| +CRC +known POLL71 | 1 | channel | 20.1 % | 20.1 % | 0.35 |  |  |
| +CRC +known POLL71 | 2 | channel | 41.4 % | 41.4 % | 0.39 |  |  |
| +CRC +known POLL71 | 0 | BP accum | 85.7 % | 85.7 % | 0.34 |  |  |
| +CRC +known POLL71 | 1 | BP accum | 93.6 % | 93.6 % | 0.34 |  |  |
| +CRC +known POLL71 | 2 | BP accum | 97.5 % | 97.5 % | 0.38 | 172/172 | 8/8 |
| +known ACCEPT81 | 0 | channel | 1.9 % | 1.9 % | 0.35 |  |  |
| +known ACCEPT81 | 1 | channel | 10.2 % | 10.2 % | 0.35 |  |  |
| +known ACCEPT81 | 2 | channel | 26.4 % | 26.4 % | 0.40 |  |  |
| +known ACCEPT81 | 0 | BP accum | 84.7 % | 84.7 % | 0.33 |  |  |
| +known ACCEPT81 | 1 | BP accum | 91.1 % | 90.8 % | 0.33 |  |  |
| +known ACCEPT81 | 2 | BP accum | 94.6 % | 93.6 % | 0.38 | 117/117 | 0/20 |
| +CRC +known ACCEPT81 | 0 | channel | 11.8 % | 11.8 % | 0.31 |  |  |
| +CRC +known ACCEPT81 | 1 | channel | 36.9 % | 36.9 % | 0.31 |  |  |
| +CRC +known ACCEPT81 | 2 | channel | 64.3 % | 64.3 % | 0.34 |  |  |
| +CRC +known ACCEPT81 | 0 | BP accum | 93.6 % | 93.6 % | 0.30 |  |  |
| +CRC +known ACCEPT81 | 1 | BP accum | 98.1 % | 98.1 % | 0.30 |  |  |
| +CRC +known ACCEPT81 | 2 | BP accum | 99.4 % | 99.4 % | 0.32 | 135/135 | 2/2 |

### CCIR Poor No -20 (SNR3k -9.2 dB): 321 BP-failed frames, SNR3k -10.28 dB, raw BER of the failed frames 0.286

- known bits POLL37 (37 of 112 pinned): BP run again with them pinned recovers 118 of 321 (36.8 %)
- known bits POLL71 (71 of 112 pinned): BP run again with them pinned recovers 185 of 321 (57.6 %)
- known bits ACCEPT81 (81 of 112 pinned): BP run again with them pinned recovers 198 of 321 (61.7 %)

Errors of the hard decisions inside the most reliable basis (fraction with 0 / <=1 / <=2 / <=3 = what OSD of order 0/1/2/3 could recover, before any gate):

| ordering values | K | median | mean | =0 | <=1 | <=2 | <=3 |
|---|---|---|---|---|---|---|---|
| channel LLR | 128 | 8.0 | 9.98 | 1.2 % | 3.4 % | 9.0 % | 15.0 % |
| BP final posterior | 128 | 6.0 | 8.08 | 14.3 % | 25.2 % | 29.0 % | 37.4 % |
| BP accumulated | 128 | 3.0 | 6.15 | 20.9 % | 34.9 % | 43.3 % | 53.6 % |
| channel LLR +CRC | 112 | 6.0 | 7.82 | 3.4 % | 10.0 % | 18.1 % | 26.8 % |
| BP final posterior +CRC | 112 | 3.0 | 5.78 | 21.8 % | 33.3 % | 45.5 % | 52.0 % |
| BP accumulated +CRC | 112 | 2.0 | 4.59 | 31.2 % | 46.1 % | 56.1 % | 62.6 % |
| channel LLR +known POLL37 | 91 | 4.0 | 5.90 | 7.8 % | 18.4 % | 29.3 % | 38.9 % |
| BP final posterior +known POLL37 | 91 | 0.0 | 2.98 | 51.1 % | 63.2 % | 67.6 % | 72.0 % |
| BP accumulated +known POLL37 | 91 | 0.0 | 2.42 | 56.4 % | 65.1 % | 72.0 % | 75.4 % |
| channel LLR +CRC +known POLL37 | 75 | 3.0 | 4.26 | 15.3 % | 31.5 % | 44.5 % | 59.5 % |
| BP final posterior +CRC +known POLL37 | 75 | 0.0 | 1.91 | 60.7 % | 71.0 % | 73.2 % | 77.6 % |
| BP accumulated +CRC +known POLL37 | 75 | 0.0 | 1.68 | 63.6 % | 70.7 % | 77.3 % | 82.2 % |
| channel LLR +known POLL71 | 57 | 2.0 | 3.09 | 21.2 % | 43.9 % | 60.7 % | 70.4 % |
| BP final posterior +known POLL71 | 57 | 0.0 | 0.80 | 77.3 % | 83.5 % | 87.9 % | 92.2 % |
| BP accumulated +known POLL71 | 57 | 0.0 | 0.74 | 77.3 % | 84.7 % | 90.0 % | 92.8 % |
| channel LLR +CRC +known POLL71 | 41 | 1.0 | 1.91 | 40.2 % | 65.7 % | 73.2 % | 82.6 % |
| BP final posterior +CRC +known POLL71 | 41 | 0.0 | 0.41 | 84.4 % | 90.7 % | 93.5 % | 96.3 % |
| BP accumulated +CRC +known POLL71 | 41 | 0.0 | 0.38 | 85.7 % | 90.7 % | 94.7 % | 96.9 % |
| channel LLR +known ACCEPT81 | 47 | 1.0 | 2.33 | 33.6 % | 56.1 % | 68.5 % | 77.3 % |
| BP final posterior +known ACCEPT81 | 47 | 0.0 | 0.49 | 83.2 % | 88.8 % | 92.5 % | 94.4 % |
| BP accumulated +known ACCEPT81 | 47 | 0.0 | 0.48 | 84.1 % | 90.0 % | 92.2 % | 95.0 % |
| channel LLR +CRC +known ACCEPT81 | 31 | 0.0 | 1.34 | 54.5 % | 71.7 % | 81.3 % | 88.2 % |
| BP final posterior +CRC +known ACCEPT81 | 31 | 0.0 | 0.22 | 88.5 % | 94.7 % | 96.9 % | 99.1 % |
| BP accumulated +CRC +known ACCEPT81 | 31 | 0.0 | 0.20 | 90.3 % | 94.7 % | 97.5 % | 98.4 % |

Real OSD on the same frames (metric: channel LLRs; "best = truth": the minimum-distance candidate is the codeword sent; gate column for order 2 / BP-accum ordering: right decodes accepted / wrong decodes accepted):

| variant (MRB ordering) | order | by | truth among candidates | best = truth | ms/frame | gate: right acc. | gate: wrong acc. |
|---|---|---|---|---|---|---|---|
| plain | 0 | channel | 1.2 % | 1.2 % | 0.67 |  |  |
| plain | 1 | channel | 3.4 % | 3.4 % | 0.67 |  |  |
| plain | 2 | channel | 9.0 % | 9.0 % | 1.06 |  |  |
| plain | 0 | BP accum | 20.9 % | 20.9 % | 0.65 |  |  |
| plain | 1 | BP accum | 34.9 % | 34.3 % | 0.65 |  |  |
| plain | 2 | BP accum | 43.3 % | 42.1 % | 1.05 | 135/135 | 0/186 |
| +CRC | 0 | channel | 3.4 % | 3.4 % | 0.67 |  |  |
| +CRC | 1 | channel | 10.0 % | 10.0 % | 0.68 |  |  |
| +CRC | 2 | channel | 18.1 % | 18.1 % | 1.03 |  |  |
| +CRC | 0 | BP accum | 31.2 % | 31.2 % | 0.67 |  |  |
| +CRC | 1 | BP accum | 46.1 % | 46.1 % | 0.67 |  |  |
| +CRC | 2 | BP accum | 56.1 % | 56.1 % | 1.02 | 162/180 | 7/141 |
| +known POLL37 | 0 | channel | 7.8 % | 7.8 % | 0.51 |  |  |
| +known POLL37 | 1 | channel | 18.4 % | 18.4 % | 0.51 |  |  |
| +known POLL37 | 2 | channel | 29.3 % | 29.3 % | 0.71 |  |  |
| +known POLL37 | 0 | BP accum | 56.4 % | 56.4 % | 0.59 |  |  |
| +known POLL37 | 1 | BP accum | 65.1 % | 64.5 % | 0.52 |  |  |
| +known POLL37 | 2 | BP accum | 72.0 % | 70.7 % | 0.71 | 109/109 | 0/94 |
| +CRC +known POLL37 | 0 | channel | 15.3 % | 15.3 % | 0.54 |  |  |
| +CRC +known POLL37 | 1 | channel | 31.5 % | 31.5 % | 0.52 |  |  |
| +CRC +known POLL37 | 2 | channel | 44.5 % | 44.5 % | 0.65 |  |  |
| +CRC +known POLL37 | 0 | BP accum | 63.6 % | 63.6 % | 0.51 |  |  |
| +CRC +known POLL37 | 1 | BP accum | 70.7 % | 70.7 % | 0.50 |  |  |
| +CRC +known POLL37 | 2 | BP accum | 77.3 % | 77.3 % | 0.65 | 124/130 | 3/73 |
| +known POLL71 | 0 | channel | 21.2 % | 21.2 % | 0.37 |  |  |
| +known POLL71 | 1 | channel | 43.9 % | 43.6 % | 0.37 |  |  |
| +known POLL71 | 2 | channel | 60.7 % | 60.4 % | 0.45 |  |  |
| +known POLL71 | 0 | BP accum | 77.3 % | 77.3 % | 0.35 |  |  |
| +known POLL71 | 1 | BP accum | 84.7 % | 83.8 % | 0.35 |  |  |
| +known POLL71 | 2 | BP accum | 90.0 % | 86.9 % | 0.46 | 94/94 | 0/42 |
| +CRC +known POLL71 | 0 | channel | 40.2 % | 40.2 % | 0.35 |  |  |
| +CRC +known POLL71 | 1 | channel | 65.7 % | 65.7 % | 0.35 |  |  |
| +CRC +known POLL71 | 2 | channel | 73.2 % | 73.2 % | 0.39 |  |  |
| +CRC +known POLL71 | 0 | BP accum | 85.7 % | 85.7 % | 0.34 |  |  |
| +CRC +known POLL71 | 1 | BP accum | 90.7 % | 90.7 % | 0.34 |  |  |
| +CRC +known POLL71 | 2 | BP accum | 94.7 % | 94.7 % | 0.38 | 119/119 | 11/17 |
| +known ACCEPT81 | 0 | channel | 33.6 % | 33.6 % | 0.36 |  |  |
| +known ACCEPT81 | 1 | channel | 56.1 % | 56.1 % | 0.35 |  |  |
| +known ACCEPT81 | 2 | channel | 68.5 % | 68.5 % | 0.40 |  |  |
| +known ACCEPT81 | 0 | BP accum | 84.1 % | 84.1 % | 0.33 |  |  |
| +known ACCEPT81 | 1 | BP accum | 90.0 % | 90.0 % | 0.33 |  |  |
| +known ACCEPT81 | 2 | BP accum | 92.2 % | 92.2 % | 0.38 | 98/98 | 0/25 |
| +CRC +known ACCEPT81 | 0 | channel | 54.5 % | 54.5 % | 0.32 |  |  |
| +CRC +known ACCEPT81 | 1 | channel | 71.7 % | 71.7 % | 0.32 |  |  |
| +CRC +known ACCEPT81 | 2 | channel | 81.3 % | 81.3 % | 0.34 |  |  |
| +CRC +known ACCEPT81 | 0 | BP accum | 90.3 % | 90.3 % | 0.30 |  |  |
| +CRC +known ACCEPT81 | 1 | BP accum | 94.7 % | 94.7 % | 0.30 |  |  |
| +CRC +known ACCEPT81 | 2 | BP accum | 97.5 % | 97.5 % | 0.33 | 115/115 | 7/8 |

### CCIR Poor No -18 (SNR3k -11.3 dB): 378 BP-failed frames, SNR3k -11.65 dB, raw BER of the failed frames 0.292

- known bits POLL37 (37 of 112 pinned): BP run again with them pinned recovers 122 of 378 (32.3 %)
- known bits POLL71 (71 of 112 pinned): BP run again with them pinned recovers 211 of 378 (55.8 %)
- known bits ACCEPT81 (81 of 112 pinned): BP run again with them pinned recovers 247 of 378 (65.3 %)

Errors of the hard decisions inside the most reliable basis (fraction with 0 / <=1 / <=2 / <=3 = what OSD of order 0/1/2/3 could recover, before any gate):

| ordering values | K | median | mean | =0 | <=1 | <=2 | <=3 |
|---|---|---|---|---|---|---|---|
| channel LLR | 128 | 9.0 | 10.22 | 1.1 % | 2.4 % | 4.2 % | 6.3 % |
| BP final posterior | 128 | 7.0 | 8.74 | 11.4 % | 16.7 % | 23.3 % | 30.2 % |
| BP accumulated | 128 | 4.0 | 6.28 | 15.6 % | 25.4 % | 35.4 % | 46.3 % |
| channel LLR +CRC | 112 | 6.0 | 7.83 | 2.1 % | 4.8 % | 9.5 % | 17.2 % |
| BP final posterior +CRC | 112 | 4.0 | 6.22 | 17.5 % | 27.8 % | 35.2 % | 44.4 % |
| BP accumulated +CRC | 112 | 2.5 | 4.50 | 27.2 % | 37.6 % | 50.0 % | 57.9 % |
| channel LLR +known POLL37 | 91 | 5.0 | 5.80 | 3.2 % | 10.6 % | 19.8 % | 30.2 % |
| BP final posterior +known POLL37 | 91 | 1.0 | 3.04 | 48.4 % | 55.8 % | 62.7 % | 68.3 % |
| BP accumulated +known POLL37 | 91 | 0.0 | 2.33 | 54.8 % | 63.2 % | 70.4 % | 75.4 % |
| channel LLR +CRC +known POLL37 | 75 | 3.0 | 3.90 | 9.3 % | 22.2 % | 39.4 % | 57.1 % |
| BP final posterior +CRC +known POLL37 | 75 | 0.0 | 1.83 | 56.9 % | 67.2 % | 75.1 % | 79.9 % |
| BP accumulated +CRC +known POLL37 | 75 | 0.0 | 1.42 | 64.0 % | 73.8 % | 79.6 % | 84.7 % |
| channel LLR +known POLL71 | 57 | 2.0 | 2.75 | 18.3 % | 36.8 % | 58.2 % | 73.8 % |
| BP final posterior +known POLL71 | 57 | 0.0 | 0.67 | 78.0 % | 83.6 % | 88.1 % | 91.8 % |
| BP accumulated +known POLL71 | 57 | 0.0 | 0.53 | 80.7 % | 86.0 % | 90.5 % | 95.2 % |
| channel LLR +CRC +known POLL71 | 41 | 1.0 | 1.53 | 38.9 % | 65.6 % | 78.3 % | 87.3 % |
| BP final posterior +CRC +known POLL71 | 41 | 0.0 | 0.31 | 85.2 % | 91.5 % | 96.6 % | 98.7 % |
| BP accumulated +CRC +known POLL71 | 41 | 0.0 | 0.24 | 87.0 % | 93.1 % | 98.1 % | 99.2 % |
| channel LLR +known ACCEPT81 | 47 | 1.0 | 1.93 | 29.6 % | 56.3 % | 73.5 % | 83.6 % |
| BP final posterior +known ACCEPT81 | 47 | 0.0 | 0.39 | 84.4 % | 91.0 % | 93.7 % | 95.8 % |
| BP accumulated +known ACCEPT81 | 47 | 0.0 | 0.31 | 87.8 % | 91.5 % | 95.2 % | 97.6 % |
| channel LLR +CRC +known ACCEPT81 | 31 | 0.0 | 0.92 | 55.6 % | 78.3 % | 88.1 % | 93.9 % |
| BP final posterior +CRC +known ACCEPT81 | 31 | 0.0 | 0.12 | 91.8 % | 98.1 % | 98.7 % | 99.7 % |
| BP accumulated +CRC +known ACCEPT81 | 31 | 0.0 | 0.11 | 93.7 % | 97.4 % | 99.2 % | 99.7 % |

Real OSD on the same frames (metric: channel LLRs; "best = truth": the minimum-distance candidate is the codeword sent; gate column for order 2 / BP-accum ordering: right decodes accepted / wrong decodes accepted):

| variant (MRB ordering) | order | by | truth among candidates | best = truth | ms/frame | gate: right acc. | gate: wrong acc. |
|---|---|---|---|---|---|---|---|
| plain | 0 | channel | 1.1 % | 1.1 % | 0.66 |  |  |
| plain | 1 | channel | 2.4 % | 2.4 % | 0.66 |  |  |
| plain | 2 | channel | 4.2 % | 4.2 % | 1.05 |  |  |
| plain | 0 | BP accum | 15.6 % | 15.6 % | 0.65 |  |  |
| plain | 1 | BP accum | 25.4 % | 25.1 % | 0.65 |  |  |
| plain | 2 | BP accum | 35.4 % | 34.4 % | 1.06 | 130/130 | 0/248 |
| +CRC | 0 | channel | 2.1 % | 2.1 % | 0.67 |  |  |
| +CRC | 1 | channel | 4.8 % | 4.8 % | 0.68 |  |  |
| +CRC | 2 | channel | 9.5 % | 9.5 % | 0.98 |  |  |
| +CRC | 0 | BP accum | 27.2 % | 27.2 % | 0.67 |  |  |
| +CRC | 1 | BP accum | 37.6 % | 37.6 % | 0.67 |  |  |
| +CRC | 2 | BP accum | 50.0 % | 50.0 % | 0.99 | 170/189 | 5/189 |
| +known POLL37 | 0 | channel | 3.2 % | 3.2 % | 0.52 |  |  |
| +known POLL37 | 1 | channel | 10.6 % | 10.6 % | 0.52 |  |  |
| +known POLL37 | 2 | channel | 19.8 % | 19.8 % | 0.73 |  |  |
| +known POLL37 | 0 | BP accum | 54.8 % | 54.8 % | 0.49 |  |  |
| +known POLL37 | 1 | BP accum | 63.2 % | 63.0 % | 0.49 |  |  |
| +known POLL37 | 2 | BP accum | 70.4 % | 69.0 % | 0.71 | 139/139 | 0/117 |
| +CRC +known POLL37 | 0 | channel | 9.3 % | 9.3 % | 0.50 |  |  |
| +CRC +known POLL37 | 1 | channel | 22.2 % | 22.2 % | 0.50 |  |  |
| +CRC +known POLL37 | 2 | channel | 39.4 % | 39.4 % | 0.65 |  |  |
| +CRC +known POLL37 | 0 | BP accum | 64.0 % | 64.0 % | 0.49 |  |  |
| +CRC +known POLL37 | 1 | BP accum | 73.8 % | 73.8 % | 0.49 |  |  |
| +CRC +known POLL37 | 2 | BP accum | 79.6 % | 79.6 % | 0.63 | 175/179 | 16/77 |
| +known POLL71 | 0 | channel | 18.3 % | 18.3 % | 0.37 |  |  |
| +known POLL71 | 1 | channel | 36.8 % | 36.8 % | 0.38 |  |  |
| +known POLL71 | 2 | channel | 58.2 % | 58.2 % | 0.46 |  |  |
| +known POLL71 | 0 | BP accum | 80.7 % | 80.7 % | 0.38 |  |  |
| +known POLL71 | 1 | BP accum | 86.0 % | 84.9 % | 0.35 |  |  |
| +known POLL71 | 2 | BP accum | 90.5 % | 88.4 % | 0.43 | 123/123 | 0/44 |
| +CRC +known POLL71 | 0 | channel | 38.9 % | 38.9 % | 0.44 |  |  |
| +CRC +known POLL71 | 1 | channel | 65.6 % | 65.6 % | 0.36 |  |  |
| +CRC +known POLL71 | 2 | channel | 78.3 % | 78.3 % | 0.39 |  |  |
| +CRC +known POLL71 | 0 | BP accum | 87.0 % | 87.0 % | 0.34 |  |  |
| +CRC +known POLL71 | 1 | BP accum | 93.1 % | 93.1 % | 0.34 |  |  |
| +CRC +known POLL71 | 2 | BP accum | 98.1 % | 98.1 % | 0.38 | 160/160 | 7/7 |
| +known ACCEPT81 | 0 | channel | 29.6 % | 29.6 % | 0.35 |  |  |
| +known ACCEPT81 | 1 | channel | 56.3 % | 56.3 % | 0.35 |  |  |
| +known ACCEPT81 | 2 | channel | 73.5 % | 73.5 % | 0.40 |  |  |
| +known ACCEPT81 | 0 | BP accum | 87.8 % | 87.8 % | 0.33 |  |  |
| +known ACCEPT81 | 1 | BP accum | 91.5 % | 91.5 % | 0.33 |  |  |
| +known ACCEPT81 | 2 | BP accum | 95.2 % | 94.2 % | 0.38 | 109/109 | 0/22 |
| +CRC +known ACCEPT81 | 0 | channel | 55.6 % | 55.6 % | 0.31 |  |  |
| +CRC +known ACCEPT81 | 1 | channel | 78.3 % | 78.3 % | 0.31 |  |  |
| +CRC +known ACCEPT81 | 2 | channel | 88.1 % | 88.1 % | 0.34 |  |  |
| +CRC +known ACCEPT81 | 0 | BP accum | 93.7 % | 93.7 % | 0.30 |  |  |
| +CRC +known ACCEPT81 | 1 | BP accum | 97.4 % | 97.4 % | 0.30 |  |  |
| +CRC +known ACCEPT81 | 2 | BP accum | 99.2 % | 99.2 % | 0.33 | 128/128 | 3/3 |

### CCIR Poor No -16 (SNR3k -13.2 dB): 486 BP-failed frames, SNR3k -12.64 dB, raw BER of the failed frames 0.300

- known bits POLL37 (37 of 112 pinned): BP run again with them pinned recovers 108 of 486 (22.2 %)
- known bits POLL71 (71 of 112 pinned): BP run again with them pinned recovers 230 of 486 (47.3 %)
- known bits ACCEPT81 (81 of 112 pinned): BP run again with them pinned recovers 259 of 486 (53.3 %)

Errors of the hard decisions inside the most reliable basis (fraction with 0 / <=1 / <=2 / <=3 = what OSD of order 0/1/2/3 could recover, before any gate):

| ordering values | K | median | mean | =0 | <=1 | <=2 | <=3 |
|---|---|---|---|---|---|---|---|
| channel LLR | 128 | 11.0 | 11.37 | 0.0 % | 0.4 % | 2.1 % | 5.1 % |
| BP final posterior | 128 | 10.0 | 10.52 | 6.0 % | 12.3 % | 16.7 % | 21.6 % |
| BP accumulated | 128 | 7.0 | 7.67 | 10.7 % | 18.3 % | 24.7 % | 32.1 % |
| channel LLR +CRC | 112 | 8.0 | 8.65 | 0.2 % | 3.1 % | 9.1 % | 15.2 % |
| BP final posterior +CRC | 112 | 7.0 | 7.69 | 9.7 % | 19.3 % | 24.3 % | 31.3 % |
| BP accumulated +CRC | 112 | 5.0 | 5.53 | 17.5 % | 28.0 % | 35.8 % | 43.0 % |
| channel LLR +known POLL37 | 91 | 6.0 | 6.40 | 1.6 % | 8.8 % | 19.3 % | 29.2 % |
| BP final posterior +known POLL37 | 91 | 2.0 | 3.95 | 35.4 % | 42.6 % | 50.8 % | 57.8 % |
| BP accumulated +known POLL37 | 91 | 1.0 | 2.96 | 39.9 % | 50.4 % | 59.5 % | 65.8 % |
| channel LLR +CRC +known POLL37 | 75 | 4.0 | 4.40 | 6.2 % | 18.5 % | 33.5 % | 46.7 % |
| BP final posterior +CRC +known POLL37 | 75 | 1.0 | 2.45 | 42.0 % | 55.1 % | 64.8 % | 70.0 % |
| BP accumulated +CRC +known POLL37 | 75 | 1.0 | 1.75 | 49.4 % | 64.0 % | 71.4 % | 79.2 % |
| channel LLR +known POLL71 | 57 | 2.0 | 2.89 | 14.8 % | 34.4 % | 53.9 % | 68.7 % |
| BP final posterior +known POLL71 | 57 | 0.0 | 0.76 | 70.4 % | 81.9 % | 89.7 % | 94.2 % |
| BP accumulated +known POLL71 | 57 | 0.0 | 0.59 | 74.9 % | 87.2 % | 92.2 % | 95.3 % |
| channel LLR +CRC +known POLL71 | 41 | 1.0 | 1.56 | 33.3 % | 63.2 % | 76.1 % | 85.4 % |
| BP final posterior +CRC +known POLL71 | 41 | 0.0 | 0.30 | 83.1 % | 94.2 % | 96.5 % | 98.4 % |
| BP accumulated +CRC +known POLL71 | 41 | 0.0 | 0.22 | 87.7 % | 95.5 % | 97.5 % | 98.4 % |
| channel LLR +known ACCEPT81 | 47 | 2.0 | 2.17 | 22.4 % | 45.9 % | 64.6 % | 79.2 % |
| BP final posterior +known ACCEPT81 | 47 | 0.0 | 0.40 | 79.6 % | 89.9 % | 94.7 % | 97.3 % |
| BP accumulated +known ACCEPT81 | 47 | 0.0 | 0.29 | 82.9 % | 93.0 % | 96.7 % | 98.6 % |
| channel LLR +CRC +known ACCEPT81 | 31 | 1.0 | 1.01 | 46.7 % | 73.3 % | 87.4 % | 94.9 % |
| BP final posterior +CRC +known ACCEPT81 | 31 | 0.0 | 0.11 | 91.8 % | 98.1 % | 99.4 % | 100.0 % |
| BP accumulated +CRC +known ACCEPT81 | 31 | 0.0 | 0.10 | 92.4 % | 98.1 % | 99.6 % | 100.0 % |

Real OSD on the same frames (metric: channel LLRs; "best = truth": the minimum-distance candidate is the codeword sent; gate column for order 2 / BP-accum ordering: right decodes accepted / wrong decodes accepted):

| variant (MRB ordering) | order | by | truth among candidates | best = truth | ms/frame | gate: right acc. | gate: wrong acc. |
|---|---|---|---|---|---|---|---|
| plain | 0 | channel | 0.0 % | 0.0 % | 0.66 |  |  |
| plain | 1 | channel | 0.4 % | 0.4 % | 0.67 |  |  |
| plain | 2 | channel | 2.1 % | 2.1 % | 1.09 |  |  |
| plain | 0 | BP accum | 10.7 % | 10.7 % | 0.65 |  |  |
| plain | 1 | BP accum | 18.3 % | 17.7 % | 0.65 |  |  |
| plain | 2 | BP accum | 24.7 % | 23.7 % | 1.08 | 115/115 | 0/371 |
| +CRC | 0 | channel | 0.2 % | 0.2 % | 0.68 |  |  |
| +CRC | 1 | channel | 3.1 % | 3.1 % | 0.71 |  |  |
| +CRC | 2 | channel | 9.1 % | 9.1 % | 1.00 |  |  |
| +CRC | 0 | BP accum | 17.5 % | 17.5 % | 0.68 |  |  |
| +CRC | 1 | BP accum | 28.0 % | 28.0 % | 0.67 |  |  |
| +CRC | 2 | BP accum | 35.8 % | 35.8 % | 1.01 | 169/174 | 22/312 |
| +known POLL37 | 0 | channel | 1.6 % | 1.6 % | 0.51 |  |  |
| +known POLL37 | 1 | channel | 8.8 % | 8.8 % | 0.51 |  |  |
| +known POLL37 | 2 | channel | 19.3 % | 19.3 % | 0.72 |  |  |
| +known POLL37 | 0 | BP accum | 39.9 % | 39.9 % | 0.49 |  |  |
| +known POLL37 | 1 | BP accum | 50.4 % | 49.6 % | 0.50 |  |  |
| +known POLL37 | 2 | BP accum | 59.5 % | 57.2 % | 0.70 | 170/170 | 0/208 |
| +CRC +known POLL37 | 0 | channel | 6.2 % | 6.2 % | 0.51 |  |  |
| +CRC +known POLL37 | 1 | channel | 18.5 % | 18.5 % | 0.51 |  |  |
| +CRC +known POLL37 | 2 | channel | 33.5 % | 33.5 % | 0.64 |  |  |
| +CRC +known POLL37 | 0 | BP accum | 49.4 % | 49.4 % | 0.49 |  |  |
| +CRC +known POLL37 | 1 | BP accum | 64.0 % | 64.0 % | 0.49 |  |  |
| +CRC +known POLL37 | 2 | BP accum | 71.4 % | 71.4 % | 0.64 | 234/239 | 30/139 |
| +known POLL71 | 0 | channel | 14.8 % | 14.8 % | 0.37 |  |  |
| +known POLL71 | 1 | channel | 34.4 % | 34.4 % | 0.40 |  |  |
| +known POLL71 | 2 | channel | 53.9 % | 53.9 % | 0.48 |  |  |
| +known POLL71 | 0 | BP accum | 74.9 % | 74.9 % | 0.35 |  |  |
| +known POLL71 | 1 | BP accum | 87.2 % | 86.4 % | 0.35 |  |  |
| +known POLL71 | 2 | BP accum | 92.2 % | 90.5 % | 0.44 | 210/210 | 0/46 |
| +CRC +known POLL71 | 0 | channel | 33.3 % | 33.3 % | 0.35 |  |  |
| +CRC +known POLL71 | 1 | channel | 63.2 % | 63.2 % | 0.36 |  |  |
| +CRC +known POLL71 | 2 | channel | 76.1 % | 76.1 % | 0.40 |  |  |
| +CRC +known POLL71 | 0 | BP accum | 87.7 % | 87.7 % | 0.36 |  |  |
| +CRC +known POLL71 | 1 | BP accum | 95.5 % | 95.5 % | 0.34 |  |  |
| +CRC +known POLL71 | 2 | BP accum | 97.5 % | 97.5 % | 0.39 | 244/244 | 11/12 |
| +known ACCEPT81 | 0 | channel | 22.4 % | 22.4 % | 0.37 |  |  |
| +known ACCEPT81 | 1 | channel | 45.9 % | 45.9 % | 0.39 |  |  |
| +known ACCEPT81 | 2 | channel | 64.6 % | 64.6 % | 0.43 |  |  |
| +known ACCEPT81 | 0 | BP accum | 82.9 % | 82.9 % | 0.35 |  |  |
| +known ACCEPT81 | 1 | BP accum | 93.0 % | 92.6 % | 0.36 |  |  |
| +known ACCEPT81 | 2 | BP accum | 96.7 % | 95.7 % | 0.43 | 206/206 | 0/21 |
| +CRC +known ACCEPT81 | 0 | channel | 46.7 % | 46.7 % | 0.31 |  |  |
| +CRC +known ACCEPT81 | 1 | channel | 73.3 % | 73.3 % | 0.32 |  |  |
| +CRC +known ACCEPT81 | 2 | channel | 87.4 % | 87.4 % | 0.33 |  |  |
| +CRC +known ACCEPT81 | 0 | BP accum | 92.4 % | 92.4 % | 0.30 |  |  |
| +CRC +known ACCEPT81 | 1 | BP accum | 98.1 % | 98.1 % | 0.30 |  |  |
| +CRC +known ACCEPT81 | 2 | BP accum | 99.6 % | 99.6 % | 0.33 | 225/225 | 2/2 |

