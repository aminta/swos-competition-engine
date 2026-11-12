#!/bin/sh
# The market's 486 bench in DOSBox-X: DIR holds BENCH.COM, BENCH.BIN (make market-dos) and STATE.BIN, EXPECT.TXT
# (sm_run SM_RUN_DUMP=S:DIR). Runs at fixed cycles (default 26800: the usual DOSBox equivalent of a 486DX2-66, core
# normal, cputype 486), then checks the payload's moves and hashes against EXPECT.TXT and prints its times.
# sh tests/market/dos/run.sh DIR [CYCLES] [DOSBOX]
set -eu
dir=$1
cycles=${2:-26800}
dosbox=${3:-/Applications/dosbox-x.app/Contents/MacOS/dosbox-x}
cd "$dir"
rm -f OUT.TXT
cat > bench.conf <<EOF
[sdl]
output=surface
[dosbox]
machine=svga_s3
memsize=64
[cpu]
core=normal
cputype=486
cycles=fixed $cycles
[dos]
ems=false
xms=true
umb=false
[mixer]
nosound=true
[autoexec]
mount c .
c:
BENCH.COM > OUT.TXT
exit
EOF
"$dosbox" -conf bench.conf -fastlaunch -time-limit 1800 >dosbox.log 2>&1 || true
if [ ! -s OUT.TXT ]; then echo "market dos: BENCH.COM wrote nothing (see $dir/dosbox.log)"; exit 1; fi
tr -d '\r' < OUT.TXT > result.txt
cat result.txt
fail=0
while read -r step moves hp hc; do
    got=$(awk -v s="$step" '$1 == s { print $2, $3, $4 }' result.txt)
    if [ "$got" != "$moves $hp $hc" ]; then echo "market dos: $step differs: want $moves $hp $hc, got ${got:-nothing}"; fail=1; fi
done < EXPECT.TXT
while read -r tag phase b moves hp hc rest; do  # every step in slices: the one call's moves and hashes
    [ "$tag" = slices ] || continue
    want=$(awk -v s="$phase" '$1 == s { print $2, $3, $4 }' EXPECT.TXT)
    if [ "$moves $hp $hc" != "$want" ]; then echo "market dos: $phase in slices of $b differs: want $want, got $moves $hp $hc"; fail=1; fi
done < result.txt
grep -q '^slices ' result.txt || { echo "market dos: no slices line"; fail=1; }
if [ "$fail" = 0 ]; then echo "market dos: exact (cycles=fixed $cycles)"; fi
exit $fail
