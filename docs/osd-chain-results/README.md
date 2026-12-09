# The decode chain: raw results

For `docs/OSD-CHAIN-FINDINGS.md`. `utils/kb_bench chain` output, one line per
run and four lines after it; `summ.py FILE...` turns them into the tables
(`summ.py --points FILE...` for the per-level totals and the dB at the 20 %
point). `run_bench.sh PART` made `awgn12.txt`, `awgn13.txt`, `ccir18.txt`
(CCIR Poor, No -18 dB/Hz, SNR3k -11.2) and `ccir16.txt` (No -16, -13.3);
`run_controls.sh` made `controls.txt` (other sessions' frames, noise-only
windows). `tables_*.md` are `summ.py`'s output on them.

`ab.sh` ran the sessions (`sess_summ.py` and `sessions_summary.txt` summarise them, `sessions_failed_and_recovered.txt` has every failed and recovered DATAC16 packet); `sessions_off.txt` and `sessions_on.txt` are their
summary lines (off: `MERCURY_KNOWN_BITS=1`, the branch before the chain; on:
the same and `MERCURY_OSD=1`).

One row of `controls.txt` was dropped: ACCEPT with `wrongseed`. An ACCEPT
carries the plain CRC, so re-sealing it with another seed changes nothing and
a receiver that takes plain frames accepts it: the 20-34 "accepts" of that row
were the frame itself, not false accepts.
