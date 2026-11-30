/* The market on a 486: one season of the real world (a summer window, a winter window, a season end) from the state
   sm_run dumped (SM_RUN_DUMP=S:DIR -> STATE.BIN, EXPECT.TXT), in 32-bit flat protected mode under DOS (loader.asm),
   timed by the PIT at 1 kHz. Writes "step moves hash_players hash_clubs ms" lines to the loader's buffer, which it saves:
   the same three lines as EXPECT.TXT plus the time, so the run checks the i486 code as well as timing it.
   Freestanding, the market's own i486 objects; nothing from a library. */
#include "swosmarket.h"

#define STATE    ((uint8_t *)0x600000)
#define HEAP     ((uint8_t *)0xA00000)
#define HEAP_END ((uint8_t *)0x2000000)

extern uint32_t result_lin;                      /* entry.S: the loader's buffer (4 KB) */
volatile uint32_t ticks;                         /* isr_tick (entry.S): 1 ms */
extern void isr_tick(void), isr_m(void), isr_s(void), isr_fault(void);

/* the compiler may call these for a copy or a clear; byte loops through volatile pointers it cannot turn back into
   calls */
void *memcpy(void *d, const void *s, unsigned n)
{
    volatile uint8_t *x = d;
    const volatile uint8_t *y = s;
    while (n--) *x++ = *y++;
    return d;
}
void *memset(void *d, int c, unsigned n)
{
    volatile uint8_t *x = d;
    while (n--) *x++ = (uint8_t)c;
    return d;
}

static inline void outb(uint16_t port, uint8_t v) { __asm__ volatile("outb %0, %1" : : "a"(v), "Nd"(port)); }
static inline uint8_t inb(uint16_t port) { uint8_t v; __asm__ volatile("inb %1, %0" : "=a"(v) : "Nd"(port)); return v; }

static char *out;
static void put_s(const char *s) { while (*s) *out++ = *s++; }
static void put_u(uint32_t x) { char b[12]; int n = 0; do b[n++] = (char)('0' + x % 10); while (x /= 10); while (n) *out++ = b[--n]; }
static void put_x(uint32_t x) { int i; for (i = 28; i >= 0; i -= 4) *out++ = "0123456789abcdef"[(x >> i) & 15]; }
static void fail(const char *m, int e) { put_s("error "); put_s(m); put_s(" "); put_u((uint32_t)-e); put_s("\n"); }

static uint32_t at;
static uint32_t rd(void) { uint32_t x = *(uint32_t *)(STATE + at); at += 4; return x; }
static void *take(uint32_t n) { void *p = STATE + at; at += (n + 3) & ~3u; return p; }

typedef struct { uint16_t lo, sel; uint8_t zero, type; uint16_t hi; } Gate;
static Gate idt[256];
static struct __attribute__((packed)) { uint16_t lim; uint32_t base; } idtr;

static void pic(uint8_t base_m, uint8_t base_s, uint8_t mask_m, uint8_t mask_s)
{
    outb(0x20, 0x11); outb(0xA0, 0x11); outb(0x21, base_m); outb(0xA1, base_s);
    outb(0x21, 4); outb(0xA1, 2); outb(0x21, 1); outb(0xA1, 1); outb(0x21, mask_m); outb(0xA1, mask_s);
}

static void pit(uint16_t div) { outb(0x43, 0x36); outb(0x40, (uint8_t)div); outb(0x40, (uint8_t)(div >> 8)); }

static void step(const char *tag, int e, const SmWorld *w, const SmMoves *mv, uint32_t t0)
{
    uint32_t hp, hc, ms = ticks - t0;
    if (e) { fail(tag, e); return; }
    sm_hash(w, &hp, &hc);
    put_s(tag); put_s(" "); put_u(mv->n); put_s(" "); put_x(hp); put_s(" "); put_x(hc); put_s(" "); put_u(ms);
    put_s(" ms\n");
}

/* every step again from the same state, in slices of each budget: the begin, the slowest slice, the total; the
   moves and hashes must be the one call's (run.sh) */
__attribute__((unused)) static const uint32_t WBUD[] = {1, 16, 32, 64, 128};
static const uint32_t SBUD[] = {256, 1024, 4096, 8192, 16384};
static SmWorld snap_w;
static SmPlayer *snap_pl;
static SmClub *snap_cl;
static uint32_t *snap_lst;
static uint8_t snap_c6[SM_MKT_NCO];               /* (C6: the countries' last ends change at the season end) */

static void snap(const SmWorld *w)
{
    snap_w = *w;
    memcpy(snap_pl, w->pl, w->np * sizeof(SmPlayer));
    memcpy(snap_cl, w->cl, w->nc * sizeof(SmClub));
    if (w->lst && w->lst_np == w->np) memcpy(snap_lst, w->lst, w->np * 4u);
    memcpy(snap_c6, w->c6, w->nco);
}

static void restore(SmWorld *w)
{
    *w = snap_w;
    memcpy(w->pl, snap_pl, w->np * sizeof(SmPlayer));
    memcpy(w->cl, snap_cl, w->nc * sizeof(SmClub));
    if (w->lst && w->lst_np == w->np) memcpy(w->lst, snap_lst, w->np * 4u);
    memcpy(w->c6, snap_c6, w->nco);
}

static void sliced(const char *tag, SmWorld *w, int what, uint32_t b, uint32_t wno, const SmTable *t, uint32_t nt,
                   SmWin *win, SmSeasonEnd *se, SmMoves *mv, SwcArena *a)
{
    uint32_t hp, hc, t0, t1, tb, tmax = 0, n = 0, tall, bt = 0, btmax = 0, bnext = 0;
    int e;
    restore(w);
    mv->n = 0;
    t0 = ticks;
    e = what == 2 ? sm_season_end_begin(w, se, t, nt, 0, w->season, 1, 0, a) : sm_window_begin(w, win, what, wno, 0, 0, a);
    tb = ticks - t0;
    while (!e) {
        t1 = ticks;
        e = what == 2 ? sm_season_end_step(w, se, b, mv, a) : sm_window_step(w, win, b, mv, a);
        t1 = ticks - t1;
        if (t1 > tmax) tmax = t1;
        n++;
        if (what < 2 && bnext < win->nbuy) {     /* (item 3b: a buyer's slices summed - after his first need, the
                                                    rest is the host's key press, budget nn - kn; not the fills) */
            bt += t1;
            if (win->next != bnext) { if (bt > btmax) btmax = bt; bt = 0; bnext = win->next; }
        }
        if (e == SM_MORE) e = 0; else break;
    }
    tall = ticks - t0;
    if (e) { fail("slices", e); return; }
    sm_hash(w, &hp, &hc);
    put_s("slices "); put_s(tag); put_s(" "); put_u(b); put_s(" "); put_u(mv->n); put_s(" "); put_x(hp); put_s(" ");
    put_x(hc); put_s(" begin "); put_u(tb); put_s(" ms, "); put_u(n); put_s(" slices, slowest "); put_u(tmax);
    put_s(" ms, total "); put_u(tall); put_s(" ms");
    if (what < 2 && b == 1) { put_s(", a whole buyer at most "); put_u(btmax); put_s(" ms"); }
    put_s("\n");
}

/* the league driver on every division (both legs, then the tables) after the season end, in slices of b matches
   (0: one call): "league matches hash(rows) tables ms" or the slices line - the begins (the strengths), the slowest
   step, the tables, the total */
static const uint32_t LBUD[] = {256, 1024, 4096, 8192, 16384};
static void league(SmWorld *w, SmLeague *L, uint32_t b, SmTable *t, uint16_t *rows, SwcArena *a)
{
    uint32_t t0 = ticks, t1, tb = 0, tmax = 0, n = 0, tt, nt = 0, i, h = 2166136261u, nm = 0;
    int e = 0, leg;
    for (leg = 0; leg < 2 && !e; leg++) {
        t1 = ticks;
        e = sm_league_begin(w, L, leg, 0);
        t1 = ticks - t1;
        if (t1 > tb) tb = t1;
        while (!e) {
            t1 = ticks;
            e = sm_league_step(w, L, b, a);
            t1 = ticks - t1;
            if (t1 > tmax) tmax = t1;
            n++;
            if (e == SM_MORE) e = 0; else break;
        }
    }
    tt = ticks;
    if (!e) e = sm_league_tables(w, L, 0, t, rows, &nt, a);
    tt = ticks - tt;
    if (e) { fail("league", e); return; }
    for (i = 0; i < nt; i++) { h = swc_fnv1a_more(h, t[i].rows, 6u * t[i].n); nm += (uint32_t)t[i].n * (t[i].n - 1u); }
    if (b) { put_s("slices league "); put_u(b); put_s(" "); }
    else put_s("league ");
    put_u(nm); put_s(" "); put_x(h); put_s(" "); put_x(nt);
    if (b) {
        put_s(" begin "); put_u(tb); put_s(" ms, "); put_u(n); put_s(" slices, slowest "); put_u(tmax);
        put_s(" ms, tables "); put_u(tt); put_s(" ms, total "); put_u(ticks - t0); put_s(" ms\n");
    } else { put_s(" "); put_u(ticks - t0); put_s(" ms (begins "); put_u(tb); put_s(" ms, tables "); put_u(tt); put_s(" ms)\n"); }
}

void bench_main(void)
{
    static SmWorld w;
    static SwcArena a;
    static SmMoves mv;
    static SmWin win;
    static SmSeasonEnd se;
    static SmLeague lg;
    SmTable *lt;
    uint16_t *lrows;
    SmClub *cl0;
    const uint32_t *lst0;
    SmTable *t;
    uint8_t *heap = HEAP, mask_m, mask_s;
    uint32_t i, r, s, nt, sz[5], t0;
    int e;
    out = (char *)result_lin;
    for (i = 0; i < 256; i++) {                  /* exceptions -> the way back; IRQs 0x20.. (the PIC remapped) */
        void (*h)(void) = i == 0x20 ? isr_tick : i > 0x20 && i < 0x28 ? isr_m : i >= 0x28 && i < 0x30 ? isr_s : isr_fault;
        idt[i].lo = (uint16_t)(uint32_t)h; idt[i].hi = (uint16_t)((uint32_t)h >> 16);
        idt[i].sel = 0x08; idt[i].zero = 0; idt[i].type = 0x8E;
    }
    idtr.lim = sizeof idt - 1; idtr.base = (uint32_t)idt;
    __asm__ volatile("lidt %0" : : "m"(idtr));
    mask_m = inb(0x21); mask_s = inb(0xA1);
    pic(0x20, 0x28, 0xFE, 0xFF);                 /* the timer only */
    pit(1193);                                   /* 1000.15 Hz */
    __asm__ volatile("sti");

    if (rd() != 0x33424D53u) { put_s("error STATE.BIN magic\n"); goto done; }   /* 'SMB3' (ageing 1 NO / 2 SI) */
    for (i = 0; i < 5; i++) sz[i] = rd();
    if (sz[0] != sizeof(SmPlayer) || sz[1] != sizeof(SmClub) || sz[2] != sizeof(SmCountry) || sz[3] != sizeof(SmLevel) ||
        sz[4] != sizeof(SmDiv)) { put_s("error record sizes\n"); goto done; }
    w.np = rd(); w.nc = (uint16_t)rd(); w.nco = (uint16_t)rd(); w.nlv = (uint16_t)rd(); w.ndv = (uint16_t)rd();
    w.nkeys = (uint16_t)rd(); w.start_year = (uint16_t)rd(); w.next_pid = rd();
    w.seed = rd(); w.seed |= (uint64_t)rd() << 32;
    w.season = rd(); w.profile = (uint8_t)rd(); w.q0 = (int32_t)rd(); w.drift = (int32_t)rd(); w.base_min = (int32_t)rd();
    for (r = 0; r < SM_ROLES; r++) w.nl[r] = rd();
    w.lst_np = rd(); s = rd(); nt = rd(); w.ageing = (uint8_t)rd();
    w.cap = w.np + 16384;                        /* (sm_room: <= 3 a club at the season end) */
    {
        const SmPlayer *p = take(w.np * sizeof(SmPlayer));
        w.pl = (SmPlayer *)heap; heap += (w.cap * sizeof(SmPlayer) + 15) & ~15u;
        memcpy(w.pl, p, w.np * sizeof(SmPlayer));
    }
    cl0 = take(w.nc * sizeof(SmClub));
    w.cl = (SmClub *)heap; heap += (w.nc * sizeof(SmClub) + 15) & ~15u;
    memcpy(w.cl, cl0, w.nc * sizeof(SmClub));
    w.co = take(w.nco * sizeof(SmCountry));
    w.lv = take(w.nlv * sizeof(SmLevel));
    w.dv = take(w.ndv * sizeof(SmDiv));
    w.level_base = take(w.nkeys * 4u);
    w.level_youth = take(w.nkeys * 4u);
    {
        lst0 = take(w.lst_np == w.np ? w.np * 4u : 0);
        w.lst = (uint32_t *)heap; heap += (w.cap * 4u + 15) & ~15u;
        if (w.lst_np == w.np) memcpy(w.lst, lst0, w.np * 4u);
    }
    t = (SmTable *)heap; heap += (nt * sizeof(SmTable) + 15) & ~15u;
    for (i = 0; i < nt; i++) {
        const uint16_t *h = take(8);
        t[i].country = h[0]; t[i].local = h[1]; t[i].n = h[2];
        t[i].rows = take(6u * t[i].n);
    }
    mv.max = 65536; mv.m = (SmMove *)heap; heap += mv.max * sizeof(SmMove);
    win.order = (uint16_t *)heap; heap += (2u * w.nc + 15) & ~15u;
    win.cap = (int16_t *)heap; heap += (4u * w.nkeys + 15) & ~15u;
    win.need = (SmNeed *)heap; heap += (4u * SM_NEED_MAX + 15) & ~15u;
    snap_pl = (SmPlayer *)heap; heap += (w.cap * sizeof(SmPlayer) + 15) & ~15u;
    snap_cl = (SmClub *)heap; heap += (w.nc * sizeof(SmClub) + 15) & ~15u;
    snap_lst = (uint32_t *)heap; heap += (w.cap * 4u + 15) & ~15u;
    se.smed = (int32_t *)heap; heap += (4u * w.nkeys + 15) & ~15u;
    lg.played = heap; heap += (w.ndv + 15u) & ~15u;           /* (zeroed: every division driven) */
    w.c6 = heap; heap += (w.nco + 15u) & ~15u;               /* (C6, the all-native world sm_run dumped: every */
    for (i = 0; i < w.nco; i++) w.c6[i] = (uint8_t)(s - 1u); /*  country ended season s - 1) */
    lg.row = (int16_t *)heap; heap += (8u * w.nc + 15) & ~15u;
    lg.str = (uint16_t *)heap; heap += (2u * w.nc + 15) & ~15u;
    lt = (SmTable *)heap; heap += (w.ndv * sizeof(SmTable) + 15) & ~15u;
    lrows = (uint16_t *)heap; heap += (6u * w.nc + 15) & ~15u;
    if (heap + (4u << 20) > HEAP_END || swc_init(&a, heap, 4u << 20) != 0) { put_s("error arena\n"); goto done; }   /* (4 MB: zeroed) */
    put_s("state season "); put_u(s); put_s(" np "); put_u(w.np); put_s(" clubs "); put_u(w.nc); put_s("\n");

    {
        static const char *const tag[3] = { "summer", "winter", "season-end" };
        int what;
        for (what = 0; what < 3; what++) {
            uint32_t wno = 2 * s + (uint32_t)what;
            snap(&w);
#ifndef BENCH_SE_ONLY
            for (i = 0; i < 5; i++)
                sliced(tag[what], &w, what, what == 2 ? SBUD[i] : WBUD[i], wno, t, nt, &win, &se, &mv, &a);
#else                                            /* (-DBENCH_SE_ONLY: the season end's largest budget only, quick) */
            if (what == 2) sliced(tag[what], &w, what, SBUD[4], wno, t, nt, &win, &se, &mv, &a);
#endif
            restore(&w);                         /* (and the one call, last: the next step goes on from it) */
            mv.n = 0; t0 = ticks;
            e = what == 2 ? sm_season_end(&w, t, nt, 0, w.season, 1, 0, &mv, &a) : sm_window(&w, what, wno, &mv, &a);
            step(tag[what], e, &w, &mv, t0);
            if (e) goto done;
        }
    }
    memset((void *)lg.played, 0, w.ndv);
    for (i = 0; i < 5; i++) league(&w, &lg, LBUD[i], lt, lrows, &a);
    league(&w, &lg, 0, lt, lrows, &a);
    put_s("arena peak "); put_u(a.peak); put_s("\n");
done:
    __asm__ volatile("cli");
    pit(0);                                      /* 18.2 Hz again */
    pic(0x08, 0x70, mask_m, mask_s);
    *out = 0;
}
