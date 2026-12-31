import os,sys,struct
b=open(os.path.dirname(os.path.abspath(__file__))+'/../../my-definitions/tune/ca655018-原厂.bin','rb').read()
def L(op): l=op&15; return (2<=l<=7) or l==10
SF=lambda r:('R%d'%(r-0xf0) if r>=0xf0 else {0:'DPP0',1:'DPP1',2:'DPP2',3:'DPP3',7:'MDL',6:'MDH'}.get(r,'sfr%02x'%r))
B=['RL0','RH0','RL1','RH1','RL2','RH2','RL3','RH3','RL4','RH4','RL5','RH5','RL6','RH6','RL7','RH7']
SB=lambda r:(B[r-0xf0] if r>=0xf0 else 'sfr%02x'%r)
al={0:'ADD',1:'ADDC',2:'SUB',3:'SUBC',4:'CMP',5:'XOR',6:'AND',7:'OR'}
cc=['UC','NET','Z','NZ','V','NV','N','NN','C/ULT','NC/UGE','SGT','SLE','SLT','SGE','UGT','ULE']
def d(i):
    op,a=b[i],b[i+1]; w=struct.unpack_from('<H',b,i+2)[0]; h,l=a>>4,a&15
    if op<0x80 and (op&15)<10:
        k=op&15; n=al[op>>4]; by=k&1; R=B if by else ['R%d'%x for x in range(16)]; S=SB if by else SF
        if k<2: return '%s%s %s,%s'%(n,'B' if by else '',R[h],R[l])
        if k<4: return '%s%s %s,[%04x]'%(n,'B' if by else '',S(a),w)
        if k<6: return '%s%s [%04x],%s'%(n,'B' if by else '',w,S(a))
        if k<8: return '%s%s %s,#%04x(%d)'%(n,'B' if by else '',S(a),w,w if not by else w&255)
        if l<8: return '%s%s %s,#%d'%(n,'B' if by else '',R[h],l)
        return '%s%s %s,[R%d%s]'%(n,'B' if by else '',R[h],l&3,'+' if l>=12 else '')
    if op==0xe6: return 'MOV %s,#%04x'%(SF(a),w)
    if op==0xe7: return 'MOVB %s,#%d'%(SB(a),w&255)
    if op==0xf2: return 'MOV %s,[%04x]'%(SF(a),w)
    if op==0xf3: return 'MOVB %s,[%04x]'%(SB(a),w)
    if op==0xf6: return 'MOV [%04x],%s'%(w,SF(a))
    if op==0xf7: return 'MOVB [%04x],%s'%(w,SB(a))
    if op==0xc2: return 'MOVBZ %s,[%04x]'%(SF(a),w)
    if op==0xd2: return 'MOVBS %s,[%04x]'%(SF(a),w)
    if op==0xc0: return 'MOVBZ R%d,%s'%(l,B[h])
    if op==0xd0: return 'MOVBS R%d,%s'%(l,B[h])
    if op==0xf0: return 'MOV R%d,R%d'%(h,l)
    if op==0xf1: return 'MOVB %s,%s'%(B[h],B[l])
    if op==0xe0: return 'MOV R%d,#%d'%(l,h)
    if op==0xe1: return 'MOVB %s,#%d'%(B[l],h)
    if op==0xda: return 'CALLS %02x:%04x'%(a,w)
    if op==0xca: return 'CALLA %s,%04x'%(cc[h],w)
    if op==0xea: return 'JMPA %s,%04x'%(cc[h],w)
    if op==0xfa: return 'JMPS %02x:%04x'%(a,w)
    if op&15==13: return 'JMPR %s,%05x'%(cc[op>>4],i+2+2*(a-256 if a>127 else a))
    if op in(0x8a,0x9a): r=w&255; return '%s %02x.%d,%05x'%({0x8a:'JB',0x9a:'JNB'}[op],a,w>>12,i+4+2*(r-256 if r>127 else r))
    if op==0xdb: return 'RETS'
    if op==0xcb: return 'RET'
    if op in(0x5c,0x7c,0x4c,0x6c): return {0x5c:'SHL',0x7c:'SHR',0x4c:'SHL',0x6c:'SHR'}[op]+(' R%d,#%d'%(l,h) if op in(0x5c,0x7c) else ' R%d,R%d'%(h,l))
    IR={0xd4:'MOV R%d,[R%d+%04x]',0xf4:'MOVB %s,[R%d+%04x]'}
    if op==0xd4: return 'MOV R%d,[R%d+#%x]'%(h,l,w)
    if op==0xf4: return 'MOVB %s,[R%d+#%x]'%(B[h],l,w)
    if op==0xc4: return 'MOV [R%d+#%x],R%d'%(l,w,h)
    if op==0xe4: return 'MOVB [R%d+#%x],%s'%(l,w,B[h])
    if op==0xa8: return 'MOV R%d,[R%d]'%(h,l)
    if op==0xa9: return 'MOVB %s,[R%d]'%(B[h],l)
    if op==0xb8: return 'MOV [R%d],R%d'%(l,h)
    if op==0xb9: return 'MOVB [R%d],%s'%(l,B[h])
    if op==0x88: return 'MOV [-R%d],R%d'%(l,h)
    if op==0x98: return 'MOV R%d,[R%d+]'%(h,l)
    if op==0x4b: return 'DIV R%d'%h
    if op==0x5b: return 'DIVU R%d'%h
    if op==0x6b: return 'DIVL R%d'%h
    if op==0x7b: return 'DIVLU R%d'%h
    if op&15==15: return 'BSET %02x.%d'%(a,op>>4)
    if op&15==14: return 'BCLR %02x.%d'%(a,op>>4)
    if op==0x81: return 'NEG R%d'%h
    if op==0xa1: return 'NEGB %s'%B[h]
    if op==0xb1: return 'CPLB %s'%B[h]
    if op==0x91: return 'CPL R%d'%h
    if op==0x0b: return 'MUL R%d,R%d'%(h,l)
    if op==0x1b: return 'MULU R%d,R%d'%(h,l)
    if op in(0xec,0xfc): return ('PUSH ' if op==0xec else 'POP ')+SF(a)
    return 'op%02x %02x%s'%(op,a,' %04x'%w if L(op) else '')
if __name__=='__main__':
    i,e=int(sys.argv[1],16),int(sys.argv[2],16)
    while i<e: print('%05x %s'%(i,d(i))); i+=4 if L(b[i]) else 2
