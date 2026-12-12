# Mercury protocol versioning — DRAFT for discussion

> [!WARNING]
> **Proposal, not decided, not implemented.** This note records an idea that
> still has to be thought through. Statements about the current code were
> checked against the tree (file names are given). Everything else is a
> proposal, and §9 lists what is open. The Knock / Knock Acknowledgement
> design is being discussed elsewhere and is **not written down here**: §5.4
> gives only the part of it this note relies on, as it was described, and its
> wire encoding is not assumed. Related designs exist on the branch
> `claude/mercury-adaptive-modem-o5hsi7` (open PR #18), summarised in §5.3 and
> §5.4: `docs/improvements/36-scanning-gateways.md` (the Knock; the focus of
> this note) and `41-link-contract.md` (capabilities in the CALL).
> `40-coordinated-access.md` is a later phase and is **not considered here**.

A version scheme for the on-air protocol: a **major** and a **minor** number,
a promise that every minor of a major interoperates, a slow and predictable
release calendar, and a wire format that lets two stations find out each
other's version and use the features they share.

---

## 1. Where things stand

What exists today (`datalink_arq/arq_protocol.h`, `modem/framer.h`,
`docs/CAROUSEL-ARQ.md`, "Wire formats"):

- The first byte of every frame is 3 bits of packet type and 5 bits of
  extension. All eight types are in use.
- The only version information is in the connect frames. 1.9.x CALLs (type
  `CALL`) carried a 2-bit protocol version, 1 to 3. Mercury 2.0's (type
  `CALL2`) carry a 2-bit **minor** next to the 2-bit bandwidth token and the
  TX-MFSK-only bit.
- The minor was 1 in 1.9.21 to 1.9.24, 2 in 1.9.25 and 1.9.26, 3 in 1.9.27,
  and wrapped to 0 in 1.9.28. The two bits ran out. 1.9.28 and 1.9.20 both
  send 0 and cannot be told apart. Two development builds cannot be told
  apart either.
- A station connects only to the minors from its lowest to its own
  (`arq_protocol_connect_compatible`). Anything else is logged and not
  answered ("the versions do not connect"). Nothing adapts to a peer's version.
- The code says it itself: *"The next wire break cannot be a plain bump ... It
  needs another field or frame type."*
- The version is the same thing as the release: "1.9.28 connects to 1.9.28
  only", and each release note says who talks to whom.

That is right for a project that changes the air interface in every release
(1.9.25 to 1.9.28 each broke it). It stops being right once stations in the
field, gateways above all, cannot all upgrade the same day.

---

## 2. Two phases

| Phase | Compatibility | Starts / ends |
|---|---|---|
| **Development** (today) | None promised. A release talks to itself, as now. | Ends at the **freeze** |
| **Stable** | Every minor of a major talks to every other minor of that major | Starts at the freeze, with a first major |

The freeze is a decision, not a date this note can set. Until it, nothing
below applies and the current rules stay.

---

## 3. The compatibility contract (stable phase)

Inside a major, for every pair of stations of any two minors:

1. **They connect, and carry data both ways.** There is no "too old" inside a
   major.
2. **The link uses the features both have.** If a station is minor *a* and its
   peer is minor *b*, the link runs at **minor min(a, b)**. A feature added
   in minor *N* is used only when both stations are at least *N*.
3. **Features are cumulative.** Minor *N* contains everything of minors below
   it. Nothing is removed inside a major.
4. **Frozen for the major:** the framer byte, the connect frames (Knock,
   CALL, ACCEPT and whatever follows them), DISCONNECT, the session CRC seed,
   the layout of every frame already sent, and what each ladder level means.
   The wire carries a rung's **level**, not its mode, so a level must keep its
   mode: remapping one is what split 1.9.25 to 1.9.27, and it is a break.
5. **Additions are additive:** a new level above the existing top, a new
   capability bit, a new optional frame. 1.9.28's rung 7 is the model: it
   is offered only by a station that turns it on, and it is sent only to a
   peer that asks.
6. **Unknown is ignored, never refused.** A receiver ignores bits and fields
   it does not know and sends reserved fields as zero. Today 1.9.25 to 1.9.27
   *refuse* the minors below their own, which this rule forbids.
7. **Old behaviour stays in the code.** A station keeps the paths for every
   minor of its major. That is real maintenance, and it is the reason for the
   calendar in §4.

A change that breaks 1 to 6 is **not a minor**. It waits for the next major.

---

## 4. Calendar

- **Development builds change anything**, with no promise (§5.6 says how they
  identify themselves).
- **A stable minor is cut at most once a month**, and only from what has been
  tested between development builds. Nothing reaches stations in a stable
  minor that was not first in development.
- **A major changes only on a fixed cutoff date, 1 January or 1 July**, and a
  cutoff may be skipped.
- **It is announced several months ahead.** Proposed: at least three months
  (§9). The announcement says what breaks, why, and the date.
- **A major is a hard break.** Majors do not talk to each other. Stations
  that have not moved by the cutoff stop connecting to those that have, and
  say so (§5.8). Whether a newer major keeps speaking the older one for a
  while is an open question (§9), but it contradicts the point of §3.7.

---

## 5. What the wire needs

### 5.1 The major must never move

To read a major you must already know where it is. A field that changes
position with the major cannot carry it. So **the place and meaning of the
major are frozen for ever**, as a TLS record version or an SSH banner is,
while everything after it may change with the next major.

Today there is no such field. The frame type does the job (`CALL` for 1.9.x,
`CALL2` for 2.0), and all eight types are used. Two of them are candidates to
be reclaimed at a major cutoff, because their only job now is to say "another
protocol version" (`PACKET_TYPE_ARQ_DATA`, "no longer sent", and
`PACKET_TYPE_ARQ_CALL`, 1.9.x CALL). **To check in the code** before relying
on it. Reclaiming them would cost the diagnostic that names a 1.9.x peer.

### 5.2 The minor needs more bits

Two bits wrapped in five releases. A year of monthly stable releases is up to
twelve minors; **eight bits** leave room. **The minor never wraps.** Running
out of minors forces a major.

### 5.3 Effective version

Both stations learn the peer's major and minor before they use anything
new, and run at `min(minor_a, minor_b)` (§3.2). The caller learns the callee's
from the ACCEPT, and the callee learns the caller's from the CALL.

Today the CALL is a 14-byte frame with no room (callsign in bytes 4 to 13),
which is why the minor got two bits. With the Knock (§5.4) the CALL no longer
has to be ultra short, so it can carry the major, a minor of eight bits and a
capability field, and the ACCEPT can answer with the callee's.

**Minor or capability bits?** Two ways to say what a station can do:

- *A minor,* with the link at `min(minor_a, minor_b)`. Simple, but it couples
  features: one cannot be had without the ones before it.
- *Capability bits,* with the link using the intersection. Independent, and
  it fits features that are a choice and not a version (TX-MFSK-only,
  encryption offer, rung 7, which is off by default).

The branch above proposes the second in `41-link-contract.md`: 16 bits in the
unused tail of the 14-byte CALL (read from the end), an "I read an extended
ACCEPT" bit, the intersection in the ACCEPT's bytes 10 to 13, a written list
of invariants, test builds that set a random unassigned bit ("greasing") to
find stations that mishandle unknown bits, a report to the operator for a
frame it will not answer, and a release matrix in CI. Its stated aim is the
same as this note's: two stations of any two releases either connect or say
why not. What it does not have is a **major**: a number for the breaks that
bits cannot carry. A scheme with both is possible: bits for features, a minor
as the label of the registry release that defined them (for the log and the
calendar), and the major for what breaks. Not decided (§9).

### 5.4 The Knock

As described: a **Knock** is extremely short and carries **no version**. The
only thing it names is a **5-bit caller ID** that the caller picks, after
listening to the frequency so as not to take one in use (as I understand it,
in the Knock itself). A scanning station that detects one stops, answers with
a **Knock Acknowledgement**, and only then does the caller send a **long
CALL**, which carries the version. The Knock exists so that the CALL need not
be ultra short.

What follows for versioning:

1. **The CALL is free to be long.** Nothing that makes a scanner stop depends
   on the CALL's length any more. Today a CALL is about 3.7 s on air against a
   scan dwell of 4 to 17 s (`docs/WINLINK.md`), which is why it was kept
   compact and why the minor got two bits. This is what lifts that limit.
2. **Open, to be decided later:** whether the Knock and the Acknowledgement
   are frozen across majors. The case for it: they carry nothing that needs to
   evolve, so freezing them costs little, and it keeps two majors able to wake
   each other. The case against is not worked out. Until it is decided, §5.7
   cannot count on two majors hearing each other's Knock.
3. **Frozen, across majors:** the *envelope* of the long CALL, enough to read
   its major (§5.1). The rest of the CALL belongs to its major and may change
   with it.
4. **A mismatch is found at the CALL, not at the Knock.** A scanner of another
   major answers the Knock like any other, since the Knock has no version. It
   then reads the CALL's envelope and sees the major differs. See §5.7.

What `36-scanning-gateways.md` says of the Knock (written by another session;
not checked on the air): it is the existing 0.64 s tone pattern, detected 99 %
of the time at −12 dB, with 3 false detections in 24 h of white noise. The
caller repeats it every 1.8 s for one scan cycle, listening between, and then
sends the CALL. A listener that hears it holds the frequency for the CALL,
reports `PENDING` to the host, and may answer with a pattern. That document
has **no ID and no version** in the Knock, and puts "decoding callsigns from
the knock" out of scope. The 5-bit ID and the Acknowledgement of this note
come from the latest description, not from 36 as written. `41-link-contract.md`
keeps the 14-byte CALL as an invariant, which the long CALL of this section
would relax: to settle with that design.

**Unmeasured.** Another session is measuring a **shorter Knock that includes
an ID**. Whether such a Knock is detected is not known. **Decided
(maintainer, 2026-12-12): the Knock keeps its ID.** If the short form is not
detected, the Knock is made longer, until it is. A Knock with no ID would
cause too many problems (§5.7). A different option, a Knock that only
says "stay", is described in §5.5.

Still not assumed: whether the Knock uses a packet type, and what it costs on
air. Those belong to the Knock design and change §5.1.

### 5.5 An alternative: a Knock that only says "stay"

Raised by the maintainer (2026-12-12), as another option next to a Knock with
an ID. The Knock means only: *a client has a message for you; do not leave;
answer if you hear me.* A gateway that answers gets the **full CALL**, with
the version. Many clients may send the CALL; the gateway answers the strongest
first.

Compared with the Knock with an ID (**A**) of §5.4, this one (**B**):

| | A: Knock with an ID | B: Knock that says "stay" |
|---|---|---|
| Detection | Not known for a short Knock with an ID; may need a longer Knock | The plain pattern of 36 is already measured (99 % at −12 dB) |
| Who the Acknowledgement is for | One client, by its ID | Every client that hears it |
| Where contention is settled | At the Acknowledgement, cheaply | At the CALL, which is the long frame |
| The same caller again after a reject | The scanner can refuse that ID | The scanner cannot tell who it is |
| Many callers at once | The ID tells them apart | The gateway takes the strongest CALL |

What B brings, so that it is decided knowing it:

- **Contention moves to the long frame.** If every client that hears the
  Acknowledgement sends its CALL at once, the CALLs collide, and a long frame
  is a long collision. The strongest may still be decoded (capture), but that
  depends on how much stronger it is, and is **not measured**. Slotting would
  help: the Acknowledgement says how many slots, and each client picks one at
  random before it sends (`36` already has "each draws a random delay inside
  the slot and listens before it keys"). The slot count is a few bits and is
  still version-free.
- **The losers learn they lost.** The ACCEPT carries the CRC16 of the caller's
  callsign (`arq_protocol.h`), so a client that hears an ACCEPT for another
  caller knows it was not chosen, and waits.
- **The loop of §5.7 comes back.** The scanner stops for any Knock, so a
  caller that was rejected, for example for an incompatible major, can hold it
  again with its next Knock. The CALL does name the caller, so the gateway
  can remember the callsign for *T*, but only after it has stopped. The
  caller's own wait (option 1 of §5.7) and a limit of stops per *T* are what
  is left; the change of ID (option 3) does not exist here.
- **Nothing in this changes the version.** It is read in the CALL, as in A.

To choose, measure: the capture of the strongest of several simultaneous
CALLs against their power difference; the rate of stops that end in no
connection when incompatible callers repeat; and, for A, the detection of the
short Knock with an ID.

### 5.6 Development builds

A development build is not a stable minor. Proposal: it sends a **development
flag** and a **build revision** of the wire format, and connects only to a
peer with the same revision, or, by an operator setting, to a stable station
at the minor it was built from. That also fixes today's gap: two development
builds cannot tell whether they match.

### 5.7 Mismatch: release the scanner, say why

The Knock wakes a scanner before the versions are known, so an incompatible
caller can hold one. This has happened: KG9NI (minor 3) calling K7EK (1.9.26,
minor 2) on 2026-11-29 held K7EK's scanner 427, 304 and 246 s, with 18
ACCEPTs decoded and ignored (`datalink_arq/arq_fsm.c`, `RX_ACCEPT_OLD`).
So:

- A station that reads a CALL it will not connect to **resumes scanning at
  once**.
- It **may** answer with a short reject, in a frozen layout, carrying its own
  major and minor, so the caller says "incompatible protocol" at once and
  stops calling, instead of retrying until `call_max_s`. A station that cannot
  send it stays silent, as today.

**Not stopping for the same caller twice.** After a reject the scanner must not
stop again for that caller's next Knock. The Knock names only the 5-bit ID, so
that is what it can remember. The ID is picked by listening, which cannot be
perfect: a station that the caller does not hear may hold the same ID, and a
later caller that picks it can be turned away for another's reject. **No
solution is settled.** Options, for discussion:

1. **Make the reject do the work, and the memory a fallback.** The reject
   carries "do not call again before *T*" and the caller obeys. Every
   Knock-capable caller reads the reject (its layout is frozen, above), so the
   scanner needs no memory for them. The ignored-ID list is only for a caller
   that never heard the reject.
2. **Short expiry.** An ignored ID lapses after *T* (minutes, not hours), so a
   collision costs a few minutes.
3. **A caller that is not answered picks again.** (*Liked by the maintainer,
   2026-12-12; the rest are still open.*) After *N* unanswered Knocks
   the caller listens again and takes another ID. "Ignored by mistake" then
   looks like "not heard", and the caller's reaction is the same. It heals
   itself, at the cost of delay. A caller that was rejected for a real reason
   obeys the reject instead and does not change ID to get round it.
4. **Size.** Two callers that cannot hear each other, each picking uniformly
   among 32 IDs, share one with probability 1/32, about 3 %. It matters only
   if the first was rejected within *T* and the second calls within the same
   window, so the harm is a small fraction of that. (Arithmetic only; real
   picks are not uniform, and the figure depends on how many callers share a
   frequency.)
5. **Not the ID alone.** The scanner learns the caller's callsign only from
   the CALL, after it has stopped. Anything keyed on the callsign (the ACCEPT
   already names the caller by CRC) can tell two callers of one ID apart, but
   only after a stop. It cannot decide *whether to stop*.
6. **The gateway could say which IDs are taken.** For example in its beacon
   (`docs/GATEWAY-BEACON.md`). A scanner is on a frequency for seconds, so
   this may cost more than it is worth.

This is 36's own case: the caller repeats its Knock every 1.8 s for a scan
cycle, so a scanner that has refused it hears it again at once. The
ignored-ID list is the scanner's defence against that.

**If the short Knock with an ID is not detected: a longer Knock, not no ID.**
Decided by the maintainer (2026-12-12). Without an ID the scanner cannot tell
one caller from another, which removes the ignored-ID list and the caller's
change of ID (option 3), and leaves only measures that also turn away
legitimate callers. So the ID stays and the Knock grows.

The limit on how far it can grow is the scan dwell. `36-scanning-gateways.md`
gives the hosts' dwell as 4 s per frequency with 0.5 s deaf (RMS Trimode,
upstream issue 527), and its acceptance test also asks for a 1.5 s dwell. A
Knock with its ID, and the Acknowledgement's turn, have to fit inside the
shortest dwell to be supported. The length chosen is therefore a decision on
which dwells are supported. Not measured.

A second effect of a shared ID: both callers take the Acknowledgement for
theirs and send a CALL. The CALLs name their callers, so the gateway tells
them apart, but they can collide on the air.

### 5.8 Telling the operator

A mismatch of major, or of a development revision, is reported with both
versions: "Incompatible Mercury protocol 3.1 from K7EK (this station: 2.4)."
It goes to the log and the WebSocket Session API (`session.ended`, reason
`incompatible_peer`, with `peer_protocol` and `protocol`, in
`WEBSOCKET-SESSION-API-DRAFT.md`). That is task 3.1 of
`UX-DEVELOPMENT-PLAN.md`. The legacy TNC lines (`VERSION`, which VarAC and Pat
parse) stay as they are: that draft's §12.2 freezes the legacy surface.

### 5.9 Protocol number and release number

Separate them. The protocol has its own `major.minor`, shown in `VERSION`, the
GUI and the logs. The program keeps its own scheme (1.9.28 today). Release
notes then say "protocol 2.4" and not a table of who talks to whom.

---

## 6. Getting to the freeze

1. Settle the open questions (§9) and the Knock design.
2. Choose and test the wire changes of §5, **in development builds**, as the
   last breaking change of the development phase. This is the "ladder change
   has to land before 2.0" idea the code already states.
3. Declare the freeze: the first stable major, minor 0. From it, §3 holds.
4. Publish the calendar (§4) with the first cutoff.

---

## 7. Keeping the promise

A promise nobody tests is not one.

- **A compatibility matrix in CI** (`41-link-contract.md` proposes the same
  for releases). Build every stable tag of the current
  major, and run a transfer between each pair and between each and the
  current build. The two-daemon harness already takes two binaries
  (`MERCURY_TEST_BIN_A` and `_B`, `docs/CAROUSEL-ARQ.md`; `tests/integration`).
- **The connect models.** `specs/connect` already models the ladder
  (`SameLadder`) and old-minor connects; extend them to "any two minors".
- **A rule for review:** a pull request that touches a frozen item (§3.4) is
  refused in a minor, by a check that lists the frozen items.
- **Golden frames.** Keep one recorded frame of every type and minor, and
  require every build to decode them.

---

## 8. Cost

The monthly cap and the dev-only churn exist because every stable minor adds a
compatibility path for ever (§3.7). A year of monthly minors is twelve paths.
That is the price of the promise, and a reason to keep minors small and a
major rare.

---

## 9. Open questions

1. Where does the major live (§5.1)? The long CALL's envelope needs a frozen
   place. Reclaim a legacy packet type, an escape, or what the Knock design
   provides?
2. Eight bits for the minor (§5.2): enough, too many?
3. How long is the announcement: three months, six?
4. Does a newer major speak the older one for a transition period, or is the
   cutoff a hard break?
5. Development builds (§5.6): same-revision only, or a setting to reach
   stable stations?
6. Does a security fix that needs a wire change get an exception to the
   calendar? Under what rule?
7. What makes a build "stable": which tests, whose sign-off?
8. What happens to stations of the 1.9.x generations at the freeze? They
   already do not connect to 1.9.28; the note assumes they stay that way.
9. Capability bits, a minor, or both (§5.3)? How do they fit `41-link-contract.md`?
    And should the CALL stay at 14 bytes, as `41` has it, or grow (§5.4)?
10. **Deferred (decided by the maintainers later).** Can the Knock and the
    Acknowledgement be frozen across majors (§5.4)? If not, two majors cannot
    wake each other, and a caller gets silence and no reason.
11. After a reject or a mismatch, how does a scanner avoid stopping for the
    same caller's next Knock? The Knock names a 5-bit ID, picked by listening,
    so a later caller can take a rejected one (§5.7). Unsolved; §5.7 has
    options, the first being a reject that tells the caller to wait.
12. **Decided, but an alternative is open (§5.5):** the Knock keeps its ID; if the short form is not detected it
    is made longer (§5.7). Open: how long it can be, which means which scan
    dwells are supported (4 s, 1.5 s).
13. A Knock with an ID (A), or one that only says "stay" and leaves the choice
    to the CALL (B)? §5.5 lists what to measure to choose.
14. Who owns the calendar, and where is it announced (mailing list, release
    notes, the app's update check)?
