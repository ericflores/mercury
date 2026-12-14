#!/usr/bin/env python3
"""fknock_points: the 50 / 90 / 99 % points of utils/fknock_bench's awgn tables.

    fknock_points.py N FILE [FILE ...]

N is the number of knocks a point (the tables print counts).  For every
carrier offset in a file, and for the lock column and each rule's "right"
column, the SNR at which the share crosses 50, 90 and 99 % (linear between
the two points either side; "<lo" or ">hi" when the sweep does not reach it),
and the compact table of percentages with Wilson 95 % intervals.
"""
import math
import sys


def wilson(k, n):
    if n == 0:
        return 0.0, 1.0
    z = 1.96
    p = k / n
    d = 1 + z * z / n
    c = p + z * z / (2 * n)
    h = z * math.sqrt(p * (1 - p) / n + z * z / (4 * n * n))
    return max(0.0, (c - h) / d), min(1.0, (c + h) / d)


def cross(snr, p, level):
    """First SNR from which the curve stays at or above level."""
    last_below = None
    for i, v in enumerate(p):
        if v < level:
            last_below = i
    if last_below is None:
        return "<%g" % snr[0]
    if last_below == len(p) - 1:
        return ">%g" % snr[-1]
    i = last_below
    x = snr[i] + (level - p[i]) / (p[i + 1] - p[i]) * (snr[i + 1] - snr[i])
    return "%.1f" % x


def main():
    n = int(sys.argv[1])
    for path in sys.argv[2:]:
        rules = []
        data = {}
        wrong = {}
        for line in open(path):
            if line.startswith("# rules:"):
                rules = [t for t in line.split() if ":" in t and not t.startswith("rules")]
                continue
            if line.startswith("#") or not line.strip():
                continue
            left = line.split("|")
            head = left[0].split()
            snr, foff, lock, bc, bn = float(head[0]), float(head[1]), int(head[2]), int(head[3]), int(head[4])
            cols = [lock, bc, bn]
            w = []
            for seg in left[1:1 + len(rules)]:
                a = seg.split()
                cols.append(int(a[0]))
                w.append((int(a[1]), int(a[2])))
            data.setdefault(foff, []).append((snr, cols))
            wrong.setdefault(foff, []).append(w)
        names = ["lock", "best_c", "best_n"] + ["right " + r for r in rules]
        print("## %s (%d knocks a point)" % (path.split("/")[-1], n))
        for foff in data:
            rows = sorted(data[foff])
            snr = [r[0] for r in rows]
            print("offset %+g Hz: SNR (dB) of the 50 / 90 / 99 %% points" % foff)
            for ci, nm in enumerate(names):
                if nm in ("best_c", "best_n"):
                    continue
                p = [r[1][ci] / n for r in rows]
                print("  %-30s %6s %6s %6s" % (nm, cross(snr, p, 0.5), cross(snr, p, 0.9), cross(snr, p, 0.99)))
            wp = sum(x[0] for w in wrong[foff] for x in w[:1]) if rules else 0
            tot_w = [[sum(w[i][0] for w in wrong[foff]), sum(w[i][1] for w in wrong[foff])] for i in range(len(rules))]
            for i, r in enumerate(rules):
                print("  wrong accepted under %s: payload %d, kind %d, of %d knocks" % (r, tot_w[i][0], tot_w[i][1], n * len(rows)))
            _ = wp
        # the compact table at the first offset
        foff = list(data)[0]
        rows = sorted(data[foff])
        print("offset %+g Hz, per SNR: lock %% [95 %%]; then per rule right %% of knocks sent, and right %% of locked" % foff)
        for snr, cols in rows:
            lo, hi = wilson(cols[0], n)
            out = "  %+5.1f  lock %5.1f [%4.1f-%5.1f]" % (snr, 100 * cols[0] / n, 100 * lo, 100 * hi)
            for ci in range(3, len(cols)):
                lo, hi = wilson(cols[ci], n)
                out += " | %5.1f [%4.1f-%5.1f] (%5.1f)" % (100 * cols[ci] / n, 100 * lo, 100 * hi,
                                                         100 * cols[ci] / cols[0] if cols[0] else 0)
            print(out)
        print()


if __name__ == "__main__":
    main()
