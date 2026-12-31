import pickle,collections
from load import *
from align import ROM
def rd(p):
    return {t:v for t,v in pickle.load(open(p,'rb'))[1].items()}
CM={k:tsv(f) for k,f in(('018','018.tsv'),('022','022.tsv'),('048','048.tsv'),('019','019f.tsv'),('066','066.tsv'))}
import xml.etree.ElementTree as ET
_D=D
def xdf2(path):
    import load; load.D=''; r=load.xdf(path.lstrip('/') if False else path); load.D=_D; return r
import load
_save=load.D; load.D=''
X66=load.xdf(_save+'/xdf/ca660066.xdf'); XC=load.xdf(_save+'/xdf/ca654019 code-derived.xdf'); load.D=_save
T48={o['z']['addr']:o for o in X48}; T66={o['z']['addr']:o for o in X66}; TC={o['z']['addr']:o for o in XC}; T19={o['z']['addr']:o for o in X19}; T22={o['z']['addr']:o for o in X22}
def fo(w): return w+0x8000 if 0x60<=w<0x4000 else (w+0x4000 if 0x8000<=w<0xc000 else -1)
def direct(a,b,fwd=True):
    """018 addr -> Counter of addr in the other ROM"""
    m=rd(f'al-{a}-{b}.pkl'); r=collections.defaultdict(collections.Counter)
    for x,v in m.items():
        if isinstance(x,tuple) or fo(x)<0: continue
        for y,n in v.items():
            if fo(y)>0: r[fo(x)][fo(y)]+=n
    return r
def inv(r):
    o=collections.defaultdict(collections.Counter)
    for x,v in r.items():
        for y,n in v.items(): o[y][x]+=n
    return o
def best(r,a,maps=None):
    """mutual best"""
    if a not in r: return None
    c=r[a].most_common(2)
    if len(c)>1 and c[0][1]==c[1][1]: return None
    return c[0]
D48=direct('018','048'); D19=direct('018','019'); D66=direct('018','066'); D22=direct('018','022'); D1948=direct('019','048'); D4866=direct('048','066'); D1966=direct('019','066')
def mut(r,a):
    b=best(r,a)
    if not b: return None
    i=best(inv(r) if not hasattr(r,'inv') else r.inv,b[0])
    return b if i and i[0]==a else None
class R(dict): pass
def prep(r):
    q=R(r); q.inv=inv(r); return q
D48,D19,D66,D22,D1948,D4866,D1966=map(prep,(D48,D19,D66,D22,D1948,D4866,D1966))
def ev(a):
    e={}
    x=mut(D48,a); 
    if x: e['48']=x
    y=mut(D19,a)
    if y:
        e['19']=y; z=mut(D1948,y[0])
        if z: e['48via19']=(z[0],min(y[1],z[1]))
        z=mut(D1966,y[0])
        if z: e['66via19']=(z[0],min(y[1],z[1]))
    x=mut(D66,a)
    if x: e['66']=x
    for k in('48','48via19'):
        if k in e:
            z=mut(D4866,e[k][0])
            if z: e.setdefault('66via48',(z[0],min(e[k][1],z[1])))
    return e
