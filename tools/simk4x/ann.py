import sys
sys.argv_=sys.argv
from rest import *
from align import decode
_a=sys.argv; sys.argv=['x','0','0']; sys.path.insert(0,'.'); import dis; sys.argv=_a
# constants of the ca652048 XDF
import load
def consts(path):
    r={}
    for t in ET.parse(path).getroot().iter('XDFCONSTANT'):
        e=t.find('EMBEDDEDDATA') 
        if e is None: 
            for ax in t: 
                if ax.find('EMBEDDEDDATA') is not None: e=ax.find('EMBEDDEDDATA')
        if e is not None and e.get('mmedaddress'): r[int(e.get('mmedaddress'),16)]=(t.findtext('title'),t.find('.//MATH').get('equation') if t.find('.//MATH') is not None else '')
    return r
K48=consts(load.D+'/xdf/ca652048.xdf'); K66=consts(load.D+'/xdf/ca660066.xdf')
import functools
@functools.lru_cache(None)
def calname(a):
    e=ev(a); o=[]
    for k,T,K in(('48',T48,K48),('48via19',T48,K48),('66',T66,K66),('66via48',T66,K66),('66via19',T66,K66)):
        if k in e:
            v=T.get(e[k][0],{}).get('title') or K.get(e[k][0],('',))[0]
            if v and v not in o: o.append(v)
    n=N18.get(a)
    return ('%x:'%a)+'|'.join(o or ([n['name']+'(?)'] if n else ['?']))
# outputs of maps → names of variables
MR={}
def fo2(w): return w+0x8000 if 0x60<=w<0x4000 else (w+0x4000 if 0x8000<=w<0xc000 else -1)
def outs(P,rom,cm):
    o=collections.defaultdict(set)
    for q,(i,op,a,w,t) in enumerate(P):
        if op==0xe6 and a==0xfc and fo2(w) in cm:
            for r in P[q+1:q+14]:
                if r[1] in(0xf6,0xf7) and r[2] in(0xf4,0xf8,0xf9) and r[3]>=0xc000: o[r[3]].add(fo2(w)); break
                if r[1]==0xe6 and r[2]==0xfc: break
    return o
PG=decode(R18); OUT=outs(PG,R18,C18)
CODEAT={x[0]:q for q,x in enumerate(PG)}
FN=pickle.load(open('fn.pkl','rb')) if 0 else {}
def var(v):
    s=nm(v)
    if s.endswith('=?'):
        o=OUT.get(v)
        if o: s='%x<-%s'%(v,','.join(calname(x).split(':')[1][:34] for x in sorted(o)[:2]))
    return s
def show(s,e):
    i=s
    while i<e:
        op,a=R18[i],R18[i+1]; w=R18[i+2]|R18[i+3]<<8; lg=dis.L(op); txt=dis.d(i); c=''
        if lg and op not in(0xda,0xca,0xea,0xfa,0x8a,0x9a):
            if w>=0xc000 and op not in(0xe7,): c=var(w)
            elif fo2(w)>0 and op in(0xe6,0xf2,0xf3,0xc2,0xd2,0x42,0x43,0x62,0x02,0x03,0x22,0x23): c=calname(fo2(w))
        if op==0xda:
            c=ROUT.get((a&7)<<16|w,'')
        print('%05x %-30s %s'%(i,txt,('; '+c) if c else '')); i+=4 if lg else 2
# routine kinds: by fingerprints from the finder
ROUT={}
def fp(b,f,n):
    h=14695981039346656037; M=(1<<64)-1; i=f
    while i<f+n and i+1<len(b):
        op=b[i]; low=op&15; fl=low>=14
        for x in((low if fl else op),(0 if fl or op in(0x8a,0x9a,0xaa,0xba) else b[i+1])): h=((h^x)*1099511628211)&M
        i+=4 if dis.L(op) else 2
    return h if i==f+n else 0
K=[(72,0x6050928219B2A999,'AXY16'),(74,0x32D343A35DBB4D7B,'AXY8'),(82,0xEC3C6B65D9EE85B7,'AXX8'),(82,0x5CD641AC919937A4,'AXX16'),(186,0xAB16472774F2530F,'MAP8'),(50,0x0E6DEE2E7972D41A,'CURVE16'),(50,0xA20B1B510CA33C26,'CURVE8'),(182,0x2A5DC614ECE0AE9D,'MAP16'),(52,0x8057EFFAA8460713,'AXX8b'),(12,0xF9BD163B67654BB6,'NCURVE16'),(26,0x0E5FE42007D9B9AE,'NMAP16'),(44,0x4AEE1B23B6F513AD,'NAXY8'),(44,0x13BC585068D70A07,'NAXY16'),(24,0x0380BA177E6F96FF,'NMAP8'),(10,0xA8671C72AF35B9A1,'NCURVE8')]
for x in PG:
    if x[1]==0xda:
        t=(x[2]&7)<<16|x[3]
        if t not in ROUT and t%2==0:
            ROUT[t]=''
            for n,h,k in K:
                if fp(R18,t,n)==h: ROUT[t]='*** '+k
def refs(a): 
    w=a-0x8000 if a<0xc000 else a-0x4000
    return [x[0] for x in PG if x[1] in(0xe6,0xd6,0xf2,0xf3,0xc2,0xd2,0x06) and x[3]==w and (x[1]!=0xe6 or x[2]>=0xf0)]
def near(at,b,f):
    q=CODEAT[at]; return PG[max(0,q-b)][0],PG[min(len(PG)-1,q+f)][0]
if __name__=='__main__':
    for x in sys.argv[1:]:
        if '-' in x: s,e=x.split('-'); show(int(s,16),int(e,16)); print('----')
        else:
            a=int(x,16); print('#### map %05x refs'%a,[hex(r) for r in refs(a)])
            for r in refs(a)[:2]: show(*near(r,14,12)); print('--')
