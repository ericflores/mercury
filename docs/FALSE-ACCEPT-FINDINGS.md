# How often the recovery of failed control frames accepts a frame nobody sent

Known bits (proposal 38) and the decode chain (`docs/OSD-CHAIN-FINDINGS.md`)
decode a failed DATAC16 control frame again, several times, and the CRC16 is
the only judge. Upstream asked for the cost of that to be measured before
either goes into a pull request (2026-12-04, `docs/improvements/
UPSTREAM-PRS-PLAN.md`): wrong frames per failed-frame attempt on noise and on
another session's frames, with every recovery switch on, over at least 10^6
attempts, bounded below 10^-5; the number of CRC tests per failed frame; and
whether the DISCONNECT guess should stay.

This is the first, local part (2026-12-04, x86-64, about 186,000 attempts in
all). The 10^6 run is `utils/amd_false_accept.sh`, on the owner's desktop.

## Answer

**As built, the chain does not meet the bound, and no CRC16 scheme that
offers every candidate could.** It makes **13.3 CRC tests per failed frame**
when nothing real is underneath, and each is a 2^-16 chance: 2.0e-4 predicted,
**2.5e-4 measured on noise** (9 wrong frames in 35,999 failed frames; 95 %:
1.1e-4 to 4.7e-4). Over every population and both settings of the OSD gate:
21 wrong frames in 135,088 failed frames where 24.8 are predicted from
1,624,802 CRC tests. The rate is the number of tests times 2^-16 and nothing
else. About half of the wrong frames came out under a hypothesis, so they
look exactly like the frame the ARQ expected.

**A margin rule brings it down by a factor of about 270 for a fifth of the
recoveries.** Offer the CRC only the first word of the OSD list, and only
when the second word is further from the soft bits by at least 0.008 of the
sum of their magnitudes. With a frame underneath, the right codeword stands
out from the next one; on noise the first two words are almost equally far.
CRC tests per failed noise frame: 13.3 -> **0.049** (684 in 14,000 frames),
which predicts **7.5e-7 wrong frames per failed frame**; frames of this
session recovered: 3,523 -> 2,848 of 4,698 failed (81 % kept). On real
bursts through the real receiver (4 rows of 300, AWGN -13 dB and CCIR Poor
at No -16): delivered 245 -> 226, and of what the chain adds over known
bits alone, 82 % kept; the CRC tests of the controls fell from 5,904 to 67
(wrong hypotheses) and from 6,288 to 13 (soft bits with random signs).

The rule is in the chain as an option, **off by default**
(`decode_chain_cfg_t.osd_min_margin`, `decode_chain_set_osd_margin()`,
`freedv_set_osd_margin()`, `KB_OSD_MARGIN` in the bench). It has no modem
switch yet: the 10^6 run decides whether it becomes part of `rx_osd` itself.

Two things put the bound in proportion. The stock decoder tests the CRC
once or twice on whatever reaches it: 1.5e-5 to 3e-5 per frame of garbage,
above 10^-5 before any recovery (2 stock wrong frames in these 186,000
trials). And on the air, noise alone does not reach the decoder: 2,000
noise-only windows gave the receiver no packet (`kb_bench chainnoise`), so
the attempts counted here are per failed frame at the decoder's input, not
per hour of listening.

## Method

`utils/kb_bench fa POP TRIALS SEED [nodisc]` makes the 640 soft bits of a
DATAC16 frame itself, with no receiver in front, so that 10^6 attempts take
hours and not weeks (a burst through the receiver costs 0.14 s and three in
four never reach the decoder). For each attempt a receiving station is drawn
(callsigns, session id, CRC seed) in the state that expects one of the six
control frames, with that state's hypotheses (`arq_kb_predict`) and CRC
rule. What arrives is one of:

| population | soft bits |
|---|---|
| `noise` | no codeword: Gaussian, mean magnitude drawn in 1.5..6 (failed packets of the real receiver show 3..6, `KB_DUMP`) |
| `other` | a real control frame of another session (other callsigns, id, seed; all six types), BPSK over AWGN at Eb/N0 -4..+2 dB, either side of the cliff |
| `clean` | another session's seeded frame (STATUS, REQ, POLL) at 8 dB: only its CRC is wrong |
| `own` | the frame the state expects, of this session, at -4..+2 dB: what the recovery is for |

The stock decode runs first (sum-product, then the CRC rule); a frame it
accepts is not a failed frame. Each failed frame then gets what `modem.c`
gives it with `rx_known_bits` and `rx_osd` on (`known_bits_try`): every
hypothesis through the chain, then the chain with nothing known in both CRC
classes. A frame accepted that is not the frame sent is wrong: every accept
on noise, and any accept of bytes that differ. Another station's plain frame
(CALL, ACCEPT, DISCONNECT) recovered as sent counts as right: the stock
decoder delivers those too and the ARQ sorts them by session and callsign.
Each wrong frame is printed with its source. The CRC function also records,
for every word offered, its soft distance from the input, and the tool
records the margin of every OSD run: the `HIST` lines, from which a
threshold can be chosen without another run.

## Results (local, 2026-12-04)

The chain as built, all hypotheses:

| population | failed frames | CRC tests | per frame | wrong | wrong per failed frame | tests x 2^-16 |
|---|---|---|---|---|---|---|
| noise | 35,999 | 480,699 | 13.35 | 9 | 2.5e-4 | 2.0e-4 |
| other | 21,671 | 282,230 | 13.02 | 2 | 0.9e-4 | 2.0e-4 |
| clean | 24,000 | 320,124 | 13.34 | 1 | 0.4e-4 | 2.0e-4 |
| own | 6,715 | 27,855 | 4.15 | 0 | 0 (5,064 recovered right) | 0.6e-4 |
| all | 88,385 | 1,110,908 | | 12 | 1.4e-4 | 17.0 predicted |

With the OSD gate (`KB_OSD_GATE=1`): noise 9.4 tests a frame, 2 wrong in
24,000; other 2 in 10,703; clean 5 in 12,000. The gate takes a third of
the OSD runs on noise and changes the order of magnitude of nothing.

Without the DISCONNECT hypothesis (`nodisc`, 2,000 frames a row): 1.00
hypothesis a frame instead of 1.67 and 10.6 CRC tests instead of 13.3.
Leaving it out removes a fifth of the exposure and, more to the point, the
worst wrong frame: 3 of the 21 wrong frames above came out as the session's
DISCONNECT.

The margin, from the histograms of 6,000 trials a population (seed 5; noise
tests include both CRC classes of the nothing-known attempt):

| margin at least | CRC tests per failed noise frame | predicted wrong per failed frame | own-session recoveries kept |
|---|---|---|---|
| none (as built) | 13.4 | 2.0e-4 | 3,523 (100 %) |
| 0.004 | 0.49 | 7.4e-6 | 90 % |
| 0.006 | 0.17 | 2.6e-6 | 86 % |
| **0.008** | 0.056 | 8.6e-7 | 81 % |
| 0.012 | 0.005 | 7.4e-8 | 69 % |

Run with the rule at 0.008 on other seeds: noise 0.049 tests a frame (684
in 14,000 failed frames, no wrong frame, where 0.01 is predicted); own
2,848 recovered of 4,698 failed; other 0.46 and clean 2.07 tests a frame,
nearly all of them the other station's real codeword, which its CRC refuses
every time. Of the recoveries the rule keeps, 1,637 of 2,848 are the
sum-product's own word, which the rule does not touch: a sum-product word
that is a codeword holding its pins did not occur once in 48,000 decodes of
noise.

Real bursts, `kb_bench chain`, 300 a row, the same seeds with and without
`KB_OSD_MARGIN=0.008`:

| row | stock | known bits alone | chain | chain with the margin rule |
|---|---|---|---|---|
| AWGN -13 dB, ACCEPT | 18 | 51 | 72 | 68 |
| AWGN -13 dB, STATUS | 14 | 43 | 56 | 55 |
| CCIR Poor No -16, ACCEPT | 14 | 33 | 65 | 59 |
| CCIR Poor No -16, POLL | 10 | 21 | 52 | 44 |

Controls on the failed packets of those rows, CRC tests without -> with:
wrong hypotheses 5,904 -> 67; random signs 6,288 -> 13 with no hypothesis
and 6,288 -> 23 with the right one. No wrong frame either way, which at
these counts says nothing.

## Caveats

- The populations are synthetic soft bits with the scaling of an ideal
  BPSK/AWGN demodulator. The receiver's own soft bits (its noise estimate,
  fading) are covered only by the four burst rows above, 300 bursts each.
- 0.008 was read off one sample and checked on other seeds here; it is a
  fraction of the sum of magnitudes, so it does not depend on the soft
  bits' scale, but fading has only the two CCIR rows.
- With the rule the predicted rate is below what these counts can show.
  Only the 10^6 run counts it.
- The MFSK floor's known bits take only a converged codeword that holds
  its pins (no OSD list); its rows are in the same run, not here.
- The other optional attempts of the OFDM receiver (`MERCURY_RX_ALL`) are
  not in this measurement: `fa` has no receiver in front.

## Reproducing, and the 10^6 run

```sh
make -C modem/freedv libfreedvdata.a -j8 && make -C utils kb_bench
utils/kb_bench fa noise 12000 11                 # one row, about 2.5 min
KB_OSD_MARGIN=0.008 utils/kb_bench fa own 6000 5
KB_OSD_MARGIN=0.008 utils/kb_bench chain ccir-poor -16 300 2016 accept
make -C tests test_decode_chain && tests/test_decode_chain   # test_osd_margin
```

On an x86-64 Linux desktop, every processor by default:

```sh
curl -sL https://raw.githubusercontent.com/ericflores/mercury/claude/mercury-adaptive-modem-o5hsi7/utils/amd_false_accept.sh -o amd_false_accept.sh && bash amd_false_accept.sh
```

It runs `utils/false_accept_run.sh`: eleven rows of 10^6 failed frames
(`SUM` lines: CRC tests per frame, wrong frames, the 95 % interval, the
summed histograms), the burst rows with and without the rule at 5,000
bursts each, and the floor; about 35 core-hours, and the result is uploaded
to the `bench-results` branch.
