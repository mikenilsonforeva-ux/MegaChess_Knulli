/* Minimal freestanding runtime for the AArch64 build (compile with -fno-builtin).
   AArch64 has hardware integer division, so no helper routines are needed. */
typedef unsigned long uptr;
typedef unsigned long usz;

void *memcpy(void *d, const void *s, usz n)
{
    unsigned char *a = d; const unsigned char *b = s;
    if ((((uptr)a | (uptr)b) & 7) == 0) {
        unsigned long *aw = (unsigned long *)a; const unsigned long *bw = (const unsigned long *)b;
        while (n >= 8) { *aw++ = *bw++; n -= 8; }
        a = (unsigned char *)aw; b = (const unsigned char *)bw;
    }
    while (n--) *a++ = *b++;
    return d;
}
void *memmove(void *d, const void *s, usz n)
{
    unsigned char *a = d; const unsigned char *b = s;
    if (a < b || a >= b + n) return memcpy(d, s, n);
    a += n; b += n;
    while (n--) *--a = *--b;
    return d;
}
void *memset(void *d, int c, usz n)
{
    unsigned char *a = d;
    unsigned long w = (unsigned char)c;
    w |= w << 8; w |= w << 16; w |= w << 32;
    while (n && ((uptr)a & 7)) { *a++ = (unsigned char)c; n--; }
    { unsigned long *aw = (unsigned long *)a; while (n >= 8) { *aw++ = w; n -= 8; } a = (unsigned char *)aw; }
    while (n--) *a++ = (unsigned char)c;
    return d;
}
int memcmp(const void *x, const void *y, usz n)
{
    const unsigned char *a = x, *b = y;
    while (n--) { if (*a != *b) return *a - *b; a++; b++; }
    return 0;
}
usz strlen(const char *s) { usz n = 0; while (s[n]) n++; return n; }
