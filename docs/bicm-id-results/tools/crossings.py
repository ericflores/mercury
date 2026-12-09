#!/usr/bin/env python3
"""50 % (and 10 %) points of delivered-among-reached against SNR3k, per
schedule, from bicm_bench TSVs of one channel, with the shift against the
baseline (ms50k.R1) and a paired bootstrap interval (frames resampled
within each point, the same resample for both schedules).

usage: crossings.py CHANNEL_PREFIX DIR [sched,sched,...]
The SNR of a point is the mean SNR3k of its reached frames (fading: the
model's per-burst measurement).  Linear interpolation in dB between the two
points that bracket the level; '<x'/'>x' when the level is not bracketed.
End to end (delivered per trial) is given at 25 % and 10 %.
"""
import sys, glob, random, collections
sys.path.insert(0, __file__.rsplit('/', 1)[0])
from summarize import load, key_of, add_union

def crossing(pts, level):
    """pts: list of (snr, p) sorted by snr ascending."""
    for (x0, p0), (x1, p1) in zip(pts, pts[1:]):
        if (p0 - level) * (p1 - level) <= 0 and p0 != p1:
            return x0 + (level - p0) * (x1 - x0) / (p1 - p0)
    if all(p >= level for _, p in pts):
        return ('<', pts[0][0])
    if all(p < level for _, p in pts):
        return ('>', pts[-1][0])
    return None

def fmt(c):
    if c is None: return 'n/a'
    if isinstance(c, tuple): return f"{c[0]}{c[1]:.2f}"
    return f"{c:.2f}"

def main():
    prefix, d = sys.argv[1], sys.argv[2]
    groups = collections.OrderedDict()
    names = None
    want = sys.argv[3].split(',') if len(sys.argv) > 3 else None
    for p in sorted(glob.glob(f"{d}/{prefix}_*.tsv")):
        nm, rows, ctrl = load(p)
        for w in (want or []):
            if '|' in w:
                add_union(nm, rows, ctrl, w)
        names = names or nm
        groups.setdefault(key_of(p), []).extend(rows)
    want = want or names
    base = names.index('ms50k.R1')
    pts = []
    for k, rows in groups.items():
        reach = [r for r in rows if r['nreach'] > 0]
        snr = sum(r['snr'] for r in reach) / len(reach)
        pts.append((snr, rows, reach))
    pts.sort(key=lambda t: t[0])
    def curve(i, sel=None):
        out = []
        for snr, rows, reach in pts:
            rr = reach if sel is None else sel[snr]
            out.append((snr, sum(1 for r in rr if r['s'][i][0] in (1, 3)) / len(rr)))
        return out
    def e2e(i):
        return [(snr, sum(1 for r in reach if r['s'][i][0] in (1, 3)) / len(rows)) for snr, rows, reach in pts]
    print(f"# {prefix}: points " + ", ".join(f"{s:.2f} dB ({len(r)} reached of {len(a)})" for s, a, r in pts))
    print("| schedule | 50 % point (dB) | shift vs ms50k.R1 (dB), 95 % bootstrap | 10 % point | e2e 25 % | e2e 10 % |")
    print("|---|---|---|---|---|---|")
    random.seed(1)
    B = 400
    boots = []
    for b in range(B):
        boots.append({snr: [random.choice(reach) for _ in reach] for snr, rows, reach in pts})
    c_base = crossing(curve(base), 0.5)
    for w in want:
        i = names.index(w)
        c50 = crossing(curve(i), 0.5)
        c10 = crossing(curve(i), 0.1)
        shift = 'n/a'
        if isinstance(c50, float) and isinstance(c_base, float):
            ds = []
            for bs in boots:
                a, b2 = crossing(curve(i, bs), 0.5), crossing(curve(base, bs), 0.5)
                if isinstance(a, float) and isinstance(b2, float):
                    ds.append(b2 - a)
            ds.sort()
            lo = ds[int(0.025 * len(ds))] if ds else float('nan')
            hi = ds[int(0.975 * len(ds)) - 1] if ds else float('nan')
            shift = f"{c_base - c50:+.2f} [{lo:+.2f}, {hi:+.2f}] ({len(ds)}/{B})"
        print(f"| {w.replace('|', '\\|')} | {fmt(c50)} | {shift} | {fmt(c10)} | {fmt(crossing(e2e(i), 0.25))} | {fmt(crossing(e2e(i), 0.1))} |")

if __name__ == '__main__':
    main()
