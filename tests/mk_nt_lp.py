#!/usr/bin/env python3
"""nt-ok/nt-lp.json (league_phase with prefill fixtures, conditional tie-breaks, a yellow-reset list) + its red twins. Run from anywhere."""
import json, copy, glob, os
os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
for f in glob.glob("tests/specs/nt-bad/nt_lp_*.json") + glob.glob("tests/specs/nt-bad/nt_tb_*.json") + glob.glob("tests/specs/nt-bad/nt_yr_*.json"): os.remove(f)
b = json.load(open("tests/specs/nt-ok/nt-fixed-groups.json"))
REF = {"doc": "Test regulations", "article": "Art. 1", "url": "https://example.org/reg.pdf"}
c = b["competitions"][0]; s = c["stages"][0]
s["type"] = "league_phase"; s["fixtures"] = "prefill"; s["matches_per_team"] = 2; s["home_per_team"] = 1; s.pop("legs", None); s.pop("h2h", None)
s["tiebreakers"] = ["points", "goal_difference", "goals_for", "head_to_head_points",
                    {"criterion": "head_to_head_goal_difference", "when": "more_than_two"}, {"criterion": "head_to_head_goals_for", "when": "more_than_two"},
                    {"criterion": "head_to_head_away_goals", "when": "exactly_two"}, "fair_play", "draw_lots"]
s["tiebreakers_ref"] = REF
c["discipline"] = {"yellow_suspension": 2, "yellow_reset_after": ["groups"], "red_min_matches": 1, "ref": REF}
c["id"] = "test.lp"; s["id"] = "groups"; c["outcomes"][0]["stage"] = "groups"
c["out_rules"][0]["stage"] = "group"; b["id"] = "test.lp"
json.dump(b, open("tests/specs/nt-ok/nt-lp.json", "w"), indent=1)
def twin(n, exp, f):
    t = copy.deepcopy(b); f(t["competitions"][0]); json.dump({"_expect": exp, **t}, open("tests/specs/nt-bad/%s.json" % n, "w"), indent=1)
S = lambda c: c["stages"][0]
twin("nt_lp_draw_swiss", "is reserved", lambda c: S(c).__setitem__("fixtures", "draw_swiss"))
twin("nt_lp_fixtures_bad", 'fixtures is "prefill"', lambda c: S(c).__setitem__("fixtures", "random"))
twin("nt_lp_no_fixtures", "missing 'fixtures'", lambda c: S(c).pop("fixtures"))
twin("nt_lp_half_home", "half at home, half away", lambda c: S(c).__setitem__("home_per_team", 2))
twin("nt_lp_too_many", "has only 2 opponents", lambda c: (S(c).__setitem__("matches_per_team", 4), S(c).__setitem__("home_per_team", 2)))
twin("nt_lp_no_groups", "names its groups", lambda c: (S(c).pop("group_nations"), S(c).__setitem__("pots", {"from": "fifa_ranking", "snapshot": "x"})))
twin("nt_lp_on_groups", "belong to a league_phase stage", lambda c: S(c).__setitem__("type", "groups"))
twin("nt_tb_when_bad", "always, more_than_two or exactly_two", lambda c: S(c)["tiebreakers"][4].__setitem__("when", "sometimes"))
twin("nt_tb_when_non_h2h", "head-to-head criteria only", lambda c: S(c)["tiebreakers"].__setitem__(1, {"criterion": "goal_difference", "when": "exactly_two"}))
twin("nt_tb_unknown_criterion", "tie-breaker", lambda c: S(c)["tiebreakers"].__setitem__(4, {"criterion": "nope", "when": "exactly_two"}))
twin("nt_yr_unknown", 'yellow_reset_after: no stage "league"', lambda c: c["discipline"].__setitem__("yellow_reset_after", ["groups", "league"]))
twin("nt_yr_never_not_alone", "stands alone", lambda c: c["discipline"].__setitem__("yellow_reset_after", ["groups", "never"]))
twin("nt_yr_empty", "at least one stage id", lambda c: c["discipline"].__setitem__("yellow_reset_after", []))
