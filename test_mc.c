/* MegaChess tests: perft, hash/undo consistency, rules, tactics, self-play, RAM budget */
#include "megachess.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

typedef struct { const char *fen; int depth; uint32_t exp[5]; } Perft;
static const Perft pt[] = {
 { "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", 4, { 20, 400, 8902, 197281, 0 } },
 { "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1", 3, { 48, 2039, 97862, 0, 0 } },
 { "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1", 4, { 14, 191, 2812, 43238, 0 } },
 { "r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1", 3, { 6, 264, 9467, 0, 0 } },
 { "rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8", 3, { 44, 1486, 62379, 0, 0 } },
 { "r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10", 3, { 46, 2079, 89890, 0, 0 } },
};

static uint32_t rs = 12345;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return rs; }

static void test_perft(void)
{
    unsigned i; int d;
    for (i = 0; i < sizeof pt / sizeof pt[0]; i++) {
        CHECK(mc_set_fen(pt[i].fen), "fen %u", i);
        for (d = 1; d <= pt[i].depth; d++) {
            uint32_t v = mc_perft(d);
            CHECK(v == pt[i].exp[d - 1], "perft pos%u d%d got %u exp %u", i, d, v, pt[i].exp[d - 1]);
        }
        printf("perft pos %u done (depth %d)\n", i, pt[i].depth);
    }
}

/* random playouts: incremental hash == recomputed hash, full undo restores position */
static void test_undo(void)
{
    int g, k, positions = 0;
    for (g = 0; g < 300; g++) {
        uint8_t snap[64]; MC_Move mv[256]; int n, plies = 0, i;
        uint32_t h0;
        init_engine(1);
        h0 = mc_hash();
        for (i = 0; i < 64; i++) snap[i] = (uint8_t)get_piece(i);
        for (k = 0; k < 200; k++) {
            MC_Move m;
            if (game_status() >= MC_ST_MATE) break;
            n = get_legal_moves(mv);
            m = mv[rnd() % n];
            CHECK(make_move(m.from, m.to, m.promo) == MC_OK, "legal move rejected");
            plies++; positions++;
            CHECK(mc_hash() == mc_hash_recompute(), "hash mismatch game %d ply %d", g, k);
        }
        for (i = 0; i < plies; i++) CHECK(undo_move(), "undo failed");
        CHECK(mc_hash() == h0, "hash after full undo");
        for (i = 0; i < 64; i++) CHECK(snap[i] == get_piece(i), "board after undo sq %d", i);
        CHECK(!undo_move(), "undo past start");
    }
    printf("undo/hash: %d positions checked\n", positions);
}

static int find_ai(const char *fen, int lvl, const char *exp)
{
    char buf[8]; MC_Move m;
    init_engine(lvl); mc_set_fen(fen);
    m = get_ai_move();
    snprintf(buf, sizeof buf, "%c%c%c%c", 'a' + m.from % 8, '1' + m.from / 8, 'a' + m.to % 8, '1' + m.to / 8);
    printf("  level %d: %s (depth %d, nodes %u, score %d)\n", lvl, buf, mc_last_depth, mc_last_nodes, mc_last_score);
    return strcmp(buf, exp) == 0;
}

static void test_tactics(void)
{
    int l;
    printf("mate in 1 (Ra8#):\n");
    for (l = 3; l <= 5; l++) CHECK(find_ai("6k1/5ppp/8/8/8/8/5PPP/R5K1 w - - 0 1", l, "a1a8"), "Ra8# lvl %d", l);
    printf("scholar mate (Qxf7#):\n");
    for (l = 3; l <= 5; l++) CHECK(find_ai("r1bqkbnr/pppp1ppp/2n5/4p2Q/2B1P3/8/PPPP1PPP/RNB1K1NR w KQkq - 0 1", l, "h5f7"), "Qxf7# lvl %d", l);
    printf("win hanging queen (Nxd5):\n");
    CHECK(find_ai("4k3/8/8/3q4/8/2N5/8/4K3 w - - 0 1", 4, "c3d5"), "Nxd5");
}

static void test_rules(void)
{
    MC_Move mv[256]; int n, i, found;
    mc_set_fen("rnb1kbnr/pppp1ppp/8/4p3/6Pq/5P2/PPPPP2P/RNBQKBNR w KQkq - 1 3");
    CHECK(is_checkmate() && game_status() == MC_ST_MATE, "fool's mate");
    mc_set_fen("7k/5Q2/6K1/8/8/8/8/8 b - - 0 1");
    CHECK(is_stalemate() && game_status() == MC_ST_STALEMATE, "stalemate");
    mc_set_fen("8/P6k/8/8/8/8/8/K7 w - - 0 1");
    CHECK(make_move(48, 56, 0) == MC_NEED_PROMO, "need promo");
    CHECK(make_move(48, 56, MC_KNIGHT) == MC_OK && get_piece(56) == MC_KNIGHT, "underpromotion");
    CHECK(undo_move() && get_piece(48) == MC_PAWN && get_piece(56) == 0, "undo promo");
    mc_set_fen("r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1");
    n = get_legal_moves(mv);
    for (found = 0, i = 0; i < n; i++) if (mv[i].flags & MC_F_CASTLE) found++;
    CHECK(found == 2, "two castling moves, got %d", found);
    CHECK(make_move(4, 6, 0) == MC_OK && get_piece(5) == MC_ROOK, "O-O");
    CHECK(undo_move() && get_piece(7) == MC_ROOK && get_piece(4) == MC_KING, "undo O-O");
    CHECK(make_move(4, 2, 0) == MC_OK, "O-O-O after undo (rights restored)");
    mc_set_fen("rnbqkbnr/ppp1p1pp/8/8/3pPp2/8/PPPP2PP/RNBQKBNR b KQkq e3 0 3");
    CHECK(make_move(27, 20, 0) == MC_OK && get_piece(28) == 0, "en passant removes pawn");
    CHECK(undo_move() && get_piece(28) == MC_PAWN, "undo en passant");
    CHECK(get_last_move().valid == 0, "no last move after fen");
    init_engine(2);
    make_move(12, 28, 0);
    { MC_LastMove l = get_last_move(); CHECK(l.valid && l.from == 12 && l.to == 28, "last move e2e4"); }
    CHECK(make_move(12, 28, 0) == MC_ILLEGAL, "illegal move rejected");
    mc_set_fen("4k3/8/8/8/8/8/8/4K1N1 w - - 0 1");
    CHECK(is_draw(), "insufficient material");
    init_engine(1);
    { int k; for (k = 0; k < 3; k++) { make_move(6, 21, 0); make_move(62, 45, 0); make_move(21, 6, 0); make_move(45, 62, 0); } }
    CHECK(is_draw(), "threefold repetition");
    printf("rules tests done\n");
}

static void test_history_limit(void)
{
    int i, made = 0;
    init_engine(1);
    for (i = 0; i < 400; i++) {
        int a = (i % 4 == 0) ? make_move(6, 21, 0) : (i % 4 == 1) ? make_move(62, 45, 0)
              : (i % 4 == 2) ? make_move(21, 6, 0) : make_move(45, 62, 0);
        if (a != MC_OK) break;
        made++;
    }
    for (i = 0; i < 256; i++) if (!undo_move()) break;
    CHECK(i == 256, "can undo 256 plies, got %d", i);
    printf("history: made %d plies, undone %d\n", made, i);
}

static void selfplay(int lw, int lb)
{
    int ply, st = 0; clock_t t0 = clock(); uint32_t tn = 0;
    init_engine(lw); mc_seed(777);
    for (ply = 0; ply < 160; ply++) {
        MC_Move m;
        st = game_status();
        if (st == MC_ST_MATE || st == MC_ST_STALEMATE || st == MC_ST_DRAW) break;
        mc_set_level(side_to_move() ? lb : lw);
        m = get_ai_move(); tn += mc_last_nodes;
        if (make_move(m.from, m.to, m.promo) != MC_OK) { CHECK(0, "AI illegal move"); break; }
    }
    printf("selfplay L%d(w) vs L%d(b): %d plies, status %d, %s to move, %u nodes, %.2fs\n",
           lw, lb, ply, st, side_to_move() ? "black" : "white", tn, (double)(clock() - t0) / CLOCKS_PER_SEC);
}

int main(void)
{
    clock_t t0;
    init_engine(3);
    printf("engine RAM: %u bytes\n", mc_ram_bytes);
    test_perft();
    test_undo();
    test_rules();
    test_history_limit();
    test_tactics();
    t0 = clock();
    init_engine(5); { MC_Move m = get_ai_move(); (void)m; }
    printf("L5 opening move: depth %d nodes %u in %.2fs\n", mc_last_depth, mc_last_nodes, (double)(clock() - t0) / CLOCKS_PER_SEC);
    selfplay(5, 1); selfplay(1, 5); selfplay(4, 2); selfplay(5, 3);
    printf(fails ? "\n%d FAILURES\n" : "\nALL TESTS PASSED\n", fails);
    return fails != 0;
}
