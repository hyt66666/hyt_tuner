from ann import *
N={0x2a:'CMP',0x3a:'MOVN',0x4a:'MOV',0x5a:'OR',0x6a:'AND',0x7a:'XOR'}
for s in sys.argv[1:]:
    b,_,k=s.partition('.'); b=int(b,16); k=int(k); w=[]
    for (i,op,a,wd,tt) in PG:
        if op in N:
            zz=R18[i+2]; qz=R18[i+3]
            if zz==b and qz&15==k: w.append('%x %s<-%02x.%d'%(i,N[op],a,qz>>4))
            if a==b and qz>>4==k: w.append('%x %s->%02x.%d'%(i,N[op],zz,qz&15))
        if op in(0x0a,0x1a) and a==b:
            m=R18[i+2]if op==0x0a else R18[i+3]; d=R18[i+3]if op==0x0a else R18[i+2]
            kk=k if op==0x0a else k-8
            if 0<=kk<8 and m>>kk&1: w.append('%x FLD=%d'%(i,d>>kk&1))
    print(s,w)
