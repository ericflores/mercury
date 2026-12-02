#!/usr/bin/env python3
"""Markdown tables from raw/sched_<point>_<variant>.tsv.
usage: tables.py RAWDIR"""
import sys, os, collections
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from sumsched import load, summarise, ORDER

raw = sys.argv[1]
POINTS = {'AWGN': [('awgn_m12', '-12'), ('awgn_m13', '-13'), ('awgn_m14', '-14')],
          'CCIR Poor': [('ccir_n20', '-9.2'), ('ccir_n18', '-11.3'), ('ccir_n16', '-13.2')]}
VARS = ['none', 'ACCEPT81', 'POLL37']
data = {}
rowsets = {}
for ch, pts in POINTS.items():
    for p, _ in pts:
        for v in VARS:
            f = f"{raw}/sched_{p}_{v}.tsv"
            if os.path.exists(f):
                rows = load([f])
                rowsets[(p, v)] = rows
                data[(p, v)] = summarise(rows)

def pooled(ch, v):
    rows = []
    for p, _ in POINTS[ch]:
        rows += rowsets.get((p, v), [])
    return summarise(rows)

out = []
P = out.append
for ch, pts in POINTS.items():
    for v in VARS:
        if not all((p, v) in data for p, _ in pts):
            continue
        Sp, pairs = pooled(ch, v)
        lab = ' / '.join(x for _, x in pts)
        ns = ' / '.join(str(data[(p, v)][0]['BP100']['n']) for p, _ in pts)
        P(f"\n### {ch}, {'no known bits' if v == 'none' else v + ' pinned from the start of BP'}\n")
        P(f"SNR3k {lab} dB; frames reaching the decoder {ns}. Delivered and by-OSD in % of those frames, "
          f"per point. CPU, OSD runs and CRC checks: per frame, all three points pooled. "
          f"Controls: sign-randomised LLRs, pooled; garbage: wrong-place captures, pooled.\n")
        P("| schedule | delivered % | by OSD % | CPU ms/frame mean | CPU ms, frames failing all | OSD runs/frame | wrong frames passing CRC (real) | control: false acc./trials | control: OSD runs, CRC checks per trial | garbage: false acc./captures |")
        P("|---|---|---|---|---|---|---|---|---|---|")
        for sch in ORDER:
            if sch not in Sp:
                continue
            d = Sp[sch]
            assert d['n'] == sum(data[(p, v)][0][sch]['n'] for p, _ in pts)
            dl = ' / '.join(f"{100*(data[(p, v)][0][sch]['B']+data[(p, v)][0][sch]['O'])/data[(p, v)][0][sch]['n']:.1f}" for p, _ in pts)
            do = ' / '.join(f"{100*data[(p, v)][0][sch]['O']/data[(p, v)][0][sch]['n']:.1f}" for p, _ in pts)
            P(f"| {sch} | {dl} | {do} | {d['cpu']:.2f} | {d['cpu_fail']:.2f} | {d['osd']:.2f} | {d['wrong']} | "
              f"{d['ctl_fa']}/{d['nctl']} | {d['ctl_osd']:.0f}, {d['ctl_crc']:.0f} | {d['gar_fa']}/{d['ngar']} |")
        P("")
        P("Per point, CPU ms/frame mean (failing all) and mean BP iterations:\n")
        P("| schedule | " + " | ".join(f"{x} dB" for _, x in pts) + " |")
        P("|---|" + "---|" * len(pts))
        for sch in ORDER:
            cells = []
            for p, _ in pts:
                d = data[(p, v)][0][sch]
                cells.append(f"{d['cpu']:.2f} ({d['cpu_fail']:.2f}), {d['iters']:.0f} it")
            P(f"| {sch} | " + " | ".join(cells) + " |")
        P("")
        P("Deliveries by round (B = BP's decisions pass the CRC, O = OSD's candidate does; summed over the three points): " +
          "; ".join(f"{sch} {Sp[sch]['stages']}" for sch in ORDER if sch.startswith('(')))
        P("")
        P("Control false accepts (file, frame, control#, schedule, b = BP's decisions / o = OSD's candidate, round): " + str(Sp['_ctl_fa_list']))
        P("")
        P("Real-frame false accepts (file, frame, class 0 frame / 1 garbage capture, schedule, b/o, round): " + str(Sp['_real_fa_list']))
        P("")
        P("Paired, frames delivered by one schedule and not the other (three points pooled): " +
          "; ".join(f"{k}: {a} / {b}" for k, (a, b) in pairs.items()))
print('\n'.join(out))

# cross-checks against the previous measurement, and the previous chain
print("\n### Cross-checks and the previous chain\n")
print("| point | frames | BP100 ok | BP100 fail | C100+OSD: OSD recovers (% of BP fails) | prev chain POLL37: BP, then BP with pins, then OSD (% of BP fails) | same, ACCEPT81 | pins from start, C100+OSD POLL37 (% of BP fails) | same, ACCEPT81 | frames unpinned BP decodes but pinned BP100 does not (POLL37, ACCEPT81) |")
print("|---|---|---|---|---|---|---|---|---|---|")
for ch, pts in POINTS.items():
    for p, x in pts:
        if (p, 'none') not in rowsets:
            continue
        def okmap(v, sch):
            return {r[2]: r[6] in 'BO' for r in rowsets.get((p, v), []) if r[1] == 'R' and r[3] == 0 and r[5] == sch}
        bp = okmap('none', 'BP100')
        c100 = okmap('none', 'C100+OSD')
        n = len(bp); nok = sum(bp.values()); nf = n - nok
        cells = []
        prev = {}
        start = {}
        lost = {}
        for v in ['POLL37', 'ACCEPT81']:
            pc = okmap(v, 'C100+OSD')
            pb = okmap(v, 'BP100')
            if not pc:
                prev[v] = start[v] = lost[v] = 'n/a'; continue
            prev[v] = f"{100*sum(1 for i in bp if not bp[i] and pc[i])/nf:.1f}"
            start_ok = sum(1 for i in bp if pc[i])
            start[v] = f"{100*(start_ok - nok)/nf:.1f} (net)"
            lost[v] = str(sum(1 for i in bp if bp[i] and not pb[i]))
        print(f"| {ch} {x} | {n} | {nok} | {nf} | {100*sum(1 for i in bp if not bp[i] and c100[i])/nf:.1f} | "
              f"{prev['POLL37']} | {prev['ACCEPT81']} | {start['POLL37']} | {start['ACCEPT81']} | {lost['POLL37']}, {lost['ACCEPT81']} |")

# false-accept exposure, every condition pooled
print("\n### False-accept exposure, all conditions pooled\n")
print("Sign-randomised controls (4 per frame) and garbage captures. Expected = CRC checks x 2^-16. "
      "A false accept seen at one BP checkpoint is counted by every schedule that checks there.\n")
print("| schedule | control trials | CRC checks (BP + OSD) | expected false accepts | observed (by BP's decisions / by OSD) | garbage captures | garbage CRC checks | garbage false accepts | real frames: wrong frames passing CRC |")
print("|---|---|---|---|---|---|---|---|---|")
allrows = [r for rs in rowsets.values() for r in rs]
by = collections.defaultdict(list)
for r in allrows:
    by[r[5]].append(r)
for sch in ORDER:
    rs = by.get(sch, [])
    ctl = [r for r in rs if r[1] == 'C']
    gar = [r for r in rs if r[1] == 'R' and r[3] != 0]
    real = [r for r in rs if r[1] == 'R' and r[3] == 0]
    chk = sum(r[10] for r in ctl)
    fb = sum(1 for r in ctl if r[6] == 'b'); fo = sum(1 for r in ctl if r[6] == 'o')
    gchk = sum(r[10] for r in gar)
    print(f"| {sch} | {len(ctl)} | {chk} | {chk/65536:.1f} | {fb} / {fo} | {len(gar)} | {gchk} | "
          f"{sum(1 for r in gar if r[6] in 'bo')} | {sum(1 for r in real if r[6] in 'bo')} |")
distinct = set((r[0], r[2], r[12]) for r in allrows if r[1] == 'C' and r[6] in 'bo')
print(f"\nDistinct control trials with a false accept in any schedule: {len(distinct)} "
      f"of {len(set((r[0], r[2], r[12]) for r in allrows if r[1] == 'C'))}.")
