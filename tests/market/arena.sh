#!/bin/sh
# The arena exhaustion test (MC 13/11): sm_run with an arena of N bytes (SM_RUN_ARENA) below the run's own peak must
# stop cleanly with SM_E_NOMEM (exit 3, "the market off": the exe's path, the market off for the season and restarted
# after), never crash or touch memory past the arena (sanitizers on); with the peak itself the run gives the same
# trace and moves as with a free arena. Modes: one call, slices, the league driver; caps 16, 64, 4096, peak/4, peak/2,
# 3/4 peak, peak - 1, then the peak.
#   sh tests/market/arena.sh build/sm_run tests/market/sample OUTDIR
RUN=$1; S=$2; O=$3
mkdir -p "$O"
export ASAN_OPTIONS=detect_leaks=0
n=0; out=
go() { env $mode "$@" $RUN "$S/world.smw" "$S/tables-calm-s1.smt" calm 1 "$O/m.tsv" "$O/t.tsv" 2> "$O/e.txt"; }
for mode in "SM_RUN_X=0" "SM_RUN_BUDGET=7 SM_RUN_SE_BUDGET=7" "SM_RUN_LEAGUE=none SM_RUN_LG_BUDGET=50"; do
    case $mode in SM_RUN_X*) name="one call";; SM_RUN_BUDGET*) name="slices of 7";; *) name="league driver";; esac
    go || { echo "arena: [$mode] the free run failed"; cat "$O/e.txt"; exit 1; }
    mv "$O/t.tsv" "$O/t0.tsv"; mv "$O/m.tsv" "$O/m0.tsv"
    p=$(grep -o 'arena peak [0-9]*' "$O/e.txt" | cut -d' ' -f3)
    [ -n "$p" ] || { echo "arena: [$mode] no peak"; exit 1; }
    for c in 16 64 4096 $((p / 4)) $((p / 2)) $((p * 3 / 4)) $((p - 1)); do
        go SM_RUN_ARENA=$c; r=$?
        if [ $r != 3 ] || ! grep -q 'SM_E_NOMEM, the arena' "$O/e.txt" || grep -q 'Sanitizer\|runtime error' "$O/e.txt"; then
            echo "arena: [$mode] cap $c (peak $p): exit $r, SM_E_NOMEM + exit 3 wanted"; cat "$O/e.txt"; exit 1
        fi
        n=$((n + 1))
    done
    go SM_RUN_ARENA=$p || { echo "arena: [$mode] with the peak $p: failed"; cat "$O/e.txt"; exit 1; }
    cmp -s "$O/t.tsv" "$O/t0.tsv" && cmp -s "$O/m.tsv" "$O/m0.tsv" || { echo "arena: [$mode] with the peak $p: another trace"; exit 1; }
    out="$out $name $p B;"
done
echo "market (arena exhaustion: $n caps below the peak stop with SM_E_NOMEM, exit 3, no sanitizer report; with the peak = a free arena; peaks:$out)"
