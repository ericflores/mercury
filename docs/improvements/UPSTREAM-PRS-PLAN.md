# Plan: the improvements as small pull requests to upstream

Written 2026-12-01 for whoever continues this work (a person or another
coding agent). It is the working plan, not a specification. Keep it up to
date: tick what is done, and correct what turns out wrong.

## Strategy: two tracks (owner's decision, 2026-12-02)

1. **The fork develops what the owner and this programme judge necessary**,
   at its own pace, every feature behind its switch: the decode chain (38),
   the faster decoder (39), the rest of the handbook. Other people use it
   directly: Shaun (armysarge, a weak-signal fork that tracks mercuryv2 and
   benches against VARA HF) said in upstream issue 699 that he will merge
   `claude/mercury-upstream-proposal` with the switches off and turn them on
   one at a time. Keep that branch the one for other people: upstream's
   latest `mercuryv2` (the owner presses "Sync fork" for it) plus the
   features that are measured and done, with the corrections the upstream
   reviews brought (early termination as in upstream PR 702: DATAC1 only,
   70 %). Experimental work stays on the development branch until measured.
2. **Upstream gets the simple improvements as small PRs, roughly in
   Pedro's order** (the seven branches below), so as not to overload the
   two reviewers (Pedro, Rafael) while the owner builds a reputation with
   them. Working rule: **at most two upstream PRs open at once**; the next
   one is prepared when one of them is merged or closed. The bigger work
   (known bits, OSD, the MFSK loop, the faster decoder) goes upstream later,
   one small PR per job, once sessions (and if possible the air) show it
   pays.

## Where things stand

- Upstream answered the proposal (Rhizomatica/mercury issue 699, Pedro
  Messetti, 2026-12-01): **yes to small PRs, one per improvement**, and yes
  to an on-air test (they will come back about scheduling).
- The fork's owner (Eric, KP4PT) **authorised pushing these seven branches
  to the fork**, one at a time as each is ready and reviewed:
  `feat/ldpc-early-stop`, `feat/rx-notch`, `feat/rx-blanker`,
  `feat/chanstats`, `feat/rx-bandstop`, `feat/noise-weight`,
  `feat/ofdm-receiver`. Also authorised on 2026-12-02: `feat/known-bits` (proposal 38 stage 1:
  known bits pinned on a failed control frame, modem and ARQ side) and then
  `feat/mfsk-iterative` (the MFSK demodulator-decoder loop built on it, then
  OSD), submitted one after the other. No
  other new branch without asking him.
- This session cannot write to Rhizomatica/mercury (no API access, no
  push). **The owner opens each PR by hand in the browser**; he has never
  done it before the first one, so give him a step-by-step file each time
  (model: the one written for the MFSK fix, kept in the session's
  scratchpad; its content is reproduced in "How the owner opens a PR"
  below).
- Upstream issues and PR pages are public and can be read as web pages.
- `fix/mfsk-frame-behind-lost` (pushed to the fork) is **not** to be
  opened: upstream fixed the same two causes the same way in their PR 701,
  merged 2026-12-01. Only difference: ours also moved the postamble
  search's restart (`SCAN_OVERLAP_SYMB + 2`); no measured effect.

## Upstream's reply of 2026-12-04 (Pedro Messetti, issue 699)

**Merged into `mercuryv2`: #702 (LDPC early stop) and #703 (carrier
notch).** "The method worked well: small PRs, off by default, measured
on the stock tools, and reviewed one at a time. Let's keep that pace."
No upstream PR of this fork is open now.

What he asked for next, each as its own PR:

1. **The agreed order continues:** the impulse blanker, then the
   telemetry line, the band-stop, the noise weights. (The blanker is on
   hold by the owner's decision of 2026-12-01, below; whether to lift it
   or to tell upstream why it waits is the owner's call.)
2. **`rx_ldpc_fast` may come earlier** than its place: many stations run
   on a Raspberry Pi, "a 5x faster failed decode matters more there than
   any dB". Conditions, and where each stands on the development branch:

   | condition | state |
   |---|---|
   | a test that runs every code through the stock decoder and the fast one on random codewords at each code's cliff, and requires identical bits, iteration counts and `parityCheckCount` | done (2026-12-04): `test_identical_at_each_codes_cliff` in `tests/modem/test_ldpc_flat.c`: the 25 codes of `ldpc_codes[]`, the cliff found per code by bisection, decodes there and 0.4 dB either side, each code required to show both failed and converged decodes (converging in up to 98 of 100 iterations); posterior compared too. Seven kernels on the x86 runner |
   | each path (scalar, SSE2, AVX2, AVX-512, NEON) forced through a function call, not an environment variable read in the decoder | done: `ldpc_flat_force()` and `ldpc_flat_new_variant()`; `getenv("MERCURY_LDPC_SIMD")` is gone from `ldpc_flat.c` and read once in `modem/modem_freedv.c` instead. The tests loop over `ldpc_flat_variants()`, so a runner covers every kernel its CPU executes. NEON runs only in the macOS arm64 unit-test job; the Linux arm64 and armhf builds are cross-compiled and not run, so a Raspberry Pi is covered by a run on the owner's machines (`utils/pi_ldpc_simd.sh`): to say in the PR |
   | a scalar fallback for every other CPU | there since the first version (`"scalar"`, always first in `ldpc_flat_variants()`) |

   "If that holds, a separate switch may not be needed at all": the fast
   decoder could replace the old one, perhaps after one release behind
   the switch. The branch `feat/ldpc-fast` was **authorised by the owner
   on 2026-12-04**. **Pushed 2026-12-04**, rebuilt the same day on upstream
   `70b878b4` with the stock decoder's second stop followed (forced push,
   authorised for this branch only), and **opened by the owner as upstream
   pull request 735** (three commits, head `e2427b41`; the text and the steps for the owner are in
   `docs/improvements/pr-texts/ldpc-fast.md`). The upstream version builds
   the decoder when the instance is opened (`ldpc_flat_attach()`), takes
   the first of AVX-512, AVX2, SSE2, NEON by a fixed order (no timing, no
   lock, no global), ships four kernels (the AVX2 and SSE2 ones are the
   fork's no-gather variants under the plain names) and adds a
   per-instance decode count so the tests can see the switch reach the
   decoder. Verified there: `make -C tests test`, ASan/UBSan, TSan, a
   32-bit x87 build of the two tests, `make integration-test` off and on,
   three mutations. The PR is the flat decoder
   and its kernels only (proposal 39), not the OSD kernels
   (`ldpc_osd.c` still reads `MERCURY_OSD_SIMD` with `getenv`: to change
   the same way before OSD is sent).
3. **`rx_known_bits` and `rx_osd` need a measurement before they are
   PRs.** Every frame is protected only by its CRC16; each extra decode
   of a failed frame is one more chance in 65,536 of a wrong codeword
   passing. With 2 known-bit guesses and 4 OSD candidates, about 8
   candidates a failed frame: a false accept about every 8,000 failed
   control frames, and a frame recovered with pinned bits looks exactly
   like the frame the ARQ expected. "No wrong frame in 2,117 recoveries"
   does not measure it. To measure:
   - noise only, and the frames of another session (a different CRC
     seed), with every recovery switch on, for at least 10^6 failed-frame
     attempts: wrong frames per attempt, enough to see a rate near 10^-4
     and to bound it below 10^-5;
   - the effective number of CRC tests per failed frame, as a figure in
     the findings document;
   - consider leaving DISCONNECT out of the guesses: a wrong one ends a
     working session, a missed one costs a timeout.

   **State (2026-12-04): measured locally, and the bound is not met as
   built** (`docs/FALSE-ACCEPT-FINDINGS.md`). 13.3 CRC tests per failed
   frame on noise, 2.5e-4 wrong frames per failed frame measured (9 in
   35,999; 21 in 135,088 over every population, 24.8 predicted from the
   tests). A margin rule added to the chain as an option, off by default
   (only the OSD list's first word, and only when the second is 0.008 of
   the soft bits' magnitudes further): 0.049 tests per failed noise frame,
   7.5e-7 predicted, for 81 % of the recoveries kept (82 % of the chain's
   gain over known bits alone on real bursts, 4 rows of 300). Without the
   DISCONNECT guess: a fifth fewer tests; 3 of the 21 wrong frames were a
   DISCONNECT. The 10^6 run that counts it is `utils/amd_false_accept.sh`
   on the owner's desktop (about 35 core-hours). To decide with its
   result: whether the margin rule becomes part of `rx_osd` (then with a
   modem switch or built in), and whether DISCONNECT leaves the guesses.
   Not a PR before that.
4. **`rx_mfsk_iterative`** fits the usual pattern and comes after the
   list above.
5. **`rx_improvements` / `MERCURY_RX_ALL` last**, once most switches are
   upstream. On the fork it now also turns on `rx_ldpc_fast` and
   `rx_mfsk_iterative`, so results taken with it do not compare with
   upstream's.
6. **For the outside bench (Shaun):** the commit of the branch and the
   exact switches of each run; first all switches off, checked against
   plain `mercuryv2`; above all, any frame delivered that was not the one
   sent.

Order of work that follows (owner to confirm): `rx_ldpc_fast` as the next
PR; the false-accept measurement of item 3 in parallel, since it is a
bench run and no PR; then the telemetry line, the band-stop and the
noise weights; the blanker when its question is answered.

## What upstream asked for (requirements for every PR)

1. **Code and tests only**: the feature, its switch (ini key and
   environment variable), its unit test, a short findings note for that
   feature. **Not** the handbook, the proposal specs, the research notes,
   the prototypes, `CLAUDE.md`, or the fork's bench tools.
2. **Off by default, with a test that proves it.**
3. **Rebased on current `mercuryv2`, CI green.** Keep the TSan job inside
   its 30-minute limit by making the slow receiver tests lighter under
   TSan (GCC defines `__SANITIZE_THREAD__`; clang has
   `__has_feature(thread_sanitizer)`): fewer trials, never fewer
   assertions. **Do not touch `.github/workflows/`.** (The fork's own PRs
   18 and 34 raised the limit to 60 minutes; that change must not travel.)
4. **No bench-only tuning knobs in the production path.** Their example:
   `LDPC_ES_MIN`, `LDPC_ES_STALL`, `LDPC_ES_FRAC` read with `getenv()`
   inside the LDPC decode loop into function-level statics: a data race
   and a hidden configuration path. Fixed constants in the code; sweeps
   belong to bench tools. Before each PR: `grep -n 'getenv\|static '` over
   everything it adds to a receive path.

Their order, least risky first: early termination, notch, blanker,
telemetry line, band-stop, noise weights, then the three OFDM-internal
ones (about 1k lines in `ofdm.c`, "the closest review").

## Method for every branch

1. `git fetch https://github.com/Rhizomatica/mercury mercuryv2`, then a
   new worktree and branch from `FETCH_HEAD`. Upstream moves several
   commits a day: fetch again just before pushing and rebase if it moved.
2. Bring the feature over from `claude/mercury-upstream-proposal` (commit
   list per branch below). Those commits also touch `utils/rx_bench.c`,
   `utils/rx_replay.c` and documents: leave those parts out. Expect
   conflicts in `common/cfg_utils.{c,h}`, `mercury.ini.example`,
   `tests/Makefile`, `Makefile`, `modem/Makefile`, `modem/modem.c`: keep
   everything upstream has.
3. `MERCURY_RX_ALL` / `rx_improvements` (the meta-switch) is the fork's:
   leave it out of every PR unless upstream asks.
4. Findings note: `docs/<FEATURE>-FINDINGS.md`, about one screen. Only
   numbers that are in the fork's findings documents; say they were
   measured with the fork's `utils/rx_bench` (link the fork) and on which
   version. Prefer the 1.9.26 re-measurements
   (`docs/REMEASURE-1.9.26-FINDINGS.md`, `docs/LADDER-1.9.26-FINDINGS.md`).
5. **Never write a fork issue number as `#N` in anything that goes
   upstream**: GitHub links it to an unrelated upstream item (their reply
   shows "#23" turned into their MinGW PR).
6. Verify, and keep the outputs: `make -C tests test`; the new test alone
   under `SANITIZE_TSAN=1` (time it) and under `SANITIZE_ASAN_UBSAN=1`;
   `make integration-test` with the switch off and with it on (real time,
   25 minutes each; nothing CPU-heavy beside it); each new test must fail
   without the code it tests.
7. Commit messages: upstream's style (`area: what changed`, a body with
   the why and the measurement), the session's two trailer lines, no other
   model name.
8. Review the diff yourself against the four requirements, push the
   branch, check the compare page shows what you expect, write the
   step-by-step file with the PR title and body, and hand it to the owner.
9. When upstream reviews: the owner pastes their comments; fix on the same
   branch (no force-push once a PR is open unless they ask for a rebase).

## The branches

### 1. `feat/ldpc-early-stop`: opened as Rhizomatica/mercury#702 (2026-12-01)

Four commits on upstream `653d4669`; the PR description is the owner's
(he removed the line about the AI assistant: he told Pedro directly). This
session cannot watch upstream PRs: ask the owner to paste the review.

- **What:** a decode on a long LDPC code is abandoned when its count of
  satisfied checks has stalled low. Saves CPU on frames that fail.
- **Source commits:** `593537c`, `873b570` (cfg part only), `9cc5afc`.
- **Files:** `modem/freedv/mpdecode_core.{c,h}`, `freedv_api.{c,h}`,
  `modem/modem_freedv.{c,h}`, `common/cfg_utils.{c,h}`,
  `common/mercury_engine.c`, `mercury.ini.example`,
  `tests/modem/test_ldpc_early_stop.c`, `tests/Makefile`.
- **Must fix:** remove the three `LDPC_ES_*` getenv knobs (requirement 4).
- **Numbers (1.9.26):** a failed DATAC17 frame 0.34 → 0.14 s of CPU,
  QAM16C2 0.19 → 0.11 s, no frame lost, 40 trials a point. Limited to
  codes of 2048 checks or more because it lost frames on the short ones
  (`docs/RX-EFFORT-FINDINGS.md`, measured on 1.9.23).
- **Risk:** low. The decoder is shared by every OFDM mode: the off test
  must compare outputs bit for bit.

### 2. `feat/rx-notch`: opened as Rhizomatica/mercury#703 (2026-12-01), five commits on `653d4669`

PR text: `scratchpad/pr-rx-notch.md` (also reproduced in the session). The
notch state is now per thread on the heap (`rx_notch_new`, NULL when off);
`rx_notch_fft` is private here and the band-stop PR must export it.
Integration passed with `MERCURY_NOTCH=1`; the waterfall shows the notched
audio (as in the fork).

Original plan:

- **What:** an automatic notch for steady carriers in the captured audio,
  ahead of every decoder.
- **Source commits:** `45902f9`, `1f60f83`; the notch's own-signal tests
  for the 1.9.26 rungs from `432a06a` / `7c14443` (split out the notch
  part of `tests/modem/test_rx_filters_ladder.c`, or carry that file with
  only the notch test and let PRs 3 and 5 add theirs).
- **Files:** `modem/rx_notch.{c,h}`, `modem/modem.c` (the call in
  `rx_thread()`), `modem/Makefile`, `Makefile` (object lists appear
  twice), cfg files, `tests/modem/test_rx_notch.c`, `tests/Makefile`.
- **Watch:** `rx_notch_fft` is exported because the band-stop uses it;
  keep it static here and export it in PR 5. `test_rx_notch` took 8 s of
  CPU under TSan locally: fine.
- **Numbers (1.9.26):** DATAC17 at +8 dB, a carrier 10 dB over the burst:
  0 → 40 of 40. Older: holds to +20 dB in every mode
  (`docs/NOISE-WEIGHT-FINDINGS.md`, 1.9.23).

### 3. `feat/rx-blanker`: ON HOLD (owner's decision, 2026-12-01)

Not to be sent until there is a better idea; the owner is building a
reputation with the maintainers and does not want a forced fix. What was
found: in a clean session (`MERCURY_BLANKER=8`, white noise, bursts about
12 dB in-burst SNR) the only blanking was 38 samples (4.75 ms) at the start
of one peer burst that rose 14 dB over the noise before it: the
start-of-burst test (lower quartile of the lookahead's second half against
`SUSTAIN_FRACTION` x threshold) is marginal for bursts 12 to 14 dB over the
noise. Comparing the quartile with the tracked level instead (1.0 x level)
removed it on that recording but failed one of the 20 seeds of
`test_impulses_blanked_at_the_recommended_threshold` (3.14 % of the
impulses' energy left against the test's 1 %). That 1 % is the fork's own
bar, set when the test was written, not derived from frames lost: the
question to measure next time is frames delivered (bench, impulses 25 to
35 dB) with each variant, not energy left. Skip to branch 4 meanwhile.

Original plan:

- **What:** an impulse-noise blanker on the captured audio.
- **Source commits:** `6446ac9`, `b8bdb3f`, `4cc9654`; its part of the
  ladder test.
- **Files:** `modem/rx_blanker.{c,h}`, `modem/modem.c`, Makefiles, cfg,
  `tests/modem/test_rx_blanker.c`.
- **Open question to settle before the PR:** in sessions with no impulses
  on the channel the blanker (threshold 8) reported up to 0.10 % of
  samples blanked, where its unit test allows 0.01 % of a burst
  (`docs/LADDER-1.9.26-FINDINGS.md`, "Seen on the way"). Find out which
  samples it takes (burst onsets after a gap? the station's own
  transmit-to-receive edge?) and either fix it or state it in the note.
  Upstream will see the log line.
- **Numbers (1.9.26):** DATAC17 at +8 dB with impulses: 0 → 40 of 40.
  Threshold 8 over 40 realisations leaves at most 0.33 % of the impulse
  energy (`docs/BLANKER-FINDINGS.md`).

### 4. `feat/chanstats`

- **What:** one telemetry log line per OFDM packet (logging only).
- **Source commits:** `b304f36`, `175510b`, `4cbfaca`, `b5fe599`, **minus
  the classification** (`5a5b291`, `a07c071` were removed again by
  `36e7b14`; the proposal branch's final state is the reference).
- **Files:** `modem/modem_freedv.{c,h}`, cfg (`[main] chanstats`),
  `tests/modem/test_chanstats.c`.
- **Watch:** `test_chanstats` took 30 s of CPU under TSan locally; trim
  its 80-burst Doppler loop under TSan. `utils/chanstats_bench` stays in
  the fork. State the known weakness: `dly` reads 0 on the 7 ms NVIS
  preset (`docs/CHANSTATS-FINDINGS.md`).

### 5. `feat/rx-bandstop`

- **What:** finds a narrow keyed foreign signal (RTTY, FT8) inside a wide
  mode's passband and cuts that stretch out of the payload decoder's
  audio.
- **Depends on:** PR 2 merged (it uses the notch's FFT); say so in the PR,
  or include the export in this one if PR 2 is still open.
- **Source commits:** `2526d2a`, `aa5de28`, `e4d0f93`, `9d71724`,
  `21a8b79`, `8ad4244`; its part of the ladder test. Leave out `4d77f95`
  (meta-switch) and the bench tokens.
- **Files:** `modem/rx_bandstop.{c,h}`, `modem/modem.c` (gate and wiring,
  `rx_worker_t.synced`), Makefiles, cfg, `tests/modem/test_rx_bandstop.c`
  (it links `utils/chanutil.c` and `common/watterson.c`: check both exist
  upstream under those names).
- **Watch:** `test_rx_bandstop` took 131 s of CPU under TSan locally: the
  heaviest of the filters; cut train lengths and seed counts under TSan.
  The PSK3 gate (`8ad4244`) is shown by a unit test only. Upstream has
  since added a short control frame "PSKC" (their PR 629): check what its
  backend reports as sync and whether its bursts can reach the detector,
  as was done for PSK3 (handbook, pitfall 24).
- **Numbers:** DATAC1 at +5 dB, RTTY-like 10 dB over the burst: 0 → 37 of
  40 (1.9.23); DATAC17 at +8 dB: 0 → 40 of 40 (1.9.26). Reacts in 5 to
  11 s; measured only from 10 dB over the burst
  (`docs/BANDSTOP-FINDINGS.md`).

### 6. `feat/noise-weight`

- **What:** on a failed frame, one more decode with the soft bits of
  interfered carriers scaled down.
- **Source commits:** `4fb77e9`, `e0f78b3`, `36ffb52`.
- **Files:** `modem/freedv/` (the attempt in `freedv_700.c`, the profile
  in `ofdm.c`), cfg, `tests/modem/test_noise_weight.c`.
- **Watch:** this is the first PR inside `modem/freedv/`'s receive path:
  it and PR 7 share the "extra attempt after the stock decode failed"
  scaffolding (the attempt list, the timing-log line naming the attempt
  that delivered: `648ef68`). Decide which PR introduces that scaffolding
  and keep it minimal. `test_noise_weight` took 265 s of CPU under TSan
  locally: it must be cut hard under TSan.
- **Numbers:** DATAC1 at +5 dB, RTTY-like 3 dB under the burst: 0 → 39 of
  40; QAM16C2 at +14 dB, 10 dB under: 0 → 30 of 30
  (`docs/NOISE-WEIGHT-FINDINGS.md`, 1.9.23; not re-measured on 1.9.26
  except together with the band-stop).

### 7. `feat/ofdm-receiver` (probably three PRs)

- **What:** the second channel estimate over more pilots, the recycled
  cyclic prefix, and the FFT window tracked from the pilots' delay
  profile. About 1k lines in `ofdm.c`.
- **Source commits:** estimate `e328fa3`, `e2b31a3`; prefix `484577d`,
  `dad09ee`; window `fc485fd`, `859ab78`, `05b3ea3`; shared `648ef68`.
- **Ask upstream first** whether they want one PR or three (the owner
  authorised one branch name; three branches need his word). Suggested
  split and order: estimate, then prefix (it builds on the estimate's
  attempt), then window tracking.
- **Watch:** `test_ofdm_chanest` 379 s, `test_ofdm_cprecycle` 375 s,
  `test_ofdm_profile` 240 s of CPU under TSan locally: these are what
  broke the 30-minute limit. Upstream changed the geometry of DATAC17 and
  QAM16C2 (4 ms prefix, a pilot row in eight) after these were written:
  the tests pass, but the window tracking was built for a 6 ms prefix and
  recovers much less on 4 ms (DATAC17 on the 7 ms NVIS preset: 40 of 40
  on 1.9.23, 18 to 19 of 40 to 60 on 1.9.26). Say so in the note.
- **Numbers (1.9.26):** estimate + prefix move the white-noise threshold
  from +3.5 to +1.4 dB on DATAC17, +9.6 to +7.8 dB on QAM16C2, 1.0 to
  2.0 dB on the five new OFDM rungs; DATAC17 on CCIR Poor at +6.2 dB 26 →
  40 of 60.

### File layout for the decode-chain PRs (proposal 38; owner's request, 2026-12-02)

The owner asked that each new file do one job and that existing files
carry only the call sites, so that each review is simple. Lay the
`feat/known-bits` and `feat/mfsk-iterative` branches out so, when they
are assembled on upstream:

| new file | its one job | unit test |
|---|---|---|
| `datalink_arq/arq_known_bits.{c,h}` | from the ARQ's state, the frames expected next and the bits of each it knows (value + mask); no modem code | `test_car_known_bits` |
| `modem/freedv/ldpc_pins.{c,h}` | pin known bits into an LLR array; check that a decode kept them | its own |
| `modem/freedv/ldpc_codeword.{c,h}` | is a hard decision a codeword (re-encode), now in `interldpc.c` | its own |
| `modem/freedv/ldpc_bp_resume.{c,h}` | sum-product in instalments (N iterations, stop, continue) with posteriors summed over iterations, by calling the existing `init_c_v_nodes` / `SumProduct` and reading their message arrays: no change to `mpdecode_core.c` (the bench did exactly this, bit-identical to an uninterrupted run) | its own |
| `modem/freedv/ldpc_osd.{c,h}` | OSD order 1-2: the best candidates from LLRs and a reliability order; knows nothing of CRCs or frames | its own |
| `modem/freedv/decode_chain.{c,h}` | pins, capped BP, OSD, with the CRC check passed in as a function | its own |
| `modem/mfsk/mfsk_known_bits.{c,h}` | the floor layout of a hypothesis and its re-decode | its own |
| `modem/mfsk/mfsk_iter.{c,h}` (and the demapper and decoder in their own files if they separate cleanly) | the BICM-ID loop | its own |

What stays in existing files: keeping a failed frame's soft bits and one
call into the chain (`freedv_700.c`, `modem_mfsk.c`); the switch read once
at open (`cfg_utils`, `modem_freedv.c`), as for every switch; the ARQ
publishing its hypotheses on a change of state (one call); the backend
hooks; the Makefiles. Split into PRs by job: known bits first, then OSD
with the capped schedule, then the MFSK loop.

## How the owner opens a PR (he does this by hand)

1. Open
   `https://github.com/Rhizomatica/mercury/compare/mercuryv2...ericflores:mercury:<branch>?expand=1`.
2. Check: base repository `Rhizomatica/mercury`, base `mercuryv2`, head
   repository `ericflores/mercury`, compare `<branch>`, and the commit and
   file counts you told him.
3. Paste the title and the description you wrote (simple English, short
   sentences: his readers are not native speakers; say what is not done in
   two lines, not a list).
4. Leave "Allow edits by maintainers" ticked; press "Create pull request".
5. He sends you the PR's URL. First-time contributors' CI may wait for a
   maintainer's approval.

## Also open (not part of the seven)

- The owner's radio: JS8Call does not control his IC-7300 yet (CAT). Next
  step was: press OK in JS8Call's settings and see whether the radio goes
  to USB-D; if not, `rigctl -m 3073 -r /dev/ttyUSB0 -s 115200 f`. He wants
  to be led one small step at a time. The on-air test depends on it.
- After the MFSK fix: measure how short a "knock" can be (proposal 36,
  phase 0); the second part of upstream issue 691 (false hold after a lost
  last frame off the clock) is not fixed.
- Upstream's fork point moves: the fork's `mercuryv2` was 26 commits
  behind on 2026-12-01. The owner syncs it in the browser ("Sync fork").
- Reply to Pedro drafted for the owner (accepts the four points; early
  termination first). Ask whether he posted it.
