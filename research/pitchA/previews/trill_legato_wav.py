import json,sys,numpy as np
from scipy.io import wavfile
SR=48000; O=json.load(open(sys.argv[1]))['plain']; L=json.load(open(sys.argv[2])); OUT=sys.argv[3]; ST=60/96/4
P=[(1,1),(2,.55),(3,.32),(4,.2),(5,.12),(6,.08),(7,.05)]
def note(buf,t,c,vel,dur,gain=.8,frm=None,sl=0.):
    f=261.6256*2**(c/1200); v=(vel/127)**1.4; n=int((dur+.25)*SR); i=max(0,int(t*SR)); tt=np.arange(n)/SR
    cc=np.zeros(n)
    if frm is not None and sl>0: cc=(frm-c)*np.clip(1-tt/sl,0,1)
    ph=2*np.pi*np.cumsum(f*2**(cc/1200))/SR; x=np.zeros(n)
    for k,a in P:
        if f*k<15000: x+=a*(vel/127)**(.35*(k-1))*np.sin(ph*k*(1+.0004*k*k)**.5)*np.exp(-tt*(.9+.55*k)*(f/262)**.4)
    e=np.minimum(1,tt/(.004 if frm is None else .02)); r=np.where(tt>dur,np.exp(-(tt-dur)/.045),1); x*=e*r*v*gain
    j=min(len(buf),i+n); buf[i:j]+=x[:j-i]
def nxt(N,i):
    for j in range(i+1,len(N)):
        if 'tak' in N[j]: return j
ss=lambda x:(lambda y:y*y*(3-2*y))(min(1,max(0,x)))
def strokes(hold,vel,top,rng,rub=.793,swell=.685):
    B=rub*min(1,max(0,(hold-.1)/.7)); p1=.44+.1*rng.uniform(-1,1)*.5; p2=p1+.3+.06*rng.uniform(-1,1)*.5; t=0;k=0;up=False;ev=[]
    while k<60:
        u=t/hold; c=1-ss(u/p1) if u<p1 else .85*ss((u-p1-.06)/(p2-p1-.06)) if u<p2 else .85-.8*ss((u-p2)/(1-p2)*1.2)
        T=1/(top*2**(-2.2*B*c))
        if k and t>=hold-.5*T: break
        up=k>0 and not up; calm=1-np.sin(np.pi*min(1,u)**.6); sw=1-swell*.7*(calm+(c-calm)*B)
        ev.append((t+(T*(.07+.06*B)*rng.uniform(-1,1) if k else 0),T,vel*sw*(.78 if up else 1)*(1+.12*rng.uniform(-1,1)),k&1)); t+=T;k+=1
    return ev
def orn(top):
    N=O; buf=np.zeros(int((len(N)*ST+2)*SR)); rng=np.random.default_rng(11); q=l=0
    for i,n in enumerate(N):
        t=.05+i*ST
        if 'dum' in n: note(buf,t,n['dum'][0],n['dum'][1],.7,.75)
        if 'clap' in n: note(buf,t,n['clap'][0],70,.25,.45)
        if 'tak' in n:
            c,v,_=n['tak']; j=nxt(N,i); gap=((j-i) if j else 4)*ST
            if n['trill']:
                long=gap>=3*ST and (q>l or rng.uniform()<.5)
                if long: l+=1
                else: q+=1
                ev=strokes(gap*.94 if long else min(gap,1.6*ST),v,top,rng)
                if not long: ev=ev[:4]
                for m,(dt,T,vv,u) in enumerate(ev): note(buf,t+dt,n['up'] if u else c,min(120,max(25,vv)),(T*1.05 if m<len(ev)-1 else max(.12,gap-dt)))
            else: note(buf,t,c,v,gap*.95)
        if 'ghost' in n:
            c,v,_=n['ghost']; j=nxt(N,i); c=c if c is not None else (N[j]['tak'][0] if j else 0); note(buf,t+ST*.3,c,v,.13)
    return buf,(q,l)
def leg(x):
    N=L; buf=np.zeros(int((len(N)*ST+2)*SR)); prev=None; end=0
    for i,n in enumerate(N):
        t=.05+i*ST
        if 'dum' in n: note(buf,t,n['dum'][0],n['dum'][1],.6,.55)
        if 'tak' in n:
            c,v,_=n['tak']; j=nxt(N,i); gap=((j-i) if j else 6)*ST; g=min(n['gate']*ST,gap)
            d=g+(gap-g)*min(1,x/50); s=0.
            if x>50 and prev is not None and end>=t-.01: s=.03+.12*(x-50)/50
            note(buf,t,c,v,d+(.03 if x>50 else 0),.8,prev if s else None,s); prev=c; end=t+d
    return buf
R={'trill-A-fast':orn(10)[0],'trill-B-slow':orn(6.5)[0],'legato-0-as-now':leg(0),'legato-50-full-length':leg(50),'legato-100-sliding':leg(100)}
print('quick, long trills',orn(10)[1]); pk=max(np.abs(b).max() for b in R.values())
for k,b in R.items(): wavfile.write(f"{OUT}/{k}.wav",SR,np.int16(np.tanh(b/pk*1.2)/np.tanh(1.2)*.89*32767)); print(k,'%.1f s'%(len(b)/SR),'rms %.1f'%(20*np.log10(np.sqrt(np.mean((b/pk)**2)))))
