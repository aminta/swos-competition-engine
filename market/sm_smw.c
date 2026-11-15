/* SMW1, the market's world snapshot (Mod tools/cpumarket/smw.py), read as a stream (MC 13/11 option b): the one
   reader for the host test runner (tests/market/sm_run.c) and the exe (Mod tools/mkthook.c, through MARKET.BIN's
   table), fed in chunks of any size - no callbacks, nothing read by itself. The arrays go into the caller's memory;
   the parse state is the caller's SmSmw. Freestanding: no libc. */
#include "swosmarket.h"

enum { PH_HEAD, PH_CO, PH_LV, PH_DV, PH_CL, PH_CP, PH_PL, PH_DONE, PH_BTAG, PH_BR, PH_BDONE, PH_BAD };

#define SMW_BRD0 0x30445242u                                     /* 'BRD0': the optional brand0 table */

static const uint8_t w_head[9] = { 4, 4, 4, 4, 2, 2, 2, 2, 2 };   /* tag, version, np, nc, nco, ndv, nkeys, -, year */
static const uint8_t w_dv[5] = { 2, 2, 1, 1, 2 };                 /* country, local, promoted, relegated, size */
static const uint8_t w_pl[5] = { 1, 2, 2, 2, 2 };                 /* role, nat, born, q, club */

static uint32_t width(const SmSmw *s)
{
    switch (s->ph) {
    case PH_HEAD: return w_head[s->f];
    case PH_DV:   return w_dv[s->f];
    case PH_PL:   return w_pl[s->f];
    case PH_CP:   return 4;
    case PH_BTAG: return 4;
    default:      return 2;                                       /* (countries, levels, clubs: u16 fields) */
    }
}

static void *take(SmSmw *s, uint32_t n)
{
    uint8_t *p;
    uint32_t i;
    n = (n + 15u) & ~15u;
    if (n > s->size - s->at) return 0;
    p = s->mem + s->at;
    s->at += n;
    for (i = 0; i < n; i++) p[i] = 0;
    return p;
}

static void skip(SmSmw *s)                                        /* past finished (or empty) sections */
{
    for (;;) {
        if (s->ph == PH_CO && s->i == s->nco) s->ph = PH_DV, s->i = 0;
        else if (s->ph == PH_DV && s->i == s->ndv) s->ph = PH_CL, s->i = 0;
        else if (s->ph == PH_CL && s->i == s->nc) s->ph = PH_PL, s->i = 0;
        else if (s->ph == PH_PL && s->i == s->np) s->ph = PH_DONE;
        else return;
    }
}

static int head_done(SmSmw *s)
{
    SmWorld *w = s->w;
    if (s->np > s->cap || s->nc > 0xFFFFu || s->nco > 0xFFFFu || s->ndv > 0xFFFFu) return SM_E_NOMEM;
    if (!(w->pl = take(s, sizeof(SmPlayer) * s->cap)) || !(w->cl = take(s, sizeof(SmClub) * s->nc))
        || !(w->co = take(s, sizeof(SmCountry) * s->nco)) || !(w->dv = take(s, sizeof(SmDiv) * s->ndv))
        || !(w->lv = take(s, sizeof(SmLevel) * s->ndv)))
        return SM_E_NOMEM;
    w->cap = s->cap;
    w->np = s->np;
    w->nc = (uint16_t)s->nc, w->nco = (uint16_t)s->nco, w->ndv = (uint16_t)s->ndv;
    s->ph = PH_CO, s->i = 0;
    return SM_OK;
}

static int put(SmSmw *s, uint32_t v)                              /* one field, in the snapshot's order */
{
    SmWorld *w = s->w;
    SmClub *c = &w->cl[s->i];                                     /* (PH_CL / PH_CP: the club at i) */
    uint32_t f = s->f++;
    switch (s->ph) {
    case PH_HEAD:
        if ((f == 0 && v != 0x31574D53u) || (f == 1 && v != 1u)) return SM_E_ARG;   /* 'SMW1', version 1 */
        if (f == 2) s->np = v;
        if (f == 3) s->nc = v;
        if (f == 4) s->nco = v;
        if (f == 5) s->ndv = v;
        if (f == 6) w->nkeys = (uint16_t)v;
        if (f < 8) return SM_OK;
        w->start_year = (uint16_t)v;
        s->f = 0;
        if (head_done(s)) return SM_E_NOMEM;
        break;
    case PH_CO: {
        SmCountry *co = &w->co[s->i];
        if (f == 0) co->d0 = (uint16_t)v;
        if (f == 1) co->nd = (uint16_t)v;
        if (f < 2) return SM_OK;
        if (v > s->ndv - w->nlv) return SM_E_ARG;
        co->nl = (uint16_t)v, co->l0 = w->nlv;
        s->f = 0;
        if (v) { s->ph = PH_LV, s->j = 0; return SM_OK; }
        s->i++;
        break;
    }
    case PH_LV: {
        SmLevel *lv = &w->lv[w->nlv];
        if (f == 0) lv->d0 = (uint16_t)v;
        if (f == 1) lv->nd = (uint16_t)v;
        if (f < 2) return SM_OK;
        lv->key = (uint16_t)v;
        w->nlv++;
        s->f = 0;
        if (++s->j < w->co[s->i].nl) return SM_OK;
        s->ph = PH_CO, s->i++;
        break;
    }
    case PH_DV: {
        SmDiv *d = &w->dv[s->i];
        if (f == 0) d->country = (uint16_t)v;
        if (f == 1) d->local = (uint16_t)v;
        if (f == 2) d->promoted = (uint8_t)v;
        if (f == 3) d->relegated = (uint8_t)v;
        if (f < 4) return SM_OK;
        d->size = (uint16_t)v;
        s->f = 0, s->i++;
        break;
    }
    case PH_CL:
        if (f == 0) c->home = (uint16_t)v;
        if (f == 1) c->lcountry = (uint16_t)v;
        if (f == 2) c->div = (int16_t)v;
        if (f == 3) c->level = (uint16_t)v;
        if (f < 4) return SM_OK;
        c->brand = SM_BRAND_NONE;                                 /* (brand0 from squad value, unless BRD0 says) */
        if (v > SM_SQUAD_MAX) return SM_E_ARG;
        c->n = (uint8_t)v;
        s->f = 0, s->j = 0;
        if (v) { s->ph = PH_CP; return SM_OK; }
        goto club_done;
    case PH_CP:
        if (v >= s->np) return SM_E_ARG;
        c->players[s->j] = v;
        s->f = 0;
        if (++s->j < c->n) return SM_OK;
        s->ph = PH_CL;
    club_done:
        if (c->lcountry != SM_NONE16 && c->div >= 0) {
            if (c->lcountry >= s->nco || (uint32_t)c->div >= w->co[c->lcountry].nd) return SM_E_ARG;
            w->dv[w->co[c->lcountry].d0 + c->div].count++;
        }
        s->i++;
        break;
    case PH_PL: {
        SmPlayer *p = &w->pl[s->i];
        if (f == 0 && v >= SM_ROLES) return SM_E_ARG;
        if (f == 0) p->role = (uint8_t)v;
        if (f == 1) p->nat = (uint16_t)v;
        if (f == 2) p->born = (uint16_t)v;
        if (f == 3) p->q = (uint16_t)v;
        if (f < 4) return SM_OK;
        p->club = (int16_t)v, p->pid = s->i;
        s->f = 0, s->i++;
        break;
    }
    case PH_BTAG:
        if (v != SMW_BRD0) return SM_E_ARG;
        s->f = 0, s->i = 0;
        s->ph = s->nc ? PH_BR : PH_BDONE;
        return SM_OK;
    case PH_BR: {
        int16_t b = (int16_t)(uint16_t)v;
        if (b != SM_BRAND_NONE && (b < -SM_BRAND_MAX || b > SM_BRAND_MAX)) return SM_E_ARG;
        w->cl[s->i].brand = b;
        s->f = 0;
        if (++s->i == s->nc) s->ph = PH_BDONE;
        return SM_OK;
    }
    default:
        return SM_E_STATE;
    }
    skip(s);
    return SM_OK;
}

int sm_smw_begin(SmSmw *s, SmWorld *w, void *mem, uint32_t size, uint32_t cap)
{
    uint32_t i;
    if (!s || !w || !mem || (uintptr_t)mem & 15u || !cap) return SM_E_ARG;
    for (i = 0; i < sizeof *s; i++) ((uint8_t *)s)[i] = 0;
    for (i = 0; i < sizeof *w; i++) ((uint8_t *)w)[i] = 0;
    s->w = w, s->mem = mem, s->size = size, s->cap = cap;
    s->ph = PH_HEAD;
    return SM_OK;
}

/* the fast path (MC 14/11, the load's split: the byte path is 64% of a market load on a 486): at a field boundary of
   a player record or a club's list entry, the whole records in the chunk decoded in one loop - every record but a
   section's / club's last (put() keeps every state change); the same checks and, on a bad value, the same error at
   the same record, with the state put() would leave (f 1, the field's bytes taken). Returns the bytes taken. */
static uint32_t fast(SmSmw *s, const uint8_t *p, uint32_t n)
{
    const uint8_t *q = p;
    uint32_t v;
    if (s->ph == PH_PL) {
        while (n >= 9 && s->i + 1 < s->np) {
            SmPlayer *pl = &s->w->pl[s->i];
            if (q[0] >= SM_ROLES) { s->f = 1, s->ph = PH_BAD, s->err = SM_E_ARG; return 1; }
            pl->role = q[0];
            pl->nat = (uint16_t)(q[1] | q[2] << 8);
            pl->born = (uint16_t)(q[3] | q[4] << 8);
            pl->q = (uint16_t)(q[5] | q[6] << 8);
            pl->club = (int16_t)(q[7] | q[8] << 8);
            pl->pid = s->i++;
            q += 9, n -= 9;
        }
    } else if (s->ph == PH_CP) {
        SmClub *c = &s->w->cl[s->i];
        while (n >= 4 && s->j + 1u < c->n) {
            v = q[0] | (uint32_t)q[1] << 8 | (uint32_t)q[2] << 16 | (uint32_t)q[3] << 24;
            if (v >= s->np) { s->f = 1, s->ph = PH_BAD, s->err = SM_E_ARG; return 4; }
            c->players[s->j++] = v;
            q += 4, n -= 4;
        }
    }
    return (uint32_t)(q - p);
}

int sm_smw_feed(SmSmw *s, const uint8_t *p, uint32_t n)
{
    int e;
    if (!s || s->ph == PH_BAD) return s ? s->err : SM_E_ARG;
    while (n) {
        if (!s->k && !s->f && (s->ph == PH_PL || s->ph == PH_CP)) {
            uint32_t m = fast(s, p, n);
            if (s->ph == PH_BAD) return s->err;
            p += m, n -= m;
            if (!n) break;
        }
        n--;
        if (s->ph == PH_DONE) s->ph = PH_BTAG;                    /* (bytes after the snapshot: the BRD0 table) */
        else if (s->ph == PH_BDONE) { s->ph = PH_BAD; return s->err = SM_E_ARG; }   /* (bytes after it) */
        s->acc |= (uint32_t)*p++ << 8 * s->k;
        if (++s->k < width(s)) continue;
        e = put(s, s->acc);
        s->acc = 0, s->k = 0;
        if (e) { s->ph = PH_BAD; return s->err = (int8_t)e; }
    }
    return SM_OK;
}

int sm_smw_end(SmSmw *s, uint32_t *used)
{
    SmWorld *w;
    uint32_t i, j;
    if (!s || s->ph == PH_BAD) return s ? s->err : SM_E_ARG;
    if (s->ph != PH_DONE && s->ph != PH_BDONE) { s->ph = PH_BAD; return s->err = SM_E_ARG; }   /* (truncated) */
    w = s->w;
    for (i = 0; i < w->nc; i++)
        for (j = 0; j < w->cl[i].n; j++) w->cl[i].rc[w->pl[w->cl[i].players[j]].role]++;
    if (used) *used = s->at;
    return SM_OK;
}
