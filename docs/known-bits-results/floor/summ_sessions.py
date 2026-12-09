#!/usr/bin/env python3
"""Session tables of docs/KNOWN-BITS-FLOOR-FINDINGS.md.

usage: summ_sessions.py SESSDIR SUMMARY...   (SESSDIR: ab_floor.sh's OUT;
SUMMARY: the files its summary lines went to); EXTRACT=FILE.jsonl also
writes the per-session fields, and summ_sessions.py FILE.jsonl reads them
instead of the logs.  Per session it reads the
summary line (rc, the test's time) and the session's logs (the floor the
session connected on, the known-bits recoveries per station and type, the
in-burst SNR3k the simulator measured, late blocks)."""
import glob, os, re, statistics, sys
from collections import defaultdict

import json
sessdir = sys.argv[1]
lines = []
for fn in sys.argv[2:]:
    lines += [l for l in open(fn) if re.match(r'^(off|on|onA|onB) ', l)]
rows = []
if sessdir.endswith('.jsonl'):
    # the per-session extract this script writes with --extract (the logs
    # themselves, 5 MB, are not kept)
    rows = [json.loads(l) for l in open(sessdir)]
    lines = []
for l in lines:
    f = l.split()
    var, fad, no, pb, seed = f[0], f[1], f[2][3:], f[3][2:], f[4][5:]
    rc = int(re.search(r'rc=(\d+)', l).group(1))
    t = re.search(r'test=([\d.]+)s', l)
    d = os.path.join(sessdir, var, f'{fad}_no{no}_b{pb}_s{seed}')
    def grep(pat, fn):
        try:
            return re.findall(pat, open(os.path.join(d, fn), errors='replace').read())
        except OSError:
            return []
    mode = (grep(r'connect mode=(\S+)', 'A.timing.log') or ['-'])[0]
    conn = grep(r'CONNECTED after ([\d.]+) s', 'gotest.log')
    rec = {s: grep(r'rx known-bits recovered (\S+) \(mode (\d+)', f'{s}.timing.log') for s in 'AB'}
    inb = [float(x) for x in grep(r'in-burst (-?[\d.]+) dB', 'gotest.log')]
    late = grep(r'SOCKSIM cadence: \d+ blocks \([\d.]+s of audio\), (\d+) late', 'gotest.log')
    delivered = bool(grep(r'B data: (\d+)/\1 bytes', 'gotest.log'))
    rows.append(dict(var=var, chan=fad, no=no, seed=int(seed), rc=rc, t=float(t.group(1)) if t else None,
                     conn=float(conn[0]) if conn else None, mode=mode, rec=rec, inb=inb,
                     late=int(late[0]) if late else None, delivered=delivered))

if os.environ.get('EXTRACT'):
    with open(os.environ['EXTRACT'], 'w') as fo:
        for r in rows:
            fo.write(json.dumps(r) + '\n')

def med(v):
    return statistics.median(v) if v else float('nan')

groups = defaultdict(list)
for r in rows:
    groups[(r['chan'], r['no'], r['var'])].append(r)
print('| channel | No | variant | sessions | completed | delivered | connected on 1 kHz / 500 Hz floor | time to complete, median (range) | connect, median | recovered, caller / callee | recovered by type (mode) | in-burst SNR3k | late blocks |')
print('|---|---|---|---|---|---|---|---|---|---|---|---|---|')
order = {'off': 0, 'on': 1, 'onA': 2, 'onB': 3}
for k in sorted(groups, key=lambda k: (k[0], k[1], order[k[2]])):
    g = groups[k]
    ok = [r for r in g if r['rc'] == 0]
    ts = [r['t'] for r in ok if r['t']]
    cs = [r['conn'] for r in g if r['conn']]
    m1 = sum(r['mode'] == 'MFSK' for r in g); m5 = sum(r['mode'] == 'MFSK500' for r in g)
    ra = sum(len(r['rec']['A']) for r in g); rb = sum(len(r['rec']['B']) for r in g)
    bytype = defaultdict(int)
    for r in g:
        for s in 'AB':
            for ty, mode in r['rec'][s]:
                bytype[f'{ty}/{mode}'] += 1
    inb = [x for r in g for x in r['inb']]
    lates = [r['late'] for r in g if r['late'] is not None]
    print(f"| {k[0]} | {k[1]} | {k[2]} | {len(g)} | {len(ok)} | {sum(r['delivered'] for r in g)} | {m1} / {m5} | "
          f"{med(ts):.0f} s ({min(ts):.0f}-{max(ts):.0f}) | {med(cs):.0f} s | {ra} / {rb} | "
          f"{', '.join(f'{v} {n}' for v, n in sorted(bytype.items())) or '-'} | "
          f"{min(inb):.1f} to {max(inb):.1f} | {sum(lates)} |" if ts and inb else
          f"| {k[0]} | {k[1]} | {k[2]} | {len(g)} | {len(ok)} | - | {m1} / {m5} | - | - | {ra} / {rb} | - | - | - |")
# paired by seed: off and on
print('\nPaired by seed (off, on): time to complete, s; F = failed\n')
for chan in sorted({r['chan'] for r in rows}):
    by = defaultdict(dict)
    for r in rows:
        if r['chan'] == chan and r['var'] in ('off', 'on'):
            by[r['seed']][r['var']] = r
    pairs = [(s, v['off'], v['on']) for s, v in sorted(by.items()) if 'off' in v and 'on' in v]
    def fmt(r): return 'F' if r['rc'] else f"{r['t']:.0f}"
    print(f"{chan}: " + ', '.join(f"{s}: {fmt(a)}/{fmt(b)}" for s, a, b in pairs))
    both = [(a['t'], b['t']) for s, a, b in pairs if a['rc'] == 0 and b['rc'] == 0]
    if both:
        print(f"  both completed: {len(both)}; on faster in {sum(b < a - 1 for a, b in both)}, slower in "
              f"{sum(b > a + 1 for a, b in both)}, the same (within 1 s) in {sum(abs(b - a) <= 1 for a, b in both)}; "
              f"mean off {statistics.mean(a for a, b in both):.0f} s, on {statistics.mean(b for a, b in both):.0f} s")
