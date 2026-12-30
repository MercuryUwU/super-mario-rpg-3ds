#!/usr/bin/env python3
"""cpu_tests.py JSONDIR OUT.bin : packs the (possibly truncated) JSON test files for test/cpu_test.c"""
import sys, json, struct, os
out = open(sys.argv[2], 'wb')
K = ['pc', 's', 'p', 'a', 'x', 'y', 'dbr', 'd', 'pbr', 'e']
for op in range(256):
    t = open(os.path.join(sys.argv[1], '%02x.json' % op)).read()
    dec = json.JSONDecoder(); i = t.index('[') + 1; n = 0
    while n < 400:
        while i < len(t) and t[i] in ' \r\n,\t': i += 1
        try: o, i = dec.raw_decode(t, i)
        except ValueError: break
        a, b = o['initial'], o['final']
        out.write(struct.pack('<BI', op, len(o['cycles'])))
        for s in (a, b):
            out.write(struct.pack('<10I', *[s[k] for k in K]))
            out.write(struct.pack('<I', len(s['ram'])))
            for ad, v in s['ram']: out.write(struct.pack('<II', ad, v))
        n += 1
