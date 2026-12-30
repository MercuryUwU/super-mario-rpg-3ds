import sys
from cguide import *
def who(a,p,good):
    # the person that stands on the spot; several can, then the one whose script does it
    L=[(i,n[1]) for i,n in enumerate(npcs(a)) if n[2:5]==tuple(p)]
    G_=[i for i,e in L if good(e)]
    ent,T,_=lv.fields(a)
    if not G_ and any(t[1:4]==tuple(p) and good(t[0]) for t in T): return -1
    return G_[0] if G_ else L[0][0] if L else -1
def sets(f): return lambda e: any(t=='SET '+f for t in flow(e))
def leads(d): return lambda e: any(q[0]==d for q in levels(e))
def bit(f): a,b=f.split('.'); return (int(a,16)-0x7040)*8+int(b)
o=['// Where the story goes on. Made by tests/guide/gen.py from tests/guide/steps.py; the words are our own.',
'// A step is done once its flag is set (bit number from cartridge RAM 3040 on). x < 0: no point to show, the area is enough.',
'static const struct { short flag, area; signed char x; unsigned char y, z; signed char who, side; const char *what, *where; } STEP[] = {']
for f,a,p,w1,w2,*side in steps.S:
    w=who(a,p,sets(f)) if p and f else -1
    if p and w>=0: print('person',f,a,p,w,[n[1] for n in npcs(a) if n[2:5]==tuple(p)])
    p=p or (-1,0,0)
    o.append('    { %d, %d, %d, %d, %d, %d, %d, "%s", "%s" },'%(bit(f) if f else -1,a,*p,w,len(side),w1,w2))
o+=['};','// Ways between areas that are not in the game\'s table of exits: a spot or a person whose script opens another area.',
'// from, x, y, z, number of the person there or -1, to (1000 + n = place n of the world map), flag it needs or -1; x < 0: happens by itself',
'static const struct { short from; signed char x; unsigned char y, z; signed char who; short to, flag; } WAY[] = {']
L=['{%d,%d,%d,%d,%d,%d,%d}'%(q[0],q[1],q[2] if q[1]>=0 else 0,q[3],who(q[0],q[1:4],leads(q[4])) if q[1]>=0 else -1,q[4],bit(q[5]) if q[5] else -1) for q in sorted(X,key=lambda q:q[0])]
for i in range(0,len(L),6): o.append('    '+', '.join(L[i:i+6])+',')
o+=['};','// The areas a place of the world map opens (its script chooses).','static const short DOOR[][2] = {']
D=[]
for i in range(56):
    if r[0x3EF830+16*i+3]&0x40: continue
    for e in cedges(1000+i,set(),0):
        if e[0]<1000: D.append('{%d,%d}'%(i,e[0]))
for i in range(0,len(D),12): o.append('    '+', '.join(D[i:i+12])+',')
o+=['};']
open(__import__('os').path.dirname(__import__('os').path.abspath(__file__))+'/../guide.h','w').write('\n'.join(o)+'\n')
print(len(steps.S),len(L),len(D)); print(max(len(s[3]) for s in steps.S))
for q in X:
    assert -1<=q[1]<128 and q[3]<32
