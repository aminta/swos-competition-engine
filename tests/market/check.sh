#!/bin/sh
# The market module against oracle v3i's goldens: sm_run SAMPLE_DIR's world on every tables-<profile>-s<seed>.smt,
# then the trace (hashes after every step) and the moves, byte for byte; the first difference is reported.
# tables-h-<tag>.smt: the same run with oracle_i.TestHuman's moves (human-<tag>.tsv, SM_RUN_HUMAN) against
# golden-h-*; tables-h2-: TestHuman2 (the exe's week rule, contested buys: the human always wins), human2-,
# golden-h2-. tables-l-<tag>: the league driver (SM_RUN_LEAGUE = league-<tag>.txt, the host's countries) plays the
# other leagues; its tables + the host's must equal the file (oracle_i.SeasonI), then golden-l-. tables-f-<tag>: the
# career option ageing NO (SM_RUN_FROZEN=1), golden-f-; tables-fh2-: the same with TestHuman2 (humanf2-), golden-fh2-.
# tables-hb-<tag>: TestHumanB (the human's B team, SmWorld.human2: call-ups by sm_note_move, replacements by
# sm_note_new; humanb-), golden-hb-.
# tables-hj-<tag>: TestHumanB with a job change (humanj-'s "job S C" line: the human takes club C at season S, no B
# team: the old clubs become CPU), golden-hj-.
# tables-st<S>-<tag>: a fresh market from season S (sm_init's season, ABI 5, SM_RUN_START=S), golden-st<S>-.
# tables-c6-<tag>: the C6 world plan (plan-<tag>.txt: BBB ends in slot A, CCC in slot C), golden-c6-.
# tables-lc6-<tag>: the same plan with the league driver (league-lc6-<tag>.txt): per-country legs, golden-lc6-.
# tables-rv-<tag>: option 2, brand0 from revenue (world-rv.smw: the snapshot with SMW1's BRD0 table, the Mod's
# smw.py --revenue on the sample's synthetic revenue-sample.tsv), golden-rv-.
# tables-wk-<tag>: row 13, oracle_i.run_weeks with the career in pack career-wk-<tag>.txt: every country's own windows
# as instances by home group (SMT2 'G' / 'S' / 'X'), C6 ends at each country's E, golden-wk-.
# tables-wr-<tag>: Q5 = B (Davide 22/11): the same in a career frame from week S (career-wr-<tag>.txt 'CO:S'), windows
# by their real dates open across the roll (native end, season += 1), golden-wr-.
# ln-<any of these>: the same run with the 4.3 loans on (SM_RUN_LOANS=1; the oracle's CPUM_LOANS=1), golden-ln-<g>;
# its test humans' files are ln-human*-. LN-HUMAN (loans 2b, MC 24/11 deviation 7): the ln- runs whose test humans move
# a player on loan (his loan ends: PROVISIONAL until step 3, which regenerates only them) - checked both ways.
# tables-dp-<tag> / tables-dv-<tag> (P1, ABI 13; the Mod's smw.py --divs): every season end with the host's divisions
# (divs-dp- / divs-dv-<tag>.txt, SM_RUN_DIVS; the first one tries 2 refused divisions, SM_E_DIVS): dp- = the plain
# run's own promotions logged (the plain goldens: host divisions equal to the promotions change nothing), dv- =
# oracle_i.p1_swap's play-off / regrouping trades, golden-dv-.
# tables-p1<v><S>-<tag> (driver 5.0 S2, ABI 14; the Mod's smw.py --weeks CO[:S] --p1 --divs record|swap): the run by
# sm_week alone - the engine's own window schedule from WINH (winh-<p>-<tag>.bin) in the frame from S
# (frame-<p>-<tag>.txt), every country ending at the native end with the host's tables and divisions
# (divs-<p>-<tag>.txt); its begins / closes must be the file's G / X events: p1- promote's own divisions, p1v- p1_swap's,
# p1v4- / p1v8- / p1v14- the same in the frames from weeks 4 / 8 / 14, golden-<p>-.
# SM_RUN_BUDGET (sm_run) applies to every run.
# sh tests/market/check.sh SM_RUN SAMPLE_DIR OUT_DIR
set -eu
run=$1
dir=$2
out=$3
mkdir -p "$out"
fail=0
n=0
for t in "$dir"/tables-${SM_CHECK_ONLY:-}*.smt; do   # (SM_CHECK_ONLY=PREFIX: those runs only, e.g. wr-)
    tag=${t##*/tables-}
    tag=${tag%.smt}
    g=""                                         # tables-h-<tag> / -h2-: the runs with oracle_i.TestHuman's / 2's moves
    hum=""
    lg=""
    dvf=""                                       # P1: the host's divisions (divs-dp- / divs-dv-<tag>.txt)
    frz=""
    p1=""                                        # S2: winh-<p>-<tag>.bin:S (frame-<p>-<tag>.txt)
    start=""
    smw=$dir/world.smw
    ln=""                                        # 4.3: ln-<tag> = <tag> with the loans on (SM_RUN_LOANS=1, the oracle's
    t0=$tag                                      #   CPUM_LOANS=1): golden-ln-<g>, its test humans' files ln-human*-
    case "$tag" in ln-*) ln=ln-; t0=${tag#ln-} ;; esac
    base=$t0
    case "$t0" in
        h-*) g=h-; base=${t0#h-}; hum=$dir/${ln}human-$base.tsv ;;
        h2-*) g=h2-; base=${t0#h2-}; hum=$dir/${ln}human2-$base.tsv ;;
        hb-*) g=hb-; base=${t0#hb-}; hum=$dir/${ln}humanb-$base.tsv ;;
        hj-*) g=hj-; base=${t0#hj-}; hum=$dir/${ln}humanj-$base.tsv ;;
        l-*) g=l-; base=${t0#l-}; lg=$(cat "$dir/league-$base.txt") ;;
        f-*) g=f-; base=${t0#f-}; frz=1 ;;
        fh2-*) g=fh2-; base=${t0#fh2-}; hum=$dir/${ln}humanf2-$base.tsv; frz=1 ;;
        st[0-9]*-*) g=${t0%%-*}-; start=${g#st}; start=${start%-}; base=${t0#$g} ;;
        c6-*) g=c6-; base=${t0#c6-} ;;
        lc6-*) g=lc6-; base=${t0#lc6-}; lg=$(cat "$dir/league-lc6-$base.txt") ;;
        rv-*) g=rv-; base=${t0#rv-}; smw=$dir/world-rv.smw ;;
        dp-*) g=""; base=${t0#dp-}; dvf=$dir/${ln}divs-dp-$base.txt ;;   # P1: promote's own divisions: the plain goldens
        dv-*) g=dv-; base=${t0#dv-}; dvf=$dir/${ln}divs-dv-$base.txt ;;  # P1: p1_swap's trades
        p1*-*) g=${t0%%-*}-; base=${t0#$g}      # driver 5.0 S2 (ABI 14): sm_week's own schedule (SM_RUN_P1 = WINH:S)
            p1="$dir/winh-${g%-}-$base.bin:$(cat "$dir/frame-${g%-}-$base.txt")"; dvf=$dir/${ln}divs-${g%-}-$base.txt ;;
        wk-*) g=wk-; base=${t0#wk-} ;;          # row 13: run_weeks (career-wk-<tag>.txt), G / S / X instances
        wr-*) g=wr-; base=${t0#wr-} ;;          # Q5 = B: run_weeks in a frame from week S (career-wr-<tag>.txt
                                                 #   'CO:S'): instances open across the roll
    esac
    g=$ln$g
    prof=${base%-s*}
    seed=${base##*-s}
    rm -f "$out/tables-$tag.smt"
    dvt=${dvf:+1}; [ -z "$p1" ] || dvt=""        # (the refused-divisions test: the plain season ends' path)
    if ! SM_RUN_P1=$p1 SM_RUN_DIVS=$dvf SM_RUN_DIVS_TEST=$dvt SM_RUN_LOANS=${ln:+1} SM_RUN_START=$start SM_RUN_FROZEN=$frz SM_RUN_HUMAN=$hum SM_RUN_LEAGUE=$lg SM_RUN_TABLES_OUT=$out/tables-$tag.smt "$run" "$smw" "$t" "$prof" "$seed" "$out/moves-$tag.tsv" "$out/trace-$tag.tsv" 2>"$out/log-$tag.txt"; then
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
    if [ -n "$lg" ] && ! cmp -s "$t" "$out/tables-$tag.smt"; then
        echo "market $tag: the league driver's tables differ from the oracle's ($(cmp "$t" "$out/tables-$tag.smt" 2>&1))"
        ok=0
        fail=1
    fi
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
    if [ -n "$ln" ] && [ -f "$dir/LN-HUMAN" ]; then   # (loans 2b deviation 7: the runs whose test humans move a player
        hit=0; listed=0                              #   on loan - PROVISIONAL until step 3 - are exactly LN-HUMAN's)
        grep -q ', ln-human [1-9]' "$out/log-$tag.txt" && hit=1
        grep -qx "$tag" "$dir/LN-HUMAN" && listed=1
        if [ "$hit" != "$listed" ]; then
            echo "market $tag: ln-human $hit (a human move of a player on loan) but LN-HUMAN lists it $listed"
            ok=0
            fail=1
        fi
    fi
    if [ "$ok" = 1 ]; then
        n=$((n + 1))
        echo "market $tag: $(wc -l < "$out/moves-$tag.tsv" | tr -d ' ') moves, $(wc -l < "$out/trace-$tag.tsv" | tr -d ' ') hashes${lg:+, tables}: exact ($(sed 's/^sm_run: //' "$out/log-$tag.txt" | paste -sd ';' - | sed 's/;/; /'))"
    fi
done
if [ "$fail" = 0 ]; then echo "market: $n runs exact (oracle v3i; h-, h2-, hb-: with its test humans' moves between the buyers (hb-: + the B team; hj-: + a job change); l-: the league driver; f-, fh2-: ageing off; st3-: from season 3; c6-: per-country season ends; lc6-: + the league driver's per-country legs; rv-: brand0 from revenue; dp-, dv-: the host's divisions, P1; p1*-: sm_week's own schedule, S2)"; fi
exit $fail
