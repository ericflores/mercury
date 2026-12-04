#!/usr/bin/env python3
"""End-to-end summary of `utils/mfsk_iter_bench e2e` runs: the same bursts
to a receiver with the loop off and one with it on.

usage: e2e_summary.py CHANNEL_PREFIX FILE.tsv ...

Files of one point (the name before the _sN.tsv seed suffix) are pooled.
Per point: trials, reached (the off receiver made a read of the burst),
delivered per burst sent off / on, gained and lost, wrong frames, delivered
among reached, receiver CPU.  Then the 50 % and 25 % points of delivery per
burst sent and the 50 % point among reached, off and on, the shift with a
95 % paired bootstrap interval (400 resamples of the trials within each
point, the same resample for both receivers).  The SNR of a point is the mean
SNR3k of its reached frames (as docs/bicm-id-results/tools/crossings.py).
Linear interpolation in dB between the two points that bracket the level.
"""
import sys, re, random, collections

def load(path):
    rows = []
    for line in open(path):
        if line.startswith('#'):
            continue
        f = line.rstrip('\n').split('\t')
        rows.append(dict(snr=float(f[1]), reach=int(f[2]), off=int(f[3]), on=int(f[4]), path=int(f[5]),
                         off_reads=int(f[6]), on_reads=int(f[7]), loops=int(f[8]), off_cpu=float(f[9]),
                         on_cpu=float(f[10]), off_max=float(f[11]), on_max=float(f[12]), on_wall=float(f[13])))
    return rows

def crossing(pts, level):
    for (x0, p0), (x1, p1) in zip(pts, pts[1:]):
        if (p0 - level) * (p1 - level) <= 0 and p0 != p1:
            return x0 + (level - p0) * (x1 - x0) / (p1 - p0)
    return None

def main():
    prefix = sys.argv[1]
    groups = collections.OrderedDict()
    for p in sys.argv[2:]:
        k = re.sub(r'_s\d+\.tsv$', '', p.rsplit('/', 1)[-1])
        groups.setdefault(k, []).extend(load(p))
    pts = []
    for k, rows in groups.items():
        reach = [r for r in rows if r['reach']]
        snr = sum(r['snr'] for r in reach) / max(len(reach), 1)
        pts.append((snr, k, rows))
    pts.sort()
    print(f"### {prefix}\n")
    print("| point | SNR3k of reached (dB) | trials | reached | delivered off | on | gained / lost | wrong | among reached off / on (%) | loop runs | receiver CPU per trial off / on (ms) | CPU per loop run, both failed (ms) | longest call off / on (ms) |")
    print("|---|---|---|---|---|---|---|---|---|---|---|---|---|")
    for snr, k, rows in pts:
        n = len(rows)
        reach = [r for r in rows if r['reach']]
        d0 = sum(r['off'] == 1 for r in rows); d1 = sum(r['on'] == 1 for r in rows)
        g = sum(r['off'] != 1 and r['on'] == 1 for r in rows); l = sum(r['off'] == 1 and r['on'] != 1 for r in rows)
        w = sum((r['off'] == 2) + (r['on'] == 2) for r in rows)
        a0 = 100.0 * sum(r['off'] == 1 for r in reach) / max(len(reach), 1)
        a1 = 100.0 * sum(r['on'] == 1 for r in reach) / max(len(reach), 1)
        loops = sum(r['loops'] for r in rows)
        both = [r for r in rows if r['off'] != 1 and r['on'] != 1 and r['loops'] > 0]
        per_loop = sum(r['on_cpu'] - r['off_cpu'] for r in both) / max(sum(r['loops'] for r in both), 1) / 1e3
        c0 = sum(r['off_cpu'] for r in rows) / n / 1e3; c1 = sum(r['on_cpu'] for r in rows) / n / 1e3
        m0 = max(r['off_max'] for r in rows) / 1e3; m1 = max(r['on_max'] for r in rows) / 1e3
        print(f"| {k} | {snr:.2f} | {n} | {len(reach)} | {d0} ({100.0*d0/n:.1f} %) | {d1} ({100.0*d1/n:.1f} %) | +{g} / -{l} | {w} | {a0:.1f} / {a1:.1f} | {loops} | {c0:.1f} / {c1:.1f} | {per_loop:.1f} | {m0:.1f} / {m1:.1f} |")
    def curve(sel, key, among):
        out = []
        for snr, k, rows in pts:
            rr = sel[k]
            base = [r for r in rr if r['reach']] if among else rr
            out.append((snr, sum(r[key] == 1 for r in base) / max(len(base), 1)))
        return out
    random.seed(1)
    B = 400
    boots = [{k: [random.choice(rows) for _ in rows] for snr, k, rows in pts} for _ in range(B)]
    full = {k: rows for snr, k, rows in pts}
    print()
    print("| level | off (dB) | on (dB) | shift (dB), 95 % bootstrap |")
    print("|---|---|---|---|")
    for name, level, among in (("50 % of bursts sent", 0.5, False), ("25 % of bursts sent", 0.25, False),
                               ("50 % of reached", 0.5, True)):
        c0 = crossing(curve(full, 'off', among), level); c1 = crossing(curve(full, 'on', among), level)
        ds = []
        for bs in boots:
            a = crossing(curve(bs, 'off', among), level); b = crossing(curve(bs, 'on', among), level)
            if a is not None and b is not None:
                ds.append(a - b)
        ds.sort()
        if c0 is None or c1 is None or not ds:
            print(f"| {name} | {c0 if c0 is None else f'{c0:.2f}'} | {c1 if c1 is None else f'{c1:.2f}'} | not bracketed |")
            continue
        lo, hi = ds[int(0.025 * len(ds))], ds[int(0.975 * len(ds)) - 1]
        print(f"| {name} | {c0:.2f} | {c1:.2f} | {c0 - c1:+.2f} [{lo:+.2f}, {hi:+.2f}] ({len(ds)}/{B}) |")

if __name__ == '__main__':
    main()
