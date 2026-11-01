#!/bin/sh
# Build the Mega Drive ROM:  sh md/build.sh [main|bench|selftest|...] [extra clang flags]
# Needs: clang (C front end only), python3 + Pillow (for md/genassets.py).
# C -> LLVM IR (clang -O2)  ->  MC68000 machine code + ROM image (tools/irc68k.py, own back end:
# clang/LLVM 18's m68k back end miscompiles flag/bool handling, so only its front end is used).
# Output: megachess.md / megachess.bin (ROM)  or  build/<target>.md
set -e
cd "$(dirname "$0")/.."
TARGET=${1:-main}; [ $# -gt 0 ] && shift
mkdir -p build
CF="--target=m68k -mcpu=M68000 -O2 -ffreestanding -fno-builtin -fno-common -fno-pic -fno-stack-protector \
 -fno-asynchronous-unwind-tables -fno-unwind-tables -fno-jump-tables -fno-unroll-loops -fno-vectorize \
 -fno-slp-vectorize -Wall -Wextra -Wno-unused-parameter -I. -Imd"
python3 md/genassets.py >/dev/null
LL=""
for f in md/boot.c md/rt.c megachess.c md/$TARGET.c; do
  b=build/$(basename $f .c)
  clang $CF "$@" -S -emit-llvm $f -o $b.ll
  LL="$LL $b.ll"
done
OUT=megachess.md; [ "$TARGET" = main ] || OUT=build/$TARGET.md
python3 tools/irc68k.py -o $OUT -m build/$TARGET.map --name MEGACHESS $LL
[ "$TARGET" = main ] && cp $OUT megachess.bin
exit 0
