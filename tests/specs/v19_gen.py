"""The swc/1.9 test specs in tests/specs (ok/v19_*, bad/v19_*; S4 (b) item 5): python3 tests/specs/v19_gen.py"""
import json, sys, copy
E = sys.argv[1] if len(sys.argv) > 1 else "tests/specs"
GREEK = ["alfa","beta","gamma","delta","epsilon","zeta","eta","theta","iota","kappa"]
NM = {l: ["DIV", "DIV"] for l in ("it", "en", "fr", "de")}
TB = ["points", "goal_difference", "goals_for", "draw_lots"]
def clubs(n, file=60):
    return [{"id": f"club:tst.{GREEK[k]}", "name": f"TST {GREEK[k].upper()}", "country": "TST",
             "host": {"file": file, "ordinal": k}} for k in range(n)]
def ids(n): return [f"club:tst.{GREEK[k]}" for k in range(n)]
def circle(n):           # single round robin, n even: n-1 days of n/2 [home, away]
    c, days = ids(n), []
    r = list(range(n))
    for d in range(n - 1):
        day = []
        for i in range(n // 2):
            a, b = r[i], r[n - 1 - i]
            day.append([c[a], c[b]] if (d + i) % 2 == 0 else [c[b], c[a]])
        days.append(day)
        r = [r[0]] + [r[-1]] + r[1:-1]
    return days
def league(cid, n, stages, outcomes, level=1, extra=None):
    c = {"id": cid, "kind": "league", "country": "TST", "level": level, "names": NM,
         "participants": {"count": n, "clubs": ids(n)}, "points": {"win": 3, "draw": 1, "loss": 0},
         "stages": stages, "outcomes": outcomes, "modes": ["career", "season", "preset"]}
    if extra: c.update(extra)
    return c
def spec(sid, comps, ncl):
    return {"schema": "swc/1.9", "id": sid, "host_world": 9, "languages": ["it", "en", "fr", "de"],
            "countries": {"TST": {"names": {l: "TEST" for l in ("it", "en", "fr", "de")}}},
            "clubs": clubs(ncl), "competitions": comps}
# 1. two fixed halves (apertura / clausura), zones, an annual sum, the season's weeks
d = circle(6)
rev = [[[b, a] for a, b in day] for day in d]
WEEKS = ["02/08", "09/08", "16/08", "23/08", "30/08", "08/11", "15/11", "22/11", "06/12", "13/12"]
fixed = spec("test.v19-fixed", [league("tst.d1", 6, [
    {"id": "ap", "type": "round_robin", "schedule": "fixed", "after": 0, "fixtures": d, "tiebreakers": TB,
     "zones": [ids(6)[:3], ids(6)[3:]], "bank": 0, "after_routine": "crc_ap"},
    {"id": "cl", "type": "round_robin", "schedule": "fixed", "after": 5, "fixtures": rev,
     "tiebreakers": ["points", "wins", "goal_difference", "goals_for", "draw_lots"], "reset": True, "bank": 1,
     "after_routine": "crc_cl"},
    {"id": "annual", "type": "aggregate_table", "of": ["ap", "cl"], "mode": "sum"}],
    [{"stage": "ap", "positions": "1", "tag": "champion"}], extra={"weeks": WEEKS})], 6)
# 2. a regular season then a split in two sections (championship / relegation)
split = spec("test.v19-split", [league("tst.d1", 8, [
    {"id": "regular", "type": "round_robin", "legs": 2, "tiebreakers": TB},
    {"id": "final", "type": "split", "after_stage": "regular", "after": 14, "home": "seeded",
     "sections": [{"positions": "1-4", "rounds": 2, "carry": "half_up"},
                  {"positions": "5-8", "rounds": 2, "carry": "full", "neutral": True}],
     "tiebreak_rounding": "points_before_rounding", "bank": 0, "after_routine": "rou_po"}],
    [{"stage": "regular", "positions": "1", "tag": "champion"}])], 8)
# 3. a snake split (equal sections, places dealt in turn), the opening table kept
snake = spec("test.v19-snake", [league("tst.d1", 8, [
    {"id": "regular", "type": "round_robin", "legs": 1, "tiebreakers": TB},
    {"id": "groups", "type": "split", "after_stage": "regular", "after": 7, "home": "balance",
     "sections": [{"positions": "1-4", "rounds": 1, "carry": "reset"}, {"positions": "5-8", "rounds": 1, "carry": "reset"}],
     "places": "snake", "keep": "opening", "reset": True}],
    [{"stage": "regular", "positions": "1", "tag": "champion"}])], 8)
# 4. explicit places per section (a permutation of the table)
perm = copy.deepcopy(snake); perm["id"] = "test.v19-places"
ps = perm["competitions"][0]["stages"][1]
ps["places"] = [[1, 3, 5, 7], [2, 4, 6, 8]]; ps["home"] = "reverse3"; del ps["keep"]
# 5. an average table (AFA promedio) relegating to a second division
H = [{"club": c, "seasons": [[40 + 3 * i, 30], [35 + i, 30]]} for i, c in enumerate(ids(6)[:5])]
avg = spec("test.v19-average", [
    league("tst.d1", 6, [{"id": "table", "type": "round_robin", "legs": 2, "tiebreakers": TB},
                         {"id": "promedio", "type": "average_table", "of": ["tst.d1"], "seasons": 3,
                          "metric": "points_per_match", "newcomer": "current_only", "matches": 10, "history": H}],
           [{"stage": "table", "positions": "1", "tag": "champion"},
            {"stage": "promedio", "positions": "6", "tag": "relegated", "to": "tst.d2", "season": "next"},
            {"stage": "table", "positions": "6", "tag": "relegated", "to": "tst.d2", "season": "next"}]),
    {**league("tst.d2", 4, [{"id": "table", "type": "round_robin", "legs": 2, "tiebreakers": TB}],
              [{"stage": "table", "positions": "1", "tag": "champion"},
               {"stage": "table", "positions": "1-2", "tag": "promoted", "to": "tst.d1", "season": "next"}], level=2),
     "participants": {"count": 4, "clubs": [f"club:tst.{g}" for g in GREEK[6:10]]}}], 10)
OK = {"v19_fixed": fixed, "v19_split": split, "v19_snake": snake, "v19_places": perm, "v19_average": avg}
def mut(base, f):
    s = copy.deepcopy(base); f(s); return s
st = lambda s, i, c=0: s["competitions"][c]["stages"][i]
def setk(i, k, v, c=0): return lambda s: st(s, i, c).__setitem__(k, v)
def delk(i, k, c=0): return lambda s: st(s, i, c).pop(k)
BAD = {
 "v19_schema18":        (fixed, lambda s: s.__setitem__("schema", "swc/1.8")),
 "v19_fixed_no_after":  (fixed, delk(0, "after")),
 "v19_fixed_after_gap": (fixed, setk(1, "after", 4)),
 "v19_fixed_twice":     (fixed, lambda s: st(s, 0)["fixtures"][0].__setitem__(1, [ids(6)[0], ids(6)[1]])),
 "v19_fixed_unknown":   (fixed, lambda s: st(s, 0)["fixtures"][0].__setitem__(0, ["club:tst.zz", ids(6)[1]])),
 "v19_fixed_legs":      (fixed, setk(0, "legs", 2)),
 "v19_zones_one":       (fixed, setk(0, "zones", [ids(6)])),
 "v19_zones_missing":   (fixed, setk(0, "zones", [ids(6)[:3], ids(6)[3:5]])),
 "v19_bank_twice":      (fixed, setk(1, "bank", 0)),
 "v19_bank_range":      (fixed, setk(1, "bank", 4)),
 "v19_routine_name":    (fixed, setk(0, "after_routine", "Crc-AP")),
 "v19_agg_bank2":       (fixed, setk(1, "bank", 2)),
 "v19_agg_mode":        (fixed, setk(2, "mode", "average")),
 "v19_agg_order":       (fixed, setk(2, "of", ["cl", "ap"])),
 "v19_agg_one":         (fixed, lambda s: (st(s, 1).pop("bank"), st(s, 2).__setitem__("of", ["ap"]))),
 "v19_agg_twice":       (fixed, lambda s: s["competitions"][0]["stages"].append({"id": "annual2", "type": "aggregate_table", "of": ["ap", "cl"], "mode": "sum"})),
 "v19_weeks_order":     (fixed, lambda s: s["competitions"][0]["weeks"].__setitem__(1, "20/07")),
 "v19_weeks_date":      (fixed, lambda s: s["competitions"][0]["weeks"].__setitem__(1, "31/02")),
 "v19_split_not_prev":  (split, lambda s: (s["competitions"][0]["stages"].insert(1, {"id": "mid", "type": "round_robin", "schedule": "fixed", "after": 14, "fixtures": circle(8)[:1], "tiebreakers": TB}), st(s, 2).__setitem__("after", 15))),
 "v19_split_after":     (split, setk(1, "after", 10)),
 "v19_split_gap":       (split, lambda s: st(s, 1)["sections"][1].__setitem__("positions", "6-8")),
 "v19_split_rounds":    (split, lambda s: st(s, 1)["sections"][0].__setitem__("rounds", 5)),
 "v19_split_carry":     (split, lambda s: st(s, 1)["sections"][0].__setitem__("carry", "double")),
 "v19_split_home":      (split, setk(1, "home", "reverse2")),
 "v19_split_rounding":  (split, setk(1, "tiebreak_rounding", "points_after_rounding")),
 "v19_snake_unequal":   (snake, lambda s: (st(s, 1)["sections"][0].__setitem__("positions", "1-5"), st(s, 1)["sections"][1].__setitem__("positions", "6-8"))),
 "v19_places_twice":    (perm, lambda s: st(s, 1)["places"][1].__setitem__(0, 1)),
 "v19_places_count":    (perm, lambda s: st(s, 1)["places"].pop()),
 "v19_keep":            (snake, setk(1, "keep", "closing")),
 "v19_avg_fill":        (avg, setk(1, "newcomer", "fill_with")),
 "v19_avg_metric":      (avg, setk(1, "metric", "goals")),
 "v19_avg_of":          (avg, setk(1, "of", ["tst.d2"])),
 "v19_avg_hist_len":    (avg, lambda s: st(s, 1)["history"][0]["seasons"].pop()),
 "v19_avg_hist_twice":  (avg, lambda s: st(s, 1)["history"][1].__setitem__("club", ids(6)[0])),
 "v19_avg_hist_club":   (avg, lambda s: st(s, 1)["history"][0].__setitem__("club", "club:tst.zz")),
 "v19_avg_one_outcome": (avg, lambda s: s["competitions"][0]["outcomes"].pop()),
 "v19_avg_to_differ":   (avg, lambda s: s["competitions"][0]["outcomes"][2].__setitem__("to", "tst.d1")),
 "v19_avg_not_last":    (avg, lambda s: s["competitions"][0]["outcomes"][1].__setitem__("positions", "5")),
 "v19_avg_no_matches":  (avg, delk(1, "matches")),
}
EXPECT = {
 'v19_agg_bank2': 'an aggregate_table writes bank 2: no stage of it may use ban',
 'v19_agg_mode': 'mode "average": "sum" (the engine\'s annual table)',
 'v19_agg_one': 'of: at least two banked stages',
 'v19_agg_order': "of: every stage with a 'bank', in order (the annual table su",
 'v19_agg_twice': 'one aggregate_table a competition',
 'v19_avg_fill': 'newcomer "fill_with": not compiled until a league\'s rule nee',
 'v19_avg_hist_club': 'club "club:tst.zz" is not in \'clubs\'',
 'v19_avg_hist_len': 'seasons: 2 (the seasons before this one), oldest first',
 'v19_avg_hist_twice': 'club "club:tst.alfa" twice',
 'v19_avg_metric': 'metric "goals": "points_per_match"',
 'v19_avg_no_matches': "missing 'matches'",
 'v19_avg_not_last': "an average_table's relegation: one club, the last (positions",
 'v19_avg_of': 'of: [this competition] (its own seasons; several competition',
 'v19_avg_one_outcome': 'an average_table relegates its last and the table "table"\'s',
 'v19_avg_to_differ': 'the average_table and the table "table" relegate to one comp',
 'v19_bank_range': "'bank' must be an integer in 0..3",
 'v19_bank_twice': 'bank 0: one stage a slot',
 'v19_fixed_after_gap': 'after 4: the stage before ends after day 5',
 'v19_fixed_legs': "a fixed round robin has its 'fixtures', no 'legs'",
 'v19_fixed_no_after': "a fixed round robin needs 'after' (0: from the first day)",
 'v19_fixed_twice': 'fixtures: a club plays once a day',
 'v19_fixed_unknown': 'fixtures: "club:tst.zz" is not one of the competition\'s club',
 'v19_keep': 'keep: "opening" (the table before it, kept)',
 'v19_places_count': 'places: one list per section (2)',
 'v19_places_twice': 'places: place 1 twice',
 'v19_routine_name': 'after_routine "Crc-AP": 1..32 of a-z 0-9 _ (the host\'s routi',
 'v19_schema18': 'a competition\'s \'weeks\' is swc/1.9: this spec says "swc/1.8"',
 'v19_snake_unequal': 'places "snake": equal sections',
 'v19_split_after': 'after 10: the stage before ends after day 14',
 'v19_split_carry': 'carry "double" is not one of: full, half_up, half_down, rese',
 'v19_split_gap': 'positions "6-8": consecutive places from 5 ("5-M", M <= 8)',
 'v19_split_home': 'home "reverse2" is not one of: seeded, balance, reverse1, re',
 'v19_split_not_prev': 'after_stage "regular": the stage just before',
 'v19_split_rounding': 'tiebreak_rounding: "points_before_rounding"',
 'v19_split_rounds': "'rounds' must be an integer in 0..4",
 'v19_weeks_date': 'weeks[1]: "dd/mm" or "dd/mm+1" (a year on)',
 'v19_weeks_order': 'weeks[1]: "20/07" before the day before',
 'v19_zones_missing': 'zones: 5 clubs listed, the competition has 6',
 'v19_zones_one': 'zones: 2..4 lists',
}
for k, v in OK.items(): json.dump(v, open(f"{E}/ok/{k}.json", "w"), indent=1)
for k, (b, f) in BAD.items(): json.dump({"_expect": EXPECT[k], **mut(b, f)}, open(f"{E}/bad/{k}.json", "w"), indent=1)
