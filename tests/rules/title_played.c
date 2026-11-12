/* A played title play-off keeps its own result (4.2, the Mod's gplay.c gp_played_c / gp_season; RC3
 * world_title_mlt): Malta's decider (split_seed) is built at the league end and re-run at the season end, and the two
 * moments can seed it differently (a Finalissima then, the Final Four now). The champion and runner-up must be the
 * played contest's final winner and loser, not the re-run's.
 *   title_played SPEC SHAPE [SEASONS]    (specs/mlt.spec 6: shapes.txt; built with knockouts_mod_gp.c -DKO_PLF)
 * Each season: random tables, every kept stage table (tables.h); the Final Four seasons (the Opening's 1st / 2nd and
 * the final table's 1st / 2nd four clubs); a played Finalissima between two clubs of the division that are NOT the
 * re-run's champion (its tie winners A, B, A; the final A over B) -> gp_season's title = A / B. Control: the Mod's
 * gplay.c before 4.2 (no pl_fw, build without -DKO_PLF) gives the re-run's champion. Each season's title is printed
 * (title_played_ours.c prints the library's, its host's played_title giving the same final: check.sh compares). */
#include <stdio.h>
#include <stdlib.h>
#include "tables.h"
void mod_gp(const unsigned short (*rows)[32][6], const int *n, int nd, const unsigned char *sp, FILE *out);
void mod_mgr(unsigned short team);
void mod_stages(const unsigned short (*r)[32][6], const int *n, int nk, const unsigned short (*keep)[6], int fresh);
int mod_title_pi(void);
void mod_played(int pi1, const unsigned short *w, int nw, unsigned short fw, unsigned short fl);
int mod_title(unsigned short glob[2]);
int main(int argc, char **argv)
{
    unsigned N = argc > 3 ? (unsigned)atoi(argv[3]) : 2000, four = 0, ok = 0, rerun = 0;
    struct trow t[16][32]; int n[16];
    unsigned short rows[16][32][6];
    FILE *dn = fopen("/dev/null", "w");
    load_spec(argv[1]);
    set_shape(argv[2]);
    for (unsigned it = 0; it < N; it++) {
        make_tables(it, t, n);
        for (int d = 0; d < ND; d++) for (int k = 0; k < n[d]; k++) {
            rows[d][k][0] = t[d][k].team; rows[d][k][1] = t[d][k].glob; rows[d][k][2] = t[d][k].won;
            rows[d][k][3] = t[d][k].gf; rows[d][k][4] = t[d][k].ga; rows[d][k][5] = t[d][k].pts;
        }
        struct stages st;
        unsigned short sr[4][32][6], kr[32][6];
        make_stages(it, t, n, &st);
        if (st.nkeep < 2 || n[0] < 4) continue;
        unsigned short o1 = st.keep[0].glob, o2 = st.keep[1].glob, c1 = t[0][0].glob, c2 = t[0][1].glob;
        if (o1 == o2 || o1 == c1 || o1 == c2 || o2 == c1 || o2 == c2 || c1 == c2) continue;   /* (the Final Four only) */
        for (int k = 0; k < 4; k++) for (int i = 0; i < st.n[k]; i++) {
            const struct trow *x = &st.r[k][i];
            sr[k][i][0] = x->team; sr[k][i][1] = x->glob; sr[k][i][2] = x->won;
            sr[k][i][3] = x->gf; sr[k][i][4] = x->ga; sr[k][i][5] = x->pts;
        }
        for (int i = 0; i < st.nkeep; i++) { kr[i][0] = st.keep[i].team; kr[i][1] = st.keep[i].glob; kr[i][5] = st.keep[i].pts; }
        unsigned short base[2], got[2];
        mod_stages((const unsigned short (*)[32][6])sr, st.n, st.nkeep, (const unsigned short (*)[6])kr, st.fresh);
        mod_mgr(0); mod_played(0, 0, 0, 0, 0);
        mod_gp((const unsigned short (*)[32][6])rows, n, ND, spec, dn);
        const int pi = mod_title_pi();     /* (after a run: GP_IN.spec set) */
        if (pi < 0) { printf("FAIL: no title play-off in %s\n", argv[1]); return 1; }
        if (!mod_title(base)) continue;         /* (no decider this season: the stage tables' draw) */
        int a = -1, b = -1;                     /* (two clubs of the division, neither the re-run's champion) */
        for (int k = 2; k < n[0] && b < 0; k++)
            if (t[0][k].glob != base[0]) { if (a < 0) a = k; else b = k; }
        const unsigned short w[3] = { t[0][a].team, t[0][b].team, t[0][a].team };
        four++;
        mod_stages((const unsigned short (*)[32][6])sr, st.n, st.nkeep, (const unsigned short (*)[6])kr, st.fresh);
        mod_mgr(t[0][a].team); mod_played(pi + 1, w, 3, t[0][a].team, t[0][b].team);
        mod_gp((const unsigned short (*)[32][6])rows, n, ND, spec, dn);
        mod_mgr(0); mod_played(0, 0, 0, 0, 0);
        if (!mod_title(got)) continue;
        printf("%u %u/%u\n", it, got[0], got[1]);
        if (got[0] == t[0][a].glob && got[1] == t[0][b].glob) ok++;
        else if (got[0] == base[0]) rerun++;
    }
    printf("%u seasons\n", four);
    fprintf(stderr, "%s: %u Final Four seasons, the played Finalissima's A / B kept in %u, the re-run's champion in %u\n",
            four && ok == four ? "PASS" : "FAIL", four, ok, rerun);
    return !(four && ok == four);
}
