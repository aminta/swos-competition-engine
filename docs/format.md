# Compiled spec format (.SWC), format 2

> **In breve (IT).** Il formato binario che `swcc` scrive e il motore legge. **Big-endian**, come i dati di
> OpenSWOS (nati sull'Amiga): lo stesso file gira sull'exe DOS (i486), sugli host SDL e sull'Amiga m68k. Il lettore
> non legge mai strutture "in place": ogni campo passa dagli accessori big-endian e viene decodificato in record
> nativi nell'arena.

JSON is the format outside the game; inside, everything is data structures. `swcc` turns a spec (`schema/v1.md`)
into this binary; an engine decodes it once when it opens a world (reference reader: `format/swc_format.c`).

## Rules

- **Byte order: big-endian** for every multi-byte field (OpenSWOS's convention, `include/endian_helpers.h` there:
  data authored big-endian as on the Amiga, no-op reads on m68k). The reference accessors are
  `SWC_BE_READ_U16 / U32` and `SWC_BE_WRITE_U16 / U32` (`format/swc_format.h`), byte reads that work at any alignment
  on any host.
- **No struct casts over the buffer.** Records are decoded into native structs allocated in the arena, field by
  field, by the layout strings of `swc_layout()` (`'1'`, `'2'`, `'4'` = field sizes in order). File and native
  struct have the same field order and no padding; the engine checks each layout's size against `sizeof` at open and
  refuses (`SWC_E_FORMAT`) a compiler that lays a struct out differently. The build fails if engine code casts the
  spec buffer (`make test`, "no casts over the spec buffer").
- Strings (`STRS`) and byte lists (`TIEB`, `DECI`) stay in the buffer: the buffer must outlive the engine.
- Strings are in the **host's encoding** (the profile's `encoding`: `ascii`, or `latin1` + `overrides` for bytes
  such as OpenSWOS's `€` 0x9D); `swcc` converts from the JSON's UTF-8 and checks every byte against the profile's
  font.
- Sections start at 4-byte offsets (the reader does not need it; it keeps dumps readable).

## Layout

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | magic: the bytes `S W C B` |
| 4 | 2 | format = 2 (format 1 was the S0 little-endian draft: refused) |
| 6 | 2 | engine_min: lowest engine version that runs it |
| 8 | 4 | flags (0) |
| 12 | 2 | world: the host's world number |
| 14 | 2 | nsect: directory entries |
| 16 | 4 | hash: FNV-1a 32 of every byte after the directory |
| 20 | 4 | arena: an engine's worst-case working memory for this spec, beside the decoded records (≈ the file size) |
| 24 | 4 | length of the file |
| 28 | 4 | reserved (0) |
| 32 | 12 × nsect | directory: tag (4 ASCII bytes, e.g. `STRS`), offset, length |

| Tag | Record | Layout |
|---|---|---|
| `STRS` | bytes: NUL-terminated strings | — |
| `NAME` | id; per language (it, en, fr, de) long, short: string offsets | `444444444` |
| `CLUB` | id, name, host file, host ordinal, country, area | `442222` |
| `COMP` | id, name, kind, level, country, first stage, stages, entrants, n entrants, first outcome, n outcomes, win, draw, loss, flags | `421142222221111` |
| `STAG` | id, RNG purpose, competition, type, legs, teams, groups, tie-breakers, first round, rounds, flags | `44211222222` |
| `ENTR` | club index | `2` |
| `TIEB`, `DECI` | bytes: code lists ending with 0 | — |
| `ROUN` | ties, legs, home, deciders, pairing, pad | `211211` |
| `OUTC` | stage, from, to (positions: 1..127, or 128 + N = N-th from the bottom), tag, zone, target (0xFFFE = out of the world), season, pad | `21111211` |
| `REG ` | competition, game modes | `22` |
| `META` | pack id, pack version (string offsets) | `44` |

NT packs: META version = the season, YYYY-YY (a `swunl.PROFILES` key): the NT adapter's decode binds the UNL profile to it (spec top-level `"version"`; natcomp2627's generators set it: unl2627 / cnl2627 / afcon2027q `2026-27`, wcpo2026 `2024-25` = the UNL 2024/25 leagues it holds).
| `FIXT` | round, home club, away club (fixed draws) | `222` |
| `GRPS` | stage, size (one record per group; only with unequal groups) | `22` |
| `SRCE` | competition, source competition | `22` |

Unknown tags are skipped (a newer compiler may add sections a reader can ignore); a format that changes a layout
bumps `format`. `tests/golden/sample.swc` is the reference file (the sample pack, byte for byte).

## Baking a pack into a build

`swcc compile SPEC.json -o pack.c --c NAME` writes the same bytes as a C array (`const unsigned char NAME[]` +
`NAME_size`), for hosts that build their data into the binary (OpenSWOS's JSON -> C habit). The engine reads it
exactly as a file loaded from disk.

## v1.x national teams: sections NATN and NTCP
- `NATN`: uint16 registry slots (the host's NT registry; the Mod: `swnt_slots.json`). When `SwcComp.flags` bit 7 (`SWC_CF_NATIONS`) is set,
  `entr` / `nentr` index NATN instead of ENTR and `country` is the confederation code. A nations competition with no entrants needs a SRCE link.
- `NTCP`: one `SwcNatComp` per competition with hosts / guests: ranges into NATN (12 bytes: comp, host_first, nhost, guest_first, nguest, pad).
- `engine_min` is `SWC_VERSION_NT` only for a spec with a nations competition; every other spec keeps 1 (byte-identical). Stage flag bit 1 = `h2h: recursive`.
- `swc_spec_check_nations(spec, nslots)` refuses a slot past the registry. refs, discipline and out_rules are validated by swcc and not compiled (the NT engine reads them from the pack's JSON in v1).
- **NT weeks are ABSOLUTE (MC 23/11, the Mod's NTSTAGE calendar, `swntcal.h` `week`):** a stage's `calendar.fifa_windows` keys name the season's windows (`w<yyyy>-<mm>[a|b|c]`); the Mod turns them into the calendar entries' weeks as `abs = 96 x s + x` (s = the career season index, 0 = 2026-27; x = the week in that season's own frame, 8 a month from January of its first year). The packs and NTSTAGE carry these absolute weeks, so an entry is never renumbered at the season roll (the Gold Cup 2027 knockout is abs 144-146 whichever season's career plays it); season 0 is byte-identical to the weeks before this rule.

## v1.x national teams: knockouts and rankings, sections KOEN, KODR, NRNK (engine_min 3)
Fixed 12-byte rows, big-endian, indices only (layout comment: `internal/handoff/nt-ko-sections-layout-20261119.h` in the Mod; MC-reviewed).
- `KOEN` (`SwcKoen`: stage, kind, pos_mask, from, league, rank_lo, rank_hi, count, pad): the entrant selectors of a nations knockout stage.
  kind 0 = group positions of an earlier stage (`from` = its STAG index), kind 1 = a place range of an interim overall ranking (`from` = ranking number, `league` = COMP index, `pos_mask` = where.group_pos).
- `KODR` (`SwcKodr`: round, kind, idx, a, b, c, d): per round, in this order: one DRAW row (a = flags: bit0 different_group, bit1 leg1_host names a pot; b = the pot number or 0xFFFF for "lower_league"; c = number of pots), the POT rows (a = selector mask, b = group-position mask), or the real PAIR rows (a, b = NT registry slots).
- `NRNK` (`SwcNrnk`: ranking, kind, idx, a, b, c, d; the ranking RULES, not STATE's NTRANK points): HEAD (flags: exclusion on / when "always"; exclusion position mask), CRIT (criterion code, 0x100 = group position), LEAGUE (COMP index, in interim order), BAND (places lo | hi << 8, number of sources), BSRC (kind winners / losers / group_pos; STAG or COMP index; pos mask; take << 8 | n).
- `engine_min` is 3 only for a spec that has these rows; 2 for a spec with nations only; 1 otherwise (byte-identical).
- Every reserved / pad / undefined bit must be 0: `swc_spec_open` returns `SWC_E_RESERVED` (10) otherwise, and also when the sections come with an engine_min below 3. An index or place range out of range is `SWC_E_RANGE` (11), not truncation (`SWC_E_TRUNC` stays for a section or record running past the buffer). `swc_spec_check_nations` also checks the KODR pair slots.

### CNL additions (kinds appended; same sections, engine_min 3)
- `KOEN`: the last byte is `sel` (the selector's index in its stage, 0..7; it was a reserved pad). New kinds: 2 `BEST` (the n best / worst, `rank_lo` 1 / 2, at group positions `pos_mask` of stage `from`, ordered by ranking number `league`), 3 `FIXED` (one row per nation: `from` = NT registry slot, `rank_lo` = its order, `league` 0xFFFF), 4 `RESULT` (winners / losers, `rank_lo` 1 / 2, of stage `from`, ordered by ranking number `league`). A selector's teams are ordered 1..count.
- `KODR` kind 3 `RPAIR`: a ranked pair, `a` / `b` = `sel | order << 8` of the home / away slot (pairing "ranked", deterministic, no RNG).
- `NRNK` CRIT: `a` = criterion code | (when << 12) (when: 0 always, 1 more_than_two, 2 exactly_two); the same `when` sits in bits 6-7 of a TIEB code byte. A ranking without `interim_overall` is a comparator only (an `order_by` target).
- A `league_phase` stage of nations carries its matches per team in `SwcStage.legs`; `fixtures` is "prefill" (the pinned real fixtures); "draw_swiss" is reserved and refused.
- Compatibility of `sel`: until d9db2bd the KOEN last byte was a pad that every writer wrote 0 and `swc_spec_open` refused when not 0 (`SWC_E_RESERVED`), so no engine_min 3 spec can hold a non-zero pad: reusing it as `sel` keeps engine_min 3 (a reader of the old layout sees sel 0 for the first selector of a stage, the only value it ever met).

## v5 stored-ranking bands (GAP-10, engine_min 5, MC 30/11)
- KOEN kind 7 `SWC_KOEN_BAND`: places `rank_lo`..`rank_hi` (1..54, `count` = hi - lo + 1) of a stored ranking kept by the engine at an
  edition's end. `from` = the stored kind (`SWC_STORED_*`: 1 = final_overall). `league` = the SOURCE competition: 0xFFFF = this one, else a
  COMP index of the spec. `pos_mask` = add: the source edition's offset from the reading edition, a SIGNED byte in seasons, never 0 (0 would
  be a competition reading its own running edition). `league` past the comps or add 0 -> `SWC_E_RANGE`; below v5 -> `SWC_E_RESERVED`.
- swcc: participants `{"from": "rank_band", "stored": ..., "places": "lo-hi", "count": n}`. `"stored": "prev.<kind>"` = this competition's
  previous edition: league 0xFFFF, add = -period of its `template` (the competition's, else the spec's; none = refused).
  `"stored": "rank:<comp>@<add>.<kind>"` = competition `<comp>` of the spec, add a signed non-zero number of seasons (`+N` / `-N`, -127..127),
  e.g. `rank:nl@-1.final_overall`. The spec never names an edition.
- Another spec's competition (row 55, MC 30/11: the UNL 2028-29 league phase reads UNL 2026-27's record):
  `"stored": "rank:<spec>/<comp>@<add>.<kind>"`, e.g. `rank:nt.unl2627/nt.unl2627.ko@-2.final_overall`. `league` = 0x8000 | the string
  table offset of `"<spec>/<comp>"` (the host's adapter resolves it to that spec's plan index, or refuses); always an EARLIER edition
  (add < 0); this spec's own id is refused (write `rank:<comp>@<add>`). Reader: the offset starts a string with exactly one `/`, add < 0,
  else `SWC_E_RANGE`. Editions are ABSOLUTE career seasons on the host (record = its first season, reader = its matchday 1's season).

- COMP flag `SWC_CF_PROVISIONAL` 0x20 (spec `"provisional": true`): the competition's format is provisional. Data for the host's format pages; the reader and the engine never act on it.

## v6 club cups of entry seats (CI-C, engine_min 6)
- COMP flag `SWC_CF_SEATS` 0x40: a club cup whose entrants are ENTRY SEATS 1..N (the host maps seat -> club, e.g. from last season's
  tables). Never with `SWC_CF_NATIONS`; `nentr` 0. Its seats enter as KOEN `FIXED` rows: `from` = seat, `rank_lo` = its order in the
  selector, `league` = the round (in the competition's ROUN order) the seat enters at. Winners of an earlier stage: KOEN `RESULT` with
  `league` 0xFFFF (ordered by tie).
- ROUN home 6 `SWC_HOME_LOWEST` (the lower seat hosts; legs 1) and 7 `SWC_HOME_LOWEST2` (two legs, the lower seat hosts the 2nd):
  only in a SEATS stage of a v6 spec; home > 7 is `SWC_E_RANGE`.
- Pairing `PATHS` (5) on a SEATS stage's later round: legs 1, ties 1, home NEUTRAL (3), after a 2-tie round that is not PATHS
  (the JSON home "neutral_drawn": neutral venue, the nominal home drawn).
- engine_min is 6 only for a spec with a SEATS cup; every other spec keeps its old engine_min (byte-identical). A reader of v5 or
  older refuses it (`SWC_E_ENGINE`); an engine_min 6 header with SEATS / home 6-7 rows below v6 is `SWC_E_RESERVED`.

## v6 ranked byes (GAP-7, engine_min 6, MC 28/11)
- KODR kind 7 `SWC_KODR_RBYE`: ONE row on round 0 of a knockout / play-off stage. `a` = selector mask of the entrants ranked (0xFF all), `b` = byes,
  `c` = 0 the game's FIFA ranking at the draw (ties by the RPOT rule) / 1 selector order, `idx` bit 0 `SWC_RBYE_F_PATHS`, `d` 0. 2 x ties + b = the
  stage's teams, legs 1. PATHS: the round's pairing is `PATHS` (5) with home NEUTRAL: the others are drawn into the b pathways (seed k -> match k, first
  available position, no two nations of one confederation in a pathway whenever possible); otherwise the round's pairing is `fixed` (3) (the real draw).
- KOEN `RESULT` with `rank_lo` 3 = the ranked byes of stage `from` (its round 0 has the RBYE row), `count` = b, `league` 0xFFFF, `pos_mask` 0, in rank
  order (seed k). A later round names seed k with an RPAIR side (selector of that row, order k).
- engine_min is 6 only for a spec that uses them; below v6 the row / the rank_lo 3 is `SWC_E_RESERVED`. Every other spec is byte-identical. Shares
  the ONE v6 bump with CI-C (SWC_VERSION 6, no second bump).

## v7 KOEN BEST skip (BSKIP, engine_min 7, MC 01/12 item 47)
- KOEN `BEST` `rank_hi` = s: the first s of the ordered list (best first for `rank_lo` 1, worst first for 2) are passed over, the next `count`
  taken. s = 0 is every older spec (byte-identical). The UNL 2028-29 shape: the best 3rd of League A (BEST pos 3, count 1) and the 2nd-best
  3rd (BEST pos 3, count 1, s 1) in two selectors (two pots). s + count <= the teams at those positions (swcc refuses; the exe's builder
  refuses at build when not). An engine_min < 7 header with `rank_hi` != 0 on BEST is `SWC_E_RESERVED`; s + count > 64 is `SWC_E_RANGE`.
- swcc: the BEST selector's `"skip": s` (1..63; `n` == `count` as before). No skip on any other selector (unknown member).

## v8 stored RANK EXCL (POF, engine_min 8, MC 236 / 240)
- The WC 2034 UEFA play-off rule (FIFA WC26 UEFA preliminary competition pt 3, the 2026 shape): the 4 best-ranked UNL group winners, by the
  EARLIER UNL edition's final overall ranking, that did not finish in the first two of their qualifying group.
- KOEN `RANK` with EXCL bits (`sel` bits 4..7) and `league` & 0x8000 (`league` != 0xFFFF): the walk is a STORED final_overall of another
  spec's competition, not the interim ranking. `league` = 0x8000 | the string table offset of `"<spec>/<comp>"` (exactly one `/`, as KOEN
  BAND row 55), `pos_mask` = add (a signed byte, < 0: an earlier edition), `from` = the GROUPS stage of the exclusion (this spec),
  `rank_lo`..`rank_hi` = the places walked (1..54), `count` = how many are taken (1..hi - lo + 1). The stored kind is FINAL_OVERALL.
- Only the record's GROUP WINNERS are walked: the slots with bit 15 (`SWC_STORED_F_WINNER`, written by the UNL writer from its profile; the
  nation is `slot & 0x7FFF`). A winner at group positions `SWC_KOEN_EXCL(sel)` of `from`, or one the stage already took, is skipped; the
  first `count` left are taken in ranking order. Fewer is refused at build, never filled (`SWC_KOEN_F_FILL` here = `SWC_E_RESERVED`). A record
  with no bit 15 at all (written before engine_min 8) is refused by name on the host, never read as "no winners".
- Reader: below v8 -> `SWC_E_RESERVED`; FILL -> `SWC_E_RESERVED`; add >= 0, the string not `<spec>/<comp>`, `from` not GROUPS, `rank_hi` > 54
  or `count` past the window -> `SWC_E_RANGE`. engine_min is 8 only for a spec that uses it; every other spec is byte-identical (nt-po's
  interim RANK EXCL stays engine_min 4).
- swcc: a world `rankings` entry `{"id", "stored": "rank:<spec>/<comp>@<add>.final_overall"}` (another spec only, add < 0; `{id, stored}`
  only; after every computed ranking, since it has no NRNK rows: the ranking numbers stay the HEAD order; it orders nothing, so `order_by` /
  `pots.from` refuse it). The selector `{"from": "rank:<that id>", "where": {"group_pos": 1}, "rank": "lo-hi", "count": n,
  "exclude_positions": {"from": "<comp>:<groups stage>", "group_pos": [1, 2]}}`; no `fill`, no `where.league`.

## v9 QF slots in fixed groups (KOEN QFPH, engine_min 9, MC 386 / 388)
- Euro 2028 qualifying (Reg. EURO 2026-28 art. 13.02(3)/(4)): the real draw put the UNL 2026-27 QF winners (QF1W..QF4W) and losers
  (QF1L..QF4L) into the groups as placeholders; who they are is known only after the March 2027 quarter-finals.
- KOEN kind 8 `SWC_KOEN_QFPH`, on a GROUPS stage: ONE row per placeholder. `league` = 0x8000 | the string table offset of
  `"<spec>/<comp>:<stage>"` (one `/`, then one `:`): a knockout stage of ANOTHER spec of the build; `rank_lo` = the tie (1..8, the source
  round-0 tie order); `rank_hi` = 1 the winner / 2 the loser; `count` 1; `from`, `pos_mask`, `sel` 0.
- A stage with a QFPH row lists EVERY member as a KOEN row, in group order: QFPH for a slot, FIXED (`from` = NT registry slot, `rank_lo` =
  the member's order 1..n, slots counted) for a nation. No NPOT row on it: the membership is the real draw. (tie, take) once per stage.
- The host builds the stage provisionally (W = the tie's first side, L = its second) and swaps the two at the tie's result.
- Reader: below v9 -> `SWC_E_RESERVED`; `from` / `pos_mask` / `sel` != 0 -> `SWC_E_RESERVED`; not a GROUPS stage, the string not
  `<spec>/<comp>:<stage>`, tie outside 1..8, take outside 1..2, `count` != 1, (tie, take) twice, another member row of a kind other than
  FIXED / QFPH, an NPOT row on the stage -> `SWC_E_RANGE`. engine_min is 9 only for a spec that uses it; every other spec is byte-identical.
- swcc: a `group_nations` member may be `{"ko_slot": "<spec>/<comp>:<stage>", "tie": 1..8, "take": "winner" | "loser", "ref": {...}}`
  (another spec only; `ref` required). `participants.nations` lists the codes only, in group order; `participants.count` counts the slots
  too; `sizes` count them. swcc cannot see the other spec: the host's adapter binds it (the spec in the build, the stage = that comp's first
  knockout stage, the tie <= its round-0 ties) and refuses by name.

## v10 the real quarter-finalists behind QF slots (KOEN QFREAL, engine_min 10, MC 439 (A) / 440)
- The real draw put the QF nations of the source knockout into the groups as slots, the other nations as FIXED rows: the real
  quarter-finalists R are in no group. A career whose QF sides C differ from R reconciles at build: a FIXED row holding a c of C \ R
  takes an r of R \ C (the host's rule; MC 439 (A)).
- KOEN kind 9 `SWC_KOEN_QFREAL`, on a GROUPS stage with QFPH rows: ONE row per real QF side, AFTER every member row of the stage, in tie
  order, home first. `from` = NT registry slot; `league` = the QFPH rows' string (0x8000 | offset, `"<spec>/<comp>:<stage>"`); `rank_lo` =
  the tie (1..8); `rank_hi` = 1 home / 2 away; `count` 1; `pos_mask`, `sel` 0.
- Reader: below v10, `pos_mask` / `sel` != 0 -> `SWC_E_RESERVED`; not a GROUPS stage, the string not one of the stage's QFPH strings, tie
  outside 1..n (n = the stage's highest QFPH tie of that string), side outside 1..2, `count` != 1, (tie, side) twice, a nation twice, a
  nation that is a FIXED member of the stage, a member row after a QFREAL row, a tie 1..n without both sides -> `SWC_E_RANGE`; `from` past the
  registry -> `SWC_E_NTREG` (swc_spec_check_nations). engine_min is 10 only for a spec that uses it; every other spec is byte-identical.
- swcc: `"qf_real": {"ko_slot": "<spec>/<comp>:<stage>", "ties": [[home, away]..], "ref": {...}}` on a groups stage whose group_nations has
  QF slots of that ko_slot; `ties` has exactly n pairs. `ref` is checked and never packed (the bytes do not depend on it).
