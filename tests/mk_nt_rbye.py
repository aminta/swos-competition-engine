#!/usr/bin/env python3
"""nt-rbye/: KODR RBYE ranked byes (GAP-7, engine_min 6; the FIFA World Cup 26 Play-Off Tournament shape: 6 teams, the 2 best-ranked skip
the semi-finals, seed k meets the winner of semi-final k) - fixed.json (the real draw's pairs) and paths.json (the pathways drawn by the
engine) + red twins in nt-bad/nt_rbye_*.json. Toy nations of the test registry (the real IC teams are the mod's golden)."""
import json, copy, glob, os
os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
for f in glob.glob("tests/specs/nt-bad/nt_rbye_*.json"): os.remove(f)
b = json.load(open("tests/specs/nt-ok/nt-ko.json"))
REF = {"doc": "Draw procedures for the FIFA World Cup 26 Play-Off Tournament", "article": "seeding: the two highest-ranked teams into the finals",
       "url": "https://digitalhub.fifa.com/m/463d0e335671d6d3/original/Draw-procedures-for-the-FIFA-World-Cup-26-Play-Off-Tournament.pdf"}
names = lambda n: {l: [n, n] for l in ["it", "en", "fr", "de"]}
SIX = ["GER", "ITA", "FRA", "ESP", "NED", "POR"]
SF = {"ties": 2, "legs": 1, "byes": 2, "home": "neutral", "pairing": "fixed", "decider": ["extra_time", "penalties"],
      "ranked_byes": {"by": "fifa_ranking", "ref": REF},
      "pairs": [["NED", "ESP"], ["FRA", "POR"]], "pairs_ref": REF}
ic = {"id": "nt.ic", "kind": "tournament", "country": "UEFA", "names": names("IC"),
      "participants": {"count": 6, "nations": SIX},
      "stages": [
        {"id": "sf", "type": "playoff", "entrants": [{"nations": SIX, "ref": REF}], "rounds": [SF],
         "calendar": {"fifa_windows": ["w2027-03"], "days_per_md": 3}},
        {"id": "final", "type": "playoff", "entrants": [
            {"from": "nt.ic:sf", "result": "byes", "count": 2, "ref": REF},
            {"from": "nt.ic:sf", "result": "winners", "order_by": "cmp", "count": 2, "ref": REF}],
         "rounds": [{"ties": 2, "legs": 1, "home": "neutral", "pairing": "ranked", "decider": ["extra_time", "penalties"],
                     "pairs_by_rank": [{"home": {"selector": 0, "order": 1}, "away": {"selector": 1, "order": 1}},
                                       {"home": {"selector": 0, "order": 2}, "away": {"selector": 1, "order": 2}}], "pairs_by_rank_ref": REF}],
         "calendar": {"fifa_windows": ["w2027-03"], "days_per_md": 3}}],
      "outcomes": [{"stage": "final", "positions": "1", "tag": "qualified"}], "modes": ["career", "season", "preset", "friendly"]}
ok = copy.deepcopy(b); ok["id"] = "test.ntrbye"; ok["competitions"] = [ic]
ok["rankings"] = [{"id": "cmp", "individual": {"criteria": ["points", "goal_difference", "goals_for", "draw_lots"], "ref": REF}}]
json.dump(ok, open("tests/specs/nt-rbye/fixed.json", "w"), indent=1)
pa = copy.deepcopy(ok); r = pa["competitions"][0]["stages"][0]["rounds"][0]
r["pairing"] = "paths"; r.pop("pairs"); r.pop("pairs_ref")
json.dump(pa, open("tests/specs/nt-rbye/paths.json", "w"), indent=1)
def twin(n, exp, f, base=ok):
    t = copy.deepcopy(base); f(t); json.dump({"_expect": exp, **t}, open("tests/specs/nt-bad/%s.json" % n, "w"), indent=1)
Q = lambda t: t["competitions"][0]["stages"][0]; F = lambda t: t["competitions"][0]["stages"][1]; R0 = lambda t: Q(t)["rounds"][0]
twin("nt_rbye_no_byes", "the round's 'byes' (1..64)", lambda t: R0(t).pop("byes"))
twin("nt_rbye_by", 'by is "fifa_ranking" or "order"', lambda t: R0(t)["ranked_byes"].__setitem__("by", "points"))
twin("nt_rbye_no_ref", "ranked_byes: a 'ref'", lambda t: R0(t)["ranked_byes"].pop("ref"))
twin("nt_rbye_pairing", 'pairing "fixed" (the real draw) or "paths"', lambda t: R0(t).__setitem__("pairing", "seeded"))
twin("nt_rbye_two_legs", 'ranked_byes: single matches', lambda t: R0(t).__setitem__("legs", 2))
twin("nt_rbye_paths_home", 'ranked_byes: single matches', lambda t: R0(t).__setitem__("home", "better_placed"), pa)
twin("nt_rbye_paths_pairs", "is drawn by the engine (no draw / pairs)", lambda t: R0(t).__setitem__("pairs", [["NED", "ESP"], ["FRA", "POR"]]), pa)
twin("nt_rbye_later_round", "goes on round 0", lambda t: Q(t)["rounds"].append({"ties": 2, "legs": 1, "home": "neutral", "pairing": "fixed", "decider": ["penalties"],
                                                                                "ranked_byes": {"by": "order", "ref": REF}, "pairs": [["GER", "ITA"], ["FRA", "ESP"]], "pairs_ref": REF}))
twin("nt_rbye_sel_count", "the stage has 2 ranked byes, count says 3", lambda t: F(t)["entrants"][0].__setitem__("count", 3))
twin("nt_rbye_sel_no_rbye", "names a stage of this competition with ranked_byes", lambda t: R0(t).pop("ranked_byes"))
twin("nt_rbye_sel_order_by", "the byes come in rank order (no order_by)", lambda t: F(t)["entrants"][0].__setitem__("order_by", "cmp"))
twin("nt_rbye_byes_count", "ties + 3 byes take", lambda t: R0(t).__setitem__("byes", 3))
