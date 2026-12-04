# Known bits: raw results

For `docs/KNOWN-BITS-FINDINGS.md`. `utils/kb_bench` output, one line per
run and two "gates" lines after it; `summ.py FILE...` turns them into the
findings' tables. `run_awgn.sh` and `run_ccir_controls.sh` are the runs
(`KB=` the tool). `awgn_m12_accept.txt` is the 500-trial ACCEPT row at
-12 dB, run before the others; `ccir_m20.txt` the No -20 ACCEPT row,
recovered from the console (its file was lost), truncated as printed.
`ab.sh` ran the sessions, `sessions.txt` is their summary lines.

`floor/` holds the same for the MFSK floor (`docs/KNOWN-BITS-FLOOR-FINDINGS.md`).
