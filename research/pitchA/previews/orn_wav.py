import json,sys,numpy as np
from scipy.signal import lfilter
from scipy.io import wavfile
SR=48000; N=json.load(open(sys.argv[1]))['plain']; OUT=sys.argv[2]; BPM=104; ST=60/BPM/4; rng0=7
H=[(n**-1.15)*(0.8 if n%2==0 else 1) for n in range(1,24)]
def pluck(buf,t,c,vel,dur,gain,rng):
    f=261.6256*2**(c/1200); v=max(.05,vel/127)*.55; n=int((dur+.02)*SR); i=int(t*SR); tt=np.arange(n)/SR
    x=np.zeros(n)
    for det in (1,1.0035):
        for k,a in enumerate(H,1):
            if f*k<SR/2.2: x+=a*np.sin(2*np.pi*f*det*k*tt)
    x*=.35; hi=min(9000,f*(5+vel/127*12)); lo=max(400,f*2.2); T=dur*.6
    fc=hi*(lo/hi)**np.minimum(tt/T,1); y=np.zeros(n); B=64; z1=np.zeros(2)
    for s in range(0,n,B):                              # RBJ low-pass, Q .7, moving
        w=2*np.pi*fc[s]/SR; al=np.sin(w)/1.4; cw=np.cos(w); b=np.array([(1-cw)/2,1-cw,(1-cw)/2])/(1+al); a=np.array([1,-2*cw/(1+al),(1-al)/(1+al)])
        y[s:s+B],z1=lfilter(b,a,x[s:s+B],zi=z1)
    e=np.interp(tt,[0,.003,.06,max(dur,.061)],np.log([1e-4,v,v*.35,5e-4])); y*=np.exp(e)
    m=441; nz=rng.uniform(-1,1,m)*(1-np.arange(m)/m); w=2*np.pi*min(6000,f*6)/SR; al=np.sin(w)/2.4
    nz=lfilter([al/(1+al),0,-al/(1+al)],[1,-2*np.cos(w)/(1+al),(1-al)/(1+al)],nz); y[:min(m,n)]+=nz[:n]*v*.5
    j=min(len(buf),i+n); buf[i:j]+=y[:j-i]*gain
def nxt(i):
    for j in range(i+1,len(N)):
        if 'tak' in N[j]: return j
    return None
def render(name,grace,trill):
    buf=np.zeros(int((len(N)*ST+1.5)*SR)); rng=np.random.default_rng(rng0); cnt=dict(g=0,t=0); roll=np.random.default_rng(3)
    for i,n in enumerate(N):
        t=.05+i*ST; p=roll.uniform(0,100,4)
        if 'dum' in n and p[0]<n['dum'][2]: pluck(buf,t,n['dum'][0],n['dum'][1],.9,.9,rng)
        if 'clap' in n and p[2]<n['clap'][2]: pluck(buf,t,n['clap'][0],n['clap'][1]*.8,.5,.45,rng)
        if 'tak' in n and p[1]<n['tak'][2]:
            c,v,_=n['tak']; j=nxt(i); gap=(j-i if j else 4)*ST; lt=trill=='long' and n['trill'] and gap>2.5*ST
            pluck(buf,t,c,v,.16 if lt else .55,.8,rng)
            if trill and n['trill']:
                cnt['t']+=1
                if lt:
                    k=int(gap/(ST/2))-1
                    for r in range(1,k): pluck(buf,t+r*ST/2,n['up'] if r&1 else c,v*(.75-.3*r/k),.16 if r<k-1 else .4,.8,rng)
                else:
                    for r in (1,2,3): pluck(buf,t+ST*.55*r/3,n['up'] if r&1 else c,v*.55,.55,.8,rng)
        if 'ghost' in n and p[3]<n['ghost'][2]:
            c,v,_=n['ghost']; j=nxt(i)
            if not grace: pluck(buf,t,-2200,v,.3,.8,rng)
            else:
                cnt['g']+=1
                if c is None: c=N[j]['tak'][0] if j else 0
                pluck(buf,t,c,v*.9,.15,.8,rng)
    return name,buf,cnt
R=[render('1-as-now',0,None),render('2-graces',1,None),render('3-graces-quick-trill',1,'quick'),render('4-graces-long-trill',1,'long')]
pk=max(abs(b).max() for _,b,_ in R)
for nm,b,c in R:
    wavfile.write(f"{OUT}/orn-{nm}.wav",SR,np.int16(np.tanh(b/pk*1.1)/np.tanh(1.1)*.89*32767)); print(nm,c,'%.1f s rms %.1f dB'%(len(b)/SR,20*np.log10(np.sqrt(np.mean((b/pk)**2)))))
