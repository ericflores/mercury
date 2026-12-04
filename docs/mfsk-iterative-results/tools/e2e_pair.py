#!/usr/bin/env python3
"""Paired end-to-end comparison of two e2e runs on the same bursts (two
builds or two metrics): the 50 % point of bursts sent by the receiver with
the loop on, A minus B, with a 95 % bootstrap interval (1000 resamples of
the bursts within each point, the same for both).
usage: e2e_pair.py CHANNEL_PREFIX DIR_A DIR_B   (the same file names in both)"""
import sys, glob, random, re, collections
sys.path.insert(0, __file__.rsplit('/', 1)[0])
from e2e_summary import load, crossing
c, da, db = sys.argv[1], sys.argv[2], sys.argv[3]
pts = []
for p in sorted(glob.glob(f"{da}/{c}_*.tsv")):
    a = load(p); b = load(p.replace(da, db, 1))
    assert len(a) == len(b) and all(x['off'] == y['off'] and abs(x['snr']-y['snr'])<1e-6 for x, y in zip(a, b))
    pairs = list(zip(a, b))
    reach = [x for x, _ in pairs if x['reach']]
    pts.append((sum(r['snr'] for r in reach)/len(reach), pairs))
pts.sort(key=lambda t: t[0])
def cr(sel, w):
    return crossing([(snr, sum(1 for pr in ps if pr[w]['on'] == 1)/len(ps)) for (snr, _), ps in zip(pts, sel)], 0.5)
full = [ps for _, ps in pts]
d0 = cr(full, 0) - cr(full, 1)
random.seed(1); ds = []
for _ in range(1000):
    bs = [[random.choice(ps) for _ in ps] for ps in full]
    x, y = cr(bs, 0), cr(bs, 1)
    if x is not None and y is not None: ds.append(x - y)
ds.sort()
print(f"{c}: 50 % of bursts sent, on: {da} {cr(full,0):.3f} dB, {db} {cr(full,1):.3f} dB; {da} - {db} = {d0:+.3f} [{ds[int(.025*len(ds))]:+.3f}, {ds[int(.975*len(ds))-1]:+.3f}] ({len(ds)})")
