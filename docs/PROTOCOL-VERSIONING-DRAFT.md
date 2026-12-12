# Mercury protocol versioning — DRAFT for discussion

> [!WARNING]
> **Proposal, not decided, not implemented.** This note records an idea that
> still has to be thought through. Statements about the current code were
> checked against the tree (file names are given). Everything else is a
> proposal, and §9 lists what is open. The Knock / Knock Acknowledgement
> design is being discussed elsewhere and is **not described here**: §5.4
> says only what this note assumes of it.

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

- **Development builds change anything**, with no promise (§5.5 says how they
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
  say so (§5.6). Whether a newer major keeps speaking the older one for a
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
from the ACCEPT, and the callee learns the caller's from the CALL. So the
CALL, which is full today (callsign in bytes 4 to 13), needs a way to carry
them, or another frame does (§5.4). Reserved bytes exist in the ACCEPT (10 to
13 are zero), not in the CALL.

A capability **bitmap** next to the minor is optional. The minor says "the
set of features up to *N*", which is enough while features are cumulative.
Capabilities that are a choice and not a version stay as bits (TX-MFSK-only,
encryption offer, rung 7).

### 5.4 Where it goes: the Knock design

Adding frames to the call path costs airtime, and the call path is what
scanning gateways are sensitive to (a CALL is about 3.7 s on air;
`docs/WINLINK.md`). This note **assumes** that the Knock / Knock
Acknowledgement design carries no version at all, and that it wakes the other
station before any longer frames follow. If so:

1. Knock and its acknowledgement are version-free.
2. The frames after them carry major, minor and capabilities, and can grow
   over the majors.
3. Only the layout of that **first frame after the acknowledgement** is
   frozen for ever (§5.1).

This must be reconciled with the Knock document once it is written.

### 5.5 Development builds

A development build is not a stable minor. Proposal: it sends a **development
flag** and a **build revision** of the wire format, and connects only to a
peer with the same revision, or, by an operator setting, to a stable station
at the minor it was built from. That also fixes today's gap: two development
builds cannot tell whether they match.

### 5.6 Telling the operator

A mismatch of major, or of a development revision, is reported with both
versions: "Incompatible Mercury protocol 3.1 from K7EK (this station: 2.4)."
It goes to the log and the WebSocket Session API (`session.ended`, reason
`incompatible_peer`, with `peer_protocol` and `protocol`, in
`WEBSOCKET-SESSION-API-DRAFT.md`). That is task 3.1 of
`UX-DEVELOPMENT-PLAN.md`. The legacy TNC lines (`VERSION`, which VarAC and Pat
parse) stay as they are: that draft's §12.2 freezes the legacy surface.

### 5.7 Protocol number and release number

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

- **A compatibility matrix in CI.** Build every stable tag of the current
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

1. Where does the major live (§5.1)? Reclaim a legacy packet type, or a new
   escape, or the Knock design's first frame?
2. Eight bits for the minor (§5.2): enough, too many?
3. How long is the announcement: three months, six?
4. Does a newer major speak the older one for a transition period, or is the
   cutoff a hard break?
5. Development builds (§5.5): same-revision only, or a setting to reach
   stable stations?
6. Does a security fix that needs a wire change get an exception to the
   calendar? Under what rule?
7. What makes a build "stable": which tests, whose sign-off?
8. What happens to stations of the 1.9.x generations at the freeze? They
   already do not connect to 1.9.28; the note assumes they stay that way.
9. A capability bitmap next to the minor (§5.3), or only the minor?
10. Who owns the calendar, and where is it announced (mailing list, release
    notes, the app's update check)?
