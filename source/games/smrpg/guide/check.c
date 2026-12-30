// The guide from every area and world map place at every step of the story: check ROM > list
// step, from, number of doors, first door. gen.py's own search has to give the same (check.py).
#include "../../panel.c"
int main(int c, char **v) {
    FILE *f = fopen(v[1], "rb"); static u8 rom[0x400000]; (void)c;
    if (!f || fread(rom, 1, sizeof rom, f) != sizeof rom) return 1;
    g_rom = rom;
    memset(g_sram, 0, sizeof g_sram);
    for (int s = 0; s < STEPS; s++) {
        if (s) g_sram[0x3040 + (STEP[s - 1].flag >> 3)] |= (u8)(1 << (STEP[s - 1].flag & 7));
        step_seen = step_flags();
        for (int at = 1; at < NODES; at++) {
            if (at == 511) at = WORLD;
            guide(at); if (guide(at) != s) continue;                       // an errand that was done earlier is left out
            for (int i = 0; i < hops; i++) if (hop_from[i] != (i ? hop[i - 1].to : at)) printf("broken\n");
            printf("%d %d %d %d\n", s, at, hops, hops ? hop[hops - 1].to : -1);
        }
    }
}
