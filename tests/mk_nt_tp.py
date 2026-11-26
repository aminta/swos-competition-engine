#!/usr/bin/env python3
"""nt-ok/nt-tp.json: pairing "ranked" by group (KODR TPAIR, WC 2030 round of 32): pairs_by_group with a third_of side + third_alloc, and red twins."""
import json, copy, glob, os
os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
for f in glob.glob("tests/specs/nt-bad/nt_tp_*.json"): os.remove(f)
ok = json.load(open("tests/specs/nt-ok/nt-rk.json"))
ok["id"] = "test.nttp"
REF = {"doc": "Test regulations", "article": "Art. 1", "url": "https://example.org/reg.pdf"}
Q = lambda t: t["competitions"][1]["stages"][0]
R0 = lambda t: Q(t)["rounds"][0]
r0 = R0(ok)
r0.pop("pairs_by_rank"); r0.pop("pairs_by_rank_ref")
r0["pairs_by_group"] = [{"home": {"selector": 0, "group": 1}, "away": {"selector": 1, "group": 2}},
                        {"home": {"selector": 0, "group": 2}, "away": {"third_of": {"selector": 1, "winner_group": 1}}}]
r0["pairs_by_group_ref"] = REF
r0["third_alloc"] = {"table": "annex_c_2026", "ref": REF}
json.dump(ok, open("tests/specs/nt-tp/nt-tp.json", "w"), indent=1)
def twin(n, exp, f):
    t = copy.deepcopy(ok); f(t); json.dump({"_expect": exp, **t}, open("tests/specs/nt-bad/%s.json" % n, "w"), indent=1)
PG = lambda t: R0(t)["pairs_by_group"]
twin("nt_tp_selector_oob", "is not one of the stage's 2 selectors", lambda t: PG(t)[0]["home"].__setitem__("selector", 5))
twin("nt_tp_group_twice", "is used twice", lambda t: PG(t)[1]["home"].__setitem__("group", 1) or PG(t)[1]["home"].__setitem__("selector", 0))
twin("nt_tp_group_oob", "group", lambda t: PG(t)[0]["away"].__setitem__("group", 13))
twin("nt_tp_third_no_slot", "has no Annex C third", lambda t: PG(t)[1]["away"]["third_of"].__setitem__("winner_group", 3))
twin("nt_tp_no_alloc", "needs 'third_alloc'", lambda t: R0(t).pop("third_alloc"))
twin("nt_tp_alloc_unused", "third_alloc without a third_of side", lambda t: PG(t)[1].__setitem__("away", {"selector": 1, "group": 1}))
twin("nt_tp_alloc_table", "annex_c_2026", lambda t: R0(t)["third_alloc"].__setitem__("table", "other"))
twin("nt_tp_alloc_no_ref", "third_alloc: a 'ref'", lambda t: R0(t)["third_alloc"].pop("ref"))
twin("nt_tp_count", "pairs listed, 'ties' says 2", lambda t: PG(t).pop())
twin("nt_tp_wrong_pairing", "unknown member 'pairs_by_group'", lambda t: R0(t).__setitem__("pairing", "draw"))
twin("nt_tp_and_rank", "excludes draw, pairs and pairs_by_rank", lambda t: R0(t).__setitem__("pairs_by_rank", [{"home": {"selector": 0, "order": 1}, "away": {"selector": 1, "order": 2}}]))
