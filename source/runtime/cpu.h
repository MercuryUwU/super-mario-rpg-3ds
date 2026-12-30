// 65816 core shared by the recompiled code and the interpreter.
// Every opcode is described once, in tools/ops65816.py; that script writes the
// interpreter (build/interp_gen.h) and tools/recomp.py uses it for the recompiled code,
// so both always behave the same.  The macros here are what the generated C calls.
#ifndef CPU_H
#define CPU_H
#include <stdint.h>
#include <string.h>

typedef uint8_t u8; typedef uint16_t u16; typedef int16_t s16; typedef uint32_t u32; typedef int32_t s32;
typedef uint64_t u64; typedef int64_t s64;

#ifdef SA1_CPU           // second copy of the CPU, for the SA-1 chip (sa1.h): own names, 2 KB of RAM, every access one 6-unit cycle
#define cpu_rd8 sa1cpu_rd8
#define cpu_rd16 sa1cpu_rd16
#define cpu_wr8 sa1cpu_wr8
#define cpu_wr16 sa1cpu_wr16
#define cpu_rd16_slow sa1cpu_rd16_slow
#define cpu_wr16_slow sa1cpu_wr16_slow
#define cpu_rd8z sa1cpu_rd8z
#define cpu_rd16z sa1cpu_rd16z
#define cpu_wr8z sa1cpu_wr8z
#define cpu_wr16z sa1cpu_wr16z
#define cpu_rd16k sa1cpu_rd16k
#define cpu_adc_dec sa1cpu_adc_dec
#define cpu_sbc_dec sa1cpu_sbc_dec
#define cpu_reset sa1cpu_reset
#define cpu_run sa1cpu_run
#define cpu_interp sa1cpu_interp
#define cpu_take_interrupt sa1cpu_take_interrupt
#define cpu_dispatch sa1cpu_dispatch
#define cpu_soft_int sa1cpu_soft_int
#define g_force_interp sa1_force_interp
#define g_unknown_hook sa1_unknown_hook
#define g_lock sa1_lock
#define LOWRAM 0x800
#define SLOWROM 6
#define RAMCY 6
#endif

#define LIKELY(x) __builtin_expect(!!(x), 1)
#define UNLIKELY(x) __builtin_expect(!!(x), 0)

typedef struct Cpu {
    // registers. x/y are zero-extended when the X flag is set; a always holds 16 bits (B:A)
    u32 a, x, y, sp, dp, pc;     // pc = 16 bits, bank in pb
    u32 db, pb;                  // banks, already shifted left by 16
    u32 z, n;                    // Z set when z == 0; N = bit 15 of n
    u32 c, v, d, i;              // 0/1
    u32 mx;                      // bit 1 = M, bit 0 = X
    u32 e;                       // emulation mode
    s32 budget;                  // master clocks left until `target`
    u32 waiting, stopped;
    u32 nmi, irq;                // pending NMI edge, IRQ line level
    u32 hs;                      // clocks per ROM access in banks 80-FF (8 or 6)
    s64 target;                  // absolute master clock at which budget reaches 0
    // ---- everything below is set up by the bus, not part of a save state
    u8 *ram;                     // what 00:0000-1FFF maps to (WRAM)
    u8 *rd[2048];                // 8 KB pages; NULL = I/O, goes through io_read/io_write
    u8 *wr[2048];
    u8 cost[2048];
    u8 (*io_read)(struct Cpu *, u32);
    void (*io_write)(struct Cpu *, u32, u8);
    int (*const *chunks)(struct Cpu *);   // recompiled code, [bank<<4 | pc>>12]
    u32 (*vector)(struct Cpu *, u32);     // where interrupts go when that does not come from ROM (SA-1), or NULL
} Cpu;

#define CPU_STATE_BYTES offsetof(Cpu, ram)

static inline s64 cpu_now(const Cpu *c) { return c->target - c->budget; }
// make the running code return to the scheduler at the next block
static inline void cpu_break(Cpu *c) { c->target -= c->budget; c->budget = 0; }

u32 cpu_rd16_slow(Cpu *c, u32 a, u32 b);
void cpu_wr16_slow(Cpu *c, u32 a, u32 b, u32 v);
u8 cpu_rd8(Cpu *c, u32 a);
u32 cpu_rd16(Cpu *c, u32 a);
void cpu_wr8(Cpu *c, u32 a, u32 v);
void cpu_wr16(Cpu *c, u32 a, u32 v);
u8 cpu_rd8z(Cpu *c, u32 a);
u32 cpu_rd16z(Cpu *c, u32 a);
void cpu_wr8z(Cpu *c, u32 a, u32 v);
void cpu_wr16z(Cpu *c, u32 a, u32 v);

#ifndef LOWRAM           // the CPU test build sets both to turn the fast paths off
#define LOWRAM 0x2000
#define SLOWROM 8
#endif
#ifndef RAMCY
#define RAMCY 8
#endif
// bank 0 accesses (direct page and stack): nearly always WRAM, so that case is inline
static inline u8 rd8z(Cpu *c, u32 a) {
    if (LIKELY(a < LOWRAM)) { c->budget -= RAMCY; return c->ram[a]; }
    return cpu_rd8z(c, a);
}
static inline u32 rd16z(Cpu *c, u32 a) {
    if (LIKELY(a + 1 < LOWRAM)) { u16 v; c->budget -= 2 * RAMCY; memcpy(&v, c->ram + a, 2); return v; }
    return cpu_rd16z(c, a);
}
static inline void wr8z(Cpu *c, u32 a, u32 v) {
    if (LIKELY(a < LOWRAM)) { c->budget -= RAMCY; c->ram[a] = (u8)v; return; }
    cpu_wr8z(c, a, v);
}
static inline void wr16z(Cpu *c, u32 a, u32 v) {
    if (LIKELY(a + 1 < LOWRAM)) { u16 t = (u16)v; c->budget -= 2 * RAMCY; memcpy(c->ram + a, &t, 2); return; }
    cpu_wr16z(c, a, v);
}
static inline u32 rd24z(Cpu *c, u32 a) { u32 v = rd16z(c, a); return v | (u32)rd8z(c, (a + 2) & 0xFFFF) << 16; }
#define rd8(c, a) cpu_rd8(c, a)
#define rd16(c, a) cpu_rd16(c, a)
#define wr8(c, a, v) cpu_wr8(c, a, v)
#define wr16(c, a, v) cpu_wr16(c, a, v)

#define CY(n) (c->budget -= (n))
#define DL() do { if (c->dp & 0xFF) c->budget -= 6; } while (0)

// waiting for an interrupt in a loop that does nothing else: skip to the next event
#ifdef SA1_CPU
extern s64 sa1_idle_at;                     // when the SA-1 began to wait (its own units), -1 = it did not
#define IDLE_() (sa1_idle_at = cpu_now(c), c->budget = 0)
#define IDLE_LONG_ IDLE_
#else
extern int g_sa1; int sa1_wait(Cpu *c);    // with an SA-1 the end of the wait can come from there
extern int g_main_idle;                     // 1 = nothing can end the wait before the next interrupt, vertical blank or word from the SA-1
#define IDLE_() do { if (UNLIKELY(g_sa1)) { sa1_wait(c); g_main_idle = 0; } else c->budget = 0; } while (0)
#define IDLE_LONG_() (g_main_idle = sa1_wait(c))
#endif
#ifdef PPU_CHECK
extern int g_no_idle_skip;
#define IDLE() do { if (!g_no_idle_skip) IDLE_(); } while (0)
#define IDLE_LONG() do { if (!g_no_idle_skip) IDLE_LONG_(); } while (0)
#else
#define IDLE() IDLE_()
#define IDLE_LONG() IDLE_LONG_()
#endif

// ---- flags
#define NZ8(r)  do { u32 r_ = (r) & 0xFF; c->z = r_; c->n = r_ << 8; } while (0)
#define NZ16(r) do { u32 r_ = (r) & 0xFFFF; c->z = r_; c->n = r_; } while (0)
static inline u32 cpu_getp(const Cpu *c) {
    return (c->n >> 15 & 1) << 7 | c->v << 6 | c->mx << 4 | c->d << 3 | c->i << 2 | (c->z == 0) << 1 | c->c;
}
static inline void cpu_setp(Cpu *c, u32 p) {
    c->n = (p & 0x80) << 8; c->v = p >> 6 & 1; c->d = p >> 3 & 1; c->i = p >> 2 & 1;
    c->z = !(p & 2); c->c = p & 1; c->mx = p >> 4 & 3;
    if (c->e) c->mx = 3;
    if (c->mx & 1) { c->x &= 0xFF; c->y &= 0xFF; }
    if (c->irq && !c->i) cpu_break(c);
}

// ---- stack
#define PUSH8(v)  do { wr8z(c, c->sp, (v)); c->sp = (c->sp - 1) & 0xFFFF; } while (0)
#define PUSH16(v) do { u32 v_ = (v); u32 s_ = (c->sp - 1) & 0xFFFF; wr16z(c, s_, v_); c->sp = (s_ - 1) & 0xFFFF; } while (0)
static inline u32 PULL8(Cpu *c) { c->sp = (c->sp + 1) & 0xFFFF; return rd8z(c, c->sp); }
static inline u32 PULL16(Cpu *c) { u32 s = (c->sp + 1) & 0xFFFF; c->sp = (s + 1) & 0xFFFF; return rd16z(c, s); }

// ---- arithmetic
u32 cpu_adc_dec(Cpu *c, u32 a, u32 b, int bits);
u32 cpu_sbc_dec(Cpu *c, u32 a, u32 b, int bits);
static inline void do_adc8(Cpu *c, u32 b) {
    u32 a = c->a & 0xFF, r;
    if (UNLIKELY(c->d)) r = cpu_adc_dec(c, a, b, 8);
    else { r = a + b + c->c; c->v = (~(a ^ b) & (a ^ r)) >> 7 & 1; c->c = r >> 8; }
    r &= 0xFF; c->a = (c->a & 0xFF00) | r; NZ8(r);
}
static inline void do_adc16(Cpu *c, u32 b) {
    u32 a = c->a, r;
    if (UNLIKELY(c->d)) r = cpu_adc_dec(c, a, b, 16);
    else { r = a + b + c->c; c->v = (~(a ^ b) & (a ^ r)) >> 15 & 1; c->c = r >> 16; }
    r &= 0xFFFF; c->a = r; NZ16(r);
}
static inline void do_sbc8(Cpu *c, u32 b) {
    if (UNLIKELY(c->d)) { u32 r = cpu_sbc_dec(c, c->a & 0xFF, b, 8); c->a = (c->a & 0xFF00) | r; NZ8(r); return; }
    do_adc8(c, b ^ 0xFF);
}
static inline void do_sbc16(Cpu *c, u32 b) {
    if (UNLIKELY(c->d)) { u32 r = cpu_sbc_dec(c, c->a, b, 16); c->a = r; NZ16(r); return; }
    do_adc16(c, b ^ 0xFFFF);
}
#define CMP8(r, b)  do { u32 t_ = ((r) & 0xFF) + ((b) ^ 0xFF) + 1; c->c = t_ >> 8; NZ8(t_); } while (0)
#define CMP16(r, b) do { u32 t_ = (r) + ((b) ^ 0xFFFF) + 1; c->c = t_ >> 16; NZ16(t_); } while (0)

// ---- control
void cpu_reset(Cpu *c);
void cpu_run(Cpu *c);                       // runs until budget <= 0
void cpu_interp(Cpu *c);                    // one instruction
int cpu_take_interrupt(Cpu *c);
int cpu_dispatch(Cpu *c);                   // run recompiled code; 0 = nothing known at pc
extern int g_force_interp;
extern void (*g_unknown_hook)(Cpu *c);      // profile: code the recompiler has not seen
void cpu_soft_int(Cpu *c, u32 vec);
#endif
