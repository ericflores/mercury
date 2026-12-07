# Reply to pedromessetti's third review of upstream pull request 735

Posted by the owner by hand. Branch head after the fixes: 99500ed2.

---

Thanks, Pedro. All five script issues, the logging gap and the nit are fixed in five new commits:

**The measurement script (e5984c3, 05fea9b)**

1. **Listening stage.** It is now a labelled control: three alternating stock/fast runs of 60 s, the minimum CPU % per threshold, the false-sync counts next to it, and a line saying that the LDPC decoder barely runs there, so differences are noise. The first row is labelled as the stock threshold. On my machine stock and fast now agree within 0.2 points (1.9 to 2.2 %).
2. **Failures.** A failed build prints the last 30 lines of its log and exits 1. If mercury does not start, the script prints its log and exits 1. I checked with port 18300 in use: it shows the bind error instead of a shell error. On any failure the logs are kept and their path is printed.
3. **Runtime.** The header states the two real measurements and that a Pi has not been measured yet. Each stage prints the elapsed time, and the total is printed at the end (293 s here).
4. **Memory.** The summary line says it is whole-process RSS and why the findings' heap figure is lower. The findings now show both: heap 16.99 → 7.03 MB, RSS +10.1 MB here and +10.0 MB on your i5-8350U (77b69cd, now 99500ed).
5. **Model line.** No more "cannot open" on machines without a device tree.

**The logging gap (c856208)**

With the switch on, one INFO line follows the pool line, for example `LDPC fast decoder on: avx2, 13 of 13 OFDM instances`. If some instances did not get it, the line ends with `, stock decoder on N`; if none did, it says the decoder was requested but is not active. With the switch off nothing new is logged. `freedv_set_ldpc_fast()` now returns whether the instance has the fast decoder. No new statics: `modem.c` walks the pool it just opened. I checked the binary four ways: off, environment on, ini on, ini on with environment 0. `test_ldpc_fast_switch` covers the new state function, and passes under ASan/UBSan.

**The nit (9d91579).** The probes now read `MERCURY_RX_LDPC_FAST` with Mercury's rule (first character `1`).

The full unit suite passes on a clean build with no new warnings. I do not have a Pi 4. I will run the script on a Raspberry Pi 3B (Cortex-A53, slower than the Pi 4) and post the output here. If either of you can run it on a Pi 4, it is one command: `sh utils/ldpc_fast_measure.sh`.
