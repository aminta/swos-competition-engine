#!/bin/sh
# tests/slot4/run.sh SWCC -- swcc slot4 (milestone C): the slot-4 windows from swc/1.8 slot4 members, in fport.py's
# --json form. cal.json covers every branch (split weeks, days with the +96 wrap, one day, season end, a stage chain
# past the 255 clamp, supercups early / before / final, the Coppa D's one and two legs, divisions 10+ sorted as
# strings, non-ASCII users, unresolved both forms); cal.expect.json is the Mod's arithmetic (fport.py windows(), as
# the scratch derive.py replays it from the calendar alone). The real worlds: swcc slot4 of every world5tm-* slot4
# = fport --json (104 worlds, 2026-11-14), once the Mod's swc_pack emits it.
set -eu
S=$1; T=tests/slot4; F=0
"$S" slot4 $T/cal.json | cmp -s - $T/cal.expect.json || { echo "FAIL: swcc slot4 of cal.json differs"; F=1; }
"$S" slot4 $T/world.json | cmp -s - $T/cal.expect.json || { echo "FAIL: swcc slot4 of a world spec differs"; F=1; }
n=0
for b in $T/bad/*.json; do
    n=$((n + 1))
    if "$S" slot4 "$b" > /dev/null 2>&1; then echo "FAIL: $b accepted"; F=1; fi
done
[ $F = 0 ] && echo "PASS: swcc slot4, fport's windows from cal.json and a world spec, $n bad slot4 members refused"
exit $F
