/* The market module's host test runner: loads a world snapshot (world.smw) and the driver's final tables
   (tables-*.smt), both written by the Mod's tools/cpumarket/smw.py from oracle v3i, plays oracle_i.run()'s order
   (init; per season: the summer window from season 2, the winter window, the season end) and writes the moves TSV and
   the trace TSV in oracle_i's format, for tests/market/check.sh to diff against the goldens.

   The host keeps every record ever made (all[], by pid): the trace hashes it, retired players included, as the
   oracle does. By default the engine keeps its role lists (SmWorld.lst) and the host compacts after every season
   end (sm_compact); SM_RUN_PLAIN=1: neither (the lists rebuilt in every window, the retired records left in pl).

   sm_run WORLD.smw TABLES.smt PROFILE(realistic|calm) SEED MOVES.tsv TRACE.tsv [SEASONS] */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "swosmarket.h"

static unsigned char *buf;
static size_t blen, bpos;

static void die(const char *m) { fprintf(stderr, "sm_run: %s\n", m); exit(2); }
static unsigned char *slurp(const char *fn, size_t *n)
{
    FILE *f = fopen(fn, "rb");
    unsigned char *b;
    long l;
    if (!f) die(fn);
    fseek(f, 0, SEEK_END); l = ftell(f); fseek(f, 0, SEEK_SET);
    b = malloc((size_t)l + 1);
    if (!b || fread(b, 1, (size_t)l, f) != (size_t)l) die(fn);
    fclose(f);
    *n = (size_t)l;
    return b;
}
static uint32_t u8(void) { if (bpos + 1 > blen) die("short file"); return buf[bpos++]; }
static uint32_t u16(void) { uint32_t x = u8(); return x | u8() << 8; }
static uint32_t u32(void) { uint32_t x = u16(); return x | u16() << 16; }
static int32_t i16(void) { return (int16_t)u16(); }

static SmPlayer *all;
static uint32_t nall, capall;

static void keep(const SmWorld *w)               /* the host's copy of every record, by pid */
{
    uint32_t i;
    if (w->next_pid > capall) {
        capall = w->next_pid * 2;
        all = realloc(all, capall * sizeof *all);
        if (!all) die("memory");
    }
    for (i = 0; i < w->np; i++) all[w->pl[i].pid] = w->pl[i];
    nall = w->next_pid;
}

static void trace(FILE *f, const char *step, uint32_t season, uint32_t k, const SmWorld *w)
{
    uint32_t hp, hc;
    SmWorld v = *w;
    keep(w);
    v.pl = all; v.np = nall;
    sm_hash(&v, &hp, &hc);
    fprintf(f, "%s\t%u\t%u\t%08x\t%08x\n", step, season, k, hp, hc);
}

static void moves(FILE *f, const SmMoves *m)
{
    uint32_t i;
    for (i = 0; i < m->n; i++) {
        const SmMove *x = &m->m[i];
        fprintf(f, "%u\t%s\t%s\t%u\t%d\t%d\t%d\n", x->season, sm_kind_names[x->kind], sm_reason_names[x->reason], x->pid,
                x->from, x->to, x->price);
    }
}

static void check(int e, const char *what)
{
    if (e) { fprintf(stderr, "sm_run: %s failed: %d\n", what, e); exit(1); }
}

/* SM_RUN_DUMP=S:DIR: the engine's state before season S's summer window (DIR/STATE.BIN: tests/market/dos reads it,
   little-endian i386 layouts) and what its summer window, winter window and season end must give (DIR/EXPECT.TXT:
   step, moves, the engine's own two hashes) */
static uint32_t dump_s;
static FILE *expect;

static void put(FILE *f, const void *p, size_t n)
{
    static const unsigned char z[4] = {0, 0, 0, 0};
    if (n && fwrite(p, 1, n, f) != n) die("dump");
    if (n % 4) fwrite(z, 1, 4 - n % 4, f);
}
static void put32(FILE *f, uint32_t x) { put(f, &x, 4); }

static void dump(const SmWorld *w, const char *dir, uint32_t s, const SmTable *t, uint32_t nt)
{
    char fn[1024];
    FILE *f;
    uint32_t i, r;
    snprintf(fn, sizeof fn, "%s/STATE.BIN", dir);
    if (!(f = fopen(fn, "wb"))) die(fn);
    put(f, "SMB1", 4);
    put32(f, sizeof(SmPlayer)); put32(f, sizeof(SmClub)); put32(f, sizeof(SmCountry)); put32(f, sizeof(SmLevel));
    put32(f, sizeof(SmDiv));
    put32(f, w->np); put32(f, w->nc); put32(f, w->nco); put32(f, w->nlv); put32(f, w->ndv); put32(f, w->nkeys);
    put32(f, w->start_year); put32(f, w->next_pid); put32(f, (uint32_t)w->seed); put32(f, (uint32_t)(w->seed >> 32));
    put32(f, w->season); put32(f, w->profile); put32(f, (uint32_t)w->q0); put32(f, (uint32_t)w->drift);
    put32(f, (uint32_t)w->base_min);
    for (r = 0; r < SM_ROLES; r++) put32(f, w->nl[r]);
    put32(f, w->lst_np); put32(f, s); put32(f, nt);
    put(f, w->pl, w->np * sizeof *w->pl);
    put(f, w->cl, w->nc * sizeof *w->cl);
    put(f, w->co, w->nco * sizeof *w->co);
    put(f, w->lv, w->nlv * sizeof *w->lv);
    put(f, w->dv, w->ndv * sizeof *w->dv);
    put(f, w->level_base, w->nkeys * 4u);
    put(f, w->level_youth, w->nkeys * 4u);
    put(f, w->lst, w->lst_np == w->np && w->lst ? w->np * 4u : 0);
    for (i = 0; i < nt; i++) {
        uint16_t h[4];
        h[0] = t[i].country; h[1] = t[i].local; h[2] = t[i].n; h[3] = 0;
        put(f, h, 8);
        put(f, t[i].rows, 6u * t[i].n);
    }
    fclose(f);
    snprintf(fn, sizeof fn, "%s/EXPECT.TXT", dir);
    if (!(expect = fopen(fn, "w"))) die(fn);
}

/* one call; SM_RUN_FULLTEST=1: first the same call with one free record too few, which must return SM_E_FULL and
   leave the world (both hashes, np, season), the moves and the arena as they were */
static int full_test, plain;
static uint32_t nfull, npmax, dropped, roommax[2];
static double tmax[3];

static int call(SmWorld *w, int what, uint32_t s, const SmTable *t, uint32_t nt, SmMoves *mv, SwcArena *a)
{
    mv->n = 0;
    return what == 2 ? sm_season_end(w, t, nt, mv, a) : sm_window(w, what, 2 * s + (uint32_t)what, mv, a);
}

static void step(SmWorld *w, int what, uint32_t s, const SmTable *t, uint32_t nt, SmMoves *mv, SwcArena *a)
{
    static const char *const name[3] = { "summer window", "winter window", "season end" };
    clock_t t0;
    double ms;
    uint32_t room = sm_room(w, what), np0 = w->np;
    if (room > roommax[what == 2]) roommax[what == 2] = room;
    if (full_test && room) {
        uint32_t cap = w->cap, hp, hc, hp2, hc2, np = w->np, season = w->season, used = a->used, nx = w->next_pid;
        uint32_t lnp = w->lst_np;
        int e;
        sm_hash(w, &hp, &hc);
        w->cap = w->np + room - 1;
        e = call(w, what, s, t, nt, mv, a);
        sm_hash(w, &hp2, &hc2);
        if (e != SM_E_FULL || hp2 != hp || hc2 != hc || w->np != np || w->season != season || mv->n || a->used != used ||
            w->next_pid != nx || w->lst_np != lnp) {
            fprintf(stderr, "sm_run: %s, season %u, cap one short: %d (SM_E_FULL wanted), or the state changed\n",
                    name[what], s, e);
            exit(1);
        }
        w->cap = cap;
        nfull++;
    }
    t0 = clock();
    check(call(w, what, s, t, nt, mv, a), name[what]);
    ms = (double)(clock() - t0) * 1000.0 / CLOCKS_PER_SEC;
    if (ms > tmax[what]) tmax[what] = ms;
    if (getenv("SM_RUN_TIMES")) fprintf(stderr, "time %s %u %.1f ms np %u moves %u\n", name[what], s, ms, w->np, mv->n);
    if (w->np - np0 > room) {                    /* sm_room's promise: never more new records than it said */
        fprintf(stderr, "sm_run: %s, season %u: %u new records, sm_room said %u\n", name[what], s, w->np - np0, room);
        exit(1);
    }
    if (expect && s == dump_s) {
        uint32_t hp, hc;
        static const char *const tag[3] = { "summer", "winter", "season-end" };
        sm_hash(w, &hp, &hc);
        fprintf(expect, "%s %u %08x %08x\n", tag[what], mv->n, hp, hc);
        if (what == 2) { fclose(expect); expect = 0; }
    }
    if (w->np > npmax) npmax = w->np;
    if (what == 2 && !plain) { keep(w); dropped += sm_compact(w); }
}

int main(int argc, char **argv)
{
    SmWorld w;
    SwcArena a;
    SmMoves mv;
    FILE *fm, *ft;
    uint32_t np, nc, nco, ndv, i, j, s, seasons, nseas;
    SmTable **tabs;
    uint32_t *ntab;
    uint16_t *rows;
    size_t nrows = 0, tlen;
    unsigned char *tb;
    int profile;
    uint64_t seed;
    if (argc < 7) die("usage: sm_run WORLD.smw TABLES.smt realistic|calm SEED MOVES.tsv TRACE.tsv [SEASONS]");
    profile = !strcmp(argv[3], "realistic") ? 0 : !strcmp(argv[3], "calm") ? 1 : -1;
    if (profile < 0) die("profile");
    seed = strtoull(argv[4], 0, 10);
    memset(&w, 0, sizeof w);

    buf = slurp(argv[1], &blen); bpos = 0;
    if (blen < 4 || memcmp(buf, "SMW1", 4)) die("not SMW1");
    bpos = 4;
    if (u32() != 1) die("SMW version");
    np = u32(); nc = u32(); nco = u16(); ndv = u16(); w.nkeys = (uint16_t)u16(); (void)u16(); w.start_year = (uint16_t)u16();
    nseas = argc > 7 ? (uint32_t)atoi(argv[7]) : 0;
    w.cap = np + 4096u + 8u * nc * (nseas ? nseas : 40u);     /* (youngsters <= 3 a club a season + fillers) */
    w.pl = calloc(w.cap, sizeof *w.pl);
    w.cl = calloc(nc, sizeof *w.cl);
    w.co = calloc(nco ? nco : 1, sizeof *w.co);
    w.dv = calloc(ndv ? ndv : 1, sizeof *w.dv);
    w.lv = calloc(ndv ? ndv : 1, sizeof *w.lv);
    if (!w.pl || !w.cl || !w.co || !w.dv || !w.lv) die("memory");
    w.np = np; w.nc = (uint16_t)nc; w.nco = (uint16_t)nco; w.ndv = (uint16_t)ndv;
    for (i = 0; i < nco; i++) {
        SmCountry *co = &w.co[i];
        co->d0 = (uint16_t)u16(); co->nd = (uint16_t)u16(); co->nl = (uint16_t)u16(); co->l0 = w.nlv;
        for (j = 0; j < co->nl; j++) {
            SmLevel *lv = &w.lv[w.nlv++];
            lv->d0 = (uint16_t)u16(); lv->nd = (uint16_t)u16(); lv->key = (uint16_t)u16();
        }
    }
    for (i = 0; i < ndv; i++) {
        SmDiv *d = &w.dv[i];
        d->country = (uint16_t)u16(); d->local = (uint16_t)u16(); d->promoted = (uint8_t)u8(); d->relegated = (uint8_t)u8();
        d->size = (uint16_t)u16();
    }
    for (i = 0; i < nc; i++) {
        SmClub *c = &w.cl[i];
        uint32_t n;
        c->home = (uint16_t)u16(); c->lcountry = (uint16_t)u16(); c->div = (int16_t)i16(); c->level = (uint16_t)u16();
        n = u16();
        if (n > SM_SQUAD_MAX) die("squad over SM_SQUAD_MAX");
        c->n = (uint8_t)n;
        for (j = 0; j < n; j++) c->players[j] = u32();
        if (c->lcountry != SM_NONE16 && c->div >= 0) w.dv[w.co[c->lcountry].d0 + c->div].count++;
    }
    for (i = 0; i < np; i++) {
        SmPlayer *p = &w.pl[i];
        p->role = (uint8_t)u8(); p->nat = (uint16_t)u16(); p->born = (uint16_t)u16(); p->q = (uint16_t)u16();
        p->club = (int16_t)i16(); p->pid = i;
    }
    for (i = 0; i < nc; i++) for (j = 0; j < w.cl[i].n; j++) w.cl[i].rc[w.pl[w.cl[i].players[j]].role]++;
    if (bpos != blen) die("trailing bytes in the world");

    tb = slurp(argv[2], &tlen); buf = tb; blen = tlen; bpos = 0;
    if (blen < 4 || memcmp(buf, "SMT1", 4)) die("not SMT1");
    bpos = 4;
    seasons = u16();
    if (nseas && nseas < seasons) seasons = nseas;
    tabs = calloc(seasons, sizeof *tabs);
    ntab = calloc(seasons, sizeof *ntab);
    rows = malloc(tlen);
    if (!tabs || !ntab || !rows) die("memory");
    for (s = 0; s < seasons; s++) {
        ntab[s] = u16();
        tabs[s] = calloc(ntab[s] ? ntab[s] : 1, sizeof **tabs);
        for (i = 0; i < ntab[s]; i++) {
            SmTable *t = &tabs[s][i];
            t->country = (uint16_t)u16(); t->local = (uint16_t)u16(); t->n = (uint16_t)u16();
            t->rows = rows + nrows;
            for (j = 0; j < 3u * t->n; j++) rows[nrows++] = (uint16_t)u16();
        }
    }

    a.size = 64u << 20;
    a.base = malloc(a.size);
    if (!a.base || swc_init(&a, a.base, a.size)) die("arena");
    mv.max = 1u << 20;
    mv.m = malloc(mv.max * sizeof *mv.m);
    fm = fopen(argv[5], "w"); ft = fopen(argv[6], "w");
    if (!mv.m || !fm || !ft) die("output");

    full_test = getenv("SM_RUN_FULLTEST") && *getenv("SM_RUN_FULLTEST") == '1';
    plain = getenv("SM_RUN_PLAIN") && *getenv("SM_RUN_PLAIN") == '1';
    if (getenv("SM_RUN_DUMP")) {
        dump_s = (uint32_t)atoi(getenv("SM_RUN_DUMP"));
        if (!strchr(getenv("SM_RUN_DUMP"), ':') || dump_s < 2) die("SM_RUN_DUMP=S:DIR (S >= 2)");
    }
    w.next_pid = w.np;
    if (!plain && !(w.lst = calloc(w.cap, sizeof *w.lst))) die("memory");
    check(sm_init(&w, seed, (uint8_t)profile, &a), "sm_init");
    trace(ft, "init", 1, 0, &w);
    for (s = 1; s <= seasons; s++) {
        if (s == dump_s) dump(&w, strchr(getenv("SM_RUN_DUMP"), ':') + 1, s, tabs[s - 1], ntab[s - 1]);
        if (s > 1) {
            step(&w, 0, s, 0, 0, &mv, &a);
            moves(fm, &mv); trace(ft, "summer", s, mv.n, &w);
        }
        step(&w, 1, s, 0, 0, &mv, &a);
        moves(fm, &mv); trace(ft, "winter", s, mv.n, &w);
        step(&w, 2, s, tabs[s - 1], ntab[s - 1], &mv, &a);
        moves(fm, &mv); trace(ft, "season-end", s, mv.n, &w);
    }
    fclose(fm); fclose(ft);
    fprintf(stderr, "sm_run: %u seasons, %u ids, np max %u%s, arena peak %u B, summer window max %.1f ms", seasons,
            w.next_pid, npmax, plain ? " (plain)" : "", a.peak, tmax[0]);
    if (full_test) fprintf(stderr, ", %u SM_E_FULL calls kept the state (room max: window %u, season end %u)", nfull,
                           roommax[0], roommax[1]);
    fprintf(stderr, "\n");
    return 0;
}
