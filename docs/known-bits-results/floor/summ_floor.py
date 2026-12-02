#!/usr/bin/env python3
"""Tables of docs/KNOWN-BITS-FLOOR-FINDINGS.md from kb_bench floor output.

usage: summ_floor.py FILE...   (kb_bench floor / floornoise output)
"""
import re, sys
from collections import defaultdict

rows = []
noise = []
cur = None
for fn in sys.argv[1:]:
    for line in open(fn):
        line = line.rstrip('\n')
        if line.startswith('floor chan'):
            m = re.match(r'floor chan (\S+) x (\S+) type (\S+)( wrongseed)? seed (\d+) trials (\d+) meanSNR3k (\S+)', line)
            g = lambda pat, conv=int: conv(re.search(pat, line).group(1))
            r = dict(chan=m.group(1), x=float(m.group(2)), type=m.group(3), wrongseed=bool(m.group(4)),
                     trials=int(m.group(6)), snr=float(m.group(7)))
            r['noread'] = g(r'no read (\d+)')
            r['garbonly'] = g(r'garbage only (\d+)')
            r['reached'] = g(r'reached (\d+)')
            r['stock'] = g(r'\| stock (\d+)')
            r['on'] = g(r'known-bits (\d+) \(')
            r['wrong_stock'] = g(r'wrong frames: stock (\d+)')
            r['wrong_on'] = g(r'wrong frames: stock \d+, known-bits (\d+)')
            r['reads'] = g(r'\| reads (\d+)')
            r['failed'] = g(r'failed (\d+) \(real')
            r['failed_real'] = g(r'\(real (\d+), garbage')
            r['failed_garb'] = g(r'real \d+, garbage (\d+)\)')
            r['h_tried'] = g(r'right hyps tried (\d+)')
            r['h_conv'] = g(r'right hyps tried \d+ converged (\d+)')
            r['w_tried'] = g(r'wrong hyps tried (\d+)')
            r['w_conv'] = g(r'wrong hyps tried \d+ converged (\d+)')
            r['w_acc'] = g(r'wrong hyps tried \d+ converged \d+ accepted (\d+)')
            r['w_crc'] = g(r'CRC alone would (\d+)')
            r['w_pins_crc'] = g(r'CRC alone would \d+, pins\+CRC (\d+)\)')
            r['ms_own'] = g(r'own type ([\d.]+)', float)
            r['n_own'] = g(r'own type [\d.]+ \((\d+)\)')
            r['ms_other'] = g(r'other ([\d.]+)', float)
            r['n_other'] = g(r'other [\d.]+ \((\d+)\)')
            r['disagree'] = g(r'disagree (\d+)')
            rows.append(r)
            cur = r
        elif line.startswith('  rules,') and cur is not None:
            cur['right'] = int(re.search(r'frame sent (\d+)', line).group(1))
            cur['right_unconv'] = int(re.search(r'not converged (\d+)', line).group(1))
            cur['rules'] = [tuple(map(int, t)) for t in
                            re.findall(r': takes (\d+) of them and (\d+) others; bursts it would add (\d+) \(wrong (\d+)\)', line)]
        elif line.startswith('  demapper,') and cur is not None:
            m = re.search(r'frame sent (\d+) \(not converged (\d+)\); the rule built takes (\d+) of them and (\d+) others; '
                          r'bursts it would add (\d+) \(wrong (\d+)\); ([\d.]+) ms a decode \((\d+)\); .* but (\d+)', line)
            cur['demap'] = tuple(float(v) if '.' in v else int(v) for v in m.groups())
        elif line.startswith('floornoise'):
            noise.append(line)

def pct(a, b):
    return 100.0 * a / b if b else 0.0

TORDER = {'ACCEPT': 0, 'CALL': 1, 'STATUS': 2, 'POLL': 3, 'REQ': 4, 'DISCONNECT': 5}
CORDER = {'awgn': 0, 'ccir-poor': 1, 'itur-mdv': 2}
main = sorted([r for r in rows if not r['wrongseed'] and 'demap' not in r],
              key=lambda r: (CORDER.get(r['chan'], 9), -round(r['snr'] * 2) / 2, TORDER.get(r['type'], 9)))
print('### Delivered, per burst sent\n')
print('| channel | SNR3k (dB) | frame | bursts | reached the decoder | stock | known bits | gain | among reached: stock / known bits | failed reads, real / garbage | real failed reads decoded and taken | ms a decode, own type / other |')
print('|---|---|---|---|---|---|---|---|---|---|---|---|')
for r in main:
    rec = r['rules'][0][0] if 'rules' in r else 0
    ch = 'AWGN' if r['chan'] == 'awgn' else r['chan']
    print(f"| {ch} | {r['snr']:.2f} | {r['type']} | {r['trials']} | {r['reached']} | "
          f"{pct(r['stock'], r['trials']):.1f} % | {pct(r['on'], r['trials']):.1f} % | +{r['on'] - r['stock']} | "
          f"{pct(r['stock'], r['reached']):.0f} % / {pct(r['on'], r['reached']):.0f} % | "
          f"{r['failed_real']} / {r['failed_garb']} | {rec} ({pct(rec, r['failed_real']):.0f} %) | "
          f"{r['ms_own']:.2f} / {r['ms_other']:.2f} |")

print('\n### Acceptance rules (station hypotheses on the failed reads, every main row)\n')
names = ['a codeword, every pin held, the CRC (built)', 'pins held and the CRC', 'a codeword and the CRC', 'the CRC alone']
tot_right = sum(r.get('right', 0) for r in main)
tot_unconv = sum(r.get('right_unconv', 0) for r in main)
print(f'decodes that came out as the frame sent: {tot_right} (not converged {tot_unconv})\n')
print('| rule | of them taken | other outputs taken | bursts it would add | ...of a wrong frame |')
print('|---|---|---|---|---|')
for q, nm in enumerate(names):
    a = sum(r['rules'][q][0] for r in main if 'rules' in r)
    b = sum(r['rules'][q][1] for r in main if 'rules' in r)
    c = sum(r['rules'][q][2] for r in main if 'rules' in r)
    d = sum(r['rules'][q][3] for r in main if 'rules' in r)
    print(f'| {nm} | {a} | {b} | {c} | {d} |')

print('\n### False-accept controls\n')
wt = sum(r['w_tried'] for r in main); wc = sum(r['w_conv'] for r in main); wa = sum(r['w_acc'] for r in main)
wcrc = sum(r['w_crc'] for r in main); wpc = sum(r['w_pins_crc'] for r in main)
print(f'wrong hypotheses on the failed reads of every main row: {wt} decodes, converged with pins {wc}, accepted {wa} '
      f'(CRC alone would take {wcrc}, pins+CRC {wpc})')
print(f'wrong frames delivered: stock {sum(r["wrong_stock"] for r in main)}, known bits {sum(r["wrong_on"] for r in main)}; '
      f'bench/receiver disagreements {sum(r["disagree"] for r in main)}')
for r in rows:
    if r['wrongseed']:
        print(f"wrongseed {r['chan']} {r['snr']:.2f} {r['type']}: {r['trials']} bursts, reached {r['reached']}, stock frames {r['wrong_stock']}, "
              f"known-bits frames {r['wrong_on']}; station hyps tried {r['h_tried']} converged {r['h_conv']}; "
              f"wrong hyps {r['w_tried']} converged {r['w_conv']} accepted {r['w_acc']}")
for l in noise:
    print(l)

dm = [r for r in rows if 'demap' in r]
if dm:
    print('\n### Demapper: tones that disagree with a pin removed (KB_DEMAP=1)\n')
    print('| channel | SNR3k | frame | failed reads (real) | right, decoder pins: built takes / not converged | right, tones removed: built takes / not converged | bursts added: decoder pins / tones removed | ms a decode |')
    print('|---|---|---|---|---|---|---|---|')
    for r in dm:
        d = r['demap']
        ch = 'AWGN' if r['chan'] == 'awgn' else r['chan']
        print(f"| {ch} | {r['snr']:.2f} | {r['type']} | {r['failed_real']} | {r['rules'][0][0]} / {r['right_unconv']} | "
              f"{d[2]} / {d[1]} | {r['rules'][0][2]} / {d[4]} | {r['ms_own']:.2f} / {d[6]:.2f} |")

# The SNR3k at which delivery per burst sent crosses 25 % (linear between
# neighbouring levels), stock and with known bits.
def cross(pts, lvl):
    pts = sorted(pts, reverse=True)
    for (s1, d1), (s2, d2) in zip(pts, pts[1:]):
        if d1 >= lvl >= d2 and d1 != d2:
            return s1 + (s2 - s1) * (d1 - lvl) / (d1 - d2)
    return None
print('\n### The 25 % point of delivery per burst sent (linear between levels)\n')
print('| channel | frame | stock | known bits | gain |')
print('|---|---|---|---|---|')
for ch in ('awgn', 'ccir-poor', 'itur-mdv'):
    for ty in ('ACCEPT', 'CALL', 'STATUS', 'POLL', 'REQ', 'DISCONNECT'):
        sel = [r for r in main if r['chan'] == ch and r['type'] == ty]
        if len(sel) < 2: continue
        a = cross([(r['snr'], r['stock'] / r['trials']) for r in sel], 0.25)
        b = cross([(r['snr'], r['on'] / r['trials']) for r in sel], 0.25)
        lo, hi = min(r['snr'] for r in sel), max(r['snr'] for r in sel)
        fa = f'{a:.2f}' if a is not None else f'above {hi:.2f}' if all(r['stock'] / r['trials'] < 0.25 for r in sel) else f'below {lo:.2f}'
        fb = f'{b:.2f}' if b is not None else f'below {lo:.2f}' if all(r['on'] / r['trials'] > 0.25 for r in sel) else f'above {hi:.2f}'
        g = f'{a - b:.2f} dB' if a is not None and b is not None else '-'
        print(f"| {'AWGN' if ch == 'awgn' else ch} | {ty} | {fa} | {fb} | {g} |")
