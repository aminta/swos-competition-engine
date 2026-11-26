#!/usr/bin/env python3
"""Golden checker for the PENDING club KO specs (tests/specs/club-pending/*.json; not compiled: the club KO plan path is
MC 26/11 G0-G4). Coppa Italia 2026-27 (CU 253 art. 3 + Allegato 1):
- every entry slot 1..44 enters exactly once, in the round its slot band says (R0 37-44, R1 9-36, R3 1-8);
- every winner reference Rk.j is used exactly once, by round k + 1 (the tree is complete, one champion);
- tie counts halve 8 -> 4 -> 16 -> 8 -> 8 -> 4 -> 2 -> 1 clubs (preliminary 8, R32 = 4 + 28, R16 8 + 8 seeds);
- home = lowest ENTRY slot: static R0 / R1 homes (the slot side in every R1 tie with a preliminary winner); the dynamic cases
  of MC's G3 twin: a seed v an R2 winner (the seed hosts whoever won), two R1 winners meeting (both outcomes), the SF 2nd leg;
- the 2025-26 seeding golden: holder + champion + league order skipping the holder = the published 8, and Allegato 1's
  R3 order 1,8,5,4 | 3,6,7,2 gives the published halves.
Exit 1 on any failure."""
import itertools
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))


def entry(ref, tree, memo):
    """the set of entry slots that can arrive through ref"""
    if ref[0] == 's':
        return {int(ref[1:])}
    if ref not in memo:
        r, j = ref.split('.')
        a, b = tree[r][int(j) - 1]
        memo[ref] = entry(a, tree, memo) | entry(b, tree, memo)
    return memo[ref]


def winner(ref, tree, pick):
    """the entry slot that arrives through ref when pick(round, tie, a, b) chooses the winner's slot"""
    if ref[0] == 's':
        return int(ref[1:])
    r, j = ref.split('.')
    a, b = tree[r][int(j) - 1]
    return pick(r, int(j), winner(a, tree, pick), winner(b, tree, pick))


def check_ci(d):
    bad = []
    rounds = d['rounds']
    tree = {r['id']: r['ties'] for r in rounds}
    band = {}
    for b in d['slots']:
        for s in range(b['slots'][0], b['slots'][1] + 1):
            if s in band:
                bad.append(f'slot {s} in two bands')
            band[s] = b['enters']
    if sorted(band) != list(range(1, 45)):
        bad.append(f'slots {sorted(set(range(1, 45)) - set(band))} missing')
    seen_s, seen_w = {}, {}
    for r in rounds:
        for j, t in enumerate(r['ties'], 1):
            if len(t) != 2:
                bad.append(f'{r["id"]}.{j}: not a pair')
            for x in t:
                if x[0] == 's':
                    seen_s.setdefault(int(x[1:]), []).append(r['id'])
                else:
                    seen_w.setdefault(x, []).append(r['id'])
    for s in range(1, 45):
        if seen_s.get(s) != [band.get(s)]:
            bad.append(f'slot {s}: enters {seen_s.get(s)}, band says {band.get(s)}')
    ids = [r['id'] for r in rounds]
    for k, r in enumerate(rounds[:-1]):
        for j in range(1, len(r['ties']) + 1):
            ref = f'{r["id"]}.{j}'
            if seen_w.get(ref) != [ids[k + 1]] and not (ids[k] == 'R0' and seen_w.get(ref) == ['R1']):
                bad.append(f'{ref}: used by {seen_w.get(ref)}')
    if len(seen_w) != sum(len(r['ties']) for r in rounds[:-1]):
        bad.append('a winner reference to no tie')
    if [len(r['ties']) for r in rounds] != [4, 16, 8, 8, 4, 2, 1]:
        bad.append(f'tie counts {[len(r["ties"]) for r in rounds]}')
    memo = {}
    if entry('R6.1', tree, memo) != set(range(1, 45)):
        bad.append('the final is not reachable from every slot')
    homes = [r['home'] for r in rounds]
    if homes != ['lowest_entry'] * 5 + ['lowest_entry_second_leg', 'neutral_drawn']:
        bad.append(f'home kinds {homes}')
    if [r['decider'] for r in rounds] != [['penalties']] * 5 + [['aggregate', 'extra_time', 'penalties'], ['extra_time', 'penalties']]:
        bad.append('deciders (MC 26/11 CU 253: no extra time before the semis)')
    # home = lowest entry slot. R0: the lower slot hosts (40 v 44 -> 40). R1 with a preliminary winner: the R1 slot hosts whoever won.
    for r in ('R0', 'R1'):
        for j, (a, b) in enumerate(tree[r], 1):
            ea, eb = entry(a, tree, memo), entry(b, tree, memo)
            if not max(ea) < min(eb):
                bad.append(f'{r}.{j}: home not static (lowest entry on the left): {sorted(ea)} v {sorted(eb)}')
    # dynamic (G3 twin): a seed v an R2 winner - the seed hosts in every outcome
    for j, (a, b) in enumerate(tree['R3'], 1):
        if not (a[0] == 's' and int(a[1:]) <= 8 and min(entry(b, tree, memo)) > 8):
            bad.append(f'R3.{j}: not seed v R2 winner')
    # two R1 winners meeting (R2.1 = W(16-P1) v W(24-36)): every outcome, home = the lower entry slot of the two winners
    cases = []
    for w1, w2 in itertools.product(sorted(entry('R1.1', tree, memo)), sorted(entry('R1.2', tree, memo))):
        cases.append((w1, w2, min(w1, w2)))
    want = {(16, 24): 16, (16, 36): 16, (40, 24): 24, (44, 36): 36, (40, 36): 36}
    for (w1, w2), h in want.items():
        if (w1, w2, h) not in cases:
            bad.append(f'R2.1 case {w1} v {w2} -> home {h} missing')
    # SF 2nd leg: QF winners 1 (seed 1's quarter) v 8's - lowest entry hosts the RETURN leg
    lo = lambda r, j, a, b: min(a, b)  # noqa: E731  (the better slot always wins: 1 v 8 ... the seeds reach the quarters)
    if [winner(f'R4.{j}', tree, lo) for j in range(1, 5)] != [1, 4, 3, 2]:
        bad.append(f'QF winners (better slot wins) {[winner(f"R4.{j}", tree, lo) for j in range(1, 5)]}')
    hi = lambda r, j, a, b: max(a, b)  # noqa: E731  (the worse slot always wins: the preliminary clubs go far)
    if winner('R6.1', tree, hi) not in (43, 44):
        bad.append(f'worst-slot path: {winner("R6.1", tree, hi)}')
    # 2025-26 seeding golden
    g = d['seeding_golden_2025_26']
    top = g['serie_a_2024_25_top']
    seeds = [g['holder'], top[1] if top[0] == g['holder'] else top[0]]
    seeds += [c for c in top if c not in seeds][:8 - len(seeds)]
    if seeds != g['seeds']:
        bad.append(f'seeding rule {seeds} != published {g["seeds"]}')
    order = [int(a[1:]) for a, _ in tree['R3']]
    halves = [[g['seeds'][s - 1] for s in order[:4]], [g['seeds'][s - 1] for s in order[4:]]]
    if halves != g['halves']:
        bad.append(f'halves {halves} != published {g["halves"]}')
    if order != [1, 8, 5, 4, 3, 6, 7, 2]:
        bad.append(f'R3 seed order {order}')
    return bad, (f'44 slots once each in their band round; tree complete (4/16/8/8/4/2/1 ties, every winner used once); '
                 f'home lowest_entry static R0/R1, seed hosts every R3 tie, R2.1 {len(cases)} outcomes; deciders CU 253; '
                 f'2025-26 seeds {"/".join(seeds)} + halves = published')


def main():
    d = os.path.join(HERE, 'specs', 'club-pending')
    fail = 0
    for f in sorted(os.listdir(d)):
        if not f.endswith('.json'):
            continue
        spec = json.load(open(os.path.join(d, f)))
        bad, msg = check_ci(spec) if spec['id'] == 'ita.coppa-italia' else (['no checker for ' + spec['id']], '')
        if bad:
            fail = 1
            print(f'FAIL {f}: ' + '; '.join(bad))
        else:
            print(f'PASS {f}: {msg} (PENDING: {len(spec["pending"])} Davide questions)')
    return fail


if __name__ == '__main__':
    sys.exit(main())
