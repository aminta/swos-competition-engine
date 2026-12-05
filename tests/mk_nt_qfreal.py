#!/usr/bin/env python3
"""nt-qfreal/: the REAL quarter-finalists behind a stage's QF slots (KOEN QFREAL, engine_min 10, MC 439 (A) / 440). qfreal.json = nt-qfph's
qfph.json (two groups of four, the 4th member a slot of tie 1 of "nt.unl/nt.unl.ko:qf") + "qf_real": {ko_slot, ties: [[home, away]], ref}
on that stage; qfreal_ref2.json = the same with another ref (the packed bytes must not depend on it). Red twins in nt-bad/nt_qfreal_*.json.
Toy nations of the test registry. Run from anywhere (after mk_nt_qfph.py)."""
import json, copy, glob, os
os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
for f in glob.glob("tests/specs/nt-bad/nt_qfreal_*.json"): os.remove(f)
base = json.load(open("tests/specs/nt-qfph/qfph.json"))
ok = copy.deepcopy(base)
ok["id"] = "test.ntqfreal"
REF = {"doc": "UEFA Nations League 2026-27 regulations", "article": "Art. 15 (quarter-finals)", "url": "https://www.uefa.com/uefanationsleague/"}
C = lambda t: t["competitions"][0]
ST = lambda t: C(t)["stages"][0]
ST(ok)["qf_real"] = {"ko_slot": "nt.unl/nt.unl.ko:qf", "ties": [["POR", "ESP"]], "ref": REF}
os.makedirs("tests/specs/nt-qfreal", exist_ok=True)
json.dump(ok, open("tests/specs/nt-qfreal/qfreal.json", "w"), indent=1)
r2 = copy.deepcopy(ok)
ST(r2)["qf_real"]["ref"] = {"doc": "another source text, longer than the first one, so a leak of ref into the bytes would show", "article": "Art. 99", "url": "https://example.org/x"}
json.dump(r2, open("tests/specs/nt-qfreal/qfreal_ref2.json", "w"), indent=1)


def twin(n, exp, f, t0=ok):
    t = copy.deepcopy(t0); f(t); json.dump({"_expect": exp, **t}, open("tests/specs/nt-bad/%s.json" % n, "w"), indent=1)


Q = lambda t: ST(t)["qf_real"]
twin("nt_qfreal_no_ko", "names no knockout of this stage's QF slots", lambda t: Q(t).__setitem__("ko_slot", "nt.unl/nt.unl.ko:sf"))
twin("nt_qfreal_no_slots", "qf_real goes on a groups stage with QF slots", lambda t: ST(t).__setitem__("qf_real", copy.deepcopy(Q(ok))),
     t0=json.load(open("tests/specs/nt-ok/nt-fixed-groups.json")))
twin("nt_qfreal_ties_n", "1 [home, away] pairs", lambda t: Q(t)["ties"].append(["FRA", "GER"]))
twin("nt_qfreal_pair", "[home, away] FIFA codes", lambda t: Q(t).__setitem__("ties", [["POR", "ESP", "FRA"]]))
twin("nt_qfreal_member", "\"ALB\" is a group member", lambda t: Q(t).__setitem__("ties", [["ALB", "ESP"]]))
twin("nt_qfreal_twice", "\"POR\" listed twice", lambda t: Q(t).__setitem__("ties", [["POR", "POR"]]))
twin("nt_qfreal_reg", "\"XXX\" is not in the NT registry", lambda t: Q(t).__setitem__("ties", [["POR", "XXX"]]))
twin("nt_qfreal_key", "unknown member 'label'", lambda t: Q(t).__setitem__("label", "R"))
twin("nt_qfreal_no_ref", "qf_real: a 'ref'", lambda t: Q(t).pop("ref"))
twin("nt_qfreal_no_slot", "qf_real names ko_slot", lambda t: Q(t).pop("ko_slot"))
