#!/bin/sh
# tests/rules/check.sh -- the rules library against the SWOS 96/97 Mod's own C: both over the
# same random seasons, every result compared (docs/rules-library.md, "Tests").
#
#   MOD=<a swos-9697-mod checkout> sh tests/rules/check.sh [SEASONS]    (default 20000)
#
# The Mod's tools/*.c are built as they are; skipped (exit 0) without a checkout.
set -eu
N=${1:-20000}
MOD=${MOD:-}
CC=${CC:-cc}
if [ -z "$MOD" ] || [ ! -f "$MOD/tools/dplay.c" ]; then
    echo "SKIP: tests/rules/check.sh needs MOD=<a swos-9697-mod checkout>"
    exit 0
fi
T=tests/rules
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
C="$CC -O1 -w"
# The Mod's own C, built as it is -- with its automatic variables given a value where the compiler
# can: the Mod 4.0.5's per-play-off seed (gplay.c gp_season, rc19) reads club[i] of an entrant that
# failed its check and never set it (San Marino's 'europe' entrants past its 6 clubs), which here
# was a random address -- a crash, once in a few runs. Pattern-filled it is negative, i.e. what the
# library does (no club). Reported to the Mod (2026-11-01).
MC="$C"
if echo 'int main(void){return 0;}' | $CC -ftrivial-auto-var-init=pattern -x c -o /dev/null - 2>/dev/null; then
    MC="$C -ftrivial-auto-var-init=pattern"
fi

# The Italian rules (sr_italy = dplay.c dp_season): Serie B and Serie C's play-offs, play-outs.
$MC -DDPLAY_C="\"$MOD/tools/dplay.c\"" -o "$OUT/italy_mod" $T/italy_mod.c
$C -Irules -o "$OUT/italy_ours" $T/italy_ours.c rules/sr_dplay.c rules/sr_check.c
"$OUT/italy_mod" "$N" > "$OUT/italy_mod.txt"
"$OUT/italy_ours" "$N" > "$OUT/italy_ours.txt"
if cmp -s "$OUT/italy_mod.txt" "$OUT/italy_ours.txt"; then
    echo "PASS: the Italian rules, $N seasons, $(awk '{ m += NF - 1 } END { print m }' "$OUT/italy_ours.txt") moves, every one the Mod's"
else
    echo "FAIL: the Italian rules: the first season that differs (Mod, then the library):"
    diff "$OUT/italy_mod.txt" "$OUT/italy_ours.txt" | head -4
    exit 1
fi

# The season end (sr_italy, then sr_knockouts = gplay.c gp_season, whole): Italy 2026-27 first --
# both steps, every move, result, stage title and SEASON WINNERS page --, then every pack's
# knockouts (tests/rules/specs: the Mod's compile_spec bytes of each World 2026-27 league, no
# names) over random tables of that league's shape, its stage tables given.
$MC -DDPLAY_C="\"$MOD/tools/dplay.c\"" -c -o "$OUT/kmod_dp.o" $T/knockouts_mod_dp.c
# (4.2: a decider's follow-up played - gplay.c then_dec = sr_club_then - when the Mod has it)
KTH=$(grep -q 'then_dec(' "$MOD/tools/gplay.c" && echo -DKO_THEN=1 || echo -DKO_THEN=0)
$MC $KTH -DGPLAY_C="\"$MOD/tools/gplay.c\"" -c -o "$OUT/kmod_gp.o" $T/knockouts_mod_gp.c
$C -o "$OUT/kmod" $T/knockouts_mod.c "$OUT/kmod_dp.o" "$OUT/kmod_gp.o"
$C $KTH -Irules -o "$OUT/kours" $T/knockouts_ours.c rules/sr_dplay.c rules/sr_gplay.c rules/sr_check.c
"$OUT/kmod" $T/specs/ita.spec "$N" > "$OUT/k_mod.txt"
"$OUT/kours" $T/specs/ita.spec "$N" > "$OUT/k_ours.txt"
if cmp -s "$OUT/k_mod.txt" "$OUT/k_ours.txt"; then
    echo "PASS: Italy's season end, $N seasons, $(awk '{ m += NF - 1 } END { print m }' "$OUT/k_ours.txt") moves and results, every one the Mod's"
else
    echo "FAIL: Italy's season end: the first season that differs (Mod, then the library):"
    diff "$OUT/k_mod.txt" "$OUT/k_ours.txt" | head -4
    exit 1
fi
# 42-s3shape: Serie B / C's play-offs as data (tests/rules/specs/ita_s3.spec: the Mod rule's cup place; ita_s3r: the
# real C.U. 209/A rule, the finalist given) -- the codes gplay.c has from 4.2: kind | 40h, levels 6 / 7, entrant 9.
if grep -q GP_CUPF "$MOD/tools/gplay.c"; then
    $MC -DKO_S3=1 -DGPLAY_C="\"$MOD/tools/gplay.c\"" -c -o "$OUT/s3_gp.o" $T/knockouts_mod_gp.c
    $C -DKO_S3=1 -o "$OUT/s3mod" $T/knockouts_mod.c "$OUT/kmod_dp.o" "$OUT/s3_gp.o"
    for v in ita_s3 ita_s3r; do
        KO_CUPF=1 "$OUT/s3mod" "$T/specs/$v.spec" "$N" > "$OUT/s3_mod.txt"
        KO_CUPF=1 "$OUT/kours" "$T/specs/$v.spec" "$N" > "$OUT/s3_ours.txt"
        cmp -s "$OUT/s3_mod.txt" "$OUT/s3_ours.txt" || { echo "FAIL: $v (Serie B / C play-offs as data)"; diff "$OUT/s3_mod.txt" "$OUT/s3_ours.txt" | head -4; exit 1; }
    done
    python3 -I - "$MOD/tools" "$T/specs" <<'PY' || { echo "FAIL: the Mod's compile_spec (ita_s3.json) is not ita_s3 / ita_s3r.spec"; exit 1; }
import json, sys
sys.path.insert(0, sys.argv[1])
import gplay
pos = json.load(open(sys.argv[2] + '/ita_s3.json'))
for f, real in (('ita_s3', False), ('ita_s3r', True)):
    pos[2]['entrants'][-1]['cup_place']['real'] = real
    if bytes(gplay.compile_spec(pos, 14)) != open('%s/%s.spec' % (sys.argv[2], f), 'rb').read():
        sys.exit(1)
PY
    echo "PASS: Serie B / C play-offs as data (ita_s3, ita_s3r: the real cup rule; the Mod's compile_spec of ita_s3.json the same bytes), $N seasons each: every move and result the Mod's"
    # ... and written in swc (tests/specs/ok/v14_ita_playoffs.json): swcc/swc_gplay.py's play-offs, the Mod's
    # compile_spec of them = ita_s3 / ita_s3r.spec byte for byte
    $CC -O1 -w -DSWCC_DEFAULT_PROFILE="\"$PWD/profiles/swos9697.json\"" -o "$OUT/swcc" swcc/swcc.c swcc/json.c swcc/slot4.c rules/sr_port.c swcc/swcc_main.c format/swc_format.c
    python3 -I $T/s3swc.py "$OUT/swcc" "$MOD/tools" || exit 1
else
    echo "SKIP: Serie B / C play-offs as data (this Mod's gplay.c has no 4.2 s3shape codes)"
fi
PN=$((N / 10)); np=0; bad=""
while read -r code shape; do
    "$OUT/kmod" "$T/specs/$code.spec" "$PN" "$shape" ko > "$OUT/p_mod.txt"
    "$OUT/kours" "$T/specs/$code.spec" "$PN" "$shape" ko > "$OUT/p_ours.txt"
    cat "$OUT/p_ours.txt" >> "$OUT/p_all.txt"
    if cmp -s "$OUT/p_mod.txt" "$OUT/p_ours.txt"; then np=$((np + 1)); else
        bad="$bad $code"
        [ -n "${VERBOSE:-}" ] && { echo "  $code ($shape):"; diff "$OUT/p_mod.txt" "$OUT/p_ours.txt" | head -3; }
    fi
done < $T/specs/shapes.txt
if [ -z "$bad" ]; then
    echo "PASS: every pack's knockouts ($np leagues), $PN seasons each: every move, champion, stage title and SEASON WINNERS page the Mod's; the career club's contest built as its ko_build ($(grep -o "K[0-9]*:" "$OUT"/p_all.txt | wc -l) contests, their round-1 ties simulated at the build), every club's play-off chosen as its gp_need"
else
    echo "FAIL: the knockouts of$bad differ from the Mod's ($np equal; VERBOSE=1 for the first seasons)"
    exit 1
fi

# The season-end preview (gplay.c GP_PRE, 4.0.5 rc19): before each season end, the same knockouts
# previewed -- play-off 0 the career club's own every other season --: moves, titles and the
# SEASON WINNERS entries it appends, Italy and every pack.
KO_PRE=1 "$OUT/kmod" $T/specs/ita.spec "$N" > "$OUT/pre_mod.txt"
KO_PRE=1 "$OUT/kours" $T/specs/ita.spec "$N" > "$OUT/pre_ours.txt"
cmp -s "$OUT/pre_mod.txt" "$OUT/pre_ours.txt" || { echo "FAIL: Italy's season-end preview"; diff "$OUT/pre_mod.txt" "$OUT/pre_ours.txt" | head -4; exit 1; }
while read -r code shape; do
    KO_PRE=1 "$OUT/kmod" "$T/specs/$code.spec" "$PN" "$shape" > "$OUT/pre_mod.txt"
    KO_PRE=1 "$OUT/kours" "$T/specs/$code.spec" "$PN" "$shape" > "$OUT/pre_ours.txt"
    cmp -s "$OUT/pre_mod.txt" "$OUT/pre_ours.txt" || { echo "FAIL: $code's season-end preview"; exit 1; }
done < $T/specs/shapes.txt
echo "PASS: the season-end preview, Italy ($N seasons) and every pack ($PN each): the Mod's"

# B teams as play-off entrants (gplay.c place_club / sec_inelig): tables.h's two B teams and their
# first teams at random places (-DKO_BT), passed over by place unless they may play play-offs and go
# up -- Italy's levels on Italy's knockouts, a level per division on every pack's (the contests too:
# the Mod given the tables the game has then, its club's divisions only); three settings each:
# play-offs allowed no higher than level 1, not allowed, allowed at any level.
nbt=0
for lv in 2 1; do
    for v in "1 1" "255 0" "255 1"; do
        set -- $v
        D="-DKO_BT=$lv -DKO_BT_TOP=$1 -DKO_BT_FLAGS=$2"
        $MC $D -DDPLAY_C="\"$MOD/tools/dplay.c\"" -c -o "$OUT/bt_dp.o" $T/knockouts_mod_dp.c
        $MC $D -DGPLAY_C="\"$MOD/tools/gplay.c\"" -c -o "$OUT/bt_gp.o" $T/knockouts_mod_gp.c
        $C $D -o "$OUT/btmod" $T/knockouts_mod.c "$OUT/bt_dp.o" "$OUT/bt_gp.o"
        $C $D -Irules -o "$OUT/btours" $T/knockouts_ours.c rules/sr_dplay.c rules/sr_gplay.c rules/sr_check.c
        if [ $lv = 2 ]; then
            "$OUT/btmod" $T/specs/ita.spec "$PN" > "$OUT/bt_mod.txt"
            "$OUT/btours" $T/specs/ita.spec "$PN" > "$OUT/bt_ours.txt"
            cmp -s "$OUT/bt_mod.txt" "$OUT/bt_ours.txt" || { echo "FAIL: B teams in Italy's knockouts (top $1, flags $2)"; exit 1; }
            nbt=$((nbt + 1))
        else
            while read -r code shape; do
                "$OUT/btmod" "$T/specs/$code.spec" "$PN" "$shape" ko > "$OUT/bt_mod.txt"
                "$OUT/btours" "$T/specs/$code.spec" "$PN" "$shape" ko > "$OUT/bt_ours.txt"
                cmp -s "$OUT/bt_mod.txt" "$OUT/bt_ours.txt" || { echo "FAIL: B teams in $code's knockouts (top $1, flags $2)"; exit 1; }
                nbt=$((nbt + 1))
            done < $T/specs/shapes.txt
        fi
    done
done
echo "PASS: B teams as play-off entrants, $nbt leagues and settings, $PN seasons each: every move, result and contest the Mod's"

# The season's moves and the B-team rules (sr_final_moves, sr_b_teams = gplay.c sec_post): built
# cases, then random ones against the Mod's sec_post -- Italy (levels of groups) and the other
# countries with B teams (Spain, Germany, the Netherlands, Portugal).
$MC -DGPLAY_C="\"$MOD/tools/gplay.c\"" -o "$OUT/bmod" $T/bteams_mod.c
$C -Irules -o "$OUT/bours" $T/bteams_ours.c rules/sr_post.c rules/sr_check.c
"$OUT/bours" || exit 1
"$OUT/bmod" "$N" > "$OUT/b_mod.txt"
"$OUT/bours" random "$N" > "$OUT/b_ours.txt" 2> "$OUT/b.log"
if cmp -s "$OUT/b_mod.txt" "$OUT/b_ours.txt"; then
    echo "PASS: B teams, $N cases in each of Italy, Spain, Germany, the Netherlands, Portugal ($(cut -d' ' -f1 "$OUT/b.log") changed by the rules), every move the Mod's"
else
    echo "FAIL: B teams: the first case that differs (Mod, then the library):"
    diff "$OUT/b_mod.txt" "$OUT/b_ours.txt" | head -4
    exit 1
fi

# A cup's clubs from the second season on (sr_cup_entrants = gplay.c cf_build, CF_SEED 1 as
# released): Italy 2026-27's two cups over random moves, last season's places and career clubs.
$MC -DCF_SEED=1 -DGPLAY_C="\"$MOD/tools/gplay.c\"" -o "$OUT/cmod" $T/cups_mod.c
$C -Irules -o "$OUT/cours" $T/cups_ours.c rules/sr_cups.c rules/sr_check.c
"$OUT/cmod" "$N" > "$OUT/c_mod.txt"
"$OUT/cours" "$N" > "$OUT/c_ours.txt"
if cmp -s "$OUT/c_mod.txt" "$OUT/c_ours.txt"; then
    echo "PASS: cups, $N seasons, both cups' clubs the Mod's"
else
    echo "FAIL: cups: the first season that differs (Mod, then the library):"
    diff "$OUT/c_mod.txt" "$OUT/c_ours.txt" | head -4
    exit 1
fi

# The parallel groups (sr_pg_season = gplay.c pg_season, 4.0.5's two choices of group): each league
# with groups (tests/rules/specs/<code>.pg: the Mod's pgroups.table_bytes) over random season ends --
# the clubs coming back from below on odd seasons, every fourth season all of one area --, every
# club placed in the Mod's group.
$MC -I$T -DGPLAY_C="\"$MOD/tools/gplay.c\"" -o "$OUT/gmod" $T/groups_mod.c
$C -Irules -I$T -o "$OUT/gours" $T/groups_ours.c rules/sr_groups.c
GN=$((N / 10)); bad=""
for code in $(cat $T/specs/groups.txt); do
    "$OUT/gmod" $T/specs/$code.pg $T/specs/$code.pr "$GN" > "$OUT/g_mod.txt"
    "$OUT/gours" $T/specs/$code.pg $T/specs/$code.pr "$GN" > "$OUT/g_ours.txt"
    cmp -s "$OUT/g_mod.txt" "$OUT/g_ours.txt" || bad="$bad $code"
done
if [ -z "$bad" ]; then
    echo "PASS: the parallel groups ($(tr '\n' ' ' < $T/specs/groups.txt| sed 's/ $//')), $GN season ends each: every club placed as the Mod's pg_season places it"
else
    echo "FAIL: the parallel groups of$bad differ from the Mod's pg_season"
    exit 1
fi

# The Coppa Italia Serie D's later seasons (sr_cupd_make = gplay.c cd_rank, cd_season, cd_make):
# random season ends of Italy 2026-27 (moves, Serie D's tables, the pool's arrivals), each later
# season's preliminary round and first round of 64.
$MC -DGPLAY_C="\"$MOD/tools/gplay.c\"" -o "$OUT/dmod" $T/cupd_mod.c
$C -Irules -o "$OUT/dours" $T/cupd_ours.c rules/sr_cupd.c rules/sr_check.c
"$OUT/dmod" "$N" > "$OUT/d_mod.txt"
"$OUT/dours" "$N" > "$OUT/d_ours.txt"
if cmp -s "$OUT/d_mod.txt" "$OUT/d_ours.txt"; then
    echo "PASS: the Coppa Italia Serie D, $N later seasons, every first two rounds the Mod's"
else
    echo "FAIL: the Coppa Italia Serie D: the first season that differs (Mod, then the library):"
    diff "$OUT/d_mod.txt" "$OUT/d_ours.txt" | head -4 | cut -c1-200
    exit 1
fi

# S4 aggregate_table: a fixture stage's end (sr_stage_end = gplay.c gp_stage): random stage ends into one bank --
# tables 0..3 (and refused ones), annual or not, clubs from a wider pool, now and then a club twice or sums past
# 65535 -- the bank after each, whole. Also as the Mod's GPLAY_FORCE=3 test builds (the career club moved).
SP="-DGP_SPST=0 -DGP_SPGRP=0 -DGP_SPPRE=0 -DGP_SPMAGIC=0"   # (split's DIY offsets: unused by gp_stage)
for F in 0 3; do
    $MC -I$T -DGP_FORCE=$F $SP -DGPLAY_C="\"$MOD/tools/gplay.c\"" -o "$OUT/smod" $T/stage_mod.c
    $C -I$T -Irules -DGP_FORCE=$F -o "$OUT/sours" $T/stage_ours.c rules/sr_gplay.c rules/sr_dplay.c rules/sr_check.c
    "$OUT/smod" "$N" > "$OUT/s_mod.txt"
    "$OUT/sours" "$N" > "$OUT/s_ours.txt"
    if cmp -s "$OUT/s_mod.txt" "$OUT/s_ours.txt"; then
        echo "PASS: the stage tables and the annual table (force $F), $N cases, $(wc -l < "$OUT/s_mod.txt" | tr -d ' ') stage ends the Mod's gp_stage"
    else
        echo "FAIL: the stage tables (force $F): the first stage end that differs (Mod, then the library):"
        diff "$OUT/s_mod.txt" "$OUT/s_ours.txt" | head -4 | cut -c1-200
        exit 1
    fi
done

# 4.2 (RC3 world_title_mlt): a played title play-off keeps its own final (gplay.c GP_IN.pl_fw / pl_fl, the library's
# host played_title), though the season end's re-run seeds it otherwise -- Malta's decider, the Final Four seasons.
if grep -q pl_fw "$MOD/tools/gplay.c"; then
    $MC -DGPLAY_C="\"$MOD/tools/gplay.c\"" -DKO_PLF -c -o "$OUT/tmod_gp.o" $T/knockouts_mod_gp.c
    $C -o "$OUT/tmod" $T/title_played.c "$OUT/tmod_gp.o"
    $C -Irules -o "$OUT/tours" $T/title_played_ours.c rules/sr_dplay.c rules/sr_gplay.c rules/sr_check.c
    TN=$((N / 10))
    "$OUT/tmod" $T/specs/mlt.spec 6 "$TN" > "$OUT/t_mod.txt" 2> "$OUT/t_mod.err" || { cat "$OUT/t_mod.err"; exit 1; }
    "$OUT/tours" $T/specs/mlt.spec 6 "$TN" > "$OUT/t_ours.txt"
    if cmp -s "$OUT/t_mod.txt" "$OUT/t_ours.txt"; then
        echo "$(cat "$OUT/t_mod.err"), the library's the same"
    else
        echo "FAIL: a played title play-off: the library's title differs from the Mod's"
        diff "$OUT/t_mod.txt" "$OUT/t_ours.txt" | head -4
        exit 1
    fi
else
    echo "SKIP: a played title play-off's own final (this Mod checkout's gplay.c has no GP_IN.pl_fw: before 4.2)"
fi

# S4: every mid-season split of the career worlds (sr_split_entry = the Mod's split.py entry(), the SP_TAB entry the
# exe gets), byte for byte, through the Mod's mkseason.splits() on each world's packs (tests/rules/s4split.py).
# Needs the Mod's orig/ITALIAN.EXE (the pair tables) and a world: WORLDS (directories), default world5tm-h2 (~20 s a
# world; all 18 world5tm-* the Mod accepts passed, 2026-11-14).
# S4MOD: a checkout that has them, when MOD (a worktree) has not.
S4MOD=${S4MOD:-$MOD}
WORLDS=${WORLDS:-$(ls -d "$S4MOD"/internal/world2526/world5tm-h2 2>/dev/null || true)}
if [ -f "$S4MOD/tools/split.py" ] && [ -f "$S4MOD/orig/ITALIAN.EXE" ] && [ -n "$WORLDS" ]; then
    $C -Irules -o "$OUT/s4split" $T/s4split.c rules/sr_split.c
    for w in $WORLDS; do
        [ -d "$w" ] || continue
        if ! python3 -I $T/s4split.py "$S4MOD" "$w" > "$OUT/s4.txt" 2> "$OUT/s4.err"; then
            echo "SKIP: S4 split on $(basename "$w") (the Mod's mkseason refuses this world: $(tail -1 "$OUT/s4.err" | cut -c1-120))"
            continue
        fi
        r=0; "$OUT/s4split" "$OUT/s4.txt" > "$OUT/s4.res" || r=1
        sed "s|^|$(basename "$w"): |" "$OUT/s4.res"
        [ $r = 0 ] || exit 1
    done
else
    echo "SKIP: S4 split (needs the Mod's tools/split.py, orig/ITALIAN.EXE and a world: WORLDS=<world dirs>)"
fi
# S4 (b) 5, swc/1.9: the same splits and Argentina's promedio through a compiled spec -- the Mod's pack data ->
# tests/rules/s4emit.py (swc/1.9 JSON) -> swcc -> .SWC -> sr_split_from_swc / sr_average_from_swc -- against split.py's
# entry() (s4split.py --callbacks) and the Mod's kind-7 bytes and GP_PROM_TAB (s4avgswc.py). Every world in WORLDS
# (2026-11-14, all buildable world5tm-*: 3324 / 3324 divisions, 99 / 99 promedios). A world with no split or no
# promedio reports SKIP for it, never PASS. split.CALLBACKS is filled as mkseason meets the routines: the world's own.
if [ -f "$S4MOD/tools/split.py" ] && [ -f "$S4MOD/orig/ITALIAN.EXE" ] && [ -n "$WORLDS" ]; then
    $C -DSWCC_DEFAULT_PROFILE="\"$PWD/profiles/swos9697.json\"" -o "$OUT/swcc19" swcc/swcc.c swcc/json.c swcc/slot4.c \
        rules/sr_port.c swcc/swcc_main.c format/swc_format.c || exit 1
    $C -Irules -Iformat -o "$OUT/s4swc" $T/s4swc.c rules/sr_swc.c rules/sr_split.c format/swc_format.c || exit 1
    $C -Irules -Iformat -o "$OUT/s4avgswc" $T/s4avgswc.c rules/sr_swc.c rules/sr_split.c format/swc_format.c || exit 1
    for w in $WORLDS; do
        [ -d "$w" ] || continue
        b=$(basename "$w"); e="$OUT/s4e-$b"
        if ! python3 -I $T/s4split.py "$S4MOD" "$w" --callbacks > "$OUT/s4c.txt" 2> "$OUT/s4.err"; then
            echo "SKIP: S4 swc/1.9 on $b (the Mod's mkseason refuses this world: $(tail -1 "$OUT/s4.err" | cut -c1-120))"
            continue
        fi
        python3 -I $T/s4emit.py "$S4MOD" "$w" "$e" > /dev/null 2> "$OUT/s4.err" || { echo "FAIL: s4emit.py on $b"; tail -3 "$OUT/s4.err"; exit 1; }
        for j in "$e"/*.json; do
            [ -f "$j" ] || continue
            "$OUT/swcc19" compile "$j" -o "${j%.json}.swc" > /dev/null || { echo "FAIL: swcc refuses $j"; exit 1; }
        done
        r=0; "$OUT/s4swc" "$OUT/s4c.txt" "$e" > "$OUT/s4.res" || r=1
        sed "s|^|$b: |" "$OUT/s4.res"
        [ $r = 0 ] || exit 1
        python3 -I $T/s4avgswc.py "$S4MOD" "$w" "$e" > "$OUT/s4a.txt" 2> "$OUT/s4.err" || { echo "FAIL: s4avgswc.py on $b"; tail -3 "$OUT/s4.err"; exit 1; }
        r=0; "$OUT/s4avgswc" "$e" "$OUT/s4a.txt" > "$OUT/s4.res" || r=1
        sed "s|^|$b: |" "$OUT/s4.res"
        [ $r = 0 ] || exit 1
    done
else
    echo "SKIP: S4 swc/1.9 (needs the Mod's tools/split.py, orig/ITALIAN.EXE and a world: WORLDS=<world dirs>)"
fi
# 4.2: the fixture port's levels are gplay.c's LV_* (the slot-4 contest byte's), from this checkout, never retyped
OUT="$OUT" MOD="$MOD" sh $T/port_lv.sh "$CC"
