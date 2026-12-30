import sys,re,collections
import evd as D, lv
from evd import r,w,evoff
def npcs(l):
    a=0x140000|w(0x148000+2*l); b=0x140000|w(0x148002+2*l); o=a+1; N=[]
    while o+12<=b:
        q=r[o:o+12]; c=q[0]&15; t=q[0]>>4
        N.append((t,(q[6]|q[7]<<8)&0xFFF,q[9]&127,q[10]&127,q[11]&31,bytes(q).hex())); o+=12
        for k in range(c):
            q2=r[o:o+4]; N.append((t|16,((q[6]|q[7]<<8)&0xFFF)+(q2[0]>>5 if t==0 else q2[0]&7),q2[1]&127,q2[2]&127,q2[3]&31,bytes(q2).hex())); o+=4
    return N
def body(n):
    a=evoff(n); e=evoff(n+1) if (n+1)%0x600 and n<4095 else a+400
    out=[]
    if e<=a: e=a+200
    o=a; stop=None
    while o<e:
        k,t,j=D.ins(o); out.append((o,t,j)); o+=k
        if e==a+200 and t=='RET': break
    return out
def closure(n):
    seen=[]; st=[n]
    while st:
        x=st.pop(0)
        if x in seen: continue
        seen.append(x)
        for o,t,j in body(x):
            m=re.match(r'(EVENT|EVENT\(sub\)|BG|BG44|BG45) (\d+)',t)
            if m and int(m[2]) not in seen: st.append(int(m[2]))
    return seen
LV={}
def users():
    U=collections.defaultdict(set)
    for l in range(511):
        ent,F,_=lv.fields(l)
        for what,e in [('enter',ent)]*(ent is not None)+[('tile%d,%d,%d'%f[1:4],f[0]) for f in F]+[('npc%d,%d,%d'%n[2:5],n[1]) for n in npcs(l) if n[0]&15!=2]:
            for x in closure(e): U[x].add((l,what))
    return U
