# The fast knock on the real DATAC16 modem: tables

Proposal 36, "Phase 1, the fast rung". Instrument: `utils/fknock_bench.c`.
Every run is in `REPRODUCE.sh`; raw outputs are in `raw/`. Measured
2026-12-14.

## Method

- The knock (0.352 s: the DATAC16 preamble, two modem frames with one
  extended Golay (24,12) word each, a pilot row) is made by the modem's own
  transmit code and read by the real receiver in burst mode, as Mercury
  runs it. The bench reads the receiver's state and symbols after every
  call; nothing in the library is changed.
- SNR is mean signal power over noise power in 3 kHz, white noise unless
  said. Seeds are hashed; seed 1 chose the thresholds, seed 2 made every
  table.
- A gateway tries 512 words (256 payloads under its own hash and under
  CQ). A rule is `c:RHO:HMIN[:uwN]`: accept the best word when its
  correlation over the received energy is at least RHO, the weaker of its
  two halves at least HMIN, and (with `uwN`) the lock's hard decisions are
  more than N errors from DATAC16's unique word on the 22 of its bits that
  fall in a knock.
- Rules of the tables: **loose** `c:0.63:0.52`, **strict** `c:0.68:0.56`,
  each with and without the veto.
- `raw/dmin11/` repeats stages A, D and E with a caller that sends only
  words at least 11 errors from the unique word on those 22 bits
  (`FKNOCK_DMIN=11`).
- Self-checks (`raw/sc1.txt` to `sc3.txt`): 5999 of 6000 knocks back bit
  for bit with no noise and at +30 dB, at 0, +25 and -50 Hz; rms and crest
  factor within 0.02 dB of a real DATAC16 burst; the stored DATAC16
  acquisition table reproduced (30.8 / 60.0 / 82.8 / 97.2 / 99.8 % at -13
  to -9 dB against 32 / 51 / 79 / 98 / 100).

## A. Knocks on white noise

500 knocks a point, 0 Hz, caller's rule on (`raw/dmin11/A_dir.txt`,
`A_cq.txt`). "Lock": the receiver went to trial on the knock's preamble.
Accepted and right, loose rule with the veto at 5 (the veto costs nothing
here: the counts are the same without it):

| SNR | lock | directed, loose | directed, strict | CQ, loose |
|---|---|---|---|---|
| -13 dB | 72 | 18 | 9 | 18 |
| -12 dB | 156 | 66 | 39 | 86 |
| -11 dB | 287 | 213 | 150 | 217 |
| -10 dB | 407 | 364 | 313 | 352 |
| -9 dB | 481 | 468 | 442 | 471 |
| -8 dB | 498 | 492 | 487 | 493 |
| -7 dB | 500 | 498 | 498 | 499 |
| -6 dB | 500 | 500 | 499 | 500 |

- 90 % at about -9.2 dB, 99 % at about -7.8 dB (loose). The strict rule
  costs about 0.4 dB.
- No wrong payload and no wrong kind (directed for CQ) accepted at any
  point, 13 points of 500, four offsets.
- Carrier offset, loose, at -9 dB: 0 Hz 468, +25 Hz 458, +50 Hz 457,
  -50 Hz 456 of 500; at -8 dB 492 to 496.
- The decision is available 138 ms (mean; 144 ms at most) of audio after
  the knock's last sample.
- Without the caller's rule (`raw/A_dir.txt`) the veto at 5 loses about
  1 % of knocks at any SNR (494 of 500 at -7 dB).

**The preamble alone is the floor.** A knock has no postamble, and the
stored acquisition table of DATAC16 counts a lock on the postamble as
well: the preamble alone locks 16.5 / 31.2 / 60.5 / 82.0 / 96.0 % at -13
to -9 dB (`raw/sc3.txt`, 400 frames a point).

**Equal peak.** Crest factors (`raw/sc2.txt`): the knock 6.20 dB, a
DATAC16 burst 6.18 dB, an MFSK pattern 3.15 dB. At equal transmitter peak
every figure here moves 3.0 dB against the MFSK knock's.

## C. False accepts

Per decision: one lock, one gateway hash; 64 hashes drawn for a run.

| what the receiver hears | loose | loose, veto 5 | strict | strict, veto 5 |
|---|---|---|---|---|
| noise, 24 h: 25 locks (1.04 an hour), 1600 decisions | 0 | 0 | 0 | 0 |
| foreign DATAC16 frames, +10 dB, 6.4 M decisions | 4479 (7.0e-4) | 0 (< 4.6e-7) | 419 (6.5e-5) | 0 |
| foreign DATAC16 frames, -6 dB, 6.4 M | 3471 (5.4e-4) | 0 (< 4.6e-7) | 250 (3.9e-5) | 0 |
| foreign DATAC16 frames, -9 dB, 3.07 M | 1264 (4.1e-4) | 25 (8.1e-6) | 120 (3.9e-5) | 2 (6.5e-7) |
| knocks for another gateway, +10 and 0 dB, 1.28 M each | 0 (< 2.3e-6) | 0 | 0 | 0 |
| knocks for another gateway, -6 dB, 1.28 M | 394 (3.1e-4) | 390 | 43 (3.4e-5) | 41 |
| knocks for another gateway, -9 dB, 1.23 M | 672 (5.5e-4) | 669 | 142 (1.2e-4) | 142 |
| the same, hash one bit away, +10 and 0 dB, 0.3 M each | 0 (< 9.9e-6) | 0 | 0 | 0 |
| the same, hash one bit away, -9 dB, 0.29 M | 114 (4.0e-4) | 114 | 45 (1.6e-4) | 45 |

- **The design's arithmetic was wrong.** It gave one foreign frame in
  40,000 taken for a knock; the loose rule takes 7 in 10,000, and the
  worst of 64 gateways 336 of 100,002. A control frame's first two modem
  frames carry 22 bits of its unique word, the same in every frame, and a
  gateway whose words lie near them accepts more (`raw/
  C2_foreign_10_first_rules.txt` lists each gateway's nearest word).
- **The veto is the remedy**: a lock that looks like a control frame is
  one. At -9 dB noise hides the word in a few frames and 25 of 3.07 M
  pass a veto at 5.
- **A veto at 6 is the better setting once the caller keeps its words 11
  errors away** (`raw/C2_foreign_*_veto67.txt`, `raw/dmin11/
  A_dir_veto67.txt`). Foreign frames at -9 dB, 3.07 M decisions: 25 pass
  a veto at 5, 7 at 6, 3 at 7 (none with the strict rule at 6 or 7); at
  -6 dB none at any of them (3.2 M). Knocks accepted of 500 at -10 / -9 /
  -8 dB: 364 / 468 / 492 at 5, 364 / 467 / 492 at 6, 364 / 466 / 491 at
  7.
- The 25 locks on noise in 24 h are the control receiver's own, with or
  without a knock: 17 of them from the postamble detector; sync is
  reported 0.009 % of the time.
- A knock for another gateway is never taken at 0 dB and above; at -6 and
  -9 dB it is taken 3 to 5 times in 10,000 (loose). The caller's check of
  the reply carries the hash it called, so such a reply is not taken.
- Other signals of Mercury (`raw/C4_signals_*.txt`, 300 of each, the first
  rule set, no veto). The control receiver does not lock on an MFSK
  pattern or an MFSK frame at all. It locks on a short control frame's
  middle carrier (PSKC: 132 locks on 300 frames at +10 dB, 4 at -6 dB),
  and the loose rule took 2 of those 8448 decisions for a knock, the
  strict rule none.

## D. Fading

300 trains a cell, 3 knocks a train, 2.0 s apart, one fade process
through the train; caller's rule on, loose rule with the veto at 5
(`raw/dmin11/D_*.txt`). Trains with a right decode within 1 / 2 / 3
knocks, per cent:

| mean SNR | flat, 1 Hz | flat, 0.1 Hz | CCIR Poor | CCIR Good |
|---|---|---|---|---|
| -9 dB | 43 / 69 / 81 | 56 / 69 / 78 | 41 / 60 / 76 | 51 / 63 / 72 |
| -6 dB | 57 / 85 / 94 | 70 / 83 / 92 | 60 / 88 / 96 | 75 / 87 / 94 |
| -3 dB | 75 / 93 / 98 | 85 / 95 / 98 | 79 / 96 / 99 | 85 / 94 / 97 |
| 0 dB | 87 / 98 / 100 | 91 / 99 / 99 | 92 / 100 / 100 | 94 / 99 / 100 |
| +3 dB | 93 / 100 / 100 | 96 / 100 / 100 | 98 / 100 / 100 | 96 / 100 / 100 |
| +6 dB | 92 / 100 / 100 | 99 / 100 / 100 | 99 / 100 / 100 | 97 / 100 / 100 |

Two wrong payloads were accepted in 21,600 faded knocks.

## E. A receiver of today (no change in it)

`raw/E1_legacy_*.txt`, `E3_after_knock_*.txt`, 5000 knocks and 200 frames
a point.

| | random knocks | caller's rule (11 errors or more) |
|---|---|---|
| goes to trial on the knock, +5 dB | 5000 of 5000 | 5000 of 5000 |
| sync reported after the knock's last sample | 248 ms | 248 ms |
| the unique word passes by chance, +5 dB | 319 of 5000 (6.4 %) | 0 of 5000 |
| the same, -6 dB | 274 of 5000 (5.5 %) | 5 of 4999 |
| a DATAC16 frame 0.3 / 0.5 / 1.0 / 1.5 s after a knock, +5 dB, of 200 | 188 / 189 / 188 / 186 | 200 / 200 / 200 / 200 |
| the same, -6 dB | 189 / 187 / 192 / 183 | 200 / 200 / 200 / 200 |

- A receiver of today locks on a knock (and so sends PENDING), finds no
  unique word and is back in search a quarter of a second after the
  knock.
- When the knock's bits pass for the unique word it stays synced for a
  whole frame, 3.0 s, and the control frame that follows is lost: every
  frame lost above is one of those.
- The caller's rule removes it: a knock word 11 errors or more from the
  unique word never passes at +5 dB.

## F. The SNR read from one knock

`raw/F_snr_estimate.txt`, 500 knocks a point, three estimators. The best
(from the pilots and the decided word, by their summed power against the
mean power) reads within 0.3 dB of the truth
from -10 to +4 dB with a spread of 0.8 to 1.4 dB, and low above that:
-0.8 dB at +8 dB, -1.4 at +10, -3.4 at +14, -7.7 at +20. Enough for a
gate at 3 dB; it errs towards caution.

## G. The reply

- The caller's decode of a reply to its own knock (256 words;
  `raw/G_ack.txt`): 473 of 500 at -9 dB, 494 at -8, 499 at -7; none wrong.
- The three-frame reply after a CQ, decoded blind (each Golay block over
  its 4096 words, then the check; `raw/G_blind3.txt`, 1000 a point): 73 %
  at -9 dB, 92 % at -8, 97 % at -7, 99.6 % at -6; none wrong accepted in
  13,000.

## Not measured

- Recordings of real bands; any radio; the transmit side (ALC, a filter
  of 2.4 kHz does not touch a 200 Hz signal, a power amplifier's handling
  of three carriers).
- The real binary on both ends with a scanning host (`utils/
  scan_bench.sh`): what the host does with the PENDING a knock raises.
- The veto and the caller's rule were chosen after the first runs and
  measured on the same seed as the tables (seed 2), not on a third one.
- The reply does not use the caller's rule here: the gateway cannot choose
  its payload freely. With the veto at 5 the caller loses about 1 % of
  replies; a gateway that picks, among its spare bits, a word far from the
  unique word would lose none (not measured).
