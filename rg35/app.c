/*
 * MegaChess for Anbernic RG35XX (GarlicOS) - 640x480 software-rendered front end.
 * Pure integer code, no libc.  Platform layer: plat.h.
 */
#include "../megachess.h"
#include "../md/assets.h"
#include "../md/puzzles.h"
#include "sprites.h"
#include "plat.h"
#include "lessons.h"

uint32_t fbuf[SCR_W * SCR_H];

/* Logical UI canvas is 640x480; every drawing primitive maps it to the native SCR_W x SCR_H screen
   with a fixed 3/2 scale (960x720 centred on 1280x720, the side bars carry the background). */
#define L_W 640
#define L_H 480
#define UI_X0 ((SCR_W - L_W * 3 / 2) / 2)
#define K(v) ((v) * 3 / 2)

/* ------------------------------------------------------------------ config */
typedef struct {
    int32_t magic, level, lang, player, pstyle, theme, pz_mode, pz_idx, keys_ok, sound;
    int32_t keymap[B_COUNT];
    int32_t tw, tb, slot;                 /* test mode levels, selected save slot */
} Cfg;
#define CFG_MAGIC 0x4D434733

static Cfg cfg;
static const int32_t default_keys[B_COUNT] = { 103, 108, 105, 106, 57, 29, 42, 56, 18, 28 };

static void cfg_default(void)
{
    int i;
    cfg.magic = CFG_MAGIC; cfg.level = 3; cfg.lang = 1; cfg.player = MC_WHITE; cfg.pstyle = 0;
    cfg.theme = 0; cfg.pz_mode = 0; cfg.pz_idx = 0; cfg.keys_ok = 0; cfg.sound = 1;
    cfg.tw = 2; cfg.tb = 4; cfg.slot = 0;
    for (i = 0; i < B_COUNT; i++) cfg.keymap[i] = default_keys[i];
}

static void cfg_load(void)
{
    Cfg c;
    int r;
    cfg_default();
    c = cfg;                                   /* defaults fill the fields an older (shorter) file lacks */
    r = plat_load(&c, sizeof c);
    if (r >= (int)__builtin_offsetof(Cfg, tw) && c.magic == CFG_MAGIC &&
        c.tw >= 1 && c.tw <= 6 && c.tb >= 1 && c.tb <= 6 && c.slot >= 0 && c.slot < 3 &&
        c.level >= 1 && c.level <= 6 && (c.lang == 0 || c.lang == 1) && (c.player == 0 || c.player == 1) &&
        c.pstyle >= 0 && c.pstyle < 4 && (c.sound == 0 || c.sound == 1) && c.theme >= 0 && c.theme < 3 && c.pz_idx >= 0 && c.pz_idx < N_PUZZLES)
        cfg = c;
}

static void cfg_save(void) { plat_save(&cfg, sizeof cfg); }

/* ------------------------------------------------------------------ strings */
enum {
    T_TITLE, T_LEVEL, T_LANG, T_SIDE, T_WHITE_M, T_BLACK_M, T_STARTG, T_RESUME, T_YOURMOVE, T_THINK, T_CHECK,
    T_WIN, T_LOSE, T_MATE, T_STALE, T_DRAW, T_LAST, T_PROMO, T_WHITE_S, T_BLACK_S, T_LANGNAME, T_PIECES,
    T_ST0, T_ST1, T_ST2, T_DEPTH, T_NOW, T_MODE, T_MODE0, T_MODE1, T_PUZZLE, T_MATEIN, T_CORRECT, T_WRONG,
    T_NEXT, T_PNUM, T_B1, T_B2, T_B3, T_BOARD, T_TH0, T_TH1, T_TH2, T_KEYS, T_EXIT,
    T_H1, T_H2, T_H3, T_H4, T_H5, T_H6, T_H4P, T_PRESS, T_KEYTEST, T_KEYTEST2, T_NOINPUT, T_NOSCREEN,
    T_K0, T_K1, T_K2, T_K3, T_K4, T_K5, T_K6, T_K7, T_K8, T_K9, T_SECS, T_PROMOHINT,
    T_SETTINGS, T_SOUND, T_ON, T_OFF, T_BACK, T_ST3,
    T_SAVELOAD, T_SLOT, T_SAVE, T_LOAD, T_EMPTY, T_MOVES, T_SAVED, T_LOADED, T_NOSAVE, T_SAVEFAIL, T_NOFILE,
    T_ANALYSIS, T_LEARN, T_TEST, T_TWHITE, T_TBLACK, T_TSTART, T_CVC, T_WWIN, T_BWIN, T_PAUSED, T_PAUSEH,
    T_EVAL, T_ACC, T_Q0, T_Q1, T_Q2, T_Q3, T_Q4, T_ANALYZING, T_NOMOVES, T_AHINT, T_LOSS, T_BESTMV, T_TITLEAN,
    T_LESSONS, T_L0, T_L1, T_L2, T_L3, T_L4, T_L5, T_LHINT, T_DEMO, T_MENUHINT, T_MOVEW, T_MOVEB, T_EVALS, T_COUNT
};

static const char *const txt[2][T_COUNT] = {
    { "MEGACHESS", "LEVEL", "LANGUAGE", "PLAY AS", "WHITE", "BLACK", "NEW GAME", "RESUME", "YOUR MOVE", "THINKING",
      "CHECK!", "YOU WIN!", "YOU LOSE", "CHECKMATE", "STALEMATE", "DRAW", "LAST MOVE", "PROMOTE TO", "WHITE", "BLACK",
      "ENGLISH", "PIECES", "MODERN", "TRADITIONAL", "SIMPLE", "DEPTH", "A: MOVE NOW", "MODE", "GAME", "PUZZLES",
      "PUZZLE", "MATE IN", "CORRECT!", "WRONG MOVE", "A: NEXT", "PUZZLE NO.",
      "PAVLOV VLADIMIR - YOU ARE THE BEST!", "", "", "BOARD", "GREEN", "WOOD", "BLUE", "BUTTONS SETUP", "EXIT",
      "A SELECT", "B CANCEL", "X VIEW", "Y UNDO", "L HINT", "START MENU", "Y RESTART",
      "PRESS BUTTON:", "Press button A", "(any other button: setup)", "No input device found", "No display found",
      "UP", "DOWN", "LEFT", "RIGHT", "A", "B", "X", "Y", "L", "START", "s", "A OK",
      "SETTINGS", "SOUND", "ON", "OFF", "BACK", "SCHEMATIC",
      "SAVE / LOAD", "SLOT", "SAVE GAME", "LOAD GAME", "EMPTY", "MOVES", "GAME SAVED!", "GAME LOADED!", "NOTHING TO SAVE", "SAVE ERROR", "SLOT IS EMPTY",
      "ANALYSIS", "TEACHING", "TEST MODE", "WHITE LEVEL", "BLACK LEVEL", "START TEST", "COMPUTER VS COMPUTER", "WHITE WINS", "BLACK WINS", "PAUSED", "A PAUSE",
      "EVALUATION", "ACCURACY", "BEST", "GOOD", "INACCURACY", "MISTAKE", "BLUNDER", "ANALYZING...", "NO MOVES YET", "LEFT/RIGHT MOVE  B BACK", "LOSS", "BEST", "GAME ANALYSIS",
      "LEARN CHESS", "HOW PIECES MOVE", "OPENING TACTICS", "MIDDLEGAME TACTICS", "ENDGAME TACTICS", "CHECKMATE PATTERNS", "DEFENCE IDEAS",
      "L/R PAGE   A DEMO   Y RESET   B BACK", "DEMO MOVE", "START RESUME", "WHITE MOVE", "BLACK MOVE", "EVAL" },
    { "MEGACHESS", "УРОВЕНЬ", "ЯЗЫК", "ИГРАТЬ", "БЕЛЫМИ", "ЧЕРНЫМИ", "НОВАЯ ИГРА", "ПРОДОЛЖИТЬ", "ВАШ ХОД", "ДУМАЮ",
      "ШАХ!", "ВЫ ПОБЕДИЛИ!", "ВЫ ПРОИГРАЛИ", "МАТ", "ПАТ", "НИЧЬЯ", "ПОСЛЕДНИЙ ХОД", "ПРЕВРАЩЕНИЕ", "БЕЛЫЕ", "ЧЕРНЫЕ",
      "РУССКИЙ", "ФИГУРЫ", "СОВРЕМЕННЫЕ", "ТРАДИЦИОННЫЕ", "ПРОСТЫЕ", "ГЛУБИНА", "A: ХОДИ!", "РЕЖИМ", "ИГРА", "ЗАДАЧИ",
      "ЗАДАЧА", "МАТ В", "ВЕРНО!", "НЕВЕРНЫЙ ХОД", "A: ДАЛЬШЕ", "НОМЕР",
      "ПАВЛОВ ВЛАДИМИР - ТЫ ЛУЧШИЙ!", "ПАВЛОВ", "ВЛАДИМИР -", "ДОСКА", "ЗЕЛЕНАЯ", "ДЕРЕВО", "СИНЯЯ", "НАСТРОЙКА КНОПОК", "ВЫХОД",
      "A ВЫБОР", "B ОТМЕНА", "X ВИД", "Y ВЕРНУТЬ", "L ПОДСКАЗКА", "START МЕНЮ", "Y СНАЧАЛА",
      "НАЖМИТЕ КНОПКУ:", "Нажмите кнопку A", "(другая кнопка: настройка)", "Нет устройства ввода", "Нет дисплея",
      "ВВЕРХ", "ВНИЗ", "ВЛЕВО", "ВПРАВО", "A", "B", "X", "Y", "L", "START", "с", "A ОК",
      "НАСТРОЙКИ", "ЗВУК", "ВКЛ", "ВЫКЛ", "НАЗАД", "СХЕМАТИЧНЫЕ",
      "СОХРАНЕНИЕ", "ЯЧЕЙКА", "СОХРАНИТЬ", "ЗАГРУЗИТЬ", "ПУСТО", "ХОДОВ", "ПАРТИЯ СОХРАНЕНА!", "ПАРТИЯ ЗАГРУЖЕНА!", "НЕЧЕГО СОХРАНЯТЬ", "ОШИБКА ЗАПИСИ", "ЯЧЕЙКА ПУСТА",
      "АНАЛИЗ ПАРТИИ", "ОБУЧЕНИЕ", "ТЕСТ-РЕЖИМ", "УРОВЕНЬ БЕЛЫХ", "УРОВЕНЬ ЧЕРНЫХ", "НАЧАТЬ ТЕСТ", "КОМПЬЮТЕР - КОМПЬЮТЕР", "БЕЛЫЕ ПОБЕДИЛИ", "ЧЕРНЫЕ ПОБЕДИЛИ", "ПАУЗА", "A ПАУЗА",
      "ОЦЕНКА ПОЗИЦИИ", "ТОЧНОСТЬ", "ЛУЧШИЙ", "ХОРОШИЙ", "НЕТОЧНОСТЬ", "ОШИБКА", "ЗЕВОК", "АНАЛИЗИРУЮ...", "ХОДОВ ЕЩЕ НЕТ", "ВЛЕВО/ВПРАВО ХОД  B НАЗАД", "ПОТЕРЯ", "ЛУЧШИЙ", "АНАЛИЗ ПАРТИИ",
      "ШКОЛА ШАХМАТ", "КАК ХОДЯТ ФИГУРЫ", "ТАКТИКА ДЕБЮТА", "ТАКТИКА МИТТЕЛЬШПИЛЯ", "ТАКТИКА ЭНДШПИЛЯ", "МАТОВАНИЕ КОРОЛЯ", "ОСНОВЫ ЗАЩИТЫ",
      "ВЛЕВО/ВПРАВО СТРАНИЦА  A ПОКАЗ  B НАЗАД", "ХОД ПОКАЗА", "START ПРОДОЛЖИТЬ", "ХОД БЕЛЫХ", "ХОД ЧЕРНЫХ", "ОЦЕНКА" }
};
/* the winner banner is always Russian */
static const char *const banner[3] = { "ПАВЛОВ", "ВЛАДИМИР -", "ТЫ ЛУЧШИЙ!" };
#define TX(id) (txt[cfg.lang][id])

/* ------------------------------------------------------------------ drawing primitives */
extern void *memcpy(void *, const void *, __SIZE_TYPE__);
static int flip_skip;                                   /* 1 = render a scene without presenting it */
static void app_flip(void) { if (!flip_skip) plat_flip(); }

static inline uint32_t blend(uint32_t d, uint32_t s, uint32_t a)    /* a = 0..256 */
{
    uint32_t rb = (((d & 0xFF00FFu) * (256 - a) + (s & 0xFF00FFu) * a) >> 8) & 0xFF00FFu;
    uint32_t g  = (((d & 0x00FF00u) * (256 - a) + (s & 0x00FF00u) * a) >> 8) & 0x00FF00u;
    return rb | g;
}

static void fill_rect_n(int x, int y, int w, int h, uint32_t c)
{
    int i, j;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > SCR_W) w = SCR_W - x;
    if (y + h > SCR_H) h = SCR_H - y;
    for (j = 0; j < h; j++) {
        uint32_t *p = &fbuf[(y + j) * SCR_W + x];
        for (i = 0; i < w; i++) p[i] = c;
    }
}

static void fill_rect_an(int x, int y, int w, int h, uint32_t c, int a)
{
    int i, j;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > SCR_W) w = SCR_W - x;
    if (y + h > SCR_H) h = SCR_H - y;
    for (j = 0; j < h; j++) {
        uint32_t *p = &fbuf[(y + j) * SCR_W + x];
        for (i = 0; i < w; i++) p[i] = blend(p[i], c, (uint32_t)a);
    }
}

static void fill_rect(int x, int y, int w, int h, uint32_t c)
{
    int x0 = UI_X0 + K(x), x1 = UI_X0 + K(x + w), y0 = K(y), y1 = K(y + h);
    fill_rect_n(x0, y0, x1 - x0, y1 - y0, c);
}
static void fill_rect_a(int x, int y, int w, int h, uint32_t c, int a)
{
    int x0 = UI_X0 + K(x), x1 = UI_X0 + K(x + w), y0 = K(y), y1 = K(y + h);
    fill_rect_an(x0, y0, x1 - x0, y1 - y0, c, a);
}

static void frame_rect(int x, int y, int w, int h, int t, uint32_t c)
{
    fill_rect(x, y, w, t, c);
    fill_rect(x, y + h - t, w, t, c);
    fill_rect(x, y, t, h, c);
    fill_rect(x + w - t, y, t, h, c);
}

/* soft disc / ring with a 1px antialiased edge. r in pixels; coverage from squared distance */
static void disc(int cx, int cy, int r, int rin, uint32_t c, int alpha)
{
    int x, y;
    cx = UI_X0 + K(cx); cy = K(cy); r = K(r); rin = K(rin);
    for (y = -r - 1; y <= r + 1; y++) for (x = -r - 1; x <= r + 1; x++) {
        int px = cx + x, py = cy + y, d2 = x * x + y * y, a;
        int ro = r * r, ri = rin * rin;
        if (px < 0 || py < 0 || px >= SCR_W || py >= SCR_H) continue;
        if (d2 > (r + 1) * (r + 1)) continue;
        a = 256;
        if (d2 > ro - r) { a = 256 - (d2 - (ro - r)) * 256 / (2 * r + 1); if (a < 0) a = 0; }
        if (rin > 0 && d2 < ri + rin) { int b = (d2 - (ri - rin)) * 256 / (2 * rin + 1); if (b < a) a = b; if (a < 0) a = 0; }
        if (a) fbuf[py * SCR_W + px] = blend(fbuf[py * SCR_W + px], c, (uint32_t)(a * alpha >> 8));
    }
}

/* ---- text ---- */
static int glyph_of(const uint8_t **ps)
{
    const uint8_t *s = *ps;
    unsigned c = *s++;
    int g;
    if (c >= 0xD0 && c <= 0xD1 && *s) {
        unsigned n = *s++;
        unsigned u = (c == 0xD0) ? (0x400u + (n - 0x80u)) : (0x440u + (n - 0x80u));
        if (u == 0x401) u = 0x415;
        if (u >= 0x430) u -= 0x20;
        g = (u >= 0x410 && u <= 0x42F) ? cyr_glyph[u - 0x410] : GLYPH_SPACE;
    } else if (c >= 32 && c < 128) {
        g = ascii_glyph[c - 32];
    } else {
        g = GLYPH_SPACE;
    }
    *ps = s;
    return g;
}

static int text_len(const char *str)
{
    const uint8_t *s = (const uint8_t *)str;
    int n = 0;
    while (*s) { glyph_of(&s); n++; }
    return n;
}
static int text_w(const char *str, int sc) { return text_len(str) * 6 * sc; }

/* Smooth glyphs: the 5x8 bitmap is resampled to native resolution (1.5 px per bitmap pixel and text scale)
   with bilinear interpolation and a soft threshold -> rounded corners, anti-aliased diagonals.
   Alpha masks are rendered once per (glyph, scale) and cached. */
#define GSC_MAX 4
#define GM 2                                            /* margin (native px) around the glyph box */
#define GW_(sc) ((15 * (sc) + 1) / 2 + 2 * GM)
#define GH_(sc) (12 * (sc) + 2 * GM)
#define GA_LO 78
#define GA_HI 156
static uint8_t gcache[GSC_MAX][N_GLYPH][GW_(GSC_MAX) * GH_(GSC_MAX)];
static uint8_t gready[GSC_MAX][N_GLYPH];

static inline int gbit(int g, int i, int j)
{
    if (i < 0 || i > 4 || j < 0 || j > 7) return 0;
    return (font_rows[g][j] >> (6 - i)) & 1;
}

static void glyph_build(int g, int sc)
{
    uint8_t *dst = gcache[sc - 1][g];
    int w = GW_(sc), h = GH_(sc), px, py;
    for (py = 0; py < h; py++) {
        int ty = (2 * (py - GM) + 1) * 256 + 3 * sc * 256 * 4;
        int fy = ty / (3 * sc) - 128 - 4 * 256, j0 = fy >> 8, wy = fy & 255;
        for (px = 0; px < w; px++) {
            int tx = (2 * (px - GM) + 1) * 256 + 3 * sc * 256 * 4;
            int fx = tx / (3 * sc) - 128 - 4 * 256, i0 = fx >> 8, wx = fx & 255;
            int v = (gbit(g, i0, j0) * (256 - wx) * (256 - wy) + gbit(g, i0 + 1, j0) * wx * (256 - wy) +
                     gbit(g, i0, j0 + 1) * (256 - wx) * wy + gbit(g, i0 + 1, j0 + 1) * wx * wy) >> 8;   /* 0..256 */
            int a = v <= GA_LO ? 0 : v >= GA_HI ? 255 : (v - GA_LO) * 255 / (GA_HI - GA_LO);
            dst[py * w + px] = (uint8_t)a;
        }
    }
    gready[sc - 1][g] = 1;
}

static void draw_glyph(int g, int x, int y, int sc, uint32_t col)
{
    int w, h, i, j, nx, ny;
    const uint8_t *m;
    if (sc < 1 || sc > GSC_MAX) {                       /* oversized text: plain blocks */
        int r, c;
        for (r = 0; r < 8; r++) {
            uint8_t b = font_rows[g][r];
            if (!b) continue;
            for (c = 1; c < 6; c++) if (b & (0x80 >> c)) fill_rect(x + (c - 1) * sc, y + r * sc, sc, sc, col);
        }
        return;
    }
    if (!gready[sc - 1][g]) glyph_build(g, sc);
    m = gcache[sc - 1][g];
    w = GW_(sc); h = GH_(sc);
    nx = UI_X0 + K(x) - GM; ny = K(y) - GM;
    for (j = 0; j < h; j++) {
        uint32_t *p;
        int py = ny + j;
        if (py < 0 || py >= SCR_H) continue;
        p = &fbuf[py * SCR_W];
        for (i = 0; i < w; i++) {
            uint32_t a = m[j * w + i];
            int px = nx + i;
            if (!a || px < 0 || px >= SCR_W) continue;
            p[px] = a >= 254 ? col : blend(p[px], col, a + (a >> 7));
        }
    }
}

static void text_raw(int x, int y, const char *str, int sc, uint32_t col)
{
    const uint8_t *s = (const uint8_t *)str;
    while (*s) {
        int g = glyph_of(&s);
        if (g) draw_glyph(g, x, y, sc, col);
        x += 6 * sc;
    }
}

static void draw_text(int x, int y, const char *str, int sc, uint32_t col)
{
    int d = sc >= 3 ? 2 : 1;
    text_raw(x + d, y + d, str, sc, 0x05080Au);
    text_raw(x, y, str, sc, col);
}

static void draw_text_c(int cx, int y, const char *str, int sc, uint32_t col)
{
    draw_text(cx - text_w(str, sc) / 2, y, str, sc, col);
}

/* word-wrapped text in a box of width w; returns the number of lines */
static int draw_wrap(int x, int y, int w, const char *str, int sc, uint32_t col)
{
    const char *p = str;
    char line[64];
    int ln = 0, n;
    while (*p) {
        const char *q = p, *last = 0;
        n = 0;
        for (;;) {
            const char *e = q;
            int wl;
            while (*e && *e != ' ') e++;
            /* candidate: p .. e */
            wl = (int)(e - p);
            if (wl >= (int)sizeof line) break;
            {
                char tmp[64];
                int k;
                for (k = 0; k < wl; k++) tmp[k] = p[k];
                tmp[wl] = 0;
                if (text_w(tmp, sc) > w && last) break;
            }
            last = e;
            if (!*e) break;
            q = e + 1;
        }
        if (!last) last = p + 1;
        n = (int)(last - p);
        if (n >= (int)sizeof line) n = (int)sizeof line - 1;
        { int k; for (k = 0; k < n; k++) line[k] = p[k]; line[n] = 0; }
        draw_text(x, y + ln * (8 * sc + 2), line, sc, col);
        ln++;
        p = last;
        while (*p == ' ') p++;
    }
    return ln;
}

static void num_str(char *b, uint32_t v, int digits)
{
    int i;
    for (i = digits - 1; i >= 0; i--) { b[i] = (char)('0' + v % 10); v /= 10; }
    b[digits] = 0;
}

/* ---- sprites ---- */
static void draw_sprite_n(int style, int colour, int piece, int x, int y, int cs);
static void draw_sprite(int style, int colour, int piece, int x, int y, int cs)
{
    draw_sprite_n(style, colour, piece, UI_X0 + K(x), K(y), K(cs));
}
/* x, y, cs in native pixels */
static void draw_sprite_n(int style, int colour, int piece, int x, int y, int cs)
{
    const uint32_t *sp = sprites[style][colour][piece];
    int i, j;
    if (cs == SPR) {
        for (j = 0; j < SPR; j++) {
            int py = y + j;
            if (py < 0 || py >= SCR_H) continue;
            for (i = 0; i < SPR; i++) {
                uint32_t s = sp[j * SPR + i], a = s >> 24;
                int px = x + i;
                if (!a || px < 0 || px >= SCR_W) continue;
                if (a >= 254) fbuf[py * SCR_W + px] = s & 0xFFFFFF;
                else fbuf[py * SCR_W + px] = blend(fbuf[py * SCR_W + px], s, a + (a >> 7));
            }
        }
        return;
    }
    /* bilinear resample, premultiplied */
    for (j = 0; j < cs; j++) {
        int py = y + j;
        uint32_t fy = (uint32_t)(((2 * j + 1) * SPR * 128) / cs) - 128;   /* 8.8 source coordinate, centre sampled */
        int y0, y1;
        uint32_t wy;
        if ((int32_t)fy < 0) fy = 0;
        y0 = (int)(fy >> 8); wy = fy & 255; y1 = y0 + 1 < SPR ? y0 + 1 : y0;
        if (y0 >= SPR) y0 = y1 = SPR - 1;
        if (py < 0 || py >= SCR_H) continue;
        for (i = 0; i < cs; i++) {
            int px = x + i, x0, x1;
            uint32_t fx = (uint32_t)(((2 * i + 1) * SPR * 128) / cs) - 128, wx, acc_a = 0, acc_r = 0, acc_g = 0, acc_b = 0, k;
            uint32_t w4[4], s4[4], A, d;
            if ((int32_t)fx < 0) fx = 0;
            x0 = (int)(fx >> 8); wx = fx & 255; x1 = x0 + 1 < SPR ? x0 + 1 : x0;
            if (x0 >= SPR) x0 = x1 = SPR - 1;
            if (px < 0 || px >= SCR_W) continue;
            w4[0] = (256 - wx) * (256 - wy); w4[1] = wx * (256 - wy); w4[2] = (256 - wx) * wy; w4[3] = wx * wy;
            s4[0] = sp[y0 * SPR + x0]; s4[1] = sp[y0 * SPR + x1]; s4[2] = sp[y1 * SPR + x0]; s4[3] = sp[y1 * SPR + x1];
            for (k = 0; k < 4; k++) {
                uint32_t a = s4[k] >> 24, w = w4[k] >> 8;     /* w: 0..256 */
                acc_a += w * a;
                acc_r += w * a * ((s4[k] >> 16) & 255);       /* <= 256*255*255 */
                acc_g += w * a * ((s4[k] >> 8) & 255);
                acc_b += w * a * (s4[k] & 255);
            }
            A = acc_a >> 8;
            if (A == 0) continue;
            if (A > 255) A = 255;
            d = fbuf[py * SCR_W + px];
            {
                uint32_t r = (((d >> 16) & 255) * (255 - A) >> 8) + (acc_r >> 16);
                uint32_t g = (((d >> 8) & 255) * (255 - A) >> 8) + (acc_g >> 16);
                uint32_t b = ((d & 255) * (255 - A) >> 8) + (acc_b >> 16);
                if (r > 255) r = 255;
                if (g > 255) g = 255;
                if (b > 255) b = 255;
                fbuf[py * SCR_W + px] = (r << 16) | (g << 8) | b;
            }
        }
    }
}

/* vertical gradient background */
static void draw_bg(void)
{
    int y, x;
    for (y = 0; y < SCR_H; y++) {
        uint32_t r = (uint32_t)(0x24 - (y * 0x12) / SCR_H), g = (uint32_t)(0x2C - (y * 0x14) / SCR_H), b = (uint32_t)(0x38 - (y * 0x1C) / SCR_H);
        uint32_t c = (r << 16) | (g << 8) | b;
        uint32_t *p = &fbuf[y * SCR_W];
        for (x = 0; x < SCR_W; x++) p[x] = c;
    }
}

/* ------------------------------------------------------------------ board themes */
static const uint32_t theme_light[3] = { 0xEEEED2, 0xF0D9B5, 0xDEE3E6 };
static const uint32_t theme_dark[3]  = { 0x769656, 0xB58863, 0x8CA2AD };
static const uint32_t theme_frame[3] = { 0x3B4A2E, 0x4A3322, 0x34424E };

/* ------------------------------------------------------------------ input */
#define KEY_ESC 1
static uint32_t held, next_rep[4];
static int esc_hit;

static uint32_t input_poll(void)
{
    int code, down, i;
    uint32_t now = plat_ms(), pr = 0;
    while (plat_key_event(&code, &down)) {
        if (code == KEY_ESC && down) esc_hit = 1;
        for (i = 0; i < B_COUNT; i++) {
            if (cfg.keymap[i] != code) continue;
            if (down) {
                if (!(held & (1u << i))) { held |= 1u << i; pr |= 1u << i; if (i < 4) next_rep[i] = now + 350; }
            } else {
                held &= ~(1u << i);
            }
        }
    }
    for (i = 0; i < 4; i++)
        if ((held & (1u << i)) && (int32_t)(now - next_rep[i]) >= 0) { pr |= 1u << i; next_rep[i] = now + 90; }
    return pr;
}
#define BT(b) (1u << (b))

/* ------------------------------------------------------------------ sound (integer synthesis, 44.1 kHz stereo S16) */
static int snd_ready;                    /* audio device opened */

typedef struct { int32_t a1, a2; } Coef;
static const Coef knock_coef[2][3] = {
    { { 32713, -16350 }, { 32548, -16322 }, { 31821, -16261 } },     /* piece on wood */
    { { 32729, -16359 }, { 32617, -16338 }, { 32073, -16291 } }      /* capture: lower and longer */
};
static const int32_t knock_gain[2][3] = { { 5, 4, 3 }, { 7, 5, 3 } };
static int knock_set, knock_exc, knock_left;     /* excitation samples left, samples until silence */
static int32_t ky1[3], ky2[3];
static uint32_t snd_rng = 0x1234567;

typedef struct { uint16_t f[4]; uint16_t ms; int16_t slide; } Note;
static const Note song_win[] = {
    { { 523 }, 110, 0 }, { { 659 }, 110, 0 }, { { 784 }, 110, 0 }, { { 1047 }, 230, 0 },
    { { 784 }, 100, 0 }, { { 1047 }, 100, 0 }, { { 1319 }, 340, 0 },
    { { 523, 659, 784, 1047 }, 900, 0 }
};
static const Note song_lose[] = {
    { { 466, 233 }, 340, 0 }, { { 440, 220 }, 340, 0 }, { { 415, 208 }, 340, 0 },
    { { 392, 196 }, 1100, -120 }
};
static const Note *song; static int song_n, song_i, song_pos, song_len, song_delay;
static uint32_t vph[4], vinc[4];

static void snd_stop(void) { song = 0; knock_left = 0; knock_exc = 0; }

static void snd_note_start(void)
{
    int k;
    const Note *n = &song[song_i];
    song_len = n->ms * 44; song_pos = 0;
    for (k = 0; k < 4; k++) vinc[k] = (uint32_t)n->f[k] * 97392u;
}

static void snd_play(const Note *s, int n)
{
    if (!cfg.sound || !snd_ready) return;
    song = s; song_n = n; song_i = 0; song_delay = 6000;
    snd_note_start();
}

static void snd_knock(int capture)
{
    int k;
    if (!cfg.sound || !snd_ready) return;
    knock_set = capture ? 1 : 0;
    knock_exc = 28; knock_left = 26000;
    for (k = 0; k < 3; k++) { ky1[k] = 0; ky2[k] = 0; }
}

static int snd_active(void) { return song != 0 || knock_left > 0; }

/* fill n stereo frames */
static void snd_fill(int16_t *out, int n)
{
    int i, k;
    for (i = 0; i < n; i++) {
        int32_t mix = 0;
        if (knock_left > 0) {
            int32_t x = 0, sum = 0;
            if (knock_exc > 0) {
                snd_rng ^= snd_rng << 13; snd_rng ^= snd_rng >> 17; snd_rng ^= snd_rng << 5;
                x = ((int32_t)(snd_rng >> 16) - 32768) >> 7;          /* +-256 */
                x = x * knock_exc / 28;                                 /* decaying click */
                knock_exc--;
            }
            for (k = 0; k < 3; k++) {
                int32_t y = (int32_t)(((int64_t)knock_coef[knock_set][k].a1 * ky1[k] + (int64_t)knock_coef[knock_set][k].a2 * ky2[k]) >> 14) + x * knock_gain[knock_set][k];
                if (y > 32000) y = 32000;
                if (y < -32000) y = -32000;
                ky2[k] = ky1[k]; ky1[k] = y;
                sum += y;
            }
            mix += sum >> 1;
            knock_left--;
        }
        if (song) {
            if (song_delay > 0) song_delay--;
            else {
                const Note *nt = &song[song_i];
                int32_t env = 26000, v = 0, nv = 0;
                int rem = song_len - song_pos;
                if (song_pos < 256) env = song_pos << 7;
                if (rem < 1500 && rem * 20 < env) env = rem * 20;
                for (k = 0; k < 4; k++) {
                    if (!nt->f[k]) continue;
                    {
                        int32_t p = (int32_t)(vph[k] >> 16), tri = p < 32768 ? p - 16384 : 49151 - p, pul = p < 16384 ? 8000 : -8000;
                        v += (tri + pul / 2) >> 1;
                        nv++;
                    }
                    vph[k] += vinc[k];
                    vinc[k] += (uint32_t)(int32_t)nt->slide;
                }
                if (nv > 1) v = v * 3 / (nv + 2);                 /* chords: keep the level */
                mix += (v * env) >> 15;
                if (++song_pos >= song_len) {
                    if (++song_i >= song_n) song = 0; else snd_note_start();
                }
            }
        }
        if (mix > 32767) mix = 32767;
        if (mix < -32767) mix = -32767;
        out[2 * i] = out[2 * i + 1] = (int16_t)mix;
    }
}

/* called by the platform layer while the app sleeps / polls input / runs the search clock */
static int16_t abuf[2 * 512];
static int abuf_n, abuf_pos;
void app_audio_pump(void)
{
    int guard;
    if (!snd_ready) return;
    for (guard = 0; guard < 4; guard++) {
        int w;
        if (abuf_pos >= abuf_n) {
            if (!snd_active()) return;
            snd_fill(abuf, 512);
            abuf_n = 512; abuf_pos = 0;
        }
        w = plat_audio_write(abuf + 2 * abuf_pos, abuf_n - abuf_pos);
        if (w <= 0) return;
        abuf_pos += w;
    }
}

/* ------------------------------------------------------------------ game state */
typedef enum { SC_MENU, SC_GAME } Scene;

static int level, player, pstyle, theme;
static int pz_mode, pz_idx, pz_solved, pz_wrong, pz_step;
static int cur, sel, over, thinking, full, game_active;
static int hint_from = -1, hint_to = -1;
static uint8_t target[64];
static uint8_t snap[64];
static MC_LastMove snap_lm;
static int snap_chk;
static int ai_side;
static uint32_t clock_ms[2], last_tick, think_start, think_now;
static int skip_search;
static int promo_sel = -1;           /* >=0 while the promotion dialog is shown */
static int banner_on, banner_hidden;
static int status_cache, res_done;
static int anim_to = -1, anim_from = -1, anim_k, anim_n = 10, anim_piece, anim_draw = 1;

/* thinking time limits (ms); 0 = unlimited (A stops the search) */
/* think-time limit per level (ms). 5: 45 s, 6: 3 min (target 2-4 min per move on the A53) */
static const uint32_t level_ms[7] = { 0, 250, 800, 2500, 7000, 45000, 180000 };

static int bs = 56, ox = 24, oy = 10;

/* computer-vs-computer test mode */
static int cvc, cv_w = 2, cv_b = 4, paused, start_pend, want_cvc;
static int no_cursor;
static uint8_t hlmask[64];
static void (*render_fn)(void);

/* move log of the running game (needed for save/load and analysis) */
#define MAXLOG 800
static uint16_t mvlog[MAXLOG];
static int nlog, log_full;
static int16_t an_ev[MAXLOG + 1];        /* score of position j, side-to-move view, centipawns */
static uint16_t an_best[MAXLOG + 1];     /* best move found in position j (from | to << 6), 0xFFFF = none */
static uint8_t an_ok[MAXLOG + 1];

static int play(int f, int t, int pr)
{
    int r = make_move(f, t, pr);
    if (r == MC_OK && !pz_mode) {
        if (nlog < MAXLOG) { mvlog[nlog] = (uint16_t)(f | (t << 6) | (pr << 12)); an_ok[nlog + 1] = 0; nlog++; }
        else log_full = 1;
    }
    return r;
}

/* rebuild the engine position from the log (first `upto` plies) */
static void rebuild(int upto)
{
    int i;
    init_engine(1);
    for (i = 0; i < upto; i++) make_move(mvlog[i] & 63, (mvlog[i] >> 6) & 63, mvlog[i] >> 12);
}

static int cur_side(void) { return thinking ? ai_side : side_to_move(); }

static void memset_u8(uint8_t *p, int v, int n) { while (n-- > 0) *p++ = (uint8_t)v; }

static void take_snap(void)
{
    int sq;
    snap_lm = get_last_move();
    snap_chk = -1;
    for (sq = 0; sq < 64; sq++) snap[sq] = (uint8_t)get_piece(sq);
    if (is_check()) {
        int ks = side_to_move();
        for (sq = 0; sq < 64; sq++) if (snap[sq] == (uint8_t)((ks << 7) | MC_KING)) snap_chk = sq;
    }
    status_cache = game_status();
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

static void set_geometry(void)
{
    if (full) { bs = 60; ox = 80; oy = 0; }
    else { bs = 56; ox = 24; oy = 8; }
}

static void draw_labels_windowed(void)
{
    int i;
    char b[2];
    b[1] = 0;
    for (i = 0; i < 8; i++) {
        int f = player == MC_WHITE ? i : 7 - i;
        int r = player == MC_WHITE ? 7 - i : i;
        b[0] = (char)('A' + f);
        text_raw(ox + i * bs + bs / 2 - 5, oy + 8 * bs + 8, b, 2, 0xB8C0CC);
        b[0] = (char)('1' + r);
        text_raw(ox - 17, oy + i * bs + bs / 2 - 7, b, 2, 0xB8C0CC);
    }
}

static void draw_board(void)
{
    int sq, i, j;
    uint32_t t = plat_ms();
    if (!full) {
        fill_rect(ox - 8, oy - 8, 8 * bs + 16, 8 * bs + 16, theme_frame[theme]);
        frame_rect(ox - 8, oy - 8, 8 * bs + 16, 8 * bs + 16, 2, 0x6C7A88);
    }
    for (sq = 0; sq < 64; sq++) {
        int col, row, x, y, f = sq & 7, r = sq >> 3, light = ((f + r) & 1);
        uint32_t base = light ? theme_light[theme] : theme_dark[theme];
        sq_to_screen(sq, &col, &row);
        x = ox + col * bs; y = oy + row * bs;
        {
            int nx0 = UI_X0 + K(x), nx1 = UI_X0 + K(x + bs), ny0 = K(y), ny1 = K(y + bs), nh = ny1 - ny0;
            for (j = 0; j < nh; j++) {                         /* subtle vertical shading, native resolution */
                int d = 6 - (j * 12) / nh;
                uint32_t rr = ((base >> 16) & 255) + (uint32_t)d, gg = ((base >> 8) & 255) + (uint32_t)d, bb = (base & 255) + (uint32_t)d;
                if (rr > 255) rr = 255;
                if (gg > 255) gg = 255;
                if (bb > 255) bb = 255;
                {
                    uint32_t c = (rr << 16) | (gg << 8) | bb, *p = &fbuf[(ny0 + j) * SCR_W + nx0];
                    for (i = 0; i < nx1 - nx0; i++) p[i] = c;
                }
            }
        }
        if (snap_lm.valid && (sq == snap_lm.from || sq == snap_lm.to)) fill_rect_a(x, y, bs, bs, 0xF2D43A, 110);
        if (sq == hint_from || sq == hint_to) fill_rect_a(x, y, bs, bs, 0x3A8CF2, 140);
        if (hlmask[sq]) fill_rect_a(x, y, bs, bs, 0x3A8CF2, 120);
        if (sq == snap_chk) { disc(x + bs / 2, y + bs / 2, bs / 2 + 2, 0, 0xE02020, 200); }
        if (sq == sel) fill_rect_a(x, y, bs, bs, 0x30E060, 130);
    }
    for (sq = 0; sq < 64; sq++) {
        int col, row, x, y, pc = snap[sq];
        sq_to_screen(sq, &col, &row);
        x = ox + col * bs; y = oy + row * bs;
        if (full) {                                           /* coordinates inside the squares */
            char b[2];
            b[1] = 0;
            if (row == 7) { b[0] = (char)('A' + (sq & 7)); text_raw(x + bs - 11, y + bs - 15, b, 1 + 1, ((sq & 7) + (sq >> 3)) & 1 ? 0x769656 : 0xEEEED2); }
            if (col == 0) { b[0] = (char)('1' + (sq >> 3)); text_raw(x + 3, y + 2, b, 2, ((sq & 7) + (sq >> 3)) & 1 ? 0x769656 : 0xEEEED2); }
        }
        if (!pc || sq == anim_to) continue;
        draw_sprite(pstyle, (pc >> 7) & 1, (pc & 7) - 1, x, y, bs);
    }
    /* legal-move markers */
    for (sq = 0; sq < 64; sq++) {
        int col, row, x, y;
        if (!target[sq]) continue;
        sq_to_screen(sq, &col, &row);
        x = ox + col * bs; y = oy + row * bs;
        if (snap[sq]) disc(x + bs / 2, y + bs / 2, bs / 2 - 1, bs / 2 - 7, 0xD03030, 190);
        else disc(x + bs / 2, y + bs / 2, bs / 7 + 1, 0, 0x203020, 150);
    }
    /* sliding piece */
    if (anim_to >= 0 && anim_draw) {
        int c0, r0, c1, r1, x0, y0, x1, y1, x, y;
        sq_to_screen(anim_from, &c0, &r0);
        sq_to_screen(anim_to, &c1, &r1);
        x0 = ox + c0 * bs; y0 = oy + r0 * bs; x1 = ox + c1 * bs; y1 = oy + r1 * bs;
        x = x0 + (x1 - x0) * anim_k / anim_n; y = y0 + (y1 - y0) * anim_k / anim_n;
        draw_sprite(pstyle, (anim_piece >> 7) & 1, (anim_piece & 7) - 1, x, y, bs);
    }
    /* cursor */
    if (!thinking && promo_sel < 0 && !no_cursor) {
        int col, row, x, y, pulse = (int)((t / 300) & 1);
        sq_to_screen(cur, &col, &row);
        x = ox + col * bs; y = oy + row * bs;
        frame_rect(x, y, bs, bs, 3, pulse ? 0xFFE040 : 0xFFB020);
        frame_rect(x + 3, y + 3, bs - 6, bs - 6, 1, 0x20202080 & 0xFFFFFF);
    }
    if (!full) draw_labels_windowed();
}

/* chess-clock box */
static void clock_box(int x, int y, int w, int side, int active)
{
    uint32_t s = clock_ms[side] / 1000, m = s / 60;
    char b[12];
    fill_rect(x, y, w, 34, active ? 0x3A4A2A : 0x1A2028);
    frame_rect(x, y, w, 34, 2, active ? 0xF2D43A : 0x4A5666);
    fill_rect(x + 7, y + 9, 16, 16, side ? 0x202020 : 0xF0F0F0);
    frame_rect(x + 7, y + 9, 16, 16, 1, 0x909090);
    if (m > 99) m = 99;
    num_str(b, m, 2); b[2] = ':'; num_str(b + 3, s % 60, 2);
    draw_text(x + w - 5 * 12 - 8, y + 9, b, 2, 0xFFFFFF);
}

static void draw_panel(void)
{
    int px = 488, pw = 144, y;
    char b[24];
    const char *m = TX(T_YOURMOVE);
    uint32_t col = 0xFFFFFF;
    int st = status_cache;
    draw_text_c(px + pw / 2, 14, TX(T_TITLE), 2, 0xF2D43A);
    if (pz_mode) {
        draw_text(px, 42, TX(T_PUZZLE), 2, 0xFFFFFF);
        num_str(b, (uint32_t)pz_idx + 1, 2); b[2] = '/'; num_str(b + 3, N_PUZZLES, 2);
        draw_text(px + 84, 42, b, 2, 0xF2D43A);
        draw_text(px, 62, TX(T_MATEIN), 2, 0xFFFFFF);
        b[0] = (char)('0' + puzzles[pz_idx].mate_in); b[1] = 0;
        draw_text(px + 84, 62, b, 2, 0xF2D43A);
    } else {
        if (cvc) {
            b[0] = (char)('0' + cv_w); b[1] = 0;
            draw_text(px, 42, TX(T_WHITE_S), 2, 0xFFFFFF); draw_text(px + 108, 42, b, 2, 0xF2D43A);
            b[0] = (char)('0' + cv_b);
            draw_text(px, 62, TX(T_BLACK_S), 2, 0xFFFFFF); draw_text(px + 108, 62, b, 2, 0xF2D43A);
        } else {
            draw_text(px, 42, TX(T_LEVEL), 2, 0xFFFFFF);
            b[0] = (char)('0' + level); b[1] = 0;
            draw_text(px + 108, 42, b, 2, 0xF2D43A);
        }
        clock_box(px, cvc ? 82 : 70, pw, MC_BLACK, cur_side() == MC_BLACK && !over);
        clock_box(px, cvc ? 118 : 110, pw, MC_WHITE, cur_side() == MC_WHITE && !over);
    }
    y = 160;
    if (thinking) {
        uint32_t secs = (think_now - think_start) / 1000;
        draw_text(px, y, TX(T_THINK), 2, 0xF2D43A);
        if (secs < 60) { num_str(b, secs, 2); draw_text(px + 108, y, b, 2, 0xF2D43A); }
        else { num_str(b, secs / 60 > 9 ? 9 : secs / 60, 1); b[1] = ':'; num_str(b + 2, secs % 60, 2); draw_text(px + 84, y, b, 2, 0xF2D43A); }
        draw_text(px, y + 20, TX(T_DEPTH), 2, 0xFFFFFF);
        num_str(b, mc_last_depth, 2);
        draw_text(px + 108, y + 20, b, 2, 0xFFFFFF);
        if (think_now - think_start >= 1500) draw_wrap(px, y + 44, pw, TX(T_NOW), 2, 0xB8F2B8);
    } else if (pz_mode) {
        m = pz_solved ? TX(T_CORRECT) : pz_wrong ? TX(T_WRONG) : TX(T_YOURMOVE);
        draw_wrap(px, y, pw, m, 2, pz_wrong ? 0xFF8080 : 0xF2D43A);
        if (pz_solved) draw_wrap(px, y + 40, pw, TX(T_NEXT), 2, 0xFFFFFF);
    } else if (st == MC_ST_MATE) {
        draw_text(px, y, TX(T_MATE), 2, 0xF2D43A);
        if (cvc) draw_wrap(px, y + 20, pw, side_to_move() == MC_BLACK ? TX(T_WWIN) : TX(T_BWIN), 2, 0xF2D43A);
        else {
            draw_wrap(px, y + 20, pw, side_to_move() == player ? TX(T_LOSE) : TX(T_WIN), 2, 0xF2D43A);
            if (side_to_move() != player) draw_wrap(px, y + 60, pw, txt[1][T_B1], 2, 0xF2D43A);
        }
    } else if (st == MC_ST_STALEMATE) {
        draw_text(px, y, TX(T_STALE), 2, 0xF2D43A);
    } else if (st == MC_ST_DRAW) {
        draw_text(px, y, TX(T_DRAW), 2, 0xF2D43A);
    } else if (cvc) {
        draw_wrap(px, y, pw, paused ? TX(T_PAUSED) : TX(T_CVC), 2, 0xF2D43A);
        if (st == MC_ST_CHECK) draw_text(px, y + 60, TX(T_CHECK), 2, 0xFF8060);
    } else {
        draw_text(px, y, m, 2, col);
        if (st == MC_ST_CHECK) draw_text(px, y + 20, TX(T_CHECK), 2, 0xFF8060);
    }
    if (!pz_mode && snap_lm.valid) {
        char lb[6];
        draw_wrap(px, 262, pw, TX(T_LAST), 2, 0xB8C0CC);
        lb[0] = (char)('A' + (snap_lm.from & 7)); lb[1] = (char)('1' + (snap_lm.from >> 3)); lb[2] = '-';
        lb[3] = (char)('A' + (snap_lm.to & 7)); lb[4] = (char)('1' + (snap_lm.to >> 3)); lb[5] = 0;
        draw_text(px, 300, lb, 2, 0xF2D43A);
    }
    y = 342;
    if (cvc) {
        draw_text(px, y + 36, TX(T_PAUSEH), 2, 0xB8C0CC);
        draw_text(px, y + 54, TX(T_H3), 2, 0xB8C0CC);
        draw_text(px, y + 72, TX(T_H6), 2, 0xB8C0CC);
        return;
    }
    draw_text(px, y, TX(T_H1), 2, 0xB8C0CC);
    draw_text(px, y + 18, TX(T_H2), 2, 0xB8C0CC);
    draw_text(px, y + 36, TX(T_H3), 2, 0xB8C0CC);
    draw_text(px, y + 54, TX(pz_mode ? T_H4P : T_H4), 2, 0xB8C0CC);
    draw_text(px, y + 72, TX(T_H5), 2, 0xB8C0CC);
    draw_text(px, y + 90, TX(T_H6), 2, 0xB8C0CC);
}

static void draw_side_full(void)
{
    const char *m = TX(T_YOURMOVE);
    int st = status_cache;
    char b[12];
    if (thinking) m = TX(T_THINK);
    else if (pz_mode) m = pz_solved ? TX(T_CORRECT) : pz_wrong ? TX(T_WRONG) : TX(T_YOURMOVE);
    else if (st == MC_ST_MATE) m = cvc ? (side_to_move() == MC_BLACK ? TX(T_WWIN) : TX(T_BWIN)) : side_to_move() == player ? TX(T_LOSE) : TX(T_WIN);
    else if (st == MC_ST_STALEMATE) m = TX(T_STALE);
    else if (st == MC_ST_DRAW) m = TX(T_DRAW);
    else if (st == MC_ST_CHECK) m = TX(T_CHECK);
    draw_wrap(4, 150, 74, m, 2, 0xF2D43A);
    if (!pz_mode) {
        uint32_t s0 = clock_ms[MC_WHITE] / 1000, s1 = clock_ms[MC_BLACK] / 1000;
        draw_text(4, 20, TX(T_WHITE_S), 2, 0xFFFFFF);
        num_str(b, s0 / 60 > 99 ? 99 : s0 / 60, 2); b[2] = ':'; num_str(b + 3, s0 % 60, 2);
        draw_text(4, 40, b, 2, cur_side() == MC_WHITE ? 0xF2D43A : 0xB8C0CC);
        draw_text(564, 20, TX(T_BLACK_S), 2, 0xFFFFFF);
        num_str(b, s1 / 60 > 99 ? 99 : s1 / 60, 2); b[2] = ':'; num_str(b + 3, s1 % 60, 2);
        draw_text(564, 40, b, 2, cur_side() == MC_BLACK ? 0xF2D43A : 0xB8C0CC);
    }
    if (thinking) {
        uint32_t secs = (think_now - think_start) / 1000;
        if (secs < 60) num_str(b, secs, 2);
        else { num_str(b, secs / 60 > 9 ? 9 : secs / 60, 1); b[1] = ':'; num_str(b + 2, secs % 60, 2); }
        draw_text(564, 150, b, 2, 0xF2D43A);
        draw_text(564, 170, "D", 2, 0xFFFFFF);
        num_str(b, mc_last_depth, 2);
        draw_text(576, 170, b, 2, 0xFFFFFF);
    }
}

/* confetti for the win banner */
typedef struct { int x, y, vx, vy; uint32_t c; } Conf;
static Conf conf[48];
static uint32_t rng = 12345;
static uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }
static void conf_init(void)
{
    int i;
    static const uint32_t pal[6] = { 0xF2D43A, 0xE04040, 0x40C060, 0x4090F0, 0xF080D0, 0xFFFFFF };
    for (i = 0; i < 48; i++) {
        conf[i].x = (int)(rnd() % 640) << 4; conf[i].y = -(int)(rnd() % 480) << 4;
        conf[i].vx = (int)(rnd() % 17) - 8; conf[i].vy = 20 + (int)(rnd() % 30); conf[i].c = pal[rnd() % 6];
    }
}
static void conf_step_draw(void)
{
    int i;
    for (i = 0; i < 48; i++) {
        conf[i].x += conf[i].vx; conf[i].y += conf[i].vy;
        if ((conf[i].y >> 4) > 480) { conf[i].y = -160; conf[i].x = (int)(rnd() % 640) << 4; }
        fill_rect(conf[i].x >> 4, conf[i].y >> 4, 6, 6, conf[i].c);
    }
}

static void draw_banner(void)
{
    int bw = 380, bh = 210, x = ox + 4 * bs - bw / 2, y = oy + 4 * bs - bh / 2, i;
    fill_rect_a(ox, oy, 8 * bs, 8 * bs, 0x000000, 110);
    conf_step_draw();
    fill_rect(x, y, bw, bh, 0x1B2430);
    frame_rect(x, y, bw, bh, 4, 0xF2D43A);
    frame_rect(x + 8, y + 8, bw - 16, bh - 16, 1, 0xB89A20);
    for (i = 0; i < 3; i++) draw_text_c(x + bw / 2, y + 26 + i * 52, banner[i], 5, i == 2 ? 0xF2D43A : 0xFFFFFF);
}

static void draw_promo(void)
{
    static const uint8_t order[4] = { MC_QUEEN, MC_ROOK, MC_BISHOP, MC_KNIGHT };
    int i, w = 4 * 70 + 20, x = ox + 4 * bs - w / 2, y = oy + 4 * bs - 70;
    fill_rect(x, y, w, 140, 0x1B2430);
    frame_rect(x, y, w, 140, 3, 0xF2D43A);
    draw_text_c(x + w / 2, y + 10, TX(T_PROMO), 2, 0xF2D43A);
    for (i = 0; i < 4; i++) {
        int px = x + 10 + i * 70 + 7;
        if (i == promo_sel) { fill_rect(px - 7, y + 34, 70, 70, 0x40603A); frame_rect(px - 7, y + 34, 70, 70, 2, 0xF2D43A); }
        draw_sprite(pstyle, player == MC_BLACK ? 1 : 0, order[i] - 1, px, y + 40, 56);
    }
    draw_text_c(x + w / 2, y + 112, TX(T_PROMOHINT), 2, 0xB8C0CC);
}

static void render_game(void)
{
    draw_bg();
    draw_board();
    if (full) draw_side_full(); else draw_panel();
    if (banner_on && !banner_hidden) draw_banner();
    if (promo_sel >= 0) draw_promo();
    app_flip();
}

/* ------------------------------------------------------------------ game logic */
static int exit_req;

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

#ifdef TESTWIN
#define TEST_PZ_OK 1
#else
#define TEST_PZ_OK (!pz_mode)
#endif
static void update_banner(void)
{
    banner_on = 0;
    if (TEST_PZ_OK && !cvc && status_cache == MC_ST_MATE && side_to_move() != player) {
        if (!banner_on) { conf_init(); }
        banner_on = 1;
    }
}

static void check_over(void)
{
    over = (status_cache == MC_ST_MATE || status_cache == MC_ST_STALEMATE || status_cache == MC_ST_DRAW || log_full);
    if (over) { int was = banner_on; update_banner(); if (!was) banner_hidden = 0; } else { banner_on = 0; banner_hidden = 0; res_done = 0; }
}

static void tick_clock(void)
{
    uint32_t now = plat_ms(), dt = now - last_tick;
    last_tick = now;
    if (over || pz_mode || game_active == 0) return;
    clock_ms[cur_side()] += dt;
}

static void result_sound(void)
{
    if (!over || res_done) return;
    if (cvc) { res_done = 1; return; }
    if (pz_mode) { if (pz_solved) { res_done = 1; snd_play(song_win, (int)(sizeof song_win / sizeof song_win[0])); } return; }
    if (status_cache == MC_ST_MATE) {
        res_done = 1;
        if (side_to_move() != player) snd_play(song_win, (int)(sizeof song_win / sizeof song_win[0]));
        else snd_play(song_lose, (int)(sizeof song_lose / sizeof song_lose[0]));
    }
}

/* Smooth piece slide: the scene is rendered once without the moving piece and cached; every frame then only
   restores the dirty rectangle and draws the sprite at its time-based, eased, native-resolution position. */
static uint32_t bgbuf[SCR_W * SCR_H];

static void animate(int from, int to, int pc, int cap)
{
    int c0, r0, c1, r1, dist, dur, cs, ax0, ay0, ax1, ay1, px = 0, py = 0, have = 0;
    uint32_t t0, t;
    int anim_frames = 0;
    sq_to_screen(from, &c0, &r0);
    sq_to_screen(to, &c1, &r1);
    dist = (c1 > c0 ? c1 - c0 : c0 - c1) > (r1 > r0 ? r1 - r0 : r0 - r1) ? (c1 > c0 ? c1 - c0 : c0 - c1) : (r1 > r0 ? r1 - r0 : r0 - r1);
    dur = 150 + 40 * dist;
    cs = K(bs);
    ax0 = UI_X0 + K(ox + c0 * bs); ay0 = K(oy + r0 * bs);
    ax1 = UI_X0 + K(ox + c1 * bs); ay1 = K(oy + r1 * bs);
    anim_from = from; anim_to = to; anim_piece = pc; anim_draw = 0;
    flip_skip = 1;
    (render_fn ? render_fn : render_game)();
    flip_skip = 0;
    memcpy(bgbuf, fbuf, sizeof fbuf);
    t0 = plat_ms();
    for (;;) {
        int p, p2, p3, e, x, y;
        t = plat_ms() - t0;
#ifdef ANIM_DEBUG
        { extern int dprintf(int, const char *, ...); if (anim_frames < 4) dprintf(2, "frame %d t=%u dur=%d\n", anim_frames, (unsigned)t, dur); }
#endif
        p = t >= (uint32_t)dur ? 1024 : (int)(t * 1024u / (uint32_t)dur);
        p2 = p * p >> 10; p3 = p2 * p >> 10;
        e = 3 * p2 - 2 * p3;                                    /* smoothstep ease-in-out, 0..1024 */
        x = ax0 + (ax1 - ax0) * e / 1024; y = ay0 + (ay1 - ay0) * e / 1024;
        if (have) {                                             /* restore the previous sprite rectangle */
            int j, y0 = py < 0 ? 0 : py, y1 = py + cs > SCR_H ? SCR_H : py + cs;
            int x0 = px < 0 ? 0 : px, x1 = px + cs > SCR_W ? SCR_W : px + cs;
            for (j = y0; j < y1; j++) memcpy(&fbuf[j * SCR_W + x0], &bgbuf[j * SCR_W + x0], (unsigned)(x1 - x0) * 4u);
        }
        draw_sprite_n(pstyle, (anim_piece >> 7) & 1, (anim_piece & 7) - 1, x, y, cs);
        px = x; py = y; have = 1; anim_frames++;
        plat_flip();
        if (p >= 1024) break;
        plat_sleep(1);
    }
#ifdef ANIM_DEBUG
    { extern int dprintf(int, const char *, ...); dprintf(2, "anim: dist %d dur %d ms, frames %d, real %u ms\n", dist, dur, anim_frames, (unsigned)(plat_ms() - t0)); }
#endif
    anim_draw = 1; anim_to = -1;
    (render_fn ? render_fn : render_game)();                    /* final frame with the piece in place */
    snd_knock(cap);
    result_sound();
}

static uint32_t clk_calls, clk_last_paint, clk_cached;

static uint32_t search_clock(void)
{
    uint32_t t;
    if (++clk_calls & 255) return clk_cached;
    t = plat_ms();
    think_now = t;
    {
        uint32_t p = input_poll();
        if (p & BT(B_X)) { full = !full; set_geometry(); }
        if ((p & BT(B_A)) && t - think_start >= 1500) skip_search = 1;
        if (p & BT(B_START)) { start_pend = 1; skip_search = 1; }
        if (esc_hit) skip_search = 1;
    }
    if (t - clk_last_paint >= 120) {
        clk_last_paint = t;
        { uint32_t d = t - last_tick; last_tick = t; clock_ms[ai_side] += d; }
        render_game();
    }
    clk_cached = skip_search ? t + 0x80000000UL : t;
    return clk_cached;
}

static void ai_turn(void)
{
    MC_Move m;
    int pc, lv;
    uint32_t lim;
    if (over || (!cvc && side_to_move() == player)) return;
    ai_side = side_to_move();
    lv = cvc ? (ai_side == MC_BLACK ? cv_b : cv_w) : level;
    mc_set_level(lv);
    lim = level_ms[lv];
    if (cvc && !lim) lim = 4000;
    tick_clock();
    take_snap();
    thinking = 1; skip_search = 0;
    think_start = think_now = plat_ms();
    clk_calls = 0; clk_cached = think_start; clk_last_paint = 0;
    mc_set_clock(search_clock, lim ? lim : 0x7FFFFFFFUL);
    render_game();
    m = get_ai_move();
    thinking = 0;
    last_tick = plat_ms();
    if (m.from != MC_NONE) {
        pc = get_piece(m.from);
        play(m.from, m.to, m.promo ? m.promo : 0);
        take_snap();
        check_over();
        animate(m.from, m.to, pc, (m.flags & MC_F_CAPTURE) != 0);
    } else {
        take_snap();
        check_over();
    }
}

static void puzzle_load(void)
{
    init_engine(2);
    mc_set_fen(puzzles[pz_idx].fen);
    player = side_to_move();
    clear_targets();
    over = 0; thinking = 0; banner_on = 0; res_done = 0;
    pz_solved = pz_wrong = pz_step = 0;
    cur = player == MC_WHITE ? 12 : 51;
    hint_from = hint_to = -1;
    take_snap();
}

static void puzzle_after_move(void)
{
    const Puzzle *z = &puzzles[pz_idx];
    MC_LastMove lm = get_last_move();
    int st = game_status();
    pz_step++;
    if (st == MC_ST_MATE) {
        pz_solved = 1; over = 1;
        take_snap();
        check_over();
        result_sound();
    } else if (pz_step == 1 && z->mate_in == 2 && lm.from == z->sol[0] && lm.to == z->sol[1]) {
        take_snap();
        render_game();
        ai_turn();
        return;
    } else {
        undo_move();
        pz_step--;
        pz_wrong = 1;
    }
    take_snap();
}

static int ask_promotion(void)
{
    static const uint8_t order[4] = { MC_QUEEN, MC_ROOK, MC_BISHOP, MC_KNIGHT };
    int k = 0;
    for (;;) {
        uint32_t p;
        promo_sel = k;
        render_game();
        plat_sleep(16);
        p = input_poll();
        if (p & BT(B_LEFT)) { if (k > 0) k--; }
        if (p & BT(B_RIGHT)) { if (k < 3) k++; }
        if (p & (BT(B_A) | BT(B_START))) { promo_sel = -1; return order[k]; }
    }
}

static void try_select(void)
{
    int pc = get_piece(cur);
    hint_from = hint_to = -1;
    if (sel < 0) {
        if (pc && ((pc >> 7) & 1) == player && side_to_move() == player) {
            pz_wrong = 0;
            sel = cur;
            set_targets(sel);
        }
        return;
    }
    if (cur == sel) { clear_targets(); return; }
    if (pc && ((pc >> 7) & 1) == player) { sel = cur; set_targets(sel); return; }
    if (target[cur]) {
        int from = sel, mp = get_piece(sel), cap = get_piece(cur) != 0 || ((mp & 7) == MC_PAWN && (sel & 7) != (cur & 7)), r;
        r = play(sel, cur, 0);
        if (r == MC_NEED_PROMO) {
            int pr = ask_promotion();
            r = play(from, cur, pr);
        }
        if (r == MC_OK) {
            int to = cur;
            clear_targets();
            take_snap();
            animate(from, to, mp, cap);
            if (pz_mode) { puzzle_after_move(); return; }
            check_over();
            result_sound();
            ai_turn();
        }
    }
}

static void do_hint(void)
{
    MC_Move m;
    if (over || thinking || cvc || side_to_move() != player) return;
    if (pz_mode) {
        hint_from = puzzles[pz_idx].sol[0]; hint_to = puzzles[pz_idx].sol[1];
        return;
    }
    ai_side = player;
    thinking = 1; skip_search = 0;
    think_start = think_now = plat_ms();
    clk_calls = 0; clk_cached = think_start; clk_last_paint = 0;
    mc_set_level(level < 4 ? 4 : level);
    mc_set_clock(search_clock, 1800);
    take_snap();
    m = get_ai_move();
    mc_set_level(level);
    thinking = 0;
    last_tick = plat_ms();
    if (m.from != MC_NONE) { hint_from = m.from; hint_to = m.to; }
}

static void reset_state(void)
{
    pstyle = cfg.pstyle; theme = cfg.theme;
    full = 0; set_geometry();
    over = 0; thinking = 0; banner_on = 0; banner_hidden = 0; promo_sel = -1; anim_to = -1; res_done = 0; snd_stop();
    hint_from = hint_to = -1; paused = 0; start_pend = 0; no_cursor = 0;
    memset_u8(hlmask, 0, 64);
    clock_ms[0] = clock_ms[1] = 0;
    nlog = 0; log_full = 0; memset_u8(an_ok, 0, sizeof an_ok);
    render_fn = 0;
}

static void new_game(void)
{
    level = cfg.level; player = cfg.player;
    pz_mode = cfg.pz_mode && !want_cvc; pz_idx = cfg.pz_idx;
    cvc = want_cvc; cv_w = cfg.tw; cv_b = cfg.tb;
    reset_state();
    if (cvc) player = MC_WHITE;
    if (pz_mode) puzzle_load();
    else { init_engine(level); mc_seed(plat_ms()); player = cvc ? MC_WHITE : cfg.player; }
    clear_targets();
    cur = player == MC_WHITE ? 12 : 51;
    take_snap();
    last_tick = plat_ms();
    game_active = 1;
    render_game();
    if (!pz_mode && !cvc) ai_turn();
}

/* ------------------------------------------------------------------ save / load */
typedef struct { int32_t magic, n, level, player, cvc, lw, lb, pad; uint32_t clk[2]; uint16_t mv[MAXLOG]; } Save;
#define SAVE_MAGIC 0x4D435356
#define SAVE_HDR ((int)__builtin_offsetof(Save, mv))
static Save sv;
static const char *const slot_file[3] = { "save1.dat", "save2.dat", "save3.dat" };
static int slot_info[3] = { -1, -1, -1 };      /* number of plies or -1 = empty */

static int read_slot(int i)
{
    int r = plat_fload(slot_file[i], &sv, (int)sizeof sv);
    if (r < SAVE_HDR || sv.magic != SAVE_MAGIC || sv.n < 1 || sv.n > MAXLOG || r < SAVE_HDR + 2 * sv.n ||
        sv.level < 1 || sv.level > 6 || sv.lw < 1 || sv.lw > 6 || sv.lb < 1 || sv.lb > 6) return 0;
    return 1;
}

static void slots_refresh(void)
{
    int i;
    for (i = 0; i < 3; i++) slot_info[i] = read_slot(i) ? sv.n : -1;
}

static int can_save(void) { return game_active && !pz_mode && nlog > 0 && !log_full; }

static int save_game(int i)
{
    int k;
    if (!can_save()) return -1;
    sv.magic = SAVE_MAGIC; sv.n = nlog; sv.level = level; sv.player = player; sv.cvc = cvc;
    sv.lw = cv_w; sv.lb = cv_b; sv.pad = 0; sv.clk[0] = clock_ms[0]; sv.clk[1] = clock_ms[1];
    for (k = 0; k < nlog; k++) sv.mv[k] = mvlog[k];
    if (plat_fsave(slot_file[i], &sv, SAVE_HDR + 2 * nlog) != SAVE_HDR + 2 * nlog) return 0;
    slot_info[i] = nlog;
    return 1;
}

/* 1 = loaded, 0 = empty / damaged slot */
static int load_game(int i)
{
    int k;
    if (!read_slot(i)) return 0;
    level = sv.level; player = sv.player & 1; cvc = sv.cvc & 1; cv_w = sv.lw; cv_b = sv.lb; pz_mode = 0;
    reset_state();
    init_engine(level); mc_seed(plat_ms());
    for (k = 0; k < sv.n; k++) {
        if (make_move(sv.mv[k] & 63, (sv.mv[k] >> 6) & 63, sv.mv[k] >> 12) != MC_OK) { game_active = 0; return 0; }
        mvlog[k] = sv.mv[k];
    }
    nlog = sv.n;
    clock_ms[0] = sv.clk[0]; clock_ms[1] = sv.clk[1];
    clear_targets();
    cur = player == MC_WHITE ? 12 : 51;
    take_snap();
    check_over();
    last_tick = plat_ms();
    game_active = 1;
    return 1;
}

/* bring the engine back to the running game after analysis / lessons */
static void restore_game(void)
{
    int i;
    for (i = 0; i < 64; i++) hlmask[i] = 0;
    no_cursor = 0; render_fn = 0; anim_to = -1; over = 0; thinking = 0;
    player = cvc ? MC_WHITE : player;
    set_geometry();
    if (!game_active) return;
    if (pz_mode) { puzzle_load(); return; }
    rebuild(nlog);
    mc_set_level(cvc ? cv_w : level);
    clear_targets();
    take_snap();
    check_over();
    last_tick = plat_ms();
}

/* returns when the player presses START (back to the menu) or asks to exit */
static void game_loop(void)
{
    for (;;) {
        uint32_t p;
        int col, row, moved = 0;
        tick_clock();
        render_game();
        plat_sleep(12);
        p = input_poll();
        if (esc_hit) { esc_hit = 0; exit_req = 1; return; }
        if (start_pend) { start_pend = 0; return; }
        if (p & BT(B_START)) return;
        sq_to_screen(cur, &col, &row);
        if (p & BT(B_LEFT))  { if (col > 0) { col--; moved = 1; } }
        if (p & BT(B_RIGHT)) { if (col < 7) { col++; moved = 1; } }
        if (p & BT(B_UP))    { if (row > 0) { row--; moved = 1; } }
        if (p & BT(B_DOWN))  { if (row < 7) { row++; moved = 1; } }
        if (moved) cur = screen_to_sq(col, row);
        if (banner_on && !banner_hidden && (p & (BT(B_A) | BT(B_B)))) { banner_hidden = 1; continue; }
        if (pz_mode && pz_solved && (p & BT(B_A))) {
            pz_idx = (pz_idx + 1) % N_PUZZLES;
            cfg.pz_idx = pz_idx;
            puzzle_load();
            continue;
        }
        if (cvc) { if ((p & BT(B_A)) && !over) paused = !paused; }
        else if ((p & BT(B_A)) && !over) try_select();
        if (p & BT(B_B)) {
            if (hint_from >= 0) hint_from = hint_to = -1;
            else if (sel >= 0) clear_targets();
        }
        if (p & BT(B_X)) { full = !full; set_geometry(); }
        if (p & BT(B_L)) do_hint();
        if (p & BT(B_Y)) {
            if (pz_mode) puzzle_load();
            else if (!cvc && !log_full && side_to_move() == player && undo_move_pair()) {
                if (nlog >= 2) nlog -= 2; else nlog = 0;
                clear_targets(); hint_from = hint_to = -1;
                take_snap(); check_over();
                last_tick = plat_ms();
                ai_turn();
            }
        }
        if (cvc && !over && !paused && !start_pend && !esc_hit) { ai_turn(); plat_sleep(150); }
    }
}

/* ------------------------------------------------------------------ game analysis */
#define EVCLAMP 1000
static int clampcp(int v) { return v > EVCLAMP ? EVCLAMP : v < -EVCLAMP ? -EVCLAMP : v; }

static void analyze_progress(int done, int total)
{
    int w = 400, x = 120;
    draw_bg();
    draw_text_c(320, 170, TX(T_ANALYZING), 3, 0xF2D43A);
    fill_rect(x, 240, w, 24, 0x1A2028);
    frame_rect(x, 240, w, 24, 2, 0x6C7A88);
    fill_rect(x + 3, 243, (w - 6) * done / total, 18, 0x40D060);
    app_flip();
}

/* score every position of the game once (level-3 search); results are cached in an_ev / an_best */
static void analyze(void)
{
    int i, need = 0, done = 0;
    for (i = 0; i <= nlog; i++) if (!an_ok[i]) need++;
    if (!need) return;
    mc_set_clock(0, 0);
    rebuild(0);
    mc_always_search = 1;
    for (i = 0; i <= nlog; i++) {
        if (!an_ok[i]) {
            int st = game_status();
            if (st == MC_ST_MATE) { an_ev[i] = -EVCLAMP; an_best[i] = 0xFFFF; }
            else if (st >= MC_ST_STALEMATE) { an_ev[i] = 0; an_best[i] = 0xFFFF; }
            else {
                MC_Move m;
                mc_set_level(3);
                m = get_ai_move();
                an_ev[i] = (int16_t)clampcp(mc_last_score);
                an_best[i] = (uint16_t)(m.from | (m.to << 6));
            }
            an_ok[i] = 1;
            done++;
            if ((done & 3) == 0 || done == need) { analyze_progress(done, need); (void)input_poll(); }
        }
        if (i < nlog) make_move(mvlog[i] & 63, (mvlog[i] >> 6) & 63, mvlog[i] >> 12);
    }
    mc_always_search = 0;
    restore_game();
}

/* centipawn loss of move i (0 = best) */
static int an_loss(int i)
{
    int l;
    if ((mvlog[i] & 0xFFF) == an_best[i]) return 0;
    l = an_ev[i] + an_ev[i + 1];
    return l < 12 ? 0 : l;
}
static int qcls(int loss) { return loss <= 20 ? 0 : loss <= 50 ? 1 : loss <= 110 ? 2 : loss <= 260 ? 3 : 4; }
static int strength(int loss) { return 10000 / (100 + loss); }
static const uint32_t qcol[5] = { 0x40D060, 0xA0D860, 0xF2D43A, 0xF29030, 0xE04040 };
static int white_view(int j) { return (j & 1) ? -an_ev[j] : an_ev[j]; }

static void fmt_cp(char *b, int v, int sign)
{
    int a = v < 0 ? -v : v, k = 0, w = a / 100;
    if (sign) b[k++] = v < 0 ? '-' : '+';
    if (w >= 10) b[k++] = (char)('0' + w / 10);
    b[k++] = (char)('0' + w % 10);
    b[k++] = '.';
    b[k++] = (char)('0' + (a / 10) % 10);
    b[k] = 0;
}

static void fmt_move(char *b, int m)
{
    int k = 0, from = m & 63, to = (m >> 6) & 63, pr = (m >> 12) & 7;
    b[k++] = (char)('A' + (from & 7)); b[k++] = (char)('1' + (from >> 3)); b[k++] = '-';
    b[k++] = (char)('A' + (to & 7)); b[k++] = (char)('1' + (to >> 3));
    if (pr) b[k++] = pr == MC_QUEEN ? 'Q' : pr == MC_ROOK ? 'R' : pr == MC_BISHOP ? 'B' : 'N';
    b[k] = 0;
}

/* accuracy 0..100 and counts of inaccuracies / mistakes / blunders for one side */
static void side_stats(int side, int *acc, int cnt[5])
{
    int i, n = 0, sum = 0;
    cnt[0] = cnt[1] = cnt[2] = cnt[3] = cnt[4] = 0;
    for (i = side; i < nlog; i += 2) { int l = an_loss(i); sum += l > 600 ? 600 : l; cnt[qcls(l)]++; n++; }
    *acc = n ? 10000 / (100 + sum / n) : 100;
}

static void draw_analysis(int sel)
{
    int gx = 20, gw = 600, n = nlog, i, x, side;
    int pairs = (n + 1) / 2, M = pairs * 2;
    char b[48];
    draw_bg();
    draw_text_c(320, 6, TX(T_TITLEAN), 3, 0xF2D43A);
    if (n == 0) { draw_text_c(320, 220, TX(T_NOMOVES), 3, 0xFFFFFF); app_flip(); return; }
    /* evaluation curve, white's point of view */
    draw_text(gx, 36, TX(T_EVAL), 2, 0xB8C0CC);
    fill_rect(gx, 56, gw, 106, 0x1A2028);
    frame_rect(gx - 1, 55, gw + 2, 108, 1, 0x4A5666);
    for (x = 0; x < gw; x++) {
        int pos = x * M * 16 / gw, j = pos >> 4, f = pos & 15, v, h;
        if (j >= n) break;
        v = (white_view(j) * (16 - f) + white_view(j + 1) * f) / 16;
        h = v * 50 / 600;
        if (h > 50) h = 50;
        if (h < -50) h = -50;
        if (h >= 0) fill_rect(gx + x, 109 - h, 1, h + 1, 0xDDE6EE);
        else fill_rect(gx + x, 109, 1, -h, 0x9A6A3A);
    }
    fill_rect(gx, 109, gw, 1, 0x6C7A88);
    x = gx + (sel + 1) * gw / M;
    fill_rect(x, 56, 1, 106, 0xF2D43A);
    /* quality strips */
    for (side = 0; side < 2; side++) {
        int ys = side ? 290 : 212, acc, cnt[5];
        side_stats(side, &acc, cnt);
        draw_text(gx, ys - 20, side ? TX(T_BLACK_S) : TX(T_WHITE_S), 2, 0xFFFFFF);
        fill_rect(gx, ys, gw, 54, 0x1A2028);
        frame_rect(gx - 1, ys - 1, gw + 2, 56, 1, 0x4A5666);
        for (i = side; i < n; i += 2) {
            int l = an_loss(i), k = i / 2, x0 = gx + k * gw / pairs, x1 = gx + (k + 1) * gw / pairs, bw = x1 - x0, w, h;
            w = bw - (bw > 4 ? 1 : 0);
            if (w > 16) w = 16;
            h = strength(l) * 52 / 100;
            if (h < 2) h = 2;
            x0 += (bw - w) / 2;
            fill_rect(x0, ys + 53 - h, w, h, qcol[qcls(l)]);
            if (i == sel) frame_rect(x0 - 1, ys, w + 2, 54, 1, 0xFFFFFF);
        }
    }
    /* selected move */
    {
        int l = an_loss(sel), c = qcls(l);
        char t[24];
        draw_text(20, 350, (sel & 1) ? TX(T_MOVEB) : TX(T_MOVEW), 2, 0xB8C0CC);
        num_str(t, (uint32_t)(sel / 2 + 1), 3);
        { int k = 0; while (t[k] == '0' && k < 2) k++; b[0] = 0; { int q = 0; while (t[k]) b[q++] = t[k++]; b[q++] = '.'; b[q++] = ' '; b[q] = 0; fmt_move(b + q, mvlog[sel]); } }
        draw_text(150, 350, b, 2, 0xF2D43A);
        draw_text(20, 370, TX(T_Q0 + c), 2, qcol[c]);
        fmt_cp(t, l, 0);
        draw_text(170, 370, TX(T_LOSS), 2, 0xB8C0CC);
        draw_text(170 + text_w(TX(T_LOSS), 2) + 8, 370, t, 2, 0xFFFFFF);
        if (c > 0 && an_best[sel] != 0xFFFF) {
            fmt_move(t, an_best[sel]);
            draw_text(20, 390, TX(T_BESTMV), 2, 0xB8C0CC);
            draw_text(20 + text_w(TX(T_BESTMV), 2) + 8, 390, t, 2, 0x40D060);
        }
        fmt_cp(t, white_view(sel + 1), 1);
        draw_text(20, 410, TX(T_EVALS), 2, 0xB8C0CC);
        draw_text(20 + text_w(TX(T_EVALS), 2) + 8, 410, t, 2, 0xFFFFFF);
    }
    draw_text(20, 458, TX(T_AHINT), 2, 0xB8C0CC);
    /* accuracy summary */
    for (side = 0; side < 2; side++) {
        int y = side ? 410 : 350, acc, cnt[5], k;
        char t[8];
        side_stats(side, &acc, cnt);
        draw_text(340, y, side ? TX(T_BLACK_S) : TX(T_WHITE_S), 2, 0xFFFFFF);
        draw_text(340, y + 18, TX(T_ACC), 2, 0xB8C0CC);
        num_str(t, (uint32_t)acc, 3);
        draw_text(340 + text_w(TX(T_ACC), 2) + 10, y + 18, t[0] == '0' ? t + 1 : t, 2, 0xF2D43A);
        for (k = 2; k < 5; k++) {
            int bx = 340 + (k - 2) * 90;
            fill_rect(bx, y + 40, 14, 14, qcol[k]);
            num_str(t, (uint32_t)cnt[k], 2);
            draw_text(bx + 20, y + 38, t[0] == '0' ? t + 1 : t, 2, 0xFFFFFF);
        }
    }
    app_flip();
}

static void analysis_screen(void)
{
    int sel;
    analyze();
    sel = nlog - 1;
    for (;;) {
        uint32_t p;
        if (nlog == 0) sel = 0;
        draw_analysis(sel);
        plat_sleep(20);
        p = input_poll();
        if (esc_hit) return;
        if (p & (BT(B_B) | BT(B_START) | BT(B_A))) return;
        if (nlog == 0) continue;
        if (p & BT(B_LEFT)) sel--;
        if (p & BT(B_RIGHT)) sel++;
        if (p & BT(B_UP)) sel -= 10;
        if (p & BT(B_DOWN)) sel += 10;
        if (sel < 0) sel = 0;
        if (sel > nlog - 1) sel = nlog - 1;
    }
}

/* ------------------------------------------------------------------ teaching mode */
static int les_i, les_p, demo_i, demo_n;
static const Page *pg;

static int sqparse(const char *s) { return (s[0] - 'a') + 8 * (s[1] - '1'); }
static const char *demo_at(const char *d, int k)
{
    for (;;) {
        while (*d == ' ') d++;
        if (!*d) return d;
        if (k-- == 0) return d;
        d += 4;
        if (*d == 'q') d++;
    }
}
static int demo_count(const char *d)
{
    int n = 0;
    for (;;) {
        while (*d == ' ') d++;
        if (!*d) return n;
        d += 4;
        if (*d == 'q') d++;
        n++;
    }
}

static void page_load(void)
{
    const char *h;
    int i;
    pg = &lessons[les_i].p[les_p];
    mc_set_fen(pg->fen);
    demo_i = 0; demo_n = demo_count(pg->demo);
    for (i = 0; i < 64; i++) hlmask[i] = 0;
    for (h = pg->hl; *h; ) {
        while (*h == ' ') h++;
        if (!*h) break;
        hlmask[sqparse(h)] = 1;
        h += 2;
    }
    clear_targets();
    if (pg->show[0]) { sel = sqparse(pg->show); set_targets(sel); sel = -1; }
    take_snap();
}

static void lesson_render(void)
{
    char b[24];
    int lines, y, st = status_cache;
    draw_bg();
    draw_text_c(320, 6, TX(T_L0 + les_i), 3, 0xF2D43A);
    draw_board();
    num_str(b, (uint32_t)les_p + 1, 2); b[2] = '/'; num_str(b + 3, (uint32_t)lessons[les_i].n, 2);
    draw_text(26, 32, b, 2, 0xB8C0CC);
    lines = draw_wrap(364, 58, 268, pg->title[cfg.lang], 2, 0xF2D43A);
    y = 58 + lines * 18 + 12;
    draw_wrap(364, y, 268, pg->text[cfg.lang], 2, 0xFFFFFF);
    if (demo_n) {
        num_str(b, (uint32_t)demo_i, 2); b[2] = '/'; num_str(b + 3, (uint32_t)demo_n, 2);
        draw_text(26, 418, TX(T_DEMO), 2, 0xB8C0CC);
        draw_text(26 + text_w(TX(T_DEMO), 2) + 10, 418, b, 2, 0xFFFFFF);
        if (demo_i == demo_n && st == MC_ST_MATE) draw_text(250, 418, TX(T_MATE), 2, 0xF2D43A);
    }
    draw_text(8, 456, TX(T_LHINT), 2, 0xB8C0CC);
    app_flip();
}

static void demo_step(void)
{
    const char *d = demo_at(pg->demo, demo_i);
    int from = sqparse(d), to = sqparse(d + 2), pr = d[4] == 'q' ? MC_QUEEN : 0, pc = get_piece(from);
    int cap = get_piece(to) != 0 || ((pc & 7) == MC_PAWN && (from & 7) != (to & 7));
    if (make_move(from, to, pr) != MC_OK) return;
    demo_i++;
    clear_targets();
    take_snap();
    animate(from, to, pc, cap);
}

static void lesson_view(int li)
{
    les_i = li; les_p = 0;
    page_load();
    for (;;) {
        uint32_t p;
        lesson_render();
        plat_sleep(20);
        p = input_poll();
        if (esc_hit) return;
        if (p & (BT(B_B) | BT(B_START))) return;
        if ((p & BT(B_LEFT)) && les_p > 0) { les_p--; page_load(); }
        if ((p & BT(B_RIGHT)) && les_p < lessons[les_i].n - 1) { les_p++; page_load(); }
        if (p & BT(B_Y)) page_load();
        if (p & BT(B_A)) {
            if (demo_n == 0) { if (les_p < lessons[les_i].n - 1) { les_p++; page_load(); } }
            else if (demo_i >= demo_n) page_load();
            else demo_step();
        }
    }
}

static void lesson_menu(void)
{
    int item = 0, sp = player, sf = full, i;
    full = 0; player = MC_WHITE; bs = 40; ox = 26; oy = 58;
    no_cursor = 1; hint_from = hint_to = -1; thinking = 0; promo_sel = -1; anim_to = -1; over = 0;
    render_fn = lesson_render;
    for (;;) {
        uint32_t p;
        draw_bg();
        draw_text_c(320, 14, TX(T_LESSONS), 4, 0xF2D43A);
        for (i = 0; i < 6; i++) {
            int y = 90 + i * 52;
            char b[8];
            if (i == item) fill_rect_a(40, y - 8, 560, 44, 0xFFFFFF, 28);
            draw_text(60, y, TX(T_L0 + i), 3, i == item ? 0xF2D43A : 0xFFFFFF);
            num_str(b, (uint32_t)lessons[i].n, 2);
            draw_text(540, y, b[0] == '0' ? b + 1 : b, 3, 0xB8C0CC);
        }
        draw_text_c(320, 440, TX(T_H1), 2, 0xB8C0CC);
        app_flip();
        plat_sleep(20);
        p = input_poll();
        if (esc_hit) break;
        if (p & (BT(B_B) | BT(B_START))) break;
        if (p & BT(B_UP)) item = (item + 5) % 6;
        if (p & BT(B_DOWN)) item = (item + 1) % 6;
        if (p & BT(B_A)) { lesson_view(item); if (esc_hit) break; }
    }
    player = sp; full = sf;
    restore_game();
}

/* ------------------------------------------------------------------ key setup */
static void learn_screen(int i, int total_done)
{
    char b[16];
    (void)total_done;
    draw_bg();
    draw_text_c(320, 40, TX(T_KEYS), 3, 0xF2D43A);
    draw_text_c(320, 160, TX(T_PRESS), 3, 0xFFFFFF);
    draw_text_c(320, 220, TX(T_K0 + i), 5, 0xF2D43A);
    num_str(b, (uint32_t)i + 1, 2); b[2] = '/'; num_str(b + 3, B_COUNT, 2);
    draw_text_c(320, 330, b, 3, 0xB8C0CC);
    app_flip();
}

static void learn_keys(void)
{
    int i, j;
    for (i = 0; i < B_COUNT; i++) {
        int code, down, ok = 0;
        learn_screen(i, i);
        while (!ok) {
            if (!plat_key_event(&code, &down)) { plat_sleep(10); continue; }
            if (!down) continue;
            ok = 1;
            for (j = 0; j < i; j++) if (cfg.keymap[j] == code) ok = 0;
            if (ok) cfg.keymap[i] = code;
        }
        { /* wait for the release of that key (max 1.5 s) */
            uint32_t t0 = plat_ms();
            while (plat_ms() - t0 < 1500) {
                if (plat_key_event(&code, &down)) { if (code == cfg.keymap[i] && !down) break; }
                else plat_sleep(10);
            }
        }
    }
    cfg.keys_ok = 1;
    cfg_save();
    held = 0;
}

/* first run: check that the default key layout works */
static void first_run_check(void)
{
    uint32_t t0 = plat_ms();
    int code, down;
    draw_bg();
    draw_text_c(320, 60, TX(T_TITLE), 5, 0xF2D43A);
    draw_text_c(320, 200, TX(T_KEYTEST), 3, 0xFFFFFF);
    draw_text_c(320, 250, TX(T_KEYTEST2), 2, 0xB8C0CC);
    app_flip();
    for (;;) {
        if (plat_key_event(&code, &down)) {
            if (!down) continue;
            if (code == cfg.keymap[B_A]) { cfg.keys_ok = 1; cfg_save(); return; }
            break;
        }
        if (plat_ms() - t0 > 12000) break;
        plat_sleep(10);
    }
    {   /* flush and start the learning screens */
        uint32_t t1 = plat_ms();
        while (plat_ms() - t1 < 400) { if (!plat_key_event(&code, &down)) plat_sleep(10); }
    }
    learn_keys();
}

/* ------------------------------------------------------------------ menu */
enum { M_RESUME, M_NEW, M_LEVEL, M_SIDE, M_MODE, M_PNUM, M_SAVELOAD, M_ANALYSIS, M_LEARN, M_PIECES, M_SETTINGS, M_EXIT,
       M_BOARD, M_LANG, M_KEYS, M_SOUND, M_TESTSET, M_BACK, M_SLOT, M_SAVE, M_LOAD, M_TW, M_TB, M_TSTART };
static int menu_page;      /* 0 = main, 1 = settings, 2 = save/load, 3 = test mode */
static int ret_item;       /* main-menu item to return to from a sub page */
static char menu_msg[24];
static uint32_t menu_msg_t;

static void set_msg(const char *m)
{
    int i = 0;
    while (m[i] && i < 23) { menu_msg[i] = m[i]; i++; }
    menu_msg[i] = 0;
    menu_msg_t = plat_ms();
}

static int menu_items(int *ids)
{
    int n = 0;
    if (menu_page == 1) {
        ids[n++] = M_BOARD; ids[n++] = M_LANG; ids[n++] = M_KEYS; ids[n++] = M_SOUND; ids[n++] = M_TESTSET; ids[n++] = M_BACK;
        return n;
    }
    if (menu_page == 2) { ids[n++] = M_SLOT; ids[n++] = M_SAVE; ids[n++] = M_LOAD; ids[n++] = M_BACK; return n; }
    if (menu_page == 3) { ids[n++] = M_TW; ids[n++] = M_TB; ids[n++] = M_TSTART; ids[n++] = M_BACK; return n; }
    if (game_active) ids[n++] = M_RESUME;
    ids[n++] = M_NEW; ids[n++] = M_LEVEL; ids[n++] = M_SIDE; ids[n++] = M_MODE;
    if (cfg.pz_mode) ids[n++] = M_PNUM;
    ids[n++] = M_SAVELOAD;
    if (game_active && !pz_mode && nlog > 0 && !log_full) ids[n++] = M_ANALYSIS;
    ids[n++] = M_LEARN; ids[n++] = M_PIECES; ids[n++] = M_SETTINGS; ids[n++] = M_EXIT;
    return n;
}

static void draw_menu(int item)
{
    int ids[16], n = menu_items(ids), i, y = menu_page ? 70 : 52, pitch = menu_page ? 34 : 28;
    static const uint8_t smp[6] = { MC_KING, MC_QUEEN, MC_ROOK, MC_BISHOP, MC_KNIGHT, MC_PAWN };
    draw_bg();
    draw_text_c(320, 10, menu_page == 1 ? TX(T_SETTINGS) : menu_page == 2 ? TX(T_SAVELOAD) : menu_page == 3 ? TX(T_TEST) : TX(T_TITLE), 4, 0xF2D43A);
    for (i = 0; i < n; i++, y += pitch) {
        uint32_t col = i == item ? 0xF2D43A : 0xFFFFFF;
        const char *lab = "", *val = 0;
        char b[24];
        switch (ids[i]) {
        case M_RESUME: lab = TX(T_RESUME); break;
        case M_NEW: lab = TX(T_STARTG); break;
        case M_LEVEL: lab = TX(T_LEVEL); b[0] = (char)('0' + cfg.level); b[1] = 0; val = b; break;
        case M_SIDE: lab = TX(T_SIDE); val = cfg.player == MC_WHITE ? TX(T_WHITE_M) : TX(T_BLACK_M); break;
        case M_MODE: lab = TX(T_MODE); val = cfg.pz_mode ? TX(T_MODE1) : TX(T_MODE0); break;
        case M_PNUM: lab = TX(T_PNUM); num_str(b, (uint32_t)cfg.pz_idx + 1, 2); val = b; break;
        case M_SAVELOAD: lab = TX(T_SAVELOAD); break;
        case M_ANALYSIS: lab = TX(T_ANALYSIS); break;
        case M_LEARN: lab = TX(T_LEARN); break;
        case M_PIECES: lab = TX(T_PIECES); val = cfg.pstyle == 0 ? TX(T_ST0) : cfg.pstyle == 1 ? TX(T_ST1) : cfg.pstyle == 2 ? TX(T_ST2) : TX(T_ST3); break;
        case M_BOARD: lab = TX(T_BOARD); val = cfg.theme == 0 ? TX(T_TH0) : cfg.theme == 1 ? TX(T_TH1) : TX(T_TH2); break;
        case M_LANG: lab = TX(T_LANG); val = TX(T_LANGNAME); break;
        case M_KEYS: lab = TX(T_KEYS); break;
        case M_EXIT: lab = TX(T_EXIT); break;
        case M_SETTINGS: lab = TX(T_SETTINGS); break;
        case M_SOUND: lab = TX(T_SOUND); val = cfg.sound ? TX(T_ON) : TX(T_OFF); break;
        case M_TESTSET: lab = TX(T_TEST); break;
        case M_BACK: lab = TX(T_BACK); break;
        case M_SLOT:
            lab = TX(T_SLOT);
            b[0] = (char)('1' + cfg.slot); b[1] = ':'; b[2] = ' ';
            if (slot_info[cfg.slot] < 0) { const char *e = TX(T_EMPTY); int k = 0; while (e[k] && k < 18) { b[3 + k] = e[k]; k++; } b[3 + k] = 0; }
            else { int v = slot_info[cfg.slot], k = 3; if (v >= 100) b[k++] = (char)('0' + v / 100); if (v >= 10) b[k++] = (char)('0' + (v / 10) % 10); b[k++] = (char)('0' + v % 10); b[k] = 0; }
            val = b;
            break;
        case M_SAVE: lab = TX(T_SAVE); break;
        case M_LOAD: lab = TX(T_LOAD); break;
        case M_TW: lab = TX(T_TWHITE); b[0] = (char)('0' + cfg.tw); b[1] = 0; val = b; break;
        case M_TB: lab = TX(T_TBLACK); b[0] = (char)('0' + cfg.tb); b[1] = 0; val = b; break;
        case M_TSTART: lab = TX(T_TSTART); break;
        }
        if (i == item) fill_rect_a(40, y - 4, 560, 26, 0xFFFFFF, 28);
        draw_text(60, y, lab, 3, col);
        if (val) {
            draw_text(330, y, "<", 3, col);
            draw_text(360, y, val, 3, col);
            draw_text(360 + text_w(val, 3) + 6, y, ">", 3, col);
        }
    }
    if (menu_msg[0] && plat_ms() - menu_msg_t < 2200) draw_text_c(320, 330, menu_msg, 3, 0x70F090);
    /* sample pieces */
    {
        int x0 = (640 - 6 * 56) / 2;
        for (i = 0; i < 6; i++) {
            fill_rect(x0 + i * 56, 418, 56, 56, ((i & 1) ? theme_dark : theme_light)[cfg.theme]);
            draw_sprite(cfg.pstyle, i & 1, smp[i] - 1, x0 + i * 56, 418, 56);
        }
        frame_rect(x0 - 2, 416, 6 * 56 + 4, 60, 2, 0x6C7A88);
    }
    app_flip();
}

static void open_page(int pg_id, int *item)
{
    if (menu_page == 0) ret_item = *item;
    menu_page = pg_id; *item = 0;
    if (pg_id == 2) slots_refresh();
}

/* returns 1 = game started/resumed, 0 = exit */
static int menu(void)
{
    int ids[16], n, item = 0;
    slots_refresh();
    for (;;) {
        uint32_t p;
        int ch, id;
        n = menu_items(ids);
        if (item >= n) item = n - 1;
        draw_menu(item);
        plat_sleep(20);
        p = input_poll();
        if (esc_hit) { esc_hit = 0; return 0; }
        if (!p) continue;
        id = ids[item];
        ch = 0;
        if (p & BT(B_UP)) item = (item + n - 1) % n;
        if (p & BT(B_DOWN)) item = (item + 1) % n;
        if (p & (BT(B_LEFT) | BT(B_RIGHT))) {
            int d = (p & BT(B_RIGHT)) ? 1 : -1;
            if (id == M_LEVEL) { cfg.level += d; if (cfg.level < 1) cfg.level = 6; if (cfg.level > 6) cfg.level = 1; ch = 1; }
            else if (id == M_SIDE) { cfg.player ^= 1; ch = 1; }
            else if (id == M_MODE) { cfg.pz_mode ^= 1; ch = 1; }
            else if (id == M_PNUM) { cfg.pz_idx = (cfg.pz_idx + d + N_PUZZLES) % N_PUZZLES; ch = 1; }
            else if (id == M_PIECES) { cfg.pstyle = (cfg.pstyle + d + 4) % 4; ch = 1; }
            else if (id == M_BOARD) { cfg.theme = (cfg.theme + d + 3) % 3; ch = 1; }
            else if (id == M_LANG) { cfg.lang ^= 1; ch = 1; }
            else if (id == M_SOUND) { cfg.sound ^= 1; if (!cfg.sound) snd_stop(); else snd_knock(0); ch = 1; }
            else if (id == M_SLOT) { cfg.slot = (cfg.slot + d + 3) % 3; ch = 1; }
            else if (id == M_TW) { cfg.tw += d; if (cfg.tw < 1) cfg.tw = 6; if (cfg.tw > 6) cfg.tw = 1; ch = 1; }
            else if (id == M_TB) { cfg.tb += d; if (cfg.tb < 1) cfg.tb = 6; if (cfg.tb > 6) cfg.tb = 1; ch = 1; }
            else if (id == M_SETTINGS && d > 0) { open_page(1, &item); continue; }
            else if (id == M_SAVELOAD && d > 0) { open_page(2, &item); continue; }
            if (ch) cfg_save();
        }
        if (menu_page && (p & (BT(B_B) | BT(B_START)))) { menu_page = menu_page == 3 ? 1 : 0; item = menu_page ? 4 : ret_item; continue; }
        if (p & (BT(B_A) | BT(B_START))) {
            if (menu_page == 0 && ((p & BT(B_START)) || id == M_RESUME)) {
                if (game_active) { pstyle = cfg.pstyle; theme = cfg.theme; return 1; }
                want_cvc = 0; game_active = 0; new_game(); return 1;
            }
            if (id == M_NEW) { want_cvc = 0; game_active = 0; new_game(); return 1; }
            if (id == M_KEYS) { learn_keys(); }
            if (id == M_SETTINGS) { open_page(1, &item); continue; }
            if (id == M_SAVELOAD) { open_page(2, &item); continue; }
            if (id == M_TESTSET) { menu_page = 3; item = 0; continue; }
            if (id == M_TSTART) { want_cvc = 1; game_active = 0; new_game(); menu_page = 0; return 1; }
            if (id == M_BACK) { menu_page = menu_page == 3 ? 1 : 0; item = menu_page ? 4 : ret_item; continue; }
            if (id == M_SOUND) { cfg.sound ^= 1; if (!cfg.sound) snd_stop(); else snd_knock(0); cfg_save(); }
            if (id == M_SAVE) {
                int r = save_game(cfg.slot);
                set_msg(r > 0 ? TX(T_SAVED) : r == 0 ? TX(T_SAVEFAIL) : TX(T_NOSAVE));
            }
            if (id == M_LOAD) {
                if (load_game(cfg.slot)) { menu_page = 0; set_msg(TX(T_LOADED)); if (!cvc) ai_turn(); return 1; }
                set_msg(TX(T_NOFILE));
            }
            if (id == M_ANALYSIS) { analysis_screen(); if (esc_hit) { esc_hit = 0; return 0; } }
            if (id == M_LEARN) { lesson_menu(); if (esc_hit) { esc_hit = 0; return 0; } }
            if (id == M_EXIT) return 0;
        }
    }
}

int app_main(void)
{
    int rc = plat_init();
    snd_ready = plat_audio_open();
    cfg_load();
    if (!(rc & 1)) return 1;
    if (!(rc & 2)) {
        draw_bg();
        draw_text_c(320, 220, TX(T_NOINPUT), 3, 0xFF8080);
        app_flip();
        plat_sleep(4000);
        return 2;
    }
    if (!cfg.keys_ok) first_run_check();
    cfg_save();
    level = cfg.level; player = cfg.player; pstyle = cfg.pstyle; theme = cfg.theme;
    game_active = 0;
    for (;;) {
        if (!menu()) break;
        game_loop();
        if (exit_req) break;
    }
    return 0;
}
