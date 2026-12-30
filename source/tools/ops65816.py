#!/usr/bin/env python3
"""65816 opcode table and C emitter, the single description of every opcode.
Run as a script it writes the interpreter: ops65816.py OUT/interp_gen.h"""
import sys

T = '''
BRK s8|ORA indx|COP s8|ORA sr|TSB dp|ORA dp|ASL dp|ORA indl|PHP -|ORA immM|ASL A|PHD -|TSB abs|ORA abs|ASL abs|ORA abl
BPL rel|ORA indy|ORA ind|ORA sriy|TRB dp|ORA dpx|ASL dpx|ORA indly|CLC -|ORA absy|INC A|TCS -|TRB abs|ORA absx|ASL absx|ORA ablx
JSR abs|AND indx|JSL abl|AND sr|BIT dp|AND dp|ROL dp|AND indl|PLP -|AND immM|ROL A|PLD -|BIT abs|AND abs|ROL abs|AND abl
BMI rel|AND indy|AND ind|AND sriy|BIT dpx|AND dpx|ROL dpx|AND indly|SEC -|AND absy|DEC A|TSC -|BIT absx|AND absx|ROL absx|AND ablx
RTI -|EOR indx|WDM s8|EOR sr|MVP mv|EOR dp|LSR dp|EOR indl|PHA -|EOR immM|LSR A|PHK -|JMP abs|EOR abs|LSR abs|EOR abl
BVC rel|EOR indy|EOR ind|EOR sriy|MVN mv|EOR dpx|LSR dpx|EOR indly|CLI -|EOR absy|PHY -|TCD -|JML abl|EOR absx|LSR absx|EOR ablx
RTS -|ADC indx|PER rell|ADC sr|STZ dp|ADC dp|ROR dp|ADC indl|PLA -|ADC immM|ROR A|RTL -|JMPI abs|ADC abs|ROR abs|ADC abl
BVS rel|ADC indy|ADC ind|ADC sriy|STZ dpx|ADC dpx|ROR dpx|ADC indly|SEI -|ADC absy|PLY -|TDC -|JMPX abs|ADC absx|ROR absx|ADC ablx
BRA rel|STA indx|BRL rell|STA sr|STY dp|STA dp|STX dp|STA indl|DEY -|BIT immM|TXA -|PHB -|STY abs|STA abs|STX abs|STA abl
BCC rel|STA indy|STA ind|STA sriy|STY dpx|STA dpx|STX dpy|STA indly|TYA -|STA absy|TXS -|TXY -|STZ abs|STA absx|STZ absx|STA ablx
LDY immX|LDA indx|LDX immX|LDA sr|LDY dp|LDA dp|LDX dp|LDA indl|TAY -|LDA immM|TAX -|PLB -|LDY abs|LDA abs|LDX abs|LDA abl
BCS rel|LDA indy|LDA ind|LDA sriy|LDY dpx|LDA dpx|LDX dpy|LDA indly|CLV -|LDA absy|TSX -|TYX -|LDY absx|LDA absx|LDX absy|LDA ablx
CPY immX|CMP indx|REP s8|CMP sr|CPY dp|CMP dp|DEC dp|CMP indl|INY -|CMP immM|DEX -|WAI -|CPY abs|CMP abs|DEC abs|CMP abl
BNE rel|CMP indy|CMP ind|CMP sriy|PEI dp|CMP dpx|DEC dpx|CMP indly|CLD -|CMP absy|PHX -|STP -|JMLI abs|CMP absx|DEC absx|CMP ablx
CPX immX|SBC indx|SEP s8|SBC sr|CPX dp|SBC dp|INC dp|SBC indl|INX -|SBC immM|NOP -|XBA -|CPX abs|SBC abs|INC abs|SBC abl
BEQ rel|SBC indy|SBC ind|SBC sriy|PEA abs|SBC dpx|INC dpx|SBC indly|SED -|SBC absy|PLX -|XCE -|JSRX abs|SBC absx|INC absx|SBC ablx
'''
OPS = [tuple(e.split()) for line in T.strip().split('\n') for e in line.split('|')]
assert len(OPS) == 256

OPLEN = {'s8': 1, 'indx': 1, 'sr': 1, 'dp': 1, 'indl': 1, '-': 0, 'A': 0, 'abs': 2, 'abl': 3, 'rel': 1, 'indy': 1,
         'ind': 1, 'sriy': 1, 'dpx': 1, 'dpy': 1, 'indly': 1, 'absy': 2, 'absx': 2, 'ablx': 3, 'mv': 2, 'rell': 2}
STORES = ('STA', 'STX', 'STY', 'STZ')
RMW = ('ASL', 'LSR', 'ROL', 'ROR', 'INC', 'DEC', 'TSB', 'TRB')
BRANCH = {'BPL': '!(c->n & 0x8000)', 'BMI': '(c->n & 0x8000)', 'BVC': '!c->v', 'BVS': 'c->v', 'BCC': '!c->c',
          'BCS': 'c->c', 'BNE': 'c->z != 0', 'BEQ': 'c->z == 0', 'BRA': '1'}
# internal (6 clock) cycles of the opcodes that do not address memory through a mode
INTERNAL = {'XBA': 2, 'WAI': 2, 'STP': 2, 'PHA': 1, 'PHX': 1, 'PHY': 1, 'PHP': 1, 'PHD': 1, 'PHB': 1, 'PHK': 1,
            'PLA': 2, 'PLX': 2, 'PLY': 2, 'PLP': 2, 'PLD': 2, 'PLB': 2, 'RTS': 3, 'RTL': 2, 'RTI': 2, 'REP': 1, 'SEP': 1,
            'JSR': 1, 'JSL': 1, 'JSRX': 1, 'JMPX': 1, 'JMP': 0, 'JML': 0, 'JMPI': 0, 'JMLI': 0, 'PEA': 0, 'PER': 1,
            'BRK': 0, 'COP': 0, 'WDM': 0, 'MVN': 2, 'MVP': 2, 'BRL': 1}

def oplen(op, m, x):
    name, mode = OPS[op]
    if mode == 'immM': return 1 if m else 2
    if mode == 'immX': return 1 if x else 2
    return OPLEN[mode]

def width8(name, m, x):
    return x if name in ('LDX', 'LDY', 'STX', 'STY', 'CPX', 'CPY') else m

def ea(mode, o, x, write):
    """returns (statements, address expression, zero-bank access?)"""
    idx = 'c->x' if mode in ('absx',) else 'c->y'

    if mode == 'dp':   return 'DL();', '((c->dp + %s) & 0xFFFF)' % o, True
    if mode == 'dpx':  return 'CY(6); DL();', '((c->dp + %s + c->x) & 0xFFFF)' % o, True
    if mode == 'dpy':  return 'CY(6); DL();', '((c->dp + %s + c->y) & 0xFFFF)' % o, True
    if mode == 'abs':  return '', '(c->db | %s)' % o, False
    if mode == 'abl':  return '', '%s' % o, False
    if mode == 'ablx': return '', '((%s + c->x) & 0xFFFFFF)' % o, False
    if mode in ('absx', 'absy'):
        p = 'CY(6);' if write or not x else 'if (((%s & 0xFF) + %s) >> 8) CY(6);' % (o, idx)
        return p, '((c->db + %s + %s) & 0xFFFFFF)' % (o, idx), False
    if mode == 'ind':  return 'DL(); u32 p = rd16z(c, (c->dp + %s) & 0xFFFF);' % o, '(c->db | p)', False
    if mode == 'indx': return 'CY(6); DL(); u32 p = rd16z(c, (c->dp + %s + c->x) & 0xFFFF);' % o, '(c->db | p)', False
    if mode == 'indy':
        p = 'CY(6);' if write or not x else 'if (((p & 0xFF) + c->y) >> 8) CY(6);'
        return 'DL(); u32 p = rd16z(c, (c->dp + %s) & 0xFFFF); %s' % (o, p), '((c->db + p + c->y) & 0xFFFFFF)', False
    if mode == 'indl':  return 'DL(); u32 p = rd24z(c, (c->dp + %s) & 0xFFFF);' % o, 'p', False
    if mode == 'indly': return 'DL(); u32 p = rd24z(c, (c->dp + %s) & 0xFFFF);' % o, '((p + c->y) & 0xFFFFFF)', False
    if mode == 'sr':    return 'CY(6);', '((c->sp + %s) & 0xFFFF)' % o, True
    if mode == 'sriy':
        return 'CY(12); u32 p = rd16z(c, (c->sp + %s) & 0xFFFF);' % o, '((c->db + p + c->y) & 0xFFFFFF)', False
    raise ValueError(mode)

def emit(op, o, m, x, npc=None):
    """C statements for a non control-flow opcode. o = operand expression, npc = next pc expression.
    Opcode-fetch clocks are charged by the caller; internal and data clocks here."""
    name, mode = OPS[op]
    w8 = width8(name, m, x)
    b = '8' if w8 else '16'
    # value operand
    if name in ('ORA', 'AND', 'EOR', 'ADC', 'SBC', 'CMP', 'CPX', 'CPY', 'LDA', 'LDX', 'LDY', 'BIT'):
        if mode in ('immM', 'immX'): pre, val = '', o
        else:
            pre, a, z = ea(mode, o, x, False)
            val = 'rd%s%s(c, %s)' % (b, 'z' if z else '', a)
        s = '%s u32 t = %s; ' % (pre, val)
        if name in ('LDX', 'LDY'): s += 'c->%s = t; NZ%s(t);' % (name[2].lower(), b)
        elif name == 'LDA': s += ('c->a = (c->a & 0xFF00) | t; NZ8(t);' if w8 else 'c->a = t; NZ16(t);')
        elif name == 'ORA': s += 'c->a |= t; NZ%s(c->a);' % b
        elif name == 'EOR': s += 'c->a ^= t; NZ%s(c->a);' % b
        elif name == 'AND': s += ('c->a &= t | 0xFF00; NZ8(c->a);' if w8 else 'c->a &= t; NZ16(c->a);')
        elif name in ('ADC', 'SBC'): s += 'do_%s%s(c, t);' % (name.lower(), b)
        elif name in ('CMP', 'CPX', 'CPY'): s += 'CMP%s(c->%s, t);' % (b, {'CMP': 'a', 'CPX': 'x', 'CPY': 'y'}[name])
        elif name == 'BIT':
            s += 'c->z = c->a & t;' if not w8 else 'c->z = c->a & t & 0xFF;'
            if mode != 'immM':
                s += ' c->n = t << 8; c->v = t >> 6 & 1;' if w8 else ' c->n = t; c->v = t >> 14 & 1;'
        return s
    if name in STORES:
        pre, a, z = ea(mode, o, x, True)
        v = {'STA': 'c->a', 'STX': 'c->x', 'STY': 'c->y', 'STZ': '0'}[name]
        return '%s wr%s%s(c, %s, %s);' % (pre, b, 'z' if z else '', a, v)
    if name in RMW:
        top, mask = ('7', '0xFF') if w8 else ('15', '0xFFFF')
        f = {'ASL': 'c->c = t >> %s & 1; t = t << 1 & %s;' % (top, mask),
             'LSR': 'c->c = t & 1; t >>= 1;',
             'ROL': 'u32 k = t >> %s & 1; t = (t << 1 | c->c) & %s; c->c = k;' % (top, mask),
             'ROR': 'u32 k = t & 1; t = t >> 1 | c->c << %s; c->c = k;' % top,
             'INC': 't = (t + 1) & %s;' % mask, 'DEC': 't = (t - 1) & %s;' % mask,
             'TSB': 'c->z = c->a & t; t |= c->a & %s;' % mask, 'TRB': 'c->z = c->a & t; t &= ~c->a;'}[name]
        if name in ('TSB', 'TRB') and w8: f = f.replace('c->z = c->a & t;', 'c->z = c->a & t & 0xFF;')
        nz = '' if name in ('TSB', 'TRB') else ' NZ%s(t);' % b
        if mode == 'A':
            return 'CY(6); u32 t = c->a%s; %s%s %s' % (' & 0xFF' if w8 else '', f, nz,
                    'c->a = (c->a & 0xFF00) | t;' if w8 else 'c->a = t;')
        pre, a, z = ea(mode, o, x, True)
        zz = 'z' if z else ''
        return '%s u32 a = %s; u32 t = rd%s%s(c, a); CY(6); %s%s wr%s%s(c, a, t);' % (pre, a, b, zz, f, nz, b, zz)
    s = 'CY(%d); ' % (6 * INTERNAL.get(name, 1)) if INTERNAL.get(name, 1) else ''
    mb, xb = '8' if m else '16', '8' if x else '16'
    xm = '0xFF' if x else '0xFFFF'
    seta = (lambda e: 'u32 t = %s; ' % e + ('c->a = (c->a & 0xFF00) | (t & 0xFF); NZ8(t);' if m else 'c->a = t; NZ16(t);'))
    setr = (lambda r, e: 'u32 t = (%s) & %s; c->%s = t; NZ%s(t);' % (e, xm, r, xb))
    R = {
        'CLC': 'c->c = 0;', 'SEC': 'c->c = 1;', 'CLV': 'c->v = 0;', 'CLD': 'c->d = 0;', 'SED': 'c->d = 1;',
        'SEI': 'c->i = 1;', 'CLI': 'c->i = 0; if (c->irq) cpu_break(c);', 'NOP': ';', 'WDM': ';',
        'TAX': setr('x', 'c->a'), 'TAY': setr('y', 'c->a'), 'TXY': setr('y', 'c->x'), 'TYX': setr('x', 'c->y'),
        'TSX': setr('x', 'c->sp'), 'INX': setr('x', 'c->x + 1'), 'INY': setr('y', 'c->y + 1'),
        'DEX': setr('x', 'c->x - 1'), 'DEY': setr('y', 'c->y - 1'),
        'TXA': seta('c->x'), 'TYA': seta('c->y'), 'TXS': 'c->sp = c->x;', 'TCS': 'c->sp = c->a;',
        'TSC': 'c->a = c->sp; NZ16(c->a);', 'TCD': 'c->dp = c->a; NZ16(c->a);', 'TDC': 'c->a = c->dp; NZ16(c->a);',
        'XBA': 'c->a = (c->a >> 8 | c->a << 8) & 0xFFFF; NZ8(c->a);',
        'PHA': 'PUSH%s(c->a);' % mb, 'PHX': 'PUSH%s(c->x);' % xb, 'PHY': 'PUSH%s(c->y);' % xb,
        'PHP': 'PUSH8(cpu_getp(c));', 'PHD': 'PUSH16(c->dp);', 'PHB': 'PUSH8(c->db >> 16);', 'PHK': 'PUSH8(c->pb >> 16);',
        'PLA': seta('PULL%s(c)' % mb), 'PLX': setr('x', 'PULL%s(c)' % xb), 'PLY': setr('y', 'PULL%s(c)' % xb),
        'PLD': 'c->dp = PULL16(c); NZ16(c->dp);', 'PLB': 'u32 t = PULL8(c); c->db = t << 16; NZ8(t);',
        'PLP': 'cpu_setp(c, PULL8(c));',
        'REP': 'cpu_setp(c, cpu_getp(c) & ~(u32)(%s));' % o, 'SEP': 'cpu_setp(c, cpu_getp(c) | (%s));' % o,
        'PEA': 'PUSH16(%s);' % o, 'PEI': 'DL(); u32 t = rd16z(c, (c->dp + %s) & 0xFFFF); PUSH16(t);' % o,
        'PER': 'PUSH16((%s + %s) & 0xFFFF);' % (npc, o),
        'XCE': 'u32 t = c->c; c->c = c->e; c->e = t; if (t) { c->mx = 3; c->x &= 0xFF; c->y &= 0xFF; c->sp = 0x100 | (c->sp & 0xFF); }',
    }
    if name == 'PEI': s = ''
    if name in ('MVN', 'MVP'):
        st = '+' if name == 'MVN' else '-'
        # one byte per execution; the caller repeats the instruction while A != FFFF
        return (s + 'c->db = (%s & 0xFF) << 16; u32 t = rd8(c, (%s >> 8) << 16 | c->x); wr8(c, c->db | c->y, t); '
                'c->x = (c->x %s 1) & %s; c->y = (c->y %s 1) & %s; c->a = (c->a - 1) & 0xFFFF;') % (o, o, st, xm, st, xm)
    return s + R[name]

def interp():
    L = ['// generated by ops65816.py -- do not edit']
    for mx in range(4):
        m, x = mx >> 1, mx & 1
        L.append('static void interp_mx%d(Cpu *c) {' % mx)
        L.append(' u32 fc = c->pb & 0x800000 ? c->hs : SLOWROM; u32 op = ifetch(c, c->pc); u32 o = 0; u32 pc = c->pc;')
        L.append(' switch (op) {')
        for op in range(256):
            name, mode = OPS[op]
            n = oplen(op, m, x)
            f = {0: '', 1: 'o = ifetch(c, (pc + 1) & 0xFFFF);', 2: 'o = ifetch(c, (pc + 1) & 0xFFFF) | ifetch(c, (pc + 2) & 0xFFFF) << 8;',
                 3: 'o = ifetch(c, (pc + 1) & 0xFFFF) | ifetch(c, (pc + 2) & 0xFFFF) << 8 | ifetch(c, (pc + 3) & 0xFFFF) << 16;'}[n]
            s = ' case 0x%02X: { %s CY(%d * fc); c->pc = (pc + %d) & 0xFFFF; ' % (op, f, n + 1, n + 1)
            ic = INTERNAL.get(name, 0)
            cy = 'CY(%d); ' % (6 * ic) if ic else ''
            if name in BRANCH:
                s += 'if (%s) { CY(6); c->pc = (c->pc + (s32)(int8_t)o) & 0xFFFF; }' % BRANCH[name]
            elif name == 'BRL': s += cy + 'c->pc = (c->pc + o) & 0xFFFF;'
            elif name == 'JMP': s += 'c->pc = o;'
            elif name == 'JML': s += 'c->pc = o & 0xFFFF; c->pb = o & 0xFF0000;'
            elif name == 'JMPI': s += 'c->pc = rd16z(c, o);'
            elif name == 'JMPX': s += cy + 'c->pc = cpu_rd16k(c, (o + c->x) & 0xFFFF);'
            elif name == 'JMLI': s += 'u32 t = rd24z(c, o); c->pc = t & 0xFFFF; c->pb = t & 0xFF0000;'
            elif name == 'JSR': s += cy + 'PUSH16((c->pc - 1) & 0xFFFF); c->pc = o;'
            elif name == 'JSRX': s += cy + 'PUSH16((c->pc - 1) & 0xFFFF); c->pc = cpu_rd16k(c, (o + c->x) & 0xFFFF);'
            elif name == 'JSL': s += cy + 'PUSH8(c->pb >> 16); PUSH16((c->pc - 1) & 0xFFFF); c->pc = o & 0xFFFF; c->pb = o & 0xFF0000;'
            elif name == 'RTS': s += cy + 'c->pc = (PULL16(c) + 1) & 0xFFFF;'
            elif name == 'RTL': s += cy + 'c->pc = (PULL16(c) + 1) & 0xFFFF; c->pb = PULL8(c) << 16;'
            elif name == 'RTI': s += cy + 'cpu_setp(c, PULL8(c)); c->pc = PULL16(c); if (!c->e) c->pb = PULL8(c) << 16;'
            elif name == 'BRK': s += 'cpu_soft_int(c, c->e ? 0xFFFE : 0xFFE6);'
            elif name == 'COP': s += 'cpu_soft_int(c, c->e ? 0xFFF4 : 0xFFE4);'
            elif name == 'WAI': s += cy + 'c->waiting = 1;'
            elif name == 'STP': s += cy + 'c->stopped = 1;'
            elif name in ('MVN', 'MVP'): s += emit(op, 'o', m, x) + ' if (c->a != 0xFFFF) c->pc = pc;'
            else: s += emit(op, 'o', m, x, 'c->pc')
            L.append(s + ' break; }')
        L.append(' }\n}')
    return '\n'.join(L) + '\n'

if __name__ == '__main__':
    open(sys.argv[1], 'w').write(interp())
