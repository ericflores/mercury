#!/usr/bin/env python3
"""Paired difference of two schedules' 50 % points among reached frames, with a
95 % bootstrap interval (1000 resamples of the frames within each point, the
same resample for both).  usage (in a results directory):
pairdiff.py CHANNEL_PREFIX SCHED_A SCHED_B"""
import sys, glob, random, collections, re
sys.path.insert(0, __file__.rsplit("/", 1)[0] + "/../../bicm-id-results/tools")
from summarize import load, key_of
from crossings import crossing
prefix, a, b = sys.argv[1], sys.argv[2], sys.argv[3]
groups = collections.OrderedDict(); names=None
for p in sorted(glob.glob(f"{prefix}_*.tsv")):
    nm, rows, ctrl = load(p); names = names or nm
    groups.setdefault(key_of(p), []).extend(rows)
pts=[]
for k, rows in groups.items():
    reach=[r for r in rows if r['nreach']>0]
    pts.append((sum(r['snr'] for r in reach)/len(reach), reach))
pts.sort(key=lambda t:t[0])
ia, ib = names.index(a), names.index(b)
def c(i, sel):
    return crossing([(snr, sum(1 for r in rr if r['s'][i][0]==1)/len(rr)) for (snr, _), rr in zip(pts, sel)], 0.5)
full=[r for _, r in pts]
d0 = c(ia, full) - c(ib, full)
random.seed(1); ds=[]
for _ in range(1000):
    bs=[[random.choice(r) for _ in r] for r in full]
    x, y = c(ia, bs), c(ib, bs)
    if isinstance(x,float) and isinstance(y,float): ds.append(x-y)
ds.sort()
print(f"{prefix}: 50% point {a} {c(ia,full):.3f}, {b} {c(ib,full):.3f}; {a} - {b} = {d0:+.3f} dB (positive: {a} needs more SNR) 95% [{ds[int(.025*len(ds))]:+.3f}, {ds[int(.975*len(ds))-1]:+.3f}] ({len(ds)} resamples)")
