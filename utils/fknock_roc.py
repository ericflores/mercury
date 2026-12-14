#!/usr/bin/env python3
"""fknock_roc: the fast knock's acceptance rule, from utils/fknock_bench's dumps.

    fknock_roc.py DIR [rule ...]

DIR holds a calibration or an evaluation run of fknock_bench:
  knock_dir.csv, knock_cq.csv or A_dir.csv, A_cq.csv   one row per lock on a
      true knock (awgn mode), with each decoder's rho, hmin, mar and whether
      its best candidate was the knock sent;
  *.hist    one per false-accept run (noise, foreign DATAC16 frames, knocks
      for other gateways): the (rho, hmin) histogram of every decision.

A rule is DECODER:RHO:HMIN (c or n; accept when rho >= RHO and hmin >= HMIN).
With no rule given the script prints, per decoder, the rules on a grid that
keep every false-accept set under a list of targets and lose the fewest true
knocks (the ROC's useful corner), then the whole ROC of rho alone.

"miss" is among knocks the receiver locked on (the lock is not the rule's
doing); false accepts are per decision (one lock, one receiver hash).
"""
import csv
import glob
import os
import sys

R0, RS, NR = 0.30, 0.01, 72
H0, HS, NH = -0.28, 0.02, 64


def load_hist(path):
    h = {"c": [[0] * NH for _ in range(NR)], "n": [[0] * NH for _ in range(NR)]}
    tot = 0
    for line in open(path):
        if line.startswith("#"):
            tot = int(line.split("decisions")[1].split(";")[0])
            continue
        k, i, j, c = line.strip().split(",")
        h[k][int(i)][int(j)] += int(c)
    # cumulative from the top: cum[i][j] = decisions with rho bin >= i and hmin bin >= j
    cum = {}
    for k in h:
        c = [[0] * (NH + 1) for _ in range(NR + 1)]
        for i in range(NR - 1, -1, -1):
            for j in range(NH - 1, -1, -1):
                c[i][j] = h[k][i][j] + c[i + 1][j] + c[i][j + 1] - c[i + 1][j + 1]
        cum[k] = c
    return cum, tot


def rbin(x):
    return min(NR, max(0, int(round((x - R0) / RS))))


def hbin(x):
    return min(NH, max(0, int(round((x - H0) / HS))))


def load_knocks(paths):
    rows = []
    for p in paths:
        for r in csv.DictReader(open(p)):
            if r["on_knock"] != "1":
                continue
            rows.append((float(r["snr"]), float(r["foff"]),
                         float(r["c_rho"]), float(r["c_hmin"]), r["c_ok"] == "1",
                         float(r["n_rho"]), float(r["n_hmin"]), r["n_ok"] == "1"))
    return rows


def kept(rows, k, rho, hmin, snr=None):
    n = a = 0
    for (s, _f, cr, ch, cok, nr, nh, nok) in rows:
        if snr is not None and abs(s - snr) > 1e-6:
            continue
        n += 1
        if k == "c":
            a += cok and cr >= rho - 1e-9 and ch >= hmin - 1e-9
        else:
            a += nok and nr >= rho - 1e-9 and nh >= hmin - 1e-9
    return a, n


def main():
    d = sys.argv[1]
    kn = sorted(glob.glob(os.path.join(d, "knock_*.csv")) + glob.glob(os.path.join(d, "A_*.csv")))
    rows = load_knocks(kn)
    hists = {}
    for p in sorted(glob.glob(os.path.join(d, "*.hist"))):
        hists[os.path.basename(p).replace(".csv.hist", "")] = load_hist(p)
    snrs = sorted({r[0] for r in rows})
    names = list(hists)
    print("# true knocks: %d locks from %s" % (len(rows), ", ".join(os.path.basename(k) for k in kn)))
    for nme in names:
        print("# false-accept set %-18s %d decisions" % (nme, hists[nme][1]))

    def fa(nme, k, rho, hmin):
        cum, tot = hists[nme]
        return cum[k][rbin(rho)][hbin(hmin)], tot

    def show(k, rho, hmin):
        out = "%s:%.2f:%+.2f |" % (k, rho, hmin)
        for nme in names:
            c, t = fa(nme, k, rho, hmin)
            out += " %8d (%.1e)" % (c, c / t if t else 0)
        out += " |"
        for s in snrs:
            a, n = kept(rows, k, rho, hmin, s)
            out += " %5.1f" % (100.0 * a / n if n else 0)
        return out

    hdr = "# rule          | false accepts, count (per decision): " + "  ".join(names) + " | right among locked, %, at SNR " + \
        " ".join("%g" % s for s in snrs)
    if len(sys.argv) > 2:
        print(hdr)
        for r in sys.argv[2:]:
            k, rho, hmin = r.split(":")[:3]
            print(show(k, float(rho), float(hmin)))
        return

    for k in ("c", "n"):
        print("\n# decoder %s: rho alone" % k)
        print(hdr)
        for i in range(20, 62, 2):
            print(show(k, R0 + RS * i, -1.0))
        for target in (1e-2, 1e-3, 1e-4):
            print("\n# decoder %s: every false-accept set at or under %.0e per decision; the 8 rules that keep most knocks "
                  "(all SNR points together)" % (k, target))
            print(hdr)
            best = []
            for i in range(10, NR):
                for j in range(0, NH, 1):
                    rho, hmin = R0 + RS * i, H0 + HS * j
                    ok = True
                    for nme in names:
                        c, t = fa(nme, k, rho, hmin)
                        if t and c / t > target:
                            ok = False
                            break
                    if not ok:
                        continue
                    a, n = kept(rows, k, rho, hmin)
                    best.append((a, -hmin, rho))
                    break  # the smallest hmin that passes at this rho keeps the most knocks
            best.sort(reverse=True)
            for a, mh, rho in best[:8]:
                print(show(k, rho, -mh))


if __name__ == "__main__":
    main()
