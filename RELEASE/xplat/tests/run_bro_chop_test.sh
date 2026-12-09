#!/bin/bash
# [waw-decomp/bro1-native1] 2026-12-01 run_bro_chop_test.sh GEN XBE OUTDIR [MILLIONS] (env OLD_FAST_SINCOS): builds and runs bro_chop_native_test
# (see that file). GEN: the generated C of the game (lift9s/gen); XBE: the player's default.xbe.
set -eu
GEN=$1; XBE=$2; OUT=$3; M=${4:-1}
HERE=$(cd "$(dirname "$0")" && pwd); TREE=$(cd "$HERE/../.." && pwd)
mkdir -p "$OUT"
{
  echo '#define RECOMP_GENERATED_CODE'; echo '#include "recomp_funcs.h"'; echo '#include <math.h>'
  for p in "0014 000A06E0" "0014 000A6250" "0007 00049CD0" "0006 00044EE0"; do
    set -- $p; awk "/^void sub_$2_lifted\\(void\\)\$/,/^}/" "$GEN/recomp_$1.c"
  done
} > "$OUT/lifted_chop.c"
CC=${CC:-cc}
$CC -O1 -w -ffp-contract=off -fno-strict-aliasing -I"$GEN" -c "$OUT/lifted_chop.c" -o "$OUT/lifted_chop.o"
$CC -O2 -Wall -Wno-unused-function -ffp-contract=off -I"$GEN" -I"$TREE/xplat/include" -I"$TREE/bro/src/runtime" \
    -c "$TREE/bro/src/runtime/bro_chop_wrappers.c" -o "$OUT/bro_chop_wrappers.o"
$CC -O2 -Wall -Wno-unused-function -Wno-strict-aliasing -ffp-contract=off -I"$GEN" -I"$TREE/bro/src/runtime" \
    -c "$HERE/bro_chop_native_test.c" -o "$OUT/test.o"
# OLD_FAST_SINCOS: the pre-native bro_fast_sincos.c (MXCSR switch), the reference; it is no longer in the tree after
# the native one landed, so the caller names a saved copy of it
OLD=${OLD_FAST_SINCOS:?set OLD_FAST_SINCOS to the pre-native bro_fast_sincos.c}
$CC -O2 -w -ffp-contract=off -I"$GEN" -Dbro_fast_sincos=old_bro_fast_sincos -c "$OLD" \
    -o "$OUT/old_fast_sincos.o"
$CC -O2 -Wall -Wno-unused-function -ffp-contract=off -I"$GEN" -I"$TREE/xplat/include" -I"$TREE/bro/src/runtime" \
    -c "$TREE/bro/src/runtime/bro_fast_sincos.c" -o "$OUT/new_fast_sincos.o"
$CC "$OUT/test.o" "$OUT/old_fast_sincos.o" "$OUT/new_fast_sincos.o" "$OUT/bro_chop_wrappers.o" "$OUT/lifted_chop.o" -lm -o "$OUT/bro_chop_native_test"
"$OUT/bro_chop_native_test" "$XBE" "$M"
