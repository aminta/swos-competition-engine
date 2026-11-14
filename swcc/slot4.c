/* swcc slot4: the slot-4 reserved windows of a career world (engine milestone C; docs/fixture-port.md rule 6) from
 * each league's swc/1.8 `slot4` member, in the Mod's tools/fport.py canonical() form, byte for byte its --json output:
 *   {cc: {div: [[B, E, user, cond], ...], "unresolved": ...}}  (keys sorted, divisions as strings, each list sorted by
 *   (B, E, user), END = 65535, cond null / "entrant" / "alive"; json.dumps(indent=1, sort_keys=True) layout)
 * Input: a world spec (each competition of kind "league" with a `slot4`, keyed by its `country`; the first one a
 * country) or an object {cc: calendar}. fport.py stays the one definition: this is its arithmetic only, the users
 * come as data (tools/fport.py windows(): season end, stage chains, supercups, the Coppa Italia Serie D). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "json.h"
#include "slot4.h"

#define END 65535
#define MAXW 4096

typedef struct { int b, e, div; const char *user, *cond; } Win;
typedef struct { char *p; size_t n, cap; int bad; } Out;

static void put(Out *o, const char *s, size_t n)
{
    if (o->bad) return;
    if (o->n + n + 1 > o->cap) {
        size_t c = o->cap ? o->cap * 2 : 4096;
        while (c < o->n + n + 1) c *= 2;
        char *q = realloc(o->p, c);
        if (!q) { o->bad = 1; return; }
        o->p = q; o->cap = c;
    }
    memcpy(o->p + o->n, s, n); o->n += n; o->p[o->n] = 0;
}
static void puts_(Out *o, const char *s) { put(o, s, strlen(s)); }
static void indent(Out *o, int k) { puts_(o, "\n"); for (int i = 0; i < k; i++) puts_(o, " "); }
static void putnum(Out *o, int v) { char b[16]; snprintf(b, sizeof b, "%d", v); puts_(o, b); }

/* a JSON string as Python's json.dumps (ensure_ascii): \" \\ \n \r \t \b \f, other controls and non-ASCII \uXXXX */
static void putstr(Out *o, const char *s)
{
    const unsigned char *u = (const unsigned char *)s;
    char b[16];
    puts_(o, "\"");
    while (*u) {
        unsigned c = *u++;
        if (c >= 0x80) {                                /* UTF-8 (json.c checked it) */
            int k = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1;
            c &= 0x3F >> k;
            while (k-- && *u) c = (c << 6) | (*u++ & 0x3F);
            if (c >= 0x10000) {
                c -= 0x10000;
                snprintf(b, sizeof b, "\\u%04x\\u%04x", 0xD800 + (c >> 10), 0xDC00 + (c & 0x3FF));
            } else snprintf(b, sizeof b, "\\u%04x", c);
            puts_(o, b);
        } else if (c == '"') puts_(o, "\\\"");
        else if (c == '\\') puts_(o, "\\\\");
        else if (c == '\n') puts_(o, "\\n");
        else if (c == '\r') puts_(o, "\\r");
        else if (c == '\t') puts_(o, "\\t");
        else if (c == '\b') puts_(o, "\\b");
        else if (c == '\f') puts_(o, "\\f");
        else if (c < 0x20) { snprintf(b, sizeof b, "\\u%04x", c); puts_(o, b); }
        else put(o, (const char *)&u[-1], 1);
    }
    puts_(o, "\"");
}

/* 'unresolved' as fport writes it: a string, or a list of strings (json.dumps indent 1 at depth k) */
static void putval(Out *o, JNode *v, int k)
{
    if (v->type == J_STR) { putstr(o, v->str); return; }
    if (!v->n) { puts_(o, "[]"); return; }
    puts_(o, "[");
    for (JNode *c = v->child; c; c = c->next) { indent(o, k + 1); putstr(o, c->str); if (c->next) puts_(o, ","); }
    indent(o, k); puts_(o, "]");
}

typedef struct { char *err; size_t errn; int nerr; } Diag;
static int fail(Diag *d, JNode *at, const char *what)
{
    if (!d->nerr++) snprintf(d->err, d->errn, "%d:%d: %s", at ? at->line : 0, at ? at->col : 0, what);
    return -1;
}
static int geti(Diag *d, JNode *o, const char *k, int lo, int hi, int *v)
{
    JNode *n = json_get(o, k);
    if (!n || n->type != J_NUM || !n->is_int || n->num < lo || n->num > hi) {
        char m[96]; snprintf(m, sizeof m, "slot4: '%s' must be an integer %d..%d", k, lo, hi);
        return fail(d, n ? n : o, m);
    }
    *v = (int)n->num;
    return 0;
}
static int geti_null(Diag *d, JNode *o, const char *k, int *v)   /* an integer week 0..511, or null = -1 */
{
    JNode *n = json_get(o, k);
    if (n && n->type == J_NULL) { *v = -1; return 0; }
    return geti(d, o, k, 0, 511, v);
}
static JNode *getarr(Diag *d, JNode *o, const char *k)
{
    JNode *n = json_get(o, k);
    if (!n || n->type != J_ARR) { char m[80]; snprintf(m, sizeof m, "slot4: '%s' must be an array", k); fail(d, n ? n : o, m); return NULL; }
    return n;
}
/* a window's user: a closed grammar (MC 14/11): "dplay", or <kind>:<key> with the kind the section's and the key
 * 1..32 of A-Z a-z 0-9 space _ - (the pack's key or round name). Anything else is refused, never passed through. */
static const char *const SE_KINDS[] = { "promotion", "playout", "placement", "title", "europe", "continental", NULL };
static int user_ok(const char *u, const char *const *kinds, int dplay)
{
    if (dplay && !strcmp(u, "dplay")) return 1;
    const char *c = strchr(u, ':');
    if (!c) return 0;
    int known = 0;
    for (int i = 0; kinds[i]; i++) known |= (size_t)(c - u) == strlen(kinds[i]) && !strncmp(u, kinds[i], (size_t)(c - u));
    size_t n = strlen(c + 1);
    if (!known || n < 1 || n > 32) return 0;
    for (const char *p = c + 1; *p; p++)
        if (!((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') || *p == ' ' || *p == '_' || *p == '-')) return 0;
    return 1;
}
static const char *getuser(Diag *d, JNode *o, const char *const *kinds, int dplay)
{
    JNode *n = json_get(o, "user");
    if (!n || n->type != J_STR || !user_ok(n->str, kinds, dplay)) {
        char m[200], ks[100] = "";
        size_t kn = 0;
        for (int i = 0; kinds[i]; i++) kn += (size_t)snprintf(ks + kn, sizeof ks - kn, "%s%s", i ? "|" : "", kinds[i]);
        snprintf(m, sizeof m, "slot4: 'user' must be %s%s:<key> (key 1..32 of A-Z a-z 0-9 space _ -)", dplay ? "\"dplay\" or " : "", ks);
        fail(d, n ? n : o, m);
        return NULL;
    }
    return n->str;
}

/* every member of o one of the comma-separated names: a slot4 member refuses what it does not know */
static int only(Diag *d, JNode *o, const char *names)
{
    for (JNode *m = o->child; m; m = m->next) {
        size_t n = strlen(m->key);
        const char *p = names;
        int ok = 0;
        while (*p && !ok) {
            const char *q = strchr(p, ',');
            size_t l = q ? (size_t)(q - p) : strlen(p);
            ok = l == n && !strncmp(p, m->key, n);
            p += l + (q != NULL);
        }
        if (!ok) { char msg[96]; snprintf(msg, sizeof msg, "slot4: unknown member '%.40s'", m->key); return fail(d, m, msg); }
    }
    return 0;
}

/* the league units of each division: split weeks as given, else cseg_2730A's linear days first..last (+96) */
#define MAXD 64
#define MAXU 256
typedef struct { int n, u[MAXU]; } Units;

static int win_cmp(const void *a, const void *b)
{
    const Win *x = a, *y = b;
    if (x->div != y->div) return x->div - y->div;
    if (x->b != y->b) return x->b - y->b;
    if (x->e != y->e) return x->e - y->e;
    return strcmp(x->user, y->user);
}
static int last_before(const Units *u, int w)       /* max([x for x in u if x < w] or [u[0]]) */
{
    int r = -1;
    for (int i = 0; i < u->n; i++) if (u->u[i] < w && u->u[i] > r) r = u->u[i];
    return r < 0 ? u->u[0] : r;
}

static Units U[MAXD];
static Win W[MAXW];
static int g_nw, g_nd;                                  /* the last calendar read (swcc_slot4_check) */

static int one(Diag *d, JNode *cal, Out *o, int k)
{
    int nw = 0, nd, first, last;
    g_nw = g_nd = 0;
    JNode *divs = json_get(cal, "divisions");
    if (only(d, cal, "first,last,divisions,season_end,stages,supercups,cupd,unresolved")) return -1;
    {
        JNode *u = json_get(cal, "unresolved");
        if (u && u->type != J_STR) {
            int ok = u->type == J_ARR;
            for (JNode *q = ok ? u->child : NULL; q; q = q->next) ok &= q->type == J_STR;
            if (!ok) return fail(d, u, "slot4: 'unresolved' must be a string or a list of strings");
        }
    }
    if (!divs) {                                    /* fport: a league without a club count, unresolved */
        JNode *un = json_get(cal, "unresolved");
        if (!un || cal->n != 1) return fail(d, cal, "slot4: needs 'divisions' (or 'unresolved' alone)");
        puts_(o, "{"); indent(o, k + 1); puts_(o, "\"unresolved\": "); putval(o, un, k + 1); indent(o, k); puts_(o, "}");
        return 0;
    }
    first = last = 0;
    int anydays = 0;
    if (divs->type == J_ARR) for (JNode *q = divs->child; q; q = q->next) anydays |= q->type == J_OBJ && !json_get(q, "weeks");
    if (anydays && (geti(d, cal, "first", 0, 255, &first) || geti(d, cal, "last", 0, 255, &last))) return -1;
    if (divs->type != J_ARR || !divs->n || divs->n > MAXD) return fail(d, divs, "slot4: 'divisions' must be 1..64 divisions");
    nd = divs->n;
    for (int i = 0; i < nd; i++) {
        JNode *dv = json_at(divs, i), *wk = dv && dv->type == J_OBJ ? json_get(dv, "weeks") : NULL;
        if (!dv || dv->type != J_OBJ || dv->n != 1 || only(d, dv, "days,weeks"))
            return d->nerr ? -1 : fail(d, dv ? dv : divs, "slot4: a division must be {\"days\": n} or {\"weeks\": [...]}");
        if (wk) {
            if (wk->type != J_ARR || !wk->n || wk->n > MAXU) return fail(d, wk, "slot4: 'weeks' must be 1..256 weeks");
            U[i].n = wk->n;
            for (int j = 0; j < wk->n; j++) {
                JNode *x = json_at(wk, j);
                if (x->type != J_NUM || !x->is_int || x->num < 0 || x->num > 511) return fail(d, x, "slot4: a week must be an integer 0..511");
                U[i].u[j] = (int)x->num;
                if (j && U[i].u[j] < U[i].u[j - 1]) return fail(d, x, "slot4: 'weeks' must not go back");
            }
        } else {
            int n, l = last < first ? last + 96 : last;
            if (geti(d, dv, "days", 1, MAXU, &n)) return -1;
            U[i].n = n;
            for (int j = 0; j < n; j++) U[i].u[j] = n == 1 ? first : first + j * (l - first) / (n - 1);
        }
    }
#define ADD(D, B, E, US, C) do { if (nw == MAXW) return fail(d, cal, "slot4: more than 4096 windows"); \
        W[nw].div = (D); W[nw].b = (B); W[nw].e = (E); W[nw].user = (US); W[nw].cond = (C); nw++; } while (0)
#define DIVS(N, ARR) for (JNode *dd = (ARR)->child; dd; dd = dd->next) \
        if (dd->type != J_NUM || !dd->is_int || dd->num < 0) return fail(d, dd, "slot4: a division must be an integer >= 0"); \
        else if ((N = (int)dd->num) < nd)
    JNode *a, *x;
    int dv, b, e;
    if (!(a = getarr(d, cal, "season_end"))) return -1;
    for (x = a->child; x; x = x->next) {
        if (x->type != J_OBJ || only(d, x, "user,divs")) return d->nerr ? -1 : fail(d, x, "slot4: a season_end entry is an object");
        const char *us = getuser(d, x, SE_KINDS, 1);
        JNode *ds = getarr(d, x, "divs");
        if (!us || !ds) return -1;
        DIVS(dv, ds) ADD(dv, U[dv].u[U[dv].n - 1], END, us, NULL);
    }
    if (!(a = getarr(d, cal, "stages"))) return -1;
    for (x = a->child; x; x = x->next) {
        int sd, wi;
        if (x->type != J_OBJ || only(d, x, "div,week_index,chain")) return d->nerr ? -1 : fail(d, x, "slot4: a stage is an object");
        JNode *ch = getarr(d, x, "chain");
        if (!ch || geti(d, x, "div", 0, nd - 1, &sd) || geti(d, x, "week_index", 0, U[sd].n - 1, &wi)) return -1;
        b = U[sd].u[wi];
        for (JNode *c = ch->child; c; c = c->next) {
            int days;
            if (c->type != J_OBJ || only(d, c, "user,days,divs")) return d->nerr ? -1 : fail(d, c, "slot4: a chain entry is an object");
            static const char *const K[] = { "stage", NULL };
            const char *us = getuser(d, c, K, 0);
            JNode *ds = getarr(d, c, "divs");
            /* po_days 1.. the weeks left: E = B + days + 1 <= 255 (fport clamps E at 255; swc/1.8 refuses instead) */
            if (!us || !ds || geti(d, c, "days", 1, b < 253 ? 253 - b : 1, &days)) return -1;
            if (b + days + 1 > 255) return fail(d, c, "slot4: a stage's play-off ends past week 255");
            e = b + days + 1;
            DIVS(dv, ds) ADD(dv, b, e, us, NULL);
            b = e;                                           /* a then_build chain continues from E */
        }
    }
    if (!(a = getarr(d, cal, "supercups"))) return -1;
    for (x = a->child; x; x = x->next) {
        int w1, fin;
        if (x->type != J_OBJ || only(d, x, "user,date,final,early")) return d->nerr ? -1 : fail(d, x, "slot4: a supercup is an object");
        static const char *const K[] = { "supercup", NULL };
        const char *us = getuser(d, x, K, 0);
        JNode *early = json_get(x, "early");
        if (!us || geti(d, x, "date", 0, 511, &w1) || geti_null(d, x, "final", &fin)) return -1;
        if (!early || early->type != J_BOOL) return fail(d, early ? early : x, "slot4: 'early' must be true or false");
        ADD(0, early->b ? U[0].u[0] : last_before(&U[0], w1), fin >= 0 ? fin : w1, us, "entrant");
    }
    if (!(a = getarr(d, cal, "cupd"))) return -1;
    for (x = a->child; x; x = x->next) {
        int w1, w2;
        if (x->type != J_OBJ || only(d, x, "user,divs,week1,week2")) return d->nerr ? -1 : fail(d, x, "slot4: a cupd round is an object");
        static const char *const K[] = { "cupd", NULL };
        const char *us = getuser(d, x, K, 0);
        JNode *ds = getarr(d, x, "divs");
        if (!us || !ds || geti(d, x, "week1", 0, 511, &w1) || geti_null(d, x, "week2", &w2)) return -1;
        DIVS(dv, ds) ADD(dv, last_before(&U[dv], w1), w2 >= 0 ? w2 : w1, us, "alive");
    }
    for (int i = 1; i < nw; i++)                        /* insertion sort, stable (as Python's sorted) */
        for (int j = i; j > 0 && win_cmp(&W[j - 1], &W[j]) > 0; j--) { Win t = W[j]; W[j] = W[j - 1]; W[j - 1] = t; }
    g_nw = nw; g_nd = nd;
    /* the keys sorted as strings: "0" "1" "10" "11" "2" ... then "unresolved" */
    char key[MAXD][4];
    int ord[MAXD], no = 0, has[MAXD] = { 0 };
    for (int i = 0; i < nw; i++) has[W[i].div] = 1;
    for (int i = 0; i < nd; i++) if (has[i]) { snprintf(key[i], sizeof key[i], "%d", i); ord[no++] = i; }
    for (int i = 1; i < no; i++)
        for (int j = i; j > 0 && strcmp(key[ord[j - 1]], key[ord[j]]) > 0; j--) { int t = ord[j]; ord[j] = ord[j - 1]; ord[j - 1] = t; }
    JNode *un = json_get(cal, "unresolved");
    if (!no && !un) { puts_(o, "{}"); return 0; }
    puts_(o, "{");
    for (int q = 0; q < no; q++) {
        indent(o, k + 1); putstr(o, key[ord[q]]); puts_(o, ": [");
        int firstrow = 1;
        for (int i = 0; i < nw; i++) {
            if (W[i].div != ord[q]) continue;
            if (!firstrow) puts_(o, ",");
            firstrow = 0;
            indent(o, k + 2); puts_(o, "[");
            indent(o, k + 3); putnum(o, W[i].b); puts_(o, ",");
            indent(o, k + 3); putnum(o, W[i].e); puts_(o, ",");
            indent(o, k + 3); putstr(o, W[i].user); puts_(o, ",");
            indent(o, k + 3); if (W[i].cond) putstr(o, W[i].cond); else puts_(o, "null");
            indent(o, k + 2); puts_(o, "]");
        }
        indent(o, k + 1); puts_(o, "]");
        if (q + 1 < no || un) puts_(o, ",");
    }
    if (un) { indent(o, k + 1); puts_(o, "\"unresolved\": "); putval(o, un, k + 1); }
    indent(o, k); puts_(o, "}");
    return 0;
}

int swcc_slot4_check(JNode *cal, char *err, size_t errn)
{
    Diag d = { err, errn, 0 };
    Out o = { 0 };
    if (!cal || cal->type != J_OBJ) fail(&d, cal, "a slot4 must be an object");
    else one(&d, cal, &o, 0);
    free(o.p);
    return d.nerr;
}

/* the windows of the slot4 last checked (swcc_slot4_check returned 0): sorted by (division, B, E, user) */
int swcc_slot4_ndiv(void) { return g_nd; }
int swcc_slot4_nwin(void) { return g_nw; }
void swcc_slot4_win(int i, int *div, int *b, int *e, const char **user)
{
    *div = W[i].div; *b = W[i].b; *e = W[i].e; *user = W[i].user;
}
int swcc_slot4_prev(int div, int u)          /* division div's last league unit before u, -1 none */
{
    int r = -1;
    if (div >= 0 && div < g_nd) for (int i = 0; i < U[div].n; i++) if (U[div].u[i] < u && U[div].u[i] > r) r = U[div].u[i];
    return r;
}

typedef struct { const char *cc; JNode *cal; } Cc;
static int cc_cmp(const void *a, const void *b) { return strcmp(((const Cc *)a)->cc, ((const Cc *)b)->cc); }

char *swcc_slot4(const char *text, size_t len, char *err, size_t errn)
{
    Diag d = { err, errn, 0 };
    JNode *root = json_parse(text, len, err, errn);
    if (!root) return NULL;
    Out o = { 0 };
    Cc *cs = NULL;
    int n = 0;
    if (root->type != J_OBJ) { fail(&d, root, "slot4: a world spec or {cc: calendar} object expected"); goto done; }
    cs = calloc((size_t)root->n + 1, sizeof *cs);
    JNode *comps = json_get(root, "competitions");
    if (comps && comps->type == J_ARR) {                /* a world spec: each country's first league calendar */
        cs = realloc(cs, sizeof *cs * ((size_t)comps->n + 1));
        for (JNode *c = comps->child; c && cs; c = c->next) {
            JNode *cal = c->type == J_OBJ ? json_get(c, "slot4") : NULL;
            const char *kind = c->type == J_OBJ ? (json_get(c, "kind") ? json_get(c, "kind")->str : NULL) : NULL;
            const char *cc = c->type == J_OBJ && json_get(c, "country") ? json_get(c, "country")->str : NULL;
            if (!cal || !kind || strcmp(kind, "league") || !cc) continue;
            int seen = 0;
            for (int i = 0; i < n; i++) seen |= !strcmp(cs[i].cc, cc);
            if (!seen) { cs[n].cc = cc; cs[n].cal = cal; n++; }
        }
    } else
        for (JNode *c = root->child; c && cs; c = c->next) { cs[n].cc = c->key; cs[n].cal = c; n++; }
    if (!cs) { fail(&d, root, "slot4: out of memory"); goto done; }
    for (int i = 1; i < n; i++)
        for (int j = i; j > 0 && cc_cmp(&cs[j - 1], &cs[j]) > 0; j--) { Cc t = cs[j]; cs[j] = cs[j - 1]; cs[j - 1] = t; }
    if (!n) puts_(&o, "{}");
    else {
        puts_(&o, "{");
        for (int i = 0; i < n && !d.nerr; i++) {
            indent(&o, 1); putstr(&o, cs[i].cc); puts_(&o, ": ");
            if (cs[i].cal->type != J_OBJ) { fail(&d, cs[i].cal, "slot4: a slot4 must be an object"); break; }
            if (one(&d, cs[i].cal, &o, 1)) break;
            if (i + 1 < n) puts_(&o, ",");
        }
        indent(&o, 0); puts_(&o, "}");
    }
done:
    free(cs);
    json_free(root);
    if (o.bad && !d.nerr) fail(&d, NULL, "slot4: out of memory");
    if (d.nerr) { free(o.p); return NULL; }
    return o.p;
}
