/* sm_week.c - the CPU transfer-window driver's schedule (5.0, Davide's P1 27/11; MC GO 30/11 Q-A..Q-E): one entry the
   host calls at every career week end (W) and at the native season end (N), the order of oracle_i.run_weeks(p1=True)
   exactly. The exe only reports the calendar: the week, the game's final tables and the next divisions at N.

   Groups (MC Q-A: windows from WINH alone, no CALE): a home's WINH bytes (SMW5 format 5: summer B, E, winter B, E as
   weeks of the year, 0xFF = never open) give its window of each kind; the homes with clubs whose (B, E) of one kind
   are equal form one group, its id g = the smallest of them (oracle_i.p1_plan). Placed in the career frame
   [S, S + 96) as cal.place (Q5 = B): E' = S + (E - S) mod 96, B' = E' - (E - B) mod 96, begun at the frame week
   fb = B' (or B' + 96 when B' < S: it opens in the frame's last weeks and stays open across the roll). No group
   table: an open instance's group is found again from its g's WINH bytes and its kind, its absolute weeks from its
   wno's begin season (wno = 2 x season + kind): b = 96 x (wno >> 1) + fb, e = b + (E - B) mod 96. So the plan is
   pure f(WINH, S) and SmDrv holds only the cursor (rebuilt at load: sm_drv_plan with the next week to run).

   A week t of career season s (T = 96 x s + t, t in [S, S + 96)), at its end, in this order (run_weeks, Q5):
   (2) the open instances in table order (= begin order = (b, g)) step to share(nbuy, T - b, e - b + 1) buyers,
       those with T >= e close (a close shifts the later ones down);
   (4) t < S + 95: the groups with fb = t + 1 begin, by g (and kind), wno = 2 x s + kind - none at fb = S in season 1
       (the career's first week: as oracle_i.run()).
   Before week S of every season the groups with fb = S begin (cursor 0: "week S - 1"). The native end (N): the weeks
   not run yet, then the season end of every league country (cset all, native 1, the host's tables and divisions),
   season + 1, then the next season's fb = S begins.
   (1) legs and (3) per-country ends are not here: under P1 the game plays its leagues and every country ends at N.

   Slices: each call does at most one costly piece - one window step of <= budget needs (never past a share boundary:
   a buyer costs >= 1 need, so budget <= the buyers left before it cannot pass it; a buyer half done gets nn - kn),
   one window close slice, one begin, one season-end slice - and returns SM_MORE while the target is not reached.
   d->ev says what the call did ('G' a begin, 'X' a close: kind, g, wno) for the host's log. */
#include "swosmarket.h"
#include "sm_rules.h"                    /* (SM_SE_FILL_MAX: a season-end slice's bound) */

/* MC 30/11 (S1 ack): a season-end slice of `budget` units appends at most max(budget, SM_SQUAD_CAP) + SM_SE_FILL_MAX
   moves (docs/market.md 5d): the exe's budget must keep that inside the moves buffer. Build: SM_SE_BUDGET; run time:
   the host's budget at every season-end slice of sm_week (SM_E_ARG past it, nothing changed). */
#define SM_SE_BUDGET_MAX (SM_MOVES_MAX - SM_SE_FILL_MAX)
typedef char sm_assert_sebudget[SM_SE_BUDGET + SM_SE_FILL_MAX <= SM_MOVES_MAX && SM_SQUAD_CAP <= SM_SE_BUDGET ? 1 : -1];

#define WK_DONE 97u                      /* d->wk: 0 = the season's fb = S begins, 1 + (t - S) = week t, 97: all run */

static int grp_bytes(const SmDrv *d, uint32_t h, uint32_t k, uint32_t *ln, uint32_t *fb)
{
    const uint8_t *e = d->winh + 4u * h + 2u * k;
    uint32_t e2, b2, S = d->S;
    if (e[0] == SM_WINH_NONE) return 0;
    *ln = (e[1] + 96u - e[0]) % 96u;
    e2 = S + (e[1] + 96u - S) % 96u;             /* E' in [S, S + 96) */
    b2 = e2 + 96u - *ln;                         /* (B' + 96: B' may be below S) */
    *fb = b2 >= S + 96u ? b2 - 96u : b2;         /* the frame week it begins at: B', or B' + 96 */
    return 1;
}

static int has_club(const SmDrv *d, uint32_t h)
{
    return (d->hset[h >> 3] >> (h & 7u)) & 1u;
}

int sm_drv_plan(SmDrv *d, const SmWorld *w, const uint8_t *winh, uint32_t nh, uint32_t S, uint32_t wk)
{
    uint32_t i;
    if (!d || !w || (!winh && nh) || nh > SM_MKT_NCO || S > 95u || wk > WK_DONE) return SM_E_ARG;
    for (i = 0; i < 4u * nh; i += 2) {            /* (a pair: both bytes weeks of the year, or both 0xFF) */
        if ((winh[i] == SM_WINH_NONE) != (winh[i + 1] == SM_WINH_NONE)) return SM_E_ARG;
        if (winh[i] != SM_WINH_NONE && (winh[i] > 95u || winh[i + 1] > 95u)) return SM_E_ARG;
    }
    for (i = 0; i < sizeof d->hset; i++) d->hset[i] = 0;
    for (i = 0; i < w->nc; i++) {
        uint32_t h = w->cl[i].home;
        if (h >= nh) return SM_E_ARG;             /* (a club's home without WINH bytes: the data do not match) */
        d->hset[h >> 3] |= (uint8_t)(1u << (h & 7u));
    }
    d->winh = winh, d->nh = (uint16_t)nh, d->S = (uint8_t)S, d->wk = (uint8_t)wk;
    d->st = 0, d->nat = 0, d->k = 0, d->ev = 0, d->ev_kind = 0, d->ev_g = 0, d->ev_wno = 0;
    return SM_OK;
}

/* the instance's absolute begin / end (b, e: 96 x season + frame week) from its g's WINH bytes */
static int win_be(const SmDrv *d, const SmWin *x, uint32_t *b, uint32_t *e)
{
    uint32_t ln, fb;
    if (x->g >= d->nh || !grp_bytes(d, x->g, x->kind, &ln, &fb)) return SM_E_STATE;
    *b = 96u * (x->wno >> 1) + fb;
    *e = *b + ln;
    return SM_OK;
}

/* the next group to begin at frame week fb from cursor k (= 2 x home + kind): its smallest home with clubs; -1 none */
static int32_t next_begin(const SmDrv *d, uint32_t fb, uint32_t k)
{
    for (; k < 2u * d->nh; k++) {
        uint32_t h = k >> 1, kind = k & 1u, ln, f, j;
        const uint8_t *e;
        if (!has_club(d, h) || !grp_bytes(d, h, kind, &ln, &f) || f != fb) continue;
        e = d->winh + 4u * h + 2u * kind;
        for (j = 0; j < h; j++)                   /* (h is g only if no smaller home with clubs has the same pair) */
            if (has_club(d, j) && d->winh[4u * j + 2u * kind] == e[0] && d->winh[4u * j + 2u * kind + 1u] == e[1]) break;
        if (j == h) return (int32_t)k;
    }
    return -1;
}

static int begin_one(SmWorld *w, SmDrv *d, SmWin *wt, uint32_t k, SwcArena *a)
{
    uint32_t h = k >> 1, kind = k & 1u, j, off = 0, n = w->nwin;
    uint8_t cset[SM_MKT_NCO / 8];
    SmWin *x = &wt[n];
    int r;
    for (j = 0; j < sizeof cset; j++) cset[j] = 0;
    for (j = h; j < d->nh; j++)                   /* the group's homes: the same pair of this kind */
        if (d->winh[4u * j + 2u * kind] == d->winh[4u * h + 2u * kind]
            && d->winh[4u * j + 2u * kind + 1u] == d->winh[4u * h + 2u * kind + 1u])
            cset[j >> 3] |= (uint8_t)(1u << (j & 7u));
    for (j = 0; j < n; j++) off += wt[j].nbuy;
    if (n) {                                      /* (the shared arrays: wt[0]'s; the orders packed in begin order) */
        x->order = wt[0].order + off, x->key = wt[0].key + off, x->cap = wt[0].cap, x->need = wt[0].need;
    }
    if (off > w->nc) return SM_E_STATE;
    r = sm_window_begin(w, x, (int)kind, 2u * w->season + kind, cset, h, a);
    if (r) return r;
    if (off + x->nbuy > w->nc) return SM_E_STATE;
    d->ev = 'G', d->ev_kind = (uint8_t)kind, d->ev_g = (uint16_t)h, d->ev_wno = x->wno;
    return SM_OK;
}

static void close_one(SmWorld *w, SmWin *wt, uint32_t k)
{   /* (the closed instance out of the table: the later ones and their packed orders shift down; w->nwin is the
       engine's count, already one less) */
    uint32_t j, n = w->nwin + 1u, nb = wt[k].nbuy, end = 0;
    uint16_t *o = wt[k].order;
    uint32_t *y = wt[k].key;
    for (j = k; j < n; j++) end += wt[j].nbuy;
    for (j = 0; j + nb < end; j++) o[j] = o[j + nb], y[j] = y[j + nb];
    for (j = k + 1u; j < n; j++) wt[j].order -= nb, wt[j].key -= nb;
    for (j = k; j + 1u < n; j++) wt[j] = wt[j + 1u];
    if (k + 1u == n && k) wt[k].order = wt[0].order, wt[k].key = wt[0].key;   /* (a free slot keeps valid shared
                                                                                 pointers) */
}

#ifndef SM_RED_SEQ
/* item 68: instance j's buyer i before instance k's buyer m in the joint order - (-key, club, table index) */
static int head_before(const SmWin *wt, uint32_t j, uint32_t i, uint32_t k, uint32_t m)
{
    uint32_t a = wt[j].key[i], b = wt[k].key[m];
    if (a != b) return a > b;
    if (wt[j].order[i] != wt[k].order[m]) return wt[j].order[i] < wt[k].order[m];
    return j < k;
}
#endif

int sm_week(SmWorld *w, SmDrv *d, SmWin *wt, SmSeasonEnd *se, uint32_t T, int native, const SmTable *t, uint32_t nt,
            const uint16_t *divs, uint32_t budget, SmMoves *out, SwcArena *a)
{
    uint32_t S, tw, target;
    int r;
    if (!w || !d || !wt || !out || !a || (native && !se) || native < 0 || native > 1 || (!native && d->nat)) return SM_E_ARG;
    if (!wt[0].order || !wt[0].key || !wt[0].cap || !wt[0].need || w->nwin > SM_WIN_OPEN_MAX) return SM_E_ARG;
    S = d->S;
#ifndef SM_RED_BGUARD
    if (d->nat != 1) {                            /* MC 119: every open instance begun by the cursor's week TT (by TT + 1
                                                     in its begins, st 1): one begun later (a cursor set back past its
                                                     begin - a save's plan without its floor) would wrap share()'s T - b;
                                                     SM_E_STATE, nothing written */
        uint32_t j, b, e, TT = 96u * w->season + S + (d->wk < WK_DONE ? d->wk : 96u) - 1u + (d->st == 1u);
        for (j = 0; j < w->nwin; j++)
            if ((r = win_be(d, &wt[j], &b, &e)) || b > TT) return r ? r : SM_E_STATE;
    }
#endif
    d->ev = 0;
    if (!native) {                                /* (the target week: 1 + (t - S); a week already run: nothing) */
        if (T < 96u * w->season + S || T > 96u * w->season + S + 95u) return SM_E_ARG;
        target = T - 96u * w->season - S + 1u;
    } else target = d->nat == 2 ? 0u : WK_DONE;  /* (after the end: the next season's fb = S begins only) */
    if (d->nat == 1) goto native_end;
    while (d->wk <= target && d->wk < WK_DONE) {
        tw = S + d->wk - 1u;                      /* (the frame week; wk 0: "S - 1", the begins only) */
#ifdef SM_RED_SEQ
        if (d->st == 0) {                         /* (red twin, item 68: the old order - instance after instance in table
                                                     order, each to its share, a close in its place) */
            uint32_t TT = 96u * w->season + tw;
            if (!d->wk) d->k = w->nwin;
            while (d->k < w->nwin) {
                SmWin *x = &wt[d->k];
                uint32_t b, e, up, lim;
                if ((r = win_be(d, x, &b, &e))) return r;
                if (TT < e) {
                    up = (x->nbuy * (TT - b + 1u) + (e - b + 1u) - 1u) / (e - b + 1u);
                    if (x->next >= up && !x->nn) { d->k++; continue; }
                    lim = x->nn ? (uint32_t)(x->nn - x->kn) : up - x->next;
                    if (budget && budget < lim) lim = budget;
                    r = sm_window_step(w, x, lim, out, a);
                    return r < 0 ? r : SM_MORE;
                }
                r = sm_window_step(w, x, budget, out, a);
                if (r) return r;
                d->ev = 'X', d->ev_kind = x->kind, d->ev_g = x->g, d->ev_wno = x->wno;
                close_one(w, wt, d->k);
                return SM_MORE;
            }
            d->st = 1, d->k = 0;
        }
#else
        if (d->st == 0 && !d->wk) d->st = 1, d->k = 0;   /* (wk 0: "S - 1", the begins only) */
        if (d->st == 0) {                         /* (2) the due buyers of every open instance, ONE joint order */
            uint32_t TT = 96u * w->season + tw, j, best = 0, nh = 0, run;
            uint32_t up[SM_WIN_OPEN_MAX];
            for (j = 0; j < w->nwin; j++) {       /* (each instance's due buyers by its own window: share, all at e) */
                uint32_t b, e;
                SmWin *x = &wt[j];
                if ((r = win_be(d, x, &b, &e))) return r;
                if (TT >= e) up[j] = x->nbuy;
#ifndef SM_RED_SHARE
                else up[j] = (x->nbuy * (TT - b + 1u) + (e - b + 1u) - 1u) / (e - b + 1u);   /* share(nbuy, T - b, W) */
#else
                else up[j] = (x->nbuy * (TT - b + 1u)) / (e - b + 1u);   /* (red twin: the share rounded down) */
#endif
                if (x->nn) { best = j, nh = 1; break; }   /* (a buyer half done: his turn ends first - he was the head) */
                if (x->next >= up[j]) continue;
                if (!nh || head_before(wt, j, x->next, best, wt[best].next)) best = j;
                nh++;
            }
            if (nh) {                             /* MC 01/12 item 68: the head of heads by (-key, club, table order);
                                                     a slice runs it and the instance's next due buyers still before
                                                     every other head (budget in needs: >= 1 a buyer, so <= run of them) */
                SmWin *x = &wt[best];
                uint32_t lim;
                if (x->nn) lim = (uint32_t)(x->nn - x->kn);
                else {
                    for (run = 1; x->next + run < up[best]; run++) {
                        for (j = 0; j < w->nwin; j++)
                            if (j != best && wt[j].next < up[j] && head_before(wt, j, wt[j].next, best, x->next + run)) break;
                        if (j < w->nwin) break;
                    }
                    lim = run;
                }
                if (budget && budget < lim) lim = budget;
                r = sm_window_step(w, x, lim, out, a);
                return r < 0 ? r : SM_MORE;
            }
            d->st = 2, d->k = 0;
        }
        if (d->st == 2) {                         /* (2') the instances at their end close, in table order = (b, g) */
            while (d->k < w->nwin) {
                SmWin *x = &wt[d->k];
                uint32_t b, e;
                if ((r = win_be(d, x, &b, &e))) return r;
                if (96u * w->season + tw < e) { d->k++; continue; }
                r = sm_window_step(w, x, budget, out, a);
                if (r) return r;                  /* (SM_MORE: the close goes on - its fills; < 0 an error) */
                d->ev = 'X', d->ev_kind = x->kind, d->ev_g = x->g, d->ev_wno = x->wno;
                close_one(w, wt, d->k);           /* (d->k: the next instance shifted into it) */
                return SM_MORE;
            }
            d->st = 1, d->k = 0;
        }
#endif
        if (d->wk < WK_DONE - 1u) {               /* (4) the next week's begins (none after the frame's last week) */
            uint32_t fb = tw + 1u;
            int32_t k = (w->season == 1u && fb == S) ? -1 : next_begin(d, fb, d->k);
            if (k >= 0) {
                if ((r = begin_one(w, d, wt, (uint32_t)k, a))) return r;
                d->k = (uint16_t)(k + 1);
                return SM_MORE;
            }
        }
        d->st = 0, d->k = 0, d->wk++;
    }
    if (!native) return SM_OK;
    if (d->nat == 2) { d->nat = 0; return SM_OK; }   /* (N done: the season ended, the new season's begins run) */
    {                                             /* N: every league country ends, the host's tables and divisions */
        uint8_t cset[SM_MKT_NCO / 8];
        uint32_t i;
        for (i = 0; i < sizeof cset; i++) cset[i] = 0;
        for (i = 0; i < w->nco; i++) cset[i >> 3] |= (uint8_t)(1u << (i & 7u));
        if ((r = sm_season_end_begin(w, se, t, nt, cset, w->season, 1, divs, a))) return r;
        d->nat = 1;
        return SM_MORE;
    }
native_end:
    if (!budget || budget > SM_SE_BUDGET_MAX) return SM_E_ARG;   /* (the bound: before any change) */
    r = sm_season_end_step(w, se, budget, out, a);
    if (r) return r;                              /* (SM_MORE, or an error) */
    d->st = 0, d->k = 0, d->wk = 0, d->nat = 2;   /* (season + 1: the next season's fb = S begins, then SM_OK) */
    return SM_MORE;
}
