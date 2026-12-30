// SNES runtime for the recompiled ports. One console, global state.
#ifndef SNES_H
#define SNES_H
#include <stddef.h>
#include <stdbool.h>
#include "cpu.h"
#include "ppu.h"

#define LINE_CLOCKS 1364
#define FRAME_LINES 262
#define APU_RATE 32040          // samples per second at full speed

enum { PAD_R = 0x10, PAD_L = 0x20, PAD_X = 0x40, PAD_A = 0x80, PAD_RIGHT = 0x100, PAD_LEFT = 0x200, PAD_DOWN = 0x400,
       PAD_UP = 0x800, PAD_START = 0x1000, PAD_SELECT = 0x2000, PAD_Y = 0x4000, PAD_B = 0x8000 };

typedef struct DmaCh {
    u8 ctl, badr, abank, indbank, rep, unused;
    u16 aadr, size, table;
    u8 do_transfer, terminated;
} DmaCh;

typedef struct Snes {
    u8 ram[0x20000];
    u32 ram_adr;
    s64 line_start;             // master clock at h = 0 of the current line
    s64 irq_at;                 // master clock of the next H/V IRQ, -1 = none on this line
    s64 joy_done;               // auto joypad read is busy until then
    u32 vpos, frames;
    u32 nmitimen, htimer, vtimer;
    u8 in_nmi, in_irq, irq_cond, in_vblank, open_bus, wrio, hdmaen, joy_latch, nmi_seen;
    u16 joy[4];
    u32 joy_shift[2];
    u8 mul_a; u16 mul_res, div_a, div_res;
    DmaCh dma[8];
} Snes;

extern Snes S;
extern Cpu C;
extern Ppu P;
extern u8 *g_rom; extern u32 g_rom_size;
extern u8 g_sram[0x20000]; extern u32 g_sram_size;
extern u16 g_pad[2];            // set by the frontend before snes_run_frame
extern u16 (*g_fb)[256];         // RGB565 picture, lines 0-223; the frontend provides 240 lines
extern int g_skip_render;       // 1 = this frame is not drawn (all timing still runs)
extern int g_fb_lines;

int snes_load(const u8 *rom, u32 size);   // 0 = ok; keeps a reference to rom
void snes_reset(void);
void snes_run_frame(void);                // vblank start to vblank start
size_t snes_state_size(void);
void snes_state_save(u8 *b);
int snes_state_load(const u8 *b, size_t n);
extern int snes_loads;                      // counts the loaded save states: everything may have changed at once
static inline s64 snes_hpos(void) { return cpu_now(&C) - S.line_start; }

// apu.c
void apu_reset(void);
void apu_run_to(s64 master);
u8 apu_port_read(int i);
void apu_port_write(int i, u8 v);
int apu_samples(s16 *out, int max);       // stereo frames
int apu_queued(void);
void apu_batch_begin(int frames);          // before running N frames that share one output frame of sound (N = speed)
int apu_batch_end(s16 *out, int max, int frames);   // after them, in place of apu_samples
size_t apu_state_size(void);
void apu_state_save(u8 *b);
void apu_state_load(const u8 *b);
// ppu
void ppu_render_line(Ppu *ppu, int line); // line 1-239 into g_fb[line - 1]
extern int g_ppu_check;                   // host test: compare with the per-pixel reference
extern u32 g_ppu_check_bad, g_ppu_slow_lines;

extern const uint32_t g_rom_crc;          // from the generated code
extern int (*const g_chunks[4096])(Cpu *);
#endif
