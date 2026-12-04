# 42 — Turn economy and links that differ each way (issue #42)

**Kind:** two local items first; the rest negotiated (needs 41).
**Depends on:** 00-bench; 41 for the negotiated items.
**Switch:** one per item, all default off: `[arq] asym_start`,
`accept_data`, `one_keydown`, `ack_hangup`.

## Goal

A mail session spends its seconds on the message. An empty check on a good
link goes from 41.6 s towards 24 s; a low-power station's session stops
paying for an inference made at the connect. Audit:
`CONNECTION-AUDIT-AND-PLAN.md`, sections 4.4 and 4.6.

## Facts

All from `tests/sim/winlink_bench` (protocol simulator, 10 seeds) and its
trace (`SIM_TRACE=1`); raw output in `docs/connection-audit-results/`.

- An empty check at 20 dB is 11 transmissions and 41.6 s for 145 bytes:
  18.7 s of control frames, 9.9 s of data frames, 12.4 s with nobody
  keyed.
- The ACCEPT and the callee's first data are two keydowns with a poll of
  the caller between them. The acknowledgement of the last block and the
  first data the other way are two keydowns. The hang-up is a DISCONNECT
  and its answer after the last acknowledgement, 12 s.
- Upstream measured the same shape (`docs/EFFICIENCY-FINDINGS.md`: 23 to
  69 % of airtime on control in message traffic) and lists the remedies
  as candidates D and G of `docs/EFFICIENCY-FOLLOWUPS.md`.
- At the connect the caller sets `car_ctl_deaf` when both the CALL and the
  ACCEPT went on MFSK, and then starts its own receive direction on the
  floor (`fsm_calling`, `arq_fsm.c`: `if (sess->car_ctl_deaf)
  sess->car_rx_level = 0`). With a client heard at the floor and a gateway
  heard at +15 dB, the strong direction climbs one rung a round and the
  session takes 372 s for 5 kB against 83 s on a symmetric 15 dB link.
- A scratch build that does not set it when the callee reports the CALL
  below 0 dB and the ACCEPT arrived at 6 dB or more
  (`docs/connection-audit-results/asym/`): 178.8 to 158.0 s (check),
  549.6 to 436.4 s (send 1 kB), 372.4 to 244.8 s (receive 5 kB); the same
  ratios at −10/+20 dB; no change in the six other channels tried.
- In that session the client still sends eleven MFSK control frames of
  13.5 s: 148 s of 245 s.

## Design

In the order to build.

1. **`asym_start` (local).** As the scratch build, with the thresholds as
   named constants citing these runs. Before it is proposed as a default:
   the SNR an MFSK frame reports at high levels on real modems (the rule
   reads it).
2. **Call the floor first to a station last reached there (local).**
   Needs the per-peer memory upstream measured (candidate A); a wrong
   memory costs one 13.5 s frame. Arithmetic: 40 s of a 67.5 s connect.
3. **`accept_data` (negotiated).** The callee's keydown with the ACCEPT
   goes on with its first data frames at the start rung, as if polled.
   Arithmetic: 3.3 s a session.
4. **`one_keydown` (negotiated).** A station that owes an acknowledgement
   and has data sends both in one keydown; the peer's poll for that data
   is implied. Arithmetic: 5.8 s per change of direction.
5. **`ack_hangup` (negotiated).** The last acknowledgement says "and I am
   done"; the peer's answer ends the session. Arithmetic: 8.7 s.
6. **Measured guards (negotiated).** As upstream's candidate G: each end
   reports its measured turnaround; the guard is that plus a margin, with
   today's value as the ceiling.
7. **A short control frame for the floor (negotiated; modem work).** 14
   bytes at the floor's energy per bit in about 3 s. Its own proposal when
   reached: it is a waveform.
8. **The CALL says how the caller last heard the callee** (two bits in
   41's tail), so that the ACCEPT comes on a frame that fits.

Each of 3 to 5 changes who keys when; the TLA+ models and
`docs/CAROUSEL-SPEC.md` change with them, one at a time.

## Tests

- Each switch off: traces byte-identical to today's (`SIM_TRACE`, the
  full grid of `docs/connection-audit-results/sessions/run.sh`).
- Each switch on: the grid again; the property tests of `tests/sim`
  (`sim_props`, `car_explore`) with the switch on; no collision the turn
  rules did not have before.
- Item 1: `winlink_bench` on asym channels both ways, and on every
  symmetric channel of the grid (no change allowed there).
- Items 3 to 5 against a peer without the capability: today's session.
- The session bench with the real modem (audit, H4) before any of the
  times is quoted outside the project.

## Acceptance

- Item 1: the scratch build's ratios reproduced by the switched build; no
  channel of the grid slower.
- Items 3 to 5 together: an empty check at 20 dB in 26 s or less in the
  simulator, with no loss on any channel of the grid at the medians.
- If an item does not reach half of its arithmetic, the findings say why.

## Not in scope

Fewer turns in the mail dialogue itself (the mail software's side);
compressing its fixed lines (audit, C7).
