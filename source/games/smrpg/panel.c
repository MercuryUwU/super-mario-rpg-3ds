// Super Mario RPG: a map of where you are with the party beside it (the enemies during a battle), where to go next, and
// the items.
// Names, faces, maps and tiles are read from the player's own ROM and from the running game; nothing of them is in here.
//
// 7E0009  address of the interrupt routine; its bank tells what runs: C0 field, C2 battle, C3 menus, shops, world map
// 7E0210  the text window: 80 open, 40 a question, 20 waits for A
// 7F0000 / 7F2000 / 7F4000  the area, 64 x 64 blocks of 16 pixels, for the three layers (the third: a byte each, water, light,
//         sky); 7F5000 / 7F6000 / 7F7000 the blocks, 4 tiles each
// 7FF800  the five heroes, 20 bytes each: level, HP, HP max, speed, 4 x fighting, experience, weapon, armor, accessory
// 7FF864  weapons and clothes (30)   7FF882 items (29)   7FF89F special items (16)   7FF8AF coins, flowers, frog coins
// 7EFA80  heroes in a battle, 7EFC00 enemies, 80 bytes hex each: state, who, HP at 11, HP max at 13
// SA-1 memory: 0030 area, 0032 size of the party, 0033 who, 0113 buttons the game listens to
// cartridge RAM: 2000 x, 2002 y, 2004 height of the player times 16; 30DF last place entered from the world map; 3040 on
// the flags of the story; 22A0 the people of the area, 60 bytes hex each: x, y, height like the player
// 7E0058 which screen module C3 shows (1 menu, 2 world map, 4 save), 7E09E5 the place on the world map (0059: where the map was opened)
#include "rpg.h"
#include "sa1.h"
#include "guide.h"
#include <stdlib.h>

const u8 panel_colors[9] = { 120, 16, 20,  240, 120, 110,  228, 62, 56 };      // ground, edges and buttons: shades of one colour
const char *const panel_tabs[] = { "Map", "Items", NULL };

enum { FIELD = 0xC0, BATTLE = 0xC2, MENU = 0xC3 };
static int w16(const u8 *p) { return p[0] | p[1] << 8; }
static int module(const u8 *ram) { return ram[0x0B]; }
static int on_world(void) { return module(pram) == MENU && pram[0x58] == 2; }
static int area(void) { return w16(&SA.iram[0x30]) & 0x1FF; }

static u16 tcopy[0x4000], ccopy[256];           // tiles and colours of the last area that was on screen, and how its layers are put together
static struct { u8 sky, over, math1, math2, math0, minus, half; } mix;
static volatile int varea = -1, vserial, reading, scene;         // scene: how long the game has not listened to the buttons

static void step_tick(void);
// The number of the area changes before the new one is loaded. The screen is dark while that happens, so the tiles are
// copied when it gets light again after a change.
void panel_tick(void) {
    static int wait, last = -1, dark, loads;
    step_tick();
    int f = module(S.ram) == FIELD, off = P.forcedBlank || !P.brightness;
    if (!f || SA.iram[0x112] || SA.iram[0x113] || S.ram[0x210] & 0x80) scene = 0; else if (scene < 1000) scene++;
    if (area() != last || loads != snes_loads) { dark = loads != snes_loads; last = area(); loads = snes_loads; wait = 0; }
    if (!f) { wait = 0; dark = 1; return; }
    if (off) { wait = 0; dark = 1; return; }
    if (++wait < (dark ? 3 : 150) || reading) return;
    static int due; if (varea == last && wait < due) return;
    if (P.mode != 1 || P.bgLayer[0].tileAdr != 0x2000 || P.bgLayer[1].tileAdr != 0x2000) return;
    due = wait < 40 ? 40 : wait + 240;
    if (varea == last && !memcmp(tcopy, &P.vram[0x2000], sizeof tcopy) && !memcmp(ccopy, P.cgram, sizeof ccopy)) return;
    memcpy(tcopy, &P.vram[0x2000], sizeof tcopy); memcpy(ccopy, P.cgram, sizeof ccopy);
    memset(&mix, 0, sizeof mix);
    if (P.layer[2].mainScreenEnabled) mix.sky = !P.layer[0].subScreenEnabled && !P.bgLayer[2].tilemapWider;
    else if (P.layer[2].subScreenEnabled && P.addSubscreen) {
        mix.over = 1; mix.math1 = P.mathEnabled[0]; mix.math2 = P.mathEnabled[1]; mix.math0 = P.mathEnabled[5]; mix.minus = P.subtractColor; mix.half = P.halfColor;
    }
    if (varea != last) panel_again = 1;
    varea = last; vserial++;
}

// The window code at C05800 keeps its state at 0210. A question sets another bit than a page that waits for A, so A is
// never pressed on one. Between two windows of a scene the game listens to no button.
int game_talk(void) {
    static int since = 1000;                    // frames since the last window
    if (module(S.ram) != FIELD) { since = 1000; return -1; }
    int d = S.ram[0x210];
    if (d & 0x80) {
        since = 0;
        return d & 0x40 ? -1 : d & 0x20 ? 2 : 1;
    }
    if (since < 1000) since++;
    return since < 600 && !SA.iram[0x113] ? 1 : 0;
}

void game_where(char *out, int size) {
    int m = module(S.ram);
    if (m == BATTLE) snprintf(out, (size_t)size, "battle");
    else if (m == FIELD) snprintf(out, (size_t)size, "area %d", area());
    else snprintf(out, (size_t)size, "menu");
}

// ------------------------------------------------------------------ text
// the game's letters are ASCII with a few of its own; monsters are written in capitals, here only the first letter is
static void name(char *out, const u8 *s, int n, int lower) {
    int k = 0;
    for (int i = 0; i < n && s[i] && s[i] != 6; i++) {
        int c = s[i];
        c = c == '~' || c == 0x9B ? '\'' : c == '}' ? '-' : c == 0x81 ? '.' : c >= ' ' && c < 0x7B ? c : ' ';
        if (c == ' ' && !k) continue;
        if (lower && c >= 'A' && c <= 'Z' && k && ((out[k - 1] >= 'a' && out[k - 1] <= 'z') || (out[k - 1] >= 'A' && out[k - 1] <= 'Z'))) c += 32;
        out[k++] = (char)c;
    }
    while (k && out[k - 1] == ' ') k--;
    out[k] = 0;
}
static void item_name(char *out, int i) { if (i == 0xFF) out[0] = 0; else name(out, &g_rom[0x3A46EF + 15 * i + 1], 14, 0); }   // the first sign is a small picture
static void hero_name(char *out, int i) { name(out, &g_rom[0x3A134D + 10 * i], 10, 0); }

static int party_size(void) { int n = SA.iram[0x32]; return n >= 1 && n <= 5 && pram[0x1F800] >= 1 && pram[0x1F800] <= 30 ? n : 0; }

// ------------------------------------------------------------------ party
static const u8 *fighter(int who) {             // a hero's place in the battle
    if (module(pram) == BATTLE) for (int i = 0; i < 3; i++) { const u8 *b = &pram[0xFA80 + 0x80 * i]; if (b[1] == who && b[0] != 0x80) return b; }
    return NULL;
}
static const u16 *face(int who) {               // 16 x 16 of the hero's standing picture (3 x 3 tiles), twice as large
    static const struct { int pal, row[3], x, y; } F[5] = {
        { 0x256AF2, { 0x30C4C0, 0x30C6C0, 0x30C8C0 }, 4, 2 }, { 0x256B10, { 0x314000, 0x314120, 0x3142E0 }, 4, 0 },
        { 0x256B2E, { 0x3181E0, 0x3183C0, 0x3185A0 }, 7, 0 }, { 0x257A88, { 0x3204A0, 0x3205E0, 0x320720 }, 4, 5 },
        { 0x256B4C, { 0x325140, 0x3252E0, 0x3254E0 }, 6, 1 } };
    static u16 pic[5][1024]; static u8 have[5];
    if (!have[who]) for (int i = 0; i < 1024; i++) {
        int x = F[who].x + (i & 31) / 2, y = F[who].y + i / 64, b = 7 - (x & 7);
        const u8 *t = &g_rom[F[who].row[y >> 3] + 32 * (x >> 3) + 2 * (y & 7)], *q = &g_rom[F[who].pal - 2];
        int c = (t[0] >> b & 1) | (t[1] >> b & 1) << 1 | (t[16] >> b & 1) << 2 | (t[17] >> b & 1) << 3;
        if (who == 2 && y < 8 && x < 8) c = 0;                  // that corner of Bowser is empty
        pic[who][i] = c ? snes_rgb(w16(q + 2 * c)) : panel_ground(60);
    }
    have[who] = 1;
    return pic[who];
}
static void party(void) {
    RpgMember m[5]; char nm[5][12]; int n = 0;
    for (int k = 0; k < party_size(); k++) {
        int who = SA.iram[0x33 + k]; if (who > 4) continue;
        const u8 *c = &pram[0x1F800 + 20 * who], *b = fighter(who);
        hero_name(nm[n], who);
        m[n] = (RpgMember){ nm[n], c[0], b ? w16(b + 0x11) : w16(c + 1), b ? w16(b + 0x13) : w16(c + 3), 0, -1, NULL, face(who), 32, 32 };
        n++;
    }
    rpg_party(m, n);
}
static void title(const char *place) {
    char s[40]; snprintf(s, sizeof s, "FP %d/%d   %d coins", pram[0x1F8B1], pram[0x1F8B2], w16(&pram[0x1F8AF]));
    rpg_title(place, s);
}

// ------------------------------------------------------------------ enemies
static void enemies(void) {
    RpgEnemy e[6]; char nm[6][16]; int n = 0;
    for (int i = 0; i < 6; i++) {
        const u8 *b = &pram[0xFC00 + 0x80 * i]; int hp = w16(b + 0x11), hpm = w16(b + 0x13);
        if (b[0] & 0x80 || (!hp && hpm) || hp > hpm || hpm == 0x5555 || (!hpm && !b[1] && !b[0x0F])) continue;       // some have no HP at all
        name(nm[n], &g_rom[0x3992D1 + 13 * b[1]], 13, 1);
        e[n] = (RpgEnemy){ nm[n], hp, hpm }; n++;
    }
    rpg_enemies(e, n);
}

// ------------------------------------------------------------------ map
#define A 1024                                                  // an area is 1024 x 1024 pixels at most
static u16 full[A][A], half[A / 2][A / 2], pic[A / 2 * A / 2]; static int zoom;
static struct { int x, y, w, h, pw, ph, ox, oy, s; } box;       // the part of the area that belongs to this place, its size as a picture, where it is in there; s: size in 256ths

// one pixel of a layer in a quarter block: colour number, bit 8 = in front
static int dot(const u8 *blocks, int b, int x, int y) {
    int e = w16(&blocks[8 * b + 4 * (y >> 3) + 2 * (x >> 3)]);
    int fx = e & 0x4000 ? x & 7 : 7 - (x & 7), fy = e & 0x8000 ? 7 - (y & 7) : y & 7;
    const u16 *t = &tcopy[(e & 0x3FF) * 16 + fy];
    int c = (t[0] >> fx & 1) | (t[0] >> (fx + 8) & 1) << 1 | (t[8] >> fx & 1) << 2 | (t[8] >> (fx + 8) & 1) << 3;
    return c ? (e >> 10 & 7) << 4 | c | (e & 0x2000) >> 5 : 0;
}
static int dot3(int tx, int ty, int x, int y) {         // the third layer has four colours
    int e = w16(&pram[0x17000 + 8 * pram[0x14000 + 64 * ty + tx] + 4 * (y >> 3) + 2 * (x >> 3)]);
    int fx = e & 0x4000 ? x & 7 : 7 - (x & 7), fy = e & 0x8000 ? 7 - (y & 7) : y & 7;
    u16 t = tcopy[(e & 0x3FF) * 8 + fy]; int c = (t >> fx & 1) | (t >> (fx + 8) & 1) << 1;
    return c ? (e >> 10 & 7) << 2 | c : 0;
}
static u16 blend(int a, int b) {                         // the way the picture chip does it
    int r = 0;
    for (int i = 0; i < 15; i += 5) {
        int v = (a >> i & 31) + (mix.minus ? -(b >> i & 31) : (b >> i & 31));
        if (v < 0) v = 0;
        if (mix.half) v >>= 1;
        r |= (v > 31 ? 31 : v) << i;
    }
    return (u16)r;
}
static u16 mean(unsigned a, unsigned b, unsigned c, unsigned d) {
    return (u16)((((a & 0xF81F) + (b & 0xF81F) + (c & 0xF81F) + (d & 0xF81F)) >> 2 & 0xF81F) | (((a & 0x7E0) + (b & 0x7E0) + (c & 0x7E0) + (d & 0x7E0)) >> 2 & 0x7E0));
}
typedef struct { short a, b, c; u16 p[16][16], h[8][8]; } Block;
static const Block *block(int tx, int ty, int third, int fresh) {       // most of them come back many times
    static Block done[1024];
    if (fresh) for (int i = 0; i < 1024; i++) done[i].a = -1;
    int a = w16(&pram[0x10000 + 128 * ty + 2 * tx]) & 511, b = w16(&pram[0x12000 + 128 * ty + 2 * tx]) & 511, c = third ? pram[0x14000 + 64 * ty + tx] : 0;
    Block *k = &done[(a * 7 + b * 131 + c * 37) & 1023];
    if (k->a == a && k->b == b && k->c == c) return k;
    k->a = (short)a; k->b = (short)b; k->c = (short)c;
    for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) {
        int c1 = dot(&pram[0x15000], a, x, y), c2 = dot(&pram[0x16000], b, x, y), one = c1 && ((c1 & 0x100) || !(c2 & 0x100));
        int n = (one ? c1 : c2) & 255, m = ccopy[n];
        if (third) {
            int c3 = dot3(tx, ty, x, y);
            if (!n && mix.sky) m = ccopy[c3];
            if (c3 && mix.over && (n ? one ? mix.math1 : mix.math2 : mix.math0)) m = blend(m, ccopy[c3]);
        }
        k->p[y][x] = snes_rgb(m);
    }
    for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) k->h[y][x] = mean(k->p[2 * y][2 * x], k->p[2 * y][2 * x + 1], k->p[2 * y + 1][2 * x], k->p[2 * y + 1][2 * x + 1]);
    return k;
}
static void draw_area(int at) {
    // several rooms share one area; the game shows only a window of it, in blocks of 16 pixels
    const u8 *l = &g_rom[0x1D0040 + 18 * at]; int x0 = l[2] & 63, y0 = l[3] & 63, x1 = l[4] & 63, y1 = l[5] & 63;
    if (x1 <= x0 || y1 <= y0) { x0 = y0 = 0; x1 = y1 = 63; }
    int third = (mix.sky && !l[9]) || mix.over;
    block(x0, y0, third, 1);
    for (int ty = y0; ty <= y1; ty++) for (int tx = x0; tx <= x1; tx++) {
        const Block *k = block(tx, ty, third, 0);
        for (int y = 0; y < 8; y++) memcpy(&half[ty * 8 + y][tx * 8], k->h[y], 16);
    }
    u16 none = snes_rgb(ccopy[0]);                              // nothing but the background at the sides: leave it away
    x0 *= 8; y0 *= 8; x1 = x1 * 8 + 8; y1 = y1 * 8 + 8;
    #define ROW(Y) ({ int e = 1; for (int x = x0; x < x1 && e; x++) e = half[Y][x] == none; e; })
    #define COL(X) ({ int e = 1; for (int y = y0; y < y1 && e; y++) e = half[y][X] == none; e; })
    while (y0 < y1 - 8 && ROW(y0)) y0++;
    while (y1 > y0 + 8 && ROW(y1 - 1)) y1--;
    while (x0 < x1 - 8 && COL(x0)) x0++;
    while (x1 > x0 + 8 && COL(x1 - 1)) x1--;
    if (half[y0][x0] != none && half[y0][x1 - 1] != none && half[y1 - 1][x0] != none && half[y1 - 1][x1 - 1] != none) none = 0;        // a picture to its corners: black around it
    box.x = 2 * x0; box.y = 2 * y0; box.w = 2 * (x1 - x0); box.h = 2 * (y1 - y0);
    // half size, but a small room is shown larger, and zoomed out everything is on the page
    int sx = (RPG_MW - 8) * 256 / box.w, sy = (RPG_MH - 8) * 256 / box.h, s = sx < sy ? sx : sy;
    if (s > 256) s = 256;
    if (!zoom && s < 128) s = 128;
    int w = box.w * s >> 8, h = box.h * s >> 8;
    box.s = s; box.pw = w + 8 > RPG_MW ? w : RPG_MW; box.ph = h + 8 > RPG_MH ? h : RPG_MH; box.ox = (box.pw - w) / 2; box.oy = (box.ph - h) / 2;
    if (box.pw != w || box.ph != h) for (int i = 0; i < box.pw * box.ph; i++) pic[i] = none;
    if (s == 128) { for (int y = 0; y < h; y++) memcpy(&pic[(y + box.oy) * box.pw + box.ox], &half[y0 + y][x0], (size_t)w * 2); return; }
    const u16 *from = &half[0][0]; int row = A / 2, f = 32768 / s;
    if (s > 128) {
        for (int ty = y0 / 8; ty <= (y1 - 1) / 8; ty++) for (int tx = x0 / 8; tx <= (x1 - 1) / 8; tx++) {
            const Block *k = block(tx, ty, third, 0);
            for (int y = 0; y < 16; y++) memcpy(&full[ty * 16 + y][tx * 16], k->p[y], 32);
        }
        from = &full[0][0]; row = A; f = 65536 / s; x0 *= 2; y0 *= 2; x1 *= 2; y1 *= 2;
    }
    int q = f / 4;                                              // each point is the mean of four
    for (int y = 0; y < h; y++) {
        int Y = y * f + q, ya = y0 + (Y >> 8), yb = y0 + ((Y + 2 * q) >> 8);
        if (yb >= y1) yb = y1 - 1;
        const u16 *ra = &from[ya * row], *rb = &from[yb * row]; u16 *o = &pic[(y + box.oy) * box.pw + box.ox];
        for (int x = 0; x < w; x++) {
            int X = x * f + q, xa = x0 + (X >> 8), xb = x0 + ((X + 2 * q) >> 8);
            if (xb >= x1) xb = x1 - 1;
            o[x] = mean(ra[xa], ra[xb], rb[xa], rb[xb]);
        }
    }
}
static const u8 *place(int i) { return &g_rom[0x3EF830 + 16 * i]; }     // of the world map: x, y, flag, bit 6 = only a sign
static void place_name(char *out, int i) {
    out[0] = 0;
    if (i < 56) name(out, &g_rom[0x3EFD80 + w16(&g_rom[0x3EFD00 + 2 * i])], 24, 0);
}

// ------------------------------------------------------------------ the guide
enum { WORLD = 1000, NODES = WORLD + 56, STEPS = sizeof STEP / sizeof *STEP };
static int flag(int n) { return n < 0 || (g_sram[0x3040 + (n >> 3)] >> (n & 7) & 1); }
static int open_flag(int n) { return flag((0x7065 - 0x7040) * 8 + n); }        // the flags the world map counts
typedef struct { short x, y, z, who, to; } Way;      // x < 0: happens by itself
static Way hop[40]; static short hop_from[40]; static int hops;  // the way to the goal

static int ways(int from, Way *o, int max, int all) {   // everything that leads out of an area or a place
    int n = 0;
    #define ADD(X, Y, Z, P, T) do { if (n < max) o[n++] = (Way){ (short)(X), (short)(Y), (short)(Z), (short)(P), (short)(T) }; } while (0)
    if (from < WORLD) {
        const u8 *e = &g_rom[0x1D0000 + w16(&g_rom[0x1D2D64 + 2 * from])], *end = &g_rom[0x1D0000 + w16(&g_rom[0x1D2D66 + 2 * from])];
        for (; from < 511 && e + 5 <= end; e += (e[1] & 0x40 ? 5 : 8) + (e[1] >> 7))
            ADD(e[2] & 127, e[3] & 127, e[4] & 31, -1, e[1] & 0x40 ? WORLD + e[0] : e[0] | (e[1] & 1) << 8);
        for (unsigned i = 0; i < sizeof WAY / sizeof *WAY; i++) if (WAY[i].from == from && flag(WAY[i].flag) && (all & 2 || WAY[i].x >= 0)) ADD(WAY[i].x, WAY[i].y, WAY[i].z, WAY[i].who, WAY[i].to);
        return n;
    }
    const u8 *p = place(from - WORLD);
    if (p[3] & 0x40) { for (int k = 6; k < 8; k++) if (p[k] < 56 && (all & 1 || open_flag(place(p[k])[2]))) ADD(-1, 0, 0, -1, WORLD + p[k]); }
    else for (unsigned i = 0; i < sizeof DOOR / sizeof *DOOR; i++) if (DOOR[i][0] == from - WORLD) ADD(-1, 0, 0, -1, DOOR[i][1]);
    for (int k = 8; k < 16; k += 2) if (p[k] != 0xFF && (all & 1 || open_flag(p[k]))) ADD(-1, 0, 0, -1, WORLD + (p[k + 1] >> 1));
    return n;
}
static int find_way(int from, int to, int all) {        // the fewest doors
    static short queue[NODES], prev[NODES]; static Way by[NODES]; Way w[64];
    memset(prev, 0xFF, sizeof prev); hops = 0;
    int a = 0, b = 0; queue[b++] = (short)from; prev[from] = (short)from;
    while (a < b && prev[to] < 0) {
        int at = queue[a++], n = ways(at, w, 64, all);
        for (int i = 0; i < n; i++) if ((unsigned)w[i].to < NODES && prev[w[i].to] < 0) { prev[w[i].to] = (short)at; by[w[i].to] = w[i]; queue[b++] = w[i].to; }
    }
    if (prev[to] < 0) return 0;
    int n = 0; for (int at = to; at != from; at = prev[at]) n++;
    for (int at = to, k = n; at != from; at = prev[at]) if (--k < 40) { hop[k] = by[at]; hop_from[k] = prev[at]; }
    hops = n < 40 ? n : 40;
    return 1;
}
static int step_flags(void) {                           // the one after the last that is done
    int s = 0;
    for (int i = 0; i < STEPS; i++) if (STEP[i].flag >= 0 && !STEP[i].side && flag(STEP[i].flag)) s = i + 1;
    while (STEP[s].side && flag(STEP[s].flag)) s++;          // errands that can be done earlier or later
    return s;
}
static int step_seen = -1;                               // a battle uses the memory of the flags for something else
static int step_now(void) { return step_seen < 0 ? 0 : step_seen; }
static void step_tick(void) {
    static int cand = -1, n; int s;
    if (module(S.ram) != FIELD && !(module(S.ram) == MENU && (S.ram[0x58] == 2 || step_seen < 0))) { n = 0; return; }
    s = step_flags();
    if (s != cand) { cand = s; n = 0; }
    if (++n >= (s == step_seen - 1 ? 7200 : 8)) step_seen = s;      // a scene can put a flag back for a moment
}
static int guide(int at) {                              // the step; the way there from an area or a place is in hop
    static int was_at = -1, was_step; static u32 was_key;
    static int wait; int s = step_now(); u32 key = 0;
    for (int i = 0x3065; i < 0x3080; i++) key = key * 33 + g_sram[i];          // the flags that open ways
    if (at != was_at || s != was_step || key != was_key) {
        was_at = at; was_step = s; was_key = key; hops = 0; wait = 1; panel_again = 1; return s;     // the map itself comes first
    }
    if (wait) {
        wait = 0;
        for (int how = 0; at != STEP[s].area && how < 3; how++) if (find_way(at, STEP[s].area, how + (how > 0))) break;   // 1: every way of the world map open, 2: also what happens by itself
    }
    if (at == 230 && hops && hop[0].to == 232) {        // one clearing again and again: the script counts the right turns in 7045.0-4
        int f = g_sram[0x3045], turn = f & 16 ? 1 : f & 11 ? 0 : 2;
        static const u8 T[3][2] = { { 9, 44 }, { 3, 46 }, { 9, 64 } };
        hop[0].x = T[turn][0]; hop[0].y = T[turn][1];
    }
    return s;
}
static void next(int s, int at) {
    if (step_seen < 0) { rpg_next("", ""); return; }
    static const short doors[] = { 321, 322, 376, 377, 452, 454, 455, 456, 457, 458, 459, 460, 461, 462, 463, 464, 465, 466, 467, 468 };
    if (STEP[s].area == 266) for (unsigned i = 0; i < sizeof doors / sizeof *doors; i++) if (doors[i] == at) { rpg_next("Finish 4 of the 6 doors", STEP[s].where); return; }
    if (STEP[s].area == 159 && (at == 145 || at == 157 || at == 158)) { rpg_next("Light the flowers to pass", STEP[s].where); return; }
    rpg_next(STEP[s].what, STEP[s].where);
}

// ------------------------------------------------------------------ the maps
static void world_map(void) {                           // the game's own picture of it, a little smaller
    static u16 view[224][256]; static int have; char s[32];
    enum { N = 201, D = 256 };
    int at = pram[0x9E5], st, goal = -1;
    if (at >= 56) at = 0;
    rpg_area(RPG_MH);
    int now = !P.forcedBlank && P.brightness == 15;     // between two pictures of the map: the old one, without marks
    if (now) { memcpy(view, g_fb, sizeof view); have = 1; }
    st = guide(WORLD + at);
    if (hops) {                                         // as far as the way stays on this picture
        goal = at;
        for (int i = 0; i < hops && hop[i].to >= WORLD; i++) {
            const u8 *p = place(goal); int to = hop[i].to - WORLD;
            if (p[3] & 0x40 && (p[6] == to || p[7] == to)) break;               // a sign: from here on to another picture
            goal = to;
        }
    }
    int h = RPG_MH * D / N, y0 = (goal >= 0 ? (place(at)[1] + place(goal)[1]) / 2 : place(at)[1]) - h / 2;
    if (y0 > 224 - h) y0 = 224 - h;
    if (y0 < 0) y0 = 0;
    RpgView v = { 0, y0, N, D };
    if (have) for (int y = 0; y < RPG_MH; y++) for (int x = 0; x < RPG_MW; x++) rpg_mpix(x, RPG_MY + y, view[y0 + y * D / N][x * D / N]);
    if (now) rpg_you(rpg_vx(v, place(at)[0]), rpg_vy(v, place(at)[1]));
    if (now && goal >= 0) {
        int gx = rpg_vx(v, place(goal)[0]), gy = rpg_vy(v, place(goal)[1]);
        rpg_goal(gx, gy, NULL);
    }
    next(st, WORLD + at);
    place_name(s, at); title(s);
}
// where a spot of the guide is now, in pixels of the area: people walk about, or a scene has put them somewhere else
static void spot(int x, int y, int z, int who, int *px, int *py) {
    const u8 *o = &g_sram[0x22A0 + 0x60 * who];
    *px = x * 32 + (y & 1) * 16; *py = y * 8 - z * 16;
    if (who >= 0 && who < 28 && w16(o) | w16(o + 2)) { *px = w16(o) >> 4 & 1023; *py = (w16(o + 2) - w16(o + 4)) >> 4 & 1023; }
}
static void area_map(void) {
    static int pic_area = -1, pic_serial, pic_zoom, lx, ly; static u32 pic_key;
    char s[32]; int now = area(), st = guide(now), ready = varea == now, gx = -1, gy = 0, mark = 0;
    int px = w16(&g_sram[0x2000]) >> 4 & 1023, py = (w16(&g_sram[0x2002]) - w16(&g_sram[0x2004])) >> 4 & 1023;
    if (ready) {
        u32 key = 0; for (int i = 0x10000; i < 0x14000; i += 4) key = key * 33 + (u32)(pram[i] | pram[i + 1] << 8 | pram[i + 2] << 16);
        if (pic_area != now || key != pic_key || vserial != pic_serial || zoom != pic_zoom) { draw_area(now); pic_area = now; pic_key = key; pic_serial = vserial; pic_zoom = zoom; }
        #define PX(v) ((((v) - box.x) * box.s >> 8) + box.ox)
        #define PY(v) ((((v) - box.y) * box.s >> 8) + box.oy)
        lx = PX(px); ly = PY(py);
        if (scene < 120 && step_seen >= 0) {                    // the one red dot; none during a scene, or when the place is not known
            if (now == STEP[st].area) { if (STEP[st].x >= 0) { spot(STEP[st].x, STEP[st].y, STEP[st].z, STEP[st].who, &gx, &gy); mark = 1; } }
            else if (hops && hop[0].x >= 0) { spot(hop[0].x, hop[0].y, hop[0].z, hop[0].who, &gx, &gy); mark = 1; }
            if (mark && (gx < box.x - 24 || gy < box.y - 24 || gx > box.x + box.w + 24 || gy > box.y + box.h + 24)) mark = 0;       // not in this room
        }
    }
    if (pic_area < 0) { rpg_area(RPG_MH); text_c(&font_14, RPG_MW / 2, 80, module(pram) == MENU ? "The map comes" : "Reading the map...", RPG_GREY); if (module(pram) == MENU) text_c(&font_14, RPG_MW / 2, 98, "after this menu", RPG_GREY); }
    else {                                              // the old place without marks until the new one is there
        RpgView v = rpg_map_goal(pic, box.pw, box.ph, box.pw, lx, ly, mark ? PX(gx) : lx, mark ? PY(gy) : ly, RPG_MH);
        if (ready) { rpg_you(rpg_vx(v, lx), rpg_vy(v, ly)); if (mark) rpg_goal(rpg_vx(v, PX(gx)), rpg_vy(v, PY(gy)), NULL); }
    }
    next(st, now);
    int i = g_sram[0x30DF]; s[0] = 0;
    if (!st) place_name(s, 1); else if (i < 56 && !(place(i)[3] & 0x40)) place_name(s, i);      // "To ...": only a signpost on the map
    title(s);
}

// ------------------------------------------------------------------ items
static int item_page;
static void items(void) {
    static const struct { const char *kind; int at, n; } L[3] = { { NULL, 0x1F882, 29 }, { "gear", 0x1F864, 30 }, { "special", 0x1F89F, 16 } };
    static char nm[75][16]; const char *names[75], *kinds[75]; int count[75], id[75], n = 0;
    for (int p = 0; p < 3; p++) for (int i = 0, first = n; i < L[p].n; i++) {
        int v = pram[L[p].at + i], k = first; if (v == 0xFF || v >= 0xB1) continue;
        while (k < n && id[k] != v) k++;
        if (k == n) { id[n] = v; item_name(nm[n], v); names[n] = nm[n]; kinds[n] = L[p].kind; count[n++] = 0; }
        count[k]++;
    }
    title("Items");
    item_page %= rpg_list(names, kinds, count, n, item_page, "Nothing yet");
}

void panel_draw(int tab) {
    reading = 1; __sync_synchronize();
    if (!party_size()) text_c(&font_14, 160, 100, "Start or load a game first.", RPG_GREY);
    else if (tab == 1) items();
    else {
        party();
        if (module(pram) == BATTLE) { char s[32]; int i = g_sram[0x30DF]; s[0] = 0; if (!step_seen) i = 1; if (i < 56 && !(place(i)[3] & 0x40)) place_name(s, i); title(s); enemies(); }
        else if (on_world()) world_map();
        else area_map();
    }
    __sync_synchronize(); reading = 0;
}
int panel_tap(int tab, int x, int y) {
    (void)x; (void)y;
    if (tab == 0) zoom ^= 1;
    if (tab == 1) item_page++;
    return 1;
}
