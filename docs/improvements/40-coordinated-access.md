# 40 — The Mercury access protocol: a calling frequency, identified knocks, grants (issue #40)

**Kind:** new elements on the air and a new duty for the modem (it tunes
the radio). A station without it is unaffected. **Depends on:** 36 (the
knock), 41 (the link contract), 24 (the move), 00-bench.
**Switch:** `[arq] access = calling`, default off.

## Decision (owner, 2026-12-03)

One design, not a menu. The gateways of a region share a calling
frequency A in each band. An idle gateway listens on A and nowhere else.
A client knocks on A with an identifier; a gateway answers by name and
says where to go; both move to a working frequency close to A, connect
there with full callsigns, exchange the traffic, and return. The gateway
is never on two frequencies. The modem, not the mail software, tunes the
radio. A wide-band receiver at a gateway may improve it later and is not
required.

The one-frequency scheme of the audit's section 9.2 is not built as a
stage of its own. A gateway that has one frequency is this protocol with
the answer "stay here".

## Goal

When many stations that do not hear each other want service, requests cost
a second each on a frequency that carries nothing else, any free gateway
serves any client, priority traffic goes first, and nobody transmits over
a session. Audit and reasoning: `CONNECTION-AUDIT-AND-PLAN.md`, section 9.

## Facts

- The 0.64 s pattern is detected 99 % of the time at −12 dB through the
  streaming window; 3 false detections in 24 h of white noise
  (`docs/connection-audit-results/knock/`).
- A pattern with an identifier after it exists: the hail pattern and a
  4-symbol suffix (`mfsk_set_hail_target`, `modem/mfsk/mfsk.h`); no live
  path sends it. Upstream measured it (`docs/MFSK-PORT.md`, "Directed
  patterns"): with 4 symbols and today's threshold the wrong station
  accepts it 73 to 100 % of the time; **8 symbols at a threshold of 20 of
  24 is the geometry that works**: 0.96 s on the air, 150 of 150 detected
  at −10 dB at a random offset, none accepted by another station, no false
  alarm, and 98 % at −10 dB where a DATAC16 ACCEPT gets 72 %.
- That measurement is of a receiver that knows which identifier to expect.
  A gateway does not know a client's identifier in advance: it has to
  read the 8 symbols. How often it reads them right at the floor is **not
  measured**. The design below does not need it to: the client, which
  knows its own identifier, recognises it in the answer.
- The modem already talks to the radio through Hamlib for keying and reads
  its frequency (`radio_io/`: `rig_set_ptt`, `rig_get_freq`). It does not
  set a frequency today. The host interface is the commercial modem's and
  has no notion of a move.
- Proposal 24 specifies a negotiated move to a nearby frequency for two
  stations in a session.
- A session's connect is a CALL and an ACCEPT with both callsigns
  (`arq_protocol.c`); proposal 41 adds capability bits to it.
- Model of one gateway on one frequency (`utils/access_sim.py`; margins
  assumed; `docs/connection-audit-results/access/`): at 16 stations that
  mostly do not hear each other, coordination doubles the messages an hour
  (26.8 against 13.3), cuts lost airtime from 55 % to 1 %, and serves a
  priority message in 225 s (median) against 705 s. **The calling
  frequency with several gateways is not modelled yet.** That model is the
  first task.

## Design

### Frequencies

- A calling frequency A per band and region, agreed among gateway
  operators, published with the gateway lists.
- A working frequency is a signed offset from A in steps of 500 Hz, six
  bits: within ±16 kHz. Close by construction, so that the same antenna
  tuning and the same propagation serve both. Offset zero is "stay here".
- Each gateway has its own working frequency (or a short list), so that
  two sessions do not land on each other.

### The exchange

1. **Knock.** The client sends the pattern followed by 8 symbols of
   identifier: 0.96 s. The identifier is 40 bits hashed from its callsign,
   so that it is the same on every knock and a gateway can tell a repeat
   from a new station. Priority traffic uses a second base pattern, so
   that priority is decided by detection and not by reading bits. The
   client repeats with a random gap, growing to a bound, and listens in
   between.
2. **Grant.** A gateway that hears a knock reads the 8 symbols as best it
   can and answers on A with one coded control frame: its own callsign in
   full, the 8 symbols as it read them, and the offset. Before it answers
   it waits a time that is shorter the better it heard the knock, and
   keeps quiet if it decodes another gateway's grant for the same
   identifier meanwhile: the best-placed gateway answers first.
3. **Recognition.** The client takes a grant when at least 6 of the 8
   symbols are its own (chance for another station's identifier: about 3
   in 10^8). A gateway's misreading of up to two symbols costs nothing.
   Of two grants it takes the first it decodes; two that arrive together
   are told apart by strength or lost, and then it knocks again.
4. **Move and connect.** Both tune to A plus the offset. The client sends
   a CALL to the gateway named in the grant; the ACCEPT follows; from
   there it is today's session, with full callsigns on the air at the
   start. A gateway that gets no CALL within one call slot and its guard
   returns to A. This is also what settles two gateways that both
   granted: only one is called.
5. **Return.** At the end the gateway returns to A.

### Order of service

- A gateway back on A listens for a short collecting time before it
  grants, and remembers the identifiers it heard and did not serve on
  earlier visits. It grants priority first, then the identifier it has
  known longest. A weak station is served in its turn, not when it
  happens to be the strongest.
- When every gateway is away nobody answers; the client's back-off is all
  there is. Whether the grant should also name who is next, so that the
  others stop knocking until the gateway returns, is decided by the model.

### Who tunes the radio

- The modem: `radio_io` gains a set-frequency call; the modem moves on its
  own grant and returns on its own disconnect, and tells the host each
  change.
- The host interface gains the commands a client needs (call by this
  protocol; here is A) in Mercury's own interface, next to the legacy one.
- An open-source client and an open-source gateway host are the first to
  use it; the fork contributes the code to them. A closed host that tunes
  the radio itself cannot run this mode, and keeps today's.

### Stations of today

A gateway with the switch on sits on A, not on its working frequency. A
caller of today finds it by calling on A, and is answered there, and its
session occupies A for its length. During a transition that is the price
of serving it; the alternative is not to answer plain CALLs on A. To be
decided by the owner with the gateway operators; the default written here
is to answer.

### Later, on the same exchange

A message that fits one frame sent instead of the CALL after the move, and
acknowledged by the gateway before it returns. Bulletins by the broadcast
carousel on a working frequency, announced in grants.

## Steps

1. The model with several gateways, a calling frequency, the back-off and
   the collecting time: what the pool gains over one queue per gateway,
   and the values of the three times.
2. `utils/pattern_probe`: reading 8 unknown identifier symbols against
   SNR (symbols right of 8), and two knocks at once at a level difference.
3. Knock with identifier and its reader (with 36).
4. Grant frame; recognition; `radio_io` set-frequency; the move, in the
   protocol simulator with a frequency per station and a hearing matrix,
   then in the integration harness with three and more binaries.
5. Host interface commands; the client and gateway host integration.
6. Specification and TLA+ (a model of knock, grant, move, return with two
   gateways and two clients: no state where two sessions share a working
   frequency by this protocol's own moves, none where a gateway waits
   forever off A).

## Tests

- Off: byte-identical to today (traces, `SIM_TRACE`).
- Two gateways hear one knock: exactly one session, the other back on A
  within the bound.
- Two clients knock together: one served, the other served next, no
  session damaged.
- A grant with two misread symbols is taken; a grant for another
  identifier never is (property test over random identifiers).
- A client that never arrives: the gateway is back on A within the bound.
- A caller of today on A: today's session.

## Acceptance

- The model's gain reproduced within a third by the multi-station harness
  with real protocol code, or the findings say why not and the design goes
  back.
- With 16 simulated stations that mostly do not hear each other and one
  gateway: at least 25 messages an hour where today's scheme gives 13,
  priority median under 240 s. With three gateways: the pool's figure
  from step 1.
- No session lost to a move in 1,000 simulated sessions.

## Not in scope, and why

- Remembering the CALLs decoded while busy, and repeating a connect frame
  to keep today's callers quiet: the model gives a gateway-only change
  17.5 messages an hour against 13.3 and nothing at 32 stations.
- Knock windows on the session's own frequency: replaced by the calling
  frequency.
- A "busy" header on session keydowns: stations with this protocol do not
  call on a working frequency unless sent there.
- Several sessions at once in one passband (35); a wide-band receiver at
  the gateway (an improvement, later).
