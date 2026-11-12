/* The library's half of title_played.c: the same seasons, the same played Finalissima given through the host's
 * played_title (a title play-off played: its final's winner, loser -- a group contest or, 4.2, a knockout contest) and
 * played_tie; each season's title printed as the Mod's half prints it.  title_played_ours SPEC SHAPE [SEASONS] */
#include <stdio.h>
#include <stdlib.h>
#include "tables.h"
#include "swosrules.h"
static const uint8_t PROM[16] = { 0, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1 };
static const uint8_t REL[16] = { 3, 3, 1, 1, 1, 2, 2, 2, 2, 2, 2, 2, 2, 2 };
static sr_state st;
static sr_stage_bank bank;
static sr_promedio prom;
static sr_winners wn;
static struct { int32_t pi; uint16_t w[3], fw, fl; } pl = { -1, { 0 }, 0, 0 };
static int32_t played_tie(void *ctx, int32_t pidx, uint16_t a, uint16_t b, uint16_t *winner)
{
    (void)ctx;
    if (pidx != pl.pi) return 0;
    for (int t = 0; t < 3; t++)                 /* (the Finalissima's ties: A v B, its winner) */
        if ((a == pl.fw && b == pl.fl) || (a == pl.fl && b == pl.fw)) { *winner = pl.w[t]; return 1; }
    return 0;
}
static int32_t played_title(void *ctx, int32_t pidx, uint16_t *champion, uint16_t *runner_up)
{
    (void)ctx;
    if (pidx != pl.pi) return 0;
    *champion = pl.fw; *runner_up = pl.fl;
    return 1;
}
static void copy_row(sr_row *y, const struct trow *x)
{
    y->team = x->team; y->glob = x->glob; y->won = x->won; y->gf = x->gf; y->ga = x->ga; y->pts = x->pts;
}
static int title(uint16_t glob[2])
{
    for (int i = 0; i < st.gp.nres; i++)
        if (st.gp.res[i].kind == 5) { glob[0] = st.gp.res[i].glob[0]; glob[1] = st.gp.res[i].glob[1]; return 1; }
    return 0;
}
int main(int argc, char **argv)
{
    unsigned N = argc > 3 ? (unsigned)atoi(argv[3]) : 2000, four = 0;
    struct trow t[16][32]; int n[16];
    sr_league lg = { 14, PROM, REL, 1, 1, 2, 3, spec, 0, 0 };
    const sr_host host = { 0, played_tie, played_title, 0, 0 };
    load_spec(argv[1]);
    lg.spec_len = spec_size;
    set_shape(argv[2]); lg.divisions = (uint8_t)ND; lg.italy = 0;
    int32_t tpi = -1;
    const uint8_t *s;
    for (int pi = 0; (s = sr_spec_at(&lg, pi)) != 0 && tpi < 0; pi++) if ((s[0] & 0x3F) == 5) tpi = pi;
    if (tpi < 0) { printf("FAIL: no title play-off in %s\n", argv[1]); return 1; }
    sr_reset(&st);
    for (unsigned it = 0; it < N; it++) {
        make_tables(it, t, n);
        struct stages ss;
        make_stages(it, t, n, &ss);
        if (ss.nkeep < 2 || n[0] < 4) continue;
        uint16_t o1 = ss.keep[0].glob, o2 = ss.keep[1].glob, c1 = t[0][0].glob, c2 = t[0][1].glob;
        if (o1 == o2 || o1 == c1 || o1 == c2 || o2 == c1 || o2 == c2 || c1 == c2) continue;
        uint16_t base[2], got[2];
        for (int pass = 0; pass < 2; pass++) {
            sr_season se = { 0 };
            st.t.nd = (uint8_t)ND;
            for (int d = 0; d < ND; d++) {
                st.t.n[d] = (uint8_t)n[d];
                for (int k = 0; k < n[d]; k++) copy_row(&st.t.t[d][k], &t[d][k]);
            }
            bank.used = 1; bank.fresh = (uint8_t)ss.fresh;
            for (int k = 0; k < 4; k++) {
                bank.n[k] = (uint8_t)ss.n[k];
                for (int i = 0; i < ss.n[k]; i++) copy_row(&bank.r[k][i], &ss.r[k][i]);
            }
            bank.kept_div = 0; bank.n_kept = (uint8_t)ss.nkeep;
            for (int i = 0; i < ss.nkeep; i++) {
                bank.kept[i].team = ss.keep[i].team; bank.kept[i].glob = ss.keep[i].glob;
                bank.kept[i].won = bank.kept[i].gf = bank.kept[i].ga = 0; bank.kept[i].pts = ss.keep[i].pts;
            }
            se.bank = &bank; se.promedio = &prom; se.winners = &wn;
            se.host = pass ? &host : 0;
            se.mgr = pass ? pl.fw : 0;
            st.nmv = st.dp_moves = 0;
            wn.n = 0; wn.fresh = 0;
            sr_knockouts(&st, &lg, &se);
            if (!pass) {
                if (!title(base)) break;
                int a = -1, b = -1;
                for (int k = 2; k < n[0] && b < 0; k++)
                    if (t[0][k].glob != base[0]) { if (a < 0) a = k; else b = k; }
                pl.pi = tpi; pl.w[0] = pl.w[2] = t[0][a].team; pl.w[1] = t[0][b].team;
                pl.fw = t[0][a].team; pl.fl = t[0][b].team;
                four++;
            } else if (title(got))
                printf("%u %u/%u\n", it, got[0], got[1]);
        }
        pl.pi = -1;
    }
    printf("%u seasons\n", four);
    return 0;
}
