import sys, glob, collections
cols="chan x type trial garbage raw hyp true npin nconf sconf spin mabs unsat iters hbp hosd acc right ms".split()
pk=collections.defaultdict(list)
for f in glob.glob(sys.argv[1]+"/*.txt"):
    for l in open(f):
        p=l.split()
        if len(p)!=20 or p[0] not in("awgn","ccir-poor"): continue
        d=dict(zip(cols,p))
        for k in ("garbage","hyp","true","unsat","hbp","hosd","acc","right"): d[k]=int(d[k])
        d["ms"]=float(d["ms"])
        if d["hyp"]<10: pk[(d["chan"],d["x"],d["type"],d["trial"])].append(d)
BP=0.2  # ms, a 25-iteration BP that did not converge (bp-hit attempts: median 0.13, max 0.23)
def osdms(r): return max(0.0,r["ms"]-BP)
def ok_bp(r): return r["hbp"] and r["right"]
def ok_osd(r): return r["hosd"] and r["right"]
def wrong(r): return r["acc"] and not r["right"]
def current(v):
    hy=sorted([r for r in v if r["hyp"]>=0],key=lambda r:r["hyp"])+[r for r in v if r["hyp"]==-1]
    t=0;osd=0
    for r in hy:
        t+=r["ms"]; osd+= not r["hbp"]
        if r["acc"]: return r["right"],wrong(r),t,osd
    return 0,0,t,osd
def ranked(v,pool_nothing,nosd,T=10**9,nothing_last=False):
    hy=sorted([r for r in v if r["hyp"]>=0],key=lambda r:r["hyp"])
    no=[r for r in v if r["hyp"]==-1]
    pool=hy+(no if pool_nothing else [])
    t=0
    for r in pool:              # phase 1: BP on all, in the set's order
        t+=BP if not r["hbp"] else r["ms"]
        if r["acc"] and r["hbp"]: return r["right"],wrong(r),t,0
    osd=0
    for r in sorted([r for r in pool if not r["hbp"]],key=lambda r:r["unsat"])[:nosd]:
        if r["unsat"]>T: break
        t+=osdms(r); osd+=1
        if r["acc"]: return r["right"],wrong(r),t,osd
    if nothing_last and not pool_nothing:
        for r in no:
            t+=r["ms"]; osd+=not r["hbp"]
            if r["acc"]: return r["right"],wrong(r),t,osd
    return 0,0,t,osd
def q(v,p): v=sorted(v); return v[min(len(v)-1,int(p*(len(v)-1)))]
pols=[("current: (BP+OSD) per hyp, then nothing-known",current)]
for nothing in (True,False):
    for n in (1,2,3):
        for T in (10**9,250,230,210):
            nm=f"BP all{' +nothing' if nothing else ''}, OSD on best {n}"+(f", unsat<={T}" if T<10**9 else "")
            pols.append((nm,lambda v,a=nothing,b=n,c=T:ranked(v,a,b,c)))
pols.append(("BP hyps, OSD best 1, then nothing-known BP+OSD",lambda v:ranked(v,False,1,nothing_last=True)))
print(f"{'policy':55s} rec  wrong  mean_ms p95_ms max_ms  osd_runs  maxosd")
for nm,f in pols:
    R=[f(v) for v in pk.values()]
    print(f"{nm:55s} {sum(r[0] for r in R):4d} {sum(r[1] for r in R):3d} {sum(r[2] for r in R)/len(R):8.2f} {q([r[2] for r in R],.95):6.2f} {max(r[2] for r in R):6.2f} {sum(r[3] for r in R):8d} {max(r[3] for r in R):5d}")
# per type, current vs best1
print()
for ty in sorted({k[2] for k in pk}):
    sub=[v for k,v in pk.items() if k[2]==ty]
    a=sum(current(v)[0] for v in sub); b=sum(ranked(v,True,1)[0] for v in sub); c=sum(ranked(v,True,2)[0] for v in sub)
    nh=collections.Counter(len([r for r in v if r["hyp"]>=0]) for v in sub)
    print(ty,len(sub),"cur",a,"best1",b,"best2",c,"hyps/packet",dict(nh))
print()
def cur_nonothing(v):
    return current([r for r in v if r["hyp"]>=0])
def second_if(v,T2):
    hy=sorted([r for r in v if r["hyp"]>=0],key=lambda r:r["hyp"]); t=0
    for r in hy:
        t+=BP if not r["hbp"] else r["ms"]
        if r["acc"] and r["hbp"]: return r["right"],wrong(r),t,0
    o=sorted([r for r in hy if not r["hbp"]],key=lambda r:r["unsat"]); osd=0
    for i,r in enumerate(o):
        if i>0 and r["unsat"]>T2: break
        t+=osdms(r); osd+=1
        if r["acc"]: return r["right"],wrong(r),t,osd
    return 0,0,t,osd
for nm,f in [("current without nothing-known",cur_nonothing)]+[(f"BP hyps, OSD best, 2nd only if unsat<={T}",lambda v,T=T:second_if(v,T)) for T in (180,200,210,220,230,240)]:
    R=[f(v) for v in pk.values()]
    print(f"{nm:55s} {sum(r[0] for r in R):4d} {sum(r[1] for r in R):3d} {sum(r[2] for r in R)/len(R):8.2f} {q([r[2] for r in R],.95):6.2f} {max(r[2] for r in R):6.2f} {sum(r[3] for r in R):8d} {max(r[3] for r in R):5d}")
# the 4 only-by-nothing packets and the 2nd-OSD rescues
for k,v in pk.items():
    a=current(v)[0]; b=ranked(v,False,2)[0]
    if a!=b: print("lost by best2-hyps:",k,[(r["hyp"],r["unsat"],r["hbp"],r["hosd"],r["right"]) for r in v])
