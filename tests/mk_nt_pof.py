#!/usr/bin/env python3
"""nt-pof/: the STORED KOEN RANK EXCL (POF, engine_min 8, MC 236 / 240; FIFA WC26 UEFA preliminary competition pt 3: the 4 best-ranked UNL
group winners, by the earlier UNL edition's final overall ranking, that finished outside the first two of their qualifying group).
pof.json = nt-po.json with its interim RANK EXCL selector read from a `rankings` {id, stored} entry instead (another spec's final_overall,
an earlier edition; no fill) + red twins in nt-bad/nt_pof_*.json. Toy nations of the test registry. Run from anywhere."""
import json, copy, glob, os
os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
for f in glob.glob("tests/specs/nt-bad/nt_pof_*.json"): os.remove(f)
ok = json.load(open("tests/specs/nt-ok/nt-po.json"))
ok["id"] = "test.ntpof"
ok["rankings"].append({"id": "uprev", "stored": "rank:nt.unl/nt.unl.ko@-2.final_overall"})
SEL = lambda t: t["competitions"][-1]["stages"][0]["entrants"][1]
s = SEL(ok)
s.pop("fill")
s.update({"from": "rank:uprev", "where": {"group_pos": 1}, "rank": "1-54"})
os.makedirs("tests/specs/nt-pof", exist_ok=True)
json.dump(ok, open("tests/specs/nt-pof/pof.json", "w"), indent=1)


def twin(n, exp, f):
    t = copy.deepcopy(ok); f(t); json.dump({"_expect": exp, **t}, open("tests/specs/nt-bad/%s.json" % n, "w"), indent=1)


RK = lambda t: t["rankings"][-1]
twin("nt_pof_fill", "no fill on a stored ranking", lambda t: SEL(t).__setitem__("fill", True))
twin("nt_pof_no_excl", "is read with exclude_positions", lambda t: SEL(t).pop("exclude_positions"))
twin("nt_pof_where_pos2", "keeps its group winners only", lambda t: SEL(t).__setitem__("where", {"group_pos": 2}))
twin("nt_pof_where_league", "keeps its group winners only", lambda t: SEL(t)["where"].__setitem__("league", "nt.l.a"))
twin("nt_pof_no_where", "keeps its group winners only", lambda t: SEL(t).pop("where"))
twin("nt_pof_rank55", "the stored ranking has 54 places", lambda t: SEL(t).__setitem__("rank", "1-55"))
twin("nt_pof_short", "fewer than count", lambda t: SEL(t).__setitem__("rank", "1-1"))
twin("nt_pof_excl_pos5", "exclude_positions.group_pos is 1..4", lambda t: SEL(t)["exclude_positions"].__setitem__("group_pos", [1, 5]))
twin("nt_pof_excl_not_groups", "is not a groups stage", lambda t: SEL(t)["exclude_positions"].__setitem__("from", "nt.ko:qf"))
twin("nt_pof_same_spec", "another spec's stored ranking", lambda t: RK(t).__setitem__("stored", "rank:nt.ko@-2.final_overall"))
twin("nt_pof_prev", "another spec's stored ranking", lambda t: RK(t).__setitem__("stored", "prev.final_overall"))
twin("nt_pof_later", "an EARLIER edition only", lambda t: RK(t).__setitem__("stored", "rank:nt.unl/nt.unl.ko@+2.final_overall"))
twin("nt_pof_self", "a stored ranking reads ANOTHER spec's record", lambda t: RK(t).__setitem__("stored", "rank:test.ntpof/nt.ko@-2.final_overall"))
twin("nt_pof_kind", "kinds: final_overall", lambda t: RK(t).__setitem__("stored", "rank:nt.unl/nt.unl.ko@-2.interim_overall"))
twin("nt_pof_rules", "is {id, stored} only", lambda t: RK(t).__setitem__("interim_overall", copy.deepcopy(t["rankings"][0]["interim_overall"])))
twin("nt_pof_key", "unknown member 'label'", lambda t: RK(t).__setitem__("label", "x"))
twin("nt_pof_order", "come after every computed ranking", lambda t: t.__setitem__("rankings", [RK(t), t["rankings"][0]]))
POTS = lambda t: next(s["pots"] for c in t["competitions"] for s in c["stages"] if isinstance(s.get("pots"), dict))
twin("nt_pof_as_pots", "pots.from: no ranking \"uprev\"", lambda t: POTS(t).__setitem__("from", "rank:uprev"))   # a stored ranking orders nothing
twin("nt_pof_interim_sel", "is read with exclude_positions", lambda t: t["competitions"][3]["stages"][0]["entrants"][0].__setitem__("from", "rank:uprev"))
