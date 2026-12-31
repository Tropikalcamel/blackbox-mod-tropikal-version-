# goat_tab.inc: J_m(j r) / norm for the 24 skin modes at r = 0 .. 1 in 1/64 steps (one step beyond each end), and the few numbers
# the emulator works out at its start (page v39: NORM, B259, hertzTime). Run from the repo's root: python3 gen_goat_tab.py
import math
M=[0,1,2,0,3,1,4,2,0,5,3,6,1,4,7,2,0,8,5,3,1,9,6,4]
J=[2.40483,3.83171,5.13562,5.52008,6.38016,7.01559,7.58834,8.41724,8.65373,8.77148,9.76102,9.93611,10.17347,11.06471,11.08637,11.61984,11.79153,12.22509,12.33860,13.01520,13.32369,13.35430,13.58929,14.37254]
def bes(m,x): return sum(math.cos(m*(t:=math.pi*(i+.5)/64)-x*math.sin(t)) for i in range(64))/64
def hz(a):
    n=a+1; return 2*sum(2*(u:=(i+.5)/400)/math.sqrt(1-(1-u*u)**n)/400 for i in range(400))
f=lambda x:(lambda s:s if '.' in s or 'e' in s else s+'.0')(f'{x:.8g}')+'f'
o=['/* made by gen_goat_tab.py: do not edit */','static const float g_mj[24] = {'+', '.join(map(f,J))+'};','static const uint8_t g_mm[24] = {'+', '.join(map(str,M))+'};','#define G_RSTEPS 64','static const float g_bes[24][67] = {    /* [k][i]: r = (i - 1) / 64, with the mode\'s norm */']
for m,j in zip(M,J):
    n=1/abs(bes(m+1,j))/(1+.5*m); r=[f(bes(m,j*(i-1)/64)*n) for i in range(67)]
    o.append('    {'+',\n     '.join(', '.join(r[a:a+8]) for a in range(0,67,8))+'},')
o.append('};'); o.append('#define G_NORM0 '+f(1/abs(bes(1,J[0]))))
B=[[10,100,100,-12],[49.9,100,43.2,-27.777],[91,100,56,-21.428],[30,100,68,17.647],[68,100,33,36.363]]
o.append('static const float g_b259[5][2] = {'+', '.join('{'+f(6*a/b)+', '+f(w*b*c/(a*c+b*c+a*b))+'}' for a,b,c,w in B)+'};')
o.append(f'#define G_HERTZ15 {f(hz(1.5))}\n#define G_HERTZ25 {f(hz(2.5))}')
open('src/goat_tab.inc','w',newline='\n').write('\n'.join(o)+'\n')
