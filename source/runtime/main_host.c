// PC test runner.
// host ROM FRAMES [-i] [-pad script] [-shot N dir] [-shots f1,f2 dir] [-wav f] [-prof f] [-save frame file] [-load file] [-check] [-hash]
// pad script lines: "<frame> <hold frames> <buttons joined by +>" e.g. "600 8 START"; "R f1 f2 every hold BTN" repeats.
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "snes.h"
#include "panel.h"
#include "sa1.h"

extern int g_no_idle_skip; extern u8 *sa1_lock; extern const uint32_t g_sa1_ins_list[]; extern const int g_sa1_ins_count; extern u8 *g_lock; extern const uint32_t g_ins_list[]; extern const int g_ins_count;
typedef struct { int f, n; u16 b; } Step;
static Step st[20000]; static int nst;
static u16 parse_btn(const char *s) {
    static const struct { const char *n; u16 v; } T[] = { {"UP",PAD_UP},{"DOWN",PAD_DOWN},{"LEFT",PAD_LEFT},{"RIGHT",PAD_RIGHT},{"START",PAD_START},{"SELECT",PAD_SELECT},{"A",PAD_A},{"B",PAD_B},{"X",PAD_X},{"Y",PAD_Y},{"L",PAD_L},{"R",PAD_R} };
    u16 v = 0; char b[64]; snprintf(b, sizeof b, "%s", s);
    for (char *t = strtok(b, "+"); t; t = strtok(NULL, "+")) for (unsigned i = 0; i < sizeof T / sizeof *T; i++) if (!strcmp(t, T[i].n)) v |= T[i].v;
    return v;
}
static void load_pad(const char *fn) {
    FILE *f = fopen(fn, "r"); char l[128], b[64]; int a, n, e, h;
    if (!f) { perror(fn); exit(1); }
    while (fgets(l, sizeof l, f)) {
        if (sscanf(l, "R %d %d %d %d %63s", &a, &e, &n, &h, b) == 5) { for (int i = a; i < e && nst < 20000; i += n) st[nst++] = (Step){ i, h, parse_btn(b) }; }
        else if (sscanf(l, "%d %d %63s", &a, &n, b) == 3 && nst < 20000) st[nst++] = (Step){ a, n, parse_btn(b) };
    }
    fclose(f);
}
static void shot(const char *dir, int fr) {
    char p[512]; snprintf(p, sizeof p, "%s/f%06d.ppm", dir, fr);
    FILE *f = fopen(p, "wb"); if (!f) return;
    fprintf(f, "P6 256 224 255\n");
    for (int y = 0; y < 224; y++) for (int x = 0; x < 256; x++) {
        u16 c = g_fb[y][x]; u8 o[3] = { (u8)((c >> 11) * 255 / 31), (u8)((c >> 5 & 63) * 255 / 63), (u8)((c & 31) * 255 / 31) }; fwrite(o, 1, 3, f);
    }
    fclose(f);
}
// profile: set of (pc24, mx) the interpreter visited in ROM
static u8 *seen, *seen_s; static u64 unknown_n;
static int trace_on; static u32 tr[256]; static u32 trs[256]; static u8 tri;
static void hook(Cpu *c) {
    if (trace_on) {                 // -trace: interpreter build; the last instructions before the CPU runs into nowhere
        u32 a_ = c->pb | c->pc; tr[tri] = a_; trs[tri++] = c->sp << 16 | (c->a & 0xFFFF);
        if (a_ < 0x100000 && (a_ & 0xFFFF) < 0x8000 && (a_ & 0xFFFF) >= 0x100 + 0x1000 * 0 && (a_ < 0x1500 || a_ > 0x15FF)) {
            for (int i = 0; i < 256; i++) printf("%06x:%04x:%04x ", tr[(u8)(tri + i)], trs[(u8)(tri + i)] >> 16, trs[(u8)(tri + i)] & 0xFFFF);
            printf("\nran into nowhere in frame %u\n", S.frames); exit(3);
        }
    }
    unknown_n++;
    u32 a = c->pb | c->pc;
    if (c->e || ((a >> 16 & 0x7E) == 0x7E && !g_sa1) || ((a & 0x40FFFF) < 0x8000)) return;
    seen[a] |= 1 << c->mx;
}
static void hook_sa1(Cpu *c) {
    unknown_n++;
    u32 a = c->pb | c->pc;
    if (!c->e && (a >= 0xC00000 || (a & 0x408000) == 0x8000)) seen_s[a] |= 1 << c->mx;
}
static u8 *readall(const char *fn, size_t *n) {
    FILE *f = fopen(fn, "rb"); if (!f) { perror(fn); exit(1); }
    fseek(f, 0, SEEK_END); *n = (size_t)ftell(f); rewind(f); u8 *b = malloc(*n); if (fread(b, 1, *n, f) != *n) exit(1); fclose(f); return b;
}
u16 panel_bot(void) __attribute__((weak));
static int bot;
int main(int argc, char **v) {
    size_t n; u8 *rom = readall(v[1], &n); int frames = atoi(v[2]);
    int pan[8], npan = 0, warm = 0, tap[8][3], ntap = 0; const char *panf[8];
    unsigned long pt[16][3], pk[512][2]; int npt = 0, npk = 0, pokef = 0, pokeall = 0, speed = 1;
    unsigned long ho[64][2], rmo[16]; const char *rmb[16], *ramo = 0; int nho = 0, nrm = 0;
    int every = 0, autop = 0, savef = -1, hash = 0; const char *sdir = "/tmp", *wav = 0, *prof = 0, *sfile = 0, *lfile = 0, *srm = 0, *srmo = 0; char *list = 0;
    for (int i = 3; i < argc; i++) {
        if (!strcmp(v[i], "-i")) g_force_interp = sa1_force_interp = 1;
        else if (!strcmp(v[i], "-pad")) load_pad(v[++i]);
        else if (!strcmp(v[i], "-shot")) { every = atoi(v[++i]); sdir = v[++i]; }
        else if (!strcmp(v[i], "-shots")) { list = v[++i]; sdir = v[++i]; }
        else if (!strcmp(v[i], "-wav")) wav = v[++i];
        else if (!strcmp(v[i], "-prof")) prof = v[++i];
        else if (!strcmp(v[i], "-save")) { savef = atoi(v[++i]); sfile = v[++i]; }
        else if (!strcmp(v[i], "-load")) lfile = v[++i];
        else if (!strcmp(v[i], "-srm")) srm = v[++i];
        else if (!strcmp(v[i], "-srmout")) srmo = v[++i];
        else if (!strcmp(v[i], "-check")) g_ppu_check = 1;
        else if (!strcmp(v[i], "-check4")) g_ppu_check = 4;             // a quarter of the lines, a different quarter each frame
        else if (!strcmp(v[i], "-checkn")) g_ppu_check = atoi(v[++i]);     // one line in N
        else if (!strcmp(v[i], "-hash")) hash = 1;
        else if (!strcmp(v[i], "-hash1")) hash = 2;                  // every frame
        else if (!strcmp(v[i], "-lockA")) g_no_idle_skip = 1;          // recompiled side of the lockstep test
        else if (!strcmp(v[i], "-lockB")) {                            // interpreter side
            g_no_idle_skip = 1; g_lock = calloc(1, 1 << 26);
            for (int k = 0; k < g_ins_count; k++) g_lock[g_ins_list[k] & 0x3FFFFFF] |= g_ins_list[k] >> 26 ? 3 : 1;
            sa1_lock = calloc(1, 1 << 26);
            for (int k = 0; k < g_sa1_ins_count; k++) sa1_lock[g_sa1_ins_list[k] & 0x3FFFFFF] |= g_sa1_ins_list[k] >> 26 ? 3 : 1;
        }
        else if (!strcmp(v[i], "-bot")) bot = 1;                       // the game's own test player (test/ff2_bot.c)
        else if (!strcmp(v[i], "-auto")) autop = atoi(v[++i]);
        else if (!strcmp(v[i], "-patch") && npt < 16) { for (int k = 0; k < 3; k++) pt[npt][k] = strtoul(v[++i], 0, 16); npt++; }   // hex: ROM offset, length, fill byte
        else if (!strcmp(v[i], "-patchw") && npt < 16) { for (int k = 0; k < 3; k++) pt[npt][k] = strtoul(v[++i], 0, 16); pt[npt++][2] |= 1ul << 16; }  // the same with a 16-bit fill value
        else if (!strcmp(v[i], "-poke") && npk < 512) { for (int k = 0; k < 2; k++) pk[npk][k] = strtoul(v[++i], 0, 16); npk++; }    // hex: RAM address, byte (see -pokeat)
        else if (!strcmp(v[i], "-pokeat")) pokef = atoi(v[++i]);            // frame for the -poke options (0)
        else if (!strcmp(v[i], "-pokeall")) pokeall = 1;                    // -poke every frame from then on
        else if (!strcmp(v[i], "-hold") && nho < 64) { for (int k = 0; k < 2; k++) ho[nho][k] = strtoul(v[++i], 0, 16); nho++; }    // hex: RAM address, byte, written before every frame
        else if (!strcmp(v[i], "-rom") && nrm < 16) { rmo[nrm] = strtoul(v[++i], 0, 16); rmb[nrm++] = v[++i]; }                    // hex: ROM offset, string of bytes
        else if (!strcmp(v[i], "-trace")) trace_on = 1;
        else if (!strcmp(v[i], "-ramout")) ramo = v[++i];
        else if (!strcmp(v[i], "-speed")) speed = atoi(v[++i]);             // sound as in fast forward: N frames folded into one
        else if (!strcmp(v[i], "-panel") && npan < 8) { pan[npan] = atoi(v[++i]); panf[npan++] = v[++i]; }  // at the end, draw the bottom screen's page TAB into a .ppm
        else if (!strcmp(v[i], "-warm")) warm = atoi(v[++i]);               // draw each page N times first, for pages that work a little at a time
        else if (!strcmp(v[i], "-tap") && ntap < 8) { for (int k = 0; k < 3; k++) tap[ntap][k] = atoi(v[++i]); ntap++; }   // tab x y, before -panel draws
        else if (!strcmp(v[i], "-norender")) g_skip_render = 1;
    }
    if (snes_load(rom, (u32)n)) { puts("bad rom"); return 1; }
    seen = calloc(1, 1 << 24); g_unknown_hook = hook;
    seen_s = calloc(1, 1 << 24); sa1_unknown_hook = hook_sa1;
    snes_reset();
    if (srm) { FILE *f = fopen(srm, "rb"); if (f) { if (fread(g_sram, 1, g_sram_size, f)) {} fclose(f); } }
    if (lfile) { size_t m; u8 *b = readall(lfile, &m); if (snes_state_load(b, m)) { puts("state rejected"); return 1; } }
    for (int i = 0; i < npt; i++) for (u32 k = 0; k < pt[i][1]; k++) if (pt[i][0] + k < g_rom_size) g_rom[pt[i][0] + k] = (u8)(pt[i][2] >> 16 && k & 1 ? pt[i][2] >> 8 : pt[i][2]);
    for (int i = 0; i < nrm; i++) for (u32 k = 0; rmb[i][k * 2] && rmb[i][k * 2 + 1]; k++) { unsigned b; if (sscanf(rmb[i] + k * 2, "%2x", &b) == 1 && rmo[i] + k < g_rom_size) g_rom[rmo[i] + k] = (u8)b; }
    FILE *w = wav ? fopen(wav, "wb") : 0; u32 nsmp = 0;
    if (w) fseek(w, 44, SEEK_SET);
    clock_t t0 = clock(); u64 h = 1469598103934665603ull;
    for (int f = 0; f < frames; f++) {
        u16 pad = 0;
        for (int i = 0; i < nst; i++) if (f >= st[i].f && f < st[i].f + st[i].n) pad |= st[i].b;
        if (autop) {                    // random player: walks about, talks, opens the menu now and then
            static u32 r; static u16 dir; static int left;
            if (!r) r = (u32)autop * 2654435761u | 1;
            if (left-- <= 0) { r ^= r << 13; r ^= r >> 17; r ^= r << 5; static const u16 D[4] = { PAD_UP, PAD_DOWN, PAD_LEFT, PAD_RIGHT }; dir = D[r >> 5 & 3]; left = 8 + (r >> 9) % 90; if ((r >> 20) % 60 == 0) dir = PAD_X; }
            pad |= dir == PAD_X ? (left > 6 ? 0 : PAD_X) : dir;
            int act = (r >> 14) % 100;      // each stretch is walking, talking/fighting, or backing out
            if (act < 40) { if (f % 20 < 5) pad = PAD_A; } else if (act < 52) { if (f % 20 < 5) pad = PAD_B; }
        }
        if (bot && panel_bot) pad = panel_bot();
        g_pad[0] = pad;
        if (f == pokef || (pokeall && f >= pokef)) for (int i = 0; i < npk; i++) S.ram[pk[i][0] & 0x1FFFF] = (u8)pk[i][1];
        for (int i = 0; i < nho; i++) S.ram[ho[i][0] & 0x1FFFF] = (u8)ho[i][1];
        if (speed > 1 && f % speed == 0) apu_batch_begin(speed);
        g_pad[0] = talk_pad(g_pad[0]);
        snes_run_frame();
        if (panel_tick) panel_tick();
        if (hash) { const u8 *p = S.ram; for (u32 i = 0; i < sizeof S.ram; i += 4) { u32 x; memcpy(&x, p + i, 4); h = (h ^ x) * 1099511628211ull; }
            if (g_sa1) { for (u32 i = 0; i < g_sram_size; i++) h = (h ^ g_sram[i]) * 1099511628211ull; for (u32 i = 0; i < 0x800; i++) h = (h ^ SA.iram[i]) * 1099511628211ull; } if (f % 60 == 59 || hash > 1) printf("%d %016llx %lld %lld\n", f, (unsigned long long)h, (long long)cpu_now(&C), (long long)cpu_now(&C1)); }
        s16 b[4096 * 2]; int k = speed == 1 ? apu_samples(b, 4096) : f % speed == speed - 1 ? apu_batch_end(b, 4096, speed) : 0;
        if (w) { fwrite(b, 4, (size_t)k, w); nsmp += (u32)k; }
        if (every && f % every == every - 1) shot(sdir, f + 1);
        if (list) { char q[32]; snprintf(q, sizeof q, ",%d,", f + 1); char *L; if (asprintf(&L, ",%s,", list) > 0) { if (strstr(L, q)) shot(sdir, f + 1); free(L); } }
        if (f + 1 == savef) { size_t m = snes_state_size(); u8 *s = malloc(m); snes_state_save(s); FILE *o = fopen(sfile, "wb"); fwrite(s, 1, m, o); fclose(o); free(s); }
        if (C.stopped) { printf("CPU stopped at frame %d pc %06x\n", f, C.pb | C.pc); break; }
    }
    if (ramo) { FILE *f = fopen(ramo, "wb"); fwrite(S.ram, 1, sizeof S.ram, f); fclose(f); }
    ui.title = "Title"; ui.version = "0"; ui.can_speed = 1; memcpy(pram, S.ram, sizeof pram);
    for (int i = 0; i < ntap; i++) panel_tap(tap[i][0], tap[i][1], tap[i][2]);
    for (int i = 0; i < npan; i++) {
        static u16 b[320 * 240]; ui.tab = pan[i]; for (int k = 0; k < (warm ? warm : 50); k++) { panel_again = 0; panel_paint(b); if (!warm && !panel_again && k > 1) break; }
        FILE *f = fopen(panf[i], "wb"); fprintf(f, "P6 320 240 255\n");
        for (int y = 0; y < 240; y++) for (int x = 0; x < 320; x++) { u16 c = b[x * 240 + 239 - y]; fputc((c >> 11) * 255 / 31, f); fputc((c >> 5 & 63) * 255 / 63, f); fputc((c & 31) * 255 / 31, f); }
        fclose(f);
    }
    if (srmo) { FILE *f = fopen(srmo, "wb"); fwrite(g_sram, 1, g_sram_size, f); fclose(f); }
    double s = (double)(clock() - t0) / CLOCKS_PER_SEC;
    if (w) {
        u32 r = APU_RATE, d = nsmp * 4, a = 36 + d, br = r * 4; u16 one = 1, two = 2, four = 4, sixteen = 16; u32 st16 = 16;
        rewind(w); fwrite("RIFF", 1, 4, w); fwrite(&a, 4, 1, w); fwrite("WAVEfmt ", 1, 8, w); fwrite(&st16, 4, 1, w); fwrite(&one, 2, 1, w); fwrite(&two, 2, 1, w);
        fwrite(&r, 4, 1, w); fwrite(&br, 4, 1, w); fwrite(&four, 2, 1, w); fwrite(&sixteen, 2, 1, w); fwrite("data", 1, 4, w); fwrite(&d, 4, 1, w); fclose(w);
    }
    if (prof) {
        FILE *f = fopen(prof, "a"); int k = 0;
        for (u32 a = 0; a < 1u << 24; a++) if (seen[a]) for (int m = 0; m < 4; m++) if (seen[a] >> m & 1) { fprintf(f, "%06X %d\n", a, m); k++; }
        for (u32 a = 0; a < 1u << 24; a++) if (seen_s[a]) for (int m = 0; m < 4; m++) if (seen_s[a] >> m & 1) { fprintf(f, "%06X %d S\n", a, m); k++; }
        fclose(f); printf("profile: %d new code addresses\n", k);
    }
    printf("sa1 pc %06x a %04x x %04x y %04x dp %04x sp %04x idle %lld\n", C1.pb|C1.pc,C1.a,C1.x,C1.y,C1.dp,C1.sp,0LL);
    printf("%d frames, %.1f fps, interpreted %llu instructions, ppu bad lines %u, slow lines %u, pc %06x dp %04x\n", frames, frames / s, (unsigned long long)unknown_n, g_ppu_check_bad, g_ppu_slow_lines, C.pb | C.pc, C.dp);
    return 0;
}
