#!/usr/bin/env python3
"""Golden checker for the PENDING club KO specs (tests/specs/club-pending/*.json; not compiled: the club KO plan path is
MC 26/11 G0-G4). Coppa Italia 2026-27 (CU 253 art. 3 + Allegato 1):
- every entry slot 1..44 enters exactly once, in the round its slot band says (R0 37-44, R1 9-36, R3 1-8);
- every winner reference Rk.j is used exactly once, by round k + 1 (the tree is complete, one champion);
- tie counts halve 8 -> 4 -> 16 -> 8 -> 8 -> 4 -> 2 -> 1 clubs (preliminary 8, R32 = 4 + 28, R16 8 + 8 seeds);
- home = lowest ENTRY slot: static R0 / R1 homes (the slot side in every R1 tie with a preliminary winner); the dynamic cases
  of MC's G3 twin: a seed v an R2 winner (the seed hosts whoever won), two R1 winners meeting (both outcomes), the SF 2nd leg;
- the 2025-26 seeding golden: holder + champion + league order skipping the holder = the published 8, and Allegato 1's
  R3 order 1,8,5,4 | 3,6,7,2 gives the published halves;
- seating (art. 3.1, MC 27/11): slots 1-36 of 2024-25 and 2025-26 rebuilt from last season's A / B tables, play-off and
  play-out = the published tabellone; slot 24 with no play-off final (synthetic, reading B; reading A shown);
- real R0 / R1 home sides = lowest_entry except the listed art. 5 organiser inversions (not modelled);
- same-stadium inversion keepers per round (art. 3.2-3.7): R0-R2 lowest entry, R3-R5 holder then last-season league
  place (R5: the keeper hosts the return); the real 2024-25 clashes (hosted on different days) and the synthetic cases.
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


def seed8(holder, a):
    """art. 3.1 a-b + Lega practice 2025-26: n.1 holder, n.2 champion (2nd if the holder won), league order skipping the holder"""
    seeds = [holder, a[1] if a[0] == holder else a[0]]
    return seeds + [c for c in a if c not in seeds][:8 - len(seeds)]


def seats(e, reading='B'):
    """slots 1..36 (art. 3.1 a-e) from last season's tables; returns (list, remaining-B count)"""
    a, b = e['serie_a'], e['serie_b']
    seeds = seed8(e['holder'], a)
    nonseed = [c for c in a[:17] if c not in seeds][:9]
    prom = [b[0], b[1], e['playoff_winner']]
    rel = a[17:20]
    pow_ = e.get('playout_winner')
    rem = [c for c in b[:15 if pow_ else 16] if c not in prom and c != e.get('playoff_loser')] + ([pow_] if pow_ else [])
    if e.get('playoff_loser'):
        s24, rest = e['playoff_loser'], rem
    elif reading == 'B':
        s24, rest = rem[0], rem[1:]
    else:
        s24, rest = rem[12], rem[:12]
    return seeds + nonseed + prom + rel + [s24] + rest, len(rem)


def rank(club, e):
    """last season's league place across divisions (A above B)"""
    t = e['serie_a'] + e['serie_b']
    return t.index(club) if club in t else 99


def keeper(rnd, clubs, inv, e, slot=None, holder=None):
    """the club of a stadium group that keeps its home game (art. 3.2-3.7); clubs = the group's clubs hosting that day"""
    kind = inv['keeper'][rnd]
    if kind == 'lowest_entry':
        return min(clubs, key=lambda c: slot[c])
    h = holder or e['holder']
    return min(clubs, key=lambda c: (c != h, rank(c, e)))


def check_seating(d, tree):
    bad = []
    g = d['seating_golden']
    for ed in ('2024_25', '2025_26'):
        got, n = seats(g[ed])
        if got != g[ed]['slots']:
            bad.append(f'{ed} seats: ' + ', '.join(f'{i}: {x} != {y}' for i, (x, y) in enumerate(zip(got, g[ed]['slots']), 1) if x != y))
        if n != 12:
            bad.append(f'{ed}: {n} remaining B clubs, not 12')
    sy = g['synthetic_no_final']
    e = dict(g[sy['base']], playoff_winner=sy['playoff_winner'], playoff_loser=None)
    got, n = seats(e)
    if n != 13 or got[23] != sy['slot24'] or got[24:36] != sy['slots25_36']:
        bad.append(f'no-final fallback (B): {n} remaining, 24 = {got[23]}, 25-36 = {got[24:36]}')
    if seats(e, 'A')[0][23] != sy['slot24_reading_A']:
        bad.append('no-final fallback reading A')
    # real R0 / R1 home sides vs lowest entry (art. 3.2 / 3.3); mismatches = the art. 5 list
    for ed, r in d['r1_real_homes'].items():
        if ed == 'note':
            continue
        name = dict(enumerate(g[ed]['slots'] + r['c_slots'], 1))
        slot = {c: s for s, c in name.items()}
        win = {f'R0.{j}': c for j, c in enumerate(r['r0_winners'], 1)}
        for j, (x, y) in enumerate(tree['R0'], 1):
            pair = {name[int(x[1:])], name[int(y[1:])]}
            if win[f'R0.{j}'] not in pair:
                bad.append(f'{ed} R0.{j}: winner {win[f"R0.{j}"]} not in {pair}')
        art5 = {a.split(' v ')[0] + ' ' + a.split('(')[1][:2] for a in r['art5']}
        seen = set()
        for rnd in ('R0', 'R1'):
            for j, ((x, y), real) in enumerate(zip(tree[rnd], r[rnd]), 1):
                cx, cy = [name[int(z[1:])] if z[0] == 's' else win[z] for z in (x, y)]
                want = min((cx, cy), key=lambda c: slot[c])
                if real not in (cx, cy):
                    bad.append(f'{ed} {rnd}.{j}: real home {real} not in {cx} v {cy}')
                elif real != want:
                    seen.add(f'{real} {rnd}')
        if seen != art5:
            bad.append(f'{ed} art. 5 inversions {sorted(seen)} != listed {sorted(art5)}')
    # same-stadium keepers
    inv = d['inversion']
    grp = {c: i for i, gr in enumerate(inv['stadium_groups']) for c in gr}
    e24, e25 = g['2024_25'], g['2025_26']
    slot24 = {c: s for s, c in enumerate(e24['slots'], 1)}
    for c in d['inversion_golden']['real_2024_25']['cases']:
        if grp.get(c['keep'], -1) != grp.get(c['other'], -2) or keeper(c['round'], [c['keep'], c['other']], inv, e24, slot24) != c['keep']:
            bad.append(f'real 2024-25 {c["round"]} {c["keep"]}/{c["other"]}: option (ii) keeper')
    s1, s5, s3 = d['inversion_golden']['synthetic']
    slot = {c: s for s, c in enumerate(e25['slots'], 1)}
    slot.update({c: int(s) for s, c in s1['slots'].items()})
    r, j = s1['inverted_tie'].split('.')
    other = [c for c in s1['slots'].values() if c != s1['keeper']][0]
    if keeper('R1', list(s1['slots'].values()), inv, e25, slot) != s1['keeper'] or f's{slot[other]}' != tree[r][int(j) - 1][0]:
        bad.append('synthetic R1 (lowest entry keeps; the other club\'s tie inverted)')
    sw = lambda t, a, b: [b if c == a else a if c == b else c for c in t]  # noqa: E731
    e5 = dict(e25, serie_a=sw(e25['serie_a'], *s5['swap_a']), serie_b=sw(e25['serie_b'], *s5['swap_b']))
    slot5 = dict(slot, **{c: int(n) for n, c in s5['slots'].items()})
    if keeper('R1', [s5['keeper'], s5['other']], inv, e5, slot5) == s5['keeper'] or \
            keeper('R5', [s5['keeper'], s5['other']], inv, e5, slot5) != s5['keeper']:
        bad.append('synthetic R5 (league place, keeper hosts the return)')
    if keeper('R3', [s3['keeper'], s3['other']], inv, e25, slot, s3['holder']) != s3['keeper']:
        bad.append('synthetic R3 (the holder keeps)')
    if [inv['keeper'][k] for k in ('R0', 'R1', 'R2', 'R3', 'R4')] != ['lowest_entry'] * 3 + ['holder_then_league_place'] * 2:
        bad.append('keeper per round (art. 3.2-3.6)')
    return bad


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
    seeds = seed8(g['holder'], top)
    if seeds != g['seeds']:
        bad.append(f'seeding rule {seeds} != published {g["seeds"]}')
    order = [int(a[1:]) for a, _ in tree['R3']]
    halves = [[g['seeds'][s - 1] for s in order[:4]], [g['seeds'][s - 1] for s in order[4:]]]
    if halves != g['halves']:
        bad.append(f'halves {halves} != published {g["halves"]}')
    if order != [1, 8, 5, 4, 3, 6, 7, 2]:
        bad.append(f'R3 seed order {order}')
    bad += check_seating(d, tree)
    return bad, (f'44 slots once each in their band round; tree complete (4/16/8/8/4/2/1 ties, every winner used once); '
                 f'home lowest_entry static R0/R1, seed hosts every R3 tie, R2.1 {len(cases)} outcomes; deciders CU 253; '
                 f'2025-26 seeds {"/".join(seeds)} + halves = published; seats 1-36 of 2024-25 + 2025-26 = published, no-final '
                 f'slot 24 (synthetic); real R0/R1 homes = lowest entry but 7 art. 5; inversion keepers per round (real + synthetic)')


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
