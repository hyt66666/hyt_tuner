import re
T={}
for l in open('texts.txt'):
    m=re.match(r'\s*([0-9A-F]{4})\s+(.*)',l.rstrip('\n'))
    if m: T[m.group(1)]=m.group(2)
seen=set(); out=[]
for l in open('flow.txt'):
    l=l.rstrip('\n')
    l=re.sub(r'\{[^}]*\}(?=.*CURVE|.*MAP)',lambda m:m.group(0)[:18].rstrip('}')+'}',l) if 0 else l
    out.append(l)
    for a in re.findall(r'\b([89A-D][0-9A-F]{3}) (?=[A-Za-z(?])',l):
        if a in T and a not in seen:
            seen.add(a); out.append('      ## '+T[a])
open('flowt.txt','w').write('\n'.join(out)); print(len(T),len(seen),sorted(set(T)-seen),len(out),sum(map(len,out)))
