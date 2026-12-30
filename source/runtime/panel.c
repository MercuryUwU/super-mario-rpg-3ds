// Bottom screen: drawing helpers, the bar and the Save page. See panel.h.
#include "panel.h"

volatile int panel_again; u8 pram[0x20000]; u16 *bfb; PanelUi ui = { .speed = 1, .size = 1, .pressed = B_NONE };

__attribute__((weak)) const u8 panel_colors[9] = { 20, 26, 62, 130, 146, 200, 84, 108, 196 };
#define GND(i) panel_colors[i]
#define EDG(i) panel_colors[3 + (i)]
#define BTN(i) panel_colors[6 + (i)]
static int first_look(void) { return GND(0) == 20 && GND(1) == 26 && GND(2) == 62; }
u16 panel_look(u16 first, u16 own) { return first_look() ? first : own; }
u16 panel_ground(int p) { return rgb(GND(0) * p / 100, GND(1) * p / 100, GND(2) * p / 100); }
static int part(int a, int b, int pct) { return a + (b - a) * pct / 100; }
u16 panel_edge(void) { return panel_look(rgb(92, 104, 150), rgb(part(GND(0), EDG(0), 65), part(GND(1), EDG(1), 65), part(GND(2), EDG(2), 65))); }
int panel_reddish(void) { return GND(0) > GND(1) + GND(2); }
static u16 soft(int pct) { return rgb(part(GND(0), 235, pct), part(GND(1), 235, pct), part(GND(2), 245, pct)); }      // quiet letters
void bmix(int x, int y, u16 c, int a) {
    if ((unsigned)x >= 320 || (unsigned)y >= 240 || a <= 0) return;
    u16 *p = &bfb[x * 240 + 239 - y];
    int r = ((*p >> 11) * (255 - a) + (c >> 11) * a) / 255, g = ((*p >> 5 & 63) * (255 - a) + (c >> 5 & 63) * a) / 255, b = ((*p & 31) * (255 - a) + (c & 31) * a) / 255;
    *p = (u16)(r << 11 | g << 5 | b);
}
void fill(int x, int y, int w, int h, u16 c) {
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > 320) w = 320 - x;
    if (y + h > 240) h = 240 - y;
    for (int i = 0; i < w; i++) { u16 *p = &bfb[(x + i) * 240 + 240 - y - h]; for (int k = 0; k < h; k++) p[k] = c; }
}
void frame(int x, int y, int w, int h) {
    u16 e = panel_edge();
    fill(x + 1, y + 1, w - 2, h - 2, panel_ground(100));
    fill(x + 1, y, w - 2, 1, e); fill(x + 1, y + h - 1, w - 2, 1, e); fill(x, y + 1, 1, h - 2, e); fill(x + w - 1, y + 1, 1, h - 2, e);
}
void bar(int x, int y, int w, int h, int v, int max, u16 c) {
    int k = max > 0 ? (v >= max ? w : v * w / max) : 0;
    if (v > 0 && k < 1) k = 1;
    fill(x, y, k, h, c); fill(x + k, y, w - k, h, panel_look(rgb(50, 54, 78), panel_ground(45)));
}
int text_w(const Font *f, const char *s) { int w = 0; for (; *s; s++) w += f->w[(*s < 32 || *s > 126 ? '?' : *s) - 32]; return w; }
void text(const Font *f, int x, int y, const char *s, u16 c) {
    for (; *s; s++) {
        int g = (*s < 32 || *s > 126 ? '?' : *s) - 32, w = f->w[g];
        const u8 *p = f->data + f->off[g];
        for (int yy = 0; yy < f->h; yy++) for (int xx = 0; xx < w; xx++) if (p[yy * w + xx]) bmix(x + xx, y + yy, c, p[yy * w + xx]);
        x += w;
    }
}
void text_c(const Font *f, int cx, int cy, const char *s, u16 c) {
    int x = cx - text_w(f, s) / 2, y = cy - f->h / 2;
    text(f, x, y + 1, s, rgb(0, 0, 0)); text(f, x, y, s, c);
}
void text_r(const Font *f, int x, int y, const char *s, u16 c) { text(f, x - text_w(f, s), y, s, c); }
void button(int x, int y, int w, int h, int r, int g, int b, const Font *f, const char *label, int down) {
    const int R = 5;
    if (down) { r = r * 3 / 5; g = g * 3 / 5; b = b * 3 / 5; }
    for (int yy = 0; yy < h; yy++) {
        int k = 270 - yy * 90 / h;                          // light at the top
        #define SH(v) ((v) * k / 256 > 255 ? 255 : (v) * k / 256)
        u16 c = yy == 0 ? rgb(SH(r) + (255 - SH(r)) / 3, SH(g) + (255 - SH(g)) / 3, SH(b) + (255 - SH(b)) / 3) : rgb(SH(r), SH(g), SH(b));
        int cut = 0, d = yy < R ? R - yy : yy >= h - R ? yy - (h - R - 1) : 0;
        while (cut < R && (R - cut) * (R - cut) + d * d > R * R + 2 && d) cut++;
        for (int xx = cut; xx < w - cut; xx++) bpix(x + xx, y + yy, c);
    }
    text_c(f, x + w / 2, y + h / 2, label, rgb(255, 255, 255));
}
u16 snes_rgb(int c) { return (u16)((c & 31) << 11 | (c >> 5 & 31) << 6 | (c >> 10 & 31)); }
static u16 backdrop(int y) { return panel_look(rgb(14 + y / 24, 18 + y / 20, 44 + y / 8), panel_ground(62 + y / 12)); }
u16 (*const panel_backdrop)(int y) = backdrop;

// ------------------------------------------------------------------ layout
typedef struct { s16 x, y, w, h; } Box;
static const Box page[] = { { 8, 30, 149, 60 }, { 163, 30, 149, 60 }, { 8, 97, 98, 34 }, { 111, 97, 98, 34 }, { 214, 97, 98, 34 }, { 8, 138, 304, 44 } };
int panel_ntabs(void) { int n = 0; while (n < 4 && panel_tabs[n]) n++; return n; }
static Box bar_box(int i) {             // B_SPEED, B_TAB1...
    int sp = ui.can_speed ? 62 : 0, n = panel_ntabs() + 1, w = 316 - sp;
    if (i == B_SPEED) return (Box){ 258, 209, sp ? 60 : 0, 29 };
    i -= B_TAB1;
    return (Box){ (s16)(2 + w * i / n), 209, (s16)(w * (i + 1) / n - w * i / n - 2), 29 };
}
static int in(Box b, int x, int y) { return x >= b.x && x < b.x + b.w && y >= b.y && y < b.y + b.h; }
int panel_hit(int x, int y) {
    int n = panel_ntabs();
    if (in(bar_box(B_SPEED), x, y)) return B_SPEED;
    for (int i = 0; i <= n; i++) if (in(bar_box(B_TAB1 + i), x, y)) return B_TAB1 + i;
    if (y >= PANEL_H) return B_NONE;
    if (ui.tab < n) return B_PAGE;
    for (int i = B_SAVE; i <= B_SIZE; i++) if (in(page[i], x, y)) return i;
    return B_NONE;
}

#define IDLE(i) part(GND(i), BTN(i), 42)                    // a button that is not the page shown
static void save_page(void) {
    static const char *const size_name[3] = { "Original", "4:3", "Full" };
    char s[96];
    snprintf(s, sizeof s, ui.battery ? "v%s   bat %d/5%s" : "v%s", ui.version, ui.battery, ui.charging ? " +" : "");
    text_r(&font_11, 312, 9, s, panel_look(rgb(170, 176, 200), soft(72)));
    int room = 296 - text_w(&font_11, s);                   // long names get smaller letters
    const Font *tf = text_w(&font_18, ui.title) <= room ? &font_18 : text_w(&font_14, ui.title) <= room ? &font_14 : &font_11;
    text(tf, 8, 3 + (font_18.h - tf->h) / 2, ui.title, rgb(255, 214, 60));
#define BT(i, r, g, b, f, l) button(page[i].x, page[i].y, page[i].w, page[i].h, r, g, b, f, l, ui.pressed == i)
    #define MID(i) part(GND(i), BTN(i), 70)
    BT(B_SAVE, MID(0), MID(1), MID(2), &font_18, "Save"); BT(B_LOAD, MID(0), MID(1), MID(2), &font_18, "Load");
    for (int i = 0; i < 3; i++) {
        snprintf(s, sizeof s, "Slot %d: %s", i + 1, ui.used[i] ? "saved" : "empty");
        if (i == ui.slot) BT(B_SLOT1 + i, BTN(0), BTN(1), BTN(2), &font_11, s); else BT(B_SLOT1 + i, IDLE(0), IDLE(1), IDLE(2), &font_11, s);
    }
    snprintf(s, sizeof s, "Screen size: %s", size_name[ui.size]);
    BT(B_SIZE, IDLE(0), IDLE(1), IDLE(2), &font_14, s);
    if (ui.status[0]) text_c(&font_11, 160, 195, ui.status, rgb(150, 255, 170));
    else {
        text(&font_11, 8, 193, ui.perf, panel_look(rgb(120, 128, 156), soft(58)));
        text_r(&font_11, 312, 193, game_talk ? "START: skip talk" : "HOME: quit", panel_look(rgb(170, 176, 200), soft(72)));
    }
}
void panel_paint(u16 *to) {
    bfb = to;
    int n = panel_ntabs();
    if (ui.tab > n) ui.tab = n;
    for (int y = 0; y < 240; y++) { u16 c = backdrop(y); u16 *p = &bfb[239 - y]; for (int x = 0; x < 320; x++, p += 240) *p = c; }
    if (ui.tab < n) panel_draw(ui.tab); else save_page();
    for (int y = PANEL_H; y < 240; y++) { u16 c = y == PANEL_H ? panel_edge() : panel_look(rgb(8, 10, 24), panel_ground(35)); u16 *p = &bfb[239 - y]; for (int x = 0; x < 320; x++, p += 240) *p = c; }
    int idle[3] = { IDLE(0), IDLE(1), IDLE(2) };
    for (int i = 0; i <= n; i++) {
        Box b = bar_box(B_TAB1 + i);
        const char *l = i < n ? panel_tabs[i] : "Save";
        const Font *f = text_w(&font_14, l) + 6 <= b.w ? &font_14 : &font_11;
        if (i == ui.tab) button(b.x, b.y, b.w, b.h, BTN(0), BTN(1), BTN(2), f, l, 0); else button(b.x, b.y, b.w, b.h, idle[0], idle[1], idle[2], f, l, ui.pressed == B_TAB1 + i);
    }
    if (ui.can_speed) {
        Box b = bar_box(B_SPEED); char s[16]; snprintf(s, sizeof s, talk_skip ? "Skip" : "%dx", ui.speed);
        int on = ui.speed > 1 || talk_skip;
        button(b.x, b.y, b.w, b.h, on ? BTN(0) : idle[0], on ? BTN(1) : idle[1], on ? BTN(2) : idle[2], &font_14, s, 0);
    }
}

// ------------------------------------------------------------------ START skips dialogue
int talk_skip;
u16 talk_pad(u16 pad) {
    static u16 last; static int quiet, clock, eat;
    if (!game_talk) return pad;
    u16 fresh = pad & (u16)~last; last = pad;
    int t = game_talk();
    if (!talk_skip) { if (t > 0 && fresh & PAD_START) { talk_skip = eat = 1; quiet = 0; } }
    else if (t < 0 || fresh) { talk_skip = 0; if (fresh & PAD_START) eat = 1; }
    if (!(pad & PAD_START)) eat = 0;
    if (eat) pad &= (u16)~PAD_START;                        // the game does not see this press
    if (!talk_skip) return pad;
    quiet = t > 0 ? 0 : quiet + 1;
    if (quiet > 240) { talk_skip = 0; return pad; }         // four seconds of the game without talk: over
    if (t > 0) pad = t == 2 && (clock++ & 3) < 2 ? PAD_A : 0;
    return pad;
}
