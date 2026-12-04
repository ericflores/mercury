# The connection experience: an audit and an integrated plan

Status: audit and plan, 2026-12-03, on the fork's tree at `65b638ac`
(upstream 1.9.27 merged). This document changes nothing in the modem. It
adds instruments, reports what they measured, and sets out a plan. Every
number is marked as **measured** (with which instrument), **arithmetic**
(computed from measured numbers, not run) or **from memory** (to be checked
before anyone relies on it).

Raw results and the commands that made them: `docs/connection-audit-results/`
(section 14).

## 1. Why

A gateway operator published his evaluation of Mercury behind RMS Trimode,
presented to Winlink as VARA HF (W7OWO, November 2026). In his words:
Mercury "requires a long connection period, so the Trimode Scan Dwell I set,
is 15 seconds. Compared to the 3 seconds for VARA HF, ARDOP and PACTOR";
"if all is well on the first attempt, it will connect in under 6 seconds",
otherwise "it can be around 3 minutes prior to stop the retry process";
throughput "appear[s] to compare equal to ARDOP"; the software is "subject
to restarts" and "not backwards compatible with prior releases"; "I may
switch" to another modem. Other operators say the same in upstream's issue
tracker: with more than two frequencies in the scan list, connecting is "a
true roulette" (upstream issue 527).

The owner of this fork added a second problem: in a major emergency the
band fills, many stations call the few gateways they can reach, and almost
no message gets through. The modems in use today fail there too. A modem
that solves it would be the one emergency operators choose.

None of these complaints is about decibels. They are about seconds: the
seconds before a gateway notices a call, the seconds each change of
direction costs, the seconds lost when two stations key together. This
fork's programme so far has mostly bought decibels at the receiver
(proposals 05 to 12, 19 to 23, 26, 38, 39). This audit asks where the
seconds go, and the plan is about them.

The owner's instruction for the plan: no single change may make the
difference; a good design is many elements working together; and what other
fields have already solved should be used, not set aside because "our case
is different".

## 2. Summary

### 2.1 What the audit found

1. **A scanning gateway misses calls because of geometry, not sensitivity**
   (measured, real binaries, 96 trials). With stays of 4 s on each of four
   channels, 4 of 8 calls connect within 30 s and 2 of 8 never do within
   200 s, the same at +5 dB as at −9 dB. A CALL lasts 3.3 s and the gateway
   listens 3.5 s of every 16: a frame as long as the listener's window
   cannot be caught reliably, whatever its strength. The unit that asks for
   attention has to be several times shorter than the window. The modem
   already has such a unit: a 0.64 s tone pattern, detected 99 % of the time
   at −12 dB, with 3 false detections in 24 hours of white noise (measured
   with upstream's `utils/pattern_probe`).
2. **An unanswered caller keys five CALLs and gives up after a little over
   200 s**; two of the five are 26 s long and no scanning gateway can catch
   them (the code says so itself). Switching those off changes nothing in
   who connects (measured, 16 trials): the caller only gives up sooner, at
   142 s.
3. **An empty mail check takes 41.6 s on a perfect link** (measured,
   protocol simulator, traced transmission by transmission): 11
   transmissions, 7 of them control frames; 18.7 s of control, 9.9 s of
   data frames that carry 145 bytes between them, 12.4 s of silence. The
   hang-up alone takes 12 s. Arithmetic on the trace says about 24 s is
   reachable without touching a single constant.
4. **A low-power station pays 13.5 s for every 14-byte control frame**
   (measured). With the client heard at −8 dB and the gateway at +15 dB,
   receiving 5 kB takes 372 s against 83 s on a symmetric 15 dB link, and
   the client's control frames are 54 % of the session. Part of it is a
   wrong inference at the connect: the caller starts the strong direction
   on the floor and climbs one rung a round. A four-line experiment that
   tells "my transmitter is weak" from "my receiver is deaf" takes the three
   sessions to 0.88, 0.79 and 0.66 of their time (measured, scratch build,
   10 seeds; nothing else changes).
5. **The ladder has a hole between its third and fourth rungs.** DATAC3
   carries 264 bit/s from −1 dB and DATAC1 848 bit/s from 3 dB: a factor of
   3.2 in 4 dB. DATAC3 uses about a tenth of the channel's capacity at its
   threshold, the least of any rung. With DATAN1 (423 bit/s, already in the
   code as a BW500 rung) in DATAC3's place, an 8 kB transfer runs 1.44 to
   1.54 times faster from 1 to 4 dB (measured, scratch build, protocol
   simulator).
6. **Fading costs a factor of two to four in the simulator**, because a
   frame that fails is thrown away whole: 5,836 bytes a minute at a steady
   10 dB, 2,790 on flat Rayleigh fading with a 10 dB mean. Combining failed
   copies is measured at the modem (upstream's `docs/HARQ-FINDINGS.md`) and
   not wired into sessions.
7. **With hidden stations, today's access collapses under load** (a
   queueing model, not the modem). Sixteen stations offering 32 messages an
   hour to one gateway deliver 13 an hour; 55 % of the airtime is lost to
   transmissions over each other; a message costs 20 transmissions; weak
   stations wait nine times longer than strong ones; priority traffic waits
   like the rest. With the gateway coordinating access the same model
   delivers 27 an hour with 1 % of the airtime lost, weak and strong wait
   alike, and priority traffic waits under four minutes. With half the
   messages short enough for one frame: 32 an hour against 19. A change at
   the gateway alone buys little; the callers' behaviour is the problem.
8. **Two releases a few weeks apart do not talk to each other, and the user
   sees silence.** The connect frames have a 2-bit revision field at its
   last value and no capability field. But 3 to 7 bytes at the end of every
   CALL are free and every deployed station ignores them (measured: 20,000
   random tails per callsign, all decoded right). That is room to negotiate
   every future change without another break.
9. **The project does not know where it stands against VARA within a
   factor of four.** The only published yardstick, the Winlink simulator
   study of 2020, exists in editions whose VARA figures differ by about
   10 dB of SNR axis (section 4.5). One reading puts Mercury at twice VARA
   below 10 dB, the other at half. No instrument of ours can settle it; an
   open modem measured on both sides can (section 11).
10. **Much of what a solution needs is already in the code and not
    orchestrated**: a public pattern layer with a duration header that is
    implemented at both ends and switched off, a hail pattern that nothing
    sends, a fountain-coded broadcast carousel, a one-frame station
    message, a caller that takes an ACCEPT at any time (section 5).

### 2.2 The plan in one page

Seven principles, each taken from a field that already solved the matching
problem (section 7), and five pieces of shared machinery that the
workstreams build on (section 8.1):

| principle | taken from | the problem it answers |
|---|---|---|
| The unit that asks for attention is far shorter than the listener's window | paging and random-access preambles in cellular; ALE scanning calls | finding 1 |
| The station everyone hears coordinates the others | cellular base stations, HFDL ground stations, demand-assigned satellite access, a human net control | finding 7 |
| One transmission per turn: control rides with data | piggybacked acknowledgements (TCP, DOCSIS), data in the first flight (TCP Fast Open, QUIC 0-RTT, cellular early data) | finding 3 |
| An answer costs what its content is worth | one-bit HARQ feedback; this modem's own pattern acknowledgement | findings 3, 4 |
| No received energy is thrown away | memory ARQ (PACTOR, 1990s), hybrid ARQ with incremental redundancy (cellular) | finding 6 |
| Negotiate everything, break nothing, never answer with silence | version negotiation and invariants (QUIC), extension tolerance testing (TLS) | finding 8 |
| Each direction is its own link | forward and return links in satellite and DSL systems | finding 4 |

Order of work (section 8.3):

- **Phase 0, now, no behaviour change**: the instruments (this change), the
  measurements still owed (section 11).
- **Phase 1, works with today's stations**: the knock for scanning gateways
  (proposal 36); the asymmetric start; telling the operator about a
  station on another revision instead of ignoring it; the Windows build
  run in CI; the model of the access protocol with several gateways.
- **Phase 2, negotiated**: the link contract (proposal 41) first, since
  everything after it depends on it; then turn economy (42), the missing
  rung, soft combining in sessions (04, 28), and the access protocol: a
  calling frequency, identified knocks, grants that name a gateway and a
  working frequency, priority, one-frame messages and broadcast (40).
- **Phase 3, research**: several narrow sessions at once at the gateway
  (35), the deep floor (31), compression of the mail protocol's fixed
  lines, a rung above 16-QAM.

Targets are in section 8.4. They are targets, not results.

## 3. Method: the instruments and what each cannot say

| instrument | what runs | what it cannot say |
|---|---|---|
| `utils/scan_bench.sh`, `TestScanBench` (new) | the real binary on both ends, audio in real time, a model of the scanning host between them (stays, deaf start, hold on PENDING) | what RMS Trimode really does on PENDING and CANCELPENDING, and for how long, is not documented: the host model holds 60 s on a PENDING, as BPQ32 does. White noise only. |
| `tests/sim/winlink_bench` (new), `SIM_TRACE=1` (new) | the real ARQ code of both stations in virtual time; a B2F-shaped dialogue; every transmission listed | the modem is not run: a frame is delivered or lost by comparing the SNR with a decode point per mode (`tests/sim/sim_channel.c`), and those points sit near the fading thresholds, above the white-noise ones. On a fixed SNR the simulator is deterministic: ten seeds give one value. Host think time is zero. |
| `tests/sim/carousel_bench` (upstream) | the same simulator, one-way transfers | as above |
| `utils/pattern_probe` (upstream, unchanged) | the real pattern detector on synthetic audio | white noise and Mercury's own signals only; no lightning static, no other stations' signals |
| `utils/access_sim.py` (new) | a queueing model: stations, one gateway, who hears whom, session lengths taken from `winlink_bench` | not the modem and not the ARQ. Its inputs for what was never measured (the damage a knock does to a frame, capture between two knocks) are parameters, varied in a sensitivity run. Its numbers rank designs; they are not predictions of a real band. |
| scratch builds (`ladder/`, `asym/` in the results) | the protocol simulator with one line changed | an experiment, not a feature: no switch, no test, not in the tree |

The published figures of other modems are chart readings and are discussed
in section 4.5.

## 4. The audit, stage by stage

The stages are those of one connection's life, in order.

### 4.1 Before the call: finding a gateway

A client does not know which gateway is reachable on which frequency now,
whether it is busy, or how long it will be. It learns by transmitting. The
gateway list comes from Winlink's servers over the Internet, which is what
an emergency takes away first, and it lists Mercury gateways as another
product. Nothing in the modem helps: a station that is listening hears
sessions it cannot read (their frames are seeded per session) and learns
nothing from them, not even how long the keydown it is hearing will last.

What exists and is unused: every station already hands up each station
message it hears (`PACKET_TYPE_STATION`, `modem/framer.h`), and the pattern
layer has a public header that says how long a keydown lasts (section 5).

### 4.2 Being heard by a gateway that scans

**Measured** (`utils/scan_bench.sh`; real binaries, white noise both ways,
8 calls per cell spread evenly over the scan cycle, a call may try for
200 s, default settings):

| stay on a channel | channels | SNR | connected | within 30 s | median s | longest s |
|---|---|---|---|---|---|---|
| 4 s | 2 | +5 dB | 7 of 8 | 7 | 7.8 | 19.5 |
| 4 s | 2 | −9 dB | 8 of 8 | 6 | 19.5 | 66.7 |
| 4 s | 4 | +5 dB | 6 of 8 | 4 | 19.4 | 66.7 |
| 4 s | 4 | −9 dB | 6 of 8 | 4 | 19.4 | 66.7 |
| 8 s | 2 | +5 dB | 8 of 8 | 6 | 7.8 | 66.8 |
| 8 s | 2 | −9 dB | 8 of 8 | 6 | 19.4 | 66.7 |
| 8 s | 4 | +5 dB | 5 of 8 | 4 | 19.4 | 66.7 |
| 8 s | 4 | −9 dB | 5 of 8 | 4 | 19.4 | 66.7 |
| 15 s | 2 | +5 dB | 8 of 8 | 7 | 7.8 | 66.8 |
| 15 s | 2 | −9 dB | 8 of 8 | 7 | 8.2 | 67.0 |
| 15 s | 4 | +5 dB | 7 of 8 | 4 | 19.4 | 66.8 |
| 15 s | 4 | −9 dB | 7 of 8 | 4 | 19.5 | 66.8 |

Two channels: 47 of 48 connected, 39 within 30 s. Four channels: 36 of 48,
24 within 30 s. What the table says:

- **The number of channels decides, not the length of the stay and not the
  SNR.** With four channels half the calls take longer than 30 s whether
  the gateway stays 4, 8 or 15 s. The operator's 15 s stay does not buy
  what he pays for it in every other mode's response time.
- **Connect times come in three values**: 7.8 s (the first CALL was
  caught), 19.4 s (the second) and 66.7 s (the third, a 13.2 s MFSK CALL).
  No trial connected on the fourth or fifth CALL. Those are 26 s long, on
  the 500 Hz MFSK, and the code's own comment says "a scanning callee never
  catches a 27 s CALL" (`ARQ_CALL_MFSK500_DEFAULT`, `arq_protocol.h`).
- **Switching the 26 s CALLs off does not help** (measured, 16 more trials
  with `call_mfsk500 = false`): the same 6 of 8 and 7 of 8 connect at the
  same times; the caller gives up at 142 s. The fourth and fifth CALLs fall
  at the same wrong moments of the scan cycle as the first ones did,
  because the schedule is fixed and the cycle is regular.
- **A gateway holds its scanner as soon as a decoder locks**, not when the
  CALL has decoded (`arrival_hold`, `datalink_arq/arq.c`; upstream PR 619).
  At +5 dB a CALL that begins a few tenths of a second before the gateway
  leaves is still caught. So the lock is not the problem either.

The cause is arithmetic. A gateway that stays 4 s on each of four channels
listens to ours for 3.5 s in every 16 s. A CALL is 3.3 s of audio and is
followed by a wait for the answer; two CALLs 11.6 s apart sample two
moments of the cycle, and then the caller moves to frames 13 and 26 s long.
The other modes a scanning gateway serves call with units of about a second
repeated every few seconds (**from memory**, not verified: PACTOR's cycle
is 1.25 s; ARDOP and VARA repeat a short connect request), which is why
their operators can use 3 s stays.

**The unit that fits exists.** The MFSK modem's tone patterns are 0.64 s
long (16 symbols of 40 ms on 32 tones). Measured with upstream's
`utils/pattern_probe`, the real detector, white noise:

| SNR in 3 kHz | −15 dB | −14 dB | −13 dB | −12 dB | −11 dB and up |
|---|---|---|---|---|---|
| detected, no offset | 32 % | 61 % | 91 % | 99 % | 100 % |
| detected, +25 Hz offset | 25 % | 55 % | 85 % | 99 % | 100 % |

(Through the streaming window the receive loop runs, 200 trials a point.)
False detections: 3 in 24 hours of white noise (0.125 an hour); none on 420
frames of Mercury's own OFDM modes and 40 MFSK frames. On flat Rayleigh
fading one pattern is missed 27 % of the time at a mean of −9 dB and 12 % at
−5 dB; two patterns that fade independently, 7 % and 1.4 %. A pattern
reaches about as low as the CALL does on white noise, in a fifth of its
length, and costs about 1 % of a core to listen for. Upstream's own
comparison (`docs/MFSK-PORT.md`): a pattern with a callsign suffix is 2 dB
better than the DATAC16 ACCEPT on white noise and about 3 dB worse on a
two-path channel fading at 1 Hz, because the long frame averages the fade
and the short pattern does not ("airtime is diversity"). A knock makes up
for that by repetition: the patterns of a train fade independently.

**Arithmetic, not run**: a pattern repeated every 1.8 s (0.64 s on, 1.16 s
listening) puts one whole pattern in every window of 2.5 s or more, that is
in every stay of 3 s with a 0.5 s deaf start. Repeated for one scan cycle
it is caught for certain by geometry, on the gateway's first visit. Time to
a connection with four channels of 4 s: one cycle of knocking (16 s; half
of it on average if the gateway answers the knock so that the caller can
stop), then a CALL and an ACCEPT (8.5 s): 16 to 25 s, every time, against
today's 4 of 8 within 30 s and 2 of 8 never. With stays of 3 s the gateway serves the other modes as fast as it
does without Mercury.

This is proposal 36's knock, with its phase 0 now answered. What is still
unknown is the detector's false-alarm rate on a real band (static, other
stations' signals): a false detection would hold a scanner for some
seconds. That measurement needs recordings (section 11).

### 4.3 Link setup

**Measured** (protocol simulator, traced): on a perfect link the CALL goes
out for 3.74 s, the ACCEPT starts 0.85 s later and lasts 3.74 s: connected
at 8.5 s. Both frames carry 14 bytes on DATAC16, a mode that decodes to
about −12 dB on white noise, whatever the link is. A short control frame exists (1.42 s,
from 3 dB) and is used inside sessions, never for a connect: a caller does
not know how it is heard before the first answer, even when it connected to
the same gateway an hour ago (upstream measured per-peer memory for the
rung and left it off by default, `docs/EFFICIENCY-FOLLOWUPS.md`, A).

An unanswered caller keys five CALLs (3.3, 3.3, 13.2, 26.3 and 26.3 s of
audio, with waits of 8 to 50 s between them) and gives up after a little
over 200 s. During that time the operator is told nothing. A station on
another protocol revision, a station that is busy, a gateway that is not
there and a gateway that scans past all look the same: silence, for three
minutes.

### 4.4 The dialogue

A Winlink session is a dialogue of short lines (the B2F protocol), and
every change of direction costs transmissions. **Measured**
(`tests/sim/winlink_bench`, seconds from the CONNECT until both stations
are idle again; "check" has nothing to exchange; fixed-SNR rows are
deterministic, fading rows are medians of 10 seeds):

| channel (SNR in 3 kHz) | connect | banner | check | send 1 kB | receive 5 kB |
|---|---|---|---|---|---|
| 20 dB | 8.5 | 15.1 | 41.6 | 55.6 | 76.7 |
| 15 dB | 8.5 | 17.7 | 46.8 | 71.9 | 83.0 |
| 10 dB | 8.5 | 16.6 | 45.1 | 76.0 | 118.2 |
| 5 dB | 8.5 | 15.6 | 43.1 | 101.2 | 140.7 |
| 0 dB | 8.5 | 20.6 | 64.5 | 180.5 | 341.1 |
| −5 dB | 8.5 | 27.2 | 71.0 | 217.2 | 602.1 |
| −8 dB | 67.5 | 95.9 | 185.3 | 522.5 | 1361.5 |
| flat Rayleigh, mean 10 dB, 0.1 Hz | 8.5 | 16.6 | 55.0 | 111.0 | 196.4 |
| flat Rayleigh, mean 10 dB, 1 Hz | 8.5 | 16.6 | 45.1 | 104.3 | 154.3 |
| flat Rayleigh, mean 0 dB, 1 Hz | 8.5 | 20.6 | 64.5 | 231.2 | 522.8 |
| measured NVIS loss table | 8.5 | 40.9 | 194.2 | 504.1 | 485.0 (1 of 10 failed) |
| client heard at −8 dB, gateway at +15 dB | 67.5 | 95.9 | 178.8 | 549.6 | 372.4 |
| client heard at +15 dB, gateway at −8 dB | 30.0 | 46.8 | 95.5 | 167.4 | 1443.4 |

**Where the 41.6 s of an empty check go** (measured, `SIM_TRACE=1`; A is
the client, B the gateway; the simulator's clock starts at 1.0 s):

| # | who | from - to (s) | frame | airtime | carries |
|---|---|---|---|---|---|
| 1 | A | 1.00 - 4.74 | DATAC16 | 3.74 | CALL |
| 2 | B | 5.59 - 9.33 | DATAC16 | 3.74 | ACCEPT |
| 3 | A | 9.48 - 11.34 | short control | 1.86 | poll: "send" |
| 4 | B | 12.59 - 15.89 | QAM16C2 | 3.30 | the banner, 60 bytes in a 1183-byte frame |
| 5 | A | 16.74 - 20.04 | QAM16C2 | 3.30 | the client's lines, 82 bytes |
| 6 | B | 21.29 - 23.15 | short control | 1.86 | acknowledgement |
| 7 | A | 24.00 - 25.86 | short control | 1.86 | poll: "send" |
| 8 | B | 27.11 - 30.41 | QAM16C2 | 3.30 | "FQ", 3 bytes |
| 9 | A | 31.26 - 33.12 | short control | 1.86 | acknowledgement |
| 10 | A | 37.18 - 40.92 | DATAC16 | 3.74 | DISCONNECT |
| 11 | B | 41.77 - 42.41 | pattern | 0.64 | its acknowledgement |

Eleven transmissions for 145 bytes: 18.7 s of control frames, 9.9 s of data
frames, 0.6 s of pattern, 12.4 s with nobody keyed (30 %). The same split
for the other sessions (measured, one trace each):

| channel | session | total s | transmissions | control s | data s | silent |
|---|---|---|---|---|---|---|
| 20 dB | check | 41.6 | 11 | 18.7 | 9.9 | 30 % |
| 20 dB | send 1 kB | 55.6 | 14 | 18.7 | 23.1 | 24 % |
| 20 dB | receive 5 kB | 76.7 | 17 | 20.5 | 36.3 | 25 % |
| 5 dB | send 1 kB | 101.2 | 21 | 26.1 | 48.1 | 26 % |
| 5 dB | receive 5 kB | 140.7 | 23 | 24.2 | 88.5 | 19 % |
| 0 dB | check | 64.5 | 11 | 26.2 | 25.1 | 19 % |
| 0 dB | send 1 kB | 180.5 | 28 | 52.4 | 87.1 | 22 % |
| 0 dB | receive 5 kB | 341.1 | 37 | 59.8 | 233.0 | 13 % |

Upstream measured the same thing from another side
(`docs/EFFICIENCY-FINDINGS.md`, section 2): message traffic spends 23 to
69 % of its airtime on control frames and 17 to 44 % of the session in
silence, where a bulk transfer spends 7 to 24 % on control. Its follow-up
(`docs/EFFICIENCY-FOLLOWUPS.md`) names the connect (D), a short control
burst (E, since built: the 1.42 s frame of rows 3, 6, 7 and 9) and the
empty answer slot (G, upstream PR 603) as the levers. The trace adds where
the remaining seconds are, transmission by transmission:

**Arithmetic on the trace, not run** (each line is a design candidate of
proposal 42 and has to be measured in this bench when it is built):

| change | what it removes | seconds |
|---|---|---|
| the gateway's first lines ride in the keydown of its ACCEPT | row 3 and its two gaps | 3.3 |
| a station that has both an acknowledgement and data to send keys once | rows 6 and 7 and a gap | 5.8 |
| the hang-up is said in the last acknowledgement (row 9), answered by the pattern | the 4.1 s wait, row 10 and a gap | 8.7 |
| together | | 41.6 → about 24 |
| the two fixed guards measured per session instead of fixed for the slowest radio (upstream's own suggestion, FOLLOWUPS G) | up to half of the five gaps that remain | about 2, radio permitting |
| the CALL and the ACCEPT on the short frame to a gateway worked recently at a good SNR, the robust frame next if it fails | 3.8 of rows 1 and 2 | about 18 in all |

What cannot be removed at this layer: the dialogue's own turns. B2F
authenticates with a challenge in the gateway's banner and a response in
the client's first lines, so a check is at least gateway, client, gateway.
Fewer turns need the mail software's cooperation (section 8.2, C7).

### 4.5 Throughput

**Measured** (protocol simulator, one-way transfers including their turns,
bytes a minute; 64 kB: medians of 5 seeds; 8 kB: of 10):

| SNR in 3 kHz | 2300 Hz, 64 kB | 2300 Hz, 8 kB | 2750 Hz, 64 kB | 500 Hz, 8 kB |
|---|---|---|---|---|
| 20 dB | 15,300 | 15,460 | 17,790 | 3,670 |
| 15 dB | 15,390 | 12,840 | 17,580 | 3,560 |
| 12 dB | 8,420 | 6,530 | 10,070 | 3,560 |
| 10 dB | 8,610 | 5,840 | 10,900 | 3,300 |
| 7 dB | 4,300 | 3,920 | 4,310 | 3,060 |
| 5 dB | 4,380 | 3,690 | 4,390 | 2,650 |
| 3 dB | 1,450 | 1,390 | 1,450 | 2,200 |
| 0 dB | 1,500 | 1,320 | 1,500 | 1,250 |
| −3 dB | 1,350 | 1,250 | 1,350 | 340 |
| −5 dB | 610 | 570 | 610 | 0 |
| −10 dB | not finished within the bench's limit | 280 | not finished | 0 |

On flat Rayleigh fading (8 kB, 2300 Hz, medians of 10 seeds; fade rate
0.1 Hz / 1 Hz): mean 20 dB 8,570 / 15,460; 15 dB 5,620 / 5,820; 10 dB
2,790 / 3,230; 5 dB 990 / 1,180; 0 dB 580 / 720; −5 dB 0 / 390.

Three things stand out.

**The hole.** From 3 dB down to −3 dB the 2300 Hz session delivers 1,350 to
1,500 bytes a minute: at 3 dB a 500 Hz session is faster than a 2300 Hz
one. (Part of the 3 dB row is the simulator: its decode point for DATAC1 is
5 dB, near the fading threshold; on white noise the rung is allowed from
3 dB. The hole is real from about −1 to 3 dB on white noise and to 5 dB on
fading.) The rungs, with the share of the channel's capacity each uses at
its own threshold (**arithmetic**: bit rate over 3000·log2(1 + SNR)):

| rung | bytes | s | bit/s | allowed from | share of capacity |
|---|---|---|---|---|---|
| MFSK (floor) | 98 | 13.5 | 58 | works to about −13 dB | 27 % |
| MFSK 2 kHz | 98 | 6.95 | 113 | −6.5 dB | 13 % |
| PSK3 | 133 | 4.30 | 247 | −3 dB | 14 % |
| DATAC3 | 126 | 3.82 | 264 | −1 dB | 10 % |
| DATAC1 | 510 | 4.81 | 848 | 3 dB | 18 % |
| DATAC17 | 1184 | 5.90 | 1,605 | 5.5 dB | 24 % |
| QAM16C2 | 1183 | 3.30 | 2,868 | 11.5 dB | 24 % |

DATAC3 is 7 % faster than the rung below it and 3.2 times slower than the
rung above. It is a 560 Hz signal in a 2300 Hz session. **Measured**
(scratch build with DATAN1, 243 bytes in 4.6 s, in DATAC3's place and the
rung's threshold left alone; 8 kB one way, bytes a minute, medians of 10
seeds, stock → experiment): −2 dB 1,183 → 1,250; −1 dB 1,183 → 1,181;
0 dB 1,317 → 1,190 (0.90: the simulator decodes DATAN1 from 1 dB and the
rung is still allowed from −1); 1 dB 1,401 → 2,162 (1.54); 2 dB 1,351 →
1,947 (1.44); 3 dB 1,390 → 2,037 (1.46); 4 dB 1,401 → 2,037 (1.45); 5 dB
3,693 → 3,585 (0.97); fading with a 5 dB mean 1,179 → 1,616 at 1 Hz and
990 → 1,359 at 0.1 Hz (1.37 both). DATAN1 fills about half the hole. A rung
table is part of the wire protocol (both ends map a 3-bit level to a mode),
so this needs the link contract; an eighth rung can use level 7, which is
free.

**The ceiling.** Above 15 dB nothing is gained: the top rung is 16-QAM.
Upstream knows (FOLLOWUPS, F).

**Fading.** At the same mean SNR, flat fading at 0.1 Hz delivers 48 % of
the steady figure at 10 dB and 27 % at 5 dB. In the simulator a frame is
judged by the SNR of its own moment and a frame that fails is lost whole.

**The yardstick.** The only published comparison of the modems Winlink uses
is T. Whiteside's (N5TW) series of 2020 on a hardware channel simulator.
The owner supplied the news page of its edition of 5 July 2020, whose chart
("performance versus SNR, MPG", bytes a minute, read off the chart) gives
VARA HF 2300 about 25,000 at 20 dB, 21,500 at 15, 11,500 at 10, 5,000 at 5,
2,800 at 0; PACTOR 4 about 30,500, 28,000, 22,000, 13,500, 5,000; ARDOP
2000 about 4,000, 3,300, 2,300, 1,500, 1,000. Upstream's
`docs/CHANNEL-MODEL.md` reads the edition of 2 November 2020 and gives VARA
HF 2300 on the same kind of channel 1,570 bit/s at 20 dB, 870 at 15, 400 at
10, 170 at 5, that is 11,800, 6,500, 3,000 and 1,300 bytes a minute. The
two readings of the same modem on the same nominal channel differ by a
factor of two at 20 dB and of four at 5 and 10 dB, as if the SNR axis had
moved by about 10 dB between editions. Neither report could be read for
this audit (the site refuses automated readers), so which convention each
uses is **not known**. The consequence is large: against the November
figures Mercury carries about twice what VARA does at 5 to 10 dB
(upstream's conclusion in `docs/EFFICIENCY-FINDINGS.md`); against the July
chart, about half. The operator's on-air impression, "equal to ARDOP",
agrees with neither, and is of sessions where the dialogue's cost
(section 4.4) weighs more than the modem's speed. Section 11 says how to
settle it with an open modem as the transfer standard.

### 4.6 Links that are not the same both ways

A low-power client and a gateway with an amplifier and a beam; or equal
stations with different local noise. Each direction already chooses its own
rung (the receiver asks for it). **Measured**, the client heard below the
control mode's reach and the gateway at +15 dB, receiving 5 kB
(`traces/asym_-8_15-recv_5000.txt`; "−8 dB" is the simulator's level, whose
decode point for the control mode is −7 dB; the real frame reaches about
−12 dB on white noise, so read it as "a client only the floor carries"):

- The connect takes 67.5 s: two DATAC16 CALLs that do not arrive, a wait,
  then an MFSK CALL of 13.5 s, answered by an MFSK ACCEPT of 13.5 s
  although the client hears the gateway at +15 dB.
- The client then asks the gateway for the second-lowest rung and climbs
  one rung per round: 2 kHz MFSK, PSK3, DATAC3, DATAC1, DATAC17, QAM16C2.
  Six rounds, each paid with a 13.5 s control frame from the client: about
  130 s before the strong direction runs at its speed.
- Every control frame of the client's is a 13.5 s MFSK frame that carries
  14 bytes in a 98-byte payload. Fifteen of them: 202 s of a 372 s session.

The second point is an inference in the caller's connect
(`fsm_calling`, `datalink_arq/arq_fsm.c`): an ACCEPT that arrived on MFSK
in answer to a CALL on MFSK is taken as "I do not hear the control mode",
and the session starts on the floor in both directions. On this link the
ACCEPT itself says otherwise: it carries the SNR at which the gateway heard
the CALL (−8 dB), and the caller measured the ACCEPT at +15 dB. The
transmitter is weak; the receiver is fine.

**Measured** (scratch build: that one condition, taken as a weak transmitter
when the callee reports the CALL below 0 dB and the ACCEPT is read at 6 dB
or more; medians of 10 seeds):

| link (client heard / gateway heard) | check | send 1 kB | receive 5 kB |
|---|---|---|---|
| −8 / +15 dB, stock | 178.8 | 549.6 | 372.4 |
| −8 / +15 dB, experiment | 158.0 (0.88) | 436.4 (0.79) | 244.8 (0.66) |
| −10 / +20 dB, stock | 178.8 | 549.6 | 372.4 |
| −10 / +20 dB, experiment | 155.4 (0.87) | 433.8 (0.79) | 242.2 (0.65) |
| −5 / +10, +15 / −8, −8, 0, +15 dB, fading 0 dB | unchanged | unchanged | unchanged |

Upstream put that inference there for a reason (a control mode that fails
at a good SNR on some paths), so this is a candidate to build behind a
switch and try on real modems, not a correction to apply. What remains
after it is the first and third points: 67.5 s to connect and 13.5 s per
control frame (section 8.2, E).

### 4.7 Fading and repeats

A frame that fails its check is discarded; the next copy starts from
nothing. Upstream measured Chase combining at the modem ("about 3 dB per
doubling in AWGN, more under fading; roughly half the frames rescued at the
cliff where single-shot delivers none", `docs/HARQ-FINDINGS.md`) and names
the missing half in FOLLOWUPS B: the session does not say which frame a
repeat repeats. This fork measured sending a code in instalments at code
level (proposal 28: within 0.35 to 1.1 dB of an ideal code of each rate, a
smooth rate under the cliff). Neither is in a session. Both also fill the
hole of section 4.5 from the other side: a DATAC1 frame topped up with more
parity is a rung between DATAC3 and DATAC1 without a new mode.

### 4.8 Many callers

Section 9 and proposal 40. In one paragraph: stations that cannot hear each
other all hear the gateway; today the gateway says nothing they can read;
each caller guesses when the channel is free, holds 180 s when it hears
somebody else's connect, and otherwise transmits over sessions it cannot
hear. On the air a third station that had heard two others connect then
called over their session for three minutes with 13 and 27 s CALLs
(upstream's tracker).

### 4.9 Hanging up

12 s on a perfect link (rows 9 to 11 of the trace): an acknowledgement, a
wait of 4 s, a DISCONNECT on the slow control mode, the pattern that
answers it. The gateway cannot take the next caller until it is over.
Upstream already replaced the DISCONNECT's answer by a pattern; the
DISCONNECT itself and the wait before it remain.

### 4.10 Releases that do not talk to each other

- The CALL and the ACCEPT carry a 2-bit revision (`ARQ_CONNECT_MINOR`,
  `arq_protocol.h`). It is at 3, the last value, and equal to the minimum a
  station accepts: the next wire change has nowhere to go.
- A station ignores the connect frames of an older revision. The operator
  of either station is told nothing.
- The ACCEPT has spare bytes, but a station drops an ACCEPT in which any of
  them is not zero (`arq_protocol_parse_accept`), so nothing can be added
  there for today's stations. Upstream met this wall when it tried to
  negotiate compression (FOLLOWUPS, "Two more": "the capability vector
  needs the ACCEPT's zero-checked bytes 10-13 back by a rule change of its
  own").
- **Measured** (`caps/tail.c`): the CALL's callsign field is 10 bytes, the
  arithmetic code of a callsign takes 3 to 7 of them, the builder zeroes
  the rest and the decoder never looks at them: 20,000 random tails for
  each of ten callsigns all decoded to the right callsign. A CALL can
  therefore carry 3 to 7 bytes that deployed stations do not see, and a new
  station reads zeros from an old one. The session's seed is not derived
  from the CALL's bytes (`car_seed`, `arq_fsm.c`), so a tail does not
  change it.
- All eight frame types are taken (`modem/framer.h`); type 7's extension 31
  is an escape with a sub-type byte, which is the room for new public
  frames.
- Found on the way: a callsign with a "/" (EA8/W1ABC, W1ABC/MM) cannot be
  encoded at all ("Unknown symbol: /"), so such a station cannot call.

### 4.11 Staying up

"Subject to restarts" is not something this audit could measure: there are
no logs from the operator's station yet. What can be said from the
repository: most gateways run Windows, and CI builds the Windows binary but
never runs it; there is no long soak test on any platform.

### 4.12 The ecosystem

Mercury reaches Winlink by presenting another product's command interface,
and gateways that run it are listed as that product. A client cannot choose
"Mercury" in the software it uses. This is outside the modem; it is in the
plan because nothing else matters to an operator who cannot select the
mode.

## 5. What the code already has and does not use

| piece | where | state today | what the plan uses it for |
|---|---|---|---|
| Tone patterns: 16 symbols of 40 ms on 32 tones, a streaming detector that costs about 1 % of a core | `modem/mfsk/mfsk.c`, `mfsk_sync.c` | used for the session's ACK and BREAK | the knock, its answer, "window open" |
| A hail pattern, with an optional 4-symbol suffix that is a hash of a callsign | `mfsk_generate_hail_pattern`, `mfsk_set_hail_target`, `modem/mfsk/mfsk.h` | generated and detected; no live path sends one | the knock addressed to one gateway |
| A keydown header (NAV): one of 12 patterns that says how long the keydown lasts, 2 to 32 s | `mfsk_nav_tones`, `mfsk_nav_class_ms`; `car_wants_nav`, `datalink_arq/carousel.c`; `arq_note_rx_nav`, `arq.c` | implemented at both ends, measured (0 false headers in 4 h of noise and on 420 data frames, no class taken for another, 97 to 99 % at −12 dB), and switched off inside sessions since October 2026 because the turn rules already keep the two ends apart and it cost 0.7 s a keydown. The commit keeps the setters "for a station that warns third parties". A station outside the session ignores a header (`arq_note_rx_nav` acts only on a session of its own) | the gateway's public "busy until" for stations that cannot read the session |
| PENDING to the host as soon as a decoder locks, repeated while it lasts, CANCELPENDING when the frame was not a CALL for us | `arrival_hold`, `arq.c` | in use | PENDING on a knock |
| A caller takes an ACCEPT at any moment while it is calling, with no window in time | `fsm_calling`, `arq_fsm.c` | in use | a gateway can answer a CALL it decoded while it was busy, later, and today's callers connect |
| A caller that hears somebody else's connect holds its CALLs for 180 s plus 0 to 30 s, and again on each further ACCEPT or CALL it hears | `ARQ_CALL_RIVAL_HOLD_MS`, `call_held_for_rival` | in use | a gateway can keep today's callers quiet during a long session by letting them hear a connect frame again |
| A one-frame station message, on the control mode or the floor, handed to the host by every station that hears it; extension 31 escapes to a sub-type byte | `PACKET_TYPE_STATION`, `modem/framer.h`; `docs/CAROUSEL-SPEC.md` | used for a position beacon | the queue's public frames; one-frame messages |
| A broadcast file carousel on a fountain code (RaptorQ), with authentication | `datalink_broadcast/` | used by another application | bulletins to many stations with no acknowledgements |
| 3 to 7 free bytes in every CALL | `arq_protocol_build_call`; `caps/tail.c` in the results | zero, ignored by every deployed decoder | capabilities |
| Level 7 of the 3-bit rung field | `decode_ctl`, `carousel.c` | dropped as corrupt by today's stations | an eighth rung or an escape, once negotiated |
| DATAN1, 243 bytes in 4.6 s from 0 dB | `LADDER_500` | a BW500 rung only | the missing rung of the 2300 Hz ladder |
| Chase combining in the OFDM receive path | upstream's `docs/HARQ-FINDINGS.md` | off, not driven by the session | proposal 04 |
| Small backlogs travel on the shortest rung; polls ride inside data keydowns | `g_short_rung`, inline polls, `carousel.c` | in use | the turn economy starts from here, not from zero |

## 6. What others did, and where it lands

"From memory" marks what was written from the author's knowledge of the
system and not checked against its specification for this document. Check
before relying on a detail; the mechanism itself is well known in each
case.

| field or system | mechanism | the problem it solved there | where it lands here |
|---|---|---|---|
| Cellular random access (LTE, NR) | a short preamble in announced slots, answered by a grant; identity only afterwards; collisions resolved by the base station (from memory) | thousands of terminals that cannot hear each other asking one base station for service | knock windows and grants (40) |
| Cellular overload control | the base station broadcasts which classes may try, and a back-off (access class barring; from memory) | a cell that everybody calls at once after a disaster | "queue full: priority only", told by the gateway (40) |
| Cellular paging and wake-up signals | a receiver that sleeps most of the time wakes on a signal far cheaper to detect than a message (from memory) | battery; the same geometry as a scanner that is elsewhere most of the time | the knock (36) |
| ALE, second generation (MIL-STD-188-141) | a scanning call lasts as long as the called station's scan cycle (from memory) | a receiver that scans several channels | the knock train's length (36) |
| ALE, third generation (STANAG 4538) | stations scan in step with a shared clock, so a caller knows where the other listens (from memory) | long scanning calls | computed hops (36, phase 2) |
| HFDL (ARINC 635), aircraft data link on HF | each ground station sends a squitter every 32 s that assigns the 13 slots of the frame to aircraft and leaves some for random access (frame and slot count checked against a published description) | aircraft that do not hear each other, on HF, sharing a few ground stations | proof that a coordinated scheme works on HF with hidden stations (40) |
| 802.11 | every frame carries how long the exchange will last, and a station that hears it stays quiet (the NAV); a clear-to-send from the access point silences stations hidden from the sender | hidden stations | the gateway's keydown header (40) |
| Satellite and cable access (DAMA, DOCSIS) | terminals ask in short contention slots; the hub assigns; later requests ride inside data (from memory) | a hub that hears all, terminals that hear only the hub | queue and grants (40); control riding with data (42) |
| Trunked radio (MPT 1327) and RFID (Gen2) | the controller announces how many contention slots follow and adapts the number to the collisions it saw (from memory) | an unknown number of callers | the window's slot count follows the load (40) |
| Human traffic nets | a net control station calls for emergency and priority traffic first, lists who checked in, and calls them in order; four precedences (from memory: emergency, priority, welfare, routine) | exactly this problem, solved by voice for ninety years | the whole of proposal 40 is an automatic net control |
| WSJT-X "Fox and Hound" | one sought-after station answers several callers in one transmission; callers spread over the audio band (from memory) | hundreds of callers, one station | knocks in several parts of the passband; one public frame that answers several stations (40) |
| PACTOR "memory ARQ" (1991) | the receiver adds up the repeats of a packet that failed (from memory) | fading on HF | soft combining (04) |
| Cellular hybrid ARQ | the first transmission carries little redundancy, more is sent only on failure, the receiver keeps everything | the same, with rate adaptation for free | redundancy in instalments (28) |
| TCP, DOCSIS | an acknowledgement waits a moment to ride on data going the same way | one packet per event | one transmission per turn (42) |
| TCP Fast Open (RFC 7413), QUIC 0-RTT, cellular early data | data in the first flight of a connection to a peer met before | a round trip per connection | the banner in the ACCEPT's keydown; one-frame messages (42, 40) |
| QUIC (RFC 8999, RFC 9000), TLS (RFC 8701) | a few bits promised never to change; an explicit answer to an unknown version; unused values exercised so that they stay usable | protocols that could not be changed once deployed | the link contract (41) |
| Header compression with a static context (SCHC, RFC 8724), performance-enhancing proxies (RFC 3135) | both ends hold the fixed parts of a dialogue and send only what varies | chatty protocols on slow links | the mail dialogue's fixed lines (42, later) |
| Queueing theory | serving the shortest job first minimises the mean wait; ageing keeps long jobs from starving | any single server with a queue | the gateway's order of service (40) |
| Fountain codes (RaptorQ, RFC 6330), broadcast datacasting | a file sent as an endless stream of coded pieces; any sufficient set rebuilds it; no return path | one-to-many delivery | bulletins (40) |
| Public warning systems (cell broadcast) | short pre-defined messages to everybody, apart from the loaded traffic channels (from memory) | a network congested exactly when warnings matter | one-frame messages and bulletins (40) |

What does not transfer, and why: schemes that need the stations to hear
each other (pure carrier sense is what Mercury does today, and section 9
shows where it ends); schemes that need full duplex or fast turnarounds
(an SSB radio turns in tens to hundreds of milliseconds, so slots of a
second, not of a millisecond); schemes that assume a common clock at every
terminal (in an emergency the gateway's own transmissions are the only
clock everybody has).

## 7. Principles

1. **Shorter than the listener's window.** Whatever asks for attention is
   several times shorter than the time the listener is there.
2. **The station everyone hears coordinates.** Callers do not guess; the
   gateway says: busy until when, who is next, when to ask.
3. **One transmission per turn.** No keydown carries control alone when
   data is going the same way.
4. **An answer costs what its content is worth.** One bit is a 0.64 s
   pattern; 14 bytes are not a 13.5 s frame.
5. **No received energy is thrown away.**
6. **Negotiate everything, break nothing, never answer with silence.**
7. **Each direction is its own link**, from the first frame.

Two rules of upstream's that the plan keeps as they are: patterns carry
state that needs no address (wake up, busy, go on, window open) and coded
frames carry anything addressed, with repetition supplying the diversity a
short pattern lacks (`docs/MFSK-PORT.md`); and no constant of the carousel
is changed without the measurement that sets it.

## 8. The plan

### 8.1 Shared machinery

Five pieces serve several workstreams each. They are the reason the
elements work together instead of side by side.

| piece | what it is | used by |
|---|---|---|
| M1. The public pattern layer | the knock, with an identifier where it asks for service, and its answer: the existing patterns, given public meanings | scanning (A), access (F), discovery (H) |
| M2. The link contract | capabilities in the CALL's tail, answered in the ACCEPT; a short list of things that never change | every negotiated item of C, D, E and F |
| M3. The gateway as coordinator | the grant (a public coded frame with the gateway's callsign), its memory of who asked, and the modem tuning the radio | access (F), one-frame messages, bulletins |
| M4. The soft stores | a failed frame's soft values kept and named, so that a repeat or more parity can be added to them | combining (04), instalments (28), search over stored audio (32) |
| M5. The harness | scan bench, session bench with its trace, access model, pattern probe; next an open modem as a yardstick and a test with several real callers | every claim |

### 8.2 Workstreams

Kinds: **local** (one station changes, works with any peer), **both ends**
(a new element on the air that today's stations ignore; useful only when
both have it; a switch, off by default), **negotiated** (changes frames
between two stations; needs M2).

**A. Being heard by a gateway that scans (proposal 36)**

| item | kind | basis | to measure with |
|---|---|---|---|
| A1. A train of knocks before the CALL; the gateway reports PENDING on a knock | both ends | patterns measured (section 4.2); capture by geometry (arithmetic) | `scan_bench` with both binaries: connected within 30 s at 4 channels of 4 s and of 3 s; target 95 % |
| A2. The gateway answers a knock with a pattern: the caller stops knocking and calls, or knows after two cycles that nobody heard | both ends | arithmetic: half a cycle saved on average; the first "nobody there" after about 30 s instead of 200 | the same bench; false answers per hour |
| A3. For today's gateways: fast CALLs spread over the scan cycle with a varied interval, instead of two and then long frames | local | the trials connect only on CALLs 1 to 3; the fixed schedule repeats the same wrong moment | `scan_bench`, `CALLER_INI`; may prove small; cheap to find out |
| A4. The knock carries the gateway's hash (the existing hail suffix) where several gateways share a frequency | both ends | upstream measured the suffixed pattern (`docs/MFSK-PORT.md`) | false holds per hour with other knocks on the channel |
| A5. The detector on recordings of real bands | measurement | none yet | section 11; decides whether A1 can be on by default at a gateway |
| A6. Hops both ends can compute | host software too | proposal 36, phase 2 | later |

**B. The link contract (proposal 41)**

| item | kind | basis |
|---|---|---|
| B1. The caller's capabilities in the last bytes of the CALL's callsign field; the callee answers in the ACCEPT's spare bytes only to a caller that announced it reads them | local at each end; today's stations see nothing | measured: the tail is ignored (section 4.10) |
| B2. A written list of what never changes in the connect frames | specification | QUIC's invariants |
| B3. A station that decodes a connect frame of another revision tells its operator and its host who called and why it did not answer | local | today: silence |
| B4. The last releases' binaries against the current one, in CI | test | W7OWO's "not backwards compatible" |
| B5. Callsigns with "/" | upstream bug | section 4.10 |

**C. Turn economy (proposal 42)**

| item | kind | basis (section 4.4) |
|---|---|---|
| C1. The callee's first data in the keydown of its ACCEPT | negotiated | 3.3 s per session (arithmetic) |
| C2. Acknowledgement and data in one keydown | negotiated | 5.8 s per change of direction (arithmetic) |
| C3. The hang-up said in the last acknowledgement | negotiated | 8.7 s per session (arithmetic) |
| C4. Guards measured per session, with a floor | negotiated | upstream's FOLLOWUPS G; about 2 s per session (arithmetic) |
| C5. A few bytes of data inside a control frame (the dialogue's 3 to 5 byte lines) | negotiated | a 3-byte line rides a 3.3 s frame today |
| C6. The CALL on the short control frame to a station worked recently at a good SNR | local for the CALL (the callee's control decoder already hears both frames, `arq_protocol.h`); the ACCEPT's mode negotiated | 3.8 s per session (arithmetic) |
| C7. The mail dialogue's fixed lines compressed against a shared context | negotiated; research | the banner and the client's lines are mostly constant text |

**D. Throughput**

| item | kind | basis |
|---|---|---|
| D1. The missing rung: DATAN1 as a level of the 2300 Hz ladder, with its own measured threshold | negotiated (a rung table is wire format) | measured: 1.44 to 1.54 times from 1 to 4 dB (section 4.5) |
| D2. Soft combining of repeats in a session (04), then instalments (28) | negotiated | upstream's HARQ findings; proposal 28's code-level measurement; fills the hole and softens fading |
| D3. What a station learned about a peer kept between sessions (upstream's candidate A, measured there with mixed results) | local | reused by C6 and E2, where a wrong memory costs one short frame |
| D4. A rung above 16-QAM | new waveform | upstream's F; only matters above 15 dB |

**E. Links that are not the same both ways**

| item | kind | basis (section 4.6) |
|---|---|---|
| E1. At the connect, a weak transmitter is told from a deaf receiver by the SNR the callee reports | local | measured in a scratch build: 0.88, 0.79, 0.66 of the session's time |
| E2. Call on the floor at once when the last contact with this station needed it | local, with D3 | arithmetic: about 40 s of a 67.5 s connect |
| E3. The CALL says how the caller last heard the callee, so that the ACCEPT comes on a frame that fits | negotiated | arithmetic: 10 s |
| E4. A short control frame for the floor: 14 bytes at the floor's energy per bit in about 3 s, not in a 98-byte frame of 13.5 s | negotiated; modem work | arithmetic: 15 frames of 13.5 s are 202 s of the 372 s session; at 3 s each, 45 s |
| E5. A bandwidth ceiling per direction | negotiated | not measured; the rungs already differ per direction |

**F. Many callers: the access protocol (proposal 40)**

One design (section 9.6): a calling frequency, identified knocks, grants
that name the gateway and a working frequency close by.

| item | kind | basis |
|---|---|---|
| F1. The model with several gateways and a calling frequency | measurement | done (section 9.7): the protocol doubles the traffic of blind calls; sharing the calling frequency adds what knowing the best gateway would |
| F2. The knock with a short random number (10 bits), and how well a gateway reads it | both ends | arithmetic for the length; reading a symbol at the floor not measured |
| F3. The grant (gateway callsign, the number, offset, who else waits), the move, the return | both ends; the modem tunes the radio | section 9.6; proposal 24 for the move |
| F4. Order of service: priority by its own pattern, then the shortest session with a credit for waiting; a poorly heard client left a while to a better-placed gateway | gateway | model: priority median 225 s against 705 s; weak and strong stations wait alike |
| F5. Mercury's own host interface for this mode: one connection of framed messages, reached by a name (a Unix-domain socket) or handed down by the host that starts the modem, and over the network by the existing WebSocket, announced by mDNS and authenticated; no fixed port numbers; an open-source client and gateway host | host software | the legacy interface has no notion of a move, and its four fixed, unauthenticated ports collide (proposal 40, "The host interface of Mercury mode") |
| F6. A message that fits one frame sent in place of the CALL | both ends, and software at the gateway | model: 32 against 19 an hour with half the messages short; 50 against 17 at twice the load |
| F7. Bulletins by the broadcast carousel on a working frequency | both ends | nothing to acknowledge |

Not pursued (reasons in proposal 40): the gateway's memory of calls
decoded while busy, knock windows on the session's own frequency, a
"busy" header on session keydowns.

**G. Staying up**

| item | kind |
|---|---|
| G1. CI runs the Windows binary (two instances, one session), not only builds it | test |
| G2. A soak test: days of sessions with the faults a station sees (the host disconnects, the audio device stalls, the radio does not key) | test |
| G3. On an abnormal exit, the last minutes of the log are kept where the operator finds them | local |
| G4. The host command interface under the fuzzer that already runs on the frames (`docs/FUZZING.md`) | test |

**H. Yardstick, discovery and ecosystem**

| item | kind |
|---|---|
| H1. An open modem (ardopcf) through this project's channel simulator, as a transfer standard to the published comparisons | measurement |
| H2. Several real callers and one gateway on a simulated channel where some do not hear others | test; validates the access model |
| H3. A heard list: every station keeps who it heard, when and how strongly, from public headers and station frames, across sessions | local |
| H4. The session benches run with the real modem in the integration harness | measurement |
| H5. A way to select Mercury by name in the mail software | a conversation with upstream and the Winlink team, not code here |

### 8.3 Order

**Phase 0: measure (no behaviour change).** Done in this change: the scan
bench, the session bench and its trace, the access model, the pattern
measurements. Next, in parallel with phase 1: A5, H1, the questions for the
gateway operator (section 11), B4, G1.

**Phase 1: what works with today's stations.**

1. **A1 and A2, the knock.** It answers the complaint that started this
   audit, its physical basis is measured, the pieces exist (pattern
   transmit, streaming detector, PENDING on a lock), and it lets an
   operator set the same stay for Mercury as for every other mode. A
   station that does not know the knock ignores it.
2. **E1, the asymmetric start.** Four lines, measured at 12 to 34 % of the
   session's time for low-power stations in the simulator, nothing on the
   air changes. Needs a switch, a test, and one check on real modems (the
   SNR an MFSK frame reports at a high level).
3. **B3, never silence**: local, small, visible to operators. And **F1**,
   the model of the access protocol with several gateways, which costs
   no code in the modem and fixes the protocol's three times.
4. **G1**, because a restart undoes everything else.

**Phase 2: negotiated.**

5. **B1 and B2, the link contract.** Nothing after this line ships without
   it. It also ends the breaks between releases, the third complaint.
6. **C1, C2, C3**: the empty check from 41.6 s towards 24 s.
7. **D1**, the missing rung, then **D2** (04, then 28).
8. **F2 to F5**, the access protocol, as one piece of work with no
   intermediate scheme; **F6** and **F7** on top of it.
9. **E3, E4, C4, C5, C6.**

**Phase 3: research.** A6, C7, D4, proposal 35 (a gateway that hears
several narrow sessions at once: its obstacles are in that proposal, and
this audit adds none), proposal 31 (the deep floor).

Why this order: the first two steps are the largest measured or
geometry-certain gains for the least code and need no agreement with
anyone; the contract is cheap, and everything that changes frames waits
behind it, so it comes before the first of them; coordinated access gives
the most under load but only between stations that have it (section 9),
so it is built once, as the owner decided: one protocol, after the
contract, with its model first.

### 8.4 Targets

Targets to steer by. Each is to be replaced by a measurement as its item
lands.

| what | today | target | by |
|---|---|---|---|
| calls connected within 30 s, gateway scanning 4 channels of 4 s | 4 of 8 (measured) | 95 % | A1, A2 |
| the stay a gateway operator sets for Mercury | 15 s (W7OWO) | the same as for the other modes | A1 |
| first "nobody is answering" told to the operator | after about 200 s | after two scan cycles | A2, B3 |
| connect on a good link | 8.5 s | 5 s to a station worked recently | C6 |
| empty mail check on a good link | 41.6 s | 24 s, then under 20 s | C1 to C4, C6 |
| low-power client (floor one way, +15 dB the other), receive 5 kB | 372 s | 245 s (E1, measured in the simulator), then under 150 s | E1 to E4 |
| 8 kB at 1 to 4 dB | 1,350 to 1,400 bytes a minute | 2,000 | D1 |
| 8 kB on flat fading, mean 10 dB | 2,790 bytes a minute | 4,000 (an estimate from upstream's combining figures, to be measured) | D2 |
| messages an hour, 16 stations that do not hear each other, one gateway | 13 (model) | 25 | F2 to F4 |
| priority message's median wait, same load | 705 s (model) | under 240 s | F4 |
| two stations of different releases | silence | a session, or a reason shown on both sides | B1 to B4 |
| restarts in a three-day soak, Linux and Windows | not measured | none | G1, G2 |
| the factor to VARA and PACTOR at a given SNR | unknown within a factor of four | known within 2 dB of SNR axis | H1 |

## 9. Many callers: access in an emergency

### 9.1 The problem

The owner's report: in a major emergency the band fills, many clients call
the few gateways they can reach, on few frequencies, and passing a message
becomes almost impossible. The commercial modem most gateways run fails
there as well. Nothing in this document measures that modem under load;
the statement about it is the owner's, from the field.

Why it happens, in this modem's terms. Stations in a skip zone do not hear
each other, so listening before transmitting protects nobody: a caller
hears a free channel while another client is in the middle of its keydown.
What every one of them does hear is the gateway. Today the gateway tells
them nothing: a session's frames are seeded per session and a third station
cannot read them. A caller that happened to hear the connect of another
station holds its CALLs for 180 s plus 0 to 30 s, a guess at how long the
session lasts; a caller that did not hear it transmits over the session.
The CALL that wins is the strongest, every time, so the weak station (often
the one in trouble) waits longest. And every message costs a whole session:
41.6 s for nothing, 55 to 520 s for 1 kB (section 4.4).

This is the hidden-station problem with one receiver that everybody hears.
Cellular networks, HFDL, satellite networks and voice nets all have that
shape, and all solve it the same way: the station everybody hears says who
may transmit and when.

### 9.2 The idea on one frequency

The form that was modelled. The form to build is section 9.6, which
moves the requests to a frequency of their own; the roles are the same.

The gateway becomes an automatic net control. In the order a station meets
it:

1. **The gateway's keydowns say "busy until".** In a session the gateway
   puts the existing keydown header in front of its transmissions. A
   station that hears one knows a session is running even though it cannot
   read it, and does not call until the gateway has been quiet for longer
   than the longest turn of a client (a keydown is capped at 30 s), or
   until the gateway opens a window. This is the clear-to-send of 802.11
   done with a pattern Mercury already has. It protects the client's
   keydowns, which the caller cannot hear.
2. **Requests go in windows the gateway opens.** After a session, and
   inside a long one at intervals, the gateway sends a "window open"
   pattern and listens for a few slots of one second. A station with
   traffic sends a knock (0.64 s) in a slot and a part of the passband it
   picks at random. Priority traffic has its own slots at the front, or
   its own pattern.
3. **The gateway answers everybody at once.** One public frame says which
   slots it heard, in which order it will serve them, how long the queue
   is, and whether only priority may knock now. A station whose knock is
   in the list stays silent until it is called. One whose knock is not
   knocks in the next window.
4. **The gateway calls each station in turn.** The called station sends
   its CALL, which carries its callsign, and the session goes on as today.
   Two stations that picked the same slot both answer; the ACCEPT names
   one; the other goes back to step 2. That is the four-step random access
   of cellular.
5. **A message that fits one frame needs no session.** The station sends
   it in a station frame in its turn; the gateway's next public frame
   acknowledges it. About 100 to 126 bytes, which is a status report, a
   request for help, a welfare line. Software at the gateway turns it into
   mail.
6. **What everybody needs goes out once.** Bulletins are sent by the
   broadcast carousel in idle time, with a fountain code and no
   acknowledgements.
7. **Fairness and abuse.** The queue is served in order of arrival within
   a class, so a weak station waits as long as a strong one. Priority is
   limited per callsign and per hour, and the gateway's log of who claimed
   it is public. A long session yields at its next block boundary when a
   priority knock is heard; it is not cut in the middle of a frame.

For stations of today, a bridge that changes only the gateway: it
remembers the CALLs it decoded while busy and answers them when it is
free (a caller takes an ACCEPT at any time while it is calling), and it
lets today's callers hear a connect frame again during a long session, so
that they keep holding.

### 9.3 What a model says it is worth

`utils/access_sim.py` is a queueing model: stations with messages arriving
at random, one gateway, session times taken from the session bench, the
call schedule of the code. It does not run the modem. Stations hear the
gateway always and each other with probability 0.2. Their SNRs are drawn
from 20, 10, 5, 0 and −5 dB (15, 25, 25, 20 and 15 %), which makes the mean
session 121 s, so one gateway can serve about 30 messages an hour at best.
Each station has two messages an hour, one in ten priority. Ten seeds of
six hours a row.

| stations (offered an hour) | scheme | delivered an hour | median wait, s | 90 % within, s | priority median, s | airtime useful / lost | transmissions a message |
|---|---|---|---|---|---|---|---|
| 4 (8) | today | 7.9 | 128 | 446 | 132 | 0.25 / 0.03 | 1.7 |
| | gateway remembers | 8.2 | 122 | 361 | 133 | 0.26 / 0.01 | 1.4 |
| | coordinated | 8.2 | 142 | 274 | 142 | 0.27 / 0.00 | 2.1 |
| 8 (16) | today | 14.4 | 428 | 3,075 | 409 | 0.42 / 0.27 | 6.2 |
| | gateway remembers | 14.9 | 323 | 1,433 | 302 | 0.45 / 0.14 | 3.2 |
| | coordinated | 15.1 | 197 | 489 | 176 | 0.52 / 0.00 | 2.2 |
| 16 (32) | today | 13.3 | 720 | 7,837 | 705 | 0.29 / 0.55 | 19.8 |
| | gateway remembers | 17.5 | 679 | 6,088 | 1,092 | 0.40 / 0.51 | 11.2 |
| | coordinated | 26.8 | 1,255 | 4,064 | 225 | 0.89 / 0.01 | 2.5 |
| 32 (64) | today | 15.0 | 857 | 6,118 | 1,497 | 0.27 / 0.54 | 32.0 |
| | gateway remembers | 15.0 | 523 | 7,878 | 1,059 | 0.27 / 0.59 | 27.7 |
| | coordinated | 30.3 | 2,354 | 9,657 | 221 | 0.90 / 0.02 | 3.3 |

Reading it:

- **Light load: nothing to gain.** With four stations all three deliver
  everything, and coordination adds a few seconds to the median.
- **Overload: today's scheme collapses, the coordinated one does not.**
  From 16 stations today's gateway delivers 13 to 15 messages an hour
  however many are offered, and more than half of all airtime is calls
  that fail and sessions they damage (20 to 32 transmissions for each
  message delivered). The coordinated gateway works at its ceiling: 27 to
  30 an hour, 1 to 2 % of airtime lost, 6 % spent on its own
  announcements.
- **Priority.** At 16 stations a priority message waits 225 s (median)
  instead of 705 s, and nine in ten are through in 453 s instead of
  8,001 s. At 32 stations: 221 s against 1,497 s.
- **Fairness.** At 16 stations today, a station at 0 dB or below waits
  4,282 s and one at 10 dB or above 477 s. Coordinated: 1,252 s and
  1,237 s.
- **The routine message's median wait is longer under coordination when
  the load exceeds the ceiling** (1,255 s against 720 s at 16 stations).
  Twice as many messages are delivered, and strong stations no longer jump
  the queue; today's median is over the messages that got through, with
  106 left undelivered at the end against 31. No access scheme makes a
  30-an-hour gateway serve 32 or 64 an hour; what this one does is spend
  the whole hour on traffic and choose the order.
- **Where stations do hear each other** (probability 0.8), today's scheme
  holds at 16 stations (27.4 an hour, the same as coordinated) and is
  quicker at 8 (median 118 s against 202 s). Listening before
  transmitting works when there is something to hear. So the gateway
  should open windows when it is loaded, not always. Priority still
  gains: 228 s against 531 s at 16 stations.

One-frame messages, half of the traffic:

| stations | scheme | delivered an hour | median wait, s | priority median, s |
|---|---|---|---|---|
| 8 | today | 15.4 | 166 | 166 |
| | coordinated | 16.1 | 84 | 90 |
| 16 | today | 19.2 | 817 | 765 |
| | coordinated | 32.3 | 160 | 102 |
| 32 | today | 17.1 | 1,109 | 1,875 |
| | coordinated | 50.1 | 1,091 | 138 |

Today a short message costs a session, so it gains little by being short.
Carried in the access exchange it lifts the ceiling itself: 50 messages an
hour through a gateway that could serve 30.

A mixed fleet, 16 stations, coordinated gateway, a share of the stations
calling as today (the gateway remembers their calls and repeats a connect
frame every 170 s):

| share that calls as today | delivered an hour | airtime lost | priority median, s |
|---|---|---|---|
| 0 | 26.8 | 0.01 | 225 |
| 0.1 | 23.6 | 0.15 | 254 |
| 0.3 | 18.5 | 0.33 | 353 |
| 0.6 | 14.3 | 0.49 | 614 |
| 1.0 | 13.1 | 0.50 | 1,120 |

**The gain is in proportion to adoption.** A changed gateway facing only
today's callers gains little (17.5 against 13.3 at 16 stations, nothing at
32): the callers that do not hear each other still collide. This is the
honest cost of the design, and the reason its bridge is small and its main
part waits for the link contract.

What the result does not hang on, at 16 stations (coordinated, 26.8): the
chance that a knock under a session frame damages it, 0.15 or 0.5 (26.3);
one, two or four parts of the passband (26.2, 26.8, 26.9; one part costs
4.4 transmissions a message instead of 2.5); a fixed two slots a window
(27.2); the queue length from which only priority may knock, 4, 8 or 16
(26.7, 26.8, 26.1); three in ten messages priority (26.7, priority median
233 s).

### 9.4 What the model cannot say

- It is arithmetic on assumed rules. The margins by which one signal
  survives another (6 dB for a frame, 10 dB for a frame under a session,
  3 dB between two knocks) are assumptions, not measurements.
- A message is one session of the "send 1 kB" kind. Real traffic in an
  emergency is not known to this project (section 11).
- Nobody misreads a public frame, and every station hears the gateway.
  A station that hears the gateway badly is the case the patterns exist
  for, but the public queue frame is a coded frame and has a threshold.
- The stations follow the rules. Section 12 lists what the rules of the
  amateur service say about priority; the modem can inform and record, it
  cannot police.
- The bridge's repeated connect frame has not been tried against a
  session with a station of today.

What turns the model into evidence: several real binaries on a simulated
channel where some do not hear others (H2), the collision behaviour of
two knocks in one slot measured with `utils/pattern_probe`, and the
public frames' thresholds. Proposal 40 holds the steps.

### 9.5 Why this could matter more than speed

A modem two times slower than the fastest still passes the message if it
gets its turn. Under load the measured difference between getting a turn
and not is larger than any difference between waveforms in this document:
a factor of two in messages, a factor of three to seven in the wait of a
priority message, and the weak station served like the strong one. No
amateur HF mail system known to the author coordinates access at the
gateway (HFDL does, for aircraft). That is the opening.

### 9.6 The design chosen: a calling frequency and working frequencies

The owner's proposal and decision (2026-12-03), and the form proposal 40
now specifies. Sections 9.2 to 9.4 describe and model the same idea
confined to one frequency; that form is not built as a stage of its own.

The gateways of a region share a calling frequency A in each band. An
idle gateway listens on A only. A client knocks on A with an identifier;
a gateway answers with its callsign and says where to go; both move to a
working frequency a few kilohertz away, connect there with full
callsigns, exchange the traffic, and the gateway returns to A. It is
never on two frequencies. One design, with no menu of modes.

This is the oldest answer of all: a control channel and traffic channels.
Maritime digital selective calling (a call on the calling frequency names
a working frequency), trunked land mobile radio, every cellular system,
third generation ALE (from memory) and HFDL are built this way.

What it gives beyond 9.2:

- **Requests never wait for a session to end.** A carries only knocks and
  grants, a second or a few each, so it stays usable when every working
  frequency is busy for minutes.
- **The gateways become one pool.** Whichever gateway is free and hears
  the knock answers. A pool of servers behind one request channel waits
  far less than the same servers each with its own callers (the trunking
  gain of telephone engineering). Not in the model yet.
- **Nobody calls over a session**, since stations with the protocol go to
  a working frequency only when sent.

The points the owner fixed, and how the design meets them:

- **The knock tells clients apart with a short number**, drawn at random
  for the request: 2 symbols (10 bits) after the pattern, each sent
  twice, 0.8 s in all. The owner proposed 4 or 5 bits; one symbol is 5
  bits, and with 8 clients waiting two share a number in 20 % of grants
  (38 % with 16), against 0.7 % and 1.5 % with 10 bits, for 40 ms more. A
  shared or misread number costs a round, not a session. How well a
  gateway reads a symbol at the floor is not measured; that measurement
  fixes the length.
- **The grant names the gateway**, by its callsign in full, in a coded
  frame, with the client's number and the offset. The client calls that gateway by name on the working frequency; both
  callsigns are on the air there before any traffic.
- **Identification.** Both identify on A: the gateway in its grant, the
  client by sending its CALL on A before the move (section 9.7).
- **Working frequencies are close to A**: the grant carries an offset of
  at most ±16 kHz, so that antenna tuning and propagation are the same.
- **Two gateways that answer the same knock.** Each waits before it
  answers, less the better it heard the knock, and keeps quiet if it
  decodes the other's grant. If both answer, the stronger is decoded or
  neither is; the client calls one gateway by name; the other gets no
  CALL and returns to A within one call slot.
- **The modem tunes the radio.** Today the mail software does. Mercury
  already links Hamlib for keying and reads the frequency; it gains the
  call that sets it, and its own host commands for this mode. The first
  users are an open-source client and an open-source gateway host, to
  which this fork contributes the code. A closed host that tunes the
  radio itself keeps today's mode.
- **A wide-band receiver** at a gateway (hearing A during a session) is
  an improvement for later and is not required.

What remains hard, plainly:

- When every gateway is in a session nobody is on A. Clients back off and
  knock again; a returning gateway listens a moment, then serves priority
  first and, after it, the shortest session with a credit for waiting.
- A caller of today is not served by a gateway in Mercury mode: the two
  modes are separate (section 9.7).
- A calling frequency per band and region has to be agreed among
  operators, and the rules on automatically controlled stations
  (section 12) apply on each frequency.
- None of this is measured beyond the one-gateway model. The first task
  is the model with several gateways (proposal 40, step 1).

### 9.7 Two modes, and what the pool is worth

The owner's decisions of 2026-12-03, after 9.6:

- **Both stations identify on the calling frequency.** The grant carries
  the gateway's callsign; the client answers on A with its CALL, which
  carries its own; then both move, and the ACCEPT comes on the working
  frequency. This also tells every gateway on A which one was chosen.
- **Two modes, one at a time at a station.** *Legacy mode* is today's:
  the host software tunes the radio and the modem looks like the
  commercial one. It is named to sound old. It keeps receiving every
  improvement that does not need the modem to change frequency (the
  knock, the link contract, turn economy, the receiver work): good, and a
  bottleneck. *Mercury mode* is the access protocol: the modem
  tunes the radio and works over a calling frequency and working
  frequencies. A gateway in Mercury mode does not answer a plain CALL on
  the calling frequency; it tells its operator who called (item B3).

**An estimate, from queueing theory, not from the model and not
measured.** What "one pool" is worth is a textbook result (Erlang's
formula for several servers, used to size telephone trunks and trunked
radio). With the mean session of section 9.3 (121 s, so one gateway
serves about 30 an hour at most), messages arriving at random, and no
collisions at all in either case:

| gateways | mean wait at 70 % load, each with its own callers | the same, pooled | messages an hour for a mean wait of 60 s, own callers | the same, pooled |
|---|---|---|---|---|
| 2 | 282 s | 116 s | 20 | 34 |
| 3 | 282 s | 66 s | 30 | 61 |
| 4 | 282 s | 43 s | 40 | 89 |
| 6 | 282 s | 23 s | 59 | 146 |
| 8 | 282 s | 14 s | 79 | 203 |

By this formula four pooled gateways would carry about twice the traffic
of four separate ones at the same wait, or the same traffic with a wait
six times shorter. The model below does not bear it out. This is on top of what section 9.3 measures for one gateway
(no airtime lost to collisions: 27 against 13 messages an hour at
overload), and the two do not simply multiply: the left columns already
assume no collisions, which today's separate gateways do not have.

What the estimate leaves out, each of which takes something back:

- The calling frequency's own airtime. A knock, a grant and a CALL are 5
  to 8 s per client served. Four gateways at full load are 120 sessions an
  hour: 17 to 28 % of the calling frequency. Eight are 33 to 55 %. One
  calling frequency serves a handful of gateways; a region with more
  needs a second.
- Knocks that collide, grants that are missed, the move itself (a second
  or two per session), a client that not every gateway hears (the pool is
  then smaller for that client).
- The total is bounded by the number of gateways: each serves one session
  at a time. The mode does not add spectrum. It lets the gateways there
  are work near their ceiling, and it lets a gateway take any clear
  frequency near A instead of a fixed one.

The owner's further proposal: four calling sub-channels of 500 Hz side by
side in one SSB passband. Everything on the calling frequency is narrow
already (a 200 Hz control frame, a pattern with a 500 Hz form), so one
receiver hears all four at once, knocks collide a quarter as often, and
the calling frequency stops being the bottleneck above. It multiplies
requests, not sessions: the ceiling stays one session per gateway.
Proposal 40 has the details and what is not measured.

**The model with several gateways (`utils/access_pool_sim.py`, 2026-12-03)
does not confirm that estimate.** Four gateways; clients reach each
gateway with probability 0.6, at an SNR of its own; two messages an hour a
client; four calling sub-channels; 10 seeds of 6 hours; margins assumed, as
in section 9.3. "Own" is the same protocol with a calling frequency per
gateway; "shared" is one calling frequency for all four.

| clients (offered an hour) | scheme | delivered an hour | median wait, s | 90 % within, s | priority median, s | priority 90 %, s |
|---|---|---|---|---|---|---|
| 24 (48) | today's blind calls, 6 clients a gateway | 48 | 236 | 1,170 | 307 | 1,124 |
| | own, client knows its best gateway | 46 | 98 | 255 | 100 | 245 |
| | own, client picks any it reaches | 47 | 179 | 775 | 159 | 531 |
| | shared | 47 | 110 | 276 | 111 | 307 |
| 40 (80) | today's blind calls, 10 a gateway | 64 | 539 | 3,698 | 397 | 3,417 |
| | own, knows best | 78 | 140 | 728 | 144 | 657 |
| | own, any | 74 | 282 | 2,323 | 240 | 1,994 |
| | shared | 80 | 145 | 472 | 135 | 496 |
| 64 (128) | today's blind calls, 16 a gateway | 53 | 720 | 7,837 | 705 | 8,001 |
| | own, knows best | 115 | 379 | 3,457 | 417 | 3,015 |
| | own, any | 97 | 843 | 5,220 | 779 | 5,104 |
| | shared | 110 | 408 | 3,424 | 360 | 2,728 |
| | shared, a gateway leaves a client it hears poorly to a better one for up to 90 s | 108 | 221 | 2,358 | 198 | 776 |

(The blind rows are the one-gateway model times four; its stations have
one SNR each, so they compare with "any", not with "knows best".)

Reading it:

- **The gain is the access protocol, not the pool.** Knock, grant and a
  session on a quiet frequency deliver 97 to 115 messages an hour where
  blind calls deliver 53, and cut the median wait at moderate load from
  539 s to 140 to 280 s. That holds with or without a shared calling
  frequency.
- **Sharing the calling frequency is worth what knowing your best gateway
  is worth.** Against clients that know which gateway they hear best, and
  find it up, sharing changes little: the same traffic, a similar median,
  a shorter tail at moderate load (472 s against 728 s). Against clients
  that pick any gateway they reach, it gives 110 against 97 messages an
  hour and half the wait. On HF a session lasts 55 s on a good path and
  217 s on a poor one, so which gateway serves a client matters more than
  how the queue is pooled; the telephone formula assumes all servers
  alike, and here they are not. What the shared frequency buys is that
  nobody has to know: the client is served by a gateway that hears it,
  whichever are up.
- **Leaving a poorly heard client to a better-placed gateway for a while**
  halves the median at overload and brings nine priority messages in ten
  through in 776 s instead of 2,728 s, at the price of a few messages an
  hour and a longer wait for clients that no gateway hears well.
- **Serving the shortest session first, with a credit for waiting**, beats
  oldest-first on the shared frequency (110 an hour and 408 s against 107
  and 521 s). Without sub-channels the calling frequency is on the air
  48 % of the time at this load; with four, 16 % each. Whether gateways
  hear each other, and how long a returning gateway listens before it
  grants, change little.
- **A grant that tells the other clients to wait made it worse** (median
  622 s against 408 s): a client that keeps quiet for one gateway is not
  heard by another that is free. It is out of the design.

Not in the model: a gateway that is down or out of propagation (where
"knows best" fails and the shared frequency does not), fading, sessions
that fail, numbers misread. The sharing result is therefore a floor for
its value in an emergency, and not a measurement of it.

**When a gateway answers (the owner's rule, modelled 2026-12-04).** Every
gateway that hears a knock waits before it grants: the weaker it heard
the knock the longer, plus a short random pause, so that the gateway
best placed answers first and two that heard it alike do not answer
together. The model gained what that needs: a gateway notices another's
grant only 0.3 s after it starts (assumed), and a client listens through
the whole time an answer may take before it knocks again. 40 seeds of
6 hours a row; `docs/connection-audit-results/access/answer-results.txt`.

| 4 gateways, clients (offered an hour) | answer delay, 20 dB to −12 dB | random pause | grants a message | grants that met another gateway's | median wait, s | priority 90 %, s | delivered an hour |
|---|---|---|---|---|---|---|---|
| 24 (48) | 0.3 s, all alike | none | 5.2 | 58 % | 134 | 317 | 48 |
| | 0.3 s, all alike | up to 3 s | 2.4 | 26 % | 112 | 225 | 47 |
| | 0.3 to 2.3 s | none | 3.6 | 48 % | 117 | 253 | 47 |
| | 0.3 to 10 s | none | 2.6 | 50 % | 116 | 244 | 48 |
| | 0.3 to 10 s | up to 3 s | 1.8 | 22 % | 109 | 233 | 48 |
| | 0.3 to 20 s | up to 3 s | 1.5 | 20 % | 113 | 242 | 48 |
| 64 (128) | 0.3 s, all alike | none | 1.3 | 9 % | 651 | 3,823 | 109 |
| | 0.3 s, all alike | up to 3 s | 1.2 | 4 % | 528 | 2,861 | 110 |
| | 0.3 to 2.3 s | none | 1.2 | 7 % | 480 | 2,903 | 110 |
| | 0.3 to 10 s | none | 1.2 | 6 % | 288 | 1,688 | 113 |
| | 0.3 to 10 s | up to 3 s | 1.1 | 3 % | 283 | 1,582 | 115 |
| | 0.3 to 20 s | up to 3 s | 1.1 | 2 % | 261 | 1,158 | 114 |
| | 0.3 to 40 s | up to 3 s | 1.1 | 1 % | 289 | 722 | 111 |
| | 0.3 to 2.3 s, and up to 90 s more for a client heard poorly | none | 1.2 | 5 % | 218 | 708 | 110 |
| | own calling frequency, client knows its best gateway | | 1.0 | 0 % | 327 | 2,844 | 114 |

- **The problem is real.** With idle gateways that answer at once, a
  lightly loaded network sends five grants for each message and more
  than half of them fall on another gateway's grant.
- **The two parts of the rule do different things.** The random pause is
  what separates gateways that heard the client alike: at light load it
  halves the grants that collide. The delay by level is what puts the
  client on the gateway that hears it best: at overload a slope of 10 to
  20 s cuts the median wait from 480 s to 261 to 283 s and brings the
  traffic to that of clients that know their best gateway (114 an hour),
  with a shorter wait than theirs. A pause alone does not do that (528 s).
- **A slope of 20 s is about the best.** At 40 s the traffic falls
  (111 an hour) and light load waits longer; the priority tail keeps
  improving. The separate rule of leaving a poorly heard client for up to
  90 s is the far end of the same idea: the shortest median (218 s) and
  priority tail, 4 % less traffic. One rule with a 20 s slope gets most
  of it and is one mechanism instead of two.
- **Gateways that do not hear each other remain the limit.** With every
  pair hidden, a quarter of the grants are still a second answer to a
  client already answered, whatever the timing; where all hear each
  other, 6 %. The second gateway learns it from the client's CALL. A
  gateway whose grant went unanswered and that then waits for the next
  knock, with a longer pause, saves grants (1.3 to 1.2 a message at
  moderate load) and changes no wait.
- **One calling channel or four sub-channels.** With four gateways one
  channel (the 1 kHz knock, 0.8 s) carries the same traffic with the same
  waits as four sub-channels at every load tried; it is on the air 14,
  21 and 45 % of the time at 48, 80 and 128 messages an hour, against 4,
  6 and 15 % for each sub-channel. With eight gateways and 256 messages
  an hour offered it is full: 235 delivered against 243, 3.6 grants a
  message, and the gateways idle a third of the time for want of a
  knock that got through. So the timing rule does not replace the
  sub-channels; it makes them unnecessary up to about four gateways on
  a calling frequency. **Decided by the owner on 2026-12-04: the first
  version has one calling channel.**

Assumed and not measured: the 0.3 s a gateway needs to notice a grant;
that a gateway knows the level of a knock exactly (an error of a few dB
reorders gateways that are close, and acts as more random pause); the
same level in both directions of a path.

## 10. What not to do

| idea | why not |
|---|---|
| A longer CALL so that a scanner cannot miss it | measured: the 26 s CALLs connect nobody; a scanner's host leaves before the frame ends. The remedy is a shorter unit, repeated |
| A longer stay at the gateway | that is what operators do today; it slows every mode the gateway serves |
| Knocking with the bare preamble of today's CALL, to work with unmodified gateways | a lock without a frame blocks the decoder for the real CALL that follows; set aside in this audit |
| Saying the pattern reaches deeper than a CALL | on white noise it is about as sensitive, on fading upstream measured it 3 dB worse. Its gain is time |
| Another protocol revision number | the field is full; the next change of that kind cuts every deployed station off |
| Capabilities in the ACCEPT's spare bytes, unconditionally | today's callers reject an ACCEPT with any of them set |
| Shorter guards because they look long | each cites a measurement; negotiate measured guards instead (C4) |
| Fine time slots, a time base from GPS | a radio's turnaround is tens to hundreds of milliseconds and differs per radio; in an emergency the only clock everybody has is the gateway's transmissions. Slots of a second, timed from the gateway's pattern |
| Carrier sense between callers as the access scheme | section 9: it fails exactly where stations do not hear each other |
| Cutting a session mid-frame for priority traffic | the airtime already spent is lost and the session's recovery costs more; yield at a block boundary |
| A gateway that beacons on every frequency it scans | airtime taken from traffic on all of them, and rules on automatic beacons (section 12). Announce inside what the gateway transmits anyway |
| Several sessions at once in one passband, first | one SSB receiver with one gain control hears stations 30 dB apart; proposal 35 lists the obstacles. Research, after the queue |
| Selective repeat instead of the erasure-coded carousel | a poll that says how many pieces, not which, is why one short poll serves any loss pattern; keep it and add soft combining under it |
| Compressing the data stream in the modem | the mail software already compresses messages; what is left is the dialogue's fixed lines, which need its cooperation (C7) |
| A remembered rung as the default start | upstream measured it: it wins and loses; use the memory where a wrong guess costs one short frame (C6, E2) |
| Retuning the ladder's thresholds to look better on white noise | the hole is a missing rung (D1) and missing combining (D2), not a threshold |

## 11. Measurements owed

In the order of what they unblock.

| measurement | unblocks | who can make it |
|---|---|---|
| The pattern detector on recordings of real bands, a day each on 40 m and 80 m: false detections an hour | whether a gateway may report PENDING on a knock by default (A1) | the owner's receiver; `utils/pattern_probe` reads the recordings |
| How the gateway software treats PENDING and CANCELPENDING: how long it stays, whether a hold without a CONNECT is harmless | A1, A2 | a question to the gateway operator; the software's source is not available to this project |
| The operator's logs: what "restarts" were, on which system, after what | G | the gateway operator |
| Session sizes and counts at a real gateway, ordinary days and exercises | which rows of the tables matter; the access model's load | the gateway operator, the Winlink team's published statistics |
| The three editions of the 2020 Winlink study (18 May, 5 July, 2 November) and the SNR convention of each | the yardstick (section 4.5) | the owner, by hand: the site refuses automated fetches and this session did not go round that |
| An open modem (ardopcf) through this project's channel simulator | the same; it is in every edition of the study | this project |
| The session bench with the real modem, on Watterson channels | every session time in this document | this project; hours of computer time |
| Several callers, one gateway, real binaries | section 9 | this project |
| The mail client's timeouts | whether a queued caller's software waits (section 9) | reading Pat's source; asking for Winlink Express |
| The last four releases against the current one | B4 | this project, CI |
| The SNR an MFSK frame reports at high levels, on real modems | E1 on by default | the bench with two machines |
| Latency of keying and of the audio path on the three classes of hardware | C4 | the owner's machines |

## 12. Rules of the amateur service to check

Written from memory of the United States rules (47 CFR Part 97); the owner
is the licensee and should read the text. Other countries differ.

- §97.221: automatically controlled digital stations: where they may
  operate, and the 500 Hz limit outside those segments unless answering a
  station under local or remote control. A gateway that transmits on its
  own initiative (a "window open" with nobody calling, a bulletin) is a
  different case from one that only answers. The design keeps the
  gateway's announcements inside exchanges a caller started, and bulletins
  as an operator's decision.
- §97.203: beacons. Another reason not to announce on a timer.
- §97.111(b)(6) and §97.113(b): one-way information bulletins are allowed,
  broadcasting is not. Bulletins by the fountain carousel must stay
  bulletins to amateurs.
- §97.119: identification. A knock carries no callsign. It is followed by
  a CALL that does, or by nothing. In the access protocol (section 9.6)
  the knock is on the calling frequency and the CALL on a working
  frequency; the rule as remembered says "on its transmitting channel",
  which may not cover that. The design therefore has both stations
  identify on the calling frequency before they move (section 9.7), and a
  station that gives up knocking sends one frame with its callsign.
  The ten-minute rule applies to a client that waits: one that keeps
  knocking sends a frame with its callsign on the calling frequency every
  9 minutes (proposal 40). It applies to sessions as well: a session's
  frames cannot be read by a third station, and sessions at low SNR last
  more than ten minutes in section 4.4's table (522 to 1,361 s at −8 dB).
  A search of the session code for a periodic identification found none;
  that search was a grep, not a proof, and the point should be checked
  with upstream.
- §97.101(c): priority to emergency communications is already the rule for
  every operator. The priority knock makes it something a gateway can act
  on; it does not create a right.
- §97.309(a)(4): techniques whose characteristics are public. The patterns
  and frames are in `docs/CAROUSEL-SPEC.md`, and every addition of this
  plan must be written there before it is on the air.
- Authentication of bulletins is not encryption of meaning, but the
  broadcast code's encryption mode (`bcast_aead`) must stay off on amateur
  frequencies.

## 13. The external review

The owner asked for an independent set of proposals from an external
model. It received a brief with the system, the evidence and twelve
problems, and a follow-up with the measurements made after its first
reply; the four texts are in `docs/connection-audit-results/review/`. No
operator, callsign or fork was named to it.

Its output was treated as a colleague's memo: every number was checked
against the code or the instruments before use.

**Kept, where it agreed with the measurements or added to the design:**
a queue below the connected state, so that the host software sees nothing
new; the gateway as coordinator and its public "busy" header; a
"window open" pattern followed by coded grants; slots times parts of the
passband for the requests; a fair order with priority and ageing; windows
for priority inside long sessions (it estimated 6.6 % of airtime, close to
the model's 6 %); short messages in station frames; bulletins by the
broadcast carousel; freezing the revision number and negotiating in the
CALL's tail; measured guards; one keydown per turn; most of section 10;
and several of the measurements of section 11.

**Corrected:** its capture arithmetic ignored the half second a scanner
is deaf while it retunes; its thresholds for wide-band rungs were
optimistic against this project's measured ladder; it proposed cutting
frames into separately acknowledged groups, which is weaker here than
adding redundancy to a stored frame (proposal 28) because the carousel
already repeats at the level of pieces; its numbers for a family of
patterns were not this modem's (the measured ones are in section 4.2).

**Not verified, and not relied on:** its statements about the mail
client's timeouts, about how the gateway software reacts to a long
PENDING, and about resuming an interrupted message in the mail protocol.
They are in section 11 as questions.

## 14. Reproduce

Raw output of every table is in `docs/connection-audit-results/`, with a
`README.md` that maps files to sections.

```sh
make -C modem/freedv libfreedvdata.a -j8 && make -C utils && make

# 4.2  a gateway that scans (real binaries, simulated audio; up to 200 s a trial)
DWELLS="4 15" CHANNELS="2 4" SNRS="5" PHASES=8 sh utils/scan_bench.sh run scan.txt
sh utils/scan_bench.sh summary scan.txt
# 4.2  the 0.64 s pattern: detection, fading, false alarms, the keydown header
utils/pattern_probe wcurve 200; utils/pattern_probe fading
utils/pattern_probe noise 24; utils/pattern_probe nav 4 200

# 4.4 to 4.6  a mail session's time, and where it goes
make -C tests winlink_bench
tests/winlink_bench 1 cliff:20 check
SIM_TRACE=1 tests/winlink_bench 1 cliff:20 check 2>&1 >/dev/null | grep ^TRACE

# 4.4 to 4.7  the whole grid of sessions and throughput
sh docs/connection-audit-results/sessions/run.sh /tmp/out

# 9  many callers (a model; seconds a row)
sh docs/connection-audit-results/access/run.sh
```
