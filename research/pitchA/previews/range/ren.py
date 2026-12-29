import sys,json
s=open('opt.py',encoding='utf-8').read(); exec(compile(s[:s.index("best=None")],'t','exec'))
def K_(sd): return g["knobs"](clap=0,tak=(560,300,0,350,sd*7919),dum=(200,0,0,0,sd^0x77))
best=None
for sd in range(1,16):
    r=perform(K_(sd),ps(60,200,30),ps(60,200,30),'now',4); v=[x[2] for x in r if x[2]>=50]
    q=len(set(v))+(max(v)-min(v))/4-abs(len(v)-26)/6
    if best is None or q>best[0]: best=(q,sd)
sd=best[1]; print('seed',sd); D={}
for nm,st,rg in (('range-1-now',60,100),('range-2-slow-arch',60,200),('range-3-octave-jumps',60,250),('range-2-slow-arch-stability-20',20,200),('range-2-slow-arch-stability-95',95,200)):
    D[nm]=perform(K_(sd),ps(st,rg,30),ps(st,rg,30),'now',8); v=[x[2] for x in D[nm] if x[2]>=50]; print(nm,'keys',min(v),'..',max(v),len(set(v)),'different,',len(v),'notes')
json.dump(D,open(sys.argv[1],'w'))
