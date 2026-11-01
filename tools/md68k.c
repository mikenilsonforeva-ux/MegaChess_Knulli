/*
 * md68k - minimal Mega Drive test emulator (NOT cycle exact).
 *   - Motorola 68000 interpreter (integer ISA used by compiled C code, bus-cycle based timing estimate)
 *   - VDP: VRAM/CRAM/VSRAM, plane A/B, sprites, H40/H32, VBlank interrupt
 *   - 3-button pad on port 1 driven from a script, debug console at 0xB00000
 * Purpose: run the MegaChess ROM headless, take screenshots, measure CPU cycles of the engine.
 *
 * usage: md68k rom.bin [-f frames] [-i input.txt] [-s frame:file.ppm]... [-t ninstr] [-q] [-pal]
 * input.txt lines:  <frame> <buttons>    buttons = any of UDLRABCS or '-' for none (state is sticky)
 * debug port:  byte write 0xB00000 = putchar;  long write 0xB00004 = print number;
 *              long read 0xB00008 = low 32 bits of CPU cycle counter; byte write 0xB0000C = exit(code)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64;
typedef int8_t s8; typedef int16_t s16; typedef int32_t s32;

static u8 rom[0x400000];
static u32 rom_len;
static u8 ram[0x10000];

static u32 D[8], A[8], other_sp, pc, cur_pc;
static u16 sr;
static u64 cycles;
static int quiet;
static u64 instr_count;
static int halted;

#define fatal(...) do { fprintf(stderr, "FATAL at pc=%06X: ", cur_pc); fprintf(stderr, __VA_ARGS__); fprintf(stderr, "\n"); dump_regs(); exit(2); } while (0)
static u32 pc_ring[64]; static int pc_ring_i;
static void dump_regs(void)
{
    { int k; fprintf(stderr, "  last pcs:"); for (k = 0; k < 64; k++) fprintf(stderr, " %06X", pc_ring[(pc_ring_i + k) & 63]); fprintf(stderr, "\n"); }
    int i;
    fprintf(stderr, "  SR=%04X cycles=%llu\n  D:", sr, (unsigned long long)cycles);
    for (i = 0; i < 8; i++) fprintf(stderr, " %08X", D[i]);
    fprintf(stderr, "\n  A:");
    for (i = 0; i < 8; i++) fprintf(stderr, " %08X", A[i]);
    fprintf(stderr, "\n");
}

/* ---------------------------------------------------------------- VDP */
static u8 vram[0x10000];
static u16 cram[64], vsram[64];
static u8 vreg[32];
static u32 vdp_addr, vdp_code;
static int vdp_pending;
static u16 vdp_cmd1;
static int vblank, vint_pending, vint_flag, line;
static u16 pad_state;      /* bits: U D L R B C A S -> see below */
static u8 pad_th = 0x40;
#define PAD_U 1
#define PAD_D 2
#define PAD_L 4
#define PAD_R 8
#define PAD_B 16
#define PAD_C 32
#define PAD_A 64
#define PAD_S 128
static int pal_mode;

static void vdp_data_write16(u16 v)
{
    u32 a = vdp_addr;
    switch (vdp_code & 0x0F) {
    case 1:   /* VRAM write */
        if (a & 1) { vram[(a & 0xFFFF) ^ 1] = v >> 8; vram[a & 0xFFFF] = v & 0xFF; }
        else { vram[a & 0xFFFF] = v >> 8; vram[(a + 1) & 0xFFFF] = v & 0xFF; }
        break;
    case 3:   /* CRAM write */
        cram[(a >> 1) & 0x3F] = v & 0x0EEE;
        break;
    case 5:   /* VSRAM write */
        vsram[(a >> 1) & 0x3F] = v & 0x07FF;
        break;
    default:
        break;
    }
    vdp_addr = (vdp_addr + vreg[15]) & 0xFFFF;
}

static u32 vdp_rd(u32 a, int sz)
{
    u32 off = a & 0x1F;
    if (sz == 4) return (vdp_rd(a, 2) << 16) | vdp_rd(a + 2, 2);
    if (off < 4) {                       /* data port read */
        u32 v = 0;
        switch (vdp_code & 0x0F) {
        case 0: v = (vram[vdp_addr & 0xFFFF] << 8) | vram[(vdp_addr + 1) & 0xFFFF]; break;
        case 8: v = cram[(vdp_addr >> 1) & 0x3F]; break;
        case 4: v = vsram[(vdp_addr >> 1) & 0x3F]; break;
        }
        vdp_addr = (vdp_addr + vreg[15]) & 0xFFFF;
        return sz == 1 ? (v >> ((off & 1) ? 0 : 8)) & 0xFF : v;
    }
    if (off < 8) {                       /* status */
        u32 s = 0x3400 | (pal_mode ? 1 : 0);
        if (vblank) s |= 8;
        if (vint_flag) s |= 0x80;
        s |= 0x200;                      /* FIFO empty */
        vdp_pending = 0;
        return sz == 1 ? ((off & 1) ? s & 0xFF : s >> 8) : s;
    }
    if (off < 16) {                      /* HV counter */
        u32 v = ((line & 0xFF) << 8);
        return sz == 1 ? ((off & 1) ? v & 0xFF : v >> 8) : v;
    }
    return 0;
}

static void vdp_wr(u32 a, int sz, u32 v)
{
    u32 off = a & 0x1F;
    if (sz == 4) { vdp_wr(a, 2, v >> 16); vdp_wr(a + 2, 2, v & 0xFFFF); return; }
    if (sz == 1) v = (v & 0xFF) | ((v & 0xFF) << 8);
    if (off < 4) {                       /* data */
        vdp_pending = 0;
        vdp_data_write16((u16)v);
        return;
    }
    if (off < 8) {                       /* control */
        if (vdp_pending) {
            u32 w1 = vdp_cmd1;
            vdp_code = ((w1 >> 14) & 3) | ((v >> 2) & 0x3C);
            vdp_addr = (w1 & 0x3FFF) | ((v & 3) << 14);
            vdp_pending = 0;
            if (vdp_code & 0x20) fatal("VDP DMA not supported (code %02X)", vdp_code);
        } else if ((v & 0xE000) == 0x8000) {
            int r = (v >> 8) & 0x1F;
            if (r < 24) vreg[r] = v & 0xFF;
        } else {
            vdp_cmd1 = v; vdp_pending = 1;
            vdp_code = (vdp_code & ~3) | ((v >> 14) & 3);
            vdp_addr = (vdp_addr & 0xC000) | (v & 0x3FFF);
        }
        return;
    }
}

/* ---- renderer ---- */
static u32 fb[320 * 224];
static int vdp_width(void) { return (vreg[12] & 0x81) ? 320 : 256; }

static u32 cram_rgb(int idx)
{
    u16 c = cram[idx & 0x3F];
    u32 r = ((c >> 1) & 7) * 36, g = ((c >> 5) & 7) * 36, b = ((c >> 9) & 7) * 36;
    return (r << 16) | (g << 8) | b;
}

static int tile_px(int tile, int x, int y)     /* returns color index 0..15 */
{
    u32 a = (u32)tile * 32 + y * 4 + (x >> 1);
    u8 b = vram[a & 0xFFFF];
    return (x & 1) ? (b & 15) : (b >> 4);
}

/* plane pixel: returns (pal<<4|idx) | prio<<8 ; idx==0 -> transparent flag via low nibble */
static int plane_px(int which, int sx, int sy)
{
    int cw = 32, ch = 32;
    switch (vreg[16] & 3) { case 0: cw = 32; break; case 1: cw = 64; break; case 3: cw = 128; break; }
    switch ((vreg[16] >> 4) & 3) { case 0: ch = 32; break; case 1: ch = 64; break; case 3: ch = 128; break; }
    u32 base = which == 0 ? ((u32)(vreg[2] & 0x38) << 10) : ((u32)(vreg[4] & 0x07) << 13);
    u32 hs_base = (u32)(vreg[13] & 0x3F) << 10;
    int hmode = vreg[11] & 3, vmode = (vreg[11] >> 2) & 1;
    int hs;
    if (hmode == 0) hs = (vram[hs_base + which * 2] << 8) | vram[hs_base + which * 2 + 1];
    else if (hmode == 2) { int l = (sy >> 3) * 8; hs = (vram[hs_base + l * 4 + which * 2] << 8) | vram[hs_base + l * 4 + which * 2 + 1]; }
    else { int l = sy; hs = (vram[hs_base + l * 4 + which * 2] << 8) | vram[hs_base + l * 4 + which * 2 + 1]; }
    hs &= 0x3FF;
    int vs = vmode ? vsram[(sx >> 4) * 2 + which] : vsram[which];
    vs &= 0x3FF;
    int px = (sx - hs) & (cw * 8 - 1);
    int py = (sy + vs) & (ch * 8 - 1);
    int col = px >> 3, row = py >> 3;
    u32 ea = base + (u32)(row * cw + col) * 2;
    u16 e = (vram[ea & 0xFFFF] << 8) | vram[(ea + 1) & 0xFFFF];
    int x = px & 7, y = py & 7;
    if (e & 0x800) x = 7 - x;
    if (e & 0x1000) y = 7 - y;
    int idx = tile_px(e & 0x7FF, x, y);
    return (((e >> 13) & 3) << 4 | idx) | ((e & 0x8000) ? 0x100 : 0);
}

typedef struct { int x, y, w, h, tile, pal, prio, hf, vf; } Spr;

static int sprite_px(Spr *sp, int n, int sx, int sy)
{
    int i;
    for (i = 0; i < n; i++) {
        Spr *s = &sp[i];
        int dx = sx - s->x, dy = sy - s->y;
        if (dx < 0 || dy < 0 || dx >= s->w * 8 || dy >= s->h * 8) continue;
        if (s->hf) dx = s->w * 8 - 1 - dx;
        if (s->vf) dy = s->h * 8 - 1 - dy;
        int tile = s->tile + (dx >> 3) * s->h + (dy >> 3);
        int idx = tile_px(tile & 0x7FF, dx & 7, dy & 7);
        if (idx) return ((s->pal << 4) | idx) | (s->prio ? 0x100 : 0);
    }
    return -1;
}

static void render_frame(void)
{
    int W = vdp_width(), x, y, n = 0;
    Spr sp[80];
    u32 sat = (u32)(vreg[5] & 0x7F) << 9;
    if (W == 320) sat &= ~0x1FFu;
    u32 bd = cram_rgb(vreg[7] & 0x3F);
    int link = 0, guard = 0, maxspr = (W == 320) ? 80 : 64;
    do {
        u32 a = sat + link * 8;
        u16 w0 = (vram[a & 0xFFFF] << 8) | vram[(a + 1) & 0xFFFF];
        u16 w1 = (vram[(a + 2) & 0xFFFF] << 8) | vram[(a + 3) & 0xFFFF];
        u16 w2 = (vram[(a + 4) & 0xFFFF] << 8) | vram[(a + 5) & 0xFFFF];
        u16 w3 = (vram[(a + 6) & 0xFFFF] << 8) | vram[(a + 7) & 0xFFFF];
        sp[n].y = (w0 & 0x3FF) - 128;
        sp[n].w = ((w1 >> 10) & 3) + 1;
        sp[n].h = ((w1 >> 8) & 3) + 1;
        sp[n].tile = w2 & 0x7FF;
        sp[n].pal = (w2 >> 13) & 3;
        sp[n].prio = (w2 >> 15) & 1;
        sp[n].hf = (w2 >> 11) & 1;
        sp[n].vf = (w2 >> 12) & 1;
        sp[n].x = (w3 & 0x1FF) - 128;
        n++;
        link = w1 & 0x7F;
    } while (link && n < maxspr && ++guard < 200 && link < maxspr);

    for (y = 0; y < 224; y++) for (x = 0; x < 320; x++) {
        u32 c = bd;
        if (x < W && (vreg[1] & 0x40)) {
            int a = plane_px(0, x, y), b = plane_px(1, x, y), s = sprite_px(sp, n, x, y);
            int ai = a & 15, bi = b & 15, si = s >= 0 ? (s & 15) : 0;
            int pick = -1;
            if (si && (s & 0x100)) pick = s;
            else if (ai && (a & 0x100)) pick = a;
            else if (bi && (b & 0x100)) pick = b;
            else if (si) pick = s;
            else if (ai) pick = a;
            else if (bi) pick = b;
            if (pick >= 0) c = cram_rgb(pick & 0x3F);
        }
        fb[y * 320 + x] = c;
    }
}

static void save_ppm(const char *path)
{
    FILE *f = fopen(path, "wb");
    int i;
    if (!f) { perror(path); return; }
    fprintf(f, "P6\n320 224\n255\n");
    for (i = 0; i < 320 * 224; i++) {
        fputc((fb[i] >> 16) & 255, f); fputc((fb[i] >> 8) & 255, f); fputc(fb[i] & 255, f);
    }
    fclose(f);
}

/* ---------------------------------------------------------------- bus */
static u32 io_rd(u32 a, int sz)
{
    u32 off = a & 0x1F;
    if (sz == 4) return (io_rd(a, 2) << 16) | io_rd(a + 2, 2);
    if (sz == 2) return (io_rd(a, 1) << 8) | io_rd(a + 1, 1);
    switch (off) {
    case 1: return 0xA0 | (pal_mode ? 0x40 : 0);               /* version: overseas */
    case 3: {                                                  /* data port 1 */
        u8 v;
        if (pad_th & 0x40) {
            v = 0x40 | 0x3F;
            if (pad_state & PAD_U) v &= ~1; if (pad_state & PAD_D) v &= ~2;
            if (pad_state & PAD_L) v &= ~4; if (pad_state & PAD_R) v &= ~8;
            if (pad_state & PAD_B) v &= ~0x10; if (pad_state & PAD_C) v &= ~0x20;
        } else {
            v = 0x3F & ~0x0C;
            if (pad_state & PAD_U) v &= ~1; if (pad_state & PAD_D) v &= ~2;
            v |= 0;
            if (pad_state & PAD_A) v &= ~0x10; if (pad_state & PAD_S) v &= ~0x20;
            v &= ~0x0C;
        }
        return v;
    }
    case 5: return 0x7F;
    default: return 0;
    }
}

static u32 rd(u32 a, int sz)
{
    a &= 0xFFFFFF;
    if (sz > 1 && (a & 1)) fatal("address error (read %d) at %06X", sz, a);
    cycles += (sz == 4) ? 8 : 4;
    if (a < 0x400000) {
        u32 v = 0, i;
        for (i = 0; i < (u32)sz; i++) v = (v << 8) | (a + i < sizeof rom ? rom[a + i] : 0);
        return v;
    }
    if (a >= 0xE00000) {
        u32 v = 0, i;
        for (i = 0; i < (u32)sz; i++) v = (v << 8) | ram[(a + i) & 0xFFFF];
        return v;
    }
    if (a >= 0xC00000 && a < 0xC00020) return vdp_rd(a, sz);
    if (a >= 0xA10000 && a < 0xA10020) return io_rd(a, sz);
    if (a >= 0xB00000 && a < 0xB00020) { if ((a & 0x1F) == 8) return (u32)cycles; return 0; }
    return 0;
}

static void wr(u32 a, int sz, u32 v)
{
    a &= 0xFFFFFF;
    if (sz > 1 && (a & 1)) fatal("address error (write %d) at %06X", sz, a);
    cycles += (sz == 4) ? 8 : 4;
    if (a < 0x400000) return;
    if (a >= 0xE00000) {
        int i;
        static long watch_lo = -2, watch_hi;
        if (watch_lo == -2) { const char *e = getenv("MD_WATCH"); watch_lo = e ? strtol(e, 0, 16) : -1; watch_hi = watch_lo + 3; }
        if (watch_lo >= 0 && (long)a <= watch_hi && (long)(a + sz - 1) >= watch_lo)
            fprintf(stderr, "WATCH write%d %06X = %08X at pc=%06X (cycle %llu)\n", sz, a, v, cur_pc, (unsigned long long)cycles);
        for (i = sz - 1; i >= 0; i--) { ram[(a + i) & 0xFFFF] = v & 0xFF; v >>= 8; }
        return;
    }
    if (a >= 0xC00000 && a < 0xC00020) { vdp_wr(a, sz, v); return; }
    if (a >= 0xA10000 && a < 0xA10020) {
        if ((a & 0x1F) == 3) pad_th = v & 0x40;
        return;
    }
    if (a >= 0xB00000 && a < 0xB00020) {
        u32 off = a & 0x1F;
        if (off == 0 && sz == 1) { putchar(v & 0xFF); fflush(stdout); }
        else if (off == 4 && sz == 4) { printf("DBG %u (0x%X)\n", v, v); fflush(stdout); }
        else if (off == 0xC) { fflush(stdout); exit(v & 0xFF); }
        return;
    }
}

static u32 fetch16(void)
{
    u32 a = pc & 0xFFFFFF, v = 0;
    if (a & 1) fatal("address error (fetch) pc=%06X", a);
    if (a < 0x400000) v = (rom[a] << 8) | rom[a + 1];
    else if (a >= 0xE00000) v = (ram[a & 0xFFFF] << 8) | ram[(a + 1) & 0xFFFF];
    else fatal("fetch from unmapped %06X", a);
    pc += 2; cycles += 4;
    return v;
}
static u32 fetch32(void) { u32 h = fetch16(); return (h << 16) | fetch16(); }

/* ---------------------------------------------------------------- CPU */
#define FX 0x10
#define FN 0x08
#define FZ 0x04
#define FV 0x02
#define FC 0x01

static const u32 smask[5] = { 0, 0xFF, 0xFFFF, 0, 0xFFFFFFFFu };
static const u32 smsb[5] = { 0, 0x80, 0x8000, 0, 0x80000000u };
#define MASK(sz) smask[sz]
#define MSB(sz) smsb[sz]

static void set_sr(u16 v)
{
    if ((sr ^ v) & 0x2000) { u32 t = A[7]; A[7] = other_sp; other_sp = t; }
    sr = v & 0xA71F;
}
static void setf(int mask, int cond) { if (cond) sr |= mask; else sr &= ~mask; }
static void nz(u32 res, int sz)
{
    setf(FN, res & MSB(sz));
    setf(FZ, (res & MASK(sz)) == 0);
}
static u32 sext(u32 v, int sz) { return sz == 1 ? (u32)(s32)(s8)v : sz == 2 ? (u32)(s32)(s16)v : v; }

typedef struct { int kind; u32 v; } EA;     /* 0 Dn, 1 An, 2 memory, 3 immediate */

static EA ea_decode(int mode, int reg, int sz)
{
    EA e = { 2, 0 };
    switch (mode) {
    case 0: e.kind = 0; e.v = reg; break;
    case 1: e.kind = 1; e.v = reg; break;
    case 2: e.v = A[reg]; break;
    case 3: e.v = A[reg]; A[reg] += (sz == 1 && reg == 7) ? 2 : sz; break;
    case 4: A[reg] -= (sz == 1 && reg == 7) ? 2 : sz; e.v = A[reg]; cycles += 2; break;
    case 5: e.v = A[reg] + (s32)(s16)fetch16(); break;
    case 6: {
        u32 ext = fetch16();
        u32 xn = (ext & 0x8000) ? A[(ext >> 12) & 7] : D[(ext >> 12) & 7];
        if (!(ext & 0x800)) xn = (u32)(s32)(s16)xn;
        e.v = A[reg] + (s32)(s8)ext + xn; cycles += 2;
        break; }
    case 7:
        switch (reg) {
        case 0: e.v = (u32)(s32)(s16)fetch16(); break;
        case 1: e.v = fetch32(); break;
        case 2: { u32 base = pc; e.v = base + (s32)(s16)fetch16(); break; }
        case 3: {
            u32 base = pc, ext = fetch16();
            u32 xn = (ext & 0x8000) ? A[(ext >> 12) & 7] : D[(ext >> 12) & 7];
            if (!(ext & 0x800)) xn = (u32)(s32)(s16)xn;
            e.v = base + (s32)(s8)ext + xn; cycles += 2;
            break; }
        case 4:
            e.kind = 3;
            if (sz == 4) e.v = fetch32(); else { e.v = fetch16(); if (sz == 1) e.v &= 0xFF; }
            break;
        default: fatal("bad EA mode 7 reg %d", reg);
        }
        break;
    }
    return e;
}

static u32 ea_rd(EA e, int sz)
{
    switch (e.kind) {
    case 0: return D[e.v] & MASK(sz);
    case 1: return A[e.v] & MASK(sz);
    case 2: return rd(e.v, sz);
    default: return e.v & MASK(sz);
    }
}
static void ea_wr(EA e, int sz, u32 val)
{
    switch (e.kind) {
    case 0: D[e.v] = (D[e.v] & ~MASK(sz)) | (val & MASK(sz)); break;
    case 1: A[e.v] = val; break;
    case 2: wr(e.v, sz, val); break;
    default: fatal("write to immediate");
    }
}

static u32 do_add(u32 s, u32 d, int sz, int x, int keepz)
{
    u64 r = (u64)(d & MASK(sz)) + (s & MASK(sz)) + x;
    u32 res = (u32)r & MASK(sz);
    int c = (r >> (sz * 8)) & 1;
    setf(FC | FX, c);
    setf(FV, ((s ^ res) & (d ^ res)) & MSB(sz));
    setf(FN, res & MSB(sz));
    if (keepz) { if (res) sr &= ~FZ; } else setf(FZ, res == 0);
    return res;
}
static u32 do_sub(u32 s, u32 d, int sz, int x, int keepz, int setx)
{
    u32 sm = s & MASK(sz), dm = d & MASK(sz);
    u32 res = (dm - sm - x) & MASK(sz);
    int c = ((u64)sm + x) > dm;
    setf(FC, c);
    if (setx) setf(FX, c);
    setf(FV, ((sm ^ dm) & (res ^ dm)) & MSB(sz));
    setf(FN, res & MSB(sz));
    if (keepz) { if (res) sr &= ~FZ; } else setf(FZ, res == 0);
    return res;
}
static void logic_flags(u32 res, int sz) { nz(res, sz); sr &= ~(FV | FC); }

static int cond_true(int c)
{
    int C = sr & FC, Z = sr & FZ, N = sr & FN, V = sr & FV;
    switch (c) {
    case 0: return 1; case 1: return 0;
    case 2: return !C && !Z; case 3: return C || Z;
    case 4: return !C; case 5: return C;
    case 6: return !Z; case 7: return Z != 0;
    case 8: return !V; case 9: return V != 0;
    case 10: return !N; case 11: return N != 0;
    case 12: return (N != 0) == (V != 0);
    case 13: return (N != 0) != (V != 0);
    case 14: return !Z && ((N != 0) == (V != 0));
    default: return Z || ((N != 0) != (V != 0));
    }
}

static void push32(u32 v) { A[7] -= 4; wr(A[7], 4, v); }
static u32 pop32(void) { u32 v = rd(A[7], 4); A[7] += 4; return v; }

static u32 shift_op(int type, int left, u32 val, int cnt, int sz)
{
    u32 m = MASK(sz), msb = MSB(sz);
    int i, c = 0, v = 0;
    val &= m;
    if (cnt == 0) {
        if (type == 2) setf(FC, sr & FX); else sr &= ~FC;
        sr &= ~FV; nz(val, sz);
        return val;
    }
    for (i = 0; i < cnt; i++) {
        switch (type) {
        case 0: /* AS */
            if (left) { c = (val & msb) != 0; val = (val << 1) & m; if (((val & msb) != 0) != c) v = 1; }
            else { c = val & 1; val = (val >> 1) | (val & msb); }
            setf(FX, c);
            break;
        case 1: /* LS */
            if (left) { c = (val & msb) != 0; val = (val << 1) & m; }
            else { c = val & 1; val >>= 1; }
            setf(FX, c);
            break;
        case 2: { /* ROX */
            int x = (sr & FX) != 0;
            if (left) { c = (val & msb) != 0; val = ((val << 1) | x) & m; }
            else { c = val & 1; val = (val >> 1) | (x ? msb : 0); }
            setf(FX, c);
            break; }
        default: /* RO */
            if (left) { c = (val & msb) != 0; val = ((val << 1) | c) & m; }
            else { c = val & 1; val = (val >> 1) | (c ? msb : 0); }
            break;
        }
    }
    setf(FC, c);
    setf(FV, type == 0 && v);
    nz(val, sz);
    return val;
}

static void take_interrupt(int level, int vec)
{
    u16 old = sr;
    set_sr((sr | 0x2000));
    sr = (sr & ~0x0700) | (level << 8);
    push32(pc);
    A[7] -= 2; wr(A[7], 2, old);
    pc = rd(vec * 4, 4);
    cycles += 44 - 12;
}

static void do_movem(int op)
{
    int dir = (op >> 10) & 1, sz = (op & 0x40) ? 4 : 2;
    int mode = (op >> 3) & 7, reg = op & 7;
    u32 mask = fetch16(), addr;
    int i;
    if (!dir) {                                    /* regs -> memory */
        if (mode == 4) {
            addr = A[reg];
            for (i = 0; i < 16; i++) if (mask & (1u << i)) {
                int r = 15 - i;
                u32 v = r < 8 ? D[r] : A[r - 8];
                addr -= sz;
                wr(addr, sz, v);
            }
            A[reg] = addr;
        } else {
            EA e = ea_decode(mode, reg, sz);
            addr = e.v;
            for (i = 0; i < 16; i++) if (mask & (1u << i)) {
                u32 v = i < 8 ? D[i] : A[i - 8];
                wr(addr, sz, v);
                addr += sz;
            }
        }
    } else {                                       /* memory -> regs */
        if (mode == 3) { addr = A[reg]; }
        else { EA e = ea_decode(mode, reg, sz); addr = e.v; }
        for (i = 0; i < 16; i++) if (mask & (1u << i)) {
            u32 v = rd(addr, sz);
            if (sz == 2) v = (u32)(s32)(s16)v;
            if (i < 8) D[i] = v; else A[i - 8] = v;
            addr += sz;
        }
        if (mode == 3) A[reg] = addr;
        cycles += 4;
    }
}

static void step(void)
{
    u32 op, s, d, res;
    int sz, mode, reg, dm, dr;
    EA e, e2;

    cur_pc = pc; pc_ring[pc_ring_i++ & 63] = pc;
    op = fetch16();
    instr_count++;
    mode = (op >> 3) & 7; reg = op & 7;

    switch (op >> 12) {
    case 0x0: {
        if ((op & 0x0138) == 0x0108) fatal("MOVEP unsupported");
        if (op & 0x0100) {                       /* dynamic bit ops */
            u32 bn = D[(op >> 9) & 7];
            int t = (op >> 6) & 3;
            if (mode == 0) {
                u32 bit = 1u << (bn & 31);
                int z = !(D[reg] & bit);
                setf(FZ, z);
                if (t == 1) D[reg] ^= bit; else if (t == 2) D[reg] &= ~bit; else if (t == 3) D[reg] |= bit;
                cycles += (t == 0) ? 2 : 4;
            } else {
                e = ea_decode(mode, reg, 1);
                u32 bit = 1u << (bn & 7), v = ea_rd(e, 1);
                setf(FZ, !(v & bit));
                if (t == 1) ea_wr(e, 1, v ^ bit); else if (t == 2) ea_wr(e, 1, v & ~bit); else if (t == 3) ea_wr(e, 1, v | bit);
            }
            break;
        }
        switch ((op >> 9) & 7) {
        case 4: {                                /* static bit ops */
            u32 bn = fetch16();
            int t = (op >> 6) & 3;
            if (mode == 0) {
                u32 bit = 1u << (bn & 31);
                setf(FZ, !(D[reg] & bit));
                if (t == 1) D[reg] ^= bit; else if (t == 2) D[reg] &= ~bit; else if (t == 3) D[reg] |= bit;
                cycles += (t == 0) ? 2 : 4;
            } else {
                e = ea_decode(mode, reg, 1);
                u32 bit = 1u << (bn & 7), v = ea_rd(e, 1);
                setf(FZ, !(v & bit));
                if (t == 1) ea_wr(e, 1, v ^ bit); else if (t == 2) ea_wr(e, 1, v & ~bit); else if (t == 3) ea_wr(e, 1, v | bit);
            }
            break; }
        default: {
            int t = (op >> 9) & 7;               /* 0 ORI 1 ANDI 2 SUBI 3 ADDI 5 EORI 6 CMPI */
            sz = 1 << ((op >> 6) & 3);
            if (((op >> 6) & 3) == 3) fatal("bad immediate op %04X", op);
            if (mode == 7 && reg == 4) {         /* to CCR / SR */
                u32 imm = fetch16();
                if (sz == 1) { u16 c = sr & 0x1F; if (t == 0) c |= imm; else if (t == 1) c &= imm; else c ^= imm; sr = (sr & ~0x1F) | (c & 0x1F); }
                else { u16 c = sr; if (t == 0) c |= imm; else if (t == 1) c &= imm; else c ^= imm; set_sr(c); }
                cycles += 8;
                break;
            }
            s = sz == 4 ? fetch32() : fetch16();
            if (sz == 1) s &= 0xFF;
            e = ea_decode(mode, reg, sz);
            d = ea_rd(e, sz);
            switch (t) {
            case 0: res = d | s; logic_flags(res, sz); ea_wr(e, sz, res); break;
            case 1: res = d & s; logic_flags(res, sz); ea_wr(e, sz, res); break;
            case 2: res = do_sub(s, d, sz, 0, 0, 1); ea_wr(e, sz, res); break;
            case 3: res = do_add(s, d, sz, 0, 0); ea_wr(e, sz, res); break;
            case 5: res = d ^ s; logic_flags(res, sz); ea_wr(e, sz, res); break;
            case 6: do_sub(s, d, sz, 0, 0, 0); break;
            default: fatal("bad immediate op %04X", op);
            }
            if (e.kind == 0 && sz == 4) cycles += 4;
            break; }
        }
        break; }

    case 0x1: case 0x2: case 0x3: {
        sz = (op >> 12) == 1 ? 1 : (op >> 12) == 3 ? 2 : 4;
        dm = (op >> 6) & 7; dr = (op >> 9) & 7;
        e = ea_decode(mode, reg, sz);
        s = ea_rd(e, sz);
        if (dm == 1) { A[dr] = sext(s, sz); break; }   /* MOVEA */
        e2 = ea_decode(dm, dr, sz);
        ea_wr(e2, sz, s);
        logic_flags(s, sz);
        break; }

    case 0x4: {
        if (op == 0x4E71) break;
        if (op == 0x4E75) { pc = pop32(); cycles += 4; break; }
        if (op == 0x4E73) {
            u16 nsr = rd(A[7], 2); A[7] += 2;
            pc = pop32();
            set_sr(nsr); cycles += 4;
            break;
        }
        if (op == 0x4E77) { u16 c = rd(A[7], 2); A[7] += 2; sr = (sr & ~0x1F) | (c & 0x1F); pc = pop32(); break; }
        if (op == 0x4E72) { fetch16(); halted = 1; break; }
        if (op == 0x4E70) break;
        if ((op & 0xFFF0) == 0x4E40) fatal("TRAP #%d", op & 15);
        if ((op & 0xFFF8) == 0x4E50) {           /* LINK */
            s = (u32)(s32)(s16)fetch16();
            push32(A[reg]); A[reg] = A[7]; A[7] += s;
            break;
        }
        if ((op & 0xFFF8) == 0x4E58) { A[7] = A[reg]; A[reg] = pop32(); break; }
        if ((op & 0xFFF0) == 0x4E60) {           /* MOVE USP */
            if (!(sr & 0x2000)) fatal("privileged");
            if (op & 8) A[reg] = other_sp; else other_sp = A[reg];
            break;
        }
        if ((op & 0xFFC0) == 0x4E80) { e = ea_decode(mode, reg, 4); push32(pc); pc = e.v; break; }   /* JSR */
        if ((op & 0xFFC0) == 0x4EC0) { e = ea_decode(mode, reg, 4); pc = e.v; break; }              /* JMP */
        if ((op & 0xF1C0) == 0x41C0) { e = ea_decode(mode, reg, 4); A[(op >> 9) & 7] = e.v; break; } /* LEA */
        if ((op & 0xF1C0) == 0x4180) fatal("CHK unsupported");
        if ((op & 0xFFC0) == 0x4840 && mode != 0) { e = ea_decode(mode, reg, 4); push32(e.v); break; }  /* PEA */
        if ((op & 0xFFF8) == 0x4840) { D[reg] = (D[reg] << 16) | (D[reg] >> 16); logic_flags(D[reg], 4); break; }
        if ((op & 0xFFB8) == 0x4880 && mode == 0) {          /* EXT */
            if (op & 0x40) { D[reg] = (u32)(s32)(s16)D[reg]; logic_flags(D[reg], 4); }
            else { D[reg] = (D[reg] & 0xFFFF0000u) | ((u32)(s32)(s8)D[reg] & 0xFFFF); logic_flags(D[reg], 2); }
            break;
        }
        if ((op & 0xFB80) == 0x4880) { do_movem(op); break; }
        if ((op & 0xFFC0) == 0x40C0) { e = ea_decode(mode, reg, 2); ea_wr(e, 2, sr); break; }       /* MOVE from SR */
        if ((op & 0xFFC0) == 0x44C0) { e = ea_decode(mode, reg, 2); sr = (sr & ~0x1F) | (ea_rd(e, 2) & 0x1F); break; }
        if ((op & 0xFFC0) == 0x46C0) { if (!(sr & 0x2000)) fatal("privileged"); e = ea_decode(mode, reg, 2); set_sr(ea_rd(e, 2)); break; }
        if ((op & 0xFFC0) == 0x4AC0) { e = ea_decode(mode, reg, 1); d = ea_rd(e, 1); nz(d, 1); sr &= ~(FV | FC); ea_wr(e, 1, d | 0x80); break; }
        {
            int t = (op >> 8) & 0xF;             /* 0 NEGX 2 CLR 4 NEG 6 NOT A TST */
            sz = 1 << ((op >> 6) & 3);
            if (((op >> 6) & 3) == 3) fatal("unsupported 4xxx op %04X", op);
            if (mode == 1) fatal("illegal on 68000: op %04X with An operand", op);
            e = ea_decode(mode, reg, sz);
            switch (t) {
            case 0x0: d = ea_rd(e, sz); res = do_sub(d, 0, sz, (sr & FX) ? 1 : 0, 1, 1); ea_wr(e, sz, res); break;
            case 0x2: if (e.kind == 2) rd(e.v, sz); ea_wr(e, sz, 0); sr = (sr & ~(FN | FV | FC)) | FZ; break;
            case 0x4: d = ea_rd(e, sz); res = do_sub(d, 0, sz, 0, 0, 1); ea_wr(e, sz, res); break;
            case 0x6: d = ea_rd(e, sz); res = ~d & MASK(sz); logic_flags(res, sz); ea_wr(e, sz, res); break;
            case 0xA: d = ea_rd(e, sz); logic_flags(d, sz); break;
            default: fatal("unsupported 4xxx op %04X", op);
            }
            if (e.kind == 0 && sz == 4 && t != 0xA) cycles += 2;
        }
        break; }

    case 0x5: {
        if (((op >> 6) & 3) == 3) {
            int c = (op >> 8) & 0xF;
            if (mode == 1) {                     /* DBcc */
                u32 base = pc;
                s32 disp = (s16)fetch16();
                if (!cond_true(c)) {
                    u16 cnt = (u16)D[reg] - 1;
                    D[reg] = (D[reg] & 0xFFFF0000u) | cnt;
                    if (cnt != 0xFFFF) { pc = base + disp; cycles += 2; }
                    else cycles += 6;
                } else cycles += 4;
            } else {                             /* Scc */
                e = ea_decode(mode, reg, 1);
                ea_wr(e, 1, cond_true(c) ? 0xFF : 0);
                if (e.kind == 0) cycles += cond_true(c) ? 2 : 0;
            }
            break;
        }
        sz = 1 << ((op >> 6) & 3);
        s = (op >> 9) & 7; if (!s) s = 8;
        e = ea_decode(mode, reg, sz);
        if (e.kind == 1) {                       /* An: no flags, long */
            if (op & 0x100) A[e.v] -= s; else A[e.v] += s;
            cycles += 4;
            break;
        }
        d = ea_rd(e, sz);
        res = (op & 0x100) ? do_sub(s, d, sz, 0, 0, 1) : do_add(s, d, sz, 0, 0);
        ea_wr(e, sz, res);
        if (e.kind == 0 && sz == 4) cycles += 4;
        break; }

    case 0x6: {
        int c = (op >> 8) & 0xF;
        u32 base = pc;
        s32 disp = (s8)(op & 0xFF);
        if ((op & 0xFF) == 0) disp = (s16)fetch16();
        else if ((op & 0xFF) == 0xFF) fatal("68020 long branch");
        if (c == 1) { push32(pc); pc = base + disp; cycles += 6; break; }          /* BSR */
        if (cond_true(c)) { pc = base + disp; cycles += 6; }
        else cycles += ((op & 0xFF) == 0) ? 4 : 4;
        break; }

    case 0x7:
        D[(op >> 9) & 7] = (u32)(s32)(s8)(op & 0xFF);
        logic_flags(D[(op >> 9) & 7], 4);
        break;

    case 0x8: {
        dr = (op >> 9) & 7;
        if ((op & 0x1C0) == 0x0C0) {             /* DIVU */
            u32 dd = D[dr], dv;
            e = ea_decode(mode, reg, 2); dv = ea_rd(e, 2);
            if (!dv) fatal("division by zero");
            if (dd / dv > 0xFFFF) { sr |= FV; sr &= ~FC; cycles += 10; }
            else { D[dr] = ((dd % dv) << 16) | (dd / dv); logic_flags(dd / dv, 2); cycles += 136; }
            break;
        }
        if ((op & 0x1C0) == 0x1C0) {             /* DIVS */
            s32 dd = (s32)D[dr], dv;
            e = ea_decode(mode, reg, 2); dv = (s16)ea_rd(e, 2);
            if (!dv) fatal("division by zero");
            s32 q = dd / dv, r = dd % dv;
            if (q > 32767 || q < -32768) { sr |= FV; sr &= ~FC; cycles += 10; }
            else { D[dr] = ((u32)(r & 0xFFFF) << 16) | ((u32)q & 0xFFFF); logic_flags((u32)q, 2); cycles += 154; }
            break;
        }
        if ((op & 0x1F0) == 0x100) fatal("SBCD unsupported");
        sz = 1 << ((op >> 6) & 3);
        e = ea_decode(mode, reg, sz);
        if (op & 0x100) { d = ea_rd(e, sz); res = d | D[dr]; logic_flags(res, sz); ea_wr(e, sz, res); }
        else { res = (D[dr] | ea_rd(e, sz)) & MASK(sz); logic_flags(res, sz); D[dr] = (D[dr] & ~MASK(sz)) | res; if (sz == 4) cycles += 2; }
        break; }

    case 0x9: case 0xD: {
        int add = (op >> 12) == 0xD;
        dr = (op >> 9) & 7;
        int opm = (op >> 6) & 7;
        if (opm == 3 || opm == 7) {              /* ADDA / SUBA */
            sz = opm == 3 ? 2 : 4;
            e = ea_decode(mode, reg, sz);
            s = sext(ea_rd(e, sz), sz);
            if (add) A[dr] += s; else A[dr] -= s;
            cycles += 4;
            break;
        }
        sz = 1 << (opm & 3);
        if (opm >= 4 && (mode == 0 || mode == 1)) {      /* ADDX / SUBX */
            int x = (sr & FX) ? 1 : 0;
            if (mode == 0) {
                d = D[dr]; s = D[reg];
                res = add ? do_add(s, d, sz, x, 1) : do_sub(s, d, sz, x, 1, 1);
                D[dr] = (D[dr] & ~MASK(sz)) | res;
            } else {
                A[reg] -= sz; A[dr] -= sz;
                s = rd(A[reg], sz); d = rd(A[dr], sz);
                res = add ? do_add(s, d, sz, x, 1) : do_sub(s, d, sz, x, 1, 1);
                wr(A[dr], sz, res);
            }
            break;
        }
        e = ea_decode(mode, reg, sz);
        if (opm < 4) {
            s = ea_rd(e, sz); d = D[dr];
            res = add ? do_add(s, d, sz, 0, 0) : do_sub(s, d, sz, 0, 0, 1);
            D[dr] = (D[dr] & ~MASK(sz)) | res;
            if (sz == 4) cycles += 2;
        } else {
            d = ea_rd(e, sz); s = D[dr];
            res = add ? do_add(s, d, sz, 0, 0) : do_sub(s, d, sz, 0, 0, 1);
            ea_wr(e, sz, res);
        }
        break; }

    case 0xB: {
        dr = (op >> 9) & 7;
        int opm = (op >> 6) & 7;
        if (opm == 3 || opm == 7) {              /* CMPA */
            sz = opm == 3 ? 2 : 4;
            e = ea_decode(mode, reg, sz);
            s = sext(ea_rd(e, sz), sz);
            do_sub(s, A[dr], 4, 0, 0, 0);
            cycles += 2;
            break;
        }
        sz = 1 << (opm & 3);
        if (opm < 4) {                           /* CMP */
            e = ea_decode(mode, reg, sz);
            s = ea_rd(e, sz);
            do_sub(s, D[dr], sz, 0, 0, 0);
            if (sz == 4) cycles += 2;
        } else if (mode == 1) {                  /* CMPM */
            s = rd(A[reg], sz); A[reg] += sz;
            d = rd(A[dr], sz); A[dr] += sz;
            do_sub(s, d, sz, 0, 0, 0);
        } else {                                 /* EOR */
            e = ea_decode(mode, reg, sz);
            d = ea_rd(e, sz); res = d ^ D[dr];
            logic_flags(res, sz); ea_wr(e, sz, res);
            if (e.kind == 0 && sz == 4) cycles += 4;
        }
        break; }

    case 0xC: {
        dr = (op >> 9) & 7;
        int opm = (op >> 6) & 7;
        if (opm == 3) {                          /* MULU */
            e = ea_decode(mode, reg, 2);
            s = ea_rd(e, 2);
            res = (D[dr] & 0xFFFF) * s;
            D[dr] = res; logic_flags(res, 4);
            { int n = 0; u32 t = s; while (t) { n += t & 1; t >>= 1; } cycles += 34 + 2 * n; }
            break;
        }
        if (opm == 7) {                          /* MULS */
            e = ea_decode(mode, reg, 2);
            s = ea_rd(e, 2);
            res = (u32)((s32)(s16)D[dr] * (s32)(s16)s);
            D[dr] = res; logic_flags(res, 4);
            { int n = 0; u32 t = (s << 1) ^ s; t &= 0x1FFFF; while (t) { n += t & 1; t >>= 1; } cycles += 34 + 2 * n; }
            break;
        }
        if ((op & 0x1F8) == 0x140) { u32 t = D[dr]; D[dr] = D[reg]; D[reg] = t; cycles += 2; break; }
        if ((op & 0x1F8) == 0x148) { u32 t = A[dr]; A[dr] = A[reg]; A[reg] = t; cycles += 2; break; }
        if ((op & 0x1F8) == 0x188) { u32 t = D[dr]; D[dr] = A[reg]; A[reg] = t; cycles += 2; break; }
        if ((op & 0x1F0) == 0x100) fatal("ABCD unsupported");
        sz = 1 << (opm & 3);
        e = ea_decode(mode, reg, sz);
        if (opm >= 4) { d = ea_rd(e, sz); res = d & D[dr]; logic_flags(res, sz); ea_wr(e, sz, res); }
        else { res = (D[dr] & ea_rd(e, sz)) & MASK(sz); logic_flags(res, sz); D[dr] = (D[dr] & ~MASK(sz)) | res; if (sz == 4) cycles += 2; }
        break; }

    case 0xE: {
        if (((op >> 6) & 3) == 3) {              /* memory shift, word, count 1 */
            e = ea_decode(mode, reg, 2);
            d = ea_rd(e, 2);
            res = shift_op((op >> 9) & 3, (op >> 8) & 1, d, 1, 2);
            ea_wr(e, 2, res);
            break;
        }
        sz = 1 << ((op >> 6) & 3);
        {
            int type = (op >> 3) & 3, cnt;
            dr = (op >> 9) & 7;
            if (op & 0x20) cnt = D[dr] & 63; else { cnt = dr; if (!cnt) cnt = 8; }
            d = D[reg];
            res = shift_op(type, (op >> 8) & 1, d, cnt, sz);
            D[reg] = (D[reg] & ~MASK(sz)) | res;
            cycles += 2 * cnt + (sz == 4 ? 4 : 2) - 4 + 4;
            cycles -= 4;
        }
        break; }

    default:
        fatal("illegal instruction %04X", op);
    }
}

/* ---------------------------------------------------------------- main */
typedef struct { int frame; u16 state; } InEv;
static InEv inev[4096]; static int n_inev;
typedef struct { int frame; char path[256]; } Shot;
static Shot shots[256]; static int n_shots;

static u16 parse_buttons(const char *s)
{
    u16 v = 0;
    for (; *s; s++) switch (*s) {
        case 'U': v |= PAD_U; break; case 'D': v |= PAD_D; break;
        case 'L': v |= PAD_L; break; case 'R': v |= PAD_R; break;
        case 'A': v |= PAD_A; break; case 'B': v |= PAD_B; break;
        case 'C': v |= PAD_C; break; case 'S': v |= PAD_S; break;
        default: break;
    }
    return v;
}

int main(int argc, char **argv)
{
    { const char *rf = getenv("MD_RAMFILL"); if (rf) { unsigned v = (unsigned)strtoul(rf, 0, 0); for (unsigned k = 0; k < sizeof ram; k++) ram[k] = (u8)((v + (v & 0x100 ? k * 7 : 0))); } }
    int i, max_frames = 600, frame = 0;
    u64 trace = 0;
    const char *romfile = 0;
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-f") && i + 1 < argc) max_frames = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-q")) quiet = 1;
        else if (!strcmp(argv[i], "-pal")) pal_mode = 1;
        else if (!strcmp(argv[i], "-t") && i + 1 < argc) trace = strtoull(argv[++i], 0, 10);
        else if (!strcmp(argv[i], "-i") && i + 1 < argc) {
            FILE *f = fopen(argv[++i], "r"); char line_[256], b[64]; int fr;
            if (!f) { perror("input"); return 1; }
            while (fgets(line_, sizeof line_, f)) {
                if (line_[0] == '#') continue;
                if (sscanf(line_, "%d %63s", &fr, b) == 2) { inev[n_inev].frame = fr; inev[n_inev].state = parse_buttons(b); n_inev++; }
            }
            fclose(f);
        } else if (!strcmp(argv[i], "-s") && i + 1 < argc) {
            char *c = strchr(argv[++i], ':');
            if (c) { *c = 0; shots[n_shots].frame = atoi(argv[i]); strncpy(shots[n_shots].path, c + 1, 255); n_shots++; }
        } else romfile = argv[i];
    }
    if (!romfile) { fprintf(stderr, "usage: md68k rom.bin [-f frames] [-i input] [-s frame:out.ppm] [-t n] [-q] [-pal]\n"); return 1; }
    {
        FILE *f = fopen(romfile, "rb");
        if (!f) { perror(romfile); return 1; }
        rom_len = (u32)fread(rom, 1, sizeof rom, f);
        fclose(f);
    }
    A[7] = (rom[0] << 24) | (rom[1] << 16) | (rom[2] << 8) | rom[3];
    pc = (rom[4] << 24) | (rom[5] << 16) | (rom[6] << 8) | rom[7];
    sr = 0x2700;
    other_sp = 0;
    u64 line_end = 488;
    int lines = pal_mode ? 313 : 262, vb_line = 224;
    int ev = 0;
    u64 start_cycles = 0; (void)start_cycles;
    while (frame < max_frames && !halted) {
        while (cycles < line_end && !halted) {
            if (vint_pending && ((sr >> 8) & 7) < 6) { vint_pending = 0; take_interrupt(6, 30); }
            if (trace && instr_count < trace) {
                fprintf(stderr, "%06X: %04X  D0=%08X D1=%08X A0=%08X A7=%08X SR=%04X\n",
                        pc, (pc < 0x400000) ? (rom[pc] << 8 | rom[pc + 1]) : 0, D[0], D[1], A[0], A[7], sr);
            }
            step();
        }
        line_end += 488;
        line++;
        if (line == vb_line) {
            vblank = 1; vint_flag = 1;
            if (vreg[1] & 0x20) vint_pending = 1;
        }
        if (line >= lines) {
            line = 0; vblank = 0; vint_flag = 0; frame++;
            while (ev < n_inev && inev[ev].frame <= frame) pad_state = inev[ev++].state;
            for (i = 0; i < n_shots; i++) if (shots[i].frame == frame) { render_frame(); save_ppm(shots[i].path); }
        }
    }
    if (getenv("MD_DUMP")) dump_regs();
    if (!quiet) fprintf(stderr, "stopped after %d frames, %llu instructions, %llu cycles (%.2f s of 68000 time)\n",
                        frame, (unsigned long long)instr_count, (unsigned long long)cycles, cycles / 7670454.0);
    { const char *vd = getenv("MD_VRAMDUMP"); if (vd) { FILE *f = fopen(vd, "wb"); if (f) { fwrite(vram, 1, sizeof vram, f); fclose(f); } } }
    return 0;
}
