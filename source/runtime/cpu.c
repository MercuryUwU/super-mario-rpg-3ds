// 65816: memory access, decimal mode, interrupts, interpreter and dispatch to the recompiled code.
#include <stddef.h>
#include "cpu.h"

int g_force_interp;
void (*g_unknown_hook)(Cpu *c);

u8 cpu_rd8(Cpu *c, u32 a) {
    const u8 *p = c->rd[a >> 13];
    if (LIKELY(p != NULL)) { c->budget -= c->cost[a >> 13]; return p[a & 0x1FFF]; }
    return c->io_read(c, a);
}
void cpu_wr8(Cpu *c, u32 a, u32 v) {
    u8 *p = c->wr[a >> 13];
    if (LIKELY(p != NULL)) { c->budget -= c->cost[a >> 13]; p[a & 0x1FFF] = (u8)v; return; }
    c->io_write(c, a, (u8)v);
}
u32 cpu_rd16_slow(Cpu *c, u32 a, u32 b) { u32 l = cpu_rd8(c, a); return l | (u32)cpu_rd8(c, b) << 8; }
void cpu_wr16_slow(Cpu *c, u32 a, u32 b, u32 v) { cpu_wr8(c, a, v & 0xFF); cpu_wr8(c, b, v >> 8 & 0xFF); }
u32 cpu_rd16(Cpu *c, u32 a) {
    const u8 *p = c->rd[a >> 13];
    if (LIKELY(p != NULL && (a & 0x1FFF) != 0x1FFF)) {
        u16 v; c->budget -= 2 * c->cost[a >> 13]; memcpy(&v, p + (a & 0x1FFF), 2); return v;
    }
    return cpu_rd16_slow(c, a, (a + 1) & 0xFFFFFF);
}
void cpu_wr16(Cpu *c, u32 a, u32 v) {
    u8 *p = c->wr[a >> 13];
    if (LIKELY(p != NULL && (a & 0x1FFF) != 0x1FFF)) {
        u16 t = (u16)v; c->budget -= 2 * c->cost[a >> 13]; memcpy(p + (a & 0x1FFF), &t, 2); return;
    }
    cpu_wr16_slow(c, a, (a + 1) & 0xFFFFFF, v);
}
u8 cpu_rd8z(Cpu *c, u32 a) { return cpu_rd8(c, a); }
u32 cpu_rd16z(Cpu *c, u32 a) { return cpu_rd16_slow(c, a, (a + 1) & 0xFFFF); }
void cpu_wr8z(Cpu *c, u32 a, u32 v) { cpu_wr8(c, a, v); }
void cpu_wr16z(Cpu *c, u32 a, u32 v) { cpu_wr16_slow(c, a, (a + 1) & 0xFFFF, v); }
u32 cpu_rd16k(Cpu *c, u32 a) { return cpu_rd16_slow(c, c->pb | a, c->pb | ((a + 1) & 0xFFFF)); }

u32 cpu_adc_dec(Cpu *c, u32 a, u32 b, int bits) {
    s32 r = 0, cy = (s32)c->c;
    for (int s = 0; s < bits; s += 4) {
        s32 t = (s32)(a >> s & 15) + (s32)(b >> s & 15) + cy;
        if (s == bits - 4) {   // V comes from the sum before the last digit is adjusted
            s32 full = r | t << s;
            c->v = (u32)((s32)(~(a ^ b)) & ((s32)a ^ full)) >> (bits - 1) & 1;
        }
        if (t > 9) { t += 6; cy = 1; } else cy = 0;
        r |= (t & 15) << s;
    }
    c->c = (u32)cy;
    return (u32)r;
}
u32 cpu_sbc_dec(Cpu *c, u32 a, u32 b, int bits) {
    u32 mask = bits == 8 ? 0xFF : 0xFFFF;
    b ^= mask;
    s32 r = 0, cy = (s32)c->c;
    for (int s = 0; s < bits; s += 4) {
        s32 t = (s32)(a >> s & 15) + (s32)(b >> s & 15) + cy;
        if (s == bits - 4) {
            s32 full = r | t << s;
            c->v = (u32)((s32)(~(a ^ b)) & ((s32)a ^ full)) >> (bits - 1) & 1;
        }
        if (t <= 15) { t -= 6; cy = 0; } else cy = 1;
        r |= (t & 15) << s;
    }
    c->c = (u32)cy;
    return (u32)r & mask;
}

static inline u32 ifetch(Cpu *c, u32 pc) {
    u32 a = c->pb | pc;
    const u8 *p = c->rd[a >> 13];
    if (LIKELY(p != NULL)) return p[a & 0x1FFF];
    s32 b = c->budget; u32 v = c->io_read(c, a); c->budget = b;
    return v;
}
#include "interp_gen.h"

static inline u32 vector(Cpu *c, u32 vec) { return c->vector ? c->vector(c, vec) : cpu_rd16_slow(c, vec, vec + 1); }
static void enter_int(Cpu *c, u32 vec, int brk) {
    if (!c->e) PUSH8(c->pb >> 16);
    PUSH16(c->pc);
    PUSH8(c->e ? (cpu_getp(c) & ~0x10u) | (brk ? 0x10 : 0) : cpu_getp(c));
    c->i = 1; c->d = 0; c->pb = 0;
    c->pc = vector(c, vec);
}
void cpu_soft_int(Cpu *c, u32 vec) { enter_int(c, vec, 1); }

int cpu_take_interrupt(Cpu *c) {
    if (c->nmi) { c->nmi = 0; c->waiting = 0; CY(14); enter_int(c, c->e ? 0xFFFA : 0xFFEA, 0); return 1; }
    if (c->irq) {
        c->waiting = 0;
        if (!c->i) { CY(14); enter_int(c, c->e ? 0xFFFE : 0xFFEE, 0); return 1; }
    }
    return 0;
}

void cpu_reset(Cpu *c) {
    c->a = c->x = c->y = c->dp = c->db = c->pb = 0;
    c->sp = 0x1FF; c->z = 1; c->n = c->c = c->v = c->d = 0; c->i = 1; c->mx = 3; c->e = 1;
    c->waiting = c->stopped = c->nmi = c->irq = 0;
    c->hs = 8;
    c->pc = vector(c, 0xFFFC);
}

void cpu_interp(Cpu *c) {
    switch (c->mx) {
    case 0: interp_mx0(c); break;
    case 1: interp_mx1(c); break;
    case 2: interp_mx2(c); break;
    default: interp_mx3(c); break;
    }
    if (UNLIKELY(c->e)) c->sp = 0x100 | (c->sp & 0xFF);
}

int cpu_dispatch(Cpu *c) {
    if (g_force_interp || c->e || !c->chunks) return 0;
    int any = 0;
    do {
        int (*f)(Cpu *) = c->chunks[c->pb >> 12 | c->pc >> 12];
        if (!f || !f(c)) return any;
        any = 1;
    } while (c->budget > 0 && !c->waiting && !c->stopped);
    return 1;
}

#ifdef PPU_CHECK
// Lockstep test: the interpreter only stops where the recompiled code would, so a run of each
// must leave exactly the same machine behind.
#ifndef SA1_CPU
int g_no_idle_skip;
#endif
u8 *g_lock;                  // g_lock[pc24 << 2 | mx]: 1 = known, 2 = block start
static void lockstep_run(Cpu *c) {
    static int in; static u32 prev = ~0u;
    while (1) {
        u32 pc = c->pb | c->pc, k = c->e ? 0 : g_lock[pc << 2 | c->mx];
        if (k & 2) in = 1;
        else if (!k || pc - prev - 1 > 3) in = 0;
        if (c->budget <= 0 && (!in || (k & 2) || pc == prev)) return;
        if (c->waiting | c->stopped) { c->budget = 0; return; }
        prev = pc;
        cpu_interp(c);
        if (c->waiting) prev = ~0u;
    }
}
#endif

void cpu_run(Cpu *c) {
    if (c->nmi || c->irq) cpu_take_interrupt(c);
#ifdef PPU_CHECK
    if (g_lock) { lockstep_run(c); return; }
#endif
    while (c->budget > 0) {
        if (c->waiting | c->stopped) { c->budget = 0; return; }
        if (cpu_dispatch(c)) { if (c->budget <= 0) return; if (c->waiting | c->stopped) continue; }
        if (g_unknown_hook) g_unknown_hook(c);
        cpu_interp(c);
    }
}
