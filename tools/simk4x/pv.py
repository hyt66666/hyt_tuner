import json,sys
P=json.load(open('maps.json')); P=P if isinstance(P,list) else P.get('maps',P)
W=set(a.upper() for a in sys.argv[1:])
def conv(c,r,signed=False,size=1):
    out=[]
    for v in r:
        if signed and v>=1<<(8*size-1): v-=1<<(8*size)
        x=v*c['a']+c['b'] if c.get('type')==1 or c.get('has') else v
        out.append(('%.4g'%x))
    return out
for m in P:
    a='%X'%(m['addr']+m['off'])
    if W and a not in W: continue
    c=m['cell']; X=m['x']; Y=m['y']
    ax=lambda A:(A.get('input','')+'['+A.get('unit','')+'] '+' '.join(conv(A,A.get('raw',A.get('fixed',[])),A.get('signed'),A.get('size',1)))) if A.get('n') or A.get('raw') else '-'
    v=conv(c,m['raw'],m['signed'],m['size']); n=m['cols'] or 1
    print('%s %s 《%s》 %dx%d unit=%s a=%g b=%g rawmax=%d'%(a,m['name'].split('|')[0][:34],m['title'],m['rows'],m['cols'],c.get('unit'),c['a'],c['b'],max(m['raw'])if m['raw'] else -1))
    if m['rows']*m['cols']>1: print('  X',ax(X),'| Y',ax(Y))
    rows=[v[i*n:i*n+n] for i in range(m['rows'])]
    if len(set(v))==1: print('  all',v[0])
    elif len(rows)<=9 or W: [print('   ',' '.join(r)) for r in rows]
    else: [print('   ',' '.join(r)) for r in rows[::3]]
