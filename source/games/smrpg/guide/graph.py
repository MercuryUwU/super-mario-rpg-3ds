import sys
from dos import *
def pname(i):
    p=0x3EFD80+w(0x3EFD00+2*i); e=p
    while r[e]!=6: e+=1
    return bytes(r[p:e]).decode('latin1')
def flow(n):
    """every command the event can run (jumps followed), itself and events it calls"""
    q=[evoff(n)];seen=set();out=[]
    while q:
        o=q.pop()
        while o not in seen and 0x1E0C00<=o<0x20E000:
            seen.add(o); k,t,j=D.ins(o); out.append(t); q+=j
            m=re.match(r'(?:EVENT(\(sub\))?|BG|BG44|BG45) (\d+)',t)
            if m: q.append(evoff(int(m[2])))
            if t=='RET' or t.startswith('GOTO') or r[o]==0xFE or t.startswith('EVENT '): break
            o+=k
    return out
MEM={2411:[(227,6,40)],2412:[(231,19,74)],2413:[(229,20,108)],2414:[(228,6,110)],2415:[(226,16,24)]}  # tree trunks: the script goes by a flag it set itself
def levels(n):
    if n in MEM: return MEM[n]
    s=[]
    for t in flow(n):
        m=re.match(r'LEVEL (\d+) x(\d+) y(\d+)',t)
        if m and 0<int(m[1])<511: s.append((int(m[1]),int(m[2]),int(m[3])))
        m=re.match(r'WORLDMAP (\d+)',t)
        if m and int(m[1])<56: s.append((1000+int(m[1]),0,0))
    MEM[n]=sorted(set(s)); return MEM[n]
if __name__=='__main__':
    for i in range(56):
        o=0x3EF830+16*i; ev=(r[o+4]|r[o+5]<<8)
        L=[(l[0]) for l in levels(ev&0xFFF)] if r[o+5]==0xF and not r[o+3]&0x40 else ['->%d'%r[o+6]]
        print(i,pname(i),'%X'%ev,sorted(set(L),key=str))
        if len(sys.argv)>1 and r[o+3]&0x40==0:
            for a in body(ev&0xFFF)[:0]: print('   ',a[1])
