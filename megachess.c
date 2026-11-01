/*
 * MegaChess engine - stage 1 implementation in portable integer C.
 * Board: 0x88 (128 bytes).  Search: iterative deepening negamax + alpha-beta,
 * MVV-LVA + killers + TT move ordering, quiescence, null move, check extension.
 * No malloc, no floating point. All big buffers are static.
 */
#include "megachess.h"
typedef __SIZE_TYPE__ mc_size_t;
#ifdef MC_FREESTANDING
void *memset(void *, int, mc_size_t);
void *memmove(void *, const void *, mc_size_t);
#else
#include <string.h>
#endif

/* ------------------------------------------------------------------ */
/* Tunables (RAM budget)                                               */
/* ------------------------------------------------------------------ */
#define MC_HIST_GAME 288            /* game history (>= 256 plies of undo)   */
#ifndef MC_MAXPLY
#define MC_MAXPLY    40             /* max search ply                         */
#endif
#define MC_HIST      (MC_HIST_GAME + MC_MAXPLY + 8)
#ifndef MC_TT_BITS
#define MC_TT_BITS   9              /* 512 entries * 8 bytes = 4 KB           */
#endif
#define MC_TT_SIZE   (1u << MC_TT_BITS)
#ifndef MC_MSTACK
#define MC_MSTACK    768            /* shared move stack (entries)            */
#endif
#ifndef MC_NODE_SCALE
#define MC_NODE_SCALE 1             /* multiply node budgets (PC testing)     */
#endif

#define INF        32000
#define MATE       30000
#define MATE_BOUND (MATE - 100)
#define NOEP       0xFF
#define MF_NULL    32

/* search feature flags */
#define F_ORDER    1
#define F_QUIESCE  2
#define F_FULLEVAL 4
#define F_TT       8
#define F_KILLER   16
#define F_NULL     32

typedef struct { uint8_t from, to, promo, flags; } Mv;   /* internal: 0x88 squares */
typedef struct { Mv m; uint8_t cap, castle, ep, half; uint32_t key; } Undo;
typedef struct { uint16_t chk; int16_t score; uint8_t depth, flag, from, to; } TTE;

/* 0x88 <-> 0..63 */
#define S64(s) ((((s) + ((s) & 7))) >> 1)
#define S88(s) ((((s) >> 3) << 4) | ((s) & 7))

/* ------------------------------------------------------------------ */
/* State                                                               */
/* ------------------------------------------------------------------ */
static uint8_t  bd[128];
static uint8_t  side, castle, ep, half;
static uint8_t  ksq[2];
static uint16_t ply;                 /* plies in history (game + search)       */
static uint16_t ply_offset;          /* plies dropped from history             */
static uint16_t fullmove0;
static uint8_t  start_black;
static uint32_t hkey;
static Undo     hist[MC_HIST];

static Mv       ms[MC_MSTACK];
static int16_t  ss[MC_MSTACK];
static int      msp;

static TTE      tt[MC_TT_SIZE];
static uint16_t killers[MC_MAXPLY + 2][2];

static uint32_t zp[12][64], zc[16], zep[8], zside;
static uint8_t  zinit;

static int      level = 3;
static uint32_t rng_state = 0x2545F491u;
static uint32_t (*clock_fn)(void);
static uint32_t clock_limit, clock_t0;

static uint32_t nodes, node_limit;
static uint32_t node_scale = MC_NODE_SCALE;
static int      stop_flag, iter_depth, cur_flags;

uint32_t mc_last_nodes;
uint8_t  mc_last_depth;
int16_t  mc_last_score;
uint16_t mc_ram_bytes;
uint8_t  mc_always_search;   /* analysis: search even when only one legal move exists */

static const int8_t kn_off[8] = { 33, 31, 18, 14, -33, -31, -18, -14 };
static const int8_t k_off[8]  = { 1, -1, 16, -16, 15, -15, 17, -17 };
static const int8_t diag[4]   = { 15, 17, -15, -17 };
static const int8_t orth[4]   = { 1, -1, 16, -16 };

#define ZK(p, s) zp[(((p) >> 7) * 6) + ((p) & 7) - 1][S64(s)]

/* ------------------------------------------------------------------ */
/* Helpers                                                             */
/* ------------------------------------------------------------------ */
static uint32_t xorshift(uint32_t *s)
{
    uint32_t x = *s;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    *s = x;
    return x;
}

static void zobrist_init(void)
{
    uint32_t s = 0x9E3779B9u;
    int i, j;
    for (i = 0; i < 12; i++) for (j = 0; j < 64; j++) zp[i][j] = xorshift(&s);
    for (i = 0; i < 16; i++) zc[i] = xorshift(&s);
    for (i = 0; i < 8; i++) zep[i] = xorshift(&s);
    zside = xorshift(&s);
    zinit = 1;
}

static uint32_t compute_hash(void)
{
    uint32_t k = 0;
    int r, f, sq, p;
    for (r = 0; r < 8; r++) for (f = 0; f < 8; f++) {
        sq = r * 16 + f; p = bd[sq];
        if (p) k ^= ZK(p, sq);
    }
    k ^= zc[castle];
    if (ep != NOEP) k ^= zep[ep & 7];
    if (side) k ^= zside;
    return k;
}

static uint8_t cmask(int sq)
{
    switch (sq) {
    case 0x00: return 15 & ~2;
    case 0x04: return 15 & ~3;
    case 0x07: return 15 & ~1;
    case 0x70: return 15 & ~8;
    case 0x74: return 15 & ~12;
    case 0x77: return 15 & ~4;
    default:   return 15;
    }
}

static int attacked(int sq, int by)
{
    int i, s, d, q;
    int bc = by << 7;

    if (by) {
        s = sq + 15; if (!(s & 0x88) && bd[s] == (0x80 | MC_PAWN)) return 1;
        s = sq + 17; if (!(s & 0x88) && bd[s] == (0x80 | MC_PAWN)) return 1;
    } else {
        s = sq - 15; if (!(s & 0x88) && bd[s] == MC_PAWN) return 1;
        s = sq - 17; if (!(s & 0x88) && bd[s] == MC_PAWN) return 1;
    }
    for (i = 0; i < 8; i++) {
        s = sq + kn_off[i];
        if (!(s & 0x88) && bd[s] == (bc | MC_KNIGHT)) return 1;
        s = sq + k_off[i];
        if (!(s & 0x88) && bd[s] == (bc | MC_KING)) return 1;
    }
    for (i = 0; i < 4; i++) {
        d = diag[i];
        for (s = sq + d; !(s & 0x88); s += d) {
            q = bd[s];
            if (q) { if (q == (bc | MC_BISHOP) || q == (bc | MC_QUEEN)) return 1; break; }
        }
        d = orth[i];
        for (s = sq + d; !(s & 0x88); s += d) {
            q = bd[s];
            if (q) { if (q == (bc | MC_ROOK) || q == (bc | MC_QUEEN)) return 1; break; }
        }
    }
    return 0;
}

static int in_check(int c) { return attacked(ksq[c], c ^ 1); }

/* ------------------------------------------------------------------ */
/* Move generation (pseudo-legal)                                      */
/* ------------------------------------------------------------------ */
static void add(Mv *out, int *n, int from, int to, int promo, int flags)
{
    Mv *m = &out[(*n)++];
    m->from = (uint8_t)from; m->to = (uint8_t)to;
    m->promo = (uint8_t)promo; m->flags = (uint8_t)flags;
}

static void add_promos(Mv *out, int *n, int from, int to, int capf, int caps_only)
{
    add(out, n, from, to, MC_QUEEN, MC_F_PROMO | capf);
    if (caps_only) return;
    add(out, n, from, to, MC_KNIGHT, MC_F_PROMO | capf);
    add(out, n, from, to, MC_ROOK,   MC_F_PROMO | capf);
    add(out, n, from, to, MC_BISHOP, MC_F_PROMO | capf);
}

static int gen(Mv *out, int caps_only)
{
    int n = 0, c = side, r, f, sq, p, t, to, i, q, d, nd;
    const int8_t *dirs;

    for (r = 0; r < 8; r++) for (f = 0; f < 8; f++) {
        sq = r * 16 + f; p = bd[sq];
        if (!p || (p >> 7) != c) continue;
        t = p & 7;

        if (t == MC_PAWN) {
            int fwd = c ? -16 : 16, last = c ? 0 : 7, startr = c ? 6 : 1;
            to = sq + fwd;
            if (!(to & 0x88) && !bd[to]) {
                if ((to >> 4) == last) add_promos(out, &n, sq, to, 0, caps_only);
                else if (!caps_only) {
                    add(out, &n, sq, to, 0, 0);
                    if ((sq >> 4) == startr && !bd[to + fwd])
                        add(out, &n, sq, to + fwd, 0, MC_F_DOUBLE);
                }
            }
            for (i = -1; i <= 1; i += 2) {
                to = sq + fwd + i;
                if (to & 0x88) continue;
                q = bd[to];
                if (q && (q >> 7) != c) {
                    if ((to >> 4) == last) add_promos(out, &n, sq, to, MC_F_CAPTURE, caps_only);
                    else add(out, &n, sq, to, 0, MC_F_CAPTURE);
                } else if (!q && to == ep) {
                    add(out, &n, sq, to, 0, MC_F_CAPTURE | MC_F_EP);
                }
            }
        } else if (t == MC_KNIGHT || t == MC_KING) {
            dirs = (t == MC_KNIGHT) ? kn_off : k_off;
            for (i = 0; i < 8; i++) {
                to = sq + dirs[i];
                if (to & 0x88) continue;
                q = bd[to];
                if (!q) { if (!caps_only) add(out, &n, sq, to, 0, 0); }
                else if ((q >> 7) != c) add(out, &n, sq, to, 0, MC_F_CAPTURE);
            }
            if (t == MC_KING && !caps_only && sq == (c ? 0x74 : 0x04)) {
                int b = c ? 0x70 : 0, o = c ^ 1;
                if ((castle & (c ? 4 : 1)) && !bd[b + 5] && !bd[b + 6] &&
                    !attacked(b + 4, o) && !attacked(b + 5, o))
                    add(out, &n, sq, b + 6, 0, MC_F_CASTLE);
                if ((castle & (c ? 8 : 2)) && !bd[b + 3] && !bd[b + 2] && !bd[b + 1] &&
                    !attacked(b + 4, o) && !attacked(b + 3, o))
                    add(out, &n, sq, b + 2, 0, MC_F_CASTLE);
            }
        } else {
            dirs = (t == MC_BISHOP) ? diag : (t == MC_ROOK) ? orth : k_off;
            nd = (t == MC_QUEEN) ? 8 : 4;
            for (i = 0; i < nd; i++) {
                d = dirs[i];
                for (to = sq + d; !(to & 0x88); to += d) {
                    q = bd[to];
                    if (!q) { if (!caps_only) add(out, &n, sq, to, 0, 0); }
                    else { if ((q >> 7) != c) add(out, &n, sq, to, 0, MC_F_CAPTURE); break; }
                }
            }
        }
    }
    return n;
}

/* ------------------------------------------------------------------ */
/* Make / undo                                                         */
/* ------------------------------------------------------------------ */
static void do_move(Mv m)
{
    Undo *u = &hist[ply];
    int from = m.from, to = m.to, c = side;
    int p = bd[from], cap = bd[to];

    u->m = m; u->castle = castle; u->ep = ep; u->half = half; u->key = hkey;
    if (ep != NOEP) hkey ^= zep[ep & 7];
    hkey ^= zc[castle];
    half++;

    if (m.flags & MC_F_EP) {
        int cs = to + (c ? 16 : -16);
        cap = bd[cs]; bd[cs] = 0; hkey ^= ZK(cap, cs); half = 0;
    } else if (cap) {
        hkey ^= ZK(cap, to); half = 0;
    }
    u->cap = (uint8_t)cap;
    if ((p & 7) == MC_PAWN) half = 0;

    hkey ^= ZK(p, from);
    bd[from] = 0;
    if (m.flags & MC_F_PROMO) p = (c << 7) | m.promo;
    bd[to] = (uint8_t)p;
    hkey ^= ZK(p, to);
    if ((p & 7) == MC_KING) ksq[c] = (uint8_t)to;

    if (m.flags & MC_F_CASTLE) {
        int rf, rt, rook;
        if (to > from) { rf = to + 1; rt = to - 1; } else { rf = to - 2; rt = to + 1; }
        rook = bd[rf]; bd[rt] = (uint8_t)rook; bd[rf] = 0;
        hkey ^= ZK(rook, rf) ^ ZK(rook, rt);
    }

    ep = (m.flags & MC_F_DOUBLE) ? (uint8_t)((from + to) >> 1) : NOEP;
    castle &= cmask(from) & cmask(to);
    hkey ^= zc[castle];
    if (ep != NOEP) hkey ^= zep[ep & 7];
    side ^= 1; hkey ^= zside; ply++;
}

static void undo(void)
{
    Undo *u = &hist[--ply];
    Mv m = u->m;
    int c, p;

    side ^= 1; c = side;
    castle = u->castle; ep = u->ep; half = u->half; hkey = u->key;
    if (m.flags & MF_NULL) return;

    p = bd[m.to];
    if (m.flags & MC_F_PROMO) p = (c << 7) | MC_PAWN;
    bd[m.from] = (uint8_t)p;
    bd[m.to] = 0;
    if (m.flags & MC_F_EP) bd[m.to + (c ? 16 : -16)] = u->cap;
    else bd[m.to] = u->cap;
    if (m.flags & MC_F_CASTLE) {
        int rf, rt;
        if (m.to > m.from) { rf = m.to + 1; rt = m.to - 1; } else { rf = m.to - 2; rt = m.to + 1; }
        bd[rf] = bd[rt]; bd[rt] = 0;
    }
    if ((p & 7) == MC_KING) ksq[c] = m.from;
}

static void do_null(void)
{
    Undo *u = &hist[ply];
    Mv m; m.from = m.to = m.promo = 0; m.flags = MF_NULL;
    u->m = m; u->castle = castle; u->ep = ep; u->half = half; u->key = hkey; u->cap = 0;
    if (ep != NOEP) hkey ^= zep[ep & 7];
    ep = NOEP; half++;
    side ^= 1; hkey ^= zside; ply++;
}

static int gen_legal(Mv *out)
{
    int n = gen(out, 0), i, j = 0, c = side;
    for (i = 0; i < n; i++) {
        Mv m = out[i];
        do_move(m);
        if (!attacked(ksq[c], c ^ 1)) out[j++] = m;
        undo();
    }
    return j;
}

static int has_legal_move(void)
{
    int base = msp, n, i, c = side, found = 0;
    if (msp + 256 > MC_MSTACK) return 1;
    n = gen(&ms[base], 0);
    msp += n;
    for (i = 0; i < n && !found; i++) {
        do_move(ms[base + i]);
        if (!attacked(ksq[c], c ^ 1)) found = 1;
        undo();
    }
    msp = base;
    return found;
}

static int repetition(void)
{
    int i, lim = (int)ply - (int)half;
    if (lim < 0) lim = 0;
    for (i = (int)ply - 2; i >= lim; i -= 2)
        if (hist[i].key == hkey) return 1;
    return 0;
}

/* ------------------------------------------------------------------ */
/* Evaluation (centipawns, side-to-move view)                          */
/* ------------------------------------------------------------------ */
static const int16_t matval[7] = { 0, 100, 320, 330, 500, 900, 0 };

/* tables are written from white's point of view, rank 8 first */
static const int8_t pst_p[64] = {
      0,  0,  0,  0,  0,  0,  0,  0,
     50, 50, 50, 50, 50, 50, 50, 50,
     10, 10, 20, 30, 30, 20, 10, 10,
      5,  5, 10, 25, 25, 10,  5,  5,
      0,  0,  0, 20, 20,  0,  0,  0,
      5, -5,-10,  0,  0,-10, -5,  5,
      5, 10, 10,-20,-20, 10, 10,  5,
      0,  0,  0,  0,  0,  0,  0,  0 };
static const int8_t pst_n[64] = {
    -50,-40,-30,-30,-30,-30,-40,-50,
    -40,-20,  0,  0,  0,  0,-20,-40,
    -30,  0, 10, 15, 15, 10,  0,-30,
    -30,  5, 15, 20, 20, 15,  5,-30,
    -30,  0, 15, 20, 20, 15,  0,-30,
    -30,  5, 10, 15, 15, 10,  5,-30,
    -40,-20,  0,  5,  5,  0,-20,-40,
    -50,-40,-30,-30,-30,-30,-40,-50 };
static const int8_t pst_b[64] = {
    -20,-10,-10,-10,-10,-10,-10,-20,
    -10,  0,  0,  0,  0,  0,  0,-10,
    -10,  0,  5, 10, 10,  5,  0,-10,
    -10,  5,  5, 10, 10,  5,  5,-10,
    -10,  0, 10, 10, 10, 10,  0,-10,
    -10, 10, 10, 10, 10, 10, 10,-10,
    -10,  5,  0,  0,  0,  0,  5,-10,
    -20,-10,-10,-10,-10,-10,-10,-20 };
static const int8_t pst_r[64] = {
      0,  0,  0,  0,  0,  0,  0,  0,
      5, 10, 10, 10, 10, 10, 10,  5,
     -5,  0,  0,  0,  0,  0,  0, -5,
     -5,  0,  0,  0,  0,  0,  0, -5,
     -5,  0,  0,  0,  0,  0,  0, -5,
     -5,  0,  0,  0,  0,  0,  0, -5,
     -5,  0,  0,  0,  0,  0,  0, -5,
      0,  0,  0,  5,  5,  0,  0,  0 };
static const int8_t pst_q[64] = {
    -20,-10,-10, -5, -5,-10,-10,-20,
    -10,  0,  0,  0,  0,  0,  0,-10,
    -10,  0,  5,  5,  5,  5,  0,-10,
     -5,  0,  5,  5,  5,  5,  0, -5,
      0,  0,  5,  5,  5,  5,  0, -5,
    -10,  5,  5,  5,  5,  5,  0,-10,
    -10,  0,  5,  0,  0,  0,  0,-10,
    -20,-10,-10, -5, -5,-10,-10,-20 };
static const int8_t pst_k[64] = {
    -30,-40,-40,-50,-50,-40,-40,-30,
    -30,-40,-40,-50,-50,-40,-40,-30,
    -30,-40,-40,-50,-50,-40,-40,-30,
    -30,-40,-40,-50,-50,-40,-40,-30,
    -20,-30,-30,-40,-40,-30,-30,-20,
    -10,-20,-20,-20,-20,-20,-20,-10,
     20, 20,  0,  0,  0,  0, 20, 20,
     20, 30, 10,  0,  0, 10, 30, 20 };
static const int8_t pst_ke[64] = {
    -50,-40,-30,-20,-20,-30,-40,-50,
    -30,-20,-10,  0,  0,-10,-20,-30,
    -30,-10, 20, 30, 30, 20,-10,-30,
    -30,-10, 30, 40, 40, 30,-10,-30,
    -30,-10, 30, 40, 40, 30,-10,-30,
    -30,-10, 20, 30, 30, 20,-10,-30,
    -30,-30,  0,  0,  0,  0,-30,-30,
    -50,-30,-30,-30,-30,-30,-30,-50 };
static const int8_t *const pst[7] = { 0, pst_p, pst_n, pst_b, pst_r, pst_q, pst_k };

static const int8_t mob_w[7] = { 0, 0, 4, 3, 2, 1, 0 };
static const int8_t passed_bonus[8] = { 0, 5, 10, 20, 35, 60, 100, 0 };

#define IS_CENTER(s) ((unsigned)(((s) >> 4) - 3) < 2u && (unsigned)(((s) & 7) - 3) < 2u)

/* mobility + centre control for N,B,R,Q */
static int mobility(int sq, int t, int c)
{
    int cnt = 0, i, d, to, q, nd;
    const int8_t *dirs;

    if (t == MC_KNIGHT) {
        for (i = 0; i < 8; i++) {
            to = sq + kn_off[i];
            if (to & 0x88) continue;
            q = bd[to];
            if (!q || (q >> 7) != c) { cnt += mob_w[t]; if (IS_CENTER(to)) cnt += 2; }
        }
        return cnt;
    }
    dirs = (t == MC_BISHOP) ? diag : (t == MC_ROOK) ? orth : k_off;
    nd = (t == MC_QUEEN) ? 8 : 4;
    for (i = 0; i < nd; i++) {
        d = dirs[i];
        for (to = sq + d; !(to & 0x88); to += d) {
            q = bd[to];
            if (!q || (q >> 7) != c) { cnt += mob_w[t]; if (IS_CENTER(to)) cnt += 2; }
            if (q) break;
        }
    }
    return cnt;
}

static int king_shield(int c)
{
    int k = ksq[c], fwd = c ? -16 : 16, own = (c << 7) | MC_PAWN, df, s, v = 0;
    for (df = -1; df <= 1; df++) {
        s = k + fwd + df;
        if (s & 0x88) continue;
        if (bd[s] == own) v += 10;
        else if (!((s + fwd) & 0x88) && bd[s + fwd] == own) v += 5;
    }
    return v;
}

static int eval(int full)
{
    int sc[2] = { 0, 0 }, np[2] = { 0, 0 };
    uint8_t pl[2][8], pn[2] = { 0, 0 };
    uint8_t pcnt[2][8];
    int8_t wmin[8], bmax[8];
    int heavy = 0, minor = 0;
    int r, f, sq, p, t, c, idx, v, endg, s;

    memset(pcnt, 0, sizeof pcnt);
    for (f = 0; f < 8; f++) { wmin[f] = 8; bmax[f] = -1; }

    for (r = 0; r < 8; r++) for (f = 0; f < 8; f++) {
        sq = r * 16 + f; p = bd[sq];
        if (!p) continue;
        t = p & 7;
        if (t == MC_KING) continue;
        c = p >> 7;
        idx = S64(sq); if (!c) idx ^= 56;
        v = matval[t] + pst[t][idx];
        if (t == MC_PAWN) {
            if (pn[c] < 8) pl[c][pn[c]++] = (uint8_t)sq;
            pcnt[c][f]++;
            if (!c) { if (r < wmin[f]) wmin[f] = (int8_t)r; }
            else    { if (r > bmax[f]) bmax[f] = (int8_t)r; }
        } else {
            np[c] += matval[t];
            if (t == MC_KNIGHT || t == MC_BISHOP) minor++; else heavy++;
            if (full) v += mobility(sq, t, c);
        }
        sc[c] += v;
    }

    if (!pn[0] && !pn[1] && !heavy && minor <= 1) return 0;   /* insufficient material */

    endg = (np[0] + np[1] <= 2600);
    for (c = 0; c < 2; c++) {
        idx = S64(ksq[c]); if (!c) idx ^= 56;
        sc[c] += endg ? pst_ke[idx] : pst_k[idx];
        if (full && !endg) sc[c] += king_shield(c);
    }

    if (full) {
        for (c = 0; c < 2; c++) {
            int i;
            for (i = 0; i < pn[c]; i++) {
                int ff, ok = 1, rr;
                sq = pl[c][i]; f = sq & 7; r = sq >> 4;
                if (pcnt[c][f] > 1) sc[c] -= 8;                          /* doubled   */
                if ((f == 0 || !pcnt[c][f - 1]) && (f == 7 || !pcnt[c][f + 1]))
                    sc[c] -= 12;                                         /* isolated  */
                for (ff = f - 1; ff <= f + 1; ff++) {                    /* passed    */
                    if (ff < 0 || ff > 7) continue;
                    if (!c) { if (bmax[ff] > r) ok = 0; }
                    else    { if (wmin[ff] < r) ok = 0; }
                }
                if (ok) {
                    rr = c ? 7 - r : r;
                    sc[c] += passed_bonus[rr] * (endg ? 2 : 1);
                }
            }
        }
    }
    s = sc[0] - sc[1];
    return side ? -s : s;
}

/* ------------------------------------------------------------------ */
/* Search                                                              */
/* ------------------------------------------------------------------ */
typedef struct { uint8_t depth, flags, noise; uint16_t nodes; } Level;
/* node budgets are x10 (see get_ai_move): tune on real hardware so that level 5 <= 5 s */
#ifndef MC_LEVEL_TABLE
#define MC_LEVEL_TABLE \
    { 2, 0,                                                            30, 150  }, \
    { 3, F_ORDER,                                                       0, 400  }, \
    { 4, F_ORDER | F_QUIESCE | F_FULLEVAL,                              0, 800  }, \
    { 6, F_ORDER | F_QUIESCE | F_FULLEVAL | F_TT | F_KILLER,            0, 1500 }, \
    { 12, F_ORDER | F_QUIESCE | F_FULLEVAL | F_TT | F_KILLER | F_NULL,  0, 2500 }, \
    { 30, F_ORDER | F_QUIESCE | F_FULLEVAL | F_TT | F_KILLER | F_NULL,  0, 2500 }
#endif
static const Level levels[6] = { MC_LEVEL_TABLE };

static int to_tt(int s, int sply)   { return s > MATE_BOUND ? s + sply : s < -MATE_BOUND ? s - sply : s; }
static int from_tt(int s, int sply) { return s > MATE_BOUND ? s - sply : s < -MATE_BOUND ? s + sply : s; }

static void check_stop(void)
{
    if (iter_depth > 1 && nodes >= node_limit) stop_flag = 1;
    if (clock_fn && !(nodes & 1) && (uint32_t)(clock_fn() - clock_t0) > clock_limit) stop_flag = 1;
}

/* ordering scores: TT move > captures (MVV-LVA) > promotions > killers > quiet */
static void score_moves(int base, int n, int ttfrom, int ttto, int sply, int flags)
{
    int i;
    for (i = 0; i < n; i++) {
        Mv m = ms[base + i];
        int s = 0;
        if (m.flags & MC_F_CAPTURE) {
            int victim = (m.flags & MC_F_EP) ? MC_PAWN : (bd[m.to] & 7);
            s = 10000 + victim * 16 + (7 - (bd[m.from] & 7));
        } else if (flags & F_KILLER) {
            uint16_t k = (uint16_t)((m.from << 8) | m.to);
            if (sply < MC_MAXPLY) {
                if (killers[sply][0] == k) s = 6000;
                else if (killers[sply][1] == k) s = 5900;
            }
        }
        if (m.flags & MC_F_PROMO) s += (m.promo == MC_QUEEN) ? 9000 : 100;
        if (m.from == ttfrom && m.to == ttto) s = 30000;
        ss[base + i] = (int16_t)s;
    }
}

static void pick(int base, int n, int i)
{
    int j, b = i;
    int16_t bs = ss[base + i];
    for (j = i + 1; j < n; j++) if (ss[base + j] > bs) { bs = ss[base + j]; b = j; }
    if (b != i) {
        Mv tm = ms[base + i]; ms[base + i] = ms[base + b]; ms[base + b] = tm;
        ss[base + b] = ss[base + i]; ss[base + i] = bs;
    }
}

static int quiesce(int alpha, int beta, int sply)
{
    int stand, base, n, i, c = side, sc;

    nodes++; check_stop();
    if (stop_flag) return 0;
    stand = eval(cur_flags & F_FULLEVAL);
    if (sply >= MC_MAXPLY || msp + 256 > MC_MSTACK) return stand;
    if (stand >= beta) return stand;
    if (stand > alpha) alpha = stand;

    base = msp;
    n = gen(&ms[base], 1);
    msp += n;
    score_moves(base, n, -1, -1, sply, 0);
    for (i = 0; i < n; i++) {
        pick(base, n, i);
        do_move(ms[base + i]);
        if (attacked(ksq[c], c ^ 1)) { undo(); continue; }
        sc = -quiesce(-beta, -alpha, sply + 1);
        undo();
        if (stop_flag) { msp = base; return 0; }
        if (sc > stand) { stand = sc; if (sc > alpha) { alpha = sc; if (alpha >= beta) break; } }
    }
    msp = base;
    return stand;
}

static int has_pieces(int c)
{
    int r, f, p;
    for (r = 0; r < 8; r++) for (f = 0; f < 8; f++) {
        p = bd[r * 16 + f];
        if (p && (p >> 7) == c && (p & 7) != MC_PAWN && (p & 7) != MC_KING) return 1;
    }
    return 0;
}

static int search(int depth, int alpha, int beta, int sply, int nullok)
{
    int incheck, base, n, i, legal = 0, best = -INF, c = side, sc, alpha0 = alpha;
    int ttfrom = -1, ttto = -1, flags = cur_flags;
    Mv bestm; TTE *e = 0;

    nodes++; check_stop();
    if (stop_flag) return 0;
    if (sply > 0 && (half >= 100 || repetition())) return 0;
    if (sply >= MC_MAXPLY || msp + 256 > MC_MSTACK) return eval(flags & F_FULLEVAL);

    incheck = in_check(c);
    if (incheck && sply < MC_MAXPLY - 8) depth++;
    if (depth <= 0) return (flags & F_QUIESCE) ? quiesce(alpha, beta, sply) : eval(flags & F_FULLEVAL);

    bestm.from = bestm.to = bestm.promo = bestm.flags = 0;

    if (flags & F_TT) {
        e = &tt[hkey & (MC_TT_SIZE - 1)];
        if (e->chk == (uint16_t)(hkey >> 16) && e->flag) {
            ttfrom = e->from; ttto = e->to;
            if (e->depth >= depth && sply > 0) {
                sc = from_tt(e->score, sply);
                if (e->flag == 1) return sc;                       /* exact */
                if (e->flag == 2 && sc >= beta) return sc;         /* lower */
                if (e->flag == 3 && sc <= alpha) return sc;        /* upper */
            }
        }
    }

    if ((flags & F_NULL) && nullok && !incheck && depth >= 3 && beta < MATE_BOUND && has_pieces(c)) {
        do_null();
        sc = -search(depth - 3, -beta, -beta + 1, sply + 1, 0);
        undo();
        if (stop_flag) return 0;
        if (sc >= beta) return beta;
    }

    base = msp;
    n = gen(&ms[base], 0);
    msp += n;
    if (flags & F_ORDER) score_moves(base, n, ttfrom, ttto, sply, flags);
    else for (i = 0; i < n; i++) ss[base + i] = 0;

    for (i = 0; i < n; i++) {
        Mv m;
        if (flags & F_ORDER) pick(base, n, i);
        m = ms[base + i];
        do_move(m);
        if (attacked(ksq[c], c ^ 1)) { undo(); continue; }
        legal++;
        sc = -search(depth - 1, -beta, -alpha, sply + 1, 1);
        undo();
        if (stop_flag) { msp = base; return 0; }
        if (sc > best) {
            best = sc; bestm = m;
            if (sc > alpha) {
                alpha = sc;
                if (alpha >= beta) {
                    if ((flags & F_KILLER) && !(m.flags & MC_F_CAPTURE) && sply < MC_MAXPLY) {
                        uint16_t k = (uint16_t)((m.from << 8) | m.to);
                        if (killers[sply][0] != k) { killers[sply][1] = killers[sply][0]; killers[sply][0] = k; }
                    }
                    break;
                }
            }
        }
    }
    msp = base;

    if (!legal) return incheck ? -MATE + sply : 0;

    if (e) {
        e->chk = (uint16_t)(hkey >> 16);
        e->score = (int16_t)to_tt(best, sply);
        e->depth = (uint8_t)depth;
        e->flag = (best <= alpha0) ? 3 : (best >= beta) ? 2 : 1;
        e->from = bestm.from; e->to = bestm.to;
    }
    return best;
}

/* ------------------------------------------------------------------ */
/* Public API                                                          */
/* ------------------------------------------------------------------ */
static void sq_to_pub(Mv m, MC_Move *o)
{
    o->from = (uint8_t)S64(m.from); o->to = (uint8_t)S64(m.to);
    o->promo = m.promo; o->flags = m.flags;
}

int mc_set_fen(const char *fen)
{
    static const char names[] = "PNBRQK";
    int r = 7, f = 0, i, v;

    memset(bd, 0, sizeof bd);
    castle = 0; ep = NOEP; half = 0; ply = 0; ply_offset = 0; fullmove0 = 1; msp = 0;
    ksq[0] = ksq[1] = MC_NONE;

    for (; *fen && *fen != ' '; fen++) {
        char ch = *fen;
        if (ch == '/') { r--; f = 0; }
        else if (ch >= '1' && ch <= '8') f += ch - '0';
        else {
            int black = (ch >= 'a'), up = black ? ch - 32 : ch, idx = -1;
            for (i = 0; i < 6; i++) if (names[i] == up) idx = i;
            if (idx < 0 || r < 0 || f > 7) return 0;
            bd[r * 16 + f] = (uint8_t)((black << 7) | (idx + 1));
            if (idx == 5) ksq[black] = (uint8_t)(r * 16 + f);
            f++;
        }
    }
    if (ksq[0] == MC_NONE || ksq[1] == MC_NONE) return 0;
    while (*fen == ' ') fen++;
    side = (*fen == 'b') ? 1 : 0;
    while (*fen && *fen != ' ') fen++;
    while (*fen == ' ') fen++;
    for (; *fen && *fen != ' '; fen++) {
        if (*fen == 'K') castle |= 1; else if (*fen == 'Q') castle |= 2;
        else if (*fen == 'k') castle |= 4; else if (*fen == 'q') castle |= 8;
    }
    while (*fen == ' ') fen++;
    if (*fen && *fen != '-' && fen[1]) {
        int ef = fen[0] - 'a', er = fen[1] - '1';
        if (ef >= 0 && ef < 8 && er >= 0 && er < 8) ep = (uint8_t)(er * 16 + ef);
    }
    while (*fen && *fen != ' ') fen++;
    while (*fen == ' ') fen++;
    v = 0; while (*fen >= '0' && *fen <= '9') v = v * 10 + (*fen++ - '0');
    half = (uint8_t)(v > 255 ? 255 : v);
    while (*fen == ' ') fen++;
    v = 0; while (*fen >= '0' && *fen <= '9') v = v * 10 + (*fen++ - '0');
    if (v > 0) fullmove0 = (uint16_t)v;

    start_black = side;
    if (!zinit) zobrist_init();
    hkey = compute_hash();
    return 1;
}

void mc_set_level(int l)
{
    level = l < 1 ? 1 : l > 6 ? 6 : l;
}

void mc_set_node_scale(uint32_t scale) { node_scale = scale ? scale : 1; }

void mc_seed(uint32_t seed) { rng_state = seed ? seed : 0x2545F491u; }

void mc_set_clock(uint32_t (*fn)(void), uint32_t limit_ticks)
{
    clock_fn = fn; clock_limit = limit_ticks;
}

void init_engine(int l)
{
    if (!zinit) zobrist_init();
    mc_set_level(l);
    memset(tt, 0, sizeof tt);
    memset(killers, 0, sizeof killers);
    mc_set_fen("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
    mc_last_nodes = 0; mc_last_depth = 0; mc_last_score = 0;
    mc_ram_bytes = (uint16_t)(sizeof bd + sizeof hist + sizeof ms + sizeof ss + sizeof tt +
                              sizeof killers + sizeof zp + sizeof zc + sizeof zep);
}

int make_move(int from, int to, int promo)
{
    int base = msp, n, i, f88, t88, need = 0, res = MC_ILLEGAL;
    if (from < 0 || from > 63 || to < 0 || to > 63) return MC_ILLEGAL;
    f88 = S88(from); t88 = S88(to);

    n = gen_legal(&ms[base]);
    for (i = 0; i < n; i++) {
        Mv m = ms[base + i];
        if (m.from != f88 || m.to != t88) continue;
        if (m.flags & MC_F_PROMO) {
            if (promo < MC_KNIGHT || promo > MC_QUEEN) { need = 1; continue; }
            if (m.promo != promo) continue;
        }
        if (ply >= MC_HIST_GAME) {                       /* drop oldest 32 plies */
            memmove(hist, hist + 32, (mc_size_t)(ply - 32) * sizeof(Undo));
            ply -= 32; ply_offset += 32;
        }
        do_move(m);
        res = MC_OK;
        break;
    }
    if (res == MC_ILLEGAL && need) res = MC_NEED_PROMO;
    msp = base;
    return res;
}

int undo_move(void)
{
    if (!ply) return 0;
    undo();
    return 1;
}

int undo_move_pair(void)
{
    if (ply < 2) return 0;
    undo(); undo();
    return 1;
}

MC_Move get_ai_move(void)
{
    const Level *L = &levels[level - 1];
    MC_Move out;
    int base = msp, n, i, d, bi, alpha, sc, best_sc = 0;
    Mv best;

    out.from = out.to = MC_NONE; out.promo = 0; out.flags = 0;
    best.from = best.to = best.promo = best.flags = 0;

    n = gen_legal(&ms[base]);
    msp += n;
    mc_last_nodes = 0; mc_last_depth = 0; mc_last_score = 0;
    if (n == 0) { msp = base; return out; }

    cur_flags = L->flags;
    /* with a clock installed the time limit governs the search; the node budget is the fallback */
    nodes = 0; node_limit = clock_fn ? 0xFFFFFFFFu : (uint32_t)L->nodes * 10u * node_scale;
    stop_flag = 0; iter_depth = 1;
    clock_t0 = clock_fn ? clock_fn() : 0;
    memset(killers, 0, sizeof killers);
    for (i = 0; i < n; i++) ss[base + i] = 0;
    best = ms[base];

    if (n > 1 || mc_always_search) {
        for (d = 1; d <= L->depth; d++) {
            iter_depth = d;
            alpha = -INF; bi = -1; sc = -INF; best_sc = -INF;
            for (i = 0; i < n; i++) {
                do_move(ms[base + i]);
                if (L->noise) sc = -search(d - 1, -INF, INF, 1, 1);
                else          sc = -search(d - 1, -INF, -alpha, 1, 1);
                undo();
                if (stop_flag) break;
                if (L->noise)
                    sc += (int)(xorshift(&rng_state) % (2u * L->noise + 1u)) - L->noise;
                if (sc > best_sc) { best_sc = sc; bi = i; if (!L->noise && sc > alpha) alpha = sc; }
            }
            if (stop_flag && (d > 1 || bi < 0)) break;
            best = ms[base + bi];
            mc_last_depth = (uint8_t)d; mc_last_score = (int16_t)best_sc;
            if (bi > 0) { Mv t = ms[base]; ms[base] = ms[base + bi]; ms[base + bi] = t; }
            if (best_sc >= MATE_BOUND || best_sc <= -MATE_BOUND) break;
            if (stop_flag) break;
        }
    }
    mc_last_nodes = nodes;
    msp = base;
    sq_to_pub(best, &out);
    return out;
}

int is_check(void) { return in_check(side); }
int is_checkmate(void) { return in_check(side) && !has_legal_move(); }
int is_stalemate(void) { return !in_check(side) && !has_legal_move(); }

int is_draw(void)
{
    int r, f, p, minor = 0, i, cnt = 0, lim;
    if (half >= 100) return 1;
    lim = (int)ply - (int)half; if (lim < 0) lim = 0;
    for (i = (int)ply - 2; i >= lim; i -= 2) if (hist[i].key == hkey) cnt++;
    if (cnt >= 2) return 1;
    for (r = 0; r < 8; r++) for (f = 0; f < 8; f++) {
        p = bd[r * 16 + f] & 7;
        if (p == MC_PAWN || p == MC_ROOK || p == MC_QUEEN) return 0;
        if (p == MC_KNIGHT || p == MC_BISHOP) minor++;
    }
    return minor <= 1;
}

int game_status(void)
{
    int chk = in_check(side), any = has_legal_move();
    if (!any) return chk ? MC_ST_MATE : MC_ST_STALEMATE;
    if (is_draw()) return MC_ST_DRAW;
    return chk ? MC_ST_CHECK : MC_ST_PLAY;
}

MC_LastMove get_last_move(void)
{
    MC_LastMove l;
    l.from = l.to = 0; l.valid = 0;
    if (ply && !(hist[ply - 1].m.flags & MF_NULL)) {
        l.from = (uint8_t)S64(hist[ply - 1].m.from);
        l.to = (uint8_t)S64(hist[ply - 1].m.to);
        l.valid = 1;
    }
    return l;
}

int get_legal_moves(MC_Move *out)
{
    int base = msp, n, i;
    n = gen_legal(&ms[base]);
    for (i = 0; i < n; i++) sq_to_pub(ms[base + i], &out[i]);
    msp = base;
    return n;
}

int get_piece(int sq) { return (sq < 0 || sq > 63) ? 0 : bd[S88(sq)]; }
int side_to_move(void) { return side; }
int move_number(void) { return fullmove0 + (ply_offset + ply + start_black) / 2; }

/* ---- testing ---- */
static uint32_t perft_rec(int depth)
{
    int base = msp, n, i, c = side;
    uint32_t cnt = 0;
    if (depth == 0) return 1;
    n = gen(&ms[base], 0);
    msp += n;
    for (i = 0; i < n; i++) {
        do_move(ms[base + i]);
        if (!attacked(ksq[c], c ^ 1)) cnt += (depth == 1) ? 1u : perft_rec(depth - 1);
        undo();
    }
    msp = base;
    return cnt;
}

uint32_t mc_perft(int depth) { return perft_rec(depth); }
uint32_t mc_hash(void) { return hkey; }
uint32_t mc_hash_recompute(void) { return compute_hash(); }
