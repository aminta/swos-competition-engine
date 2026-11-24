# The fixture port: the exe adapter contract (PROPOSAL)

**Status:** proposal, 12/11/2026. It is written for MC and Motore. Davide has not given the GO for the port yet.
**Sources:**
- Fable's review `exe-friction-fable-20261112.md`, option B (the port) plus D (views) and E (one save block);
- `competition-engine-proposal.md` §4.7 (calendar) and §5 (the driver loop);
- the Mod's `ko_one` (gplay.c), the existing one-tie slot-4 path used by the Coppa D, the supercups and NZ's GF;
- `notes/engine/save-ledger.md` (SWC1).

## 1. What the port is

The engine owns the whole season of every **non-league** competition: its entrants, draws, calendar and the
simulation of every match the career club does not play. The league stays in slot 0, a hybrid, as now.

The exe adds one generic adapter, written once. At every calendar advance it asks: *does the career club play a
fixture starting in this unit?*
- If yes, it builds that one tie in slot 4 with the existing `ko_one` path, lets the game play it, then submits the
  result.
- A fixture is installed only once it is known, so no placeholders are needed. That removes the nz-phantom class
  of bug.
- Matches without the career club never touch a slot. The engine plays them itself, through the host's simulation
  callback.

**Words used below:**
- **unit**: one step of the game's career calendar, the week index the exe already uses (`GP_WK`).
- **team word**: the game's 16-bit club id, file and ordinal (`team[j]` in `ko_one`).

## 2. The event record: `SwcFixture` (32 B, fixed, little-endian, no pointers)

| Off | Type | Field | Meaning |
|---|---|---|---|
| 0 | u32 | `match_id` | engine-unique within the season (stage, round, tie); the key for the result |
| 4 | u16 | `unit1` | calendar unit of the first leg (after the current unit, as `ko_one`'s `d1`; the game's calendar skips units, probe 42-fprobe) |
| 6 | u16 | `unit2` | second leg's unit; = `unit1` for one leg |
| 8 | u16 | `comp_id` | the competition's index in the world spec (FORMAT, WINNERS, zone colours read it) |
| 10 | u16 | `label_id` | the string key of the round's name (4 languages; ≤ 35 B title, ≤ 70 px calendar label: checked at build) |
| 12 | u16 | `home` | team word of the first leg's host. In slot 4 the game always hosts `team[0]` (probe Q10), so on neutral ground this is the first named side |
| 14 | u16 | `away` | team word |
| 16 | u8 | `legs` | 1 or 2 |
| 17 | u8 | `level` | what settles a tie still level after the play. Only what the slot-4 contest byte can express (gplay.c:37; `ko_one`'s byte at gplay.c:1394 / 1544: legs 0x80 / 0x01, ET 0x10, PENS 0x04): `ET_PENS`, `PENS`, `ET_BETTER`, `AWAY_PENS`, `AWAY_BETTER`; and `NONE` (0, one leg only): nothing after 90', a level score is a draw (a friendly). swcc refuses the table rules (`BETTER`, `BETTER_PTS`, `SECOND`) for a port stage. A replay is never a level: it is a new fixture the engine emits (flag bit 1) |
| 18 | u8 | `neutral` | 1 = neutral ground (one leg only). For display and the engine's sim only: the slot-4 contest has no neutral venue, the game hosts `team[0]` (probe Q10) |
| 19 | u8 | `kind` | the exe's contest kind for screens and trophies (`K_SC`, `K_CUPD`, `K_GF`, new `K_PORT`) |
| 20 | u8 | `lfile` | the team file whose names the contest header lists (`ko_one`'s `lfile`) |
| 21 | u8 | `flags` | bit 0 career club home in leg 1; bit 1 replay of an earlier `match_id`; bit 2 friendly (no trophy, no cards carried) |
| 22 | u16 | `prev_id` | low 16 bits of the replayed tie's `match_id` (flag bit 1), else 0 |
| 24 | u8[8] | `names` | the contest header's 8 name bytes (`ko_one`'s `names`), filled by the engine from `label_id` |

**Rules the engine guarantees, checked by swcc and by `swc_port_poll` at run time:**
1. No club in two fixtures in one unit. This includes the league's own matchday for that unit, read from the
   host's league calendar callback.
2. `unit1` is greater than the unit just played.
3. A two-leg fixture has `unit2 > unit1`.
4. A fixture is only emitted once both sides are known. There are no placeholders.
5. A club's port fixtures never overlap (every club's, so a career club change keeps it true). Slot 4 is never
   cleared: the next install overwrites it (probe Q2 / Q3: a cleared pointer is read by the fixtures list,
   `CareerGameListCommon` `[ptr+5]`). The next fixture is installed at the game's advance before its `unit1`, so the
   one before must end strictly earlier: `unit2` < that install unit (the host's `prev_unit`; the calendar skips
   units).
6. **No port fixture inside a slot-4 reserved window** (MC's review, fixport-r6 b287364). The exe's own slot-4 users
   each reserve a window for a club's division: [B, E], where B is the unit whose calendar advance builds that
   contest and E is the unit of its last match. The users are dplay's play-offs and gp_lend at the season end, the
   Apertura / Clausura finals (gp_s3 / gp_lend on split leagues), gplay's mid-season stages, the Coppa D, and the
   supercups at the season start. A fixture is outside a window when it is done before B (`unit2` < B) or installed
   at or after E (its install unit, the advance before `unit1`, >= E: the advance from E runs after E's matches,
   probe fprobe-clash98; there is no slot clear, rule 5). Both clubs'
   divisions' windows count (the host's `slot4_windows(team)`). So at the season end, with L = the unit whose advance
   builds the play-offs (for dplay and gp_lend, the division's last league unit), every fixture has `unit2` < L.
   Probe Q6 (12/11, remote/fprobe-send3 vs fprobe-send-ctl) shows that a fixture left pending into such a window
   makes the game skip the play-off silently.
   - **swcc** computes every window from the stage / pack tables (never by hand) and refuses a stage that meets one,
     through the same `sr_port_check`: `port: fixture <stage> [<u1>, <u2>] meets slot-4 window [<B>, <E>] of <user>
     (<division>)`.
   - **At run time**, `sr_port_poll` reads the windows live (a club change, a window known late) and returns
     `SR_PORT_E_SLOT4_RESERVED` (swcc's `SWC_E_SLOT4_RESERVED`, < 0; `SR_PORT_E_SEASON_END` / `_R6` are aliases) for a
     due fixture that meets one. It is never handed to the adapter. The adapter logs the refusal (harness line
     `[port] refused <stage> <u1>/<u2>: <user> [<B>, <E>]`), leaves slot 4 to the exe's user and calls
     `sr_port_missed`, which plays the fixture with the engine's simulation. A fixture not yet due stays queued, so
     no result appears before its date (views, draws); it is refused and simulated when its turn comes. A fixture is
     never installed into a window, nor deferred into one, and a refusal is never silent.
7. **No leg of a port fixture inside a national-team window** (5.0 E4, MC 21/11). The host's `nt_windows(team)`
   gives the NT windows [B, E] of the team's country, both inclusive, in the same units as `unit1` / `unit2`. In the
   Mod they come from the FIFA match calendar (fifawin.py through cal.fifa_windows): every CLUB window for every
   country, and a final tournament (AFCON, Gold Cup) for its own confederation's countries only. The check is per
   leg, unlike rule 6: a fixture breaks rule 7 when `unit1`, or `unit2` of a two-legged tie, lies in a window of
   either club. The install unit plays no part, so a tie with leg 1 before a window and leg 2 after it is accepted
   (a real case: the European knockout rounds around the March window). Rule 7 is checked after rule 6 (one code a
   fixture, rule 6's first) wherever rule 6 is: at add / check, live (never on a PLAYED fixture), at poll
   (`SR_PORT_E_R7`, alias `SR_PORT_E_NT_WINDOW`: refused and then simulated by `sr_port_missed`, as rule 6) and at
   revalidation. A host without `nt_windows` (NULL, the struct's last member) has no rule 7. More than
   `SR_PORT_NT_WINDOWS` (16) windows, or a negative count, refuses the fixture.
8. **A national-team fixture: `SR_PORT_F_NT` (8)** (5.0 N4, the dual job; the Mod's nt_port.h v2, MC GO 22/11). It is
   a match of the managed nation, and its sides are NT team words.
   - Rule 7 does not apply. Instead every leg must lie inside ONE window from `nt_windows` of either side, else
     `SR_PORT_E_NT_OUTSIDE` (-26). In the Mod an NT word answers its window's NT matchday weeks, a club word the club
     match day units. No callback, or a list it cannot hand over, means not inside (fail closed).
   - Only the NT producer queues one: `sr_port_add` refuses the flag with `SR_PORT_E_NT_PRODUCER` (-27); the one way
     in is `sr_port_add_nt`.
   - Rule 6 is off for it: which game slot it uses (slot 4, or slot 3 when a straddling club tie holds slot 4) is the
     adapter's choice at install. Rules 1-5 apply as for any fixture (two NT matches of one nation never overlap).
   - It is always the career's (installed, never simulated by `sr_port_advance`) while queued. When the job ends,
     `sr_port_nt_drop` simulates every queued one.
   - It is never saved (§5).

## 3. The result record: `SwcPortResult` (16 B)

| Off | Type | Field | Meaning |
|---|---|---|---|
| 0 | u32 | `match_id` | the fixture's |
| 4 | u8[2] | `g90` | leg 1 goals after 90', as played (that leg's home / away) |
| 6 | u8[2] | `g90b` | leg 2 goals after 90', as played (that leg's home / away; 0 for one leg). The engine converts; the adapter never swaps |
| 8 | u8[2] | `get` | goals in extra time (the deciding leg), 0xFF = no extra time |
| 10 | u8[2] | `pens` | the shoot-out, 0xFF = none |
| 12 | u8[2] | `cards` | fair-play points per side (yellow 1, red 3), for rules that need them |
| 14 | u8 | `status` | 0 played, 1 forfeit home, 2 forfeit away, 3 abandoned (replay) |
| 15 | u8 | `winner` | 0 home, 1 away, 2 a draw (`NONE` only), as the game decided it. The engine checks it against its own reading of the goals and `level`. A mismatch is refused at run time with a message, never silently overridden |

## 4. Mapping onto the driver loop (§5)

§5's loop is pull-based for a whole season. The port drives it from the exe's calendar, one unit at a time:

```c
/* At every calendar advance to `unit` (gp_adv, after the league's matchday):           */
SwcStatus swc_port_advance(SwcSeason *s, uint16_t unit);      /* the engine plays every non-career fixture up to unit
                                                                  (swc_next_event + the host's sim callback +
                                                                  swc_submit_result, inside the engine)          */
SwcStatus swc_port_poll(SwcSeason *s, uint16_t unit, uint16_t next_unit, SwcFixture *fx);   /* 1 = the career club's next fixture starts
                                                                  at unit1 <= next_unit (the game's next advance:
                                                                  its calendar skips units): install it now;
                                                                  0 = none; < 0 a broken calendar rule (§2)      */
/* When the slot-4 contest has been played (slot 4 free again, both legs done):          */
SwcStatus swc_port_result(SwcSeason *s, const SwcPortResult *r); /* = swc_submit_result(match_id, ...) */
```

- `swc_port_advance` is §5's loop restricted to the MATCH events whose unit is ≤ `unit` and that do not involve
  the career club. It also passes DRAW_DONE and STAGE_END events on, so the views (option D) can refresh.
- `swc_port_poll` is §5's `swc_next_event` filtered to the career club's MATCH events. While a fixture is installed
  and not yet submitted, it returns that same fixture again; nothing new is emitted.
- `swc_port_result` is `swc_submit_result`. The engine then resolves the tie and its links.
- **A missed fixture** (`SR_PORT_E_MISSED`: the career club's fixture with `unit1` <= the current unit, never
  installed, e.g. no poll at the advance before it): the exe calls `sr_port_missed`, which plays it with the engine's simulation like a club
  change, logs a line and polls again. It is never installed into the past (Motore's probe M1).
- **After a load** the FP section has no host, so rule 1 is not checked there: at the first advance after a load the
  exe calls `sr_port_revalidate` (the same `sr_port_check` WITH `league_plays`). A clash with the league is then a
  refusal and a message at that moment, never a silent double booking.
- **Career club change mid-season** (a job offer taken): the pending fixture leaves the port and the engine's
  simulation plays it (slot 4 is left as it is: the next install overwrites it). `swc_port_poll` then starts again for the new club.
- **Trophies are a port duty.** The game's own credit (`cseg_3D7CB`) covers only the slot-3 winner (`D8CBE`,
  `D6C64` / `66` / `68`; gplay.py:1309, 2307), so it never sees a port title. At a port competition's final, the
  adapter itself credits WINNERS ('WN'), the management record and the season review. A friendly (flag bit 2) is
  credited nowhere.
- **The adapter's own guard (rule 6)**, independent of the engine, uses the same windows: no install when
  [GP_WK + lead, unit2] meets a reserved window of the career division that is still pending. It covers an old or
  corrupt save, and a table rebuilt mid-season. A refused install is logged with `SWC_E_SLOT4_RESERVED`'s line, and
  slot 4 stays with the exe's user (Motore + MC, gplay.c gate).
- Season end is unchanged: `swc_season_end` gives the next entrants. The league's own season end still runs in the
  exe, so the port adds no hook to `cseg_91428`.

## 5. The save block (option E)

**Size (the exe budgets it):** `SR_PORT_MAX` = 48 fixtures a season (headroom: the real consumers need ~25: supercups,
Coppa D, deciders, 4 friendlies, Recopa / IC); `sizeof(sr_port)` = `SR_PORT_SIZE` = **2368 B**, asserted at compile
time in swosrules.h. It does not fit gplay's .bss (the 1-bank case has 0x126 B of headroom, backlog-42): it goes in
an obj4 data block or a page of its own. The FP section is at most 20 + 48 x 49 = 2372 B (sr_port_save_size).

There is one SWC1 block, the existing grow-able `'EN'` item (swe.c). Its 20-B header already has the version, world,
spec hash, season, flags and seed. The port adds:
- **Section `FP`** (the port's state): u16 version (1; a version 0 section is still read, and refused if it holds a `NONE` fixture, a level v0 did not have); u32 pack hash; u32 `pending` (the installed, not yet submitted
  `match_id`, or 0); then each port competition's state as the engine serialises it (named fields; no pointers, no
  addresses). The slot-4 contest buffer itself is saved by the game, as today: after a load, `pending` and that
  buffer must agree, and a mismatch is a refusal (a message), never a guess. A career club change sets `pending`
  to 0 once the engine has simulated the removed fixture (§4).
- **Folding** GP / GS / CE / CT / CD / SC into SWC1 sections uses the existing mechanism:
  - `engine.retire_item` makes each old item load-only;
  - `swe_import` turns it into a section on a save from before;
  - each item's 4-B header comes free;
  - the ledger bound holds: SWC1 ≤ the retired items + 239 B.
- **F_NT fixtures are never written** (5.0 N4). `n` counts the other fixtures, and a pending F_NT is written as
  pending 0, so the format, `SR_PORT_SIZE` and the Mod's FP_HASH are unchanged. A section holding an F_NT row is
  refused (`SR_PORT_E_SAVE`). After a load the producer rebuilds the F_NT rows with the same match ids, and
  `sr_port_reinstall(id)` marks the one the game slot still holds as installed again.
- A pack hash different from the save's is refused with a clear message (proposal §7).
- **Gates:** oldsave and mestre on the release recipe, and career_20seasons with C20_SEASONS=2. Every load-path
  change already requires these.

## 6. The first consumers

Every consumer's titles are credited by the port (§4, trophies), never by the game's slot-3 path.

| Release | Competition | Replaces |
|---|---|---|
| 4.1.3 | Recopa Sudamericana and the Intercontinental at their real weeks | the planned "second contest slot" (1.5–2 days), a fifth ad-hoc path |
| 4.2 | the supercups, season 1 included | `gp_adv` "slot 4 free" building (`supercups.md`, `csup.md`) |
| 4.2 | Coppa Italia Serie D | `ko_one` calls in `cd_*` |
| 4.2 | the Serie D deciders | `integratore-serieD-ties.md` §7, `motore-slot3.md` |
| 4.2 | Marco's preseason friendlies (4 a season, foreign clubs) | new: `flags` bit 2, no trophy |
| 4.3 | the FIFA windows (national teams interleaved with the clubs) | prerequisite of NT play |

## 7. The slot-4 DOSBox probe: the questions it must answer (MC / Motore, on Davide's GO)

Fable could not verify these from `ref/swos.asm`. One probe build answers them all. Each answer is yes or no,
backed by a memory read and a screenshot.

1. **Install anywhere:** can a one-day type-1 contest (`ko_one`) be installed in slot 4 at an arbitrary unit W,
   while slots 1–3 are live? That includes slot 3 holding a two-leg continental segment between its legs. Does the
   calendar list it at W, and does the game play it at W?
2. **Remove after play:** after it has been played, is clearing slot 4 (the `D8CBA` pointer and its 0x443 buffer)
   safe? Does any reader still touch it: the calendar screen, the fixtures list, VIEW, the cups' finish
   (`cseg_92D55` / `9307A` / `9339D`) or the season end (`cseg_91428`)? Is a trophy credited (`cseg_3D7CB`), and
   can a friendly suppress that?
3. **Re-install:** can a second fixture be installed after the removal, a few units later (a supercup at W, a
   Coppa D tie at W+3)? Is there per-contest state outside the buffer that must be reset?
4. **Save / load in W**, in three states:
   - (a) installed, not yet played;
   - (b) leg 1 played, leg 2 pending;
   - (c) played, not yet removed.

   Does ProcessCareerFile rebuild the slot-4 pointer (gp_sync's D8CBA restore)? Does the tie continue exactly
   the same?
5. **Same-unit clash:** the week-104 case, Recopa and the Libertadores leg 2 in one unit. What does the game do
   if two slots hold a career match in one unit? Does one wait, does the game play both, or does it break? The
   engine's rule 1 (§2) forbids it, but the probe should record the failure mode.
6. **Season-end overlap:** what happens when the season end's own slot-4 users (the play-offs, `gp_s3busy`) meet a
   port fixture still installed? Can the port always hand slot 4 back before the last league unit, or does it need
   a guard?
7. **Effects carried over:** do cards, suspensions and injuries from a slot-4 match carry to the league matches,
   as they should for competitive ties? Can a friendly (flag bit 2) avoid carrying the suspensions?
8. **Result read-back:** where and when can the goals of both legs, extra time and penalties be read reliably?
   Is the contest buffer still intact after the last leg and before removal?
9. **Units outside the league's span:** can a fixture be installed before the league's first unit or after its
   last one (preseason friendlies, a late supercup), and does the calendar advance through it?
10. **Neutral ground:** can a one-leg slot-4 tie be played on neutral ground, and which flag picks the host?
11. **Stale list pointers:** after slot 4 is cleared, do VIEW WORLD and the COMPETIZ. list still work in the same
    unit, or do they read stale complist pointers?

If answer 1 or 4 is no, B needs a second virtual slot, and Fable's estimate rises by about 20 h. That decision
comes before any code.

**Answered by Motore's probe (42-fprobe 7ccf020):** Q1, Q3, Q4, Q9 yes. Q6: a port fixture pending into a slot-4 user's window drops the play-off silently (rule 6, reserved windows). Q2: slot 4 is never cleared (the fixtures
list dereferences the pointer), the next install overwrites it (rule 5). Q10: no neutral venue in slot 4, the game
hosts `team[0]`. The calendar skips units, hence `poll(unit, next_unit)` and rule 5 on the install unit. Q5-Q8:
running; the FP save stays version 0, a draft.

## 8. Risks (MC, 12/11)

- **R1:** the first consumer (Recopa / IC) starts only once the probe answers yes to Q1, Q4 and Q5. Otherwise it
  goes to MC's second-slot fallback. We never build both.
- **R2:** the GP / GS / CE / CT / CD / SC items are folded into SWC1 one item at a time. Each fold passes oldsave,
  mestre and career_20seasons with C20_SEASONS=2, and none ships in the same release as the first consumer.
- **R3:** Q7 (cards carried over) decides how the friendlies work. They may need a hook that restores the
  suspensions after the match.
- **R4:** the Q5 probe (the same-unit clash) runs with the DOSBox watchdog on.
