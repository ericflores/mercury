#!/usr/bin/env python3
"""Tables for docs/KNOWN-BITS-FINDINGS.md from kb_bench output."""
import re, sys
rows = []
cur = None
for path in sys.argv[1:]:
    for line in open(path):
        if line.startswith('deliver'):
            m = re.search(r'chan (\S+) x (\S+) type (\S+)( wrongseed)? seed (\d+) trials (\d+) meanSNR3k (\S+) \| acquired (\d+)  stock (\d+) \(\S+\)  known-bits (\d+) \(\S+, \+(\d+)\)  failed packets (\d+) \(garbage (\d+); real (\d+), recovered (\d+) = \S+\)  recovered by hyp1/hyp2 (\d+)/(\d+)  wrong accepted: stock (\d+), known-bits (\d+) \| right hyps tried (\d+) converged (\d+) accepted (\d+) \| control: wrong hyps tried (\d+) converged (\d+) accepted (\d+) \| redecode (\S+) ms', line)
            if not m:
                print('unparsed', line[:80], file=sys.stderr); continue
            g = m.groups()
            cur = dict(chan=g[0], x=float(g[1]), type=g[2], wrongseed=bool(g[3]), trials=int(g[5]), snr=float(g[6]),
                       acq=int(g[7]), stock=int(g[8]), kb=int(g[9]), plus=int(g[10]), failed=int(g[11]), garbage=int(g[12]),
                       real=int(g[13]), rec=int(g[14]), h1=int(g[15]), h2=int(g[16]), wrong_stock=int(g[17]), wrong_kb=int(g[18]),
                       rtried=int(g[19]), rconv=int(g[20]), racc=int(g[21]), wtried=int(g[22]), wconv=int(g[23]), wacc=int(g[24]),
                       ms=float(g[25]))
            rows.append(cur)
        elif line.startswith("  gates, the station's") and cur:
            m = re.search(r'accepted by pins\+CRC (\d+), \+codeword (\d+), \+mm<=8 (\d+), \+mm<=32 (\d+), \+count 100% (\d+), \+count 90% (\d+) \| the frame sent (\d+): codeword (\d+), mm<=8 (\d+), mm<=32 (\d+), count 100% (\d+), 90% (\d+), CRC (\d+) \| fewest mismatches of another output (\d+)', line)
            g = list(map(int, m.groups()))
            cur.update(r_pc=g[0], r_cw=g[1], r_m8=g[2], r_m32=g[3], r_100=g[4], r_90=g[5], sent=g[6], s_cw=g[7], s_m8=g[8], s_m32=g[9], s_100=g[10], s_90=g[11], s_crc=g[12], r_minmm=g[13])
        elif line.startswith('  gates, wrong') and cur:
            m = re.search(r'decodes (\d+) codeword (\d+) \| accepted by pins\+CRC (\d+), \+codeword (\d+), \+mm<=8 (\d+), \+mm<=32 (\d+), \+count 100% (\d+), \+count 90% (\d+) \| fewest mismatches with the pins held (\d+)', line)
            g = list(map(int, m.groups()))
            cur.update(w_n=g[0], w_cw=g[1], w_pc=g[2], w_m8=g[4], w_m32=g[5], w_90=g[7], w_minmm=g[8])

def pct(a, b): return '%.1f' % (100.0 * a / b) if b else '-'
print('| channel | SNR3k | frame | trials | stock | with known bits | gain | real failed packets | recovered (strict) | data right, any gate | 90 % gate | ms |')
print('|---|---|---|---|---|---|---|---|---|---|---|---|')
for r in rows:
    if r['wrongseed']: continue
    # extra frames a 90 % gate would deliver over strict: r_90 - r_cw among the station's hyps that are the frame sent
    print('| %s | %.1f | %s | %d | %d (%s %%) | %d (%s %%) | +%d | %d | %d (%s %%) | %d (%s %%) | %d (%s %%) | %.1f |' % (
        'AWGN' if r['chan'] == 'awgn' else 'CCIR Poor', r['snr'], r['type'], r['trials'], r['stock'], pct(r['stock'], r['trials']),
        r['kb'], pct(r['kb'], r['trials']), r['plus'], r['real'], r['rec'], pct(r['rec'], r['real']),
        r.get('s_crc', 0), pct(r.get('s_crc', 0), r['real']), r.get('s_90', 0), pct(r.get('s_90', 0), r['real']), r['ms']))
tot = dict(wn=0, wcv=0, wpc=0, w90=0, wm32=0, rn=0, rwrong=0, minw=9999, minr=9999)
for r in rows:
    tot['wn'] += r.get('w_n', 0); tot['wcv'] += r.get('w_cw', 0); tot['wpc'] += r.get('w_pc', 0)
    tot['w90'] += r.get('w_90', 0); tot['wm32'] += r.get('w_m32', 0)
    tot['rn'] += r['rtried']; tot['rwrong'] += r['wrong_kb']
    tot['minw'] = min(tot['minw'], r.get('w_minmm', 9999)); tot['minr'] = min(tot['minr'], r.get('r_minmm', 9999))
print()
print('wrong-hypothesis decodes:', tot['wn'], 'codeword', tot['wcv'], 'pins+CRC', tot['wpc'], '90%+pins+CRC', tot['w90'], 'mm32', tot['wm32'], 'min mm pins held', tot['minw'])
print('station hypotheses tried:', tot['rn'], 'wrong frames accepted', tot['rwrong'], 'min mm of a wrong output', tot['minr'])
ws = [r for r in rows if r['wrongseed']]
for r in ws:
    print('wrongseed', r['type'], r['x'], 'trials', r['trials'], 'failed', r['failed'], 'hyps tried', r['rtried'], 'accepted', r['racc'], 'stock wrong', r['wrong_stock'], 'wrong hyps', r.get('w_n'), r.get('w_pc'))
