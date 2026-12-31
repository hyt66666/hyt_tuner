# one line per lookup inside the function around a map: what is read, on which input, stored where
from ann import *
MAPR={k for k,v in ROUT.items() if v}
def lines(s,e):
    i=s; r=[]
    last={}
    while i<e:
        op,a=R18[i],R18[i+1]; w=R18[i+2]|R18[i+3]<<8
        if op==0xe6 and a==0xfc: last['12']=w
        i+=4 if dis.L(op) else 2
import sys
for x in sys.argv[1:]:
    b,f=14,14
    if ':' in x: x,n=x.split(':'); b,f=map(int,n.split(','))
    a=int(x,16); R=refs(a); c=C18[a]; n=N18.get(a)
    print('######## %05x %s %s  refs %s'%(a,n['name'] if n else '?',geo(c),[hex(r) for r in R]))
    for r in R[:1]: show(*near(r,b,f))
