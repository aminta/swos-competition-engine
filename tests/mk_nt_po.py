#!/usr/bin/env python3
"""Writes tests/specs/nt-ok/nt-po.json (nt-ko.json + a WC26-style European play-off: runners-up of nt.eq + the best interim UNL group
winners outside nt.eq's first two places, 4 pots, one path; engine_min 4, MC GO 23/11) and its red twins nt-bad/nt_po_* (run from anywhere)."""
import json, copy, glob, os
os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
for f in glob.glob("tests/specs/nt-bad/nt_po_*.json"): os.remove(f)
b = json.load(open("tests/specs/nt-ok/nt-ko.json"))
REF = {"doc": "FIFA World Cup 26 UEFA preliminary competition, Additional Competition Information", "article": "pt 3, 7, 9", "url": "https://example.org/wc26.pdf"}
names = lambda n: {l: [n, n] for l in ["it", "en", "fr", "de"]}
WPO = {"id": "nt.wpo", "kind": "tournament", "country": "UEFA", "names": names("WC PLAY-OFFS"),
       "participants": {"count": 4, "from": "link", "source": ["nt.eq", "nt.l.a", "nt.l.b"]},
       "stages": [{"id": "po", "type": "knockout", "entrants": [
           {"from": "nt.eq:groups", "group_pos": [2], "count": 2, "ref": REF},
           {"from": "rank:t", "where": {"league": "nt.l.a", "group_pos": 1}, "rank": "1-16", "count": 2,
            "exclude_positions": {"from": "nt.eq:groups", "group_pos": [1, 2]}, "fill": True, "ref": REF}],
                   "rounds": [{"ties": 2, "legs": 1, "home": "better_placed", "pairing": "paths", "decider": ["extra_time", "penalties"],
                               "draw": {"pots": [{"pot": 1, "from_selector": 0, "size": 1, "order": "fifa_ranking"},
                                                 {"pot": 2, "from_selector": 0, "size": 1, "order": "fifa_ranking"},
                                                 {"pot": 3, "from_selector": 1, "size": 1, "order": "fifa_ranking"},
                                                 {"pot": 4, "from_selector": 1, "size": 1, "order": "selector"}],
                                        "clashes": [{"clash": ["GER", "ITA"], "ref": REF}], "ref": REF}},
                              {"ties": 1, "legs": 1, "home": "draw", "pairing": "paths", "decider": ["extra_time", "penalties"]}],
                   "calendar": {"fifa_windows": ["w2027-03"], "days_per_md": 3}}],
       "outcomes": [{"stage": "po", "positions": "1", "tag": "champion"}], "modes": ["career", "season", "preset", "friendly"]}
ok = copy.deepcopy(b); ok["id"] = "test.ntpo"; ok["competitions"].append(WPO)
# the runners-up the play-off takes carry their own outcome (Shaved's decode, MC 23/11: a GROUPS entrant must be in the stage's tag set): position 2 "playoff"
EQ = [c for c in ok["competitions"] if c["id"] == "nt.eq"][0]; EQ["outcomes"].append({"stage": "groups", "positions": "2", "tag": "playoff"})
json.dump(ok, open("tests/specs/nt-ok/nt-po.json", "w"), indent=1)
def twin(name, exp, f):
    t = copy.deepcopy(ok); f(t); json.dump({"_expect": exp, **t}, open("tests/specs/nt-bad/%s.json" % name, "w"), indent=1)
ST = lambda t: t["competitions"][-1]["stages"][0]; SEL = lambda t: ST(t)["entrants"][1]; R0 = lambda t: ST(t)["rounds"][0]
R1 = lambda t: ST(t)["rounds"][1]; POTS = lambda t: R0(t)["draw"]["pots"]; CL = lambda t: R0(t)["draw"]["clashes"]
twin("nt_po_fill_alone", "fill is true, beside exclude_positions", lambda t: SEL(t).pop("exclude_positions"))
twin("nt_po_fill_not_bool", "fill is true, beside exclude_positions", lambda t: SEL(t).__setitem__("fill", 1))
twin("nt_po_excl_not_groups", "is not a groups stage", lambda t: SEL(t)["exclude_positions"].__setitem__("from", "nt.ko:qf"))
twin("nt_po_excl_no_stage", "is not a groups stage", lambda t: SEL(t)["exclude_positions"].__setitem__("from", "nt.eq:nope"))
twin("nt_po_excl_pos5", "exclude_positions.group_pos is 1..4", lambda t: SEL(t)["exclude_positions"].__setitem__("group_pos", [1, 5]))
twin("nt_po_excl_nopos", "exclude_positions names its group_pos", lambda t: SEL(t)["exclude_positions"].pop("group_pos"))
twin("nt_po_excl_key", "unknown member 'positions'", lambda t: SEL(t)["exclude_positions"].__setitem__("positions", [1]))
twin("nt_po_excl_short_rank", "fewer than count", lambda t: SEL(t).__setitem__("rank", "1-1"))
twin("nt_po_excl_band", "lie outside", lambda t: SEL(t).__setitem__("rank", "1-33"))
twin("nt_po_three_pots", "a paths draw has 4 pots", lambda t: POTS(t).pop())
twin("nt_po_pot_order", "pots in order", lambda t: POTS(t)[1].__setitem__("pot", 3))
twin("nt_po_pot_size", "a path takes one team of each pot", lambda t: POTS(t)[0].__setitem__("size", 2))
twin("nt_po_pot_sum", "selector 0: its 2 teams, the pots take 3", lambda t: POTS(t)[2].__setitem__("from_selector", 0))
twin("nt_po_pot_sel", "'from_selector' must be an integer in 0..1", lambda t: POTS(t)[2].__setitem__("from_selector", 2))
twin("nt_po_pot_ordername", "order \"uefa_coefficient\" is not one of: fifa_ranking, selector", lambda t: POTS(t)[3].__setitem__("order", "uefa_coefficient"))
twin("nt_po_pot_key", "unknown member 'label'", lambda t: POTS(t)[3].__setitem__("label", "x"))
twin("nt_po_no_draw", "round 0 has a 'draw'", lambda t: R0(t).pop("draw"))
twin("nt_po_pairs", "the paths are drawn (no pairs)", lambda t: R0(t).__setitem__("pairs", [["GER", "ITA"], ["ALB", "ARM"]]))
twin("nt_po_legs", "single matches (legs 1)", lambda t: R0(t).__setitem__("legs", 2))
twin("nt_po_home0", "round 0 home is \"better_placed\"", lambda t: R0(t).__setitem__("home", "draw"))
twin("nt_po_home1", "round 1 home is \"draw\"", lambda t: R1(t).__setitem__("home", "neutral"))
twin("nt_po_r1_draw", "round 1 is drawn with round 0", lambda t: R1(t).__setitem__("draw", copy.deepcopy(R0(t)["draw"])))
twin("nt_po_r1_alone", "round 0 (the paths) and round 1 (the path finals) only", lambda t: R0(t).update(pairing="seeded", home="draw",
     draw={"pots": [{"id": "s", "selectors": [0]}, {"id": "u", "selectors": [1]}], "leg1_host": "u", "ref": REF}))
twin("nt_po_clash_twice", "is listed twice", lambda t: CL(t).append({"clash": ["ITA", "GER"], "ref": REF}))
twin("nt_po_clash_reg", "is not in the NT registry", lambda t: CL(t).append({"clash": ["GER", "XXX"], "ref": REF}))
twin("nt_po_clash_self", "a pair of one nation", lambda t: CL(t).append({"clash": ["GER", "GER"], "ref": REF}))
twin("nt_po_clash_noref", "paths clash: a 'ref'", lambda t: CL(t)[0].pop("ref"))
twin("nt_po_clash_shape", "a clash is {clash: [code, code], ref}", lambda t: CL(t).append({"clash": ["GER"], "ref": REF}))
twin("nt_po_draw_noref", "paths draw: a 'ref'", lambda t: R0(t)["draw"].pop("ref"))
# 2 paths (Nazionali's real WC26 pack, Regia 23/11): with more than one path the stage is a "playoff" (several winners); a "knockout"
# ending with one tie per path is refused ("not one winner")
po2 = copy.deepcopy(ok); po2["id"] = "test.ntpo2"; S2 = po2["competitions"][-1]["stages"][0]
po2["competitions"][-1]["participants"]["count"] = 8
S2["type"] = "playoff"; S2["entrants"][1].update(count=6)
S2["rounds"][0].update(ties=4); S2["rounds"][1].update(ties=2)
S2["rounds"][0]["draw"]["pots"] = [{"pot": 1, "from_selector": 0, "size": 2, "order": "fifa_ranking"},
                                    {"pot": 2, "from_selector": 1, "size": 2, "order": "fifa_ranking"},
                                    {"pot": 3, "from_selector": 1, "size": 2, "order": "fifa_ranking"},
                                    {"pot": 4, "from_selector": 1, "size": 2, "order": "selector"}]
po2["competitions"][-1]["outcomes"] = [{"stage": "po", "positions": "1", "tag": "qualified"}]
json.dump(po2, open("tests/specs/nt-ok/nt-po2.json", "w"), indent=1)
t = copy.deepcopy(po2); t["competitions"][-1]["stages"][0]["type"] = "knockout"
json.dump({"_expect": "the rounds end with 2 clubs, not one winner", **t}, open("tests/specs/nt-bad/nt_po_ko_2paths.json", "w"), indent=1)
