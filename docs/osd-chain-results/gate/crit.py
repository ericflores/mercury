import sys, glob, collections, statistics as S
cols="chan x type trial garbage raw hyp true npin nconf sconf spin mabs unsat iters hbp hosd acc right ms".split()
rows=[]
for f in glob.glob(sys.argv[1]+"/*.txt"):
    for l in open(f):
        p=l.split()
        if len(p)!=20 or p[0] not in("awgn","ccir-poor"): continue
        d=dict(zip(cols,p))
        for k in cols[3:19]: d[k]=int(d[k]) if k not in("sconf","spin","mabs") else float(d[k])
        d["ms"]=float(d["ms"]); rows.append(d)
pk=collections.defaultdict(list)
for r in rows: pk[(r["chan"],r["x"],r["type"],r["trial"])].append(r)
print("attempts",len(rows),"failed packets",len(pk))
def q(v,ps=(0,.05,.25,.5,.75,.95,1)):
    v=sorted(v); return [v[min(len(v)-1,int(p*(len(v)-1)))] for p in ps] if v else []
# classes of attempts
cls=collections.defaultdict(list)
for r in rows:
    real = r["hyp"]<10
    if r["garbage"]: c="garbage"
    elif r["hyp"]==-1: c="nothing"
    elif r["hyp"]>=10: c="wrongctl"
    elif r["true"]: c="true"
    else: c="wrong"
    r["cls"]=c; cls[c].append(r)
print("\nbp_unsat quantiles (0,5,25,50,75,95,100%) by class, BP-failed attempts only, and OSD outcome")
for c,v in cls.items():
    bf=[r for r in v if not r["hbp"]]
    ok=[r["unsat"] for r in bf if r["hosd"] and r["right"]]
    no=[r["unsat"] for r in bf if not(r["hosd"] and r["right"])]
    wa=sum(1 for r in v if r["acc"] and not r["right"])
    print(f"{c:9s} n={len(v):6d} bp-ok={sum(r['hbp'] and r['right'] for r in v):5d} osd-ok={len(ok):5d} q={q(ok)} | osd-fail n={len(no)} q={q(no)} wrong-acc={wa}")
print("\nnconf/npin by true/wrong hypotheses (real set) and controls")
for c in("true","wrong","wrongctl"):
    v=cls[c]; fr=[r["nconf"]/max(1,r["npin"]) for r in v]
    print(c, "n",len(v),"nconf q",q([r["nconf"] for r in v]),"frac q",[round(x,3) for x in q(fr)])
# thresholds on unsat for OSD
print("\nskip OSD when bp_unsat > T: recoveries lost (right OSD hits) / OSD calls saved / ms saved, over all attempts")
osd=[r for r in rows if not r["hbp"]]
tot_ms=sum(r["ms"] for r in rows)
for T in (40,60,80,100,120,140,160,180,200,250):
    lost=sum(1 for r in osd if r["unsat"]>T and r["hosd"] and r["right"])
    lostpk=len({(r["chan"],r["x"],r["type"],r["trial"]) for r in osd if r["unsat"]>T and r["hosd"] and r["right"]} - {k for k,v in pk.items() if any(( (r2["hbp"] or r2["hosd"]) and r2["right"] and r2["unsat"]<=T) or (r2["hbp"] and r2["right"]) for r2 in v if r2["hyp"]<10)})
    sv=[r for r in osd if r["unsat"]>T]
    print(f"T={T:4d} lost-attempts={lost:4d} lost-packets={lostpk:4d} skipped={len(sv):6d}/{len(osd)} ms-saved~{sum(r['ms'] for r in sv):.0f}/{tot_ms:.0f}")
# packet level: real chain = hyps (set) then nothing
print("\npacket-level, real hypotheses + nothing-known (as the chain runs):")
n_rec=n_only_nothing=n_garb=0; rank=collections.Counter()
for k,v in pk.items():
    real=[r for r in v if r["hyp"]<10]
    hy=[r for r in real if r["hyp"]>=0]; no=[r for r in real if r["hyp"]==-1]
    rec_h=any((r["hbp"] or r["hosd"]) and r["right"] for r in hy)
    rec_n=any((r["hbp"] or r["hosd"]) and r["right"] for r in no)
    if v[0]["garbage"]: n_garb+=1
    if rec_h or rec_n: n_rec+=1
    if rec_n and not rec_h: n_only_nothing+=1
    bf=[r for r in hy if not r["hbp"]]
    good=[r for r in bf if r["hosd"] and r["right"]]
    if good and len(bf)>1:
        o=sorted(bf,key=lambda r:r["unsat"]); rank[o.index(good[0])]+=1
print("packets",len(pk),"garbage",n_garb,"recovered",n_rec,"only by nothing-known",n_only_nothing)
print("rank of the OSD-recovered hypothesis by bp_unsat among BP-failed hyps (0=lowest):",dict(rank))
print("\nms per attempt by stage: bp-hit",q([r["ms"] for r in rows if r["hbp"]]),"osd (bp failed)",q([r["ms"] for r in osd]))
