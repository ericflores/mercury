# Finding the other signal and cutting it out: the receiver's band-stop

Issue #30, phase 1; specification `docs/improvements/30-spectrum-sharing.md`.
Measured 2026-11-14 on the bench, in unit tests and in two-station sessions
over a simulated channel. Nothing here has been on the air.

## Question

A narrow keyed signal that is not ours (RTTY, FT8, a beacon) inside the
passband of a wide mode stops the stock receiver even when it is much
weaker than Mercury (`docs/improvements/TRANSMIT-SIDE-RESEARCH.md`, section
4.2). With the occupied stretch taken out of the audio before the decoder,
with its place **given by hand**, DATAC1 at +5 dB delivered 36 to 40 of 40.
Can the receiver find the stretch by itself, from the audio it hears,
without cutting anything when no such signal is there?

## Answer

**Yes, for the case the specification names; the detector costs nothing
when there is nothing to find.** DATAC1 at +5 dB, an RTTY-like signal
10 dB over the burst: stock 0 of 40 (nothing acquired), the detector and
the cut 37 of 40 (the hand-placed cut 38), 39 of 40 with the alternative
estimate, recycled prefix and weights on top. The acceptance line of the
specification (at least 90 %) holds. With no foreign signal the detector
never engaged on anything tried (a clean bench, fading, Mercury's own
bursts of every mode, a session), and the columns with and without it are
equal in every cell.

| | stock | detector + cut (`bd`) | hand-placed cut (`bs`) |
|---|---|---|---|
| DATAC1 +5 dB, RTTY-like on 1500 Hz, +10 dB over the burst | 0 | **37** | 38 |
| same, +20 dB | 0 | 0 (**38** with 09 + 19 + weights) | 6 (36 in the research note) |
| RTTY-like on 2100 Hz, +20 dB | 0 | 0 (**40** with 09 + 19 + weights) | 0 |
| FT8-like on 1500 Hz, +20 dB | 0 | **40** | 40 |
| QAM16C2 +14 dB, RTTY-like +10 dB (per 30) | 0 | **28** | 30 |
| DATAC17 +8 dB, RTTY-like +10 dB (per 30) | 0 | **30** | 30 |
| DATAC1 CCIR Poor, 7.9 dB, RTTY-like on 2100 Hz, +10 dB | 0 | **23** (**32** with 09 + 19 + weights) | |

- **It is 40 dB or more of cut where the signal is and nothing elsewhere**:
  57 dB down at the centre of the stretch, 0.00 dB of change 150 Hz outside
  the margins (unit test).
- **A signal that is there from the first sample is engaged after 4.7 s of
  audio**, and released 11.8 s after it stops. One that appears while the
  receiver is already listening takes longer (the statistic is a lower quartile
  over 10 s of audio: see the caveats).
- **In a session** (two stations, 2 KB, SNR +15 dB, an RTTY-like signal 10 dB
  over the signal on 2100 Hz) the stock receiver connected and then never
  delivered a byte in 12 minutes (twice); with `MERCURY_BANDSTOP=1` the 2 KB
  arrived in 110 s (both seeds), on DATAC17.
- It is not free: while a stretch is engaged the link pays for the carriers
  it takes (bench, no foreign signal: about 2.7 dB at the cliff for a 412 Hz
  hole, `TRANSMIT-SIDE-RESEARCH.md`). It is off by default, and it is in
  `MERCURY_RX_ALL`.

## What changed

- `modem/rx_bandstop.{c,h}`: a pure module (no globals, no clock; its FFT is
  the notch's, now exported as `rx_notch_fft`). `rx_bandstop_analyse()` is the
  detector, `rx_bandstop_filter()` the cut, `rx_bandstop_active()` the engaged
  stretches.
  - A Hann-windowed 1024-point spectrum every 64 ms, its power in 38 bands of
    62.5 Hz over 312.5-2687.5 Hz; a ring of the last 160 accepted spectra
    (10 s) per band, evaluated every 8 (0.5 s), from the 32nd on.
  - **Spectra that arrive while a narrow Mercury mode is in sync are not
    counted** (`own_narrow`, set by the modem).
  - **Detection:** for each window of 4 adjacent bands, the strongest band's
    power per spectrum; its lower quartile over the ring; the reference is
    the lower quartile of that over the windows; a window 10 dB over it is a
    candidate. **Localisation:** inside the run of candidate windows, the
    bands whose upper quartile stands 10 dB over the reference of the upper
    quartiles, grown outwards over bands that stay on (a one-band dip is
    bridged); 1 to 8 bands is a stretch, wider is refused. **What is cut** is
    the bands within 20 dB of the stretch's strongest band.
  - A stretch engages after 6 consecutive evaluations (3 s of audio), is
    released after 20 without it (10 s), is followed when it moves by a band
    or two (wider at once, narrower after 6 evaluations of agreement). Two
    stretches at most, 800 Hz (a third of 300-2700 Hz) of cut at most, overlapping
    or adjacent ones merged.
  - **Filter:** 401 taps, Hamming-windowed sinc, delta minus band-pass, over the
    stretch plus 62.5 Hz each side (exploiting the symmetry; 25 ms of delay).
    With nothing engaged the audio is copied bit for bit and without delay. It
    changes between none, one filter and another only in a call that allows it.
- `modem/modem.c`: in `rx_thread()` after the notch and the blanker and before
  the tee, behind `MERCURY_BANDSTOP=1` / `[audio] rx_bandstop`. The detector
  sees the captured audio; **only the payload plane of DATAC1, DATAC17 or
  QAM16C2 is given the cut audio**; control, the call listeners, the monitors
  and the pattern detector hear the audio as captured. The filter may switch
  only while the payload decoder has no sync (`rx_worker_t.synced`). Log:
  `band-stop: 1938-2250 Hz` / `band-stop: none`.
- `utils/rx_bench` token `bd`; `utils/rx_replay` token `bd` (ungated: see
  caveats); `utils/watterson_test --fsk`; `MERCURY_CH_FSK` for the session
  harness.
- Tests: `tests/modem/test_rx_bandstop.c` (17). They are in `make -C tests test`.

### Where the first design had to change

The specification's detector (a lower quartile per band, the median of the
bands as the reference, every band over 10 dB cut) failed its own unit tests,
and the bench pointed at one more change. In order:

1. **A keyed 2-FSK signal is in one tone band or the other**, so each band is on
   about half the time and the lower quartile of a band is noise. An FT8-like
   signal on 1200 Hz was found after 10.3 s and in one band of the two; an
   RTTY-like one on 2100 Hz came out as two stretches (tones in bands 27 and
   29, nothing in 28). Hence the window of 4 bands for detection, with the
   bands one by one only for localisation.
2. **The median reference was not robust to a wide signal.** The 16-band MFSK
   floor (with skirts, about half of the 38 bands) put the median inside itself;
   its bands crossed the threshold on and off, and in 2 of 8 seeds of a two-minute
   back-to-back train (gate off) engaged a 7-band stretch. With the lower
   quartile as the reference, 0 of 16 seeds.
3. **A first evaluation after 16 spectra** let the first burst of a stream fill
   the ring: a DATAC16 burst train at 10 % duty and an MFSK N16 train engaged
   at 3.7 s. 32 spectra; none engaged in 16 seeds.
4. **The cut was too wide at +20 dB.** The skirts of an RTTY-like signal 20 dB
   over the burst reach 8 bands at the 10 dB threshold and the 625 Hz cut cost
   more than the skirt (1500 Hz, 20 trials with 09 + 19 + weights: 2 delivered
   against 18). Cutting only the bands within 20 dB of the strongest: 18 at 15
   and 20 dB, 16 at 25 dB, 2 at 30 dB. 20 dB was taken.

## Method

- **Bench** (`utils/rx_bench`, token `bd`): one burst per trial, normalised to
  a peak of 4000, noise and the FSK interferer added once, and that buffer
  decoded by every variant; the interferer's level is relative to the burst's
  **total** power. The detector first hears 10 s of the trial's noise and
  interferer (the interferer continued backwards with continuous phase, with
  its own generator so nothing else moves) with `own_narrow` false, then
  the trial buffer is cut with the switch allowed at the start, after the notch
  and the blanker as in mercury. Cells are acquired/delivered. One seed, 30 to
  100 trials.
- **Unit tests**: every signal is generated in the test from a seeded
  generator; `RX_BANDSTOP_TEST_SEED=n` runs another realisation of everything
  (seeds 0 to 20 pass, 17 tests each).
- **Sessions**: `MERCURY_TEST_TRANSPORT=sock` (paced), Watterson engine, 2 KB
  random payload, `MERCURY_CH_NO=-40` with `MERCURY_CH_GAIN=0.3` (the setting of
  `docs/INTEGRATION-AB-FINDINGS.md` that gives SNR +20 dB at -45): the harness
  measured 14.4 and 15.4 dB in the bursts, `MERCURY_CH_FSK=2100,-10` (RTTY-like,
  peak -10 dBFS: the received signal measured at -23.4 dBFS rms, the signal
  10.4 dB over it), seeds 1 and 2 (the same session each time on this
  noiseless-fade channel: the noise differs, the protocol path did not), with
  `MERCURY_TEST_LOGDIR` and `MERCURY_TEST_RX_DUMP`.

## Results

### Bench: the real detector against the hand-placed cut

DATAC1 at +5 dB white noise, RTTY-like (45.45 baud, 170 Hz shift) unless said,
per 40 (acquired/delivered); `bd` is the detector and the cut; "09 + 19 +
weights" is `t4f3+cp4+nw`:

| signal | stock | weights (`nw`) | hand-placed (`bs`) | detector (`bd`) | `bd` + 09 + 19 + weights | detector engaged, mean stretch |
|---|---|---|---|---|---|---|
| 1500 Hz, +10 dB | 0/0 | 0/0 | 40/38 | 40/37 | 40/39 | 40 of 40, 1375-1634 Hz |
| 1500 Hz, +20 dB | 0/0 | 0/0 | 40/6 | 40/0 | 40/38 | 40 of 40, 1375-1655 Hz |
| 2100 Hz, +20 dB | 0/0 | 0/0 | 40/0 | 40/0 | 40/40 | 40 of 40, 1938-2250 Hz |
| FT8-like on 1500 Hz, +20 dB | 0/0 | 0/0 | 40/40 | 40/40 | | 40 of 40, 1438-1562 Hz |

QAM16C2 at +14 dB, RTTY-like on 1500 Hz +10 dB, per 30: stock 0/0, weights
0/0, `bs` 30/30, `bd` 30/28 (30 of 30 engaged, 1375-1652 Hz).

DATAC17 at +8 dB, the same, per 30: stock 0/0, weights 0/0, `bs` 30/30, `bd`
30/30, `bd` + 09 + 19 + weights 30/30 (1375-1679 Hz).

DATAC1 on CCIR Poor (2 ms, 1 Hz), RTTY-like on 2100 Hz +10 dB over the burst,
per 40 (the first row 7.9 dB, the second 3.9 dB achieved SNR3k):

| No | stock | 09 + 19 + weights | `bd` | `bd` + 09 + 19 + weights |
|---|---|---|---|---|
| -38 | 0/0 | 0/0 | 40/23 | 40/32 |
| -34 | 0/0 | 0/0 | 38/1 | 38/4 |

- The detector's cut equals the hand-placed one where the signal is moderate
  (+10 dB: 37 and 38 of 40; the mean stretch 1375-1634 Hz is 259 Hz, with its
  margins 384 Hz, against the 412 Hz of the `bs` probe). **At +20 dB over the
  burst the cut alone does not deliver (0 of 40 on 1500 Hz and on 2100 Hz; the
  hand-placed probe 6 and 0); with the alternative estimate, recycled prefix and
  weights on top it does (38 and 40 of 40).**
- **QAM16C2 loses two frames of 30** to the detector against the hand-placed
  cut (28 against 30), with a mean stretch of 1375-1652 Hz (277 Hz).
- On CCIR Poor the detector brings DATAC1 from 0 to 23 of 40 (32 with the other
  switches) at 7.9 dB, and little at 3.9 dB, where the channel alone is near its
  cliff (no foreign signal, stock: 58 of 60 at 7.8 dB, 41 at 3.8 dB, 7 at 1.8 dB).
  The detector had engaged in all 40 trials of both rows.

### Neutrality: no foreign signal

The two columns are equal in every cell (`bd` has nothing to engage; the
filter copies the audio bit for bit):

| channel, per | stock | `bd` |
|---|---|---|
| DATAC1 white noise +0.5 / +1.0 / +1.5 dB (100) | 0 / 78 / 100 | 0 / 78 / 100 |
| DATAC1 CCIR Poor No -38 / -36 / -34 / -32 (60) | 58 / 56 / 41 / 7 | 58 / 56 / 41 / 7 |
| DATAC1 disturbed NVIS No -40 / -38 / -36 (60) | 10 / 9 / 6 | 10 / 9 / 6 |

In the unit tests the detector never engaged (and the filter never changed a
sample) on: 120 s of white noise; 120 s trains of DATAC1, DATAC17 and
QAM16C2 at SNR3k +20 and +5 dB; DATAC16 at 10 % duty with the gate off; the
MFSK floor with the gate off; DATAC3, DATAC4, DATAC15, DATAC16 and MFSK N16
and N32 with the gate on; DATAC1 through CCIR Good, disturbed NVIS and CCIR
Poor at +20 and +12 dB; DATAC1 with a static 3 ms and a static 7 ms echo. With
the gate **off**, DATAC4, DATAC15, DATAC16 and MFSK N32 trains back to back
with 100 ms between bursts **do** engage it (printed, not asserted): the gate
is what keeps them out.

### In a session

Two stations, the Watterson engine, 2 KB random, SNR3k about +15 dB (14.4 and
15.4 dB in the bursts), an RTTY-like signal on 2100 Hz peak -10 dBFS (10.4 dB
over the received signal's power). Wall time is real time (the paced transport
runs at 1x). Seeds 1 and 2:

| | seed | result | wall time | `band-stop:` lines (A, B) | `rx decode path` lines | data carried by |
|---|---|---|---|---|---|---|
| stock | 1 | **FAIL**: connected after 7.7 s, no byte in 12 min | 728 s | 0, 0 | 0, 0 | nothing decoded (the recording holds 17 DATAC1 and 21 DATAC17 frames that `bd` decodes) |
| stock | 2 | **FAIL**, the same | 728 s | 0, 0 | 0, 0 | the same (17 and 22 frames) |
| `MERCURY_BANDSTOP=1` | 1 | PASS, 2074 bytes | 110 s | 1, 1 (`1938-2250 Hz` at +18 s) | 0, 0 | DATAC17 |
| `MERCURY_BANDSTOP=1` | 2 | PASS | 110 s | 1, 1 | 0, 0 | DATAC17 |
| `MERCURY_RX_ALL=1` | 1 | PASS | 110 s | 3, 5 | 0, 0 | DATAC17 |
| `MERCURY_RX_ALL=1` | 2 | PASS | 111 s | 3, 5 | 0, 0 | DATAC17 |

The "data carried by" column is from `utils/rx_replay FILE stock,bd arq SEED` on
station B's recording (the audio its decoders were handed): in the stock
sessions the recording decodes 0 data frames with `stock` and 38-39 more with
`bd` (DATAC1 17, DATAC17 21-22); in the others DATAC17 3-4 frames. The
`rx decode path` lines are 0 everywhere: the other attempts were not needed,
and the notch (in the RX_ALL runs, 16 to 31 changes a station) found the
signal's tones when one of them stayed for a second. On a link with no foreign
signal (same channel, no `MERCURY_CH_FSK`): stock 34 s (seed 1; 26 s in an earlier identical run) and 25 s (seed 2),
`MERCURY_BANDSTOP=1` 34 s and 26 s, `MERCURY_RX_ALL=1` 35 s (seed 1); no `band-stop:`
line in any (sessions are not paired: pitfall 19).

### Integration suite

The whole suite (`make integration-test`, 25 minutes allowed), once each:
`MERCURY_BANDSTOP=1`: **ok**, 643 s; with the switch off, as CI runs it: **ok**, 651 s;
`MERCURY_RX_ALL=1` (the band-stop included): **ok**, 625 s. The sanitizer build of
the unit test (`make -C tests SANITIZE_ASAN_UBSAN=1 test_rx_bandstop`) passes, and
`make -C tests test` as a whole.

### False accepts

The detector adds no decode attempt, but the columns with the other receiver
switches behind it were run through the two controls (RTTY-like on 1500 Hz, +10 dB
over where a burst at +5 dB would be): noise only, 300 trials, stock, `bd` and
`bd` + 09 + 19 + weights: **0 frames, 0 acquired** in each; the wrong-session control
(the receivers expect a seeded CRC, the bursts carry a plain one), 100 trials at +5 dB,
the same three: **0 delivered** (acquired 0, 100 and 100: the detector lets the
frame be acquired, the CRC refuses it).

### Cost

`rx_bandstop_analyse()`: 0.047 s of CPU per minute of audio on an x86
development machine at `-O2` (0.08 % of a core); `rx_bandstop_filter()` with a
stretch engaged 0.093 s per minute (0.15 %), and with nothing engaged 0.5 ms per
minute (a copy). Not measured on a Raspberry Pi.

## Caveats

- **Bench and simulated sessions only; no air.** One seed in the bench, 30 to 100
  trials; two sessions per row and they are the same session.
- **How soon it is found depends on how it arrives.** The statistic is a lower
  quartile over 10 s of audio. A signal that was there when the receiver started
  to listen is engaged after 4.7 s; a signal that was there before the 10 s ring
  filled with its own audio takes about 11 s to get over the lower quartile
  (unit test, an RTTY-like signal 10 dB over a DATAC1 train from the first sample:
  engaged at 11.3 s with the train at 30 % duty, 4.7 s back to back) and, after it
  stops, 11.8 s to be released. A keyed signal that comes and goes within seconds
  is not followed. In the sessions above the stretch engaged 18 s after the
  station started, 6 s after CONNECTED.
- **The bench pre-roll is noise and the interferer only.** On the air the ring also
  holds the peer's bursts; the unit tests with bursts show the same engagement
  (RTTY-like 10 dB over a DATAC1 train at 30 % duty and back to back), the bench
  columns above do not have them.
- **A weak foreign signal is not found**: a window must stand 10 dB over the
  reference level of the other windows. The RTTY-like signal at 0 dB over the noise
  in its own 400 Hz (the unit test) was not engaged; the lowest level that was is
  +10 dB there, and the weights (`MERCURY_NOISE_WEIGHT`) are the answer for what
  is below it. Not measured between the two.
- **The cut costs link margin while engaged**: a stretch of 4 bands with its
  margins is 6 of the 27 bands of DATAC1. Where the signal is weak and
  narrow, the hole may do more harm than the signal: the 10 dB threshold and
  the 20 dB rule are what limit it; neither was tuned beyond the sweeps above.
- **A stretch wider than 8 bands, 500 Hz, is refused, by design**: a voice signal
  or a wide digital mode is left alone and costs the frame as before. How strong
  an RTTY-like signal can get before its skirts pass 8 bands was not measured
  (the hand-placed probe of the research note delivers nothing at +30 dB over the
  burst; `bd` was not run there).
- **Narrow Mercury modes are kept out by the gate, not by the statistics.** The gate is
  the worker's sync as of its last decode step: a burst of DATAC3, DATAC4 or the
  control mode that the decoder never acquires (a weak peer's poll) is not gated, and
  a train of such bursts with no gap engages the detector (printed by the tests for
  DATAC4, DATAC15, DATAC16 and MFSK N32). The lower quartile keeps ordinary traffic
  out (DATAC16 at 10 % duty never engaged), and a cut costs little when the wide
  mode is not in use, but a long back-to-back train of weak narrow bursts has not
  been tried on the air.
- **`rx_replay`'s `bd` is not the live thing**: the recording has no sync
  flags, so its detector is ungated and the cut audio goes to every decoder,
  control included (the two lost DATAC16 frames in the first replay). Live, only
  the wide payload plane gets the cut audio.
- **The filter switches only between bursts.** An engagement that comes in the
  middle of a burst applies to the next; a release likewise. The audio moves by
  200 samples (25 ms) at each switch (a repeat or a skip, no transient), and by
  the same when the payload mode becomes wide.
- The edges of an engaged stretch can move by a band when the signal's skirts
  fluctuate (in the RX_ALL session 1938-2250 Hz to 1938-2312 Hz and back in 11 s).
- False accepts: none in the two controls above (300 and 100 trials).

## MERCURY_RX_ALL

`MERCURY_BANDSTOP` is part of `MERCURY_RX_ALL=1` / `[audio] rx_improvements`,
like the notch: the whole integration suite passed with the switch on, and the
sessions above with `MERCURY_RX_ALL=1` are as good as with the switch alone. A
feature's own environment variable still decides for that feature
(`MERCURY_BANDSTOP=0` switches it off under RX_ALL).

## Reproducing

```sh
make -C modem/freedv libfreedvdata.a && make -C utils rx_bench rx_replay watterson_test && make
cd utils
./rx_bench DATAC1 40 5 5 1 awgn stock,nw,bs,bd,bd+t4f3+cp4+nw 0 -99 0 0 1500 10
./rx_bench DATAC1 40 5 5 1 awgn stock,nw,bs,bd,bd+t4f3+cp4+nw 0 -99 0 0 1500 20
./rx_bench DATAC1 40 5 5 1 awgn stock,nw,bs,bd,bd+t4f3+cp4+nw 0 -99 0 0 2100 20
RX_BENCH_FSK_BAUD=6.25 RX_BENCH_FSK_SHIFT=44 ./rx_bench DATAC1 40 5 5 1 awgn stock,nw,bs,bd 0 -99 0 0 1500 20
./rx_bench QAM16C2 30 14 14 1 awgn stock,nw,bs,bd 0 -99 0 0 1500 10
./rx_bench DATAC17 30 8 8 1 awgn stock,nw,bs,bd,bd+t4f3+cp4+nw 0 -99 0 0 1500 10
./rx_bench DATAC1 40 -38 -34 4 ccir-poor stock,bd,t4f3+cp4+nw,bd+t4f3+cp4+nw 0 -99 0 0 2100 10
# neutrality
./rx_bench DATAC1 100 0.5 1.5 0.5 awgn stock,bd
./rx_bench DATAC1 60 -38 -32 2 ccir-poor stock,bd
./rx_bench DATAC1 60 -40 -36 2 itur-mdv stock,bd
# the raw outputs of these are in docs/bandstop-results/
make -C ../tests test_rx_bandstop && ../tests/test_rx_bandstop   # RX_BANDSTOP_TEST_SEED=n for another realisation
# a session
cd ../tests/integration
E="MERCURY_CH_ENGINE=watterson MERCURY_TEST_TRANSPORT=sock MERCURY_TEST_PAYLOAD_RANDOM=1 MERCURY_TEST_SEED=1"
env $E MERCURY_CH_NO=-40 MERCURY_CH_GAIN=0.3 MERCURY_CH_FSK=2100,-10 MERCURY_TEST_PAYLOAD_KB=2 \
    MERCURY_BANDSTOP=1 MERCURY_TEST_LOGDIR=/tmp/on MERCURY_TEST_RX_DUMP=1 \
    go test -count=1 -run '^TestMercuryARQTransfer$' -v ./...
grep 'band-stop:' /tmp/on/*.timing.log
seed=$(grep -ho 'session CRC seed 0x[0-9a-f]*' /tmp/on/B.timing.log | head -1 | sed 's/.*0x//')
../../utils/rx_replay /tmp/on/B.rx.s16 stock,bd arq $seed
```
