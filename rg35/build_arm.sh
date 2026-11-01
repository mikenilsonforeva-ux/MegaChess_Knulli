#!/bin/sh
# Build the RG35XX binary: freestanding static ARMv7 ELF (ARM mode, soft-float, no libc)
cd "$(dirname "$0")/.."
OUT=${1:-rg35/out}
mkdir -p $OUT
CF="--target=armv7a-none-eabi -mcpu=cortex-a9 -marm -mfloat-abi=soft -ffreestanding -fno-builtin -nostdlib -O3 -fno-stack-protector -fno-unwind-tables -fno-asynchronous-unwind-tables -fno-pic"
LV='{1,0,250,150},{2,F_ORDER|F_QUIESCE,100,400},{5,F_ORDER|F_QUIESCE|F_FULLEVAL|F_TT|F_KILLER,0,1000},{12,F_ORDER|F_QUIESCE|F_FULLEVAL|F_TT|F_KILLER|F_NULL,0,2500},{30,F_ORDER|F_QUIESCE|F_FULLEVAL|F_TT|F_KILLER|F_NULL,0,2500},{30,F_ORDER|F_QUIESCE|F_FULLEVAL|F_TT|F_KILLER|F_NULL,0,2500}'
for f in rg35/app.c rg35/plat_arm.c rg35/rt.c megachess.c; do
  b=$(basename $f .c)
  clang $CF -DMC_FREESTANDING -DMC_TT_BITS=${TT:-20} -DMC_MAXPLY=64 -DMC_MSTACK=4096 -DMC_LEVEL_TABLE="$LV" -Wall -Wno-unused-function -Wno-unused-const-variable \
     -c $f -o $OUT/$b.o || exit 1
done
ld.lld -static -nostdlib -Ttext=0x10000 -z noexecstack -o $OUT/megachess $OUT/app.o $OUT/plat_arm.o $OUT/rt.o $OUT/megachess.o || exit 1
llvm-objdump -h $OUT/megachess | grep -E "text|data|bss|rodata"
ls -l $OUT/megachess
