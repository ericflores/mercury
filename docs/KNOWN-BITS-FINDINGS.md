# Known bits on DATAC16 control frames: built, and what it recovers

Built and measured 2026-12-02 on the local branch `wip/known-bits` (from
the development branch at ccdcf314). The first stage of proposal 38 and
phase 3 of proposal 05 (control frames). Switch: `[audio] rx_known_bits =
true` or `MERCURY_KNOWN_BITS=1`, off by default. Nothing here has been on
the air.

## Question

`docs/OSD-KNOWN-BITS-FINDINGS.md` measured, on a scratch tool, that a BP run
with the bits a receiver already knows pinned recovers half to three
quarters of the DATAC16 frames BP fails near the cliff. Built into the
receiver, pinning only the bits that are certain from the station's own
state, trying at most two frame types per failed packet, and accepting a
frame only if the decode converged and its CRC passes: how many control
frames does it deliver, what does it cost, does it ever accept a wrong frame,
and does a session notice?

## Answer

- **It delivers more control frames at DATAC16's cliff, about 0.2-0.4 dB
  on white noise and 0.5-0.75 dB on CCIR Poor** (the 20 % point, two levels
  a channel, linear interpolation). Where the stock receiver delivers 5-8 %
  of the frames, known bits deliver 1.5 to 2.4 times as many: ACCEPT on
  AWGN at -13 dB 7.5 % → 18.2 %, STATUS 5.2 % → 13.5 %, DISCONNECT 8.0 % →
  15.2 %; CCIR Poor at -13.3 dB ACCEPT 5.5 % → 11.5 %. A CALL, of which a
  listener knows only 23 bits, gains little (7.2 % → 10.2 % on AWGN at
  -13 dB). 9,700 bursts, 400-500 a point.
- **No wrong frame was accepted.** 10,118 decodes under a hypothesis that
  was wrong for the frame (every other type, and the right type with a
  wrong session id or callsign) at the cliff: none converged, so none even
  reached the CRC. 898 decodes of another session's frames under the right
  type: 375 converged to the frame, the CRC refused all 375. 2,756 decodes
  under the station's own hypotheses: 545 frames recovered, all of them the
  frame sent. Over the 13,261 decodes that could only have produced a wrong
  frame, 0 accepted: under 2.3e-4 per decode (95 %), and on top of that
  every one would still have had to pass CRC16. Noise alone reached no
  decode at all (1,000 windows, no sync).
- **The convergence rule asked for costs a quarter of the recoveries.**
  A frame is taken only if the decode's hard decisions are a codeword. Of
  the 747 decodes that came out as the frame sent, 545 were codewords; 202
  had every data bit right and some of their 512 parity bits not, 200 of
  them 32 or fewer (the decoder ran its 100 iterations without settling
  them). The CRC alone
  would take all 747; the 90 % gate the receiver's other attempts use
  (`ldpc_harq_combine_parity_ok`, which proposal 05 allowed) 662. Neither
  looser rule accepted a wrong frame here either. Whether to loosen it is
  the owner's call; this branch keeps the strict rule.
- **The prediction is right where it applies.** Every control frame of 24
  simulated sessions through the real FSM and carousel (1,454 frames, 1,015
  of them of a type the receiver could form a hypothesis for) carried the
  pinned values; no hypothesis of another type ever matched a frame. The
  prediction held the frame's own type for every CALL, ACCEPT and STATUS but
  2, 23 of 24 DISCONNECTs, 337 of 783 POLLs (the rest go to stations with
  blocks of their own, where a POLL fixes nothing) and none of 13 REQs.
- **Sessions do not notice, at the levels where they still use the
  control mode.** In 20 A/B sessions (CCIR Poor and white noise, the
  switch off and on, the same seeds) the control decoder completed 2 to 16
  DATAC16 packets a session and failed 0 to 3; all 9 failures stopped near
  half the parity checks (246-316 of 512), 4 of them with a frequency
  offset of 13-50 Hz: packets read from the wrong place or deep in a fade,
  none recovered. Below about -7.5 dB the carousel
  moves a session's control to the MFSK floor and the DATAC16 decoder,
  as on white noise at -10 dB in-burst, then acquires nothing at all. Both
  integration suites pass (with the switch on 48 of 48; off 47 of 48, the
  one failure a TCP back-pressure test with no session that passes alone).
- **Cost:** 5-10 ms of one core per hypothesis tried, on a failed control
  packet only (this VM, loaded); at most two per packet. Nothing at all
  with the switch off.

## What was built

| piece | where |
|---|---|
| keep the stock path's channel soft bits of a packet that failed every attempt; decode it again with chosen payload bits pinned at ±100 (the magnitude of the code's own unused bits), accept only a codeword whose pinned bits came out as pinned and whose CRC16 is of the class asked for (plain or seeded) | `modem/freedv/freedv_700.c`, `freedv_set_known_bits`, `freedv_redecode_known`; `interldpc.c`, `ldpc_codeword_ok` |
| the bits a station knows of the next control frame, per type and state; at most two hypotheses | `datalink_arq/arq_known_bits.c`; the carousel's masks beside its encoder, `car_ctl_known` |
| the ARQ event loop publishes the hypotheses when they change; the modem keeps them under a leaf mutex; the control decoder's worker tries them on a failed packet and passes a recovered frame through the same code as any other | `datalink_arq/arq.c`, `arq_modem.c`; `modem/modem.c`, `modem_backend.h`, `modem_freedv.c` |
| the switch, read once at start; with it off the ARQ is never asked and computes nothing, and no instance keeps anything | `modem_freedv_known_bits`, `init_modem`; `common/cfg_utils.c` |

The bits pinned, all from Part A of `docs/OSD-KNOWN-BITS-FINDINGS.md`
(only those it classes as certain; usually-right bits are left out):

| frame | the station expecting it | bits | CRC |
|---|---|---|---|
| ACCEPT | the caller, CALLING | 81: type and minor, ACCEPT flag and session id, its own CRC, the called station's CRC, byte 8's top four bits, bytes 10-13 | plain |
| CALL | a listener (LISTENING; ACCEPTING, a repeat) | 23: type and minor, the CALL flag and the reserved offer bit, the CRC of its callsign (primary, and a secondary as the second hypothesis) | plain |
| STATUS | the caller, CONNECTED | 92: everything but the poll id, has-data, control-deaf, SNR, highest block, unopened and the backlog hint | seeded |
| POLL | the callee with no block of its own (CONNECTED, ACCEPTING) | 64: the eight needs "none seen" and no gap | seeded |
| REQ | the callee with blocks of its own | 81 | seeded |
| DISCONNECT | either end, CONNECTED (second hypothesis) or DISCONNECTING | 56: all but the SNR byte and the padding | plain |

The timing log (`-L`) gets one line per frame recovered:
`rx known-bits recovered ACCEPT (mode 23, 16 bytes, 81 bits pinned)`.

## Method

- **Bench**: `utils/kb_bench deliver CHAN X TRIALS SEED TYPE`. Real control
  frames of each type: CALL, ACCEPT and DISCONNECT built by
  `arq_protocol.c` with every field the receiver cannot know drawn at random
  (callsigns, session id, nonce, rung, bandwidth, SNR byte), STATUS, POLL
  and REQ with the bits their type fixes and the rest random, plain or
  seeded CRC as on the air. One burst a trial, built and scaled as
  `utils/rx_bench` does (peak 4000, 0.4 s lead, 1 s tail); AWGN by SNR3k,
  CCIR Poor through `chanutil` (one fading process a point, SNR3k measured
  per burst). One DATAC16 receiver with known bits on; its own decode is
  the stock column (keeping the soft bits changes nothing it decodes:
  `test_known_bits`, call by call). Each failed packet is decoded again
  under the hypotheses `arq_kb_predict` gives the expecting station, in
  order, as `modem.c` does (for DISCONNECT that station is the caller, so
  STATUS is tried first). "Real failed packets" leaves out packets read from
  the wrong place (raw errors over 35 %), as Part B did.
- **False-accept control, on the same failed packets**: every hypothesis
  of every other type, and the right type with a wrong session id or
  callsign, each decoded; a frame accepted that is not the one sent is a
  false accept. `wrongseed`: STATUS, POLL and REQ frames sealed with
  another session's seed (300 bursts each, AWGN -12 dB). `noise`: 1,000
  noise-only windows the length of a trial.
- **Gates**: for every decode the bench records which acceptance rule
  would take it: pins and CRC alone; a codeword (the rule built); the
  decoder's own count of satisfied checks at 100 % or 90 %; the hard
  decisions within 8 or 32 parity bits of the codeword their data defines.
- **Prediction**: `tests/sim/test_car_known_bits.c` taps every control-mode
  frame a station of the two-FSM simulator decodes (`sim_set_rx_tap`) and
  checks it against the hypotheses that station held at that moment.
- **Sessions**: `TestMercuryARQTransfer`, sock transport (paced), Watterson
  engine, `MERCURY_CH_GAIN=0.3`, `MERCURY_CHANSTATS=1` in both variants
  (one line per DATAC16 packet, decoded or not), off and on, the same seeds.

## Results

### Bench: frames delivered

400 trials a row (500 for ACCEPT at -12 dB). "Recovered" is with the
rule built (a codeword and the CRC); "data right" counts the decodes that
came out as the frame sent whatever the gate, i.e. what pins and CRC alone
would take; "90 % gate" what the receiver's other attempts' gate would.
The last three columns are shares of the real failed packets.

| channel | SNR3k (dB) | frame | stock | with known bits | gain | real failed packets | recovered | data right | 90 % gate | ms a decode |
|---|---|---|---|---|---|---|---|---|---|---|
| AWGN | -12.0 | ACCEPT | 36.6 % | 43.2 % | +33 | 57 | 33 (58 %) | 42 (74 %) | 42 (74 %) | 5.0 |
| AWGN | -12.0 | STATUS | 36.2 % | 41.2 % | +20 | 37 | 20 (54 %) | 28 (76 %) | 26 (70 %) | 6.7 |
| AWGN | -12.0 | DISCONNECT | 39.0 % | 45.5 % | +26 | 48 | 26 (54 %) | 31 (65 %) | 30 (62 %) | 6.8 |
| AWGN | -12.0 | POLL | 35.2 % | 42.5 % | +29 | 47 | 29 (62 %) | 34 (72 %) | 32 (68 %) | 6.7 |
| AWGN | -12.0 | REQ | 38.5 % | 43.0 % | +18 | 34 | 18 (53 %) | 26 (76 %) | 24 (71 %) | 7.0 |
| AWGN | -12.0 | CALL | 41.0 % | 43.5 % | +10 | 39 | 10 (26 %) | 12 (31 %) | 11 (28 %) | 8.3 |
| AWGN | -13.0 | ACCEPT | 7.5 % | 18.2 % | +43 | 72 | 43 (60 %) | 56 (78 %) | 49 (68 %) | 5.2 |
| AWGN | -13.0 | STATUS | 5.2 % | 13.5 % | +33 | 49 | 33 (67 %) | 41 (84 %) | 39 (80 %) | 6.0 |
| AWGN | -13.0 | DISCONNECT | 8.0 % | 15.2 % | +29 | 57 | 29 (51 %) | 34 (60 %) | 34 (60 %) | 6.9 |
| AWGN | -13.0 | POLL | 4.5 % | 10.5 % | +24 | 51 | 24 (47 %) | 33 (65 %) | 31 (61 %) | 7.3 |
| AWGN | -13.0 | REQ | 5.2 % | 12.0 % | +27 | 50 | 27 (54 %) | 40 (80 %) | 32 (64 %) | 6.6 |
| AWGN | -13.0 | CALL | 7.2 % | 10.2 % | +12 | 46 | 12 (26 %) | 15 (33 %) | 15 (33 %) | 8.8 |
| CCIR Poor | -11.2 | ACCEPT | 22.2 % | 28.2 % | +24 | 58 | 24 (41 %) | 34 (59 %) | 29 (50 %) | 6.6 |
| CCIR Poor | -11.2 | STATUS | 23.8 % | 31.0 % | +29 | 56 | 29 (52 %) | 41 (73 %) | 37 (66 %) | 7.0 |
| CCIR Poor | -11.2 | DISCONNECT | 23.0 % | 29.5 % | +26 | 67 | 26 (39 %) | 34 (51 %) | 32 (48 %) | 7.3 |
| CCIR Poor | -11.2 | POLL | 20.5 % | 26.0 % | +22 | 73 | 22 (30 %) | 33 (45 %) | 30 (41 %) | 8.0 |
| CCIR Poor | -11.2 | REQ | 22.0 % | 29.0 % | +28 | 60 | 28 (47 %) | 41 (68 %) | 38 (63 %) | 7.7 |
| CCIR Poor | -11.2 | CALL | 25.2 % | 28.5 % | +13 | 59 | 13 (22 %) | 14 (24 %) | 14 (24 %) | 9.1 |
| CCIR Poor | -13.3 | ACCEPT | 5.5 % | 11.5 % | +24 | 63 | 24 (38 %) | 34 (54 %) | 26 (41 %) | 6.5 |
| CCIR Poor | -13.3 | STATUS | 5.0 % | 10.2 % | +21 | 63 | 21 (33 %) | 42 (67 %) | 26 (41 %) | 7.4 |
| CCIR Poor | -13.3 | DISCONNECT | 3.2 % | 7.8 % | +18 | 60 | 18 (30 %) | 19 (32 %) | 16 (27 %) | 8.2 |
| CCIR Poor | -13.2 | POLL | 3.5 % | 7.2 % | +15 | 64 | 15 (23 %) | 25 (39 %) | 20 (31 %) | 8.5 |
| CCIR Poor | -13.3 | REQ | 4.5 % | 8.8 % | +17 | 57 | 17 (30 %) | 30 (53 %) | 22 (39 %) | 8.0 |
| CCIR Poor | -13.3 | CALL | 4.8 % | 5.8 % | +4 | 64 | 4 (6 %) | 8 (12 %) | 7 (11 %) | 9.8 |

CCIR Poor rows are `ccir-poor` at No -18 and -16 dB/Hz; the SNR3k is the
model's per-burst measurement, averaged. Also run, at No -20 (-9.2 dB):
ACCEPT 47.2 % → 52.0 % (+24 of 500; 24 of 58 real failures recovered, 37
with pins and CRC alone), STATUS 50.8 % → 56.0 % (+26), DISCONNECT 52.0 %
→ 54.8 % (+14).

What it buys at the 20 % point (linear between the two levels): AWGN
ACCEPT 0.36 dB, STATUS 0.24, DISCONNECT 0.23, POLL 0.21, REQ 0.19, CALL
0.08; CCIR Poor ACCEPT 0.75 dB, STATUS 0.69, REQ 0.69, DISCONNECT 0.60,
POLL 0.58, CALL 0.25. The stock column agrees with Part B (AWGN -12 dB:
36.6 % here, 36.3 % there; -13 dB: 7.5 % against 6.5 %), and so does the
share data right under ACCEPT's 81 bits (74 % and 78 % against Part B's
73.9 % and 78.1 %).

Recovery is lower than Part B's for two reasons that are in the table:
the convergence rule (next section), and the order of the hypotheses
(a DISCONNECT reaches the caller's second hypothesis; DISCONNECT pins 56
bits, CALL 23).

### The acceptance rule

Of the 747 decodes under the station's hypotheses that came out as the
frame sent, by rule:

| rule | frames sent taken | wrong frames taken (of 13,261 that could only be wrong) |
|---|---|---|
| pins held and CRC (no convergence test) | 747 | 0 |
| ...and within 8 parity bits of a codeword | 680 | 0 |
| ...and the decoder's count at 90 % (the other attempts' gate) | 662 | 0 |
| ...and a codeword (built) | 545 | 0 |
| ...and the decoder's count at 100 % | 19 | 0 |

The decoder's own count of satisfied checks reached 100 % on 19 of 747
right decodes (handbook, pitfall 21): it is no test of convergence, which
is why the rule built re-encodes the hard decisions instead
(`ldpc_codeword_ok`). The 202 right decodes the rule refuses had every data
bit right and, 200 of them, 1 to 32 parity bits not, after the full 100
iterations. A
near-codeword rule is not a safe shortcut: one wrong output under a
station's hypothesis held its pins and came within 21 parity bits of a
codeword, one under a wrong type within 37 (neither passed the CRC). Loosening the rule to the 90 % gate would recover
about a fifth more frames (662 against 545) at the price of letting more
non-converged words reach CRC16 (none did here); this branch keeps the
rule asked for. The same behaviour of this code is in the second
measurement of `docs/OSD-KNOWN-BITS-FINDINGS.md` (BP rarely meets its own
stopping rule and runs its 100 iterations on frames it decodes), which
proposes pinning the known bits from the first iteration, capping BP at
20-30 iterations and following it with OSD-2. This stage does not: it
decodes again only after the stock decode failed, so a frame the stock
receiver delivers is never touched (rule 1 of the handbook), and it adds
no OSD.

### False accepts

| control | decodes | converged (a codeword, pins held) | accepted |
|---|---|---|---|
| every other type, and the right type with a wrong session id or callsign, on the failed packets of every bench row | 10,118 | 0 | 0 |
| another session's frames (STATUS, POLL, REQ; AWGN -12 dB, 900 bursts): the station's hypotheses | 898 | 375 (the frame itself) | 0 |
| ...and every other hypothesis | 2,245 | 0 | 0 |
| the station's own hypotheses on the failed packets of every bench row | 2,756 | 545 | 545, all the frame sent |
| noise only (1,000 windows the length of a trial) | 0 (no sync, no packet) | - | - |

Noise alone hardly reaches a decode attempt on DATAC16 (2 syncs in 1,000
in `docs/INTEGRATION-AB-FINDINGS.md`, none here), so the controls that
matter are the wrong hypotheses and the wrong session on real frames at the
cliff. Wrong hypotheses never converged: every pair of hypotheses pins at least
one bit differently, so a wrong type forces bits against the received
frame (no hypothesis of another type matched any of 1,454 simulated
frames), and BP did not find a codeword that held them.

### The prediction on whole sessions

`test_car_known_bits`, 24 sessions of the two-FSM simulator (one way, both
ways, the callee sending, 10-25 % frame loss, either end hanging up):

| type | frames checked against their own type | wrong bits | held by the prediction | not held |
|---|---|---|---|---|
| CALL | 26 | 0 | 26 | 0 |
| ACCEPT | 19 | 0 | 19 | 0 |
| POLL | 344 | 0 | 337 | 446 |
| STATUS | 589 | 0 | 587 | 2 |
| REQ | 13 | 0 | 0 | 13 |
| DISCONNECT | 24 | 0 | 23 | 1 |

The POLLs not held go to stations that have opened blocks of their own,
where nothing in a POLL is certain; the REQs to callees that had opened no
block, which hold a POLL and the DISCONNECT instead (two at most).

### Unit tests and sanitizers

| test | what it shows | CPU (plain / TSan / ASan+UBSan) |
|---|---|---|
| `test_known_bits` | off by default, off keeps nothing; the switch through the backend (environment wins, only DATAC16 keeps soft bits); sign and bit order (a clean burst with a wrong CRC: sign(llr) is the codeword, positive 0, MSB first); a pin never stands in for the CRC; on and off decode the same samples identically, call by call; DATAC16 at -13 dB, 32 bursts: 8 packets fail, 4 recovered with ACCEPT's positions pinned, 64 wrong pin patterns accepted 0 | 7.4 s / 12.0 s (2 bursts) / 24.9 s |
| `test_car_known_bits` | Part A's masks bit for bit; 1,000 random CALL/ACCEPT/DISCONNECT from `arq_protocol.c` carry the pinned values; the prediction per state; nothing published without a sink; the 24 sessions above | 0.02 s / 0.9 s / 0.07 s |
| `test_arq_reactor_lock` | builds with the event loop's new call | unchanged |

CPU times on a 4-core VM with other measurement processes running.
`make -C tests test`: 70 test binaries, every test passed (4 min 57 s).

### Sessions

`TestMercuryARQTransfer`, sock transport (paced), Watterson engine,
`MERCURY_CH_GAIN=0.3`, `MERCURY_CHANSTATS=1` in both variants; the same
binary with and without `MERCURY_KNOWN_BITS=1`. Sessions are not paired
(handbook, pitfall 19): the times say only that nothing broke.

| channel | payload | seeds | DATAC16 packets decoded / failed, off | on | recovered (on) | session time off | on |
|---|---|---|---|---|---|---|---|
| CCIR Poor, No -20 (in-burst about -1 to +2 dB) | 2 KB | 11-14 | 41 / 5 | 48 / 2 | 0 | 147-314 s | 198-272 s |
| white noise, No -9.5 (in-burst about -8.5 dB) | ~100 B | 31-36 | 12 / 1 | 12 / 1 | 0 | 68-119 s | 68-120 s |

The off run of seed 11 had 281 late blocks (the VM was loaded: five other
measurement processes and the integration suite); every other session had
5 or fewer. Every failed packet stopped at 100 iterations with 246-316 of
512 checks satisfied, 4 of the 9 with the decoder's frequency estimate
13-50 Hz off: they look like packets decoded from the wrong place (the
control decoder syncing on the peer's other bursts) or deep fades, and
none was recovered. In-session, real DATAC16 control frames that reach LDPC and fail
were not seen: above about -7.5 dB in-burst (the carousel's control-deaf
threshold, `CTL_DEAF_ON_DB`) DATAC16 rarely fails, and below it the
session's control goes on the MFSK floor. Pilots that found this:
white noise No -8 (in-burst about -9.8 dB): the DATAC16 decoder completed
no packet at all, the session connected on MFSK; No -11 and -14: 2 and 6
DATAC16 packets, all decoded; CCIR Poor No -24 (+3 dB): 13 packets, 1
failed.

So the gain measured on the bench is real where a station hears DATAC16
frames that reach the decoder and fail: the connect handshake and the
teardown on a fading path near the control mode's cliff, and a session's
control frames in its fades. These sessions did not produce such frames
often enough to show it; a fair session test needs a channel that fades
DATAC16 to its cliff while the session stays above the control-deaf
threshold, or many more seeds.

### The integration suites

`MERCURY_BIN=<this branch> make integration-test`, 24-25 minutes each, on
the loaded VM:

| switch | passed | failed | skipped |
|---|---|---|---|
| off | 47 | 1: `TestDataPortWriteBeyondTheQueueIsHeldNotDropped` ("7552 piece(s) of the host's write were dropped"); no session, the switch's only code on that path is an early return in the ARQ event loop; passed 3 of 3 run alone | 8 |
| on (`MERCURY_KNOWN_BITS=1`) | 48 | 0 | 8 |

## Caveats

- Bench channel, DATAC16 only, two levels a channel, 400-500 trials a
  point; dB figures are interpolated between two points.
- The bench pins what the expecting station would pin, on frames whose
  unknown fields are random; it does not model a station whose state is
  wrong (a hypothesis that does not match only fails, as the wrong-type
  control shows).
- The MFSK floor is not covered here: control frames on MFSK (to a
  control-deaf peer, CALLs and ACCEPTs at the floor) have another layout,
  padded to 98 bytes, with far more known bits, and go through the payload
  decoder. Built and measured since, behind the same switch:
  `docs/KNOWN-BITS-FLOOR-FINDINGS.md`.
- The false-accept bound rests on 13,261 decodes; CRC16's own 2^-16 on top
  of it is not measured but follows from the CRC.
- Timings on a loaded shared VM; no Raspberry Pi.

## Reproducing

```sh
make -C modem/freedv libfreedvdata.a && make -C utils kb_bench
utils/kb_bench deliver awgn -13 400 1013 accept        # one row
utils/kb_bench deliver ccir-poor -16 400 2016 status   # CCIR Poor, No -16
utils/kb_bench deliver awgn -12 300 3012 poll wrongseed
utils/kb_bench noise 1000 4001
make -C tests test_known_bits test_car_known_bits && tests/test_known_bits && tests/test_car_known_bits
```

Seeds: AWGN 1012 and 1013, CCIR Poor 2018 and 2016 (No -18 and -16).
The raw output of every run, the scripts that ran them, the sessions'
summary lines and `summ.py` (the tables above) are in
`docs/known-bits-results/`.
