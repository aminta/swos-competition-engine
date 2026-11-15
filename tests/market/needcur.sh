#!/bin/sh
# Item 3b (MC 15/11 (a)): NAME.MKT saved, read into a fresh world and played on at EVERY slice boundary of windows
# in slices of 1 need (so every need cursor of every buyer), 2 seasons of calm-s1: the moves and the trace must be
# the goldens' first lines (the buyer-unit oracle's), and at least one buyer of >= 10 needs went through all of them.
# sh tests/market/needcur.sh SM_RUN SAMPLE_DIR OUT_DIR
set -eu
run=$1
dir=$2
out=$3
mkdir -p "$out"
SM_RUN_MKT_TEST=1 SM_RUN_MKT_EVERY=1 SM_RUN_BUDGET=1 "$run" "$dir/world.smw" "$dir/tables-calm-s1.smt" calm 1 \
    "$out/moves.tsv" "$out/trace.tsv" 2 2>"$out/log.txt" || { cat "$out/log.txt"; exit 1; }
n=$(wc -l < "$out/moves.tsv" | tr -d ' ')
t=$(wc -l < "$out/trace.tsv" | tr -d ' ')
gunzip -c "$dir/golden-moves-calm-s1.tsv.gz" | head -n "$n" | cmp -s - "$out/moves.tsv" || { echo "needcur: the moves differ"; exit 1; }
head -n "$t" "$dir/golden-trace-calm-s1.tsv" | cmp -s - "$out/trace.tsv" || { echo "needcur: the trace differs"; exit 1; }
b=$(sed -n 's/^sm_run: needs: \([0-9]*\) buyers of >= 10 needs.*/\1/p' "$out/log.txt")
r=$(sed -n 's/^sm_run: mkt round trips \([0-9]*\).*/\1/p' "$out/log.txt")
[ -n "$b" ] && [ "$b" -gt 0 ] || { echo "needcur: no buyer of >= 10 needs saved at every cursor"; exit 1; }
echo "market need cursors (NAME.MKT at every need of every buyer, 2 seasons, $r round trips; $b buyers of >= 10 needs at every cursor): moves + trace = the goldens"
