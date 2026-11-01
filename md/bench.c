/* Benchmark ROM: measures 68000 cycles of get_ai_move() on a few positions. Run with tools/md68k. */
#include "megachess.h"
#include <stdint.h>

#define DBG_C(c)  (*(volatile uint8_t *)0xB00000 = (uint8_t)(c))
#define DBG_N(n)  (*(volatile uint32_t *)0xB00004 = (uint32_t)(n))
#define DBG_CYC() (*(volatile uint32_t *)0xB00008)
#define DBG_EXIT(c) (*(volatile uint8_t *)0xB0000C = (uint8_t)(c))

static void puts_(const char *s) { while (*s) DBG_C(*s++); }

static const char *fens[] = {
    "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
    "r1bqkb1r/pppp1ppp/2n2n2/4p3/2B1P3/5N2/PPPP1PPP/RNBQK2R w KQkq - 4 4",
    "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
    "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1",
};

#ifndef BENCH_LEVELS_FROM
#define BENCH_LEVELS_FROM 1
#endif
#ifndef BENCH_LEVELS_TO
#define BENCH_LEVELS_TO 5
#endif
#ifndef BENCH_SCALE
#define BENCH_SCALE 1
#endif

int main(void)
{
    int p, l;
    puts_("start clk="); DBG_N(*(volatile uint32_t*)0xFF00AC); puts_("\n");
    init_engine(1);
    puts_("init clk="); DBG_N(*(volatile uint32_t*)0xFF00AC); puts_("\n");
    mc_set_node_scale(BENCH_SCALE);
    for (p = 0; p < 4; p++) {
        for (l = BENCH_LEVELS_FROM; l <= BENCH_LEVELS_TO; l++) {
            uint32_t c0, c1;
            MC_Move m;
            init_engine(l);
            mc_set_node_scale(BENCH_SCALE);
            mc_set_fen(fens[p]);
            puts_("fen clk="); DBG_N(*(volatile uint32_t*)0xFF00AC); puts_("\n");
            c0 = DBG_CYC();
            m = get_ai_move();
            c1 = DBG_CYC();
            puts_("pos "); DBG_N(p); puts_(" lvl "); DBG_N(l);
            puts_(" depth "); DBG_N(mc_last_depth);
            puts_(" nodes "); DBG_N(mc_last_nodes);
            puts_(" kcycles "); DBG_N((c1 - c0) / 1000);
            puts_(" ms "); DBG_N((c1 - c0) / 7670);
            puts_(" mv "); DBG_N(m.from); puts_("-"); DBG_N(m.to);
            puts_("\n");
        }
    }
    DBG_EXIT(0);
    for (;;) { }
}
