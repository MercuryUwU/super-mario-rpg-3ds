// Plays the story by the guide alone: goes to the arrow or the pin, talks and fights with A (the party has 999 HP, is very
// strong). The areas are slanted and full of jumps, so it first tries to walk there and then is put beside the spot.
// It shows that every step really starts the next one and that no step is counted as done too early.
//   compile this in the place of games/smrpg/panel.c, then: <pc build> smrpg.sfc FRAMES -load STATE -bot
#include "../../panel.c"
static u16 rs(int a) { return (u16)(g_sram[a] | g_sram[a + 1] << 8); }
static void ws(int a, int v) { g_sram[a] = (u8)v; g_sram[a + 1] = (u8)(v >> 8); }
static void keep(int s) { char n[24]; snprintf(n, sizeof n, "bot_%02d.st", s); size_t m = snes_state_size(); u8 *b = malloc(m); snes_state_save(b); FILE *o = fopen(n, "wb"); if (o) { fwrite(b, 1, m, o); fclose(o); } free(b); }
typedef struct { int x, y, z, who; } Spot;
static int others(int a, Spot *o, int max) {            // every person and every spot with a script in an area
    int n = 0;
    const u8 *p = &g_rom[0x140000 + w16(&g_rom[0x148000 + 2 * a])], *e = &g_rom[0x140000 + w16(&g_rom[0x148002 + 2 * a])];
    for (p++; p + 12 <= e && n < max;) {
        int c = p[0] & 15; o[n] = (Spot){ p[9] & 127, p[10] & 127, p[11] & 31, n }; n++; p += 12;
        for (; c-- && n < max; p += 4) { o[n] = (Spot){ p[1] & 127, p[2] & 127, p[3] & 31, n }; n++; }
    }
    p = &g_rom[0x200000 + w16(&g_rom[0x20E000 + 2 * a])]; e = &g_rom[0x200000 + w16(&g_rom[0x20E002 + 2 * a])];
    for (p += 3; p < e && n < max; p += p[1] & 0x80 ? 6 : 5) o[n++] = (Spot){ p[2] & 127, p[3] & 127, p[4] & 31, -1 };
    return n;
}
u16 panel_bot(void) {
    static const int DX_[8] = { 1, 1, -1, -1, 1, 0, -1, 0 }, DY_[8] = { 1, -1, 1, -1, 0, 1, 0, -1 };
    static int f, ls = -1, la = -1, total, here, fight, ask, walked, placed, silent;
    f++; memcpy(pram, S.ram, sizeof pram);
    int m = module(pram), a10 = f % 12 < 5 ? PAD_A : 0;
    for (int k = 0; k < 5; k++) { u8 *c = &S.ram[0x1F800 + 20 * k]; if (c[0]) { c[1] = c[3] = 0xE7; c[2] = c[4] = 3; memset(c + 6, 0xFF, 4); if (step_now() <= 5 && !k) { c[5] = c[6] = 20; c[7] = 0; c[8] = 10; c[9] = 2; } }      // the lesson fight only works with his real strength
    }
    if (m == BATTLE) {
        fight++;
        for (int i = 0; i < 3; i++) { u8 *b = &S.ram[0xFA80 + 0x80 * i]; if (w16(b + 0x13) == 999 && w16(b + 0x11)) { b[0x11] = 0xE7; b[0x12] = 3; if (area() != 16) memset(b + 0x15, 0xFF, 2); } }
        if (fight > 15000 && fight % 60 == 0) for (int i = 0; i < 6; i++) { u8 *b = &S.ram[0xFC00 + 0x80 * i]; if (!(b[0] & 0x80) && w16(b + 0x11) > 1) { b[0x11] = 1; b[0x12] = 0; } }
        for (int i = 0; i < 6; i++) { u8 *b = &S.ram[0xFC00 + 0x80 * i]; if (b[1] == 0xF4 && area() == 10 && fight > 100) { b[0x11] = b[0x13]; b[0x12] = b[0x14]; } }     // the first fight is won at the chain
        if (fight == 40000) { printf("  STUCK in a battle, area %d\n", area()); keep(99); C.stopped = 1; }
        static const u16 T[4] = { PAD_LEFT, PAD_UP, PAD_RIGHT, PAD_DOWN };           // now and then another target
        if (fight > 6000) S.ram[0x1F8B1] = S.ram[0x1F8B2] = 99;
        if (fight > (area() == 16 ? 2500 : 6000) && fight % 2000 < 1200) { int g = f % 240; return g < 5 ? PAD_B : g > 30 && g < 160 && g % 30 < 5 ? PAD_Y : g > 170 && g % 30 < 5 ? PAD_A : 0; }      // some are only hurt by magic
        return fight % 1500 > (area() == 10 ? 0 : 900) ? (f % 140 < 5 || (f % 140 > 90 && f % 140 < 96) ? PAD_A : f % 140 > 45 && f % 140 < 51 ? T[fight / 1500 % 4] : 0) : a10;
    }
    fight = 0;
    int world = on_world(), s = step_now(), at = world ? WORLD + pram[0x9E5] : area();
    if (s != ls) {
        printf("frame %d: step %d %s, %s (last one took %d frames)\n", f, s, STEP[s].what, STEP[s].where, total); fflush(stdout);
        if (s != ls + 1 && ls >= 0) printf("  JUMP from step %d to %d\n", ls, s);
        keep(s); ls = s; total = 0;
    }
    if (++total == 300000) { printf("  STUCK at %d (%d,%d,%d), step %d in %d, %d doors, first %d,%d>%d\n", at, rs(0x2000) >> 4, rs(0x2002) >> 4, rs(0x2004) >> 4, s, STEP[s].area, hops, hops ? hop[0].x : 0, hops ? hop[0].y : 0, hops ? hop[0].to : 0); keep(99); C.stopped = 1; }
    static int menu; if (m != MENU || world) menu = 0; else if (++menu > 900 && menu % 1200 < 500) return f % 30 < 5 ? PAD_B : 0; else if (menu > 900) return menu % 60 > 5 ? 0 : (u16[]){ PAD_UP, PAD_A, PAD_A, PAD_B, PAD_B, PAD_DOWN, PAD_A, PAD_B }[menu / 60 % 8];     // the lesson about the map
    if (m == MENU && !world) return pram[0x58] == 4 || pram[0x58] == 1 ? (f % 30 < 5 ? PAD_B : 0) : f % 30 < 5 ? (f / 600 % 3 == 2 ? PAD_B : PAD_A) : 0;
    if (at != la) { if (getenv("DBG")) printf("  frame %d: %d\n", f, at); la = at; static int been[NODES], again[NODES]; if (been[at] == s + 1) again[at]++; else again[at] = 0; here = again[at] ? 400 + 110 * ((again[at] - 1) % 48) : 0; if (world) here = 0; been[at] = s + 1; }
    static int maze; if (at == 230 && g_sram[0x3045] != maze) { maze = g_sram[0x3045]; here = 400; }
    static int done_; if (at == 496) done_ = 1; else if (done_ && at != 509) return 0;          // the ending plays by itself; the credits use the memory of the party
    { static u8 kept[NODES]; static int calm; calm = P.brightness == 15 && !(pram[0x210] & 0x80) && SA.iram[0x112] ? calm + 1 : 0; if (getenv("AREAS") && calm == 20 && !kept[at]) { kept[at] = 1; char c[99]; snprintf(c, sizeof c, "%s/%d_%d.st", getenv("AREAS"), s, at); size_t m2 = snes_state_size(); u8 *b = malloc(m2); snes_state_save(b); FILE *o = fopen(c, "wb"); if (o) { fwrite(b, 1, m2, o); fclose(o); } free(b); } }
    guide(at); guide(at);
    if (getenv("DBG") && (atoi(getenv("DBG")) == at || atoi(getenv("DBG")) == 999) && f % 3 == 0) printf("    %d: b%02x%02x a%d here %d pos %d,%d,%d hop %d,%d>%d dlg %02x br %d maze %02x %02x\n", f, SA.iram[0x112], SA.iram[0x113], at, here, rs(0x2000) >> 4, rs(0x2002) >> 4, rs(0x2004) >> 4, hop[0].x, hop[0].y, hop[0].to, pram[0x210], P.brightness, g_sram[0x3043], SA.iram[0x112]);
    if (world) {
        here++;
        if (P.brightness < 15 || !hops) return f % 60 < 5 && here > 600 ? PAD_A : 0;
        if (hop[0].to < WORLD) return f % 60 < 5 ? PAD_A : 0;
        const u8 *p = place(at - WORLD); int to = hop[0].to - WORLD;
        static const u16 D[4] = { PAD_RIGHT, PAD_DOWN, PAD_LEFT, PAD_UP };          // the order of the four ways of a place
        if (here % 60 > 10) return 0;
        if (p[3] & 0x40 && (p[6] == to || p[7] == to)) return PAD_A;
        for (int i = 0; i < 4; i++) if (p[8 + 2 * i] != 0xFF && p[9 + 2 * i] >> 1 == to) return D[i];
        return 0;
    }
    int d = pram[0x210];
    static int stuck; if (!(d & 0x80)) stuck = 0; else if (++stuck > 700 && stuck % 100 < 8) return stuck % 200 < 100 ? PAD_B : PAD_X;       // lessons: jump, open the menu
    if (!(d & 0x40)) ask = 0;
    if (d & 0x80) { silent = 0; if (d & 0x40) { if (++ask > 1500) ask = 0; if (at == 16 || at == 18 || (at == 75 && !flag(136))) return ask % 200 > 60 && ask % 200 < 66 ? PAD_DOWN : ask % 200 > 100 && ask % 200 < 106 ? PAD_A : 0; return f % 30 < 5 ? PAD_A : ask > 900 && f % 30 > 15 && f % 30 < 20 ? PAD_DOWN : 0; } return d & 0x20 || stuck > 400 ? a10 : 0; }
    if (at == 75 && (S.ram[0x210] & 0x80) == 0 && flag(25)) return PAD_UP | PAD_RIGHT | (f % 40 < 10 ? PAD_B : 0);     // over the backs of the tadpoles
    if (!SA.iram[0x113] && ++silent < 3000) return f % 40 < 5 ? PAD_A : silent > 200 && f % 40 > 20 && f % 40 < 26 ? (f % 80 < 40 ? PAD_B : PAD_X) : 0;
    if (SA.iram[0x113]) silent = 0;
    static int locked; if (SA.iram[0x112]) locked = 0; else if (++locked < 6000) return f % 40 < 5 ? PAD_A : 0;        // a scene has the buttons
    if (P.brightness < 15) return 0;
    here++;
    int pin = at == STEP[s].area; Spot t = { -1, 0, 0, -1 };
    if (pin && STEP[s].x >= 0) t = (Spot){ STEP[s].x, STEP[s].y, STEP[s].z, STEP[s].who };
    if (!pin && hops && hop[0].x >= 0) t = (Spot){ hop[0].x, hop[0].y, hop[0].z, hop[0].who };
    if (at == 202 && pin && flag(24)) { t = (Spot){ 5, 113, 0, -1 }; if (here < 400) here = 400; }     // the door was tried: a few steps back
    if (at == 153 && !getenv("NOB") && flag((0x704C - 0x7040) * 8 + 5)) {     // run at the church door from below, as if Bowser always ran too
        int e = here % 60; if (e == 8) g_sram[0x3043] |= 2; if (e == 50) g_sram[0x3043] &= ~2;
        if (e == 0) { ws(0x2000, 612 << 4); ws(0x2002, 160 << 4); ws(0x2004, 0); }
        return e < 6 ? 0 : (u16)(PAD_RIGHT | PAD_UP | PAD_Y);
    }
    if (at == 152 && !pin && hop[0].to == 153 && here > 300) {   // the same at the outer door, with the guard
        int e = here % 60; if (e == 8) g_sram[0x3043] |= 2; if (e == 50) g_sram[0x3043] &= ~2;
        if (e == 0) { ws(0x2000, 148 << 4); ws(0x2002, 264 << 4); ws(0x2004, 32 << 4); }
        return e < 6 ? 0 : (u16)(PAD_RIGHT | PAD_UP | PAD_Y);
    }
    int tries = (here - 400) / 110, e = (here - 400) % 110;
    static int seen; if (here == 1 || here == 401) seen = 0;
    static int ride; if (here == 1 || here == 401) ride = 0;
    if (!pin && hops && hop[0].x < 0 && ride < 9000) { ride++; return f % 40 < 5 ? PAD_A : 0; }       // it goes on by itself
    Spot o[80]; int n = others(at, o, 80), k0 = tries < 0 ? 0 : tries % (24 + 3 * n), look = t.x < 0 || (tries >= 24 && k0 >= 24);
    if (look) {                                         // the guide has no spot here, or it does not help: everybody and everything, then the spot again
        if (here < 300) return 0;
        if (tries >= 24 && t.x >= 0 && !seen) { printf("  area %d: the spot %d,%d,%d does nothing, looking around\n", at, t.x, t.y, t.z); seen = 1; }
        if (!n) return f % 40 < 5 ? PAD_A : 0;
        t = o[t.x < 0 ? (tries < 0 ? 0 : tries / 3 % n) : (k0 - 24) / 3];
    }
    int gx = t.x * 32 + (t.y & 1) * 16, gy = t.y * 8, gz = t.z * 16, who = t.who;
    if (who >= 0 && who < 28 && rs(0x22A0 + 0x60 * who) | rs(0x22A2 + 0x60 * who)) { gx = rs(0x22A0 + 0x60 * who) >> 4; gy = rs(0x22A2 + 0x60 * who) >> 4; gz = rs(0x22A4 + 0x60 * who) >> 4; }
    if (here < 400) {                                   // on foot
        int dx = gx - (rs(0x2000) >> 4), dy = gy - gz - ((rs(0x2002) - rs(0x2004)) >> 4);
        return (u16)((dx > 5 ? PAD_RIGHT : dx < -5 ? PAD_LEFT : 0) | (dy > 4 ? PAD_DOWN : dy < -4 ? PAD_UP : 0) | (f % 90 < 20 ? PAD_B : 0) | (f % 50 < 4 ? PAD_A : 0));
    }
    int k = tries % 8, far = pin ? 14 + 8 * (tries / 8 % 3) : 6 + 12 * (tries / 8 % 3);
    if (e == 0) { ws(0x2000, (gx - far * DX_[k]) << 4); ws(0x2002, (gy - far / 2 * DY_[k]) << 4); ws(0x2004, gz << 4); }
    if (k == 3 && tries / 8 % 3 == 1) { if (e == 0) { ws(0x2000, gx << 4); ws(0x2002, gy << 4); ws(0x2004, (gz + 72) << 4); } return e > 30 && e % 20 < 5 ? PAD_B : 0; }       // onto it from above: trampolines
    (void)walked; (void)placed;
    if (e < 6) return 0;
    if (e < 60) return (u16)((DX_[k] > 0 ? PAD_RIGHT : DX_[k] < 0 ? PAD_LEFT : 0) | (DY_[k] > 0 ? PAD_DOWN : DY_[k] < 0 ? PAD_UP : 0) | (tries / 24 & 1 && e > 20 && e < 35 ? PAD_B : 0) | (pin && f % 20 < 4 ? PAD_A : 0));
    return f % 20 < 4 ? PAD_A : 0;
}
