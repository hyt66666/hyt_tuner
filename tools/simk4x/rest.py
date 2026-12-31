from ev import *
# RAM mapping 018 -> other from aligned operands
def ram(p):
    r={}
    for x,v in rd(p).items():
        if isinstance(x,tuple) or not (0xc000<=x<0x10000): continue
        y,n=max(v.items(),key=lambda t:t[1])
        if n/sum(v.values())>.6 and 0xc000<=y: r[x]=(y,n)
    return r
V={'48':ram('al-018-048.pkl'),'66':ram('al-018-066.pkl'),'19':ram('al-018-019.pkl')}
# label by name suffix in the other xdf
def labels(cm,T):
    L=collections.defaultdict(collections.Counter)
    for a,c in cm.items():
        o=T.get(a)
        if not o: continue
        s=[t for t in o['title'].upper().split('__')[1:]]
        ax=[k for k in('x','y') if c[k][1]]
        if len(s)==1 and len(ax)==1: L[(c[ax[0]][3])][s[0]]+=1
        if len(s)==2 and len(ax)==2:
            L[c['y'][3]][s[0]]+=1; L[c['x'][3]][s[1]]+=1
    return L
L48,L66=labels(CM['048'],T48),labels(CM['066'],T66)
def nm(v):
    if not v: return 'calc'
    o=[]
    for k,L in(('48',L48),('66',L66)):
        m=V[k].get(v)
        if m and m[0] in L: o.append('/'.join(x for x,_ in L[m[0]].most_common(2)))
    return '%x=%s'%(v,'|'.join(o) or '?')
def geo(c): return 'b%d '%c['bytes']+' x '.join('%s[%d%s]'%(nm(c[k][3]),c[k][1],'w' if c[k][2]==2 else '') for k in('y','x') if c[k][1])
if __name__=='__main__':
    done48=set();done66=set()
    for a in C18:
        e=ev(a)
        for k in('48','48via19'):
            if k in e: done48.add(e[k][0])
        for k in('66','66via48','66via19'):
            if k in e: done66.add(e[k][0])
    print('=== 018 unresolved')
    for a in sorted(C18):
        e=ev(a); n=N18.get(a)
        names=[cap for k,T in(('48',T48),('48via19',T48),('66',T66),('66via48',T66),('66via19',T66)) if k in e for cap in [T.get(e[k][0],{}).get('title')] if cap]
        if not names: print('%05x %-34s %s  19=%s'%(a,n['name'] if n else '?',geo(C18[a]),'%x'%e['19'][0] if '19' in e else '-'))
    inv48={y:x for x,(y,n) in V['48'].items()}; inv66={y:x for x,(y,n) in V['66'].items()}
    for nme,cm,T,done,iv in(('048',CM['048'],T48,done48,inv48),('066',CM['066'],T66,done66,inv66)):
        print('=== unmatched in',nme)
        for a in sorted(cm):
            if a in done: continue
            c=cm[a]; print('%05x %-42s b%d %s'%(a,T.get(a,{}).get('title','?'),c['bytes'],' x '.join('%x>%s[%d%s]'%(c[k][3],'%x'%iv[c[k][3]] if c[k][3] in iv else '?',c[k][1],'w' if c[k][2]==2 else '') for k in('y','x') if c[k][1])))
