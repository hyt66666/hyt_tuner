from ann import *
for x in sys.argv[1:]:
    x,_,sz=x.partition(':'); b,f=map(int,sz.split(',')) if sz else (3,6)
    v=int(x,16); S=[p[0] for p in PG if p[1] not in(0xda,0xca,0xea,0xfa,0x8a,0x9a) and dis.L(p[1]) and p[3]==v]
    print('##### var',var(v),[hex(s) for s in S])
    for s in S[:5]: show(*near(s,b,f)); print('--')
