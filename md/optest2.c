#include <stdint.h>
#define DBG_C(c)  (*(volatile uint8_t *)0xB00000 = (uint8_t)(c))
#define DBG_N(n)  (*(volatile uint32_t *)0xB00004 = (uint32_t)(n))
#define DBG_EXIT(c) (*(volatile uint8_t *)0xB0000C = (uint8_t)(c))
volatile uint32_t va = 2221835652u, vk = 8, vm = 16777619u;
int main(void)
{
    uint32_t a = va, k = vk, m = vm;
    DBG_N(a ^ k);
    DBG_N((a ^ k) * m);
    DBG_N(a >> 7);
    DBG_N(((a ^ k) * m) + (a >> 7));
    DBG_EXIT(0);
    for (;;) { }
}
