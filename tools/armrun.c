/*
 * armrun - tiny ARMv7 (ARM mode, integer) user-mode emulator with fake RG35XX devices.
 * Runs the freestanding ELF built by rg35/build_arm.sh and emulates:
 *   /dev/fb0 (640x480, 32 bpp, double-height virtual screen, pan ioctl), /dev/input/event0 (scripted keys),
 *   files in the current directory, clock_gettime (virtual: instructions / IPMS + sleeps), nanosleep.
 * usage: armrun ELF script.txt [-ipms N] [-maxms N] [-bpp 16|32]
 * script lines: "<ms> KEY" (UP DOWN LEFT RIGHT A B X Y L START ESC), "<ms> shot file.ppm", "<ms> quit"
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <fcntl.h>
#include <unistd.h>
#include <elf.h>

#define FB_BASE 0x40000000u
#define STK_BASE 0x7E000000u
#define STK_SIZE 0x01000000u

static uint8_t *img; static uint32_t img_lo, img_hi;
static uint8_t *stk, *fbm;
static uint32_t fb_size;
static uint32_t R[16];
static uint32_t N, Z, C, V;
static uint64_t icount;
static uint64_t ipms = 600000;
static uint64_t sleep_ms;
static int bpp = 32; static int portrait;
static uint32_t pan_page;
static uint32_t warn_unaligned;
static uint32_t *prof;   /* pc histogram (word granularity) when ARM_PROF is set */

static void die(const char *m, uint32_t a) { fprintf(stderr, "armrun: %s (addr/val %08x) pc=%08x icount=%llu\n", m, a, R[15], (unsigned long long)icount); exit(99); }

static inline uint8_t *M(uint32_t a, uint32_t len)
{
    if (a >= img_lo && a + len <= img_hi) return img + (a - img_lo);
    if (a >= STK_BASE && a + len <= STK_BASE + STK_SIZE) return stk + (a - STK_BASE);
    if (a >= FB_BASE && a + len <= FB_BASE + fb_size) return fbm + (a - FB_BASE);
    die("bad memory access", a);
    return 0;
}
static inline uint32_t rd32(uint32_t a) { uint32_t v; if (a & 3) warn_unaligned++; memcpy(&v, M(a, 4), 4); return v; }
static inline uint32_t rd16(uint32_t a) { uint16_t v; memcpy(&v, M(a, 2), 2); return v; }
static inline uint32_t rd8(uint32_t a) { return *M(a, 1); }
static inline void wr32(uint32_t a, uint32_t v) { if (a & 3) warn_unaligned++; memcpy(M(a, 4), &v, 4); }
static inline void wr16(uint32_t a, uint32_t v) { uint16_t x = (uint16_t)v; memcpy(M(a, 2), &x, 2); }
static inline void wr8(uint32_t a, uint32_t v) { *M(a, 1) = (uint8_t)v; }

/* ------------------------------------------------------------ fake kernel */
typedef struct { uint32_t t; int kind; int code; char file[96]; } Ev;
static Ev ev[8192]; static int nev, evi;
static const int keycode[11] = { 103, 108, 105, 106, 57, 29, 42, 56, 18, 28, 1 };
static const char *const keyname[11] = { "UP", "DOWN", "LEFT", "RIGHT", "A", "B", "X", "Y", "L", "START", "ESC" };
static int quit_flag; static int exit_code;

static uint32_t now_ms(void) { return (uint32_t)(icount / ipms + sleep_ms); }

static void shot(const char *fn)
{
    FILE *f = fopen(fn, "wb");
    uint32_t i;
    const uint8_t *p = fbm + (uint64_t)pan_page * (portrait ? 640u * 480u : 480u * 640u) * (bpp / 8);
    int stride_px = portrait ? 480 : 640;
    if (!f) return;
    fprintf(f, "P6\n640 480\n255\n");
    for (i = 0; i < 640 * 480; i++) {
        unsigned char c[3];
        int lx = i % 640, ly = i / 640, px = lx, py = ly;
        if (portrait) { px = 479 - ly; py = lx; }
        {
        uint32_t o = (uint32_t)(py * stride_px + px);
        if (bpp == 32) { uint32_t v; memcpy(&v, p + o * 4, 4); c[0] = v >> 16; c[1] = v >> 8; c[2] = v; }
        else { uint16_t v; memcpy(&v, p + o * 2, 2); c[0] = ((v >> 11) & 31) * 255 / 31; c[1] = ((v >> 5) & 63) * 255 / 63; c[2] = (v & 31) * 255 / 31; }
        }
        fwrite(c, 1, 3, f);
    }
    fclose(f);
}

static void do_events_nonkey(void)
{
    uint32_t t = now_ms();
    while (evi < nev && ev[evi].t <= t && (ev[evi].kind == 2 || ev[evi].kind == 3)) {
        if (ev[evi].kind == 2) shot(ev[evi].file); else { quit_flag = 1; }
        evi++;
    }
}

#define FD_FB 100
#define FD_IN 101
static int fb_open, in_open, au_open;
/* fake ALSA playback device: 8192-frame ring consumed in virtual time at 44100 Hz; underrun -> -EPIPE until PREPARE */
#define FD_AU 102
static FILE *wavf; static uint32_t wav_frames; static int64_t au_queued_x1000; static uint32_t au_last_ms; static int au_xrun, au_prepared, au_writes, au_xruns;
static void au_advance(void)
{
    uint32_t t = now_ms();
    if (!au_open) return;
    if (au_queued_x1000 > 0) {
        int64_t cons = (int64_t)(t - au_last_ms) * 44100;      /* frames*1000 */
        if (cons >= au_queued_x1000) { au_queued_x1000 = 0; au_xrun = 1; au_xruns++; }
        else au_queued_x1000 -= cons;
    }
    au_last_ms = t;
}
static void wav_finish(void)
{
    uint32_t sz = wav_frames * 4, v;
    if (!wavf) return;
    fseek(wavf, 0, SEEK_SET);
    fwrite("RIFF", 1, 4, wavf); v = 36 + sz; fwrite(&v, 4, 1, wavf); fwrite("WAVEfmt ", 1, 8, wavf);
    v = 16; fwrite(&v, 4, 1, wavf); { uint16_t x[2] = { 1, 2 }; fwrite(x, 2, 2, wavf); }
    v = 44100; fwrite(&v, 4, 1, wavf); v = 44100 * 4; fwrite(&v, 4, 1, wavf);
    { uint16_t b[2] = { 4, 16 }; fwrite(b, 2, 2, wavf); }
    fwrite("data", 1, 4, wavf); fwrite(&sz, 4, 1, wavf);
    fclose(wavf);
}
static uint8_t inbuf[16 * 64];

static int sys_open(uint32_t pa, int fl, int mode)
{
    char p[256]; int i = 0;
    while (i < 255 && (p[i] = (char)rd8(pa + (uint32_t)i))) i++;
    p[i] = 0;
    if (!strcmp(p, "/dev/fb0")) { fb_open = 1; return FD_FB; }
    if (!strcmp(p, "/dev/input/event0")) { in_open = 1; return FD_IN; }
    if (!strcmp(p, "/dev/snd/pcmC0D0p") && !getenv("ARM_NOALSA")) { au_open = 1; au_last_ms = now_ms(); if (getenv("ARM_WAV") && !wavf) { char z[44] = { 0 }; wavf = fopen(getenv("ARM_WAV"), "wb"); fwrite(z, 1, 44, wavf); } return FD_AU; }
    if (!strncmp(p, "/dev/", 5)) return -2;
    { int fd = open(p, fl, mode); return fd < 0 ? -2 : fd; }
}

static void svc(void)
{
    uint32_t n = R[7];
    switch (n) {
    case 248: case 1: exit_code = (int)R[0]; quit_flag = 1; break;
    case 3: {   /* read */
        uint32_t fd = R[0], buf = R[1], cnt = R[2];
        if (fd == FD_IN) {
            uint32_t t = now_ms();
            int k = 0;
            do_events_nonkey();
            while (evi < nev && ev[evi].t <= t && ev[evi].kind <= 1 && k + 16 <= (int)cnt && k + 16 <= (int)sizeof inbuf) {
                uint8_t *e = inbuf + k;
                memset(e, 0, 16);
                e[8] = 1; e[10] = ev[evi].code & 255; e[11] = ev[evi].code >> 8; e[12] = ev[evi].kind == 0;
                k += 16; evi++;
                if (evi < nev && ev[evi].kind > 1) break;
            }
            if (!k) { R[0] = (uint32_t)-11; break; }
            memcpy(M(buf, (uint32_t)k), inbuf, (size_t)k);
            R[0] = (uint32_t)k;
        } else {
            int r = (int)read((int)fd, M(buf, cnt), cnt);
            R[0] = (uint32_t)(r < 0 ? -5 : r);
        }
        break; }
    case 4: {
        int r = (int)write((int)R[0], M(R[1], R[2]), R[2]);
        R[0] = (uint32_t)r; break; }
    case 5: R[0] = (uint32_t)sys_open(R[0], (int)R[1], (int)R[2]); break;
    case 6: if (R[0] < 100) close((int)R[0]); R[0] = 0; break;
    case 54: {  /* ioctl */
        uint32_t fd = R[0], rq = R[1], arg = R[2];
        if (fd == FD_AU) {
            if (rq == 0xC25C4111u || rq == 0xC25C4110u) {
                uint32_t hp[151]; memcpy(hp, M(arg, 604), 604);
                /* masks at word 1.., intervals at word 1+24+40 = 65 */
                if (getenv("ARM_DEBUG")) fprintf(stderr, "HW_PARAMS access=%x format=%x ch=%u..%u rate=%u..%u ptime=%u..%u btime=%u..%u\n", hp[1], hp[9], hp[65 + 6], hp[65 + 7], hp[65 + 9], hp[65 + 10], hp[65 + 12], hp[65 + 13], hp[65 + 24], hp[65 + 25]);
                if (hp[1] != 8 || hp[9] != 4) die("ALSA: wrong access/format mask", hp[1]);
                if (hp[65 + 6] != 2 || hp[65 + 9] != 44100) die("ALSA: wrong channels/rate", hp[65 + 6]);
                /* result: buffer 8192 frames, period 1024 */
                hp[65 + 27] = hp[65 + 28] = 8192; hp[65 + 15] = hp[65 + 16] = 1024; hp[65 + 9] = hp[65 + 10] = 44100;
                memcpy(M(arg, 604), hp, 604); R[0] = 0; break;
            }
            if (rq == 0xC0684113u) { R[0] = 0; break; }
            if (rq == 0x4140u) { au_prepared = 1; au_xrun = 0; au_queued_x1000 = 0; au_last_ms = now_ms(); R[0] = 0; break; }
            if (rq == 0x400C4150u) {
                uint32_t x[3]; memcpy(x, M(arg, 12), 12);
                au_advance();
                if (au_xrun) { R[0] = (uint32_t)-32; break; }
                { int64_t free_fr = 8192 - au_queued_x1000 / 1000; uint32_t n = x[2];
                  if (free_fr <= 0) { R[0] = (uint32_t)-11; break; }
                  if ((int64_t)n > free_fr) n = (uint32_t)free_fr;
                  if (wavf) { fwrite(M(x[1], n * 4), 4, n, wavf); wav_frames += n; }
                  au_queued_x1000 += (int64_t)n * 1000; au_writes++;
                  x[0] = n; memcpy(M(arg, 12), x, 12); R[0] = 0; }
                break;
            }
            R[0] = (uint32_t)-25; break;
        }
        if (fd != FD_FB) { R[0] = (uint32_t)-25; break; }
        if (rq == 0x4600) {
            uint32_t v[40]; memset(v, 0, sizeof v);
            if (portrait) { v[0] = 480; v[1] = 640; v[2] = 480; v[3] = 1280; } else { v[0] = 640; v[1] = 480; v[2] = 640; v[3] = 960; } v[6] = (uint32_t)bpp;
            if (bpp == 32) { v[8] = 16; v[9] = 8; v[11] = 8; v[12] = 8; v[14] = 0; v[15] = 8; v[17] = 24; v[18] = 8; }
            else { v[8] = 11; v[9] = 5; v[11] = 5; v[12] = 6; v[14] = 0; v[15] = 5; }
            memcpy(M(arg, 160), v, 160); R[0] = 0;
        } else if (rq == 0x4602) {
            uint32_t f[40]; memset(f, 0, sizeof f);
            f[5] = 640 * 960 * (uint32_t)(bpp / 8); f[11] = (portrait ? 480u : 640u) * (uint32_t)(bpp / 8);
            memcpy(M(arg, 80), f, 80); R[0] = 0;
        } else if (rq == 0x4606) {
            uint32_t v[2]; memcpy(v, M(arg + 16, 8), 8);   /* xoffset, yoffset */
            pan_page = v[1] / (portrait ? 640 : 480); R[0] = 0;
        } else R[0] = (uint32_t)-25;
        break; }
    case 192: {  /* mmap2 of fb */
        if (R[4] == FD_FB) R[0] = FB_BASE; else R[0] = (uint32_t)-12;
        break; }
    case 162: {  /* nanosleep */
        uint32_t ts[2]; memcpy(ts, M(R[0], 8), 8);
        sleep_ms += ts[0] * 1000ull + ts[1] / 1000000u; if (!ts[0] && ts[1] && ts[1] < 1000000) sleep_ms++;
        R[0] = 0; break; }
    case 263: {  /* clock_gettime */
        uint32_t t = now_ms(); uint32_t ts[2] = { t / 1000, (t % 1000) * 1000000u };
        uint64_t sub = (icount % ipms) * 1000000ull / ipms; ts[1] += (uint32_t)(sub % 1000000);
        memcpy(M(R[1], 8), ts, 8); R[0] = 0; break; }
    default: die("unsupported syscall", n);
    }
}

/* ------------------------------------------------------------ CPU */
static inline int cond_ok(uint32_t c)
{
    switch (c) {
    case 0: return Z; case 1: return !Z; case 2: return C; case 3: return !C; case 4: return N; case 5: return !N;
    case 6: return V; case 7: return !V; case 8: return C && !Z; case 9: return !C || Z;
    case 10: return N == V; case 11: return N != V; case 12: return !Z && N == V; case 13: return Z || N != V;
    default: return 1;
    }
}

static inline uint32_t ror(uint32_t v, uint32_t s) { s &= 31; return s ? (v >> s) | (v << (32 - s)) : v; }

static uint32_t shift_op(uint32_t v, int type, uint32_t amt, int imm_form, uint32_t *cout)
{
    *cout = C;
    switch (type) {
    case 0: if (amt == 0) return v; if (amt < 32) { *cout = (v >> (32 - amt)) & 1; return v << amt; } *cout = amt == 32 ? (v & 1) : 0; return 0;
    case 1: if (imm_form && amt == 0) amt = 32; if (amt == 0) return v;
            if (amt < 32) { *cout = (v >> (amt - 1)) & 1; return v >> amt; } *cout = amt == 32 ? (v >> 31) : 0; return 0;
    case 2: if (imm_form && amt == 0) amt = 32; if (amt == 0) return v;
            if (amt < 32) { *cout = (v >> (amt - 1)) & 1; return (uint32_t)((int32_t)v >> amt); }
            *cout = v >> 31; return (uint32_t)((int32_t)v >> 31);
    default:
            if (imm_form && amt == 0) { uint32_t r = (v >> 1) | (C << 31); *cout = v & 1; return r; }
            if (amt == 0) return v; amt &= 31; if (amt == 0) { *cout = v >> 31; return v; }
            *cout = (v >> (amt - 1)) & 1; return ror(v, amt);
    }
}

static void setnz(uint32_t r) { N = r >> 31; Z = r == 0; }

static uint32_t addc(uint32_t a, uint32_t b, uint32_t c, int s)
{
    uint64_t r = (uint64_t)a + b + c;
    uint32_t res = (uint32_t)r;
    if (s) { setnz(res); C = (uint32_t)(r >> 32); V = ((~(a ^ b) & (a ^ res)) >> 31) & 1; }
    return res;
}

static void data_proc(uint32_t i)
{
    uint32_t op = (i >> 21) & 15, s = (i >> 20) & 1, rn = (i >> 16) & 15, rd = (i >> 12) & 15;
    uint32_t a = rn == 15 ? R[15] + 8 : R[rn], b, co = C, res = 0;
    if (i & 0x02000000) {
        uint32_t imm = i & 255, rot = ((i >> 8) & 15) * 2;
        b = ror(imm, rot);
        if (rot) co = b >> 31;
    } else {
        uint32_t rm = i & 15, v = rm == 15 ? R[15] + 8 : R[rm];
        int type = (i >> 5) & 3;
        if (i & 0x10) {
            uint32_t rs = (i >> 8) & 15;
            if (rm == 15) v = R[15] + 12;
            b = shift_op(v, type, R[rs] & 255, 0, &co);
        } else b = shift_op(v, type, (i >> 7) & 31, 1, &co);
    }
    switch (op) {
    case 0: res = a & b; if (s) { setnz(res); C = co; } break;
    case 1: res = a ^ b; if (s) { setnz(res); C = co; } break;
    case 2: res = addc(a, ~b, 1, s); break;
    case 3: res = addc(b, ~a, 1, s); break;
    case 4: res = addc(a, b, 0, s); break;
    case 5: res = addc(a, b, C, s); break;
    case 6: res = addc(a, ~b, C, s); break;
    case 7: res = addc(b, ~a, C, s); break;
    case 8: res = a & b; setnz(res); C = co; return;
    case 9: res = a ^ b; setnz(res); C = co; return;
    case 10: addc(a, ~b, 1, 1); return;
    case 11: addc(a, b, 0, 1); return;
    case 12: res = a | b; if (s) { setnz(res); C = co; } break;
    case 13: res = b; if (s) { setnz(res); C = co; } break;
    case 14: res = a & ~b; if (s) { setnz(res); C = co; } break;
    default: res = ~b; if (s) { setnz(res); C = co; } break;
    }
    if (rd == 15) { R[15] = res & ~3u; R[15] -= 4; } else R[rd] = res;
}

static uint32_t reg(uint32_t n) { return n == 15 ? R[15] + 8 : R[n]; }

static void ldst(uint32_t i)
{
    uint32_t P = (i >> 24) & 1, U = (i >> 23) & 1, B = (i >> 22) & 1, W = (i >> 21) & 1, L = (i >> 20) & 1;
    uint32_t rn = (i >> 16) & 15, rd = (i >> 12) & 15, off, base = reg(rn), addr, co;
    if (i & 0x02000000) off = shift_op(reg(i & 15), (i >> 5) & 3, (i >> 7) & 31, 1, &co);
    else off = i & 0xFFF;
    addr = P ? (U ? base + off : base - off) : base;
    if (L) {
        uint32_t v = B ? rd8(addr) : rd32(addr);
        if (!P || W) R[rn] = U ? base + off : base - off;
        if (rd == 15) { R[15] = (v & ~3u) - 4; } else R[rd] = v;
    } else {
        uint32_t v = reg(rd);
        if (B) wr8(addr, v); else wr32(addr, v);
        if (!P || W) R[rn] = U ? base + off : base - off;
    }
}

static void ldst_extra(uint32_t i)
{
    uint32_t P = (i >> 24) & 1, U = (i >> 23) & 1, W = (i >> 21) & 1, L = (i >> 20) & 1, SH = (i >> 5) & 3;
    uint32_t rn = (i >> 16) & 15, rd = (i >> 12) & 15, off, base = reg(rn), addr;
    off = (i & 0x400000) ? (((i >> 4) & 0xF0) | (i & 15)) : reg(i & 15);
    addr = P ? (U ? base + off : base - off) : base;
    if (L) {
        uint32_t v;
        if (SH == 1) v = rd16(addr); else if (SH == 2) v = (uint32_t)(int32_t)(int8_t)rd8(addr); else v = (uint32_t)(int32_t)(int16_t)rd16(addr);
        if (!P || W) R[rn] = U ? base + off : base - off;
        R[rd] = v;
    } else if (SH == 1) {
        wr16(addr, R[rd]);
        if (!P || W) R[rn] = U ? base + off : base - off;
    } else if (SH == 3) {                       /* strd */
        wr32(addr, R[rd]); wr32(addr + 4, R[rd + 1]);
        if (!P || W) R[rn] = U ? base + off : base - off;
    } else {                                    /* ldrd */
        R[rd] = rd32(addr); R[rd + 1] = rd32(addr + 4);
        if (!P || W) R[rn] = U ? base + off : base - off;
    }
}

static void ldm_stm(uint32_t i)
{
    uint32_t P = (i >> 24) & 1, U = (i >> 23) & 1, W = (i >> 21) & 1, L = (i >> 20) & 1, rn = (i >> 16) & 15, list = i & 0xFFFF;
    uint32_t base = R[rn], cnt = (uint32_t)__builtin_popcount(list), addr, k;
    uint32_t start = U ? (P ? base + 4 : base) : (P ? base - 4 * cnt : base - 4 * cnt + 4);
    uint32_t wb = U ? base + 4 * cnt : base - 4 * cnt;
    if (i & 0x400000) die("ldm/stm S bit", i);
    addr = start;
    for (k = 0; k < 16; k++) {
        if (!(list & (1u << k))) continue;
        if (L) { uint32_t v = rd32(addr); if (k == 15) R[15] = (v & ~3u) - 4; else R[k] = v; }
        else wr32(addr, k == 15 ? R[15] + 8 : R[k]);
        addr += 4;
    }
    if (W && !(L && (list & (1u << rn)))) R[rn] = wb;
}

static void media(uint32_t i)
{
    uint32_t op = (i >> 20) & 255, rd = (i >> 12) & 15, rn = (i >> 16) & 15, rm = i & 15, lo4 = (i >> 4) & 15;
    if ((op == 0x6E || op == 0x6F || op == 0x6A || op == 0x6B || op == 0x6C || op == 0x68 || op == 0x6D || op == 0x69) && lo4 == 7) {
        uint32_t v = ror(R[rm], ((i >> 10) & 3) * 8), r = 0, add = rn == 15 ? 0 : R[rn];
        switch (op) {
        case 0x6E: r = (v & 255) + add; break;
        case 0x6F: r = (v & 0xFFFF) + add; break;
        case 0x6A: r = (uint32_t)(int32_t)(int8_t)v + add; break;
        case 0x6B: r = (uint32_t)(int32_t)(int16_t)v + add; break;
        case 0x6C: if (rn != 15) die("uxtab16", i); r = v & 0x00FF00FF; break;
        default: die("unsupported extend", i);
        }
        R[rd] = r; return;
    }
    if (op == 0x6B && lo4 == 3 && rn == 15) { uint32_t v = R[rm]; R[rd] = __builtin_bswap32(v); return; }
    if (op == 0x6B && lo4 == 0xB && rn == 15) { uint32_t v = R[rm]; R[rd] = ((v & 0xFF00FF00u) >> 8) | ((v & 0x00FF00FFu) << 8); return; }
    if (op == 0x6F && lo4 == 0xB && rn == 15) { uint32_t v = R[rm]; R[rd] = (uint32_t)(int32_t)(int16_t)(((v & 0xFF) << 8) | ((v >> 8) & 0xFF)); return; }
    if ((op & 0xFE) == 0x7E && (lo4 & 7) == 5) {      /* ubfx */
        uint32_t lsb = (i >> 7) & 31, w = ((i >> 16) & 31) + 1; uint32_t v = R[rm] >> lsb;
        R[rd] = w == 32 ? v : v & ((1u << w) - 1); return;
    }
    if ((op & 0xFE) == 0x7A && (lo4 & 7) == 5) {      /* sbfx */
        uint32_t lsb = (i >> 7) & 31, w = ((i >> 16) & 31) + 1; int32_t v = (int32_t)(R[rm] << (32 - lsb - w)) >> (32 - w);
        R[rd] = (uint32_t)v; return;
    }
    if ((op & 0xFE) == 0x7C && (lo4 & 7) == 1) {      /* bfi / bfc */
        uint32_t lsb = (i >> 7) & 31, msb = (i >> 16) & 31, w = msb - lsb + 1, m = (w == 32 ? 0xFFFFFFFFu : ((1u << w) - 1)) << lsb;
        uint32_t src = rm == 15 ? 0 : R[rm];
        rd = (i >> 12) & 15;
        R[rd] = (R[rd] & ~m) | ((src << lsb) & m); return;
    }
    if (op == 0x75 && (lo4 & 0xD) == 1) {             /* smmul / smmla */
        uint32_t d = (i >> 16) & 15, ra = (i >> 12) & 15, m = (i >> 8) & 15, n = i & 15;
        int64_t acc = ra == 15 ? 0 : ((int64_t)(int32_t)R[ra] << 32);
        int64_t p = acc + (int64_t)(int32_t)R[n] * (int32_t)R[m];
        if (i & 0x20) p += 0x80000000ll;
        R[d] = (uint32_t)(p >> 32); return;
    }
    die("unsupported media instruction", i);
}

static void mul_class(uint32_t i)
{
    uint32_t rd = (i >> 16) & 15, rn = (i >> 12) & 15, rs = (i >> 8) & 15, rm = i & 15, s = (i >> 20) & 1;
    switch ((i >> 21) & 7) {
    case 0: R[rd] = R[rm] * R[rs]; if (s) setnz(R[rd]); break;
    case 1: R[rd] = R[rm] * R[rs] + R[rn]; if (s) setnz(R[rd]); break;
    case 3: R[rd] = R[rn] - R[rm] * R[rs]; break;                      /* mls (bit 22 pattern) */
    case 4: { uint64_t p = (uint64_t)R[rm] * R[rs]; R[rn] = (uint32_t)p; R[rd] = (uint32_t)(p >> 32); if (s) { N = (uint32_t)(p >> 63); Z = p == 0; } break; }
    case 5: { uint64_t p = (uint64_t)R[rm] * R[rs] + (((uint64_t)R[rd] << 32) | R[rn]); R[rn] = (uint32_t)p; R[rd] = (uint32_t)(p >> 32); break; }
    case 6: { int64_t p = (int64_t)(int32_t)R[rm] * (int32_t)R[rs]; R[rn] = (uint32_t)p; R[rd] = (uint32_t)((uint64_t)p >> 32); if (s) { N = (uint32_t)((uint64_t)p >> 63); Z = p == 0; } break; }
    case 7: { int64_t p = (int64_t)(int32_t)R[rm] * (int32_t)R[rs] + (int64_t)(((uint64_t)R[rd] << 32) | R[rn]); R[rn] = (uint32_t)p; R[rd] = (uint32_t)((uint64_t)p >> 32); break; }
    default: die("unsupported multiply", i);
    }
}

static int16_t half(uint32_t v, int top) { return (int16_t)(top ? v >> 16 : v); }

static void step(void)
{
    uint32_t i = rd32(R[15]), c = i >> 28;
    uint32_t cls = (i >> 25) & 7;
    icount++;
    if (prof && !(icount & 63) && R[15] >= img_lo && R[15] < img_hi) prof[(R[15] - img_lo) >> 2]++;
    if (c == 15) {
        if ((i & 0xFD70F000u) == 0xF550F000u || (i & 0xFFFFFF00u) == 0xF57FF000u) { R[15] += 4; return; }  /* pld / barriers */
        die("unconditional instruction", i);
    }
    if (!cond_ok(c)) { R[15] += 4; return; }
    switch (cls) {
    case 0:
        if ((i & 0x90) == 0x90) {
            if ((i & 0x60) == 0) {
                if (((i >> 22) & 63) == 0 || ((i >> 23) & 31) == 1) mul_class(i);
                else if ((i & 0x0FF000F0) == 0x00600090) mul_class((i & 0xFE1FFFFFu) | (3u << 21));    /* mls is 0110 in bits 24:21 */
                else die("swp/ldrex", i);
            } else ldst_extra(i);
            break;
        }
        if ((i & 0x0FFFFFF0) == 0x012FFF10) { R[15] = R[i & 15] & ~1u; R[15] -= 4; break; }
        if ((i & 0x0FFFFFF0) == 0x012FFF30) { uint32_t t = R[i & 15]; R[14] = R[15] + 4; R[15] = (t & ~1u) - 4; break; }
        if ((i & 0x0FFF0FF0) == 0x016F0F10) { uint32_t v = R[i & 15]; R[(i >> 12) & 15] = v ? (uint32_t)__builtin_clz(v) : 32; break; }
        if ((i & 0x0F900090) == 0x01000080) {         /* smulxy / smlaxy */
            uint32_t op = (i >> 21) & 3, rd = (i >> 16) & 15, ra = (i >> 12) & 15, rs = (i >> 8) & 15, rm = i & 15;
            int32_t p = (int32_t)half(R[rm], (i >> 5) & 1) * (int32_t)half(R[rs], (i >> 6) & 1);
            if (op == 3) R[rd] = (uint32_t)p;
            else if (op == 0) R[rd] = (uint32_t)p + R[ra];
            else die("smulw/smlal xy", i);
            break;
        }
        if ((i & 0x01900000) == 0x01000000) die("misc instruction (psr/etc)", i);
        data_proc(i);
        break;
    case 1:
        if ((i & 0x0FF00000) == 0x03000000) { R[(i >> 12) & 15] = ((i >> 4) & 0xF000) | (i & 0xFFF); break; }           /* movw */
        if ((i & 0x0FF00000) == 0x03400000) { uint32_t rd = (i >> 12) & 15; R[rd] = (R[rd] & 0xFFFF) | ((((i >> 4) & 0xF000) | (i & 0xFFF)) << 16); break; }  /* movt */
        if ((i & 0x0FB00000) == 0x03200000) break;      /* nop/hints/msr imm */
        data_proc(i);
        break;
    case 2: ldst(i); break;
    case 3: if (i & 0x10) media(i); else ldst(i); break;
    case 4: ldm_stm(i); break;
    case 5: {
        int32_t off = (int32_t)(i << 8) >> 6;
        if (i & 0x01000000) R[14] = R[15] + 4;
        R[15] = R[15] + 8 + (uint32_t)off - 4;
        break; }
    case 7:
        if (i & 0x01000000) { svc(); break; }
        die("coprocessor", i);
    default: die("unsupported class", i);
    }
    R[15] += 4;
}

static int cmp(const void *a, const void *b) { const Ev *x = a, *y = b; return x->t < y->t ? -1 : x->t > y->t; }

int main(int argc, char **argv)
{
    FILE *f; long sz; uint8_t *buf; Elf32_Ehdr *eh; Elf32_Phdr *ph;
    const char *script = 0; char line[200]; int a, k;
    uint64_t maxms = 600000;
    if (argc < 2) { fprintf(stderr, "usage: armrun ELF [script] [-ipms N] [-maxms N] [-bpp 16|32]\n"); return 2; }
    for (a = 2; a < argc; a++) {
        if (!strcmp(argv[a], "-ipms") && a + 1 < argc) ipms = strtoull(argv[++a], 0, 10);
        else if (!strcmp(argv[a], "-maxms") && a + 1 < argc) maxms = strtoull(argv[++a], 0, 10);
        else if (!strcmp(argv[a], "-portrait")) portrait = atoi(argv[++a]);
        else if (!strcmp(argv[a], "-bpp") && a + 1 < argc) bpp = atoi(argv[++a]);
        else script = argv[a];
    }
    f = fopen(argv[1], "rb"); if (!f) { perror("elf"); return 2; }
    fseek(f, 0, SEEK_END); sz = ftell(f); fseek(f, 0, SEEK_SET);
    buf = malloc((size_t)sz); if (fread(buf, 1, (size_t)sz, f) != (size_t)sz) return 2; fclose(f);
    eh = (Elf32_Ehdr *)buf; ph = (Elf32_Phdr *)(buf + eh->e_phoff);
    img_lo = 0xFFFFFFFFu; img_hi = 0;
    for (k = 0; k < eh->e_phnum; k++) if (ph[k].p_type == PT_LOAD) {
        if (ph[k].p_vaddr < img_lo) img_lo = ph[k].p_vaddr;
        if (ph[k].p_vaddr + ph[k].p_memsz > img_hi) img_hi = ph[k].p_vaddr + ph[k].p_memsz;
    }
    img_lo &= ~0xFFFu; img_hi = (img_hi + 0xFFF) & ~0xFFFu;
    img = calloc(1, img_hi - img_lo);
    for (k = 0; k < eh->e_phnum; k++) if (ph[k].p_type == PT_LOAD) memcpy(img + (ph[k].p_vaddr - img_lo), buf + ph[k].p_offset, ph[k].p_filesz);
    stk = calloc(1, STK_SIZE);
    fb_size = 640 * 960 * (uint32_t)(bpp / 8); fbm = calloc(1, fb_size);
    R[15] = eh->e_entry; R[13] = STK_BASE + STK_SIZE - 64;
    if (script && (f = fopen(script, "r"))) {
        while (fgets(line, sizeof line, f)) {
            unsigned t; char kk[100]; int i;
            if (sscanf(line, "%u %99s", &t, kk) != 2) continue;
            if (!strcmp(kk, "shot")) { char fn[96]; if (sscanf(line, "%*u %*s %95s", fn) == 1) { ev[nev].t = t; ev[nev].kind = 2; strcpy(ev[nev].file, fn); nev++; } }
            else if (!strcmp(kk, "quit")) { ev[nev].t = t; ev[nev].kind = 3; nev++; }
            else for (i = 0; i < 11; i++) if (!strcmp(kk, keyname[i])) {
                ev[nev].t = t; ev[nev].kind = 0; ev[nev].code = keycode[i]; nev++;
                ev[nev].t = t + 80; ev[nev].kind = 1; ev[nev].code = keycode[i]; nev++;
            }
        }
        fclose(f);
        qsort(ev, (size_t)nev, sizeof(Ev), cmp);
    }
    if (getenv("ARM_PROF")) prof = calloc((img_hi - img_lo) / 4 + 1, 4);
    while (!quit_flag) {
        step();
        if (!(icount & 0xFFFF)) { do_events_nonkey(); if (now_ms() > maxms) { fprintf(stderr, "armrun: time limit\n"); break; } }
    }
    if (prof) { FILE *pf = fopen(getenv("ARM_PROF"), "w"); uint32_t q; for (q = 0; q < (img_hi - img_lo) / 4; q++) if (prof[q]) fprintf(pf, "%x %u\n", img_lo + q * 4, prof[q]); fclose(pf); }
    wav_finish();
    if (au_open) fprintf(stderr, "armrun: audio writes=%d xruns=%d frames=%u\n", au_writes, au_xruns, wav_frames);
    fprintf(stderr, "armrun: exit=%d icount=%llu vms=%u unaligned=%u\n", exit_code, (unsigned long long)icount, now_ms(), warn_unaligned);
    return exit_code;
}
