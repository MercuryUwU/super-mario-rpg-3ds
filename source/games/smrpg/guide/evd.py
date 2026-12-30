import sys
import lens2 as Z
from ev import evoff,lvl
r=Z.r; w=Z.w
def one(tab,n):
    m=Z.lens(tab,n); return {i:(m[i][0][-1] if m[i][0] else 0) for i in m}
LEN=one(0xc6a5,256); LEN.update({0x3E:4,0x3F:3,0xD0:2,0xD1:2,0xD2:2,0xD3:2,0x88:0,0x89:3,0x43:0})
MUL=Z.lens(0xc6a5,256)
OBJ=one(0xc685,16)
FDT=w(0x5739+3)-2*0x30*0   # JMPX operand
def length(o):
    op=r[o]
    if op<0x30:
        p=r[o+1]
        return 2+(p&0x7f) if p<0xF0 else 3+(r[o+2]&0x7f) if p<0xF2 else 2+OBJ[p-0xF0]
    if op==0xFD:
        s=r[o+1]
        if s<0x30: return 2
        return 2+FDL.get(s,0)
    return 1+LEN[op]
0 and print('FD table',hex(r[0x573a]),r[0x5739:0x573e].hex(), 'obj',OBJ)
T=w(0x573b)
m=Z.lens(T,0xD0); FDL={i+0x30:(m[i][0][-1] if m[i][0] else 0) for i in range(0xD0)}

LEN.update({0x54:0,0x62:2,0x63:1,0x89:0}); FDL[0x3E]=1
def words(c):
    p=0x249100+w(0x249000+2*(c-0x0E)); e=p
    while r[e]: e+=1
    return bytes(r[p:e]).decode('latin1')
def dlg(n):
    bank=0x220000; a=(n>>8&0xF)*1; a=(n>>8)&0xFE
    while a>=w(bank): a-=w(bank); bank+=0x10000
    p=bank+w(bank+a)+w(0x37E000+2*n); s=''
    while len(s)<600:
        c=r[p]; p+=1
        if c in(0,6): break
        if c in(1,2): s+=' / '
        elif c in(3,4): s+=' // '
        elif c==7 or c==0x0b and 0: s+='{opt}'
        elif c==0x0C: p+=1
        elif c==0x0D: p+=1; s+=words(0x0D+0) if 0 else '<0D>'
        elif 0x0E<=c<=0x19: s+=words(c)
        elif c==0x1A or c==0x1B or c==0x1C: s+='<%x>'%c; p+=(c==0x1C)
        elif c<0x20: s+='<%x>'%c
        else: s+=chr(c) if c<0x7f else {0x8c:'"',0x8d:'"',0x8e:"'",0x8f:"'",0x9b:"'",0x9f:'...'}.get(c,'~')
    return s
def flag(op,b): return '%04X.%d'%(0x7040+(((op&3)*256+b)>>3),b&7)
JOFF={0xD2:1,0xD3:1,0xD4:0}
import collections
def ins(o):
    """(length, text, jumps, kind)"""
    op=r[o]; n=length(o); a=r[o+1:o+n]; b=o&0xFF0000; h=bytes(r[o:o+n]).hex(' ')
    j=[]
    if op<0x30: return n,'obj%02X q'%op+('' if n<16 else '..'),j
    if op in(0x60,0x62): d=(a[0]|a[1]<<8)&0xFFF; return n,'SAY %d "%s"'%(d,dlg(d)),j
    if 0xA0<=op<=0xA2: return n,'SET '+flag(op,a[0]),j
    if 0xA4<=op<=0xA6: return n,'CLR '+flag(op,a[0]),j
    if 0xD8<=op<=0xDA or 0xDC<=op<=0xDE:
        t=b|a[1]|a[2]<<8; return n,('IF ' if op<0xDC else 'IFNOT ')+flag(op,a[0])+' -> %06X'%t,[t]
    if op==0x68: return n,'LEVEL %d x%d y%d z%d f%d'%(a[0]|(a[1]&1)<<8,a[2]&0x7f,a[3]&0x7f,a[4]&0x1f,a[4]>>5),j
    if op==0x4B: return n,'WORLDMAP %d'%a[0]+' %02x'%a[1],j
    if op==0x4A: return n,'BATTLE pack %d field %d'%(a[0]|a[1]<<8,a[2]),j
    if op==0x4F: return n,'MENU %d'%a[0],j
    if op in(0xD2,0xD0,0xD1,0x40,0x44,0x45):
        v=a[0]|a[1]<<8
        if op==0xD2: return n,'GOTO %06X'%(b|v),[b|v]
        return n,{0xD0:'EVENT',0xD1:'EVENT(sub)',0x40:'BG',0x44:'BG44',0x45:'BG45'}[op]+' %d'%(v&0xFFF),j
    if op==0xFD and a[0]==0x46: return n,'EVENT %d'%((a[1]|a[2]<<8)&0xFFF),j
    if op==0xD3: v=a[0]|a[1]<<8; return n,'CALL %06X'%(b|v),[b|v]
    J=MUL[op][2]
    if J and n>=3: t=b|a[-2]|a[-1]<<8; return n,h+' -> %06X'%t,[t]
    if op==0x36: return n,'PARTY %02x'%a[0],j
    if op==0xFE: return n,'RET',j
    return n,h,j
def show(n,f=sys.stdout):
    a=evoff(n); e=evoff(n+1) if (n+1)%0x600 and n<4095 else a+400
    if e<=a: e=a+300
    print('--- event %d (%06X)'%(n,a),file=f); o=a
    while o<e:
        k,t,j=ins(o)
        if not t.startswith('obj') : print('  %06X %s'%(o,t),file=f)
        o+=k
