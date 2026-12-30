import sys
from sim import *
import steps
NPCOK={3338,598,2411,2412,2413,2414,2415,1328,621,622,626,659,660,2423,1752,1764,1765,1756,1757,1761,1762,2563,1753,3296,3190,3207,3749,3746,3678,3121,1674,1589,3188,1763,1755,1758,1760,1583,1679,1690,1683,597,1702,3760,2616,1896,1895,1898,3127,3782}
TABOO={(430,440),(497,13),(137,407),(230,231),(69,57),(192,202),(220,238),(238,239),(238,222),(434,445),(507,475),(475,507),(102,108),(124,16)}
COND={(108,290):'707A.7'}
def big(n): return len({l for l in levels(n)})>4
X=[]  # area, x,y,z, dest, cond
def gen():
    seen=set()
    for l in range(1,511):
        ent,F,_=lv.fields(l)
        L=[(f[0],)+f[1:4] for f in F if f[0]not in(1536,)]+[(n[1],)+n[2:5] for n in npcs(l) if n[0]&15==0 and n[1] in NPCOK]
        if ent is not None: L.append((ent,-1,-1,0))
        for ev,x,y,z in L:
            if ev in (3639,3640): continue      # the sculptor carries him off
            ds={d[0] for d in levels(ev)}-{l}
            if len(ds)>6: continue
            for d in ds:
                if any(e[0]==d for e in G[l]) or (l,d) in seen or (l,d) in TABOO: continue
                if d>=1000 and any(e[0]==d for e in G[l]): continue
                seen.add((l,d)); X.append((l,x,y,z,d,COND.get((l,d))))
    for q in [(239,30,34,10,223,None),(223,5,105,10,433,None),(433,9,101,10,507,None),(69,-1,-1,0,68,None),(68,-1,-1,0,67,None),(192,2,26,0,1027,None)]:
        
            if q[:1]+q[4:5] not in seen: X.append(q)
gen()
X=[(153,20,17,0,154,None) if q[0]==153 and q[4]==154 else (152,6,30,2,153,None) if q[0]==152 and q[4]==153 else q for q in X]   # run at the door from the spot below, with Bowser
XB=collections.defaultdict(list)
for q in X: XB[q[0]].append(q)
def cedges(x,st,how):      # how: 1 = every way of the world map is open, 2 = also what happens by itself
    allopen=how&1
    if x<1000:
        return [e[:4] for e in G[x]]+[(q[4],q[1],q[2],q[3]) for q in XB[x] if (q[5] is None or q[5] in st) and (how&2 or q[1]>=0)]
    i=x-1000;o=0x3EF830+16*i; ev=(r[o+4]|r[o+5]<<8); E=[]
    if r[o+3]&0x40: E=[(1000+p,0,0,0) for p in {r[o+6],r[o+7]} if p<56 and (allopen or fl(r[0x3EF830+16*p+2]) in st)]
    else: E=[(a,0,0,0) for a in sorted({l[0] for l in levels(ev&0xFFF)})]
    for k in range(4):
        f,p=r[o+8+2*k],r[o+9+2*k]
        if f!=0xff and (allopen or fl(f) in st): E.append((1000+(p>>1),0,0,0))
    return E
def cfind(a,b,st):
    for ao in (0,2,3):
        q=[a];P={a:None}
        while q:
            x=q.pop(0)
            if x==b: break
            for e in cedges(x,st,ao):
                if e[0]!=x and e[0] not in P: P[e[0]]=(x,e); q.append(e[0])
        if b in P:
            s=[]
            while P[b]: s.append(P[b]); b=P[b][0]
            return s[::-1],ao&1
    return None,1
if __name__=='__main__':
    print(len(X),'extra edges')
    st=set(); at=2
    ALSO={'7082.0':['7065.5','7065.6','7065.7','706D.5','7081.7'],'7051.0':['706E.0','7066.1','7066.2','706D.6','706D.7'],'7067.0':['706E.6','7066.6','7066.7'],'7051.0':['706E.0','7066.1','706D.6','706D.7','7065.6','7065.7']}
    for i,(f,a,pt,what,where,*_x) in enumerate(steps.S):
        p,ao=cfind(at,a,st)
        print('%2d %s %s @%d %s\n    %s'%(i,f,what,a,'(closed links)' if ao else '','NONE' if p is None else ' > '.join('%s(%d,%d)'%(nm(x),e[1],e[2]) for x,e in p)))
        # flags after: everything the path's events and the step's events set
        for x,e in p or []:
            if x<1000:
                ent,F,_=lv.fields(x)
                for ev in [ent]+[q[0] for q in F if q[1:4]==e[1:4]]+[q[1] for q in npcs(x) if q[2:5]==e[1:4]]:
                    if ev is not None: st|=run(ev,st)[1]-{y[0] for y in steps.S[i:]}
        ent,F,_=lv.fields(a)
        for ev in [ent]+([q[0] for q in F if q[1:4]==pt]+[q[1] for q in npcs(a) if q[2:5]==pt] if pt else []):
            if ev is not None: st|=run(ev,st)[1]-{y[0] for y in steps.S[i+1:]}
        if f: st.add(f)
        st|=set(ALSO.get(f,[])); at=a
