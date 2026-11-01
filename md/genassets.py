#!/usr/bin/env python3
"""
genassets.py - generates md/assets.h (font + chess piece tiles) for the Mega Drive build.
  - pieces: 6 silhouettes, 24x24 px = 3x3 tiles, pixel values 1 = fill, 2 = outline, 3 = detail
  - font:   5x7 glyphs in 8x8 cells (uppercase Latin, digits, punctuation, uppercase Cyrillic)
Run:  python3 md/genassets.py [--preview preview.png]
"""
import sys
import os
from PIL import Image, ImageDraw

# --------------------------------------------------------------------------- pieces
def new():
    im = Image.new('L', (24, 24), 0)
    return im, ImageDraw.Draw(im)

def finish(im, dets=()):
    """mask -> pixel indexes: 1 fill, 2 outline (1px ring around the fill), 3 detail"""
    w = im.load()
    mask = [[1 if w[x, y] else 0 for x in range(24)] for y in range(24)]
    out = [[0] * 24 for _ in range(24)]
    for y in range(24):
        for x in range(24):
            if mask[y][x]:
                out[y][x] = 1
    for y in range(24):
        for x in range(24):
            if not mask[y][x]:
                for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1), (1, 1), (-1, -1), (1, -1), (-1, 1)):
                    xx, yy = x + dx, y + dy
                    if 0 <= xx < 24 and 0 <= yy < 24 and mask[yy][xx]:
                        out[y][x] = 2
                        break
    for (x, y) in dets:
        if 0 <= x < 24 and 0 <= y < 24 and out[y][x] == 1:
            out[y][x] = 3
    return out

def base(d):
    d.rectangle([5, 19, 18, 21], fill=255)
    d.rectangle([7, 17, 16, 18], fill=255)

def pawn():
    im, d = new()
    d.ellipse([8, 4, 15, 11], fill=255)
    d.rectangle([10, 11, 13, 13], fill=255)
    d.polygon([(9, 13), (14, 13), (17, 18), (6, 18)], fill=255)
    base(d)
    return finish(im, [(10, 6), (10, 7), (9, 16), (8, 17)])

def rook():
    im, d = new()
    d.rectangle([6, 2, 17, 7], fill=255)
    d.rectangle([9, 2, 10, 4], fill=0)
    d.rectangle([13, 2, 14, 4], fill=0)
    d.rectangle([8, 8, 15, 16], fill=255)
    d.polygon([(8, 16), (15, 16), (17, 18), (6, 18)], fill=255)
    base(d)
    return finish(im, [(7, 5), (7, 6), (9, 10), (9, 11), (9, 12), (9, 13), (9, 14)])

def knight():
    im, d = new()
    d.polygon([(5, 21), (5, 18), (7, 14), (10, 11), (9, 9), (6, 10), (4, 9), (6, 5),
               (9, 2), (11, 1), (12, 3), (15, 4), (18, 8), (19, 13), (19, 18), (18, 21)], fill=255)
    base(d)
    return finish(im, [(10, 4), (11, 5), (15, 10), (16, 12), (15, 15), (11, 12), (12, 12), (7, 8), (7, 7)])

def bishop():
    im, d = new()
    d.ellipse([10, 1, 13, 4], fill=255)
    d.ellipse([8, 4, 15, 13], fill=255)
    d.rectangle([9, 12, 14, 14], fill=255)
    d.polygon([(9, 14), (14, 14), (17, 18), (6, 18)], fill=255)
    d.rectangle([7, 14, 16, 15], fill=255)
    base(d)
    # slit across the mitre = carved outline, detail pixels left
    d2 = ImageDraw.Draw(im)
    for i in range(4):
        d2.point((13 - i, 5 + i), fill=0)
    return finish(im, [(10, 7), (10, 8), (10, 9), (9, 16), (8, 17)])

def queen():
    im, d = new()
    d.polygon([(4, 6), (8, 12), (9, 5), (12, 11), (15, 5), (16, 12), (20, 6), (17, 17), (7, 17)], fill=255)
    for (x, y) in ((4, 5), (9, 3), (12, 2), (15, 3), (20, 5)):
        d.ellipse([x - 1, y - 1, x + 1, y + 1], fill=255)
    d.rectangle([7, 16, 16, 18], fill=255)
    base(d)
    return finish(im, [(8, 15), (9, 14), (10, 13), (10, 7), (9, 6)])

def king():
    im, d = new()
    d.rectangle([11, 0, 12, 6], fill=255)
    d.rectangle([9, 2, 14, 3], fill=255)
    d.ellipse([6, 6, 17, 12], fill=255)
    d.polygon([(8, 11), (15, 11), (17, 18), (6, 18)], fill=255)
    base(d)
    return finish(im, [(8, 8), (9, 7), (9, 14), (8, 16), (8, 15), (11, 1), (11, 2)])

PIECES = [pawn, knight, bishop, rook, queen, king]    # order = MC_PAWN..MC_KING

# --------------------------------------------------------------------------- traditional (Staunton-style) pieces
def tbase(d, y0=17):
    d.rectangle([7, y0, 16, y0 + 1], fill=255)       # plinth
    d.rectangle([5, y0 + 2, 18, y0 + 4], fill=255)   # foot

def t_pawn():
    im, d = new()
    d.ellipse([8, 3, 15, 10], fill=255)              # head
    d.rectangle([7, 10, 16, 11], fill=255)           # collar
    d.polygon([(9, 12), (14, 12), (16, 17), (7, 17)], fill=255)
    tbase(d, 17)
    return finish(im, [(9, 5), (9, 6), (10, 4), (9, 14), (9, 15), (10, 13), (7, 18), (7, 19)])

def t_rook():
    im, d = new()
    d.rectangle([6, 1, 17, 6], fill=255)             # battlement block
    d.rectangle([9, 1, 10, 3], fill=0)               # two notches
    d.rectangle([13, 1, 14, 3], fill=0)
    d.rectangle([7, 7, 16, 8], fill=255)             # collar
    d.rectangle([8, 9, 15, 16], fill=255)            # shaft
    tbase(d, 16)
    return finish(im, [(7, 3), (7, 4), (7, 5), (9, 11), (9, 12), (9, 13), (9, 14), (8, 8), (7, 18), (7, 19)])

def t_knight():
    im, d = new()
    d.polygon([(4, 11), (3, 9), (5, 6), (7, 3), (8, 1), (10, 2), (11, 1), (13, 3), (16, 6), (18, 11),
               (19, 17), (7, 17), (8, 14), (10, 11), (7, 11), (5, 12)], fill=255)
    tbase(d, 17)
    return finish(im, [(8, 3), (8, 4), (6, 8), (6, 9), (9, 6), (12, 5), (13, 6), (14, 8), (15, 11), (16, 14), (4, 10), (7, 18), (7, 19)])

def t_bishop():
    im, d = new()
    d.ellipse([10, 0, 13, 3], fill=255)              # finial
    d.polygon([(11, 3), (12, 3), (16, 9), (15, 12), (8, 12), (7, 9)], fill=255)   # mitre
    d.rectangle([7, 12, 16, 13], fill=255)           # collar
    d.polygon([(9, 14), (14, 14), (16, 17), (7, 17)], fill=255)
    tbase(d, 17)
    for i in range(4):                               # diagonal slit
        d.point((13 - i, 5 + i), fill=0)
    return finish(im, [(9, 8), (9, 9), (9, 10), (8, 10), (10, 15), (9, 16), (7, 18), (7, 19)])

def t_queen():
    im, d = new()
    for (x, y) in ((3, 4), (7, 2), (11, 1), (16, 2), (20, 4)):    # crown balls
        d.ellipse([x - 1, y - 1, x + 1, y + 1], fill=255)
    d.polygon([(3, 5), (7, 3), (9, 9), (11, 2), (12, 2), (14, 9), (16, 3), (20, 5), (17, 12), (6, 12)], fill=255)
    d.rectangle([6, 12, 17, 13], fill=255)           # collar
    d.polygon([(8, 14), (15, 14), (17, 17), (6, 17)], fill=255)
    tbase(d, 17)
    return finish(im, [(7, 6), (8, 8), (8, 10), (10, 15), (9, 16), (7, 18), (7, 19)])

def t_king():
    im, d = new()
    d.rectangle([11, 0, 12, 5], fill=255)            # cross
    d.rectangle([9, 1, 14, 2], fill=255)
    d.polygon([(7, 7), (9, 5), (14, 5), (16, 7), (17, 12), (6, 12)], fill=255)    # crown
    d.rectangle([6, 12, 17, 13], fill=255)           # collar
    d.polygon([(8, 14), (15, 14), (17, 17), (6, 17)], fill=255)
    tbase(d, 17)
    return finish(im, [(8, 8), (8, 10), (7, 12), (10, 15), (9, 16), (11, 0), (11, 1), (7, 18), (7, 19)])

TPIECES = [t_pawn, t_knight, t_bishop, t_rook, t_queen, t_king]

# --------------------------------------------------------------------------- "simple" set: pixel-art pieces cut from md/simple_src.png
# The source picture has 6 beige pieces (top) and 6 navy pieces (bottom), order: pawn rook knight bishop queen king.
# Each piece is scaled down to fit a 24x24 cell, outlined, and quantised to 7 shades (+ outline) per colour.
# Pixel indexes 4..10 = shades dark->light, 11 = outline; palettes for lines 0 (beige) and 1 (navy) are emitted too.
import numpy as np
SRC = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'simple_src.png')
SRC_X = [(70, 213), (304, 461), (551, 713), (809, 958), (1046, 1196), (1293, 1451)]
SRC_X2 = [(74, 213), (306, 460), (552, 710), (813, 958), (1047, 1198), (1297, 1451)]
SRC_ROWS = [(40, 450), (520, 910)]
TARGET_H = [15, 18, 19, 21, 22, 23]        # pawn rook knight bishop queen king (image order)
XSTRETCH = 1.3
IMG2MINE = [0, 2, 3, 1, 4, 5]               # image order -> engine order pawn knight bishop rook queen king

def _cut(a, row):
    y0, y1 = SRC_ROWS[row]
    xs = SRC_X if row == 0 else SRC_X2
    out = []
    lum = a.sum(2) / 3.0
    for i, (x0, x1) in enumerate(xs):
        m = lum[y0:y1, x0 - 6:x1 + 6] > 24
        rows = np.where(m.any(1))[0]
        r0, r1 = rows.min(), rows.max() + 1
        cols = np.where(m.any(0))[0]
        c0, c1 = cols.min(), cols.max() + 1
        rgb = a[y0:y1, x0 - 6:x1 + 6][r0:r1, c0:c1].astype(float)
        mk = m[r0:r1, c0:c1].astype(float)
        h, w = mk.shape
        th = TARGET_H[i]
        tw = min(22, max(6, int(round(w * th / h * XSTRETCH))))
        pm = Image.fromarray((mk * 255).astype('uint8')).resize((tw, th), Image.BOX)
        pr = [Image.fromarray((rgb[:, :, k] * mk).astype('float32'), mode='F').resize((tw, th), Image.BOX) for k in range(3)]
        al = np.array(pm).astype(float) / 255.0
        col = np.stack([np.array(c) for c in pr], 2)
        with np.errstate(divide='ignore', invalid='ignore'):
            col = np.where(al[:, :, None] > 0, col / np.maximum(al[:, :, None], 1e-6) * 1.0, 0)
        # the F-mode resize averaged rgb*mask over the box, mask averaged separately: col/al*255/255 -> mean colour
        col = col / 1.0
        out.append((al > 0.5, col))
    return out

def load_simple():
    a = np.array(Image.open(SRC).convert('RGB')).astype(float)
    sets = []
    pals = []
    for row in (0, 1):
        pcs = _cut(a, row)
        # quantise all opaque colours of the row to 7 shades
        px = np.concatenate([c[m] for m, c in pcs])
        sw = Image.new('RGB', (len(px), 1))
        sw.putdata([tuple(int(v) for v in q) for q in px])
        qi = sw.quantize(colors=7, method=Image.MEDIANCUT, dither=Image.NONE)
        pal = np.array(qi.getpalette()[:21]).reshape(7, 3)
        # 3 bits per channel, like the VDP
        pal = (np.round(pal / 255.0 * 7).astype(int))
        order = sorted(range(7), key=lambda k: pal[k].sum())
        pal = pal[order]
        dark = np.maximum(pal[0] // 2 - 0, 0)
        pal_full = [tuple(int(x) for x in c) for c in pal] + [tuple(int(x) for x in dark)]
        pals.append(pal_full)
        pieces = []
        for m, c in pcs:
            h, w = m.shape
            canvas = [[0] * 24 for _ in range(24)]
            ox = (24 - w) // 2
            oy = 23 - h          # bottom row 22 used by piece, 23 = outline row below
            oy = 22 - h + 1
            for y in range(h):
                for x in range(w):
                    if m[y, x]:
                        d = [((c[y, x] / 255.0 * 7 - np.array(pal[k])) ** 2).sum() for k in range(7)]
                        canvas[oy + y][ox + x] = 4 + int(np.argmin(d))
            # 1 px outline (8 neighbours)
            for y in range(24):
                for x in range(24):
                    if canvas[y][x] == 0:
                        for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1), (1, 1), (-1, -1), (1, -1), (-1, 1)):
                            xx, yy = x + dx, y + dy
                            if 0 <= xx < 24 and 0 <= yy < 24 and 4 <= canvas[yy][xx] <= 10:
                                canvas[y][x] = 11
                                break
            pieces.append(canvas)
        sets.append(pieces)
    # engine order, white pieces from row 0 and (same shapes) row 1 are identical up to colour
    return [sets[0][i] for i in IMG2MINE], pals

SIMPLE_PIX, SIMPLE_PAL = None, None
SPIECES = None

# --------------------------------------------------------------------------- "traditional" set: pixel outlines cut from md/trad_src.png
# top row = light pieces (white fill, black inner line, white outer line), bottom row = dark pieces (white outline, dark fill).
# order in the picture: pawn rook knight bishop queen king.  Pixel index 1/2 = fill/line colours of the piece colour's
# palette line (see load_palettes in main.c); light and dark pieces get separate tile sets.
TSRC = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'trad_src.png')
TROWS = [(90, 450), (540, 885)]
TXS = [[(73, 217), (302, 466), (546, 710), (803, 958), (1047, 1206), (1296, 1454)],
       [(73, 216), (301, 463), (551, 710), (804, 959), (1046, 1203), (1295, 1451)]]
TTARGET_H = [16, 19, 20, 22, 23, 24]
TSTRETCH = 1.25

def _flood_bg(w):
    from collections import deque
    h, wd = w.shape
    bg = np.zeros_like(w, dtype=bool)
    dq = deque()
    for x in range(wd):
        for y in (0, h - 1):
            if not w[y, x] and not bg[y, x]:
                bg[y, x] = True; dq.append((y, x))
    for y in range(h):
        for x in (0, wd - 1):
            if not w[y, x] and not bg[y, x]:
                bg[y, x] = True; dq.append((y, x))
    while dq:
        y, x = dq.popleft()
        for dy, dx in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            yy, xx = y + dy, x + dx
            if 0 <= yy < h and 0 <= xx < wd and not w[yy, xx] and not bg[yy, xx]:
                bg[yy, xx] = True; dq.append((yy, xx))
    return bg

def load_trad(side_params=None):
    a = np.array(Image.open(TSRC).convert('L')).astype(int)
    res = []
    for row in (0, 1):
        y0, y1 = TROWS[row]
        pcs = []
        for i, (x0, x1) in enumerate(TXS[row]):
            band = a[y0:y1, x0 - 8:x1 + 8] > 128
            rows = np.where(band.any(1))[0]; cols = np.where(band.any(0))[0]
            r0, r1, c0, c1 = rows.min(), rows.max() + 1, cols.min(), cols.max() + 1
            wmask = band[max(r0 - 3, 0):r1 + 3, max(c0 - 3, 0):c1 + 3]
            wmask = np.pad(wmask, 1, constant_values=False)
            K = 3
            def dil(m, n):
                for _ in range(n):
                    q = m.copy()
                    q[1:, :] |= m[:-1, :]; q[:-1, :] |= m[1:, :]; q[:, 1:] |= m[:, :-1]; q[:, :-1] |= m[:, 1:]
                    q[1:, 1:] |= m[:-1, :-1]; q[:-1, :-1] |= m[1:, 1:]; q[1:, :-1] |= m[:-1, 1:]; q[:-1, 1:] |= m[1:, :-1]
                    m = q
                return m
            wmask = np.pad(wmask, K, constant_values=False)
            bgd = _flood_bg(dil(wmask, K))                 # background found through the closed silhouette
            inside = ~bgd
            inside = ~dil(~inside, K)                      # erode back
            light = wmask
            dark = inside & ~wmask
            light = light[K - 1:-(K - 1) or None, K - 1:-(K - 1) or None] if K > 1 else light
            dark = dark[K - 1:-(K - 1) or None, K - 1:-(K - 1) or None] if K > 1 else dark
            light = light[1:-1, 1:-1]; dark = dark[1:-1, 1:-1]
            h, w = light.shape
            th = TTARGET_H[i]
            tw = min(23, max(6, int(round((c1 - c0) * th / (r1 - r0) * TSTRETCH))))
            # resize on the tight box scale: use full crop scale factor
            sc = th / (r1 - r0)
            tw2 = max(6, int(round(w * sc * TSTRETCH))); th2 = max(6, int(round(h * sc)))
            fl = np.array(Image.fromarray((light * 255).astype('uint8')).resize((tw2, th2), Image.BOX)).astype(float) / 255
            fd = np.array(Image.fromarray((dark * 255).astype('uint8')).resize((tw2, th2), Image.BOX)).astype(float) / 255
            cover = fl + fd
            cls = np.zeros((th2, tw2), dtype=int)
            for y in range(th2):
                for x in range(tw2):
                    if cover[y, x] < 0.35:
                        continue
                    cls[y, x] = 2 if fd[y, x] / cover[y, x] > 0.42 else 1
            canvas = [[0] * 24 for _ in range(24)]
            # place: centre horizontally, bottom aligned (the lowest used row of the crop = row 23)
            used_rows = np.where((cls > 0).any(1))[0]
            used_cols = np.where((cls > 0).any(0))[0]
            cls = cls[used_rows.min():used_rows.max() + 1, used_cols.min():used_cols.max() + 1]
            hh, ww = cls.shape
            ox = (24 - ww) // 2
            oy = 24 - hh
            for y in range(hh):
                for x in range(ww):
                    if 0 <= oy + y < 24 and 0 <= ox + x < 24:
                        v = int(cls[y, x])
                        if v:
                            if row == 0:                 # light piece: light -> 1 (fill), dark -> 2 (line)
                                canvas[oy + y][ox + x] = v
                            else:                        # dark piece: dark -> 1 (fill), light -> 2 (outline)
                                canvas[oy + y][ox + x] = 3 - v
            pcs.append(canvas)
        res.append([pcs[i] for i in IMG2MINE])
    return res          # [side][piece in engine order]

def tiles_of(pix):
    """24x24 index array -> list of 9 tiles (row-major), each 8 u32 (4bpp, 8 pixels per u32)"""
    out = []
    for ty in range(3):
        for tx in range(3):
            rows = []
            for y in range(8):
                v = 0
                for x in range(8):
                    v = (v << 4) | pix[ty * 8 + y][tx * 8 + x]
                rows.append(v)
            out.append(rows)
    return out

# --------------------------------------------------------------------------- font
G = {}
def g(ch, *rows):
    assert len(rows) == 7 and all(len(r) == 5 for r in rows), ch
    G[ch] = rows

g(' ', '.....', '.....', '.....', '.....', '.....', '.....', '.....')
g('A', '.###.', '#...#', '#...#', '#####', '#...#', '#...#', '#...#')
g('B', '####.', '#...#', '#...#', '####.', '#...#', '#...#', '####.')
g('C', '.###.', '#...#', '#....', '#....', '#....', '#...#', '.###.')
g('D', '####.', '#...#', '#...#', '#...#', '#...#', '#...#', '####.')
g('E', '#####', '#....', '#....', '####.', '#....', '#....', '#####')
g('F', '#####', '#....', '#....', '####.', '#....', '#....', '#....')
g('G', '.###.', '#...#', '#....', '#.###', '#...#', '#...#', '.####')
g('H', '#...#', '#...#', '#...#', '#####', '#...#', '#...#', '#...#')
g('I', '.###.', '..#..', '..#..', '..#..', '..#..', '..#..', '.###.')
g('J', '..###', '...#.', '...#.', '...#.', '...#.', '#..#.', '.##..')
g('K', '#...#', '#..#.', '#.#..', '##...', '#.#..', '#..#.', '#...#')
g('L', '#....', '#....', '#....', '#....', '#....', '#....', '#####')
g('M', '#...#', '##.##', '#.#.#', '#.#.#', '#...#', '#...#', '#...#')
g('N', '#...#', '##..#', '#.#.#', '#..##', '#...#', '#...#', '#...#')
g('O', '.###.', '#...#', '#...#', '#...#', '#...#', '#...#', '.###.')
g('P', '####.', '#...#', '#...#', '####.', '#....', '#....', '#....')
g('Q', '.###.', '#...#', '#...#', '#...#', '#.#.#', '#..#.', '.##.#')
g('R', '####.', '#...#', '#...#', '####.', '#.#..', '#..#.', '#...#')
g('S', '.####', '#....', '#....', '.###.', '....#', '....#', '####.')
g('T', '#####', '..#..', '..#..', '..#..', '..#..', '..#..', '..#..')
g('U', '#...#', '#...#', '#...#', '#...#', '#...#', '#...#', '.###.')
g('V', '#...#', '#...#', '#...#', '#...#', '#...#', '.#.#.', '..#..')
g('W', '#...#', '#...#', '#...#', '#.#.#', '#.#.#', '##.##', '#...#')
g('X', '#...#', '#...#', '.#.#.', '..#..', '.#.#.', '#...#', '#...#')
g('Y', '#...#', '#...#', '.#.#.', '..#..', '..#..', '..#..', '..#..')
g('Z', '#####', '....#', '...#.', '..#..', '.#...', '#....', '#####')
g('0', '.###.', '#...#', '#..##', '#.#.#', '##..#', '#...#', '.###.')
g('1', '..#..', '.##..', '..#..', '..#..', '..#..', '..#..', '.###.')
g('2', '.###.', '#...#', '....#', '...#.', '..#..', '.#...', '#####')
g('3', '.###.', '#...#', '....#', '..##.', '....#', '#...#', '.###.')
g('4', '...#.', '..##.', '.#.#.', '#..#.', '#####', '...#.', '...#.')
g('5', '#####', '#....', '####.', '....#', '....#', '#...#', '.###.')
g('6', '.###.', '#....', '#....', '####.', '#...#', '#...#', '.###.')
g('7', '#####', '....#', '...#.', '..#..', '.#...', '.#...', '.#...')
g('8', '.###.', '#...#', '#...#', '.###.', '#...#', '#...#', '.###.')
g('9', '.###.', '#...#', '#...#', '.####', '....#', '....#', '.###.')
g('.', '.....', '.....', '.....', '.....', '.....', '.##..', '.##..')
g(':', '.....', '.##..', '.##..', '.....', '.##..', '.##..', '.....')
g('-', '.....', '.....', '.....', '#####', '.....', '.....', '.....')
g('/', '....#', '....#', '...#.', '..#..', '.#...', '#....', '#....')
g('!', '..#..', '..#..', '..#..', '..#..', '..#..', '.....', '..#..')
g('?', '.###.', '#...#', '....#', '...#.', '..#..', '.....', '..#..')
g("'", '..#..', '..#..', '.#...', '.....', '.....', '.....', '.....')
g('(', '...#.', '..#..', '.#...', '.#...', '.#...', '..#..', '...#.')
g(')', '.#...', '..#..', '...#.', '...#.', '...#.', '..#..', '.#...')
g(',', '.....', '.....', '.....', '.....', '.##..', '..#..', '.#...')
g('>', '#....', '.#...', '..#..', '...#.', '..#..', '.#...', '#....')
g('<', '....#', '...#.', '..#..', '.#...', '..#..', '...#.', '....#')
g('^', '..#..', '.#.#.', '#...#', '.....', '.....', '.....', '.....')
g('+', '.....', '..#..', '..#..', '#####', '..#..', '..#..', '.....')
g('=', '.....', '.....', '#####', '.....', '#####', '.....', '.....')
g('*', '.....', '#.#.#', '.###.', '#####', '.###.', '#.#.#', '.....')
g('#', '#####', '#####', '#####', '#####', '#####', '#####', '#####')   # solid block
# Cyrillic glyphs that differ from Latin ones
g('Б', '#####', '#....', '#....', '####.', '#...#', '#...#', '####.')
g('Г', '#####', '#....', '#....', '#....', '#....', '#....', '#....')
g('Д', '..##.', '.#.#.', '.#.#.', '.#.#.', '.#.#.', '#####', '#...#')
g('Ж', '#.#.#', '#.#.#', '.###.', '..#..', '.###.', '#.#.#', '#.#.#')
g('З', '.###.', '#...#', '....#', '..##.', '....#', '#...#', '.###.')
g('И', '#...#', '#..##', '#.#.#', '#.#.#', '##..#', '#...#', '#...#')
g('Й', '.#.#.', '..#..', '#...#', '#..##', '#.#.#', '##..#', '#...#')
g('Л', '..###', '.#..#', '.#..#', '.#..#', '.#..#', '#...#', '#...#')
g('П', '#####', '#...#', '#...#', '#...#', '#...#', '#...#', '#...#')
g('У', '#...#', '#...#', '#...#', '.####', '....#', '...#.', '.##..')
g('Ф', '..#..', '.###.', '#.#.#', '#.#.#', '.###.', '..#..', '..#..')
g('Ц', '#..#.', '#..#.', '#..#.', '#..#.', '#..#.', '#####', '....#')
g('Ч', '#...#', '#...#', '#...#', '.####', '....#', '....#', '....#')
g('Ш', '#.#.#', '#.#.#', '#.#.#', '#.#.#', '#.#.#', '#.#.#', '#####')
g('Щ', '#.#.#', '#.#.#', '#.#.#', '#.#.#', '#.#.#', '#####', '....#')
g('Ъ', '##...', '.#...', '.#...', '.###.', '.#..#', '.#..#', '.###.')
g('Ы', '#...#', '#...#', '#...#', '###.#', '#.#.#', '#.#.#', '###.#')
g('Ь', '#....', '#....', '#....', '####.', '#...#', '#...#', '####.')
g('Э', '.###.', '#...#', '....#', '..###', '....#', '#...#', '.###.')
g('Ю', '#..#.', '#.#.#', '#.#.#', '###.#', '#.#.#', '#.#.#', '#..#.')
g('Я', '.####', '#...#', '#...#', '.####', '..#.#', '.#..#', '#...#')

ASCII_ORDER = list(" ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.:-/!?'(),><^+=*#")
CYR_UNIQUE = list("БГДЖЗИЙЛПУФЦЧШЩЪЫЬЭЮЯ")
ORDER = ASCII_ORDER + CYR_UNIQUE
# Cyrillic capital letter -> glyph (letters that look like Latin ones share the glyph)
CYR_SAME = {'А': 'A', 'В': 'B', 'Е': 'E', 'Ё': 'E', 'К': 'K', 'М': 'M', 'Н': 'H', 'О': 'O',
            'Р': 'P', 'С': 'C', 'Т': 'T', 'Х': 'X'}
CYR_ALL = "АБВГДЕЖЗИЙКЛМНОПРСТУФХЦЧШЩЪЫЬЭЮЯ"     # U+0410 .. U+042F  (32 letters; Ё handled separately)

def font_rows(ch):
    rows = []
    for r in G[ch]:
        v = 0
        for i, c in enumerate(r):
            if c == '#':
                v |= 0x80 >> (i + 1)       # 1 px left margin
        rows.append(v)
    rows.append(0)
    return rows

def main():
    out = []
    out.append('/* generated by md/genassets.py - do not edit */')
    out.append('#include <stdint.h>')
    out.append('#define N_GLYPH %d' % len(ORDER))
    out.append('static const uint8_t font_rows[N_GLYPH][8] = {')
    for ch in ORDER:
        out.append('    { ' + ', '.join('0x%02X' % v for v in font_rows(ch)) + ' },  /* %s */' % ch)
    out.append('};')
    # ascii map (32..127): lowercase folded to uppercase; unknown -> '?'
    def ascii_glyph(c):
        ch = chr(c)
        if ch.isalpha():
            ch = ch.upper()
        if ch in ORDER:
            return ORDER.index(ch)
        return ORDER.index('?')
    out.append('static const uint8_t ascii_glyph[96] = {')
    out.append('    ' + ', '.join(str(ascii_glyph(c)) for c in range(32, 128)))
    out.append('};')
    # cyrillic map for U+0410..U+042F
    cm = []
    for ch in CYR_ALL:
        if ch in CYR_SAME:
            cm.append(ORDER.index(CYR_SAME[ch]))
        else:
            cm.append(ORDER.index(ch))
    out.append('static const uint8_t cyr_glyph[32] = {')
    out.append('    ' + ', '.join(str(v) for v in cm))
    out.append('};')
    out.append('#define GLYPH_BLOCK %d' % ORDER.index('#'))
    out.append('#define GLYPH_SPACE 0')
    # pieces
    out.append('/* pieces: [type-1][tile 0..8][row 0..7], 4bpp: 1 fill, 2 outline, 3 detail */')
    out.append('static const uint32_t piece_tiles[3][2][6][9][8] = {')
    prev, prev2, prev3 = [], [], []
    SIMPLE_PIX, SIMPLE_PAL = load_simple()
    TRAD = load_trad()
    for style in range(3):
        out.append(' {')
        for side in (0, 1):
            out.append('  {')
            for pi in range(6):
                if style == 0:
                    pix = PIECES[pi]()
                elif style == 1:
                    pix = TRAD[side][pi]
                else:
                    pix = SIMPLE_PIX[pi]
                if side == 0:
                    (prev, prev2, prev3)[style].append(pix)
                out.append('   {')
                for t in tiles_of(pix):
                    out.append('    { ' + ', '.join('0x%08XUL' % v for v in t) + ' },')
                out.append('   },')
            out.append('  },')
        out.append(' },')
    out.append('};')
    out.append('/* palette entries 4..11 of lines 0 (light pieces) and 1 (dark pieces) for the "simple" set; CRAM words */')
    out.append('static const uint16_t simple_pal[2][8] = {')
    for pl in SIMPLE_PAL:
        out.append('  { ' + ', '.join('0x%03X' % ((c[2] * 2) << 8 | (c[1] * 2) << 4 | (c[0] * 2)) for c in pl) + ' },')
    out.append('};')
    open('md/assets.h', 'w').write('\n'.join(out) + '\n')
    print('md/assets.h written: %d glyphs' % len(ORDER))

    if '--preview' in sys.argv:
        path = sys.argv[sys.argv.index('--preview') + 1]
        S = 6
        W = 6 * 26 * S
        img = Image.new('RGB', (W, 6 * 26 * S), (40, 40, 40))
        pal_w = {0: None, 1: (240, 240, 240), 2: (0, 0, 0), 3: (150, 150, 150)}
        pal_b = {0: None, 1: (50, 50, 60), 2: (0, 0, 0), 3: (190, 190, 200)}
        for row, (pal, bgc, lst) in enumerate(((pal_w, (216, 180, 140), prev), (pal_b, (170, 136, 100), prev), (pal_w, (216, 180, 140), prev2), (pal_b, (170, 136, 100), prev2), ({**{0: None}, **{4 + k: tuple(min(255, v * 255 // 7) for v in SIMPLE_PAL[0][k]) for k in range(8)}}, (216, 180, 140), prev3), ({**{0: None}, **{4 + k: tuple(min(255, v * 255 // 7) for v in SIMPLE_PAL[1][k]) for k in range(8)}}, (170, 136, 100), prev3))):
            for i, pix in enumerate(lst):
                for y in range(24):
                    for x in range(24):
                        c = pal[pix[y][x]] or bgc
                        for dy in range(S):
                            for dx in range(S):
                                img.putpixel((i * 26 * S + (x + 1) * S + dx, row * 26 * S + (y + 1) * S + dy), c)
        img.save(path)


if __name__ == '__main__':
    main()
