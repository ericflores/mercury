#!/usr/bin/env python3
"""Aggregate bicm_bench TSVs.

usage: summarize.py [--sched a,b,c] [--md] FILE.tsv [FILE.tsv ...]

Files with the same channel/point (same name before the last _sN.tsv seed
suffix) are pooled.  Per point: trials, frames with no read (not acquired),
garbage only (reads, none of the burst), reached (>= 1 read of the burst,
raw BER < 0.35); per schedule: delivered among reached, false accepts (wrong
frame passing the CRC: on reached frames, on garbage-only frames, on the
shuffled controls), mean decode CPU per reached frame, mean CPU over the
reached frames that every schedule failed, mean decoder iterations, gained
and lost frames against the baseline (ms50k.R1, the modem's decoder).
"""
import sys, re, collections, math

def load(path):
    names = None
    rows, ctrl = [], []
    for line in open(path):
        f = line.rstrip('\n').split('\t')
        if f[0] == '#trial':
            names = f[7:]
            continue
        if f[0] == '#C':
            ctrl.append([int(x) for x in f[2:]])
            continue
        if f[0].startswith('#'):
            continue
        r = dict(trial=int(f[0]), snr=float(f[1]), ncap=int(f[2]), nreach=int(f[3]),
                 best_ber=float(f[5]), modem=int(f[6]), s=[])
        for x in f[7:]:
            if x == '-':
                r['s'].append(None)
            else:
                st, cpu, its, cap, mrb = x.split(':')
                r['s'].append((int(st), float(cpu), int(its), int(cap), int(mrb)))
        rows.append(r)
    return names, rows, ctrl

def add_union(names, rows, ctrl, spec):
    """spec 'A|B': run A; if it fails every read, B (CPU and iterations of
    both).  Over several reads this takes the frame if either does, which is
    what running both on each read would deliver unless one false-accepts."""
    if spec in names:
        return
    a, b = (names.index(x) for x in spec.split('|'))
    names.append(spec)
    for r in rows:
        if r['s'][a] is None:
            r['s'].append(None); continue
        A, Bv = r['s'][a], r['s'][b]
        if A[0] in (1, 2, 3):
            r['s'].append(A)
        else:
            r['s'].append((Bv[0], A[1] + Bv[1], A[2] + Bv[2], Bv[3], Bv[4]))
    for c in ctrl:
        c.append(c[a] if c[a] in (1, 2) else c[b])

def key_of(path):
    b = path.rsplit('/', 1)[-1]
    return re.sub(r'_s\d+\.tsv$', '', b)

def main():
    args = sys.argv[1:]
    want = None
    md = False
    while args and args[0].startswith('--'):
        if args[0] == '--sched':
            want = args[1].split(','); args = args[2:]
        elif args[0] == '--md':
            md = True; args = args[1:]
    groups = collections.OrderedDict()
    for p in args:
        names, rows, ctrl = load(p)
        g = groups.setdefault(key_of(p), dict(names=names, rows=[], ctrl=[]))
        if g['names'] != names:
            sys.exit('schedule lists differ in ' + p)
        g['rows'] += rows
        g['ctrl'] += ctrl
    for k, g in groups.items():
        names, rows, ctrl = g['names'], g['rows'], g['ctrl']
        n = len(rows)
        noacq = sum(1 for r in rows if r['ncap'] == 0)
        reach = [r for r in rows if r['nreach'] > 0]
        garb = [r for r in rows if r['ncap'] > 0 and r['nreach'] == 0]
        snr = sum(r['snr'] for r in rows) / max(n, 1)
        snr_reach = sum(r['snr'] for r in reach) / max(len(reach), 1)
        modem = sum(1 for r in reach if r['modem'] == 1)
        base = names.index('ms50k.R1')
        hopeless = [r for r in reach if all(x[0] not in (1, 3) for x in r['s'])]
        print(f"\n## {k}: trials {n}, SNR3k mean {snr:.2f} dB (reached {snr_reach:.2f}); no read {noacq}, "
              f"garbage only {len(garb)}, reached {len(reach)} (modem delivered {modem}); "
              f"failed every schedule {len(hopeless)}; controls {len(ctrl)}")
        for w in (want or []):
            if '|' in w:
                add_union(names, rows, ctrl, w)
        idx = [names.index(w) for w in want] if want else range(len(names))
        if md:
            print("| schedule | delivered / reached | % | +gained / -lost vs ms50k.R1 | end to end % | false (reach/garbage/ctrl) | CPU ms mean | CPU ms, frames failing all | iterations mean |")
            print("|---|---|---|---|---|---|---|---|---|")
        for i in idx:
            ok = sum(1 for r in reach if r['s'][i][0] in (1, 3))
            ub = sum(1 for r in reach if r['s'][i][0] == 3)
            fa_r = sum(1 for r in reach if r['s'][i][0] == 2)
            fa_g = sum(1 for r in garb if r['s'][i][0] == 2)
            fa_c = sum(1 for c in ctrl if c[i] in (1, 2))
            gain = sum(1 for r in reach if r['s'][i][0] in (1, 3) and r['s'][base][0] != 1)
            lost = sum(1 for r in reach if r['s'][i][0] not in (1, 3) and r['s'][base][0] == 1)
            cpu = sum(r['s'][i][1] for r in reach) / max(len(reach), 1) / 1e3
            cpuh = sum(r['s'][i][1] for r in hopeless) / max(len(hopeless), 1) / 1e3
            its = sum(r['s'][i][2] for r in reach) / max(len(reach), 1)
            pct = 100.0 * ok / max(len(reach), 1)
            e2e = 100.0 * ok / max(n, 1)
            ubs = f" ({ub} by MRB bound)" if ub else ""
            if md:
                print(f"| {names[i].replace('|', '\\|')} | {ok}/{len(reach)}{ubs} | {pct:.1f} | +{gain}/-{lost} | {e2e:.1f} | {fa_r}/{fa_g}/{fa_c} | {cpu:.2f} | {cpuh:.1f} | {its:.0f} |")
            else:
                print(f"  {names[i]:22s} {ok:5d}/{len(reach):<5d} {pct:5.1f}%{ubs}  +{gain}/-{lost}  e2e {e2e:5.1f}%  "
                      f"false {fa_r}/{fa_g}/{fa_c}  cpu {cpu:7.2f} ms  fail-all {cpuh:7.1f} ms  its {its:6.0f}")

if __name__ == '__main__':
    main()
