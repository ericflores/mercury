# The decode chain on DATAC16 control frames: built, and what it recovers

Built and measured 2026-12-02 on the local branch `wip/osd-chain` (from
the development branch at a6ce36b0). The OSD stage of proposal 38 (and
proposal 12 for control frames). Switch: `[audio] rx_osd =
true` or `MERCURY_OSD=1`, off by default. Nothing here has been on the air.

## Question

`docs/OSD-KNOWN-BITS-FINDINGS.md` measured, on scratch tools, that a
sum-product capped at 20-30 iterations followed by one OSD of order 2, with
the CRC as the only judge, delivers as many DATAC16 control frames as 100
iterations plus OSD for under half the CPU, and that with the bits a
station knows pinned a cap of 10 is enough. `docs/KNOWN-BITS-FINDINGS.md`
built the known-bits stage (a plain 100-iteration decode again with the
pins). Built into the receiver, as the owner's decode chain asked (known
bits, then sum-product, then OSD, the CRC the only judge): how many more
control frames does it deliver than known bits alone, at what CPU and CRC
exposure, does it ever accept a wrong frame, and do sessions notice?

## Answer

- **It recovers most control frames that reach the decoder and fail, and
  delivers more of the frames sent.** Four levels at the cliff (AWGN -12
  and -13 dB, CCIR Poor at -11.2 and -13.3 dB SNR3k; six frame types, 500
  bursts each, 12,000 bursts, 1,634 real failed packets): of the real
  failed packets the chain with the station's hypotheses recovers **87 %**
  (83-91 % a level), known bits alone 42 % (31-51 %), the chain with nothing
  known at all 39 % (24-54 %). Frames delivered of the bursts sent, stock →
  known bits → chain: AWGN -12 dB 37.0 → 42.3 → 46.6 %, AWGN -13 dB 6.1 →
  13.2 → 18.8 %, CCIR Poor -11.2 dB 23.6 → 29.5 → 37.8 %, CCIR Poor -13.3 dB
  4.3 → 8.8 → 17.2 %. At the 20 % point (two levels a channel, linear, so
  an interpolation, and at the lower level an extrapolation): **0.15-0.27 dB
  more than known bits on white noise and 0.5-1.1 dB on CCIR Poor**, 0.3-0.6
  and 0.8-1.7 dB more than stock.
- **No wrong frame in the receiver's decodes.** 2,117 frames recovered (every attempt on every failed packet),
  all the frame sent. 212,571 CRC checks on decodes that could only be wrong
  (every other type's hypothesis, the right type with a wrong session id or
  callsign, another session's frames, the frames' magnitudes with random
  signs with and without the right hypothesis) accepted 2 frames, both in the
  random-sign controls: the 2^-16 chance of the CRC (3.2 expected). Noise
  alone (2,000 windows) reached no packet. **The price is CRC exposure**: a
  failed packet now makes 4-6 CRC checks on average (at most 20) against
  about 0.3 for known bits, so about 1e-4 of the frames a station fails on
  will be taken wrong, instead of 5e-6. See "The CRC exposure".
- **It costs less CPU where it works and the same where it does not.** Per
  known-bits hypothesis 4.0 ms (2.8-5.9) against 7.4 ms (5.1-9.7) for the
  plain 100-iteration decode it replaces; the attempt with nothing known 6.5
  ms; a hopeless failed frame (another session's) 12-13 ms with the chain
  against 12-14 ms with known bits alone (x86 Xeon VM; no Pi).
- **In sessions it recovered what known bits alone did not, and nothing broke.**
  24 paired A/B sessions on CCIR Poor, No -13 dB/Hz (DATAC16 frames in-burst
  at -4 to -10 dB): all 48 completed; the chain recovered 3 of the 7 DATAC16
  packets that failed (a STATUS, two CALLs) where known bits alone recovered
  none of its 7 on DATAC16. The sessions' times did not change measurably
  (mean 115 → 105 s, median 101 → 105 s; the pairs are not deterministic).
  Too few failures for a rate; see "Sessions".

## What was built

| piece | where |
|---|---|
| sum-product in instalments: the stock graph (`init_c_v_nodes`) and the stock `SumProduct` run an iteration at a time, messages kept between calls, the posterior of every bit summed over the iterations; `mpdecode_core.c` is untouched | `modem/freedv/ldpc_bp_resume.{c,h}`, `tests/modem/test_ldpc_bp_resume.c` |
| the chain: pin the known bits at ±100, capped sum-product, the BP word if it is a codeword holding the pins and passing the CRC, else OSD-2 (list of 4) on the summed posteriors and the first candidate that holds every pin and passes the CRC; the CRC is a function passed in | `modem/freedv/decode_chain.{c,h}`, `tests/modem/test_decode_chain.c` |
| the OSD it uses (written before, never built into the library) | `modem/freedv/ldpc_osd.{c,h}`, `tests/modem/test_ldpc_osd.c` |
| the receiver: a failed packet is kept as for known bits; `freedv_redecode_known` runs the chain when the instance has it; `freedv_redecode_osd` is the case with nothing known (both CRC classes the instance accepts); `freedv_set_osd`, counters | `modem/freedv/freedv_700.c`, `freedv_api.[ch]`, `freedv_api_internal.h`, `tests/modem/test_osd_chain.c` |
| the switch and the call sites: `kb_osd` in the backend, `known_bits_try` asks it when no hypothesis recovered the frame | `modem/modem_backend.h`, `modem_freedv.[ch]`, `modem.c`, `common/cfg_utils.[ch]`, `common/mercury_engine.c`, `mercury.ini.example` |
| the bench | `utils/kb_bench chain`, `chainnoise`; `docs/osd-chain-results/` |
| the OSD gate (2026-12-03, off by default): no OSD when the capped sum-product left more than 270 of the 512 checks unsatisfied; `bp_unsat` in the stats, `KB_DUMP` and `KB_OSD_GATE` in the bench | `decode_chain.{c,h}` (`osd_max_unsat`, `DCHAIN_OSD_GATE`), `freedv_set_osd_gate`, `modem_freedv.[ch]`, `common/cfg_utils.[ch]` (`rx_osd_gate`), `tests/modem/test_decode_chain.c`, `test_osd_chain.c`; `docs/osd-chain-results/gate/` |

Design points, each from a measurement or a rule:

- **The reliability that orders the OSD is the posterior summed over the
  iterations**, not the last one: by the channel LLRs OSD recovers almost
  nothing, and the sum beat the last posterior in the earlier measurement.
  On this code and AWGN at Eb/N0 0.75 dB, on the 152 frames of 300 that 100
  iterations of BP fail, a list of 4 holds the codeword sent for 102 with the
  sum after 25 iterations, 91 with the last posterior (scratch check, not
  kept). `ldpc_bp_resume` reads the check-node messages `SumProduct` leaves
  behind and forms the posterior as the stock loop does, so no line of
  `mpdecode_core.c` changes; it is the stock decoder bit for bit
  (`test_ldpc_bp_resume`: 6 codes, noise, cliff and clean, shortened and not;
  the sum equals the sum of the stock decoder's last posterior run to 1, 2,
  ... iterations; 10+15, 5×5 and 25×1 instalments equal 25 at once).
- **The cap is 25** (the measured 20-30), one value for every hypothesis. The
  earlier measurement says 10 is enough with ACCEPT's 81 bits pinned; 25 costs
  a little more CPU there and is not retuned on intuition.
- **One OSD per hypothesis and one more with nothing known**, so at most
  `ARQ_KB_MAX_HYP` + 1 = 3 per failed packet, never resumed between attempts
  (the measurement's resume option is not built). The attempt with nothing
  known runs only when no hypothesis recovered the frame.
- **The CRC is the only judge.** No parity equation or distance accepts. A
  candidate that does not hold every pin, or whose unused data bits are not
  1, never reaches it; the BP word must be a codeword (`ldpc_codeword_ok`,
  the rule of the known-bits stage); an OSD candidate is a codeword by
  construction. Every call of the CRC function is counted.
- **The classes**: with a hypothesis, the class the ARQ gave it; with nothing
  known, the seeded class when the instance has a seed and the plain class
  when it has none or accepts plain frames, exactly as `freedv_redecode_known`
  reads them.
- **Per-instance state, allocated at open** (the OSD's tables 0.25 MB, the
  graph, the buffers); no allocation and no `getenv` in the decode path; the
  switch is read once when an instance is opened, the control mode's only.
  A long code is refused (OSD tables grow with the code).

## Method

- **Bench**: `utils/kb_bench chain CHAN X TRIALS SEED TYPE`, the `deliver`
  bursts of `docs/KNOWN-BITS-FINDINGS.md` (real control frames of each type
  from `arq_protocol.c` and the carousel's masks, unknown fields random,
  peak 4000, the same seeds and levels: AWGN 1012/1013, CCIR Poor 2018/2016
  at No -18/-16 dB/Hz), 500 bursts a row, 24 rows. Two DATAC16 receivers on
  the same samples, one with known bits, one with known bits and the chain;
  they agreed on every call (status and bytes) in every row. Per burst: the
  stock decode; known bits alone ("kb": the hypotheses of the expecting
  station, in order, the plain 100-iteration decode, a codeword and the
  CRC); the hypotheses through the chain ("kb+chain"); the chain with nothing
  known ("osd0"); what the modem does with the switch on, hypotheses and then
  nothing known ("full"). "Real failed packets" leaves out packets read from
  the wrong place (raw errors over 35 %), as before. CPU is
  `CLOCK_THREAD_CPUTIME_ID` around the calls.
- **Controls, on the same failed packets**: every wrong hypothesis through
  the chain; the frame's magnitudes with random signs (so no codeword is
  underneath) through the chain with no hypothesis and with the right one,
  four per failed packet; `wrongseed` (STATUS, POLL, REQ sealed with another
  session's seed, 300 bursts each, AWGN -12 dB), where every accept is false;
  `chainnoise`: 2,000 noise-only windows. (ACCEPT carries the plain CRC, so
  `wrongseed` is no wrong-session test for it.)
- **The hypothesis is always there.** `arq_kb_predict` gives the expecting
  station's state, so "kb" and "kb+chain" are what a station with the right
  state gets; "osd0" is what a station gets for a frame it did not predict.
  The chain adds exposure for the frames no hypothesis covers (see below).
- **Sessions**: `TestMercuryARQTransfer`, sock transport (paced), Watterson
  engine, CCIR Poor, `MERCURY_CH_NO=-13`, `MERCURY_CH_GAIN=0.3`,
  `MERCURY_CHANSTATS=1`, seeds 101-124, default payload (~102 bytes), the
  variants on the same seed side by side (two at a time): off =
  `MERCURY_KNOWN_BITS=1` (the branch before the chain), on = the same and
  `MERCURY_OSD=1`.

## Results

### Bench: frames delivered, 500 bursts a row, six frame types a level

Per level, the six types together (3,000 bursts). Delivered is of bursts
sent (stock decode or recovered); recovered is of the real failed packets.

| channel | SNR3k (dB) | stock | known bits | kb+chain | osd0 | real failed | recovered: known bits | kb+chain | osd0 |
|---|---|---|---|---|---|---|---|---|---|
| AWGN | -12.0 | 37.0 % | 42.3 % | 46.6 % | 42.6 % | 316 | 50.6 % | 88.9 % | 53.5 % |
| AWGN | -13.0 | 6.1 % | 13.2 % | 18.8 % | 12.0 % | 416 | 51.2 % | 90.6 % | 42.8 % |
| CCIR Poor | -11.2 | 23.6 % | 29.5 % | 37.8 % | 29.6 % | 468 | 38.2 % | 88.0 % | 38.9 % |
| CCIR Poor | -13.3 | 4.3 % | 8.8 % | 17.2 % | 7.8 % | 434 | 30.6 % | 82.9 % | 24.0 % |

Every frame type, every row: `docs/osd-chain-results/tables_bench.md`. The
gain over known bits is largest where known bits know least and the channel
fades: CALL on CCIR Poor -13.3 dB 5.8 % → 10.8 % (23 bits known, 30 of 75
failed packets recovered against 5), ACCEPT 10.8 → 20.6 %, STATUS 10.0 → 21.0
%. On white noise the gain is 4-6 points a level (4.3 and 5.6 over known
bits).

At the 20 % point of each curve (`summ.py --points`, linear between the two
levels of a channel, the lower level an extrapolation for the chain's
curves): stock → known bits → chain, white noise ACCEPT -12.57 → -12.91 →
-13.18 dB, CCIR Poor ACCEPT -11.69 → -12.28 → -13.36 dB; over known bits, by
type, 0.15-0.27 dB (white noise) and 0.52 (CALL) to 1.08 (ACCEPT, STATUS) dB
(CCIR Poor). The nothing-known attempt alone ("osd0") is worth 0.1-0.3 dB over
stock (white noise) and 0.4-0.6 dB (CCIR Poor).

Where frames are delivered from: of the 2,117 frames the chain receiver
recovered in these rows, 532 came from the sum-product's own word at the cap
(a codeword that holds the pins and passes the CRC) and 1,585 from the OSD
list.

### False accepts

| control | decodes | CRC checks | accepted |
|---|---|---|---|
| the chain's recoveries in the 24 rows (kb+chain and osd0, every failed packet) | 2,117 | - | 2,117 right, 0 wrong |
| every wrong hypothesis (other types, wrong session id or callsign) through the chain | 14,533 | 58,132 | 0 |
| the frames' magnitudes with random signs, no hypothesis | 10,712 | 73,626 | 1 |
| ...with the right hypothesis | 18,408 | 73,629 | 1 |
| other sessions' frames (STATUS, POLL, REQ; 449 failed packets) through every hypothesis and nothing known | 1,347 | 7,184 | 0 |
| noise-only windows (2,000) | 0: no packet reached the decoder | 0 | 0 |

The two accepts are random-sign controls (no codeword underneath): the
CRC16 passing by chance, 2 in 147,255 checks on those controls where 2.2 are
expected at 2^-16. They are not a defect of the chain; they are the exposure.
Wrong hypotheses never produced a frame: a pin the frame does not hold is
held against the received signal by the pinned bits, and a candidate that
does not hold it is not offered.

### The CRC exposure

Every call of the CRC function is a 2^-16 chance for a wrong frame. Known
bits alone made 0.2-0.4 per failed packet (a decode that converged to a
codeword holding the pins); the chain makes, per failed packet and averaged
over a level, 2.7-3.6 in the hypotheses, 4.3-5.8 for the nothing-known
attempt, **4.1-6.3 together** (`tables_points.md`), at most 20 (two
hypotheses of 1 + 4 candidates, and the nothing-known attempt of 1 + 4 in two
classes). A frame no hypothesis covers or that is another session's costs 16
(`wrongseed` rows: 2,416 checks for 151 failed packets). At 2^-16 a check
that is 6e-5 to 2.4e-4 per failed packet, against about 5e-6 for known bits.
It is the price of recovering 87 % instead of 42 %: a failed control frame
on the air is a rare event, a wrong one taken for a control frame (a CALL,
an ACCEPT, a DISCONNECT) is worse than a lost one, and this is what the owner
decides. The list of 4 can be cut to 1 (`decode_chain_cfg_t`, `osd_list`)
at a price in recoveries not measured here; the bench rows say 75 % of
what the chain delivers came from the OSD list, not the BP word.

Measured since (2026-12-04, `docs/FALSE-ACCEPT-FINDINGS.md`): 13.3 CRC tests
and 2.5e-4 wrong frames per failed frame when nothing real is underneath,
and a margin rule (`osd_min_margin`, off by default: the list's first word
only, and only when it stands out from the second) that brings the tests to
0.049 for a fifth of the recoveries.

### CPU

One core of a shared 2.1 GHz Xeon VM, `CLOCK_THREAD_CPUTIME_ID`, only on a
failed control packet (nothing when the stock decode succeeds, nothing at
all with the switch off):

| | ms |
|---|---|
| a hypothesis, plain re-decode (100 iterations, today) | 7.4 mean (5.1-9.7 a row) |
| a hypothesis through the chain (25 iterations, OSD-2) | 4.0 (2.8-5.9) |
| nothing known (25 iterations, OSD-2, two classes) | 6.5 |
| per failed packet, known bits alone | 9.5-12.3 mean over a level |
| per failed packet, the modem with the chain (hypotheses, then nothing known) | 6.1-8.7 |
| a failed packet no hypothesis helps (another session's, `wrongseed`) | known bits 12.3-13.9; chain 12.0-13.4 |

The figures above are with the chain's sum-product on the stock node-graph
decoder. **On the fast SIMD decoder (2026-12-03).** `ldpc_flat_bp` gives
the flat decoder of proposal 39 the instalments and summed posteriors the
chain needs (bit-identical to `ldpc_bp_resume`), and the chain now runs on
it. The same 24 bench rows again (`docs/osd-chain-results/flatbp/`, same
seeds, AVX-512 picked at start-up): every row delivers exactly the same
frames as before, 0 wrong frames; CPU per failed packet, over the 24 rows:

| per failed packet, ms | min | median | p95 | max | mean |
|---|---|---|---|---|---|
| known bits alone (stock decoder, 100 iterations) | 1.07-6.59 | 3.39-17.29 | 8.70-19.46 | 9.21-25.07 | 4.59-15.13 |
| the full chain, stock sum-product (before) | | | | | 3.82-12.31 |
| the full chain on `ldpc_flat_bp` | 0.10-2.26 | 0.16-7.79 | 6.14-10.33 | 6.27-14.15 | 1.61-6.48 |

The mean halves (1.7-2.4x a row). What is left is mostly OSD: 3.6 ms a run
on DATAC16's code. With the OSD's row XORs and popcount filter on AVX-512
(`ldpc_osd.c`, `utils/osd_speed`: 3.57 -> 2.33 ms, identical candidates)
two rows were measured again: p95 6.35 -> 5.56 ms (AWGN -13 dB ACCEPT) and
9.57 -> 8.19 ms (CCIR Poor -16 dB POLL), the same frames. Not yet measured
on a Raspberry Pi or an AMD desktop: `utils/pi_chain.sh` and
`utils/amd_chain.sh` run all of this unattended.

**On a desktop and on a Raspberry Pi 3 B+ (2026-12-03,** `utils/amd_chain.sh`,
`utils/pi_chain.sh`, raw output in `docs/osd-chain-results/chain-ryzen5600x-20261203.txt`
and `chain-pi3-20261203.txt`). All identity tests pass on both. Ryzen 5
5600X (AVX2), 500 bursts a row: the 24 rows deliver exactly the frames this
VM delivers, 0 wrong. Pi 3 B+ (Cortex-A53, NEON), 150 bursts a row: 0
wrong. CPU per failed packet, ms, the range over the 24 rows:

| | known bits alone, mean | full chain, mean | full chain, median | full chain, p95 | full chain, max |
|---|---|---|---|---|---|
| Ryzen 5 5600X | 3.0-9.0 | 1.1-4.4 | 0.09-5.18 | 4.2-7.9 | 4.5-8.5 |
| Raspberry Pi 3 B+ | 27.8-58.5 | 9.3-38.3 | 2.2-49.2 | 38.6-58.1 | 38.7-58.8 |

The decoder kernels picked at start-up: AVX2 on the Ryzen (3.6-10.6x the
stock decoder), NEON on the Pi (3.4-5.8x). The OSD's SIMD path gains
1.3-1.6x on AVX2 but only 1.06-1.14x on the Pi's NEON (`osd_speed`, DATAC16's
code 13.0 -> 11.7 ms): on the Pi the OSD, about 12 ms a run, is what sets
the chain's p95. The Pi reported under-voltage at the start
(`get_throttled` 0xd0005) and ran at its 1.2 GHz soft temperature limit at
the end (71 C, 0xd0008), so its times are those of a Pi held below 1.4 GHz.
A control frame is a few seconds of air, so even 59 ms a failed packet is
far inside real time on a Pi 3.

### The OSD gate (2026-12-03)

The question: can the chain tell beforehand which OSD runs will find
nothing, and skip them, or run the sum-product of every hypothesis first and
the OSD only on the most promising one? `KB_DUMP=FILE utils/kb_bench chain`
writes, for every failed packet, every attempt through a chain of its own:
the station's hypotheses, the attempt with nothing known, and the wrong
hypotheses of the controls (other types, the right type of another session
or callsign), each with its pins, the pinned bits the channel disagreed
with, the parity checks the capped sum-product left unsatisfied
(`bp_unsat`, now in `decode_chain_stats_t`), and what came of it. The 24
rows above (2,229 failed packets, 18,221 attempts), then 24 rows on fresh
seeds (2,007 packets) to check the choice; scripts and summaries in
`docs/osd-chain-results/gate/`.

- **The pins' conflicts do not tell a right hypothesis from a wrong one.**
  The share of pinned bits the channel disagreed with: right hypotheses
  median 0.27 (5-95 %: 0.17-0.39), wrong ones 0.37 (0.25-0.64). They
  overlap too much to choose by.
- **The checks left unsatisfied do, roughly, and they order the
  hypotheses.** A random word leaves about half of DATAC16's 512 checks
  unsatisfied. The OSD runs that recovered a frame had a median of 104
  left (right hypothesis) and 171 (nothing known), at most 250-264; those
  that failed a median of 214-250. Of the packets with two failed
  sum-products, the OSD-recovered hypothesis was the one with fewer left in
  609 of 633.
- **But the OSD with nothing known cannot be dropped**, the one change that
  would halve the worst case. Where the station predicted the frame it adds
  4 of 1,488 recoveries (all CALLs), and running only the best one or two
  OSDs by `bp_unsat` cuts the mean from 2.96 to 1.48-1.82 ms and the p95
  from 7.1 to 2.6-3.8 ms for 4-28 frames lost. In sessions, though, about
  60 % of control frames are of a kind the prediction does not hold
  (KNOWN-BITS-FINDINGS.md, "The prediction on whole sessions": 446 of 783
  POLLs, every REQ, and the types it cannot predict). For those the attempt
  with nothing known is the only one that can work: with the controls' wrong
  hypotheses standing for an unpredicted frame, it recovers 633 of 2,229
  packets (28 %). Gating it on its `bp_unsat` being below every hypothesis's
  keeps only 227 of them.
- **What is left is a threshold**: no OSD when the sum-product left more
  than T checks unsatisfied. On the seeds it was chosen on, T = 250 lost 3
  of 1,488 recoveries (predicted frames) and 0 of 633 (unpredicted). On the
  fresh seeds T = 250 lost 13 of 1,331 and 3 of 550; T = 270 lost 1 of
  1,331 and 0 of 550 (and 1 of 1,488 on the first seeds). Built with 270:
  `DCHAIN_OSD_GATE(m)` = 135/256 of the checks.

Built: `decode_chain_cfg_t.osd_max_unsat` (0, the default, never skips),
`freedv_set_osd_gate()`, and the switch `[audio] rx_osd_gate` /
`MERCURY_OSD_GATE=1`, off by default, nothing without `rx_osd`.
`KB_OSD_GATE=1` turns it on in the bench. The 24 rows again with the gate off
and on, the same binary and seeds (`run_gate.sh`, `cmp-off-on.txt`):

| | gate off | gate on |
|---|---|---|
| frames delivered (12,000 bursts) | 3,617 | 3,616 (one REQ, CCIR Poor -11.2 dB) |
| wrong frames | 0 | 0 |
| OSD runs | 16,901 | 14,787 (-12.5 %) |
| CRC checks | 11,980 | 10,621 (-11 %) |
| CPU a failed packet, mean, over the rows | 1.44-5.27 ms | 1.11-4.85 ms (median ratio 0.91, 0.77-0.98) |
| ...p95 | 5.07-7.99 ms | 4.62-8.53 ms (median ratio 0.975, 0.89-1.09) |
| ...max | | median ratio 0.98: within the noise |

The gate-off rows deliver exactly the frames, OSD runs and CRC checks of
`flatbp/` (the counts are deterministic; the times are not).

So the gate buys about a tenth of the mean, little of the p95 and none of
the worst case: the worst case is a packet with two hypotheses and the
attempt with nothing known all worth an OSD, and the data say each may be
the one that recovers it. Its other gain is fewer CRC checks, 11 % less
exposure to a wrong frame. Running the hypotheses' OSDs on several cores, or
several of them at once in NEON, does not change this: the work is the
same, and on the Pi the OSD's NEON path gains only 6-14 % over scalar
(above). Off by default; whether to turn it on is the owner's call.

### Unit tests

| test | what it shows | CPU (plain / TSan / ASan+UBSan) |
|---|---|---|
| `test_ldpc_bp_resume` | uninterrupted run equals `run_ldpc_decoder_post` bit for bit (decisions, iterations, parity count, last posterior) on 6 codes; the sum equals the sum of the stock posterior at 1..n iterations; instalments equal the whole; a restart forgets; the rows are the code's checks | 2.6 s / 20 s / 8.7 s |
| `test_decode_chain` | at Eb/N0 0.75 dB, 200 frames: stock fails 95, the chain with nothing known recovers 51 of them, and 56 more than known bits alone with ACCEPT's 81 bits at -1.75 dB, never a wrong frame; 450 wrong-pin and 900 garbage decodes accept 0; a refusing CRC gets nothing, a wrong-CRC frame is not delivered, a function that takes anything is offered only codewords holding every pin; one OSD a call; at most 10 CRC checks a call; no state between calls | 12 s / 10 s (30 frames) / 28 s |
| `test_osd_chain` | off by default, builds nothing; the switch through the backend (environment wins, DATAC16 only, a long code refused); on and off decode the same samples call by call (status and bytes), strong signal untouched; the CRC classes; at -13 dB, 48 bursts, 11 failed packets: chain with ACCEPT's bits 11, plain known bits 5, nothing known 6, 0 wrong, wrong pins / the other class / another session's seed accepted 0 | 16 s / 23 s (3 bursts) / 54 s |
| `test_ldpc_osd` | the OSD itself (it had no Makefile rule) | 0.3 s / - / 1.0 s |

`make -C tests test`: 78 test binaries, every test passed. `make -C tests
SANITIZE_ASAN_UBSAN=1` on the five tests above and `test_known_bits`: clean;
the three new ones under `SANITIZE_TSAN=1`: clean. `make` builds.

### Sessions

`docs/osd-chain-results/sessions_off.txt`, `sessions_on.txt`,
`sess_summ.py`; the failed and recovered packets of every session,
`sessions_failed_and_recovered.txt`. CCIR Poor, No -13 dB/Hz, gain 0.3 (the
DATAC16 packets that reach the decoder are -4 to -10 dB in-burst; one pilot
session each: at No -12 the session moved its control to the floor and the
DATAC16 decoder heard nothing, at No -13.5 it decoded 3 packets and failed
none), seeds 101-124, the same seed side by
side.

| | sessions | completed | time mean / median (s) | DATAC16 decoded | DATAC16 failed | recovered on DATAC16 |
|---|---|---|---|---|---|---|
| off (known bits) | 24 | 24 | 115 / 101 | 68 | 7 | 0 |
| on (known bits + chain) | 24 | 24 | 105 / 105 | 60 | 7 | 3 (STATUS, CALL, CALL) |

- The three recovered frames: a STATUS (seed 109, 485 of 512 parity checks
  satisfied, 92 bits pinned), a CALL (118, 475/512, 23 bits) and a CALL (120,
  302/512, 23 bits). The same seeds in the off variant did not produce the
  same failures (the sessions are not deterministic: 10 of 24 pairs differ in
  their DATAC16 counts), so the three are not frames the off variant lost.
  The failed packets of seeds 103, 105, 110, 113 and 120 (off) and 103, 110,
  113 (on) stopped at 247-326 of 512 parity checks with 100 iterations: wrong
  place or deep fade, none recovered by either variant.
- Both variants recovered floor frames through the known-bits path that
  already existed (a CALL at 695 bits in seed 103 in both; a POLL in seed
  112, on). Nothing was recovered with nothing known.
- Time: the paired differences (on minus off) scatter from -113 s to +42 s
  with a median of 0; the means (115 and 105 s) say nothing but that the chain broke nothing.

So the chain recovers real DATAC16 control frames in sessions where known
bits alone did not, but a session at this channel level meets only 0-3
failed packets, and what it meets is mostly packets read from the wrong
place. The bench's 87 % is a share of frames that reach the decoder and fail;
in sessions that is a few frames, which is what it was for known bits
(`docs/KNOWN-BITS-FINDINGS.md`).

## Caveats

- Bench channel, DATAC16 only, two levels a channel, 500 bursts a row; dB
  figures are interpolated, the chain's lower-level 20 % crossings
  extrapolated.
- The bench always holds the right hypothesis, from a state that is right;
  a station whose state is wrong gets the nothing-known attempt and the
  exposure of a wrong hypothesis (measured: 14,533 wrong-hypothesis decodes,
  0 accepted).
- The CRC exposure is arithmetic on 2^-16 and two chance accepts in the
  controls; it is not a measured rate of wrong frames on the air.
- The sessions had 7 failed packets a variant: no rate can be read from them.
  A fair session test needs a channel that fades DATAC16 to its cliff while
  the carousel still sends its control on it, or hundreds of sessions.
- Timings on a loaded shared VM; no Raspberry Pi; the chain's BP is the
  stock node decoder.
- Not done: resuming BP between OSD attempts (an option in the
  measurement, not the default), the MFSK floor (known bits already decode
  every padded control frame that reaches its decoder), payload frames.
- The two accepts of the controls and the CRC exposure are why the switch
  stays out of `MERCURY_RX_ALL` until the owner has seen sessions on the air.
- The OSD gate's threshold was chosen on bench data and checked on one more
  set of seeds; how many unpredicted frames sessions really carry, and what
  their `bp_unsat` looks like on the air, is not measured.

## Reproducing

```sh
make -C modem/freedv libfreedvdata.a && make -C utils kb_bench osd_real
utils/kb_bench chain awgn -13 500 1013 accept            # one row
utils/kb_bench chain ccir-poor -16 500 2016 status       # CCIR Poor, No -16
utils/kb_bench chain awgn -12 300 3012 poll wrongseed
utils/kb_bench chainnoise 2000 4001
docs/osd-chain-results/run_bench.sh awgn12               # also awgn13, ccir18, ccir16
python3 docs/osd-chain-results/summ.py --points docs/osd-chain-results/{awgn12,awgn13,ccir18,ccir16}.txt
make && docs/osd-chain-results/ab.sh on ccir-poor -13 0.3 def 101   # one session
make -C tests test_ldpc_bp_resume test_decode_chain test_osd_chain
cd docs/osd-chain-results/flatbp && bash run_bench.sh awgn13   # the rows on the fast decoder
make -C utils osd_speed && utils/osd_speed H_256_768_22 300   # OSD, scalar against SIMD
bash utils/amd_chain.sh                      # a desktop, unattended, uploads its result
bash utils/pi_chain.sh USER@PI               # from the PC, runs on the Pi over ssh
```
