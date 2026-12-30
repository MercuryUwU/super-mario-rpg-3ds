// PPU. Registers come from LakeSnes; the picture is drawn a line at a time by the fast renderer
// below. Rare modes (hi-res, direct colour) use the per-pixel reference, which
// also checks the fast renderer in the host test build (g_ppu_check).
#include <stdio.h>
#include <stdlib.h>
#include "snes.h"

int g_ppu_check; u32 g_ppu_check_bad, g_ppu_slow_lines;
static u16 ref_line[256];
static inline u16 ppu_out(const Ppu *p, int c) {      // BGR555 -> RGB565 with the screen brightness
    u32 r = c & 31, g = c >> 5 & 31, b = c >> 10 & 31, k = p->brightness;
    if (k != 15) { r = r * k / 15; g = g * k / 15; b = b * k / 15; }
    return (u16)(r << 11 | g << 6 | (g >> 4) << 5 | b);
}
static u32 oam_gen, cg_gen; static bool oam_dirty = true;   // counts of changes
u32 vram_dirty = ~0u;
// what the lines are drawn from: a copy of the memories, brought up to date before a line is queued. The game's next
// writes then do not have to wait for the lines that are not drawn yet.
static struct { u16 vram[0x8000], oam[0x100]; u8 highOam[0x20]; } V;
static u8 objPixelBuffer[256], objPriorityBuffer[256];   // reference renderer only
#include "lakesnes/ppu_core.h"

void ppu_invalidate(void) { oam_gen++; cg_gen++; vram_dirty = ~0u; oam_dirty = true; }

// ------------------------------------------------------------------ tables
// one bitplane byte -> 8 pixels, one per byte; [0] normal, [1] mirrored
static u32 spreadL[2][256], spreadR[2][256];
static u16 zval[10][5][4];          // z<<12 | layer<<8 for a mode, layer and priority (0 = not shown)
static u8 bri[16][32];
static int tables;
static void init_tables(void) {
    tables = 1;
    for (int v = 0; v < 256; v++) for (int i = 0; i < 4; i++) {
        if (v >> (7 - i) & 1) spreadL[0][v] |= 1u << (i * 8);
        if (v >> (3 - i) & 1) spreadR[0][v] |= 1u << (i * 8);
        if (v >> i & 1) spreadL[1][v] |= 1u << (i * 8);
        if (v >> (i + 4) & 1) spreadR[1][v] |= 1u << (i * 8);
    }
    for (int m = 0; m < 10; m++) for (int i = 0; i < layerCountPerMode[m]; i++)
        zval[m][layersPerMode[m][i]][prioritysPerMode[m][i]] = (u16)((12 - i) << 12 | layersPerMode[m][i] << 8);
    for (int k = 0; k < 16; k++) for (int v = 0; v < 32; v++) bri[k][v] = (u8)(v * k / 15);
}

// ------------------------------------------------------------------ windows
typedef struct { s16 l, r; } Span;
// spans of the line where the window of `layer` does (want=1) or does not (want=0) cover
static int window_spans(Ppu *p, int layer, bool want, Span *out) {
    if (!p->windowLayer[layer].window1enabled && !p->windowLayer[layer].window2enabled) {
        if (want) return 0;
        out[0].l = 0; out[0].r = 256; return 1;
    }
    int e[6] = { 0, p->window1left, p->window1right + 1, p->window2left, p->window2right + 1, 256 };
    for (int i = 1; i < 6; i++) for (int j = i; j > 0 && e[j] < e[j - 1]; j--) { int t = e[j]; e[j] = e[j - 1]; e[j - 1] = t; }
    int n = 0;
    for (int i = 0; i < 5; i++) {
        if (e[i] >= e[i + 1] || ppu_getWindowState(p, layer, e[i]) != want) continue;
        if (n && out[n - 1].r == e[i]) out[n - 1].r = (s16)e[i + 1];
        else { out[n].l = (s16)e[i]; out[n].r = (s16)e[i + 1]; n++; }
    }
    return n;
}

// ------------------------------------------------------------------ backgrounds
#define PUT4(px, from, to) do { u32 q_ = (px) >> ((from) * 8); \
    for (int k_ = (from); k_ < (to) && q_; k_++, q_ >>= 8) { u32 v_ = q_ & 0xFF; if (v_) { v_ += base; if (v_ > d[k_]) d[k_] = (u16)v_; } } } while (0)

typedef struct { u32 v; } __attribute__((packed, may_alias)) U32;      // a word at any even address
static inline u32 max2(u32 a, u32 b) {          // two 16-bit numbers at once
#ifdef __ARM_FEATURE_SIMD32
    u32 t; __asm__("usub16 %0, %1, %2\n\tsel %0, %1, %2" : "=&r"(t) : "r"(a), "r"(b) : "cc"); return t;
#else
    u32 h = a >> 16 > b >> 16 ? a : b, l = (u16)a > (u16)b ? a : b; return (h & 0xFFFF0000u) | (u16)l;
#endif
}
// four pixels; most tiles have no holes, and those go two pixels at a time (colours below 128 only)
static inline __attribute__((always_inline)) void put4(u16 *d, u32 px, u32 base, int bpp) {
    if (bpp < 8 && ((px + 0x7F7F7F7F) & 0x80808080) == 0x80808080) {
        u32 b2 = base | base << 16, e = (px & 0x00FF00FF) + b2, o = (px >> 8 & 0x00FF00FF) + b2;
        U32 *w = (U32 *)d;
        w[0].v = max2((e & 0xFFFF) | o << 16, w[0].v);
        w[1].v = max2(e >> 16 | (o & 0xFFFF0000), w[1].v);
    } else PUT4(px, 0, 4);
}
static inline __attribute__((always_inline)) void draw_bg(Ppu *p, int layer, int bpp, int mode, const u16 *z, int hs, int ly, int x0, int x1, u16 *dst) {
    const BgLayer *b = &p->bgLayer[layer];
    int big = b->bigTiles, tb = big ? 4 : 3;
    int palbase = mode == 0 ? layer << 5 : 0;
    ly &= 0x3FF;
    u32 row = b->tilemapAdr + ((u32)(ly >> tb & 31) << 5);
    if ((ly >> tb & 32) && b->tilemapHigher) row += b->tilemapWider ? 0x800 : 0x400;
    int sx = x0 + hs, x = x0 - (sx & 7);
    sx &= ~7;
    u32 wide = b->tilemapWider ? 0x400 : 0;
    u32 last = 0x10000, lastL = 0, lastR = 0;
    for (; x < x1; x += 8, sx += 8) {
        u32 col = (u32)sx >> tb;
        u32 t = V.vram[(row + (col & 31) + (col & 32 ? wide : 0)) & 0x7FFF];
        u32 base = z[t >> 13 & 1];
        if (!base) continue;
        base |= bpp == 8 ? 0 : (t >> 10 & 7) * (1u << bpp) + (u32)palbase;
        u32 L, R, key = big ? t | (u32)(sx & 8) << 14 : t;
        if (key == last) { L = lastL; R = lastR; }
        else {
            u32 num = t & 0x3FF, fy = ly & 7;
            if (big) {
                if (!(sx & 8) != !(t & 0x4000)) num++;
                if (!(ly & 8) != !(t & 0x8000)) num += 16;
                num &= 0x3FF;
            }
            if (t & 0x8000) fy = 7 - fy;
            int f = t >> 14 & 1;
            u32 a = b->tileAdr + num * 4 * (u32)bpp + fy;
            u32 w = V.vram[a & 0x7FFF];
            L = spreadL[f][w & 0xFF] | spreadL[f][w >> 8] << 1;
            R = spreadR[f][w & 0xFF] | spreadR[f][w >> 8] << 1;
            if (bpp >= 4) {
                w = V.vram[(a + 8) & 0x7FFF];
                L |= spreadL[f][w & 0xFF] << 2 | spreadL[f][w >> 8] << 3;
                R |= spreadR[f][w & 0xFF] << 2 | spreadR[f][w >> 8] << 3;
            }
            if (bpp == 8) {
                w = V.vram[(a + 16) & 0x7FFF];
                L |= spreadL[f][w & 0xFF] << 4 | spreadL[f][w >> 8] << 5;
                R |= spreadR[f][w & 0xFF] << 4 | spreadR[f][w >> 8] << 5;
                w = V.vram[(a + 24) & 0x7FFF];
                L |= spreadL[f][w & 0xFF] << 6 | spreadL[f][w >> 8] << 7;
                R |= spreadR[f][w & 0xFF] << 6 | spreadR[f][w >> 8] << 7;
            }
            last = key; lastL = L; lastR = R;
        }
        if (!(L | R)) continue;
        u16 *d = dst + x;
        if (LIKELY(x >= x0 && x + 8 <= x1)) {
            put4(d, L, base, bpp); d += 4; put4(d, R, base, bpp);
        } else {
            int from = x < x0 ? x0 - x : 0, to = x + 8 > x1 ? x1 - x : 8;
            if (from < 4) PUT4(L, from, (to < 4 ? to : 4));
            if (to > 4) { d += 4; from = from > 4 ? from - 4 : 0; PUT4(R, from, to - 4); }
        }
    }
}
static void draw_bg2(Ppu *p, int l, int m, const u16 *z, int h, int y, int a, int b, u16 *d) { draw_bg(p, l, 2, m, z, h, y, a, b, d); }
static void draw_bg4(Ppu *p, int l, int m, const u16 *z, int h, int y, int a, int b, u16 *d) { draw_bg(p, l, 4, m, z, h, y, a, b, d); }
static void draw_bg8(Ppu *p, int l, int m, const u16 *z, int h, int y, int a, int b, u16 *d) { draw_bg(p, l, 8, m, z, h, y, a, b, d); }

typedef void (*BgFn)(Ppu *, int, int, const u16 *, int, int, int, int, u16 *);
// modes 2 and 4: BG3 holds a scroll position for every column but the first; columns that share one are drawn in one go
static void draw_opt(Ppu *p, BgFn fn, int layer, const u16 *z, int y, int x0, int x1, u16 *dst) {
    const BgLayer *b = &p->bgLayer[layer];
    int fine = b->hScroll & 7, valid = layer ? 0x4000 : 0x2000, rx = x0, rh = 0, ry = -1;
    for (int c = (x0 + fine) >> 3; ; c++) {
        int x = c * 8 - fine, h = b->hScroll, v = b->vScroll;
        if (x < x0) x = x0;
        if (x < x1 && c > 0) {
            int o = ppu_getOffsetValue(p, c - 1, 0), w;
            if (p->mode == 4) { w = 0; if (o & 0x8000) { w = o; o = 0; } } else w = ppu_getOffsetValue(p, c - 1, 1);
            if (o & valid) h = (o & 0x3F8) | fine;
            if (w & valid) v = w & 0x3FF;
        }
        if (x >= x1 || ry < 0 || h != rh || y + v != ry) {
            if (ry >= 0) fn(p, layer, p->mode, z, rh, ry, rx, x < x1 ? x : x1, dst);
            if (x >= x1) break;
            rx = x; rh = h; ry = y + v;
        }
    }
}

static void draw_m7(Ppu *p, const u16 *z, int x0, int x1, u16 *dst) {
    int dx = p->m7matrix[0], dy = p->m7matrix[2];
    int X = p->m7startX + dx * (p->m7xFlip ? 255 - x0 : x0), Y = p->m7startY + dy * (p->m7xFlip ? 255 - x0 : x0);
    if (p->m7xFlip) { dx = -dx; dy = -dy; }
    const u32 base = z[0];
    const u8 *v = (const u8 *)V.vram;        // little endian: even bytes = map, odd bytes = pixels
    u16 *d = dst + x0, *e = dst + x1;
    if (!p->m7largeField) {
        // BG1 is the first layer drawn, so only the backdrop can be below it
        for (; d < e; d++, X += dx, Y += dy) {
            u32 tile = v[((u32)Y >> 11 & 127) << 8 | ((u32)X >> 11 & 127) << 1];
            u32 px = v[tile << 7 | ((u32)Y >> 8 & 7) << 4 | ((u32)X >> 7 & 14) | 1];
            if (px) *d = (u16)(px | base);
        }
        return;
    }
    bool fill = p->m7charFill;
    for (; d < e; d++, X += dx, Y += dy) {
        u32 tile;
        if (((u32)X | (u32)Y) >> 18) { if (!fill) continue; tile = 0; }
        else tile = v[((u32)Y >> 11 & 127) << 8 | ((u32)X >> 11 & 127) << 1];
        u32 px = v[tile << 7 | ((u32)Y >> 8 & 7) << 4 | ((u32)X >> 7 & 14) | 1];
        if (px) *d = (u16)(px | base);
    }
}

// ------------------------------------------------------------------ sprites
// Two threads can draw at the same time, each with its own scratch memory
typedef struct {
    u16 ob[256 + 16];                   // priority << 8 | colour, 0 = nothing
    int lo, hi;                         // the part of it that is in use
    u8 obj_list[240][34], obj_cnt[240]; // sprites on each line, in priority order
    u32 key[2];
    u16 out[256]; u32 spread[256]; u32 out_gen, spread_gen; int out_bri;   // the colours, ready for the screen and for colour math
} Ctx;
static Ctx ctxs[2];
static void obj_lists(Ctx *c, Ppu *p, u32 first, u32 gen) {
    u32 *key = c->key; u8 *obj_cnt = c->obj_cnt, (*obj_list)[34] = c->obj_list;
    u32 k = first << 8 | p->objSize << 1 | p->objInterlace;
    if (key[0] == gen && key[1] == k) return;
    key[0] = gen; key[1] = k;
    memset(obj_cnt, 0, sizeof c->obj_cnt);
    for (u32 i = 0, idx = first; i < 128; i++, idx = (idx + 2) & 0xFF) {
        u32 hi = V.highOam[idx >> 3] >> (idx & 7), size = (u32)spriteSizes[p->objSize][hi >> 1 & 1];
        int x = (V.oam[idx] & 0xFF) - (int)(hi & 1) * 256;
        if (x <= -(int)size) continue;
        u32 y = V.oam[idx] >> 8, h = p->objInterlace ? size / 2 : size;
        for (u32 r = 0; r < h; r++) { u32 l = (y + r) & 0xFF; if (l < 240 && obj_cnt[l] < 33) obj_list[l][obj_cnt[l]++] = (u8)idx; }
    }
}
static void fast_sprites(Ctx *c, Ppu *p, int line, u32 gen) {
    u16 *ob = c->ob;
    if (c->hi > c->lo) memset(ob + 8 + c->lo, 0, (size_t)(c->hi - c->lo) * 2);
    c->lo = 256; c->hi = -8;
    obj_lists(c, p, p->objPriority ? p->oamAdr & 0xFE : 0, gen);
    int n = c->obj_cnt[line], tiles = 0;
    if (n > 32) { p->rangeOver = true; n = 32; }
    while (n-- > 0) {
        u32 idx = c->obj_list[line][n], hi = V.highOam[idx >> 3] >> (idx & 7), at = V.oam[idx + 1];
        int size = spriteSizes[p->objSize][hi >> 1 & 1], x = (V.oam[idx] & 0xFF) - (int)(hi & 1) * 256;
        u32 row = (u8)(line - (V.oam[idx] >> 8));
        if (p->objInterlace) row = row * 2 + (p->evenFrame ? 0 : 1);
        if (at & 0x8000) row = (u32)size - 1 - row;
        int f = at >> 14 & 1;
        u32 adr = (at & 0x100 ? p->objTileAdr2 : p->objTileAdr1) + (row & 7);
        u32 trow = ((at >> 4 & 15) + row / 8) << 4 & 0xF0, base = (at >> 12 & 3) << 8 | (0x80 + (at >> 9 & 7) * 16);
        for (int col = 0; col < size; col += 8) {
            int sx = x + col;
            if (sx <= -8 || sx >= 256) continue;
            if (++tiles > 34) { p->timeOver = true; return; }
            u32 a = adr + (trow | (((at & 15) + (u32)((f ? size - 1 - col : col) >> 3)) & 15)) * 16;
            u32 w0 = V.vram[a & 0x7FFF], w1 = V.vram[(a + 8) & 0x7FFF];
            if (!(w0 | w1)) continue;
            u32 L = spreadL[f][w0 & 0xFF] | spreadL[f][w0 >> 8] << 1 | spreadL[f][w1 & 0xFF] << 2 | spreadL[f][w1 >> 8] << 3;
            u32 R = spreadR[f][w0 & 0xFF] | spreadR[f][w0 >> 8] << 1 | spreadR[f][w1 & 0xFF] << 2 | spreadR[f][w1 >> 8] << 3;
            u16 *d = ob + 8 + sx;           // 8 spare pixels on both sides
            for (int k = 0; L; k++, L >>= 8) if (L & 15) d[k] = (u16)(base + (L & 15));
            for (int k = 4; R; k++, R >>= 8) if (R & 15) d[k] = (u16)(base + (R & 15));
            if (sx < c->lo) c->lo = sx;
            if (sx + 8 > c->hi) c->hi = sx + 8;
        }
    }
}

static void draw_layer(Ctx *c, Ppu *p, int layer, int am, int y, u16 *dst, bool windowed) {
    const u16 *z = zval[am][layer];
    Span sp[5]; int n = 1; sp[0].l = 0; sp[0].r = 256;
    if (windowed) n = window_spans(p, layer, false, sp);
    if (!n) return;
    if (layer == 4) {
        const u16 *ob = c->ob;
        for (int i = 0; i < n; i++) for (int x = sp[i].l > c->lo ? sp[i].l : c->lo, e = sp[i].r < c->hi ? sp[i].r : c->hi; x < e; x++) {
            u32 v = ob[x + 8];
            if (!v) continue;
            v = z[v >> 8] | (v & 0xFF) | (v & 0x40 ? 0 : 0x200);      // layer 6 (first four palettes): no colour math
            if (v > dst[x]) dst[x] = (u16)v;
        }
        return;
    }
    u16 tmp[256 + 16], *t = dst;
    int mos = p->bgLayer[layer].mosaicEnabled ? p->mosaicSize : 1;
    Span whole = { 0, 256 }; const Span *s = sp; int ns = n;
    if (mos > 1) {
        y -= (y - p->mosaicStartLine) % mos;
        memset(tmp, 0, sizeof tmp); t = tmp; s = &whole; ns = 1;
    }
    int bpp = bitDepthsPerMode[am][layer];
    for (int i = 0; i < ns; i++) {
        if (p->mode == 7) draw_m7(p, z, s[i].l, s[i].r, t);
        else {
            BgFn fn = bpp == 2 ? draw_bg2 : bpp == 4 ? draw_bg4 : draw_bg8;
            const BgLayer *b = &p->bgLayer[layer];
            if (p->mode == 2 || p->mode == 4) draw_opt(p, fn, layer, z, y, s[i].l, s[i].r, t);
            else fn(p, layer, p->mode, z, b->hScroll, y + b->vScroll, s[i].l, s[i].r, t);
        }
    }
    if (mos > 1) for (int i = 0; i < n; i++) {
        int m = sp[i].l % mos;
        for (int x = sp[i].l; x < sp[i].r; x++) { u16 v = tmp[x - m]; if (v > dst[x]) dst[x] = v; if (++m == mos) m = 0; }
    }
}

// ------------------------------------------------------------------ colour math and output
#define SPREAD(c) (((c) | (c) << 16) & 0x03E07C1Fu)
#define GUARD 0x04008020u
static inline u32 c_add(u32 a, u32 b) { u32 s = a + b, o = s & GUARD; s |= o - (o >> 5); return s & 0x03E07C1F; }
static inline u32 c_half(u32 a, u32 b) { return (a + b) >> 1 & 0x03E07C1F; }
static inline u32 c_sub(u32 a, u32 b) { u32 s = (a | GUARD) - b, o = s & GUARD; return s & (o - (o >> 5)); }

static inline u16 to565(u32 v) { return (u16)((v << 11 & 0xF800) | (v >> 15 & 0x7C0) | (v >> 20 & 0x20) | (v >> 10 & 0x1F)); }   // from SPREAD
static inline __attribute__((always_inline)) void math_span(Ctx *t, const Ppu *p, u32 en, bool clip, bool add_sub, bool sub, bool half, u32 fs, const u16 *mb, const u16 *sb, u16 *out, int x, int e) {
    const u32 *sc = t->spread; const u16 *po = t->out; const u8 *k = p->brightness == 15 ? NULL : bri[p->brightness];
    for (; x < e; x++) {
        u32 m = mb[x];
        if (!(en >> (m >> 8 & 7) & 1)) { out[x] = clip ? 0 : po[m & 0xFF]; continue; }
        u32 c = clip ? 0 : sc[m & 0xFF], b = fs; bool h = half;
        if (add_sub) {
            u32 s = sb[x];
            if (s < 0x1000) h = false;
            else {
                if (half && !sub && !clip && !((m ^ s) & 0xFF)) { out[x] = po[m & 0xFF]; continue; }   // half of twice the same
                b = sc[s & 0xFF];
            }
        }
        if (sub) { c = c_sub(c, b); if (h) c = c >> 1 & 0x03E07C1F; }
        else c = h ? c_half(c, b) : c_add(c, b);
        if (k) c = k[c & 31] | (u32)k[c >> 10 & 31] << 10 | (u32)k[c >> 21] << 21;
        out[x] = to565(c);
    }
}
static void compose(Ctx *t, Ppu *p, const u16 *mb, const u16 *sb, u16 *out, u32 gen) {
    u32 en = 0;
    for (int i = 0; i < 6; i++) en |= (u32)p->mathEnabled[i] << i;
    u32 fixed = (u32)(p->fixedColorR | p->fixedColorG << 5 | p->fixedColorB << 10), fs = SPREAD(fixed);
    if (!fixed && !p->addSubscreen && !p->halfColor) en = 0;        // adds nothing
    if (t->out_gen != gen || t->out_bri != p->brightness) {
        t->out_gen = gen; t->out_bri = p->brightness;
        for (int i = 0; i < 256; i++) t->out[i] = ppu_out(p, p->cgram[i]);
    }
    if (en && t->spread_gen != gen) { t->spread_gen = gen; for (int i = 0; i < 256; i++) { u32 c = p->cgram[i] & 0x7FFFu; t->spread[i] = SPREAD(c); } }
    const u16 *po = t->out;
    Span sp[5];
    for (int side = 0; side < 2; side++) {          // inside, then outside the colour window
        int n = window_spans(p, 5, side == 0, sp);
        bool clip = p->clipMode == 3 || (p->clipMode == 2 && side == 0) || (p->clipMode == 1 && side == 1);
        bool nomath = !en || p->preventMathMode == 3 || (p->preventMathMode == 2 && side == 0) || (p->preventMathMode == 1 && side == 1);
        for (int i = 0; i < n; i++) {
            int x = sp[i].l, e = sp[i].r;
            if (nomath) {
                if (clip) memset(out + x, 0, (size_t)(e - x) * 2);
                else for (; x < e; x++) out[x] = po[mb[x] & 0xFF];
            }
            else if (p->addSubscreen && p->halfColor && !p->subtractColor) math_span(t, p, en, clip, true, false, true, fs, mb, sb, out, x, e);
            else if (p->addSubscreen) math_span(t, p, en, clip, true, p->subtractColor, p->halfColor, fs, mb, sb, out, x, e);
            else math_span(t, p, en, clip, false, p->subtractColor, p->halfColor, fs, mb, sb, out, x, e);
        }
    }
}

static void fast_line(Ctx *c, Ppu *p, int y, u16 *out, u32 gen) {
    u16 mb[256 + 16] __attribute__((aligned(4))), sb[256 + 16] __attribute__((aligned(4)));
    int am = p->mode == 1 && p->bg3priority ? 8 : p->mode;
    int nbg = am == 0 ? 4 : am == 1 || am == 8 ? 3 : am == 7 ? 1 : 2;
    bool en = false, subused = false;
    for (int i = 0; i < 5; i++) { en |= p->mathEnabled[i]; subused |= p->layer[i].subScreenEnabled; }
    en |= p->mathEnabled[5];
    bool sub = p->addSubscreen && en && p->preventMathMode != 3;
    if (sub) memset(sb, 0, sizeof sb);
    if (p->mode == 7) ppu_calculateMode7Starts(p, y);
    int l = 0;
    if (sub && nbg && p->layer[0].mainScreenEnabled && p->layer[0].subScreenEnabled && !p->layer[0].mainScreenWindowed && !p->layer[0].subScreenWindowed) {
        draw_layer(c, p, 0, am, y, sb, false);      // the same on both: drawn once
        for (int x = 0; x < 256; x++) { u16 v = sb[x]; mb[x] = v ? v : 0x500; }
        l = 1;
    } else for (int x = 0; x < 128; x++) ((U32 *)mb)[x].v = 0x05000500;        // backdrop: layer 5, colour 0
    for (; l < 5; l++) {
        if (l < 4 && l >= nbg) continue;
        if (p->layer[l].mainScreenEnabled) draw_layer(c, p, l, am, y, mb, p->layer[l].mainScreenWindowed);
        if (sub && subused && p->layer[l].subScreenEnabled) draw_layer(c, p, l, am, y, sb, p->layer[l].subScreenWindowed);
    }
    compose(c, p, mb, sb, out, gen);
}

static bool slow_line(const Ppu *p) {
    int m = p->mode;
    return m == 5 || m == 6 || p->pseudoHires || (p->directColor && (m == 3 || m == 4 || m == 7)) || (m == 7 && p->m7extBg);
}
static void draw_line(Ctx *c, Ppu *p, int y, u32 oamg, u32 cgg) {
    u16 *out = g_fb[y - 1];
    fast_sprites(c, p, y - 1, oamg);
    fast_line(c, p, y, out, cgg);
#ifdef PPU_CHECK
    if (g_ppu_check && (S.frames * 3 + (u32)y) % (u32)g_ppu_check == 0) {
        ppu_refLine(p, y);
        if (memcmp(out, ref_line, 512)) {
            int x = 0; while (out[x] == ref_line[x]) x++;
            if (g_ppu_check_bad++ < 10) fprintf(stderr, "ppu mismatch frame %u line %d x %d: %04x, reference %04x, mode %d\n", S.frames, y, x, out[x], ref_line[x], p->mode);
        }
    }
#endif
}

// ------------------------------------------------------------------ line queue
#define LINE_STATE offsetof(Ppu, cgram)
volatile int ppu_queued, ppu_drawn;
static int ppu_taken;
void (*ppu_kick)(void); void (*ppu_sleep)(void);
static u8 queue[240][sizeof(Ppu) - LINE_STATE] __attribute__((aligned(8)));
static struct { u8 y; u32 oam, cg; } queue_line[240];
static int draw_one(Ctx *c) {               // takes the next line that nobody draws yet
    int t = __atomic_load_n(&ppu_taken, __ATOMIC_ACQUIRE);
    do if (t == __atomic_load_n(&ppu_queued, __ATOMIC_ACQUIRE)) return 0;
    while (!__atomic_compare_exchange_n(&ppu_taken, &t, t + 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE));
    int i = t % 240;
    // the memories in front of cgram are never touched through this pointer (see V)
    draw_line(c, (Ppu *)(queue[i] - LINE_STATE), queue_line[i].y, queue_line[i].oam, queue_line[i].cg);
    __atomic_add_fetch(&ppu_drawn, 1, __ATOMIC_ACQ_REL);
    return 1;
}
void ppu_wait(void) {
    ppu_kick();
    while (draw_one(&ctxs[1])) ;
    while (__atomic_load_n(&ppu_drawn, __ATOMIC_ACQUIRE) != ppu_queued) ppu_sleep();
}
void ppu_worker(void) { while (draw_one(&ctxs[0])) ; }
static void copy_memories(void) {
    ppu_sync();
    for (u32 d = vram_dirty; d; d &= d - 1) { int i = __builtin_ctz(d) * 1024; memcpy(V.vram + i, P.vram + i, 2048); }
    vram_dirty = 0;
    if (oam_dirty) { memcpy(V.oam, P.oam, sizeof V.oam); memcpy(V.highOam, P.highOam, sizeof V.highOam); oam_dirty = false; }
}
void ppu_render_line(Ppu *p, int y) {
    if (!tables) { init_tables(); for (int i = 0; i < 2; i++) ctxs[i].key[0] = ctxs[i].out_gen = ctxs[i].spread_gen = ~0u; }
    if (p->forcedBlank || !p->brightness) { memset(g_fb[y - 1], 0, 512); return; }
    if (slow_line(p)) { g_ppu_slow_lines++; ppu_refLine(p, y); memcpy(g_fb[y - 1], ref_line, 512); return; }
    if (vram_dirty || oam_dirty) copy_memories();
    if (!ppu_kick) { draw_line(&ctxs[1], p, y, oam_gen, cg_gen); return; }
    int q = ppu_queued;
    if (q - ppu_drawn >= 236) ppu_wait();
    memcpy(queue[q % 240], (u8 *)p + LINE_STATE, sizeof(Ppu) - LINE_STATE);
    queue_line[q % 240].y = (u8)y; queue_line[q % 240].oam = oam_gen; queue_line[q % 240].cg = cg_gen;
    __atomic_store_n(&ppu_queued, q + 1, __ATOMIC_RELEASE);
    if ((q & 7) == 0 || y == 224) ppu_kick();
}
