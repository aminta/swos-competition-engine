#!/usr/bin/env python3
"""nt-bskip/: KOEN BEST skip (BSKIP, engine_min 7, MC 01/12 item 47; the UNL 2028-29 shape: the best 3rd of League A and the 2nd-best 3rd to
the QF in different pots = two BEST selectors on one position, the second with "skip": 1) - skip.json (on nt-rk's toy league: the best group
winner and the 2nd-best group winner as two selectors) + red twins in nt-bad/nt_bskip_*.json. Toy nations of the test registry."""
import json, copy, glob, os
os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
for f in glob.glob("tests/specs/nt-bad/nt_bskip_*.json"): os.remove(f)
ok = json.load(open("tests/specs/nt-ok/nt-rk.json"))
ok["id"] = "test.ntbskip"
Q = lambda t: t["competitions"][1]["stages"][0]
q = Q(ok)
best = q["entrants"][1]
q["entrants"][1:] = [dict(best, n=1, count=1), dict(best, n=1, count=1, skip=1)]
q["rounds"][0]["pairs_by_rank"] = [{"home": {"selector": 0, "order": 1}, "away": {"selector": 2, "order": 1}},
                                   {"home": {"selector": 0, "order": 2}, "away": {"selector": 1, "order": 1}}]
os.makedirs("tests/specs/nt-bskip", exist_ok=True)
json.dump(ok, open("tests/specs/nt-bskip/skip.json", "w"), indent=1)


def twin(n, exp, f):
    t = copy.deepcopy(ok); f(t); json.dump({"_expect": exp, **t}, open("tests/specs/nt-bad/%s.json" % n, "w"), indent=1)


twin("nt_bskip_zero", "skip (1..63)", lambda t: Q(t)["entrants"][2].__setitem__("skip", 0))
twin("nt_bskip_frac", "skip (1..63)", lambda t: Q(t)["entrants"][2].__setitem__("skip", 1.5))
twin("nt_bskip_too_many", "only 2 teams at those positions, skip 2 + count 1", lambda t: Q(t)["entrants"][2].__setitem__("skip", 2))
twin("nt_bskip_n_count", "n (1..64) must equal count", lambda t: Q(t)["entrants"][2].__setitem__("n", 2))
twin("nt_bskip_on_fixed", "unknown member 'skip'", lambda t: Q(t)["entrants"][0].__setitem__("skip", 1))
twin("nt_bskip_on_result", "unknown member 'skip'", lambda t: t["competitions"][1]["stages"][1]["entrants"][0].__setitem__("skip", 1))
