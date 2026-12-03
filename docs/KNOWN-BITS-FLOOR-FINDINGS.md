# Known bits on the MFSK floor's control frames: built, and what it recovers

Built and measured 2026-12-02 on the local branch `wip/known-bits-floor`
(from the development branch at 5987bc05, which carries the DATAC16 known
bits of `docs/KNOWN-BITS-FINDINGS.md`). The same switch: `[audio]
rx_known_bits = true` or `MERCURY_KNOWN_BITS=1`, off by default. Nothing
here has been on the air.

## Question

The DATAC16 known bits recovered no control frame in 20 A/B sessions,
because below about -7.5 dB a session's control moves to the MFSK floor
(`docs/KNOWN-BITS-FINDINGS.md`, "Sessions"). On the floor a control frame
is 14 bytes in a 98-byte frame, the rest zeros, and with those bits pinned
every padded control frame that reached the decoder decoded on the BICM-ID
bench (`docs/MFSK-BICM-ID-FINDINGS.md`, "Known bits"). Built into the floor's
receiver, with the ARQ's own hypotheses laid out as the floor sends each
type, at most two of them a read, and a frame taken only if the decode
converged, every pin held and the CRC passes: how many control frames does
it deliver, what does it cost, does it ever take a wrong frame, and does a
session notice?

## Answer

- **On the bench the floor's receiver delivers nearly every control frame
  that reaches its decoder.** With the switch on, 97-100 % of the bursts
  that gave the decoder a read come out down to AWGN -12.5 dB and CCIR Poor
  -10.9 dB, 84-96 % a dB lower; the stock receiver takes 14-24 % of them at
  AWGN -12.5 dB, 3-7 % at CCIR Poor -10.9 dB, 0-1 % a dB lower. Per burst
  sent: AWGN -12.5 dB 5-8 % → 33-38 %, -13 dB 0 % → 16-22 %; CCIR Poor
  -9.9 dB 21-23 % → 64-70 %, -10.9 dB 1.5-4 % → 50-60 %, -11.9 dB 0-0.5 %
  → 34-46 %; the 7 ms NVIS preset at -10.9 dB 2.5-2.8 % → 50-51 %. Every
  type alike. 16,800 bursts, 400 a row.
- **Delivery is then the acquisition's**: the 25 % point of the bursts sent
  moves 0.5-0.6 dB on white noise, where the share of bursts that reach the
  decoder falls steeply, and 2.7 dB on CCIR Poor (ACCEPT and POLL; more
  than 2 dB for every type).
- **No wrong frame was taken.** 84,301 decodes that could only have
  produced a wrong frame (every other type and the right type of another
  session on the failed reads, another session's seed, reads of nothing):
  0 accepted, under 3.6e-5 per decode (95 %) before CRC16. 18 of them
  converged to a codeword holding every pin; the CRC refused all 18. The
  receiver with known bits delivered no frame that was not the one sent in
  19,200 bursts. (The stock receiver delivered one wrong frame from a read
  of nothing in 1,000 trials; known bits added none.)
- **The convergence rule asked for costs 5 % of the gain.** The decoder's
  own stop rule is the hard-decision syndrome of every bit, a real codeword
  test (pinned down in a test). Of 9,708 decodes that came out as the frame
  sent, 586 did not converge in 50 iterations: the rule takes 5,368 bursts
  where pins and CRC, or the CRC alone, would take 5,671, and neither looser
  rule took a wrong frame here. Removing the tones that disagree with a pin
  in the demapper too converts most of those (69 of 85 at two points, four
  types), +3 % frames. Built since in the BICM-ID loop's demapper
  (`rx_mfsk_kb_loop`, off by default; "Through the loop"): 2,193 -> 2,252
  frames of 4,800 bursts (+2.7 %), every row up, none wrong.
- **Sessions notice, through the connect.** 100 sessions below the control
  mode's reach (white noise in-burst -12.0 to -12.6 dB, CCIR Poor -9.0 to
  -10.5 dB), 20 seeds off and on per channel: the listener recovers the
  1 kHz floor's CALL and the caller its ACCEPT, so more sessions connect at
  67 s on the 1 kHz floor instead of at 130 s on the 500 Hz one (13 of 20
  against 9 on white noise, 8 of 20 against 1 on CCIR Poor), and the median
  time to complete falls from 234 to 151 s and from 243 to 212 s.
  Completion the same (20 of 20, 19 of 20 both ways; the failures connect
  timeouts with nothing recovered). 41 recoveries in all (CALL, ACCEPT,
  STATUS, POLL, DISCONNECT; 3 on DATAC16 by the earlier feature), each at
  the end of a peer's keydown of the right mode. With the switch on one
  station only, 9 of 10 sessions completed either way.
- **Cost**: a decode under the hypothesis that fits, 0.35-0.8 ms (1.4 ms at
  CCIR Poor -12.9 dB); one that does not fit, 2.1-2.6 ms; a stock decode
  that fails, about 4 ms. At most two a failed read, nothing with the
  switch off.
- **Off is identical**, read by read, and the floor's data frames are never
  taken for control frames (`test_known_bits_floor`).

## What was built

| piece | where |
|---|---|
| the floor layout of a hypothesis: the DATAC16 frame as `send_frame` pads it (CALL, ACCEPT, DISCONNECT) or behind `put_ctl`'s mark (STATUS, REQ, POLL), every padding bit pinned to 0; the two floor modes | `datalink_arq/arq_known_bits.c`, `arq_kb_floor_layout`, `arq_kb_floor_mode`; the mark exported as `CAR_CTL_FLOOR_MARK` (`carousel.h`) |
| a floor read whose decode fails its CRC decoded again under each hypothesis the instance holds, pins at +-100 in the decoder's input, the existing min-sum; taken only if the decode converged (its stop rule is the syndrome of the hard decisions of every bit: a codeword test), every pin held and the CRC16 is of the hypothesis's class under the seed, plain accepted only where the stock path accepts it | `modem/mfsk/mfsk_known_bits.c`, `mfsk_kb_after_read`, `mfsk_kb_decode`; in `modem/modem_mfsk.c` the instance's `mfsk_kb_t`, one call after the stock decode in `mfsk_decode_at`, the hooks |
| two optional hooks: hand an instance its hypotheses, and ask which one recovered the frame just returned | `modem/modem_backend.h`, `kb_set`, `kb_hit` |
| the floor's decoders (the payload plane on a floor, the two MFSK call listeners; not the monitors) copy the ARQ's published set when it changed (a generation counter) and hand it over laid out; a recovered frame goes on as any other and the timing log gets the DATAC16 feature's line, `rx known-bits recovered POLL (mode 100, 100 bytes, 736 bits pinned)` | `modem/modem.c`, `known_bits_floor_sync`, `rx_decoder_consume_chunk` |
| a read tap and the receiver's own decode under one hypothesis, for the tests and the bench only | `modem/modem_mfsk.h`, `modem_mfsk_set_read_tap`, `modem_mfsk_kb_decode` |

No new switch: the existing one already means "decode a control frame that
failed again with the bits the ARQ knows", and the ARQ publishes the same
hypotheses whichever mode the frame comes on.

**Locking.** The ARQ publishes under `g_sess_lock` into the modem's leaf
mutex `g_kb_lock` (unchanged). A floor decoder's worker, holding its
instance's lock as it does around every `rawdata_rx()`, takes `g_kb_lock`
under it to copy the set, and only when the generation changed: the order
`known_bits_try` already has (instance lock, then `g_kb_lock`, nothing
under that). No new lock-order edge. No getenv and no allocation in the
decode path: the hypotheses (two of 98 bytes, value and mask) and the pinned
decode's input (1600 floats) are part of the instance, allocated with it.

**Off.** With the switch off nothing is registered, the ARQ publishes
nothing, `kb_set` is never called, an instance holds no hypothesis, and the
one test added to `mfsk_decode_at` is false: the stock path.

### The floor layouts

Every floor frame is one codeword of the N = 1600, K = 800 code: 98 payload
bytes and the CRC16. Checked against the builders: in 20 two-FSM sessions
held below DATAC16's reach (`test_car_known_bits`, below), of 606 control
frames on the floor, every one of the 448 whose type the receiving station
could form a hypothesis for (the rest: POLLs to a station with blocks of
its own) carried its type's layout on all 98 bytes.

| frame | built by | layout on the floor | bits pinned of 784 | the station expecting it | CRC |
|---|---|---|---|---|---|
| CALL | `arq_protocol_build_call`, `send_frame` | the 14 bytes, zeros 14-97 | 23 + 672 = 695 | a listener (LISTENING; ACCEPTING, a repeat) | plain |
| ACCEPT | `arq_protocol_build_accept`, `send_frame` | the 14 bytes, zeros 14-97 | 81 + 672 = 753 | the caller (CALLING) | plain |
| DISCONNECT | `arq_protocol_build_disconnect` (8 bytes), `send_frame` | the 8 bytes, zeros 8-97 | 56 + 720 = 776 | either end (CONNECTED, DISCONNECTING) | plain |
| STATUS | `send_status`, `put_ctl` | 0x07, the 14 bytes, zeros 15-97 | 8 + 92 + 664 = 764 | the caller | seeded |
| REQ | `send_req`, `put_ctl` | 0x07, the 14 bytes, zeros 15-97 | 8 + 81 + 664 = 753 | a callee with blocks of its own | seeded |
| POLL | `fill_poll`, `put_ctl` | 0x07, the 14 bytes, zeros 15-97 | 8 + 64 + 664 = 736 | a callee with none | seeded |

Nothing on the receiving side checks the padding (`decode_ctl` reads the 14
bytes after the mark; the ARQ parsers stop at their fields), but both
builders zero-fill the frame first, upstream's as this fork's. A peer that
put something there would only lose the recovery (the pins would not hold),
never pass a wrong frame. The DISCONNECT's bytes 8-13, which the DATAC16
hypothesis leaves free for that reason, are the same padding here. The
floor's data frames have no hypothesis: they are tried under the control
hypotheses the station holds and never taken (below).

## Method

- **Bench**: `utils/kb_bench floor CHAN X TRIALS SEED TYPE [wrongseed]`.
  Real floor frames of each type, laid out as above: CALL, ACCEPT and
  DISCONNECT built by `arq_protocol.c` with every field the receiver cannot
  know random (callsigns, session id, nonce, rung, SNR byte) and padded as
  `send_frame` pads them; STATUS, REQ and POLL with the bits their type
  fixes and the rest random behind the mark; plain or seeded CRC as on the
  air. One burst a trial, built as `docs/bicm-id-results/tools/bicm_bench.c`
  builds it: the real backend's preamble, payload and postamble, peak 4000,
  0.5 s and 0-4 symbols of lead, 2 s of tail; AWGN by SNR3k; CCIR Poor and
  the 7 ms NVIS preset (`itur-mdv`) through `utils/chanutil` over the whole
  buffer, one fading process a run, the SNR3k the model's, corrected to the
  burst's span. Two fresh stock receivers on the same samples, one holding
  the expecting station's hypotheses (`arq_kb_predict` for that state, laid
  out as `known_bits_floor_sync` lays them out), one holding none: delivered
  off and on are what each gave. Then every read the off receiver made is
  decoded again with the receiver's own `modem_mfsk_kb_decode` under the
  station's hypotheses (the acceptance rules) and under every wrong one (the
  control), and the bench's prediction of the on receiver is checked
  against what it did (0 disagreements in every row). A read is "real" when
  its hard decisions are within 35 % raw errors of the codeword sent, as
  `bicm_bench` counts it; a burst "reached the decoder" when it has one.
  400 bursts a row.
- **False-accept controls**: on every failed read of every row, every other
  type's hypothesis and the right type with another session id or callsign;
  `wrongseed`: STATUS, POLL and REQ sealed with another session's seed (400
  bursts each at AWGN -12.5 dB and CCIR Poor -10.9 dB); `floornoise`: reads
  of nothing (bursts whose payload is faded out under a clean preamble and
  postamble, and noise alone) under every type's hypothesis.
- **Rules**: for every decode under the station's hypotheses the bench
  records which rule would take it: the one built (a codeword, pins held,
  the CRC), pins and CRC, codeword and CRC, the CRC alone.
- **Demapper** (`KB_DEMAP=1`): the same decodes with the tones whose Gray
  label disagrees with a pin of their symbol removed before `mfsk_demod`'s
  max-log maxima, the bench's copy of `mfsk_demod` reproducing it exactly
  without pins (checked on every read).
- **Sessions**: `TestMercuryARQTransfer`, sock transport (paced), Watterson
  engine, `MERCURY_CH_GAIN=0.3`, 64 bytes, the same seed off and on; the
  mixed pair with the switch on station A only (`onA`, the caller) or B only
  (`onB`) through `MERCURY_TEST_BIN_A`/`_B` pointing at a wrapper that sets
  `MERCURY_KNOWN_BITS=1`. `docs/known-bits-results/floor/ab_floor.sh`.

## Results

### Bench: frames delivered

400 bursts a row, 16,800 in all; two fresh receivers a burst, one with the
expecting station's hypotheses and one without. "Reached the decoder": the
burst gave at least one real read. "Real failed reads decoded and taken":
of the reads whose stock decode failed and whose hard decisions were within
35 % raw errors of the frame, those the station's hypotheses decoded to the
frame sent under the rule built (a read may be counted once per
hypothesis). CCIR Poor rows are `ccir-poor` at No -17, -16, -15, -14 and
-13 dB/Hz, `itur-mdv` at No -15; their SNR3k is the model's per burst,
averaged. Seeds in `run_floor.sh`.

| channel | SNR3k (dB) | frame | bursts | reached the decoder | stock | known bits | gain | among reached: stock / known bits | failed reads, real / garbage | real failed reads decoded and taken | ms a decode, own type / other |
|---|---|---|---|---|---|---|---|---|---|---|---|
| AWGN | -12.00 | ACCEPT | 400 | 220 | 43.0 % | 54.5 % | +46 | 78 % / 99 % | 96 / 5 | 90 (94 %) | 0.57 / 2.18 |
| AWGN | -12.00 | CALL | 400 | 230 | 48.8 % | 57.2 % | +34 | 85 % / 100 % | 63 / 6 | 58 (92 %) | 0.78 / 2.49 |
| AWGN | -12.00 | STATUS | 400 | 224 | 46.5 % | 55.5 % | +36 | 83 % / 99 % | 79 / 4 | 74 (94 %) | 0.65 / 2.53 |
| AWGN | -12.00 | POLL | 400 | 227 | 49.2 % | 56.2 % | +28 | 87 % / 99 % | 55 / 5 | 50 (91 %) | 0.82 / 2.56 |
| AWGN | -12.00 | REQ | 400 | 217 | 45.8 % | 54.2 % | +34 | 84 % / 100 % | 70 / 1 | 67 (96 %) | 0.42 / 2.20 |
| AWGN | -12.00 | DISCONNECT | 400 | 245 | 52.2 % | 61.2 % | +36 | 85 % / 100 % | 69 / 3 | 68 (99 %) | 0.44 / 2.09 |
| AWGN | -12.50 | ACCEPT | 400 | 133 | 8.0 % | 32.8 % | +99 | 24 % / 98 % | 151 / 2 | 148 (98 %) | 0.43 / 2.16 |
| AWGN | -12.50 | CALL | 400 | 141 | 5.2 % | 35.0 % | +119 | 15 % / 99 % | 176 / 2 | 172 (98 %) | 0.44 / 2.21 |
| AWGN | -12.50 | STATUS | 400 | 146 | 7.0 % | 35.8 % | +115 | 19 % / 98 % | 190 / 3 | 174 (92 %) | 0.56 / 2.17 |
| AWGN | -12.50 | POLL | 400 | 139 | 6.2 % | 33.8 % | +110 | 18 % / 97 % | 180 / 5 | 174 (97 %) | 0.52 / 2.33 |
| AWGN | -12.50 | REQ | 400 | 136 | 6.8 % | 33.5 % | +107 | 20 % / 99 % | 133 / 1 | 129 (97 %) | 0.44 / 2.24 |
| AWGN | -12.50 | DISCONNECT | 400 | 154 | 5.2 % | 37.8 % | +130 | 14 % / 98 % | 188 / 4 | 181 (96 %) | 0.42 / 2.07 |
| AWGN | -13.00 | ACCEPT | 400 | 88 | 0.0 % | 19.0 % | +76 | 0 % / 86 % | 118 / 3 | 99 (84 %) | 0.76 / 2.14 |
| AWGN | -13.00 | CALL | 400 | 73 | 0.0 % | 16.2 % | +65 | 0 % / 89 % | 89 / 5 | 79 (89 %) | 0.78 / 2.22 |
| AWGN | -13.00 | STATUS | 400 | 88 | 0.0 % | 20.5 % | +82 | 0 % / 93 % | 118 / 0 | 109 (92 %) | 0.57 / 2.29 |
| AWGN | -13.00 | POLL | 400 | 85 | 0.0 % | 19.2 % | +77 | 0 % / 91 % | 99 / 2 | 88 (89 %) | 0.73 / 2.35 |
| AWGN | -13.00 | REQ | 400 | 99 | 0.0 % | 22.5 % | +90 | 0 % / 91 % | 127 / 1 | 112 (88 %) | 0.68 / 2.27 |
| AWGN | -13.00 | DISCONNECT | 400 | 77 | 0.0 % | 18.5 % | +74 | 0 % / 96 % | 101 / 2 | 95 (94 %) | 0.53 / 2.10 |
| ccir-poor | -8.92 | ACCEPT | 400 | 326 | 58.5 % | 81.2 % | +91 | 72 % / 100 % | 191 / 1 | 188 (98 %) | 0.37 / 2.34 |
| ccir-poor | -8.91 | POLL | 400 | 319 | 59.8 % | 79.8 % | +80 | 75 % / 100 % | 194 / 3 | 193 (99 %) | 0.39 / 2.53 |
| ccir-poor | -9.91 | ACCEPT | 400 | 273 | 22.8 % | 68.0 % | +181 | 33 % / 100 % | 372 / 5 | 371 (100 %) | 0.37 / 2.15 |
| ccir-poor | -9.92 | CALL | 400 | 257 | 22.0 % | 63.5 % | +166 | 34 % / 99 % | 301 / 7 | 294 (98 %) | 0.46 / 2.23 |
| ccir-poor | -9.87 | STATUS | 400 | 265 | 21.5 % | 66.0 % | +178 | 32 % / 100 % | 372 / 4 | 371 (100 %) | 0.36 / 2.22 |
| ccir-poor | -9.89 | POLL | 400 | 282 | 21.2 % | 70.2 % | +196 | 30 % / 100 % | 385 / 8 | 376 (98 %) | 0.46 / 2.35 |
| ccir-poor | -9.88 | REQ | 400 | 278 | 23.2 % | 69.2 % | +184 | 33 % / 100 % | 411 / 8 | 404 (98 %) | 0.41 / 2.20 |
| ccir-poor | -9.87 | DISCONNECT | 400 | 274 | 22.2 % | 68.2 % | +184 | 32 % / 100 % | 356 / 2 | 350 (98 %) | 0.35 / 2.11 |
| ccir-poor | -10.92 | ACCEPT | 400 | 206 | 1.5 % | 49.8 % | +193 | 3 % / 97 % | 345 / 6 | 333 (97 %) | 0.50 / 2.21 |
| ccir-poor | -10.91 | CALL | 400 | 228 | 2.5 % | 54.0 % | +206 | 4 % / 95 % | 377 / 9 | 351 (93 %) | 0.58 / 2.17 |
| ccir-poor | -10.92 | STATUS | 400 | 232 | 2.2 % | 57.0 % | +219 | 4 % / 98 % | 394 / 8 | 382 (97 %) | 0.50 / 2.26 |
| ccir-poor | -10.85 | POLL | 400 | 238 | 4.0 % | 58.8 % | +219 | 7 % / 99 % | 384 / 2 | 373 (97 %) | 0.51 / 2.41 |
| ccir-poor | -10.93 | REQ | 400 | 237 | 3.5 % | 57.5 % | +216 | 6 % / 97 % | 407 / 4 | 392 (96 %) | 0.48 / 2.27 |
| ccir-poor | -10.87 | DISCONNECT | 400 | 243 | 3.5 % | 59.5 % | +224 | 6 % / 98 % | 452 / 2 | 441 (98 %) | 0.41 / 2.20 |
| ccir-poor | -11.83 | ACCEPT | 400 | 170 | 0.0 % | 38.5 % | +154 | 0 % / 91 % | 265 / 1 | 230 (87 %) | 0.71 / 2.24 |
| ccir-poor | -11.91 | CALL | 400 | 163 | 0.0 % | 34.2 % | +137 | 0 % / 84 % | 219 / 1 | 184 (84 %) | 0.77 / 2.25 |
| ccir-poor | -11.86 | STATUS | 400 | 197 | 0.5 % | 46.0 % | +182 | 1 % / 93 % | 297 / 2 | 270 (91 %) | 0.67 / 2.32 |
| ccir-poor | -11.92 | POLL | 400 | 161 | 0.2 % | 34.5 % | +137 | 1 % / 86 % | 243 / 1 | 206 (85 %) | 0.83 / 2.36 |
| ccir-poor | -11.92 | REQ | 400 | 174 | 0.2 % | 38.8 % | +154 | 1 % / 89 % | 245 / 3 | 220 (90 %) | 0.68 / 2.27 |
| ccir-poor | -11.94 | DISCONNECT | 400 | 190 | 0.5 % | 42.0 % | +166 | 1 % / 88 % | 288 / 4 | 241 (84 %) | 0.77 / 2.16 |
| ccir-poor | -12.87 | ACCEPT | 400 | 115 | 0.0 % | 20.0 % | +80 | 0 % / 70 % | 153 / 6 | 96 (63 %) | 1.40 / 2.55 |
| ccir-poor | -12.87 | POLL | 400 | 131 | 0.0 % | 20.2 % | +81 | 0 % / 62 % | 183 / 6 | 115 (63 %) | 1.46 / 2.58 |
| itur-mdv | -10.90 | ACCEPT | 400 | 213 | 2.5 % | 51.2 % | +195 | 5 % / 96 % | 398 / 22 | 369 (93 %) | 0.67 / 2.20 |
| itur-mdv | -10.89 | POLL | 400 | 205 | 2.8 % | 49.5 % | +187 | 5 % / 97 % | 442 / 23 | 405 (92 %) | 0.70 / 2.29 |

Where the stock receiver delivers 0-8 % of the bursts, known bits deliver
16-38 % on white noise and 20-59 % on CCIR Poor and the 7 ms NVIS preset;
at CCIR Poor -9.9 dB 21-23 % become 64-70 %. Among the bursts that reached
the decoder, known bits deliver 97-100 % down to AWGN -12.5 dB and CCIR Poor
-10.9 dB, 84-96 % a dB lower, 62-70 % at CCIR Poor -12.9 dB: the delivery
is the receiver's acquisition, as `docs/MFSK-BICM-ID-FINDINGS.md` found
(there, pinned in demapper and decoder with the sum-product loop to back
them, every reached frame decoded). The stock columns are close to that
measurement: ACCEPT at AWGN -12.5 dB, 5.6 % of the bursts and 15.8 % of the
reached there, 8.0 % and 24 % here; 0 % at -13 dB in both.

What it buys, at the 25 % point of the bursts sent (linear between
levels):

| channel | frame | stock | known bits | gain |
|---|---|---|---|---|
| AWGN | ACCEPT | -12.26 | -12.78 | 0.52 dB |
| AWGN | CALL | -12.27 | -12.77 | 0.49 dB |
| AWGN | STATUS | -12.27 | -12.85 | 0.58 dB |
| AWGN | POLL | -12.28 | -12.80 | 0.52 dB |
| AWGN | REQ | -12.27 | -12.89 | 0.62 dB |
| AWGN | DISCONNECT | -12.29 | -12.83 | 0.54 dB |
| ccir-poor | ACCEPT | -9.85 | -12.59 | 2.74 dB |
| ccir-poor | CALL | above -9.92 | below -11.91 | - |
| ccir-poor | STATUS | above -9.87 | below -11.86 | - |
| ccir-poor | POLL | -9.79 | -12.55 | 2.76 dB |
| ccir-poor | REQ | above -9.88 | below -11.92 | - |
| ccir-poor | DISCONNECT | above -9.87 | below -11.94 | - |

About half a dB on white noise, at every type alike: the code's cliff moves
below the acquisition's, and the share of bursts that reach the decoder
falls steeply there (54-61 % at -12 dB, 33-38 % at -12.5, 18-25 % at -13),
so delivery cannot follow the code further. On CCIR Poor 2.7 dB where the extra levels bound it
(ACCEPT and POLL, run at five levels); for the other types the stock 25 %
point lies above -9.9 dB and the known bits' below -11.9 dB, more than 2 dB
apart.

### The acceptance rule

On the failed reads of every row above, the decodes under the station's
hypotheses that came out as the frame sent, by the rule that would take
them:

| rule | of the 9,708 that came out as the frame sent | other outputs taken | bursts it would add over stock |
|---|---|---|---|
| pins held and the CRC | 9,708 | 0 | 5,671 |
| the CRC alone | 9,708 | 0 | 5,671 |
| a codeword and the CRC | 9,122 | 0 | 5,368 |
| a codeword, every pin held, the CRC (built) | 9,122 | 0 | 5,368 |

What `mfsk_ldpc_decode_ws` calls converged is a real codeword test: it
stops on the syndrome of the hard decisions of every bit's posterior, and
with the accumulator parity of this code that means the hard decisions are
the codeword their information bits encode. `test_known_bits_floor` pins it
down: a word right in every bit but one, held wrong far beyond what its
checks can say, does not converge in an iteration, whether the bit is a
parity or an information bit (a count from extrinsic signs, pitfall 21,
would have called it converged). Of the right decodes, 586 (6 %) did not
converge in the 50 iterations (the decoder's limit, the stock one's) and
the rule refuses them: 303 bursts, 5 % of the gain. No looser rule took a
wrong frame here either: not one decode under the station's hypotheses
passed its CRC with anything but the frame sent. As on DATAC16, this
branch keeps the rule asked for; the demapper below takes most of the 5 %
back without loosening it. A convergence test alone would not be safe:
18 decodes under wrong hypotheses converged with every pin held (below),
and the CRC refused all 18.

### The demapper

`KB_DEMAP=1`, 400 bursts a row at AWGN -12.5 dB and CCIR Poor -10.9 dB,
the same reads decoded both ways ("right": came out as the frame sent;
"bursts added": over the stock receiver; ms: the station's own type, and
for the tones removed every hypothesis tried):

| channel | SNR3k | frame | failed reads (real) | right, decoder pins: built takes / not converged | right, tones removed: built takes / not converged | bursts added: decoder pins / tones removed | ms a decode |
|---|---|---|---|---|---|---|---|
| AWGN | -12.50 | ACCEPT | 175 | 168 / 6 | 174 / 1 | 109 / 113 | 0.48 / 0.57 |
| ccir-poor | -10.91 | ACCEPT | 349 | 334 / 15 | 346 / 3 | 191 / 198 | 0.47 / 0.62 |
| AWGN | -12.50 | CALL | 185 | 177 / 8 | 185 / 0 | 113 / 116 | 0.57 / 0.66 |
| ccir-poor | -10.89 | CALL | 402 | 390 / 11 | 399 / 3 | 211 / 217 | 0.52 / 0.70 |
| AWGN | -12.50 | POLL | 187 | 172 / 13 | 186 / 1 | 117 / 123 | 0.60 / 1.52 |
| ccir-poor | -10.90 | POLL | 356 | 341 / 14 | 350 / 6 | 212 / 218 | 0.53 / 1.54 |
| AWGN | -12.50 | DISCONNECT | 181 | 171 / 10 | 181 / 1 | 111 / 115 | 0.45 / 1.45 |
| ccir-poor | -10.89 | DISCONNECT | 419 | 411 / 8 | 418 / 1 | 228 / 231 | 0.40 / 1.42 |

Removing the tones that disagree with a pin of their symbol before
`mfsk_demod`'s max-log maxima leaves the right decodes nearly unchanged
(they were right already: 2,249 of the 2,254 real failed reads came out as
the frame with the pins in the decoder alone) but makes 69 of the 85 that did
not converge converge: 39 bursts more of 3,200 (+3 %), at about the same
CPU. It matters a little with min-sum, and only through the convergence
rule. Not built: it is a second demapper over the same bins, and the
BICM-ID loop being built in `modem_mfsk.c` has a demapper with priors where
the pins belong (a pin is a prior of infinite weight); there it comes for
free.

### Through the loop (2026-12-03)

Built: `[audio] rx_mfsk_kb_loop` / `MERCURY_MFSK_KB_LOOP=1` (off by
default; nothing unless the instance also has the loop, `rx_mfsk_iterative`,
and known bits). A read that failed the stock decode, the loop and every
hypothesis in the decoder goes round the loop once more under each
hypothesis (`mfsk_kb_after_loop`, `mfsk_known_bits.c`): its bits are priors
of +-500 (`MFSK_ITER_PIN`), which removes the tones that disagree in the
loop's log-MAP demapper, and pins in the sum-product's input; 3 rounds of 25
iterations. A round's frame is taken under the rule above: the decode
converged (`mfsk_iter_converged`), every pinned bit held, the CRC of the
hypothesis's class.

`utils/kb_bench floor`, the loop and known bits on in both receivers, the
switch off and on, the same seeds, 400 bursts a row
(`docs/known-bits-results/floor/loop/`):

| channel | SNR3k | frame | receiver without known bits | known bits, switch off | switch on | added |
|---|---|---|---|---|---|---|
| AWGN | -12.50 | ACCEPT | 99 | 133 | 137 | +4 |
| AWGN | -12.50 | CALL | 94 | 141 | 143 | +2 |
| AWGN | -12.50 | DISCONNECT | 96 | 139 | 142 | +3 |
| AWGN | -12.50 | POLL | 89 | 142 | 145 | +3 |
| AWGN | -12.50 | REQ | 92 | 144 | 145 | +1 |
| AWGN | -12.50 | STATUS | 86 | 143 | 145 | +2 |
| CCIR Poor | -10.9 | ACCEPT | 61 | 208 | 215 | +7 |
| CCIR Poor | -10.9 | CALL | 70 | 230 | 239 | +9 |
| CCIR Poor | -10.9 | DISCONNECT | 72 | 240 | 243 | +3 |
| CCIR Poor | -10.9 | POLL | 67 | 223 | 232 | +9 |
| CCIR Poor | -10.9 | REQ | 69 | 226 | 233 | +7 |
| CCIR Poor | -10.9 | STATUS | 58 | 224 | 233 | +9 |

2,193 -> 2,252 frames of 4,800 bursts (+59, +2.7 % over known bits with
the switch off, 1.2 % of the bursts sent), every row up, none down, no wrong
frame. The bench's own model of the receiver does not know this path: its
59 "bench/receiver disagree" with the switch on are exactly the 59 frames
added (0 with it off). What it adds is the measurement above predicted
(+3 % of frames with the max-log demapper): the right decodes the pins in
the decoder left unconverged.

CPU: only on a read every other decode failed. Over the whole bench run the
difference is inside the run-to-run noise (two rows, twice each: 53.7/52.5 s
off against 53.2/49.7 s on, and 85.8/87.2 against 86.9/90.3 s). In
`test_known_bits_floor` (x86 VM, other work on the machine), bursts faded
over 55 % of their payload took 103-106 ms of the receiver's CPU without it
and 67-68 ms with it, because a burst it recovers is not read again; a
burst whose payload is faded out entirely (every read fails everything,
two hypotheses) 501 ms without and 569 ms with (+14 %). Not measured on a
Pi.

### False accepts

| control | decodes | converged with every pin held | accepted |
|---|---|---|---|
| every other type's hypothesis, and the right type with another session id or callsign, on the failed reads of every row (16,800 bursts) | 54,706 | 13 | 0 |
| another session's frames (STATUS, POLL, REQ sealed with another seed; AWGN -12.5 dB and CCIR Poor -10.9 dB, 2,400 bursts): the station's own hypotheses | 4,014 | 1,917 (the frame itself) | 0 |
| ...every other hypothesis | 10,035 | 5 | 0 |
| reads of nothing: 500 bursts with the payload faded out under a clean preamble and postamble, and 500 noise-only windows (16,500 s), every read under every type's hypothesis | 15,546 (2,591 reads) | 0 | 0 |
| the receiver with known bits, frames delivered that were not the frame sent (19,200 bursts) | - | - | 0 |

Over the 84,301 decodes that could only have produced a wrong frame, none
was accepted: under 3.6e-5 per decode (95 %), and each would still have had
to pass CRC16. 18 of them converged to a codeword holding every pin (the
bench does not record which hypotheses) and the CRC refused all 18, as it refused the 1,917 decodes of another session's
frames that converged to the frame itself: the CRC is the judge, convergence
only narrows what reaches it. In the same 1,000 trials of nothing, the
stock receiver delivered one wrong frame (trial 530, a read of a faded-out
payload passing CRC16 with its decode unconverged, which the stock path
allows); known bits added none.

The floor's data frames: the unit test decodes faded data bursts that
fail every read with the station's hypotheses held, read by read, and the
receiver delivers nothing more and nothing different (12 failed reads, every
verdict and soft bit the same as without); in the two-FSM sessions none of
260 floor data frames matched a hypothesis the station held, on its pinned
bits.

### CPU

Thread CPU on this shared 4-vCPU VM (loaded; compare within this table):

| decode | ms |
|---|---|
| under the hypothesis that fits the frame, down to AWGN -13 dB and CCIR Poor -11.9 dB | 0.35-0.83 |
| ...at CCIR Poor -12.9 dB | 1.40-1.46 |
| under a hypothesis that does not fit | 2.07-2.58 |
| for scale: a 50-iteration min-sum decode that converges nowhere (the stock decode of a failed read; 200 decodes of noise) | 3.9-4.3 |

At most two a failed read; a burst gets 1 to 5 reads. Nothing at all with
the switch off. Bench decodes, not the receiver's: the receiver runs the
same function, under its instance lock, in the decoder worker.

### Sessions

`TestMercuryARQTransfer`, 64 bytes from A (the caller) to B, sock
transport (paced), Watterson engine, `MERCURY_CH_GAIN=0.3`; the in-burst
SNR3k is the simulator's measurement. Both channels lie below the control
mode's reach (`CTL_DEAF_ON_DB`, -7.5 dB): in every one of the 100 sessions
the caller's DATAC16 CALLs went unanswered and it went on to the MFSK
floor, every session that connected did so on a floor (37 on the 1 kHz
one, 60 on the 500 Hz one, 3 did not connect), and the session's control
ran there. 20 seeds off and on per channel, and 10 seeds of a mixed pair
each way. Two ran at a time beside another job on the 4-vCPU VM.

| channel | No | variant | sessions | completed | delivered | connected on 1 kHz / 500 Hz floor | time to complete, median (range) | connect, median | recovered, caller / callee | recovered by type (mode) | in-burst SNR3k | late blocks |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| ccir-poor | -8 | off | 20 | 19 | 19 | 1 / 18 | 243 s (164-304) | 131 s | 0 / 0 | - | -10.3 to -9.0 | 48 |
| ccir-poor | -8 | on | 20 | 19 | 19 | 8 / 11 | 212 s (110-303) | 130 s | 12 / 11 | ACCEPT/100 6, ACCEPT/103 1, CALL/100 6, CALL/23 2, DISCONNECT/100 3, POLL/100 3, STATUS/100 2 | -10.5 to -9.2 | 16 |
| ccir-poor | -8 | onA | 10 | 9 | 9 | 3 / 6 | 231 s (129-272) | 131 s | 3 / 0 | ACCEPT/100 1, DISCONNECT/100 2 | -10.2 to -8.9 | 11 |
| ccir-poor | -8 | onB | 10 | 9 | 9 | 3 / 7 | 243 s (129-252) | 131 s | 0 / 5 | CALL/100 3, CALL/23 1, POLL/100 1 | -10.4 to -9.0 | 54 |
| none | -5.5 | off | 20 | 20 | 20 | 9 / 11 | 234 s (95-246) | 130 s | 0 / 0 | - | -12.6 to -12.0 | 20 |
| none | -5.5 | on | 20 | 20 | 20 | 13 / 7 | 151 s (123-243) | 67 s | 5 / 5 | ACCEPT/100 2, CALL/100 3, DISCONNECT/100 1, POLL/100 2, STATUS/100 2 | -12.5 to -12.0 | 9 |

Paired by seed, the sessions both variants completed (not paired in fact,
handbook pitfall 19: they diverge at the first frame decoded differently):
white noise 20 of 20, on faster in 10, slower in 5, the same in 5, mean
198 s off and 168 s on; CCIR Poor 18, on faster in 10, slower in 4, the
same in 4, mean 243 s and 209 s.

**What changes is where a session connects.** The caller's first MFSK
CALL goes on the 1 kHz floor at 39.5 s; if it or the ACCEPT is lost, the
next goes on the 500 Hz floor at 77 s, and the session connects about
130 s in and runs there, at half the 1 kHz floor's rate. With the switch
on the listener recovers the 1 kHz CALL and the caller its ACCEPT (12 of
the 23 recoveries on CCIR Poor, 5 of the 10 on white noise), and more
sessions connect at 67 s on the 1 kHz floor: 13 of 20 against 9 on white
noise, 8 of 20 against 1 on CCIR Poor. Median time to complete 151 s
against 234 s on white noise, 212 s against 243 s on CCIR Poor. Connect
time by floor did not change (67 s on the 1 kHz floor, 130 s on the 500 Hz
one, either way). Once on a floor, the sessions recover a POLL, STATUS or
DISCONNECT now and then (13 in the 40 sessions with the switch on): at
these levels the stock decode takes most control frames that reach it,
and on the 500 Hz floor, with 3 dB more margin, nearly all.

**Completion did not change**: 20 of 20 both ways on white noise, 19 of 20
both ways on CCIR Poor; the two CCIR failures (off seed 105, on seed 116)
are connect timeouts with no recovery in them, the CALLs not heard in the
harness's three minutes.

**The mixed pair** (switch on one station, the other the stock receiver):
9 of 10 completed either way, mean 208 s (on the caller) and 216 s (on the
callee). The caller recovered ACCEPTs and DISCONNECTs, the callee CALLs and
a POLL. The two failures: a connect timeout with no recovery (onA, seed
102), and a session whose 64 bytes never reached the callee (onB, seed
101): the callee recovered the CALL and the caller's first POLL, each at
the end of a caller's keydown, and then decoded none of the caller's 8
floor data rounds (data frames have no hypotheses), while the stock caller
heard nothing of the callee in 290 s.

**No wrong accept seen.** Each of the 41 recoveries came within 0.3 s of
the end of a keydown of the peer, of the length of the mode it was decoded
on (13.5 s on the 1 kHz floor, 26.6 s the 500 Hz one, 3.7 s DATAC16), and
each CALL, ACCEPT and DISCONNECT recovered matches the peer's log of
sending one then (`check_recoveries.py`). Every completed session
delivered the 64 bytes byte for byte (the harness compares them). The
frames were not compared byte for byte with what the peer sent.

Late audio blocks (the decoders behind the paced audio, pitfall 18) were
counted in the table: 9-54 per arm of 10-20 sessions, each session 5,000
to 20,000 blocks of 20 ms (the VM was shared throughout with another job's
benches).

### Unit tests and sanitizers

| test | what it shows | CPU (plain / TSan / ASan+UBSan) |
|---|---|---|
| `test_known_bits_floor` | the decoder's stop rule is a codeword test (a word right but for one bit held wrong does not converge, parity or information bit); a read's soft bits are the codeword's, positive 0, MSB first, and a pin never stands in for the CRC (a clean burst with a wrong CRC: converged, pins held, refused in either class; taken only seeded, with the seed); the hooks (at most two held, bad ones refused, `kb_hit` clears); **off identical**: 10 floor data bursts (3 faded so that every read fails and the hypotheses are tried) and 5 control bursts the stock decode takes, to a receiver holding the station's hypotheses, one holding none and one without even a tap: the same byte counts call by call, the same frames, the same 22 reads (12 failed) with the same verdicts and soft bits, nothing recovered; **on**: 3 bursts of each type faded over 45 % of the payload (-6 dB elsewhere): stock 0 of 18, recovered 18 of 18 to the frame sent, the recovery named once and seeded as its class; on the 56 failed reads, 310 decodes under every wrong type and the right type of another session or callsign and 88 with the other CRC class: 0 converged with their pins, 0 accepted; 60 s of noise (no read) and 4 bursts with the payload faded out (42 reads, 252 decodes under every hypothesis): 0 | 20-26 s / 48 s (one burst a type) / 90 s |
| `test_car_known_bits` | the floor layouts byte by byte, the floor modes; 20 sessions of the two-FSM simulator held below DATAC16's reach (sim SNR -10 to -12 dB, callsigns of 4 to 10 characters, 0-30 % frame loss): of 606 floor control frames, every one of the 448 whose type the station could form (CALL 29, ACCEPT 17, POLL 146, STATUS 239, DISCONNECT 17; no REQ went on the floor) carries its type's layout on all 98 bytes; no hypothesis of another type and none of 260 floor data frames matched a held one; the DATAC16 checks unchanged | 0.03 s / 1.3 s / 0.2 s |
| `test_mfsk_modem` | the floor's backend unchanged | 31 s / - / 91 s |

`make -C tests test` (before the move into `mfsk_known_bits.c`): exit 0,
every Unity summary 0 failures (950 tests in 69 summaries), 7 min.
`make -C tests SANITIZE_ASAN_UBSAN=1 test` (on a copy of the tree, same
code): exit 0, 0 failures, no sanitizer report, 12 min. After the move the
new tests and `test_mfsk_modem` were run again plain, under TSan and under
ASan+UBSan with the same counts, and a clean `make` of the whole tree
built. On the final tree `make -C tests test` again: exit 0, 950 tests in
69 summaries, 0 failures (7 min 28 s).

### The integration suites

`go test ./...` in `tests/integration` with `MERCURY_BIN` the final
tree's binary (after the move), the switch off and with
`MERCURY_KNOWN_BITS=1`, the two side by side on the loaded VM:

| switch | passed | failed | skipped | time |
|---|---|---|---|---|
| off | 48 | 0 | 8 | 24 min 51 s |
| on (`MERCURY_KNOWN_BITS=1`) | 48 | 0 | 8 | 24 min 59 s |

## Caveats

- Bench on the 1 kHz floor (`MERCURY_MODE_MFSK`) only. The 500 Hz floor
  (`MERCURY_MODE_MFSK_N32`), which many of the sessions ended up on, has the
  same code, frame and layouts but 3 dB more margin; it is covered by the
  sessions and not benched. No carrier offset or clock error was put on
  the bench's channel (the receiver's searches ran, on none).
- The bench pins what the expecting station would pin, on frames whose
  unknown fields are random; a station whose state is wrong only fails
  (the wrong-type and wrong-session controls).
- Known bits act on single reads. The MFSK HARQ combination of copies
  (`mfsk_try_payload`, used where no session seed is set) is not tried
  under the hypotheses.
- The false-accept bound rests on 84,301 decodes; CRC16's own 2^-16 on top
  of it is not measured but follows from the CRC.
- The 25 % points are linear between levels 0.5 or 1 dB apart; on CCIR
  Poor only ACCEPT and POLL were run at all five levels.
- The demapper variant was measured at two points for four types; it is
  the bench's copy of `mfsk_demod` with tones removed, checked identical
  without pins.
- Sessions are not paired (handbook, pitfall 19): the same seed off and on
  diverges at the first frame decoded differently, and which floor a
  session connects on is decided by one CALL. Paced lockstep sessions on a
  shared 4-vCPU VM, two at a time; a few sessions had late audio blocks
  (counted in the table). The ARQ's own frames were not compared byte for
  byte with what the peer sent: each recovery was matched to a keydown of
  the peer ending at that moment, of the right length, and, for CALL,
  ACCEPT and DISCONNECT, to the peer's log of sending that type.
- CPU on a loaded shared VM; no Raspberry Pi.

## Reproducing

```sh
make -C modem/freedv libfreedvdata.a && make -C utils kb_bench
utils/kb_bench floor awgn -12.5 400 5007 accept        # one row
utils/kb_bench floor ccir-poor -15 400 6025 accept     # CCIR Poor, No -15 (about -10.9 dB)
utils/kb_bench floor awgn -12.5 400 7101 poll wrongseed
utils/kb_bench floornoise 1000 7201
KB_DEMAP=1 utils/kb_bench floor awgn -12.5 400 8101 accept
make -C tests test_known_bits_floor test_car_known_bits && tests/test_known_bits_floor && tests/test_car_known_bits
```

`docs/known-bits-results/floor/` holds the scripts that ran every row and
session, their raw output, and `summ_floor.py` / `summ_sessions.py`, which
make the tables above.
