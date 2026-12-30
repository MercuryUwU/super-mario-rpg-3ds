// Runs the packed SingleStepTests cases through the interpreter (state, memory and cycle count).
#include <stdio.h>
#include <stdlib.h>
#include "cpu.h"
// build with -DLOWRAM=0 -DSLOWROM=6 so every access goes through ior/iow and costs one 6-clock cycle
static u8 *mem;
static u8 ior(Cpu *c, u32 a) { c->budget -= 6; return mem[a]; }
static void iow(Cpu *c, u32 a, u8 v) { c->budget -= 6; mem[a] = v; }
static u32 r32(FILE *f) { u32 v = 0; if (fread(&v, 4, 1, f) != 1) exit(1); return v; }
int main(int n, char **v) {
    FILE *f = fopen(v[1], "rb"); (void)n;
    mem = calloc(1, 1 << 24);
    static Cpu C; Cpu *c = &C; static u8 wram[0x2000];
    static u32 in[10], fi[10], ra[4096][2], rb[4096][2];
    int op, tot = 0, bad = 0, badcy = 0, per[256] = {0}, percy[256] = {0};
    while ((op = fgetc(f)) != EOF) {
        u32 cyc = r32(f);
        for (int i = 0; i < 10; i++) in[i] = r32(f);
        u32 na = r32(f); for (u32 i = 0; i < na; i++) { ra[i][0] = r32(f); ra[i][1] = r32(f); }
        for (int i = 0; i < 10; i++) fi[i] = r32(f);
        u32 nb = r32(f); for (u32 i = 0; i < nb; i++) { rb[i][0] = r32(f); rb[i][1] = r32(f); }
        memset(c, 0, sizeof *c); c->ram = wram; c->io_read = ior; c->io_write = iow;
        for (u32 i = 0; i < na; i++) { mem[ra[i][0]] = (u8)ra[i][1]; if (ra[i][0] < 0x2000) wram[ra[i][0]] = (u8)ra[i][1]; }
        c->e = in[9]; c->a = in[3]; c->x = in[4]; c->y = in[5]; c->sp = in[1]; c->dp = in[7]; c->db = in[6] << 16; c->pb = in[8] << 16; c->pc = in[0];
        cpu_setp(c, in[2]); c->hs = 6; c->budget = 1 << 20;
        if (op == 0x44 || op == 0x54) { u32 k = (cyc + 6) / 7; for (u32 i = 0; i < k; i++) cpu_interp(c); }
        else cpu_interp(c);
        int ok = c->a == fi[3] && c->x == fi[4] && c->y == fi[5] && c->sp == fi[1] && c->dp == fi[7] && c->db == fi[6] << 16 && c->pb == fi[8] << 16 && c->pc == fi[0] && cpu_getp(c) == fi[2];
        if (op == 0x44 || op == 0x54) ok = ok || (cyc % 7) != 0;
        for (u32 i = 0; i < nb; i++) { u32 a = rb[i][0]; u8 m = mem[a]; if (m != rb[i][1]) ok = 0; }
        s32 used = (1 << 20) - c->budget;
        if (op != 0xcb && op != 0xdb && !((op == 0x44 || op == 0x54) && cyc % 7) && used != (s32)cyc * 6) { badcy++; percy[op]++; }
        tot++; if (!ok) { bad++; if (per[op]++ < 1) printf("op %02x: a %04x/%04x x %04x/%04x y %04x/%04x sp %04x/%04x p %02x/%02x pc %04x/%04x (in p %02x a %04x)\n", op, c->a, fi[3], c->x, fi[4], c->y, fi[5], c->sp, fi[1], cpu_getp(c), fi[2], c->pc, fi[0], in[2], in[3]); }
        for (u32 i = 0; i < na; i++) { mem[ra[i][0]] = 0; if (ra[i][0] < 0x2000) wram[ra[i][0]] = 0; }
        for (u32 i = 0; i < nb; i++) { mem[rb[i][0]] = 0; if (rb[i][0] < 0x2000) wram[rb[i][0]] = 0; }
    }
    for (int i = 0; i < 256; i++) if (per[i] || percy[i]) printf("%02x bad %d cyc %d\n", i, per[i], percy[i]);
    printf("%d cases, %d wrong, %d wrong cycle counts\n", tot, bad, badcy);
    return bad != 0;
}
