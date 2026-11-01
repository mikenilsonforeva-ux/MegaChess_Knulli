/*
 * Minimal runtime for the 68000 build: mem* functions and 32-bit mul/div helpers
 * (the 68000 has only 16x16 multiply and 32/16 divide, so clang emits libcalls).
 * Compile with -fno-builtin so the loops are not turned back into calls to themselves.
 */
typedef unsigned long u32;
typedef unsigned short u16;
typedef unsigned char u8;
typedef __SIZE_TYPE__ usize;

void *memset(void *d, int c, usize n)
{
    u8 *p = (u8 *)d;
    u8 b = (u8)c;
    if (!((u32)p & 1) && !(n & 3)) {
        u32 w = b; w |= w << 8; w |= w << 16;
        u32 *q = (u32 *)p;
        usize m = n >> 2;
        /* only usable if long-aligned is not required: 68000 needs word alignment only */
        while (m--) *q++ = w;
        return d;
    }
    while (n--) *p++ = b;
    return d;
}

void *memcpy(void *d, const void *s, usize n)
{
    u8 *p = (u8 *)d;
    const u8 *q = (const u8 *)s;
    if (!(((u32)p | (u32)q) & 1) && !(n & 3)) {
        u32 *pl = (u32 *)p;
        const u32 *ql = (const u32 *)q;
        usize m = n >> 2;
        while (m--) *pl++ = *ql++;
        return d;
    }
    while (n--) *p++ = *q++;
    return d;
}

void *memmove(void *d, const void *s, usize n)
{
    u8 *p = (u8 *)d;
    const u8 *q = (const u8 *)s;
    if (p == q || !n) return d;
    if (p < q) {
        while (n--) *p++ = *q++;
    } else {
        p += n; q += n;
        while (n--) *--p = *--q;
    }
    return d;
}

/* 32x32 -> 32 multiply from three 16x16 MULU.W: a*b = al*bl + ((al*bh + ah*bl) << 16)
 * args on the stack (cdecl): a at 4(sp), b at 8(sp); result in d0; d2/d3 are saved */
__attribute__((naked)) u32 __mulsi3(u32 a, u32 b)
{
    /* raw opcodes: the integrated assembler lacks mulu.w/swap */
    __asm__ volatile(
        ".short 0x48E7, 0x3000\n\t"   /* movem.l d2-d3,-(sp)       */
        ".short 0x202F, 12\n\t"       /* move.l 12(sp),d0   (a)    */
        ".short 0x222F, 16\n\t"       /* move.l 16(sp),d1   (b)    */
        ".short 0x2400\n\t"           /* move.l d0,d2              */
        ".short 0x2601\n\t"           /* move.l d1,d3              */
        ".short 0xC0C1\n\t"           /* mulu.w d1,d0     al*bl    */
        ".short 0x4843\n\t"           /* swap d3          bh       */
        ".short 0xC6C2\n\t"           /* mulu.w d2,d3     al*bh    */
        ".short 0x4842\n\t"           /* swap d2          ah       */
        ".short 0xC2C2\n\t"           /* mulu.w d2,d1     ah*bl    */
        ".short 0xD641\n\t"           /* add.w d1,d3               */
        ".short 0x4843\n\t"           /* swap d3                   */
        ".short 0x4243\n\t"           /* clr.w d3                  */
        ".short 0xD083\n\t"           /* add.l d3,d0               */
        ".short 0x4CDF, 0x000C\n\t"   /* movem.l (sp)+,d2-d3       */
        ".short 0x4E75\n");            /* rts                       */
}

static u32 udivmod(u32 n, u32 d, u32 *rem)
{
    u32 q = 0, r = 0;
    int i;
    if (d == 0) { if (rem) *rem = n; return 0xFFFFFFFFUL; }
    if (n < d) { if (rem) *rem = n; return 0; }
    for (i = 31; i >= 0; i--) {
        r = (r << 1) | ((n >> i) & 1);
        if (r >= d) { r -= d; q |= 1UL << i; }
    }
    if (rem) *rem = r;
    return q;
}

u32 __udivsi3(u32 a, u32 b) { return udivmod(a, b, 0); }
u32 __umodsi3(u32 a, u32 b) { u32 r; udivmod(a, b, &r); return r; }

long __divsi3(long a, long b)
{
    int neg = 0;
    u32 ua = (u32)a, ub = (u32)b;
    if (a < 0) { ua = 0UL - ua; neg ^= 1; }
    if (b < 0) { ub = 0UL - ub; neg ^= 1; }
    ua = udivmod(ua, ub, 0);
    return neg ? (long)(0UL - ua) : (long)ua;
}

long __modsi3(long a, long b)
{
    u32 ua = (u32)a, ub = (u32)b, r;
    if (a < 0) ua = 0UL - ua;
    if (b < 0) ub = 0UL - ub;
    udivmod(ua, ub, &r);
    return a < 0 ? (long)(0UL - r) : (long)r;
}
