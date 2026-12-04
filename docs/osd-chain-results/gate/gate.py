import sys, glob, collections
cols="chan x type trial garbage raw hyp true npin nconf sconf spin mabs unsat iters hbp hosd acc right ms".split()
pk=collections.defaultdict(list)
for f in glob.glob(sys.argv[1]+"/*.txt"):
    for l in open(f):
        p=l.split()
        if len(p)!=20 or p[0] not in("awgn","ccir-poor"): continue
        d=dict(zip(cols,p))
        for k in ("garbage","hyp","true","unsat","hbp","hosd","acc","right"): d[k]=int(d[k])
        d["ms"]=float(d["ms"]); pk[(d["chan"],d["x"],d["type"],d["trial"])].append(d)
BP=0.2
def q(v,p): v=sorted(v); return v[min(len(v)-1,int(p*(len(v)-1)))]
def chain(seq,T):
    t=0;o=0
    for r in seq:
        if r["hbp"]: t+=r["ms"]
        else:
            t+=BP
            if r["unsat"]>T: continue
            t+=r["ms"]-BP; o+=1
        if r["acc"]: return r["right"],r["acc"] and not r["right"],t,o
    return 0,0,t,o
print("failed packets",len(pk))
print("scenario       T    recovered wrong mean_ms p95 max osd_runs")
for name,sel in (("predicted",lambda r:0<=r["hyp"]<10),("unpredicted",lambda r:r["hyp"]>=10)):
  for T in [10**9]+[int(a) for a in sys.argv[2:]]:
    R=[]
    for v in pk.values():
        hs=sorted([r for r in v if sel(r)],key=lambda r:r["hyp"])
        if name=="unpredicted": hs=hs[:2]
        R.append(chain(hs+[r for r in v if r["hyp"]==-1],T))
    print(f"{name:12s} {('off' if T>10**8 else T):>5} {sum(r[0] for r in R):8d} {sum(r[1] for r in R):5d} {sum(r[2] for r in R)/len(R):7.2f} {q([r[2] for r in R],.95):5.2f} {max(r[2] for r in R):5.2f} {sum(r[3] for r in R):7d}")
