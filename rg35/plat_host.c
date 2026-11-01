/* Host (x86) test platform: scripted input, PPM screenshots, virtual sleeping clock.
   MC_SCRIPT=file with lines:  "<ms> KEY" (tap 80 ms) | "<ms> shot out.ppm" | "<ms> quit"
   KEY = UP DOWN LEFT RIGHT A B X Y L START ESC */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "plat.h"

static const int keycode[11] = { 103, 108, 105, 106, 57, 29, 42, 56, 18, 28, 1 };
static const char *const keyname[11] = { "UP", "DOWN", "LEFT", "RIGHT", "A", "B", "X", "Y", "L", "START", "ESC" };
typedef struct { uint32_t t; int kind; int code; char file[96]; } Ev;   /* kind 0 key down,1 key up,2 shot,3 quit */
static Ev ev[4096];
static int nev, evi;
static uint32_t slept;
static double t_start;
static const char *cfgfile = "host.cfg";

static double now_s(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return ts.tv_sec + ts.tv_nsec * 1e-9; }
uint32_t plat_ms(void) { return (uint32_t)((now_s() - t_start) * 1000.0) + slept; }
void plat_sleep(int ms) { app_audio_pump(); slept += (uint32_t)ms; }

static int cmp(const void *a, const void *b) { const Ev *x = a, *y = b; return x->t < y->t ? -1 : x->t > y->t; }

int plat_init(void)
{
    const char *sc = getenv("MC_SCRIPT");
    FILE *f;
    char line[200];
    t_start = now_s();
    if (getenv("MC_CFG")) cfgfile = getenv("MC_CFG");
    if (sc && (f = fopen(sc, "r"))) {
        while (fgets(line, sizeof line, f)) {
            unsigned t; char k[100]; int i;
            if (sscanf(line, "%u %99s", &t, k) != 2) continue;
            if (!strcmp(k, "shot")) {
                char fn[96];
                if (sscanf(line, "%*u %*s %95s", fn) == 1) { ev[nev].t = t; ev[nev].kind = 2; strcpy(ev[nev].file, fn); nev++; }
            } else if (!strcmp(k, "quit")) { ev[nev].t = t; ev[nev].kind = 3; nev++; }
            else for (i = 0; i < 11; i++) if (!strcmp(k, keyname[i])) {
                ev[nev].t = t; ev[nev].kind = 0; ev[nev].code = keycode[i]; nev++;
                ev[nev].t = t + 80; ev[nev].kind = 1; ev[nev].code = keycode[i]; nev++;
            }
        }
        fclose(f);
        qsort(ev, (size_t)nev, sizeof(Ev), cmp);
    }
    return 3;
}

static void shot(const char *fn)
{
    FILE *f = fopen(fn, "wb");
    int i;
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", SCR_W, SCR_H);
    for (i = 0; i < SCR_W * SCR_H; i++) { unsigned char c[3] = { (unsigned char)(fbuf[i] >> 16), (unsigned char)(fbuf[i] >> 8), (unsigned char)fbuf[i] }; fwrite(c, 1, 3, f); }
    fclose(f);
}

static void do_shots(void)
{
    uint32_t t = plat_ms();
    while (evi < nev && ev[evi].t <= t && (ev[evi].kind == 2 || ev[evi].kind == 3)) {
        if (ev[evi].kind == 2) shot(ev[evi].file); else plat_exit(0);
        evi++;
    }
}
void plat_flip(void) { do_shots(); }

int plat_key_event(int *code, int *down)
{
    uint32_t t = plat_ms();
    app_audio_pump();
    do_shots();
    if (evi < nev && ev[evi].t <= t && ev[evi].kind <= 1) {
        *code = ev[evi].code; *down = ev[evi].kind == 0; evi++;
        return 1;
    }
    /* shots/quit pending behind keys are handled in flip */
    return 0;
}

static FILE *wav; static uint32_t wav_frames;
int plat_audio_open(void) { if (getenv("MC_WAV")) { wav = fopen(getenv("MC_WAV"), "wb"); if (wav) { char z[44] = { 0 }; fwrite(z, 1, 44, wav); } } return 1; }
int plat_audio_write(const int16_t *f, int n)
{
    if (wav) { fwrite(f, 4, (size_t)n, wav); wav_frames += (uint32_t)n; }
    return n;
}
void plat_log(const char *m) { fprintf(stderr, "log: %s\n", m); }
static void wav_close(void)
{
    uint32_t sz = wav_frames * 4, v;
    if (!wav) return;
    fseek(wav, 0, SEEK_SET);
    fwrite("RIFF", 1, 4, wav); v = 36 + sz; fwrite(&v, 4, 1, wav); fwrite("WAVEfmt ", 1, 8, wav);
    v = 16; fwrite(&v, 4, 1, wav); { uint16_t a[2] = { 1, 2 }; fwrite(a, 2, 2, wav); }
    v = 44100; fwrite(&v, 4, 1, wav); v = 44100 * 4; fwrite(&v, 4, 1, wav);
    { uint16_t b[2] = { 4, 16 }; fwrite(b, 2, 2, wav); }
    fwrite("data", 1, 4, wav); fwrite(&sz, 4, 1, wav);
    fclose(wav);
}
int plat_load(void *buf, int n) { FILE *f = fopen(cfgfile, "rb"); int r; if (!f) return 0; r = (int)fread(buf, 1, (size_t)n, f); fclose(f); return r; }
int plat_save(const void *buf, int n) { FILE *f = fopen(cfgfile, "wb"); if (!f) return -1; fwrite(buf, 1, (size_t)n, f); fclose(f); return n; }
static void fpath(char *o, const char *name) { snprintf(o, 200, "%s.%s", cfgfile, name); }
int plat_fload(const char *name, void *buf, int n) { char p[200]; FILE *f; int r; fpath(p, name); f = fopen(p, "rb"); if (!f) return 0; r = (int)fread(buf, 1, (size_t)n, f); fclose(f); return r; }
int plat_fsave(const char *name, const void *buf, int n) { char p[200]; FILE *f; fpath(p, name); f = fopen(p, "wb"); if (!f) return -1; fwrite(buf, 1, (size_t)n, f); fclose(f); return n; }
void plat_exit(int code) { wav_close(); exit(code); }

int main(void) { return app_main(); }
