import re,sys,glob,os
R={}
for f in glob.glob(sys.argv[1]+'/L*.out'):
    t=open(f).read()
    m=re.search(r'^floor chan (\S+) x (\S+) type (\S+).*?meanSNR3k (\S+).*?stock (\d+) .*?known-bits (\d+) .*?wrong frames: stock (\d+), known-bits (\d+).*?failed (\d+) \(real (\d+)',t,re.M|re.S)
    if not m: continue
    L=os.path.basename(f)[1]
    R[(m[1],m[3],L)]=dict(snr=m[4],stock=int(m[5]),kb=int(m[6]),wst=int(m[7]),wkb=int(m[8]),failed=int(m[9]),real=int(m[10]))
tot=[0,0,0]
print("chan type SNR3k | stock | kb+loop (switch off) | + hyps through loop (on) | gain | wrong on")
for k in sorted({(a,b) for a,b,_ in R}):
    a=R.get(k+('0',)); b=R.get(k+('1',))
    if not a or not b: continue
    print(f"{k[0]:9s} {k[1]:10s} {a['snr']:>7} | {a['stock']:4d} | {a['kb']:4d} | {b['kb']:4d} | {b['kb']-a['kb']:+3d} | {b['wkb']} (stock runs identical: {a['stock']==b['stock']})")
    tot[0]+=a['kb'];tot[1]+=b['kb'];tot[2]+=b['wkb']
print("total",tot)
