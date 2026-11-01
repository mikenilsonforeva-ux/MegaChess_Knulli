/* Knulli / Allwinner A133P (Trimui Smart Pro) platform layer: raw Linux AArch64 syscalls, no libc.
   Display: /dev/fb0 at the panel's native size (1280x720). A portrait panel (720x1280) is rotated,
            any other size is letter-boxed with nearest-neighbour scaling.
   Input:   all /dev/input/event* devices (keys and D-pad hat axes).
   Audio:   raw ALSA PCM ioctls (optional - silently disabled when the card is busy).
   Diagnostics are written to megachess.log next to the binary. */
#include "plat.h"

typedef unsigned int u32;
typedef unsigned long u64;

static inline long sys6(long n, long a, long b, long c, long d, long e, long f)
{
    register long x8 __asm__("x8") = n;
    register long x0 __asm__("x0") = a, x1 __asm__("x1") = b, x2 __asm__("x2") = c;
    register long x3 __asm__("x3") = d, x4 __asm__("x4") = e, x5 __asm__("x5") = f;
    __asm__ volatile("svc 0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5) : "memory");
    return x0;
}
#define sys3(n, a, b, c) sys6(n, (long)(a), (long)(b), (long)(c), 0, 0, 0)

/* AArch64 uses the generic syscall table */
#define SYS_ioctl 29
#define SYS_openat 56
#define SYS_close 57
#define SYS_read 63
#define SYS_write 64
#define SYS_nanosleep 101
#define SYS_clock_gettime 113
#define SYS_exit_group 94
#define SYS_mmap 222
#define SYS_rt_sigaction 134
#define AT_FDCWD (-100)

#define O_RDONLY 0
#define O_WRONLY 1
#define O_RDWR 2
#define O_CREAT 0100
#define O_TRUNC 01000
#define O_APPEND 02000
#define O_NONBLOCK 04000

static int fb_fd = -1;
static u32 *fb_mem;
static u32 fb_xres, fb_yres, fb_vyres, fb_bpp, fb_stride, fb_len;
static u32 ro, rl, go, gl, bo, bl, amask;
static u32 page, fb_yoff0;
static int rot;          /* 0 none, 1 = portrait panel rotated clockwise, 2 = counter-clockwise */
static int can_pan;
static int dw, dh, dx0, dy0;

static int in_fd[12], in_n;
static int hat[2];

/* fb_var_screeninfo: only the leading fields are used (the kernel struct is 160 bytes; ours is larger) */
struct fbvar {
    u32 xres, yres, xres_virtual, yres_virtual, xoffset, yoffset, bits_per_pixel, grayscale;
    u32 red_o, red_l, red_m, green_o, green_l, green_m, blue_o, blue_l, blue_m, tr_o, tr_l, tr_m;
    u32 rest[28];
};

uint32_t plat_ms(void)
{
    long ts[2];
    sys3(SYS_clock_gettime, 1, ts, 0);
    return (uint32_t)ts[0] * 1000u + (uint32_t)ts[1] / 1000000u;
}

void plat_sleep(int ms)
{
    long ts[2];
    app_audio_pump();
    ts[0] = ms / 1000; ts[1] = (long)(ms % 1000) * 1000000;
    sys3(SYS_nanosleep, ts, 0, 0);
}

void plat_exit(int code) { sys3(SYS_exit_group, code, 0, 0); for (;;) { } }

static void log_num(const char *label, int v);
static int open_path(const char *p, int fl, int mode) { return (int)sys6(SYS_openat, AT_FDCWD, (long)p, fl, mode, 0, 0); }

int plat_init(void)
{
    struct fbvar v;
    u32 fix[40];                                  /* kernel fb_fix_screeninfo is 80 bytes on AArch64 */
    int rc = 0, i;
    int lfd = open_path("megachess.log", O_WRONLY | O_CREAT | O_TRUNC, 0644);
    char path[20] = "/dev/input/event0";

    if (lfd >= 0) sys3(SYS_close, lfd, 0, 0);
    plat_log("MegaChess Knulli/A133P (aarch64) log\n");
    fb_fd = open_path("/dev/fb0", O_RDWR, 0);
    if (fb_fd < 0) fb_fd = open_path("/dev/graphics/fb0", O_RDWR, 0);
    if (fb_fd < 0) log_num("fb: cannot open /dev/fb0, err ", fb_fd);
    for (i = 0; i < 40; i++) fix[i] = 0;
    if (fb_fd >= 0 && sys3(SYS_ioctl, fb_fd, 0x4600, &v) == 0 && sys3(SYS_ioctl, fb_fd, 0x4602, fix) == 0) {
        fb_xres = v.xres; fb_yres = v.yres; fb_vyres = v.yres_virtual; fb_bpp = v.bits_per_pixel;
        fb_stride = fix[12];                      /* line_length (byte offset 48) */
        fb_len = fix[6];                          /* smem_len (byte offset 24) */
        if (fb_stride == 0) fb_stride = fb_xres * (fb_bpp / 8);
        if (fb_vyres < fb_yres) fb_vyres = fb_yres;
        ro = v.red_o; rl = v.red_l; go = v.green_o; gl = v.green_l; bo = v.blue_o; bl = v.blue_l;
        amask = 0;
        if (fb_bpp == 32 && v.tr_l == 8) amask = 0xFFu << v.tr_o;     /* ARGB: keep the pixels opaque */
        if (fb_bpp == 16 && rl + gl + bl == 0) { ro = 11; rl = 5; go = 5; gl = 6; bo = 0; bl = 5; }
        if (fb_bpp == 32 && rl + gl + bl == 0) { ro = 16; rl = 8; go = 8; gl = 8; bo = 0; bl = 8; }
        log_num("fb: xres ", (int)fb_xres); log_num("fb: yres ", (int)fb_yres); log_num("fb: yres_virtual ", (int)fb_vyres);
        log_num("fb: bpp ", (int)fb_bpp); log_num("fb: stride ", (int)fb_stride); log_num("fb: yoffset ", (int)v.yoffset);
        log_num("fb: red offset ", (int)ro); log_num("fb: green offset ", (int)go); log_num("fb: blue offset ", (int)bo);
        log_num("fb: transp offset ", (int)v.tr_o); log_num("fb: transp length ", (int)v.tr_l);
        if ((fb_bpp == 16 || fb_bpp == 32) && fb_xres && fb_yres) {
            long map = sys6(SYS_mmap, 0, (long)(fb_stride * fb_vyres), 3, 1, fb_fd, 0);
            if (map < 0 && map > -4096) {
                log_num("fb: mmap failed, err ", (int)map);
            } else {
                fb_mem = (u32 *)map;
                can_pan = fb_vyres >= 2 * fb_yres;
                fb_yoff0 = v.yoffset;
                if (can_pan) page = fb_yres ? v.yoffset / fb_yres : 0;
                if (fb_xres == SCR_H && fb_yres == SCR_W) {      /* portrait panel: rotate (create a file "rot_ccw" to flip the direction) */
                    rot = open_path("rot_ccw", O_RDONLY, 0) >= 0 ? 2 : 1;
                    log_num("fb: portrait panel, rotation mode ", rot);
                }
                /* letterbox scaling to the physical resolution (a no-op at exactly SCR_W x SCR_H) */
                dw = (int)fb_xres; dh = dw * SCR_H / SCR_W;
                if (dh > (int)fb_yres) { dh = (int)fb_yres; dw = dh * SCR_W / SCR_H; }
                dx0 = ((int)fb_xres - dw) / 2; dy0 = ((int)fb_yres - dh) / 2;
                rc |= 1;
            }
        }
    }
    for (i = 0; i < 10; i++) {
        int fd;
        path[16] = (char)('0' + i);
        fd = open_path(path, O_RDONLY | O_NONBLOCK, 0);
        if (fd >= 0 && in_n < 12) in_fd[in_n++] = fd;
    }
    log_num("input devices: ", in_n);
    if (in_n) rc |= 2;
    return rc;
}

static inline u32 pack(u32 c)
{
    u32 r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255;
    return ((r >> (8 - rl)) << ro) | ((g >> (8 - gl)) << go) | ((b >> (8 - bl)) << bo);
}

void plat_flip(void)
{
    u32 y, x, base = 0;
    unsigned char *mem = (unsigned char *)fb_mem;
    if (!mem) return;
    if (can_pan) base = (page ^ 1) * fb_yres * fb_stride; else base = fb_yoff0 * fb_stride;
    if (rot) {
        for (y = 0; y < SCR_H; y++) {
            const uint32_t *src = &fbuf[y * SCR_W];
            for (x = 0; x < SCR_W; x++) {
                u32 dx = rot == 1 ? (SCR_H - 1 - y) : y, dy = rot == 1 ? x : (SCR_W - 1 - x);
                if (fb_bpp == 32) *(u32 *)(mem + base + dy * fb_stride + dx * 4) = pack(src[x]) | amask;
                else *(unsigned short *)(mem + base + dy * fb_stride + dx * 2) = (unsigned short)pack(src[x]);
            }
        }
        goto pan;
    }
    for (y = 0; y < fb_yres; y++) {
        unsigned char *row = mem + base + y * fb_stride;
        int sy = (int)y - dy0;
        if (sy < 0 || sy >= dh) {
            if (fb_bpp == 32) { u32 *p = (u32 *)row; for (x = 0; x < fb_xres; x++) p[x] = amask; }
            else { unsigned short *p = (unsigned short *)row; for (x = 0; x < fb_xres; x++) p[x] = 0; }
            continue;
        }
        sy = sy * SCR_H / dh;
        {
            const uint32_t *src = &fbuf[sy * SCR_W];
            if (dw == SCR_W) {
                if (fb_bpp == 32 && ro == 16 && go == 8 && bo == 0) { u32 *p = (u32 *)row + dx0; for (x = 0; x < (u32)dw; x++) p[x] = src[x] | amask; }
                else if (fb_bpp == 32) { u32 *p = (u32 *)row + dx0; for (x = 0; x < (u32)dw; x++) p[x] = pack(src[x]) | amask; }
                else { unsigned short *p = (unsigned short *)row + dx0; for (x = 0; x < (u32)dw; x++) p[x] = (unsigned short)pack(src[x]); }
            } else {
                if (fb_bpp == 32) { u32 *p = (u32 *)row; for (x = 0; x < (u32)dw; x++) p[dx0 + x] = pack(src[x * SCR_W / dw]) | amask; }
                else { unsigned short *p = (unsigned short *)row; for (x = 0; x < (u32)dw; x++) p[dx0 + x] = (unsigned short)pack(src[x * SCR_W / dw]); }
            }
        }
    }
pan:
    if (can_pan) {
        struct fbvar v;
        page ^= 1;
        if (sys3(SYS_ioctl, fb_fd, 0x4600, &v) == 0) {
            v.yoffset = page * fb_yres; v.xoffset = 0;
            if (sys3(SYS_ioctl, fb_fd, 0x4606, &v) != 0) can_pan = 0;
        }
    }
}

/* evdev: struct input_event on 64-bit = timeval(16) + type(2) + code(2) + value(4) = 24 bytes */
#define EVSZ 24
static unsigned char evbuf[EVSZ * 32];
static int ev_pos, ev_len, ev_dev;
static int pend_code[4], pend_down[4], pend_n;

static void push(int code, int down) { if (pend_n < 4) { pend_code[pend_n] = code; pend_down[pend_n] = down; pend_n++; } }

int plat_key_event(int *code, int *down)
{
    int tries;
    app_audio_pump();
    for (tries = 0; tries < 20; tries++) {
        if (pend_n) {
            int i;
            *code = pend_code[0]; *down = pend_down[0];
            for (i = 1; i < pend_n; i++) { pend_code[i - 1] = pend_code[i]; pend_down[i - 1] = pend_down[i]; }
            pend_n--;
            return 1;
        }
        if (ev_pos + EVSZ <= ev_len) {
            unsigned char *e = evbuf + ev_pos;
            int type = e[16] | (e[17] << 8), c = e[18] | (e[19] << 8), val = (int)(e[20] | (e[21] << 8) | (e[22] << 16) | ((u32)e[23] << 24));
            ev_pos += EVSZ;
            if (type == 1 && val != 2) { *code = c; *down = val != 0; return 1; }
            if (type == 3 && (c == 16 || c == 17)) {         /* ABS_HAT0X / ABS_HAT0Y */
                int ax = c - 16, nv = val < 0 ? -1 : val > 0 ? 1 : 0;
                if (nv != hat[ax]) {
                    if (hat[ax]) push(0x1000 + ax * 2 + (hat[ax] > 0), 0);
                    if (nv) push(0x1000 + ax * 2 + (nv > 0), 1);
                    hat[ax] = nv;
                }
            }
            continue;
        }
        /* refill: poll the next device */
        ev_pos = ev_len = 0;
        {
            int n;
            for (n = 0; n < in_n; n++) {
                long r = sys3(SYS_read, in_fd[ev_dev], evbuf, sizeof evbuf);
                ev_dev = (ev_dev + 1) % in_n;
                if (r >= EVSZ) { ev_len = (int)(r - (r % EVSZ)); break; }
            }
            if (!ev_len) return 0;
        }
    }
    return 0;
}

/* ---- diagnostics: megachess.log ---- */
void plat_log(const char *m)
{
    int fd = open_path("megachess.log", O_WRONLY | O_CREAT | O_APPEND, 0644), n = 0;
    if (fd < 0) return;
    while (m[n]) n++;
    sys3(SYS_write, fd, m, n);
    sys3(SYS_close, fd, 0, 0);
}
static void log_num(const char *label, int v)
{
    char b[48]; int n = 0, k = 0; char t[12]; unsigned u = v < 0 ? 0u - (unsigned)v : (unsigned)v;
    while (label[n] && n < 30) { b[n] = label[n]; n++; }
    if (v < 0) b[n++] = '-';
    if (!u) t[k++] = '0';
    while (u) { t[k++] = (char)('0' + u % 10); u /= 10; }
    while (k) b[n++] = t[--k];
    b[n++] = '\n'; b[n] = 0;
    plat_log(b);
}

/* ---- audio: ALSA PCM (raw ioctls, 64-bit struct layouts) with an OSS /dev/dsp fallback ---- */
typedef struct { u32 min, max, flags; } SndIv;                        /* flags: 1 openmin, 2 openmax, 4 integer, 8 empty */
typedef struct {
    u32 flags, masks[3][8], mres[5][8];
    SndIv iv[12], ires[9];
    u32 rmask, cmask, info, msbits, rate_num, rate_den;
    u64 fifo;
    unsigned char reserved[64];
    unsigned char guard[64];                  /* head-room: never let a layout mistake overwrite the stack */
} HwParams;
typedef char hwp_size_check[(__builtin_offsetof(HwParams, guard) == 608) ? 1 : -1];
typedef struct { long result; void *buf; u64 frames; } Xferi;

#define SNDRV_HW_REFINE 0xC2604110u
#define SNDRV_HW_PARAMS 0xC2604111u
#define SNDRV_SW_PARAMS 0xC0884113u
#define SNDRV_PREPARE   0x00004140u
#define SNDRV_WRITEI    0x40184150u

static int au_fd = -1, au_kind;            /* 1 = ALSA, 2 = OSS, 3 = FIFO feeding aplay (see knulli/MegaChess.sh) */
#define AUDIO_FIFO "/tmp/megachess_audio"

static int alsa_try(const char *path)
{
    HwParams p;
    u64 sw[20];                              /* snd_pcm_sw_params is 136 bytes; 160 are reserved */
    int fd, i, r, buf, per;
    fd = open_path(path, O_RDWR | O_NONBLOCK, 0);
    if (fd < 0) { plat_log("audio: cannot open "); plat_log(path); log_num(" err ", fd); return 0; }
    for (i = 0; i < (int)sizeof p; i++) ((unsigned char *)&p)[i] = 0;
    for (i = 0; i < 3; i++) { int k; for (k = 0; k < 8; k++) p.masks[i][k] = 0xFFFFFFFFu; }
    for (i = 0; i < 12; i++) { p.iv[i].min = 0; p.iv[i].max = 0xFFFFFFFFu; p.iv[i].flags = 0; }
    p.rmask = 0xFFFFFFFFu;
    for (i = 0; i < 8; i++) { p.masks[0][i] = 0; p.masks[1][i] = 0; p.masks[2][i] = 0; }
    p.masks[0][0] = 1u << 3;               /* access: RW interleaved */
    p.masks[1][0] = 1u << 2;               /* format: S16_LE */
    p.masks[2][0] = 1u;                    /* subformat: std */
    p.iv[2].min = p.iv[2].max = 2;  p.iv[2].flags = 4;        /* channels */
    p.iv[3].min = p.iv[3].max = 44100; p.iv[3].flags = 4;     /* rate */
    p.iv[4].min = 10000; p.iv[4].max = 100000;                /* period time (us) */
    p.iv[8].min = 150000; p.iv[8].max = 500000;               /* buffer time (us) */
    r = (int)sys3(SYS_ioctl, fd, SNDRV_HW_PARAMS, &p);
    if (r < 0) { plat_log("audio: HW_PARAMS failed"); log_num(" err ", r); sys3(SYS_close, fd, 0, 0); return 0; }
    buf = (int)p.iv[9].min; per = (int)p.iv[5].min;
    log_num("audio: alsa buffer frames ", buf); log_num("audio: alsa period frames ", per);
    log_num("audio: alsa rate ", (int)p.iv[3].min);
    for (i = 0; i < 20; i++) sw[i] = 0;
    sw[0] = 1ul << 32;                      /* tstamp_mode = 0 (low), period_step = 1 (high) */
    sw[2] = (u64)per;                       /* avail_min */
    sw[3] = 1; sw[4] = 1;                   /* xfer_align, start_threshold */
    sw[5] = (u64)buf;                       /* stop_threshold */
    sw[8] = (u64)buf;                       /* boundary */
    r = (int)sys3(SYS_ioctl, fd, SNDRV_SW_PARAMS, sw);
    if (r < 0) log_num("audio: SW_PARAMS err ", r);
    r = (int)sys3(SYS_ioctl, fd, SNDRV_PREPARE, 0);
    if (r < 0) log_num("audio: PREPARE err ", r);
    au_fd = fd; au_kind = 1;
    return 1;
}

static int oss_try(void)
{
    int fd = open_path("/dev/dsp", 1 | O_NONBLOCK, 0), v;
    if (fd < 0) { log_num("audio: /dev/dsp err ", fd); return 0; }
    v = 0x10; sys3(SYS_ioctl, fd, 0xC0045005u, &v);
    v = 2; sys3(SYS_ioctl, fd, 0xC0045006u, &v);
    v = 44100; sys3(SYS_ioctl, fd, 0xC0045002u, &v);
    log_num("audio: oss rate ", v);
    au_fd = fd; au_kind = 2;
    return 1;
}

static int fifo_try(void)
{
    int i, fd = -1;
    long ts[2];
    for (i = 0; i < 8 && fd < 0; i++) {                      /* aplay may still be starting */
        fd = open_path(AUDIO_FIFO, O_WRONLY | O_NONBLOCK, 0);
        if (fd < 0) { ts[0] = 0; ts[1] = 100000000; sys3(SYS_nanosleep, ts, 0, 0); }
    }
    if (fd < 0) { log_num("audio: fifo not available, err ", fd); return 0; }
    au_fd = fd; au_kind = 3;
    return 1;
}

int plat_audio_open(void)
{
    static const char *const alsa_dev[] = {
        "/dev/snd/pcmC0D0p", "/dev/snd/pcmC1D0p", "/dev/snd/pcmC0D1p", "/dev/snd/pcmC2D0p", "/dev/snd/pcmC1D1p"
    };
    int i;
    unsigned long sa[3] = { 1, 0, 0 };                       /* SIGPIPE -> SIG_IGN: a dead aplay must not kill the game */
    sys6(SYS_rt_sigaction, 13, (long)sa, 0, 8, 0, 0);
    if (fifo_try()) { plat_log("audio: via aplay fifo ok\n"); return 1; }
    for (i = 0; i < 5; i++) if (alsa_try(alsa_dev[i])) { plat_log("audio: ALSA ok\n"); return 1; }
    if (oss_try()) { plat_log("audio: OSS ok\n"); return 1; }
    plat_log("audio: none\n");
    return 0;
}

int plat_audio_write(const int16_t *f, int n)
{
    if (au_kind == 1) {
        Xferi x;
        long r;
        int retry;
        for (retry = 0; retry < 2; retry++) {
            x.result = 0; x.buf = (void *)f; x.frames = (u64)n;
            r = sys3(SYS_ioctl, au_fd, SNDRV_WRITEI, &x);
            if (r == 0) return x.result > 0 ? (int)x.result : 0;
            if (r == -32 || r == -86) { sys3(SYS_ioctl, au_fd, SNDRV_PREPARE, 0); continue; }   /* underrun: recover */
            return 0;                                                                         /* -EAGAIN: buffer full */
        }
        return 0;
    }
    if (au_kind == 2) {
        long r = sys3(SYS_write, au_fd, f, n * 4);
        return r > 0 ? (int)(r / 4) : 0;
    }
    if (au_kind == 3) {                                      /* chunks are < PIPE_BUF, so a write is all-or-nothing */
        long r = sys3(SYS_write, au_fd, f, n * 4);
        if (r > 0) return (int)(r / 4);
        if (r == -32) { au_kind = 0; plat_log("audio: aplay exited, sound off\n"); return n; }   /* EPIPE */
        return 0;                                            /* EAGAIN: pipe full */
    }
    return 0;
}

int plat_fload(const char *name, void *buf, int n)
{
    int fd = open_path(name, O_RDONLY, 0);
    long r;
    if (fd < 0) return 0;
    r = sys3(SYS_read, fd, buf, n);
    sys3(SYS_close, fd, 0, 0);
    return (int)r;
}

int plat_fsave(const char *name, const void *buf, int n)
{
    int fd = open_path(name, O_RDWR | O_CREAT | O_TRUNC, 0644);
    long r;
    if (fd < 0) return -1;
    r = sys3(SYS_write, fd, buf, n);
    sys3(SYS_close, fd, 0, 0);
    return (int)r;
}

int plat_load(void *buf, int n) { return plat_fload("megachess.cfg", buf, n); }
int plat_save(const void *buf, int n) { return plat_fsave("megachess.cfg", buf, n); }

void cmain(void)
{
    int rc = app_main();
    plat_exit(rc);
}

__asm__(".text\n.global _start\n_start:\n"
        "  mov x29, #0\n  mov x30, #0\n"
        "  mov x0, sp\n  and x0, x0, #0xfffffffffffffff0\n  mov sp, x0\n"
        "  bl cmain\n"
        "  mov x8, #94\n  svc 0\n");
