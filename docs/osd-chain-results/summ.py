#!/usr/bin/env python3
"""Tables of docs/OSD-CHAIN-FINDINGS.md from `kb_bench chain` output.
usage: summ.py FILE... (the bench rows), summ.py --controls FILE..."""
import re, sys

def blocks(path):
    cur = []
    for line in open(path):
        if line.startswith('chain chan'):
            if cur: yield cur
            cur = [line]
        elif cur and line.startswith('  '):
            cur.append(line)
    if cur: yield cur

def num(rx, s, g=1, cast=float):
    m = re.search(rx, s)
    return cast(m.group(g)) if m else None

def row(b):
    t = ''.join(b)
    r = {}
    r['chan'] = num(r'chain chan (\S+)', t, cast=str)
    r['x'] = num(r'x (-?[\d.]+)', t)
    r['type'] = num(r'type (\w+)', t, cast=str)
    r['wrongseed'] = 'wrongseed' in b[0]
    r['trials'] = num(r'trials (\d+)', t, cast=int)
    r['snr'] = num(r'meanSNR3k (-?[\d.]+)', t)
    r['stock'] = num(r'stock (\d+)', t, cast=int)
    r['failed'] = num(r'failed packets (\d+)', t, cast=int)
    r['garbage'] = num(r'garbage (\d+)', t, cast=int)
    r['real'] = num(r'real (\d+)\)', t, cast=int)
    for k in ('kb', 'kb+chain', 'osd0', 'full'):
        m = re.search(r'delivered bursts[^|]*' + re.escape(k) + r' (\d+) \(', t)
        r['d_' + k] = int(re.search(re.escape(k) + r' (\d+) \(', b[1]).group(1))
    m = re.search(r'real failed packets recovered: kb (\d+)  kb\+chain (\d+)  osd0 (\d+)  full (\d+)', t)
    r['rec'] = tuple(int(v) for v in m.groups())
    m = re.search(r'wrong frames accepted: kb (\d+)  kb\+chain (\d+)  osd0 (\d+)', t)
    r['wrong'] = tuple(int(v) for v in m.groups())
    m = re.search(r'CRC checks: kb (\d+)  kb\+chain (\d+)  osd0 (\d+)  full (\d+)', t)
    r['checks'] = tuple(int(v) for v in m.groups())
    m = re.search(r'CPU ms per failed packet \(all (\d+)\): kb ([\d.]+)  kb\+chain ([\d.]+)  osd0 ([\d.]+)  full ([\d.]+) \| per hypothesis tried: kb ([\d.]+) \((\d+)\)  chain ([\d.]+) \((\d+)\)', t)
    r['cpu'] = tuple(float(v) for v in m.groups())
    m = re.search(r'wrong hypotheses through the chain: (\d+) decodes, (\d+) CRC checks, accepted (\d+) \| magnitudes with random signs: no hypothesis (\d+) decodes, (\d+) CRC checks, accepted (\d+); the right hypothesis (\d+) decodes, (\d+) CRC checks, accepted (\d+)', t)
    r['ctl'] = tuple(int(v) for v in m.groups())
    return r

def pct(a, n): return '%.1f' % (100.0 * a / n) if n else '-'

if __name__ == '__main__' and '--points' not in sys.argv:
    args = sys.argv[1:]
    rows = [row(b) for p in args for b in blocks(p)]
    print('| channel | SNR3k | frame | bursts | stock % | known bits % | kb+chain % | osd0 % | real failed | recovered kb / chain / osd0 | wrong | CRC checks kb / chain / osd0 / full | ms per failed packet kb / chain / osd0 / full |')
    print('|---|---|---|---|---|---|---|---|---|---|---|---|---|')
    tot = dict(n=0, stock=0, kb=0, kc=0, o0=0, real=0, rk=0, rc=0, ro=0, wrong=0, ck=[0]*4, ctl=[0]*9)
    for r in rows:
        n = r['trials']
        print('| %s | %.1f | %s%s | %d | %s | %s | %s | %s | %d | %d / %d / %d | %s | %d / %d / %d / %d | %.1f / %.1f / %.1f / %.1f |' % (
            r['chan'], r['snr'], r['type'], ' (wrongseed)' if r['wrongseed'] else '', n, pct(r['stock'], n), pct(r['d_kb'], n),
            pct(r['d_kb+chain'], n), pct(r['d_osd0'], n), r['real'], r['rec'][0], r['rec'][1], r['rec'][2],
            '/'.join(map(str, r['wrong'])), *r['checks'], *r['cpu'][1:5]))
        tot['n'] += n; tot['stock'] += r['stock']; tot['kb'] += r['d_kb']; tot['kc'] += r['d_kb+chain']; tot['o0'] += r['d_osd0']
        tot['real'] += r['real']; tot['rk'] += r['rec'][0]; tot['rc'] += r['rec'][1]; tot['ro'] += r['rec'][2]
        tot['wrong'] += sum(r['wrong'])
        for i in range(4): tot['ck'][i] += r['checks'][i]
        for i in range(9): tot['ctl'][i] += r['ctl'][i]
    print()
    print('total: %d bursts, stock %d, known bits %d, kb+chain %d, osd0 %d; real failed packets %d: recovered kb %d, chain %d, osd0 %d; wrong frames accepted %d; CRC checks %s; controls (wrong hypotheses decodes/checks/accepted, random signs no-hyp, random signs with hyp) %s' % (
        tot['n'], tot['stock'], tot['kb'], tot['kc'], tot['o0'], tot['real'], tot['rk'], tot['rc'], tot['ro'], tot['wrong'], tot['ck'], tot['ctl']))

def points(paths):
    """Per channel point (all six types together) and the shift in dB at the 20 % point of each curve."""
    rows = [row(b) for p in paths for b in blocks(p)]
    pts = {}
    for r in rows:
        pts.setdefault((r['chan'], r['x']), []).append(r)
    print('| channel | level | bursts | stock % | known bits % | kb+chain % | osd0 % | real failed | recovered kb % | chain % | osd0 % | failed packets (real+garbage) | CRC checks per failed packet: kb / chain / osd0 / full | ms per failed packet kb / chain / osd0 / full |')
    print('|---|---|---|---|---|---|---|---|---|---|---|---|---|---|')
    for k in sorted(pts, key=lambda k: (k[0], -k[1])):
        rs = pts[k]
        n = sum(r['trials'] for r in rs)
        f = sum(r['failed'] for r in rs)
        rl = sum(r['real'] for r in rs)
        cp = [sum(r['cpu'][i] * r['cpu'][0] for r in rs) / sum(r['cpu'][0] for r in rs) for i in (1, 2, 3, 4)]
        print('| %s | %.1f | %d | %s | %s | %s | %s | %d | %s | %s | %s | %d | %.1f / %.1f / %.1f / %.1f | %.1f / %.1f / %.1f / %.1f |' % (
            k[0], sum(r['snr'] for r in rs) / len(rs), n, pct(sum(r['stock'] for r in rs), n), pct(sum(r['d_kb'] for r in rs), n),
            pct(sum(r['d_kb+chain'] for r in rs), n), pct(sum(r['d_osd0'] for r in rs), n), rl,
            pct(sum(r['rec'][0] for r in rs), rl), pct(sum(r['rec'][1] for r in rs), rl), pct(sum(r['rec'][2] for r in rs), rl), f,
            *[sum(r['checks'][i] for r in rs) / f for i in range(4)], *cp))
    print()
    # the dB at the 20 % point, linear between the two levels of a channel (extrapolated where the level lies outside)
    for chan in sorted(set(k[0] for k in pts)):
        ks = sorted(k for k in pts if k[0] == chan)
        if len(ks) < 2: continue
        hi, lo = ks[-1], ks[0]   # hi: the less negative x
        for ty in sorted(set(r['type'] for r in pts[hi])):
            def get(k): return [r for r in pts[k] if r['type'] == ty][0]
            a, b = get(hi), get(lo)
            def at20(key):
                ya, yb = 100.0 * a[key] / a['trials'], 100.0 * b[key] / b['trials']
                xa, xb = a['snr'], b['snr']
                if ya == yb: return float('nan')
                return xa + (20.0 - ya) * (xb - xa) / (yb - ya)
            s, k_, c, o = (at20(x) for x in ('stock', 'd_kb', 'd_kb+chain', 'd_osd0'))
            print('%s %s: 20%% point (dB SNR3k) stock %.2f, known bits %.2f, kb+chain %.2f, osd0 %.2f -> chain over known bits %.2f dB, over stock %.2f dB' % (
                chan, ty, s, k_, c, o, k_ - c, s - c))

if __name__ == '__main__' and False:
    pass

if __name__ == '__main__' and '--points' in sys.argv:
    points([a for a in sys.argv[1:] if a != '--points'])
