import os,sys,functools,json; sys.path[:0]=[os.path.dirname(os.path.abspath(__file__))+'/../../../tools']
from ops65816 import OPS,oplen
r=open(os.environ['ROM'],'rb').read(); w=lambda o:r[o]|r[o+1]<<8
ENDS={0x3E93:'n',0x3E90:'n',0x575F:'y',0x5752:'end',0x5757:'end',0x5754:'end'}
@functools.lru_cache(None)
def walk(start,depth=0,mx0=2):
    out=set(); seen=set(); st=[(start,mx0,0,'')]
    while st:
        a,mx,d,fl=st.pop()
        if (a,mx,d,fl) in seen or d>14 or len(seen)>6000: continue
        seen.add((a,mx,d,fl))
        op=r[a]; nm,md=OPS[op]; L=oplen(op,mx>>1,mx&1); o=sum(r[a+1+i]<<(8*i) for i in range(L)); n=a+1+L
        if nm=='REP': mx&=~(o>>4&3)
        if nm=='SEP': mx|=o>>4&3
        t=None
        if md=='rel': t=(a+2+(o^0x80)-0x80)&0xffff
        if md=='rell': t=(a+3+o)&0xffff
        if nm=='JMP' : t=o
        if nm=='INY': d+=1
        if nm=='DEY': d-=1
        if nm in('LDY','TAY','TXY') and 'p' not in fl: fl='J'
        if nm=='PHY' and 'p' not in fl: fl=fl+'p%d'%d
        elif nm=='PLY' and 'p' in fl: d=int(fl.split('p')[1]); fl=fl.split('p')[0]
        if nm=='RTS': out.add(('rts',d,fl)); continue
        if nm in('RTL','JMPX','JMPI','JMLI','JML','BRK','RTI'): out.add(('?'+nm,d,fl)); continue
        if nm=='JSR' and depth<2 and 'p' not in fl and md=='abs':
            sub=[x for x in walk(o,depth+1,mx) if x[0]=='rts']
            ds={(x[1],x[2]) for x in sub}
            for dd,ff in ds or {(0,'')}: st.append((n,mx,d+dd,'J' if 'J' in ff+fl else ''))
            continue
        nx=[]
        if t is not None: nx.append(t)
        if nm not in('BRA','BRL','JMP'): nx.append(n)
        for x in nx:
            if x in ENDS and depth==0: out.add((ENDS[x],d,fl))
            else: st.append((x,mx,d,fl))
    return frozenset(out)
def lens(tab,n=256):
    o={}
    for i in range(n):
        s=walk(w(tab+2*i)); c=sorted({x[1] for x in s if x[0] in('n','y') and 'J' not in x[2] and x[1]>=0}); e=any(x[0]=='end' for x in s)
        o[i]=(c,e,sorted({x[1] for x in s if 'J' in x[2] and x[0]=='n'}))
    return o
if __name__=='__main__':
    m=lens(0xc6a5); 
    for i in range(0x30,256): print('%02X:%s%s%s'%(i,m[i][0],'E' if m[i][1] else '','J' if m[i][2] else ''),end=' ')
