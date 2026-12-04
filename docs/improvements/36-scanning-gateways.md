# 36 — Calling a gateway that scans (issue #36)

**Kind:** phase 1 a new call element (a station that ignores it still
understands the caller); phase 2 station and host side, no modem wire
change. **Depends on:** 00-bench; upstream's `PENDING` on a heard call
(1.9.25).
**Switch:** `[arq] call_knock`, `[arq] hop_plan`, both default off.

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

### Phase 1 as now planned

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
  without the knock.
- Phase 2: the plan's calculator against itself on two machines whose
  clocks differ by 0.3 s.

## Acceptance

- Phase 1: against a host scanning four frequencies with a 4 s dwell, the
  first call is answered in at least nine sessions of ten where today it is
  answered only when it happens to fit; and the same with a 1.5 s dwell.

## Not in scope

Decoding callsigns from the knock; a dedicated beacon; changing the host
software (we bring them a measurement and a plan).
