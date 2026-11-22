#!/bin/sh
# The fixture port's levels (rules/swosrules.h SR_PORT_LV_*) against the Mod's own: gplay.c's LV_* enum, taken from
# the checkout (never retyped) and compiled next to the header -- a value moved on either side fails the build.
# MOD=<a Mod checkout> sh tests/rules/port_lv.sh [cc]
set -e
CC=${1:-${CC:-cc}}
G="$MOD/tools/gplay.c"
[ -f "$G" ] || { echo "FAIL: port_lv: no $G"; exit 1; }
OUT=${OUT:-build}; mkdir -p "$OUT"
awk '/^enum \{ LV_BETTER/ { on = 1 } on && /\};/ { sub(/\};.*/, "};"); print; exit } on { print }' "$G" > "$OUT/port_lv_mod.h"
grep -q LV_AWAY_BETTER "$OUT/port_lv_mod.h" || { echo "FAIL: port_lv: gplay.c's LV_ enum not found"; exit 1; }
cat > "$OUT/port_lv.c" <<C
#include "swosrules.h"
#include "port_lv_mod.h"
_Static_assert(SR_PORT_LV_ET_PENS == LV_ET_PENS, "ET_PENS");
_Static_assert(SR_PORT_LV_ET_BETTER == LV_ET_BETTER, "ET_BETTER");
_Static_assert(SR_PORT_LV_PENS == LV_PENS, "PENS");
_Static_assert(SR_PORT_LV_AWAY_PENS == LV_AWAY_PENS, "AWAY_PENS");
_Static_assert(SR_PORT_LV_AWAY_BETTER == LV_AWAY_BETTER, "AWAY_BETTER");
_Static_assert(SR_PORT_LV_DRAW == LV_BETTER, "DRAW: 90 minutes, contest bits 0 (MC 22/11)");
_Static_assert(LV_BETTER < SR_PORT_LV_ET_PENS && LV_BETTER_PTS > SR_PORT_LV_AWAY_BETTER, "the table rules outside");
int main(void) { return 0; }
C
$CC -std=c11 -Wall -Werror -Irules -I"$OUT" -o "$OUT/port_lv" "$OUT/port_lv.c"
echo "PASS: the fixture port's 6 levels = the Mod's gplay.c LV_* ($(sed -n '/^enum { LV_BETTER/=' "$G" | head -1): $G)"
