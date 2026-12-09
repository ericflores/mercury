#!/usr/bin/env python3
"""Fill the table placeholders of RESULTS.md from the raw TSVs (run from the
bicm/ directory after tools/make_tables.sh)."""
import glob, sys, collections, re
sys.path.insert(0, 'tools')
from summarize import load, key_of, add_union

def esc(s):
    return s.replace('|', '\\|')

def pooled(d, ch, scheds):
    groups = collections.OrderedDict()
    for p in sorted(glob.glob(f'{d}/{ch}_*.tsv')):
        names, rows, ctrl = load(p)
        for w in scheds:
            if '|' in w:
                add_union(names, rows, ctrl, w)
        g = groups.setdefault(key_of(p), [names, []])
        g[1].extend(rows)
    out = []
    for k, (names, rows) in groups.items():
        reach = [r for r in rows if r['nreach'] > 0]
        snr = sum(r['snr'] for r in reach) / len(reach)
        out.append((snr, names, rows, reach))
    return sorted(out, key=lambda t: -t[0])

def pct(names, reach, w):
    i = names.index(w)
    ok = sum(1 for r in reach if r['s'][i][0] in (1, 3))
    return ok, 100.0 * ok / len(reach)

def per_point():
    S = ['ms50k.R1', 'ms50k.R1+osd', 'ms50k.R3', 'rlms25k.R3', 'lmsp50k.R3', 'rlsp25k.R3', 'rlsp25k.R3+osd',
         'rlsp25k.R3|lmsp50k.R3']
    L = ['| channel, SNR3k (dB) | trials | no read | reached | ' + ' | '.join('`' + esc(s) + '`' for s in S) + ' |',
         '|---|---|---|---|' + '---|' * len(S)]
    for ch in ['awgn', 'ccir-poor', 'itur-mdv']:
        for snr, names, rows, reach in pooled('main', ch, S):
            noread = sum(1 for r in rows if r['ncap'] == 0)
            L.append(f"| {ch} {snr:.2f} | {len(rows)} | {noread} | {len(reach)} | " +
                     ' | '.join(f"{pct(names, reach, w)[1]:.1f}" for w in S) + ' |')
    return '\n'.join(L)

def known():
    L = ['| frame, channel, SNR3k (dB) | trials | no read | reached | today `ms50k.R1` | `ms50k.R3` | `rlsp25k.R3` | '
         'pinned, round 1 (`*-ms50k.R1`) | pinned chain (`*-ms50k.R3+osd`) | pinned CPU ms / iterations, round 1 | '
         'end to end: today / pinned |',
         '|---|---|---|---|---|---|---|---|---|---|---|']
    for d, mk in [('ctl', 'acc81'), ('poll', 'poll37')]:
        for ch in ['awgn', 'ccir-poor', 'itur-mdv']:
            for snr, names, rows, reach in pooled(d, ch, []):
                noread = sum(1 for r in rows if r['ncap'] == 0)
                a = pct(names, reach, 'ms50k.R1'); b = pct(names, reach, 'ms50k.R3'); c = pct(names, reach, 'rlsp25k.R3')
                p1 = pct(names, reach, f'{mk}-ms50k.R1'); p3 = pct(names, reach, f'{mk}-ms50k.R3+osd')
                i = names.index(f'{mk}-ms50k.R1')
                cpu = sum(r['s'][i][1] for r in reach) / len(reach) / 1e3
                its = sum(r['s'][i][2] for r in reach) / len(reach)
                lab = 'ACCEPT (753 known)' if d == 'ctl' else 'POLL (709 known)'
                L.append(f"| {lab}, {ch} {snr:.2f} | {len(rows)} | {noread} | {len(reach)} | {a[0]} ({a[1]:.1f} %) | "
                         f"{b[0]} ({b[1]:.1f} %) | {c[0]} ({c[1]:.1f} %) | {p1[0]} ({p1[1]:.1f} %) | {p3[0]} ({p3[1]:.1f} %) | "
                         f"{cpu:.2f} / {its:.0f} | {100.0 * a[0] / len(rows):.1f} / {100.0 * p3[0] / len(rows):.1f} % |")
    return '\n'.join(L)

def k100():
    S = ['ms50k.R1', 'ms50k.R1+osd', 'ms25k.R3', 'rlms25k.R3', 'rlsp25k.R3', 'lmsp50k.R3']
    L = ['| channel, SNR3k (dB) | trials | no read | reached | ' + ' | '.join('`' + s + '`' for s in S) + ' |',
         '|---|---|---|---|' + '---|' * len(S)]
    for ch in ['awgn', 'ccir-poor', 'itur-mdv']:
        for snr, names, rows, reach in pooled('k100', ch, S):
            noread = sum(1 for r in rows if r['ncap'] == 0)
            L.append(f"| {ch} {snr:.2f} | {len(rows)} | {noread} | {len(reach)} | " +
                     ' | '.join(f"{pct(names, reach, w)[0]} ({pct(names, reach, w)[1]:.1f} %)" for w in S) + ' |')
    return '\n'.join(L)

def genie():
    S = ['ms50k.R1', 'lmsp50k.R3', 'GENIE-lmsp50k.R3', 'rlsp25k.R3', 'GENIE-rlsp25k.R3', 'rlsp25k5.R4', 'rlsp25k5.R5',
         'lmsp50k5.R4', 'lmsp50k5.R5']
    L = ['| channel, SNR3k (dB), reached | ' + ' | '.join('`' + s + '`' for s in S) + ' |', '|---|' + '---|' * len(S)]
    for ch in ['awgn', 'ccir-poor', 'itur-mdv']:
        for snr, names, rows, reach in pooled('genie', ch, S):
            L.append(f"| {ch} {snr:.2f}, {len(reach)} | " + ' | '.join(f"{pct(names, reach, w)[1]:.1f}" for w in S) + ' |')
    return '\n'.join(L)

t = open('RESULTS.md').read()
t = t.replace('PER_POINT_TABLE', per_point())
t = t.replace('SHIFT_TABLE', open('shift_table.md').read().strip())
t = t.replace('KNOWN_TABLE_DATA', known())
t = t.replace('K100_TABLE_DATA', k100())
t = t.replace('GENIE_TABLE_DATA', genie())
open('RESULTS.md', 'w').write(t)
