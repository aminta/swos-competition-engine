#!/usr/bin/env python3
"""rank_band leagues in an interim overall ranking (row 54, MC 01/12 item 46 (b): UNL 2028-29's leagues take their nations from UNL 2026-27's
stored final overall ranking, no placeholder list): swcc counts a rank_band competition's places (its `count`) in interim_overall, as it counts
a `nations` list. Writes tests/specs/nt-pp/nt-band-interim.json (two leagues 1-18 / 19-36 -> 36 ranked, bands tile 1..36: valid) and its red
tests/specs/nt-bad/nt_band_interim_past.json (a band at place 37: "past the 36 ranked teams" - before the fix swcc said "past the 0")."""
import copy, json, os
T = os.path.join(os.path.dirname(os.path.abspath(__file__)), "specs")
base = json.load(open(os.path.join(T, "nt-pp", "nt-band-xspec.json")))
REF = {"doc": "Test regulations", "article": "Art. 1", "url": "https://example.org/reg.pdf"}
q = base["competitions"][0]
r = copy.deepcopy(q)
r["id"] = "nt.r"
r["names"] = {k: [v[0] + " B", v[1] + "B"] for k, v in q["names"].items()}
r["participants"] = dict(q["participants"], places="19-36")
bands = [{"places": "%d-%d" % (3 * i + 1, 3 * i + 3), "sources": [{"kind": "group_pos", "league": lg, "group_pos": [p], "take": "all"}]}
         for i, (lg, p) in enumerate([(lg, p) for lg in ("nt.q", "nt.r") for p in range(1, 7)])]
base["competitions"].append(r)
base["rankings"] = [{"id": "nr", "individual": {"criteria": ["group_position", "points", "goal_difference", "goals_for"], "ref": REF},
                     "interim_overall": {"leagues": ["nt.q", "nt.r"], "ref": REF},
                     "final_overall": {"bands": bands, "ref": REF}}]
json.dump(base, open(os.path.join(T, "nt-pp", "nt-band-interim.json"), "w"), indent=1)
bad = copy.deepcopy(base)
bad["rankings"][0]["final_overall"]["bands"][-1]["places"] = "35-37"
bad["_expect"] = "place 37 is past the 36 ranked teams"
json.dump(bad, open(os.path.join(T, "nt-bad", "nt_band_interim_past.json"), "w"), indent=1)
