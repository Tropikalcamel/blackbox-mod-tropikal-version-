import sys,json
src=open(sys.argv[2],encoding='utf-8').read(); exec(compile(src[:src.index("if __name__")],'d','exec'))
def bars2(seed,nb=4):
    global bars
    k=G['knobs'](clap=0,tak=(330,300,0,350,seed),dum=(260,0,0,0,seed^0x77),dyn=40)
    old=G['knobs']; G['knobs']=lambda **a:k
    try: return bars(0,seed,nb)
    finally: G['knobs']=old
best=None
for i in range(1,150):
    n=bars2(i*7919); T=[j for j,x in enumerate(n) if 'tak' in x]
    if len(T)<8: continue
    ps=len({n[j]['tak'][0] for j in T}); g=[(b-a,n[a]['gate']) for a,b in zip(T,T[1:])]; cut=sum(a>b for a,b in g)
    s=ps*3+cut-abs(len(T)-16)
    if best is None or s>best[0]: best=(s,i,g[:8],ps,len(T))
print(best); json.dump(bars2(best[1]*7919),open(sys.argv[1],'w'))
