import io,contextlib,statistics as S
s=open('opt.py',encoding='utf-8').read()
with contextlib.redirect_stdout(io.StringIO()): exec(compile(s[:s.index("best=None")],'t','exec'))
e.uc.mem_write(SL,bytes(1152))
def tak(seed,stab,rng,evo=0,mode=0,phrase=2,bars=1):
    k=g["knobs"](clap=0,tak=(600,300,0,350,seed*7919),dum=(200,0,0,0,seed^0x77)); L=[]
    for bar in range(bars):
        p=bytes([1,stab,evo,rng,0,0,0,50,0,phrase<<2|mode<<4,0,0,0,0,0,0])
        if bar==0: e.uc.mem_write(SL,bytes(1152))
        xo,po,_=engine(k,p,bar); L=[x for x in struct.unpack("16b",po[:16]) if x!=-128]
    return L
def line(**q):
    A=[tak(sd,**q) for sd in range(1,41)]; A=[a for a in A if len(a)>=4]
    hi=[max(a) for a in A]; lo=[min(a) for a in A]; lp=[S.mean(abs(x-y) for x,y in zip(a,a[1:])) for a in A]; t=[sum(x%7 in(0,2,4) for x in a)/len(a) for a in A]
    return f"highest {S.mean(hi):4.1f} (top {max(hi)}) lowest {S.mean(lo):5.1f}  width {S.mean(h-l for h,l in zip(hi,lo)):4.1f}  notes {S.mean(len(set(a)) for a in A):3.1f}  leap {S.mean(lp):3.1f}  chord notes {100*S.mean(t):3.0f}%  reach oct {100*sum(h>=7 for h in hi)//len(hi)}%"
print('degrees: 7 = an octave up')
for r in (20,50,100): print('Range',r,'stab 60 mode1:',line(stab=60,rng=r))
for r in (50,100): print('Range',r,'stab 60 mode3 Leap:',line(stab=60,rng=r,mode=2))
print('Range 100 stab 60 evolve 30, 8 bars:',line(stab=60,rng=100,evo=30,bars=8))
print('two-octave limits, stab 60:',line(stab=60,rng=200))
for st in (0,20,40,60,80,100): print('Stab',st,'range 50:',line(stab=st,rng=50))
for st in (0,40,60,100): print('Stab',st,'range 50 evolve 30, bar 8:',line(stab=st,rng=50,evo=30,bars=8))
