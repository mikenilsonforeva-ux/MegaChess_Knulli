"""
link.py - compile a set of parsed IR modules into a Mega Drive ROM image.
Layout: 0x000 vectors, 0x100 header, 0x200 code, then rodata, then the load image of .data.
RAM:    0xFF0000 .data (copied from ROM by entry()), then .bss.
"""
import struct
import sys
from .irparse import (parse_module, sizeof, alignof, resolve, field_offset, IRError, Const)
from .codegen import FuncGen

RAM_BASE = 0xFF0000
ROM_TEXT = 0x200


class Program:
    def __init__(self):
        self.mods = []
        self.funcs = []        # (mod, Func)

    def add(self, mod):
        self.mods.append(mod)

    def sym(self, mod, name, defining=False):
        g = mod.globals.get(name)
        f = mod.funcs.get(name)
        internal = (g is not None and g.internal) or (f is not None and f.internal)
        return f"{mod.name}.{name}" if internal else name

    # ------------------------------------------------------------ constants
    def serialize(self, mod, c, buf, off, relocs):
        ty = c.ty
        r = resolve(mod, ty)
        v = c.val
        if v == 'zero':
            return
        if isinstance(v, (bytes, bytearray)):
            buf[off:off + len(v)] = v
            return
        if r[0] == 'i':
            n = sizeof(mod, r)
            buf[off:off + n] = (v & ((1 << (8 * n)) - 1)).to_bytes(n, 'big')
            return
        if r[0] == 'ptr':
            if isinstance(v, tuple):
                relocs.append((off, self.sym(mod, v[1]), v[2]))
            else:
                buf[off:off + 4] = (v & 0xFFFFFFFF).to_bytes(4, 'big')
            return
        if r[0] == 'arr':
            es = sizeof(mod, r[2])
            for i, item in enumerate(v):
                self.serialize(mod, item, buf, off + i * es, relocs)
            return
        if r[0] == 'st':
            for i, item in enumerate(v):
                fo, ft = field_offset(mod, r, i)
                self.serialize(mod, item, buf, off + fo, relocs)
            return
        raise IRError(f"cannot serialize {r}")

    # ------------------------------------------------------------ build
    def build(self, name='MEGACHESS', listing=None):
        # ---- code generation
        funcs = []
        for mod in self.mods:
            for fn in mod.order:
                f = mod.funcs[fn]
                funcs.append((mod, f, FuncGen(self, mod, f).generate()))
        # ---- globals classification
        vec = []
        hdr = []
        rodata = []
        data = []
        bss = []
        for mod in self.mods:
            for g in mod.globals.values():
                if g.init is None:
                    continue
                n = self.sym(mod, g.name)
                if g.section == '.vectors':
                    vec.append((mod, g, n))
                elif g.section == '.header':
                    hdr.append((mod, g, n))
                elif g.const:
                    rodata.append((mod, g, n))
                elif g.init.val == 'zero':
                    bss.append((mod, g, n))
                else:
                    data.append((mod, g, n))
        addr = {}

        def place(lst, pos, align=2):
            out = []
            for mod, g, n in lst:
                pos = (pos + align - 1) // align * align
                addr[n] = pos
                out.append((mod, g, n, pos))
                pos += sizeof(mod, g.ty)
            return out, pos

        v_placed, vend = place(vec, 0)
        h_placed, hend = place(hdr, 0x100)
        if vend > 0x100 or hend > 0x200:
            sys.exit("vectors/header too large")
        # ---- code: sizes
        pos = ROM_TEXT
        labels = {}
        for mod, f, code in funcs:
            pos = (pos + 1) & ~1
            for it in code:
                if isinstance(it, tuple) and it[0] == 'L':
                    labels[it[1]] = pos
                else:
                    for w in it:
                        pos += 2 if (isinstance(w, int) or w[0] == 'rel') else 4
        for mod, f, code in funcs:
            pass
        for name_, p_ in labels.items():
            addr[name_] = p_
        pos = (pos + 1) & ~1
        ro_placed, pos = place(rodata, pos)
        pos = (pos + 3) & ~3
        data_load = pos
        d_placed, dend_ram = place(data, RAM_BASE)
        data_start = RAM_BASE
        data_end = dend_ram
        rom_end = data_load + (data_end - data_start)
        b_placed, bend = place(bss, (data_end + 3) & ~3)
        bss_start = (data_end + 3) & ~3
        bss_end = (bend + 3) & ~3
        if bss_end > 0x1000000 - 0x800:
            sys.exit(f"RAM overflow: bss ends at {bss_end:#x}")
        addr.update({'__data_load': data_load, '__data_start': data_start, '__data_end': data_end,
                     '__bss_start': bss_start, '__bss_end': bss_end})
        size = (rom_end + 0x1FFFF) // 0x20000 * 0x20000
        img = bytearray(b'\xFF' * size)

        def resolve_sym(s, ctx=''):
            if s not in addr:
                sys.exit(f"undefined symbol: {s} {ctx}")
            return addr[s]

        # ---- emit code
        pos = ROM_TEXT
        lst = []
        for mod, f, code in funcs:
            pos = (pos + 1) & ~1
            start = pos
            for it in code:
                if isinstance(it, tuple) and it[0] == 'L':
                    continue
                for w in it:
                    if isinstance(w, int):
                        struct.pack_into('>H', img, pos, w & 0xFFFF)
                        pos += 2
                    elif w[0] == 'l':
                        val = w[2] + (resolve_sym(w[1], f"in {f.name}") if w[1] else 0)
                        struct.pack_into('>I', img, pos, val & 0xFFFFFFFF)
                        pos += 4
                    elif w[0] == 'rel':
                        tgt = resolve_sym(w[1], f"(label in {f.name})")
                        d = tgt - pos
                        if not -32768 <= d <= 32767:
                            sys.exit(f"branch out of range in {f.name}")
                        struct.pack_into('>h', img, pos, d)
                        pos += 2
                    else:
                        raise IRError(f"bad code item {w}")
            addr.setdefault(self.sym(mod, f.name, True), start)
            lst.append((start, pos, f.name))
        # ---- emit data
        for placed, imgbase in ((ro_placed, None), (v_placed, None), (h_placed, None)):
            for mod, g, n, p in placed:
                buf = bytearray(sizeof(mod, g.ty))
                relocs = []
                self.serialize(mod, g.init, buf, 0, relocs)
                for off, sname, add in relocs:
                    buf[off:off + 4] = ((resolve_sym(sname) + add) & 0xFFFFFFFF).to_bytes(4, 'big')
                img[p:p + len(buf)] = buf
        for mod, g, n, p in d_placed:
            buf = bytearray(sizeof(mod, g.ty))
            relocs = []
            self.serialize(mod, g.init, buf, 0, relocs)
            for off, sname, add in relocs:
                buf[off:off + 4] = ((resolve_sym(sname) + add) & 0xFFFFFFFF).to_bytes(4, 'big')
            q = data_load + (p - data_start)
            img[q:q + len(buf)] = buf
        # ---- header
        img[0x100:0x200] = b'\x20' * 0x100

        def put(off, text, n):
            b = text.encode('ascii')[:n].ljust(n, b' ')
            img[off:off + n] = b

        put(0x100, 'SEGA MEGA DRIVE ', 16)
        put(0x110, '(C)MCHS 2026.OCT', 16)
        put(0x120, name, 48)
        put(0x150, name, 48)
        put(0x180, 'GM 00000001-00', 14)
        put(0x190, 'J', 16)
        struct.pack_into('>IIII', img, 0x1A0, 0, size - 1, 0xFF0000, 0xFFFFFF)
        put(0x1B0, '', 12)
        put(0x1BC, '', 12)
        put(0x1C8, '', 40)
        put(0x1F0, 'JUE', 16)
        cs = 0
        for i in range(0x200, size, 2):
            cs = (cs + (img[i] << 8) + img[i + 1]) & 0xFFFF
        struct.pack_into('>H', img, 0x18E, cs)
        info = dict(code_end=ROM_TEXT, rom_end=rom_end, bss_end=bss_end, checksum=cs, addr=addr, funcs=lst)
        return bytes(img), info
