import os
r=bytearray(open(os.environ['ROM'],'rb').read())                # the player's own ROM
w=lambda o:r[o]|r[o+1]<<8
def evoff(n):
    b=0x1E0000+(n//0x600)*0x10000; return b+w(b+(n%0x600)*2)
def lvl(n): return 0x200000|w(0x20E000+n*2)
