// Sound: SPC700 + S-DSP (LakeSnes cores with inline bus access, lazily run timers).
#include "snes.h"
#include "lakesnes/apu_types.h"

typedef struct { u8 divider, target, counter, enabled; u32 ticks; } Timer;
static struct {
    u8 ram[0x10000];
    Spc spc; Dsp dsp;
    u32 cyc;                    // SPC clocks since reset (wraps)
    u8 rom_on, dsp_adr, in[6], out[4];
    Timer t[3];
    s64 master; u32 frac;       // how far the SPC has been run, in master clocks
    s32 owed;                   // SPC clocks to run (negative = ran ahead)
} A;

#define RING 8192
static s16 ring[RING][2];
static u32 ring_w, ring_r;
static inline void out_sample(int l, int r) {
    ring[ring_w % RING][0] = (s16)l; ring[ring_w % RING][1] = (s16)r;
    __atomic_store_n(&ring_w, ring_w + 1, __ATOMIC_RELEASE);
}
int apu_queued(void) { return (int)(__atomic_load_n(&ring_w, __ATOMIC_ACQUIRE) - ring_r); }
int apu_samples(s16 *out, int max) {
    int n = apu_queued();
    if (n > RING - 1024) { ring_r += (u32)(n - max); n = max; }
    if (n > max) n = max;
    for (int i = 0; i < n; i++, ring_r++) { out[i * 2] = ring[ring_r % RING][0]; out[i * 2 + 1] = ring[ring_r % RING][1]; }
    return n;
}

#include "lakesnes/dsp_core.h"

static int silent;               // samples still to pass without being mixed
static int passed;               // silent samples the DSP has not been told about yet
static void silent_flush(void) { int n = passed; passed = 0; dsp_silent(&A.dsp, n); }
static inline void sample(void) {
    if (silent > 0) { silent--; passed++; return; }
    if (passed) silent_flush();
    dsp_cycle(&A.dsp);
}
static inline void tick(void) {
    if (UNLIKELY((A.cyc & 31) == 0)) sample();
    A.cyc++;
}
static void timer_sync(int i) {
    Timer *t = &A.t[i];
    int sh = i == 2 ? 4 : 7;
    u32 now = (A.cyc + (1u << sh) - 1) >> sh, n = (now - t->ticks) & (0xFFFFFFFFu >> sh);
    t->ticks = now;
    if (!t->enabled || !n) return;
    u32 period = t->target ? t->target : 256, first = (u8)(t->target - t->divider);
    if (!first) first = 256;
    if (n < first) { t->divider = (u8)(t->divider + n); return; }
    n -= first;
    t->counter = (t->counter + 1 + n / period) & 15;
    t->divider = (u8)(n % period);
}
// The sound program mostly waits for a timer. A timer read that gives 0, seen twice in the same state
// with nothing changed in between, is such a wait: the rounds up to the next timer step can be skipped.
static u8 wait_seen; static u32 writes;    // timer + 1 of such a read (each has its own history: a loop may read several); count of changes
static u32 read_cyc[3];                    // when each timer was read last
static void wait_skip(void) {
    static struct { Spc spc; u32 cyc, writes; } hist[3];
    #define last hist[wait_seen - 1].spc
    #define last_cyc hist[wait_seen - 1].cyc
    #define last_writes hist[wait_seen - 1].writes
    u32 period = A.cyc - last_cyc;
    int same = writes == last_writes && period < 64 && !memcmp(&last, &A.spc, sizeof last);
    last = A.spc; last_cyc = A.cyc; last_writes = writes;
    if (!same || !period || A.owed <= 0) return;
    s32 room = A.owed;
    for (int i = 0; i < 3; i++) {
        Timer *t = &A.t[i];
        timer_sync(i);
        if (t->counter && A.cyc - read_cyc[i] <= period) return;   // the loop is about to see this one
        if (!t->enabled) continue;
        int sh = i == 2 ? 4 : 7;
        u32 first = (u8)(t->target - t->divider); if (!first) first = 256;
        s32 d = (s32)(((t->ticks + first - 1) << sh) - A.cyc);
        if (d < room) room = d;
    }
    if (room < (s32)period) return;
    u32 k = (u32)room / period * period;
    A.owed -= (s32)k; last_cyc += k;
    u32 end = A.cyc + k;
    for (u32 c = (A.cyc + 31) & ~31u; (s32)(end - c) > 0; c += 32) sample();
    for (int i = 0; i < 3; i++) read_cyc[i] += k;
    A.cyc = end;
}
static const u8 boot_rom[64] = {
    0xcd, 0xef, 0xbd, 0xe8, 0x00, 0xc6, 0x1d, 0xd0, 0xfc, 0x8f, 0xaa, 0xf4, 0x8f, 0xbb, 0xf5, 0x78,
    0xcc, 0xf4, 0xd0, 0xfb, 0x2f, 0x19, 0xeb, 0xf4, 0xd0, 0xfc, 0x7e, 0xf4, 0xd0, 0x0b, 0xe4, 0xf5,
    0xcb, 0xf4, 0xd7, 0x00, 0xfc, 0xd0, 0xf3, 0xab, 0x01, 0x10, 0xef, 0x7e, 0xf4, 0x10, 0xeb, 0xba,
    0xf6, 0xda, 0x00, 0xba, 0xf4, 0xc4, 0xf4, 0xdd, 0x5d, 0xd0, 0xdb, 0x1f, 0x00, 0x00, 0xc0, 0xff };

static u8 reg_read(u32 a) {
    switch (a) {
    case 0xF0: case 0xF1: case 0xFA: case 0xFB: case 0xFC: return 0;
    case 0xF2: return A.dsp_adr;
    case 0xF3: writes++; if (passed) silent_flush(); return dsp_read(&A.dsp, A.dsp_adr & 0x7F);
    case 0xFD: case 0xFE: case 0xFF: {
        int i = (int)a - 0xFD;
        timer_sync(i); read_cyc[i] = A.cyc;
        u8 v = A.t[i].counter; A.t[i].counter = 0; if (!v) wait_seen = (u8)(i + 1); else writes++; return v;
    }
    default: return A.in[a - 0xF4];
    }
}
static void reg_write(u32 a, u8 v) {
    switch (a) {
    case 0xF1:
        for (int i = 0; i < 3; i++) {
            timer_sync(i);
            if (!A.t[i].enabled && (v >> i & 1)) A.t[i].divider = A.t[i].counter = 0;
            A.t[i].enabled = v >> i & 1;
        }
        if (v & 0x10) A.in[0] = A.in[1] = 0;
        if (v & 0x20) A.in[2] = A.in[3] = 0;
        A.rom_on = v >> 7;
        break;
    case 0xF2: A.dsp_adr = v; break;
    case 0xF3: if (passed) silent_flush(); if (A.dsp_adr < 0x80) dsp_write(&A.dsp, A.dsp_adr, v); break;
    case 0xF4: case 0xF5: case 0xF6: case 0xF7: A.out[a - 0xF4] = v; break;
    case 0xF8: case 0xF9: A.in[a - 0xF4] = v; break;
    case 0xFA: case 0xFB: case 0xFC: timer_sync((int)a - 0xFA); A.t[a - 0xFA].target = v; break;
    }
}
static inline u8 bus_read(u16 a) {
    tick();
    if (UNLIKELY((u32)(a - 0xF0) < 16)) return reg_read(a);
    if (UNLIKELY(a >= 0xFFC0 && A.rom_on)) return boot_rom[a - 0xFFC0];
    return A.ram[a];
}
static inline void bus_write(u16 a, u8 v) {
    tick();
    if (UNLIKELY((u32)(a - 0xF0) < 16)) { if ((u32)(a - 0xF4) >= 4 || A.out[a - 0xF4] != v) writes++; reg_write(a, v); }
    writes += A.ram[a] != v;            // writing the same value again changes nothing
    A.ram[a] = v;
}
#include "lakesnes/spc_core.h"

void apu_reset(void) {
    if (!rateHits[0]) dsp_initTables();
    memset(&A, 0, sizeof A);
    spc_reset(&A.spc, true);
    dsp_reset(&A.dsp);
    A.rom_on = 1;
}
void apu_run_to(s64 master) {
    s64 d = master - A.master;
    if (d <= 0) return;
    A.master = master;
    // 1025280 SPC clocks per 21477272.7 master clocks
    u64 k = (u64)d * 205033204ull + A.frac;           // 32.32 fixed point
    A.frac = (u32)k;
    A.owed += (s32)(k >> 32);
    writes++;                           // the ports may have changed
    while (A.owed > 0) {
        u32 s = A.cyc;
        spc_runOpcode(&A.spc);
        A.owed -= (s32)(A.cyc - s);
        if (wait_seen) { wait_skip(); wait_seen = 0; }
    }
    if (passed) silent_flush();
}
u8 apu_port_read(int i) { return A.out[i]; }
void apu_port_write(int i, u8 v) { A.in[i] = v; }
size_t apu_state_size(void) { return sizeof A; }
void apu_state_save(u8 *b) { memcpy(b, &A, sizeof A); }
void apu_state_load(const u8 *b) { memcpy(&A, b, sizeof A); }

// Fast forward: of the N frames in a batch only the last one is heard, plus a short piece before it
// that is blended with the end of the batch before. The pitch stays right and most of the work is saved.
#define XF 96
static s16 tail[XF][2]; static int has_tail;
void apu_batch_begin(int frames) { if (frames > 1) silent = (frames - 1) * 533 - XF; }
int apu_batch_end(s16 *out, int max, int frames) {
    int n = apu_samples(out, max);
    silent = 0;
    if (has_tail && n >= XF) for (int i = 0; i < XF; i++) for (int k = 0; k < 2; k++)
        out[i * 2 + k] = (s16)((tail[i][k] * (XF - i) + out[i * 2 + k] * i) / XF);
    has_tail = frames > 1 && n >= 2 * XF;
    if (has_tail) { n -= XF; memcpy(tail, out + n * 2, sizeof tail); }
    return n;
}
