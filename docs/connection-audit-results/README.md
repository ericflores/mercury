# Raw results behind the connection audit

Output of the runs quoted in
[`docs/improvements/CONNECTION-AUDIT-AND-PLAN.md`](../improvements/CONNECTION-AUDIT-AND-PLAN.md),
made on 2026-12-02 and 2026-12-03 at the commit that adds this directory.
Every table of the audit was recomputed from these files.

| directory | section | what | how it was made |
|---|---|---|---|
| `scan/` | 4.2 | A caller reaching a gateway whose host scans: one line a trial (`t=` seconds to connect, `calls=` CALLs keyed, `pend=` PENDINGs the gateway reported). `sweep_nomfsk500.txt`: the caller with `call_mfsk500 = false` | `utils/scan_bench.sh run <file>`; real binaries, audio in real time |
| `knock/` | 4.2 | The 0.64 s pattern: detection against SNR (one-shot and through the streaming window), fading, false detections in 24 h of white noise, the keydown header's classes | `utils/pattern_probe curve`, `wcurve 200`, `fading`, `noise 24`, `signals`, `nav 4 200`; `sched_results.txt`: a knock train against a scanning gateway, geometry only (`python3 utils/knock_sched.py`) |
| `sessions/` | 4.4 to 4.7 | A mail session's time (`winlink.txt`), and 8 kB and 64 kB one way (`throughput-*.txt`, `done_ms=`) | `sessions/run.sh`; protocol simulator |
| `traces/` | 4.4, 4.6 | Every transmission of one session, one line each: who, from, to, mode, bytes | `SIM_TRACE=1 tests/winlink_bench 1 <channel> <scenario>`, standard error |
| `ladder/` | 4.5 | 8 kB one way with DATAN1 in place of DATAC3 on the 2300 Hz ladder, against stock. A scratch build: `datan1-rung3.diff` is the whole change, and it is not in the tree | `tests/carousel_bench`, `v=stock` and `v=datan1` |
| `asym/` | 4.6 | Session times with the caller telling a weak transmitter from a deaf receiver at the connect, against stock. A scratch build: `asym-start.diff` | `tests/winlink_bench`, `v=stock` and `v=asym` |
| `caps/` | 4.10 | The CALL's callsign field: how many bytes the code takes, and that today's decoder ignores what follows | `tail.c`, build line in its header |
| `access/` | 9 | Many callers and one gateway, three access schemes (`results.txt`); four gateways with a calling frequency of their own or shared (`pool-results.txt`); when a gateway answers a knock, and one calling channel against four sub-channels (`answer-results.txt`). Queueing models, not the modem | `access/run.sh`, `access/run-pool.sh`, `access/run-answer.sh` |
| `review/` | 13 | The brief and follow-up sent to an external reviewer, and its two replies, unedited | |

## Reading a trace

```
TRACE A 9.480-11.340 mode=111 len=14 keydown
```

Station A (the client) transmitted from 9.48 s to 11.34 s of virtual time
on mode 111 (the short control frame), 14 bytes. `keydown+` is a further
frame in the same keydown. Modes: 23 DATAC16 (control), 111 short control,
100 the MFSK floor, 101 a tone pattern, 104 MFSK 2 kHz, 110 PSK3, 12
DATAC3, 10 DATAC1, 24 DATAC17, 25 QAM16C2.

Airtime of control and of data, and the silence between, for one session:

```sh
SIM_TRACE=1 tests/winlink_bench 1 cliff:20 check 2>&1 >/dev/null | awk '
  /^TRACE/ { split($3, t, "-"); d = t[2] - t[1]
             if ($5 ~ /len=14$/ || $4 == "mode=101") ctl += d; else data += d
             if (!first) first = t[1]; last = t[2] }
  END { printf "control %.1f s, data %.1f s, silent %.1f s\n", ctl, data, last - first - ctl - data }'
```

The split counts from the first key to the last and puts the hang-up's
pattern with control; the audit's tables count silence over the whole
session, from the CONNECT to both stations idle.

## Limits

The session, trace, ladder and asymmetric results come from the protocol
simulator: the ARQ code runs in virtual time and a frame is delivered or
lost against its mode's decode point. The modem's DSP is not run, fading
is flat, and the simulator's decode point for control frames (−7 dB) is
higher than the real modem's. The scan results are real binaries on white
noise at one SNR each way. The access results are a model whose capture
margins are assumptions. The audit's section 3 has the full list.
