# Reply to rafael2k's review of upstream pull request 735

Posted by the owner by hand. Branch head after the fixes: a2989aaa.

---

Thanks, Rafael. The two open points and the nit are fixed in three new commits:

1. **Apple x86-64.** You are right: the Makefile adds no x86 flags there, but `__SSE2__` is on by default on every x86-64 compiler, so an Apple x86-64 build does get the SSE2 kernel; only AVX2 and AVX-512 compile empty. SSE2 runs on every x86-64 Mac and is checked bit for bit like the others, so I corrected the findings and the Makefile comment rather than the guard (49d7efe9).
2. **`ldpc_flat.h` include.** Moved out of `#ifndef USE_ORIGINAL_PHI0`. `mpdecode_core.c` now also compiles with `-DUSE_ORIGINAL_PHI0` (05bc42b6).
3. **ini wording.** It now says 2 to 10 times less with a SIMD kernel and 1.2 to 1.7 times less with the plain C loop alone, and that NEON is 64-bit ARM only (a2989aaa).

The full unit suite passes. Agreed on the Raspberry Pi 4 measurement (CPU and memory, idle and decoding) before any default changes; I will post it here or with the follow-up that wires the PSK rungs and FSK_LDPC to the switch.
