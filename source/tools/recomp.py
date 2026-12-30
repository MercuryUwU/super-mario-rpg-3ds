#!/usr/bin/env python3
"""Static recompiler: SNES 65816 ROM -> C.

Every reachable instruction becomes C, specialised for the M/X register widths it runs with
(the same opcode bytes mean different things in different widths, so code is keyed by address
and widths).  Calls and returns use the real SNES stack and returns are looked up at run time,
so nothing is assumed about the game's stack tricks.  Code the analysis did not reach (jump
tables, code copied to RAM) runs in the interpreter, which is generated from the same opcode
table; the addresses it visits can be fed back as extra entries (host -prof).

usage: recomp.py ROM OUTDIR [entries.txt ...]      entries: lines of "BBAAAA MX"
"BBAAAA MX S" is code of the SA-1 chip's own CPU; it becomes a second set of functions (sc_*.c).
"copy RAM ROM LEN" (hex) names code that the game copies from ROM offset ROM to RAM before it runs it there; the
translation is only used while the bytes in RAM are still the same.
"""
import sys, os, zlib
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ops65816 import OPS, oplen, emit, BRANCH, INTERNAL

FILES = 16
SA1 = False                         # the cartridge has an SA-1: loops may wait for its I-RAM (3000-37FF) or for 4212 too
SHARED_DP = '(c->dp < 0x700 || c->dp == 0x3000)'
PURE = ('LDA', 'LDX', 'LDY', 'CMP', 'CPX', 'CPY', 'BIT')

class Rom:
    def __init__(self, d):
        if len(d) % 1024 == 512: d = d[512:]
        self.d = d
        def score(o, k):
            h = d[o:o + 0x40]
            s = 4 if (h[0x1C] | h[0x1D] << 8) ^ (h[0x1E] | h[0x1F] << 8) == 0xFFFF else 0
            s += 2 if h[0x15] & 1 == k else 0
            return s + (1 if h[0x3D] & 0x80 else -4)
        self.sa1 = d[0x7FD5] == 0x23 and d[0x7FD6] >> 4 == 3
        self.copies = []                    # (RAM address, ROM offset, length)
        self.hi = len(d) >= 0x10000 and score(0xFFC0, 1) > score(0x7FC0, 0)
    def off(self, a):
        """ROM offset of a 24-bit address, None if it is not ROM"""
        b, l = a >> 16, a & 0xFFFF
        for ram, o, n in self.copies:
            if ram <= a < ram + n: return o + a - ram
        lb = b & 0x7F
        if self.sa1:                        # with the four 1 MB banks where they are after a reset
            if b >= 0xC0: o = (b & 0x3F) << 16 | l
            elif lb >= 0x40 or l < 0x8000: return None
            else: o = (b >> 7) << 21 | lb << 15 | (l & 0x7FFF)
            return o & (len(self.d) - 1)
        if b in (0x7E, 0x7F): return None
        if lb < 0x40 and l < 0x8000: return None
        if self.hi: o = (b & 0x3F) << 16 | l
        else:
            if l < 0x8000 and lb >= 0x70: return None
            o = lb << 15 | (l & 0x7FFF)
        size = len(self.d)
        if o >= size:                       # mirror like the cartridge does
            base, mask = 0, 1 << 23
            while o >= size:
                while not o & mask: mask >>= 1
                o -= mask
                if size > mask: size -= mask; base += mask
                mask >>= 1
            o += base
        return o
    def b(self, a):
        o = self.off(a)
        return None if o is None else self.d[o]
    def operand(self, a, n):
        v = 0
        for i in range(n):
            t = self.b((a & 0xFF0000) | (a + 1 + i & 0xFFFF))
            if t is None: return None
            v |= t << (8 * i)
        return v

class Ins:
    __slots__ = ('a', 'mx', 'op', 'name', 'mode', 'o', 'len', 'next', 'nmx', 'kind', 't', 'long')

def decode(rom, a, mx):
    op = rom.b(a)
    if op is None: return None
    i = Ins()
    i.a, i.mx, i.op = a, mx, op
    i.name, i.mode = OPS[op]
    n = oplen(op, mx >> 1, mx & 1)
    i.o = rom.operand(a, n)
    if i.o is None: return None
    i.len = n + 1
    bank = a & 0xFF0000
    i.next = bank | (a + i.len & 0xFFFF)
    i.nmx, i.kind, i.t = mx, 'seq', None
    nm = i.name
    if nm in ('BRK', 'COP', 'WDM', 'STP'): return None      # never in real game code
    if nm == 'SEP': i.nmx = mx | i.o >> 4 & 3
    elif nm == 'REP': i.nmx = mx & ~(i.o >> 4 & 3)
    elif nm in BRANCH:
        i.kind = 'jump' if nm == 'BRA' else 'cond'
        i.t = bank | (i.next + (i.o ^ 0x80) - 0x80 & 0xFFFF)
    elif nm == 'BRL': i.kind, i.t = 'jump', bank | (i.next + i.o & 0xFFFF)
    elif nm == 'JMP': i.kind, i.t = 'jump', bank | i.o
    elif nm == 'JML': i.kind, i.t = 'jump', i.o
    elif nm == 'JSR': i.kind, i.t = 'call', bank | i.o
    elif nm == 'JSL': i.kind, i.t = 'call', i.o
    elif nm == 'JSRX': i.kind = 'icall'
    elif nm in ('JMPI', 'JMPX', 'JMLI', 'RTS', 'RTL', 'RTI'): i.kind = 'dyn'
    elif nm in ('PLP', 'XCE'): i.kind = 'flags'
    elif nm == 'WAI': i.kind = 'wait'
    return i

def frame_wait(ins, i):
    """LDA m / CMP m / BEQ back to the LDA: waits for an interrupt to change m between the two.
    Interrupts are only taken at block starts, so the CMP has to be one or the loop never ends."""
    if i is None or i.name not in ('LDA', 'LDX', 'LDY') or i.mode not in ('dp', 'abs', 'abl'): return None
    j = ins.get((i.next, i.nmx))
    if j is None or j.name != {'LDA': 'CMP', 'LDX': 'CPX', 'LDY': 'CPY'}[i.name] or (j.mode, j.o) != (i.mode, i.o): return None
    b = ins.get((j.next, j.nmx))
    if b is None or b.name != 'BEQ' or b.t != i.a: return None
    if i.mode == 'dp': return 'c->dp < 0x1F00 && ' if not SA1 else SHARED_DP + ' && '
    return '' if (i.o < 0x2000 if i.mode == 'abs' else i.o >> 17 == 0x3F) else None

def analyse(rom, roots):
    ins, leaders, work = {}, set(), list(roots)
    def go(a, mx):
        leaders.add((a, mx)); work.append((a, mx))
    while work:
        k = work.pop()
        while k not in ins:
            i = decode(rom, *k)
            ins[k] = i
            if i is None: break
            if i.kind == 'cond': go(i.t, i.mx)
            elif i.kind == 'jump': go(i.t, i.mx); break
            elif i.kind == 'call': go(i.t, i.mx); go(i.next, i.mx); break
            elif i.kind == 'icall': go(i.next, i.mx); break
            elif i.kind == 'wait': go(i.next, i.mx); break
            elif i.kind in ('dyn', 'flags'): break
            k = (i.next, i.nmx)
    ins = {k: i for k, i in ins.items() if i}
    leaders.update((i.next, i.nmx) for i in ins.values() if frame_wait(ins, i) is not None)
    leaders.update(k for k, i in ins.items() if i.name in ('MVN', 'MVP'))      # a long copy goes on after an interrupt
    leaders.update((i.next, i.nmx) for i in ins.values() if i.kind in ('seq', 'cond') and (i.a ^ i.next) >> 12)   # falls into the next chunk
    # a given entry only needs a way in from outside if no other instruction falls into it
    inner = {(i.next, i.nmx) for i in ins.values() if i.kind in ('seq', 'cond')}
    leaders.update(k for k in roots if k not in inner)
    return ins, leaders

def flag_c(i):
    """SEP/REP with everything known"""
    o, up = i.o, i.name == 'SEP'
    s = 'CY(6); '
    if o & 0x80: s += 'c->n = %s; ' % ('0x8000' if up else '0')
    if o & 0x02: s += 'c->z = %d; ' % (not up)
    for bit, r in ((0x40, 'v'), (8, 'd'), (4, 'i'), (1, 'c')):
        if o & bit: s += 'c->%s = %d; ' % (r, up)
    if i.nmx != i.mx:
        s += 'c->mx = %d; ' % i.nmx
        if i.nmx & 1 and not i.mx & 1: s += 'c->x &= 0xFF; c->y &= 0xFF; '
    if o & 4 and not up: s += 'if (c->irq) cpu_break(c); '
    return s

def idle_loop(ins, i):
    """a taken backwards branch over nothing but loads and compares of plain memory only ends
    when an interrupt changes that memory: the rest of the time slice can be skipped"""
    if i.t is None or i.t > i.a or i.a - i.t > 24: return None
    if i.t == i.a: return ''
    if frame_wait(ins, ins.get((i.t, i.mx))) is not None: return None      # skips at its CMP instead
    k, cond = (i.t, i.mx), ''
    i.long = SA1
    while k[0] < i.a:
        j = ins.get(k)
        if j is not None and SA1 and j.kind == 'cond' and not i.t <= j.t <= i.a: k = (j.next, j.nmx); continue
        if j is None or j.kind != 'seq': return None
        if j.name == 'NOP': pass
        elif j.name == 'AND' and k[0] != i.t and j.mode == 'immM': pass
        elif j.name not in PURE: return None
        elif j.mode == 'dp': cond = 'c->dp < 0x1F00' if not SA1 else SHARED_DP
        elif SA1 and j.mode == 'abl' and 0x3000 <= j.o < 0x37FF: pass
        elif SA1 and j.mode == 'abs' and 0x3000 <= j.o < 0x37FF: pass
        elif SA1 and j.mode == 'abs' and j.o == 0x4212:         # a long wait only when it is for the vertical blank
            if not ((j.name == 'LDA' and i.name in ('BMI', 'BPL')) or (j.name == 'BIT' and i.name in ('BNE', 'BEQ'))) or j.next != i.a: i.long = False
            elif j.name == 'BIT': i.long = '!(c->a & 0x7F)'
        elif j.mode == 'abs' and j.o < 0x2000: pass
        elif j.mode == 'abl' and j.o >> 17 == 0x3F: pass
        elif j.mode in ('immM', 'immX'): pass
        else: return None
        k = (j.next, j.nmx)
    return cond if k == (i.a, i.mx) else None

def gen_chunk(rom, ins, leaders, cid, keys, sa1cpu=False):
    bank = cid << 12 & 0xFF0000
    inch = set(keys)
    def lbl(k): return 'L%04X_%d' % (k[0] & 0xFFFF, k[1])
    def go(a, mx):
        if (a, mx) in inch: return 'goto %s;' % lbl((a, mx))
        s = 'c->pc = 0x%04X; ' % (a & 0xFFFF)
        if a & 0xFF0000 != bank: s += 'c->pb = 0x%06X; ' % (a & 0xFF0000)
        return '{ %sreturn 1; }' % s
    dyn = 'if ((c->pb >> 12 | c->pc >> 12) == 0x%03X) goto D; return 1;' % cid
    fc = '6' if sa1cpu else 'c->hs' if bank & 0x800000 else '8'
    L = ['int %s_%03X(Cpu *c) {' % ('sc' if sa1cpu else 'rc', cid)]
    for ram, o, n in rom.copies:
        if ram >> 12 == cid and not sa1cpu: L.append(' if (memcmp(c->rd[0x%X] + 0x%X, g_rom + 0x%X, %d)) return 0;' % (ram >> 13, ram & 0x1FFF, o, n))
    L += [' D: switch ((c->pc & 0xFFF) << 2 | c->mx) {']
    ent = sorted(k for k in keys if k in leaders)
    for k in ent: L.append('  case 0x%X: goto %s;' % ((k[0] & 0xFFF) << 2 | k[1], lbl(k)))
    L.append('  default: return 0; }')
    done = set()
    for start in ent + sorted(keys):
        k = start
        first = True
        while True:
            if k in done:
                if not first: L.append(' ' + go(*k))
                break
            if k not in inch:
                if not first: L.append(' ' + go(*k))
                break
            first = False
            done.add(k)
            i = ins[k]
            L.append('%s: __attribute__((unused));' % lbl(k))
            if k in leaders: L.append(' if (c->budget <= 0) { c->pc = 0x%04X; return 1; }' % (k[0] & 0xFFFF))
            s = ' { CY(%d * %s); ' % (i.len, fc)
            ic = INTERNAL.get(i.name, 0)
            cy = 'CY(%d); ' % (6 * ic) if ic else ''
            nxt16, end = i.next & 0xFFFF, None
            if i.kind == 'seq':
                if i.name in ('SEP', 'REP'): s += flag_c(i)
                elif i.name in ('MVN', 'MVP'):
                    s = ' { do { CY(%d * %s); %s if (c->budget <= 0 && c->a != 0xFFFF) { c->pc = 0x%04X; return 1; } } while (c->a != 0xFFFF);' % (
                        i.len, fc, '{ ' + emit(i.op, '0x%Xu' % i.o, i.mx >> 1, i.mx & 1) + ' }', i.a & 0xFFFF)
                else: s += emit(i.op, '0x%Xu' % i.o, i.mx >> 1, i.mx & 1, '0x%Xu' % nxt16)
                fw = frame_wait(ins, i)
                if fw is not None: s += ' if (%sc->budget > 0) IDLE();' % fw
            elif i.kind in ('cond', 'jump'):
                idle = idle_loop(ins, i)
                skip = ''
                if idle is not None:
                    w = getattr(i, 'long', False)
                    w = 'IDLE();' if not w or idle == '' and i.t == i.a else 'IDLE_LONG();' if w is True else 'if (%s) IDLE_LONG(); else IDLE();' % w
                    skip = 'if (%sc->budget > 0) { %s } ' % (idle + ' && ' if idle else '', w)
                body = '%s%s%s' % ('CY(6); ' if i.name in BRANCH else cy, skip, go(i.t, i.mx))
                if i.kind == 'jump': s += body; end = True
                else: s += 'if (%s) { %s }' % (BRANCH[i.name], body)
            elif i.kind == 'call':
                s += cy + ('PUSH8(0x%02X); ' % (bank >> 16) if i.name == 'JSL' else '')
                s += 'PUSH16(0x%04X); %s' % (nxt16 - 1 & 0xFFFF, go(i.t, i.mx)); end = True
            elif i.kind == 'icall':
                s += cy + 'PUSH16(0x%04X); c->pc = cpu_rd16k(c, (0x%Xu + c->x) & 0xFFFF); %s' % (nxt16 - 1 & 0xFFFF, i.o, dyn); end = True
            elif i.kind == 'wait': s += cy + 'c->waiting = 1; c->pc = 0x%04X; return 1;' % nxt16; end = True
            elif i.kind == 'flags':
                s += emit(i.op, '0', i.mx >> 1, i.mx & 1) + ' c->pc = 0x%04X; %sgoto D;' % (nxt16, 'if (c->e) return 1; ' if i.name == 'XCE' else ''); end = True
                if nxt16 >> 12 != cid & 15: s = s.replace('goto D;', 'return 1;')
            else:
                n = i.name
                s += cy
                if n == 'JMPI': s += 'c->pc = rd16z(c, 0x%Xu); ' % i.o
                elif n == 'JMPX': s += 'c->pc = cpu_rd16k(c, (0x%Xu + c->x) & 0xFFFF); ' % i.o
                elif n == 'JMLI': s += 'u32 t = rd24z(c, 0x%Xu); c->pc = t & 0xFFFF; c->pb = t & 0xFF0000; ' % i.o
                elif n == 'RTS': s += 'c->pc = (PULL16(c) + 1) & 0xFFFF; '
                elif n == 'RTL': s += 'c->pc = (PULL16(c) + 1) & 0xFFFF; c->pb = PULL8(c) << 16; '
                elif n == 'RTI': s += 'cpu_setp(c, PULL8(c)); c->pc = PULL16(c); c->pb = PULL8(c) << 16; '
                s += dyn; end = True
            L.append(s + ' } // %s %s' % (i.name, i.mode))
            if end: break
            k = (i.next, i.nmx)
            if k not in ins:      # runs into bytes that are not code
                L.append(' c->pc = 0x%04X; return 1;' % (k[0] & 0xFFFF)); break
    L.append('}\n')
    return L

def write_chunks(rom, ins, leaders, out, prefix, nfiles):
    chunks = {}
    for k in ins: chunks.setdefault(k[0] >> 12, []).append(k)
    order = sorted(chunks, key=lambda c: -len(chunks[c]))
    files = [[] for _ in range(nfiles)]; load = [0] * nfiles
    for c in order:
        f = load.index(min(load)); files[f].append(c); load[f] += len(chunks[c])
    for n, cs in enumerate(files):
        L = ['// generated by recomp.py -- do not edit'] + ['#define SA1_CPU'] * (prefix == 'sc')
        L += ['#include "cpu.h"', 'u32 cpu_rd16k(Cpu *c, u32 a); extern u8 *g_rom;', '']
        for c in sorted(cs): L += gen_chunk(rom, ins, leaders, c, sorted(chunks[c]), prefix == 'sc')
        open(os.path.join(out, '%s_%02d.c' % (prefix, n)), 'w').write('\n'.join(L) + '\n')
    return chunks

def main():
    global SA1
    data = open(sys.argv[1], 'rb').read()
    out = sys.argv[2]
    rom = Rom(data)
    SA1 = rom.sa1
    roots, sroots = set(), set()
    for f in sys.argv[3:]:
        for line in open(f):
            p = line.split('#')[0].split()
            if len(p) == 2: roots.add((int(p[0], 16), int(p[1])))
            elif len(p) == 3 and p[2] == 'S': sroots.add((int(p[0], 16), int(p[1])))
            elif len(p) == 4 and p[0] == 'copy': rom.copies.append(tuple(int(x, 16) for x in p[1:]))
    def vec(o): return rom.b(o) | rom.b(o + 1) << 8
    for v in (0xFFEA, 0xFFEE): roots.add((vec(v), 0))
    ins, leaders = analyse(rom, roots)
    sins, sleaders = analyse(rom, sroots)
    os.makedirs(out, exist_ok=True)
    for f in os.listdir(out):
        if f.startswith('sc_'): os.remove(os.path.join(out, f))
    chunks = write_chunks(rom, ins, leaders, out, 'rc', FILES)
    schunks = write_chunks(rom, sins, sleaders, out, 'sc', FILES) if sins else {}
    L = ['// generated by recomp.py -- do not edit', '#include "cpu.h"']
    for p, t, cs in (('rc', 'g_chunks', chunks), ('sc', 'g_sa1_chunks', schunks)):
        L += ['int %s_%03X(Cpu *);' % (p, c) for c in sorted(cs)]
        L.append('int (*const %s[4096])(Cpu *) = {' % t)
        L += [' [0x%03X] = %s_%03X,' % (c, p, c) for c in sorted(cs)]
        L.append('};')
    L.append('const uint32_t g_rom_crc = 0x%08Xu;' % (zlib.crc32(rom.d) & 0xFFFFFFFF))
    L.append('const int g_recomp_blocks = %d;' % (len(leaders) + len(sleaders)))
    # host lockstep test only: every known instruction, bit 26 = block start
    L.append('#ifdef PPU_CHECK')
    for p, i, l in (('g_', ins, leaders), ('g_sa1_', sins, sleaders)):
        L.append('const uint32_t %sins_list[] = {%s};\nconst int %sins_count = %d;' % (
            p, ','.join('0x%X' % (k[0] << 2 | k[1] | (1 << 26 if k in l else 0)) for k in i) or '0', p, len(i)))
    L.append('#endif')
    open(os.path.join(out, 'rc_dispatch.c'), 'w').write('\n'.join(L) + '\n')
    print('%s, %d entries given, %d instructions in %d blocks, %d chunks, crc %08X' % (
        'SA-1' if SA1 else 'HiROM' if rom.hi else 'LoROM', len(roots), len(ins), len(leaders), len(chunks), zlib.crc32(rom.d) & 0xFFFFFFFF))
    if SA1: print('SA-1 CPU: %d entries given, %d instructions in %d blocks, %d chunks' % (len(sroots), len(sins), len(sleaders), len(schunks)))

if __name__ == '__main__':
    main()
