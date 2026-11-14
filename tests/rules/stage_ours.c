/* sr_stage_end over tests/rules/stage_cases.h, printed as stage_mod.c prints the Mod's bank. */
#include <stdio.h>
#include <stdlib.h>
#include "swosrules.h"
#include "stage_cases.h"
#ifndef GP_FORCE
#define GP_FORCE 0
#endif
int main(int argc, char **argv)
{
    unsigned N = argc > 1 ? (unsigned)atoi(argv[1]) : 20000;
    static struct sc_case c;
    static sr_stage_bank b;
    sr_row rows[32];
    for (unsigned it = 0; it < N; it++) {
        make_sc_case(it, &c);
        b.fresh = 0;
        for (int q = 0; q < SR_STAGE_TABLES; q++) b.n[q] = 0;
        for (int e = 0; e < c.ne; e++) {
            const struct sc_end *x = &c.e[e];
            for (int i = 0; i < 32; i++) {
                rows[i].team = x->r[i].team; rows[i].glob = x->r[i].glob; rows[i].won = x->r[i].won;
                rows[i].gf = x->r[i].gf; rows[i].ga = x->r[i].ga; rows[i].pts = x->r[i].pts;
            }
            sr_stage_end(&b, x->k, rows, x->n, x->annual, GP_FORCE, c.mgr);
            SC_PRINT(it, e, b.n, b.fresh, b.r);
        }
    }
    return 0;
}
