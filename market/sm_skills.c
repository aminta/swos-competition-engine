/* sm_skills.c - a player's skills from the market's q (MC 13/11, the h3 ruling; the Mod's
   internal/handoff/mercato-cpu-handoff.md): the game's own rule, cseg_56B30 of SWOS 96/97 (the tail of cseg_567B5, the
   skills of the game's invented players), on the exe's template tables passed in (the blob embeds no game data).
   One implementation for the exe (through MARKET.BIN's table) and the host tests; the Mod's oracle_i.q_skills is the
   reference. Freestanding: no libc. */
#include "swosmarket.h"
#include "sm_rules.h"

static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint32_t level(uint32_t price)                 /* cseg_567B5's / 3, cseg_56B30's clamp */
{
    price /= 3;
    return price > 15 ? 15 : price;
}

int sm_q_skills(uint16_t q, uint8_t pos, const uint8_t *tmpl, const uint8_t *old, uint8_t *out)
{
    uint32_t t1, t0, s, n, i, v;
    int32_t d;
    if (!tmpl || !out || pos >= SM_POSITIONS || q > SM_Q_MAX16)
        return SM_E_ARG;
    t1 = le32(tmpl + SM_TMPL_MASKS + level(q >> 4u) * 32u + pos * 4u);
    if (!old) {                                         /* a made player: cseg_56B30 itself */
        if (!pos) {
            out[0] = out[1] = out[2] = out[3] = 0, out[4] = (uint8_t)t1;
            return SM_OK;
        }
        s = t1 | le32(tmpl + pos * 4u);
        for (i = 0, v = 0; i < 7; i++)
            v += t1 >> 4 * i & 15;
    } else {                                            /* a real one: the template's own step added to his skills */
        s = (uint32_t)old[0] << 24 | (uint32_t)old[1] << 16 | (uint32_t)old[2] << 8 | old[3];
        if (pos) {
            t0 = le32(tmpl + SM_TMPL_MASKS + level(old[4]) * 32u + pos * 4u);
            for (i = 0; i < 7; i++) {
                n = s >> 4 * i & 15;
                d = (int32_t)(n & 7) + (int32_t)(t1 >> 4 * i & 15) - (int32_t)(t0 >> 4 * i & 15);
                d = d < 0 ? 0 : d > 7 ? 7 : d;
                s = (s & ~(15u << 4 * i)) | ((n & 8) | (uint32_t)d) << 4 * i;
            }
        }
        v = q >> 4;
    }
    out[0] = (uint8_t)(s >> 24), out[1] = (uint8_t)(s >> 16), out[2] = (uint8_t)(s >> 8), out[3] = (uint8_t)s;
    out[4] = (uint8_t)v;
    return SM_OK;
}

/* a made player's position (MC 13/11): G -> 0; D, M, A -> the role's position the club has fewest of in cnt[8] (its
   records' positions), ties broken by the pid's FNV-1a */
static const uint8_t pos0[SM_ROLES] = { 0, 1, 4, 7 }, posn[SM_ROLES] = { 1, 3, 3, 1 };

int sm_gen_pos(uint8_t role, uint32_t pid, const uint8_t *cnt)
{
    uint8_t p[3], b = 0xFF, k = 0, i, c;
    uint8_t h[4];
    if (role >= SM_ROLES || !cnt)
        return SM_E_ARG;
    for (i = 0; i < posn[role]; i++) {
        c = cnt[pos0[role] + i];
        if (c < b)
            b = c, k = 0;
        if (c == b)
            p[k++] = (uint8_t)(pos0[role] + i);
    }
    if (k == 1)
        return p[0];
    h[0] = (uint8_t)pid, h[1] = (uint8_t)(pid >> 8), h[2] = (uint8_t)(pid >> 16), h[3] = (uint8_t)(pid >> 24);
    return p[swc_fnv1a(h, 4) % k];
}
