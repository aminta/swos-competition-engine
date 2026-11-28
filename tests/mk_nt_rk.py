#!/usr/bin/env python3
"""nt-ok/nt-rk.json: ranked pairing, ordered cross-group selectors, fixed nations, result selectors, comparator rankings + red twins."""
import json, copy, glob, os
os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
for f in glob.glob("tests/specs/nt-bad/nt_rk_*.json"): os.remove(f)
b = json.load(open("tests/specs/nt-ok/nt-ko.json"))
REF = {"doc": "Test regulations", "article": "Art. 1", "url": "https://example.org/reg.pdf"}
names = lambda n: {l: [n, n] for l in ["it", "en", "fr", "de"]}
A = b["competitions"][0]
ko = {"id": "nt.ko", "kind": "tournament", "country": "UEFA", "names": names("KO"),
      "participants": {"count": 4, "nations": ["GER", "ITA"], "from": "link", "source": ["nt.l.a"]},
      "stages": [
        {"id": "qf", "type": "playoff", "entrants": [
            {"nations": ["GER", "ITA"], "ref": REF},
            {"from": "nt.l.a:league", "group_pos": [1], "take": "best", "n": 2, "order_by": "cmp", "count": 2, "ref": REF}],
         "rounds": [{"ties": 2, "legs": 2, "home": "better_placed_second_leg", "pairing": "ranked", "decider": ["aggregate", "away_goals", "extra_time", "penalties"],
                     "pairs_by_rank": [{"home": {"selector": 0, "order": 1}, "away": {"selector": 1, "order": 2}}, {"home": {"selector": 0, "order": 2}, "away": {"selector": 1, "order": 1}}],
                     "pairs_by_rank_ref": REF}],
         "calendar": {"fifa_windows": ["w2027-03"], "days_per_md": 3}},
        {"id": "finals", "type": "knockout", "entrants": [{"from": "nt.ko:qf", "result": "winners", "order_by": "cmp", "count": 2, "ref": REF}],
         "rounds": [{"ties": 1, "legs": 1, "home": "neutral", "pairing": "ranked", "decider": ["extra_time", "penalties"],
                     "pairs_by_rank": [{"home": {"selector": 0, "order": 1}, "away": {"selector": 0, "order": 2}}], "pairs_by_rank_ref": REF}],
         "calendar": {"fifa_windows": ["w2027-06a"], "days_per_md": 3}}],
      "outcomes": [{"stage": "finals", "positions": "1", "tag": "champion"}], "modes": ["career", "season", "preset", "friendly"]}
ok = copy.deepcopy(b); ok["id"] = "test.ntrk"; ok["competitions"] = [A, ko]
ok["rankings"] = [{"id": "cmp", "individual": {"criteria": ["points", "goal_difference", "goals_for", "head_to_head_points",
                   {"criterion": "head_to_head_goal_difference", "when": "more_than_two"}, {"criterion": "head_to_head_away_goals", "when": "exactly_two"}, "fair_play", "draw_lots"], "ref": REF}}]
json.dump(ok, open("tests/specs/nt-ok/nt-rk.json", "w"), indent=1)
def twin(n, exp, f):
    t = copy.deepcopy(ok); f(t); json.dump({"_expect": exp, **t}, open("tests/specs/nt-bad/%s.json" % n, "w"), indent=1)
Q = lambda t: t["competitions"][1]["stages"][0]; F = lambda t: t["competitions"][1]["stages"][1]; R0 = lambda t: Q(t)["rounds"][0]
twin("nt_rk_slot_twice", "is used twice", lambda t: R0(t)["pairs_by_rank"][1]["home"].__setitem__("order", 1))
twin("nt_rk_slot_unfilled", "is left unfilled", lambda t: R0(t)["pairs_by_rank"][1]["away"].__setitem__("order", 2) or R0(t)["pairs_by_rank"][1]["home"].__setitem__("order", 1) if False else R0(t)["pairs_by_rank"][1]["away"].__setitem__("order", 2))
twin("nt_rk_pairs_count", "pairs listed, 'ties' says 2", lambda t: R0(t)["pairs_by_rank"].pop())
twin("nt_rk_no_ref", "ranked pairing: a 'ref'", lambda t: R0(t).pop("pairs_by_rank_ref"))
twin("nt_rk_selector_oob", "is not one of the stage's 2 selectors", lambda t: R0(t)["pairs_by_rank"][0]["home"].__setitem__("selector", 5))
twin("nt_rk_order_oob", "but selector 0 has 2 teams", lambda t: R0(t)["pairs_by_rank"][0]["home"].__setitem__("order", 3))
twin("nt_rk_and_draw", "excludes draw and pairs", lambda t: R0(t).__setitem__("draw", {"pots": [{"id": "a", "selectors": [0]}, {"id": "b", "selectors": [1]}], "leg1_host": "a", "ref": REF}))
twin("nt_rk_no_pairs", "lists its 'pairs_by_rank'", lambda t: R0(t).pop("pairs_by_rank"))
twin("nt_rk_pairs_wrong_pairing", 'goes with "pairing": "ranked"', lambda t: R0(t).__setitem__("pairing", "draw"))
twin("nt_rk_best_no_order", "order_by names a ranking", lambda t: Q(t)["entrants"][1].pop("order_by"))
twin("nt_rk_best_unknown_ranking", "order_by names a ranking", lambda t: Q(t)["entrants"][1].__setitem__("order_by", "zzz"))
twin("nt_rk_best_n_count", "n (1..64) must equal count", lambda t: Q(t)["entrants"][1].__setitem__("n", 1))
twin("nt_rk_best_too_many", "only 2 teams at those positions", lambda t: (Q(t)["entrants"][1].__setitem__("n", 3), Q(t)["entrants"][1].__setitem__("count", 3)))
twin("nt_rk_best_take", 'take is "best" or "worst"', lambda t: Q(t)["entrants"][1].__setitem__("take", "middle"))
twin("nt_rk_result_bad", 'result is "winners", "losers" or "byes"', lambda t: F(t)["entrants"][0].__setitem__("result", "draws"))
twin("nt_rk_result_count", "the stage's last round has 2 ties, count says 3", lambda t: F(t)["entrants"][0].__setitem__("count", 3))
twin("nt_rk_fixed_unknown_code", "is not in the NT registry", lambda t: Q(t)["entrants"][0].__setitem__("nations", ["GER", "ZZZ"]))
twin("nt_rk_fixed_count", "count says 3, nations lists 2", lambda t: Q(t)["entrants"][0].__setitem__("count", 3))
twin("nt_rk_fixed_empty", "non-empty list of FIFA codes", lambda t: Q(t)["entrants"][0].__setitem__("nations", []))
twin("nt_rk_crit_when_bad", "criteria when: always", lambda t: t["rankings"][0]["individual"]["criteria"][4].__setitem__("when", "never"))
twin("nt_rk_crit_when_non_h2h", "head-to-head criteria only", lambda t: t["rankings"][0]["individual"]["criteria"].__setitem__(1, {"criterion": "goal_difference", "when": "exactly_two"}))
twin("nt_rk_final_without_interim", "final_overall needs interim_overall", lambda t: t["rankings"][0].__setitem__("final_overall", {"bands": [], "ref": REF}))
