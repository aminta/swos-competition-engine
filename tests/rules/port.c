/* The fixture port (sr_port.c, docs/fixture-port.md): the slot-4 Supercoppa (one leg, neutral) and a two-leg Recopa
 * in one port, and a Coppa D-style one-leg tie inside the Recopa's [unit1, unit2] span that rule 5 must refuse; every
 * rule and field refusal of sr_port_check / sr_port_add, each with its own code; the engine's winner reading for every
 * level (90', extra time, penalties, aggregate, away goals, the listed side, forfeits) and the inconsistent results it
 * refuses; the run: advance simulates the others, poll's lookahead and the pending fixture, result_in's refusals
 * (another id, a winner the engine reads otherwise, extra time where the level has none), MISSED; the career club
 * changed between the Recopa's two legs (the pending tie goes to the sim, the new club's fixture next); the FP save
 * round trip in three states and its refusals; the team word. Controls: rule 5's boundary both ways, a stored winner
 * flipped in a save. */
#include <stdio.h>
#include <string.h>
#include "swosrules.h"
static int fails, cases;
#define FAIL(...) do { if (fails++ < 30) { printf("FAIL "); printf(__VA_ARGS__); printf("\n"); } } while (0)
#define EQ(got, want, what) do { long g_ = (long)(got), w_ = (long)(want); \
    if (g_ != w_) FAIL("%s: %ld, want %ld (line %d)", what, g_, w_, __LINE__); } while (0)
#define T SR_PORT_TEAM
#define NG 0xFF

/* host: league matches as (team, unit) pairs; sim: the home side 2-1 (one leg) / 1-0, 0-0 (two legs) */
static struct { uint16_t team, unit; } lg[16];
static int nlg, nsim, ndone;
static uint32_t done_id[SR_PORT_MAX];
static int32_t plays(void *c, uint16_t team, uint16_t unit)
{
    (void)c;
    for (int i = 0; i < nlg; i++) if (lg[i].team == team && lg[i].unit == unit) return 1;
    return 0;
}
static int32_t sim(void *c, const sr_port_fixture *f, sr_port_result *r)
{
    (void)c;
    nsim++;
    r->g90[0] = f->legs == 2 ? 1 : 2; r->g90[1] = f->legs == 2 ? 0 : 1;
    r->get[0] = r->get[1] = r->pens[0] = r->pens[1] = NG;
    r->match_id = f->match_id;
    r->winner = (uint8_t)sr_port_winner(f, r);
    return 0;
}
static void done(void *c, const sr_port_fixture *f, const sr_port_result *r)
{
    (void)c; (void)r;
    if (ndone < SR_PORT_MAX) done_id[ndone] = f->match_id;
    ndone++;
}
static const sr_port_host H = { plays, sim, done, 0, 0, 0 };   /* (prev_unit NULL: every unit an advance) */

static sr_port_fixture fx(uint32_t id, uint16_t u1, uint16_t u2, uint16_t h, uint16_t a, int legs, int lv, int neutral)
{
    sr_port_fixture f;
    memset(&f, 0, sizeof f);
    f.match_id = id; f.unit1 = u1; f.unit2 = u2; f.home = h; f.away = a;
    f.legs = (uint8_t)legs; f.level = (uint8_t)lv; f.neutral = (uint8_t)neutral;
    f.comp_id = (uint16_t)(id >> 8); f.label_id = 7; f.kind = 1; f.lfile = 102;
    memcpy(f.names, "SUPERCOP", 8);
    return f;
}
static sr_port_result res(uint32_t id, int a, int b, int a2, int b2, int eta, int etb, int pa, int pb, int w)
{
    sr_port_result r;
    memset(&r, 0, sizeof r);
    r.match_id = id;
    r.g90[0] = (uint8_t)a; r.g90[1] = (uint8_t)b; r.g90b[0] = (uint8_t)a2; r.g90b[1] = (uint8_t)b2;
    r.get[0] = (uint8_t)eta; r.get[1] = (uint8_t)etb; r.pens[0] = (uint8_t)pa; r.pens[1] = (uint8_t)pb;
    r.winner = (uint8_t)w;
    return r;
}

/* the career club: Juventus (102, 3); Supercoppa Inter (102, 0) - Napoli (102, 1) at unit 2, neutral;
   Recopa Juventus - Boca (off-file 200, 4) units 6 / 9; the Coppa D tie Juventus - Pro Patria (144, 50) at unit 8 */
#define JUV T(102, 3)
#define INT T(102, 0)
#define NAP T(102, 1)
#define BOC T(200, 4)
#define PRO T(144, 50)
#define S4 40
static sr_port_fixture SUP, REC, CPD;

static void q_b(void)
{
    sr_port P;
    int32_t bad = -1;
    sr_port_init(&P, JUV, 0, S4, 0xC0FFEE);
    EQ(sr_port_add(&P, &H, &SUP), 0, "the Supercoppa (one leg, neutral) queued");
    EQ(sr_port_add(&P, &H, &REC), 0, "the two-leg Recopa queued");
    EQ(sr_port_add(&P, &H, &CPD), SR_PORT_E_R5, "a Coppa D tie inside the Recopa's span: rule 5");
    EQ(P.n, 2, "the refused tie left out");
    sr_port_fixture all[3] = { SUP, REC, CPD };
    EQ(sr_port_check(all, 3, 0, S4, &H, &bad), SR_PORT_E_R5, "sr_port_check, the same table");
    EQ(bad, 2, "rule 5's fixture");
    /* the controls: rule 5's boundary on a calendar of every unit -- installed at unit2 + 1 (the tie at unit2 + 1,
       its install unit unit2 itself) refused, at unit2 + 2 accepted */
    all[2].unit1 = all[2].unit2 = (uint16_t)(REC.unit2 + 1);
    EQ(sr_port_check(all, 3, 0, S4, &H, &bad), SR_PORT_E_R5, "control: the tie one unit after the Recopa");
    all[2].unit1 = all[2].unit2 = (uint16_t)(REC.unit2 + 2);
    EQ(sr_port_check(all, 3, 0, S4, &H, &bad), 0, "control: the tie installed after the Recopa ends");
    all[2].unit1 = all[2].unit2 = (uint16_t)(REC.unit1 - 2);
    EQ(sr_port_check(all, 3, 0, S4, &H, &bad), 0, "control: the tie ends before the Recopa's install unit");
    all[2].home = INT;      /* another club's tie inside the span: no shared club, no rule 5 -- but Inter's */
    all[2].unit1 = all[2].unit2 = SUP.unit1 + 1;                    /* Supercoppa is one unit before it */
    EQ(sr_port_check(all, 3, 0, S4, &H, &bad), SR_PORT_E_R5, "rule 5 holds for every club, not only the career's");
    cases++;
}

static void rules(void)
{
    struct { const char *what; int code; } k[] = {
        { "rule 1: a league match the same unit", SR_PORT_E_R1 }, { "rule 2: a unit already past", SR_PORT_E_R2 },
        { "rule 3: three legs", SR_PORT_E_R3 }, { "rule 3: a neutral two-leg tie", SR_PORT_E_R3 },
        { "rule 3: one leg, two units", SR_PORT_E_R3 }, { "rule 3: two legs, leg 2 before leg 1", SR_PORT_E_R3 },
        { "rule 4: a club against itself", SR_PORT_E_R4 }, { "rule 4: no away club", SR_PORT_E_R4 },
        { "rule 6: leg 2 in the season end's slot-4 units", SR_PORT_E_SEASON_END },
        { "a unit of SR_PORT_NONE (no unit)", SR_PORT_E_R3 }, { "level 0 (NONE: a draw) on two legs", SR_PORT_E_LEVEL },
        { "level 6 (BETTER_PTS)", SR_PORT_E_LEVEL }, { "away goals on one leg", SR_PORT_E_LEVEL },
        { "match id 0", SR_PORT_E_ID }, { "a replay without its first match", SR_PORT_E_ID },
        { "a match id twice", SR_PORT_E_ID } };
    for (int c = 0; c < (int)(sizeof k / sizeof k[0]); c++) {
        sr_port P;
        sr_port_init(&P, JUV, 3, S4, 1);
        sr_port_fixture f = fx(0x501, 10, 10, NAP, PRO, 1, SR_PORT_LV_PENS, 0);
        nlg = 0;
        switch (c) {
        case 0: lg[nlg].team = PRO; lg[nlg++].unit = 10; break;
        case 1: f.unit1 = f.unit2 = 3; break;
        case 2: f.legs = 3; break;
        case 3: f.legs = 2; f.unit2 = 12; f.neutral = 1; break;
        case 4: f.unit2 = 11; break;
        case 5: f.legs = 2; f.unit2 = 10; break;
        case 6: f.away = NAP; break;
        case 7: f.away = SR_PORT_NONE; break;
        case 8: f.legs = 2; f.unit2 = S4; break;
        case 9: f.unit1 = f.unit2 = SR_PORT_NONE; break;
        case 10: f.level = SR_PORT_LV_NONE; f.legs = 2; f.unit2 = 12; break;
        case 11: f.level = 6; break;
        case 12: f.level = SR_PORT_LV_AWAY_PENS; break;
        case 13: f.match_id = 0; break;
        case 14: f.flags = SR_PORT_F_REPLAY; break;
        case 15: EQ(sr_port_add(&P, &H, &REC), 0, "the Recopa"); f.match_id = REC.match_id; f.unit1 = f.unit2 = 20; break;
        }
        const uint16_t n0 = P.n;
        EQ(sr_port_add(&P, &H, &f), k[c].code, k[c].what);
        EQ(P.n, n0, "a refused fixture not queued");
        int32_t bad = -1;
        if (c != 15) { EQ(sr_port_check(&f, 1, 3, S4, &H, &bad), k[c].code, k[c].what); EQ(bad, 0, "its index"); }
        cases++;
    }
    /* rule 1 on leg 2 too, and the same fixture accepted with no league match */
    sr_port P;
    sr_port_fixture f = fx(0x502, 10, 14, NAP, PRO, 2, SR_PORT_LV_AWAY_PENS, 0);
    sr_port_init(&P, JUV, 3, S4, 1);
    nlg = 1; lg[0].team = NAP; lg[0].unit = 14;
    EQ(sr_port_add(&P, &H, &f), SR_PORT_E_R1, "rule 1 on leg 2's unit");
    nlg = 0;
    EQ(sr_port_add(&P, &H, &f), 0, "the same tie, no league match");
    for (int i = 1; i < SR_PORT_MAX; i++) {
        sr_port_fixture g = fx(0x600 + (uint32_t)i, 16, 16, T(144, (uint16_t)(2 * i)), T(144, (uint16_t)(2 * i + 1)), 1, SR_PORT_LV_PENS, 0);
        EQ(sr_port_add(&P, &H, &g), 0, "a full season's fixtures");
    }
    sr_port_fixture g = fx(0x700, 18, 18, T(144, 120), T(144, 121), 1, SR_PORT_LV_PENS, 0);
    EQ(sr_port_add(&P, &H, &g), SR_PORT_E_FULL, "one fixture past SR_PORT_MAX");
    EQ(sizeof(sr_port), SR_PORT_SIZE, "sizeof(sr_port)");
    cases += 3;
}

static void winners(void)
{
    sr_port_fixture one = fx(1, 5, 5, NAP, PRO, 1, SR_PORT_LV_ET_PENS, 1), two = fx(2, 5, 8, NAP, PRO, 2, SR_PORT_LV_AWAY_PENS, 0);
    struct { const sr_port_fixture *f; int lv; sr_port_result r; int w; const char *what; } k[] = {
        { &one, SR_PORT_LV_ET_PENS, res(1, 2, 1, 0, 0, NG, NG, NG, NG, 0), 0, "one leg, 90'" },
        { &one, SR_PORT_LV_ET_PENS, res(1, 1, 1, 0, 0, 0, 1, NG, NG, 0), 1, "one leg, extra time" },
        { &one, SR_PORT_LV_ET_PENS, res(1, 1, 1, 0, 0, 1, 1, 4, 5, 0), 1, "one leg, penalties" },
        { &one, SR_PORT_LV_ET_PENS, res(1, 1, 1, 0, 0, NG, NG, 4, 3, 0), -1, "ET_PENS level, no extra time" },
        { &one, SR_PORT_LV_ET_PENS, res(1, 2, 1, 0, 0, 0, 0, NG, NG, 0), -1, "extra time after a 90' win" },
        { &one, SR_PORT_LV_ET_PENS, res(1, 1, 1, 0, 0, 2, 1, 4, 3, 0), -1, "penalties after an e.t. win" },
        { &one, SR_PORT_LV_ET_PENS, res(1, 1, 1, 0, 0, 1, 1, 3, 3, 0), -1, "penalties level" },
        { &one, SR_PORT_LV_ET_PENS, res(1, 1, 1, 0, 0, 1, NG, NG, NG, 0), -1, "extra time on one side only" },
        { &one, SR_PORT_LV_ET_PENS, res(1, 1, 0, 1, 0, NG, NG, NG, NG, 0), -1, "a second leg on one leg" },
        { &one, SR_PORT_LV_PENS, res(1, 0, 0, 0, 0, NG, NG, 2, 4, 0), 1, "PENS: straight to penalties" },
        { &one, SR_PORT_LV_PENS, res(1, 0, 0, 0, 0, 1, 0, NG, NG, 0), -1, "PENS: no extra time" },
        { &one, SR_PORT_LV_ET_BETTER, res(1, 0, 0, 0, 0, 0, 0, NG, NG, 0), 0, "ET_BETTER: the listed side" },
        { &one, SR_PORT_LV_ET_BETTER, res(1, 0, 0, 0, 0, 0, 0, 5, 4, 0), -1, "ET_BETTER: no penalties" },
        { &two, SR_PORT_LV_AWAY_PENS, res(2, 2, 0, 1, 0, NG, NG, NG, NG, 0), 0, "aggregate 2-1" },
        { &two, SR_PORT_LV_AWAY_PENS, res(2, 0, 1, 1, 2, NG, NG, NG, NG, 0), 0, "aggregate 2-2, away goals the home's" },
        { &two, SR_PORT_LV_AWAY_PENS, res(2, 1, 1, 0, 0, NG, NG, NG, NG, 0), 1, "1-1, 0-0: the away side's away goal" },
        { &two, SR_PORT_LV_AWAY_PENS, res(2, 1, 0, 1, 0, 1, 1, NG, NG, 0), 0, "e.t. goals level: the home side's away goal" },
        { &two, SR_PORT_LV_AWAY_PENS, res(2, 1, 0, 1, 0, 0, 0, 3, 5, 0), 0, "e.t. 0-0, penalties (leg 2's home first)" },
        { &two, SR_PORT_LV_AWAY_PENS, res(2, 1, 0, 1, 0, 1, 0, NG, NG, 0), 1, "e.t. won by leg 2's home" },
        { &two, SR_PORT_LV_AWAY_BETTER, res(2, 1, 0, 1, 0, NG, NG, NG, NG, 0), 0, "AWAY_BETTER: the listed side" },
        { &two, SR_PORT_LV_AWAY_BETTER, res(2, 1, 0, 1, 0, 0, 0, NG, NG, 0), -1, "AWAY_BETTER: no extra time" },
        { &two, SR_PORT_LV_ET_PENS, res(2, 1, 1, 0, 0, 0, 0, 4, 2, 0), 1, "ET_PENS on two legs: no away goals" },
        { &one, SR_PORT_LV_NONE, res(1, 1, 1, 0, 0, NG, NG, NG, NG, 0), 2, "NONE: 1-1, a draw" },
        { &one, SR_PORT_LV_NONE, res(1, 0, 0, 0, 0, NG, NG, NG, NG, 0), 2, "NONE: 0-0, a draw" },
        { &one, SR_PORT_LV_NONE, res(1, 2, 1, 0, 0, NG, NG, NG, NG, 0), 0, "NONE: 2-1, the home side" },
        { &one, SR_PORT_LV_NONE, res(1, 0, 1, 0, 0, NG, NG, NG, NG, 0), 1, "NONE: 0-1, the away side" },
        { &one, SR_PORT_LV_NONE, res(1, 1, 1, 0, 0, 1, 0, NG, NG, 0), -1, "NONE: no extra time" },
        { &one, SR_PORT_LV_NONE, res(1, 1, 1, 0, 0, NG, NG, 4, 3, 0), -1, "NONE: no penalties" },
        { &two, SR_PORT_LV_NONE, res(2, 1, 0, 1, 0, NG, NG, NG, NG, 0), -1, "NONE on two legs: no draw (rule refused)" },
    };
    for (int c = 0; c < (int)(sizeof k / sizeof k[0]); c++) {
        sr_port_fixture f = *k[c].f;
        f.level = (uint8_t)k[c].lv;
        EQ(sr_port_winner(&f, &k[c].r), k[c].w, k[c].what);
        cases++;
    }
    sr_port_result r = res(1, 0, 3, 0, 0, NG, NG, NG, NG, 0);
    r.status = 1; EQ(sr_port_winner(&one, &r), 1, "a home forfeit");
    r.status = 2; EQ(sr_port_winner(&one, &r), 0, "an away forfeit");
    r.status = 3; EQ(sr_port_winner(&one, &r), -1, "status 3");
    r.status = 0; r.match_id = 9; EQ(sr_port_winner(&one, &r), -1, "another match's result");
    cases += 4;
}

static int saved_same(const sr_port *a, const sr_port *b)
{
    static uint8_t x[4096], y[4096];
    const int32_t n = sr_port_save(a, x, sizeof x), m = sr_port_save(b, y, sizeof y);
    return n > 0 && n == m && !memcmp(x, y, (size_t)n);
}
static void round_trip(const sr_port *P, const char *what)
{
    static uint8_t buf[4096];
    static sr_port L;
    const int32_t n = sr_port_save(P, buf, sizeof buf);
    EQ(n, sr_port_save_size(P), what);
    EQ(sr_port_save(P, buf, n - 1), SR_PORT_E_SAVE, "room one byte short");
    EQ(sr_port_load(&L, buf, n, P->pack_hash), 0, what);
    if (L.n != P->n || L.pending != P->pending || L.career != P->career || L.unit != P->unit ||
        memcmp(L.state, P->state, P->n) || memcmp(L.f, P->f, P->n * sizeof L.f[0]) || !saved_same(P, &L))
        FAIL("%s: the loaded port differs", what);
    for (int i = 0; i < P->n; i++)
        if (P->state[i] == SR_PORT_PLAYED && memcmp(&L.r[i], &P->r[i], sizeof L.r[i])) FAIL("%s: result %d", what, i);
    EQ(sr_port_load(&L, buf, n, P->pack_hash + 1), SR_PORT_E_SAVE, "another pack's save");
    EQ(sr_port_load(&L, buf, n - 1, P->pack_hash), SR_PORT_E_SAVE, "a truncated section");
    buf[n] = 0;
    EQ(sr_port_load(&L, buf, n + 1, P->pack_hash), SR_PORT_E_SAVE, "a byte past the section");
    buf[0] = SR_PORT_VERSION + 1;
    EQ(sr_port_load(&L, buf, n, P->pack_hash), SR_PORT_E_SAVE, "a version past SR_PORT_VERSION");
    EQ(L.n, 0, "a refused load leaves no port");
    buf[0] = SR_PORT_VERSION;
    cases++;
}

static void run(void)
{
    sr_port P;
    sr_port_fixture f;
    sr_port_result r;
    nlg = nsim = ndone = 0;
    sr_port_init(&P, JUV, 0, S4, 0xC0FFEE);
    EQ(sr_port_add(&P, &H, &SUP), 0, "Supercoppa");
    EQ(sr_port_add(&P, &H, &REC), 0, "Recopa");
    round_trip(&P, "save: all queued");
    EQ(sr_port_poll(&P, &H, 1, 1 + 1, &f), 0, "unit 1: nothing for the career club");
    EQ(sr_port_advance(&P, &H, 1), 0, "unit 1: the Supercoppa not yet");
    EQ(sr_port_advance(&P, &H, 2), 1, "unit 2: the Supercoppa simulated");
    EQ(nsim, 1, "one sim call"); EQ(ndone, 1, "its outcome to the producer");
    EQ(P.state[0], SR_PORT_PLAYED, "the Supercoppa played"); EQ(P.r[0].winner, 0, "Inter (2-1)");
    EQ(sr_port_advance(&P, &H, 3), 0, "the career club's tie never simulated by advance");
    EQ(sr_port_poll(&P, &H, 4, 4 + 1, &f), 0, "unit 4: the Recopa two units off");
    EQ(sr_port_poll(&P, &H, 5, 5 + 1, &f), 1, "unit 5: the Recopa, one unit ahead");
    EQ(f.match_id, REC.match_id, "the Recopa installed"); EQ(P.pending, REC.match_id, "pending");
    EQ(sr_port_poll(&P, &H, 6, 6 + 1, &f), 1, "asked again: the same"); EQ(f.match_id, REC.match_id, "the same fixture");
    round_trip(&P, "save: the Recopa installed");
    r = res(0x9999, 1, 0, 1, 1, NG, NG, NG, NG, 0);
    EQ(sr_port_result_in(&P, &H, &r), SR_PORT_E_PENDING, "another match's result");
    r = res(REC.match_id, 1, 0, 1, 1, NG, NG, NG, NG, 1);
    EQ(sr_port_result_in(&P, &H, &r), SR_PORT_E_WINNER, "1-0, 1-1: Boca reported, the engine reads Juventus");
    EQ(P.state[1], SR_PORT_INSTALLED, "a refused result changes nothing");
    r = res(REC.match_id, 1, 0, 1, 1, 0, 0, NG, NG, 0);
    EQ(sr_port_result_in(&P, &H, &r), SR_PORT_E_RESULT, "extra time after an aggregate win");
    r = res(REC.match_id, 1, 0, 1, 1, NG, NG, NG, NG, 0);
    EQ(sr_port_result_in(&P, &H, &r), 0, "the Recopa's result in");
    EQ(P.pending, 0, "nothing pending"); EQ(ndone, 2, "its outcome to the producer");
    EQ(sr_port_result_in(&P, &H, &r), SR_PORT_E_PENDING, "the same result twice");
    EQ(sr_port_poll(&P, &H, 10, 10 + 1, &f), 0, "the career club's season done");
    round_trip(&P, "save: all played");
    /* the control: a stored winner flipped in the saved section */
    static uint8_t buf[4096];
    static sr_port L;
    const int32_t n = sr_port_save(&P, buf, sizeof buf);
    buf[n - 1] ^= 1;
    EQ(sr_port_load(&L, buf, n, P.pack_hash), SR_PORT_E_SAVE, "control: a saved winner flipped");
    cases++;

    /* MISSED: the exe never polled before the Recopa's first unit */
    sr_port_init(&P, JUV, 0, S4, 1);
    EQ(sr_port_add(&P, &H, &REC), 0, "Recopa");
    EQ(sr_port_poll(&P, &H, REC.unit1, REC.unit1 + 1, &f), SR_PORT_E_MISSED, "the Recopa's first unit passed uninstalled");
    nsim = ndone = 0;
    EQ(sr_port_missed(&P, &H, REC.unit1, REC.unit1 + 1), 1, "the missed Recopa simulated");
    EQ(nsim, 1, "one sim call"); EQ(P.state[0], SR_PORT_PLAYED, "played"); EQ(P.pending, 0, "never installed");
    EQ(sr_port_poll(&P, &H, REC.unit1, REC.unit1 + 1, &f), 0, "poll again: nothing");
    cases++;

    /* a load has no rule 1: revalidate with the host at the first advance */
    sr_port_init(&P, JUV, 0, S4, 1);
    EQ(sr_port_add(&P, &H, &SUP), 0, "Supercoppa"); EQ(sr_port_add(&P, &H, &REC), 0, "Recopa");
    const int32_t sn = sr_port_save(&P, buf, sizeof buf);
    EQ(sr_port_load(&L, buf, sn, 1), 0, "loaded");
    int32_t bad = -1;
    EQ(sr_port_revalidate(&L, &H, &bad), 0, "no league clash");
    nlg = 1; lg[0].team = BOC; lg[0].unit = REC.unit2;
    EQ(sr_port_revalidate(&L, &H, &bad), SR_PORT_E_R1, "Boca's league match on leg 2: refused after the load");
    EQ(bad, 1, "the Recopa");
    EQ(sr_port_revalidate(&L, 0, &bad), SR_PORT_E_ARGS, "no host: no revalidation");
    nlg = 0;
    cases++;
}

static void club_change(void)
{
    sr_port P;
    sr_port_fixture f, g = fx(0x401, 12, 12, NAP, BOC, 1, SR_PORT_LV_ET_PENS, 0);
    nlg = nsim = ndone = 0;
    g.unit1 = g.unit2 = REC.unit2 + 2;              /* Napoli's next tie, after Boca's Recopa */
    sr_port_init(&P, JUV, 0, S4, 1);
    EQ(sr_port_add(&P, &H, &REC), 0, "Recopa");
    EQ(sr_port_add(&P, &H, &g), 0, "Napoli - Boca");
    EQ(sr_port_poll(&P, &H, 5, 5 + 1, &f), 1, "the Recopa installed");
    EQ(sr_port_advance(&P, &H, 7), 0, "leg 1 played in slot 4, unit 7: nothing else due");
    EQ(sr_port_club_change(&P, &H, NAP), 0, "between the legs Juventus' manager goes to Napoli");
    EQ(nsim, 1, "the pending Recopa simulated"); EQ(ndone, 1, "and its outcome given");
    EQ(P.state[0], SR_PORT_PLAYED, "the Recopa played"); EQ(P.pending, 0, "slot 4 free");
    EQ(P.career, NAP, "the new career club");
    EQ(sr_port_advance(&P, &H, 11), 0, "Napoli's tie is the career club's now: not simulated");
    EQ(sr_port_poll(&P, &H, 10, 10 + 1, &f), 1, "Napoli's tie next"); EQ(f.match_id, g.match_id, "Napoli - Boca");
    EQ(sr_port_club_change(&P, &H, JUV), 0, "back to Juventus with Napoli's tie pending");
    EQ(sr_port_advance(&P, &H, 12), 0, "the pending tie simulated by the change, not again");
    EQ(nsim, 2, "two sim calls in all"); EQ(ndone, 2, "two outcomes");
    EQ(sr_port_club_change(&P, &H, NAP), 0, "a change with nothing pending");
    EQ(nsim, 2, "no sim call");
    cases++;
}

/* the game's calendar skips units (probe 42-fprobe): poll(unit, next_unit), MISSED only at unit1 <= unit, rule 5 on
   the install unit = the advance before unit1 */
static const uint16_t CAL[] = { 56, 57, 58, 59, 61, 63, 65, 68, 70, 72 };
#define NCAL ((int)(sizeof CAL / sizeof CAL[0]))
static int32_t prevu(void *c, uint16_t u)
{
    (void)c;
    for (int i = 1; i < NCAL; i++) if (CAL[i] == u) return CAL[i - 1];
    return -1;
}
static void gaps(void)
{
    const sr_port_host G = { plays, sim, done, prevu, 0, 0 };
    sr_port P;
    sr_port_fixture f, a = fx(0x801, 57, 59, JUV, BOC, 2, SR_PORT_LV_AWAY_PENS, 0), b = fx(0x802, 61, 61, JUV, PRO, 1, SR_PORT_LV_PENS, 0);
    int32_t bad = -1;
    nlg = nsim = ndone = 0;
    sr_port_fixture t[2] = { a, b };
    EQ(sr_port_check(t, 2, 56, S4 + 100, &G, &bad), SR_PORT_E_R5, "gaps: a tie at 61 installed at 59, the Recopa's leg 2");
    EQ(sr_port_check(t, 2, 56, S4 + 100, &H, &bad), 0, "control: the same table on a calendar of every unit (install 60)");
    t[1].unit1 = t[1].unit2 = 63;
    EQ(sr_port_check(t, 2, 56, S4 + 100, &G, &bad), 0, "gaps: the tie at 63, installed at 61 > 59");
    t[1].unit1 = t[1].unit2 = 56;
    EQ(sr_port_check(t, 2, 55, S4 + 100, &G, &bad), SR_PORT_E_R5, "gaps: the first calendar unit has no advance before it");
    sr_port_init(&P, JUV, 56, S4 + 100, 1);
    b.unit1 = b.unit2 = 63;
    EQ(sr_port_add(&P, &G, &a), 0, "Recopa 57 / 59"); EQ(sr_port_add(&P, &G, &b), 0, "the tie at 63");
    EQ(sr_port_poll(&P, &G, 56, 57, &f), 1, "advance 56, next 57: the Recopa due"); EQ(f.match_id, a.match_id, "Recopa");
    sr_port_result r = res(a.match_id, 1, 0, 0, 0, NG, NG, NG, NG, 0);
    EQ(sr_port_result_in(&P, &G, &r), 0, "the Recopa played");
    EQ(sr_port_poll(&P, &G, 59, 61, &f), 0, "advance 59, next 61: the tie at 63 not yet");
    EQ(sr_port_poll(&P, &G, 61, 63, &f), 1, "advance 61, next 63 (62 skipped): the tie installed"); EQ(f.match_id, b.match_id, "the tie");
    sr_port_init(&P, JUV, 56, S4 + 100, 1);
    EQ(sr_port_add(&P, &G, &b), 0, "the tie at 63");
    EQ(sr_port_poll(&P, &G, 59, 61, &f), 0, "advance 59, next 61");
    EQ(sr_port_poll(&P, &G, 63, 65, &f), SR_PORT_E_MISSED, "advance 63 with the tie never installed: MISSED (no poll at 61)");
    EQ(sr_port_missed(&P, &G, 63, 65), 1, "the missed tie simulated");
    cases += 3;
}

/* G1: LV_NONE, a one-leg match that may end level (a friendly): winner 2; the FP section's version 1, a v0 section
   (no LV_NONE fixture possible) still read */
static void draws(void)
{
    static uint8_t buf[4096];
    static sr_port P, L;
    sr_port_fixture f, d = fx(0xD01, 12, 12, JUV, PRO, 1, SR_PORT_LV_NONE, 0);
    sr_port_result r;
    nlg = nsim = ndone = 0;
    sr_port_init(&P, JUV, 3, S4, 0xD0);
    EQ(sr_port_add(&P, &H, &d), 0, "NONE: a one-leg friendly queued");
    round_trip(&P, "save: a NONE fixture queued");
    EQ(sr_port_poll(&P, &H, 11, 12, &f), 1, "NONE: installed"); EQ(f.match_id, d.match_id, "the friendly");
    r = res(d.match_id, 1, 1, 0, 0, NG, NG, NG, NG, 0);
    EQ(sr_port_result_in(&P, &H, &r), SR_PORT_E_WINNER, "NONE: 1-1 reported as a home win");
    r.winner = 2;
    EQ(sr_port_result_in(&P, &H, &r), 0, "NONE: 1-1, winner 2");
    EQ(P.r[0].winner, 2, "the draw stored"); EQ(ndone, 1, "its outcome to the producer");
    round_trip(&P, "save: a drawn friendly");
    int32_t n = sr_port_save(&P, buf, sizeof buf);
    EQ(buf[0] | buf[1] << 8, SR_PORT_VERSION, "the FP section's version"); EQ(SR_PORT_VERSION, 1, "version 1");
    buf[0] = 0;
    EQ(sr_port_load(&L, buf, n, P.pack_hash), SR_PORT_E_SAVE, "a v0 section with a NONE fixture");
    buf[0] = 2;
    EQ(sr_port_load(&L, buf, n, P.pack_hash), SR_PORT_E_SAVE, "version 2");
    /* an old v0 section (no NONE level): read as it was */
    sr_port_init(&P, JUV, 0, S4, 0xC0FFEE);
    EQ(sr_port_add(&P, &H, &SUP), 0, "v0: Supercoppa"); EQ(sr_port_add(&P, &H, &REC), 0, "v0: Recopa");
    EQ(sr_port_advance(&P, &H, 2), 1, "v0: the Supercoppa simulated");
    n = sr_port_save(&P, buf, sizeof buf);
    buf[0] = 0; buf[1] = 0;
    EQ(sr_port_load(&L, buf, n, P.pack_hash), 0, "an old v0 section read");
    EQ(L.n, 2, "v0: two fixtures"); EQ(L.state[0], SR_PORT_PLAYED, "v0: the played one");
    EQ(saved_same(&P, &L), 1, "v0 read, saved again as v1: the same bytes");
    cases += 3;
}

/* rule 5 as its invariant (G5, Nazionali's q13 chain): slot 4 holds ONE unplayed port fixture. A club's next tie
   added after the previous one's result: accepted even at the next unit (129 / 130 / 131, lane 1's matchday chain);
   wider spacing: all pending at once; a real overlap of two UNPLAYED ties: still refused */
static void chain(void)
{
    sr_port P;
    sr_port_fixture f, m[3];
    sr_port_result r;
    int32_t bad = -1;
    nlg = nsim = ndone = 0;
    for (int k = 0; k < 3; k++) m[k] = fx(0xA01 + (uint32_t)k, (uint16_t)(129 + k), (uint16_t)(129 + k), JUV, PRO, 1, SR_PORT_LV_PENS, 0);
    sr_port_init(&P, JUV, 120, 200, 7);
    EQ(sr_port_add(&P, &H, &m[0]), 0, "chain: matchday 129 queued");
    EQ(sr_port_add(&P, &H, &m[1]), SR_PORT_E_R5, "chain: 130 while 129 is unplayed (installed at 129): a real overlap");
    for (int k = 0; k < 3; k++) {
        EQ(sr_port_poll(&P, &H, (uint16_t)(128 + k), (uint16_t)(129 + k), &f), 1, "chain: the matchday installed");
        EQ(f.match_id, m[k].match_id, "chain: the right matchday");
        r = res(m[k].match_id, 1, 0, 0, 0, NG, NG, NG, NG, 0);
        EQ(sr_port_result_in(&P, &H, &r), 0, "chain: its result in");
        if (k < 2) EQ(sr_port_add(&P, &H, &m[k + 1]), 0, "chain: the next matchday added after the result, one unit on");
    }
    EQ(P.n, 3, "chain: three fixtures"); EQ(P.state[2], SR_PORT_PLAYED, "chain: all played");
    sr_port_fixture z = fx(0xA10, 131, 131, PRO, NAP, 1, SR_PORT_LV_PENS, 0);
    EQ(sr_port_add(&P, &H, &z), SR_PORT_E_R5, "control: a tie on a played one's unit (Pro Patria twice at 131)");
    z.unit1 = z.unit2 = 130; z.home = JUV;
    EQ(sr_port_add(&P, &H, &z), SR_PORT_E_R5, "control: Juventus again at 130, inside the played chain");
    EQ(sr_port_advance(&P, &H, 131), 0, "the host's advance to 131");
    z.unit1 = z.unit2 = 127;
    EQ(sr_port_add(&P, &H, &z), SR_PORT_E_R2, "control: a tie at 127, before the played ones: rule 2 (past), not 5");
    round_trip(&P, "save: the 129 / 130 / 131 chain played");
    EQ(sr_port_check(m, 3, 120, 200, &H, &bad), SR_PORT_E_R5, "control: the same table unplayed (no state): rule 5");
    EQ(bad, 1, "control: the second matchday");
    /* wider spacing: 129 / 131 / 133, all pending at once */
    for (int k = 0; k < 3; k++) m[k].unit1 = m[k].unit2 = (uint16_t)(129 + 2 * k);
    sr_port_init(&P, JUV, 120, 200, 7);
    for (int k = 0; k < 3; k++) EQ(sr_port_add(&P, &H, &m[k]), 0, "spacing 2: all three queued, unplayed");
    /* a played tie frees slot 4 only for itself: a third, pending one still overlapping the second is refused */
    m[0].unit1 = m[0].unit2 = 129; m[1].unit1 = m[1].unit2 = 131; m[2].unit1 = m[2].unit2 = 132;
    sr_port_init(&P, JUV, 120, 200, 7);
    EQ(sr_port_add(&P, &H, &m[0]), 0, "overlap: 129"); EQ(sr_port_add(&P, &H, &m[1]), 0, "overlap: 131");
    EQ(sr_port_poll(&P, &H, 128, 129, &f), 1, "overlap: 129 installed");
    r = res(m[0].match_id, 1, 0, 0, 0, NG, NG, NG, NG, 0);
    EQ(sr_port_result_in(&P, &H, &r), 0, "overlap: 129 played");
    EQ(sr_port_add(&P, &H, &m[2]), SR_PORT_E_R5, "overlap: 132 with 131 unplayed: still rule 5");
    cases += 5;
}

/* rule 6 (probe Q6, MC's review fixport-r6): no port fixture in a slot-4 reserved window [B, E] of either club's
   division -- statically at add / check and live at poll (a club change, a window known late); a refused due tie
   simulated, one not yet due left queued (no result before its date), slot 4 left to the exe's user */
static uint16_t WJ[2][2] = { { 20, 22 }, { 30, SR_PORT_NONE } }, WN[64][2];  /* Juventus: Coppa D 20-22, season end L 30 */
static int nwn;
static int32_t wins(void *c, uint16_t team, uint16_t (*out)[2], int32_t max)
{
    (void)c;
    int32_t n = 0;
    if (team == JUV) for (; n < 2 && n < max; n++) out[n][0] = WJ[n][0], out[n][1] = WJ[n][1];
    if (team == NAP) {
        for (; n < nwn && n < max; n++) out[n][0] = WN[n][0], out[n][1] = WN[n][1];
        return nwn;                     /* (the count, as a host that has more than max says it) */
    }
    return n;
}
static void windows(void)
{
    const sr_port_host E = { plays, sim, done, 0, wins, 0 };
    sr_port P;
    sr_port_fixture f, x = fx(0x901, 28, 30, JUV, BOC, 2, SR_PORT_LV_AWAY_PENS, 0);
    int32_t bad = -1;
    nlg = nsim = ndone = 0; nwn = 0;
    struct { uint16_t u1, u2; int code; const char *what; } k[] = {
        { 28, 30, SR_PORT_E_SLOT4_RESERVED, "leg 2 at L = 30: the season end's window" },
        { 28, 29, 0, "leg 2 at L - 1" },
        { 19, 21, SR_PORT_E_SLOT4_RESERVED, "mid-season: leg 2 inside the Coppa D window 20-22" },
        { 21, 23, SR_PORT_E_SLOT4_RESERVED, "mid-season: leg 1 inside it" },
        { 17, 19, 0, "all before B = 20" },
        { 24, 26, 0, "all after E = 22 (installed at 23)" },
        { 23, 25, 0, "installed at 22 = E: the advance from E runs after its matches (fprobe-clash98)" },
        { 22, 25, SR_PORT_E_SLOT4_RESERVED, "control: installed at 21, inside the window" },
        { 10, 35, SR_PORT_E_SLOT4_RESERVED, "a span over a whole window" } };
    for (int c = 0; c < (int)(sizeof k / sizeof k[0]); c++) {
        x.unit1 = k[c].u1; x.unit2 = k[c].u2;
        EQ(sr_port_check(&x, 1, 0, SR_PORT_NONE, &E, &bad), k[c].code, k[c].what);
        cases++;
    }
    sr_port_fixture nap = fx(0x902, 33, 33, NAP, PRO, 1, SR_PORT_LV_PENS, 0), n2 = fx(0x905, 38, 38, NAP, PRO, 1, SR_PORT_LV_PENS, 0);
    x.unit1 = 33; x.unit2 = 33; x.away = PRO; x.home = BOC; x.legs = 1; x.level = SR_PORT_LV_PENS;
    EQ(sr_port_check(&x, 1, 0, SR_PORT_NONE, &E, &bad), 0, "two clubs with no windows: past Juventus' L");
    x.home = JUV;
    EQ(sr_port_check(&x, 1, 0, SR_PORT_NONE, &E, &bad), SR_PORT_E_SLOT4_RESERVED, "either club's windows: Juventus' L");
    x.home = BOC; x.away = JUV;
    EQ(sr_port_check(&x, 1, 0, SR_PORT_NONE, &E, &bad), SR_PORT_E_SLOT4_RESERVED, "the away club's windows too");
    sr_port_init(&P, JUV, 0, SR_PORT_NONE, 1);
    EQ(sr_port_add(&P, &E, &nap), 0, "Napoli's tie at 33: no window in its division");
    EQ(sr_port_add(&P, &E, &n2), 0, "Napoli's tie at 38");
    EQ(sr_port_club_change(&P, &E, NAP), 0, "the manager goes to Napoli");
    nwn = 1; WN[0][0] = 33; WN[0][1] = SR_PORT_NONE;                /* Napoli's division: a play-off after all */
    EQ(sr_port_poll(&P, &E, 32, 33, &f), SR_PORT_E_SLOT4_RESERVED, "poll: the tie at 33 meets the window, refused live");
    EQ(P.pending, 0, "never installed: slot 4 left to the play-off"); EQ(P.state[0], SR_PORT_QUEUED, "still queued");
    EQ(sr_port_missed(&P, &E, 32, 33), 1, "the due tie simulated");
    EQ(P.state[0], SR_PORT_PLAYED, "played by the sim"); EQ(P.state[1], SR_PORT_QUEUED, "the tie at 38 not yet due: queued");
    EQ(sr_port_poll(&P, &E, 32, 33, &f), 0, "poll again: nothing due");
    EQ(sr_port_poll(&P, &E, 37, 38, &f), SR_PORT_E_SLOT4_RESERVED, "the tie at 38, due now: refused");
    EQ(sr_port_missed(&P, &E, 37, 38), 1, "then simulated on its date"); EQ(P.pending, 0, "slot 4 untouched");
    sr_port_init(&P, JUV, 0, 30, 1);                                /* no slot4_windows: one window [s4first, NONE] */
    x = fx(0x904, 28, 29, JUV, BOC, 2, SR_PORT_LV_AWAY_PENS, 0);
    EQ(sr_port_add(&P, &H, &x), 0, "s4first 30, leg 2 at 29");
    x = fx(0x906, 31, 31, NAP, PRO, 1, SR_PORT_LV_PENS, 0);
    EQ(sr_port_add(&P, &H, &x), SR_PORT_E_SLOT4_RESERVED, "s4first 30, a tie at 31");
    EQ(SR_PORT_E_SEASON_END, SR_PORT_E_SLOT4_RESERVED, "the season-end alias"); EQ(SR_PORT_E_R6, SR_PORT_E_SLOT4_RESERVED, "R6");
    /* a Serie D division: its season end + 12 Coppa D rounds = 13 windows (World 2026-27); the 13th must count */
    x = fx(0x907, 90, 90, NAP, PRO, 1, SR_PORT_LV_PENS, 0);
    for (nwn = 0; nwn < 12; nwn++) WN[nwn][0] = (uint16_t)(40 + 4 * nwn), WN[nwn][1] = (uint16_t)(41 + 4 * nwn);
    EQ(sr_port_check(&x, 1, 0, SR_PORT_NONE, &E, &bad), 0, "12 windows, a tie at 90 outside them all");
    WN[12][0] = 89; WN[12][1] = 90; nwn = 13;
    EQ(sr_port_check(&x, 1, 0, SR_PORT_NONE, &E, &bad), SR_PORT_E_SLOT4_RESERVED, "the 13th window [89, 90]: refused");
    for (nwn = 0; nwn < SR_PORT_WINDOWS; nwn++) WN[nwn][0] = 200, WN[nwn][1] = 201;
    WN[nwn][0] = 89; WN[nwn][1] = 90; nwn++;                        /* the one window past what fits covers it */
    EQ(sr_port_check(&x, 1, 0, SR_PORT_NONE, &E, &bad), SR_PORT_E_SLOT4_RESERVED, "more windows than SR_PORT_WINDOWS: refused, never unread");
    nwn = 0;
    cases += 7;
}

/* MC 15/11 (Motore's world_fport_ld_win): rules 1 and 6 read live data (the league's matches, the slot-4 windows), so a
   PLAYED fixture is never failed by them when that data changes after it; revalidation reports EVERY failing fixture
   (sr_port_revalidate_all), never only the first that could mask the others; sr_port_check_queue is that check */
static void revalidate_played(void)
{
    const sr_port_host E = { plays, sim, done, 0, wins, 0 };
    sr_port P;
    const sr_port_fixture y = fx(0x903, 18, 18, JUV, NAP, 1, SR_PORT_LV_ET_PENS, 0),
                          x = fx(0x902, 24, 26, JUV, BOC, 2, SR_PORT_LV_AWAY_PENS, 0);
    int32_t bad = -1, nb = -1;
    uint32_t ids[4] = { 0, 0, 0, 0 };
    nlg = 0; nwn = 0;
    sr_port_init(&P, JUV, 0, 30, 1);
    EQ(sr_port_add(&P, &E, &y), 0, "a one-leg tie at 18, before the Coppa D window 20-22");
    EQ(sr_port_add(&P, &E, &x), 0, "a two-leg tie 24-26, after it");
    P.state[0] = SR_PORT_PLAYED;
    WJ[0][0] = 16;                                      /* (the window now known from 16: over the played tie) */
    EQ(sr_port_revalidate_all(&P, &E, &bad, &nb, ids, 4), 0, "REVAL 0: a played tie under a new window");
    EQ(nb, 0, "none failing");
    EQ(sr_port_revalidate(&P, &E, &bad), 0, "the same through sr_port_revalidate");
    nlg = 1; lg[0].team = NAP; lg[0].unit = 18;
    EQ(sr_port_revalidate(&P, &E, &bad), 0, "REVAL 0: a league match moved onto the played tie's unit");
    P.state[0] = SR_PORT_QUEUED;                        /* the control: the same tie not played yet */
    EQ(sr_port_revalidate(&P, &E, &bad), SR_PORT_E_SLOT4_RESERVED, "control: queued, the window refuses it");
    nlg = 2; lg[1].team = BOC; lg[1].unit = 26;         /* and Boca's league match on the other tie's leg 2 */
    bad = -1;
    EQ(sr_port_revalidate_all(&P, &E, &bad, &nb, ids, 4), SR_PORT_E_SLOT4_RESERVED, "two failing: the first's code");
    EQ(bad, 0, "the first's index"); EQ(nb, 2, "both reported");
    EQ(ids[0], 0x903, "the first's id"); EQ(ids[1], 0x902, "the second's id (rule 1)");
    ids[1] = 0;
    EQ(sr_port_revalidate_all(&P, &E, &bad, &nb, ids, 1), SR_PORT_E_SLOT4_RESERVED, "one id slot");
    EQ(nb, 2, "the count still 2"); EQ(ids[1], 0, "past max_ids: untouched");
    EQ(sr_port_revalidate(&P, &E, &bad), SR_PORT_E_SLOT4_RESERVED, "sr_port_revalidate: the first only");
    EQ(sr_port_revalidate_all(&P, &E, &bad, 0, ids, 4), SR_PORT_E_ARGS, "no count: refused");
    EQ(sr_port_revalidate_all(&P, &E, &bad, &nb, 0, 4), SR_PORT_E_ARGS, "ids room without ids: refused");
    EQ(sr_port_check_queue(P.f, P.n, P.n, P.state, P.unit, P.s4first, &E, &bad), SR_PORT_E_SLOT4_RESERVED,
       "check_queue = revalidate's check");
    P.state[0] = SR_PORT_PLAYED;
    EQ(sr_port_check_queue(P.f, P.n, P.n, P.state, P.unit, P.s4first, &E, &bad), SR_PORT_E_R1, "played: only Boca's");
    EQ(bad, 1, "the second tie");
    EQ(sr_port_check_queue(P.f, P.n, 0, P.state, 20, P.s4first, &E, &bad), SR_PORT_E_R2, "from 0: rule 2 for all");
    EQ(sr_port_check_queue(P.f, P.n, P.n + 1, P.state, 0, P.s4first, &E, &bad), SR_PORT_E_ARGS, "from past n");
    WJ[0][0] = 20;
    nlg = nsim = ndone = 0;
    cases += 4;
}

/* rule 7 (5.0 E4, MC 21/11): no leg of a port fixture inside a national-team window [B, E] of either club's country
   (World 2026-27's: w2026-09 70-73, w2026-11 82-83, w2027-03 118-119, w2027-06a 138-139 for every country; AFCON 2027
   140-148 for the CAF countries only). Per leg, never the install unit; checked after rule 6, live (not on PLAYED) */
#define CAF1 T(130, 2)
#define CAF2 T(131, 7)
static const uint16_t NTC[4][2] = { { 70, 73 }, { 82, 83 }, { 118, 119 }, { 138, 139 } };
static int ntmore;                      /* (twin 5: a host with more windows than fit) */
static int32_t ntw(void *c, uint16_t team, uint16_t (*out)[2], int32_t max)
{
    (void)c;
    int32_t n = 0;
    const int caf = (team & 0xFF) == 130 || (team & 0xFF) == 131;
    const int32_t want = (ntmore && team == JUV) ? max + 1 : 4 + caf;
    for (; n < 4 && n < max; n++) out[n][0] = NTC[n][0], out[n][1] = NTC[n][1];
    if (caf && n < max) out[n][0] = 140, out[n][1] = 148, n++;
    for (; n < want && n < max; n++) out[n][0] = 250, out[n][1] = 251;
    return want;
}
static void ntwindows(void)
{
    const sr_port_host N = { plays, sim, done, 0, 0, 0, ntw }, NW = { plays, sim, done, 0, wins, 0, ntw };
    sr_port P;
    sr_port_fixture f, x = fx(0xA01, 71, 71, JUV, NAP, 1, SR_PORT_LV_PENS, 0);
    int32_t bad = -1;
    nlg = nsim = ndone = 0; nwn = 0; ntmore = 0;
    struct { uint16_t u1, u2; uint8_t legs; uint16_t h, a; int code; const char *what; } k[] = {
        { 71, 71, 1, JUV, NAP, SR_PORT_E_R7, "twin 1: one leg at 71, inside w2026-09 70-73" },
        { 70, 70, 1, JUV, NAP, SR_PORT_E_R7, "B itself (inclusive)" },
        { 73, 73, 1, JUV, NAP, SR_PORT_E_R7, "E itself (inclusive)" },
        { 69, 69, 1, JUV, NAP, 0, "the week before B" },
        { 74, 74, 1, JUV, NAP, 0, "the week after E" },
        { 69, 74, 2, JUV, BOC, 0, "twin 2: legs 69 / 74 around the window, installed at 68: per leg, accepted" },
        { 66, 72, 2, JUV, BOC, SR_PORT_E_R7, "twin 3: leg 2 at 72 inside" },
        { 72, 76, 2, JUV, BOC, SR_PORT_E_R7, "leg 1 at 72 inside" },
        { 141, 141, 1, CAF1, CAF2, SR_PORT_E_R7, "twin 4: AFCON 140-148, two CAF clubs: refused" },
        { 141, 141, 1, JUV, NAP, 0, "twin 4: the same week, two UEFA clubs: accepted" },
        { 141, 141, 1, JUV, CAF1, SR_PORT_E_R7, "twin 7: UEFA v CAF in AFCON weeks: refused (either club)" },
        { 141, 141, 1, CAF1, JUV, SR_PORT_E_R7, "twin 7: CAF v UEFA, the home side's windows" },
        { 139, 147, 2, JUV, BOC, SR_PORT_E_R7, "leg 1 in w2027-06a 138-139" },
        { 120, 137, 2, JUV, CAF1, 0, "between w2027-03 and w2027-06a" } };
    for (int c = 0; c < (int)(sizeof k / sizeof k[0]); c++) {
        x.unit1 = k[c].u1; x.unit2 = k[c].u2; x.legs = k[c].legs; x.home = k[c].h; x.away = k[c].a;
        x.level = k[c].legs == 2 ? SR_PORT_LV_AWAY_PENS : SR_PORT_LV_PENS;
        EQ(sr_port_check(&x, 1, 0, SR_PORT_NONE, &N, &bad), k[c].code, k[c].what);
        cases++;
    }
    /* twin 2's other half: the same weeks as a slot-4 window (rule 6, an interval) refuse the straddling tie */
    x = fx(0xA02, 69, 74, JUV, BOC, 2, SR_PORT_LV_AWAY_PENS, 0);
    WJ[0][0] = 70; WJ[0][1] = 73; WJ[1][0] = 200;       /* (Juventus' season end moved past these weeks) */
    EQ(sr_port_check(&x, 1, 0, SR_PORT_NONE, &NW, &bad), SR_PORT_E_SLOT4_RESERVED, "twin 2: 70-73 as a slot-4 window: R6 refuses the straddle");
    x.unit1 = 71; x.unit2 = 75;
    EQ(sr_port_check(&x, 1, 0, SR_PORT_NONE, &NW, &bad), SR_PORT_E_SLOT4_RESERVED, "both broken: rule 6's code first");
    WJ[0][0] = 20; WJ[0][1] = 22;
    EQ(sr_port_check(&x, 1, 0, SR_PORT_NONE, &NW, &bad), SR_PORT_E_R7, "rule 6 passes: R7");
    WJ[1][0] = 30;
    /* twin 5: more NT windows than SR_PORT_NT_WINDOWS: refused, never unread */
    x = fx(0xA03, 100, 100, JUV, NAP, 1, SR_PORT_LV_PENS, 0);
    EQ(sr_port_check(&x, 1, 0, SR_PORT_NONE, &N, &bad), 0, "a tie at 100, outside the windows");
    ntmore = 1;
    EQ(sr_port_check(&x, 1, 0, SR_PORT_NONE, &N, &bad), SR_PORT_E_R7, "twin 5: the host has max + 1 windows: refused");
    ntmore = 0;
    EQ(SR_PORT_E_NT_WINDOW, SR_PORT_E_R7, "the alias"); EQ(SR_PORT_E_R7, -25, "R7 = -25");
    /* twin 6: no nt_windows (NULL): the tie at 71 is what it was before rule 7 */
    x = fx(0xA04, 71, 71, JUV, NAP, 1, SR_PORT_LV_PENS, 0);
    EQ(sr_port_check(&x, 1, 0, SR_PORT_NONE, &H, &bad), 0, "twin 6: NULL nt_windows: no rule 7");
    /* add / poll / missed / revalidate */
    sr_port_init(&P, JUV, 56, SR_PORT_NONE, 1);
    EQ(sr_port_add(&P, &N, &x), SR_PORT_E_R7, "add: refused"); EQ(P.n, 0, "not queued");
    EQ(sr_port_add(&P, &H, &x), 0, "queued by a host without NT windows (a table known late)");
    EQ(sr_port_poll(&P, &N, 69, 71, &f), SR_PORT_E_R7, "poll with the windows: due, refused live, never installed");
    EQ(P.pending, 0, "slot 4 untouched");
    EQ(sr_port_missed(&P, &N, 69, 71), 1, "then simulated on its date");
    EQ(P.state[0], SR_PORT_PLAYED, "played by the sim");
    EQ(sr_port_revalidate(&P, &N, &bad), 0, "a PLAYED tie in an NT window: never failed by rule 7 (live data)");
    P.state[0] = SR_PORT_QUEUED;
    EQ(sr_port_revalidate(&P, &N, &bad), SR_PORT_E_R7, "control: queued, revalidate refuses it");
    cases += 14;
}

/* 5.0 N4 (nt_port.h v2, MC GO 22/11): SR_PORT_F_NT, a match of the managed nation. Sides = NT team words (here files
   205 / 206, UEFA: the CLUB windows; the host answers an NT word with its window's NT matchday weeks, NTC). Exempt from
   rule 7, instead inside ONE window of its nation (-26); queued only by sr_port_add_nt (-27 through sr_port_add); rule 6
   off (the adapter's slot policy at install); always the career's; never saved (format / size unchanged), reinstall
   after a load; sr_port_nt_drop at a job's end */
#define ITN T(205, 1)
#define ESN T(206, 1)
/* each side by its own meaning (MC 22/11): an NT word -> its windows' NT matchday weeks (NTC), a club word -> the
   club-day units (MC (iii): w2026-09 69..72) */
static int32_t ntcd(void *c, uint16_t team, uint16_t (*out)[2], int32_t max)
{
    static const uint16_t CD[4][2] = { { 69, 72 }, { 82, 83 }, { 117, 118 }, { 138, 139 } };
    const int nt = (team & 0xFF) == 205 || (team & 0xFF) == 206;
    int32_t n = 0;
    (void)c;
    for (; n < 4 && n < max; n++) out[n][0] = nt ? NTC[n][0] : CD[n][0], out[n][1] = nt ? NTC[n][1] : CD[n][1];
    return 4;
}
static void ntfixtures(void)
{
    const sr_port_host N = { plays, sim, done, 0, 0, 0, ntw }, NW = { plays, sim, done, 0, wins, 0, ntw };
    sr_port P, Q, L;
    sr_port_fixture f, n = fx(0x80000101u, 71, 71, ITN, ESN, 1, SR_PORT_LV_ET_PENS, 0);
    static uint8_t a[4096], b[4096];
    int32_t bad = -1;
    nlg = nsim = ndone = 0; nwn = 0; ntmore = 0;
    n.flags = SR_PORT_F_NT;
    EQ(SR_PORT_F_NT, 8, "F_NT = 8"); EQ(SR_PORT_E_NT_OUTSIDE, -26, "-26"); EQ(SR_PORT_E_NT_PRODUCER, -27, "-27");
    EQ(sr_port_check(&n, 1, 0, SR_PORT_NONE, &N, &bad), 0, "F_NT at 71: rule 7 does not apply, inside w2026-09 70-73");
    n.unit1 = n.unit2 = 73;
    EQ(sr_port_check(&n, 1, 0, SR_PORT_NONE, &N, &bad), 0, "E inclusive (UNL MD4 at the max-rule week 73)");
    n.unit1 = n.unit2 = 74;
    EQ(sr_port_check(&n, 1, 0, SR_PORT_NONE, &N, &bad), SR_PORT_E_NT_OUTSIDE, "F_NT at 74: outside every window");
    n.unit1 = n.unit2 = 69;
    EQ(sr_port_check(&n, 1, 0, SR_PORT_NONE, &N, &bad), SR_PORT_E_NT_OUTSIDE, "F_NT at 69: before B");
    n.legs = 2; n.level = SR_PORT_LV_AWAY_PENS; n.unit1 = 70; n.unit2 = 73;
    EQ(sr_port_check(&n, 1, 0, SR_PORT_NONE, &N, &bad), 0, "two legs 70 / 73 in one window");
    n.unit2 = 82;
    EQ(sr_port_check(&n, 1, 0, SR_PORT_NONE, &N, &bad), SR_PORT_E_NT_OUTSIDE, "legs 70 / 82: two windows, not ONE");
    n.legs = 1; n.level = SR_PORT_LV_ET_PENS; n.unit1 = n.unit2 = 71;
    EQ(sr_port_check(&n, 1, 0, SR_PORT_NONE, &H, &bad), SR_PORT_E_NT_OUTSIDE, "NULL nt_windows: fail closed");
    ntmore = 1;
    n.home = JUV;   /* (only to reach the max + 1 host: an F_NT side that hands over too many windows) */
    EQ(sr_port_check(&n, 1, 0, SR_PORT_NONE, &N, &bad), 0, "the other side's list holds it (ESN)");
    n.away = NAP;
    EQ(sr_port_check(&n, 1, 0, SR_PORT_NONE, &N, &bad), 0, "control: NAP's list (UEFA) holds it");
    ntmore = 0; n.home = ITN; n.away = ESN;
    EQ(sr_port_check(&n, 1, 0, 56, &N, &bad), 0, "rule 6 off for F_NT: the default window [56, NONE] does not refuse");
    EQ(sr_port_check(&n, 1, 0, SR_PORT_NONE, &NW, &bad), 0, "rule 6 off: a slot-4 window host");
    n.flags = 0;
    EQ(sr_port_check(&n, 1, 0, SR_PORT_NONE, &N, &bad), SR_PORT_E_R7, "control: the same fixture without F_NT: R7");
    n.flags = SR_PORT_F_NT;
    /* (b) producer only */
    sr_port_init(&P, JUV, 56, SR_PORT_NONE, 9);
    EQ(sr_port_add(&P, &N, &n), SR_PORT_E_NT_PRODUCER, "(b) sr_port_add with F_NT: refused"); EQ(P.n, 0, "not queued");
    f = n; f.flags = 0;
    EQ(sr_port_add_nt(&P, &N, &f), SR_PORT_E_ARGS, "sr_port_add_nt without F_NT: _ARGS");
    EQ(sr_port_add_nt(&P, &N, &n), 0, "(b) sr_port_add_nt: queued");
    f = fx(0x80000102u, 74, 74, ITN, ESN, 1, SR_PORT_LV_ET_PENS, 0); f.flags = SR_PORT_F_NT;
    EQ(sr_port_add_nt(&P, &N, &f), SR_PORT_E_NT_OUTSIDE, "add_nt outside: refused"); EQ(P.n, 1, "one queued");
    f.unit1 = f.unit2 = 71;
    EQ(sr_port_add_nt(&P, &N, &f), SR_PORT_E_R5, "a second NT match of the nation the same unit: rule 5");
    f.unit1 = f.unit2 = 82;
    EQ(sr_port_add_nt(&P, &N, &f), 0, "the November one");
    sr_port_fixture c = fx(0x501, 60, 66, JUV, BOC, 2, SR_PORT_LV_AWAY_PENS, 0);
    EQ(sr_port_add(&P, &N, &c), 0, "a club tie (60 / 66)");
    /* the career's: installed at poll (career = JUV, the nation's match still the career's) */
    EQ(sr_port_advance(&P, &N, 69), 0, "advance never simulates an F_NT fixture (the career's)");
    P.state[2] = SR_PORT_PLAYED; P.r[2] = res(0x501, 1, 0, 0, 0, NG, NG, NG, NG, 0);   /* (the club tie played) */
    EQ(sr_port_poll(&P, &N, 66, 69, &f), 0, "nothing due before 70");
    EQ(sr_port_poll(&P, &N, 69, 71, &f), 1, "the F_NT at 71 installed"); EQ(f.match_id, 0x80000101u, "it");
    EQ(P.pending, 0x80000101u, "pending");
    /* (c) never saved: the bytes = the same port without the F_NT rows, pending 0 */
    Q = P; Q.n = 0; Q.pending = 0;
    for (int i = 0; i < P.n; i++) if (!(P.f[i].flags & SR_PORT_F_NT)) { Q.f[Q.n] = P.f[i]; Q.r[Q.n] = P.r[i]; Q.state[Q.n++] = P.state[i]; }
    const int32_t sa = sr_port_save(&P, a, sizeof a), sb = sr_port_save(&Q, b, sizeof b);
    EQ(sa, sr_port_save_size(&P), "(c) save_size counts no F_NT row"); EQ(sa, 20 + 33 + 16, "one club row (played)");
    if (sa != sb || memcmp(a, b, (size_t)sa)) FAIL("(c) the section with F_NT rows differs from the one without");
    EQ(sizeof(sr_port), SR_PORT_SIZE, "SR_PORT_SIZE unchanged"); EQ(SR_PORT_SIZE, 2368, "2368");
    EQ(sr_port_load(&L, a, sa, 9), 0, "(c) loads"); EQ(L.n, 1, "the club row only"); EQ(L.pending, 0, "pending 0");
    /* after a load: nt_port_queue rebuilds, the slot still holds the installed one -> reinstall */
    EQ(sr_port_reinstall(&L, 0x80000101u), SR_PORT_E_ID, "reinstall before the rebuild: none such");
    n.unit1 = n.unit2 = 71;
    L.unit = 69;
    EQ(sr_port_add_nt(&L, &N, &n), 0, "rebuilt (unit 69 < 71)");
    EQ(sr_port_reinstall(&L, 0x501), SR_PORT_E_ID, "reinstall a club row: refused (F_NT only)");
    EQ(sr_port_reinstall(&L, 0x80000101u), 0, "reinstalled"); EQ(L.pending, 0x80000101u, "pending again");
    EQ(sr_port_reinstall(&L, 0x80000101u), SR_PORT_E_PENDING, "twice: one is pending");
    EQ(sr_port_result_in(&L, &N, &(sr_port_result){ 0 }), SR_PORT_E_PENDING, "a result for another id");
    sr_port_result r = res(0x80000101u, 2, 1, 0, 0, NG, NG, NG, NG, 0);
    EQ(sr_port_result_in(&L, &N, &r), 0, "its result in"); EQ(L.pending, 0, "slot free");
    /* a saved F_NT row (a foreign / corrupt section) is refused */
    a[20 + 21] = SR_PORT_F_NT;
    EQ(sr_port_load(&L, a, sa, 9), SR_PORT_E_SAVE, "(c) a section with an F_NT row: refused"); EQ(L.n, 0, "no port");
    /* the window known late (a table change): poll refuses the F_NT, missed simulates it */
    sr_port_init(&P, JUV, 56, SR_PORT_NONE, 9);
    EQ(sr_port_add_nt(&P, &N, &n), 0, "queued with the table");
    EQ(sr_port_poll(&P, &H, 69, 71, &f), SR_PORT_E_NT_OUTSIDE, "poll without the windows: refused live");
    EQ(sr_port_missed(&P, &H, 69, 71), 1, "simulated on its date"); EQ(P.state[0], SR_PORT_PLAYED, "played");
    /* the job ends: every queued F_NT simulated */
    sr_port_init(&P, JUV, 56, SR_PORT_NONE, 9);
    EQ(sr_port_add_nt(&P, &N, &n), 0, "NT 71");
    f = n; f.match_id = 0x80000103u; f.unit1 = f.unit2 = 83;
    EQ(sr_port_add_nt(&P, &N, &f), 0, "NT 83");
    EQ(sr_port_add(&P, &N, &c), 0, "the club tie");
    EQ(sr_port_nt_drop(&P, &N), 2, "nt_drop: the two NT matches simulated");
    EQ(P.state[2], SR_PORT_QUEUED, "the club tie untouched");
    EQ(sr_port_nt_drop(&P, &N), 0, "twice: none left");
    /* LV_DRAW = LV_NONE (MC 22/11; since FP v1 05eea45 any one-leg fixture): an NT LEAGUE match, one leg, a draw stands (winner 2) */
    f = fx(0x80000104u, 71, 71, ITN, ESN, 1, SR_PORT_LV_DRAW, 0); f.flags = SR_PORT_F_NT;
    EQ(SR_PORT_LV_DRAW, 0, "LV_DRAW = 0 (gplay LV_BETTER)");
    EQ(sr_port_check(&f, 1, 0, SR_PORT_NONE, &N, &bad), 0, "LV_DRAW, one leg, F_NT: valid");
    f.flags = 0;
    EQ(sr_port_check(&f, 1, 0, SR_PORT_NONE, &H, &bad), 0, "LV_NONE without F_NT: valid (FP v1)");
    f.flags = SR_PORT_F_FRIENDLY;
    EQ(sr_port_check(&f, 1, 0, SR_PORT_NONE, &H, &bad), 0, "LV_NONE on a friendly: valid (FP v1)");
    f.flags = SR_PORT_F_NT; f.legs = 2; f.unit2 = 73;
    EQ(sr_port_check(&f, 1, 0, SR_PORT_NONE, &N, &bad), SR_PORT_E_LEVEL, "LV_DRAW over two legs: E_LEVEL");
    f.legs = 1; f.unit2 = 71;
    r = res(0x80000104u, 1, 1, 0, 0, NG, NG, NG, NG, 2);
    EQ(sr_port_winner(&f, &r), 2, "1-1: no winner (2)");
    r = res(0x80000104u, 2, 1, 0, 0, NG, NG, NG, NG, 0);
    EQ(sr_port_winner(&f, &r), 0, "2-1: home");
    r = res(0x80000104u, 1, 1, 0, 0, 1, 0, NG, NG, 0);
    EQ(sr_port_winner(&f, &r), -1, "level with extra time: refused");
    r = res(0x80000104u, 1, 1, 0, 0, 0, 0, 4, 3, 0);
    EQ(sr_port_winner(&f, &r), -1, "level with penalties: refused");
    sr_port_init(&P, JUV, 56, SR_PORT_NONE, 9);
    EQ(sr_port_add_nt(&P, &N, &f), 0, "queued");
    EQ(sr_port_poll(&P, &N, 69, 71, &c), 1, "installed");
    r = res(0x80000104u, 0, 0, 0, 0, NG, NG, NG, NG, 2);
    EQ(sr_port_result_in(&P, &N, &r), 0, "0-0 in, winner 2"); EQ(P.state[0], SR_PORT_PLAYED, "played");
    /* the E5 overlap (MC 22/11): unit 73 holds UNL MD4 (NT weeks 70..73) AND a club fixture (Coppa D Wed 7 Oct: the
       club-day units 69..72 leave it out). The engine accepts both; the slot is the adapter's (slot 4 held -> slot 3
       / R6 system refusal) until E5 rules */
    {
        const sr_port_host C = { plays, sim, done, 0, 0, 0, ntcd };   /* (club words: the club-day units, 73 outside) */
        sr_port_init(&P, JUV, 56, SR_PORT_NONE, 9);
        f = fx(0x80000105u, 73, 73, ITN, ESN, 1, SR_PORT_LV_DRAW, 0); f.flags = SR_PORT_F_NT;
        EQ(sr_port_add_nt(&P, &C, &f), 0, "E5 overlap: UNL MD4 at 73 queued (inside 70..73)");
        sr_port_fixture cd = fx(0x601, 73, 73, JUV, PRO, 1, SR_PORT_LV_PENS, 0);
        EQ(sr_port_add(&P, &C, &cd), 0, "E5 overlap: Coppa D at 73 queued as well (its club day Wed 7 Oct is after the window)");
        EQ(P.n, 2, "both in the queue: E5 decides, the adapter refuses the NT one R6 while slot 4 is held");
        cd.match_id = 0x602; cd.unit1 = cd.unit2 = 72;
        EQ(sr_port_add(&P, &C, &cd), SR_PORT_E_R7, "control: the club at 72 (Sat 3 Oct, in the window): R7");
    }
    cases += 65;
}


/* rule 5 and PLAYED fixtures (MC 23/11, the NT consecutive units): two club ties of the career club at consecutive
   units (every unit an advance: the second installed at the first's unit). Queued / installed, the first still holds
   slot 4: refused R5. Played (its result in at its match, before that advance's poll), it blocks nothing: the second
   is added, revalidated after a load and installed at the first's unit. sr_port_check (no state) compares all */
static void r5_played(void)
{
    sr_port P;
    static sr_port L;
    static uint8_t buf[4096];
    sr_port_fixture f, two[2];
    int32_t bad = -1;
    const sr_port_fixture a = fx(0x401, 10, 10, JUV, NAP, 1, SR_PORT_LV_ET_PENS, 0),
                          b = fx(0x402, 11, 11, JUV, BOC, 1, SR_PORT_LV_ET_PENS, 0);
    nlg = nsim = ndone = 0;
    two[0] = a; two[1] = b;
    EQ(sr_port_check(two, 2, 0, S4, &H, &bad), SR_PORT_E_R5, "no state: consecutive units refused (unchanged)");
    sr_port_init(&P, JUV, 0, S4, 1);
    EQ(sr_port_add(&P, &H, &a), 0, "the tie at 10");
    EQ(sr_port_add(&P, &H, &b), SR_PORT_E_R5, "control: the tie at 11 while the first is queued");
    EQ(sr_port_poll(&P, &H, 9, 10, &f), 1, "unit 9: the tie at 10 installed"); EQ(f.match_id, 0x401, "the first");
    EQ(sr_port_add(&P, &H, &b), SR_PORT_E_R5, "control: the tie at 11 while the first is installed");
    sr_port_result r = res(0x401, 2, 1, 0, 0, NG, NG, NG, NG, 0);
    EQ(sr_port_result_in(&P, &H, &r), 0, "the first's result in (played at 10)");
    EQ(P.state[0], SR_PORT_PLAYED, "played");
    EQ(sr_port_add(&P, &H, &b), 0, "played: the tie at 11 added");
    EQ(sr_port_check_queue(P.f, P.n, P.n, P.state, P.unit, P.s4first, &H, &bad), 0, "check_queue with the state: clean");
    const int32_t n = sr_port_save(&P, buf, sizeof buf);
    EQ(sr_port_load(&L, buf, n, 1), 0, "saved + loaded");
    EQ(sr_port_revalidate(&L, &H, &bad), 0, "revalidate after the load: clean");
    EQ(sr_port_poll(&P, &H, 10, 11, &f), 1, "unit 10 (the first's): the tie at 11 installed"); EQ(f.match_id, 0x402, "the second");
    r = res(0x402, 0, 1, 0, 0, NG, NG, NG, NG, 1);
    EQ(sr_port_result_in(&P, &H, &r), 0, "the second's result in");
    EQ(ndone, 2, "both to the producer"); EQ(nsim, 0, "neither simulated");
    nlg = nsim = ndone = 0;
    cases++;
}

/* 5.0 N4 HELD (MC 23/11: a refusal never plays a match before its date): the pending F_NT the host refused at install
   -> sr_port_hold: no poll / missed / advance takes it again; sr_port_held_due simulates it only once its last leg is
   due (a two-leg fixture's first leg is the host's); one HELD at most; never saved */
static void held(void)
{
    const sr_port_host N = { plays, sim, done, 0, 0, 0, ntw };
    sr_port P;
    static uint8_t a[4096];
    sr_port_fixture f, n = fx(0x80000201u, 71, 71, ITN, ESN, 1, SR_PORT_LV_ET_PENS, 0),
                    m = fx(0x80000202u, 83, 83, ITN, ESN, 1, SR_PORT_LV_ET_PENS, 0);
    n.flags = m.flags = SR_PORT_F_NT;
    nlg = nsim = ndone = 0;
    EQ(SR_PORT_HELD, 3, "HELD = 3");
    sr_port_init(&P, JUV, 56, SR_PORT_NONE, 9);
    EQ(sr_port_hold(&P), SR_PORT_E_PENDING, "hold with nothing pending");
    EQ(sr_port_add_nt(&P, &N, &n), 0, "NT 71"); EQ(sr_port_add_nt(&P, &N, &m), 0, "NT 83");
    sr_port_fixture c = fx(0x601, 60, 60, JUV, BOC, 1, SR_PORT_LV_ET_PENS, 0);
    EQ(sr_port_add(&P, &N, &c), 0, "a club tie at 60");
    P.state[2] = SR_PORT_INSTALLED; P.pending = 0x601;
    EQ(sr_port_hold(&P), SR_PORT_E_PENDING, "a club fixture pending: never held"); EQ(P.state[2], SR_PORT_INSTALLED, "untouched");
    P.state[2] = SR_PORT_PLAYED; P.r[2] = res(0x601, 1, 0, 0, 0, NG, NG, NG, NG, 0); P.pending = 0;
    EQ(sr_port_poll(&P, &N, 69, 71, &f), 1, "the F_NT at 71 installed (pending)");
    EQ(sr_port_hold(&P), 0, "refused by the host: held"); EQ(P.state[0], SR_PORT_HELD, "HELD"); EQ(P.pending, 0, "pending cleared");
    EQ(sr_port_poll(&P, &N, 69, 71, &f), 0, "the same advance's next poll: nothing (no re-poll loop)");
    EQ(sr_port_missed(&P, &N, 69, 71), 0, "missed never takes it");
    EQ(sr_port_advance(&P, &N, 69), 0, "advance never takes it");
    EQ(sr_port_held_due(&P, &N, 70), 0, "before its date: no result"); EQ(nsim, 0, "not simulated");
    EQ(sr_port_poll(&P, &N, 70, 71, &f), 0, "the next advance's poll: nothing");
    EQ(sr_port_missed(&P, &N, 71, 73), 0, "missed past its date: still not (HELD is held_due's)");
    EQ(sr_port_save_size(&P), 20 + 33 + 16, "never saved (the club row only)");
    EQ(sr_port_save(&P, a, sizeof a), 20 + 33 + 16, "the section");
    EQ(sr_port_held_due(&P, &N, 71), 1, "on its date: simulated"); EQ(P.state[0], SR_PORT_PLAYED, "PLAYED");
    EQ(nsim, 1, "simulated once"); EQ(ndone, 1, "done once");
    EQ(sr_port_held_due(&P, &N, 72), 0, "twice: none held");
    /* one HELD at most: a second refusal while one is held is refused, nothing changed */
    sr_port_init(&P, JUV, 56, SR_PORT_NONE, 9);
    EQ(sr_port_add_nt(&P, &N, &n), 0, "NT 71"); EQ(sr_port_add_nt(&P, &N, &m), 0, "NT 83");
    EQ(sr_port_poll(&P, &N, 69, 71, &f), 1, "71 installed"); EQ(sr_port_hold(&P), 0, "71 held");
    EQ(sr_port_poll(&P, &N, 81, 83, &f), 1, "83 installed (HELD blocks no poll)");
    EQ(sr_port_hold(&P), SR_PORT_E_FULL, "a second HELD: refused"); EQ(P.state[1], SR_PORT_INSTALLED, "83 still installed");
    EQ(P.pending, 0x80000202u, "83 still pending");
    /* two legs: held_due takes the fixture at its last leg (unit2) only */
    sr_port_init(&P, JUV, 56, SR_PORT_NONE, 9);
    f = fx(0x80000203u, 70, 73, ITN, ESN, 2, SR_PORT_LV_ET_PENS, 0); f.flags = SR_PORT_F_NT;
    EQ(sr_port_add_nt(&P, &N, &f), 0, "two legs 70 / 73");
    EQ(sr_port_poll(&P, &N, 69, 70, &f), 1, "installed"); EQ(sr_port_hold(&P), 0, "held");
    nsim = 0;
    EQ(sr_port_held_due(&P, &N, 70), 0, "leg 1's date: not the port's"); EQ(nsim, 0, "nothing simulated");
    EQ(sr_port_held_due(&P, &N, 73), 1, "leg 2's date: simulated"); EQ(P.state[0], SR_PORT_PLAYED, "PLAYED");
    nlg = nsim = ndone = 0;
    cases++;
}

/* 5.0 N4 F_LEG2 (MC 24/11, the between-legs reload): a two-leg F_NT whose first leg is PLAYED, re-queued after a load
   with unit1 = unit2 = the second leg's unit - rule 3 accepts it only with F_NT + two legs; poll / hold / held_due as any */
static void leg2(void)
{
    const sr_port_host N = { plays, sim, done, 0, 0, 0, ntw };
    sr_port P;
    int32_t bad = -1;
    sr_port_fixture f = fx(0x80000301u, 73, 73, ITN, ESN, 2, SR_PORT_LV_ET_PENS, 0), g;
    nlg = nsim = ndone = 0;
    EQ(SR_PORT_F_LEG2, 16, "F_LEG2 = 16");
    f.flags = SR_PORT_F_NT;
    EQ(sr_port_check(&f, 1, 0, SR_PORT_NONE, &N, &bad), SR_PORT_E_R3, "two legs at one unit without F_LEG2: R3");
    f.flags = SR_PORT_F_NT | SR_PORT_F_LEG2;
    EQ(sr_port_check(&f, 1, 0, SR_PORT_NONE, &N, &bad), 0, "F_NT + F_LEG2: two legs, unit1 = unit2 = leg 2's");
    f.unit1 = 74;
    EQ(sr_port_check(&f, 1, 0, SR_PORT_NONE, &N, &bad), SR_PORT_E_R3, "F_LEG2: unit2 < unit1 still R3");
    f.unit1 = 73; f.flags = SR_PORT_F_LEG2;
    EQ(sr_port_check(&f, 1, 0, SR_PORT_NONE, &N, &bad), SR_PORT_E_R3, "F_LEG2 without F_NT: R3");
    f.flags = SR_PORT_F_NT | SR_PORT_F_LEG2; f.legs = 1;
    EQ(sr_port_check(&f, 1, 0, SR_PORT_NONE, &N, &bad), SR_PORT_E_R3, "F_LEG2 on one leg: R3");
    f.legs = 2;
    sr_port_init(&P, JUV, 70, SR_PORT_NONE, 9);
    EQ(sr_port_add_nt(&P, &N, &f), 0, "re-queued at 70 (leg 1 played at 70)");
    EQ(sr_port_poll(&P, &N, 70, 72, &g), 0, "nothing due at 70 / 72");
    EQ(sr_port_poll(&P, &N, 72, 73, &g), 1, "due at 73: installed"); EQ(g.match_id, 0x80000301u, "it");
    EQ(sr_port_hold(&P), 0, "the host refuses (a fresh install of a half-played tie): held");
    EQ(sr_port_held_due(&P, &N, 72), 0, "before 73: nothing"); EQ(nsim, 0, "not simulated");
    EQ(sr_port_held_due(&P, &N, 73), 1, "at 73: simulated"); EQ(P.state[0], SR_PORT_PLAYED, "PLAYED");
    nlg = nsim = ndone = 0;
    cases++;
}

int main(void)
{
    SUP = fx(0x101, 2, 2, INT, NAP, 1, SR_PORT_LV_PENS, 1);
    REC = fx(0x201, 6, 9, JUV, BOC, 2, SR_PORT_LV_AWAY_PENS, 0);
    CPD = fx(0x301, 8, 8, JUV, PRO, 1, SR_PORT_LV_ET_PENS, 0);
    /* the team word: the registry's file | ordinal << 8, once */
    EQ(JUV, 102 | 3 << 8, "SR_PORT_TEAM(102, 3)"); EQ(PRO & 0xFF, 144, "the file byte"); EQ(PRO >> 8, 50, "the ordinal");
    EQ(sizeof(sr_port_fixture), 32, "SwcFixture 32 B"); EQ(sizeof(sr_port_result), 16, "SwcPortResult 16 B");
    cases++;
    q_b(); rules(); winners(); run(); club_change(); gaps(); chain(); draws(); windows(); revalidate_played(); ntwindows(); ntfixtures(); r5_played(); held(); leg2();
    printf("%s: the fixture port (sr_port.c), %d case(s): Q-b (Supercoppa one leg neutral + two-leg Recopa, Coppa D "
           "inside its span refused R5), every rule, winners, poll / result / MISSED, club change between legs, calendar gaps, rule 5 chain (a played tie: its span only), LV_NONE draws + FP v0 read, rule 6 windows, rule 7 NT windows, R5 vs played (consecutive units), HELD (a refused F_NT at its date), F_LEG2 (the between-legs reload), "
           "FP save x3; %d failure(s)\n", fails ? "FAIL" : "PASS", cases, fails);
    return fails != 0;
}
