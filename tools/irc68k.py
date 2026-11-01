#!/usr/bin/env python3
"""
irc68k.py - LLVM IR -> Sega Mega Drive ROM (own MC68000 backend, replaces llc + linker).

usage: irc68k.py -o out.md [-m map.txt] [--name NAME] a.ll b.ll ...
The clang front end produces the .ll files (see md/build.sh); clang's own m68k back end is not used
because LLVM 18 miscompiles several constructs for the plain 68000.
"""
import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from irc.irparse import parse_module, IRError
from irc.link import Program


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('-o', required=True)
    ap.add_argument('-m')
    ap.add_argument('--name', default='MEGACHESS')
    ap.add_argument('inputs', nargs='+')
    a = ap.parse_args()
    prog = Program()
    for i, p in enumerate(a.inputs):
        prog.add(parse_module(p, os.path.splitext(os.path.basename(p))[0]))
    try:
        img, info = prog.build(a.name)
    except IRError as e:
        sys.exit(f"irc68k: {e}")
    open(a.o, 'wb').write(img)
    ram = info['bss_end'] - 0xFF0000
    print(f"{a.o}: {len(img)} bytes, code+rodata end {info['rom_end']:#x}, RAM used {ram} bytes, "
          f"checksum {info['checksum']:04X}")
    if a.m:
        with open(a.m, 'w') as f:
            f.write(f"ROM end {info['rom_end']:#x}, RAM {ram} bytes\n")
            for s, e, n in info['funcs']:
                f.write(f"{s:06x}-{e:06x} {n} ({e - s} bytes)\n")
            for n, v in sorted(info['addr'].items(), key=lambda kv: kv[1]):
                if '$' not in n:
                    f.write(f"{v:08x} {n}\n")


if __name__ == '__main__':
    main()
