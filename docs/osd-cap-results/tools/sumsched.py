#!/usr/bin/env python3
"""Summarise osdm_bench sched outputs.
usage: sumsched.py FILE.tsv [FILE.tsv ...]   (pooled; prints markdown rows)
       sumsched.py --json FILE ...            (machine-readable dict)"""
import sys, json, collections

ORDER = ["BP100", "C5+OSD", "C10+OSD", "C20+OSD", "C30+OSD", "C50+OSD", "C100+OSD",
         "(15+OSD)x2", "(10+OSD)x3", "(5+OSD)x6"]

def load(paths):
    rows = []
    occ = collections.Counter()
    for p in paths:
        with open(p) as f:
            for ln in f:
                if ln.startswith('#') or ln.startswith('kind'):
                    continue
                k, idx, cls, trial, snr, sch, out, stage, it, osd, crc, us = ln.rstrip('\n').split('\t')
                c = 0
                if k == 'C':   # control number: order of appearance for this frame and schedule
                    occ[(p, idx, sch)] += 1
                    c = occ[(p, idx, sch)]
                rows.append((p, k, int(idx), int(cls), float(snr), sch, out, int(stage), int(it), int(osd), int(crc), float(us), c))
    return rows

def summarise(rows):
    S = {}
    per = collections.defaultdict(list)
    for r in rows:
        per[(r[1], r[3] if r[1] == 'R' else 0, r[5])].append(r)
    for sch in ORDER:
        real = per.get(('R', 0, sch), [])
        if not real:
            continue
        n = len(real)
        c = collections.Counter(r[6] for r in real)
        fail = [r for r in real if r[6] == 'X']
        st = collections.Counter((r[6], r[7]) for r in real if r[6] in 'BO')
        ctl = per.get(('C', 0, sch), [])
        gar = per.get(('R', 1, sch), []) + per.get(('R', 2, sch), [])
        d = dict(n=n, B=c['B'], O=c['O'], wrong=c['b'] + c['o'], X=c['X'],
                 cpu=sum(r[11] for r in real) / n / 1e3,
                 cpu_fail=(sum(r[11] for r in fail) / len(fail) / 1e3) if fail else 0.0,
                 osd=sum(r[9] for r in real) / n, crc=sum(r[10] for r in real) / n,
                 iters=sum(r[8] for r in real) / n,
                 stages={f"{o}{s}": v for (o, s), v in sorted(st.items())},
                 nctl=len(ctl), ctl_fa=sum(1 for r in ctl if r[6] in 'bo'),
                 ctl_osd=(sum(r[9] for r in ctl) / len(ctl)) if ctl else 0.0,
                 ctl_crc=(sum(r[10] for r in ctl) / len(ctl)) if ctl else 0.0,
                 ctl_cpu=(sum(r[11] for r in ctl) / len(ctl) / 1e3) if ctl else 0.0,
                 ngar=len(gar), gar_fa=sum(1 for r in gar if r[6] in 'bo'),
                 gar_right=sum(1 for r in gar if r[6] in 'BO'),
                 gar_crc=sum(r[10] for r in gar), ctl_crc_total=sum(r[10] for r in ctl),
                 real_crc_total=sum(r[10] for r in real))
        S[sch] = d
    # paired comparisons on real class-0 frames: delivered right by A only / B only
    ok = collections.defaultdict(dict)
    for r in rows:
        if r[1] == 'R' and r[3] == 0:
            ok[r[5]][(r[0], r[2])] = r[6] in 'BO'
    pairs = {}
    for a, b in [("BP100", "C5+OSD"), ("BP100", "C10+OSD"), ("BP100", "C30+OSD"), ("C30+OSD", "(10+OSD)x3"), ("C30+OSD", "(5+OSD)x6"),
                 ("C30+OSD", "(15+OSD)x2"), ("C30+OSD", "C100+OSD"), ("C50+OSD", "C100+OSD"),
                 ("(10+OSD)x3", "C100+OSD"), ("BP100", "C100+OSD"), ("(10+OSD)x3", "(5+OSD)x6"), ("(5+OSD)x6", "C100+OSD")]:
        if a in ok and b in ok:
            ka = ok[a]; kb = ok[b]
            pairs[f"{a} vs {b}"] = (sum(1 for k in ka if ka[k] and not kb[k]), sum(1 for k in ka if kb[k] and not ka[k]))
    S['_ctl_fa_list'] = sorted((r[0].split('/')[-1], r[2], r[12], r[5], r[6], r[7]) for r in rows if r[1] == 'C' and r[6] in 'bo')
    S['_real_fa_list'] = sorted((r[0].split('/')[-1], r[2], r[3], r[5], r[6], r[7]) for r in rows if r[1] == 'R' and r[6] in 'bo')
    return S, pairs

if __name__ == '__main__':
    args = sys.argv[1:]
    js = args and args[0] == '--json'
    if js:
        args = args[1:]
    S, pairs = summarise(load(args))
    if js:
        print(json.dumps(dict(S=S, pairs=pairs)))
        sys.exit(0)
    print("| schedule | n | delivered % | by BP % | by OSD % | wrong acc. | CPU ms mean | CPU ms failing | OSD/frame | CRC chk/frame | iters | ctl FA/ctl | ctl OSD/ctl | ctl CRC chk | ctl CPU ms | garbage FA/n |")
    print("|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|")
    for sch, d in S.items():
        if sch.startswith('_'):
            continue
        n = d['n']
        print(f"| {sch} | {n} | {100*(d['B']+d['O'])/n:.1f} | {100*d['B']/n:.1f} | {100*d['O']/n:.1f} | {d['wrong']} | "
              f"{d['cpu']:.2f} | {d['cpu_fail']:.2f} | {d['osd']:.2f} | {d['crc']:.2f} | {d['iters']:.1f} | "
              f"{d['ctl_fa']}/{d['nctl']} | {d['ctl_osd']:.2f} | {d['ctl_crc']:.2f} | {d['ctl_cpu']:.2f} | {d['gar_fa']}/{d['ngar']} |")
    for sch, d in S.items():
        if not sch.startswith('_'):
            print(f"  stages {sch}: {d['stages']}")
    print("  control false accepts (file, frame, control#, schedule, b=BP/o=OSD, round):", S['_ctl_fa_list'])
    print("  real-frame false accepts (file, frame, class, schedule, b/o, round):", S['_real_fa_list'])
    for k, v in pairs.items():
        print(f"  paired {k}: only first {v[0]}, only second {v[1]}")
