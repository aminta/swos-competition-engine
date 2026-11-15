/* The library's redraw (sr_rd_level, sr_rd_seed) over redraw_cases.h's season chains. Arguments: CHAINS. */
#include "swosrules.h"
#include "redraw_cases.h"

static sr_rd_work W;

int main(int argc, char **argv)
{
    if (argc < 2) return 2;
    rc_towns();
    for (unsigned c = 0, n = (unsigned)atoi(argv[1]); c < n; c++) {
        rc_chain(c);
        for (int s = 0; s < RC_SEASONS; s++) {
            uint8_t out[RC_MAXN];
            int32_t moved = 0;
            rc_end();
            sr_rd_level_in in = { rc_n, rc_nl, rc_ng, rc_use_sec, rc_la, rc_lo, rc_last, rc_sec, rc_lla, rc_llo, rc_lg, rc_size,
                                  sr_rd_seed(rc_word, (uint32_t)(s + 1)) };
            int32_t rc = sr_rd_level(&in, out, &moved, &W);
            rc_after(c, s, rc, moved, out);
        }
    }
    return 0;
}
