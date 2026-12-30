import struct,sys
d=open(sys.argv[1],'rb').read(); h,_,_,c,t,tm,m,cs=struct.unpack('<IHHIIIIQ',d[:32]); a=lambda x:(x+63)&~63
o=a(h)+a(c)+a(t)+a(tm); assert d[o+0x100:o+0x104]==b'NCCH'; open(sys.argv[2],'wb').write(d[o:o+cs])
