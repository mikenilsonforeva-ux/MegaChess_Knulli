/*
 * MegaChess engine - public API (stage 1: portable C, ready for m68k-gcc / SGDK)
 *
 * Squares in the public API are 0..63:  a1=0, b1=1 ... h1=7, a2=8 ... h8=63
 * Pieces: 0 empty, 1..6 white P,N,B,R,Q,K ; 0x81..0x86 black.
 * Engine uses integers only (no FPU, no malloc, no libc except memmove/memset).
 */
#ifndef MEGACHESS_H
#define MEGACHESS_H

#include <stdint.h>

#define MC_WHITE 0
#define MC_BLACK 1

#define MC_EMPTY  0
#define MC_PAWN   1
#define MC_KNIGHT 2
#define MC_BISHOP 3
#define MC_ROOK   4
#define MC_QUEEN  5
#define MC_KING   6
#define MC_BLACK_BIT 0x80

#define MC_NONE 0xFF

/* move flags */
#define MC_F_CAPTURE 1
#define MC_F_EP      2
#define MC_F_CASTLE  4
#define MC_F_DOUBLE  8
#define MC_F_PROMO   16

/* make_move() results */
#define MC_ILLEGAL    0
#define MC_OK         1
#define MC_NEED_PROMO 2   /* pawn reaches last rank: call again with promo = N/B/R/Q */

/* game_status() results */
#define MC_ST_PLAY      0
#define MC_ST_CHECK     1
#define MC_ST_MATE      2   /* side to move is checkmated */
#define MC_ST_STALEMATE 3
#define MC_ST_DRAW      4   /* 50 moves, threefold repetition, insufficient material */

typedef struct {
    uint8_t from, to;       /* 0..63, MC_NONE if no move */
    uint8_t promo;          /* 0 or MC_KNIGHT..MC_QUEEN */
    uint8_t flags;          /* MC_F_* */
} MC_Move;

typedef struct {
    uint8_t from, to;       /* for highlighting */
    uint8_t valid;          /* 0 = no move has been played yet */
} MC_LastMove;

/* ---- engine API from the specification ---- */
void        init_engine(int level);                 /* level 1..5, resets to start position */
int         make_move(int from, int to, int promo); /* MC_OK / MC_ILLEGAL / MC_NEED_PROMO   */
int         undo_move(void);                        /* undo 1 ply, 0 if history is empty    */
MC_Move     get_ai_move(void);                      /* search only, does NOT play the move  */
int         is_check(void);
int         is_checkmate(void);
int         is_stalemate(void);
MC_LastMove get_last_move(void);

/* ---- helpers for the UI ---- */
int         undo_move_pair(void);                   /* undo AI + player move (2 plies)       */
int         game_status(void);                      /* MC_ST_*                               */
int         is_draw(void);
int         get_legal_moves(MC_Move *out);          /* out[] must hold >= 256 entries       */
int         get_piece(int sq);
int         side_to_move(void);
int         move_number(void);                      /* full move number                      */
void        mc_set_level(int level);
void        mc_set_node_scale(uint32_t scale);      /* multiplies per-level node budgets (1 = default) */
void        mc_seed(uint32_t seed);                 /* seed noise of level 1 (e.g. VBlank counter) */
/* optional hard time limit: clock_fn returns ticks (e.g. ms or VBlank frames) */
void        mc_set_clock(uint32_t (*clock_fn)(void), uint32_t limit_ticks);

/* ---- debug / testing ---- */
int         mc_set_fen(const char *fen);            /* 1 = ok */
uint32_t    mc_perft(int depth);
uint32_t    mc_hash(void);
uint32_t    mc_hash_recompute(void);
extern uint32_t mc_last_nodes;                      /* statistics of last get_ai_move()      */
extern uint8_t  mc_last_depth;
extern int16_t  mc_last_score;                      /* centipawns, side-to-move view         */
extern uint8_t  mc_always_search;                  /* 1 = also score positions with a single legal move */
extern uint16_t mc_ram_bytes;                       /* RAM used by engine data               */

#endif
