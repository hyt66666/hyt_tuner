import json,os,struct,re,xml.etree.ElementTree as ET
os.chdir(os.path.dirname(os.path.abspath(__file__)))
D=os.path.abspath('../..')+'/my-definitions'   # needs the ROMs and XDFs there
R18=open(D+'/tune/ca655018-原厂.bin','rb').read()
R22=open(D+'/rom/ca655022.bin','rb').read()
R19=open(D+'/rom/ca654019.bin','rb').read()
def tsv(f):
    r={}
    for l in open(f):
        v=list(map(int,l.split('\t'))); r[v[0]]=dict(addr=v[0],bytes=v[1],x=v[2:6],y=v[6:10])
    return r
C18,C22=tsv('018.tsv'),tsv('022.tsv')
P=json.load(open('maps.json')); N18={m['addr']+m['off']:m for m in P}
def xdf(f):
    out=[]
    for t in ET.parse(f if f.startswith('/') else D+'/'+f).getroot().iter('XDFTABLE'):
        o=dict(title=t.findtext('title') or '',desc=(t.findtext('description') or '').strip())
        for a in t.findall('XDFAXIS'):
            e=a.find('EMBEDDEDDATA'); m=a.find('MATH')
            q=dict(units=a.findtext('units') or '',eq=m.get('equation') if m is not None else '')
            if e is not None and e.get('mmedaddress'):
                q.update(addr=int(e.get('mmedaddress'),16),bits=int(e.get('mmedelementsizebits') or 8),rows=int(e.get('mmedrowcount') or 1),cols=int(e.get('mmedcolcount') or 1),flags=int(e.get('mmedtypeflags') or '0',16))
            q['count']=int(a.findtext('indexcount') or 0); emb=a.find('embedinfo'); q['link']=emb.get('linkobjid') if emb is not None else None
            o[a.get('id')]=q
        o['id']=t.get('uniqueid')
        if 'addr' in o.get('z',{}): out.append(o)
    return sorted(out,key=lambda o:o['z']['addr'])
X48,X19,X22=xdf('xdf/ca652048.xdf'),xdf('xdf/ca654019 extended.xdf'),xdf('xdf/ca655022.xdf')
