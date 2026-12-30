import sys
from route import *
import steps
perm=lambda f: f>='704C'
def run(n,st,want=None):
    """run event n under flags st (temp flags: both ways). returns levels, sets, clears"""
    q=[evoff(n)];seen=set();L=[];S=set();C=set()
    while q:
        o=q.pop()
        while o not in seen and 0x1E0C00<=o<0x20E000:
            seen.add(o); k,t,j=D.ins(o)
            m=re.match(r'(IF|IFNOT) (\w{4}\.\d)',t)
            if m and perm(m[2]):
                if ((m[2] in st)==(m[1]=='IF')): o=j[0]; continue
                o+=k; continue
            q+=j
            m=re.match(r'(?:EVENT(\(sub\))?|BG|BG44|BG45) (\d+)',t)
            if m: q.append(evoff(int(m[2])))
            m=re.match(r'(SET|CLR) (\w{4}\.\d)',t)
            if m and perm(m[2]): (S if m[1]=='SET' else C).add(m[2])
            m=re.match(r'LEVEL (\d+) x(\d+) y(\d+)',t)
            if m and 0<int(m[1])<511: L.append(int(m[1]))
            m=re.match(r'WORLDMAP (\d+)',t)
            if m and int(m[1])<56: L.append(1000+int(m[1]))
            if t=='RET' or t.startswith('GOTO') or t.startswith('EVENT '): break
            o+=k
    return L,S,C
fl=lambda b:'%04X.%d'%(0x7065+(b>>3),b&7)
INN={273,289}
def edges(x,st):
    E=[]
    if x<1000:
        for e in G[x]: E.append(e)
        ent,F,_=lv.fields(x)
        for f in F:
            for d in run(f[0],st)[0]: E.append((d,)+f[1:4]+('tile%d'%f[0],None))
        for n in npcs(x):
            if n[0]&15==0 and n[1] not in INN:
                for d in run(n[1],st)[0]: E.append((d,)+n[2:5]+('npc%d'%n[1],None))
        if ent is not None:
            for d in run(ent,st)[0]: E.append((d,-1,-1,0,'enter%d'%ent,None))
        for e in {239:[(223,30,34,10,'x',None)],223:[(433,5,105,10,'x',None)],433:[(507,9,101,10,'x',None)]}.get(x,[]): E.append(e)
    else:
        i=x-1000;o=0x3EF830+16*i; ev=(r[o+4]|r[o+5]<<8)
        if r[o+3]&0x40:
            a=[p for p in (r[o+6],r[o+7]) if p<56]
            def opn(p): 
                q=0x3EF830+16*p; return fl(r[q+2]) in st
            for p in a:
                if opn(p): E.append((1000+p,0,0,0,'sign',None)); break
        else:
            for a in sorted(set(run(ev&0xFFF,st)[0])): E.append((a,0,0,0,'open',None))
        for k in range(4):
            f,p=r[o+8+2*k],r[o+9+2*k]
            if f!=0xff and fl(f) in st: E.append((1000+(p>>1),f,0,0,'walk',None))
    return [e for e in E if e[0]!=x]
def find(a,b,st):
    q=[a];P={a:None}
    while q:
        x=q.pop(0)
        if x==b: break
        for e in edges(x,st):
            if e[0] not in P: P[e[0]]=(x,e); q.append(e[0])
    if b not in P: return None,set(P)
    s=[]
    while P[b]: s.append(P[b]); b=P[b][0]
    return s[::-1],set(P)
def main():
    st=set(); at=2; cand=[]
    for i,(f,a,pt,what,where,*_x) in enumerate(steps.S):
        # walk, running events on the way
        guard=0; log=[]
        if cand:
            for c0 in cand:
                if find(c0,a,st)[0] is not None: log.append('[moved to %s]'%nm(c0)); at=c0; break
        while at!=a and guard<60:
            p,R=find(at,a,st)
            if p is None: log.append('NO WAY from %s; reach %s'%(nm(at),' '.join(sorted(map(nm,R))[:40]))); break
            x,e=p[0]; log.append('%s(%d,%d %s)'%(nm(x),e[1],e[2],e[4]))
            fut={x[0] for x in steps.S[i:]}
            m=re.match(r'(tile|npc)(\d+)',e[4])
            if m: _,s,c=run(int(m[2]),st); st|=s-fut; st-=c-s
            at=e[0]; guard+=1
            if at<1000:
                ent=lv.fields(at)[0]
                if ent is not None: _,s,c=run(ent,st); st|=s-fut; st-=c-s
        early=f in st
        at=a
        # events of this place and point
        ent,F,_=lv.fields(a) if a<511 else (None,[],0)
        evs=[ent] if pt is None else [x[0] for x in F if x[1:4]==pt]+[n[1] for n in npcs(a) if n[2:5]==pt]
        got=False; cand=[]
        for ev in evs:
            if ev is not None: L,s,c=run(ev,st); cand+=L; got|=f in s; st|=s-{x[0] for x in steps.S[i+1:]}; st-=c-s
        if f and f not in st: st.add(f)
        print('%2d %s %s @%d %s%s\n     %s'%(i,f,what,a,'' if got or early else 'FLAG NOT SET BY '+str(evs),' (set on the way)' if early else '',' > '.join(log)))
if __name__=='__main__': main()
