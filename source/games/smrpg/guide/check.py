# the same search in Python: check.py LIST (what check.c printed)
import sys,collections
from cguide import *
F=[s[0] for s in steps.S]; B=collections.defaultdict(list)
for l in open(sys.argv[1]):
    s,a,h,t=map(int,l.split()); B[s].append((a,h,t))
bad=none=0
for s in B:
    if s%6: continue
    st=set(F[:s])
    for a,h,t in B[s]:
        if a==steps.S[s][1]: n=0
        else:
            p,ao=cfind(a,steps.S[s][1],st); n=len(p) if p else 0; none+=not p
        if min(n,40)!=h: bad+=1; print(s,a,n,h) if bad<9 else 0
print('different',bad,'no way',none)
