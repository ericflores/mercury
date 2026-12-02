# MFSK demodulator-decoder loop: results files

Behind `docs/MFSK-ITERATIVE-FINDINGS.md`. Made 2026-12-02 on
`wip/mfsk-iterative` with `utils/mfsk_iter_bench` (build:
`make -C modem/freedv libfreedvdata.a && make -C utils mfsk_iter_bench`).
The raw per-trial TSVs and logs (a few MB) are not committed: the
scripts below regenerate them, bit for bit for the delivery columns (the
generator and the receiver are deterministic for a seed); the CPU columns
are thread CPU time and vary with the machine.

## Files

- `reads_tables.md`: per point, every schedule of the reads mode
  (`docs/bicm-id-results/tools/summarize.py --md`): delivered among the
  frames that reached the decoder, gained and lost against the stock
  decode, end to end %, false accepts (reached / garbage / controls), CPU.
- `reads_crossings.md`: 50 % and 10 % points among reached frames, the
  shift against the stock decode with 95 % bootstrap intervals, end-to-end
  25 % and 10 % points (`crossings.py`).
- `reads_false_accepts.md`: wrong frames through the CRC, per family, on the
  shuffled-symbol controls and on real reads (`false_accepts.py`).
- `reads_logs.txt`: the tool's summary line per run (includes "it25.R3 vs
  rlsp25r.R3 differ on N reached frames").
- `e2e_tables.md`, `e2e_logs.txt`: end to end, the switch off and on on the
  same bursts (`tools/e2e_summary.py`).
- `cpu.md`: CPU and decode times, one process at a time (`tools/run_cpu.sh`).
- `noise.md`: noise alone through both receivers.
- `phase2_main_*.md`: other tone metrics on the bench's reads
  (`tools/run_phase2.sh OUT main`); `phase2_fresh_*.md`: the steady, the
  Rayleigh and the K metric on fresh seeds (`run_phase2.sh OUT fresh`, the
  tool built with the patch below), with the decision rule written before
  those results were looked at.
- `phase2_k_metric.diff`: the K metric in the modem (`mfsk_logmap.c`, its
  test), measured and **not adopted**; `git apply` it to measure it again.
  The runs were made with the same code before the demapper moved out of
  `mfsk_iter.c`; the patch, ported to the new file, gives the same verdict
  on every schedule of 100 fresh CCIR Poor trials.
- `e2e_k_tables.md`: end to end with that patch (`tools/run_e2e_k.sh`),
  paired against the Rayleigh build on the same bursts (`tools/e2e_pair.py`).
- `modes.md`: the 2 kHz rung (mode 104) and the 500 Hz floor (mode 103),
  one point a channel, paired (`tools/run_modes.sh`).
- `sessions.md`: floor sessions with the loop on in one station only
  (`tools/run_sessions.sh`, the integration harness).

## Regenerating

From the repository root, after building the tool:

```sh
D=docs/mfsk-iterative-results/tools
$D/run_reads.sh /tmp/mi/reads           # phase 1, the bench's reads (3 processes)
$D/run_e2e.sh /tmp/mi/e2e               # end to end, paired
$D/run_cpu.sh /tmp/mi/cpu               # CPU, one process at a time
$D/run_modes.sh /tmp/mi/modes           # modes 104 and 103, paired
make && $D/run_sessions.sh /tmp/mi/sess 0 "1 2" 300   # mixed-peer floor sessions
$D/run_phase2.sh /tmp/mi/phase2 main    # phase 2 on the bench's reads
git apply docs/mfsk-iterative-results/phase2_k_metric.diff && make -C utils mfsk_iter_bench
$D/run_phase2.sh /tmp/mi/fresh fresh    # phase 2, fresh seeds (with the patch)
$D/run_e2e_k.sh /tmp/mi/e2e_k           # end to end with the patch
git apply -R docs/mfsk-iterative-results/phase2_k_metric.diff && make -C utils mfsk_iter_bench
T=docs/bicm-id-results/tools
cd /tmp/mi/reads && python3 $OLDPWD/$T/summarize.py --md *.tsv
for c in awgn ccir-poor itur-mdv; do python3 $OLDPWD/$T/crossings.py $c . \
    "ms50k.R1,rlsp25k.R3,rlsp25r.R3,it25.R3,st+it25.R3"; done
cd /tmp/mi/e2e && for c in awgn ccir-poor itur-mdv; do
    python3 $OLDPWD/$D/e2e_summary.py $c ${c}_*.tsv; done
```

`tools/pairdiff.py PREFIX A B` (run in a results directory) gives the
paired difference of two schedules' 50 % points with a bootstrap interval.
