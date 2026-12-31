# values of maps by address, physical, compact
import json,sys
P=json.load(open('maps.json'))
P=P if isinstance(P,list) else P.get('maps',P)
want=[a.upper() for a in sys.argv[1:]]
if not want: print(json.dumps({k:(v if not isinstance(v,(list,dict)) else type(v).__name__+str(v)[:200]) for k,v in P[0].items()},ensure_ascii=False)); sys.exit()
for m in P:
    a='%X'%(m['addr']+m['off'])
    if a in want: print(a,json.dumps({k:v for k,v in m.items() if k not in('text','addr','off')},ensure_ascii=False)[:900])
