/* A fixture stage's end (tests/rules/check.sh): per case a fresh bank, then a few stage ends -- each
 * its table index, clubs, annual flag and rows -- the same for the Mod's gp_stage and ours. Clubs are
 * drawn from a pool of 40 globs (a later stage may hold clubs the first did not); records small, so
 * ties are common, or now and then near 65535 (the 16-bit sums). */
static unsigned sc_seed;
static unsigned sc_rand(unsigned n) { sc_seed = sc_seed * 1664525u + 1013904223u; return (sc_seed >> 8) % n; }
struct sc_row { unsigned short team, glob, won, gf, ga, pts; };
struct sc_end { int k, n, annual; struct sc_row r[32]; };
struct sc_case { int ne; unsigned short mgr; struct sc_end e[8]; };
static unsigned short sc_val(void)
{
    unsigned r = sc_rand(40);
    return (unsigned short)(r == 0 ? 65500 + sc_rand(36) : r < 30 ? sc_rand(8) : sc_rand(120));
}
static void make_sc_case(unsigned it, struct sc_case *c)
{
    sc_seed = it * 2654435761u + 7u;
    int n = 1 + (int)sc_rand(32), pool = n + (int)sc_rand(9);
    unsigned short glob[40];
    for (int i = 0; i < 40; i++) glob[i] = (unsigned short)(sc_rand(3) == 0 ? i : 300 + 7 * i);
    c->ne = 1 + (int)sc_rand(8);
    c->mgr = (unsigned short)(sc_rand(4) ? 0 : 0x1400 | sc_rand(n + 2));
    for (int e = 0; e < c->ne; e++) {
        struct sc_end *x = &c->e[e];
        x->k = sc_rand(12) == 0 ? 4 + (int)sc_rand(3) : (int)sc_rand(4);
        x->n = sc_rand(6) == 0 ? (int)sc_rand(34) : n;
        x->annual = sc_rand(3) != 0;
        int perm[40];
        for (int i = 0; i < pool; i++) perm[i] = i;
        for (int i = pool - 1; i > 0; i--) { int j = (int)sc_rand(i + 1), t = perm[i]; perm[i] = perm[j]; perm[j] = t; }
        if (sc_rand(4) != 0)                    /* (mostly the same clubs: the first n of the pool) */
            for (int i = 0; i < n; i++) perm[i] = i;
        for (int i = 0; i < 32; i++) {
            struct sc_row *r = &x->r[i];
            int g = perm[i % pool];
            r->team = (unsigned short)(0x1400 | (sc_rand(5) == 0 ? sc_rand(40) : g));  /* (team words apart from globs) */
            r->glob = glob[g];
            r->won = sc_val(); r->gf = sc_val(); r->ga = sc_val(); r->pts = sc_val();
        }
        if (n > 1 && sc_rand(3) == 0) x->r[1] = x->r[0];   /* (one club twice: a damaged table) */
    }
}
#define SC_PRINT(it, e, nn, fresh, rr) do { \
    printf("%u.%d %d %d %d %d %02x", it, e, nn[0], nn[1], nn[2], nn[3], fresh); \
    for (int q_ = 0; q_ < 4; q_++) for (int i_ = 0; i_ < nn[q_]; i_++) \
        printf(" %04x.%04x.%u.%u.%u.%u", rr[q_][i_].team, rr[q_][i_].glob, rr[q_][i_].won, rr[q_][i_].gf, \
               rr[q_][i_].ga, rr[q_][i_].pts); \
    printf("\n"); } while (0)
