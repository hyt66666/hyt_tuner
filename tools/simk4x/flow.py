# compact listing of the code around all lookups
from ann import *
import re
TT={}
for m in P: TT.setdefault(m['addr']+m['off'],(m['siemens'] or m['name'],m['title']))
def short(v):
    s=var(v); h,_,r=s.partition('='); 
    if '<-' in s: h,_,r=s.partition('<-'); r='<'+r.split('__')[0].split(',')[0]
    r=r.split('|')[0].split('/')[0]
    return '%s'%h if r in('?','') else '%s{%s}'%(h,r[:26])
AXR={'AXY16','AXY8','AXX8','AXX16','AXX8b','NAXY8','NAXY16'}
LK={'MAP8','CURVE16','CURVE8','MAP16','NCURVE16','NMAP16','NMAP8','NCURVE8'}
def cal(a):
    if a in TT: return '%X %s《%s》'%(a,TT[a][0].split('__')[0],TT[a][1])
    n=calname(a).split(':')[1].split('|')[0]
    v=R18[a]; w=v|R18[a+1]<<8
    return '%X %s=%d/%d'%(a,n,v,w)
def flow(s,e):
    q=CODEAT[s]; out=[]; r12=r13=None; pend=[]; axes=[]
    while PG[q][0]<e:
        i,op,a,w,t=PG[q]; q+=1; lg=dis.L(op)
        if op==0xe6 and a==0xfc: r12=w; pend=[i]; continue
        if op in(0xf2,0xc2,0xf3) and a in(0xfd,0xfa) and w>=0xc000 and pend: r13=short(w); continue
        if op==0xda:
            n=ROUT.get((a&7)<<16|w,'').replace('*** ','')
            if n in AXR: axes.append(r13 or 'reg'); r13=None; pend=[]; continue
            if n in LK: out.append('%05x   >>> %s  [%s] %s'%(i,cal(fo2(r12)) if r12 is not None and fo2(r12)>0 else '?', ' , '.join(axes),n)); axes=[]; pend=[]; continue
            if pend: out.append('        arg R12=%s R13=%s'%(('%x'%r12 if fo2(r12)<0 else cal(fo2(r12))),r13)); pend=[]
            out.append('%05x CALL %02x:%04x'%(i,a,w)); r13=None; continue
        if pend and op not in(0xf0,0xf1,0xc0): out.append('        R12=%x R13=%s'%(r12,r13)); pend=[]
        x=dis.d(i)
        if lg and op not in(0xca,0xea,0xfa,0x8a,0x9a):
            if w>=0xc000 and '[' in x: x=re.sub(r'\[[0-9a-f]{4}\]','['+short(w)+']',x)
            elif fo2(w)>0 and '[' in x and '[R' not in x and (R18[i] not in(0xf6,0xf7)): x=re.sub(r'\[[0-9a-f]{4}\]','['+cal(fo2(w))+']',x)
        x=x.replace('sfr8e','0').replace('sfr8f','FFFF')
        out.append('%05x %s'%(i,x))
    return out
if __name__=='__main__':
    B,F=9,14
    R=sorted({(r,a) for a in C18 for r in refs(a)})
    iv=[]
    for r,a in R:
        q=CODEAT[r]; s,e=max(0,q-B),min(len(PG)-1,q+F)
        if iv and s<=iv[-1][1]+2: iv[-1][1]=max(iv[-1][1],e)
        else: iv.append([s,e])
    L=[]
    for s,e in iv: L+=['=== %05x'%PG[s][0]]+flow(PG[s][0],PG[e][0])
    open('flow.txt','w').write('\n'.join(L)); print(len(R),len(iv),len(L),sum(map(len,L)))
    done={a for r,a in R}; print('no refs',['%X'%a for a in C18 if a not in done])
