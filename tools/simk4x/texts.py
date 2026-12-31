import json,sys
M=json.load(open('maps.json')); known={int(l.split('\t')[0],16) for l in open('../../resources/simk4x_ca655018.tsv') if l[0]!='#'}
seen={}
for m in sorted(M,key=lambda m:m['addr']+m['off']):
    a=m['addr']+m['off']
    if a in known: continue
    n=m['siemens'] or m['name']; k=m['text'].replace('这一张是自动挡用的。','').replace('这一张是手动挡用的，自动挡的车看名字带 _AT 的那张。','').strip()
    if k in seen: print('%X %s = %s'%(a,n,seen[k])); continue
    seen[k]='%X'%a; print('%X %s | %s | %s'%(a,n,m['title'],k))
