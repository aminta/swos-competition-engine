/* The Mod's gp_stage (tools/gplay.c, included as it is): each stage end's table given as split hands
 * it over (the DIY's order words, rows and team words; the club's glob through sel). */
#include <stdio.h>
#include <stdlib.h>
#include GPLAY_C
#include "stage_cases.h"
const u8 SEC_TAB[1] = { 0 };
s8 SEC_SLT[4096], SEC_COPY[4096];
const u8 GP_PROM_TAB[1] = { 0 };
u16 GP_TOPW[9];
u8 GP_TOPR[9 * 684];
const u8 GP_HLT[4] = { 0 };
const u8 GP_SEASP = 0;                  /* (4.2 S1.3 gplay.c uefa_fin: no UEFA cup recorded, GP_USRP 1) */
u8 GP_SEAS;
static u8 diy[0x2B3 + 32 * 18], sel[4 * 32];
int main(int argc, char **argv)
{
    unsigned N = argc > 1 ? (unsigned)atoi(argv[1]) : 20000;
    static struct sc_case c;
    for (unsigned it = 0; it < N; it++) {
        make_sc_case(it, &c);
        struct gp_ss *b = &GP_SSB[0];
        b->fresh = 0;
        for (int q = 0; q < SS_N; q++) b->n[q] = 0;
        GP_MGR = c.mgr;
        for (int e = 0; e < c.ne; e++) {
            const struct sc_end *x = &c.e[e];
            for (int i = 0; i < (int)sizeof diy; i++) diy[i] = 0;
            diy[0x31] = (u8)x->n; diy[0x32] = 0;
            for (int i = 0; i < 32; i++) {
                int r = 31 - i, off = r * 18;   /* (row r holds place i: the order words do the work) */
                u8 *row = diy + 0x2B3 + off;
                diy[0x6D + 2 * i] = (u8)off; diy[0x6E + 2 * i] = (u8)(off >> 8);
                diy[0x12D + 2 * r] = (u8)x->r[i].team; diy[0x12E + 2 * r] = (u8)(x->r[i].team >> 8);
                row[0] = (u8)(4 * r);
                sel[4 * r + 2] = (u8)x->r[i].glob; sel[4 * r + 3] = (u8)(x->r[i].glob >> 8);
                row[6] = (u8)x->r[i].won; row[7] = (u8)(x->r[i].won >> 8);
                row[12] = (u8)x->r[i].gf; row[13] = (u8)(x->r[i].gf >> 8);
                row[14] = (u8)x->r[i].ga; row[15] = (u8)(x->r[i].ga >> 8);
                row[16] = (u8)x->r[i].pts; row[17] = (u8)(x->r[i].pts >> 8);
            }
            gp_stage(diy, sel, (u32)x->k, (u32)x->annual);
            SC_PRINT(it, e, b->n, b->fresh, b->r);
        }
    }
    return 0;
}
