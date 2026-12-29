import json,sys,os
T=open('test_gen_orn.py',encoding='utf-8').read().replace('\r\n','\n'); exec(compile(T[:T.index("# ---- LENGTH ----")],'t','exec'))
import random
EVO=BLOCK+0x56800   # evo slots: repeat block tail
import re
rh=open('src/repeat.h',encoding='utf-8').read(); print(re.findall(r'#define REPEAT_OFFSET.*',rh))
m=re.search(r'#define REPEAT_OFFSET\s+(\(.*?\))\s*(/\*|$)',rh,re.M); RO=eval(m.group(1).replace('u',''))  if m else None
SL=BLOCK+RO+0x800-1152
def slot():
    for i in range(8):
        if e.r32(SL+144*i)==0x47450000|8: return SL+144*i+4
def ps(stab,rng,evo): return bytes([1,stab,evo,rng,0,0,0,50,0,2<<2,0,10<<4,0,0,0,0])
def perform(k,A,B,mode,nb=8):
    """A for 4 bars, then B; mode now / restart / gradual"""
    g["put"](0,1,2,k); e.uc.mem_write(g["GEN_A"]+4+36*7+31,bytes([RAST,ROOT_D])); g["reset"](); g["pattern"](steps=16); g["ratio"](1,1); e.uc.mem_write(SEQ+0x59,b"\1")
    e.uc.mem_write(SL,bytes(1152)); out=[]; cur={}; rnd=random.Random(5)
    for step in range(nb*16+1):
        bar=step//16
        if step<nb*16:
            if step%16==0:
                e.uc.mem_write(PS7,A if bar<4 else B); e.uc.mem_write(SEQ+0x320+0x38,struct.pack("<q",bar*16*UNIT)); s=slot()
                if s and bar>=4 and mode=='restart' and bar==4: e.uc.mem_write(s+136,b"\0")
                if s and mode=='gradual' and bar>0:
                    for a in range(128):
                        if rnd.random()<.34: e.uc.mem_write(s+a,b"\x80")
        for part in range(4):
            a,b=step*UNIT+part*60,step*UNIT+part*60+60
            if step<nb*16: g["tick"](a,b)
            e.w32(g["STACK"],0x55); e.w32(g["STACK"]+4,0); e.uc.mem_write(g["STACK"]+8,struct.pack("<q",b))
            e.call(e.sym["ratchet_tick"],STATE,SEQ,g["CLOCK"],0,count=4_000_000)
            n=e.r32(OFFS_N); tab=[struct.unpack("<BBHIq",bytes(e.uc.mem_read(OFFS+16*i,16))) for i in range(min(n,32))]; keep=[x for x in tab if x[4]>b]; out+=[(x[3],x[4]) for x in tab if x[4]<=b]
            for i,x in enumerate(keep): e.uc.mem_write(OFFS+16*i,struct.pack("<BBHIq",*x))
            e.w32(OFFS_N,len(keep))
    P=sorted((t,v,vel) for v,vel,t in g["played"]); E={}
    for v,t in out: E.setdefault(v,[]).append(t)
    r=[]
    for i,(t,v,vel) in enumerate(P):
        ag=next((q for q,w,_ in P[i+1:] if w==v),1<<60); en=min([q for q in E.get(v,[]) if q>t]+[ag,t+8*UNIT]); r.append((t/PERSEC,(en-t)/PERSEC,v,vel))
    return r
def stat(r):
    f=lambda a,b:[v for t,_d,v,vel in r if a<=t*PERSEC/(16*UNIT)<b and v>=50]
    d=lambda L:(len(set(L)),min(L),max(L),round(sum(abs(x-y) for x,y in zip(L,L[1:]))/max(1,len(L)-1),1)) if L else None
    return 'before',d(f(0,4)),'after',d(f(4,8))
best=None
for sd in range(1,40):
    k=g["knobs"](clap=0,tak=(520,300,0,350,sd*7919),dum=(200,0,0,0,sd^0x77)); r=perform(k,ps(100,60,30),ps(10,60,30),'gradual')
    s=stat(r); 
    if s[1] and s[3]:
        q=s[3][0]-s[1][0]+s[3][3]-s[1][3]
        if best is None or q>best[0]: best=(q,sd,s)
print('seed',best); k=g["knobs"](clap=0,tak=(520,300,0,350,best[1]*7919),dum=(200,0,0,0,best[1]^0x77)); D={}
for nm,A,B,mode in (('stab-1-now',ps(100,60,30),ps(10,60,30),'now'),('stab-2-new-melody-at-once',ps(100,60,30),ps(10,60,30),'restart'),('stab-3-follows-over-bars',ps(100,60,30),ps(10,60,30),'gradual'),
                    ('range-1-now',ps(30,20,30),ps(30,100,30),'now'),('range-2-follows-one-octave',ps(30,20,30),ps(30,100,30),'gradual'),('range-3-follows-two-octaves-up',ps(30,120,30),ps(30,200,30),'gradual')):
    D[nm]=perform(k,A,B,mode); print(nm,stat(D[nm]))
json.dump(D,open(sys.argv[1],'w'))
