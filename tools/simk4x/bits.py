from ann import *
# where bits are set/cleared/tested: op xF BSET, xE BCLR, 8A JB, 9A JNB
for s in sys.argv[1:]:
    b,_,k=s.partition('.'); b=int(b,16); k=int(k)
    print('#### bit',s)
    w=[];t=[]
    for (i,op,a,wd,tt) in PG:
        if op&15 in(14,15) and op>>4==k and a==b: w.append((i,'SET' if op&15==15 else 'CLR'))
        if op in(0x8a,0x9a,0xaa,0xba) and a==b and (R18[i+3]>>4)==k: t.append(i)
        if op in(0x4a,0x0a,0x5a,0x7a,0x1a) and R18[i+2]==b and (R18[i+3]&15)==k and op==0x4a: w.append((i,'MOV'))
    print(' writes',[('%x'%i,v) for i,v in w],' tests',['%x'%i for i in t][:20])
