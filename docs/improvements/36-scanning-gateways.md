# 36 — Calling a gateway that scans (issue #36)

**Kind:** phase 1 a new call element (a station that ignores it still
understands the caller); phase 2 station and host side, no modem wire
change. **Depends on:** 00-bench; upstream's `PENDING` on a heard call
(1.9.25).
**Switch:** `[arq] call_knock` (the caller), `[arq] knock_pending` (the
gateway), `[arq] hop_plan`, all default off.

## Goal

A caller reaches a gateway that scans several frequencies at the first
try, with less airtime than today, and gateways spread over their
frequencies instead of crowding one. Two ideas of the fork's owner: a call
that is much shorter and repeated, so that a receiver that hops can tell in
a second that somebody wants to connect; and hops that both ends can
compute, randomised per gateway.

## Facts

- Upstream issue 527: RMS Trimode listens 4 s per frequency with 0.5 s
  deaf; Mercury's first CALL is 3.74 s, "picked for weak paths, not for
  scanning gateways"; calls are missed unless they fit one dwell. A
  scanning host sends LISTEN OFF then LISTEN ON at each hop and Mercury
  drops a half-heard CALL on purpose. From 1.9.25 Mercury reports
  `PENDING` as soon as it starts to hear a call (upstream PR 619).
  Upstream: a short call frame for scanning gateways "is on the table".
- Since 1.9.24 a caller waits 24 s after a repeated CALL (37.5 s at
  500 Hz; upstream PR 536).
- Mercury has a detector for short tone patterns (`mfsk_pattern_tx`,
  `mfsk_pattern_detect`; tests `test_pattern_ack_detection` and in
  `tests/modem/test_mfsk_modem.c`), used for the pattern ACK.
- The principle is that of ALE scanning calls (MIL-STD-188-141): the
  caller repeats a short recognisable signal for as long as the scan cycle,
  the receiver stops when it recognises it.
- **Estimate, not measured.** Detecting a known pattern with few false
  alarms needs an energy of about 13 dB over the noise density; at −14 dB
  SNR in 3 kHz that is roughly half a second of signal, with a few dB lost
  to non-coherent detection. Phase 0 replaces this sentence with a curve.
- Synchronised hops do not connect sooner (the wait for the gateway to
  come round is the same); they cut the caller's airtime from one scan
  cycle to one dwell, and let the whole dwell carry a long, robust call:
  3.5 s against 0.5 s is 8.5 dB of energy (arithmetic, not measured).
- Time on HF without the Internet: WWV and WWVH on 2.5, 5, 10, 15 and
  20 MHz, CHU on 3.33, 7.85 and 14.67 MHz (second ticks, a minute marker,
  a time code; from memory, to be checked before the decoder is written).
  A PC clock drifts about a second a day.

## Design

### Phase 0: how short can a knock be

A bench tool that puts the existing pattern, and patterns of 0.25, 0.5 and
1 s built the same way, in noise and through the Watterson presets, and
counts detections against SNR and false alarms per hour of noise, of
Mercury's own traffic and of foreign signals (the bench's FSK and carrier
interferers). The answer wanted: the shortest knock that is found nine
times in ten at the MFSK floor's threshold with fewer than one false alarm
an hour.

### Phase 0, measured (2026-12-03)

Raw output in `docs/connection-audit-results/scan/` and `knock/`; the
reasoning in `CONNECTION-AUDIT-AND-PLAN.md`, section 4.2.

- **The problem is geometry.** `utils/scan_bench.sh` (real binaries, a
  host that scans, a channel stayed on 4, 8 or 15 s, 0.5 s deaf, +5 and
  −9 dB, 8 calls a cell): with 2 channels 6 or 7 of 8 calls connect
  within 30 s; with 4 channels 4 of 8, at every stay and both levels. The
  connects come from CALLs 1 to 3.
  Without the 27 s CALLs (`call_mfsk500 = false`) the count is the same.
- **The existing 0.64 s pattern is short enough.** Through the streaming
  window (`utils/pattern_probe wcurve 200`): 91 % at −13 dB, 99 % at
  −12 dB, 100 % from −11 dB, the same 25 Hz off tune. On white noise it
  is about as sensitive as a DATAC16 CALL, not more; upstream measured it
  about 3 dB worse on fast fading. Its gain is time. Shorter patterns were
  not built: one every 1.8 s already falls inside every stay of 3 s or
  more.
- **False detections:** 3 in 24 h of white noise; none on Mercury's own
  modes. Real bands: not measured; needs recordings.
- **The gateway side exists.** `arrival_hold` (`datalink_arq/arq.c`)
  reports PENDING when a CALL decoder locks, repeats it while the lock
  lasts, and cancels 2 s after a lock that was not a CALL for this
  station. A knock needs the same hold with its own, shorter, limit.
- **A knock for one gateway exists too:** the hail pattern with a
  4-symbol suffix that hashes a callsign (`mfsk_set_hail_target`,
  `modem/mfsk/mfsk.h`); no live path sends it.
- **Arithmetic for phase 1:** a knock every 1.8 s for one scan cycle,
  then the CALL: 16 to 25 s to a connect against 4 channels of 4 s,
  whatever the moment of the call.

### Phase 1 as designed (owner, 2026-12-12)

Replaces the plan of 2026-12-03 below (a knock every 1.8 s for one scan
cycle, then the CALL). Every choice has its measurement in the next
section.

**The knock** has the shape of the directed hail that exists
(`mfsk_set_hail_target`, `modem/mfsk/mfsk.h`, `MFSK_HAIL_SUFFIX_LEN` 4):
20 symbols of 40 ms, 0.80 s.

| symbols | content |
|---|---|
| 1 to 16 | the HAIL pattern (0.64 s) |
| 17 to 19 | the gateway's hash, 3 symbols (15 bits) |
| 20 | the caller's temporary ID, 1 symbol (5 bits) |

- **The gateway's hash** is FNV-1a of its callsign, cut to 15 bits. All
  three tones zero (`000`) means CQ: any gateway that is free. A gateway
  whose hash comes out `000` hashes its callsign with a fixed salt, a rule
  every caller applies, not a random pick. Two gateways within hearing
  share a hash about 0.6 % of the time (arithmetic, 20 gateways).
- **The caller's ID** is drawn at random, after the caller has listened
  5 s on the frequency, from the IDs it did not hear; it is the same in
  every knock of a train. IDs two or more tones apart are better:
  neighbouring tones are confused under a half-bin frequency error.
- **The gateway does not read its hash blind**: it checks that the three
  symbols carry the tones it expects, as known symbols. Only the ID is
  read blind.

**The gateway detects in two stages.** The detector that exists scores the
20 symbols against one threshold (12 of 20), and 16 of the 20 are the
shared pattern, so the suffix addresses nobody (`docs/MFSK-PORT.md`,
"Directed patterns"; reproduced below).

1. *Hold.* Score the 16 pattern symbols only, and decide after the first
   12 (0.49 s into the knock). Tell the host `PENDING`, as `arrival_hold`
   does for a half-heard CALL.
2. *Is it for me.* Check the three hash symbols against its own hash (and
   `000`), read the ID, combining the evidence of k consecutive knocks
   (same hash, same ID). A mismatch sends `CANCELPENDING`. The gateway
   answers only after this stage. The ID is read at the frequency shift
   found on the 16 pattern symbols.

**The reply** (0.80 s) is a pattern of 16 symbols followed by 4: the
gateway's three hash symbols and the caller's ID. The caller checks four
known symbols (its ID, and the hash of the gateway it called); after a CQ
it reads the three hash symbols blind. The reply uses **its own tone
list**, not the global ACK pattern: that one is the reply to a DISCONNECT,
and a station waiting for it with no session key takes any burst that
matches its 16 symbols without looking at the suffix
(`send_disconnect_reply` in `datalink_arq/arq_fsm.c`, `pat_want` in
`modem/modem.c`). The list is to be chosen as `mfsk_session_patterns`
chooses (at most 3 of 16 symbols in common with the ACK, BREAK, HAIL and
NAV lists, at any alignment and shift up to 4 bins). Not designed yet.

**The caller** (`call_knock`) knocks, listens, and knocks again:

- Period 0.8 s plus a gap of **1.4 s plus a random 0 to 0.3 s**. The gap's
  budget: a round trip of at most 0.2 s even across an ocean (arithmetic:
  20,000 km is 67 ms each way), the gateway's decision, PTT and audio
  latency 0.2 to 0.4 s (assumed), the reply 0.8 s, a margin of 0.1 s. The
  caller listens before every knock, so that a late reply is not keyed
  over.
- A series covers one scan cycle: n knocks with n >= cycle / 2.35 s + 1
  (10 by default: four channels of 4 s, or five; 14 for eight of 4 s).
  A random pause of 0.8 to 1.4 s between series, at most three series
  (about 65 s). The caller stops at a reply that carries its ID and sends
  its CALL; after the third series it sends today's CALL.
- The duty cycle inside a series is 0.8 / 2.2 = 36 %.
- The knock carries no callsign; the CALL does. A caller that gives up
  sends one identification frame.

**The host** sees what it sees today: `PENDING` and `CANCELPENDING`.

### Phase 1, measured (2026-12-12)

**Where.** Detection and false-hold figures come from a knock bench built
on the project's own MFSK front end (carrier phasor, 63-tap low-pass,
guard removal, FFT with half-bin shifts), whose best scores equalled
`utils/pattern_probe`'s in 100 of 100 trials; thresholds were set on
calibration noise and the figures taken on other seeds. **That bench and
its raw outputs are not in the repository**: they were scratch work, and
the container that held them was lost. The figures are those its author
reported; the wrong-suffix table was repeated here (300 trials, a new
seed) and agrees. Step 1 below puts the bench in the repository. The
schedule figures come from `utils/knock_sched.py`, in the repository
(results: `docs/connection-audit-results/knock/sched_results.txt`). White
noise unless said; SNR in 3 kHz.

**The detector that exists does not address.** A wrong suffix accepted by
the standard detector (count of matched symbols of 20):

| SNR | threshold 12 | threshold 16 | threshold 18 |
|---|---|---|---|
| -12 dB | 63 % (70 % repeated; upstream 73 %) | 1 % | 0 |
| -11 dB | 94 % (95 %) | 10 % | 0 |
| -10 dB | 100 % (100 %; upstream 100 %) | 37 % | 0 |

Only 18 of 20 separates, at a cost of about 2 dB for the right suffix.

**A knock shorter than the pattern costs 3 to 4 dB.** Two shorter knocks
were measured, with the known tones 15, 6 (and 26) chosen to match as few
symbols as possible of every existing sequence at any shift up to 2 bins,
the ID symbol sent twice:

| knock | length | detected 50 / 90 / 99 % | false per hour, 48 h |
|---|---|---|---|
| the 16-symbol ACK pattern | 0.64 s | -14.4 / -13.1 / -12.1 dB | 0.125 (6 events, <= 0.27) |
| 8 symbols (3 known + ID, twice) | 0.32 s | -11.8 / -10.3 / -9.2 dB | 0 events (<= 0.077) |
| 6 symbols (2 known + ID, twice) | 0.24 s | -11.0 / -9.2 / -8.0 dB | 0.23 (<= 0.41) |

The 6-symbol knock needs both ID readings to agree: without that its false
alarms cannot go below 7 an hour. Repeating the ID inside a knock is worth
2.4 dB in noise and nothing against fading (0.12 s apart). A shorter knock
was not chosen.

**Stage 1, hold** (decision after 12 symbols; threshold set on 24 h of
noise, evaluated on 48 h of other noise):

- Detected 50 / 90 / 99 %: -14.6 / -13.1 / -12.1 dB, the 16-symbol
  pattern's curve in 0.49 s instead of 0.65 s. At -12 dB: 99.6 %
  (98.7 % with +25 Hz, 99.3 % with +-50 Hz).
- False holds: 5 in 48 h, 0.10 an hour (upper 95 % bound 0.24). The
  threshold for about 1 an hour gave 0.90 an hour (bound 1.21), 90 % at
  -13.5 dB. Deciding after all 16 symbols gains 1 dB at a higher false
  rate.
- Fading, at least one of 3 knocks held at -12 / -9 / -6 dB mean: flat
  Rayleigh 1 Hz 0.91 / 0.98 / 1.00; CCIR Poor 0.91 / 1.00 / 1.00. One knock
  alone at -12 dB: 56 to 57 %.
- No false hold on Mercury's ACK, BREAK and NAV bursts, on 12 h of random
  32-tone MFSK, or on a carrier and 45.45 Bd FSK at +6 and +20 dB (half an
  hour each). At the looser thresholds (10 and 36 an hour), clean DATAC1
  and DATAC17 bursts set stage 1 off three to four times as often as noise
  does: a threshold set on noise is not enough on a band with traffic.
- Decision times: 0.49 s (12 symbols), 0.65 s (16), 0.83 s (20). With a
  listening window of 3.0 s and a period of 2.5 s, the decision on 12
  symbols always completes; on 16, 94 %; on 20, 87 %.

**Stage 2, the hash.** The right hash accepted 90 % of the time while every
wrong hash (one symbol different, one tone off, random, CQ against
directed) stays under 1 % (point estimates, about 2 % upper bound a cell):

| knocks combined | rule "sum" | rule "min" |
|---|---|---|
| 1 | -9.2 dB | -9.2 dB |
| 2 | -10.8 dB | -11.1 dB |
| 3 | -11.6 dB | -12.2 dB |

With +25 Hz of error, one knock cannot get wrong hashes under 1 % at any
threshold (the neighbouring tone is the loudest 1 % of the time). Under
fading only the "min" rule passes 90 %, and not at -12 or -9 dB mean. So
a weak link needs two or three knocks (5 to 7 s) to be confirmed, with the
hold of stage 1 already in place. The thresholds were chosen on the records
they are reported on.

**The ID symbol** (argmax of the energy over k knocks, read at the shift
found on the pattern): 90 % at -9.5 dB with one knock, -11.7 dB with two,
-12.8 dB with three. Edge tones (0, 1, 30, 31) lose nothing against mid-band
tones; +-50 Hz is inside the front end's range. The shift must come from
the pattern: chosen from the ID symbol's own energy, the ID is read right
only 10 to 15 % of the time.

**The reply.** The caller with its ID and the hash it called (4 known
symbols): 50 / 90 / 99 % at -11.0 / -8.9 / -7.3 dB (-9.8 / -7.7 / -5.9
with +25 Hz). After a CQ, the three hash symbols read blind: 90 % at
-8.9 dB. Below about -9 dB, one reply in 100 from another caller is taken
as the caller's own when only the ID is checked; with +25 Hz, neighbouring
IDs are accepted 1.3 % of the time at -9 dB. The threshold on the reply
pattern's own tone list is assumed equal to the hail's, not measured.

**A false hold costs** lost scan time = rate x hold / (3600 + rate x
hold), with the rate in false holds an hour and the hold in seconds:

| false holds an hour | hold 2 s | hold 3 s | hold 60 s |
|---|---|---|---|
| 0.10 | 0.006 % | 0.008 % | 0.17 % |
| 0.90 | 0.05 % | 0.07 % | 1.5 % |
| 10 | 0.55 % | 0.83 % | 14.3 % |
| 36 | 1.96 % | 2.91 % | 37.5 % |

A prompt `CANCELPENDING` keeps the loss negligible. A host that holds a
minute on each `PENDING` (what the scan bench assumes for BPQ32) needs the
rate to stay near 0.1 an hour.

**Where the knock falls** (`utils/knock_sched.py`: geometry only, perfect
detection when a whole knock lies in the listening window, 20,000 trials a
cell; the window is the stay minus the 0.5 s deaf start; the margin for
`PENDING` to reach the host before the window closes is **assumed** 0.3 s;
schedule as designed above, hold at the end of the knock):

| channels x stay | series 1 | 2 series | 3 series | mean time to the reply |
|---|---|---|---|---|
| 2 x 4 s | 100 % | 100 % | 100 % | 4.8 s |
| 4 x 4 s | 99.7 % | 100 % | 100 % | 8.8 s |
| 6 x 4 s | 97.5 % | 99.6 % | 100 % | 13.3 s |
| 4 x 3 s | 69 % | 92.5 % | 99.0 % | 17.0 s |
| 6 x 3 s | 70 % | 90 % | 96 % | 19.6 s |
| 4 x 2 s | 47 % | 73 % | 87 % | 27.6 s |
| any x 1.5 s | 0 % | 0 % | 0 % | not covered |

- Deciding 0.5 s into the knock instead of at its end (stage 1 on 12
  symbols): 4 x 3 s goes from 69 % to 82 % in the first series, and the
  mean time from 17.0 s to 12.9 s.
- The margin matters most: 4 x 3 s, hold at the end, 82 % with a margin of
  0, 69 % with 0.3 s, 61 % with 0.5 s.
- A gap of 2 s plus a random 0 to 0.5 s costs coverage: 4 x 4 s falls from
  99.7 % to 93.6 %, the mean time rises from 8.8 s to 13.5 s.
- The series must cover the cycle: with eight channels of 4 s, 10 knocks
  give 73 % in the first series, 14 give 99 %.
- The pause between series hardly matters once the gap is random (three
  series, 4 x 3 s: 99.0 % with 0.8 to 1.4 s, 98.4 % with 0.5 to 2 s, 97.0 %
  with none).
- A 0.8 s knock cannot fit a stay of 1.5 s or less.

**Not known.** How fast RMS Trimode and BPQ32 hold after `PENDING`, and
for how long (the margin above); detection on real band recordings; fading
other than +25 Hz and three levels; the stage-2 alignment of a gateway that
does not know the cadence (the bench searched +-40 ms for the first knock
and +-0.3 s for the next); the reply's tone list in noise.

### Phase 1, steps

1. Commit the knock bench (`utils/knock_bench.c`, its calibration and
   evaluation scripts) with its raw outputs under
   `docs/connection-audit-results/knock/`, so that every figure above can
   be repeated.
2. Recordings of busy bands: false holds at the chosen threshold, and a
   threshold set on traffic, not on noise.
3. The reply's tone list, and its detection in noise.
4. `call_knock` and `knock_pending` behind switches, off by default, with a
   test that the off path is unchanged.
5. `scan_bench.sh` with both binaries: four channels of 4 s and of 3 s.
6. A CQ knock needs a CALL without a named callee, and the gateway's
   callsign in its ACCEPT: a wire change, so the specification
   (`docs/CAROUSEL-SPEC.md`) and the TLA+ models (`specs/`: knock, reply,
   hold, cancel) change in the same commit.
7. Trials with the operators of gateways behind RMS Trimode and BPQ32.

### Phase 1 as planned on 2026-12-03 (superseded)

1. Caller, `call_knock = N`: after a first plain CALL (which costs
   nothing against a gateway that is listening), knocks every 1.8 s for N
   seconds, listening between them; on the gateway's answer pattern, or at
   the end, the CALL.
2. Listener, `knock_pending = true`: a knock sets the arrival hold for one
   CALL's worth of time and, optionally, is answered with a pattern.
3. Bench: `scan_bench.sh` with both switches, 4 channels of 4 s and of
   3 s. Target: 95 % connected within 30 s.

### Phase 1: the knock (as first written)

- Caller: `call_knock = N` sends the knock repeated for N seconds (one scan
  cycle of the gateway it calls) and then the CALL as today.
- Listener: on a knock, `PENDING` to the host, as on a half-heard CALL
  today, and the listeners stay on the frequency for the CALL.
- The dwell a host needs falls from "a whole CALL" to "one knock and the
  retune"; that number is what to take to the authors of the host software
  and to upstream's 527.

### Phase 2: hops both ends can compute

- **Plan.** A gateway publishes its list of frequencies. Its position at
  second t is a pseudo-random function of its callsign and t (a hash, so
  that two gateways with the same list are on different frequencies most
  of the time). A caller's tool prints where a gateway is now and next.
- **Time, in this order.** NTP where there is Internet (gateways). The
  standard time stations where there is not, decoded from the audio of the
  station's own radio. The time carried in frames a gateway sends anyway,
  so that one heard frame synchronises a caller. **No time beacon from the
  gateways:** if each sent one it would take bandwidth that an emergency
  cannot spare (the owner's point), and automatic beacons on HF are
  restricted in several countries.
- **Who hops the radio.** Today the host software does (RMS Trimode,
  BPQ32). Either it follows the plan, or Mercury drives the radio through
  Hamlib and tells the host. This is a conversation with their authors,
  not code to write first.
- **Collisions.** Callers waiting for the same slot would key together:
  each draws a random delay inside the slot and listens before it keys.
  To be sized in the simulator.

## Tests

- Phase 0: the detection and false-alarm tables; the detector must not
  fire on any Mercury mode's own bursts (as the filters' tests do).
- Phase 1: the integration harness with a host that scans (LISTEN OFF/ON
  every 4 s, then every 1.5 s): calls answered at the first try, with and
  without the knock. The detectors: a wrong hash is never answered, a
  knock for another gateway sends `CANCELPENDING`, the standard directed
  hail is not used for the check, the reply's tone list shares at most 3 of
  16 symbols with ACK, BREAK, HAIL and NAV. Off: byte-identical to today.
- Phase 2: the plan's calculator against itself on two machines whose
  clocks differ by 0.3 s.

## Acceptance

- Phase 1: against a host scanning four frequencies with a 4 s dwell, the
  first call is answered in at least nine sessions of ten where today it is
  answered only when it happens to fit (the schedule's arithmetic gives
  99.7 % in one series; the audit's target is 95 % connected within 30 s,
  today 4 of 8), and the same with a 3 s dwell (69 % in one series, 99 % in
  three). A dwell of 1.5 s cannot be met with a 0.8 s knock; it would need
  a shorter one, which costs 3 to 4 dB (above).

## Not in scope

Decoding callsigns from the knock; a dedicated beacon; changing the host
software (we bring them a measurement and a plan).
