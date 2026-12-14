# 40 — The Mercury access protocol: a calling frequency, identified knocks, grants (issue #40)

**Kind:** new elements on the air and a new duty for the modem (it tunes
the radio). A station without it is unaffected. **Depends on:** 36 (the
knock), 41 (the link contract), 24 (the move), 00-bench.
**Switch:** `[arq] access = legacy | mercury`, default `legacy` (today's
behaviour, unchanged).

## Decision (owner, 2026-12-03)

One design, not a menu. The gateways of a region share a calling
frequency A in each band. An idle gateway listens on A and nowhere else.
A client knocks on A with an identifier; a gateway answers by name and
says where to go; both move to a working frequency close to A, connect
there with full callsigns, exchange the traffic, and return. The gateway
is never on two frequencies. The modem, not the mail software, tunes the
radio. A wide-band receiver at a gateway may improve it later and is not
required.

Two modes, one at a time at a station. **Legacy mode** is today's: the
host software tunes the radio, the modem looks like the commercial one.
The name is meant to sound old. It keeps receiving every improvement
that does not need the modem to change frequency (the knock of 36, the
link contract, turn economy, the receiver work): it is to be good, and a
bottleneck, since one frequency serves one session and callers find a
gateway by guessing. **Mercury mode** is this protocol. Both stations identify
on the calling frequency before they move.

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
- A pattern with symbols after it exists: the hail pattern, 16 symbols and
  a 4-symbol suffix, 0.8 s (`mfsk_set_hail_target`, `modem/mfsk/mfsk.h`);
  no live path sends it. Upstream measured it as an address
  (`docs/MFSK-PORT.md`, "Directed patterns"): a detector that scores all
  20 symbols against one threshold cannot tell one suffix from another
  with 4 symbols; it needs 8. That finding is about recognising an
  expected suffix by correlation. Here the suffix is a short number that
  the gateway reads, symbol by symbol, after the 16-symbol pattern has
  been detected on its own. How often a symbol is read right at the
  floor is **not measured** (step 2).
- One symbol of the 32-tone alphabet is 5 bits and 40 ms.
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
  priority message in 225 s (median) against 705 s.
- Model of four gateways (`utils/access_pool_sim.py`; margins assumed;
  `docs/connection-audit-results/access/pool-results.txt`; audit, section
  9.7), 64 clients, two messages an hour each, each reaching a gateway
  with probability 0.6: blind calls 53 messages an hour, median wait
  720 s; this protocol 97 to 115 an hour. A shared calling frequency
  against one per gateway: the same as clients that each know their best
  gateway (110 against 115 an hour, 408 s against 379 s), and better than
  clients that pick any gateway they reach (97 an hour, 843 s). The
  telephone formula's doubling for pooled servers is **not** confirmed:
  on HF which gateway serves a client decides the session's length
  (55 to 217 s), and that outweighs the pooling. The shared frequency's
  worth is that no client has to know which gateway is best or up.
- When a gateway answers (same model with a 0.3 s sensing time, assumed,
  and a client that listens through the answer time; 40 seeds of 6 h;
  `answer-results.txt`). Idle gateways that answer at once: 5.2 grants a
  message at light load, 58 % of them on top of another gateway's. A
  random pause of up to 3 s on a delay of 0.3 to 10 s by level: 1.8
  grants, 22 %. At overload the slope is what counts: median wait 480 s
  with 0.3 to 2.3 s, 283 s with 0.3 to 10 s, 261 s with 0.3 to 20 s
  (114 messages an hour, as clients that know their best gateway, whose
  median is 327 s); 40 s loses traffic. Where no gateway hears another,
  a quarter of the grants are still a second answer.
- The same model: a grant that tells other clients to wait makes it
  worse (median 622 s against 408 s); shortest session first with a
  credit for waiting beats oldest first (408 s against 521 s); leaving a
  poorly heard client to a better-placed gateway for up to 90 s halves
  the median at overload and cuts the priority tail (90 % in 776 s
  against 2,728 s); one calling channel without sub-channels is on the
  air 48 % of the time, four sub-channels 16 % each.
- The knock itself, measured for proposal 36 (its "Phase 1, measured",
  2026-12-12; a scratch bench, not yet in the repository; 1 kHz form, white
  noise unless said): 0.80 s, the pattern plus three hash symbols plus one
  ID symbol. The first 12 symbols, 0.49 s, hold a listener 99.6 % of the
  time at -12 dB with 0.10 false holds an hour. Whether the hash is the
  listener's is a second stage that needs one knock above -9.2 dB and two
  or three below it (-10.8 and -11.6 dB). One ID symbol is read 90 % of the
  time at -9.5 dB from one knock, -12.8 dB from three. A knock shorter than
  the pattern costs 3 to 4 dB. The detector that exists addresses nobody
  (threshold 12 of 20 is met by the pattern alone).

## Design

### Frequencies

- A calling frequency A per band and region, agreed among gateway
  operators, published with the gateway lists.
- A working frequency is a signed offset from A in steps of 500 Hz, six
  bits: within ±16 kHz. Close by construction, so that the same antenna
  tuning and the same propagation serve both. Offset zero is "stay here".
- Each gateway has its own working frequency (or a short list), so that
  two sessions do not land on each other.

### Calling sub-channels inside one passband (owner's proposal, 2026-12-03)

**Decision (owner, 2026-12-04): the first version has one calling
channel**, the 1 kHz knock that exists (0.8 s with its number), and the
answer timing of step 2 of the exchange. The sub-channels below are not
built in the first version; they are how a calling frequency grows past
about four gateways, where the model shows one channel full. With one
channel the knock's number is one symbol, 5 bits (owner, 2026-12-12; see
the exchange). The two bits for the move the client prefers cannot come
out of it (3 bits of number would be left): they need a symbol of their
own (40 ms) or travel in the CALL: to settle when the knock is specified.

Everything that travels on the calling frequency is narrow, or has a
narrow form already (`docs/MODES.md`): the control frame that carries a
grant or a CALL is DATAC16, 200 Hz wide; the tone pattern has a 500 Hz
form (the MFSK500 family, whose symbols are twice as long, so a knock is
about 1.3 s plus its number instead of 0.64 s). Four sub-channels of
500 Hz at 600 Hz spacing fit the 300 to 2700 Hz of an SSB passband.

- **A gateway hears all four at once with one receiver.** No scanning
  inside a band: four pattern detectors and four control decoders run on
  the same audio (a narrow decoder costs about 1.3 % of a core, proposal
  35).
- **A client picks a sub-channel at random**, so knocks collide a quarter
  as often, and the sub-channel is part of what tells clients apart: the
  number can be 8 bits (two symbols), with the two bits left over for
  the move the client prefers (below).
- **What it multiplies is requests, not sessions.** A gateway has one
  transmitter and is deaf while it transmits; it grants one client at a
  time and serves one session. The calling frequency stops being the
  bottleneck of section 9.7's estimate; the ceiling stays the number of
  gateways.
- **Rules.** In the United States, as remembered and to be checked
  (47 CFR 97.221(c)), an automatically controlled station may answer a
  station under an operator's control anywhere in the data segments if
  its emission is 500 Hz or less. Narrow sub-channels keep the gateway's
  transmissions on the calling frequency inside that.
- **Not measured:** the 500 Hz pattern's detection curve and false
  alarms (this audit measured the 1 kHz form); a weak knock next to a
  strong signal in the neighbouring sub-channel (one receiver, one gain
  control, and the strong station's own distortion products).
- **Modelled 2026-12-04:** with four gateways one calling
  channel (the existing 1 kHz knock) carries the same traffic with the
  same waits as four sub-channels, on the air 45 % of the time at
  overload against 15 % each. With eight gateways it is full (235
  messages an hour against 243, the gateways idle a third of the time).
  The sub-channels are what lets a calling frequency grow past about
  four gateways; below that the answer timing is enough.
- Several bands are a different matter: a gateway with one radio is on
  one band at a time, and a client reaches it on another band only by the
  knock train of proposal 36.

### The move the client prefers

Owner's point: a station whose antenna covers a narrow range (a tuned
loop, a mobile whip) can follow a move in one direction, or a small one,
or none. The knock's two spare bits say: up, down, either, or stay. A
gateway grants a working frequency on that side, or serves a "stay"
client where it is. The owner suggested reading the preference from the
sideband the client uses; the modem cannot rely on that, since both
stations must use the same sideband for the tones to come out in order,
so it is sent as bits.

### The exchange

1. **Knock.** Fixed by the owner on 2026-12-12 and measured for proposal
   36 (its "Phase 1 as designed"): 20 symbols, 0.80 s, the pattern
   followed by three symbols of the gateway's hash (all zero: any gateway
   that is free, the case here when the client does not choose) and one
   symbol, 5 bits, of the client's number, drawn at random after
   listening 5 s on A, from the numbers it did not hear. It says
   "somebody, call me this", nothing more; the callsign comes later.
   One symbol is 5 bits: with 8 clients waiting, the client being answered
   shares its number with another in 20 % of grants, with 16 waiting in
   38 % (the 10 bits of the earlier design, 0.7 % and 1.5 %, are given up
   for a knock that costs 40 ms less; the 5 s of listening lowers it only
   among clients that hear each other). A shared number is not a failure
   (step 4 sorts it out), only a wasted trip. Priority traffic uses a
   second base pattern, so that priority is decided by detection. The
   gateway detects in two stages, hold on the pattern and then hash and
   number (never the standard directed-hail threshold). The client
   repeats with a random gap, growing to a bound, and listens in between;
   the train of proposal 36 (period 2.2 to 2.5 s, series that cover a scan
   cycle) is for a gateway that scans, and is not needed here, where the
   gateway listens on A all day.
2. **Grant.** A gateway that hears a knock answers on A with one coded
   control frame: its callsign in full, the number it read, and the
   offset. (Proposal 36 answers a knock with a pattern of 0.80 s, the
   gateway's hash and the caller's ID after 16 symbols, on a tone list of
   its own; that holds four symbols and cannot carry a callsign or an
   offset. Whether the grant is preceded by that reply, or the coded frame
   stays alone, is to settle when the grant is specified, with the reply
   measured in noise: not done yet.) The gateway transmits on A all day
   and identifies itself there in every grant; the client then knows
   whom to call. (A grant that also told the other clients to wait was
   modelled and lost: a client silent for one gateway is not heard by
   another that is free.)
   Before it answers, a gateway waits (the owner's rule, 2026-12-04): a
   delay that grows as the knock was weaker, about 0.3 s at 20 dB to
   20 s at −12 dB, plus a random pause of up to 3 s, so that the gateway
   best placed answers first and two that heard the knock alike do not
   answer together. It keeps quiet if it hears another gateway's grant
   start, or decodes a grant or a CALL for the same number, meanwhile.
   The client listens through the whole of that time before it knocks
   again. A gateway whose grant went unanswered does not repeat it; it
   waits for that client's next knock and adds a longer random pause.
3. **Recognition.** The client takes a grant that carries its number. A
   number the gateway misread is a grant nobody takes: the gateway
   waits one call slot, hears no CALL, and the client knocks again. Of two
   grants the client takes the first it decodes.
4. **Identify, then move.** The client answers the grant on A with a
   CALL to the gateway named in it. The CALL carries the client's
   callsign, so both stations have identified on A, and every gateway
   that hears it knows which one was chosen: the others stay. Then both
   tune to A plus the offset, and the ACCEPT comes there; from there it
   is today's session. Two clients that drew the same number both call;
   the ACCEPT names one; the other returns to A. A gateway that decodes
   no CALL within one call slot and its guard stays on A and grants the
   next.
5. **Return.** At the end the gateway returns to A.

### Order of service

- A gateway back on A listens for a short collecting time and grants only
  requests it has heard since it returned: what it remembered from before
  may have been served by another gateway while it was away.
- Priority first. After it, the shortest expected session (the client it
  hears best), with a credit for the time a request has waited, so that a
  gateway mostly serves the clients it is well placed for and nobody
  waits for ever.
- A gateway that hears a client poorly answers it late (the answer delay
  of step 2), which leaves it to a gateway that hears it better. A
  separate, longer wait (up to 90 s at −5 dB, never for priority) was
  modelled before the answer delay had its slope: it gives the shortest
  median and priority tail at overload and 4 % less traffic. Held back:
  the 20 s slope gets most of it with one mechanism.
- When every gateway is away nobody answers; the client's back-off, up to
  about three minutes between knocks, is all there is.

### Identification while waiting (owner's requirement)

A station must identify at least every ten minutes while it transmits. A
knock carries no callsign, so:

- A client that is still knocking 9 minutes after its last transmission
  that carried its callsign sends one identifying frame on A (its
  callsign, its number, whether its traffic is priority), and again every
  9 minutes for as long as it knocks. The margin of a minute covers a
  frame that has to wait for a quiet moment.
- A client that gives up sends the same frame once, as its last
  transmission on A.
- The frame is not wasted: a gateway that decodes it knows who is behind
  a number and how long it has waited.
- Cost on A: one control frame of 1.9 to 3.7 s per waiting client per
  9 minutes. Sixteen clients knocking: 6 to 11 % of one calling
  sub-channel.
- The gateway identifies in every grant.

### Who tunes the radio

- The modem: `radio_io` gains a set-frequency call; the modem moves on its
  own grant and returns on its own disconnect, and tells the host each
  change.
- The host interface gains the commands a client needs (call by this
  protocol; here is A) in Mercury's own interface, next to the legacy one
  (the next section).
- An open-source client and an open-source gateway host are the first to
  use it; the fork contributes the code to them. A closed host that tunes
  the radio itself cannot run this mode, and keeps today's.

### The host interface of Mercury mode (owner's decision, 2026-12-03)

Facts first. Today the modem listens on four fixed TCP ports: ARQ control
8300 and data 8301 (`-p`), broadcast 8100 (`-b`), the UI WebSocket 10000
(`-U`). By the README they listen on every interface, none is
authenticated, and the control port can key the transmitter. A second
instance, or another program on one of those numbers, fails with
"Address already in use". The integration harness finds a free port by
opening one and closing it, then hands the number to the binary, and
another process can take it in between: that failed a CI run on
2026-12-03 (`TestMercuryARQExitSaysGoodbyeCallerFloor`). No operating
system's own bus is common to the platforms Mercury builds for (D-Bus on
Linux, COM and named pipes on Windows, XPC on macOS and iOS, Binder on
Android), so none is used.

The design, for Mercury mode only; legacy keeps 8300 and 8301 as they
are:

- **One connection.** Control, data and events travel as framed messages
  on one stream, each with a type and a length; no second socket for
  data.
- **A name on the same machine, not a number.** A Unix-domain socket at a
  path of the instance (`mercury/<name>.sock` under the user's runtime
  directory), which exists on Linux, macOS, Android, iOS and Windows 10
  onward. Who may connect is decided by the file's permissions. A second
  instance of the same name finds the lock held and says which process
  holds it.
- **Or no address.** A host that starts the modem itself talks to it over
  a channel it hands down at start (a socket pair or the standard
  streams). Nothing to configure, nothing to collide.
- **Over the network** (the operator's telephone to the Pi): the same
  messages over the WebSocket server the modem already has
  (`gui_interface/websocket/`, flat JSON commands), announced by
  mDNS/DNS-SD as a service so the client finds it by name, and
  authenticated, which it is not today. With authentication it may bind
  port 0 and let the system choose.
- **On a Pi, socket activation.** The modem accepts a listening socket
  handed down by systemd (and by launchd on macOS): no bind at start, and
  a restart of the modem does not refuse a host that is connecting.
- **One vocabulary** for the three carriers: the commands of this mode
  (call by this protocol; the calling frequency; priority) and its events
  (knocking, granted, moved to a frequency, returned, identified, a
  caller of today reported) are defined once.
- **Rejected:** gRPC and a message broker (a heavy dependency or one more
  process on a Pi Zero, for nothing the above lacks).

For the tests, whatever the mode: the binary accepts port 0, lets the
system choose and reports the port, so the harness never guesses one.
Default behaviour does not change.

### The reference station (owner's decision, 2026-12-03)

No particular radio is required. The reference station is the radio the
operator already owns, a Raspberry Pi bought for it, and free software:

- **What the radio must offer:** frequency and PTT by CAT through Hamlib
  (`-R`, `-A`; `rigctld` when another program shares the radio), and
  audio in and out, from the radio's own USB sound device or from a
  cheap USB audio interface. A radio with no CAT, or a host that tunes
  the radio itself, uses legacy mode. That is the whole rule.
- **What is bought:** a Raspberry Pi (the Zero 2 W is the target), a
  memory card, a supply and a USB cable; for a radio without a sound
  device, a USB audio interface as well.
- **What runs on it:** Mercury, `rigctld`, and a host that reaches the
  operator's telephone or computer over the Pi's own network: no screen
  or keyboard. Candidates for the host, both open: Pat (client) and
  LinBPQ (gateway). Not chosen yet, and nothing written for either.
- **Why a move costs the radio nothing:** the working frequencies are
  within ±16 kHz of A, inside the span one setting of an antenna tuner
  covers, so a move is one CAT command and no tuning cycle (to confirm
  on each example radio).
- **The published examples** are two or three of the most common radios,
  each tried on the air before it is published, with the radio's menu
  settings and the Mercury command line. The first is the owner's
  Icom IC-7300 (one USB cable carries CAT and audio). The others are to
  be one more radio with its own USB sound device and one that needs an
  external audio interface; which models, when somebody has them on a
  bench. An example is a recipe that was tried, not a requirement.
- **To measure on the Pi Zero 2 W before publishing:** Mercury, `rigctld`
  and the host together: processor load in a session at the widest mode,
  and that no audio is lost. The gateway's receiver must pass 300 to
  2,700 Hz once there are calling sub-channels; the single calling
  channel of the first version needs the 1 kHz of the knock.

### Stations of today

They use legacy mode, at both ends. A gateway in Mercury mode does not
answer a plain CALL on the calling frequency; it reports the caller to
its operator and host (41, "never silence"). An operator who must serve
both runs two stations or switches mode by schedule; the modem does not
mix them.

### Later, on the same exchange

A message that fits one frame sent instead of the CALL after the move, and
acknowledged by the gateway before it returns. Bulletins by the broadcast
carousel on a working frequency, announced in grants.

## Steps

1. Done: the model with several gateways (`utils/access_pool_sim.py`).
   Still to add to it: a gateway that goes down, stations of today on
   the calling frequency, misread numbers.
2. `utils/pattern_probe`: the 500 Hz pattern's detection and false
   alarms; a weak knock beside a strong neighbour; two knocks at once at a
   level difference. Done for the 1 kHz form, on a scratch bench (36,
   "Phase 1, measured"): a symbol after the pattern read right against
   SNR (90 % at -9.5 dB from one knock, -12.8 dB from three); the
   identifier's length (one symbol) and the repetition (a train, not a
   repeated symbol: repeating it 0.12 s apart gives no diversity) are
   fixed.
3. Knock with identifier and its reader (with 36): designed and measured
   as above; to build behind `call_knock` and `knock_pending`.
4. Grant frame; recognition; `radio_io` set-frequency; the move, in the
   protocol simulator with a frequency per station and a hearing matrix,
   then in the integration harness with three and more binaries.
5. The host interface of Mercury mode: port 0 in the binary and the
   harness first; then the framed messages on a Unix-domain socket and on
   a channel handed down by the host; then the WebSocket carrier with
   authentication and the mDNS announcement; socket activation; the
   client and gateway host integration.
6. Specification and TLA+ (a model of knock, grant, move, return with two
   gateways and two clients: no state where two sessions share a working
   frequency by this protocol's own moves, none where a gateway waits
   forever off A).

7. The reference station: the Pi image or install script, the owner's
   IC-7300 as the first tried example, then two more radios.

## Tests

- Off: byte-identical to today (traces, `SIM_TRACE`).
- Two gateways hear one knock: exactly one session, the other back on A
  within the bound.
- Two clients knock together: one served, the other served next, no
  session damaged.
- A grant for another number is never taken; a misread number costs one
  round and no session. Two clients with the same number: one session,
  the other back on A.
- A grant nobody answers: the gateway never left A and grants the next.
- A client kept knocking for 30 simulated minutes never goes more than
  ten minutes without a frame that carries its callsign, and sends one
  when it gives up.
- A plain CALL on A to a gateway in Mercury mode: no transmission, a
  report to the host. Legacy mode: byte-identical to today.

## Acceptance

- The model's gain reproduced within a third by the multi-station harness
  with real protocol code, or the findings say why not and the design goes
  back.
- With 16 simulated stations that mostly do not hear each other and one
  gateway: at least 25 messages an hour where today's scheme gives 13,
  priority median under 240 s. With four gateways and 64 clients: at
  least 100 messages an hour where blind calls give 53.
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
