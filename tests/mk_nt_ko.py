#!/usr/bin/env python3
"""Writes tests/specs/nt-ok/nt-ko.json and the nt-bad/nt_ko_* / nt_ent_* / nt_rank_* red twins from it (run from the repo root)."""
import json, copy, glob, os
os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
for f in glob.glob("tests/specs/nt-bad/nt_ko_*.json") + glob.glob("tests/specs/nt-bad/nt_ent_*.json") + glob.glob("tests/specs/nt-bad/nt_rank_*.json") \
         + glob.glob("tests/specs/nt-bad/nt_pot_*.json") + glob.glob("tests/specs/nt-bad/nt_band_*.json") + glob.glob("tests/specs/nt-bad/nt_ded_*.json") \
         + glob.glob("tests/specs/nt-bad/nt_orank_*.json") + glob.glob("tests/specs/nt-bad/nt_npot_*.json") \
         + glob.glob("tests/specs/nt-bad/nt_gdr_*.json"): os.remove(f)
b = json.load(open("tests/specs/nt-ok/nt-groups.json"))
REF = {"doc": "Test regulations", "article": "Art. 1", "url": "https://example.org/reg.pdf"}
names = lambda n: {l: [n, n] for l in ["it", "en", "fr", "de"]}
def league(cid, groups, nm):
    nat = [c for g in groups for c in g]
    return {"id": cid, "kind": "tournament", "country": "UEFA", "names": names(nm), "participants": {"count": len(nat), "nations": nat},
            "stages": [{"id": "league", "type": "groups", "groups": len(groups), "legs": 2, "tiebreakers": ["points", "goal_difference", "goals_for"],
                        "calendar": {"fifa_windows": ["w2026-09", "w2026-11"], "days_per_md": 3}, "group_nations": groups}],
            "outcomes": [{"stage": "league", "positions": "1", "tag": "qualified"}], "modes": ["career", "season", "preset", "friendly"]}
A = league("nt.l.a", [["ALB", "ARM", "AUT", "BEL"], ["CRO", "DEN", "ESP", "FRA"], ["CZE", "FIN", "GRE", "HUN"], ["ISL", "ISR", "NOR", "POL"]], "LEAGUE A")
B = league("nt.l.b", [["GER", "ITA", "NED", "POR"], ["SUI", "SWE", "ENG", "WAL"], ["ROU", "SCO", "SRB", "SVK"], ["SVN", "TUR", "UKR", "BIH"]], "LEAGUE B")
ko = {"id": "nt.ko", "kind": "tournament", "country": "UEFA", "names": names("KO"), "participants": {"count": 8, "from": "link", "source": ["nt.l.a"]},
      "stages": [{"id": "qf", "type": "playoff", "entrants": [{"from": "nt.l.a:league", "group_pos": [1, 2], "count": 8, "ref": REF}],
                  "rounds": [{"ties": 4, "legs": 2, "home": "better_placed_second_leg", "pairing": "seeded", "decider": ["aggregate", "extra_time", "penalties"],
                              "draw": {"pots": [{"id": "seed", "group_pos": [1]}, {"id": "unseeded", "group_pos": [2]}], "constraints": ["different_group"], "leg1_host": "unseeded", "ref": REF}}],
                  "calendar": {"fifa_windows": ["w2027-03"], "days_per_md": 3}}],
      "outcomes": [{"stage": "qf", "positions": "1", "tag": "champion"}], "modes": ["career", "season", "preset", "friendly"]}
po = {"id": "nt.po", "kind": "tournament", "country": "UEFA", "names": names("PO"), "participants": {"count": 8, "from": "link", "source": ["nt.l.a", "nt.l.b"]},
      "stages": [{"id": "po", "type": "knockout", "entrants": [
          {"from": "rank:t", "where": {"league": "nt.l.a"}, "rank": "11-14", "count": 4, "ref": REF},
          {"from": "rank:t", "where": {"league": "nt.l.b", "group_pos": 2}, "rank": "21-24", "count": 4, "ref": REF}],
                  "rounds": [{"ties": 4, "legs": 2, "home": "lower_league_first_leg", "pairing": "seeded", "decider": ["aggregate", "extra_time", "penalties"],
                              "draw": {"pots": [{"id": "higher", "selectors": [0]}, {"id": "lower", "selectors": [1]}], "leg1_host": "lower_league", "ref": REF}},
                             {"ties": 2, "legs": 1, "home": "neutral", "pairing": "draw", "decider": ["extra_time", "penalties"]},
                             {"ties": 1, "legs": 1, "home": "neutral", "pairing": "draw", "decider": ["penalties"],
                              "third_place": {"decider": ["penalties"], "ref": REF}}],
                  "calendar": {"fifa_windows": ["w2027-03"], "days_per_md": 3}}],
      "outcomes": [{"stage": "po", "positions": "1", "tag": "champion"}], "modes": ["career", "season", "preset", "friendly"]}
B["outcomes"] += [{"stage": "league", "positions": "2", "tag": "qualified", "rank": {"from": 1, "to": 1, "ranking": "t"}},   # ORNK (23/11): the best 2nd
                  {"stage": "league", "positions": "2", "tag": "playoff", "rank": {"from": 2, "to": 2, "ranking": "t"}}]
EQ = {"id": "nt.eq", "kind": "tournament", "country": "UEFA", "names": names("EQ"), "participants": {"count": 8, "nations": ["ALB", "ARM", "AUT", "BEL", "CRO", "DEN", "ESP", "FRA"]},
      "stages": [{"id": "groups", "type": "groups", "groups": 2, "legs": 2, "tiebreakers": ["points", "goal_difference", "goals_for"],
                  "calendar": {"fifa_windows": ["w2026-09", "w2026-11"], "days_per_md": 3},
                  "pots": {"from": "rank:t", "rows": [{"pot": 0, "pre": "nt.ko:qf"}, {"pot": 0, "size": 4, "tier": True}, {"pot": 1, "size": 0}],   # NPOT (23/11)
                           "pins": [{"nation": "FRA", "pot": 1, "ref": REF}]},   # PIN (Gold Cup 2027, 23/11): into the rest's pot
                  "group_draw": [                                    # NGDR (23/11): range, cap, clash, travel, define_tag
                      {"groups": "A", "tag": "qf_winner", "ref": REF},
                      {"cap": 1, "tags": ["qf_loser", "unl_po"], "groups": "B", "ref": REF},
                      {"clash": ["ARM", "AUT"], "ref": REF},
                      {"travel": ["ALB", "ESP"], "max": 1, "ref": REF},
                      {"travel": ["BEL", "FRA"], "max": 1, "ref": REF},
                      {"define_tag": "winter", "nations": ["DEN", "CRO"], "ref": REF},
                      {"cap": 1, "tag": "winter", "ref": REF}]}],
      "outcomes": [{"stage": "groups", "positions": "1", "tag": "qualified"}], "modes": ["career", "season", "preset", "friendly"]}
GC = {"id": "nt.gc", "kind": "tournament", "country": "UEFA", "names": names("GC"), "participants": {"count": 8, "from": "link", "source": ["nt.l.a"]},   # bracket (23/11): Gold Cup 2025 Art. 12.9-12.11
      "stages": [{"id": "ko", "type": "playoff", "entrants": [{"from": "nt.l.a:league", "group_pos": [1, 2], "count": 8, "ref": REF}],
                  "rounds": [{"ties": 4, "legs": 1, "home": "neutral", "pairing": "ranked", "decider": ["extra_time", "penalties"], "pairs_by_rank_ref": REF,
                              "pairs_by_rank": [{"home": {"selector": 0, "order": 1}, "away": {"selector": 0, "order": 8}}, {"home": {"selector": 0, "order": 2}, "away": {"selector": 0, "order": 7}},
                                                {"home": {"selector": 0, "order": 3}, "away": {"selector": 0, "order": 6}}, {"home": {"selector": 0, "order": 4}, "away": {"selector": 0, "order": 5}}]},
                             {"ties": 2, "legs": 1, "home": "neutral", "pairing": "bracket", "decider": ["extra_time", "penalties"]},
                             {"ties": 1, "legs": 1, "home": "neutral", "pairing": "bracket", "decider": ["extra_time", "penalties"]}],
                  "calendar": {"fifa_windows": ["w2027-03"], "days_per_md": 3}}],
      "outcomes": [{"stage": "ko", "positions": "1", "tag": "champion"}], "modes": ["career", "season", "preset", "friendly"]}
A["deductions"] = [{"nation": "ALB", "points": 3, "ref": {"doc": "Disciplinary decision", "article": "CEDB decision", "url": "https://example.org/d.pdf"}}]
ok = copy.deepcopy(b); ok["id"] = "test.ntko"; ok["competitions"] = [A, B, ko, po, EQ]
ok["rankings"] = [{"id": "t", "individual": {"criteria": ["group_position", "points", "goal_difference", "goals_for", "away_goals_for", "wins", "away_wins", "fair_play", "coefficient"],
                   "exclude_vs_last": {"positions": [1, 2, 3], "when": "unequal_group_sizes", "vs_position": 4}, "ref": REF},
                   "interim_overall": {"leagues": ["nt.l.a", "nt.l.b"], "ref": REF},
                   "final_overall": {"bands": [
                       {"places": "1-4", "sources": [{"kind": "stage_winners", "comp": "nt.ko", "stage": "qf"}]},
                       {"places": "5-8", "sources": [{"kind": "stage_losers", "comp": "nt.ko", "stage": "qf"}]},
                       {"places": "9-16", "sources": [{"kind": "group_pos", "league": "nt.l.a", "group_pos": [3, 4], "take": "all"}]},
                       {"places": "17-32", "sources": [{"kind": "group_pos", "league": "nt.l.b", "group_pos": [1, 2, 3, 4], "take": "all"}]}], "ref": REF}}]
json.dump(ok, open("tests/specs/nt-ok/nt-ko.json", "w"), indent=1)
R = REF
def twin(name, exp, f):
    t = copy.deepcopy(ok); f(t); json.dump({"_expect": exp, **t}, open("tests/specs/nt-bad/%s.json" % name, "w"), indent=1)
KO = lambda t: t["competitions"][2]["stages"][0]; PO = lambda t: t["competitions"][3]["stages"][0]
R0 = lambda t: KO(t)["rounds"][0]; RK = lambda t: t["rankings"][0]; BANDS = lambda t: RK(t)["final_overall"]["bands"]
def pairs(t, p, fixed=True):
    R0(t).pop("draw"); R0(t)["pairs"] = p; R0(t)["pairs_ref"] = {"doc": "D", "article": "A", "url": "https://example.org/p"}
    if fixed: R0(t)["pairing"] = "fixed"
twin("nt_ko_pairs_and_draw", "are exclusive", lambda t: (R0(t).__setitem__("pairs", [["ALB", "CRO"], ["ARM", "DEN"]]), R0(t).__setitem__("pairing", "fixed")))
twin("nt_ko_pairs_count", "pairs listed, 'ties' says 4", lambda t: pairs(t, [["ALB", "CRO"]]))
twin("nt_ko_pairs_unknown_code", "is not in the NT registry", lambda t: pairs(t, [["ALB", "ZZZ"], ["ARM", "DEN"]]))
twin("nt_ko_pairs_twice", "is drawn twice in this round", lambda t: pairs(t, [["ALB", "CRO"], ["ALB", "DEN"]]))
twin("nt_ko_pairs_self", "cannot play itself", lambda t: pairs(t, [["ALB", "ALB"], ["ARM", "DEN"]]))
twin("nt_ko_pairs_no_fixed", 'pairs need "pairing": "fixed"', lambda t: pairs(t, [["ALB", "CRO"], ["ARM", "DEN"]], False))
twin("nt_ko_pairs_no_ref", "a 'ref' {doc, article, url} is required", lambda t: (pairs(t, [["ALB", "CRO"], ["ARM", "DEN"]]), R0(t).pop("pairs_ref")))
twin("nt_ko_draw_no_ref", "draw: a 'ref'", lambda t: R0(t)["draw"].pop("ref"))
twin("nt_ko_draw_one_pot", "at least two pots", lambda t: R0(t)["draw"].__setitem__("pots", [{"id": "seed", "group_pos": [1, 2]}]))
twin("nt_ko_leg1_host_unknown", "leg1_host must name a pot id", lambda t: R0(t)["draw"].__setitem__("leg1_host", "nobody"))
twin("nt_ko_draw_constraint", 'only "different_group"', lambda t: R0(t)["draw"].__setitem__("constraints", ["no_rematch"]))
twin("nt_pot_both_members", "exactly one of group_pos or selectors", lambda t: R0(t)["draw"]["pots"][0].__setitem__("selectors", [0]))
twin("nt_pot_no_members", "exactly one of group_pos or selectors", lambda t: R0(t)["draw"]["pots"][1].pop("group_pos"))
twin("nt_pot_position_twice", "position 1 is in 2 pots", lambda t: R0(t)["draw"]["pots"][1].__setitem__("group_pos", [1, 2]))
twin("nt_pot_position_missing", "position 2 is in 0 pots", lambda t: R0(t)["draw"]["pots"][1].__setitem__("group_pos", [1]) or R0(t)["draw"]["pots"][1].__setitem__("group_pos", [3]))
twin("nt_pot_selector_missing", "selector 1 is in 0 pots", lambda t: PO(t)["rounds"][0]["draw"]["pots"][1].__setitem__("selectors", []))
twin("nt_pot_selector_unknown", "indices of the stage's entrants selectors", lambda t: PO(t)["rounds"][0]["draw"]["pots"][1].__setitem__("selectors", [5]))
twin("nt_ent_total", "the stage has 8", lambda t: (KO(t)["entrants"][0].__setitem__("group_pos", [1]), KO(t)["entrants"][0].__setitem__("count", 4)))
twin("nt_ent_stage_count", "x 4 groups = 8 teams, count says 3", lambda t: KO(t)["entrants"][0].__setitem__("count", 3))
twin("nt_ent_rank_size", "has 4 places, count says 3", lambda t: PO(t)["entrants"][0].__setitem__("count", 3))
twin("nt_ent_rank_outside_band", "lie outside nt.l.a's interim band 1-16", lambda t: PO(t)["entrants"][0].__setitem__("rank", "15-18"))
twin("nt_ent_unknown_league", "is not in the ranking's interim_overall.leagues", lambda t: PO(t)["entrants"][0]["where"].__setitem__("league", "nt.ko"))
twin("nt_ent_no_ref", "entrants selector: a 'ref'", lambda t: PO(t)["entrants"][0].pop("ref"))
twin("nt_ent_unknown_ranking", 'no ranking "zzz"', lambda t: PO(t)["entrants"][0].__setitem__("from", "rank:zzz"))
twin("nt_ent_bad_rank", "a place range", lambda t: PO(t)["entrants"][0].__setitem__("rank", "abc"))
twin("nt_rank_no_when", "missing 'when'", lambda t: RK(t)["individual"]["exclude_vs_last"].pop("when"))
twin("nt_rank_when_bad", "the cited text decides", lambda t: RK(t)["individual"]["exclude_vs_last"].__setitem__("when", "sometimes"))
twin("nt_rank_band_gap", "is in no band", lambda t: BANDS(t).pop())
twin("nt_rank_band_overlap", "is in two bands", lambda t: BANDS(t)[2].__setitem__("places", "4-8"))
twin("nt_rank_band_past", "is past the 32 ranked teams", lambda t: BANDS(t)[3].__setitem__("places", "17-33"))
twin("nt_rank_leagues_unknown", "is not a nations competition of this world", lambda t: RK(t)["interim_overall"].__setitem__("leagues", ["nt.l.a", "nt.none"]))
twin("nt_rank_no_ref", "individual ranking: a 'ref'", lambda t: RK(t)["individual"].pop("ref"))
twin("nt_band_sources_count", "the sources give 3 teams for 8 places", lambda t: BANDS(t)[2]["sources"][0].update({"take": "best", "n": 3}))
twin("nt_band_source_unknown", "naming things of this world", lambda t: BANDS(t)[0]["sources"][0].__setitem__("comp", "nt.none"))
twin("nt_band_source_kind", "naming things of this world", lambda t: BANDS(t)[0]["sources"][0].__setitem__("kind", "select"))
twin("nt_band_no_sources", "missing 'sources'", lambda t: BANDS(t)[0].pop("sources"))
A2 = copy.deepcopy(A); A2["outcomes"] = [{"stage": "league", "positions": "1-2", "tag": "qualified"}]   # the knockout's entrants = one tag set (swstg)
br = copy.deepcopy(b); br["id"] = "test.ntbr"; br["competitions"] = [A2, GC]
json.dump(br, open("tests/specs/nt-ok/nt-bracket.json", "w"), indent=1)
def twinb(name, exp, f):
    t = copy.deepcopy(br); f(t); json.dump({"_expect": exp, **t}, open("tests/specs/nt-bad/%s.json" % name, "w"), indent=1)
GCS = lambda t: t["competitions"][1]["stages"][0]
twinb("nt_ko_bracket", 'pairing "bracket": round 0 of a nations stage has no earlier round', lambda t: GCS(t)["rounds"][0].__setitem__("pairing", "bracket"))
twinb("nt_ko_bracket_ties", 'pairing "bracket": 1 ties need 2 in the round before, not 1', lambda t: GCS(t)["rounds"][1].__setitem__("ties", 1))
twin("nt_ko_open_draw_entrants", "an open round-0 draw over selector entrants", lambda t: (R0(t).pop("draw"), R0(t).__setitem__("pairing", "draw")))
TP = lambda t: PO(t)["rounds"][2]
twin("nt_third_two_ties", "third_place goes on a single-tie round", lambda t: PO(t)["rounds"][0].__setitem__("third_place", {"decider": ["penalties"], "ref": R}))
twin("nt_third_club_comp", "third_place belongs to a nations competition", lambda t: t["competitions"].append(
    {"id": "club.c", "kind": "tournament", "country": "TST", "names": names("C"), "participants": {"count": 2, "clubs": []}, "stages": [
     {"id": "k", "type": "knockout", "rounds": [{"ties": 1, "legs": 1, "home": "neutral", "pairing": "draw", "decider": ["penalties"], "third_place": {"decider": ["penalties"], "ref": R}}]}],
     "modes": ["career"]}))
twin("nt_third_empty_decider", "decider: at least one entry", lambda t: TP(t)["third_place"].__setitem__("decider", []))
twin("nt_third_unknown_key", "unknown member 'legs'", lambda t: TP(t)["third_place"].__setitem__("legs", 2))
twin("nt_third_no_ref", "'ref'", lambda t: TP(t)["third_place"].pop("ref"))
twin("nt_rank_no_vs_position", "missing 'vs_position'", lambda t: RK(t)["individual"]["exclude_vs_last"].pop("vs_position"))
twin("nt_rank_vs_position_range", "vs_position", lambda t: RK(t)["individual"]["exclude_vs_last"].__setitem__("vs_position", 9))
DED = lambda t: t["competitions"][0]["deductions"]
twin("nt_ded_no_ref", "deduction: a 'ref'", lambda t: DED(t)[0].pop("ref"))
twin("nt_ded_points_zero", "points", lambda t: DED(t)[0].__setitem__("points", 0))
twin("nt_ded_unknown_nation", "is not in the NT registry", lambda t: DED(t)[0].__setitem__("nation", "ZZZ"))
twin("nt_ded_not_participant", "deduction", lambda t: DED(t)[0].__setitem__("nation", "GER"))
twin("nt_ded_empty", "deductions: at least one row", lambda t: t["competitions"][0].__setitem__("deductions", []))
OR = lambda t: t["competitions"][1]["outcomes"]
twin("nt_orank_inverted", "rank: from 2 > to 1", lambda t: OR(t)[1]["rank"].update({"from": 2, "to": 1}))
twin("nt_orank_two_positions", "rank: positions must be one position", lambda t: OR(t)[1].__setitem__("positions", "2-3"))
twin("nt_orank_from_bottom", "rank: positions must be one position", lambda t: OR(t)[1].__setitem__("positions", "L1"))
twin("nt_orank_overlap", "overlaps rank 1-1", lambda t: OR(t)[2]["rank"].__setitem__("from", 1))
twin("nt_orank_unknown_ranking", 'ranking "zz" is not in the world', lambda t: OR(t)[2]["rank"].__setitem__("ranking", "zz"))
twin("nt_orank_too_many", "the stage has 4 groups", lambda t: OR(t)[2]["rank"].__setitem__("to", 5))
twin("nt_orank_not_groups", "is not a groups stage", lambda t: t["competitions"][2]["outcomes"][0].__setitem__("rank", {"from": 1, "to": 1, "ranking": "t"}))
twin("nt_orank_plain_mix", "a plain row and a ranked row tag a team twice", lambda t: OR(t).append({"stage": "league", "positions": "1-2", "tag": "qualified"}))
twin("nt_orank_plain_mix_before", "with a ranked row a team is tagged twice", lambda t: OR(t).insert(1, {"stage": "league", "positions": "2", "tag": "qualified"}))
NP = lambda t: t["competitions"][4]["stages"][0]["pots"]; NR = lambda t: NP(t)["rows"]
twin("nt_npot_pre_no_tier", "is followed by a 'tier' row", lambda t: NR(t).pop(1))
twin("nt_npot_pre_not_first", "'pre' is the first row", lambda t: NR(t).insert(0, {"pot": 0, "size": 2}))
twin("nt_npot_pre_not_ko", "is not a knockout / playoff stage", lambda t: NR(t)[0].__setitem__("pre", "nt.l.a:league"))
twin("nt_npot_pre_unknown", 'pre: no competition "zz"', lambda t: NR(t)[0].__setitem__("pre", "zz:qf"))
twin("nt_npot_pot_down", "never go down", lambda t: NR(t).__setitem__(2, {"pot": 0, "size": 0}) or NR(t).__setitem__(1, {"pot": 1, "size": 4, "tier": True}))
twin("nt_npot_after_rest", "a row after the 'rest' row", lambda t: NR(t).append({"pot": 2, "size": 2}))
twin("nt_npot_no_size", "a row has a size", lambda t: NR(t)[2].pop("size"))
twin("nt_npot_count", "pots.rows hold 9 fixed places, the stage has 8 teams", lambda t: NR(t).__setitem__(2, {"pot": 1, "size": 5}))
twin("nt_npot_bad_from", 'no ranking "zz"', lambda t: NP(t).__setitem__("from", "rank:zz"))
twin("nt_npot_overall", "unknown member 'overall'", lambda t: NP(t).__setitem__("overall", "final"))
twin("nt_npot_fifa_snapshot", "no snapshot", lambda t: NP(t).update({"from": "fifa_ranking", "snapshot": "fifa-2024-11-28"}))
twin("nt_npot_tier_first", "not the first row", lambda t: NR(t).__setitem__(0, {"pot": 0, "size": 4, "tier": True}))
twin("nt_npot_pre_and_tier", "'pre' or 'tier', not both", lambda t: NR(t)[0].update({"size": 4, "tier": True}))
PN = lambda t: NP(t)["pins"]
twin("nt_npot_pin_unknown", "ZZZ is not in the NT registry", lambda t: PN(t)[0].__setitem__("nation", "ZZZ"))
twin("nt_npot_pin_twice", "FRA is pinned twice", lambda t: PN(t).append({"nation": "FRA", "pot": 1, "ref": REF}))
twin("nt_npot_pin_pre_pot", "is cut by 'pre' / 'tier' rows", lambda t: PN(t)[0].__setitem__("pot", 0))
twin("nt_npot_pin_no_row", "pot 2 has no plain row", lambda t: PN(t)[0].__setitem__("pot", 2))
twin("nt_npot_pin_no_ref", "a 'ref' {doc, article, url} is required", lambda t: PN(t)[0].pop("ref"))
twin("nt_npot_pin_no_rows", "pots.pins go with pots.rows", lambda t: NP(t).pop("rows"))
twin("nt_npot_pin_over_row", "pot 1: 2 pins in a row of 1", lambda t: NR(t).__setitem__(2, {"pot": 1, "size": 1}) or PN(t).append({"nation": "ESP", "pot": 1, "ref": REF}))
twin("nt_npot_pin_empty", "pots.pins: at least one pin", lambda t: NP(t).__setitem__("pins", []))
twin("nt_npot_tier_after_plain", "a 'tier' row completes a 'pre' row", lambda t: NR(t).insert(0, {"pot": 0, "size": 2}) or NR(t).pop(1))
twin("nt_npot_pin_member", "unknown member 'rank'", lambda t: PN(t)[0].__setitem__("rank", 1))
# a pot of pins only (its plain row dropped) + a pin into a later fixed row: the Gold Cup shape (host alone in its pot, a guest in the last)
gp = copy.deepcopy(ok); gp["id"] = "test.ntgcpin"; NP(gp)["rows"] = [{"pot": 0, "size": 1}, {"pot": 1, "size": 3}, {"pot": 2, "size": 4}]
NP(gp)["pins"] = [{"nation": "ALB", "pot": 0, "ref": REF}, {"nation": "FRA", "pot": 2, "ref": REF}]
json.dump(gp, open("tests/specs/nt-ok/nt-gcpin.json", "w"), indent=1)
twin("nt_orank_no_ranking", "missing 'ranking'", lambda t: OR(t)[2]["rank"].pop("ranking"))
GD = lambda t: t["competitions"][4]["stages"][0]["group_draw"]
twin("nt_gdr_no_ref", "a 'ref' {doc, article, url} is required", lambda t: GD(t)[0].pop("ref"))
twin("nt_gdr_span", "the stage has 2 groups", lambda t: GD(t)[0].__setitem__("groups", "A-C"))
twin("nt_gdr_span_inverted", "the stage has 2 groups", lambda t: GD(t)[0].__setitem__("groups", "B-A"))
twin("nt_gdr_span_syntax", "a letter or a span", lambda t: GD(t)[0].__setitem__("groups", "a"))
twin("nt_gdr_range_all", "says nothing", lambda t: GD(t)[0].__setitem__("groups", "A-B"))
twin("nt_gdr_unknown_tag", 'unknown tag "summer"', lambda t: GD(t)[6].__setitem__("tag", "summer"))
twin("nt_gdr_pot_range", "pot", lambda t: GD(t)[1].update({"pot": 2}))
twin("nt_gdr_no_class", "pot, tag or tags", lambda t: GD(t)[1].pop("tags"))
twin("nt_gdr_cap_zero", "cap", lambda t: GD(t)[1].__setitem__("cap", 0))
twin("nt_gdr_clash_self", "a pair of one nation", lambda t: GD(t)[2].__setitem__("clash", ["ARM", "ARM"]))
twin("nt_gdr_clash_unknown", "ZZZ is not in the NT registry", lambda t: GD(t)[2].__setitem__("clash", ["ZZZ", "ARM"]))
twin("nt_gdr_clash_max", "a clash has no max", lambda t: GD(t)[2].__setitem__("max", 1))
twin("nt_gdr_travel_no_max", "'max' pairs per group", lambda t: GD(t)[3].pop("max"))
twin("nt_gdr_travel_two_max", "share one max", lambda t: GD(t)[4].__setitem__("max", 2))
twin("nt_gdr_two_kinds", "a rule is one of", lambda t: GD(t)[2].__setitem__("travel", ["ALB", "BEL"]))
twin("nt_gdr_tag_twice", 'tag "winter" defined twice', lambda t: GD(t).append({"define_tag": "winter", "nations": ["ALB"], "ref": REF}))
twin("nt_gdr_tag_builtin", 'tag "unl_po" defined twice', lambda t: GD(t)[5].__setitem__("define_tag", "unl_po"))
twin("nt_gdr_tag_no_nations", "lists its nations", lambda t: GD(t)[5].pop("nations"))
twin("nt_gdr_six_tags", "at most 5 tags", lambda t: GD(t).extend({"define_tag": "t%d" % i, "nations": ["ALB"], "ref": REF} for i in range(5)))
twin("nt_gdr_no_pots", "needs the stage's pots", lambda t: t["competitions"][4]["stages"][0].pop("pots"))
twin("nt_gdr_not_groups", "goes on a groups stage", lambda t: KO(t).__setitem__("group_draw", [{"clash": ["ALB", "ARM"], "ref": REF}]))
twin("nt_gdr_unknown_member", "unknown member 'side'", lambda t: GD(t)[2].__setitem__("side", "loser"))
twin("nt_gdr_empty", "at least one rule", lambda t: t["competitions"][4]["stages"][0].__setitem__("group_draw", []))
twin("nt_gdr_pair_twice", "is listed twice", lambda t: GD(t).append({"clash": ["AUT", "ARM"], "ref": REF}))
NAT16 = ["ALB", "ARM", "AUT", "BEL", "CRO", "DEN", "ESP", "FRA", "GER", "ITA", "NED", "POR"]
twin("nt_gdr_33_pairs", "at most 32 clash + travel pairs", lambda t: GD(t).extend(
    {"travel": [a, b], "max": 1, "ref": REF} for a, b in [(a, b) for i, a in enumerate(NAT16) for b in NAT16[i + 1:]
                                                          if {a, b} not in ({"ALB", "ESP"}, {"BEL", "FRA"}, {"ARM", "AUT"})][:30]))
twin("nt_gdr_9_caps", "at most 8 cap rules", lambda t: GD(t).extend({"cap": 2, "pot": 1, "groups": "A", "ref": REF} for _ in range(7)))
