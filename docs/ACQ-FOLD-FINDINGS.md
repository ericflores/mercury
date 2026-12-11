# Folding the OFDM acquisition search

An idle receiver spends most of its CPU in the OFDM burst acquisition
search. The `rx_acq_fold` switch adds a second coarse search for that
acquisition. It is off by default, and with it off the stock code runs. On a
Raspberry Pi 3 Model B Plus the idle program goes from 59.0 % to 34.7 % of
one core (the means are 58.95 and 34.72). The acquisition probe with the
fold on uses about 0.49 of the CPU it uses with it off (0.485 on DATAC16
over three pairs; the report's ratios for the five modes run from 0.4534 to
0.4905), at a cost of 896 kB more heap. Decisions were equal in
1,010,642 paired search windows except for one near tie. This is a draft on
the fork, not proposed upstream.

## The switch

In the ini file, set `rx_acq_fold = true` in the `[audio]` section. The
environment alternative is `MERCURY_ACQ_FOLD=1`. The variable wins over the
ini file whenever it is set. Any other non-empty value means off, so
`MERCURY_ACQ_FOLD=0` overrides an ini file that enables the fold.

The switch is not part of `MERCURY_RX_ALL`, which enables the fork's other
receiver switches together, because its decisions equal the stock ones only
up to floating-point rounding. It applies to the OFDM burst modes only; the
MFSK and PSK modes have no OFDM acquisition search.

Library users enable it with
`freedv_set_acq_fold_enable(struct freedv *, int on)`. The getters are
`freedv_get_acq_fold_enable`, `freedv_get_acq_fold_declined` and
`freedv_get_acq_fold_bytes`. They report the setting, the number of searches
that ran the stock code although the switch was on, and the heap added to
the instance.

When enabled, the modem logs one line at start:
`acquisition fold on: enabled on 13 of 13 OFDM receiver instances in the
pool, 0 declined, 918632 bytes of heap for it`.
The fold costs 70664 bytes of heap per OFDM receiver instance, or 918632
bytes for the measured pool of 13. With the switch off, the stock search runs
and the fold allocates nothing. A unit test checks both.

## Where the CPU went

The stock coarse cross-correlation runs once for the preamble and once for
the postamble. Each pass does 2 forward transforms and 21 inverse transforms
of 3200 points. That is 46 transforms in all, and the stock code transforms
the same receive window once in each pass.

The transmit preamble and postamble do not change after `ofdm_create`, and
both passes transform the same receive window. The fold caches the spectra
of the known samples and shares one forward transform of 3200 points between
the two passes. With postamble detection on, it then runs 42 inverse
transforms of 800 points.

The coarse timing step is 4. The product of the two spectra is folded by
that step before the inverse transform. By the DFT decimation identity, the
shorter inverse transform of the folded spectrum gives exactly the lags that
the coarse stage reads; it does not need to evaluate the other lags. The fine
stage is the existing `acq_fine_stage()` code, shared by both searches.

This is not bit-identical arithmetic. Folding changes the order of the
floating-point sums, so a different rounding can matter when two coarse
candidates are nearly tied. The stock path remains unchanged when the
switch is off or the fold declines a search.

## How it was verified

Unless noted otherwise, these results are on the final code `c10db255`.
The unit suite ran 84 test programs with 0 failures on x86-64 with gcc 13.
`tests/modem/test_acq_fold_switch.c` has 11 tests covering the switch,
allocation and caches. `tests/modem/test_ofdm_acq_fold.c` has 2 tests
comparing the fold with the stock search window by window and checking an
end-to-end decode. On amd64 the switch-off path matches the embedded reference
bit for bit. The stock path's embedded hashes are compared only on x86-64
with SSE arithmetic; other platforms print the skip reason.

The paired run compared switch on against switch off in nine cases on an
earlier commit of this work. The arithmetic of the search has not changed
since. It covered 1,010,642 search windows, about 33 hours of audio: DATAC16
twice, DATAC15, DATAC1, DATAC17, DATAC4, DATAC3, QAM16C2 and DATAC13. Noise
was applied at four levels, bursts ranged from -14 to 10 dB, and frequency
offsets fell inside and outside the search range.

One window differed. It contained a weak DATAC15 burst 52 Hz off, with two
coarse candidates one step apart. The sync decision was equal on both sides,
and a double-precision reference picks the fold's candidate. Against that
reference on about 126 thousand windows, the coarse stage made 0 different
picks and its largest relative error of the metric was 4.7e-6. The tests
also cover aligned and unaligned frequency grids and a measured bound on
near ties.

Fault injection built 16 faults into the new path and its switch. The tests
catch 15; the last is an equivalent change, a wrap that cannot be reached.
ASan and UBSan were run on the two new tests one commit before the final
code and were clean. The final commit changes one preprocessor guard in a test.

Manual CI dispatch on the final commit was green on Linux amd64, Linux i386
with x87 arithmetic, Linux i386 with SSE, and macOS arm64. Under qemu
emulation, aarch64 and armhf both passed the new tests, 11 of 11 and 2 of 2.
On versus off over 7201 windows gave 0 different results on either
architecture; the coarse stage's largest relative error against the
double-precision reference was 2.3e-6. The embedded-hash comparison was
skipped there as designed, with its reason printed: the hashes are for x86-64
SSE arithmetic. Natively on the Pi, the three acquisition test programs passed
3 of 3, 11 of 11 and 2 of 2, with the hash comparison skipped as designed.

The Go integration suite ran with `MERCURY_ACQ_FOLD=1`: 55 passed, 9 skipped
and 0 failed in 1698 s. The nine skips are for reasons that do not depend on
the switch: four are benches that run only when requested by a variable, and
five need `rigctld`, which was not installed. The modem logs were checked for
`acquisition fold on: enabled on 13 of 13`, confirming that the processes
under test had the switch on.

The real binary was also checked with `./mercury -x null`. Its log line
appears with the ini key and with the environment variable. It does not
appear with the switch off, with the variable set to 0 over an ini file that
says on, or with `MERCURY_RX_ALL=1`.

## Measurements

### x86-64

On the final code `c10db255`, `idle_cpu_probe` fed each mode 1200 s of noise
while other jobs were running on the machine. The table gives CPU seconds, not
percentages. DATAC16 had three alternating runs; all three are shown.

| Mode | Off, CPU seconds | On, CPU seconds |
|---|---:|---:|
| DATAC16, three alternating runs | 28.2 / 26.8 / 26.1 | 12.0 / 12.0 / 11.7 |
| DATAC15 | 26.6 | 11.1 |
| DATAC1 | 25.8 | 10.1 |
| DATAC17 | 19.2 | 8.6 |
| DATAC4 | 26.6 | 11.7 |

There was no false sync in any run. The whole idle process (`./mercury -x null`)
over 60 s used 9.5 % of one core with the fold off and 6.4 to 6.6 % with it on.
For the real binary, VmData was 306944 kB off and 307840 kB on, 896 kB more;
the log line says 918632 bytes. Resident memory was equal.

### Raspberry Pi 3 Model B Plus

These runs used aarch64, gcc 14.2 and commit `60177e5b`. Each probe run fed
600 s of noise; the figures are percent of one core. The DATAC16 off and on
columns list its three alternating pairs in run order. Its means are 20.01
off and 9.71 on. The ratios are the report's `ratio_on_off` values.

| Mode | Off | On | Ratio on/off |
|---|---:|---:|---:|
| DATAC16, three pairs | 20.17 / 19.92 / 19.95 | 9.70 / 9.68 / 9.75 | 0.4852 |
| DATAC15 | 20.00 | 9.77 | 0.4885 |
| DATAC1 | 18.57 | 8.42 | 0.4534 |
| DATAC17 | 13.57 | 6.48 | 0.4775 |
| DATAC4 | 19.98 | 9.80 | 0.4905 |

There was no false sync in any probe run. The idle program (`./mercury -x null`)
was measured in 120 s windows over three alternating pairs:

| Pair | Off, percent of one core | On, percent of one core |
|---|---:|---:|
| 1 | 59.13 | 35.07 |
| 2 | 58.72 | 34.58 |
| 3 | 59.01 | 34.51 |
| Mean | 58.95 | 34.72 |

The ratio of the means is 0.59. The two receive workers go from 31.2 and
25.5 to 19.2 and 13.0 percent of one core. VmData is 315616 kB off and
316512 kB on, 896 kB more, as on x86-64; resident memory is equal at 27.2 MB.

At the four readings taken before the build, before the tests, before the
probe and before the idle runs, the board was at 60.1 to 66.6 C with the
firmware's soft temperature limit active (`throttled=0xd0008`), which caps
the clock at 1.2 GHz instead of 1.4 GHz. At the reading after the last run,
it was at 59.6 C and the limit had lifted (`throttled=0xd0000`). The
driver's own two readings, before the measurement started and after it
ended, both show 60.1 C, the limit active and the clock at 1.2 GHz.
Off and on alternate and repeat within 1 %, so the comparison holds; the
absolute figures are those of a warm board at the capped clock. The same
flags say an under-voltage happened at some time since boot, not at any of
these readings.

The full report was made with `utils/pi_acq_fold.sh` and is
`results/pi-acq-fold-aarch64-20261208-0559.txt` on `bench-results`.

## When the fold declines

A search the fold cannot serve runs the stock search and is counted. The
decline cases are:

- The stock transform-based search is switched off for the instance
  (`acq_fft_en`); the fold is built on it.
- The preamble template is missing, or, with postamble detection on, the
  postamble template is missing.
- The search grid is too small for the transforms to repay their overhead.
- No transform length gives the frequency step exactly, or the length is not
  a multiple of the coarse timing step.
- The frequency grid does not sit on the transform's bins.
- An allocation failed.

The same conditions are checked when the switch is enabled on an instance
and again at every search. If they fail when the switch is set, the switch
stays off on that instance, `ofdm_set_acq_fold_enable` returns false and the
modem's log line counts the instance as declined; if they fail at a search,
that search runs the stock code and the instance's counter of declined
searches goes up.

Every frequency hypothesis must land on an integer transform bin. Otherwise
rounding can map two hypotheses onto one bin, where they tie exactly. This
case was found under x87 arithmetic: two hypotheses fell on one bin and tied
exactly at every lag, so the winner depended on the compiler's
floating-point evaluation. The fold now declines such a grid. Only the bench
tools can ask for one.

## Limits

No sensitivity sweep was run with `rx_bench`, because it has no token for
this switch. The paired runs compare decisions window by window instead.
ThreadSanitizer was not run; the fold adds no thread and no shared state
beyond the two counters the modem reads at start. The Pi at its full clock,
cooled, and any other board remain unmeasured.

An upstream version still has to be re-cut from upstream's branch, with its
reference hashes regenerated there. Its switch should follow the pattern
upstream accepted for the LDPC decoder, and the history will be re-cut for
that version.

## Tried and dropped: sharing the search between receivers

The DATAC16 control and DATAC15 payload receivers share symbol timing, carriers,
receive filter, preamble, postamble and search grid, so identical samples give
the same search. A separate-switch prototype let one take the other's result
only for bit-identical inputs, comparing the full window, not a hash. Tests gave
every receiver its unshared result bit for bit in all four fold combinations.

When idle, the payload receiver listens on the mode set by `-m`, default DATAC3.
DATAC3 and DATAC16 preambles differ. Results were taken in 0 of 1452 searches.

x86-64 tests fed Gaussian noise at real-time rate, with 2 runs per case and
run-to-run spread about 0.3. Figures are percent of one core for the whole
program, without sharing and with sharing. The memory cost was 132104 bytes.

| Listening on | Fold | Without | With | Taken |
|---|---|---:|---:|---:|
| DATAC3 (default) | off | 11.70 | 11.38 | 0 of 1452 |
| DATAC3 (default) | on | 8.24 | 8.13 | 0 of 1452 |
| DATAC15 | off | 11.02 | 9.29 | 726 of 1452 |
| DATAC15 | on | 8.26 | 7.38 | 726 of 1452 |

With the fold on, the search is only part of what each receive worker does, so
even an identical pair saves about 0.9 of 8.3 percent of a core. The prototype
was not kept or measured on a Raspberry Pi. Non-search work remains unprofiled.

## How to reproduce

Build the modem library and the two new tests, then run them. Look for zero
failures in both test summaries. `make -C tests test` builds and runs the
whole unit suite in the same way.

```sh
make -C modem/freedv libfreedvdata.a -j8
make -C tests test_acq_fold_switch test_ofdm_acq_fold
(cd tests && ./test_acq_fold_switch && ./test_ofdm_acq_fold)
```

Build the CPU probe and run DATAC16 with the fold off and on. Its first
output line after the header says `acquisition fold: off` or
`acquisition fold: on`; compare the CPU figures and check the false syncs.

```sh
make -C utils idle_cpu_probe
utils/idle_cpu_probe DATAC16 600 0.40
MERCURY_ACQ_FOLD=1 utils/idle_cpu_probe DATAC16 600 0.40
```

The Pi runs used each mode's stock threshold (0.40 for DATAC16 and DATAC15,
0.10 for DATAC1 and DATAC17, 0.50 for DATAC4) and 600 s of noise per run;
the x86-64 runs used 1200 s of noise.

Run `utils/acq_fold_measure.sh` from the repository root on the Linux board
to be measured, without root. It builds, runs the acquisition tests,
alternates the probe and idle program with the fold off and on, and writes
`acq-fold-report.txt` unless a report name is given. Inspect the `TEST`,
`PROBE`, `IDLE` and `SUMMARY` lines and the temperature and throttling
checkpoints. `ACQ_FOLD_AUDIO_S` and `ACQ_FOLD_IDLE_S` set the probe audio and
idle window lengths.

```sh
bash utils/acq_fold_measure.sh [REPORT_FILE]
```

From a desktop with passwordless ssh to a Pi, run the remote measurement.
The command resumes after a dropped connection, copies the report to the
desktop and uploads it to `bench-results`. Look for `SUMMARY result=complete`
and `ALL DONE` in the collected report.

```sh
bash utils/pi_acq_fold.sh USER@PI_ADDRESS
```
