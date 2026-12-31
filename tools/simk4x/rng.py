import sys
from flow import *
for a in sys.argv[1:]:
    s,_,e=a.partition('-'); s=int(s,16); e=int(e,16) if e else s+0x30
    c=0
    while s not in CODEAT and c<20: s+=2; c+=1
    if s not in CODEAT: print('=== no code at',a); continue
    print('=== %05x'%s); print('\n'.join(flow(s,e)))
