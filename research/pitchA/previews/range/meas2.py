s=open('meas.py',encoding='utf-8').read(); exec(compile(s[:s.index("print('degrees")],'t','exec'))
def many(**q):
    H=[];W=[];N_=[]
    for sd in range(1,9):
        per=[]
        k=g["knobs"](clap=0,tak=(600,300,0,350,sd*7919),dum=(200,0,0,0,sd^0x77)); e.uc.mem_write(SL,bytes(1152))
        for bar in range(4):
            _x,po,_=engine(k,bytes([1,q['stab'],30,q['rng'],0,0,0,50,0,2<<2,0,0,0,0,0,0]),bar); per+=[x for x in struct.unpack("16b",po[:16]) if x!=-128]
        H.append(max(per));W.append(max(per)-min(per));N_.append(len(set(per)))
    return f"highest {S.mean(H):4.1f} width {S.mean(W):4.1f} notes {S.mean(N_):4.1f}"
for nm,r in (('now 50',50),('now 100',100),('arch 50',150),('arch 100',200),('octave 100',250)):
    for st in (20,60,95): print(nm,'stab',st,many(stab=st,rng=r))
