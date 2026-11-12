#!/bin/sh
# The market module against oracle v3i's goldens: sm_run SAMPLE_DIR's world on every tables-<profile>-s<seed>.smt,
# then the trace (hashes after every step) and the moves, byte for byte; the first difference is reported.
# tables-h-<tag>.smt: the same run with oracle_i.TestHuman's moves (human-<tag>.tsv, SM_RUN_HUMAN) against
# golden-h-*. SM_RUN_BUDGET (sm_run) applies to every run.
# sh tests/market/check.sh SM_RUN SAMPLE_DIR OUT_DIR
set -eu
run=$1
dir=$2
out=$3
mkdir -p "$out"
fail=0
n=0
for t in "$dir"/tables-*.smt; do
    tag=${t##*/tables-}
    tag=${tag%.smt}
    base=${tag#h-}
    prof=${base%-s*}
    seed=${base##*-s}
    g=""                                         # tables-h-<tag>: the run with oracle_i.TestHuman's moves
    hum=""
    if [ "$tag" != "$base" ]; then g=h-; hum=$dir/human-$base.tsv; fi
    if ! SM_RUN_HUMAN=$hum "$run" "$dir/world.smw" "$t" "$prof" "$seed" "$out/moves-$tag.tsv" "$out/trace-$tag.tsv" 2>"$out/log-$tag.txt"; then
        echo "market $tag: sm_run failed"
        cat "$out/log-$tag.txt"
        fail=1
        continue
    fi
    if [ -f "$dir/golden-${g}moves-$base.tsv" ]; then
        cp "$dir/golden-${g}moves-$base.tsv" "$out/golden-moves-$tag.tsv"
    else
        gunzip -c "$dir/golden-${g}moves-$base.tsv.gz" > "$out/golden-moves-$tag.tsv"
    fi
    ok=1
    for k in trace moves; do
        if [ "$k" = trace ]; then gf=$dir/golden-${g}trace-$base.tsv; else gf=$out/golden-moves-$tag.tsv; fi
        if ! cmp -s "$gf" "$out/$k-$tag.tsv"; then
            line=$(cmp "$gf" "$out/$k-$tag.tsv" 2>&1 | sed -n 's/.* line \([0-9]*\).*/\1/p')
            echo "market $tag: $k differs from line ${line:-?} (golden, then C):"
            if [ -n "$line" ]; then
                sed -n "${line}p" "$gf"
                sed -n "${line}p" "$out/$k-$tag.tsv"
            fi
            ok=0
            fail=1
        fi
    done
    if [ "$ok" = 1 ]; then
        n=$((n + 1))
        echo "market $tag: $(wc -l < "$out/moves-$tag.tsv" | tr -d ' ') moves, $(wc -l < "$out/trace-$tag.tsv" | tr -d ' ') hashes: exact ($(sed 's/^sm_run: //' "$out/log-$tag.txt"))"
    fi
done
if [ "$fail" = 0 ]; then echo "market: $n runs exact (oracle v3i; h-: with its test human's moves between the buyers)"; fi
exit $fail
