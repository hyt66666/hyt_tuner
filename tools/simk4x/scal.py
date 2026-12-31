from ev import *
import re
def lin(eq):
    if not eq: return None
    try:
        f=lambda x: eval(re.sub(r'\bX\b','(%r)'%x,eq.upper().replace('^','**')),{'__builtins__':{}},{})
        b=f(0.0); a=f(1.0)-b
        return (a,b) if abs(f(1000.0)-(1000*a+b))<1e-3*max(1,abs(f(1000.0))) else 'nonlin'
    except Exception as e: return 'err'
def sgn(z): return bool(z.get('flags',0)&1)
def val(l,raw): return l[0]*raw+l[1]
def near(p,q,size,signed):
    if not isinstance(p,tuple) or not isinstance(q,tuple): return None
    lo,hi=(-128,127) if size==1 else (-32768,32767)
    if not signed: lo,hi=0,255 if size==1 else 65535
    rng=abs(val(q,hi)-val(q,lo)) or 1
    return max(abs(val(p,x)-val(q,x)) for x in(lo,hi))/rng
def lines():
    for a in sorted(set(C18)|set(N18)):
        n=N18.get(a); e=ev(a); src=[]
        for k,T in(('48',T48),('48via19',T48),('66',T66),('66via48',T66),('66via19',T66),('22',T22),('19',T19)):
            b=a if k=='22' and False else (e[k][0] if k in e else None)
            if k=='22': m=mut(D22,a); b=m[0] if m else None
            if k=='19': b=e.get('19',(None,))[0]
            if b in T: src.append((k[:2],T[b]['title'],lin(T[b]['z']['eq']),T[b]['z'].get('units',''),sgn(T[b]['z']),T[b]['z'].get('bits')))
        yield a,n,src
if __name__=='__main__':
    st=collections.Counter()
    for a,n,src in lines():
        if not n: continue
        c=n['cell']; me=(c['a'],c['b']) if c['has'] else (1,0)
        good=[];bad=[]
        for k,t,l,u,s,bits in src:
            d=near(l,me,n['size'],n['signed'])
            (good if d is not None and d<0.006 and s==n['signed'] else bad).append((k,t[:40],l if not isinstance(l,tuple) else tuple(float('%.6g'%v) for v in l),u,'s' if s else ''))
        k='ok' if good and not bad else 'mix' if good else 'bad' if bad else 'nosrc'
        st[k]+=1
        if k!='ok': print(k,'%x'%a,(n['siemens'] or n['name'])[:44],'| ours %.6g %+.6g %s%s sz%d'%(me[0],me[1],c['unit'],' signed' if n['signed'] else '',n['size']),'|',good,'|',sorted(set(bad),key=str))
    print(st)
