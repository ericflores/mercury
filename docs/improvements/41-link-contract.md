# 41 — The link contract: capabilities in the CALL (issue #41)

**Kind:** the first step is local at each end and invisible to today's
stations; everything negotiated in this programme then rests on it.
**Depends on:** nothing. **Switch:** `[arq] call_caps`, default off
(off: the CALL's tail is zero, as today).

## Goal

Two stations of any two releases from now on either connect, using what
both understand, or each tells its operator why not. No further change of
the kind that cut releases off from each other in 2026. Audit:
`CONNECTION-AUDIT-AND-PLAN.md`, section 4.10.

## Facts

- The connect frames carry a 2-bit revision, `ARQ_CONNECT_MINOR`, now 3,
  with `ARQ_CONNECT_MINOR_MIN` 3 (`datalink_arq/arq_protocol.h`). There is
  no value left. A station ignores a connect frame below its minimum: the
  operator sees silence.
- The ACCEPT's bytes 10 to 13 must be zero or the frame is dropped
  (`arq_protocol_parse_accept`, `arq_protocol.c`; `arq_known_bits.c` uses
  them as known bits).
- The CALL's callsign field is 10 bytes; the arithmetic code takes 3 to 7
  of them; the builder zeroes the rest and the decoder does not read it
  (`arq_protocol_build_call`). Measured
  (`docs/connection-audit-results/caps/`): for ten callsigns, 20,000
  random tails each, every frame decoded to the same callsign.
- All eight packet types are in use; level 7 of the rung field is free
  and dropped as corrupt by today's stations (`decode_ctl`, `carousel.c`).
- Callsigns with "/" cannot be encoded ("Unknown symbol").
- Upstream's `docs/EFFICIENCY-FOLLOWUPS.md` (compression, #562) notes
  that a capability vector needs room in the connect frames.

## Design

- **Where.** The last two bytes of the CALL's callsign field (the code took
  3 to 7 of the 10 bytes for the ten callsigns measured, so at least 3 were free;
  the builder refuses the capability bytes, and sends zeros, when the
  code needs them). Read from the end, so that the layout does not depend
  on the callsign's length.
- **What.** 16 bits: one "I read an extended ACCEPT" bit, and one bit per
  optional behaviour as each is specified (42's items, the eighth rung,
  40's frames, 04/28). Zero means a station of today. A bit is defined
  only in `docs/CAROUSEL-SPEC.md`, and never reused.
- **The answer.** A callee that knows the bits answers a caller that set
  "I read an extended ACCEPT" with the intersection in the ACCEPT's bytes
  10 to 13. It answers every other caller with zeros, as today. The
  known-bits decoder is told which.
- **Invariants, written in the specification.** What no release may
  change: the 14-byte connect frames on the control mode and the floor,
  the position and coding of the callsign, the called station's CRC, the
  session id, the meaning of zero in the tail and in bytes 10 to 13, and
  that an unknown capability bit is ignored.
- **Greasing.** With the switch on, test builds set one random unassigned
  bit in a share of CALLs, so that a station that mishandles unknown bits
  is found in the bench and not in the field.
- **Never silence.** A station that decodes a connect frame it will not
  answer (revision below its minimum, bandwidth it does not have) reports
  it to the host and the log with the caller's callsign and the reason.
  Whether to also answer on the air is left for a later step: a refusal
  frame the old caller cannot read helps nobody.
- **Release matrix.** CI builds the last releases' tags and connects each
  to the current tree in the integration harness.

## Tests

- Unit: a CALL with capability bytes decodes to the same callsign, id and
  bandwidth in today's parser (a copy of the parser at the current tag,
  kept in the test); every callsign length; the builder falls back to
  zeros when the code is long.
- Sim: capability on against off in both orders: a session, identical in
  airtime to today's. On against on: the intersection reaches both ends.
- TLA+: the connect model gains the two bytes and the rule; the invariant
  "an old station's view of the frame is unchanged".
- Integration: the release matrix.

## Acceptance

- Off: frames byte-identical to today's (test).
- On, against a station of today: sessions unchanged (test, sim and real
  binaries).
- The specification has the invariants and the bit registry.

## Not in scope

Using any capability (each proposal defines its own bit). Callsigns with
"/" (report upstream; a separate fix).
