#!/usr/bin/env python3
"""nt-sela/: a selector's `from` as an ARRAY of sources of ONE kind (MC 269 (a), Nazionali: the WC groups take 48 teams from 10 stages in 3 selectors) - arrays.json
(on nt-rk's toy world: a groups stage fed by 1 FIXED selector + 2 selectors that list 6 group-position sources and 4 result sources = 10 sources in 3 selectors) + red twins in
nt-bad/nt_sela_*.json (mixed kinds, a 9th selector, a count that is not the sum, a ranking / nations in a list, an empty list, a non-object source)."""
import json, copy, glob, os
os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
for f in glob.glob("tests/specs/nt-bad/nt_sela_*.json"): os.remove(f)
ok = json.load(open("tests/specs/nt-ok/nt-rk.json"))
ok["id"] = "test.ntsela"
R = {"doc": "Test regulations", "article": "Art. 1", "url": "https://example.org/reg.pdf"}
gp = lambda p: {"from": "nt.l.a:league", "group_pos": [p], "count": 2, "ref": R}
res = {"from": "nt.ko:qf", "result": "winners", "order_by": "cmp", "count": 2, "ref": R}
tgt = {"id": "nt.t", "kind": "tournament", "country": "FIFA", "names": {l: ["TARGET", "TARGET"] for l in ("it", "en", "fr", "de")},
       "participants": {"count": 22, "from": "link", "source": ["nt.l.a", "nt.ko"]},
       "stages": [{"id": "g", "type": "groups", "groups": 4, "sizes": [6, 6, 5, 5], "legs": 1, "tiebreakers": ["points", "goal_difference", "goals_for"],
                   "calendar": {"fifa_windows": ["w2026-11"], "days_per_md": 3},
                   "entrants": [{"nations": ["GER", "ITA"], "ref": R},
                                {"from": [gp(1), gp(2), gp(1), gp(2), gp(1), gp(2)], "count": 12, "ref": R},
                                {"from": [dict(res), dict(res), dict(res), dict(res)], "count": 8, "ref": R}]}],
       "outcomes": [{"stage": "g", "positions": "1", "tag": "qualified"}], "modes": ["career", "season", "preset", "friendly"]}
ok["competitions"].append(tgt)
T = lambda t: t["competitions"][-1]["stages"][0]
os.makedirs("tests/specs/nt-sela", exist_ok=True)
json.dump(ok, open("tests/specs/nt-sela/arrays.json", "w"), indent=1)


def twin(n, exp, f):
    t = copy.deepcopy(ok); f(t); json.dump({"_expect": exp, **t}, open("tests/specs/nt-bad/%s.json" % n, "w"), indent=1)


def mixed(t): T(t)["entrants"][1]["from"][2] = dict(res)
twin("nt_sela_mixed_kinds", "the sources of ONE selector are of one kind", mixed)
twin("nt_sela_count_not_sum", "the listed sources add up to 12", lambda t: T(t)["entrants"][1].__setitem__("count", 10))
twin("nt_sela_empty", "from is a non-empty list of sources", lambda t: T(t)["entrants"][1].__setitem__("from", []))
twin("nt_sela_rank_in_list", "never a ranking", lambda t: T(t)["entrants"][1]["from"].__setitem__(0, {"from": "rank:cmp", "rank": "1-2", "count": 2, "ref": R}))
twin("nt_sela_nations_in_list", "'nations' is not allowed in a list of sources", lambda t: T(t)["entrants"][1]["from"][0].__setitem__("nations", ["GER", "ITA"]))
twin("nt_sela_non_object", "a source of the list is an object", lambda t: T(t)["entrants"][1]["from"].__setitem__(0, "nt.l.a:league"))
twin("nt_sela_part_count", "each listed source has its own count", lambda t: T(t)["entrants"][1]["from"][0].pop("count"))
twin("nt_sela_part_no_ref", "'ref' {doc, article, url} is required", lambda t: T(t)["entrants"][1]["from"][3].pop("ref"))


twin("nt_sela_outer_ref_bad", "missing 'doc'", lambda t: T(t)["entrants"][1].__setitem__("ref", {"article": "x", "url": "https://example.org/"}))


def ninth(t):
    T(t)["entrants"][:] = [{"nations": ["GER", "ITA"], "ref": R}] + [{"nations": ["ESP", "FRA"], "ref": R} for _ in range(8)]
twin("nt_sela_ninth_selector", "at most 8 selectors per stage", ninth)
