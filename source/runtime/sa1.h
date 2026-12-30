// SA-1: a second 65816 in the cartridge, four times as fast as the console's, with 2 KB of its own RAM (I-RAM),
// the cartridge RAM (BW-RAM, shared), multiply/divide, DMA and picture format conversion.
// Its CPU is the same source as the console's, compiled a second time (cpu_sa1.c) with other memory costs.
#ifndef SA1_H
#define SA1_H
#include "cpu.h"

// The SA-1 counts time in thirds of a master clock: its cycle is 2 master clocks = 6 of these, so the
// tables of internal cycles (6 for each) hold for both CPUs.
#define SA1_UNITS 3

typedef struct Sa1 {
    u8 iram[0x2000];            // 2 KB exist; the rest only pads the SA-1's first 8 KB page
    u8 r[0x100];                // last value written to 2200-22FF
    u8 cpu_irqfl, chdma_irqfl;              // to the console
    u8 sa1_irqfl, timer_irqfl, dma_irqfl, nmi_fl;   // to the SA-1
    u8 cc1, dma_line, vbit, overflow;       // cc1 = a type 1 conversion is going on
    u16 ma, mb, hcr, vcr;
    u32 va;
    s64 mr;
    s64 timer0;                 // master clock at which the timer counters were 0
    s64 timer_at;               // master clock of the next timer interrupt, -1 = none
} Sa1;

extern int g_sa1;               // 1 = the cartridge has this chip
extern int sa1_news;
extern Sa1 SA; extern Cpu C1;
extern int (*const g_sa1_chunks[4096])(Cpu *);

void sa1_reset(void);
void sa1_map(void);                         // pointers of both CPUs, after a reset or a state load
void sa1_run_to(s64 master);                // let the SA-1 catch up
u8 sa1_reg_read(u32 lo, int from_sa1);
void sa1_reg_write(u32 lo, u8 v, int from_sa1);
u8 sa1_cc1_read(u32 a);                     // the console's DMA reads BW-RAM during a type 1 conversion
static inline int sa1_irq_line(void) { return (SA.cpu_irqfl && (SA.r[1] & 0x80)) || (SA.chdma_irqfl && (SA.r[1] & 0x20)); }

// in snes.c
void snes_irq_update(void);
void snes_map_sa1(const u8 *bank[4], u8 *bw);

// cpu_sa1.c: the second copy of the CPU
void sa1cpu_reset(Cpu *c);
void sa1cpu_run(Cpu *c);
extern int sa1_force_interp;
extern void (*sa1_unknown_hook)(Cpu *c);
#endif
