import sys
import evd as D
r=D.r; w=D.w
def fields(l):
    """entrance event, [(event, x, y, z, raw)]"""
    a=0x200000|w(0x20E000+2*l); e=0x200000|w(0x20E002+2*l)
    if e-a<3: return None,[],e-a
    ent=w(a+1)&0xFFF; o=a+3; F=[]
    while o<e:
        ev=w(o); x,y,z=r[o+2],r[o+3],r[o+4]; n=5+(ev>>15); F.append((ev&0xFFF,x&127,y&127,z&31,bytes(r[o:o+n]).hex())); o+=n
    return ent,F,o-e
def exits(l):
    a,c=0x1D0000+w(0x1D2D64+l*2),0x1D0000+w(0x1D2D64+l*2+2); E=[]
    while a+5<=c:
        lv=not r[a+1]&0x40; n=(8 if lv else 5)+(r[a+1]>>7)
        E.append((('L',r[a]|(r[a+1]&1)<<8) if lv else ('W',r[a]),r[a+2]&127,r[a+3]&127,r[a+4]&31,bytes(r[a:a+n]).hex(),(r[a+5]&127,r[a+6]&127) if lv else None)); a+=n
    return E,a-c
if __name__=='__main__':
    bad=[l for l in range(511) if fields(l)[2]]; print('fields bad',len(bad),bad[:20]); bad=[l for l in range(511) if exits(l)[1]]; print('exits bad',len(bad),bad[:10])
    for l in (5,16,23,208,320,76,203): print(l,fields(l),exits(l)[0])
    t=0x148000; print([hex(w(t+2*i)) for i in range(20)])
    for l in (16,23): a=0x140000|w(t+2*l); b=0x140000|w(t+2*l+2); print(l,hex(a),b-a,bytes(r[a:b]).hex(' '))
