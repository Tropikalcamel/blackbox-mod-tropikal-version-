import sys,io,contextlib,struct,json
sys.path.insert(0,'.')
T=open('test_gen_tune.py',encoding='utf-8').read()
with contextlib.redirect_stdout(io.StringIO()): exec(compile(T[:T.index("# ---- every scale on every root")],'t','exec'))
G=g; XO=G['XOUT']; PP=XO+0x500; GP=0x24076300
PS7=BLOCK+((0x56800+0x44110+0x1800+0x2D4+7)&~7)+7*16; at=G['GEN_A']+4+36*7
SC,ROOT,LEN=23,2,16
def c_(sc,d,ds,t): return cents(sc,d,ds,t)
def bars(orn,seed,nb=4,evo=0):
    k=G['knobs'](clap=350,tak=(560,350,0,900,seed),dum=(420,150,0,200,seed^0x77),dyn=60)
    G['put'](0,1,2,k); e.uc.mem_write(at+31,bytes([SC,(ROOT+3)%12]))
    e.uc.mem_write(PS7,bytes([1,60,evo,55,0,orn,0,50,0,2<<2,0,0,0,0,0,0])); out=[]
    e.call("gen_home_tonic",SC,ROOT); ton=s32(e.uc.reg_read(UC_ARM_REG_R0))
    for bar in range(nb):
        e.uc.mem_write(GP,G['pack_params'](k,8,LEN)); e.call('gen_eval',GP,bar,XO)
        for i,v in enumerate((bar,XO,PP,0)): e.w32(G['STACK']+4*i,v)
        e.call('gen_pitch_run',BLOCK,7,at,GP,count=20_000_000)
        b=bytes(e.uc.mem_read(PP,0x480)); o=bytes(e.uc.mem_read(XO,0x402)); s8=lambda a:struct.unpack('64b',b[a:a+64])
        lane=lambda base:[o[base+i*64:base+i*64+64] for i in range(6)]
        D,K=lane(0),lane(0x180); tak,dum,clp,gd=s8(0),s8(64),s8(128),s8(192); tfl=b[832:896]
        for st in range(LEN):
            oc=1200 if tfl[st]&4 else 0; ds=1 if tfl[st]&1 else 0; n=dict(st=bar*LEN+st)
            if D[1][st] and dum[st]!=-128: n['dum']=[c_(SC,dum[st],0,ton)-2400,70+D[0][st]*57//255,D[4][st]]
            if K[1][st] and tak[st]!=-128:
                n['tak']=[c_(SC,tak[st],ds,ton)+oc,70+K[0][st]*57//255,K[4][st]]; n['up']=c_(SC,tak[st]+1,ds,ton)+oc
                n['trill']=bool(tfl[st]&2); n['rat']=K[5][st]; n['gate']=K[3][st] or 1
            elif K[2][st]:
                n['ghost']=[c_(SC,gd[st],0,ton) if gd[st]!=-99 else None,K[2][st],K[4][st]]
            if o[0x300+st] and clp[st]!=-128: n['clap']=[c_(SC,clp[st],0,ton),100,o[0x340+st]]
            out.append(n)
    return out
if __name__=='__main__':
    best=None
    for seed in range(1,400):
        n=bars(100,seed*7919); gr=sum('ghost' in x and x['ghost'][0] is not None for x in n); gh=sum('ghost' in x for x in n); tr=sum(x.get('trill',0) for x in n); tk=sum('tak' in x for x in n)
        sc=min(gr,8)*2+min(tr,8)*2-abs(tk-24)
        if best is None or sc>best[0]: best=(sc,seed,gr,gh,tr,tk)
    print('best',best); s=best[1]*7919
    json.dump(dict(orn=bars(100,s),plain=bars(70,s)),open(sys.argv[1],'w'))
    n=bars(100,s); print('ratchets',[x.get('rat') for x in n if x.get('rat')],'trill gaps',[(x['st'],x['gate']) for x in n if x.get('trill')]); print([ (x['st'],x['ghost']) for x in n if 'ghost' in x][:8])
