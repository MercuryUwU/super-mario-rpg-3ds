import sys
from graph import *
G=collections.defaultdict(list)   # node -> [(dest,x,y,z,kind,arrive)]
for l in range(511):
    for x in lv.exits(l)[0]: G[l].append((x[0][1]+(1000 if x[0][0]=='W' else 0),x[1],x[2],x[3],'exit',x[5]))
EV=[]
for l in range(511):
    ent,F,_=lv.fields(l)
    for f in F:
        for d in levels(f[0]): 
            if d[0]!=l: EV.append((l,)+f[1:4]+(d[0],'tile%d'%f[0]))
    for n in npcs(l):
        if n[0]&15==0 and n[1] not in(273,1396):
            for d in levels(n[1]):
                if d[0]!=l: EV.append((l,)+n[2:5]+(d[0],'npc%d'%n[1]))
    if ent is not None:
        for d in levels(ent):
            if d[0]!=l: EV.append((l,-1,-1,0,d[0],'enter%d'%ent))
EV=sorted(set(EV),key=str)
SKIP={273,299}
def build(ev=True):
    g=collections.defaultdict(list,{k:list(v) for k,v in G.items()})
    if ev:
        for l,x,y,z,d,k in EV:
            if not any(e[0]==d for e in g[l]): g[l].append((d,x,y,z,k,None))
    for i in range(56):
        o=0x3EF830+16*i; ev=(r[o+4]|r[o+5]<<8)
        if r[o+3]&0x40: g[1000+i]+=[(1000+q,0,0,0,'sign',None) for q in {r[o+6],r[o+7]} if q<56]
        else:
            for a in sorted({l[0] for l in levels(ev&0xFFF)}): g[1000+i].append((a,0,0,0,'open',None))
        for k in range(4):
            f,p=r[o+8+2*k],r[o+9+2*k]
            if f!=0xff: g[1000+i].append((1000+(p>>1),f,0,0,'walk',None))
    return g
def path(g,a,b):
    q=[a]; P={a:None}
    while q:
        x=q.pop(0)
        if x==b: break
        for e in g[x]:
            if e[0] not in P: P[e[0]]=(x,e); q.append(e[0])
    if b not in P: return None
    s=[]
    while P[b]: s.append(P[b]); b=P[b][0]
    return s[::-1]
def nm(n): return pname(n-1000) if n>=1000 else str(n)
def show(s): return 'NONE' if s is None else ' > '.join('%s(%d,%d %s)'%(nm(x),e[1],e[2],e[4]) for x,e in s)
if __name__=='__main__':
    print(len(EV)); 
    for e in EV: print(e)
