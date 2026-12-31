import sys,struct,pickle,difflib,collections
from load import *
A48=open(D+'/rom/ca652048.bin','rb').read()
A19=open(D+'/rom/ca654019-完整.bin','rb').read()
A66=open(D+'/rom/ca660066.bin','rb').read()
ROM={'018':R18,'022':R22,'048':A48,'019':A19,'066':A66}
def L(op): l=op&15; return (2<=l<=7) or l==10
def decode(b):
    out=[]
    for s,e in((0,0x8000),(0x10000,len(b))):
        while e>s and b[e-1]==255: e-=1
        i=s
        while i+4<=e:
            op,a=b[i],b[i+1]; lg=L(op); w=b[i+2]|b[i+3]<<8 if lg else 0
            low=op&15
            if low>=14: t=(low,)                       # BCLR/BSET
            elif low==13: t=(op,)                      # JMPR
            elif op in(0x8a,0x9a,0xaa,0xba): t=(op,b[i+3]>>4 if 0 else 0)
            elif op==0xda: t=(op,)
            elif op==0xbb: t=(op,)
            elif op in(0x0a,0x1a,0x4a,0x2a,0x3a,0x5a,0x6a,0x7a): t=(op,)
            elif lg: t=(op,a)
            else: t=(op,a)
            out.append((i,op,a,w,t)); i+=4 if lg else 2
    return out
def runs(P,Q,k=6):
    ids={}
    p=[ids.setdefault(x[4],len(ids)) for x in P]; q=[ids.setdefault(x[4],len(ids)) for x in Q]
    def uniq(s):
        c={}
        for i in range(len(s)-k+1):
            g=tuple(s[i:i+k]); c[g]=-1 if g in c else i
        return c
    pairs={}
    for K in (24,14,9,k):
        k=K; u,v=uniq(p),uniq(q)
        for g,i in u.items():
            j=v.get(g,-1)
            if i<0 or j<0 or i in pairs: continue
            a,b=i,j
            while a>0 and b>0 and p[a-1]==q[b-1]: a-=1;b-=1
            c,d=i,j
            while c<len(p) and d<len(q) and p[c]==q[d]:c+=1;d+=1
            for t in range(c-a):
                pairs.setdefault(a+t,(b+t,c-a))
    # one to one: longest run wins
    back={}
    for i,(j,l) in pairs.items():
        if j not in back or pairs[back[j]][1]<l: back[j]=i
    m={i:j for j,i in back.items()}
    # fill small gaps between runs
    ks=sorted(m); add={}
    for x,y in zip(ks,ks[1:]):
        gi,gj=y-x-1,m[y]-m[x]-1
        if (gi>0 or gj>0) and 0<=gj<=120 and gi<=120 and gi and gj:
            for a,b,n in difflib.SequenceMatcher(None,p[x+1:y],q[m[x]+1:m[y]],False).get_matching_blocks():
                for t in range(n):
                    if n>=2: add[x+1+a+t]=m[x]+1+b+t
    m.update(add)
    return m
if __name__=='__main__':
    a,b=sys.argv[1:3]
    P,Q=decode(ROM[a]),decode(ROM[b]); m=runs(P,Q)
    votes=collections.defaultdict(collections.Counter)
    for i,j in m.items():
        x,y=P[i],Q[j]
        if L(x[1]) and x[1] not in(0xda,0xca,0xea,0xfa,0x8a,0x9a,0xaa,0xba): votes[x[3]][y[3]]+=1
        if x[1]==0xda: votes[('c',(x[2]&(len(ROM[a])-1>>16))<<16|x[3])][('c',(y[2]&(len(ROM[b])-1>>16))<<16|y[3])]+=1
    pickle.dump((m,{k:dict(v) for k,v in votes.items()}),open(f'al-{a}-{b}.pkl','wb'))
    print(a,b,len(P),len(Q),'aligned',len(m),'%.0f%%'%(100*len(m)/len(P)))
