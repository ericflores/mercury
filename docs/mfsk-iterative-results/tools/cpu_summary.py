#!/usr/bin/env python3
"""CPU and decode-time summary of `mfsk_iter_bench e2e` runs (run_cpu.sh).

usage: cpu_summary.py FILE.tsv ...

Per file: receiver thread CPU per burst with the loop off and on; for the
bursts both receivers failed (the same reads, every one through the loop
when on), the extra CPU per loop run; the longest single rawdata_rx call off
and on (the time the receive path is held), its median and maximum over
bursts, and the largest paired difference on - off in one burst.
"""
import sys

def pct(v, q):
    v = sorted(v)
    return v[min(len(v) - 1, int(q * len(v)))]

print("| run | bursts | CPU per burst off / on (ms) | both failed: bursts, loop runs, extra CPU per loop run (ms, mean / max) | longest call off: median / max (ms) | on: median / max (ms) | largest paired increase of the longest call (ms) |")
print("|---|---|---|---|---|---|---|")
for p in sys.argv[1:]:
    rows = []
    for line in open(p):
        if line.startswith('#'):
            continue
        f = line.rstrip('\n').split('\t')
        rows.append(dict(off=int(f[3]), on=int(f[4]), loops=int(f[8]), oc=float(f[9]) / 1e3, nc=float(f[10]) / 1e3,
                         om=float(f[11]) / 1e3, nm=float(f[12]) / 1e3))
    n = len(rows)
    both = [r for r in rows if r['off'] != 1 and r['on'] != 1 and r['loops'] > 0]
    per = [(r['nc'] - r['oc']) / r['loops'] for r in both]
    lr = sum(r['loops'] for r in both)
    ex = sum(r['nc'] - r['oc'] for r in both) / max(lr, 1)
    inc = max(r['nm'] - r['om'] for r in rows)
    name = p.rsplit('/', 1)[-1].replace('.tsv', '')
    print(f"| {name} | {n} | {sum(r['oc'] for r in rows)/n:.1f} / {sum(r['nc'] for r in rows)/n:.1f} | "
          f"{len(both)}, {lr}, {ex:.1f} / {max(per) if per else 0:.1f} | "
          f"{pct([r['om'] for r in rows], 0.5):.0f} / {max(r['om'] for r in rows):.0f} | "
          f"{pct([r['nm'] for r in rows], 0.5):.0f} / {max(r['nm'] for r in rows):.0f} | {inc:.0f} |")
