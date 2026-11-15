/* The Mod's redraw (tools/s7geo.c, included as it is: s7rd_travel, s7rd_centroid, s7rd_rule, in
 * s7rd_level's order; the seed as s7swap.c's run makes it) over redraw_cases.h's season chains.
 * Arguments: CHAINS. */
#define DATA
#include S7GEO_C
#include "redraw_cases.h"

static uint32_t mod_work[(S7RD_WORK + 3) / 4];

int main(int argc, char **argv)
{
    if (argc < 2) return 2;
    rc_towns();
    for (unsigned c = 0, n = (unsigned)atoi(argv[1]); c < n; c++) {
        rc_chain(c);
        for (int s = 0; s < RC_SEASONS; s++) {
            int16_t la[RC_MAXN], lo[RC_MAXN], pla[RC_MAXN], plo[RC_MAXN];
            uint8_t sec[RC_MAXN], out[RC_MAXN];
            int32_t ala[S7RD_MAXG], alo[S7RD_MAXG];
            rc_end();
            for (int k = 0; k < rc_n + rc_nl; k++) {
                int32_t a = k < rc_n ? rc_la[k] : rc_lla[k - rc_n], b = k < rc_n ? rc_lo[k] : rc_llo[k - rc_n];
                s7rd_travel(&a, &b);
                if (k < rc_n) { la[k] = (int16_t)a; lo[k] = (int16_t)b; } else { pla[k - rc_n] = (int16_t)a; plo[k - rc_n] = (int16_t)b; }
            }
            for (int k = 0; k < rc_n; k++) sec[k] = (uint8_t)(rc_use_sec && rc_sec[k]);
            s7rd_centroid(rc_nl, pla, plo, rc_lg, rc_ng, ala, alo);
            uint32_t seed = rc_word * 2654435761u ^ (uint32_t)(s + 1) * 0x9E3779B9u;
            int32_t rc = s7rd_rule(rc_n, la, lo, rc_last, rc_last, sec, rc_ng, rc_size, ala, alo, seed, out, mod_work);
            int mv = 0;
            if (!rc) for (int k = 0; k < rc_n; k++) mv += rc_last[k] != 0xFF && rc_last[k] != out[k];
            rc_after(c, s, rc, mv, out);
        }
    }
    return 0;
}
