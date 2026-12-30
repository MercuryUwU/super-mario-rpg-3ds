// SNES bus: memory map, internal registers, DMA/HDMA and the line scheduler.
#include <stdlib.h>
#include "snes.h"
#include "sa1.h"

Snes S; Cpu C; Ppu P;
u8 *g_rom; u32 g_rom_size;
u8 g_sram[0x20000]; u32 g_sram_size;
u16 g_pad[2];
static u16 fb_default[240][256];
u16 (*g_fb)[256] = fb_default;
int g_main_idle, g_skip_render, g_fb_lines = 224;
static int hirom;

// ------------------------------------------------------------------ memory map
static u32 mirror(u32 a, u32 size) {           // usual cartridge mirroring for odd sizes
    u32 base = 0, mask = 1u << 23;
    if (!size) return 0;
    while (a >= size) {
        while (!(a & mask)) mask >>= 1;
        a -= mask;
        if (size > mask) { size -= mask; base += mask; }
        mask >>= 1;
    }
    return base + a;
}
static void set_rom_speed(u32 clocks) {
    C.hs = clocks;
    for (u32 pg = 0x400; pg < 0x800; pg++)
        if (pg >= 0x600 || (pg & 7) >= 4) C.cost[pg] = (u8)clocks;
}
static void build_map(void) {
    for (u32 b = 0; b < 256; b++) for (u32 p = 0; p < 8; p++) {
        u32 pg = b << 3 | p, lb = b & 0x7F;
        u8 *r = NULL, *w = NULL;
        if (b == 0x7E || b == 0x7F) r = w = S.ram + ((b & 1) << 16) + (p << 13);
        else if (lb < 0x40 && p == 0) r = w = S.ram;
        else if (lb < 0x40 && p < 4) {
            if (hirom && p == 3 && lb >= 0x20 && g_sram_size) r = w = g_sram + ((((lb & 0x1F) << 13)) & (g_sram_size - 1));
        } else if (hirom) r = g_rom + mirror((b & 0x3F) << 16 | p << 13, g_rom_size);
        else if (lb >= 0x70 && p < 4) { if (g_sram_size) r = w = g_sram + (((lb & 0xF) << 15 | p << 13) & (g_sram_size - 1)); }
        else r = g_rom + mirror(lb << 15 | (p & 3) << 13, g_rom_size);
        C.rd[pg] = r; C.wr[pg] = w; C.cost[pg] = 8;
    }
    if (g_sa1) sa1_map();
    set_rom_speed(C.hs ? C.hs : 8);
}
void snes_irq_update(void) { C.irq = S.in_irq || (g_sa1 && sa1_irq_line()); if (C.irq && (!C.i || C.waiting)) cpu_break(&C); }
static u32 sa1_console_vector(Cpu *c, u32 vec) {        // the SA-1 can give the console other interrupt addresses
    if (vec == 0xFFEA && SA.r[9] & 0x10) return SA.r[0xC] | SA.r[0xD] << 8;
    if (vec == 0xFFEE && SA.r[9] & 0x40) return SA.r[0xE] | SA.r[0xF] << 8;
    return cpu_rd16_slow(c, vec, vec + 1);
}

// ------------------------------------------------------------------ H/V IRQ
static void irq_schedule(int newline) {
    int h = S.nmitimen & 0x10, v = S.nmitimen & 0x20;
    S.irq_at = -1;
    if (!h && !v) { S.irq_cond = 0; return; }
    if (v && S.vpos != S.vtimer) { S.irq_cond = 0; return; }
    if (h) {
        S.irq_cond = 0;
        s64 t = S.line_start + (s64)S.htimer * 4 + 14;
        if (S.htimer < 340 && (newline || t > cpu_now(&C))) S.irq_at = t;
    } else {
        if (!S.irq_cond) S.irq_at = newline ? S.line_start + 14 : cpu_now(&C);
        S.irq_cond = 1;
    }
}

// ------------------------------------------------------------------ B bus
static u8 bbus_read(u32 a) {
    if (a < 0x40) return ppu_read(&P, (u8)a);
    if (a < 0x80) { apu_run_to(cpu_now(&C)); return apu_port_read(a & 3); }
    if (a == 0x80) { u8 v = S.ram[S.ram_adr]; S.ram_adr = (S.ram_adr + 1) & 0x1FFFF; return v; }
    return S.open_bus;
}
static void bbus_write(u32 a, u8 v) {
    if (a < 0x40) { ppu_write(&P, (u8)a, v); return; }
    if (a < 0x80) { apu_run_to(cpu_now(&C)); apu_port_write(a & 3, v); return; }
    switch (a) {
    case 0x80: S.ram[S.ram_adr] = v; S.ram_adr = (S.ram_adr + 1) & 0x1FFFF; break;
    case 0x81: S.ram_adr = (S.ram_adr & 0x1FF00) | v; break;
    case 0x82: S.ram_adr = (S.ram_adr & 0x100FF) | (u32)v << 8; break;
    case 0x83: S.ram_adr = (S.ram_adr & 0x0FFFF) | (u32)(v & 1) << 16; break;
    }
}

// ------------------------------------------------------------------ DMA
static const u8 boff[8][4] = { {0,0,0,0}, {0,1,0,1}, {0,0,0,0}, {0,0,1,1}, {0,1,2,3}, {0,1,0,1}, {0,0,0,0}, {0,0,1,1} };
static const u8 blen[8] = { 1, 2, 2, 4, 4, 4, 2, 4 };

static u8 abus_read(u32 a) {
    if (UNLIKELY(SA.cc1) && a >> 20 == 4) return sa1_cc1_read(a);
    const u8 *p = C.rd[a >> 13];
    if (p) return p[a & 0x1FFF];
    u32 lo = a & 0xFFFF;
    if ((lo >= 0x4210 && lo < 0x4220) || (g_sa1 && lo >= 0x2200 && lo < 0x3800)) { s32 b = C.budget; u8 v = C.io_read(&C, a); C.budget = b; return v; }
    return S.open_bus;
}
static void abus_write(u32 a, u8 v) {
    u8 *p = C.wr[a >> 13];
    if (p) p[a & 0x1FFF] = v;
    else if (g_sa1 && (a & 0x40F800) == 0x3000) { SA.iram[a & 0x7FF] = v; sa1_news = 1; }
}
static void dma_byte(u32 aadr, u32 badr, int from_b) {
    badr &= 0xFF;
    if (from_b) abus_write(aadr, bbus_read(badr));
    else {
        // WRAM to WRAM through $2180 does nothing on the console
        if (badr == 0x80 && ((aadr >> 17) == 0x3F || ((aadr & 0x40FFFF) < 0x2000))) return;
        S.open_bus = abus_read(aadr);
        bbus_write(badr, S.open_bus);
    }
}
static void dma_run(u8 chans) {
    C.budget -= 16;
    for (int i = 0; i < 8; i++) {
        if (!(chans >> i & 1)) continue;
        DmaCh *d = &S.dma[i];
        u32 n = d->size ? d->size : 0x10000, bank = (u32)d->abank << 16;
        int step = d->ctl & 8 ? 0 : d->ctl & 0x10 ? -1 : 1, mode = d->ctl & 7, from_b = d->ctl & 0x80;
        C.budget -= 8;
        u32 k = 0, a = d->aadr;
        if (!from_b && step == 1 && mode == 1 && d->badr == 0x18 && P.vramIncrementOnHigh && P.vramRemapMode == 0 && !SA.cc1) {
            // the common case: a block of words to VRAM
            while (n - k >= 2) {
                const u8 *p = C.rd[(bank | a) >> 13];
                u32 run = 0x2000 - (a & 0x1FFF);
                if (!p || run < 2) break;
                if (run > n - k) run = n - k;
                run &= ~1u;
                p += a & 0x1FFF;
                for (u32 j = 0; j < run; j += 2) {
                    P.vram[P.vramPointer & 0x7FFF] = (u16)(p[j] | p[j + 1] << 8); VRAM_DIRTY(P.vramPointer);
                    P.vramPointer = (u16)(P.vramPointer + P.vramIncrement);
                }
                k += run; a = (a + run) & 0xFFFF; C.budget -= (s32)run * 8;
            }
        }
        for (; k < n; k++) {
            C.budget -= 8;
            dma_byte(bank | a, d->badr + boff[mode][k & 3], from_b);
            a = (a + (u32)step) & 0xFFFF;
        }
        d->aadr = (u16)a; d->size = 0;
    }
}
static void hdma_init(void) {
    int any = 0;
    for (int i = 0; i < 8; i++) {
        DmaCh *d = &S.dma[i];
        d->do_transfer = d->terminated = 0;
        if (!(S.hdmaen >> i & 1)) continue;
        any = 1;
        u32 bank = (u32)d->abank << 16;
        d->table = d->aadr;
        d->rep = abus_read(bank | d->table++);
        C.budget -= 8;
        if (!d->rep) d->terminated = 1;
        if (d->ctl & 0x40) {
            d->size = abus_read(bank | d->table++);
            d->size |= (u16)(abus_read(bank | d->table++) << 8);
            C.budget -= 16;
        }
        d->do_transfer = 1;
    }
    if (any) C.budget -= 18;
}
static void hdma_line(void) {
    if (!S.hdmaen) return;
    int last = 0;
    C.budget -= 18;
    for (int i = 0; i < 8; i++) if ((S.hdmaen >> i & 1) && !S.dma[i].terminated) last = i;
    for (int i = 0; i < 8; i++) {
        DmaCh *d = &S.dma[i];
        if (!(S.hdmaen >> i & 1) || d->terminated || !d->do_transfer) continue;
        int mode = d->ctl & 7, n = blen[mode];
        C.budget -= n * 8;
        for (int j = 0; j < n; j++) {
            u32 a = d->ctl & 0x40 ? (u32)d->indbank << 16 | d->size++ : (u32)d->abank << 16 | d->table++;
            dma_byte(a, d->badr + boff[mode][j], d->ctl & 0x80);
        }
    }
    for (int i = 0; i < 8; i++) {
        DmaCh *d = &S.dma[i];
        if (!(S.hdmaen >> i & 1) || d->terminated) continue;
        u32 bank = (u32)d->abank << 16;
        d->rep--;
        d->do_transfer = d->rep >> 7;
        C.budget -= 8;
        if (!(d->rep & 0x7F)) {
            d->rep = abus_read(bank | d->table++);
            if (d->ctl & 0x40) {
                if (!d->rep && i == last) d->size = 0;
                else { d->size = abus_read(bank | d->table++); C.budget -= 8; }
                d->size |= (u16)(abus_read(bank | d->table++) << 8);
                C.budget -= 8;
            }
            if (!d->rep) d->terminated = 1;
            d->do_transfer = 1;
        }
    }
}

// ------------------------------------------------------------------ CPU I/O
static u8 joy_serial(int i) {
    u8 v = S.joy_shift[i] >> 31;
    if (S.joy_latch) v = g_pad[i] >> 15;
    else S.joy_shift[i] = S.joy_shift[i] << 1 | 1;
    return v;
}
static u8 io_read(Cpu *c, u32 a) {
    u32 lo = a & 0xFFFF, bank = a >> 16 & 0x7F;
    if (bank >= 0x40 || lo >= 0x6000) { c->budget -= 8; return S.open_bus; }
    if (g_sa1 && lo >= 0x2200 && lo < 0x3800) {
        c->budget -= 6;
        sa1_run_to(cpu_now(c));
        return S.open_bus = lo >= 0x3000 ? SA.iram[lo & 0x7FF] : sa1_reg_read(lo, 0);
    }
    c->budget -= lo >= 0x4000 && lo < 0x4200 ? 12 : 6;
    u8 v = S.open_bus;
    if (lo >= 0x2100 && lo < 0x2200) v = bbus_read(lo & 0xFF);
    else if (lo >= 0x4300 && lo < 0x4380) {
        const DmaCh *d = &S.dma[lo >> 4 & 7];
        switch (lo & 15) {
        case 0: v = d->ctl; break;
        case 1: v = d->badr; break;
        case 2: v = (u8)d->aadr; break;
        case 3: v = d->aadr >> 8; break;
        case 4: v = d->abank; break;
        case 5: v = (u8)d->size; break;
        case 6: v = d->size >> 8; break;
        case 7: v = d->indbank; break;
        case 8: v = (u8)d->table; break;
        case 9: v = d->table >> 8; break;
        case 10: v = d->rep; break;
        case 11: case 15: v = d->unused; break;
        }
    } else switch (lo) {
    case 0x4016: v = joy_serial(0) | (v & 0xFC); break;
    case 0x4017: v = joy_serial(1) | (v & 0xE0) | 0x1C; break;
    case 0x4210:
        // The read may fall just past the start of vblank while the NMI itself waits for the end of
        // this instruction. Games that poll here with NMIs on (FF III) depend on seeing the flag.
        if (S.vpos == 224 && snes_hpos() >= LINE_CLOCKS) { S.in_nmi = 1; S.nmi_seen = 1; }
        v = 2 | S.in_nmi << 7 | (v & 0x70); S.in_nmi = 0; break;
    case 0x4211: v = S.in_irq << 7 | (v & 0x7F); S.in_irq = 0; snes_irq_update(); break;
    case 0x4212: {
        s64 h = snes_hpos();
        while (h >= LINE_CLOCKS) h -= LINE_CLOCKS;
        v = (u8)((cpu_now(c) < S.joy_done) | (h < 4 || h >= 1096) << 6 | S.in_vblank << 7 | (v & 0x3E));
        break;
    }
    case 0x4213: v = S.wrio; break;
    case 0x4214: v = (u8)S.div_res; break;
    case 0x4215: v = S.div_res >> 8; break;
    case 0x4216: v = (u8)S.mul_res; break;
    case 0x4217: v = S.mul_res >> 8; break;
    case 0x4218: case 0x421A: case 0x421C: case 0x421E: v = (u8)S.joy[(lo - 0x4218) >> 1]; break;
    case 0x4219: case 0x421B: case 0x421D: case 0x421F: v = S.joy[(lo - 0x4218) >> 1] >> 8; break;
    }
    S.open_bus = v;
    return v;
}
static void io_write(Cpu *c, u32 a, u8 v) {
    u32 lo = a & 0xFFFF, bank = a >> 16 & 0x7F;
    if (bank >= 0x40 || lo >= 0x6000) { c->budget -= c->cost[a >> 13]; return; }
    if (g_sa1 && lo >= 0x2200 && lo < 0x3800) {
        c->budget -= 6; S.open_bus = v;
        sa1_run_to(cpu_now(c)); sa1_news = 1;
        if (lo >= 0x3000) SA.iram[lo & 0x7FF] = v; else if (lo < 0x2300) sa1_reg_write(lo, v, 0);
        return;
    }
    c->budget -= lo >= 0x4000 && lo < 0x4200 ? 12 : 6;
    S.open_bus = v;
    if (lo >= 0x2100 && lo < 0x2200) { bbus_write(lo & 0xFF, v); return; }
    if (lo >= 0x4300 && lo < 0x4380) {
        DmaCh *d = &S.dma[lo >> 4 & 7];
        switch (lo & 15) {
        case 0: d->ctl = v; break;
        case 1: d->badr = v; break;
        case 2: d->aadr = (d->aadr & 0xFF00) | v; break;
        case 3: d->aadr = (u16)((d->aadr & 0xFF) | v << 8); break;
        case 4: d->abank = v; break;
        case 5: d->size = (d->size & 0xFF00) | v; break;
        case 6: d->size = (u16)((d->size & 0xFF) | v << 8); break;
        case 7: d->indbank = v; break;
        case 8: d->table = (d->table & 0xFF00) | v; break;
        case 9: d->table = (u16)((d->table & 0xFF) | v << 8); break;
        case 10: d->rep = v; break;
        case 11: case 15: d->unused = v; break;
        }
        return;
    }
    switch (lo) {
    case 0x4016:
        if (S.joy_latch && !(v & 1)) for (int i = 0; i < 2; i++) S.joy_shift[i] = (u32)g_pad[i] << 16 | 0xFFFF;
        S.joy_latch = v & 1;
        break;
    case 0x4200:
        if (!(S.nmitimen & 0x80) && (v & 0x80) && S.in_nmi) { c->nmi = 1; }
        S.nmitimen = v;
        if (!(v & 0x30)) { S.in_irq = 0; snes_irq_update(); }
        irq_schedule(0);
        cpu_break(c);
        break;
    case 0x4201:
        if ((S.wrio & 0x80) && !(v & 0x80)) ppu_read(&P, 0x37);
        S.wrio = v;
        break;
    case 0x4202: S.mul_a = v; break;
    case 0x4203: S.mul_res = (u16)(S.mul_a * v); S.div_res = v; break;
    case 0x4204: S.div_a = (S.div_a & 0xFF00) | v; break;
    case 0x4205: S.div_a = (u16)((S.div_a & 0xFF) | v << 8); break;
    case 0x4206:
        if (v) { S.div_res = S.div_a / v; S.mul_res = S.div_a % v; }
        else { S.div_res = 0xFFFF; S.mul_res = S.div_a; }
        break;
    case 0x4207: S.htimer = (S.htimer & 0x100) | v; irq_schedule(0); cpu_break(c); break;
    case 0x4208: S.htimer = (S.htimer & 0xFF) | (u32)(v & 1) << 8; irq_schedule(0); cpu_break(c); break;
    case 0x4209: S.vtimer = (S.vtimer & 0x100) | v; irq_schedule(0); cpu_break(c); break;
    case 0x420A: S.vtimer = (S.vtimer & 0xFF) | (u32)(v & 1) << 8; irq_schedule(0); cpu_break(c); break;
    case 0x420B: if (v) dma_run(v); break;
    case 0x420C: S.hdmaen = v; break;
    case 0x420D: set_rom_speed(v & 1 ? 6 : 8); break;
    }
}

// ------------------------------------------------------------------ scheduler
static void run_to(s64 t) {
    s64 now;
    while ((now = cpu_now(&C)) < t) {
        s64 stop = t;
        if (S.irq_at >= 0 && S.irq_at < stop) stop = S.irq_at;
        if (stop > now) {
            C.target = stop; C.budget = (s32)(stop - now);
            if (g_main_idle && !C.irq && !C.nmi) C.budget = 0; else cpu_run(&C);
        }
        if (S.irq_at >= 0 && cpu_now(&C) >= S.irq_at) { S.irq_at = -1; S.in_irq = 1; C.irq = 1; }
        if (g_sa1) sa1_run_to(cpu_now(&C));
    }
}
static void line_begin(void) {
    if (S.vpos == 0 || S.vpos >= 225) g_main_idle = 0;          // loops that look at 4212
    if (S.vpos == 0) {
        S.in_vblank = 0; S.in_nmi = 0;
        ppu_handleFrameStart(&P);
        S.frames++;
        hdma_init();
    } else if (S.vpos == 225) {
        ppu_checkOverscan(&P);
        ppu_handleVblank(&P);
        S.in_vblank = 1; S.in_nmi = !S.nmi_seen; S.nmi_seen = 0;
        if (S.nmitimen & 1) {
            S.joy_done = S.line_start + 130 + 4224;
            S.joy[0] = g_pad[0]; S.joy[1] = g_pad[1]; S.joy[2] = S.joy[3] = 0;
        }
        if (S.nmitimen & 0x80) C.nmi = 1;
    }
    irq_schedule(1);
}
static void run_line(void) {
    line_begin();
    run_to(S.line_start + 512);
    if (S.vpos >= 1 && S.vpos < 225 && !g_skip_render) ppu_render_line(&P, (int)S.vpos);
    C.budget -= 40;                             // DRAM refresh
    if (S.vpos < 225) {
        run_to(S.line_start + 1104);
        hdma_line();
    }
    run_to(S.line_start + LINE_CLOCKS);
    S.line_start += LINE_CLOCKS;
    if (++S.vpos == FRAME_LINES) S.vpos = 0;
}
void snes_run_frame(void) {
    do run_line(); while (S.vpos != 225);
    apu_run_to(cpu_now(&C));
}

// ------------------------------------------------------------------ setup and states
int snes_load(const u8 *rom, u32 size) {
    if (size % 1024 == 512) { rom += 512; size -= 512; }     // copier header
    if (size < 0x10000) return -1;
    g_rom = (u8 *)rom; g_rom_size = size;
    int best = -100;
    for (int k = 0; k < 2; k++) {
        const u8 *h = rom + (k ? 0xFFC0 : 0x7FC0);
        int sc = ((h[0x1C] | h[0x1D] << 8) ^ (h[0x1E] | h[0x1F] << 8)) == 0xFFFF ? 4 : 0;
        if ((h[0x15] & 1) == k) sc += 2;
        if (h[0x3D] & 0x80) sc++; else sc -= 4;              // the reset vector must point at ROM
        if (sc > best) { best = sc; hirom = k; g_sa1 = !k && h[0x15] == 0x23 && h[0x16] >> 4 == 3; g_sram_size = h[0x18] && h[0x18] < 8 ? 1024u << h[0x18] : 0; }
    }
    return 0;
}
void snes_reset(void) {
    ppu_sync();
    memset(&S, 0, sizeof S); memset(&C, 0, sizeof C);
    memset(S.ram, 0x55, sizeof S.ram);
    S.irq_at = -1; S.htimer = S.vtimer = 0x1FF; S.wrio = 0xFF; S.mul_a = 0xFF; S.div_a = 0xFFFF;
    for (int i = 0; i < 8; i++) { memset(&S.dma[i], 0xFF, sizeof(DmaCh)); S.dma[i].do_transfer = S.dma[i].terminated = 0; }
    C.ram = S.ram; C.io_read = io_read; C.io_write = io_write; C.chunks = g_chunks;
    if (g_sa1) { sa1_reset(); C.vector = sa1_console_vector; }
    build_map();
    ppu_reset(&P);
    apu_reset();
    cpu_reset(&C);
    C.target = 0; C.budget = 0;
}
#define STATE_VERSION 0x534E0002u
#define SA1_STATE (g_sa1 ? sizeof SA + CPU_STATE_BYTES : 0)
size_t snes_state_size(void) { return SA1_STATE + 8 + CPU_STATE_BYTES + sizeof S + sizeof P + sizeof g_sram + apu_state_size(); }
void snes_state_save(u8 *b) {
    u32 h[2] = { STATE_VERSION, (u32)snes_state_size() };
    memcpy(b, h, 8); b += 8;
    memcpy(b, &C, CPU_STATE_BYTES); b += CPU_STATE_BYTES;
    memcpy(b, &S, sizeof S); b += sizeof S;
    memcpy(b, &P, sizeof P); b += sizeof P;
    memcpy(b, g_sram, sizeof g_sram); b += sizeof g_sram;
    if (g_sa1) { memcpy(b, &SA, sizeof SA); b += sizeof SA; memcpy(b, &C1, CPU_STATE_BYTES); b += CPU_STATE_BYTES; }
    apu_state_save(b);
}
int snes_loads;
int snes_state_load(const u8 *b, size_t n) { snes_loads++;
    u32 h[2];
    if (n != snes_state_size()) return -1;
    memcpy(h, b, 8); b += 8;
    if (h[0] != STATE_VERSION || h[1] != n) return -1;
    ppu_sync();
    memcpy(&C, b, CPU_STATE_BYTES); b += CPU_STATE_BYTES;
    memcpy(&S, b, sizeof S); b += sizeof S;
    memcpy(&P, b, sizeof P); b += sizeof P;
    memcpy(g_sram, b, sizeof g_sram); b += sizeof g_sram;
    if (g_sa1) { memcpy(&SA, b, sizeof SA); b += sizeof SA; memcpy(&C1, b, CPU_STATE_BYTES); b += CPU_STATE_BYTES; C1.hs = 6; sa1_map(); }
    apu_state_load(b);
    set_rom_speed(C.hs);
    ppu_invalidate();
    return 0;
}
