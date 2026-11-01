/* Differential self-test: the same code runs on the PC (gcc -DHOST) and on the 68000 emulator.
 * Both print the same trace; diff them to find miscompilation / emulator bugs. */
#include "megachess.h"
#include <stdint.h>
#ifdef HOST
#include <stdio.h>
#define N(x) printf("%u\n", (unsigned)(x))
#define S(x) printf("%s\n", x)
#define CYC() 0u
#else
#define DBG_C(c)  (*(volatile uint8_t *)0xB00000 = (uint8_t)(c))
#define DBG_N(n)  (*(volatile uint32_t *)0xB00004 = (uint32_t)(n))
#define DBG_CYC() (*(volatile uint32_t *)0xB00008)
#define DBG_EXIT(c) (*(volatile uint8_t *)0xB0000C = (uint8_t)(c))
static void S(const char *s) { while (*s) DBG_C(*s++); DBG_C('\n'); }
#define N(x) DBG_N(x)
#endif

static void board(void)
{
    int i; uint32_t h = 0;
    for (i = 0; i < 64; i++) h = h * 31u + (uint32_t)get_piece(i);
    N(h);
}

int main(void)
{
    MC_Move mv[256]; int n, i, d;
    init_engine(1);
    S("start"); N(mc_hash()); N(mc_hash_recompute()); board(); N(get_legal_moves(mv));
    S("e2e4"); N(make_move(12, 28, 0)); N(mc_hash()); N(mc_hash_recompute()); board(); N(side_to_move());
    n = get_legal_moves(mv); N(n);
    for (i = 0; i < n; i++) { N(mv[i].from * 64 + mv[i].to); }
    S("undo"); N(undo_move()); N(mc_hash()); board(); N(get_legal_moves(mv));
    for (d = 1; d <= 3; d++) { S("perft"); N(d); N(mc_perft(d)); }
    mc_set_fen("r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1");
    S("kiwi"); N(mc_hash()); N(mc_hash_recompute()); board();
    for (d = 1; d <= 2; d++) { S("perft"); N(d); N(mc_perft(d)); }
#ifndef HOST
    DBG_EXIT(0);
    for (;;) { }
#endif
    return 0;
}
