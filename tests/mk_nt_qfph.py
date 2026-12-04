#!/usr/bin/env python3
"""nt-qfph/: QF slots in a fixed-groups stage (KOEN QFPH, engine_min 9, MC 386 / 388 O2; Reg. EURO 2026-28 art. 13.02(3)/(4): the UNL
QF winners / losers drawn as placeholders into the qualifying groups). qfph.json = nt-fixed-groups.json with two groups of four, the 4th
member of each a slot {ko_slot, tie, take} of another spec's knockout (participants.count counts the slots, nations lists the codes only)
+ red twins in nt-bad/nt_qfph_*.json. Toy nations of the test registry. Run from anywhere."""
import json, copy, glob, os
os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
for f in glob.glob("tests/specs/nt-bad/nt_qfph_*.json"): os.remove(f)
ok = json.load(open("tests/specs/nt-ok/nt-fixed-groups.json"))
ok["id"] = "test.ntqfph"
REF = {"doc": "Regulations of the UEFA European Football Championship 2026-28", "article": "Art. 13.02(3)/(4)", "url": "https://documents.uefa.com/r/Regulations-of-the-UEFA-European-Football-Championship-2026-28"}
W1 = {"ko_slot": "nt.unl/nt.unl.ko:qf", "tie": 1, "take": "winner", "ref": REF}
L1 = {"ko_slot": "nt.unl/nt.unl.ko:qf", "tie": 1, "take": "loser", "ref": REF}
C = lambda t: t["competitions"][0]
ST = lambda t: C(t)["stages"][0]
C(ok)["participants"]["count"] = 8
ST(ok)["group_nations"] = [["ALB", "ARM", "AUT", W1], ["BEL", "CRO", "DEN", L1]]
os.makedirs("tests/specs/nt-qfph", exist_ok=True)
json.dump(ok, open("tests/specs/nt-qfph/qfph.json", "w"), indent=1)


def twin(n, exp, f):
    t = copy.deepcopy(ok); f(t); json.dump({"_expect": exp, **t}, open("tests/specs/nt-bad/%s.json" % n, "w"), indent=1)


S = lambda t, g=0: ST(t)["group_nations"][g][3]
twin("nt_qfph_dup", "QF slot nt.unl/nt.unl.ko:qf tie 1 winner listed 2 times", lambda t: S(t, 1).__setitem__("take", "winner"))
twin("nt_qfph_take", "take is \"winner\" or \"loser\"", lambda t: S(t).__setitem__("take", "draw"))
twin("nt_qfph_tie0", "tie is 1..8", lambda t: S(t).__setitem__("tie", 0))
twin("nt_qfph_tie9", "tie is 1..8", lambda t: S(t).__setitem__("tie", 9))
twin("nt_qfph_tie_frac", "tie is 1..8", lambda t: S(t).__setitem__("tie", 1.5))
twin("nt_qfph_no_stage", "is \"<spec>/<comp>:<stage>\"", lambda t: S(t).__setitem__("ko_slot", "nt.unl/nt.unl.ko"))
twin("nt_qfph_no_spec", "is \"<spec>/<comp>:<stage>\"", lambda t: S(t).__setitem__("ko_slot", "nt.unl.ko:qf"))
twin("nt_qfph_ids", "are three ids", lambda t: S(t).__setitem__("ko_slot", "nt.unl/nt.unl.ko:QF"))
twin("nt_qfph_self", "is this spec itself", lambda t: S(t).__setitem__("ko_slot", "test.ntqfph/nt.q:groups"))
twin("nt_qfph_no_slot", "names ko_slot", lambda t: S(t).pop("ko_slot"))
twin("nt_qfph_key", "unknown member 'label'", lambda t: S(t).__setitem__("label", "QF1W"))
twin("nt_qfph_no_ref", "QF slot: a 'ref'", lambda t: S(t).pop("ref"))
twin("nt_qfph_count", "6 nations listed + 2 QF slots, 'count' says 6", lambda t: C(t)["participants"].__setitem__("count", 6))
twin("nt_qfph_listed", "is out of place", lambda t: C(t)["participants"]["nations"].insert(3, "BIH"))
