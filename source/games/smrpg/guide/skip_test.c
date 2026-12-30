// START skips dialogue: from each state a random player walks until a text window opens. The talk is then read page by
// page, and once more skipped with START. Both have to end the same way (a question, a battle, a menu or free to walk)
// with the same event flags, party, items and money.
// Link with the objects of a PC build with games/smrpg/panel.c, without main_host.o:  skip_test ROM state ...
#include "panel.h"
#include "sa1.h"
#include <stdlib.h>
static u8 rom[0x400000], st[0x100000], at[0x100000]; static u16 fb[240][256];
enum { FREE, QUESTION, BATTLE, MENU, LONG }; static const char *const en[] = { "free", "question", "battle", "menu", "too long" };
static int phase(void) { int m = S.ram[0x0B], d = S.ram[0x210]; return m == 0xC2 ? BATTLE : m != 0xC0 ? MENU : d & 0x80 ? (d & 0x40 ? QUESTION : LONG) : SA.iram[0x113] ? FREE : LONG; }
typedef struct { int end, frames, area; u8 flags[0xC0], party[0xB5]; } End;
static void frame1(u16 pad) { g_pad[0] = talk_pad(pad); snes_run_frame(); }
static End play(size_t n, int skip, int slow) {
    End e; memset(&e, 0, sizeof e); snes_state_load(at, n); talk_skip = 0;
    int calm = 0, wait = 0, f, k = LONG; frame1(0);
    for (f = 0; f < 12000; f++) {
        u16 pad = 0; int d = S.ram[0x210];
        if (skip) { if (!talk_skip && d & 0x80 && !(d & 0x40)) pad = f & 1 ? PAD_START : 0; }
        else if (S.ram[0x0B] == 0xC0 && (d & 0xE0) == 0xA0) { if (++wait > 20 + slow) pad = PAD_A; if (wait > 24 + slow) wait = 0; } else wait = 0;
        int before = S.ram[0x210]; frame1(pad);
        if (before & 0x40 && g_pad[0] & (PAD_A | PAD_B) && S.ram[0x0B] == 0xC0) printf("  A pressed on a question\n");
        int p = phase(); if (p == k) calm++; else { k = p; calm = 0; }
        if (k != LONG && calm > (k == FREE ? 90 : 20)) break;       // a page that opens at once belongs to the same talk
    }
    e.end = k; e.frames = f; e.area = SA.iram[0x30] | SA.iram[0x31] << 8; memcpy(e.flags, g_sram + 0x3040, 0xC0); memcpy(e.party, S.ram + 0x1F800, 0xB5);
    return e;
}
int main(int n, char **v) {
    FILE *f = fopen(v[1], "rb"); size_t k = fread(rom, 1, sizeof rom, f); fclose(f); snes_load(rom, (u32)k); snes_reset(); g_fb = fb; g_skip_render = 1;
    for (int i = 2; i < n; i++) {
        f = fopen(v[i], "rb"); k = fread(st, 1, sizeof st, f); fclose(f); if (snes_state_load(st, k)) continue;
        talk_skip = 0; srand((unsigned)i); u16 dir = 0; int t;
        for (t = 0; t < 2500; t++) {
            if (S.ram[0x0B] == 0xC0 && (S.ram[0x210] & 0xE0) == 0xA0) break;
            if (t % 40 == 0) dir = (u16)(PAD_RIGHT << rand() % 4);
            g_pad[0] = t % 30 < 4 ? PAD_A : dir; snes_run_frame();
        }
        if (t == 2500) { printf("%s no talk\n", v[i]); continue; }
        size_t m = snes_state_size(); snes_state_save(at);
        End a = play(m, 0, 0), b = play(m, 1, 0), c = play(m, 0, 17), d = play(m, 0, 38); int df = 0; for (int q = 0; q < 0xC0; q++) if (a.flags[q] == c.flags[q] && a.flags[q] == d.flags[q]) df += a.flags[q] != b.flags[q];   // the others depend on the time anyway
        printf("%s %s: read %s %d frames, skipped %s %d frames, flags %d, party %d, area %d %d\n", v[i],
            a.end == b.end && !df && !memcmp(a.party, b.party, 0xB5) && a.area == b.area ? "same" : "DIFFERENT", en[a.end], a.frames, en[b.end], b.frames, df, memcmp(a.party, b.party, 0xB5) != 0, a.area, b.area);
        for (int q = 0; q < 0xC0; q++) if (a.flags[q] != b.flags[q]) printf("   %04X: %02X %02X\n", 0x3040 + q, a.flags[q], b.flags[q]);
        fflush(stdout);
    }
    return 0;
}
