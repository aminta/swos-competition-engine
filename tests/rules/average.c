/* S4 average_table (sr_average_sums / _last / _rank / _next): hand cases, then random tables and histories
 * against a model written from the definitions alone (swosrules.h), 64-bit compares. The Mod's own promedio
 * (seasons 3, current_only) is checked through sr_knockouts by tests/rules/check.sh (Argentina's pack). */
#include <stdio.h>
#include <stdlib.h>
#include "swosrules.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL " __VA_ARGS__); printf("\n"); } } while (0)

static unsigned rs;
static unsigned rnd(unsigned n) { rs = rs * 1103515245u + 12345u; return (rs >> 8) % n; }

/* the model */
static void m_sums(int seasons, int nc, const sr_avg_club *h, int nh, const sr_row *a, int n, int mnow,
                   unsigned long long *P, unsigned long long *M)
{
    for (int i = 0; i < n; i++) {
        const sr_avg_club *c = 0;
        for (int j = 0; j < nh && !c; j++) if (h[j].glob == a[i].glob) c = &h[j];
        P[i] = a[i].pts; M[i] = (unsigned)mnow;
        for (int back = 1; back < seasons; back++) {        /* the season `back` years ago */
            int k = SR_AVG_HIST - back;
            int had = c && c->m[k] > 0;
            if (had) { P[i] += c->p[k]; M[i] += c->m[k]; }
            else if (nc == SR_NEWCOMER_FILL_WITH) { P[i] += a[i].pts; M[i] += (unsigned)mnow; }
            else if (c) P[i] += c->p[k];                    /* (0 matches: its points, as the Mod) */
        }
    }
}
static int m_cmp(const unsigned long long *P, const unsigned long long *M, int i, int j)   /* <0: i worse */
{
    unsigned long long x = P[i] * M[j], y = P[j] * M[i];
    return x < y ? -1 : x > y;
}

static void one(int seasons, int nc, const sr_avg_club *h, int nh, const sr_row *a, int n, int mnow, const char *what)
{
    uint32_t P[SR_CLUBS], M[SR_CLUBS];
    unsigned long long mP[SR_CLUBS], mM[SR_CLUBS];
    uint8_t ord[SR_CLUBS];
    CHECK(sr_average_sums(seasons, nc, h, nh, a, n, mnow, P, M) == n, "%s: sums refused", what);
    m_sums(seasons, nc, h, nh, a, n, mnow, mP, mM);
    for (int i = 0; i < n; i++) CHECK(P[i] == mP[i] && M[i] == mM[i], "%s: club %d %u/%u, model %llu/%llu", what, i,
                                      (unsigned)P[i], (unsigned)M[i], mP[i], mM[i]);
    CHECK(sr_average_rank(n, P, M, ord) == n, "%s: rank refused", what);
    for (int k = 1; k < n; k++) {
        int c = m_cmp(mP, mM, ord[k - 1], ord[k]);
        CHECK(c > 0 || (c == 0 && ord[k - 1] < ord[k]), "%s: rank %d/%d out of order", what, k - 1, k);
    }
    int lv, w = sr_average_last(n, P, M, &lv);
    CHECK(w == ord[n - 1], "%s: last %d, the table's last %d", what, w, ord[n - 1]);
    int mlv = -1;                                   /* the Mod's next worst: the first in a's order of the rest's worst */
    for (int i = 0; i < n; i++) if (i != w && (mlv < 0 || m_cmp(mP, mM, i, mlv) < 0)) mlv = i;
    if (mlv >= 0 && m_cmp(mP, mM, mlv, w) != 0) mlv = -1;
    CHECK(lv == mlv, "%s: level %d, model %d", what, lv, mlv);
    sr_avg_club out[SR_CLUBS];
    int s1 = (int)rnd(n + 1) - 1, s2 = (int)rnd(n + 1) - 1, room = 1 + (int)rnd(SR_CLUBS);
    int nn = sr_average_next(seasons, h, nh, a, n, mnow, s1, s2, out, room), e = 0;
    for (int i = 0; i < n && e < room; i++) {
        if (i == s1 || i == s2) continue;
        const sr_avg_club *c = 0, *o = &out[e++];
        for (int j = 0; j < nh && !c; j++) if (h[j].glob == a[i].glob) c = &h[j];
        CHECK(o->glob == a[i].glob, "%s: next %d glob", what, e - 1);
        CHECK(o->p[SR_AVG_HIST - 1] == a[i].pts && o->m[SR_AVG_HIST - 1] == mnow, "%s: next %d this season", what, e - 1);
        for (int back = 1; back < SR_AVG_HIST; back++) {   /* o's `back` years before next season's last */
            int k = SR_AVG_HIST - 1 - back, want_p = 0, want_m = 0;
            if (back < seasons - 1 && c) { want_p = c->p[k + 1]; want_m = c->m[k + 1]; }
            CHECK(o->p[k] == want_p && o->m[k] == want_m, "%s: next %d season -%d", what, e - 1, back);
        }
    }
    CHECK(nn == e, "%s: next wrote %d, model %d", what, nn, e);
}

int main(int argc, char **argv)
{
    unsigned N = argc > 1 ? (unsigned)atoi(argv[1]) : 200000;
    sr_row a[SR_CLUBS];
    sr_avg_club h[48];
    uint32_t P[SR_CLUBS], M[SR_CLUBS];
    int lv;

    /* hand: 4/3 against 1.333.. -- 40 in 30 and 36 in 27 are level, exactly */
    for (int i = 0; i < 3; i++) { a[i].glob = (uint16_t)(10 + i); a[i].pts = 0; }
    a[0].pts = 50; a[1].pts = 40; a[2].pts = 36;
    sr_average_sums(2, SR_NEWCOMER_CURRENT_ONLY, 0, 0, a, 2, 30, P, M);
    h[0].glob = 12; for (int k = 0; k < SR_AVG_HIST; k++) { h[0].p[k] = 0; h[0].m[k] = 0; }
    h[0].p[SR_AVG_HIST - 1] = 0; h[0].m[SR_AVG_HIST - 1] = 0;
    {   /* club 12: 36 points in 27 matches this season (mnow differs per call: two calls) */
        uint32_t p2[3], m2[3];
        sr_average_sums(2, SR_NEWCOMER_CURRENT_ONLY, h, 1, a + 2, 1, 27, p2, m2);
        P[2] = p2[0]; M[2] = m2[0];
        CHECK(P[1] == 40 && M[1] == 30 && P[2] == 36 && M[2] == 27, "hand: 40/30, 36/27");
        int w = sr_average_last(3, P, M, &lv);
        CHECK(w == 2 && lv == 1, "hand: 4/3 = 36/27 level: last %d (the later), level %d", w, lv);
    }
    /* hand: fill_with -- a promoted club (no history) with 30 in 30 counts 90 in 90 over 3 seasons; current_only
       30 in 30; a club with one season of history and a 0/0 season: current_only 2 seasons, fill_with 3 */
    a[0].glob = 1; a[0].pts = 30; a[1].glob = 2; a[1].pts = 45;
    h[0].glob = 2; for (int k = 0; k < SR_AVG_HIST; k++) { h[0].p[k] = 0; h[0].m[k] = 0; }
    h[0].p[SR_AVG_HIST - 1] = 50; h[0].m[SR_AVG_HIST - 1] = 30;
    sr_average_sums(3, SR_NEWCOMER_FILL_WITH, h, 1, a, 2, 30, P, M);
    CHECK(P[0] == 90 && M[0] == 90 && P[1] == 140 && M[1] == 90, "hand fill_with: %u/%u %u/%u",
          (unsigned)P[0], (unsigned)M[0], (unsigned)P[1], (unsigned)M[1]);
    sr_average_sums(3, SR_NEWCOMER_CURRENT_ONLY, h, 1, a, 2, 30, P, M);
    CHECK(P[0] == 30 && M[0] == 30 && P[1] == 95 && M[1] == 60, "hand current_only: %u/%u %u/%u",
          (unsigned)P[0], (unsigned)M[0], (unsigned)P[1], (unsigned)M[1]);
    /* refused */
    CHECK(sr_average_sums(1, 0, h, 1, a, 2, 30, P, M) < 0 && sr_average_sums(SR_AVG_HIST + 2, 0, h, 1, a, 2, 30, P, M) < 0
          && sr_average_sums(3, 2, h, 1, a, 2, 30, P, M) < 0 && sr_average_sums(3, 0, h, 1, a, 0, 30, P, M) < 0
          && sr_average_sums(3, 0, h, 1, a, 2, 0, P, M) < 0 && sr_average_sums(3, 0, 0, 1, a, 2, 30, P, M) < 0
          && sr_average_rank(0, P, M, (uint8_t *)h) < 0 && sr_average_last(0, P, M, &lv) < 0,
          "refusals");

    /* random: small points so ties are many; now and then the 16-bit / 8-bit extremes */
    for (unsigned it = 0; it < N; it++) {
        rs = it * 2654435761u + 1u;
        int n = 1 + (int)rnd(SR_CLUBS), seasons = 2 + (int)rnd(SR_AVG_HIST), nc = (int)rnd(2);
        int mnow = rnd(10) == 0 ? 255 : 1 + (int)rnd(40), nh = (int)rnd(49), big = rnd(8) == 0;
        for (int i = 0; i < n; i++) {
            a[i].glob = (uint16_t)rnd(60); a[i].team = (uint16_t)i;
            a[i].pts = (uint16_t)(big ? 65535 - rnd(4) : rnd(3) * (unsigned)mnow);
        }
        for (int j = 0; j < nh; j++) {
            h[j].glob = (uint16_t)rnd(60);
            for (int k = 0; k < SR_AVG_HIST; k++) {
                int z = rnd(4) == 0;
                h[j].m[k] = (uint8_t)(z ? 0 : big ? 255 : 1 + rnd(40));
                h[j].p[k] = (uint16_t)(big ? 65535 - rnd(4) : z && rnd(2) ? rnd(5) : rnd(3) * h[j].m[k]);
            }
        }
        char what[48];
        snprintf(what, sizeof what, "case %u", it);
        one(seasons, nc, h, nh, a, n, mnow, what);
        if (fails > 20) break;
    }
    printf("%s average_table: %u random cases, %d failure(s)\n", fails ? "FAIL" : "PASS", N, fails);
    return fails != 0;
}
