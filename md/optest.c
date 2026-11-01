/* ALU/shift differential test: prints one checksum per group (PC build: -DHOST). */
#include <stdint.h>
#ifdef HOST
#include <stdio.h>
#define N(x) printf("%u\n", (unsigned)(x))
#define S(x) printf("%s\n", x)
#else
#define DBG_C(c)  (*(volatile uint8_t *)0xB00000 = (uint8_t)(c))
#define DBG_N(n)  (*(volatile uint32_t *)0xB00004 = (uint32_t)(n))
#define DBG_EXIT(c) (*(volatile uint8_t *)0xB0000C = (uint8_t)(c))
static void S(const char *s) { while (*s) DBG_C(*s++); DBG_C('\n'); }
#define N(x) DBG_N(x)
#endif

static const uint32_t V[] = { 0, 1, 2, 7, 8, 0x7F, 0x80, 0xFF, 0x100, 0x7FFF, 0x8000, 0xFFFF, 0x10000,
    0x12345678, 0x7FFFFFFF, 0x80000000, 0x80000001, 0xFFFFFFFF, 0xDEADBEEF, 0x00FF00FF, 0xA5A5A5A5 };
#define NV (sizeof V / sizeof V[0])
static uint32_t h;
static void mix(uint32_t v) { h = (h ^ v) * 16777619u + (h >> 7); }

#define GROUP(name, expr) do { uint32_t i, j; h = 0; S(name); \
    for (i = 0; i < NV; i++) for (j = 0; j < NV; j++) { uint32_t a = V[i], b = V[j]; (void)a; (void)b; mix((uint32_t)(expr)); } N(h); } while (0)
#define SGROUP(name, expr) do { uint32_t i, c; h = 0; S(name); \
    for (i = 0; i < NV; i++) for (c = 0; c < 32; c++) { uint32_t a = V[i]; (void)a; mix((uint32_t)(expr)); } N(h); } while (0)

int main(void)
{
    SGROUP("shl32", a << c);
    SGROUP("shr32", a >> c);
    SGROUP("sar32", (int32_t)a >> c);
    SGROUP("shl16", (uint16_t)((uint16_t)a << (c & 15)));
    SGROUP("shr16", (uint16_t)a >> (c & 15));
    SGROUP("sar16", (int16_t)a >> (c & 15));
    SGROUP("shl8", (uint8_t)((uint8_t)a << (c & 7)));
    SGROUP("shr8", (uint8_t)a >> (c & 7));
    SGROUP("sar8", (int8_t)a >> (c & 7));
    SGROUP("shlc13", a << 13);
    SGROUP("shrc17", a >> 17);
    SGROUP("shlc5", a << 5);
    SGROUP("shr1", a >> 1);
    SGROUP("shr3", a >> 3);
    SGROUP("shl8c", a << 8);
    SGROUP("shr8c", a >> 8);
    SGROUP("shr16c", a >> 16);
    SGROUP("shl16c", a << 16);
    SGROUP("sar7c", (int32_t)a >> 7);
    SGROUP("sar24c", (int32_t)a >> 24);
    GROUP("add", a + b);
    GROUP("sub", a - b);
    GROUP("and", a & b);
    GROUP("or", a | b);
    GROUP("xor", a ^ b);
    GROUP("mul", a * b);
    GROUP("mul16", (uint16_t)a * (uint16_t)b);
    GROUP("ltu", a < b);
    GROUP("lts", (int32_t)a < (int32_t)b);
    GROUP("gtu", a > b);
    GROUP("gts", (int32_t)a > (int32_t)b);
    GROUP("eq", a == b);
    GROUP("lts16", (int16_t)a < (int16_t)b);
    GROUP("ltu8", (uint8_t)a < (uint8_t)b);
    GROUP("lts8", (int8_t)a < (int8_t)b);
    GROUP("ext8", (int32_t)(int8_t)a + b);
    GROUP("ext16", (int32_t)(int16_t)a + b);
    GROUP("zext8", (uint32_t)(uint8_t)a + b);
    GROUP("zext16", (uint32_t)(uint16_t)a + b);
    GROUP("add8", (uint8_t)((uint8_t)a + (uint8_t)b));
    GROUP("add16", (uint16_t)((uint16_t)a + (uint16_t)b));
    GROUP("sub8", (uint8_t)((uint8_t)a - (uint8_t)b));
    GROUP("neg", -(int32_t)a + b);
    GROUP("not", ~a ^ b);
    GROUP("div", b ? a / b : 0);
    GROUP("mod", b ? a % b : 0);
    GROUP("sdiv", (b && !(a == 0x80000000u && b == 0xFFFFFFFFu)) ? (int32_t)a / (int32_t)b : 0);
    GROUP("smod", (b && !(a == 0x80000000u && b == 0xFFFFFFFFu)) ? (int32_t)a % (int32_t)b : 0);
    GROUP("tern", a > b ? a - b : b - a);
    GROUP("bits", ((a >> 3) & 7) | ((b & 7) << 4));
#ifndef HOST
    DBG_EXIT(0);
    for (;;) { }
#endif
    return 0;
}
