#!/usr/bin/env python3
"""Compact per-condition tables for the short report.  usage: compact.py RAWDIR"""
import sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from sumsched import load, summarise, ORDER
raw = sys.argv[1]
POINTS = {'AWGN': ['awgn_m12', 'awgn_m13', 'awgn_m14'], 'CCIR Poor': ['ccir_n20', 'ccir_n18', 'ccir_n16']}
for ch, pts in POINTS.items():
    for v in ['none', 'ACCEPT81', 'POLL37']:
        per = [summarise(load([f"{raw}/sched_{p}_{v}.tsv"]))[0] for p in pts]
        allS = summarise(load([f"{raw}/sched_{p}_{v}.tsv" for p in pts]))[0]
        print(f"\n**{ch}, {v}**\n")
        print("| schedule | delivered % (3 pts) | by OSD % | CPU ms mean / failing | OSD/frame | wrong acc.: real; ctl |")
        print("|---|---|---|---|---|---|")
        for s in ORDER:
            d = allS[s]
            dl = '/'.join(f"{100*(x[s]['B']+x[s]['O'])/x[s]['n']:.1f}" for x in per)
            print(f"| {s} | {dl} | {100*d['O']/d['n']:.1f} | {d['cpu']:.1f} / {d['cpu_fail']:.1f} | {d['osd']:.2f} | {d['wrong']}; {d['ctl_fa']}/{d['nctl']} |")
