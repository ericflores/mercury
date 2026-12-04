#!/usr/bin/env python3
"""False accepts per schedule family: wrong frames that passed the CRC.

usage: false_accepts.py FILE.tsv ...

A family's schedules (R1..R3, +osd) share their decodes, so a wrong pass is
counted once per family and frame.  Controls: the best read's symbols
shuffled, every family run to its last round (and OSD where it has one);
CRC checks counted as rounds run (+1 per OSD).  Real reads: the frames the
bench sent (reached, or garbage only), a family's first CRC pass that is not
the frame sent.
"""
import sys, collections
sys.path.insert(0, __file__.rsplit('/', 1)[0])
from summarize import load

fam_checks = collections.Counter()
fam_ctrl_fa = collections.Counter()
fam_real_fa = collections.Counter()
fam_real_frames = collections.Counter()
nctrl = 0
where = []
for p in sys.argv[1:]:
    names, rows, ctrl = load(p)
    fams = collections.OrderedDict()
    for i, n in enumerate(names):
        f, r = n.split('.R')
        fams.setdefault(f, []).append((i, int(r[0]), '+osd' in r))
    for c in ctrl:
        nctrl += 1
        for f, sch in fams.items():
            maxR = max(R for _, R, _ in sch)
            passed = [R for i, R, o in sch if not o and c[i] in (1, 2)]
            rounds = min(passed) if passed else maxR
            osd = sum(1 for i, R, o in sch if o and not passed)
            fam_checks[f] += rounds + osd
            if any(c[i] in (1, 2) for i, _, _ in sch):
                fam_ctrl_fa[f] += 1
                where.append(('control', p, f))
    for r in rows:
        if r['ncap'] == 0:
            continue
        for f, sch in fams.items():
            fam_real_frames[f] += 1
            if any(r['s'][i][0] == 2 for i, _, _ in sch):
                fam_real_fa[f] += 1
                where.append(('real read', p, f, r['trial'], r['snr']))
tot_checks = sum(fam_checks.values())
tot_fa = sum(fam_ctrl_fa.values())
print(f"controls {nctrl}; distinct CRC checks over all families {tot_checks}; wrong passes {tot_fa} "
      f"(expected at 2^-16: {tot_checks / 65536:.2f})")
print("| family | CRC checks on controls | wrong passes on controls | frames with reads | wrong frames passed on real reads |")
print("|---|---|---|---|---|")
for f in fam_checks:
    print(f"| {f} | {fam_checks[f]} | {fam_ctrl_fa[f]} | {fam_real_frames[f]} | {fam_real_fa[f]} |")
for w in where:
    print('#', *w)
