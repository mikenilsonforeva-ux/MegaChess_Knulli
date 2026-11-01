#!/usr/bin/env python3
"""
gen_sprites.py - builds rg35/sprites.h : 56x56 anti-aliased ARGB sprites of the four piece styles.
  style 0 "modern"       : the vector silhouettes of md/genassets.py, redrawn at high resolution
  style 1 "traditional"  : pixel outlines cut from md/trad_src.png
  style 2 "simple"       : shaded pixel art cut from md/simple_src.png
Usage: python3 rg35/gen_sprites.py [--preview out.png]
"""
import os, sys, importlib.util
import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageChops

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
S = int(os.environ.get('SPR_SIZE', '56'))   # sprite size (56 = RG35XX, 84 = 1280x720 build)
F = S / 56.0                         # all hand-tuned constants below were designed for 56 px
ENGINE_ORDER = ['pawn', 'knight', 'bishop', 'rook', 'queen', 'king']

spec = importlib.util.spec_from_file_location('genassets', os.path.join(ROOT, 'md', 'genassets.py'))
ga = importlib.util.module_from_spec(spec)
spec.loader.exec_module(ga)


# ---------------------------------------------------------------------------- helpers
def premult_resize(rgba, size):
    im = rgba.convert('RGBa').resize(size, Image.LANCZOS).convert('RGBA')
    return im


def to_canvas(piece, bottom=None):
    """place an RGBA piece image on an S x S canvas, centred horizontally, bottom aligned"""
    if bottom is None:
        bottom = int(round(54 * F))
    cv = Image.new('RGBA', (S, S), (0, 0, 0, 0))
    bb = piece.getbbox()
    if bb:
        piece = piece.crop(bb)
    x = (S - piece.width) // 2
    y = bottom - piece.height + 1
    cv.alpha_composite(piece, (x, max(0, y)))
    return cv


def add_outline_shadow(piece, ring_rgb, ring_px=1.2, shadow=True):
    """piece: RGBA on an S x S canvas.  adds a thin outline and a soft ground shadow"""
    a = piece.getchannel('A')
    big = a.resize((S * 4, S * 4), Image.BICUBIC)
    r = max(1, int(ring_px * F * 4))
    outer = big.filter(ImageFilter.MaxFilter(2 * r + 1)).resize((S, S), Image.BOX)
    ring = ImageChops.subtract(outer, a)
    layer = Image.new('RGBA', (S, S), tuple(ring_rgb) + (0,))
    layer.putalpha(ring)
    out = Image.new('RGBA', (S, S), (0, 0, 0, 0))
    if shadow:
        sh = Image.new('L', (S, S), 0)
        d = ImageDraw.Draw(sh)
        bb = a.getbbox()
        if bb:
            cx = (bb[0] + bb[2]) / 2
            w = (bb[2] - bb[0]) * 0.55 + 4 * F
            d.ellipse([cx - w, bb[3] - 2 * F, cx + w, bb[3] + 2 * F], fill=70)
        sh = sh.filter(ImageFilter.GaussianBlur(1.2 * F))
        sl = Image.new('RGBA', (S, S), (0, 0, 0, 0))
        sl.putalpha(sh)
        out.alpha_composite(sl)
    out.alpha_composite(layer)
    out.alpha_composite(piece)
    return out


# ---------------------------------------------------------------------------- style 0: modern vector
K = 14                               # supersampling of the 24x24 design grid


class ScaledDraw:
    def __init__(self, d):
        self.d = d

    def ellipse(self, box, fill=None):
        x0, y0, x1, y1 = box
        self.d.ellipse([x0 * K, y0 * K, (x1 + 1) * K - 1, (y1 + 1) * K - 1], fill=fill)

    def rectangle(self, box, fill=None):
        x0, y0, x1, y1 = box
        self.d.rectangle([x0 * K, y0 * K, (x1 + 1) * K - 1, (y1 + 1) * K - 1], fill=fill)

    def polygon(self, pts, fill=None):
        self.d.polygon([((x + 0.5) * K, (y + 0.5) * K) for x, y in pts], fill=fill)

    def point(self, xy, fill=None):
        x, y = xy
        self.d.rectangle([x * K, y * K, (x + 1) * K - 1, (y + 1) * K - 1], fill=fill)


def modern_masks():
    masks = []
    orig_new, orig_finish = ga.new, ga.finish
    real_Draw = ImageDraw.Draw
    try:
        for fn in ga.PIECES:
            holder = {}

            def new():
                im = Image.new('L', (24 * K, 24 * K), 0)
                holder['im'] = im
                return im, ScaledDraw(real_Draw(im))

            def finish(im, dets=()):
                return holder['im']
            ga.new, ga.finish = new, finish
            # the piece functions also create ImageDraw on 'im' directly (slit) - patch via Draw wrapper
            ImageDraw.Draw = lambda im: ScaledDraw(real_Draw(im)) if im.size == (24 * K, 24 * K) else real_Draw(im)
            try:
                fn_res = fn()
            finally:
                ImageDraw.Draw = real_Draw
            masks.append(fn_res)
    finally:
        ga.new, ga.finish = orig_new, orig_finish
    return masks


def style_modern(color):
    out = []
    for m in modern_masks():
        hi = m.point(lambda v: 255 if v > 127 else 0)
        # fill gradient (top lighter) + simple left/right shading
        w, h = hi.size
        grad = np.zeros((h, w, 3), dtype=float)
        yy = np.linspace(0, 1, h)[:, None]
        xx = np.linspace(0, 1, w)[None, :]
        if color == 0:
            base = 248 - 38 * yy - 22 * np.abs(xx - 0.38) * 2
            rgb = np.stack([base, base, base * 0.98], 2)
        else:
            base = 74 - 30 * yy - 14 * np.abs(xx - 0.38) * 2
            rgb = np.stack([base, base, base * 1.12], 2)
        layer = Image.fromarray(np.clip(rgb, 0, 255).astype('uint8'), 'RGB').convert('RGBA')
        layer.putalpha(hi)
        pic = premult_resize(layer, (S, S))
        pic = to_canvas(pic)
        ring = (20, 20, 24) if color == 0 else (225, 225, 232)
        out.append(add_outline_shadow(pic, ring, 1.1))
    return out


# ---------------------------------------------------------------------------- shared: silhouettes from picture rows
def fill_holes(mask):
    """mask bool array -> mask with enclosed holes filled (flood from the border)"""
    from collections import deque
    h, w = mask.shape
    bg = np.zeros_like(mask)
    dq = deque()
    for x in range(w):
        for y in (0, h - 1):
            if not mask[y, x] and not bg[y, x]:
                bg[y, x] = True; dq.append((y, x))
    for y in range(h):
        for x in (0, w - 1):
            if not mask[y, x] and not bg[y, x]:
                bg[y, x] = True; dq.append((y, x))
    while dq:
        y, x = dq.popleft()
        for dy, dx in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            yy, xx = y + dy, x + dx
            if 0 <= yy < h and 0 <= xx < w and not mask[yy, xx] and not bg[yy, xx]:
                bg[yy, xx] = True; dq.append((yy, xx))
    return ~bg


def dilate(m, n):
    for _ in range(n):
        q = m.copy()
        q[1:, :] |= m[:-1, :]; q[:-1, :] |= m[1:, :]; q[:, 1:] |= m[:, :-1]; q[:, :-1] |= m[:, 1:]
        m = q
    return m


# ---------------------------------------------------------------------------- style 1: traditional
def style_traditional(color):
    src = np.array(Image.open(os.path.join(ROOT, 'md', 'trad_src.png')).convert('L')).astype(int)
    rows = ga.TROWS
    xs = ga.TXS
    scale = 0.172 * F
    img_order = [0, 2, 3, 1, 4, 5]               # pawn rook knight bishop queen king -> engine order
    pieces = []
    row = color
    y0, y1 = rows[row]
    for i, (x0, x1) in enumerate(xs[row]):
        band = src[y0:y1, x0 - 10:x1 + 10]
        white = band > 128
        sil = fill_holes(dilate(white, 4))
        # undo the closing: erode
        sil = ~dilate(~sil, 4)
        sil = sil | white
        bb = np.where(sil.any(1))[0], np.where(sil.any(0))[0]
        r0, r1, c0, c1 = bb[0].min(), bb[0].max() + 1, bb[1].min(), bb[1].max() + 1
        sil = sil[r0:r1, c0:c1]; white = white[r0:r1, c0:c1]
        h, w = sil.shape
        rgb = np.zeros((h, w, 3), dtype=np.uint8)
        if row == 0:                              # light piece: white fill, black line
            rgb[white] = (246, 244, 238)
            rgb[sil & ~white] = (24, 22, 26)
        else:                                     # dark piece: white outline, dark fill
            rgb[sil] = (34, 34, 42)
            rgb[white] = (232, 232, 238)
        im = Image.fromarray(rgb, 'RGB').convert('RGBA')
        im.putalpha(Image.fromarray((sil * 255).astype('uint8')))
        tw, th = max(4, int(round(w * scale))), max(4, int(round(h * scale)))
        pic = premult_resize(im, (tw, th))
        pieces.append(pic)
    out = []
    for e in img_order:
        pic = to_canvas(pieces[e])
        ring = (30, 24, 20) if color == 0 else (0, 0, 0)
        out.append(add_outline_shadow(pic, ring, 0.8) if color == 1 else add_outline_shadow(pic, (0, 0, 0), 0.0))
    return out


# ---------------------------------------------------------------------------- style 2: simple (shaded pixel art)
def style_simple(color):
    a = np.array(Image.open(os.path.join(ROOT, 'md', 'simple_src.png')).convert('RGB')).astype(float)
    xs = ga.SRC_X if color == 0 else ga.SRC_X2
    y0, y1 = ga.SRC_ROWS[color]
    scale = 0.146 * F
    lum = a.sum(2) / 3.0
    pieces = []
    for (x0, x1) in xs:
        band = a[y0:y1, x0 - 8:x1 + 8]
        lb = lum[y0:y1, x0 - 8:x1 + 8]
        m = lb > 24
        sil = fill_holes(dilate(m, 2))
        sil = ~dilate(~sil, 2)
        sil = sil | m
        rows = np.where(sil.any(1))[0]; cols = np.where(sil.any(0))[0]
        r0, r1, c0, c1 = rows.min(), rows.max() + 1, cols.min(), cols.max() + 1
        rgb = band[r0:r1, c0:c1].copy()
        sl = sil[r0:r1, c0:c1]
        # pixels inside the silhouette but darker than the threshold keep their (dark) colour
        im = Image.fromarray(rgb.astype('uint8'), 'RGB').convert('RGBA')
        im.putalpha(Image.fromarray((sl * 255).astype('uint8')))
        h, w = sl.shape
        pic = premult_resize(im, (max(4, int(round(w * scale))), max(4, int(round(h * scale)))))
        pieces.append(pic)
    out = []
    for e in [0, 2, 3, 1, 4, 5]:
        pic = to_canvas(pieces[e])
        ring = (70, 42, 20) if color == 0 else (6, 8, 20)
        out.append(add_outline_shadow(pic, ring, 0.9))
    return out


# ---------------------------------------------------------------------------- style 3: schematic (bold black icons)
def style_schematic(color):
    src = np.array(Image.open(os.path.join(HERE, 'sch_src.png')).convert('L')).astype(int)
    dark_all = src < 140
    dark_all[:30] = False; dark_all[-30:] = False; dark_all[:, :30] = False; dark_all[:, -30:] = False   # picture frame
    H = src.shape[0]
    band = (0, H // 2 + 20) if color == 0 else (H // 2 + 20, H)
    dm = dark_all[band[0]:band[1]]
    cols = np.where(dm.any(0))[0]
    segs, start, prev = [], cols[0], cols[0]
    for c in cols[1:]:
        if c - prev > 25:
            segs.append((start, prev + 1)); start = c
        prev = c
    segs.append((start, prev + 1))
    assert len(segs) == 6, segs
    pieces = []
    heights = []
    for (x0, x1) in segs:
        m = dm[:, max(0, x0 - 6):x1 + 6]
        m = dilate(m, 2)
        sil = fill_holes(m)
        rr = np.where(sil.any(1))[0]; cc = np.where(sil.any(0))[0]
        m = m[rr.min():rr.max() + 1, cc.min():cc.max() + 1]; sil = sil[rr.min():rr.max() + 1, cc.min():cc.max() + 1]
        pieces.append((m, sil)); heights.append(sil.shape[0])
    scale = 53.0 * F / max(heights)
    out = {}
    names = [5, 3, 2, 4, 1, 0]               # engine order -> image order
    res = []
    for e in names:
        m, sil = pieces[e]
        h, w = sil.shape
        rgb = np.full((h, w, 3), 250, dtype=np.uint8)
        rgb[m] = (18, 18, 22)
        im = Image.fromarray(rgb, 'RGB').convert('RGBA')
        im.putalpha(Image.fromarray((sil * 255).astype('uint8')))
        pic = premult_resize(im, (max(4, int(round(w * scale))), max(4, int(round(h * scale)))))
        res.append(add_outline_shadow(to_canvas(pic), (0, 0, 0), 0.0))
    return res


def main():
    sets = []          # [style][color][piece]
    sets.append([style_modern(0), style_modern(1)])
    sets.append([style_traditional(0), style_traditional(1)])
    sets.append([style_simple(0), style_simple(1)])
    sets.append([style_schematic(0), style_schematic(1)])
    lines = ['/* generated by rg35/gen_sprites.py - do not edit */', '#include <stdint.h>',
             '#define SPR %d' % S,
             '/* [style][colour 0=white 1=black][piece pawn,knight,bishop,rook,queen,king][y*SPR+x] non-premultiplied ARGB */',
             'static const uint32_t sprites[4][2][6][SPR * SPR] = {']
    for st in sets:
        lines.append('{')
        for col in st:
            lines.append(' {')
            for pc in col:
                px = np.array(pc).reshape(-1, 4).astype(np.uint32)
                v = (px[:, 3] << 24) | (px[:, 0] << 16) | (px[:, 1] << 8) | px[:, 2]
                lines.append('  {')
                for i in range(0, len(v), 14):
                    lines.append('   ' + ','.join('0x%08X' % x for x in v[i:i + 14]) + ',')
                lines.append('  },')
            lines.append(' },')
        lines.append('},')
    lines.append('};')
    open(os.path.join(HERE, 'sprites.h'), 'w').write('\n'.join(lines) + '\n')
    print('rg35/sprites.h written')
    if '--preview' in sys.argv:
        path = sys.argv[sys.argv.index('--preview') + 1]
        Z = 2
        cv = Image.new('RGBA', (6 * S * Z + 20, 8 * S * Z + 20), (60, 60, 60, 255))
        for si, st in enumerate(sets):
            for ci, col in enumerate(st):
                bgc = (220, 190, 140, 255) if ci == 0 else (150, 105, 60, 255)
                for pi, pc in enumerate(col):
                    tile = Image.new('RGBA', (S, S), bgc)
                    tile.alpha_composite(pc)
                    tile = tile.resize((S * Z, S * Z), Image.NEAREST)
                    cv.paste(tile, (10 + pi * S * Z, 10 + (si * 2 + ci) * S * Z))
        cv.convert('RGB').save(path)


if __name__ == '__main__':
    main()
