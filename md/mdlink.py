#!/usr/bin/env python3
"""
mdlink.py - tiny static linker for Mega Drive ROMs built with clang/llc (m68k ELF32 .o files).

Why: the lld shipped with Ubuntu cannot link m68k yet, and a ROM needs only a trivial layout:
    0x000000  .vectors   (256 bytes)
    0x000100  .header    (256 bytes, filled in here)
    0x000200  .text, .rodata, then the load image of .data
    0xFF0000  RAM: .data (copied by entry()), then .bss
Handles R_68K_32/16/8, R_68K_PC32/16/8 and R_68K_PLT32 (absolute when used by jsr/jmp abs.l).

usage: mdlink.py -o out.bin [-m map.txt] [--name NAME] a.o b.o ...
"""
import argparse, struct, sys

SHT_NOBITS, SHT_RELA, SHT_SYMTAB = 8, 4, 2
SHF_ALLOC = 2
SHN_UNDEF, SHN_ABS, SHN_COMMON = 0, 0xFFF1, 0xFFF2
STB_LOCAL = 0
R_68K_32, R_68K_16, R_68K_8 = 1, 2, 3
R_68K_PC32, R_68K_PC16, R_68K_PC8 = 4, 5, 6
R_68K_PLT32 = 13

RAM_BASE = 0xFF0000
ROM_TEXT = 0x200


class Sec:
    def __init__(self, obj, idx, name, typ, flags, off, size, align, link, info):
        self.obj, self.idx, self.name, self.type, self.flags = obj, idx, name, typ, flags
        self.off, self.size, self.align, self.link, self.info = off, size, align, link, info
        self.data = None
        self.vma = None   # run-time address
        self.lma = None   # position in ROM image


class Obj:
    def __init__(self, path):
        self.path = path
        d = open(path, 'rb').read()
        self.d = d
        if d[:4] != b'\x7fELF' or d[4] != 1 or d[5] != 2:
            sys.exit(f"{path}: not a big-endian ELF32 file")
        (self.e_type, self.e_machine, _v, _entry, _phoff, shoff, _flags, _ehsize,
         _phes, _phn, shentsize, shnum, shstrndx) = struct.unpack('>HHIIIIIHHHHHH', d[16:52])
        if self.e_machine != 4:
            sys.exit(f"{path}: not an m68k object (e_machine={self.e_machine})")
        self.secs = []
        for i in range(shnum):
            o = shoff + i * shentsize
            (nm, typ, flg, _addr, off, size, link, info, align, _es) = struct.unpack('>IIIIIIIIII', d[o:o + 40])
            self.secs.append(Sec(self, i, nm, typ, flg, off, size, align, link, info))
        shstr = self.secs[shstrndx]
        for s in self.secs:
            s.name = self.cstr(shstr.off + s.name)
            if s.type != SHT_NOBITS:
                s.data = bytearray(d[s.off:s.off + s.size])
            else:
                s.data = None
        # symbols
        self.syms = []
        symtab = next(s for s in self.secs if s.type == SHT_SYMTAB)
        strtab = self.secs[symtab.link]
        for i in range(symtab.size // 16):
            o = symtab.off + i * 16
            (nm, val, size, info, other, shndx) = struct.unpack('>IIIBBH', d[o:o + 16])
            self.syms.append(dict(name=self.cstr(strtab.off + nm), value=val, size=size,
                                  bind=info >> 4, type=info & 15, shndx=shndx))
        self.relas = [s for s in self.secs if s.type == SHT_RELA]

    def cstr(self, off):
        e = self.d.index(b'\0', off)
        return self.d[off:e].decode()


def align_up(x, a):
    a = max(a, 1)
    return (x + a - 1) // a * a


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('-o', required=True)
    ap.add_argument('-m')
    ap.add_argument('--name', default='MEGACHESS')
    ap.add_argument('--pad', type=int, default=0x20000)
    ap.add_argument('--entry-check', action='store_true')
    ap.add_argument('objs', nargs='+')
    a = ap.parse_args()

    objs = [Obj(p) for p in a.objs]

    # ---- classify allocatable sections -------------------------------------------------
    def kind(s):
        if not (s.flags & SHF_ALLOC):
            return None
        n = s.name
        if n == '.vectors': return 'vectors'
        if n == '.header': return 'header'
        if n.startswith('.text'): return 'text'
        if n.startswith('.rodata'): return 'rodata'
        if n.startswith('.data'): return 'data'
        if n.startswith('.bss'): return 'bss'
        if s.type == SHT_NOBITS: return 'bss'
        return 'rodata'

    groups = {k: [] for k in ('vectors', 'header', 'text', 'rodata', 'data', 'bss')}
    for o in objs:
        for s in o.secs:
            k = kind(s)
            if k and s.size:
                groups[k].append(s)

    # ---- layout -------------------------------------------------------------------------
    pos = 0
    for s in groups['vectors']:
        s.vma = s.lma = pos; pos += s.size
    if pos > 0x100: sys.exit("vectors too large")
    pos = 0x100
    for s in groups['header']:
        s.vma = s.lma = pos; pos += s.size
    if pos > 0x200: sys.exit("header too large")
    pos = ROM_TEXT
    for k in ('text', 'rodata'):
        for s in groups[k]:
            pos = align_up(pos, max(s.align, 2))
            s.vma = s.lma = pos; pos += s.size
    pos = align_up(pos, 4)
    data_load = pos
    ram = RAM_BASE
    data_start = ram
    for s in groups['data']:
        ram = align_up(ram, max(s.align, 2))
        s.vma = ram; s.lma = data_load + (ram - data_start); ram += s.size
    data_end = ram
    rom_end = data_load + (data_end - data_start)
    ram = align_up(ram, 4)
    bss_start = ram
    for s in groups['bss']:
        ram = align_up(ram, max(s.align, 2))
        s.vma = ram; ram += s.size
    bss_end = align_up(ram, 4)
    if bss_end > 0x1000000 - 0x800:
        sys.exit(f"RAM overflow: bss ends at {bss_end:#x}")

    linker_syms = {
        '__data_load': data_load, '__data_start': data_start, '__data_end': data_end,
        '__bss_start': bss_start, '__bss_end': bss_end, '__stack_top': 0x1000000,
    }

    # ---- global symbol table ------------------------------------------------------------
    glob = {}
    for o in objs:
        for sy in o.syms:
            if sy['bind'] != STB_LOCAL and sy['shndx'] not in (SHN_UNDEF,) and sy['name']:
                if sy['shndx'] == SHN_ABS:
                    addr = sy['value']
                elif sy['shndx'] == SHN_COMMON:
                    sys.exit(f"common symbol {sy['name']} not supported (use -fno-common)")
                else:
                    sec = o.secs[sy['shndx']]
                    if sec.vma is None: continue
                    addr = sec.vma + sy['value']
                if sy['name'] in glob:
                    sys.exit(f"duplicate symbol {sy['name']}")
                glob[sy['name']] = addr

    def sym_addr(o, idx):
        sy = o.syms[idx]
        if sy['shndx'] == SHN_UNDEF:
            n = sy['name']
            if n in glob: return glob[n]
            if n in linker_syms: return linker_syms[n]
            sys.exit(f"undefined symbol: {n} (referenced from {o.path})")
        if sy['shndx'] == SHN_ABS: return sy['value']
        sec = o.secs[sy['shndx']]
        if sec.vma is None:
            sys.exit(f"symbol {sy['name']} refers to unallocated section {sec.name}")
        return sec.vma + sy['value']

    # ---- relocations --------------------------------------------------------------------
    for o in objs:
        for rs in o.relas:
            tgt = o.secs[rs.info]
            if tgt.vma is None or tgt.data is None:
                continue
            for i in range(rs.size // 12):
                off, info, add = struct.unpack('>IIi', rs.data[i * 12:i * 12 + 12])
                symi, typ = info >> 8, info & 0xFF
                S = sym_addr(o, symi)
                P = tgt.vma + off
                v = S + add
                if typ == R_68K_PLT32:
                    prev = struct.unpack('>H', tgt.data[off - 2:off])[0]
                    typ = R_68K_32 if prev in (0x4EB9, 0x4EF9) else R_68K_PC32
                if typ == R_68K_32:
                    tgt.data[off:off + 4] = struct.pack('>I', v & 0xFFFFFFFF)
                elif typ == R_68K_16:
                    tgt.data[off:off + 2] = struct.pack('>H', v & 0xFFFF)
                elif typ == R_68K_8:
                    tgt.data[off] = v & 0xFF
                elif typ == R_68K_PC32:
                    tgt.data[off:off + 4] = struct.pack('>i', v - P)
                elif typ == R_68K_PC16:
                    d = v - P
                    if not -0x8000 <= d < 0x8000: sys.exit(f"PC16 overflow in {o.path} {tgt.name} at {off:#x} -> {o.syms[symi]['name']} ({v:#x}, from {P:#x})")
                    tgt.data[off:off + 2] = struct.pack('>h', d)
                elif typ == R_68K_PC8:
                    d = v - P
                    if not -0x80 <= d < 0x80: sys.exit("PC8 overflow")
                    tgt.data[off] = d & 0xFF
                elif typ == 0:
                    pass
                else:
                    sys.exit(f"unsupported relocation type {typ} in {o.path}")

    # ---- LLVM m68k workaround: boolean from Scc ----------------------------------------
    # LLVM 18 expands "zext i1" as  Scc Dn ; AND.L #255,Dn  although Scc yields 0x00/0xFF and the
    # IR means 0/1.  Rewrite the mask to #1 (the sequence is unambiguous: Scc then AND.L #255 on same Dn).
    nfix = 0
    for s in groups['text']:
        d = s.data
        if d is None: continue
        for i in range(0, len(d) - 7, 2):
            w0, w1, w2, w3 = struct.unpack('>HHHH', bytes(d[i:i + 8]))
            if (w0 & 0xF0F8) == 0x50C0 and w1 == (0xC0BC | ((w0 & 7) << 9)) and w2 == 0 and w3 == 0x00FF:
                d[i + 6:i + 8] = b'\x00\x01'
                nfix += 1
    print(f"scc/and workaround applied {nfix} times", file=sys.stderr)

    # ---- image --------------------------------------------------------------------------
    size = align_up(rom_end, a.pad)
    img = bytearray(b'\xFF' * size)
    for k in ('vectors', 'header', 'text', 'rodata', 'data'):
        for s in groups[k]:
            if s.data is not None:
                img[s.lma:s.lma + s.size] = s.data
    img[0x100:0x200] = b'\x20' * 0x100

    def put(off, text, n):
        b = text.encode('ascii')[:n].ljust(n, b' ')
        img[off:off + n] = b
    put(0x100, 'SEGA MEGA DRIVE ', 16)
    put(0x110, '(C)MCHS 2026.OCT', 16)
    put(0x120, a.name, 48)
    put(0x150, a.name, 48)
    put(0x180, 'GM 00000001-00', 14)
    put(0x190, 'J', 16)
    struct.pack_into('>IIII', img, 0x1A0, 0, size - 1, 0xFF0000, 0xFFFFFF)
    put(0x1B0, '', 12); put(0x1BC, '', 12); put(0x1C8, '', 40)
    put(0x1F0, 'JUE', 16)
    cs = 0
    for i in range(0x200, size, 2):
        cs = (cs + (img[i] << 8) + img[i + 1]) & 0xFFFF
    struct.pack_into('>H', img, 0x18E, cs)
    open(a.o, 'wb').write(img)

    if a.m:
        with open(a.m, 'w') as f:
            f.write(f"ROM text/rodata end {rom_end:#x}, rom size {size:#x}\n")
            f.write(f"data {data_start:#x}-{data_end:#x}, bss {bss_start:#x}-{bss_end:#x} ({bss_end - RAM_BASE} bytes RAM)\n")
            for n, v in sorted(glob.items(), key=lambda kv: kv[1]):
                f.write(f"{v:08x} {n}\n")
    print(f"{a.o}: {size} bytes, code+rodata end {rom_end:#x}, RAM used {bss_end - RAM_BASE} bytes, checksum {cs:04X}")


if __name__ == '__main__':
    main()
