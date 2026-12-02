#!/usr/bin/env python3
"""Condense osdm_bench analyze outputs into markdown tables.
usage: summarize.py LABEL=FILE ...  (prints markdown)"""
import re
import sys

mrb_re = re.compile(r'^  (\S.*?)\s+K=\s*(\d+)\s+median\s+([\d.]+)\s+mean\s+([\d.]+)\s+=0\s+([\d.]+)%\s+<=1\s+([\d.]+)%\s+<=2\s+([\d.]+)%\s+<=3\s+([\d.]+)%\s+\(n=(\d+)\)')
osd_re = re.compile(r'OSD order (\d), order by (channel|BP accum)\s*: truth among candidates\s+([\d.]+)%, best candidate is truth\s+([\d.]+)%, time mean ([\d.]+) ms')
pin_re = re.compile(r'known bits (\S+) \((\d+) of 112 pinned\): BP with them pinned recovers (\d+) of (\d+)')
gate_re = re.compile(r'accepts (\d+)/(\d+) right decodes .* and (\d+)/(\d+) wrong ones')
head_re = re.compile(r'(\d+) BP-failed frames, mean SNR3k ([-\d.]+) dB, mean raw BER ([\d.]+)')

out = []
for arg in sys.argv[1:]:
    label, path = arg.split('=', 1)
    lines = open(path).read().splitlines()
    cur = None
    mrb, osd, pins = [], [], []
    head = None
    for ln in lines:
        m = head_re.search(ln)
        if m:
            head = m.groups()
        m = pin_re.search(ln)
        if m:
            pins.append(m.groups())
        m = mrb_re.match(ln)
        if m:
            cur = m.group(1).strip()
            mrb.append(m.groups())
            continue
        m = osd_re.search(ln)
        if m:
            osd.append((cur,) + m.groups())
            continue
        m = gate_re.search(ln)
        if m and osd:
            osd[-1] = osd[-1] + m.groups()
    out.append('### %s: %s BP-failed frames, SNR3k %s dB, raw BER of the failed frames %s\n' % (label, head[0], head[1], head[2]))
    for p in pins:
        out.append('- known bits %s (%s of 112 pinned): BP run again with them pinned recovers %s of %s (%.1f %%)' % (
            p[0], p[1], p[2], p[3], 100.0 * int(p[2]) / int(p[3])))
    out.append('')
    out.append('Errors of the hard decisions inside the most reliable basis (fraction with 0 / <=1 / <=2 / <=3 = what OSD of order 0/1/2/3 could recover, before any gate):\n')
    out.append('| ordering values | K | median | mean | =0 | <=1 | <=2 | <=3 |')
    out.append('|---|---|---|---|---|---|---|---|')
    for g in mrb:
        out.append('| %s | %s | %s | %s | %s %% | %s %% | %s %% | %s %% |' % g[:8])
    out.append('')
    out.append('Real OSD on the same frames (metric: channel LLRs; "best = truth": the minimum-distance candidate is the codeword sent; gate column for order 2 / BP-accum ordering: right decodes accepted / wrong decodes accepted):\n')
    out.append('| variant (MRB ordering) | order | by | truth among candidates | best = truth | ms/frame | gate: right acc. | gate: wrong acc. |')
    out.append('|---|---|---|---|---|---|---|---|')
    for o in osd:
        v = o[0].replace('channel LLR', '').replace('BP accumulated', '').replace('BP final posterior', '').strip() or 'plain'
        gate = ('%s/%s' % (o[6], o[7]), '%s/%s' % (o[8], o[9])) if len(o) > 6 else ('', '')
        out.append('| %s | %s | %s | %s %% | %s %% | %s | %s | %s |' % (v, o[1], o[2], o[3], o[4], o[5], gate[0], gate[1]))
    out.append('')
print('\n'.join(out))
