# Notes for coding agents working on this fork

Mercury is an HF data modem (C, gnu11): an OFDM/MFSK physical layer vendored
from codec2 with local changes, and a receiver-driven, erasure-coded ARQ
("carousel") on top. Upstream is Rhizomatica/mercury, branch `mercuryv2`.

## What this fork is for

An improvement programme tracked in GitHub issue #1 of this fork: independent
proposals plus the bench tooling they share, one sub-issue each (#2 to #17
and #19 to #43, except #34, which is a pull request). The working specifications are in the repository:

1. **`docs/improvements/README.md`**: the handbook. Read it first: order of
   work, the four rules, repository map, build and test commands, how to add
   a switch, measurement method, wire-format constraints, and a list of
   pitfalls that already cost time.
2. **`docs/improvements/NN-*.md`**: one specification per proposal (NN is
   the issue number): facts with file and line anchors, design, steps,
   tests, acceptance criteria.
3. **`docs/improvements/prototype/`**: the scratch prototype and raw results
   behind the first measurements. Reference only.
4. **`docs/improvements/COMPUTE-AND-NEURAL-RESEARCH.md`**: what more compute
   (desktop, GPU, neural networks) can and cannot buy, with measurements,
   including ideas already tried that did not work.
5. **`docs/improvements/MODEM73-NOTES.md`**: what another open modem does,
   technique by technique, and which proposal each maps to.
6. **`docs/improvements/TRANSMIT-SIDE-RESEARCH.md`**: what the transmitter
   could do (redundancy sent in instalments, a prefix fitted to the channel,
   sharing the passband), with measurements, including what did not pay.
7. **`docs/improvements/BELOW-NOISE-RESEARCH.md`**: working below the noise:
   energy per bit, ideas from other fields measured or rejected, and a deep
   floor simulated (`utils/deep_floor_sim`).
8. **`docs/improvements/CONNECTION-AUDIT-AND-PLAN.md`**: where a user's
   seconds go from the call to the hang-up, what other systems did about
   each stage, and the plan behind proposals 36 and 40 to 42 (scanning
   gateways, the access protocol for many callers, the link contract, turn
   economy). Raw results in `docs/connection-audit-results/`.

Work one proposal at a time, in the order of the handbook's table, unless
the user says otherwise. Start with `00-bench.md`. Since 2026-12-02 the
owner's order for the fork is the connection plan first: 36, then 42's
local items, 40's model, 41, then 40 itself (one access protocol: a
calling frequency, identified knocks, grants; no intermediate scheme).

**Current work (since 2026-12-01): upstream accepted the improvements as
small pull requests.** Read `docs/improvements/UPSTREAM-PRS-PLAN.md` first:
what upstream asked for, the seven authorised branches, the plan for each,
and how the owner opens a pull request (he does it by hand; this session
cannot write to upstream).

## Rules that are not negotiable

- Every feature has a switch and is **off by default**; with it off the
  build must behave exactly as before, and a test must prove that.
- Receiver-only features must work against an unmodified peer. Wire changes
  are negotiated and need the spec (`docs/CAROUSEL-SPEC.md`) and the TLA+
  models (`specs/`) updated in the same change.
- Nothing is claimed without a measurement made with the project's
  instruments (`utils/`, `tests/sim/`, `tests/integration/`). Report what was
  run, the trial counts and the caveats. If a result is worse than hoped,
  say so; several plausible ideas in this project's history lost on the
  bench.
- Do not retune constants in `datalink_arq/carousel.c` or
  `datalink_arq/arq_protocol.h` on intuition. Each cites the simulation or
  on-air case that set it.
- Line numbers in the specifications drift. Re-locate every anchor with
  `grep` before editing.

## Everyday commands

```sh
make -C modem/freedv libfreedvdata.a -j8   # modem library
make -C utils                               # bench tools
make -C tests test                          # all unit tests
make -C tests SANITIZE_ASAN_UBSAN=1 test    # as CI's sanitizer job
make && make integration-test               # binary + Go integration tests
```

## Conventions

- Measurements on the owner's machines (Pi, AMD PC): never ask him to copy
  or paste reports, and do not hand him a command per run.  Write a job
  script `utils/pi_NAME.sh` that writes `$REPORT`, test it here with a fake
  ssh (see `utils/pi_job.sh`), push it to the development branch, then queue
  it: add `queue/<UTC date>-NAME.job` (`job=pi_NAME`, optional `ref=<sha of
  the commit with the script>` and `args=FULL=1 ...`) to the fork's
  `bench-queue` branch.  A timer on his PC (`utils/bench_queue.sh`, installed
  once with `utils/bench_queue_install.sh`) picks it up within five minutes,
  runs it on the board with `pi_job.sh` and uploads the report to
  `bench-results`; read it with
  `git fetch origin bench-results && git show FETCH_HEAD:results/NAME`.
  A job that cannot run leaves `queue-<id>-status.txt` there.  Each job file
  runs once; use a new file name to repeat it.
- Code, comments, documentation, commit messages and issues are in English.
  The owner of this fork writes in Spanish: answer them in Spanish.
- Commit subject: `area: what changed` (for example `utils: rx_bench, a
  paired multi-variant receiver sweep`). One logical change per commit.
- Comments explain why, with the measurement that justified the choice.
- When a proposal lands: tick its task list in the issue, update the status
  column in `docs/improvements/README.md`, and add a findings document under
  `docs/` in the style of `docs/CLIPPED-QAM16C2-FINDINGS.md`.
- Development branch: `claude/mercury-adaptive-modem-o5hsi7`.
