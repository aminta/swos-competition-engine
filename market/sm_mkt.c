/* NAME.MKT format 7 (5.0 P1 item 68: + the open records' buyer keys; formats 2..6 still read - see MK_FORMAT), the market's save (the Mod's sidecar next to a career's .CAR; MC 13/11 Q1: the engine's one format):
   sm_mkt_save writes it through the caller's put(), sm_mkt_begin / feed / end read it as a stream (chunks of any
   size, as SMW1). The Mod's exe (tools/mkthook.c, through MARKET.BIN's table), the host runner (tests/market/
   sm_run.c, SM_RUN_MKT_TEST) and the Mod's tools/cpumarket/mkt.py use these and nothing else. Freestanding.

   Layout (little-endian, docs/market.md "NAME.MKT"): a 128-B header, 9 sections, the FNV-1a of every byte before it.
     header  +0 'SMK1'  +4 u16 format (7; 2..6 read, 1 refused: MK_FORMAT)  +6 u16 rules (SM_RULES_VERSION)  +8 u32 the file's size
             +12 u32 the .CAR's FNV-1a (pairing)  +16 u32 SmLeague.played's FNV-1a (host)  +20 u8 world  +21 u8 the
             'MK' byte's copy  +22 u8 profile  +23 u8 open  +24 u8 lg_open  +25 u8 ageing  +26 u16 nkeys  +28 u16 nc
             +30 u16 human  +32 u16 human2  +34 u16 start_year  +36 u32 season  +40 next_pid  +44 np  +48 freed
             +52 nlog  +56 u64 seed  +64 i32 q0  +68 drift  +72 base_min  +76 u32 x 9 the sections' sizes
             +112 u8 mode (SM_MKT_MODE_FULL 0: the full state; MC 14/11, reserved for a later form)  +113 0
             +114 u16 nnew (SmWorld: sm_note_new's players in the open window; <= np, 0 unless open 1 / 3)
             +116 u16 ngame (format 3+: the game-origin store's entries, <= SmWorld.game_cap; format 2: 0)
             +118 u8 nwin (format 4+)  +119 u8 keys (format 7: 1 = each open record's order is
             followed by its buyers' keys, u32 x nbuy, non-increasing; 0 = none, as formats <= 6)  +120 u32 nln  +124 u8 loans (format 5+)  +125 0
             +126 u16 htail_len (format 6: HOSTX's size, <= SM_MKT_HTAIL)
             (ageing +25: SM_AGEING_NO 1 / SI 2; 0 refused. open +23: 0..3)
     sections  hpid: 32 x u32 (host: the human squad's record -> pid)   c6: u8 x 256 per country the career season
               of its last season end + u16 x 256 its year counter (C6 point 5, MC 13/11: reserved, 0 until C6)
               levels: level_base, level_youth (i32 x nkeys each)   players: SmPlayer x np (16 B)
               clubs: per club SmClub's 32-B head + its n player indices (u32)   win: SM_WIN_SAVE(nc, nkeys) (head 32: phase kind nbuy next kn nn
               wno rng; order; cap; need: SM_NEED_MAX x {u8 role, u8 why, i16 lo})
               se: SM_SE_SAVE(nkeys)   lg: SM_LG_SAVE(nc)   log: SmMove x nlog (the CPU moves not shown yet)
     then (format 3) game: ngame x SM_GAME_REC (u32 pid + the game's 38-B record; its size from +116, not a +76 slot)
          (format 5) loans: nln x SmLoan   (format 6) HOSTX: htail_len bytes, the host's TLV chain {u8 tag, u16 len,
          bytes} - walked, never read (sm_htail_ok); a bad / long one is dropped, the file still read
   The reader refuses (SM_E_ARG) another tag / format / rules version / mode, a size that is not exactly what the header's
   counts give, any field out of range, bytes after the end, a truncated file, a bad FNV; past its first error every
   call returns it. The world it reads into is the shipped snapshot's (sm_smw: pl[cap], cl[nc], co, dv, lv; nc and
   nkeys must match); after an error it is undefined (the host restarts from the snapshot: the market-off path). */
#include "swosmarket.h"

#define MK_MAGIC 0x314B4D53u                                    /* 'SMK1' */
#define MK_FORMAT 7u                                            /* (ABI 7: 1 -> 2, format 1 refused; ABI 8: 2 -> 3,
                                                                   format 2 read - its +116 is 0: no game section;
                                                                   ABI 9: 3 -> 4, row 13's open window records,
                                                                   format 3 read as one every-club record;
                                                                   4.3 loans: 4 -> 5, the loans table, format 4 read
                                                                   with none and the switch off; ABI 12: 5 -> 6, the
                                                                   host tail HOSTX, format 5 read with none; 5.0 P1
                                                                   item 68: 6 -> 7, the open records' buyer keys (+119
                                                                   1: present), formats <= 6 read with keys made from
                                                                   each record's order) */
enum { PH_HEAD, PH_HPID, PH_C6S, PH_C6Y, PH_LVB, PH_LVY, PH_PL, PH_CLH, PH_CLP, PH_WINH, PH_WINO, PH_WINK, PH_WINC, PH_WINN, PH_SEH,
       PH_SES, PH_LGH, PH_LGR, PH_LGS, PH_LOG, PH_GAME, PH_LOAN, PH_HTAIL, PH_FNV, PH_DONE, PH_BAD };

__attribute__((noinline)) static uint32_t rd(const uint8_t *p)        /* u32 LE */
{
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

__attribute__((noinline)) static void wr(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v, p[1] = (uint8_t)(v >> 8), p[2] = (uint8_t)(v >> 16), p[3] = (uint8_t)(v >> 24);
}

/* the packed heads' fields: {byte offset in the head, width, record (0 world, 1 host, 2 win, 3 se, 4 lg; +8: in
   the header, a field the loaded world must already have), offset in the record}. Little-endian hosts only (x86):
   a field's bytes are its value's. */
typedef struct { uint8_t at, n, rec, off; } Fld;
#define F(at, n, rec, T, m) { at, n, rec, (uint8_t)__builtin_offsetof(T, m) }
typedef char sm_assert_fld[__builtin_offsetof(SmWorld, ln_cap) < 256 && __builtin_offsetof(SmMktHost, htail_len) < 256
                           && sizeof(SmMktHost) < 2048 ? 1 : -1];
static const Fld f_head[] = {
    F(12, 4, 1, SmMktHost, car_fnv), F(16, 4, 1, SmMktHost, played_fnv), F(20, 1, 1, SmMktHost, world),
    F(21, 1, 1, SmMktHost, mk), F(22, 1, 0, SmWorld, profile), F(23, 1, 0, SmWorld, open),
    F(24, 1, 0, SmWorld, lg_open), F(25, 1, 0, SmWorld, ageing), F(26, 2, 8, SmWorld, nkeys), F(28, 2, 8, SmWorld, nc),
    F(30, 2, 0, SmWorld, human), F(32, 2, 0, SmWorld, human2), F(34, 2, 8, SmWorld, start_year),
    F(36, 4, 0, SmWorld, season), F(40, 4, 0, SmWorld, next_pid), F(44, 4, 0, SmWorld, np), F(48, 4, 0, SmWorld, freed),
    F(56, 8, 0, SmWorld, seed), F(64, 4, 0, SmWorld, q0), F(68, 4, 0, SmWorld, drift), F(72, 4, 0, SmWorld, base_min),
    F(114, 2, 0, SmWorld, nnew), F(118, 1, 0, SmWorld, nwin), F(120, 4, 0, SmWorld, nln), F(124, 1, 0, SmWorld, loans),
    F(126, 2, 1, SmMktHost, htail_len),
};   /* (+120 nln, +124 loans: format 5; older files have 0 there - no loans, the switch off; +126 the host tail's
        size: format 6, 0 before) */
static const Fld f_win[] = {
    F(0, 1, 2, SmWin, phase), F(1, 1, 2, SmWin, kind), F(2, 2, 2, SmWin, nbuy), F(4, 2, 2, SmWin, next),
    F(6, 2, 2, SmWin, kn), F(8, 2, 2, SmWin, nn), F(12, 4, 2, SmWin, wno), F(16, 16, 2, SmWin, rng),
    F(32, 2, 2, SmWin, g), F(34, 1, 2, SmWin, grp), F(36, 32, 2, SmWin, cset),
};   /* (SM_WIN_HEAD 32: +10 0; format 4's SM_WIN_HEAD4 72: + g grp pad cset, +68..71 0) */
typedef char sm_assert_winh[SM_WIN_HEAD == 32u && sizeof(SmNeed) == 4u ? 1 : -1];
static const Fld f_se[] = { F(0, 1, 3, SmSeasonEnd, phase), F(1, 1, 3, SmSeasonEnd, native), F(2, 2, 3, SmSeasonEnd, cs),
                            F(4, 2, 3, SmSeasonEnd, grp), F(6, 2, 3, SmSeasonEnd, pad), F(8, 4, 3, SmSeasonEnd, next),
                            F(12, 32, 3, SmSeasonEnd, rng), F(44, 32, 3, SmSeasonEnd, cset) };   /* (SM_SE_HEAD 76, C6) */
static const Fld f_lg[] = { F(0, 1, 4, SmLeague, phase), F(1, 1, 4, SmLeague, leg), F(4, 2, 4, SmLeague, next),
                            F(8, 32, 4, SmLeague, cset), F(40, 64, 4, SmLeague, done) };   /* (SM_LG_HEAD 104, C6) */
#undef F

/* dir 0: the records' fields -> b; 1: b -> the records (the +8 ones: compared, 1 = they differ) */
__attribute__((noinline)) static int pack(uint8_t *b, void *const *rec, const Fld *t, uint32_t nf, int dir)
{
    uint32_t i, k;
    for (i = 0; i < nf; i++) {
        uint8_t *p = (uint8_t *)rec[t[i].rec & 7] + t[i].off, *q = b + t[i].at;
        for (k = 0; k < t[i].n; k++) {
            if (!dir) q[k] = p[k];
            else if (t[i].rec & 8) { if (q[k] != p[k]) return 1; }
            else p[k] = q[k];
        }
    }
    return 0;
}
#define NF(t) (sizeof t / sizeof t[0])

__attribute__((noinline)) static void sizes(const SmWorld *w, uint32_t clubs, uint32_t nlog, uint32_t *z)
{
    z[0] = 4u * SM_MKT_HPID, z[1] = 3u * SM_MKT_NCO, z[2] = 8u * w->nkeys, z[3] = 16u * w->np, z[4] = clubs;
    z[5] = SM_WIN_SAVE(w->nc, w->nkeys), z[6] = SM_SE_SAVE(w->nkeys), z[7] = SM_LG_SAVE(w->nc), z[8] = 16u * nlog;
}

/* ---- the writer ---------------------------------------------------------------------------------------------- */
typedef struct { SmPut put; void *ctx; uint32_t h; int err; } Out;

__attribute__((noinline)) static void out(Out *o, const void *p, uint32_t n)
{
    if (o->err || !n) return;
    o->h = swc_fnv1a_more(o->h, p, n);
    o->err = o->put(o->ctx, p, n);
    if (o->err > 0) o->err = 0;
}

/* ---- the reader ---------------------------------------------------------------------------------------------- */
int sm_htail_ok(const uint8_t *p, uint32_t n)                   /* the host tail's TLV chain walks exactly to n */
{
    uint32_t i = 0, l;
    if (n > SM_MKT_HTAIL) return 0;
    while (i < n) {
        if (n - i < 3u) return 0;
        l = p[i + 1] | (uint32_t)p[i + 2] << 8;
        if (l > n - i - 3u) return 0;
        i += 3u + l;
    }
    return 1;
}

__attribute__((noinline)) static uint8_t *region(SmMkt *s, uint32_t *n)                  /* the current phase's bytes still to come */
{
    SmWorld *w = s->w;
    SmClub *c = &w->cl[s->i];
    uint8_t *p;
    switch (s->ph) {
    case PH_HEAD: p = s->b, *n = 128; break;
    case PH_HPID: p = (uint8_t *)s->h->hpid, *n = s->z[0]; break;
    case PH_C6S:  p = s->h->c6_season, *n = SM_MKT_NCO; break;
    case PH_C6Y:  p = (uint8_t *)s->h->c6_year, *n = 2u * SM_MKT_NCO; break;
    case PH_LVB:  p = (uint8_t *)w->level_base, *n = 4u * w->nkeys; break;
    case PH_LVY:  p = (uint8_t *)w->level_youth, *n = 4u * w->nkeys; break;
    case PH_PL:   p = (uint8_t *)w->pl, *n = s->z[3]; break;
    case PH_CLH:  p = (uint8_t *)c, *n = 32; break;
    case PH_CLP:  p = (uint8_t *)c->players, *n = 4u * c->n; break;
    case PH_WINH: p = s->b, *n = s->f4 ? SM_WIN_HEAD4 : SM_WIN_HEAD; break;
    case PH_WINO: p = (uint8_t *)s->win[s->k].order, *n = 2u * (s->f4 ? s->win[s->k].nbuy : w->nc); break;
    case PH_WINK: p = (uint8_t *)s->win[s->k].key, *n = s->keys ? 4u * s->win[s->k].nbuy : 0u; break;
    case PH_WINC: p = (uint8_t *)s->win->cap, *n = 4u * w->nkeys; break;
    case PH_WINN: p = (uint8_t *)s->win->need, *n = 4u * SM_NEED_MAX; break;
    case PH_SEH:  p = s->b, *n = SM_SE_HEAD; break;
    case PH_LGH:  p = s->b, *n = SM_LG_HEAD; break;
    case PH_SES:  p = (uint8_t *)s->se->smed, *n = 4u * w->nkeys; break;
    case PH_LGR:  p = (uint8_t *)s->lg->row, *n = 8u * w->nc; break;
    case PH_LGS:  p = (uint8_t *)s->lg->str, *n = 2u * w->nc; break;
    case PH_LOG:  p = (uint8_t *)s->log->m, *n = s->z[8]; break;
    case PH_GAME: p = w->game, *n = SM_GAME_REC * w->ngame; break;
    case PH_LOAN: p = (uint8_t *)w->ln, *n = (uint32_t)sizeof(SmLoan) * w->nln; break;
    case PH_HTAIL:                               /* (too long for htail: skipped in 128-B chunks, none kept) */
        if (s->hskip) p = s->b, *n = s->hskip < 128u ? s->hskip : 128u;
        else p = s->h->htail, *n = s->h->htail_len;
#ifdef SM_RED_NOHTAIL                            /* (the red twin, MC 28/11: the writer drops HOSTX - reload != continuous) */
        if (s->ph == PH_HTAIL && !s->a) *n = 0;
#endif
        break;
    case PH_FNV:  p = s->b, *n = 4; break;
    default:      p = 0, *n = 0; break;
    }
    *n -= s->off;
    return p ? p + s->off : 0;
}

__attribute__((noinline)) static int head(SmMkt *s)
{
    SmWorld *w = s->w;
    const uint8_t *b = s->b;
    void *rec[5] = { w, s->h, s->win, s->se, s->lg };
    uint32_t i, z[9], sum = 132, np = rd(b + 44), nlog = rd(b + 52), ng = b[116] | (uint32_t)b[117] << 8;
    s->f4 = rd(b + 4) == (MK_FORMAT | SM_RULES_VERSION << 16) ? 4u : rd(b + 4) == (6u | SM_RULES_VERSION << 16) ? 3u
            : rd(b + 4) == (5u | SM_RULES_VERSION << 16) ? 2u
            : rd(b + 4) == (4u | SM_RULES_VERSION << 16);   /* (2: format 5, the loans; 3: format 6, the host tail;
                                                               4: format 7, the buyer keys) */
    if (b[112] != SM_MKT_MODE_FULL) return SM_E_ARG;              /* (a later form: not this reader's) */
    for (i = 113; i < 128; i++)                  /* (+114..117 always; +118 format 4; +120..124 format 5; +126..127
                                                    format 6; +119 format 7; +113 / +125 never) */
        if (b[i] && !((i >= 114 && i <= 117) || (s->f4 && i == 118) || (s->f4 >= 2 && i >= 120 && i <= 124)
                      || (s->f4 >= 3 && i >= 126) || (s->f4 == 4 && i == 119)))
            return SM_E_ARG;
    s->keys = b[119];                            /* (format 7: the keys - a host without SmWin.key cannot hold them) */
    if (s->keys > 1 || (s->keys && !s->win->key)) return SM_E_ARG;
    if (rd(b) != MK_MAGIC || (!s->f4 && rd(b + 4) != (3u | SM_RULES_VERSION << 16)
                              && (rd(b + 4) != (2u | SM_RULES_VERSION << 16) || ng))
        || pack(s->b, rec, f_head, NF(f_head), 1))
        return SM_E_ARG;                                        /* (pack also checks nkeys, nc, start_year; format 2:
                                                                   no game section, +116 0) */
    if (ng > w->game_cap || (ng && !w->game)) return SM_E_ARG;  /* (the host's store: room for the file's entries) */
    w->ngame = (uint16_t)ng;
    sum += SM_GAME_REC * ng;
    if (b[124] > 1 || w->nln > w->ln_cap || (w->nln && !w->ln)) return SM_E_ARG;   /* (format 5: the host's table) */
    sum += (uint32_t)sizeof(SmLoan) * w->nln;
    s->h->htail_bad = 0;                                        /* (format 6: the host tail - longer than its room:
                                                                   skipped, ignored; the host logs it, the market on) */
    sum += s->h->htail_len;
    if (s->h->htail_len > SM_MKT_HTAIL) s->hskip = s->h->htail_len, s->h->htail_len = 0, s->h->htail_bad = 1;
    if (b[22] > 1 || b[23] > 3 || b[24] > 1 || (b[25] != SM_AGEING_NO && b[25] != SM_AGEING_SI) || w->nnew > np
        || (w->nnew && b[23] != 1 && b[23] != 3) || (b[30] | b[31] << 8) > w->nc || (b[32] | b[33] << 8) > w->nc
        || np > w->cap || np > rd(b + 40) || nlog > s->log->max)
        return SM_E_ARG;
    w->np = np;
    for (i = 0; i < 9; i++) s->z[i] = rd(b + 76 + 4 * i);
    if (s->z[4] < 32u * w->nc || s->z[4] > (32u + 4u * SM_SQUAD_CAP) * w->nc) return SM_E_ARG;
    sizes(w, s->z[4], nlog, z);
    if (s->f4) {                                 /* (format 4: the open records' orders, sized as they come; w->nwin
                                                    from +118) */
        if (w->nwin > SM_WIN_OPEN_MAX) return SM_E_ARG;   /* (the size itself: PH_WINN, against the orders read) */
        if (s->keys && !w->nwin) return SM_E_ARG;          /* (+119 only with open records) */
        z[5] = s->z[5];
    }
    for (i = 0; i < 9; i++) { if (s->z[i] != z[i]) return SM_E_ARG; sum += z[i]; }
    if (rd(b + 8) != sum) return SM_E_ARG;
    s->log->n = nlog;
    w->lst_np = 0;                                              /* (the kept role lists: rebuilt by the next step) */
    w->level_base = swc_alloc(s->a, 4u * w->nkeys);             /* (as sm_init: the arena's first allocations) */
    w->level_youth = swc_alloc(s->a, 4u * w->nkeys);
    if (!w->level_base || !w->level_youth) return SM_E_NOMEM;
    s->left = s->z[4];
    return SM_OK;
}

__attribute__((noinline)) static int done(SmMkt *s)                                       /* the current phase's bytes are in: check, go on */
{
    SmWorld *w = s->w;
    SmClub *c = &w->cl[s->i];
    const uint8_t *b = s->b;
    void *rec[5] = { w, s->h, s->win + s->k, s->se, s->lg };
    SmWin *wk = s->win + s->k;
    uint32_t j;
    switch (s->ph) {
    case PH_HEAD:
        return head(s);
    case PH_CLH:
        if (c->n > SM_SQUAD_CAP || 32u + 4u * c->n > s->left) return SM_E_ARG;
        s->left -= 32u + 4u * c->n;
        for (j = c->n; j < SM_SQUAD_CAP; j++) c->players[j] = 0;
        return SM_OK;
    case PH_CLP:
        for (j = 0; j < c->n; j++) if (c->players[j] >= w->np) return SM_E_ARG;
        return SM_OK;
    case PH_WINH:                                /* (format 3: its 32 B, the rest 0 - g, grp, cset: the every-club
                                                    window; format 4: an open record, its order after the ones before) */
        if (!s->f4) for (j = SM_WIN_HEAD; j < SM_WIN_HEAD4; j++) s->b[j] = 0;
        pack(s->b, rec, f_win, NF(f_win), 1);
        wk->order = s->win->order + s->oo, wk->cap = s->win->cap, wk->need = s->win->need;
        wk->key = s->win->key ? s->win->key + s->oo : 0;
        s->oo = (uint16_t)(s->oo + wk->nbuy);
        return (s->f4 && b[0] != 1) || b[0] > 1 || b[1] > 1 || b[10] || b[11] || b[34] > 1 || b[35] || rd(b + 68)
               || s->oo > w->nc || wk->next > wk->nbuy || wk->nn > SM_NEED_MAX || wk->kn > wk->nn
               || (wk->nn && wk->kn == wk->nn) ? SM_E_ARG : SM_OK;
    case PH_WINK:                                /* (format 7: non-increasing - the record's order; older files or
                                                    none in the file: made from the order, nbuy - i) */
        if (!wk->key || wk->phase != 1) return SM_OK;
        for (j = 0; j < wk->nbuy; j++) {
            if (!s->keys) wk->key[j] = (uint32_t)(wk->nbuy - j);
            else if (j && wk->key[j] > wk->key[j - 1]) return SM_E_ARG;
        }
        return SM_OK;
    case PH_WINN:
        {   /* (the needs in use: the half-done buyer's, one record at most - sm_mkt_end checks that) */
            uint32_t i, nn = 0;
            for (i = 0; i < (s->f4 ? w->nwin : 1u); i++) if (s->win[i].nn > nn) nn = s->win[i].nn;
            for (j = 0; j < nn; j++)
                if (s->win->need[j].role >= SM_ROLES || (s->win->need[j].why & 0x7F) > SM_R_UPGRADE) return SM_E_ARG;
        }
        return s->f4 && SM_WIN_SAVE7(w->nwin, s->oo, w->nkeys, s->keys) != s->z[5] ? SM_E_ARG : SM_OK;
    case PH_SEH:
        pack(s->b, rec, f_se, NF(f_se), 1);
        return b[0] > 6 || b[1] > 1 || b[6] || b[7] || (s->se->grp != SM_SE_NATIVE && s->se->grp >= w->nco)
               || s->se->next > (b[0] == 6 ? w->nln : (uint32_t)w->nc + 1u) ? SM_E_ARG : SM_OK;   /* (6: kept loans) */
    case PH_LGH:
        pack(s->b, rec, f_lg, NF(f_lg), 1);
        if (b[0] > 1 || b[1] > 1 || b[2] || b[3] || b[6] || b[7] || s->lg->next > w->ndv) return SM_E_ARG;
        {   /* (countries < nco only; a country's leg 1 only after its leg 0; an open leg has countries) */
            uint32_t i, any = 0;
            for (i = 0; i < SM_MKT_NCO; i++) {
                uint32_t m = 1u << (i & 7u), x = (s->lg->cset[i >> 3] | s->lg->done[0][i >> 3] | s->lg->done[1][i >> 3]) & m;
                if (x && i >= w->nco) return SM_E_ARG;
                if ((s->lg->done[1][i >> 3] & m) && !(s->lg->done[0][i >> 3] & m)) return SM_E_ARG;
                any |= s->lg->cset[i >> 3] & m;
            }
            return b[0] && !any ? SM_E_ARG : SM_OK;
        }
    case PH_HTAIL:                               /* (the chain only: {u8 tag, u16 len, len bytes} to htail_len exactly;
                                                    broken -> the tail ignored, htail_bad, the market on) */
        if (s->hskip) { s->hskip = (uint16_t)(s->hskip - (s->hskip < 128u ? s->hskip : 128u)); return SM_OK; }
        if (!sm_htail_ok(s->h->htail, s->h->htail_len)) s->h->htail_len = 0, s->h->htail_bad = 1;
        return SM_OK;
    case PH_FNV:
        return rd(b) != s->fnv ? SM_E_ARG : SM_OK;
    default:
        return SM_OK;
    }
}

__attribute__((noinline)) static void next(SmMkt *s)                                      /* the phase after the current one */
{
    s->off = 0;
    if (s->ph == PH_CLH) { s->ph = PH_CLP; return; }
    if (s->ph == PH_CLP) { s->ph = ++s->i < s->w->nc ? PH_CLH : PH_WINH; goto win; }
    if (s->ph == PH_WINK && s->f4 && ++s->k < s->w->nwin) { s->ph = PH_WINH; return; }   /* (format 4: the next record) */
    if (s->ph == PH_HTAIL && s->hskip) return;                  /* (format 6: the next skipped chunk) */
    s->ph++;
    if (s->ph == PH_CLH && !s->w->nc) s->ph = PH_WINH;
win:
    if (s->ph == PH_WINH && s->f4 && !s->w->nwin) s->ph = PH_WINC;   /* (format 4, no open record) */
}

int sm_mkt_save(const SmWorld *w, const SmWin *win, const SmSeasonEnd *se, const SmLeague *lg, const SmMoves *log,
                const SmMktHost *h, SmPut put, void *ctx)
{   /* the reader's own phase sequence (region / next), the heads packed by the same tables */
    Out o = { put, ctx, 0x811C9DC5u, 0 };
    SmMkt s;
    uint32_t i, n, total = 132, clubs;
    uint8_t *p;
    if (!w || !win || !se || !lg || !log || !h || !put || w->open > 3 || !w->level_base || !w->level_youth
        || !win->order || !win->cap || !win->need || !se->smed || !lg->row || !lg->str || (log->n && !log->m)
        || (w->ngame && !w->game) || w->nwin > SM_WIN_OPEN_MAX || (w->nln && !w->ln) || h->htail_len > SM_MKT_HTAIL)
        return SM_E_ARG;
    for (i = 0, n = 0; i < w->nwin; i++) {       /* (row 13: the host's open records first, each with its order) */
        if (win[i].phase != 1 || !win[i].order || (win->key && !win[i].key)) return SM_E_ARG;
        n += win[i].nbuy;
    }
    for (i = 0; i < sizeof s; i++) ((uint8_t *)&s)[i] = 0;
    s.f4 = 4;
    s.keys = win->key && w->nwin;                /* (format 7: +119 - the host's keys, when it keeps them) */
    s.w = (SmWorld *)w, s.h = (SmMktHost *)h, s.win = (SmWin *)win, s.se = (SmSeasonEnd *)se, s.lg = (SmLeague *)lg;
    s.log = (SmMoves *)log;
    void *rec[5] = { s.w, s.h, s.win, s.se, s.lg };
    for (i = 0, clubs = 32u * w->nc; i < w->nc; i++) clubs += 4u * w->cl[i].n;
    sizes(w, clubs, log->n, s.z);
    s.z[5] = SM_WIN_SAVE7(w->nwin, n, w->nkeys, s.keys);
    for (i = 0; i < 9; i++) wr(s.b + 76 + 4 * i, s.z[i]), total += s.z[i];
    total += SM_GAME_REC * w->ngame + (uint32_t)sizeof(SmLoan) * w->nln + h->htail_len;
#ifdef SM_RED_NOHTAIL
    total -= h->htail_len;
#endif
    wr(s.b, MK_MAGIC), wr(s.b + 4, MK_FORMAT | SM_RULES_VERSION << 16), wr(s.b + 8, total), wr(s.b + 52, log->n);
    s.b[112] = SM_MKT_MODE_FULL;                                 /* (the form: the full state, MC 14/11) */
    s.b[116] = (uint8_t)w->ngame, s.b[117] = (uint8_t)(w->ngame >> 8), s.b[119] = s.keys;   /* (format 3: the game section's entries;
                                                                            +118 nwin: f_head) */
    pack(s.b, rec, f_head, NF(f_head), 0);
#ifdef SM_RED_NOHTAIL
    s.b[126] = s.b[127] = 0;
#endif
    for (s.ph = PH_HEAD; s.ph < PH_FNV; next(&s)) {
        if (s.ph == PH_WINH || s.ph == PH_SEH || s.ph == PH_LGH) {
            for (i = 0; i < SM_WIN_HEAD4; i++) s.b[i] = 0;
            rec[2] = s.win + s.k;
            pack(s.b, rec, s.ph == PH_WINH ? f_win : s.ph == PH_SEH ? f_se : f_lg,
                 s.ph == PH_WINH ? NF(f_win) : s.ph == PH_SEH ? NF(f_se) : NF(f_lg), 0);
        }
        p = region(&s, &n);
        out(&o, p, n);
    }
    wr(s.b, o.h);
    if (!o.err) o.err = o.put(o.ctx, s.b, 4);                  /* (the FNV itself is not hashed) */
    return o.err < 0 ? o.err : SM_OK;
}

int sm_mkt_begin(SmMkt *s, SmWorld *w, SmWin *win, SmSeasonEnd *se, SmLeague *lg, SmMoves *log, SmMktHost *h,
                 SwcArena *a)
{
    uint32_t i;
    if (!s) return SM_E_ARG;
    for (i = 0; i < sizeof *s; i++) ((uint8_t *)s)[i] = 0;
    s->ph = PH_BAD, s->err = SM_E_ARG;
    if (!w || !win || !se || !lg || !log || !h || !a || !w->pl || !w->nkeys || !win->order || !win->cap || !win->need || !se->smed
        || !lg->row || !lg->str || (!log->m && log->max))
        return SM_E_ARG;
    s->w = w, s->win = win, s->se = se, s->lg = lg, s->log = log, s->h = h, s->a = a;
    s->fnv = 0x811C9DC5u, s->ph = PH_HEAD, s->err = 0;
    return SM_OK;
}

int sm_mkt_feed(SmMkt *s, const uint8_t *p, uint32_t n)
{
    uint32_t k, m;
    uint8_t *d;
    int e;
    if (!s || s->ph == PH_BAD) return s ? s->err : SM_E_ARG;
    while (n) {
        if (s->ph == PH_DONE) { s->ph = PH_BAD; return s->err = SM_E_ARG; }    /* (bytes after the end) */
        d = region(s, &m);
        if (m > n) m = n;
        for (k = 0; k < m; k++) d[k] = p[k];
        if (s->ph != PH_FNV) s->fnv = swc_fnv1a_more(s->fnv, p, m);
        p += m, n -= m, s->off += m;
        while (s->ph != PH_DONE && (region(s, &m), !m)) {
            if ((e = done(s))) { s->ph = PH_BAD; return s->err = (int8_t)e; }
            next(s);
        }
    }
    return SM_OK;
}

int sm_mkt_end(SmMkt *s)
{
    SmWorld *w;
    uint32_t i, j, inclub = 0, sq = 0, ng = 0;
    if (!s || s->ph == PH_BAD) return s ? s->err : SM_E_ARG;
    w = s->w;
    if (s->ph != PH_DONE) goto bad;                             /* (a truncated file) */
    for (i = 0; i < w->ngame; i++) {                            /* the game-origin store (format 3): a pid once, below
                                                                   next_pid, a name; a player in the world flagged */
        const uint8_t *e = w->game + SM_GAME_REC * i;
        uint32_t pid = rd(e), lo = 0, hi = w->np, m;
        if (pid >= w->next_pid || !e[4 + 3]) goto bad;
        for (j = 0; j < i; j++) if (rd(w->game + SM_GAME_REC * j) == pid) goto bad;
        while (lo < hi) { m = (lo + hi) / 2; if (w->pl[m].pid < pid) lo = m + 1; else hi = m; }
        if (lo < w->np && w->pl[lo].pid == pid && w->pl[lo].club != SM_RETIRED) {
            if (!(w->pl[lo].flags & SM_F_GAME)) goto bad;
            ng++;
        }
    }
    if (!w->season || w->season > SM_SEASON_MAX) goto bad;     /* (loans 2b, deviation 1: a fa_since stays below the
                                                                   loan marks) */
    for (i = 0; i < w->np; i++)                                 /* (the raw marks: SM_FA_LOAN only at a club, nothing
                                                                   past SM_SEASON_MAX else - the pass below marks) */
        if (w->pl[i].fa_since > SM_SEASON_MAX && (w->pl[i].fa_since != SM_FA_LOAN || w->pl[i].club < 0)) goto bad;
    for (i = 0; i < w->nln; i++) {                              /* 4.3: the loans - clubs in range, two of them, the
                                                                   kind; a live one's player at the borrower, on loan,
                                                                   once (marked 0xFFFE till the players' pass) */
        const SmLoan *l = &w->ln[i];
        uint32_t lo = 0, hi = w->np, m;
        if (l->parent >= w->nc || l->borrower >= w->nc || l->parent == l->borrower || (l->kind & SM_LK_KIND) > SM_LOAN_RIGHT
            || (l->kind & SM_LK_VOID & (l->kind >> 2)) || !w->loans)
            goto bad;                            /* (VOID 32 and ARMED 128: never both) */
        if (l->kind & SM_LK_VOID) continue;
        while (lo < hi) { m = (lo + hi) / 2; if (w->pl[m].pid < SM_LN_PID(l)) lo = m + 1; else hi = m; }
        if (lo >= w->np || w->pl[lo].pid != SM_LN_PID(l) || w->pl[lo].club != (int32_t)l->borrower || w->pl[lo].fa_since != SM_FA_LOAN)
            goto bad;
        w->pl[lo].fa_since = SM_FA_LOAN - 1u;
    }
    for (i = 0; i < w->np; i++) {                               /* ascending ids below next_pid, fields in range */
        SmPlayer *p = &w->pl[i];
        if ((i && p->pid <= w->pl[i - 1].pid) || p->pid >= w->next_pid || p->role >= SM_ROLES || p->q > SM_Q_MAX16
            || p->club < SM_RETIRED || p->club >= (int32_t)w->nc)
            goto bad;
        inclub += p->club >= 0;
        if (p->fa_since == SM_FA_LOAN - 1u) p->fa_since = SM_FA_LOAN;   /* (4.3: on loan with his record) */
        else if (p->club >= 0 && p->fa_since == SM_FA_LOAN) goto bad;   /* (on loan with none, or two records) */
        ng -= p->club != SM_RETIRED && (p->flags & SM_F_GAME);  /* (every such player has his entry) */
    }
    for (i = 0; i < w->ndv; i++) w->dv[i].count = 0;
    for (i = 0; i < w->nc; i++) {                               /* each listed player is the club's; rc, dv counts */
        SmClub *c = &w->cl[i];
        for (j = 0; j < SM_ROLES; j++) c->rc[j] = 0;
        for (j = 0; j < c->n; j++) {
            const SmPlayer *p = &w->pl[c->players[j]];
            if (p->club != (int32_t)i) goto bad;
            c->rc[p->role]++;
        }
        sq += c->n;
        if (c->nplace > w->nc || ((c->place & SM_PLACE_MASK) && (c->place & SM_PLACE_MASK) >= c->nplace))
            goto bad;                                           /* (deviation 2: a place of its table) */
        if (c->lcountry != SM_NONE16 && c->div >= 0) {
            if (c->lcountry >= w->nco || (uint32_t)c->div >= w->co[c->lcountry].nd) goto bad;
            w->dv[w->co[c->lcountry].d0 + c->div].count++;
        }
    }
    if (!s->f4) w->nwin = s->win->phase == 1;    /* (format 3: one instance, the every-club window) */
    for (i = 0, j = 0; i < w->nwin; i++)         /* (open 3: exactly one record with a buyer half done) */
        if (s->win[i].nn) { j++; if (s->win[i].next >= s->win[i].nbuy) goto bad; }
    if (sq != inclub || ng || (w->open == 1 || w->open == 3 ? !w->nwin : !w->open && w->nwin)   /* (open 2: a season
                                                    end, with or without instances between buyers - row 13) */
        || (w->open == 3) != (j == 1) || j > 1
        || (w->open == 2) != (s->se->phase != 0) || w->lg_open != (s->lg->phase == 1))
        goto bad;
    return SM_OK;
bad:
    s->ph = PH_BAD;
    return s->err = SM_E_ARG;
}
