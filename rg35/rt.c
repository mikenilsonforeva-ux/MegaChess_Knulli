/* Minimal freestanding runtime for the ARM build (compile with -fno-builtin) */
typedef unsigned int u32;
typedef unsigned long long u64;

void *memcpy(void *d, const void *s, unsigned n)
{
    unsigned char *a = d; const unsigned char *b = s;
    if ((((u32)a | (u32)b) & 3) == 0) {
        u32 *aw = (u32 *)a; const u32 *bw = (const u32 *)b;
        while (n >= 4) { *aw++ = *bw++; n -= 4; }
        a = (unsigned char *)aw; b = (const unsigned char *)bw;
    }
    while (n--) *a++ = *b++;
    return d;
}
void *memmove(void *d, const void *s, unsigned n)
{
    unsigned char *a = d; const unsigned char *b = s;
    if (a < b || a >= b + n) return memcpy(d, s, n);
    a += n; b += n;
    while (n--) *--a = *--b;
    return d;
}
void *memset(void *d, int c, unsigned n)
{
    unsigned char *a = d;
    u32 w = (unsigned char)c; w |= w << 8; w |= w << 16;
    while (n && ((u32)a & 3)) { *a++ = (unsigned char)c; n--; }
    { u32 *aw = (u32 *)a; while (n >= 4) { *aw++ = w; n -= 4; } a = (unsigned char *)aw; }
    while (n--) *a++ = (unsigned char)c;
    return d;
}
int memcmp(const void *x, const void *y, unsigned n)
{
    const unsigned char *a = x, *b = y;
    while (n--) { if (*a != *b) return *a - *b; a++; b++; }
    return 0;
}
unsigned strlen(const char *s) { unsigned n = 0; while (s[n]) n++; return n; }

void __aeabi_memcpy(void *d, const void *s, unsigned n) { memcpy(d, s, n); }
void __aeabi_memcpy4(void *d, const void *s, unsigned n) { memcpy(d, s, n); }
void __aeabi_memcpy8(void *d, const void *s, unsigned n) { memcpy(d, s, n); }
void __aeabi_memmove(void *d, const void *s, unsigned n) { memmove(d, s, n); }
void __aeabi_memmove4(void *d, const void *s, unsigned n) { memmove(d, s, n); }
void __aeabi_memmove8(void *d, const void *s, unsigned n) { memmove(d, s, n); }
void __aeabi_memset(void *d, unsigned n, int c) { memset(d, c, n); }
void __aeabi_memset4(void *d, unsigned n, int c) { memset(d, c, n); }
void __aeabi_memset8(void *d, unsigned n, int c) { memset(d, c, n); }
void __aeabi_memclr(void *d, unsigned n) { memset(d, 0, n); }
void __aeabi_memclr4(void *d, unsigned n) { memset(d, 0, n); }
void __aeabi_memclr8(void *d, unsigned n) { memset(d, 0, n); }

/* returns quotient in the low word and remainder in the high word (r0, r1) */
static u64 udivmod(u32 n, u32 d)
{
    u32 q = 0, r = n;
    int sh;
    if (d == 0) return 0;
    if (n < d) return (u64)n << 32;
    sh = __builtin_clz(d) - __builtin_clz(n);
    d <<= sh;
    for (; sh >= 0; sh--) {
        q <<= 1;
        if (r >= d) { r -= d; q |= 1; }
        d >>= 1;
    }
    return (u64)q | ((u64)r << 32);
}
u64 __aeabi_uidivmod(u32 n, u32 d) { return udivmod(n, d); }
u32 __aeabi_uidiv(u32 n, u32 d) { return (u32)udivmod(n, d); }
u64 __aeabi_idivmod(int n, int d)
{
    u32 un = n < 0 ? 0u - (u32)n : (u32)n, ud = d < 0 ? 0u - (u32)d : (u32)d;
    u64 r = udivmod(un, ud);
    int q = (int)(u32)r, m = (int)(u32)(r >> 32);
    if ((n < 0) != (d < 0)) q = -q;
    if (n < 0) m = -m;
    return (u64)(u32)q | ((u64)(u32)m << 32);
}
int __aeabi_idiv(int n, int d) { return (int)(u32)__aeabi_idivmod(n, d); }
