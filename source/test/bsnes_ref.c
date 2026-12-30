// Independent reference: runs a ROM in bsnes-mercury (Ubuntu package libretro-bsnes-mercury-accuracy)
// with the same button scripts as the PC build, to compare pictures with a different emulator.
// gcc -O1 test/bsnes_ref.c -ldl -o /tmp/bsnes_ref
// bsnes_ref CORE.so ROM FRAMES [-pad script] [-shots f1,f2 DIR] [-poke FRAME ADDR BYTE] [-patchw OFFSET LEN WORD] [-patch OFFSET LEN BYTE] [-srm file]
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdarg.h>
#include <dlfcn.h>
typedef struct { const char *path; const void *data; size_t size; const char *meta; } Game;
static struct { int f, n; unsigned b; } st[20000]; static int nst, fr;
static const void *pic; static unsigned pw, ph; static size_t pp; static int fmt;
static unsigned btn(char *s) {   // libretro joypad ids: B Y SELECT START UP DOWN LEFT RIGHT A X L R
    static const char *N[] = { "B", "Y", "SELECT", "START", "UP", "DOWN", "LEFT", "RIGHT", "A", "X", "L", "R" }; unsigned v = 0;
    for (char *t = strtok(s, "+"); t; t = strtok(0, "+")) for (int i = 0; i < 12; i++) if (!strcmp(t, N[i])) v |= 1u << i;
    return v;
}
static void logcb(int l, const char *f, ...) { (void)l; (void)f; }
static bool env(unsigned c, void *d) {
    switch (c & 0xFFFF) {
    case 10: fmt = *(int *)d; return true;
    case 9: case 31: *(const char **)d = "/tmp"; return true;
    case 3: *(bool *)d = true; return true;
    case 27: *(void **)d = (void *)logcb; return true;
    }
    return false;
}
static void video(const void *d, unsigned w, unsigned h, size_t p) { if (d) { pic = d; pw = w; ph = h; pp = p; } }
static void aud(int16_t a, int16_t b) { (void)a; (void)b; }
static size_t audb(const int16_t *a, size_t n) { (void)a; return n; }
static void poll(void) {}
static int16_t input(unsigned port, unsigned dev, unsigned idx, unsigned id) {
    if (port || (dev & 255) != 1) return 0;
    unsigned v = 0; for (int i = 0; i < nst; i++) if (fr >= st[i].f && fr < st[i].f + st[i].n) v |= st[i].b;
    return v >> id & 1;
}
static void shot(const char *dir) {
    char p[512]; snprintf(p, sizeof p, "%s/f%06d.ppm", dir, fr + 1); FILE *f = fopen(p, "wb"); if (!f || !pic) return;
    fprintf(f, "P6 %u %u 255\n", pw, ph);
    for (unsigned y = 0; y < ph; y++) for (unsigned x = 0; x < pw; x++) {
        const uint8_t *r = (const uint8_t *)pic + y * pp; uint8_t o[3];
        if (fmt == 1 || pp >= pw * 4) { uint32_t c = ((const uint32_t *)r)[x]; o[0] = c >> 16; o[1] = c >> 8; o[2] = c; }
        else { uint16_t c = ((const uint16_t *)r)[x]; if (fmt == 2) { o[0] = (c >> 11) * 255 / 31; o[1] = (c >> 5 & 63) * 255 / 63; } else { o[0] = (c >> 10 & 31) * 255 / 31; o[1] = (c >> 5 & 31) * 255 / 31; } o[2] = (c & 31) * 255 / 31; }
        fwrite(o, 1, 3, f);
    }
    fclose(f);
}
int main(int argc, char **v) {
    void *h = dlopen(v[1], RTLD_NOW); if (!h) { puts(dlerror()); return 1; }
    FILE *f = fopen(v[2], "rb"); fseek(f, 0, SEEK_END); size_t n = (size_t)ftell(f); rewind(f); uint8_t *rom = malloc(n); if (fread(rom, 1, n, f) != n) return 1; fclose(f);
    int frames = atoi(v[3]), np = 0; long pk[256][3]; char list[4096] = "", *dir = "/tmp", *srm = 0;
    for (int i = 4; i < argc; i++) {
        if (!strcmp(v[i], "-pad")) { char l[128], b[64]; int a, e, k, m; f = fopen(v[++i], "r");
            while (fgets(l, sizeof l, f)) {
                if (sscanf(l, "R %d %d %d %d %63s", &a, &e, &k, &m, b) == 5) { unsigned q = btn(b); for (; a < e; a += k) { st[nst].f = a; st[nst].n = m; st[nst++].b = q; } }
                else if (sscanf(l, "%d %d %63s", &a, &m, b) == 3) { st[nst].f = a; st[nst].n = m; st[nst++].b = btn(b); }
            } fclose(f); }
        else if (!strcmp(v[i], "-shots")) { snprintf(list, sizeof list, ",%s,", v[++i]); dir = v[++i]; }
        else if (!strcmp(v[i], "-poke")) { pk[np][0] = atoi(v[++i]); pk[np][1] = strtol(v[++i], 0, 16); pk[np++][2] = strtol(v[++i], 0, 16); }
        else if (!strncmp(v[i], "-patch", 6)) { int w = v[i][6]; size_t o = strtoul(v[++i], 0, 16), m = strtoul(v[++i], 0, 16); unsigned x = strtoul(v[++i], 0, 16); for (size_t k = 0; k < m; k++) rom[o + k] = (uint8_t)(w && k & 1 ? x >> 8 : x); }
        else if (!strcmp(v[i], "-srm")) srm = v[++i];
    }
#define F(r, name, ...) r (*name)(__VA_ARGS__) = (r (*)(__VA_ARGS__))dlsym(h, "retro_" #name)
    F(void, set_environment, void *); F(void, set_video_refresh, void *); F(void, set_audio_sample, void *); F(void, set_audio_sample_batch, void *);
    F(void, set_input_poll, void *); F(void, set_input_state, void *); F(void, init, void); F(bool, load_game, const Game *); F(void, run, void); F(void *, get_memory_data, unsigned); F(size_t, get_memory_size, unsigned);
    set_environment((void *)env); init(); set_video_refresh((void *)video); set_audio_sample((void *)aud); set_audio_sample_batch((void *)audb); set_input_poll((void *)poll); set_input_state((void *)input);
    Game g = { v[2], rom, n, 0 }; if (!load_game(&g)) { puts("not loaded"); return 1; }
    if (srm && (f = fopen(srm, "rb"))) { if (fread(get_memory_data(0), 1, get_memory_size(0), f)) {} fclose(f); }
    for (fr = 0; fr < frames; fr++) {
        uint8_t *ram = get_memory_data(2);
        for (int i = 0; i < np; i++) if (pk[i][0] == fr && ram) ram[pk[i][1] & 0x1FFFF] = (uint8_t)pk[i][2];
        run(); char q[32]; snprintf(q, sizeof q, ",%d,", fr + 1); if (strstr(list, q)) shot(dir);
    }
    printf("%d frames, picture %ux%u, format %d, pitch %zu\n", fr, pw, ph, fmt, pp); fflush(stdout); _Exit(0);
}
