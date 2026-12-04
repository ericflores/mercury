# Known bits on the MFSK floor: raw results

For `docs/KNOWN-BITS-FLOOR-FINDINGS.md`.

- `run_floor.sh`: every bench row, in the order run (`KB=` the tool,
  `utils/kb_bench`); `bench_floor.txt` its output, one summary line and one
  "rules" line a row. A container restart cut the first run after the
  STATUS row at CCIR Poor No -14; the rest ran from there with the same
  seeds. The `floornoise` row is in twice: the second run, with the
  attribution added to the tool, says the one frame out of nothing was the
  stock decode's (`floornoise_frames.txt`, the tool's stderr).
- `run_demap.sh`: the demapper variant (`KB_DEMAP=1`); `bench_demap.txt`.
- `summ_floor.py bench_floor.txt bench_demap.txt`: the bench tables.
- `ldpc_cost.c`: the scratch timing of a 50-iteration decode that converges
  nowhere (build against `modem/mfsk/mfsk_ldpc.c` and `mfsk_ldpc_8_16.c`).
- `ab_floor.sh` (one session per seed and variant) and `ab_sessions.sh`
  (the streams): the sessions, `sessions.txt` their summary lines.
  `summ_sessions.py SESSDIR sessions.txt` makes the session table from the
  logs (5 MB, not kept); `EXTRACT=sessions.jsonl` writes the per-session
  fields it uses, and `summ_sessions.py sessions.jsonl` makes the same table
  from those. `check_recoveries.py SESSDIR` matches every recovery to the
  peer's keydown; `recoveries.txt` its output.
