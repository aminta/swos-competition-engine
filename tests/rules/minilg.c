/* tests/rules/minilg.c -- a mini-league stage (rules/sr_stage.c sr_mini_sched + sr_rr_table): the Supercoppa Serie C's
 * triangular (it.wiki "Supercoppa Serie C", the format since 2015) as the first spec. 3 points a win; tie-breakers
 * goal difference, goals for, away goals for, a draw of lots. All deterministic, host only.
 *   1. the md1 draw: a function of the seed, every one of its 6 outcomes (the resting club x the away side) reached;
 *   2. md2's two branches (md1 won: the winner rests; drawn: md1's away side rests) and md1 won at home, for every md1
 *      draw: md2 = md1's resting club (home) v the other, md3 = the pair left (md2's resting club at home); every pair
 *      once, every club rests once;
 *   3. exhaustive: every md1 draw x every score 0..3 of the three matches (6 x 4^6 states): the table = a reference
 *      sort on (points, goal difference, goals for, away goals for), the lots only between clubs level on all four,
 *      and the same two clubs in the same order under one seed whatever the state;
 *   4. each tie-breaker decisive on its own, forced: goal difference, goals for, away goals for, the lots (both orders
 *      over the seeds);
 *   5. the real 2019, 2021-2026 editions (it.wiki): md2 and md3 as played follow from md1 (2021 / 2023: md1 won at
 *      home; 2019: drawn), the table's winner = the trophy's;
 *   6. refused: n / legs / policy, room, md1 changed (a corrupt save), have 2; FIXED = sr_rr_calendar;
 *   7. (with a .SWC argument: tests/specs/ok/v110_schedule.json compiled) end to end, swcc -> sr_mini_sched: the stage
 *      with SWC_STF_WINNER_RESTS (3 clubs, legs 1), its tie-breaker list and the competition's points from the file;
 *      the three matchdays for md1 won at home and drawn; the spec's "fixed" round robin = sr_rr_calendar.
 *   minilg [SWC] */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "../../rules/swosrules.h"
#include "../../format/swc_format.h"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { if (fails++ < 20) { printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } } while (0)

static const uint8_t TB[] = { SR_TB_POINTS, SR_TB_GOAL_DIFFERENCE, SR_TB_GOALS_FOR, SR_TB_AWAY_GOALS_FOR, SR_TB_DRAW_LOTS, 0 };

static int cfg(const sr_match *d1) { return d1->away * 3 + d1->home; }   /* (rest = 3 - home - away) */

static unsigned seed_for[9];                                    /* a seed per md1 (home, away), 0xFFFFFFFF none */

static int sched(unsigned seed, sr_match *m, int n1, int a1)     /* md1 played n1 - a1; 3 matches, -1 failed */
{
    if (sr_mini_sched(3, 1, SR_SCHED_WINNER_RESTS, seed, m, 0, 3) != 1) return -1;
    m[0].played = 1; m[0].hg = (uint8_t)n1; m[0].ag = (uint8_t)a1;
    return sr_mini_sched(3, 1, SR_SCHED_WINNER_RESTS, seed, m, 1, 3);
}

static void key(const sr_srow *r, int *k) { k[0] = r->pts; k[1] = (int)r->gf - (int)r->ga; k[2] = r->gf; k[3] = r->agf; }
static int cmpk(const int *a, const int *b) { for (int i = 0; i < 4; i++) if (a[i] != b[i]) return a[i] > b[i] ? 1 : -1; return 0; }

static void table(const sr_match *m, unsigned seed, sr_srow *t)
{
    CHECK(sr_rr_table(3, m, 3, 3, 1, 0, TB, seed, t) == 3, "sr_rr_table refused");
}

static void t_draw(void)
{
    for (int i = 0; i < 9; i++) seed_for[i] = 0xFFFFFFFFu;
    int seen = 0;
    for (unsigned s = 0; s < 20000; s++) {
        sr_match a[3], b[3];
        CHECK(sr_mini_sched(3, 1, SR_SCHED_WINNER_RESTS, s, a, 0, 3) == 1, "md1 alone");
        sr_mini_sched(3, 1, SR_SCHED_WINNER_RESTS, s, b, 0, 3);
        CHECK(!memcmp(a, b, sizeof a[0]), "md1 not a function of the seed (%u)", s);
        CHECK(a[0].md == 0 && a[0].home < 3 && a[0].away < 3 && a[0].home != a[0].away && !a[0].played, "md1 %u", s);
        const int c = cfg(&a[0]);
        if (seed_for[c] == 0xFFFFFFFFu) { seed_for[c] = s; seen++; }
    }
    CHECK(seen == 6, "md1 draw: %d of the 6 outcomes reached", seen);
}

static void t_branches(void)
{
    static const int SC[3][2] = { { 0, 1 }, { 1, 1 }, { 2, 1 } };   /* away win, draw, home win */
    for (int c = 0; c < 9; c++) {
        if (seed_for[c] == 0xFFFFFFFFu) continue;
        for (int b = 0; b < 3; b++) {
            sr_match m[3];
            const int k = sched(seed_for[c], m, SC[b][0], SC[b][1]);
            CHECK(k == 3, "md1 played: md2 + md3 (%d)", k);
            if (k != 3) continue;
            const int h1 = m[0].home, a1 = m[0].away, rest = 3 - h1 - a1;
            const int r2 = b == 2 ? h1 : a1, oth = 3 - r2 - rest;    /* md1's winner; drawn: md1's away side */
            const int h2 = oth == a1 ? a1 : rest;                   /* each hosts once: md1's away side if it plays */
            CHECK(m[1].md == 1 && m[1].home == h2 && m[1].away == (h2 == rest ? oth : rest), "md2 (h%d a%d r%d, %s): %d v %d", h1, a1, rest,
                  b == 0 ? "won away" : b == 1 ? "drawn" : "won at home", m[1].home, m[1].away);
            CHECK(m[2].md == 2 && m[2].home == (h2 == rest ? r2 : rest) && m[2].away == (h2 == rest ? rest : r2),
                  "md3: %d v %d", m[2].home, m[2].away);
            int hosts[3] = { 0 };
            for (int j = 0; j < 3; j++) hosts[m[j].home]++;
            CHECK(hosts[0] == 1 && hosts[1] == 1 && hosts[2] == 1, "every club hosts once");
            int rests[3] = { 0 };                               /* (the club out of a match: each pair once = each rests once) */
            for (int j = 0; j < 3; j++) rests[3 - m[j].home - m[j].away]++;
            CHECK(rests[0] == 1 && rests[1] == 1 && rests[2] == 1, "every pair once, every club rests once");
            sr_match again[3];                                   /* a reload: the same 3 accepted */
            memcpy(again, m, sizeof again);
            CHECK(sr_mini_sched(3, 1, SR_SCHED_WINNER_RESTS, seed_for[c], again, 3, 3) == 3, "reload of the 3");
        }
    }
}

static void t_exhaustive(void)
{
    int lots_pairs = 0;
    for (int c = 0; c < 9; c++) {
        if (seed_for[c] == 0xFFFFFFFFu) continue;
        const unsigned s = seed_for[c];
        int order[3][3];                                        /* order[x][y]: 1 x above y under this seed, -1, 0 unseen */
        memset(order, 0, sizeof order);
        for (int v = 0; v < 4096; v++) {
            const int g[6] = { v & 3, v >> 2 & 3, v >> 4 & 3, v >> 6 & 3, v >> 8 & 3, v >> 10 & 3 };
            sr_match m[3];
            if (sched(s, m, g[0], g[1]) != 3) { CHECK(0, "sched"); continue; }
            for (int j = 1; j < 3; j++) { m[j].played = 1; m[j].hg = (uint8_t)g[2 * j]; m[j].ag = (uint8_t)g[2 * j + 1]; }
            sr_srow t[3];
            table(m, s, t);
            int seen[3] = { 0 }, pts = 0;
            for (int i = 0; i < 3; i++) { seen[t[i].club]++; pts += t[i].pts; }
            CHECK(seen[0] == 1 && seen[1] == 1 && seen[2] == 1, "a permutation");
            int draws = 0;
            for (int j = 0; j < 3; j++) draws += m[j].hg == m[j].ag;
            CHECK(pts == 9 - draws, "points 3/1/0: %d", pts);
            for (int i = 0; i + 1 < 3; i++) {
                int a[4], b[4];
                key(&t[i], a); key(&t[i + 1], b);
                const int d = cmpk(a, b);
                CHECK(d >= 0, "state %d: row %d below row %d on (pts, gd, gf, agf)", v, i, i + 1);
                if (d == 0) {                                   /* the lots: one order per seed */
                    const int x = t[i].club, y = t[i + 1].club;
                    if (!order[x][y]) { order[x][y] = 1; order[y][x] = -1; lots_pairs++; }
                    CHECK(order[x][y] == 1, "lots: %d above %d here, below elsewhere (seed %u)", x, y, s);
                }
            }
            /* the record itself: recount */
            for (int i = 0; i < 3; i++) {
                int gf = 0, ga = 0, agf = 0, p = 0;
                for (int j = 0; j < 3; j++) {
                    const int h = m[j].home == t[i].club, a = m[j].away == t[i].club;
                    if (!h && !a) continue;
                    const int f = h ? m[j].hg : m[j].ag, o = h ? m[j].ag : m[j].hg;
                    gf += f; ga += o; agf += a ? f : 0; p += f > o ? 3 : f == o;
                }
                CHECK(t[i].gf == gf && t[i].ga == ga && t[i].agf == agf && t[i].pts == p, "club %d's record", t[i].club);
            }
        }
    }
    CHECK(lots_pairs > 0, "the lots never reached");
}

static void play(sr_match *m, const int *g)
{
    for (int j = 0; j < 3; j++) { m[j].played = 1; m[j].hg = (uint8_t)g[2 * j]; m[j].ag = (uint8_t)g[2 * j + 1]; }
}

static void t_tiebreaks(void)
{
    const unsigned s = seed_for[1 * 3 + 0] != 0xFFFFFFFFu ? seed_for[1 * 3 + 0] : 0;   /* md1: 0 v 1, 2 rests */
    sr_match m[3];
    sr_srow t[3];
    /* GD: md1 0 v 1 0-1, md2 2 v 0 0-3, md3 1 v 2 0-1: all three 3 points; goal difference +2, 0, -2 */
    if (sched(s, m, 0, 1) != 3) { CHECK(0, "tiebreak sched"); return; }
    CHECK(m[1].home == 2 && m[1].away == 0 && m[2].home == 1 && m[2].away == 2, "md1 0 v 1 won away: md2 2 v 0, md3 1 v 2");
    play(m, (const int[]){ 0, 1, 0, 3, 0, 1 });
    table(m, s, t);
    CHECK(t[0].club == 0 && t[1].club == 1 && t[2].club == 2 && t[0].pts == 3 && t[1].pts == 3 && t[2].pts == 3 &&
          t[0].gf - t[0].ga == 2 && t[1].gf == t[1].ga, "GD decides: %d %d %d",
          t[0].club, t[1].club, t[2].club);
    /* GF: md1 0 v 1 2-2 (1 rests md2), md2 2 v 0 1-2, md3 1 v 2 1-0: 0 and 1 both 4 points, gd +1; gf 4 v 3 */
    if (sched(s, m, 2, 2) != 3) { CHECK(0, "sched GF"); return; }
    play(m, (const int[]){ 2, 2, 1, 2, 1, 0 });
    table(m, s, t);
    CHECK(t[0].club == 0 && t[1].club == 1 && t[0].pts == 4 && t[1].pts == 4 && t[0].gf - t[0].ga == t[1].gf - t[1].ga &&
          t[0].gf == 4 && t[1].gf == 3, "GF decides: %d %d (gf %d %d)", t[0].club, t[1].club, t[0].gf, t[1].gf);
    /* away GF: all drawn, md1 0 v 1 1-1 (1 rests md2: md2 2 v 0, md3 1 v 2), md2 1-1, md3 2-2: all 2 points, gd 0;
     * 0 gf 2 (last on GF); 1 gf 3 agf 1 (1-1 away, 2-2 home); 2 gf 3 agf 2 (1-1 home, 2-2 away): 2 above 1 */
    if (sched(s, m, 1, 1) != 3) { CHECK(0, "sched drawn"); return; }
    CHECK(m[1].home == 2 && m[1].away == 0 && m[2].home == 1 && m[2].away == 2, "md1 0 v 1 drawn: md2 2 v 0, md3 1 v 2");
    play(m, (const int[]){ 1, 1, 1, 1, 2, 2 });
    table(m, s, t);
    CHECK(t[0].club == 2 && t[1].club == 1 && t[2].club == 0 && t[0].agf == 2 && t[1].agf == 1 && t[0].gf == t[1].gf,
          "away GF decides: %d %d %d (agf %d %d)", t[0].club, t[1].club, t[2].club, t[0].agf, t[1].agf);
    /* the lots: every match 1-1 -- all 2 pts, gd 0, gf 2, agf 1: both orders over the seeds, one per seed */
    int first[3] = { 0 };
    for (unsigned z = 0; z < 600; z++) {
        if (sched(z, m, 1, 1) != 3) { CHECK(0, "sched lots"); continue; }
        play(m, (const int[]){ 1, 1, 1, 1, 1, 1 });
        sr_srow u[3];
        table(m, z, t);
        table(m, z, u);
        CHECK(!memcmp(t, u, sizeof t), "lots not a function of the seed");
        CHECK(t[0].pts == 2 && t[2].pts == 2 && t[0].agf == 1 && t[2].agf == 1, "all level");
        first[t[0].club]++;
    }
    CHECK(first[0] && first[1] && first[2], "lots: every club first under some seed (%d %d %d)", first[0], first[1], first[2]);
}

/* the real editions (it.wiki): clubs 0 1 2, md1 as played; md2 / md3 must be the policy's */
static void t_real(void)
{
    static const struct { const char *ed, *nm[3]; int h1, a1, g[6], md2h, md2a, md3h, md3a, win; } R[] = {
        { "2019", { "VIRTUS ENTELLA", "PORDENONE", "JUVE STABIA" }, 0, 1, { 0, 0, 2, 2, 3, 0 }, 2, 0, 1, 2, 1 },
        { "2021", { "PERUGIA", "COMO", "TERNANA" }, 0, 1, { 2, 1, 1, 3, 1, 0 }, 1, 2, 2, 0, 2 },
        { "2022", { "BARI", "SUDTIROL", "MODENA" }, 0, 1, { 1, 2, 3, 3, 0, 2 }, 2, 0, 1, 2, 2 },
        { "2023", { "CATANZARO", "FERALPISALO", "REGGIANA" }, 0, 1, { 2, 1, 3, 1, 2, 2 }, 1, 2, 2, 0, 0 },
        { "2024", { "MANTOVA", "JUVE STABIA", "CESENA" }, 0, 2, { 1, 2, 1, 4, 2, 2 }, 1, 0, 2, 1, 2 },
        { "2025", { "PADOVA", "AVELLINO", "VIRTUS ENTELLA" }, 1, 0, { 0, 1, 1, 1, 0, 1 }, 2, 1, 0, 2, 2 },
        { "2026", { "VICENZA", "AREZZO", "BENEVENTO" }, 1, 0, { 2, 5, 1, 0, 1, 4 }, 2, 1, 0, 2, 2 },
    };
    for (unsigned r = 0; r < sizeof R / sizeof *R; r++) {
        const unsigned s = seed_for[R[r].a1 * 3 + R[r].h1];
        if (s == 0xFFFFFFFFu) { CHECK(0, "%s: no seed draws md1 %d v %d", R[r].ed, R[r].h1, R[r].a1); continue; }
        sr_match m[3];
        CHECK(sched(s, m, R[r].g[0], R[r].g[1]) == 3, "%s sched", R[r].ed);
        CHECK(m[1].home == R[r].md2h && m[1].away == R[r].md2a, "%s md2: %s v %s, played %s v %s", R[r].ed,
              R[r].nm[m[1].home], R[r].nm[m[1].away], R[r].nm[R[r].md2h], R[r].nm[R[r].md2a]);
        CHECK(m[2].home == R[r].md3h && m[2].away == R[r].md3a, "%s md3: %s v %s, played %s v %s", R[r].ed,
              R[r].nm[m[2].home], R[r].nm[m[2].away], R[r].nm[R[r].md3h], R[r].nm[R[r].md3a]);
        play(m, R[r].g);
        sr_srow t[3];
        table(m, s, t);
        CHECK(t[0].club == R[r].win, "%s winner %s, real %s", R[r].ed, R[r].nm[t[0].club], R[r].nm[R[r].win]);
        printf("%s: %s %d, %s %d, %s %d\n", R[r].ed, R[r].nm[t[0].club], t[0].pts, R[r].nm[t[1].club], t[1].pts,
               R[r].nm[t[2].club], t[2].pts);
    }
}

static void t_refused(void)
{
    sr_match m[8];
    CHECK(sr_mini_sched(4, 1, SR_SCHED_WINNER_RESTS, 1, m, 0, 8) == -1, "n 4");
    CHECK(sr_mini_sched(3, 2, SR_SCHED_WINNER_RESTS, 1, m, 0, 8) == -1, "legs 2");
    CHECK(sr_mini_sched(3, 1, 7, 1, m, 0, 8) == -1, "policy 7");
    CHECK(sr_mini_sched(3, 1, SR_SCHED_WINNER_RESTS, 1, m, 0, 2) == -1, "room 2");
    CHECK(sr_mini_sched(3, 1, SR_SCHED_WINNER_RESTS, 1, m, 0, 3) == 1, "md1");
    CHECK(sr_mini_sched(3, 1, SR_SCHED_WINNER_RESTS, 1, m, 2, 3) == -1, "have 2");
    sr_match x = m[0];
    m[0].home = m[0].away; m[0].away = x.home;                 /* md1 swapped: not what the draw wrote */
    CHECK(sr_mini_sched(3, 1, SR_SCHED_WINNER_RESTS, 1, m, 1, 3) == -1, "md1 changed");
    m[0] = x;
    CHECK(sr_mini_sched(3, 1, SR_SCHED_WINNER_RESTS, 1, m, 1, 3) == 1, "md1 unplayed: nothing new");
    m[0].played = 1; m[0].hg = 2; m[0].ag = 0;
    CHECK(sr_mini_sched(3, 1, SR_SCHED_WINNER_RESTS, 1, m, 1, 3) == 3, "md1 played");
    { uint8_t t = m[1].home; m[1].home = m[1].away; m[1].away = t; }
    CHECK(sr_mini_sched(3, 1, SR_SCHED_WINNER_RESTS, 1, m, 3, 3) == -1, "md2 changed");
    sr_match f[8], g[8];
    CHECK(sr_mini_sched(4, 1, SR_SCHED_FIXED, 0, f, 0, 8) == 6 && sr_rr_calendar(4, 1, g, 8) == 6 && !memcmp(f, g, sizeof f[0] * 6),
          "FIXED = sr_rr_calendar");
    CHECK(sr_mini_sched(4, 1, SR_SCHED_FIXED, 0, f, 6, 8) == 6 && sr_mini_sched(4, 1, SR_SCHED_FIXED, 0, f, 5, 8) == -1, "FIXED have");
}

static void t_swc(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) { CHECK(0, "%s: cannot open", path); return; }
    static uint8_t bin[1 << 16], mem[1 << 16];
    const uint32_t len = (uint32_t)fread(bin, 1, sizeof bin, f);
    fclose(f);
    SwcSpec s;
    SwcArena a;
    swc_init(&a, mem, sizeof mem);
    const SwcStatus st = swc_spec_open(&s, bin, len, &a);
    CHECK(st == SWC_OK && s.h.engine_min == 6, "%s opens (status %d, engine_min %u)", path, (int)st, s.h.engine_min);
    if (st != SWC_OK) return;
    int tri = 0, fixed = 0;
    for (uint32_t c = 0; c < s.ncomps; c++)
        for (uint32_t j = 0; j < s.comps[c].nstages; j++) {
            const SwcStage *g = &s.stages[s.comps[c].first_stage + j];
            const SwcComp *cp = &s.comps[c];
            const uint8_t *tb = s.tieb + g->tieb;
            if (!(g->flags & SWC_STF_WINNER_RESTS)) {        /* "fixed": the round robin's own calendar */
                sr_match x[64], y[64];
                const int k = sr_mini_sched(g->teams, g->legs, SR_SCHED_FIXED, 0, x, 0, 64);
                CHECK(k > 0 && k == sr_rr_calendar(g->teams, g->legs, y, 64) && !memcmp(x, y, sizeof x[0] * (size_t)k),
                      "the fixed stage = sr_rr_calendar (%d)", k);
                fixed++;
                continue;
            }
            tri++;
            CHECK(g->teams == 3 && g->legs == 1 && cp->win == 3 && cp->draw == 1 && cp->loss == 0, "the triangular's record");
            static const uint8_t want[] = { SR_TB_POINTS, SR_TB_GOAL_DIFFERENCE, SR_TB_GOALS_FOR, SR_TB_AWAY_GOALS_FOR,
                                            SR_TB_DRAW_LOTS, 0 };
            CHECK(!memcmp(tb, want, sizeof want), "the tie-breakers from the file: %u %u %u %u %u", tb[0], tb[1], tb[2], tb[3], tb[4]);
            for (unsigned seed = 1; seed <= 6; seed++)
                for (int drawn = 0; drawn < 2; drawn++) {
                    sr_match m[3];
                    CHECK(sr_mini_sched(g->teams, g->legs, SR_SCHED_WINNER_RESTS, seed, m, 0, 3) == 1, "md1 from the file's stage");
                    const int h1 = m[0].home, a1 = m[0].away, rest = 3 - h1 - a1;
                    m[0].played = 1; m[0].hg = drawn ? 1 : 2; m[0].ag = 1;
                    CHECK(sr_mini_sched(g->teams, g->legs, SR_SCHED_WINNER_RESTS, seed, m, 1, 3) == 3, "md2 + md3");
                    const int r2 = drawn ? a1 : h1;                      /* md1 won at home: h1 rests; drawn: a1 */
                    const int md2h = drawn ? rest : a1, md2a = drawn ? h1 : rest;   /* each hosts once */
                    const int md3h = drawn ? a1 : rest, md3a = drawn ? rest : h1;
                    CHECK(m[1].md == 1 && m[1].home == md2h && m[1].away == md2a, "swc md2 (%s): %d v %d",
                          drawn ? "drawn" : "won at home", m[1].home, m[1].away);
                    CHECK(m[2].md == 2 && m[2].home == md3h && m[2].away == md3a, "swc md3: %d v %d", m[2].home, m[2].away);
                    m[1].played = m[2].played = 1; m[1].hg = 0; m[1].ag = 0; m[2].hg = 2; m[2].ag = 2;
                    sr_srow t[3];
                    CHECK(sr_rr_table(g->teams, m, 3, cp->win, cp->draw, cp->loss, tb, seed, t) == 3, "the table from the file's codes");
                }
        }
    CHECK(tri == 1 && fixed == 1, "%s: %d triangular(s), %d fixed", path, tri, fixed);
    printf("swc %s: the triangular end to end\n", path);
}

int main(int argc, char **argv)
{
    t_draw();
    t_branches();
    t_exhaustive();
    t_tiebreaks();
    t_real();
    t_refused();
    if (argc > 1) t_swc(argv[1]);
    printf("minilg: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
