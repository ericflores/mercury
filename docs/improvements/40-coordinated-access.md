# 40 — Access the gateway coordinates (issue #40)

**Kind:** a gateway-only bridge (works with today's callers), then new
public elements on the air that today's stations ignore, then negotiated
frames. **Depends on:** 36 (the knock), 41 (the link contract) for
everything after the bridge; 00-bench.
**Switch:** `[arq] call_queue`, `[arq] public_busy`, `[arq] knock_window`,
all default off.

## Goal

When many stations that do not hear each other want one gateway, the
gateway says who transmits and when, so that airtime goes to traffic and
not to calls that collide, priority traffic goes first, and a weak station
waits no longer than a strong one. Audit and reasoning:
`CONNECTION-AUDIT-AND-PLAN.md`, section 9.

## Facts

- A caller takes an ACCEPT of its call at any time while it is calling
  (`fsm_calling`, `datalink_arq/arq_fsm.c`); it calls for up to
  `ARQ_CALL_MAX_S_DEFAULT` (300 s).
- A caller that hears an ACCEPT or CALL of two other stations holds its
  CALLs for `ARQ_CALL_RIVAL_HOLD_MS` (180 s) plus 0 to 30 s
  (`call_held_for_rival`, `arq_fsm.c`; `arq_protocol.h`).
- A session's frames are seeded per session; a third station cannot read
  them.
- The keydown header exists at both ends: 12 patterns for 2 to 32 s
  (`mfsk_nav_tones`, `MFSK_NAV_CLASSES`, `modem/mfsk/mfsk.h`). Measured
  (`utils/pattern_probe nav 4 200`): no false header in 4 h of noise or on
  420 data frames, no class taken for another, 97 to 99 % at −12 dB. It is
  off inside sessions (`car_wants_nav` returns false, `carousel.c`; the
  commit keeps the setters "for a station that warns third parties"), and
  `arq_note_rx_nav` (`arq.c`) acts only on a session of the station's own.
- The 0.64 s pattern is detected 99 % of the time at −12 dB through the
  streaming window; 3 false detections in 24 h of white noise
  (`docs/connection-audit-results/knock/`). The detector follows the
  strongest tone: two knocks at once in the same part of the passband are
  one knock or none. Not measured: by how much one must exceed the other.
- A one-frame station message exists (`PACKET_TYPE_STATION`,
  `modem/framer.h`); extension 31 escapes to a sub-type byte
  (`docs/CAROUSEL-SPEC.md`).
- A broadcast carousel on a fountain code exists (`datalink_broadcast/`).
- Model (`utils/access_sim.py`; a queueing model, margins assumed; raw
  output in `docs/connection-audit-results/access/`): 16 stations, two
  messages an hour each, hearing each other with probability 0.2: today
  13.3 messages an hour with 55 % of airtime lost, priority median 705 s,
  weak stations 4,282 s against strong 477 s; coordinated 26.8 an hour,
  1 % lost, priority 225 s, weak 1,252 s against strong 1,237 s. A changed
  gateway against today's callers: 17.5. With a share of today's callers
  the gain falls in proportion (23.6 at 10 %, 14.3 at 60 %). With half
  the messages in one frame: 32.3 against 19.2; at 32 stations 50.1
  against 17.1. At light load, and where stations hear each other,
  coordination gains nothing or costs a little.

## Design

### Step 1: the bridge (gateway only)

- `call_queue`: a station in a session, or that just ended one, keeps the
  CALLs addressed to it that it decoded (callsign, session id, bandwidth,
  SNR, time), at most 8, each for 300 s. When it is listening again it
  answers the oldest with an ACCEPT without waiting for a new CALL.
- Check first, in the simulator and with real binaries: a caller of today
  that gets such an ACCEPT late in its calling run connects; one that has
  given up ignores it and the gateway's wait for the first poll ends as
  after any lost ACCEPT.
- Optional, behind its own value: during a long session the gateway lets
  callers hear a connect frame again before their hold runs out. Only if
  a test shows the session's peer of today is not disturbed. The model
  gives it little weight; drop it if the check fails.

### Step 2: the public "busy" (both ends, nothing negotiated)

- `public_busy` at a gateway: its keydowns in a session carry the keydown
  header. The peer must accept the 0.7 s it adds: check against a peer of
  today, where the turn timers assumed no header since the header was
  switched off; if they do not, this waits for step 3's negotiation.
- `public_busy` at a caller: a header heard while not in a session sets a
  hold: no CALL and no knock until 40 s after the end of the last header
  heard (a client's keydown is capped at 30 s), or until a window opens.
  This replaces the 180 s guess for stations that have it.

### Step 3: windows, queue and grants

All gateway frames here are station frames (type 7, extension 31, new
sub-types), so every station that hears them hands them to its host, and
today's stations ignore sub-types they do not know (check).

- **Window.** After a session, and every few minutes inside a long one at
  a block boundary, the gateway sends the "window open" pattern and
  listens for S slots of 1 s. S follows the load: 2 when the last window
  brought nothing, up to 8. The first slot is for priority.
- **Knock.** The pattern of proposal 36, in a slot and one of two parts of
  the passband picked at random. A second pattern marks priority.
- **Queue frame.** One frame after the window: a bitmap of slot and part
  heard, the number waiting, a flag "priority only", and the gateway's
  callsign hash. A station whose knock is in the bitmap is silent until
  granted.
- **Grant.** A frame naming one slot and part of a past window (and, for
  9.6, later, a frequency). The station answers with its CALL. Two that
  picked the same slot both call; the ACCEPT names one; the other knocks
  again.
- **Order.** Priority first, then arrival; within a class, a message
  that fits one frame before a session (shortest first), with ageing so
  that nothing waits more than a set number of turns.
- **Limits.** Priority knocks per callsign and hour; the gateway's log of
  who claimed priority is public.

### Step 4: one-frame messages and bulletins

- A granted station may send one station frame of data instead of a CALL;
  the next queue frame acknowledges it by its hash. The gateway's host
  gets it as a station message; a helper outside the modem turns it into
  mail.
- Bulletins: the existing broadcast carousel, started by the operator.

### Later: a calling frequency (audit, 9.6)

The grant gains a frequency; the model gains several gateways first.

## Tests

- Step 1: sim: a caller whose CALL was decoded during another session
  connects when that session ends, without a new CALL; an unmodified
  caller that gave up is unaffected. Integration: three real binaries.
- Step 2: `test_arq_sim`: with the switch off nothing on the air changes
  (byte-identical traces, `SIM_TRACE`); a session with headers against a
  peer of today completes in the same number of turns.
- Step 3: unit tests for the frames; a multi-station harness on the
  protocol simulator with a hearing matrix; `utils/pattern_probe` gains
  two knocks in one slot at a level difference, to replace the model's
  assumed 3 dB.
- The model re-run with every measured value in place of an assumed one.

## Acceptance

- With every switch off, sessions are identical to today's.
- Step 1 measurably shortens the wait of a second caller in the
  three-binary test and breaks nothing for a caller of today.
- Steps 2 and 3, 16 simulated stations of which few hear each other: at
  least 25 messages an hour where today's scheme gives 13, and a priority
  message's median wait under 240 s. If the multi-station harness does
  not confirm the model within a third, the findings say so and the
  design goes back.

## Not in scope

Several sessions at once in one passband (35). Policing who may claim
priority. The mail helper for one-frame messages (outside the modem).
