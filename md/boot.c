/*
 * Mega Drive boot: vector table, ROM header, entry point, VBlank counter ISR.
 * Everything is C; the few raw opcodes are emitted with .short/.long so that no
 * assembler syntax quirks matter.
 */
#include <stdint.h>

extern int main(void);
extern char __data_load[], __data_start[], __data_end[], __bss_start[], __bss_end[];
extern void *memset(void *, int, __SIZE_TYPE__);
extern void *memcpy(void *, const void *, __SIZE_TYPE__);

volatile uint32_t vblank_count;

/* VBlank (level 6) interrupt: vblank_count++ ; rte   (addq.l #1,(abs).l = 52B9, rte = 4E73) */
__attribute__((naked)) void isr_vblank(void)
{
    __asm__ volatile(".short 0x52B9\n\t.long vblank_count\n\t.short 0x4E73\n");
}

/* spurious interrupts: just return */
__attribute__((naked)) void isr_null(void)
{
    __asm__ volatile(".short 0x4E73\n");
}

/* unexpected CPU exceptions: stop here */
__attribute__((noreturn)) void isr_fault(void)
{
    for (;;) { }
}

void entry(void)
{
    /* TMSS: unlock VDP on model 1+ consoles */
    if ((*(volatile uint8_t *)0xA10001) & 0x0F)
        *(volatile uint32_t *)0xA14000 = 0x53454741UL;       /* 'SEGA' */

    {
        /* volatile: keeps the compiler from folding the loop guards into constant expressions */
        char *volatile dp = __data_start;
        const char *volatile sp = __data_load;
        char *d = dp;
        const char *s = sp;
        char *de = __data_end;
        while (d < de) *d++ = *s++;
        dp = __bss_start;
        d = dp;
        de = __bss_end;
        while (d < de) *d++ = 0;
    }
    main();
    for (;;) { }
}

typedef void (*vec_t)(void);
#define SSP ((vec_t)0x01000000UL)

__attribute__((section(".vectors"), used))
const vec_t vector_table[64] = {
    SSP,                     /*  0 initial SSP     */
    entry,                   /*  1 reset PC        */
    isr_fault,               /*  2 bus error       */
    isr_fault,               /*  3 address error   */
    isr_fault,               /*  4 illegal instr   */
    isr_fault,               /*  5 divide by zero  */
    isr_fault,               /*  6 CHK             */
    isr_fault,               /*  7 TRAPV           */
    isr_fault,               /*  8 privilege       */
    isr_fault,               /*  9 trace           */
    isr_fault,               /* 10 line A          */
    isr_fault,               /* 11 line F          */
    isr_fault, isr_fault, isr_fault, isr_fault,      /* 12-15 reserved */
    isr_fault, isr_fault, isr_fault, isr_fault,      /* 16-19 reserved */
    isr_fault, isr_fault, isr_fault, isr_fault,      /* 20-23 reserved */
    isr_fault,               /* 24 spurious        */
    isr_null,                /* 25 level 1         */
    isr_null,                /* 26 level 2 (EXT)   */
    isr_null,                /* 27 level 3         */
    isr_null,                /* 28 level 4 (HBlank)*/
    isr_null,                /* 29 level 5         */
    isr_vblank,              /* 30 level 6 (VBlank)*/
    isr_null,                /* 31 level 7         */
    isr_fault, isr_fault, isr_fault, isr_fault,      /* 32-35 TRAP #0-3  */
    isr_fault, isr_fault, isr_fault, isr_fault,      /* 36-39 */
    isr_fault, isr_fault, isr_fault, isr_fault,      /* 40-43 */
    isr_fault, isr_fault, isr_fault, isr_fault,      /* 44-47 */
    isr_fault, isr_fault, isr_fault, isr_fault,      /* 48-51 reserved */
    isr_fault, isr_fault, isr_fault, isr_fault,      /* 52-55 */
    isr_fault, isr_fault, isr_fault, isr_fault,      /* 56-59 */
    isr_fault, isr_fault, isr_fault, isr_fault,      /* 60-63 */
};

/* 256-byte header at 0x100; contents are filled in by mdlink.py */
__attribute__((section(".header"), used))
const char rom_header[256] = { 0 };
