#!/bin/sh
# Every tests/specs/ok/*.json must validate, compile and read back; every tests/specs/bad/*.json must fail with the
# message in its "_expect" member (bad/syntax.json: a syntax error).
NTREG=tests/specs/nt-registry.json
SWCC=$1; TMP=${TMPDIR:-/tmp}/swcc-tests.$$; mkdir -p "$TMP"; fail=0
for f in tests/specs/ok/*.json examples/*.json; do
  if ! "$SWCC" compile "$f" -o "$TMP/out.swc" >/dev/null 2>"$TMP/err" || ! "$SWCC" dump "$TMP/out.swc" >/dev/null; then
    echo "FAIL (should be valid): $f"; cat "$TMP/err"; fail=1; fi
done
for f in tests/specs/ok-openswos/*.json packs/*/world.json examples/*.json; do       # the OpenSWOS profile (latin1 + overrides)
  if ! "$SWCC" validate "$f" --profile profiles/openswos.json >/dev/null 2>"$TMP/err"; then
    echo "FAIL (should be valid for openswos): $f"; cat "$TMP/err"; fail=1; fi
done
for f in tests/specs/ok-openswos/*.json; do                           # ... and refused by the DOS exe's profile
  if "$SWCC" validate "$f" >/dev/null 2>&1; then echo "FAIL (swos9697 should refuse): $f"; fail=1; fi
done
for f in tests/specs/bad/*.json; do
  exp=$(sed -n 's/.*"_expect": "\(.*\)".*/\1/p' "$f" | sed 's/\\"/"/g'); [ -z "$exp" ] && exp="(syntax)"
  if "$SWCC" validate "$f" >/dev/null 2>"$TMP/err"; then echo "FAIL (should be refused): $f"; fail=1
  elif ! grep -qF -- "$exp" "$TMP/err"; then echo "FAIL (message): $f: expected: $exp"; cat "$TMP/err"; fail=1; fi
done
for f in tests/specs/nt-ok/*.json; do                                 # v1.x national teams: valid with the registry, refused without
  if ! "$SWCC" compile "$f" -o "$TMP/nt.swc" --nt-registry "$NTREG" >/dev/null 2>"$TMP/err" || ! "$SWCC" dump "$TMP/nt.swc" >/dev/null; then
    echo "FAIL (nt, should be valid): $f"; cat "$TMP/err"; fail=1; fi
  if "$SWCC" validate "$f" >/dev/null 2>"$TMP/err" || ! grep -qF "needs the NT registry" "$TMP/err"; then
    echo "FAIL (nt, no registry must be refused): $f"; fail=1; fi
done
for f in tests/specs/nt-tp/*.json; do                                 # KODR TPAIR (WC 2030 R32): compiles with the registry; kept out of nt-ok (the host gates build every nt-ok spec on a toy world, a third_of side needs 8 real groups)
  if ! "$SWCC" compile "$f" -o "$TMP/tp.swc" --nt-registry "$NTREG" >/dev/null 2>"$TMP/err" || ! "$SWCC" dump "$TMP/tp.swc" >/dev/null; then
    echo "FAIL (nt-tp, should be valid): $f"; cat "$TMP/err"; fail=1; fi
done
for f in tests/specs/nt-win/*.json; do                                 # KOEN WIN / SKIP (GAP-1 ranking windows): compiles with the registry; kept out of nt-ok (the host gates build every nt-ok spec on a toy world, a window needs the real FIFA ranking)
  if ! "$SWCC" compile "$f" -o "$TMP/win.swc" --nt-registry "$NTREG" >/dev/null 2>"$TMP/err" || ! "$SWCC" dump "$TMP/win.swc" >/dev/null; then
    echo "FAIL (nt-win, should be valid): $f"; cat "$TMP/err"; fail=1; fi
done
for f in tests/specs/nt-pp/*.json; do                                  # STAG POTPAIRS (GAP-10, UNL 2028-29 pot_pairs): compiles with the registry; kept out of nt-ok (the host gates need swgd's k per pot per group first)
  if ! "$SWCC" compile "$f" -o "$TMP/pp.swc" --nt-registry "$NTREG" >/dev/null 2>"$TMP/err" || ! "$SWCC" dump "$TMP/pp.swc" >/dev/null; then
    echo "FAIL (nt-pp, should be valid): $f"; cat "$TMP/err"; fail=1; fi
done
for f in tests/specs/nt-rbye/*.json; do                               # KODR RBYE (GAP-7, engine_min 6): compiles with the registry + opens (reader checks); kept out of nt-ok (the host gates' toy world has no FIFA ranking)
  if ! "$SWCC" compile "$f" -o "$TMP/rb.swc" --nt-registry "$NTREG" >/dev/null 2>"$TMP/err" || ! "$SWCC" dump "$TMP/rb.swc" >/dev/null; then
    echo "FAIL (nt-rbye, should be valid): $f"; cat "$TMP/err"; fail=1; fi
done
for f in tests/specs/nt-bskip/*.json; do                              # KOEN BEST skip (BSKIP, engine_min 7, MC 01/12): compiles with the registry + opens (reader checks); kept out of nt-ok (as nt-rbye)
  if ! "$SWCC" compile "$f" -o "$TMP/bs.swc" --nt-registry "$NTREG" >/dev/null 2>"$TMP/err" || ! "$SWCC" dump "$TMP/bs.swc" >/dev/null; then
    echo "FAIL (nt-bskip, should be valid): $f"; cat "$TMP/err"; fail=1; fi
done
for f in tests/specs/nt-pof/*.json; do                                # stored KOEN RANK EXCL (POF, engine_min 8, MC 236 / 240): compiles with the registry + opens (reader checks); kept out of nt-ok (the host gates' toy world has no stored record)
  if ! "$SWCC" compile "$f" -o "$TMP/pof.swc" --nt-registry "$NTREG" >/dev/null 2>"$TMP/err" || ! "$SWCC" dump "$TMP/pof.swc" >/dev/null; then
    echo "FAIL (nt-pof, should be valid): $f"; cat "$TMP/err"; fail=1; fi
done
for f in tests/specs/nt-qfph/*.json; do                               # KOEN QFPH (engine_min 9, MC 388): QF slots in fixed groups; compiles with the registry + opens; kept out of nt-ok (no source KO in the toy world)
  if ! "$SWCC" compile "$f" -o "$TMP/qf.swc" --nt-registry "$NTREG" >/dev/null 2>"$TMP/err" || ! "$SWCC" dump "$TMP/qf.swc" >/dev/null; then
    echo "FAIL (nt-qfph, should be valid): $f"; cat "$TMP/err"; fail=1; fi
done
for f in tests/specs/nt-qfreal/*.json; do                             # KOEN QFREAL (engine_min 10, MC 439 (A) / 440): the real QF sides behind the slots
  if ! "$SWCC" compile "$f" -o "$TMP/qr.swc" --nt-registry "$NTREG" >/dev/null 2>"$TMP/err" || ! "$SWCC" dump "$TMP/qr.swc" >/dev/null; then
    echo "FAIL (nt-qfreal, should be valid): $f"; cat "$TMP/err"; fail=1; fi
done
for f in tests/specs/nt-sela/*.json; do                               # a selector's `from` as a list of sources of one kind (MC 269 (a)): compiles with the registry; kept out of nt-ok (the host gates' toy world)
  if ! "$SWCC" compile "$f" -o "$TMP/sela.swc" --nt-registry "$NTREG" >/dev/null 2>"$TMP/err" || ! "$SWCC" dump "$TMP/sela.swc" >/dev/null; then
    echo "FAIL (nt-sela, should be valid): $f"; cat "$TMP/err"; fail=1; fi
done
for f in tests/specs/nt-bad/*.json; do
  exp=$(sed -n 's/.*"_expect": "\(.*\)".*/\1/p' "$f" | sed 's/\\"/"/g')
  if "$SWCC" validate "$f" --nt-registry "$NTREG" >/dev/null 2>"$TMP/err"; then echo "FAIL (nt, should be refused): $f"; fail=1
  elif ! grep -qF -- "$exp" "$TMP/err"; then echo "FAIL (nt, message): $f: expected: $exp"; cat "$TMP/err"; fail=1; fi
done
for f in tests/specs/nt-pending/*.json; do                            # a schedule "pending" stage: validates, a real build refuses it by name
  if ! "$SWCC" validate "$f" --nt-registry "$NTREG" >/dev/null 2>"$TMP/err"; then echo "FAIL (nt pending, validate): $f"; cat "$TMP/err"; fail=1; fi
  if "$SWCC" compile "$f" -o "$TMP/p.swc" --nt-registry "$NTREG" >/dev/null 2>"$TMP/err" || ! grep -qF 'stage "finals" is schedule "pending"' "$TMP/err"; then
    echo "FAIL (nt pending, a real build must be refused naming the stage): $f"; fail=1; fi
done
python3 tests/club_ci_check.py || fail=1             # club KO tree specs (CI-C): data + golden checker
python3 tests/specs/club-ci/make_coppaitalia.py --check || fail=1   # the compiled cup spec = its generator's output from the tree
python3 tests/club_ci_bad.py "$SWCC" || fail=1      # CI-C: the cup compiles (engine_min 6) + its swcc / reader red twins
python3 tests/rbye_bad.py "$SWCC" || fail=1        # GAP-7: KODR RBYE reader red twins (engine_min 6)
python3 tests/bskip_bad.py "$SWCC" || fail=1       # BSKIP: KOEN BEST skip, engine_min 7 + reader red twins
python3 tests/pof_bad.py "$SWCC" || fail=1
python3 tests/qfph_bad.py "$SWCC" || fail=1        # QFPH: QF slots, engine_min 9 + reader red twins
python3 tests/qfreal_bad.py "$SWCC" || fail=1      # QFREAL: the real QF sides, engine_min 10 + reader red twins, ref not packed
python3 tests/sela_check.py "$SWCC" || fail=1       # selector `from` lists: the KOEN rows (one si per list)         # POF: stored KOEN RANK EXCL, engine_min 8 + reader red twins
for p in packs/*/world.json; do                     # packs: compile + the dump equals tests/golden/<pack>.dump
  n=$(basename "$(dirname "$p")")
  if ! "$SWCC" compile "$p" -o "$TMP/$n.swc" >/dev/null 2>"$TMP/err"; then echo "FAIL (pack): $p"; cat "$TMP/err"; fail=1; continue; fi
  "$SWCC" dump "$TMP/$n.swc" | sed "s|$TMP/||" > "$TMP/$n.dump"
  if ! diff -u "tests/golden/$n.dump" "$TMP/$n.dump"; then echo "FAIL (golden): $p"; fail=1; fi
  if ! cmp -s "tests/golden/$n.swc" "$TMP/$n.swc"; then echo "FAIL (golden bytes): $p differs from tests/golden/$n.swc"; fail=1; fi
done
rm -rf "$TMP"
[ $fail = 0 ] && echo "run_specs: $(ls tests/specs/ok/*.json | wc -l | tr -d ' ') valid, $(ls tests/specs/bad/*.json | wc -l | tr -d ' ') refused with the expected message, $(ls tests/specs/nt-ok/*.json | wc -l | tr -d ' ') NT valid + $(ls tests/specs/nt-bad/*.json | wc -l | tr -d ' ') NT refused, $(ls tests/specs/nt-pending/*.json | wc -l | tr -d ' ') NT pending, $(ls packs/*/world.json | wc -l | tr -d ' ') pack(s) = golden"
exit $fail
