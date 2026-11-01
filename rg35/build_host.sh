#!/bin/sh
# host test build of the RG35XX app (x86), usage: sh rg35/build_host.sh
cd "$(dirname "$0")/.."
clang -O2 -g $HOSTX -Wall -Wno-unused-function -Wno-unused-const-variable -DMC_TT_BITS=18 -DMC_MAXPLY=64 -DMC_MSTACK=4096 \
  -DMC_LEVEL_TABLE='{1,0,250,150},{2,F_ORDER|F_QUIESCE,100,400},{5,F_ORDER|F_QUIESCE|F_FULLEVAL|F_TT|F_KILLER,0,1000},{12,F_ORDER|F_QUIESCE|F_FULLEVAL|F_TT|F_KILLER|F_NULL,0,2500},{30,F_ORDER|F_QUIESCE|F_FULLEVAL|F_TT|F_KILLER|F_NULL,0,2500},{30,F_ORDER|F_QUIESCE|F_FULLEVAL|F_TT|F_KILLER|F_NULL,0,2500}' \
  rg35/app.c rg35/plat_host.c megachess.c -o ${OUTBIN:-/tmp/w/rg_host} 2>&1 | head -40
