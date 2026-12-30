// SA-1: registers, memory map, DMA, arithmetic, timer. Behaviour as in bsnes; waits for a memory that the
// other CPU is using at the same moment are not modelled.
#include "snes.h"
#include "sa1.h"

int g_sa1; s64 sa1_idle_at = -1; Sa1 SA; Cpu C1;
#define R(a) SA.r[(a) & 0xFF]
#define R24(a) (u32)(R(a) | R((a) + 1) << 8 | R((a) + 2) << 16)
#define BWMASK (g_sram_size - 1)

static inline s64 sa1_now(void) { return cpu_now(&C1) / SA1_UNITS; }

// ------------------------------------------------------------------ memory map
static void map_rom(void) {
    int usual = 1;
    for (int i = 0; i < 4; i++) {
        int v = R(0x2220 + i) & 7;
        const u8 *hi = g_rom + ((u32)v << 20 & (g_rom_size - 1));
        if (v != i) usual = 0;
        for (u32 pg = 0; pg < 0x80; pg++) C1.rd[(0xC0u + (u32)i * 16) << 3 | pg] = (u8 *)hi + (pg << 13);
        const u8 *lo = R(0x2220 + i) & 0x80 ? hi : g_rom + ((u32)i << 20 & (g_rom_size - 1));
        u32 b0 = (i & 2 ? 0x80u : 0) | (i & 1 ? 0x20u : 0);
        for (u32 b = 0; b < 32; b++) for (u32 p = 4; p < 8; p++) C1.rd[(b0 + b) << 3 | p] = (u8 *)lo + (b << 15 | (p - 4) << 13);
    }
    C.chunks = usual ? g_chunks : NULL; C1.chunks = usual ? g_sa1_chunks : NULL;     // the translation expects the usual banks
    for (u32 pg = 0; pg < 2048; pg++) if ((pg >> 3 & 0x40) ? pg >= 0x600 : (pg & 7) >= 4) C.rd[pg] = C1.rd[pg];
}
static void map_bw(void) {
    u8 *m = g_sram + ((R(0x2224) & 0x1Fu) << 13 & BWMASK);
    u8 *s = R(0x2225) & 0x80 ? NULL : g_sram + ((R(0x2225) & 0x1Fu) << 13 & BWMASK);
    for (u32 b = 0; b < 256; b++) if (!(b & 0x40)) {
        C.rd[b << 3 | 3] = C.wr[b << 3 | 3] = m;
        C1.rd[b << 3 | 3] = C1.wr[b << 3 | 3] = s;
    }
}
static u8 io_read(Cpu *c, u32 a);
static void io_write(Cpu *c, u32 a, u8 v);
static u32 sa1_vector(Cpu *c, u32 vec) {
    (void)c;
    switch (vec & 0xF) {
    case 0xA: return R(0x2205) | R(0x2206) << 8;                // NMI
    case 0xE: return R(0x2207) | R(0x2208) << 8;                // IRQ
    case 0xC: return R(0x2203) | R(0x2204) << 8;                // reset
    }
    return g_rom[0x7F00 | (vec & 0xFF)] | g_rom[0x7F00 | ((vec + 1) & 0xFF)] << 8;
}
void sa1_map(void) {
    sa1_idle_at = -1; g_main_idle = 0;
    C1.ram = SA.iram; C1.io_read = io_read; C1.io_write = io_write; C1.vector = sa1_vector;
    for (u32 pg = 0; pg < 2048; pg++) {
        u32 b = pg >> 3, p = pg & 7;
        C1.rd[pg] = C1.wr[pg] = NULL; C1.cost[pg] = 6;
        if (!(b & 0x40) && p == 0) C1.rd[pg] = C1.wr[pg] = SA.iram;
        if (!(b & 0x40) && p == 3) C1.cost[pg] = 12;
        if (b >= 0x40 && b < 0x50) {
            C1.rd[pg] = C1.wr[pg] = C.rd[pg] = C.wr[pg] = g_sram + (pg << 13 & BWMASK);
            C1.cost[pg] = 12;
        }
    }
    map_rom(); map_bw();
}

// ------------------------------------------------------------------ interrupts
static int sa1_called;                                          // the SA-1 has just asked for the console's attention
static void irq_update(void) {
    u32 en = R(0x220A);
    C1.irq = (SA.sa1_irqfl && en & 0x80) || (SA.timer_irqfl && en & 0x40) || (SA.dma_irqfl && en & 0x20);
    if (C1.irq && (!C1.i || C1.waiting)) cpu_break(&C1);
}

// timer: counts dots (up to 341) and lines, or one long 18-bit number
static void timer_schedule(void) {
    u32 en = R(0x2210) & 3, h = (R(0x2212) | R(0x2213) << 8) & 0x1FF, v = (R(0x2214) | R(0x2215) << 8) & 0x1FF;
    SA.timer_at = -1;
    if (!en) return;
    s64 line = R(0x2210) & 0x80 ? 2048 : LINE_CLOCKS, all = line * (R(0x2210) & 0x80 ? 512 : FRAME_LINES);
    s64 period = en == 1 ? line : all, off = (en & 1 ? (s64)h * 4 : 0) + (en & 2 ? (s64)v * line : 0);
    if (off >= period) return;
    s64 now = sa1_now() - SA.timer0, k = now < off ? 0 : (now - off) / period + 1;
    SA.timer_at = SA.timer0 + off + k * period;
    cpu_break(&C1);
}

// ------------------------------------------------------------------ DMA
static void dma_done(void) { SA.dma_irqfl = 1; irq_update(); }
static void dma_normal(void) {
    u32 ctl = R(0x2230), n = R(0x2238) | R(0x2239) << 8, s = R24(0x2232), d = R24(0x2235), sd = ctl & 3;
    int bw = ctl & 4;
    for (u32 i = 0; i < n; i++, s = (s + 1) & 0xFFFFFF, d = (d + 1) & 0xFFFFFF) {
        u8 v = 0;
        if (sd == 0) { const u8 *p = C1.rd[s >> 13]; if ((s & 0x408000) == 0x8000 || s >= 0xC00000) v = p[s & 0x1FFF]; }
        else if (sd == 1) v = g_sram[s & BWMASK];
        else if (sd == 2) v = SA.iram[s & 0x7FF];
        if (bw) g_sram[d & BWMASK] = v; else SA.iram[d & 0x7FF] = v;
    }
    C1.budget -= (s32)n * (bw || sd == 1 ? 12 : 6);
    R(0x2232) = (u8)s; R(0x2233) = (u8)(s >> 8); R(0x2234) = (u8)(s >> 16);
    R(0x2235) = (u8)d; R(0x2236) = (u8)(d >> 8); R(0x2237) = (u8)(d >> 16);
    R(0x2238) = R(0x2239) = 0;
    dma_done();
}
static u32 dmacb(void) { u32 v = R(0x2231) & 3; return v > 2 ? 2 : v; }
u8 sa1_cc1_read(u32 a) {                                        // bitmap in BW-RAM -> tiles, one tile at a time through I-RAM
    u32 cb = dmacb(), size = R(0x2231) >> 2 & 7, dsa = R24(0x2232), dda = R24(0x2235), mask = (1u << (6 - cb)) - 1;
    if (size > 5) size = 5;
    a &= 0xFFFFF;
    if (!(a & mask)) {
        u32 tile = ((a - dsa) & BWMASK) >> (6 - cb), ty = tile >> size, tx = tile & ((1u << size) - 1);
        u32 bpp = 2u << (2 - cb), bpl = (8u << size) >> cb, src = dsa + ty * 8 * bpl + tx * bpp;
        for (u32 y = 0; y < 8; y++, src += bpl) {
            u64 data = 0; u8 out[8] = { 0 };
            for (u32 k = 0; k < bpp; k++) data |= (u64)g_sram[(src + k) & BWMASK] << (k * 8);
            for (int x = 7; x >= 0; x--) for (u32 k = 0; k < bpp; k++, data >>= 1) out[k] |= (u8)((data & 1) << x);
            for (u32 k = 0; k < bpp; k++) SA.iram[(dda + (y << 1) + ((k & 6) << 3) + (k & 1)) & 0x7FF] = out[k];
        }
    }
    return SA.iram[(dda + (a & mask)) & 0x7FF];
}
static void dma_cc2(void) {                                     // eight pixels from the registers -> one line of a tile
    const u8 *brf = &R(0x2240 + (SA.dma_line & 1) * 8);
    u32 cb = dmacb(), bpp = 2u << (2 - cb), a = R24(0x2235) & 0x7FF;
    a &= ~((1u << (7 - cb)) - 1);
    a += (SA.dma_line & 8) * bpp + (SA.dma_line & 7) * 2;
    for (u32 k = 0; k < bpp; k++) {
        u8 o = 0;
        for (int b = 0; b < 8; b++) o |= (u8)((brf[b] >> k & 1) << (7 - b));
        SA.iram[(a + ((k & 6) << 3) + (k & 1)) & 0x7FF] = o;
    }
    SA.dma_line = (SA.dma_line + 1) & 15;
}

// ------------------------------------------------------------------ registers
static void maths(void) {
    u32 ctl = R(0x2250);
    s32 a = (s16)SA.ma, b = (s16)SA.mb;
    if (ctl & 2) {                                              // running sum, 40 bits
        s64 v = SA.mr + (s64)a * b;
        SA.overflow = v < 0 || v >= (s64)1 << 40;
        SA.mr = v & (((s64)1 << 40) - 1);
        SA.mb = 0;
    } else if (!(ctl & 1)) { SA.mr = (u32)(a * b); SA.mb = 0; }
    else {                                                      // signed / unsigned, the remainder is never negative
        if (!SA.mb) SA.mr = 0;
        else {
            s32 d = SA.mb, q = a / d, r = a % d;
            if (r < 0) { r += d; q--; }
            SA.mr = (u32)r << 16 | (u16)q;
        }
        SA.ma = SA.mb = 0;
    }
}
static u32 vbr_read(u32 a) {
    const u8 *p = C1.rd[a >> 13];
    return p ? p[a & 0x1FFF] : (a & 0x40F800) == 0x3000 ? SA.iram[a & 0x7FF] : 0;
}
static u32 vbr_word(void) {
    return (vbr_read(SA.va) | vbr_read((SA.va + 1) & 0xFFFFFF) << 8 | vbr_read((SA.va + 2) & 0xFFFFFF) << 16) >> SA.vbit;
}
static void vbr_step(void) {
    u32 n = R(0x2258) & 15; if (!n) n = 16;
    n += SA.vbit; SA.va = (SA.va + (n >> 3)) & 0xFFFFFF; SA.vbit = n & 7;
}
u8 sa1_reg_read(u32 lo, int from_sa1) {
    switch (lo) {
    case 0x2300: return (u8)(SA.cpu_irqfl << 7 | (R(0x2209) & 0x40) | SA.chdma_irqfl << 5 | (R(0x2209) & 0x1F));
    case 0x2301: return (u8)(SA.sa1_irqfl << 7 | SA.timer_irqfl << 6 | SA.dma_irqfl << 5 | SA.nmi_fl << 4 | (R(0x2200) & 0xF));
    case 0x2302: {
        s64 t = (from_sa1 ? sa1_now() : cpu_now(&C)) - SA.timer0;
        int lin = R(0x2210) & 0x80; s64 line = lin ? 2048 : LINE_CLOCKS;
        SA.hcr = (u16)(t % line >> 2); SA.vcr = (u16)(t / line % (lin ? 512 : FRAME_LINES));
        return (u8)SA.hcr;
    }
    case 0x2303: return SA.hcr >> 8;
    case 0x2304: return (u8)SA.vcr;
    case 0x2305: return SA.vcr >> 8;
    case 0x2306: case 0x2307: case 0x2308: case 0x2309: case 0x230A: return (u8)(SA.mr >> ((lo - 0x2306) * 8));
    case 0x230B: return (u8)(SA.overflow << 7);
    case 0x230C: return (u8)vbr_word();
    case 0x230D: { u8 v = (u8)(vbr_word() >> 8); if (R(0x2258) & 0x80) vbr_step(); return v; }
    case 0x230E: return 1;
    }
    return S.open_bus;
}
void sa1_reg_write(u32 lo, u8 v, int from_sa1) {
    u8 old = R(lo);
    R(lo) = v;
    switch (lo) {
    case 0x2200:
        if (old & 0x20 && !(v & 0x20)) {                        // let go of reset
            s64 t = cpu_now(&C) * SA1_UNITS;
            sa1cpu_reset(&C1); C1.hs = 6; C1.target = t; C1.budget = 0;
        }
        if (v & 0x80) SA.sa1_irqfl = 1;
        if (v & 0x10) { SA.nmi_fl = 1; if (R(0x220A) & 0x10) C1.nmi = 1; }
        irq_update();
        break;
    case 0x2201: case 0x2202:
        if (lo == 0x2202) { if (v & 0x80) SA.cpu_irqfl = 0; if (v & 0x20) SA.chdma_irqfl = 0; }
        snes_irq_update();
        break;
    case 0x2209:
        if (v & 0x80) SA.cpu_irqfl = 1;
        snes_irq_update();
        if (from_sa1) { sa1_called = 1; cpu_break(&C1); }        // the console gets its turn
        break;
    case 0x220A: case 0x220B:
        if (lo == 0x220B) {
            if (v & 0x80) SA.sa1_irqfl = 0;
            if (v & 0x40) SA.timer_irqfl = 0;
            if (v & 0x20) SA.dma_irqfl = 0;
            if (v & 0x10) SA.nmi_fl = 0;
        } else if (SA.nmi_fl && v & 0x10 && !(old & 0x10)) { C1.nmi = 1; cpu_break(&C1); }
        irq_update();
        break;
    case 0x2210: case 0x2212: case 0x2213: case 0x2214: case 0x2215: timer_schedule(); break;
    case 0x2211: SA.timer0 = sa1_now(); timer_schedule(); break;
    case 0x2220: case 0x2221: case 0x2222: case 0x2223: map_rom(); break;
    case 0x2224: case 0x2225: map_bw(); break;
    case 0x2230: if (!(v & 0x80)) SA.dma_line = 0; break;
    case 0x2231: if (v & 0x80) SA.cc1 = 0; break;
    case 0x2236: {
        u8 c = R(0x2230);
        if ((c & 0xA4) == 0x80) dma_normal();
        else if ((c & 0xB0) == 0xB0) { SA.cc1 = 1; SA.chdma_irqfl = 1; snes_irq_update(); if (from_sa1) { sa1_called = 1; cpu_break(&C1); } }
        break;
    }
    case 0x2237: if ((R(0x2230) & 0xA4) == 0x84) dma_normal(); break;
    case 0x2247: case 0x224F: if ((R(0x2230) & 0xB0) == 0xA0) dma_cc2(); break;
    case 0x2250: if (v & 2) SA.mr = 0; break;
    case 0x2251: SA.ma = (SA.ma & 0xFF00) | v; break;
    case 0x2252: SA.ma = (u16)((SA.ma & 0xFF) | v << 8); break;
    case 0x2253: SA.mb = (SA.mb & 0xFF00) | v; break;
    case 0x2254: SA.mb = (u16)((SA.mb & 0xFF) | v << 8); maths(); break;
    case 0x2258: if (!(v & 0x80)) vbr_step(); break;
    case 0x2259: case 0x225A: case 0x225B: SA.va = R24(0x2259); SA.vbit = 0; break;
    }
}

// ------------------------------------------------------------------ the SA-1's own I/O
static u8 io_read(Cpu *c, u32 a) {
    u32 lo = a & 0xFFFF, b = a >> 16;
    c->budget -= 6;
    if (!(b & 0x40)) {
        if (lo >= 0x3000 && lo < 0x3800) return SA.iram[lo & 0x7FF];
        if (lo >= 0x2200 && lo < 0x2400) return sa1_reg_read(lo, 1);
        if (lo >= 0x6000 && lo < 0x8000) { a = (R(0x2225) & 0x7Fu) << 13 | (lo & 0x1FFF); goto bitmap; }
        return 0;
    }
    if (b < 0x60 || b >= 0x70) return 0;
bitmap:                                                         // BW-RAM seen one pixel per byte
    c->budget -= 6; a &= 0xFFFFF;
    if (R(0x223F) & 0x80) return g_sram[a >> 2 & BWMASK] >> ((a & 3) * 2) & 3;
    return g_sram[a >> 1 & BWMASK] >> ((a & 1) * 4) & 15;
}
static void io_write(Cpu *c, u32 a, u8 v) {
    u32 lo = a & 0xFFFF, b = a >> 16;
    c->budget -= 6;
    if (!(b & 0x40)) {
        if (lo >= 0x3000 && lo < 0x3800) { SA.iram[lo & 0x7FF] = v; return; }
        if (lo >= 0x2200 && lo < 0x2300) { sa1_reg_write(lo, v, 1); return; }
        if (lo >= 0x6000 && lo < 0x8000) { a = (R(0x2225) & 0x7Fu) << 13 | (lo & 0x1FFF); goto bitmap; }
        return;
    }
    if (b < 0x60 || b >= 0x70) return;
bitmap:
    c->budget -= 6; a &= 0xFFFFF;
    if (R(0x223F) & 0x80) { u8 *p = &g_sram[a >> 2 & BWMASK]; int s = (int)(a & 3) * 2; *p = (u8)((*p & ~(3 << s)) | (v & 3) << s); }
    else { u8 *p = &g_sram[a >> 1 & BWMASK]; int s = (int)(a & 1) * 4; *p = (u8)((*p & ~(15 << s)) | (v & 15) << s); }
}

// ------------------------------------------------------------------ time
int sa1_news;                       // the console wrote to I-RAM or to a register since the SA-1 last ran
static int progress;                // the SA-1 ran since the console last looked
static void run(s64 end, int stop_early) {
    s64 now;
    if (R(0x2200) & 0x60) { C1.target = end; C1.budget = 0; return; }       // held in reset or told to wait
    if (sa1_idle_at >= 0 && !sa1_news && !C1.irq && !C1.nmi && SA.timer_at < 0) {  // still waits for a change in its I-RAM
        if (!stop_early && cpu_now(&C1) < end) { C1.target = end; C1.budget = 0; }
        return;
    }
    while ((now = cpu_now(&C1)) < end) {
        s64 stop = end;
        if (SA.timer_at >= 0) {
            s64 t = SA.timer_at * SA1_UNITS;
            if (t <= now) { SA.timer_irqfl = 1; timer_schedule(); irq_update(); continue; }
            if (t < stop) stop = t;
        }
        C1.target = stop; C1.budget = (s32)(stop - now);
        sa1_idle_at = -1; sa1_called = sa1_news = 0;
        sa1cpu_run(&C1); g_main_idle = 0;
        progress = 1;
        if (stop_early && sa1_idle_at >= 0) { C1.target = sa1_idle_at; C1.budget = 0; return; }
        if (stop_early && sa1_called) return;
    }
}
void sa1_run_to(s64 master) { run(master * SA1_UNITS, 0); }
// The console waits in a loop for the SA-1 or for an interrupt. Time passes until the SA-1 waits as well or calls;
// then the console looks again. When neither has anything to do, the rest of the time slice is skipped (returns 1).
int sa1_wait(Cpu *c) {
    s64 end = c->target, now = cpu_now(c), t;
    run(end * SA1_UNITS, 1);
    if (!progress) { if (cpu_now(&C1) < end * SA1_UNITS) { C1.target = end * SA1_UNITS; C1.budget = 0; } c->target = end; c->budget = 0; return 1; }
    progress = 0;
    t = cpu_now(&C1);
    if (t < now * SA1_UNITS) C1.target = t = now * SA1_UNITS;
    t = (t + SA1_UNITS - 1) / SA1_UNITS;
    if (t > end) t = end;
    c->target = end; c->budget = (s32)(end - t);
    if (c->irq && !c->i) cpu_break(c);
    return 0;
}
void sa1_reset(void) {
    memset(&SA, 0, sizeof SA); memset(&C1, 0, sizeof C1);
    R(0x2200) = 0x20; R(0x2220) = 0; R(0x2221) = 1; R(0x2222) = 2; R(0x2223) = 3; R(0x2228) = 0x0F;
    SA.timer_at = -1;
    C1.hs = 6;
    sa1_map();
}
