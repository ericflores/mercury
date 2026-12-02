#!/usr/bin/env python3
"""Each 'rx known-bits recovered' line of a session against the peer's log:
the peer's last keydown before it (PTT OFF) and how long before, and for
CALL / ACCEPT / DISCONNECT whether the peer logged sending one then.
usage: check_recoveries.py SESSDIR"""
import glob, os, re, sys
from datetime import datetime
TS = re.compile(r'^(\d{4}-\d\d-\d\d \d\d:\d\d:\d\d\.\d{3})')
def ts(l):
    m = TS.match(l)
    return datetime.strptime(m.group(1), '%Y-%m-%d %H:%M:%S.%f') if m else None
rows = []
for d in sorted(glob.glob(os.path.join(sys.argv[1], '*', '*'))):
    for me, peer in (('A', 'B'), ('B', 'A')):
        try:
            mine = open(os.path.join(d, f'{me}.timing.log'), errors='replace').read().splitlines()
            theirs = open(os.path.join(d, f'{peer}.timing.log'), errors='replace').read().splitlines()
        except OSError:
            continue
        offs = [(ts(l), l) for l in theirs if 'PTT OFF' in l and ts(l)]
        ons = [(ts(l), l) for l in theirs if 'PTT ON' in l and ts(l)]
        sent = [(ts(l), l) for l in theirs if ts(l) and re.search(r'CALL on the|ACCEPT on the|DISCONNECT|Teardown', l)]
        for l in mine:
            m = re.search(r'rx known-bits recovered (\S+) \(mode (\d+)', l)
            if not m: continue
            t = ts(l)
            # the peer's keydown that ended closest to the decode, from 30 s
            # before it to 3 s after (the two logs' clocks differ by the
            # simulator's latency)
            prev = sorted([o for o in offs if -3.0 <= (t - o[0]).total_seconds() <= 30.0],
                          key=lambda o: abs((t - o[0]).total_seconds()))[:1]
            dt = (t - prev[-1][0]).total_seconds() if prev else None
            kon = [o for o in ons if prev and o[0] <= prev[-1][0]]
            dur = (prev[-1][0] - kon[-1][0]).total_seconds() if prev and kon else None
            near = [s for s in sent if prev and kon and kon[-1][0].timestamp() - 2 <= s[0].timestamp() <= prev[-1][0].timestamp()]
            rows.append((os.path.relpath(d, sys.argv[1]), me, m.group(1), m.group(2), dt, dur,
                         '; '.join(re.sub(r'^.*\] ', '', s[1])[:60] for s in near)))
for r in rows:
    print(f"{r[0]:40s} {r[1]} {r[2]:10s} mode {r[3]:3s}  decoded {r[4] if r[4] is None else round(r[4],1)} s after the peer unkeyed, after a {r[5] if r[5] is None else round(r[5],1)} s keydown | {r[6]}")
print(len(rows), 'recoveries')
