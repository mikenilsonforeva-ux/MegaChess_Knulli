/*
 * MegaChess - Sega Mega Drive front end (320x224, plane A = pieces + text, plane B = square colours).
 * D-pad: move cursor   A: select / move   B: cancel   C: undo (your move + computer's reply)
 * Start: back to menu.  Menu: Up/Down choose item, Left/Right change value, Start/A begin.
 */
#include "megachess.h"
#include "assets.h"
#include "puzzles.h"
#include <stdint.h>

extern volatile uint32_t vblank_count;

/* ------------------------------------------------------------------ VDP */
#define VDP_DATA  (*(volatile uint16_t *)0xC00000)
#define VDP_DATAL (*(volatile uint32_t *)0xC00000)
#define VDP_CTRL  (*(volatile uint16_t *)0xC00004)
#define VDP_CTRLL (*(volatile uint32_t *)0xC00004)

#define NT_A 0xC000u
#define NT_B 0xE000u
#define T_FONT   1                 /* 75 glyph tiles: 1..75 */
#define T_PIECE  80                /* 3 styles x 2 sides x 6*9 tiles: set (2*style+side) at 80 + 60*set */
#define T_SOLID  450               /* solid colour tiles 200+n (n=1..9) */

#define PAL_WHITE 0
#define PAL_BLACK 1
#define PAL_BOARD 2
#define PAL_YELLOW 3

#define RGB(r, g, b) ((uint16_t)(((b) << 8) | ((g) << 4) | (r)))

static void vdp_reg(int r, int v) { VDP_CTRL = (uint16_t)(0x8000 | (r << 8) | v); }
static void vram_addr(uint32_t a) { VDP_CTRLL = ((0x4000UL | (a & 0x3FFF)) << 16) | ((a >> 14) & 3); }
static void cram_addr(uint32_t a) { VDP_CTRLL = (0xC0000000UL) | (a << 16); }

static void wait_frames(uint32_t n)
{
    uint32_t t = vblank_count + n;
    while ((int32_t)(vblank_count - t) < 0) { }
}

__attribute__((naked)) static void enable_ints(void)
{
    __asm__ volatile(".short 0x46FC\n\t.short 0x2500\n\t.short 0x4E75\n");
}

/* ------------------------------------------------------------------ pad */
#define PAD_UP 1
#define PAD_DOWN 2
#define PAD_LEFT 4
#define PAD_RIGHT 8
#define PAD_B 0x10
#define PAD_C 0x20
#define PAD_A 0x40
#define PAD_START 0x80

static uint8_t pad_read(void)
{
    volatile uint8_t *d = (volatile uint8_t *)0xA10003;
    uint8_t a, b, r;
    *d = 0x40; (void)*d; (void)*d; a = *d;
    *d = 0x00; (void)*d; (void)*d; b = *d;
    r = (uint8_t)(~a & 0x3F);
    if (!(b & 0x10)) r |= PAD_A;
    if (!(b & 0x20)) r |= PAD_START;
    return r;
}

static uint8_t pad_prev;
static uint8_t pad_pressed(void)
{
    uint8_t n = pad_read();
    uint8_t p = (uint8_t)(n & ~pad_prev);
    pad_prev = n;
    return p;
}

/* ------------------------------------------------------------------ text */
enum {
    T_TITLE, T_LEVEL, T_LANG, T_SIDE, T_WHITE_M, T_BLACK_M, T_STARTG, T_YOURMOVE, T_THINK, T_CHECK,
    T_WIN, T_LOSE, T_MATE, T_STALE, T_DRAW, T_LAST, T_PROMO, T_WHITE_S, T_BLACK_S,
    T_H_A, T_H_B, T_H_C, T_H_S, T_M_H1, T_M_H2, T_LANGNAME, T_PIECES, T_ST0, T_ST1, T_DEPTH, T_NOW, T_ST2, T_MODE, T_MODE0, T_MODE1, T_PUZZLE, T_MATEIN, T_CORRECT, T_WRONG, T_NEXT, T_H_C2, T_PNUM, T_BEST, T_B1, T_B2, T_B3, T_COUNT
};

static const char *const txt[2][T_COUNT] = {
    { "MEGACHESS", "LEVEL", "LANGUAGE", "PLAY AS", "WHITE", "BLACK", "START GAME", "YOUR MOVE", "THINKING",
      "CHECK!", "YOU WIN!", "YOU LOSE", "CHECKMATE", "STALEMATE", "DRAW", "LAST MOVE", "PROMOTE TO",
      "WHITE", "BLACK", "A SELECT", "B CANCEL/VIEW", "C UNDO", "START MENU", "D-PAD: CHOOSE", "START: PLAY",
      "ENGLISH", "PIECES", "MODERN", "TRADITIONAL", "DEPTH", "A/C: MOVE NOW",
      "SIMPLE", "MODE", "GAME", "PUZZLES", "PUZZLE", "MATE IN", "CORRECT!", "WRONG MOVE", "A/C: NEXT", "C RESTART", "NUMBER",
      "ПАВЛОВ ВЛАДИМИР - ТЫ ЛУЧШИЙ!", "ПАВЛОВ", "ВЛАДИМИР -", "ТЫ ЛУЧШИЙ!" },
    { "MEGACHESS", "УРОВЕНЬ", "ЯЗЫК", "ИГРАТЬ", "БЕЛЫМИ", "ЧЕРНЫМИ", "НАЧАТЬ ИГРУ", "ВАШ ХОД", "ДУМАЮ",
      "ШАХ!", "ВЫ ПОБЕДИЛИ!", "ВЫ ПРОИГРАЛИ", "МАТ", "ПАТ", "НИЧЬЯ", "ПОСЛЕДНИЙ ХОД", "ПРЕВРАЩЕНИЕ",
      "БЕЛЫЕ", "ЧЕРНЫЕ", "A ВЫБОР", "B ОТМЕНА/ВИД", "C ВЕРНУТЬ", "START МЕНЮ", "СТРЕЛКИ: ВЫБОР", "START: ИГРА",
      "РУССКИЙ", "ФИГУРЫ", "СОВРЕМЕННЫЕ", "ТРАДИЦИОННЫЕ", "ГЛУБИНА", "A/C: ХОДИ!",
      "ПРОСТЫЕ", "РЕЖИМ", "ИГРА", "ЗАДАЧИ", "ЗАДАЧА", "МАТ В", "ВЕРНО!", "НЕВЕРНО", "A/C: ДАЛЬШЕ", "C СНАЧАЛА", "НОМЕР",
      "ПАВЛОВ ВЛАДИМИР - ТЫ ЛУЧШИЙ!", "ПАВЛОВ", "ВЛАДИМИР -", "ТЫ ЛУЧШИЙ!" }
};

static int lang = 1;   /* 0 = English, 1 = Russian (default) */
#define TX(id) (txt[lang][id])

static void nt_put(uint32_t base, int x, int y, uint16_t word)
{
    vram_addr(base + (uint32_t)((y * 64 + x) * 2));
    VDP_DATA = word;
}

static int glyph_of(const uint8_t **ps)
{
    const uint8_t *s = *ps;
    unsigned c = *s++;
    int g;
    if (c >= 0xD0 && c <= 0xD1 && *s) {
        unsigned n = *s++;
        unsigned u = (c == 0xD0) ? (0x400u + (n - 0x80u)) : (0x440u + (n - 0x80u));
        if (u == 0x401) u = 0x415;                       /* Ё -> Е */
        if (u >= 0x430) u -= 0x20;                       /* lower -> upper */
        g = (u >= 0x410 && u <= 0x42F) ? cyr_glyph[u - 0x410] : GLYPH_SPACE;
    } else if (c >= 32 && c < 128) {
        g = ascii_glyph[c - 32];
    } else {
        g = GLYPH_SPACE;
    }
    *ps = s;
    return g;
}

static void draw_text(int x, int y, const char *str, int pal)
{
    const uint8_t *s = (const uint8_t *)str;
    vram_addr(NT_A + (uint32_t)((y * 64 + x) * 2));
    while (*s) {
        int g = glyph_of(&s);
        VDP_DATA = (uint16_t)((pal << 13) | (g ? T_FONT + g - 1 + 0 : 0) );
        if (g) { /* glyph 0 is the space: tile 0 */ }
    }
}

static void clear_text(int x, int y, int n)
{
    int i;
    vram_addr(NT_A + (uint32_t)((y * 64 + x) * 2));
    for (i = 0; i < n; i++) VDP_DATA = 0;
}

static int text_len(const char *str)
{
    const uint8_t *s = (const uint8_t *)str;
    int n = 0;
    while (*s) { glyph_of(&s); n++; }
    return n;
}

static void draw_text_c(int y, const char *str, int pal)
{
    int n = text_len(str);
    draw_text((40 - n) / 2, y, str, pal);
}

static void draw_num(int x, int y, uint32_t v, int digits, int pal)
{
    int i;
    char b[12];
    for (i = digits - 1; i >= 0; i--) { b[i] = (char)('0' + v % 10); v /= 10; }
    b[digits] = 0;
    draw_text(x, y, b, pal);
}

/* ------------------------------------------------------------------ video init */
static void load_tiles(void)
{
    int g, i, p, t, n, st;
    /* glyph g (1..) -> tile T_FONT+g-1 ; glyph 0 (space) = tile 0 (blank) */
    vram_addr(0);
    for (i = 0; i < 8; i++) VDP_DATAL = 0;
    for (g = 1; g < N_GLYPH; g++) {
        for (i = 0; i < 8; i++) {
            uint8_t b = font_rows[g][i];
            uint32_t w = 0;
            int x;
            for (x = 0; x < 8; x++) if (b & (0x80 >> x)) w |= 1UL << (4 * (7 - x));
            VDP_DATAL = w;
        }
    }
    for (st = 0; st < 6; st++) {
        vram_addr((uint32_t)(T_PIECE + 60 * st) * 32);
        for (p = 0; p < 6; p++) for (t = 0; t < 9; t++) for (n = 0; n < 8; n++) VDP_DATAL = piece_tiles[st >> 1][st & 1][p][t][n];
    }
    vram_addr((uint32_t)T_SOLID * 32);
    for (t = 0; t < 10; t++) {
        uint32_t w = 0x11111111UL * (uint32_t)t;
        for (n = 0; n < 8; n++) VDP_DATAL = w;
    }
}

static void load_palettes(void)
{
    static const uint16_t pal[64] = {
        /* 0: white pieces / white text */
        0, RGB(14, 14, 14), RGB(0, 0, 0), RGB(8, 8, 8), 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        /* 1: black pieces */
        0, RGB(2, 2, 2), RGB(13, 13, 13), RGB(6, 6, 6), 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        /* 2: board colours (solid tile n uses colour n) */
        0, RGB(14, 12, 8), RGB(8, 5, 2), RGB(14, 14, 2), RGB(2, 12, 14), RGB(10, 14, 6), RGB(6, 10, 2),
        RGB(14, 2, 2), RGB(8, 14, 8), RGB(4, 10, 4), 0, 0, 0, 0, 0, 0,
        /* 3: yellow text */
        0, RGB(14, 14, 0), RGB(14, 2, 2), 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
    };
    int i;
    cram_addr(0);
    for (i = 0; i < 64; i++) VDP_DATA = pal[i];
    for (i = 0; i < 2; i++) {                 /* shades of the "simple" piece set: colours 4..11 of lines 0 and 1 */
        int k;
        cram_addr((uint32_t)(i * 16 + 4) * 2);
        for (k = 0; k < 8; k++) VDP_DATA = simple_pal[i][k];
    }
}

static uint32_t fps = 60;

static void video_init(void)
{
    uint32_t i;
    vdp_reg(0, 0x04);
    vdp_reg(1, 0x74);          /* display on, VBlank irq on, V28 */
    vdp_reg(2, NT_A >> 10);
    vdp_reg(3, 0x00);
    vdp_reg(4, NT_B >> 13);
    vdp_reg(5, 0x7E);
    vdp_reg(7, 0x00);
    vdp_reg(10, 0xFF);
    vdp_reg(11, 0x00);
    vdp_reg(12, 0x81);         /* H40 */
    vdp_reg(13, 0x3F);
    vdp_reg(15, 2);
    vdp_reg(16, 0x01);         /* 64x32 planes */
    vdp_reg(17, 0);
    vdp_reg(18, 0);
    vram_addr(0);
    for (i = 0; i < 16384; i++) VDP_DATAL = 0;
    load_tiles();
    load_palettes();
    fps = (VDP_CTRL & 1) ? 50 : 60;
}

static void clear_planes(void)
{
    int i;
    vram_addr(NT_A);
    for (i = 0; i < 1024; i++) VDP_DATAL = 0;
    vram_addr(NT_B);
    for (i = 0; i < 1024; i++) VDP_DATAL = 0;
}

/* ------------------------------------------------------------------ game state */
static int level = 3;
static int player = MC_WHITE;
static int cur, sel;
static uint8_t target[64];
static uint32_t tm_frames[2];
static uint32_t last_tick;
static int over;
static int thinking;
static uint32_t shown_secs[2];

static const uint8_t level_secs[6] = { 0, 4, 8, 15, 25, 0 };   /* max thinking time per level */

static int pstyle;     /* 0 = modern silhouettes, 1 = traditional (Staunton), 2 = simple */
static int pz_mode, pz_idx, pz_solved, pz_wrong, pz_step;   /* puzzle mode state */
static int full;       /* 1 = full-screen board (no side panel) */
static int bx = 1;     /* board origin column (tiles) */
static uint32_t clk_calls, clk_shown;
static int ai_side;                 /* side the computer plays while thinking */
static int skip_search;             /* player asked the computer to move now */
static uint32_t think_start;
static uint8_t snap[64];            /* board copy: the engine's own board is in flux during a search */
static MC_LastMove snap_lm;
static int snap_chk;
static void draw_think_counter(uint32_t secs);
static void set_full(int f);
static void sync_timer(void);
static void draw_timers(void);

static int cur_side(void) { return thinking ? ai_side : side_to_move(); }

/* Search clock. The call counter is a fallback tick (each call = 2 nodes, >= 0.6 s on a real 68000),
   so the search ends even if VBlank interrupts were missing. */
static uint32_t clk(void)
{
    uint32_t t = vblank_count, f = (++clk_calls * 5) >> 2;
    uint8_t p = pad_pressed();
    if (t / fps != clk_shown) { clk_shown = t / fps; draw_think_counter(clk_shown); }
    if (p & PAD_B) set_full(!full);                              /* switch view while thinking */
    if ((p & (PAD_A | PAD_C)) && t - think_start >= 2 * fps)    /* "move now" (after 2 s) */
        skip_search = 1;
    if (skip_search) return (f > t ? f : t) + 0x80000000UL;
    return f > t ? f : t;
}

static void sq_to_screen(int sq, int *col, int *row)
{
    int f = sq & 7, r = sq >> 3;
    if (player == MC_WHITE) { *col = f; *row = 7 - r; }
    else { *col = 7 - f; *row = r; }
}

static int screen_to_sq(int col, int row)
{
    if (player == MC_WHITE) return (7 - row) * 8 + col;
    return row * 8 + (7 - col);
}

#define BY 1

static void draw_labels(void)
{
    int i;
    char b[2];
    b[1] = 0;
    for (i = 0; i < 8; i++) {
        int f = (player == MC_WHITE) ? i : 7 - i;
        int r = (player == MC_WHITE) ? 7 - i : i;
        b[0] = (char)('A' + f);
        draw_text(bx + i * 3 + 1, BY + 24, b, PAL_WHITE);
        b[0] = (char)('1' + r);
        draw_text(bx - 1, BY + i * 3 + 1, b, PAL_WHITE);
    }
}

static int king_sq(int color)
{
    int s;
    for (s = 0; s < 64; s++) if (get_piece(s) == ((color << 7) | MC_KING)) return s;
    return -1;
}

static void draw_board(void)
{
    int sq, dx, dy;
    MC_LastMove lm;
    int chk_sq;
    if (!thinking) {
        snap_lm = get_last_move();
        snap_chk = is_check() ? king_sq(side_to_move()) : -1;
        for (sq = 0; sq < 64; sq++) snap[sq] = (uint8_t)get_piece(sq);
    }
    lm = snap_lm;
    chk_sq = snap_chk;
    for (sq = 0; sq < 64; sq++) {
        int col, row, f = sq & 7, r = sq >> 3;
        int light = (f + r) & 1;
        int bg = light ? 1 : 2;
        int pc = snap[sq];
        if (lm.valid && (sq == lm.from || sq == lm.to)) bg = light ? 5 : 6;
        if (target[sq]) bg = light ? 8 : 9;
        if (sq == chk_sq) bg = 7;
        if (sq == sel) bg = 4;
        if (sq == cur) bg = 3;
        sq_to_screen(sq, &col, &row);
        for (dy = 0; dy < 3; dy++) {
            vram_addr(NT_B + (uint32_t)(((BY + row * 3 + dy) * 64 + bx + col * 3) * 2));
            for (dx = 0; dx < 3; dx++) VDP_DATA = (uint16_t)((PAL_BOARD << 13) | (T_SOLID + bg));
            vram_addr(NT_A + (uint32_t)(((BY + row * 3 + dy) * 64 + bx + col * 3) * 2));
            for (dx = 0; dx < 3; dx++) {
                if (pc) {
                    int type = (pc & 7) - 1;
                    VDP_DATA = (uint16_t)(((pc & 0x80 ? PAL_BLACK : PAL_WHITE) << 13) |
                                          (T_PIECE + 60 * (pstyle * 2 + ((pc >> 7) & 1)) + type * 9 + dy * 3 + dx));
                } else {
                    VDP_DATA = 0;
                }
            }
        }
    }
}

static void clear_panel_rows(int y0, int y1)
{
    int y;
    for (y = y0; y <= y1; y++) clear_text(26, y, 14);
}

static void draw_timers(void)
{
    int c;
    if (pz_mode) return;
    for (c = 0; c < 2; c++) {
        uint32_t s = tm_frames[c] / fps;
        uint32_t m = s / 60;
        int y = full ? 26 : 6 + c;
        int x = full ? 5 + c * 17 : 27;
        int dx = full ? 7 : 7;
        shown_secs[c] = s;
        clear_text(x, y, 12);
        draw_text(x, y, c ? TX(T_BLACK_S) : TX(T_WHITE_S), PAL_WHITE);
        draw_num(x + dx, y, m > 99 ? 99 : m, 2, PAL_WHITE);
        draw_text(x + dx + 2, y, ":", PAL_WHITE);
        draw_num(x + dx + 3, y, s % 60, 2, PAL_WHITE);
    }
}

static void draw_lastmove(void)
{
    MC_LastMove lm = thinking ? snap_lm : get_last_move();
    char b[6];
    if (full) return;
    clear_panel_rows(11, 12);
    if (!lm.valid) return;
    draw_text(26, 11, TX(T_LAST), PAL_WHITE);
    b[0] = (char)('A' + (lm.from & 7)); b[1] = (char)('1' + (lm.from >> 3));
    b[2] = '-';
    b[3] = (char)('A' + (lm.to & 7)); b[4] = (char)('1' + (lm.to >> 3));
    b[5] = 0;
    draw_text(27, 12, b, PAL_YELLOW);
}

static void draw_status(void)
{
    int st = thinking ? MC_ST_PLAY : game_status();
    if (pz_mode && !thinking) {
        const char *m = pz_solved ? TX(T_CORRECT) : pz_wrong ? TX(T_WRONG) : TX(T_YOURMOVE);
        if (full) { clear_text(0, 0, 40); draw_text_c(0, m, pz_wrong ? PAL_WHITE : PAL_YELLOW); return; }
        clear_panel_rows(8, 10);
        draw_text(26, 8, m, pz_wrong ? PAL_WHITE : PAL_YELLOW);
        if (pz_solved) draw_text(26, 9, TX(T_NEXT), PAL_WHITE);
        return;
    }
    if (full) {
        const char *m = TX(T_YOURMOVE);
        clear_text(0, 0, 40);
        clear_text(0, 27, 40);
        if (st == MC_ST_MATE && side_to_move() != player) draw_text_c(27, TX(T_BEST), PAL_YELLOW);
        if (thinking) m = TX(T_THINK);
        else if (st == MC_ST_MATE) m = side_to_move() == player ? TX(T_LOSE) : TX(T_WIN);
        else if (st == MC_ST_STALEMATE) m = TX(T_STALE);
        else if (st == MC_ST_DRAW) m = TX(T_DRAW);
        else if (st == MC_ST_CHECK) m = TX(T_CHECK);
        draw_text_c(0, m, PAL_YELLOW);
        return;
    }
    clear_panel_rows(8, 10);
    clear_panel_rows(14, 16);
    if (thinking) { draw_text(26, 8, TX(T_THINK), PAL_YELLOW); return; }
    if (st == MC_ST_MATE) {
        draw_text(26, 8, TX(T_MATE), PAL_YELLOW);
        draw_text(26, 9, side_to_move() == player ? TX(T_LOSE) : TX(T_WIN), PAL_YELLOW);
        if (side_to_move() != player) {
            draw_text(26, 14, TX(T_B1), PAL_YELLOW);
            draw_text(26, 15, TX(T_B2), PAL_YELLOW);
            draw_text(26, 16, TX(T_B3), PAL_YELLOW);
        }
    } else if (st == MC_ST_STALEMATE) {
        draw_text(26, 8, TX(T_STALE), PAL_YELLOW);
    } else if (st == MC_ST_DRAW) {
        draw_text(26, 8, TX(T_DRAW), PAL_YELLOW);
    } else {
        draw_text(26, 8, TX(T_YOURMOVE), PAL_WHITE);
        if (st == MC_ST_CHECK) draw_text(26, 9, TX(T_CHECK), PAL_YELLOW);
    }
}

static void draw_panel_static(void)
{
    char b[4];
    int i;
    for (i = 0; i < 28; i++) clear_text(26, i, 14);
    draw_text(26, 1, TX(T_TITLE), PAL_YELLOW);
    if (pz_mode) {
        draw_text(26, 3, TX(T_PUZZLE), PAL_WHITE);
        draw_num(34, 3, (uint32_t)pz_idx + 1, 2, PAL_YELLOW);
        draw_text(36, 3, "/", PAL_WHITE);
        draw_num(37, 3, N_PUZZLES, 2, PAL_WHITE);
        draw_text(26, 5, TX(T_MATEIN), PAL_WHITE);
        b[0] = (char)('0' + puzzles[pz_idx].mate_in); b[1] = 0;
        draw_text(34, 5, b, PAL_YELLOW);
    } else {
        draw_text(26, 3, TX(T_LEVEL), PAL_WHITE);
        b[0] = (char)('0' + level); b[1] = 0;
        draw_text(35, 3, b, PAL_YELLOW);
    }
    draw_text(26, 19, TX(T_H_A), PAL_WHITE);
    draw_text(26, 20, TX(T_H_B), PAL_WHITE);
    draw_text(26, 21, TX(pz_mode ? T_H_C2 : T_H_C), PAL_WHITE);
    draw_text(26, 22, TX(T_H_S), PAL_WHITE);
    draw_timers();
    draw_lastmove();
    draw_status();
}

static void mark_turn(void)
{
    if (full || pz_mode) return;
    nt_put(NT_A, 26, 6, (uint16_t)((PAL_YELLOW << 13) | (cur_side() == MC_WHITE ? T_FONT + ascii_glyph['>' - 32] - 1 : 0)));
    nt_put(NT_A, 26, 7, (uint16_t)((PAL_YELLOW << 13) | (cur_side() == MC_BLACK ? T_FONT + ascii_glyph['>' - 32] - 1 : 0)));
}

static void draw_think_counter(uint32_t secs)
{
    if (!thinking) return;
    sync_timer();
    draw_timers();
    draw_num(full ? 31 : 36, full ? 0 : 8, secs - think_start / fps > 99 ? 99 : secs - think_start / fps, 2, PAL_YELLOW);
    if (full) {
        draw_text(34, 0, "D", PAL_YELLOW);
        draw_num(35, 0, mc_last_depth, 2, PAL_YELLOW);
    } else {
        draw_text(26, 9, TX(T_DEPTH), PAL_WHITE);
        draw_num(36, 9, mc_last_depth, 2, PAL_WHITE);
        if (secs - think_start / fps >= 2) draw_text(26, 10, TX(T_NOW), PAL_WHITE);
    }
}

static void redraw_all(void)
{
    draw_board();
    draw_labels();
    draw_status();
    draw_lastmove();
    mark_turn();
}

static void tick_timers(void)
{
    uint32_t now = vblank_count;
    uint32_t dt = now - last_tick;
    last_tick = now;
    if (over || thinking || pz_mode) return;
    tm_frames[side_to_move()] += dt;
    if (tm_frames[side_to_move()] / fps != shown_secs[side_to_move()]) draw_timers();
}

/* account the time spent by whoever is to move (used around the search) */
static void sync_timer(void)
{
    uint32_t now = vblank_count;
    tm_frames[cur_side()] += now - last_tick;
    last_tick = now;
}

static void clear_targets(void)
{
    int i;
    for (i = 0; i < 64; i++) target[i] = 0;
    sel = -1;
}

static void set_targets(int from)
{
    MC_Move mv[256];
    int n = get_legal_moves(mv), i;
    for (i = 0; i < 64; i++) target[i] = 0;
    for (i = 0; i < n; i++) if (mv[i].from == from) target[mv[i].to] = 1;
}

static void check_over(void)
{
    int st = game_status();
    over = (st == MC_ST_MATE || st == MC_ST_STALEMATE || st == MC_ST_DRAW);
}

static void ai_turn(void)
{
    MC_Move m;
    if (over || side_to_move() == player) return;
    ai_side = side_to_move();
    sync_timer();
    draw_board();                  /* takes the snapshot used while the engine is busy */
    thinking = 1;
    skip_search = 0;
    think_start = vblank_count;
    draw_status();
    mark_turn();
    clk_calls = 0;
    clk_shown = vblank_count / fps;
    mc_set_clock(clk, level_secs[level] ? (uint32_t)level_secs[level] * fps : 0x7FFFFFFFUL);   /* 0 = no time limit (skip still works) */
    m = get_ai_move();
    sync_timer();
    thinking = 0;
    if (m.from != MC_NONE) make_move(m.from, m.to, m.promo ? m.promo : 0);
    check_over();
    redraw_all();
    draw_timers();
}

/* choose promotion piece; returns MC_KNIGHT..MC_QUEEN */
static int ask_promotion(void)
{
    static const uint8_t order[4] = { MC_QUEEN, MC_ROOK, MC_BISHOP, MC_KNIGHT };
    int k = 0, i, dy, dx;
    for (;;) {
        for (i = 0; i < 4; i++) {
            for (dy = 0; dy < 3; dy++) {
                vram_addr(NT_A + (uint32_t)(((14 + dy) * 64 + 26 + i * 3) * 2));
                for (dx = 0; dx < 3; dx++)
                    VDP_DATA = (uint16_t)(((player == MC_BLACK ? PAL_BLACK : PAL_WHITE) << 13) |
                                          (T_PIECE + 60 * (pstyle * 2 + (player == MC_BLACK ? 1 : 0)) + (order[i] - 1) * 9 + dy * 3 + dx));
            }
            vram_addr(NT_A + (uint32_t)((17 * 64 + 26 + i * 3 + 1) * 2));
            VDP_DATA = (uint16_t)((PAL_YELLOW << 13) | (i == k ? T_FONT + ascii_glyph['^' - 32] - 1 : 0));
        }
        draw_text(26, 13, TX(T_PROMO), PAL_YELLOW);
        for (;;) {
            uint8_t p;
            wait_frames(1);
            p = pad_pressed();
            if (p & PAD_LEFT) { if (k > 0) k--; break; }
            if (p & PAD_RIGHT) { if (k < 3) k++; break; }
            if (p & (PAD_A | PAD_START | PAD_C)) {
                clear_panel_rows(13, 17);
                return order[k];
            }
        }
    }
}

static void draw_panel_static(void);

static void set_full(int f)
{
    full = f;
    bx = f ? 8 : 1;
    clear_planes();
    if (!f) draw_panel_static();
    redraw_all();
    draw_timers();
}

static void puzzle_load(void)
{
    init_engine(2);
    mc_set_fen(puzzles[pz_idx].fen);
    player = side_to_move();
    clear_targets();
    over = 0; thinking = 0;
    pz_solved = pz_wrong = pz_step = 0;
    cur = player == MC_WHITE ? 12 : 51;
}

static void puzzle_after_move(void)
{
    const Puzzle *z = &puzzles[pz_idx];
    MC_LastMove lm = get_last_move();
    int st = game_status();
    pz_step++;
    if (st == MC_ST_MATE) {
        pz_solved = 1;
        over = 1;
    } else if (pz_step == 1 && z->mate_in == 2 && lm.from == z->sol[0] && lm.to == z->sol[1]) {
        redraw_all();
        ai_turn();                       /* the defender answers; the player now has to mate */
        return;
    } else {
        undo_move();
        pz_step--;
        pz_wrong = 1;
    }
    redraw_all();
}

static void try_select(void)
{
    int pc = get_piece(cur);
    if (sel < 0) {
        if (pc && ((pc >> 7) & 1) == player && side_to_move() == player) {
            if (pz_wrong) { pz_wrong = 0; draw_status(); }
            sel = cur;
            set_targets(sel);
        }
        return;
    }
    if (cur == sel) { clear_targets(); return; }
    if (pc && ((pc >> 7) & 1) == player) {       /* switch selection */
        sel = cur;
        set_targets(sel);
        return;
    }
    if (target[cur]) {
        int r = make_move(sel, cur, 0);
        if (r == MC_NEED_PROMO) {
            int pr;
            if (full) set_full(0);
            pr = ask_promotion();
            r = make_move(sel, cur, pr);
        }
        if (r == MC_OK) {
            clear_targets();
            if (pz_mode) { puzzle_after_move(); return; }
            check_over();
            redraw_all();
            draw_timers();
            ai_turn();
        }
    }
}

static void game_loop(void)
{
    clear_planes();
    if (pz_mode) {
        puzzle_load();
    } else {
        init_engine(level);
        mc_seed(vblank_count);
    }
    clear_targets();
    full = 0;
    bx = 1;
    over = 0;
    thinking = 0;
    tm_frames[0] = tm_frames[1] = 0;
    shown_secs[0] = shown_secs[1] = 0xFFFFFFFFUL;
    cur = player == MC_WHITE ? 12 : 51;
    last_tick = vblank_count;
    draw_panel_static();
    redraw_all();
    if (!pz_mode) ai_turn();
    for (;;) {
        uint8_t p;
        int col, row, moved = 0;
        wait_frames(1);
        tick_timers();
        p = pad_pressed();
        if (p & PAD_START) return;
        sq_to_screen(cur, &col, &row);
        if (p & PAD_LEFT)  { if (col > 0) { col--; moved = 1; } }
        if (p & PAD_RIGHT) { if (col < 7) { col++; moved = 1; } }
        if (p & PAD_UP)    { if (row > 0) { row--; moved = 1; } }
        if (p & PAD_DOWN)  { if (row < 7) { row++; moved = 1; } }
        if (moved) { cur = screen_to_sq(col, row); draw_board(); }
        if (pz_mode && pz_solved && (p & (PAD_A | PAD_C))) {
            pz_idx = (pz_idx + 1) % N_PUZZLES;
            puzzle_load();
            draw_panel_static();
            redraw_all();
            continue;
        }
        if ((p & PAD_A) && !over) { try_select(); draw_board(); }
        if (p & PAD_B) {
            if (sel >= 0) { clear_targets(); draw_board(); }
            else set_full(!full);
        }
        if ((p & PAD_C) && pz_mode) {
            puzzle_load();
            draw_panel_static();
            redraw_all();
        } else if (p & PAD_C) {
            if (undo_move_pair() || 0) {
                clear_targets();
                check_over();
                last_tick = vblank_count;
                redraw_all();
                draw_timers();
                ai_turn();
            }
        }
    }
}

/* ------------------------------------------------------------------ menu */
static void menu_row(int y, int sel, const char *label, const char *val)
{
    int pal = sel ? PAL_YELLOW : PAL_WHITE;
    draw_text(7, y, label, pal);
    draw_text(19, y, "<", pal);
    draw_text(21, y, val, pal);
    draw_text(21 + text_len(val) + 1, y, ">", pal);
}

static void draw_menu(int item)
{
    char b[4];
    const char *sty;
    clear_planes();
    draw_text_c(2, TX(T_TITLE), PAL_YELLOW);
    b[0] = (char)('0' + level); b[1] = 0;
    menu_row(6, item == 0, TX(T_LEVEL), b);
    menu_row(8, item == 1, TX(T_LANG), TX(T_LANGNAME));
    menu_row(10, item == 2, TX(T_SIDE), player == MC_WHITE ? TX(T_WHITE_M) : TX(T_BLACK_M));
    sty = pstyle == 0 ? TX(T_ST0) : pstyle == 1 ? TX(T_ST1) : TX(T_ST2);
    menu_row(12, item == 3, TX(T_PIECES), sty);
    menu_row(14, item == 4, TX(T_MODE), pz_mode ? TX(T_MODE1) : TX(T_MODE0));
    b[0] = (char)('0' + (pz_idx + 1) / 10); b[1] = (char)('0' + (pz_idx + 1) % 10); b[2] = 0;
    menu_row(16, item == 5, TX(T_PNUM), b);
    draw_text_c(19, TX(T_STARTG), item == 6 ? PAL_YELLOW : PAL_WHITE);
#ifdef TESTWIN
    draw_text_c(26, TX(T_BEST), PAL_YELLOW);
    draw_text(2, 4, TX(T_B1), PAL_YELLOW); draw_text(2, 5, TX(T_B2), PAL_YELLOW); draw_text(2, 6, TX(T_B3), PAL_YELLOW);
#endif
    /* sample pieces in the chosen style: K Q R B N P */
    {
        static const uint8_t smp[6] = { MC_KING, MC_QUEEN, MC_ROOK, MC_BISHOP, MC_KNIGHT, MC_PAWN };
        int i, dy, dx;
        for (i = 0; i < 6; i++) for (dy = 0; dy < 3; dy++) {
            vram_addr(NT_A + (uint32_t)(((21 + dy) * 64 + 11 + i * 3) * 2));
            for (dx = 0; dx < 3; dx++)
                VDP_DATA = (uint16_t)(((i & 1 ? PAL_BLACK : PAL_WHITE) << 13) |
                                      (T_PIECE + 60 * (pstyle * 2 + (i & 1)) + (smp[i] - 1) * 9 + dy * 3 + dx));
        }
        for (i = 0; i < 6; i++) for (dy = 0; dy < 3; dy++) {
            vram_addr(NT_B + (uint32_t)(((21 + dy) * 64 + 11 + i * 3) * 2));
            for (dx = 0; dx < 3; dx++) VDP_DATA = (uint16_t)((PAL_BOARD << 13) | (T_SOLID + ((i & 1) ? 2 : 1)));
        }
    }
}

static void menu(void)
{
    int item = 6;
    draw_menu(item);
    for (;;) {
        uint8_t p;
        int ch = 0;
        wait_frames(1);
        p = pad_pressed();
        if (p & PAD_UP)   { item = (item + 6) % 7; ch = 1; }
        if (p & PAD_DOWN) { item = (item + 1) % 7; ch = 1; }
        if (p & (PAD_LEFT | PAD_RIGHT)) {
            int d = (p & PAD_RIGHT) ? 1 : -1;
            if (item == 0) { level += d; if (level < 1) level = 5; if (level > 5) level = 1; ch = 1; }
            else if (item == 1) { lang ^= 1; ch = 1; }
            else if (item == 2) { player ^= 1; ch = 1; }
            else if (item == 3) { pstyle = (pstyle + d + 3) % 3; ch = 1; }
            else if (item == 4) { pz_mode ^= 1; ch = 1; }
            else if (item == 5) { pz_idx = (pz_idx + d + N_PUZZLES) % N_PUZZLES; ch = 1; }
        }
        if (p & (PAD_START | PAD_A)) {
            if (item == 6 || (p & PAD_START)) return;
        }
        if (ch) draw_menu(item);
    }
}

int main(void)
{
    video_init();
    *(volatile uint8_t *)0xA10009 = 0x40;
    *(volatile uint8_t *)0xA10003 = 0x40;
    enable_ints();
    pad_prev = 0xFF;
    for (;;) {
        menu();
        game_loop();
    }
    return 0;
}
