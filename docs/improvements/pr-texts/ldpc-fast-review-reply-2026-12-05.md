# Reply to the review of upstream pull request 735 (fast LDPC decoder)

Posted by the owner by hand on the pull request. Branch head after the fixes: c292cf42.

---

Thanks for the careful review. Twelve new commits on the branch address it (no history rewritten):

**1. Memory.** I measured heap per instance with the switch on (AVX2 kernel). An instance with a SIMD kernel kept two decoders: the scalar graph, the scalar messages and a second codeword test next to the kernel's layout, plus two edge tables only the build needed. Now an instance with a kernel keeps only the kernel's tables (41d669a3):

| mode (code) | before | after |
|---|---|---|
| DATAC1 (H_4096_8192_3d) | 1,265,800 B | 530,500 B |
| DATAC17 / QAM16C2 / DATAC17W / QAM16C2W (H_16200_9720), each | 3,334,600 B | 1,371,000 B |
| all 13 FreeDV modes opened together | 16.99 MB | 7.03 MB |

All 25 codes are in `docs/LDPC-FAST-FINDINGS.md` (Memory). A new `ldpc_flat_bytes()` is checked for every code and kernel by `test_ldpc_flat`. The cost: converging decodes are about 3 % slower (DATAC1 0.77 against 0.74 ms), because the first messages now go through the gather table instead of a second edge table.

What is still duplicated is the read-only layout across instances of the same code. Sharing it would save about 2 MB more (four modes use H_16200_9720). It needs a refcounted table owner created by whoever opens the pool and passed down to `ldpc_flat_attach()`, so it crosses `modem.c`, `modem_freedv.c` and `freedv_api.c`. I would rather do that as its own change, before the default changes, if you agree.

**2. Kernel order.** auto now takes avx2 before avx512 (1a604d07). avx512 can still be chosen by name.

**3. NEON on 32-bit ARM.** You are right: ARMv7 Advanced SIMD always flushes denormals to zero, and the identity tests had only run on aarch64. The NEON kernel is now built for aarch64 only (208f86a1). On aarch64 it passes the identity test under qemu-aarch64.

**4. PSK rungs and FSK_LDPC.** Confirmed. I will send the wiring of `modem/psk/mpsk.c` and FSK_LDPC to the same switch as a separate small pull request, to keep this one as it is.

**5. Duplicated structs and constants.** These are now in `modem/freedv/mpdecode_internal.h`, included by `mpdecode_core.c`, `ldpc_flat.c`, `ldpc_simd_layout.c` and the kernels (535e0e45). In `mpdecode_core.c` the change is only the include replacing the structs and the three `STALL_*` defines.

**6. Smaller points.**
- Test time: `test_ldpc_flat` went from 63 s to 39 s, and from about 200 s to 117 s under ASan/UBSan. Only repetitions were cut: every code, every kernel and both early-stop settings are still compared, and each code still shows decodes that fail and decodes that converge at its cliff (30b3f3e6).
- `test_freedv_harq` now links against `$(FREEDV_LIB)` like the other tests, after its definition (518dd71a).
- Hand-filled `struct LDPC` in `unittest/tofdm.c`, `ldpc_dec_test.c` and `ldpc_enc_test.c` are zeroed (1d7397c0). Every other one comes from `ldpc_codes_setup()`, a copy of a table row, calloc or static storage.
- The stall constants are fetched once per decode, not once per iteration (45e8df68). The kernels' unused parameters are gone (26b05ef1).
- The stale comments in the SSE2 and NEON kernels are corrected (461d9f70).
- Under x87 (`-m32` without SSE arithmetic), the new random draws found one late-converging decode at 94 iterations against 89 for the stock decoder: same bits, same parity count. The iteration tolerance under x87 only is now a named constant of 5 (af7a6569). Every other target still compares exactly.

Tests: the full unit suite passes. Bit identity holds for the scalar, sse2, avx2 and avx512 kernels on x86-64 and for neon under qemu-aarch64, and the new tests pass under ASan/UBSan. TSan was not run on the new commits.
