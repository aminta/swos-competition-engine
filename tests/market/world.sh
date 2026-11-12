#!/bin/sh
# The market module on a real world (not in the repo: the Mod's data): oracle v3i writes the snapshot, the tables
# and the goldens (MOD's tools/cpumarket/smw.py), then check.sh compares. Milestone 3: World 2026-27, 20 seasons.
# sh tests/market/world.sh SM_RUN MOD WORLD OUT [SEASONS] [SEEDS] [PROFILES]
set -eu
run=$1
mod=$2
world=$3
out=$4
seasons=${5:-20}
seeds=${6:-1}
profiles=${7:-calm realistic}
mkdir -p "$out/data"
for seed in $seeds; do
    for prof in $profiles; do
        python3 "$mod/tools/cpumarket/smw.py" "$world" "$out/data" --seed "$seed" --profile "$prof" --seasons "$seasons"
    done
done
sh "$(dirname "$0")/check.sh" "$run" "$out/data" "$out/check"
