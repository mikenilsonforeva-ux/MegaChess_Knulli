#!/bin/sh
# Build MegaChess for Knulli on the Trimui Smart Pro (Allwinner A133P, AArch64, 1280x720).
# Result: rg35/out_a64/megachess  - a static, freestanding AArch64 ELF (no libc, no dynamic libraries).
#
# Toolchain (pick one):
#   Debian/Ubuntu:  sudo apt install gcc-aarch64-linux-gnu python3 python3-pil python3-numpy
#   or clang:       sudo apt install clang lld python3 python3-pil python3-numpy   (set CC="clang --target=aarch64-linux-gnu")
# Usage: sh rg35/build_a64.sh [outdir]
cd "$(dirname "$0")/.." || exit 1
OUT=${1:-rg35/out_a64}
CC=${CC:-aarch64-linux-gnu-gcc}
mkdir -p "$OUT"

# 84x84 sprites = 56 * 3/2: native piece size for the 1280x720 screen
if [ ! -f rg35/sprites.h ] || ! grep -q '#define SPR 84' rg35/sprites.h; then
  SPR_SIZE=84 python3 rg35/gen_sprites.py || exit 1
fi

CF="-O2 -ffreestanding -fno-builtin -nostdlib -fno-stack-protector -fno-pic -fno-unwind-tables -fno-asynchronous-unwind-tables -mgeneral-regs-only -fno-tree-loop-distribute-patterns"
LV='{1,0,250,150},{2,F_ORDER|F_QUIESCE,100,400},{5,F_ORDER|F_QUIESCE|F_FULLEVAL|F_TT|F_KILLER,0,1000},{12,F_ORDER|F_QUIESCE|F_FULLEVAL|F_TT|F_KILLER|F_NULL,0,2500},{30,F_ORDER|F_QUIESCE|F_FULLEVAL|F_TT|F_KILLER|F_NULL,0,2500},{30,F_ORDER|F_QUIESCE|F_FULLEVAL|F_TT|F_KILLER|F_NULL,0,2500}'
for f in rg35/app.c rg35/plat_a64.c rg35/rt64.c megachess.c; do
  b=$(basename $f .c)
  $CC $CF -DMC_FREESTANDING -DMC_TT_BITS=${TT:-22} -DMC_MAXPLY=64 -DMC_MSTACK=4096 -DMC_LEVEL_TABLE="$LV" \
      -Wall -Wno-unused-function -Wno-unused-const-variable -Wno-unknown-warning-option \
      -c $f -o "$OUT/$b.o" || exit 1
done
$CC -static -no-pie -nostdlib -Wl,-z,noexecstack -o "$OUT/megachess" "$OUT"/app.o "$OUT"/plat_a64.o "$OUT"/rt64.o "$OUT"/megachess.o || exit 1
ls -l "$OUT/megachess"
file "$OUT/megachess" 2>/dev/null
