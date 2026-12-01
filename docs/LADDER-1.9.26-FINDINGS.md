# The receiver switches and the audio filters on the rungs 1.9.26 added

Measured 2026-12-01 on this branch after the merge of upstream 1.9.26, with
`utils/rx_bench`, `tests/test_rx_filters_ladder`, 44 sessions of the
integration harness and the integration suite. Raw output:
`docs/ladder-1.9.26-results/`. It completes
`docs/REMEASURE-1.9.26-FINDINGS.md`, which covered DATAC17 and QAM16C2.

## Question

1.9.26 added seven rungs this programme had never measured: DATAN1, QAM16N1
and QAM16N2 (BW500: 9 carriers), DATAC17W and QAM16C2W (BW2750: 44
carriers), PSK3 (three differential-QPSK carriers at 900, 1500 and 2100 Hz)
and the 2 kHz MFSK. The five OFDM ones share the 2.0 geometry: a 4 ms cyclic
prefix and a pilot row in eight.

1. Do the receiver switches (09 the estimate over more pilots, 19 the
   recycled prefix, 26 the tracked profile) gain on the five OFDM rungs?
2. Do the notch, the blanker and the band-stop leave all seven alone?
3. Does a station with every receiver switch on work against an unmodified
   one, in both directions? (Rule 2 of the handbook; never run as a session
   until now.)
4. Would a longer cyclic prefix give the NVIS preset back to the rungs that
   now have 4 ms?

## Answer

**1. Yes on white noise, 1.0 to 2.0 dB; less on CCIR Poor; and the 7 ms NVIS
preset stops all five, as it stops DATAC17 and QAM16C2.**

White noise, the level at which half the frames are delivered (60 trials a
point, 0.5 dB steps, interpolated between the two points that bracket it):

| rung | stock | 09 + 19 | gain |
|---|---|---|---|
| DATAN1 | −2.2 dB | −3.5 dB | 1.3 dB |
| QAM16N1 | +1.9 dB | +0.9 dB | 1.0 dB |
| QAM16N2 | +4.8 dB | +3.3 dB | 1.5 dB |
| DATAC17W | +4.25 dB | +2.25 dB | 2.0 dB |
| QAM16C2W | +10.4 dB | +8.7 dB | 1.7 dB |

CCIR Poor (2 ms, 1 Hz), frames delivered per 40 at the level where the two
differ most; at every other level they are within four frames of each other:

| rung | SNR3k | stock | 09 + 19 |
|---|---|---|---|
| DATAN1 | +2.4 dB | 19 | 22 |
| QAM16N1 | +3.6 dB | 1 | 5 |
| QAM16N2 | +6.6 dB | 2 | 4 |
| DATAC17W | +5.6 dB | 2 | **14** |
| QAM16C2W | +14.5 dB | 18 | 23 |

The narrow 16-QAM rungs have a floor on CCIR Poor that no switch moves:
QAM16N2 delivers 32 of 40 at +21.6 dB and 20 at +12.6 dB, QAM16N1 37 and 34.

NVIS preset (7 ms, 1 Hz), frames delivered per 40, every burst acquired, at
three noise levels (SNR3k measured in the bursts: +20.4 to +21.7, +14.4 to
+15.6 and +11.4 to +12.6 dB, by rung):

| rung | highest: stock | with 26 | middle: stock | with 26 | lowest: stock | with 26 |
|---|---|---|---|---|---|---|
| DATAN1 | **0** | 11 | 0 | 10 | 1 | 13 |
| QAM16N1 | 0 | 2 | 0 | 1 | 1 | 3 |
| QAM16N2 | 0 | 0 | 0 | 0 | 0 | 0 |
| DATAC17W | 1 | 14 | 0 | 10 | 0 | 5 |
| QAM16C2W | 0 | 0 | 0 | 0 | 0 | 0 |

So on such a channel a session gets nothing from any rung 1.9.26 added or
moved; what is left are the rungs that kept the 6 ms prefix (DATAC1 and
below, not measured again here). This is not new with the 4 ms prefix: with
6 ms the stock receiver delivered 2 of 40 DATAC17 frames on this preset
(`docs/PROFILE-TRACKING-FINDINGS.md`). What changed is how much proposal 26
recovers: 40 of 40 then, the figures above now. Proposal 26 brings back an eighth to a
third of the QPSK frames and none of the 16-QAM ones. 09 + 19 without 26
change nothing here (the same counts as stock).

**2. The notch and the blanker leave all seven alone. The band-stop
detector did not: PSK3 reached it ungated. Fixed in this branch.**

- Notch: 40 s of back-to-back bursts of each, no engagement, audio bit for
  bit.
- Blanker, thresholds 6 and 8: under 0.01 % of burst samples blanked, no
  suspension, at full scale and 30 dB down.
- Band-stop detector, 60 s of back-to-back bursts at SNR3k +20 and +5 dB:
  the two wide rungs never engage it ungated (as DATAC1, DATAC17 and
  QAM16C2). The narrow OFDM rungs and the MFSK geometries are kept out
  while their decoder is in sync, as before; ungated, MFSK_N32 engages it
  at both levels, MFSK_N16, DATAN1 and QAM16N2 at +5 dB, and the 2 kHz
  MFSK, the floor and QAM16N1 never.
- **PSK3.** Its backend never reports sync (`modem/modem_psk.c`: a frame is
  found only once it has ended), so the modem's gate, which is the sync,
  never closed for it. Ungated, PSK3 engages the detector at 4.7 s on its
  900 Hz carrier (750–1062 Hz at +20 dB, 812–1000 Hz at +5 dB). PSK3 itself
  was never cut (only the wide rungs are given the filtered audio); what was
  at risk is the first seconds of DATAC1 or DATAC17 after the ladder climbs
  with a stretch still engaged. `modem/modem.c` now holds the detector still
  while the payload decoder is bound to PSK3.

  **Not reproduced in a session.** Three sessions with `MERCURY_BANDSTOP=1`
  on the binary from before the change (white noise at −1.6 and −2.4 dB in
  the bursts, 1 KB; CCIR Flutter at +12 dB, 2 KB) logged no `band-stop:`
  line: PSK3 carried no frame in the first, three in the second and two in
  the third, and the ladder moved on. The defect is shown by the unit test
  only, which needs PSK3 on at least three quarters of the receive time for
  5 s.

  After the change: the second of those sessions again, 116 s against 120 s,
  the same rungs (three PSK3 frames, eight DATAC3), no `band-stop:` line;
  and the integration suite with `MERCURY_RX_ALL=1`: **ok**, 1504 s, 76
  tests passed, none failed (1483 s before the change).

**3. Yes: 40 sessions of 40 completed, in the four combinations.**

`TestMercuryARQTransfer`, 4 KB of random payload from A to B, the sock
transport and the Watterson engine. "Stock" is upstream's binary
(`afa1822`), "ours" this branch with `MERCURY_RX_ALL=1`. Seconds for the
whole session, one column per seed:

| channel, SNR3k in the bursts | stock → stock | stock → ours | ours → stock | ours → ours |
|---|---|---|---|---|
| white noise, +12 dB | 49, 49 | 49, 49 | 49, 49 | 49, 49 |
| white noise, +6 dB | 70, 70, 70 | 70, 70, 71 | 71, 71, 70 | 70, 70, 70 |
| CCIR Poor, +19 dB | 59, 70 | 49, 69 | 49, 123 | 74, 69 |
| CCIR Poor, +9 dB | 81, 70, 70 | 81, 70, 71 | 94, 70, 70 | 81, 71, 71 |

Every session delivered the payload intact and no `band-stop:` line was
logged. On white noise and on CCIR Poor at +9 dB all four combinations ran
on the same rungs (QAM16C2 at +12 dB, DATAC17 at +6 and +9 dB). On CCIR
Poor at +19 dB with seed 2 the two sessions whose receiver was stock stayed
on DATAC17 (70 and 123 s) and the two whose receiver was ours reached
QAM16C2 (69 s both); with seed 1 all four reached it. One seed: noted, not
claimed. **No difference in time that two or three seeds can show**, and
none was expected: the ladder's thresholds (`ARQ_SNR_MIN_*`, untouched) put
each rung about 2 dB above the stock receiver's cliff, so on a channel this
steady both receivers deliver almost every frame. What the switches buy in a session is margin, which these runs do
not measure; the earlier ones on the disturbed channels do
(`docs/INTEGRATION-AB-FINDINGS.md`, on the 1.9.23 geometry).

**4. Not by itself; together with proposal 26, yes, from 7 ms.**

DATAC17 on the NVIS preset (paths 7 ms apart, 1 Hz) with the prefix changed
on both ends (`RX_BENCH_TCP_MS`, bench only) and everything else as 1.9.26
has it. Frames delivered per 40, every burst acquired, at SNR3k +16.3,
+12.3 and +8.3 dB:

| prefix | burst | stock | with proposal 26 |
|---|---|---|---|
| 4 ms (1.9.26) | 5.44 s | 1, 0, 0 | 18, 12, 1 |
| 6 ms (1.9.23) | 5.98 s | 2, 0, 1 | 36, 30, 11 |
| 7 ms | 6.26 s | 3, 1, 1 | **39, 38, 25** |
| 8 ms | 6.53 s | 10, 7, 0 | 40, 37, 31 |
| 10 ms | 7.07 s | 21, 17, 9 | 39, 39, 25 |

The stock receiver stays poor whatever the prefix: at 10 ms, with bursts
30 % longer, it delivers about half at the two higher levels. What fails
there is not only the overlap between symbols (the research note, section
3.2: its channel estimate averages neighbouring carriers, and with paths
7 ms apart the channel turns by 2.75 radians from one carrier to the next).
Proposal 26 needs the prefix too: with 4 ms it recovers under half, with
7 ms nearly everything at +12 dB and above, for bursts 15 % longer than
1.9.26's. 09 + 19 on top of 26 change no count.

The other six rungs that have the 4 ms prefix, the same way (stock and
proposal 26 only; per 40 at three levels 4 dB apart, the highest +16.5 dB
for the QPSK rungs and +22 dB for the 16-QAM ones), stock / with 26:

| rung | 4 ms | 6 ms | 7 ms | 8 ms | 10 ms |
|---|---|---|---|---|---|
| DATAC17W | 0, 0, 0 / 11, 6, 1 | 6, 3, 0 / 36, 27, 9 | 9, 4, 1 / **38, 37, 22** | 13, 12, 8 / 38, 37, 22 | 16, 11, 8 / 36, 31, 21 |
| DATAN1 | 0, 0, 0 / 10, 13, 6 | 15, 6, 7 / 30, 26, 23 | 14, 8, 10 / **31, 32, 28** | 11, 12, 10 / 29, 29, 30 | 22, 20, 21 / 36, 30, 33 |
| QAM16C2 | 0, 0, 0 / 0, 0, 0 | 0, 0, 0 / 1, 1, 1 | 5, 2, 0 / 13, 11, 5 | 6, 8, 2 / **20, 19, 10** | 12, 7, 6 / 19, 16, 9 |
| QAM16C2W | 0, 0, 0 / 0, 0, 0 | 0, 0, 0 / 1, 1, 0 | 3, 2, 1 / 12, 9, 6 | 7, 10, 5 / **21, 17, 8** | 12, 6, 2 / 20, 14, 4 |
| QAM16N1 | 0, 1, 0 / 2, 4, 2 | 2, 2, 1 / 13, 17, 14 | 15, 15, 15 / **23, 22, 24** | 10, 15, 13 / 16, 24, 19 | 7, 12, 10 / 15, 19, 16 |
| QAM16N2 | 0, 0, 0 / 0, 0, 0 | 0, 0, 0 / 3, 2, 3 | 7, 6, 5 / **11, 12, 10** | 10, 5, 3 / 13, 10, 6 | 5, 4, 4 / 9, 7, 6 |

The QPSK rungs behave as DATAC17: 7 ms with proposal 26 gives most of the
frames back (DATAC17W 38 and 37 of 40, DATAN1 about 30). **The 16-QAM rungs
do not come back**: at their best prefix, with proposal 26 and 22 dB of
SNR, half the frames or fewer. On this channel the prefix is one of two
things 16-QAM lacks; the counts do not rise with SNR, so noise is not the
other. A session there belongs on a QPSK rung whatever the prefix.

So the prefix upstream shortened for speed is worth having back on such a
channel, but only with a receiver that follows the delay profile, and only
there: on the channels upstream measured (white noise, CCIR Moderate and
Poor) the 4 ms prefix lost nothing. That is the case for a prefix chosen
per session from the measured profile (proposal 29), now in both
directions.

## Seen on the way

- With no impulses on the channel the blanker (threshold 8, under
  `MERCURY_RX_ALL`) still reported blanking in these sessions: up to 0.10 %
  of the samples of a 10 s window on white noise at +12 dB and on CCIR Poor
  at +9 dB (means 0.06 and 0.04 %), 0.03 % at most at +6 dB. Its unit tests
  allow 0.01 % of a burst. The sessions took the same time with it, but
  which samples it takes there has not been looked at.

- On CCIR Flutter (0.5 ms, 10 Hz) at +12 dB in the bursts, the stock ladder
  carried 2 KB in 615 s: 26 frames on the MFSK floor, 2 on PSK3, 1 on the
  2 kHz MFSK. Nothing of this programme is involved; noted because it is
  the channel PSK3 was added for.
- The TSan unit job of CI was being cancelled at its 30-minute limit on a
  slow runner (three commits of this branch), with every test passing up to
  the cancellation. The time goes to single-threaded DSP tests, upstream's
  `test_ofdm_acq` (10 minutes on that runner) and this programme's receiver
  tests (17 more). The limit is 60 minutes in this branch; no test was
  removed or shortened. A change upstream would have to accept or replace.

## Caveats

- One seed; 40 trials a point on the faded channels, so differences of two
  or three frames there are noise. The NVIS preset is one two-path channel.
- The white-noise thresholds are interpolated between points 0.5 dB apart.
  QAM16N1's curve is shallow (57 of 60 at +4.0 dB for both receivers).
- Proposal 26 on nine carriers runs at its lower limit; nothing was tuned
  for these rungs.
- The filters were measured against Mercury's signals alone; what they do
  for these rungs against a carrier, impulses or a foreign signal was not
  (it was for DATAC17 and QAM16C2).
- No session on BW500 or BW2750 with the switches on beyond the integration
  suite.
- The prefix tables are one seed, 40 trials a point, one channel, with each
  mode's timing-estimator thresholds as tuned for 4 ms; differences of four
  or five frames between neighbouring prefixes are inside the noise.
- The mixed sessions are two or three seeds a cell on two steady channels,
  4 KB each: they show that the versions interoperate, not what the switches
  are worth. The binary called "ours" was built from the working tree of
  `8ad4244` before that commit was made and is stamped `21457c20`.

## Reproducing

```sh
make -C modem/freedv libfreedvdata.a && make -C utils rx_bench
cd utils
V=stock,t4f3+cp4,t4f3+cp4+pt
for m in DATAN1 QAM16N1 QAM16N2 DATAC17W QAM16C2W; do
  ./rx_bench $m 20 -4 16 2 awgn $V
  ./rx_bench $m 40 -50 -26 3 ccir-poor $V
  ./rx_bench $m 40 -50 -26 3 itur-mdv $V
done
./rx_bench DATAN1 60 -3.5 -0.5 0.5 awgn stock,t4f3+cp4
./rx_bench QAM16N1 60 0 4 0.5 awgn stock,t4f3+cp4
./rx_bench QAM16N2 60 3 6.5 0.5 awgn stock,t4f3+cp4
./rx_bench DATAC17W 60 1 6 0.5 awgn stock,t4f3+cp4
./rx_bench QAM16C2W 60 7.5 12.5 0.5 awgn stock,t4f3+cp4
for ms in 4 6 7 8 10; do
  RX_BENCH_TCP_MS=$ms ./rx_bench DATAC17 40 -46 -38 4 itur-mdv stock,pt,t4f3+cp4+pt
  for m in DATAC17W DATAN1; do RX_BENCH_TCP_MS=$ms ./rx_bench $m 40 -46 -38 4 itur-mdv stock,pt; done
  for m in QAM16C2 QAM16C2W; do RX_BENCH_TCP_MS=$ms ./rx_bench $m 40 -52 -44 4 itur-mdv stock,pt; done
  for m in QAM16N1 QAM16N2; do RX_BENCH_TCP_MS=$ms ./rx_bench $m 40 -50 -42 4 itur-mdv stock,pt; done
done
make -C ../tests test_rx_filters_ladder && ../tests/test_rx_filters_ladder
# the sessions
cd ../tests/integration
E="MERCURY_CH_ENGINE=watterson MERCURY_TEST_TRANSPORT=sock MERCURY_TEST_PAYLOAD_RANDOM=1 MERCURY_TEST_SEED=1 MERCURY_TEST_VERBOSE=1"
env $E MERCURY_CH_NO=-17 MERCURY_CH_GAIN=0.3 MERCURY_TEST_PAYLOAD_KB=1 MERCURY_BANDSTOP=1 \
    MERCURY_TEST_LOGDIR=/tmp/psk go test -count=1 -run '^TestMercuryARQTransfer$' -v ./...
grep -h 'band-stop:\|Decoded frame mode=110' /tmp/psk/*.timing.log
# mixed versions: STOCK is a build of upstream mercuryv2, OURS this branch
for a in $STOCK $OURS; do for b in $STOCK $OURS; do
  env $E MERCURY_RX_ALL=1 MERCURY_CH_NO=-30 MERCURY_CH_FADING=ccir-poor MERCURY_CH_GAIN=0.3 \
      MERCURY_TEST_PAYLOAD_KB=4 MERCURY_TEST_BIN_A=$a MERCURY_TEST_BIN_B=$b \
      go test -count=1 -run '^TestMercuryARQTransfer$' -v ./...
done; done   # white noise: MERCURY_CH_NO=-33 (+12 dB) and -27 (+6 dB), no MERCURY_CH_FADING; -40 for Poor at +19 dB
```
