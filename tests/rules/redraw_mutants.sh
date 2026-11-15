#!/bin/sh
# tests/rules/redraw_mutants.sh -- the redraw's mutants (sr_redraw.c's SR_RD_*_TEST switches): each one built and run
# against the two tests, which must kill it: G = redraw_golden (the Mod's 27 oracle goldens + the controls, make
# test), D = the dual chains against the Mod's s7geo.c (check.sh; MOD=<a Mod checkout with s7rd_rule>, else D is '-').
# A mutant that no test kills is a missing case: exit 1.
#
#   MOD=<swos-9697-mod checkout> sh tests/rules/redraw_mutants.sh [CHAINS]   (default 2000)
set -eu
N=${1:-2000}
MOD=${MOD:-}
CC=${CC:-cc}
T=tests/rules
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
C="$CC -std=c99 -O1 -w -Irules -I$T"
dual=0
if [ -n "$MOD" ] && [ -f "$MOD/tools/s7geo.c" ] && grep -q s7rd_rule "$MOD/tools/s7geo.c"; then
    $CC -O1 -w -I$T -DS7GEO_C="\"$MOD/tools/s7geo.c\"" -o "$OUT/rmod" $T/redraw_mod.c
    "$OUT/rmod" "$N" > "$OUT/mod.txt"
    dual=1
fi
bad=""
printf '%-34s %-6s %s\n' mutant golden dual
for m in "SR_RD_STAY_TEST=0 no stability bonus" "SR_RD_KLAT_TEST=9 latitude weight 9" "SR_RD_KLON_TEST=16 longitude weight 16" \
         "SR_RD_TIE_TEST=1 ties taken last" "SR_RD_SEED_TEST=1 arrangement pick +1" "SR_RD_SEED_TEST=2 seed ^ as +" \
         "SR_RD_ALT_TEST=1 no alternation" "SR_RD_TRAVEL_TEST=1 no travel" "SR_RD_TRAVEL_TEST=2 box edges exclusive" \
         "SR_RD_CENT_TEST=1 centroid rounded"; do
    d=${m%% *}; name=${m#* }
    $C -D$d -o "$OUT/g" $T/redraw_golden.c rules/sr_redraw.c
    if "$OUT/g" $T/specs/redraw_golden.txt > "$OUT/g.txt" 2>&1; then g=alive; else g=KILLED; fi
    x=-
    if [ $dual = 1 ]; then
        $C -D$d -o "$OUT/o" $T/redraw_ours.c rules/sr_redraw.c
        "$OUT/o" "$N" > "$OUT/o.txt"
        if cmp -s "$OUT/mod.txt" "$OUT/o.txt"; then x=alive; else x=KILLED; fi
    fi
    printf '%-34s %-6s %s   %s\n' "$d" "$g" "$x" "$name"
    [ "$g" = KILLED ] || [ "$x" = KILLED ] || bad="$bad $d"
done
if [ -n "$bad" ]; then echo "FAIL: mutants no test kills:$bad"; exit 1; fi
echo "PASS: every mutant killed"
