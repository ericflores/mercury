# 36 — Calling a gateway that scans (issue #36)

**Kind:** phase 1 a new call element (a station that ignores it still
understands the caller); phase 2 station and host side, no modem wire
change. **Depends on:** 00-bench; upstream's `PENDING` on a heard call
(1.9.25).
**Switch:** `[arq] call_knock` (the caller), `[arq] knock_pending` (the
gateway), `[arq] knock_fast_turnaround` (a station's own radio),
`[arq] hop_plan`, all default off.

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
section. Since 2026-12-14 this knock is the floor rung of a ladder: a fast
knock on the control mode comes first ("Phase 1, the fast rung" below).

**The knock** has the shape of the directed hail that exists
(`mfsk_set_hail_target`, `modem/mfsk/mfsk.h`, `MFSK_HAIL_SUFFIX_LEN` 4):
20 symbols of 40 ms, 0.80 s.

| symbols | content |
|---|---|
| 1 to 16 | the HAIL pattern (0.64 s) |
| 17 to 19 | the gateway's hash, 3 symbols (15 bits) |
| 20 | the caller's temporary ID, 1 symbol (5 bits) |

- **The gateway's hash** is the low 15 bits of the CRC-16 of its
  callsign, the one a CALL carries as its destination
  (`arq_protocol_callsign_crc16`), so that a knock names a gateway as the
  CALL that follows does (owner, 2026-12-14; first designed with the hail
  suffix's FNV-1a). All three tones zero (`000`) means CQ: any gateway
  that is free. A gateway whose 15 bits come out zero uses 1, a rule every
  caller applies. Two gateways within hearing share a hash about 0.6 % of
  the time (arithmetic, 20 gateways).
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

- Period 0.8 s plus a gap of **1.7 s plus a random 0 to 0.3 s**
  (corrected 2026-12-14). As first written the gap was 1.4 s, with an
  assumed 0.2 to 0.4 s for the gateway to answer; the project's guard is
  measured: the answering station keys 700 ms after it decodes
  (`ARQ_CHANNEL_GUARD_MS`), and 100 ms of silence go before any audio
  (`TX_HEAD_SILENCE_MS`). The budget: decode 0.05 s, guard 0.7 s, head
  0.1 s, the reply's first 12 symbols and their detection 0.54 s, a round
  trip of 0.13 s (20,000 km is 67 ms each way), a margin of 0.1 s, the
  caller's own head 0.1 s. The caller keys again when no reply has begun
  by then; it does not wait out a whole reply.
- A series covers one scan cycle: n knocks with n >= cycle / 2.65 s + 1
  (8 for four channels of 4 s, 14 for eight). A random pause of 0.8 to
  1.4 s between series. The caller stops at a reply that carries its ID
  and sends its CALL; what follows a series without a reply is the ladder
  of "Phase 1, the fast rung".
- The duty cycle inside a series is 0.8 / 2.65 = 30 %.
- The knock carries no callsign; the CALL does. A caller that gives up,
  or still knocks nine minutes after its last frame with a callsign,
  sends upstream's station ID frame (a station message of layout 3 on the
  control mode, in the clear; upstream issue 754, merged 2026-12): no
  frame of this proposal's own.

**The host** sees what it sees today: `PENDING` and `CANCELPENDING`.

### Phase 1, measured (2026-12-12)

**Where.** Detection and false-hold figures come from a knock bench built
on the project's own MFSK front end (carrier phasor, 63-tap low-pass,
guard removal, FFT with half-bin shifts), whose best scores equalled
`utils/pattern_probe`'s in 100 of 100 trials; thresholds were set on
calibration noise and the figures taken on other seeds. That bench was
scratch work and was lost with its container; the figures below are
those its author reported. **It has been built again, in the
repository** (2026-12-14: `utils/knock_bench.c`, `utils/knock_report.py`,
`docs/connection-audit-results/knock/mfsk/` with `REPRODUCE.sh`), and its
`tables/compare_recorded_vs_here.txt` sets every figure below against its
own. They agree on stage 1 (12 symbols: 50 / 90 / 99 % at -14.9 / -13.3 /
-12.2 dB; 6 false holds in 48 h of noise) and on the decision times. The
new bench reads the hash 0.5 to 0.9 dB lower (rule "sum", 1 / 2 / 3
knocks: -9.7 / -11.7 / -12.3 dB; "min": -9.7 / -11.8 / -12.9) and the ID
0.7 to 0.8 dB lower (-10.2 / -12.5 / -13.6 dB); it holds one knock in
fading more often (64 to 66 % at -12 dB against 56 to 57 %); and its
standard detector takes a wrong suffix 90 % of the time at -12 dB
(recorded 63 to 70 %, upstream 73 %). Where they differ the new figures
are the ones that can be repeated. The reply on a tone list of its own
(found by search: at most 3 of 16 symbols in common with every other
list) is accepted 90 % of the time at -9.3 dB with its own thresholds.
The schedule figures come from `utils/knock_sched.py`
(`docs/connection-audit-results/knock/sched_results.txt`). White noise
unless said; SNR in 3 kHz.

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

**Where the knock falls** (as first scheduled, gap 1.4 s; with the measured
guards see "Phase 1, the fast rung"; `utils/knock_sched.py`: geometry only,
perfect detection when a whole knock lies in the listening window, 20,000
trials a cell; the window is the stay minus the 0.5 s deaf start; the
margin for `PENDING` to reach the host before the window closes is
**assumed** 0.3 s; hold at the end of the knock):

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

### Phase 1, the fast rung (owner, 2026-12-14)

The knock above is built on the slowest and surest signal the modem has.
A caller's CALLs start on the control mode and go to the MFSK floor after
it (`ARQ_CALL_FAST_SLOTS_DEFAULT`); the knocks do the same: a fast knock
on the control mode first, the MFSK knock as the floor rung. **Designed,
not measured**: only the schedule is simulated; the bench is step 1.

**Facts** (code, 2026-12-14; anchors by name):

- A DATAC16 frame cannot be a knock. It is 28 modem frames of 110 ms (five
  rows of 22 ms on three carriers: a pilot row and 12 QPSK symbols, 24
  bits) between a preamble and a postamble of one modem frame each: 3.30 s
  of audio, 3.74 s with its margins (`arq_mode_table`). That frame is the
  CALL.
- Every station searches for that preamble all the time and holds a
  scanning host on it. The control receiver runs in burst mode
  (`ofdm_set_packets_per_burst`); a preamble found puts it in `trial`;
  `freedv` reports sync from there, the modem takes that for a frame in
  flight (`rx_inflight_next`) and `arrival_hold` sends `PENDING`, since
  1.9.25. The unique word is checked once, three modem frames later
  (`ofdm_sync_state_machine_data_burst`, `nuwframes`): without it the
  receiver is back in search after 0.33 s, and `CANCELPENDING` follows 2 s
  after the lock is gone (`ARQ_ARRIVAL_GRACE_MS`).
- The audit set "knocking with the bare preamble of today's CALL" aside,
  as blocking the decoder for the CALL that follows
  (`CONNECTION-AUDIT-AND-PLAN.md`, section 10). That was not measured; by
  the code the block is those 0.33 s. Measured below: a receiver of
  today is back in search a quarter of a second after a knock, and a
  control frame that follows is lost only when the knock's bits pass for
  the unique word, which the caller can rule out.
- A DATAC16 frame is acquired 100, 98, 79, 51 and 32 times in 100 at -9 to
  -13 dB on white noise, with no false sync in 100 windows of noise
  (`docs/ACQ-TUNING-FINDINGS.md`, threshold 0.40). That column counts a
  lock on the postamble as well. The preamble alone, which is all a knock
  has, locks 96, 82, 60, 31 and 16 times in 100 (`utils/fknock_bench sc3`,
  400 frames a point; with knocks and another seed, 200 a point: 95 % at
  -9 dB, 86 % at -10 dB): 90 % at about -9.5 dB, a good decibel short of
  the frame.
- The guards are measured, not chosen (`arq_protocol.h`, `modem.c`): the
  answering station keys `ARQ_CHANNEL_GUARD_MS` = 700 ms after it decodes
  (a radio needs about 340 ms from transmit to receive); 100 ms of silence
  go before the audio of every keydown and 200 ms after. An exchange costs
  about 1.4 s besides its audio, whatever the signal.
- The control decoder hears a second, short control frame from the same
  audio (`modem/modem_ctl.c`: PSKC, the same 14 bytes in 1.42 s), sent to
  a peer that hears the sender at 3 dB or more
  (`ARQ_SNR_MIN_CTL_FAST_DB`); never for a connect, because a caller does
  not know how it is heard before the first answer (audit, section 4.3).
- A shorter coded control frame was tried and dropped: DATAC18, 1.65 s on
  nine carriers, lost its acquisition below -7 dB (`docs/MODES.md`,
  "Control-mode comparison"). The fast knock keeps the control mode's own
  preamble and geometry, and carries 8 unknown bits where a control frame
  carries 112.
- The (23,12) Golay encoder is in the tree (`modem/freedv/golay23.c`).

**The fast knock**, 0.352 s of audio:

| part | length | content |
|---|---|---|
| the control mode's preamble | 0.110 s | as today: found by the search that runs, answered with `PENDING` |
| two modem frames | 0.220 s | 48 coded bits: 8 of payload, 16 of check |
| a pilot row | 0.022 s | closes the second frame's channel estimate |

- **Payload, 8 bits:** the caller's ID, 6 bits, a priority bit and a
  turnaround bit (below). With 64 IDs and 8 callers waiting, the one
  answered shares its ID in 10 % of answers, with 16 waiting in 21 %
  (20 % and 38 % with the 5 bits of the MFSK rung, where the caller uses
  the low five).
- **Check, 16 bits:** a CRC-16 over a type byte, the payload and the
  gateway's hash. The hash is not sent: only the gateway it names finds
  the check right. So the address costs no airtime (three symbols,
  0.12 s, on the MFSK rung), a later format is another type byte and
  costs no bit, and a neighbouring hash is as far away as any other.
- **The hash is the CALL's** (2026-12-14, after upstream issue 754): the
  CRC-16 of the callsign that a CALL carries as its destination and an
  ACCEPT for both stations (`arq_protocol_callsign_crc16`), all 16 bits.
  A knock then names a gateway exactly as the CALL that follows does; a
  gateway with several callsigns tries each (256 more words a callsign).
  A CQ is its own type byte, not a reserved hash; and a caller that reads
  a gateway's hash from a reply after a CQ has what a CALL needs to name
  it, with no change to the CALL. Proposal 36 does not need the CQ: the
  hosts it serves name the gateway they call; it is proposal 40's. The
  MFSK rung sends the low 15 bits of the same hash: both rungs name a
  gateway the same way.
- **Code:** the 24 bits go as two halves of 12, the payload spread over
  both, each an extended Golay (24,12) word: one word is the 12 QPSK
  symbols of one modem frame.
- **The gateway decodes with what it knows.** 256 payloads under its own
  hash and under CQ are 512 possible words of 48 bits: it correlates the
  24 soft symbols with all of them and accepts the best over a threshold.
  Measured below: it reads the knock where the preamble locks (90 % at
  -9.2 dB). The design's arithmetic for a foreign control frame taken for
  a knock (once in 40,000) was wrong by a factor of thirty, and the
  remedy is the next two rules.
- **The gateway refuses a lock that looks like a control frame** (added
  2026-12-14, from the measurement). A control frame's first two modem
  frames carry 22 bits of its unique word, the same in every frame; a
  lock whose hard decisions are within 6 errors of them is a control
  frame, whatever the correlation says (6 lets 7 foreign frames in 3
  million through at -9 dB where 5 lets 25, and costs at most one knock
  in 500 once the caller follows the next rule).
- **The caller sends only words far from the unique word** (added
  2026-12-14): 11 errors or more on those 22 bits. It draws its ID among
  those that give such a word, a little over half of them. A receiver of
  today then never takes the knock for a frame, and the gateway's veto
  never refuses a knock. The gateway does the same for its reply with
  the reply's spare bits.
- **One knock decides.** No evidence is combined over knocks.
- **In the receiver:** the two frames are read while in `trial`, before
  the unique-word check; a knock decoded, the lock is dropped. Switch off,
  nothing is read and nothing changes.

**The reply** is the same burst from the gateway. Payload: the SNR at
which it heard the knock (4 bits), "come" or "wait" (1 bit), the
gateway's own turnaround bit, 2 spare.
Check: over the type, the payload, the gateway's hash and the caller's ID,
so that a reply to another caller, or from another gateway, does not
check; the ID costs the reply no bit. After a CQ knock the reply has a
third frame (0.462 s) and carries the gateway's hash in the clear, read
blind by the caller. A gateway is reached on any of its callsigns (BPQ32
dials from its BBS callsign: upstream PR 484): the reply's check uses the
hash the knock named. The SNR is the modem's reading, the scale on which
the gates that will use it are defined.

What the SNR is for: the caller knows how it is heard before its CALL. At
3 dB or more the CALL and the ACCEPT can go on the short control frame
(1.86 s on the air against 3.74 s), which every station since 1.9.27
decodes on its control plane (1.9.28 refuses the releases before it, so
the stations a caller can connect to all do). To check: that a listening
station takes a CALL from that frame today (`arq.c`). To measure: how
well an SNR can be read from 0.35 s.

**The turnaround bit** (owner, 2026-12-14; the idea of upstream issue 210
applied to the knock). An exchange is mostly guard: the answering station
keys 700 ms after it decodes because it cannot know how fast the other
radio returns to receive, and the constant was set by a radio that needs
about 340 ms. For a knock the turnaround that matters is the caller's
own, and the caller can know it before any contact.

- Bit set: "my radio and audio path are back in receive within 150 ms of
  the end of my keydown". A gateway that reads it keys its reply 350 ms
  after it decodes instead of 700 ms. Bit clear, the default: today's
  guard.
- The reply carries the same bit for the gateway's radio: a caller that
  reads it set may key its CALL after the same short guard (today
  `ARQ_ISS_POST_ACK_GUARD_MS`, 900 ms).
- Where it comes from: `[arq] knock_fast_turnaround`, off by default, set
  by an operator who knows the radio; later from a turnaround the modem
  measures itself (upstream issue 210). A station that sets it wrongly
  loses the replies meant for itself and nobody else's.
- **The two numbers are placeholders**, by arithmetic, to be set by
  measurement on radios as the guards were. With 350 ms the reply's audio
  reaches the caller 250 ms after its PTT drops (the guard, less the
  200 ms of tail silence that follow the decode, plus the gateway's
  100 ms of head silence): 100 ms to spare over the 150 ms promised.
  Today's 700 ms gives 600 ms against 340 ms.
- With it the gap is 1.1 s plus a random 0 to 0.3 s, the period 1.45 to
  1.75 s, and the reply is decoded about 1.3 s after the knock that is
  heard began.
- It costs the ID one bit (64 values, not 128).

**The ladder** (`call_knock` on: the operator says that the station called
scans). Each CALL of today's schedule is preceded by a series of knocks of
its own rung:

1. **The fast series:** fast knocks for one scan cycle, one every 1.85 to
   2.15 s (0.352 s, then 1.5 s plus a random 0 to 0.3 s: the guard, the
   head silences, the reply's preamble and first frame, a round trip). On
   a reply, the CALL at once.
2. **No reply when the series ends: the CALL on the control mode all the
   same.** A gateway of today's releases, or with `knock_pending` off,
   cannot answer a knock; the preambles have held its host and it hears
   the CALL (measured below on the receiver alone: 200 of 200 frames
   decoded 0.3 to 1.5 s after a knock; with a scanning host and the real
   binary, to measure).
3. **No ACCEPT: the floor series** (the MFSK knock above), then the MFSK
   CALL.
4. **Then** fast and floor series alternate, as the CALLs do.

- One fast series before the floor by default. Each fast step puts the
  floor about 20 s later, and that cost is on record where the fast CALLs
  are counted (`ARQ_CALL_FAST_SLOTS_MAX`: a path only the floor carries
  connects that much later). With four
  channels of 4 s the first MFSK knock goes out about 30 s after the start
  (arithmetic: 9 knocks, a CALL and its 8 s wait).
- **The ladder has to fit the calling host's patience** (upstream issue
  771 and `docs/JNOS.md`, read 2026-12-14). JNOS drops an outgoing connect
  60 s after its CONNECT by default: a deadline that nothing received
  extends, ended with an ABORT. Today's floor path already needs about
  71 s and is cut by it; upstream's advice to JNOS operators is a timeout
  of 210 s. The fast rung fits the default: a series, the CALL and its
  wait are about 30 s. The floor behind a gateway that scans is about
  80 s by arithmetic (the fast series and its CALL 30 s, the floor series
  21 s, an MFSK CALL and its ACCEPT 28 s): inside 210 s, outside 60 s as
  today's is. BPQ32's limit is an idle timer, fed by the BITRATE line
  Mercury sends every 20 s while calling (`ARQ_CALL_PROGRESS_MS`): the
  knock series have to keep those lines going. On the gateway's side JNOS
  takes a CANCELPENDING followed by a CONNECTED for the same call, which
  is what a knock held, released and then followed by its CALL looks like.
- Silence after one knock mostly means that the gateway is on another
  channel, not that the link is weak: the caller repeats, it does not
  step down.
- What holds the caller's next knock back is the start of a reply (a
  preamble lock, the pattern's first symbols), never a bare carrier, and
  for a bounded time: upstream's session code let a carrier that was not
  the peer's steer it and had to be bounded (upstream PR 653).
- At the gateway the hold must stand from the knock to CONNECTED, with no
  CANCELPENDING between the knock's hold and the CALL's. A scanning host
  can leave even after the CALL: on air a BPQ32 sent LISTEN OFF 1.9 s
  into a gateway's ACCEPT (upstream PR 669). A PENDING that comes at the
  knock, seconds before the ACCEPT, should make that rarer: to measure
  with the scan bench's host model.
- A caller that last reached this gateway on the floor could start there
  (proposal 42, item 2; needs the per-peer memory).
- The guards are fixed today (the `[arq]` keys that set them are ignored
  since they became measured constants). Upstream issue 210 asks for
  turnarounds measured per station; its maintainers' first step is to
  adapt the guards locally from the turnaround Mercury already measures.
  The knock's turnaround bit is that idea where it needs no exchange.
- Where each rung reaches, on white noise: the fast one about -9.5 dB (the
  preamble); the MFSK one holds to -13 dB and confirms to -12 dB with
  three knocks. At equal transmitter peak the fast rung gives up about
  3 dB more (three carriers against a constant envelope): to measure, on
  both axes.
- A fast knock has no diversity: 0.35 s in 200 Hz fades as one piece.
  Arithmetic for flat Rayleigh fading and a threshold of -9.5 dB: one
  knock in ten is lost at a mean of 0 dB, three in ten at -5 dB; the next
  knock is 2 s away. Upstream's table of control frames says the same of the
  narrow mode (upstream issue 783, mean-power SNR: DATAC16 reaches 95 % at
  -10.0 dB on white noise, at 0.0 dB on a slowly fading good channel and
  never on CCIR Poor, where the short control frame needs -2.6 dB).

**Schedules with the measured guards** (`utils/knock_sched.py`, sections F
to H: geometry only, four channels, 20,000 trials a cell; margin 0.3 s
assumed; the fast knock held at its end, the MFSK one 0.5 s in; one
series, and three in brackets):

| stay | fast | fast, turnaround bit set | MFSK |
|---|---|---|---|
| 4 s | 100 % (100 %) | 100 % (100 %) | 99.6 % (100 %) |
| 3 s | 94 % (100 %) | 100 % (100 %) | 76 % (100 %) |
| 2 s | 45 % (94 %) | 55 % (96 %) | 30 % (78 %) |
| 1.5 s | 19 % (51 %) | 29 % (56 %) | 13 % (33 %) |

From the knock that is heard to its reply decoded: about 1.7 s on the fast
rung (1.3 s with the turnaround bit); 2.6 s on the MFSK rung when one
knock is enough, 5 to 8 s when it takes two or three. A whole connect on
a good link (arithmetic): about 7 s with the CALL and the ACCEPT on the
short control frame, about 11 s on DATAC16; today 8.5 s when the CALL
happens to fall inside the stay. The
knock does not make a connect shorter: it makes the scanner's first pass
enough. An exchange is mostly turnaround, so the knock's 0.35 s against
0.80 s shortens the period by a quarter, not by half.

### Phase 1, the fast rung, measured (2026-12-14)

`utils/fknock_bench.c`: the knock made by the modem's own transmit code
and read by the real DATAC16 receiver in burst mode, whose state and
symbols the bench reads; nothing in the library changes. Tables, method
and limits: `docs/connection-audit-results/knock/fast/TABLES.md`; every
run: `REPRODUCE.sh` there. White noise unless said; SNR is mean power in
3 kHz; thresholds chosen on one seed, tables made on another.

- **Reach.** A knock is accepted and right 73 % of the time at -10 dB,
  94 % at -9 dB, 98 % at -8 dB and always from -6 dB (500 a point): 90 %
  at -9.2 dB. With +25 or +-50 Hz of error 91 to 92 % at -9 dB. No wrong
  payload accepted. The decision comes 0.14 s after the knock's last
  sample.
- **The floor is the preamble alone**: 96 / 82 / 60 % locked at -9 / -10 /
  -11 dB. The stored acquisition table of DATAC16 (100 / 98 / 79) counts
  a lock on the postamble too, which a knock does not have.
- **Equal peak.** The knock's crest factor is a DATAC16 burst's, 6.2 dB;
  an MFSK pattern's is 3.15 dB. At equal transmitter peak the fast rung
  stands 3.0 dB further from the MFSK rung than these figures say.
- **A foreign control frame taken for a knock**, per decision (one lock,
  one gateway): 7.0e-4 with the rule alone (100,002 frames, 64 gateways;
  the worst gateway 336 frames), against the design's one in 40,000.
  With the veto: none in 6.4 million at +10 dB and at -6 dB, 25 in 3.07
  million at -9 dB, where noise hides the word.
- **A knock for another gateway**: never taken at 0 dB and above (1.28
  million decisions each, and 0.3 million with hashes one bit apart); 3 to
  5 in 10,000 at -6 and -9 dB. The reply it causes fails the caller's
  check.
- **Noise alone**, 24 h: the control receiver locks 25 times (1.04 an
  hour; that is today's rate of false holds on white noise, knock or no
  knock) and no knock is accepted.
- **A receiver of today.** It goes to trial on every knock (and so sends
  PENDING) and is back in search 0.25 s after the knock's last sample.
  6.4 % of random knocks pass for its unique word; it then stays synced
  3.0 s, and a control frame that begins 0.3 to 1.5 s after the knock is
  lost (11 to 17 of 200). With the caller's rule: none of 5000 knocks
  passes at +5 dB, 5 of 4999 at -6 dB, and 200 of 200 frames after a
  knock decode at every delay. The veto then costs no knock (364 / 468 /
  492 of 500 accepted at -10 / -9 / -8 dB with it and without it).
- **Fading**, trains of 3 knocks 2 s apart, right within 1 / 2 / 3 knocks:
  flat Rayleigh at 1 Hz, mean 0 dB, 87 / 98 / 100 %; -3 dB, 75 / 93 /
  98 %; -6 dB, 57 / 85 / 94 %; -9 dB, 43 / 69 / 81 %. CCIR Poor: 92 / 100 /
  100 % at 0 dB, 60 / 88 / 96 % at -6 dB. A fast knock fades as one
  piece, as the design said; two knocks are enough from about -3 dB.
  At -6 and -9 dB three fast knocks (6 s) do about what three MFSK
  knocks do for the hash (8 s).
- **The SNR read from one knock** is within 0.3 dB from -10 to +4 dB with
  a spread of about 1 dB, and reads low above that (-1.4 dB at +10): good
  for a gate at 3 dB.
- **The reply.** The caller accepts a reply to its own knock 95 % of the
  time at -9 dB, 99 % at -8 dB. The three-frame reply after a CQ, read
  blind: 92 % at -8 dB, 99.6 % at -6 dB; none wrong in 13,000.
- **Not measured:** real bands, radios, the transmit side; the real
  binary with a scanning host; the veto and the caller's rule on a third
  seed (they were chosen after the first runs).

### Phase 1, the layered burst (planned extension, 2026-12-14)

An idea; nothing of it is measured here. Upstream's issue 783 records a
fast frame from fourth-generation ALE, built and measured in another
project: one carrier at 2400 symbols a second, known blocks around two
short data blocks and an equaliser, 80 bits in 0.25 s, half of that its
own preamble; 95 % at -0.3 dB on white noise and at +7.6 dB on CCIR Poor,
lost at 5 Hz of Doppler. Its cost for Mercury, as that issue says, is a
new detector on the control plane: CPU on a Pi all the time.

The fast knock can carry such a block behind it, as the third layer of
one burst of 0.47 s:

| layer | length | from | gives |
|---|---|---|---|
| 0, the preamble | 0.11 s | -9.5 dB (90 %, measured) | the hold, at today's gateways too |
| 1, the Golay header | 0.24 s | about the same (arithmetic) | a verified knock; the reply with the SNR |
| 2, a wide block of 80 bits | 0.12 s | 0 dB; +8 dB on CCIR Poor (upstream's frame, with its own preamble) | the CALL itself; the gateway replies with the ACCEPT |

- The gateway answers the highest layer it read: layer 2, with a burst of
  the same kind that carries the ACCEPT (connected about 2 s after the
  knock, arithmetic); layer 1, with the reply above; layer 0 alone, it
  holds.
- The wide block needs no preamble and no detector of its own: the
  preamble that is searched for anyway finds the burst and gives its time
  and frequency, and the block's decoder runs only after a lock. Nothing
  is added to the idle receiver.
- 80 bits are enough for a CALL here: the address and the type are in the
  header's check, so the block carries the caller's callsign and the
  session's fields.
- The header's type byte announces it: it can come later without a change
  to the fast knock.
- A caller that gets no reply to this burst does as after any fast knock:
  it repeats for the series, then the ladder.
- Open: whether the time and frequency of an OFDM preamble are good enough
  to demodulate 2400 symbols a second with no preamble of its own; the
  step in level between a 200 Hz part and a 3 kHz part; radios with a
  2.4 kHz filter; segments where an automatic station may answer with
  500 Hz or less (layers 0 and 1 fit, layer 2 does not); a new connect
  format (proposal 41, the specification and the TLA+ models); and that
  the waveform is upstream's to bring.

### Phase 1, steps

1. Done 2026-12-14 but for recordings of real bands: the benches, in the
   repository with their raw outputs under
   `docs/connection-audit-results/knock/` (`fast/` and `mfsk/`):
   `utils/fknock_bench.c`, the fast knock through the real control
   receiver (lock, primed decode, false accepts on noise, on foreign
   control frames and on knocks for other gateways, fading, what a
   receiver of today does with a knock and with the CALL after it, the SNR
   read from one knock, on the mean-power and the equal-peak axes); and
   `utils/knock_bench.c`, the MFSK knock (every figure of "Phase 1,
   measured" repeated, and the reply's own tone list with its detection
   in noise).
2. Recordings of busy bands: false holds at the chosen threshold, and a
   threshold set on traffic, not on noise.
3. That a listening station takes a CALL on the short control frame.
4. `call_knock` and `knock_pending` behind switches, off by default, with a
   test that the off path is unchanged. The knock's states go into the
   connect handshake's model (`specs/connect`), checked against traces of
   the real state machines as upstream's trace validation does (upstream
   PR 651).
5. `scan_bench.sh`: four channels of 4 s, of 3 s and of 2 s; both binaries
   with the switches on; and a gateway of today's release against a caller
   that knocks (does the fast series hold its host, does the CALL
   connect).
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
  16 symbols with ACK, BREAK, HAIL and NAV. The fast rung: a knock for
  another gateway's hash and a reply for another caller's ID are not
  taken; a control frame's first two frames are not a knock; a control
  frame that follows a knock decodes as one that follows silence; the
  ladder's order (fast series, CALL, floor series, MFSK CALL) in the
  protocol simulator; a knock with the turnaround bit set is answered
  after the short guard, one with it clear after today's, and
  `knock_fast_turnaround` off never sets it. Off: byte-identical to
  today.
- Phase 2: the plan's calculator against itself on two machines whose
  clocks differ by 0.3 s.

## Acceptance

- Phase 1: against a host scanning four frequencies with a 4 s dwell, the
  first call is answered in at least nine sessions of ten where today it is
  answered only when it happens to fit (the schedule's arithmetic gives
  99.7 % in one series; the audit's target is 95 % connected within 30 s,
  today 4 of 8), and the same with a 3 s dwell (69 % in one series, 99 % in
  three; with the measured guards and the fast rung first, 100 % and 94 %
  in one fast series). A dwell of 1.5 s cannot be met with a 0.8 s knock;
  the fast knock reaches it in half the calls after three series (51 %):
  not an acceptance figure.

## Not in scope

Decoding callsigns from the knock; a dedicated beacon; changing the host
software (we bring them a measurement and a plan).
