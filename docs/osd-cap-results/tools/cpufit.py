#!/usr/bin/env python3
"""Least-squares split of the measured CPU time per schedule run into
fixed + per BP iteration + per OSD-2 run.  usage: cpufit.py FILE.tsv ..."""
import sys
import numpy as np
for p in sys.argv[1:]:
    X = []; y = []
    for ln in open(p):
        if ln[0] in '#k':
            continue
        f = ln.split('\t')
        X.append([1.0, float(f[8]), float(f[9])]); y.append(float(f[11]))
    X = np.array(X); y = np.array(y)
    c, *_ = np.linalg.lstsq(X, y, rcond=None)
    r = y - X @ c
    print(f"{p}: n {len(y)}  fixed {c[0]/1e3:.3f} ms  per BP iteration {c[1]/1e3:.4f} ms  per OSD-2 run {c[2]/1e3:.3f} ms  (rms residual {np.sqrt((r**2).mean())/1e3:.3f} ms)")
