import re,sys,glob
def parse(text):
    rows={}
    for blk in re.split(r'(?m)^chain chan ',text)[1:]:
        m=re.match(r'(\S+) x (\S+) type (\S+)',blk); k=m.groups()
        g=lambda pat: re.search(pat,blk)
        d={}
        d['full']=int(g(r'full (\d+) \(')[1]); d['kb']=int(g(r'delivered bursts.*?kb (\d+)')[1])
        d['wrong']=g(r'wrong frames accepted: kb (\d+)  kb\+chain (\d+)  osd0 (\d+)').groups()
        d['osd']=int(g(r'(\d+) OSD runs')[1]); d['crc']=g(r'CRC checks: .*?full (\d+)')[1]
        m2=g(r'full chain min (\S+) median (\S+) p95 (\S+) max (\S+)'); d['cpu']=tuple(map(float,m2.groups()))
        d['mean']=float(g(r'CPU ms per failed packet \(all \d+\): .*?full (\S+)')[1])
        rows[k]=d
    return rows
a={};[a.update(parse(open(f).read())) for f in (glob.glob(sys.argv[1]+'/*.txt')+glob.glob(sys.argv[1]+'/*.out'))]
b={};[b.update(parse(open(f).read())) for f in glob.glob(sys.argv[2]+'/*.out')]
T=[0]*8
print(f"{'row':28s} full off/on  OSD runs off/on  CRC off/on  mean ms off/on  p95 off/on  max off/on  wrong(on)")
for k in sorted(b):
    if k not in a: continue
    x,y=a[k],b[k]
    print(f"{' '.join(k):28s} {x['full']:4d}/{y['full']:4d}  {x['osd']:5d}/{y['osd']:5d}  {x['crc']:>5}/{y['crc']:>5}  {x['mean']:5.2f}/{y['mean']:5.2f}  {x['cpu'][2]:5.2f}/{y['cpu'][2]:5.2f}  {x['cpu'][3]:5.2f}/{y['cpu'][3]:5.2f}  {y['wrong']}")
    T[0]+=x['full'];T[1]+=y['full'];T[2]+=x['osd'];T[3]+=y['osd'];T[4]+=int(x['crc']);T[5]+=int(y['crc'])
print("totals full",T[0],T[1]," OSD runs",T[2],T[3]," CRC",T[4],T[5])
