# Pull request text: `feat/ldpc-fast` (the fast LDPC decoder)

**Opened on 2026-12-04: https://github.com/Rhizomatica/mercury/pull/735.**

For the owner, who opens the pull request by hand. Branch `feat/ldpc-fast`
of this fork: three commits (`a8841328`, `05cfae4a`, `e2427b41`) on upstream `mercuryv2`
at `70b878b4` (up to its pull request 730). Rebuilt on 2026-12-04 (forced
push, authorised by the owner for this branch only).

## Steps

1. Open
   `https://github.com/Rhizomatica/mercury/compare/mercuryv2...ericflores:mercury:feat/ldpc-fast?expand=1`
2. Check at the top: base repository `Rhizomatica/mercury`, base
   `mercuryv2`; head repository `ericflores/mercury`, compare
   `feat/ldpc-fast`. It must show **3 commits** and **32 files changed**
   (about +3,900 lines, of which 1,285 are one generated table). If it says
   the branch cannot be merged automatically, stop and tell the session:
   upstream moved and the branch needs a rebase.
3. Paste the title and the description below. Edit them as you like. The
   text has no line about the AI assistant, as in your first pull request
   there (you told Pedro directly).
4. Leave "Allow edits by maintainers" ticked. Press "Create pull request".
5. Send the session the pull request's URL, and later paste the review.

## Title

```
freedv: a faster LDPC decoder with the same results (rx_ldpc_fast, off by default)
```

## Description

```
This is the fast LDPC decoder that Pedro asked to see early in issue 699.

**What it does.** The receiver's LDPC decoder runs the same arithmetic in
the same order, over flat arrays, several nodes at a time (SSE2, AVX2,
AVX-512, NEON, or a plain C loop). It does not decode any frame that the
stock decoder does not. It only costs less CPU.

**The switch.** `[audio] rx_ldpc_fast = true`, or `MERCURY_RX_LDPC_FAST=1`.
Off by default. With it off, `run_ldpc_decoder()` runs exactly as before.
Receiver only. Nothing on the air changes.

**CPU per failed decode (the expensive case, every iteration runs):**

| machine | code | stock | fast |
|---|---|---|---|
| Raspberry Pi 3B+ (NEON) | DATAC1 | 654 ms | 117 ms |
| Raspberry Pi 3B+ (NEON) | DATAC17 | 2543 ms | 466 ms |
| x86-64, AVX2 | DATAC1 | 63 ms | 6.3 ms |
| x86-64, AVX2 | DATAC17 | 178 ms | 17 ms |

A decode that converges gains by the same factor. The Pi figures were
taken on 2026-12-02 with the same kernel sources on my development branch,
before this branch was rebased onto PR 723: the stop that PR adds is in
both decoders now, and I have not timed them again.
All tables are in `docs/LDPC-FAST-FINDINGS.md`.

**The three conditions from issue 699:**

1. *Identical results on every code at its cliff.*
   `tests/modem/test_ldpc_flat.c` takes every code of `ldpc_codes[]` (25).
   It finds each code's cliff by bisection. It decodes random codewords
   there with the stock decoder and with each kernel. The decoded bits, the
   iteration count and `parityCheckCount` must be equal (`memcmp`). The set
   holds decodes that fail and decodes that converge late (up to iteration
   98 of 100). It also compares noise, clean frames and absurd inputs
   (huge LLRs, zeros, infinities, NaN). The branch is on top of PR 723:
   every kernel makes the new codeword stop at the same iteration as
   `run_ldpc_decoder()`, and the test compares against that decoder.
2. *Each path forced by a function call.* `ldpc_flat_new_variant(ldpc,
   "sse2")` and so on. The decoder reads no environment variable and keeps
   no global state. The tests loop over every kernel the CPU has.
3. *A scalar fallback.* The plain C loop runs on any CPU. It is also the
   reference for the kernels.

**Other things I checked.**

- The fast decoder is built when the modem instance is opened. A decode
  allocates nothing and takes no lock.
- `make -C tests test` passes. Both new tests pass under ASan/UBSan and
  TSan (`test_ldpc_flat` takes about 200 s and 110 s there).
- `make integration-test` passes with the switch off and with it on.
- Each new test fails on a broken build. I tried three: the decoder
  ignoring the fast path, one table value off by one bit, one wrong
  multiply in the C loop.

**What is not done.**

- NEON ran on one Raspberry Pi 3B+ and on Apple Silicon (the macOS unit
  test job). It did not run on 32-bit ARM.
- On i386 with x87 floating point the results cannot be bit-identical: the
  stock decoder's own results depend on the compiler there. The tests ask
  for the same delivered frames on that platform, and since PR 723 they
  allow the iteration count of a converged decode to differ by two (9 of
  4088 comparisons differed, by one or two). Details in the findings note.
- AVX-512 was timed on one Intel VM only.

If you prefer the fast decoder to replace the old one later, as Pedro
suggested, this PR keeps both so that one release can run behind the
switch first.

```

## Notes for the owner (not part of the pull request)

- What upstream's CI will show: the unit-test jobs (amd64, i386, macOS
  arm64), TSan, ASan/UBSan and the integration suite. First-time
  contributors' CI may wait for a maintainer's approval; you have had pull
  requests merged there, so it may start at once.
- A Raspberry Pi run of this exact branch closes the first caveat. On the
  Pi:
  `git clone --depth 1 -b feat/ldpc-fast https://github.com/ericflores/mercury m && cd m && make -C modem/freedv libfreedvdata.a -j4 && make -C tests test_ldpc_flat test_ldpc_fast_switch && ./tests/test_ldpc_flat && ./tests/test_ldpc_fast_switch && make -C utils ldpc_speed && ./utils/ldpc_speed 2.5 1 all`
  (about 20 minutes on a Pi 3; paste the last 40 lines to the session).
- Left out of this pull request on purpose: the choice of kernel by timing
  them at start-up (global state and a lock), the plain C kernels
  `scalar2` and `scalar3` (not measured on a CPU without SIMD yet), the
  decoder in instalments that the OSD chain uses.
