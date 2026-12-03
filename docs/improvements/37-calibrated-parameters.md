# 37 — Receiver parameters calibrated from stored runs (issue #37)

**Kind:** tooling and process; the receiver only reads a compiled table.
**Depends on:** 00-bench; the first candidate is upstream PR 702 (LDPC
early termination).
**Switch:** none of its own. A calibrated value replaces a hand-written one
only through a reviewed change of the generated table.

## Goal

Values such as the point where a failing LDPC decode is abandoned are
measured once and written by hand. They depend on the mode and on which
receiver improvements are on, and they go stale silently when either
changes. Measure them per mode and per switch set, keep every run's data,
choose each value statistically, and regenerate the table at each release.
An idea of the fork's owner.

## Facts

- Upstream's review of PR 702 (2026-12-01): early termination with 15
  iterations minimum, 10 without improvement and 80 % of the checks lost,
  on the stock receiver with `freedv_data_raw_tx`, `ch` and
  `freedv_data_raw_rx`, 100 frames a point: DATAC17 at 2.9 dB 54 -> 46
  (3 seeds, no HARQ), at 3.1-3.2 dB 240 -> 226; with HARQ 166 -> 163 and
  249 -> 240; QAM16C2 at 8.8 dB 55 -> 53; DATAC1 nothing. The same values
  lost nothing in the fork's runs, which had its other receiver switches
  on: the right value depends on the switch set.
- Mercury already sets per-mode iteration limits from measurements written
  into comments (`freedv_700.c`, above `max_iter = 50`: the 16-QAM modes at
  50, DATAC17 kept at 100 because it needs them near threshold).
- Upstream asked for fixed constants and no hidden configuration path (no
  `getenv` in the decode loop, no file read at run time).
- One point of 100 frames at DATAC17's cliff takes about a minute of CPU
  per receiver on x86-64 (upstream measured 47 s per 100 frames at 2.9 dB
  without the rule).

## Design

1. **Stored runs.** One record per measured point: date, Mercury version
   and commit, tool and its arguments, seed, mode, switch set, SNR
   (requested and measured), frames sent and delivered, and per frame the
   iteration at which it converged or was abandoned and the best count of
   satisfied checks. Appended, never rewritten. Text (JSON lines) under
   `calibration/`, small enough for the repository, or in a release
   artefact if not.
2. **Choice.** For each (code, switch set) the most aggressive value whose
   loss over all stored points at the cliff is below a stated bound at a
   stated confidence (for example: no frame lost in 1000 at the cliff, so
   under 0.3 % at 95 %), then one step back as a margin. The rule and its
   numbers go in the generated file's comments.
3. **Generated table.** `modem/freedv/calibrated.h`, written by the tool,
   compiled in. The decoder looks up its code and switch set; anything not
   in the table gets the conservative default (no early termination).
4. **When.** Before each release, by hand: run the tool for the
   combinations in use, append the data, regenerate, review the diff. Never
   in every CI run (minutes a point, and noise would move the table).
5. **Only the combinations in use.** The stock receiver, and each switch
   set a release recommends; others fall back to the default.
6. **Telemetry, later and opt-in only.** A user who agrees shares
   anonymous counts (mode, switch set, iteration at convergence or
   abandonment, the receiver's SNR estimate); no callsigns, no payload. A
   first step needs no network: the `chanstats` log line, sent by hand.
   Privacy and licence review before any code.

Keep it simple (the owner's call): the table is ordinary source. Anyone who
prefers other criteria edits it, or regenerates it with other settings,
and builds their own; nothing checks or prevents that.

## Telemetry, the pieces it needs

Three parts, in this order (the owner's outline):

1. **A sender in Mercury**, off unless the user agrees: appends one
   anonymous record per decode attempt to a local file, and sends the file
   when the station has a connection. A station that is offline for weeks
   (the case Mercury exists for) keeps it and sends it later.
2. **A collector**: a small server that accepts those files. Who runs it,
   where, and for how long is upstream's decision (cost, privacy notice,
   retention).
3. **An analysis program**: the calibration tool reading field records as
   well as bench records, producing the table proposed for the next
   release, and a report the maintainers review.

What field data can and cannot show: it records the iteration at which
frames converged, but a frame the rule abandoned leaves no trace of whether
it would have converged later. To measure the rule's losses on the air, a
small share of abandoned decodes has to be continued to the full limit in
the background and the outcome recorded, which is what proposal 33 (a
shadow decoder) does for whole receivers. Only when the processor has room
to spare (the owner's condition): the receive path must never fall behind
for a measurement. If the decoders are near their time budget (a decode
that ends late against the burst it belongs to, or the receive ring
backing up), no such sample is taken, and the record says how many were
skipped so the analysis knows the sample is not uniform (a loaded Pi 4
would otherwise be missing from the data).

A first step with no server: users attach their `chanstats` logs to an
issue or send them by mail, and the analysis program reads those.

## Tests

- The decoder with the table and without it gives identical bits for every
  frame that converges in the stored data.

## Acceptance

- For the first candidate, the table reproduces upstream's review: no loss
  at the cliffs of DATAC17 and QAM16C2 on the stock receiver within the
  stated bound, and the CPU saving that remains is reported.

## Not in scope

Changing a parameter at run time from measurements on the air; any
telemetry that is not opt-in.
