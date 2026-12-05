/* swcc: the spec compiler and validator. Spec JSON (schema swc/1) + a host profile -> diagnostics, and when there
   is no error, the binary spec (.SWC, big-endian, docs/format.md).

   Library: swcc_compile() (ctypes from Python, later WASM in the patcher page). CLI: swcc_main.c.
   Every diagnostic is "file:line:col: error|warning: <json path>: message". */
#include "swcc.h"
#include "json.h"
#include "../format/swc_format.h"

#include <stdarg.h>
#include <stdio.h>
#include <ctype.h>
#include <strings.h>
#include <stdlib.h>
#include <string.h>

_Static_assert(sizeof(SwcHeader) == 32, "header");
_Static_assert(sizeof(SwcSection) == 12, "section");
_Static_assert(sizeof(SwcName) == 36, "name");
_Static_assert(sizeof(SwcClub) == 16, "club");
_Static_assert(sizeof(SwcComp) == 28, "comp");
_Static_assert(sizeof(SwcStage) == 24, "stage");
_Static_assert(sizeof(SwcRound) == 8, "round");
_Static_assert(sizeof(SwcOutcome) == 10, "outcome");
_Static_assert(sizeof(SwcReg) == 4, "reg");
_Static_assert(sizeof(SwcMeta) == 8, "meta");
_Static_assert(sizeof(SwcFixed) == 6, "fixed");

/* ---- growable buffers -------------------------------------------------------------------------------------------- */
typedef struct { uint8_t *p; size_t n, cap; } Buf;

static void *bput(Buf *b, const void *src, size_t n)
{
    void *at;
    if (b->n + n > b->cap) {
        size_t cap = b->cap ? b->cap * 2 : 256;
        while (cap < b->n + n) cap *= 2;
        b->p = realloc(b->p, cap);
        if (!b->p) { fprintf(stderr, "swcc: out of memory\n"); exit(2); }
        b->cap = cap;
    }
    at = b->p + b->n;
    if (src) memcpy(at, src, n); else memset(at, 0, n);
    b->n += n;
    return at;
}

/* ---- compiler state ---------------------------------------------------------------------------------------------- */
typedef struct {
    const char *file;
    Buf diag;
    int errors, warnings;
    /* profile */
    char langs[SWC_LANGS][4];
    int nlangs;
    unsigned char charset[256];
    int latin1;                 /* encoding: 0 = ascii, 1 = latin1 (+ overrides) */
    uint32_t over_cp[32];       /* codepoints above 0xFF mapped to a host byte (OpenSWOS: Œ 0x8C, Ÿ 0x9E, € 0x9D) */
    uint8_t over_b[32];
    int nover;
    int width[256];
    int title_max, title_px, short_px, club_name_max, clubs_per_file, table_rows, long_table_rows, max_teams;
    uint32_t arena_max;
    /* spec */
    JNode *root;
    JNode *countries;
    JNode **clubs, **comps;
    int nclubs, ncomps;
    void *stinfo;               /* StageInfo[], all stages in order */
    int nstinfo;
    /* output */
    Buf strs, names, club, comp, stag, entr, tieb, deci, roun, outc, reg, meta, fixt, grps, srce, natn, ntcp, koen, kodr, nrnk, nded, ornk, npot, ngdr;
    JNode *ntreg;               /* the NT registry (--nt-registry), NULL = nations refused */
    int nslots, nt_used, ko_used, v4_used, v5_used, v6_used, v7_used, v8_used, v9_used, v10_used;
    int paths_late;                     /* CI-C: the round being compiled is a neutral_drawn final (PATHS on a later round) */
    unsigned char rbye_n[1024];         /* GAP-7: the ranked byes of stage k (global index; its round 0 RBYE), 0 none */
    int cur_seats;                      /* CI-C: the current competition's entry seats (participants.seats), 0 = not a SEATS cup */
    unsigned char seat_used[65];        /* CI-C: seats 1..64 of the current SEATS cup, each entered once */
    int seat_stage[65];                 /* CI-C: the global stage index a seat enters at */
    int cur_ci;                 /* the competition being compiled (index) */
    int cur_rw_lo, cur_rw_hi, cur_link;     /* participants from "link" + rank_window "A-B" (GAP-1b): the window, the first source competition (index, -1 none) */
    int cur_band_kind, cur_band_lo, cur_band_hi;   /* participants from "rank_band" (GAP-10): the stored kind of the previous edition, places lo..hi */
    int cur_band_comp, cur_band_add;               /* (GAP-10 (a), MC 30/11): the source comp (0xFFFF = this one) + the edition map add (signed seasons, never 0) */
    int cur_conf, cur_from_confed, nexcl;   /* the competition being compiled: its confederation (CONFS index), participants.from "confed", the excluded nations' slots */
    uint16_t excl[24];
    int nwm;                    /* window_mds ranges seen (GAP-3): one per (confederation, window, stage), checked for overlap at the end */
    struct { char conf[16], win[24], stage[96]; int a, b; } wm[128];
    const char *pending_stage;   /* the first schedule:"pending" stage (a real build refuses it) */
    uint32_t arena;
} C;

static void diag(C *c, JNode *at, int error, const char *path, const char *fmt, ...)
{
    char msg[512], line[1024];
    va_list ap;
    int k;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    k = snprintf(line, sizeof line, "%s:%d:%d: %s: %s: %s\n", c->file, at ? at->line : 1, at ? at->col : 1,
                 error ? "error" : "warning", path && *path ? path : "(root)", msg);
    bput(&c->diag, line, (size_t)(k < (int)sizeof line ? k : (int)sizeof line - 1));
    if (error) c->errors++; else c->warnings++;
}
#define ERR(at, path, ...)  diag(c, at, 1, path, __VA_ARGS__)
#define WARN(at, path, ...) diag(c, at, 0, path, __VA_ARGS__)

static const char *pathf(char *buf, size_t n, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, n, fmt, ap);
    va_end(ap);
    return buf;
}

/* ---- typed member access ----------------------------------------------------------------------------------------- */
static JNode *need(C *c, JNode *obj, const char *key, JType t, const char *path)
{
    JNode *v = json_get(obj, key);
    if (!v) { ERR(obj, path, "missing '%s'", key); return NULL; }
    if (v->type != t) { ERR(v, path, "'%s' must be a %s, not a %s", key, json_type_name(t), json_type_name(v->type)); return NULL; }
    return v;
}

static JNode *opt(C *c, JNode *obj, const char *key, JType t, const char *path)
{
    JNode *v = json_get(obj, key);
    if (v && v->type != t) { ERR(v, path, "'%s' must be a %s, not a %s", key, json_type_name(t), json_type_name(v->type)); return NULL; }
    return v;
}

static int int_in(C *c, JNode *v, const char *key, const char *path, long lo, long hi, long *out)
{
    if (!v) return 0;
    if (v->type != J_NUM || !v->is_int || v->num < lo || v->num > hi) {
        ERR(v, path, "'%s' must be an integer in %ld..%ld", key, lo, hi);
        return 0;
    }
    *out = (long)v->num;
    return 1;
}

static void unknown_keys(C *c, JNode *obj, const char *path)
{
    JNode *m;
    if (!obj || obj->type != J_OBJ) return;
    for (m = obj->child; m; m = m->next)
        if (!m->used && m->key[0] != '_')          /* '_note' style members are comments */
            ERR(m, path, "unknown member '%s'", m->key);
}

static int enum_of(const char *s, const char *const *names, int n)
{
    int i;
    for (i = 0; i < n; i++) if (names[i] && !strcmp(s, names[i])) return i;
    return -1;
}

static void list_names(char *buf, size_t n, const char *const *names, int k)
{
    int i;
    size_t at = 0;
    buf[0] = 0;
    for (i = 0; i < k; i++)
        if (names[i] && at < n) at += (size_t)snprintf(buf + at, n - at, "%s%s", at ? ", " : "", names[i]);
}

/* ---- ids and strings --------------------------------------------------------------------------------------------- */
static int id_ok(const char *s, const char *prefix)
{
    size_t k = prefix ? strlen(prefix) : 0;
    int prev = '.';
    if (prefix && strncmp(s, prefix, k)) return 0;
    s += k;
    if (!*s) return 0;
    for (; *s; s++) {
        int ch = (unsigned char)*s;
        if ((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9')) prev = ch;
        else if ((ch == '.' || ch == '-' || ch == '_') && prev != '.' && prev != '-' && prev != '_') prev = ch;
        else return 0;
    }
    return prev != '.' && prev != '-' && prev != '_';
}

static uint32_t str_add(C *c, const char *s)
{
    size_t i = 0, k = strlen(s);
    while (i < c->strs.n) {                                    /* dedupe (linear: specs are small) */
        size_t l = strlen((char *)c->strs.p + i);
        if (l == k && !memcmp(c->strs.p + i, s, k)) return (uint32_t)i;
        i += l + 1;
    }
    i = c->strs.n;
    bput(&c->strs, s, k + 1);
    return (uint32_t)i;
}

/* UTF-8 -> the host's bytes (profile "encoding": ascii, or latin1 + "overrides"). Returns 0 and the first codepoint
   that has no host byte in *bad; out holds at most 255 bytes + NUL. */
static int host_conv(C *c, const char *s, char *out, size_t room, uint32_t *bad)
{
    const unsigned char *p = (const unsigned char *)s;
    size_t k = 0;
    while (*p) {
        uint32_t cp = *p;
        int extra = cp >= 0xF0 ? 3 : cp >= 0xE0 ? 2 : cp >= 0xC0 ? 1 : 0, i, j, b = -1;
        if (extra) {
            cp &= 0x3Fu >> extra;
            for (i = 1; i <= extra; i++) { if ((p[i] & 0xC0) != 0x80) { *bad = 0xFFFD; return 0; } cp = cp << 6 | (p[i] & 63); }
        }
        p += 1 + extra;
        for (j = 0; j < c->nover; j++) if (c->over_cp[j] == cp) b = c->over_b[j];
        if (b < 0 && (cp < 0x80 || (c->latin1 && cp <= 0xFF))) b = (int)cp;
        if (b < 0 || k + 1 >= room) { *bad = cp; return 0; }
        out[k++] = (char)b;
    }
    out[k] = 0;
    return 1;
}

/* A display text: converted to the host's bytes, every byte in the host font. Returns the converted text (valid until
   the next call) or NULL after reporting the error. */
static const char *text_ok(C *c, JNode *at, const char *path, const char *what, const char *s)
{
    static char out[256];
    uint32_t cp = 0;
    const unsigned char *q;
    if (!host_conv(c, s, out, sizeof out, &cp)) {
        if (cp >= 0x20 && cp < 0x7F) ERR(at, path, "%s \"%s\": character '%c' is not in the host font", what, s, (int)cp);
        else ERR(at, path, "%s \"%s\": character U+%04X has no byte in the host's encoding (%s)", what, s, cp,
                 c->latin1 ? "latin1 + overrides" : "ascii: write it without accents, upper case");
        return NULL;
    }
    for (q = (const unsigned char *)out; *q; q++)
        if (!c->charset[*q]) {
            uint32_t u = *q;
            if (u >= 0x20 && u < 0x7F)
                ERR(at, path, "%s \"%s\": character '%c' is not in the host font (allowed: the profile's charset)", what, s, (int)u);
            else
                ERR(at, path, "%s \"%s\": character U+%04X is not in the host font (write it without accents, upper case)", what, s, u);
            return NULL;
        }
    return out;
}

static int text_px(C *c, const char *s)
{
    int w = 0;
    for (; *s; s++) w += c->width[(unsigned char)*s];
    return w;
}

/* ---- profile ----------------------------------------------------------------------------------------------------- */
static int load_profile(C *c, JNode *p)
{
    JNode *v, *m;
    long x;
    int i;
    const char *path = "profile";
    if (!p || p->type != J_OBJ) { ERR(p, path, "the profile must be an object"); return 0; }
    json_get(p, "id");
    if ((v = need(c, p, "languages", J_ARR, path))) {
        for (m = v->child; m; m = m->next) {
            if (m->type != J_STR || strlen(m->str) > 3 || c->nlangs == SWC_LANGS) { ERR(m, path, "bad language"); continue; }
            strcpy(c->langs[c->nlangs++], m->str);
        }
    }
    if ((v = opt(c, p, "encoding", J_STR, path))) {
        if (!strcmp(v->str, "latin1")) c->latin1 = 1;
        else if (strcmp(v->str, "ascii")) ERR(v, path, "encoding \"%s\": ascii or latin1", v->str);
    }
    if ((v = opt(c, p, "overrides", J_OBJ, path)))
        for (m = v->child; m; m = m->next) {
            const unsigned char *k = (const unsigned char *)m->key;     /* the key's one codepoint */
            uint32_t cp = *k;
            int ex = cp >= 0xF0 ? 3 : cp >= 0xE0 ? 2 : cp >= 0xC0 ? 1 : 0, t;
            if (c->nover == 32 || !int_in(c, m, m->key, path, 0x80, 0xFF, &x)) continue;
            cp &= 0x3Fu >> ex;
            for (t = 1; t <= ex; t++) cp = cp << 6 | (k[t] & 63);
            c->over_cp[c->nover] = cp;
            c->over_b[c->nover++] = (uint8_t)x;
        }
    if ((v = need(c, p, "charset", J_STR, path))) {
        char hb[512];
        uint32_t bad = 0;
        if (!host_conv(c, v->str, hb, sizeof hb, &bad)) ERR(v, path, "charset: U+%04X has no byte in the profile's encoding", bad);
        else for (i = 0; hb[i]; i++) c->charset[(unsigned char)hb[i]] = 1;
    }
    if ((v = need(c, p, "widths", J_OBJ, path))) {
        long def = 6;
        int_in(c, json_get(v, "default"), "default", path, 0, 64, &def);
        for (i = 0; i < 256; i++) c->width[i] = (int)def;
        for (m = v->child; m; m = m->next)
            if (strcmp(m->key, "default")) {
                char hb[8];
                uint32_t bad = 0;
                if (!host_conv(c, m->key, hb, sizeof hb, &bad) || strlen(hb) != 1 || !int_in(c, m, m->key, path, 0, 64, &x)) {
                    ERR(m, path, "bad width entry"); continue; }
                c->width[(unsigned char)hb[0]] = (int)x;
            }
    }
#define PI(key, field, lo, hi) x = 0; if (int_in(c, need(c, p, key, J_NUM, path), key, path, lo, hi, &x)) c->field = (int)x;
    PI("title_max", title_max, 1, 255)
    PI("title_px", title_px, 1, 4096)
    PI("short_px", short_px, 1, 4096)
    PI("club_name_max", club_name_max, 1, 255)
    PI("clubs_per_file", clubs_per_file, 1, 65535)
    PI("table_rows", table_rows, 1, 255)
    PI("long_table_rows", long_table_rows, 1, 255)
    PI("max_teams_per_stage", max_teams, 2, 65535)
    x = 0;
    if (int_in(c, need(c, p, "arena_max", J_NUM, path), "arena_max", path, 1024, 0x7FFFFFFF, &x)) c->arena_max = (uint32_t)x;
#undef PI
    unknown_keys(c, p, path);
    return c->errors == 0;
}

/* ---- names: {"it": ["LONG", "SHORT"], ...} ----------------------------------------------------------------------- */
static uint16_t names_rec(C *c, JNode *names, const char *country_code, const char *path, uint32_t id)
{
    SwcName rec;
    int i;
    char p2[256];
    memset(&rec, 0, sizeof rec);
    rec.id = id;
    for (i = 0; i < c->nlangs; i++) {
        JNode *v = names ? json_get(names, c->langs[i]) : NULL, *lg, *sh;
        const char *country = "";
        pathf(p2, sizeof p2, "%s.names.%s", path, c->langs[i]);
        if (!v) { ERR(names, path, "names: missing language '%s' (every name exists in %d languages)", c->langs[i], c->nlangs); continue; }
        if (v->type != J_ARR || v->n != 2 || (lg = json_at(v, 0))->type != J_STR || (sh = json_at(v, 1))->type != J_STR) {
            ERR(v, p2, "a name is [\"LONG NAME\", \"SHORT\"]");
            continue;
        }
        char hc[256] = "", hl[256], hs[256];
        const char *t;
        uint32_t bad;
        if (country_code && c->countries) {
            JNode *cnames = json_get(json_get(c->countries, country_code), "names");
            JNode *cl = cnames ? json_get(cnames, c->langs[i]) : NULL;
            if (cl && cl->type == J_STR && host_conv(c, cl->str, hc, sizeof hc, &bad)) country = hc;
        }
        hl[0] = hs[0] = 0;
        if ((t = text_ok(c, lg, p2, "long name", lg->str))) strcpy(hl, t);
        if (t && (t = text_ok(c, sh, p2, "short name", sh->str))) strcpy(hs, t);
        if (t) {
            size_t tl = strlen(country) + (*country ? 1 : 0) + strlen(hl);
            char title[600];
            snprintf(title, sizeof title, "%s%s%s", country, *country ? " " : "", hl);
            if ((int)tl > c->title_max)
                ERR(lg, p2, "title \"%s\" is %zu characters, the host's title field holds %d", title, tl, c->title_max);
            if (text_px(c, title) > c->title_px)
                ERR(lg, p2, "title \"%s\" is %d px wide, the host's buttons show %d", title, text_px(c, title), c->title_px);
            if (text_px(c, hs) > c->short_px)
                ERR(sh, p2, "short name \"%s\" is %d px wide, the calendar label holds %d", sh->str, text_px(c, hs), c->short_px);
        }
        rec.str[i][0] = str_add(c, hl);
        rec.str[i][1] = str_add(c, hs);
    }
    unknown_keys(c, names, path);
    bput(&c->names, &rec, sizeof rec);
    return (uint16_t)(c->names.n / sizeof rec - 1);
}

/* ---- clubs ------------------------------------------------------------------------------------------------------- */
static int find_club(C *c, const char *id)
{
    int i;
    for (i = 0; i < c->nclubs; i++) {
        JNode *v = json_get(c->clubs[i], "id");
        if (v && v->type == J_STR && !strcmp(v->str, id)) return i;
    }
    return -1;
}

static int find_comp(C *c, const char *id)
{
    int i;
    for (i = 0; i < c->ncomps; i++) {
        JNode *v = json_get(c->comps[i], "id");
        if (v && v->type == J_STR && !strcmp(v->str, id)) return i;
    }
    return -1;
}

static void do_clubs(C *c, JNode *arr)
{
    int i, j;
    char path[128];
    uint16_t *per_file = calloc(65536, sizeof *per_file);
    for (i = 0; i < c->nclubs; i++) {
        JNode *cl = c->clubs[i], *id, *name, *country, *host, *area;
        SwcClub rec;
        long file = 0, ord = 0;
        memset(&rec, 0xFF, sizeof rec);
        pathf(path, sizeof path, "clubs[%d]", i);
        if (cl->type != J_OBJ) { ERR(cl, path, "a club is an object"); continue; }
        id = need(c, cl, "id", J_STR, path);
        name = need(c, cl, "name", J_STR, path);
        country = need(c, cl, "country", J_STR, path);
        host = need(c, cl, "host", J_OBJ, path);
        area = opt(c, cl, "area", J_STR, path);
        if (id) {
            if (!id_ok(id->str, "club:")) ERR(id, path, "club id \"%s\" must be 'club:' + lower-case words joined by '.', '-' or '_'", id->str);
            for (j = 0; j < i; j++) {
                JNode *o = json_get(c->clubs[j], "id");
                if (o && o->type == J_STR && !strcmp(o->str, id->str)) { ERR(id, path, "club id \"%s\" already used by clubs[%d]", id->str, j); break; }
            }
            rec.id = str_add(c, id->str);
        }
        if (name) {
            const char *hn = text_ok(c, name, path, "club name", name->str);
            if (hn && (int)strlen(hn) > c->club_name_max)
                ERR(name, path, "club name \"%s\" is %zu characters, the host holds %d", name->str, strlen(hn), c->club_name_max);
            rec.name = str_add(c, hn ? hn : "");
        }
        if (country) {
            if (!c->countries || !json_get(c->countries, country->str)) ERR(country, path, "country \"%s\" is not in 'countries'", country->str);
            rec.country = (uint16_t)str_add(c, country->str);
        }
        if (host && int_in(c, need(c, host, "file", J_NUM, path), "file", path, 0, 65535, &file) &&
            int_in(c, need(c, host, "ordinal", J_NUM, path), "ordinal", path, 0, 65535, &ord)) {
            rec.host_file = (uint16_t)file;
            rec.host_ordinal = (uint16_t)ord;
            if (ord >= c->clubs_per_file)
                ERR(host, path, "ordinal %ld: a host file holds %d clubs (0..%d)", ord, c->clubs_per_file, c->clubs_per_file - 1);
            if (++per_file[file] == c->clubs_per_file + 1)
                ERR(host, path, "host file %ld has more than %d clubs", file, c->clubs_per_file);
            for (j = 0; j < i; j++) {
                JNode *oh = json_get(c->clubs[j], "host");
                JNode *of = json_get(oh, "file"), *oo = json_get(oh, "ordinal");
                if (of && oo && of->num == file && oo->num == ord) { ERR(host, path, "host file %ld ordinal %ld already used by clubs[%d]", file, ord, j); break; }
            }
            unknown_keys(c, host, path);
        }
        if (area) rec.area = (uint16_t)str_add(c, area->str);
        unknown_keys(c, cl, path);
        bput(&c->club, &rec, sizeof rec);
    }
    free(per_file);
    (void)arr;
}

/* ---- positions: "3", "3-6"; references: "stage#3-6", "comp.id:stage#1" ------------------------------------------ */
/* Positions "N", "N-M" (1-based) or counted from the bottom "LN" (L1 = the last): encoded 1..127, or 128 + N for
   "LN" (the binary keeps the encoding: docs/format.md). */
static int pos_one(const char *s, char **e, int *v)
{
    int last = *s == 'L';
    long x = strtol(s + last, e, 10);
    if (*e == s + last || x < 1 || x > 127) return 0;
    *v = (int)x + (last ? 128 : 0);
    return 1;
}

static int positions(const char *s, int *a, int *b)
{
    char *e;
    if (!pos_one(s, &e, a)) return 0;
    *b = *a;
    if (*e == '-' && !pos_one(e + 1, &e, b)) return 0;
    return !*e;
}

static int pos_res(int enc, int size) { return enc > 128 ? size - (enc - 128) + 1 : enc; }

/* a plain outcome row covers group position pos for some group size gmin..gmax of its stage */
static int plain_covers(const SwcOutcome *o, int pos, int gmin, int gmax)
{
    int sz, lo, hi;
    for (sz = gmin; sz <= gmax; sz++) {
        lo = pos_res(o->from, sz); hi = pos_res(o->to, sz);
        if (lo > hi) { int t = lo; lo = hi; hi = t; }
        if (pos >= lo && pos <= hi) return 1;
    }
    return 0;
}

static int outc_ranked(const C *c, int j)
{
    int i;
    for (i = 0; i < (int)(c->ornk.n / sizeof(SwcOutRank)); i++) if (((const SwcOutRank *)c->ornk.p)[i].outc == j) return 1;
    return 0;
}

/* ---- competitions ------------------------------------------------------------------------------------------------ */
static const char *const KINDS[] = { NULL, "league", "cup", "league-cup", "supercup", "continental", "playoff", "tournament" };
static const char *const STYPES[] = { NULL, "round_robin", "groups", "league_phase", "knockout", "playoff", "split",
                                      "aggregate_table", "average_table", "single_match" };
static const char *const TIEBS[] = { NULL, "points", "goal_difference", "goals_for", "goals_against", "wins", "away_wins",
                                     "away_goals_for", "head_to_head_points", "head_to_head_goal_difference",
                                     "head_to_head_goals_for", "head_to_head_away_goals", "fair_play", "coefficient",
                                     "previous_stage_rank", "play_off_match", "draw_lots", "name", "faithful_1996" };
static const char *const DECIS[] = { NULL, "aggregate", "away_goals", "extra_time", "penalties", "better_placed", "replay",
                                     "draw_lots", "golden_goal" };
static const char *const TAGS[] = { NULL, "champion", "promoted", "relegated", "playoff", "playout", "continental", "qualified" };
static const char *const ZONES[] = { NULL, "CL", "EL", "CONF", "PROM", "P.OFF", "P.OUT", "RETR" };
static const char *const HOMES[] = { "draw", "better_placed", "better_placed_second_leg", "neutral", "fixed", "lower_league_first_leg",
                                     "lowest_entry", "lowest_entry_second_leg", "neutral_drawn" };   /* CI-C (engine_min 6, SEATS cups): 6 / 7 = SWC_HOME_LOWEST / LOWEST2; 8 is a JSON name only: home NEUTRAL + pairing PATHS */
static const char *const PAIRS[] = { "draw", "seeded", "bracket", "fixed", "ranked", "paths" };
static const char *const MODES[] = { "career", "season", "preset", "friendly" };

#define NE(a) ((int)(sizeof(a) / sizeof(a[0])))

static int enum_member(C *c, JNode *v, const char *key, const char *path, const char *const *names, int n)
{
    int k;
    char all[512];
    if (!v) return -1;
    if (v->type != J_STR) { ERR(v, path, "'%s' must be a string", key); return -1; }
    k = enum_of(v->str, names, n);
    if (k < 0) { list_names(all, sizeof all, names, n); ERR(v, path, "%s \"%s\" is not one of: %s", key, v->str, all); }
    return k;
}


/* the tie-break list: each entry is a criterion name, or {criterion, when} with when in always | more_than_two | exactly_two
   (the number of teams level at that step; Concacaf 12.6.5-12.6.7). The code byte carries `when` in bits 6-7 (0 = always: old specs unchanged). */
static uint16_t tieb_list(C *c, JNode *arr, const char *path, int *count)
{
    static const char *const WHENS[] = { "always", "more_than_two", "exactly_two" };
    uint16_t at = (uint16_t)c->tieb.n;
    uint8_t zero = 0;
    JNode *m;
    int k = 0;
    for (m = arr ? arr->child : NULL; m; m = m->next) {
        JNode *crit = m, *wh = NULL;
        int e, w = 0;
        if (m->type == J_OBJ) {
            crit = need(c, m, "criterion", J_STR, path);
            wh = opt(c, m, "when", J_STR, path);
            if (wh) {
                for (w = 0; w < 3 && strcmp(WHENS[w], wh->str); w++) ;
                if (w == 3) { ERR(wh, path, "tie-breaker when: always, more_than_two or exactly_two"); w = 0; }
            }
            unknown_keys(c, m, path);
            if (!crit) continue;
        }
        e = enum_member(c, crit, "tie-breaker", path, TIEBS, NE(TIEBS));
        if (e > 0 && w && strncmp(TIEBS[e], "head_to_head", 12)) ERR(wh, path, "tie-breaker when applies to the head-to-head criteria only");
        if (e > 0) { uint8_t u = (uint8_t)(e | (w << 6)); bput(&c->tieb, &u, 1); k++; }
    }
    bput(&c->tieb, &zero, 1);
    if (count) *count = k;
    return at;
}

static uint16_t code_list(C *c, Buf *b, JNode *arr, const char *key, const char *path, const char *const *names, int n,
                          int *count)
{
    uint16_t at = (uint16_t)b->n;
    uint8_t zero = 0;
    JNode *m;
    int k = 0;
    for (m = arr ? arr->child : NULL; m; m = m->next) {
        int e = enum_member(c, m, key, path, names, n);
        if (e > 0) { uint8_t u = (uint8_t)e; bput(b, &u, 1); k++; }
    }
    bput(b, &zero, 1);
    if (count) *count = k;
    return at;
}

/* stage teams, for range checks of outcomes / entrants (0 = unknown yet) */
typedef struct { const char *id; int teams, first, n, type, groups, gmin, gmax, per_group, last_ties; } StageInfo;

static int stage_index(StageInfo *si, int n, const char *id)
{
    int i;
    for (i = 0; i < n; i++) if (!strcmp(si[i].id, id)) return i;
    return -1;
}


/* ---- national teams (v1.x additions) ------------------------------------------------------------------------------ */
static char *g_ntreg; static size_t g_ntreg_len;
void swcc_set_nt_registry(const char *json, size_t len)
{
    free(g_ntreg); g_ntreg = NULL; g_ntreg_len = 0;
    if (json) { g_ntreg = (char *)malloc(len + 1); if (g_ntreg) { memcpy(g_ntreg, json, len); g_ntreg[len] = 0; g_ntreg_len = len; } }
}

static const char *const CONFS[] = { "UEFA", "CAF", "CONMEBOL", "CONCACAF", "AFC", "OFC", "FIFA" };   /* (FIFA: a world-level nations competition, the World Cup / the intercontinental play-off; index 6, never a confederation window)

/* the registry slot of a FIFA code, -1 when unknown */
static int nt_slot(C *c, const char *code)
{
    JNode *sl = c->ntreg ? json_get(c->ntreg, "slots") : NULL, *r;
    if (!sl || sl->type != J_ARR) return -1;
    for (r = sl->child; r; r = r->next) {
        JNode *f = json_get(r, "fifa"), *n = json_get(r, "slot");
        if (f && f->type == J_STR && !strcmp(f->str, code) && n && n->type == J_NUM) return (int)n->num;
    }
    return -1;
}

/* does competition ci's participants name nations (directly, or through the first competition it links from)? */
static int comp_nations(C *c, int ci, int depth)
{
    JNode *p = json_get(c->comps[ci], "participants"), *src;
    if (!p || p->type != J_OBJ || depth > 12) return 0;       /* (a source chain: the intercontinental play-off reaches the AFC first round through 5 competitions) */
    if (json_get(p, "nations")) return 1;
    if (json_get(p, "from") && json_get(p, "from")->type == J_STR && !strcmp(json_get(p, "from")->str, "confed")) return 1;   /* GAP-1: the confederation's nations */
    if (json_get(p, "from") && json_get(p, "from")->type == J_STR && !strcmp(json_get(p, "from")->str, "rank_band")) return 1;   /* GAP-10: a stored ranking's nations */
    src = json_get(p, "source");
    if (src && src->type == J_ARR && src->child && src->child->type == J_STR) {
        int k = find_comp(c, src->child->str);
        if (k >= 0 && k != ci) return comp_nations(c, k, depth + 1);
    }
    return 0;
}

/* the ONE reference object: {doc, article, url} */
static void ref_check(C *c, JNode *r, const char *path, const char *what)
{
    JNode *d, *a, *u;
    if (!r) { ERR(NULL, path, "%s: a 'ref' {doc, article, url} is required (a rule is cited from the official regulation, never invented)", what); return; }
    if (r->type != J_OBJ) { ERR(r, path, "%s: 'ref' is an object {doc, article, url}", what); return; }
    d = need(c, r, "doc", J_STR, path); a = need(c, r, "article", J_STR, path); u = need(c, r, "url", J_STR, path);
    if (d && !*d->str) ERR(d, path, "%s: ref.doc is empty", what);
    if (a && !*a->str) ERR(a, path, "%s: ref.article is empty", what);
    if (u && strncmp(u->str, "http://", 7) && strncmp(u->str, "https://", 8)) ERR(u, path, "%s: ref.url must start with http:// or https://", what);
    unknown_keys(c, r, path);
}

static void code_in_nations(C *c, JNode *m, JNode *nat, const char *p2, const char *what)
{
    JNode *o;
    for (o = nat ? nat->child : NULL; o; o = o->next) if (o->type == J_STR && !strcmp(o->str, m->str)) return;
    ERR(m, p2, "%s \"%s\" must also be in participants.nations", what, m->str);
}

/* FIFA window ids: w<yyyy>-<mm>. The host's window table (E4) is not there yet: until it lands, this explicit list stands in for
   it, and an id outside it is refused. Add an id here only together with the competition that uses it. */
static int window_id_ok(const char *s)
{
    int i;
    if (s[0] != 'w' || (strlen(s) != 8 && strlen(s) != 9) || s[5] != '-') return 0;   /* w<yyyy>-<mm>[a-z]: E4's keys */
    if (strlen(s) == 9 && (s[8] < 'a' || s[8] > 'z')) return 0;
    for (i = 1; i < 8; i++) if (i != 5 && (s[i] < '0' || s[i] > '9')) return 0;
    return (s[6] == '0' && s[7] >= '1' && s[7] <= '9') || (s[6] == '1' && s[7] >= '0' && s[7] <= '2');
}
static int window_id_known(const char *s)
{
#include "swcc_windows.inc"                 /* K[]: the keys of internal/natcomp2627/fifa_windows_2627.json, generated by
                                           tools/fifawin.py -inc (E4: the table is the one source; w2026-10 / w2027-10 do not exist) */
    int i;
    for (i = 0; K[i]; i++) if (!strcmp(K[i], s)) return 1;
    return 0;
}


/* ---- national teams: knockout members (draw / pairs / entrant selectors) and the world's `rankings` ------------------ */
static int nations_count(C *c, const char *comp_id)
{
    int k = find_comp(c, comp_id);
    JNode *p, *n;
    if (k < 0) return -1;
    p = json_get(c->comps[k], "participants");
    n = p && p->type == J_OBJ ? json_get(p, "nations") : NULL;
    if (n && n->type == J_ARR) return n->n;
    n = p && p->type == J_OBJ ? json_get(p, "from") : NULL;         /* a stored ranking's band (GAP-10 (b), row 54 MC 01/12: UNL 2028-29's leagues): */
    if (n && n->type == J_STR && !strcmp(n->str, "rank_band")) {    /* its places count (swcc checks count == places at the participants) */
        n = json_get(p, "count");
        return n && n->type == J_NUM && n->num > 0 ? (int)n->num : -1;
    }
    return -1;
}

static int places_range(const char *s, int *a, int *b)       /* "5-8" or "7" */
{
    char *e;
    long x = strtol(s, &e, 10), y;
    if (e == s || x < 1) return 0;
    if (!*e) { *a = *b = (int)x; return 1; }
    if (*e != '-') return 0;
    s = e + 1; y = strtol(s, &e, 10);
    if (e == s || *e || y < x) return 0;
    *a = (int)x; *b = (int)y;
    return 1;
}


/* global STAG index of stage `sid` of competition k (stages are numbered in competition order), -1 if none */
static int stage_gindex(C *c, int k, const char *sid)
{
    int i, base = 0, j = 0;
    JNode *sts, *s;
    for (i = 0; i < k; i++) { sts = json_get(c->comps[i], "stages"); base += sts && sts->type == J_ARR ? sts->n : 0; }
    sts = json_get(c->comps[k], "stages");
    for (s = sts && sts->type == J_ARR ? sts->child : NULL; s; s = s->next, j++) {
        JNode *id = json_get(s, "id");
        if (id && id->type == J_STR && !strcmp(id->str, sid)) return base + j;
    }
    return -1;
}
static int pos_mask_of(JNode *gp)                     /* group_pos: a number or a list of numbers 1..8 -> bit mask */
{
    int m = 0;
    JNode *g;
    if (!gp) return 0;
    if (gp->type == J_NUM) return gp->num >= 1 && gp->num <= 8 ? 1 << ((int)gp->num - 1) : 0;
    if (gp->type == J_ARR) for (g = gp->child; g; g = g->next) if (g->type == J_NUM && g->num >= 1 && g->num <= 8) m |= 1 << ((int)g->num - 1);
    return m;
}
static void put_koen(C *c, int stage, int kind, int pos_mask, int from, int league, int lo, int hi, int count, int sel)
{
    SwcKoen k; k.stage = (uint16_t)stage; k.kind = (uint8_t)kind; k.pos_mask = (uint8_t)pos_mask; k.from = (uint16_t)from;
    k.league = (uint16_t)league; k.rank_lo = (uint8_t)lo; k.rank_hi = (uint8_t)hi; k.count = (uint8_t)count; k.sel = (uint8_t)sel;
    bput(&c->koen, &k, sizeof k);
    c->ko_used = 1;
}
static int stored_kind(const char *s)          /* "prev.<name>" -> SWC_STORED_* (append-only registry), 0 = unknown */
{
    if (strncmp(s, "prev.", 5)) return 0;
    if (!strcmp(s + 5, "final_overall")) return SWC_STORED_FINAL_OVERALL;
    return 0;
}
/* GAP-10 (a), MC 30/11: a rank_band's source. "prev.<kind>" = THIS competition's previous edition: comp 0xFFFF, add = -period (the
   competition's or the spec's template period, years = seasons; none = refused). "rank:<comp>@<add>.<kind>" = competition <comp> of this
   spec, the edition `add` seasons from the reader's (signed, never 0: a comp reading its own running edition). 1 ok (*kind, *comp,
   *add set), 0 an error reported. */
static int band_source(C *c, JNode *sk, int ci, const char *path, int *kind, int *comp, int *add)
{
    const char *s = sk->str, *at, *dot;
    char id[64];
    long a;
    if (!strncmp(s, "prev.", 5)) {
        JNode *t = json_get(c->comps[ci], "template"), *pr;
        if (!t) t = json_get(c->root, "template");
        pr = t && t->type == J_OBJ ? json_get(t, "period") : NULL;
        if (!(*kind = stored_kind(s))) { ERR(sk, path, "'stored': \"%s\": kinds: final_overall", s); return 0; }
        if (!pr || pr->type != J_NUM || pr->num < 1 || pr->num > 8) {
            ERR(sk, path, "'stored': \"prev.<kind>\" needs a template {period} (the previous edition is period seasons back; the add is -period)");
            return 0;
        }
        *comp = 0xFFFF; *add = -(int)pr->num;
        return 1;
    }
    if (strncmp(s, "rank:", 5) || !(at = strchr(s + 5, '@')) || !(dot = strchr(at, '.')) || at - (s + 5) < 1 || at - (s + 5) >= (long)sizeof id) {
        ERR(sk, path, "'stored': \"prev.<kind>\" or \"rank:<comp>@<add>.<kind>\" (add: signed seasons, e.g. rank:nl@+2.final_overall)");
        return 0;
    }
    memcpy(id, s + 5, (size_t)(at - (s + 5))); id[at - (s + 5)] = 0;
    {   char num[16], kb[64], *e;
        if (dot - at - 1 < 2 || dot - at - 1 >= (long)sizeof num || (at[1] != '+' && at[1] != '-')) {
            ERR(sk, path, "'stored': rank:%s@<add>: the add is signed (+N / -N seasons)", id); return 0; }
        memcpy(num, at + 1, (size_t)(dot - at - 1)); num[dot - at - 1] = 0;
        a = strtol(num, &e, 10);
        if (*e || !a || a < -127 || a > 127) { ERR(sk, path, "'stored': rank:%s@%s: the add is -127..127 seasons and never 0 (0 = the comp's own running edition)", id, num); return 0; }
        snprintf(kb, sizeof kb, "prev.%s", dot + 1);
        if (!(*kind = stored_kind(kb))) { ERR(sk, path, "'stored': rank:...%s: kinds: final_overall", dot); return 0; }
    }
    if (strchr(id, '/')) {                       /* row 55 (MC 30/11): "rank:<spec>/<comp>@<add>.<kind>" = competition <comp> of ANOTHER spec of
                                                    the same NT build (the UNL 2028-29 league phase reads UNL 2026-27's record): league = 0x8000 |
                                                    the string "<spec>/<comp>" (the adapter resolves it to that spec's plan index, or refuses); always
                                                    an EARLIER edition (add < 0: the record exists only after the source edition's season end) */
        char *sl = strchr(id, '/');
        JNode *me = json_get(c->root, "id");
        uint32_t off;
        *sl = 0;
        if (!id_ok(id, NULL) || !id_ok(sl + 1, NULL) || strchr(sl + 1, '/')) {
            *sl = '/'; ERR(sk, path, "'stored': rank:%s: <spec>/<comp> are two ids", id); return 0; }
        if (me && me->type == J_STR && !strcmp(me->str, id)) {
            *sl = '/'; ERR(sk, path, "'stored': rank:%s: this spec's own competition: write rank:<comp>@<add>", id); return 0; }
        *sl = '/';
        if (a >= 0) { ERR(sk, path, "'stored': rank:%s@%+ld: another spec is read at an EARLIER edition only (add < 0)", id, a); return 0; }
        if ((off = str_add(c, id)) >= 0x7FFF) { ERR(sk, path, "'stored': rank:%s: string table past 32 KB", id); return 0; }
        *comp = (int)(0x8000u | off);
        *add = (int)a;
        return 1;
    }
    if ((*comp = find_comp(c, id)) < 0) { ERR(sk, path, "'stored': rank:%s: no competition \"%s\" in this spec", id, id); return 0; }
    *add = (int)a;
    return 1;
}
/* POF: a stored ranking's "rank:<spec>/<comp>@..." names this spec itself (1) */
static int stored_self(C *c, const char *s)
{
    JNode *me = json_get(c->root, "id");
    const char *sl = strchr(s, '/');
    return sl && me && me->type == J_STR && strlen(me->str) == (size_t)(sl - (s + 5)) && !strncmp(s + 5, me->str, (size_t)(sl - (s + 5)));
}
static int ranking_index(C *c, const char *id)
{
    JNode *rs = json_get(c->root, "rankings"), *q;
    int i = 0;
    for (q = rs && rs->type == J_ARR ? rs->child : NULL; q; q = q->next, i++) { JNode *x = json_get(q, "id"); if (x && x->type == J_STR && !strcmp(x->str, id)) return json_get(q, "stored") ? -1 : i; }
    return -1;                                   /* (a stored ranking (POF) is no comparator / pot source: only a RANK EXCL selector reads it) */
}
static void put_kodr(C *c, int round, int kind, int idx, int a, int b, int cc)
{
    SwcKodr d; d.round = (uint16_t)round; d.kind = (uint8_t)kind; d.idx = (uint8_t)idx; d.a = (uint16_t)a; d.b = (uint16_t)b; d.c = (uint16_t)cc; d.d = 0;
    bput(&c->kodr, &d, sizeof d); c->ko_used = 1;
}
static void put_nrnk(C *c, int ranking, int kind, int idx, int a, int b, int cc, int d)
{
    SwcNrnk r; r.ranking = (uint16_t)ranking; r.kind = (uint8_t)kind; r.idx = (uint8_t)idx; r.a = (uint16_t)a; r.b = (uint16_t)b; r.c = (uint16_t)cc; r.d = (uint16_t)d;
    bput(&c->nrnk, &r, sizeof r); c->ko_used = 1;
}


/* CI-C: the seats a ranked side (selector a, order b) of a seats cup can hold: a seats selector -> its seat; a winners selector -> the
   seats entered at an earlier stage of the cup (lo..hi). 0 = not decidable (no seats cup) */
static int seat_range(C *c, JNode *ents, int a, int b, int stage, int *lo, int *hi)
{
    JNode *s = ents && ents->type == J_ARR ? ents->child : NULL, *ns;
    int k;
    for (k = 0; s && k < a; k++) s = s->next;
    if (!s || !c->cur_seats) return 0;
    if ((ns = json_get(s, "seats")) && ns->type == J_ARR) {
        JNode *m = ns->child;
        for (k = 1; m && k < b; k++) m = m->next;
        if (!m || m->type != J_NUM) return 0;
        *lo = *hi = (int)m->num;
        return 1;
    }
    *lo = 99; *hi = 0;
    for (k = 1; k <= c->cur_seats; k++) if (c->seat_used[k] && c->seat_stage[k] < stage) { if (k < *lo) *lo = k; if (k > *hi) *hi = k; }
    return *hi > 0;
}

/* pairing "ranked" (deterministic, no RNG): pairs_by_rank [{home: {selector, order}, away: {selector, order}}] + pairs_by_rank_ref.
   Every slot (selector i, order k) of the stage's entrants selectors is used exactly once; encodes KODR RPAIR rows. */
static void nt_ranked(C *c, JNode *r, const char *rp, long ties, int pr, int round, JNode *ents, JNode *pb)
{
    char p2[400];
    int sel_n[8] = { 0 }, nsel = 0, used[8][65], si2, k;
    JNode *s, *pair;
    int pi = 0;
    pathf(p2, sizeof p2, "%s.pairs_by_rank", rp);
    memset(used, 0, sizeof used);
    if (pr != 4) ERR(r, rp, "pairs_by_rank goes with \"pairing\": \"ranked\"");
    if (!pb) { ERR(r, rp, "a ranked round lists its 'pairs_by_rank'"); return; }
    if (json_get(r, "draw") || json_get(r, "pairs")) ERR(r, rp, "ranked pairing excludes draw and pairs");
    if (pb->type != J_ARR) { ERR(pb, p2, "pairs_by_rank is a list of {home, away}"); return; }
    if (pb->n != ties) ERR(pb, p2, "%d pairs listed, 'ties' says %ld", pb->n, ties);
    for (s = ents && ents->type == J_ARR ? ents->child : NULL; s && nsel < 8; s = s->next, nsel++) {
        JNode *ns = json_get(s, "nations"), *cn = json_get(s, "count");
        if (!ns) ns = json_get(s, "seats");                  /* CI-C */
        sel_n[nsel] = ns && ns->type == J_ARR ? ns->n : (cn && cn->type == J_NUM ? (int)cn->num : 0);
        if (sel_n[nsel] > 64) sel_n[nsel] = 64;
    }
    if (!nsel) ERR(pb, p2, "ranked pairing needs the stage's 'entrants' selectors");
    for (pair = pb->child; pair; pair = pair->next, pi++) {
        int side, ref2[2] = { 0, 0 };
        if (pair->type != J_OBJ) { ERR(pair, p2, "pairs_by_rank[%d]: {home: {selector, order}, away: {selector, order}}", pi); continue; }
        for (side = 0; side < 2; side++) {
            JNode *sl = need(c, pair, side ? "away" : "home", J_OBJ, p2), *se, *od;
            long a = 0, b = 0;
            if (!sl) continue;
            se = need(c, sl, "selector", J_NUM, p2); od = need(c, sl, "order", J_NUM, p2);
            if (!int_in(c, se, "selector", p2, 0, 7, &a) || !int_in(c, od, "order", p2, 1, 64, &b)) continue;
            if (a >= nsel) { ERR(se, p2, "pairs_by_rank[%d]: selector %ld is not one of the stage's %d selectors", pi, a, nsel); continue; }
            if (b > sel_n[a]) { ERR(od, p2, "pairs_by_rank[%d]: order %ld, but selector %ld has %d teams", pi, b, a, sel_n[a]); continue; }
            if (used[a][b]++) ERR(sl, p2, "pairs_by_rank[%d]: slot (selector %ld, order %ld) is used twice", pi, a, b);
            ref2[side] = (int)(a | (b << 8));
            unknown_keys(c, sl, p2);
        }
        unknown_keys(c, pair, p2);
        if (c->cur_seats) {                              /* CI-C: authored lower seat first (legs 2: the higher seat hosts leg 1) */
            JNode *hm = json_get(r, "home"), *lg = json_get(r, "legs");
            int l2 = lg && lg->type == J_NUM && lg->num == 2, hl, hh, al, ah, st = (int)(c->stag.n / sizeof(SwcStage));
            if (hm && hm->type == J_STR && (!strcmp(hm->str, "lowest_entry") || !strcmp(hm->str, "lowest_entry_second_leg")) &&
                seat_range(c, ents, ref2[0] & 0xFF, ref2[0] >> 8, st, &hl, &hh) && seat_range(c, ents, ref2[1] & 0xFF, ref2[1] >> 8, st, &al, &ah)) {
                if (l2 ? !(hl > ah) : !(hh < al))
                    ERR(pair, p2, "pairs_by_rank[%d]: home seats %d-%d, away %d-%d: a lowest_entry pair is authored with the %s seat at home", pi, hl, hh, al, ah, l2 ? "higher (leg 1)" : "lower");
            }
        }
        put_kodr(c, round, SWC_KODR_RPAIR, pi, ref2[0], ref2[1], 0);
    }
    for (si2 = 0; si2 < nsel; si2++) for (k = 1; k <= sel_n[si2]; k++) if (!used[si2][k]) { ERR(pb, p2, "slot (selector %d, order %d) is left unfilled", si2, k); si2 = nsel; break; }
    ref_check(c, json_get(r, "pairs_by_rank_ref"), p2, "ranked pairing");
}

/* pairing "ranked" by group (WC 2030 round of 32; KODR TPAIR, engine_min 4): pairs_by_group [{home: {selector, group}, away: {selector, group} | {third_of: {selector, winner_group}}}] +
   third_alloc {table, ref}. group = 1..12 (1 = group A); winner_group must be one of the Annex C slots A B D E G I K L = 1 2 4 5 7 9 11 12; every (selector, group) side once. */
static void nt_group_pairs(C *c, JNode *r, const char *rp, long ties, int pr, int round, JNode *ents, JNode *pb)
{
    static const int slot_of[13] = { -1, 0, 1, -1, 2, 3, -1, 4, -1, 5, -1, 6, 7 };
    char p2[400];
    int nsel = 0, used[8][13], pi = 0, nthird = 0;
    JNode *s, *pair, *al = json_get(r, "third_alloc");
    pathf(p2, sizeof p2, "%s.pairs_by_group", rp);
    memset(used, 0, sizeof used);
    if (pr != 4) ERR(r, rp, "pairs_by_group goes with \"pairing\": \"ranked\"");
    if (json_get(r, "draw") || json_get(r, "pairs") || json_get(r, "pairs_by_rank")) ERR(r, rp, "pairs_by_group excludes draw, pairs and pairs_by_rank");
    if (pb->type != J_ARR) { ERR(pb, p2, "pairs_by_group is a list of {home, away}"); return; }
    if (pb->n != ties) ERR(pb, p2, "%d pairs listed, 'ties' says %ld", pb->n, ties);
    for (s = ents && ents->type == J_ARR ? ents->child : NULL; s && nsel < 8; s = s->next) nsel++;
    if (!nsel) ERR(pb, p2, "pairs_by_group needs the stage's 'entrants' selectors");
    for (pair = pb->child; pair; pair = pair->next, pi++) {
        int side, ref2[2] = { 0, 0 }, slot = 0xFF;
        if (pair->type != J_OBJ) { ERR(pair, p2, "pairs_by_group[%d]: {home, away}", pi); continue; }
        for (side = 0; side < 2; side++) {
            JNode *sl = need(c, pair, side ? "away" : "home", J_OBJ, p2), *se, *gr, *t3;
            long a = 0, g = 0;
            if (!sl) continue;
            t3 = side ? json_get(sl, "third_of") : NULL;
            if (t3) {
                if (t3->type != J_OBJ) { ERR(t3, p2, "third_of: {selector, winner_group}"); continue; }
                se = need(c, t3, "selector", J_NUM, p2); gr = need(c, t3, "winner_group", J_NUM, p2);
                if (!int_in(c, se, "selector", p2, 0, 7, &a) || !int_in(c, gr, "winner_group", p2, 1, 12, &g)) continue;
                if (slot_of[g] < 0) { ERR(gr, p2, "pairs_by_group[%d]: group %ld has no Annex C third (only A B D E G I K L)", pi, g); continue; }
                if (a >= nsel) { ERR(se, p2, "pairs_by_group[%d]: selector %ld is not one of the stage's %d selectors", pi, a, nsel); continue; }
                slot = slot_of[g]; ref2[1] = (int)a; nthird++;
                unknown_keys(c, t3, p2);
            } else {
                se = need(c, sl, "selector", J_NUM, p2); gr = need(c, sl, "group", J_NUM, p2);
                if (!int_in(c, se, "selector", p2, 0, 7, &a) || !int_in(c, gr, "group", p2, 1, 12, &g)) continue;
                if (a >= nsel) { ERR(se, p2, "pairs_by_group[%d]: selector %ld is not one of the stage's %d selectors", pi, a, nsel); continue; }
                if (used[a][g]++) ERR(sl, p2, "pairs_by_group[%d]: (selector %ld, group %ld) is used twice", pi, a, g);
                ref2[side] = (int)(a | ((g - 1) << 8));
            }
            unknown_keys(c, sl, p2);
        }
        unknown_keys(c, pair, p2);
        put_kodr(c, round, SWC_KODR_TPAIR, 0, ref2[0], ref2[1], slot);
        c->v4_used = 1;
    }
    if (nthird && !al) ERR(r, rp, "thirds named: the round needs 'third_alloc' {table, ref} (the Annex C table is NTPLAN data)");
    if (nthird && al) {
        JNode *tb = json_get(al, "table");
        if (!tb || tb->type != J_STR || strcmp(tb->str, "annex_c_2026")) ERR(al, rp, "third_alloc.table: \"annex_c_2026\" (the only table the engine ships)");
        ref_check(c, json_get(al, "ref"), rp, "third_alloc");
    }
    if (!nthird && al) ERR(al, rp, "third_alloc without a third_of side");
    ref_check(c, json_get(r, "pairs_by_group_ref"), p2, "pair by group");
}

/* one round of a nations knockout stage: `draw` XOR `pairs` (the real draw), both cited; encodes KODR rows.
   `ents` = the stage's entrants selectors (for the pots' membership), round = the ROUN index of this round */
static void nt_round(C *c, JNode *r, const char *rp, long ties, int pr, int round, JNode *ents)
{
    JNode *dr = json_get(r, "draw"), *pa = json_get(r, "pairs"), *pr2 = json_get(r, "pairs_by_rank"), *v;
    int pairing_fixed = pr == 3;
    char p2[400];
    if (json_get(r, "pairs_by_group")) nt_group_pairs(c, r, rp, ties, pr, round, ents, json_get(r, "pairs_by_group"));
    else if (pr2 || pr == 4) nt_ranked(c, r, rp, ties, pr, round, ents, pr2);
    if (dr && pa) ERR(dr, rp, "draw and pairs (the real draw) are exclusive");
    if (pa) {
        JNode *pair, *q;
        int pi = 0;
        pathf(p2, sizeof p2, "%s.pairs", rp);
        if (!pairing_fixed) ERR(pa, p2, "pairs need \"pairing\": \"fixed\"");
        if (pa->type != J_ARR) { ERR(pa, p2, "pairs is a list of [home, away] FIFA codes"); return; }
        if (pa->n != ties) ERR(pa, p2, "%d pairs listed, 'ties' says %ld", pa->n, ties);
        for (pair = pa->child; pair; pair = pair->next, pi++) {
            int k, slot[2] = { 0, 0 };
            if (pair->type != J_ARR || pair->n != 2) { ERR(pair, p2, "pairs[%d]: [home code, away code]", pi); continue; }
            for (k = 0; k < 2; k++) {
                JNode *m = json_at(pair, k);
                if (m->type != J_STR) { ERR(m, p2, "pairs[%d]: a FIFA code is a string", pi); continue; }
                if (c->ntreg) { int sl = nt_slot(c, m->str); if (sl < 0) ERR(m, p2, "pairs[%d]: \"%s\" is not in the NT registry", pi, m->str); else slot[k] = sl; }
                for (q = pa->child; q != pair; q = q->next) {
                    JNode *a = json_at(q, 0), *b = json_at(q, 1);
                    if (q->type == J_ARR && q->n == 2 && ((a->type == J_STR && !strcmp(a->str, m->str)) || (b->type == J_STR && !strcmp(b->str, m->str))))
                        { ERR(m, p2, "pairs[%d]: \"%s\" is drawn twice in this round", pi, m->str); break; }
                }
            }
            { JNode *a = json_at(pair, 0), *b = json_at(pair, 1);
              if (a->type == J_STR && b->type == J_STR && !strcmp(a->str, b->str)) ERR(b, p2, "pairs[%d]: a nation cannot play itself", pi); }
            put_kodr(c, round, SWC_KODR_PAIR, pi, slot[0], slot[1], 0);
        }
        v = json_get(r, "pairs_ref"); ref_check(c, v, p2, "pairs (the real draw)");
    } else if (pairing_fixed) ERR(r, rp, "a nations round with pairing \"fixed\" lists its 'pairs' (codes)");
    if (dr) {
        JNode *pots, *po, *cons, *l1;
        int npot = 0, leg1 = 0xFFFF, flags = 0, pi, nsel = 0;
        int unit_cover[8][9] = { { 0 } };                       /* selector i, position p (0 = whole selector): pots covering it */
        int sel_pos[8] = { 0 }, sel_kind[8] = { 0 };
        JNode *s;
        size_t at;
        pathf(p2, sizeof p2, "%s.draw", rp);
        if (dr->type != J_OBJ) { ERR(dr, p2, "draw is an object {pots, constraints, leg1_host, ref}"); return; }
        at = c->kodr.n;
        put_kodr(c, round, SWC_KODR_DRAW, 0, 0, 0xFFFF, 0);           /* the header row, filled in below (it precedes the POT rows) */
        for (s = ents && ents->type == J_ARR ? ents->child : NULL; s && nsel < 8; s = s->next, nsel++) {
            JNode *fr = json_get(s, "from");
            sel_kind[nsel] = fr && fr->type == J_STR && !strncmp(fr->str, "rank:", 5);
            sel_pos[nsel] = sel_kind[nsel] ? 0 : pos_mask_of(json_get(s, "group_pos"));
        }
        pots = need(c, dr, "pots", J_ARR, p2);
        l1 = need(c, dr, "leg1_host", J_STR, p2);
        for (po = pots ? pots->child : NULL, pi = 0; po; po = po->next, npot++, pi++) {
            JNode *id = po->type == J_OBJ ? need(c, po, "id", J_STR, p2) : NULL, *q, *gp, *sl;
            int smask = 0, pmask = 0;
            if (po->type != J_OBJ) { ERR(po, p2, "a pot is an object {id, group_pos | selectors}"); continue; }
            json_get(po, "label");
            for (q = pots->child; q != po; q = q->next) { JNode *o = json_get(q, "id"); if (id && o && o->type == J_STR && !strcmp(o->str, id->str)) ERR(po, p2, "pot \"%s\" listed twice", id->str); }
            if (id && l1 && !strcmp(id->str, l1->str)) leg1 = pi;
            gp = json_get(po, "group_pos"); sl = json_get(po, "selectors");
            if ((gp != NULL) == (sl != NULL)) ERR(po, p2, "pot \"%s\": exactly one of group_pos or selectors says who is in it", id ? id->str : "?");
            if (gp) {
                int i;
                pmask = pos_mask_of(gp);
                if (!pmask) ERR(gp, p2, "pot group_pos: numbers 1..8");
                for (i = 0; i < nsel; i++) if (!sel_kind[i]) {
                    int pp;
                    for (pp = 1; pp <= 8; pp++) if ((pmask & (1 << (pp - 1))) && (sel_pos[i] & (1 << (pp - 1)))) unit_cover[i][pp]++;
                }
            }
            if (sl && sl->type == J_ARR) {
                JNode *e;
                for (e = sl->child; e; e = e->next) {
                    if (e->type != J_NUM || e->num < 0 || e->num >= nsel) { ERR(e, p2, "pot selectors: indices of the stage's entrants selectors (0..%d)", nsel - 1); continue; }
                    smask |= 1 << (int)e->num;
                    { int i = (int)e->num, pp;
                      if (sel_kind[i]) unit_cover[i][0]++;
                      else for (pp = 1; pp <= 8; pp++) if (sel_pos[i] & (1 << (pp - 1))) unit_cover[i][pp]++; }
                }
            } else if (sl) ERR(sl, p2, "pot selectors is a list of selector indices");
            put_kodr(c, round, SWC_KODR_POT, pi, smask, pmask, 0);
            unknown_keys(c, po, p2);
        }
        if (pots && npot < 2) ERR(pots, p2, "a draw needs at least two pots (seeded / unseeded)");
        if (l1) {
            if (leg1 == 0xFFFF && strcmp(l1->str, "lower_league")) ERR(l1, p2, "leg1_host must name a pot id (or \"lower_league\"): \"%s\" is neither", l1->str);
            else if (leg1 != 0xFFFF) flags |= SWC_KODR_F_LEG1POT;
        }
        if (nsel) {
            int i, pp;
            for (i = 0; i < nsel; i++) {
                if (sel_kind[i]) { if (unit_cover[i][0] != 1) ERR(dr, p2, "selector %d is in %d pots (exactly one)", i, unit_cover[i][0]); }
                else for (pp = 1; pp <= 8; pp++) if ((sel_pos[i] & (1 << (pp - 1))) && unit_cover[i][pp] != 1)
                    ERR(dr, p2, "selector %d position %d is in %d pots (exactly one)", i, pp, unit_cover[i][pp]);
            }
        }
        if ((cons = opt(c, dr, "constraints", J_ARR, p2))) {
            for (po = cons->child; po; po = po->next)
                if (po->type != J_STR || strcmp(po->str, "different_group")) ERR(po, p2, "constraints: only \"different_group\" in this schema");
                else flags |= SWC_KODR_F_DIFFGROUP;
        }
        json_get(dr, "extra_conditions");
        ref_check(c, json_get(dr, "ref"), p2, "draw");
        unknown_keys(c, dr, p2);
        { SwcKodr *h = (SwcKodr *)((uint8_t *)c->kodr.p + at); h->a = (uint16_t)flags; h->b = (uint16_t)leg1; h->c = (uint16_t)npot; }
    }
}

/* the round 0 of a "paths" pairing (WC26 European play-offs, engine_min 4; FIFA UEFA Additional Competition Information pt 7, 9):
   draw {pots: 4 x {pot 1..4, from_selector, size, order "fifa_ranking" | "selector"}, clashes: [{clash: [A, B], ref}], ref}
   -> KODR RPOT rows (pot idx = pot - 1) + NGDR PAIR a = 0 rows on this stage (the engine's paths draw keeps two such nations apart) */
static void nt_paths(C *c, JNode *r, const char *rp, long ties, int round, JNode *ents, int me)
{
    static const char *const ORD[] = { "fifa_ranking", "selector" };
    JNode *dr = json_get(r, "draw"), *pots, *po, *cl, *q, *s;
    int sel_n[8] = { 0 }, got[8] = { 0 }, nsel = 0, pi = 0, i, npair = 0;
    uint16_t px[32], py[32];
    char p2[400];
    pathf(p2, sizeof p2, "%s.draw", rp);
    if (json_get(r, "pairs") || json_get(r, "pairs_by_rank")) ERR(r, rp, "pairing \"paths\": the paths are drawn (no pairs)");
    if (!dr || dr->type != J_OBJ) { ERR(r, rp, "pairing \"paths\": round 0 has a 'draw' {pots, clashes, ref}"); return; }
    if (ties & 1) ERR(r, rp, "pairing \"paths\": %ld ties, two per path", ties);
    for (s = ents && ents->type == J_ARR ? ents->child : NULL; s && nsel < 8; s = s->next, nsel++) {
        JNode *ns = json_get(s, "nations"), *cn = json_get(s, "count");
        sel_n[nsel] = ns && ns->type == J_ARR ? ns->n : cn && cn->type == J_NUM ? (int)cn->num : 0;
    }
    if (!nsel) ERR(r, rp, "pairing \"paths\" needs the stage's 'entrants' selectors");
    pots = need(c, dr, "pots", J_ARR, p2);
    if (pots && pots->n != 4) ERR(pots, p2, "a paths draw has 4 pots (pot 1 v pot 4, pot 2 v pot 3 in each path), %d listed", pots->n);
    for (po = pots ? pots->child : NULL; po; po = po->next, pi++) {
        long pv = 0, fs = 0, sz = 0;
        int o;
        if (po->type != J_OBJ) { ERR(po, p2, "a pot is an object {pot, from_selector, size, order}"); continue; }
        if (int_in(c, need(c, po, "pot", J_NUM, p2), "pot", p2, 1, 4, &pv) && pv != pi + 1) ERR(po, p2, "pots in order: pot %d listed %d-th", (int)pv, pi + 1);
        if (!int_in(c, need(c, po, "from_selector", J_NUM, p2), "from_selector", p2, 0, nsel ? nsel - 1 : 0, &fs)) fs = -1;
        int_in(c, need(c, po, "size", J_NUM, p2), "size", p2, 1, 64, &sz);
        if (sz && sz * 2 != ties) ERR(po, p2, "pot %d: size %ld, a path takes one team of each pot (%ld paths)", pi + 1, sz, ties / 2);
        o = enum_member(c, need(c, po, "order", J_STR, p2), "order", p2, ORD, NE(ORD));
        if (fs >= 0 && fs < 8) got[fs] += (int)sz;
        if (pi < 4 && fs >= 0 && o >= 0) put_kodr(c, round, SWC_KODR_RPOT, pi, (int)fs, (int)sz, o);
        unknown_keys(c, po, p2);
    }
    for (i = 0; i < nsel; i++) if (got[i] != sel_n[i]) ERR(pots, p2, "selector %d: its %d teams, the pots take %d", i, sel_n[i], got[i]);
    if ((cl = opt(c, dr, "clashes", J_ARR, p2))) {
        if (c->ngdr.n && ((const SwcGdr *)c->ngdr.p)[c->ngdr.n / sizeof(SwcGdr) - 1].stage > me) ERR(cl, p2, "clashes: list this competition after the ones whose groups draws have rules");
        for (q = cl->child, i = 0; q; q = q->next, i++) {
            JNode *pr = q->type == J_OBJ ? json_get(q, "clash") : NULL;
            SwcGdr g;
            int x, y, k;
            char p3[420];
            snprintf(p3, sizeof p3, "%s.clashes[%d]", p2, i);
            if (!pr || pr->type != J_ARR || pr->n != 2 || pr->child->type != J_STR || pr->child->next->type != J_STR) { ERR(q, p3, "a clash is {clash: [code, code], ref}"); continue; }
            ref_check(c, json_get(q, "ref"), p3, "paths clash");
            unknown_keys(c, q, p3);
            x = nt_slot(c, pr->child->str); y = nt_slot(c, pr->child->next->str);
            if (x < 0 || y < 0) { ERR(pr, p3, "%s is not in the NT registry", x < 0 ? pr->child->str : pr->child->next->str); continue; }
            if (x == y) { ERR(pr, p3, "a pair of one nation"); continue; }
            for (k = 0; k < npair && !((px[k] == x && py[k] == y) || (px[k] == y && py[k] == x)); k++) {}
            if (k < npair) { ERR(pr, p3, "the pair %s / %s is listed twice", pr->child->str, pr->child->next->str); continue; }
            if (npair == 32) { ERR(pr, p3, "at most 32 clashes in one paths draw"); continue; }
            px[npair] = (uint16_t)x; py[npair++] = (uint16_t)y;
            memset(&g, 0, sizeof g); g.stage = (uint16_t)me; g.kind = SWC_GDR_PAIR; g.x = (uint16_t)x; g.y = (uint16_t)y;
            bput(&c->ngdr, &g, sizeof g);
        }
    }
    ref_check(c, json_get(dr, "ref"), p2, "paths draw");
    unknown_keys(c, dr, p2);
    c->ko_used = c->v4_used = 1;
}

/* GAP-1: one KOEN WIN row (+ one SKIP row per excluded slot) = the window lo..hi of confederation `conf`'s ranking */
static void put_window(C *c, int stage, int conf, int lo, int hi, int sel, const uint16_t *ex, int nex)
{
    int k;
    put_koen(c, stage, SWC_KOEN_WIN, 0, conf, 0xFFFF, lo, hi, hi - lo + 1, sel);
    for (k = 0; k < nex; k++) put_koen(c, stage, SWC_KOEN_SKIP, 0, ex[k], 0xFFFF, 1, 0, 1, sel);
    c->v4_used = 1;
}

/* MC 269 (a): a selector's `from` may be an ARRAY of sources of ONE kind - one selector index si, one KOEN row per source, a count per source (the WC groups take 48 teams from 10
   stages in 3 selectors, the 8-selector limit stays). Each element is a stage selector object {from: "comp:stage", group_pos | take .. | result .., count, ref}; the outer object holds
   the array, the TOTAL count (= the sum, for the pairing / pot readers) and an optional ref (checked). Kinds: group positions (group_pos, with or without take: POS and BEST rows may share one si) | results; mixed = refused by name.
   Returns 0 (not an array form), 1 (ok) or -1 (refused, `*bad` set). */
static int nt_sel_array(C *c, JNode *os, int si, const char *p2, int *bad)
{
    JNode *fa = os->type == J_OBJ ? json_get(os, "from") : NULL, *e, *ct;
    int kind = -1, k, sum = 0, ok = 1;
    if (!fa || fa->type != J_ARR) return 0;
    if (!fa->n) { ERR(fa, p2, "selector %d: from is a non-empty list of sources", si); *bad = 1; return -1; }
    for (e = fa->child; e; e = e->next) {
        JNode *ef, *cn;
        static const char *const NOT[] = { "seats", "nations", "nations_rank", "window", "rank", "where", "exclude_positions", "fill" };
        int i;
        if (e->type != J_OBJ) { ERR(e, p2, "selector %d: a source of the list is an object {from: \"competition:stage\", group_pos | take | result, count, ref}", si); ok = 0; continue; }
        ef = json_get(e, "from"); cn = json_get(e, "count");
        if (!ef || ef->type != J_STR || !strchr(ef->str, ':') || !strncmp(ef->str, "rank:", 5)) { ERR(ef ? ef : e, p2, "selector %d: a listed source is \"competition:stage\" (never a ranking: rank: / nations / seats / window stay one selector each)", si); ok = 0; continue; }
        for (i = 0; i < (int)(sizeof NOT / sizeof *NOT); i++) if (json_get(e, NOT[i])) { ERR(e, p2, "selector %d: '%s' is not allowed in a list of sources", si, NOT[i]); ok = 0; }
        if (!cn || cn->type != J_NUM || cn->num < 1 || cn->num > 64) { ERR(cn ? cn : e, p2, "selector %d: each listed source has its own count (1..64)", si); ok = 0; }
        else sum += (int)cn->num;
        k = json_get(e, "result") ? 1 : 0;
        if (kind >= 0 && k != kind) { ERR(e, p2, "selector %d: the sources of ONE selector are of one kind (group positions or results), not both", si); ok = 0; }
        else kind = k;
    }
    ct = json_get(os, "count");
    if (json_get(os, "ref")) ref_check(c, json_get(os, "ref"), p2, "entrants selector");        /* (the outer ref, optional: checked like a source's) */
    if (!ct || ct->type != J_NUM || (int)ct->num != sum) { ERR(ct ? ct : os, p2, "selector %d: count says %d, the listed sources add up to %d", si, ct && ct->type == J_NUM ? (int)ct->num : -1, sum); ok = 0; }
    if (!ok) { *bad = 1; return -1; }
    return 1;
}

/* the array form of a stage's `entrants`: selectors over group positions / the interim overall ranking; encodes KOEN rows */
static int nt_entrants(C *c, JNode *en, const char *sp, int stage_teams, int cur_stage)
{
    JNode *s, *os;
    int si = 0, total = 0, bad = 0;
    char p2[400];
    pathf(p2, sizeof p2, "%s.entrants", sp);
    if (en->n > 8) ERR(en, p2, "at most 8 selectors per stage");
    if (!stage_teams) stage_teams = 0;
    for (os = en->child; os; os = os->next, si++) {
      int arr = nt_sel_array(c, os, si, p2, &bad);                 /* MC 269 (a): from is a list of sources: the body below runs once per source (one si) */
      if (arr < 0) continue;
      for (s = arr ? json_get(os, "from")->child : os; s; s = arr ? s->next : NULL) {
        JNode *from, *cnt, *rk, *wh, *gp;
        long n = 0;
        if (s->type != J_OBJ) { ERR(s, p2, "a selector is an object {from, count, ...}"); bad = 1; continue; }
        if (json_get(s, "seats")) {                          /* CI-C (engine_min 6): an ORDERED list of entry seats of a seats cup -> KOEN FIXED (from = the seat) */
            JNode *ns = json_get(s, "seats"), *m;
            int oi = 0;
            if (!c->cur_seats) { ERR(ns, p2, "selector %d: 'seats' belongs to a competition with participants.seats", si); bad = 1; continue; }
            if (ns->type != J_ARR || !ns->n) { ERR(ns, p2, "selector %d: seats is a non-empty list of seat numbers", si); bad = 1; continue; }
            for (m = ns->child; m; m = m->next, oi++) {
                int sv = m->type == J_NUM ? (int)m->num : 0;
                if (m->type != J_NUM || sv < 1 || sv > c->cur_seats) { ERR(m, p2, "selector %d: a seat is a number 1..%d", si, c->cur_seats); continue; }
                if (c->seat_used[sv]++) ERR(m, p2, "selector %d: seat %d enters the cup twice", si, sv);
                c->seat_stage[sv] = cur_stage;
                put_koen(c, cur_stage, SWC_KOEN_FIXED, 0, sv, 0xFFFF, oi + 1, 0, 1, si);
            }
            if (json_get(s, "count")) { JNode *cc = json_get(s, "count"); if (cc->type != J_NUM || (int)cc->num != ns->n) ERR(cc, p2, "selector %d: count says %d, seats lists %d", si, cc->type == J_NUM ? (int)cc->num : -1, ns->n); }
            total += ns->n;
            ref_check(c, json_get(s, "ref"), p2, "entrants selector");
            unknown_keys(c, s, p2);
            continue;
        }
        if (json_get(s, "nations")) {                        /* a fixed, ORDERED list of nations (e.g. the pre-seeded teams by ranking) */
            JNode *ns = json_get(s, "nations"), *m;
            int oi = 0;
            if (ns->type != J_ARR || !ns->n) { ERR(ns, p2, "selector %d: nations is a non-empty list of FIFA codes in rank order", si); bad = 1; continue; }
            for (m = ns->child; m; m = m->next, oi++) {
                int sl = 0;
                if (m->type != J_STR) { ERR(m, p2, "selector %d: a FIFA code is a string", si); continue; }
                if (c->ntreg) { sl = nt_slot(c, m->str); if (sl < 0) { ERR(m, p2, "selector %d: \"%s\" is not in the NT registry", si, m->str); sl = 0; } }
                put_koen(c, cur_stage, SWC_KOEN_FIXED, 0, sl, 0xFFFF, oi + 1, 0, 1, si);
            }
            if (json_get(s, "count")) { JNode *cc = json_get(s, "count"); if (cc->type != J_NUM || (int)cc->num != ns->n) ERR(cc, p2, "selector %d: count says %d, nations lists %d", si, cc->type == J_NUM ? (int)cc->num : -1, ns->n); }
            total += ns->n;
            ref_check(c, json_get(s, "ref"), p2, "entrants selector");
            unknown_keys(c, s, p2);
            continue;
        }
        if (json_get(s, "nations_rank")) {                   /* GAP-1: "A-B" of the competition's own confederation's ranking at the draw week, participants.exclude removed first */
            JNode *nr = json_get(s, "nations_rank"), *cc = json_get(s, "count");
            int a2 = 0, b2 = 0;
            if (nr->type != J_STR || !positions(nr->str, &a2, &b2) || a2 < 1 || b2 < a2 || b2 > 255) { ERR(nr, p2, "selector %d: nations_rank is \"A-B\" (places of the ranking, 1 <= A <= B <= 255)", si); bad = 1; continue; }
            if (c->cur_conf < 0 || !c->cur_from_confed) { ERR(nr, p2, "selector %d: nations_rank needs a competition with participants from \"confed\" (its confederation's ranking)", si); bad = 1; continue; }
            if (!cc || cc->type != J_NUM || (int)cc->num != b2 - a2 + 1) { ERR(s, p2, "selector %d: count says %d, the window %d-%d holds %d", si, cc && cc->type == J_NUM ? (int)cc->num : -1, a2, b2, b2 - a2 + 1); bad = 1; }
            put_window(c, cur_stage, c->cur_conf, a2, b2, si, c->excl, c->nexcl);
            total += b2 - a2 + 1;
            ref_check(c, json_get(s, "ref"), p2, "entrants selector");
            unknown_keys(c, s, p2);
            continue;
        }
        if (json_get(s, "window")) {                         /* GAP-1: a window of the FIFA ranking at the draw week, one confederation, some nations removed first */
            JNode *w = json_get(s, "window"), *cf = w->type == J_OBJ ? json_get(w, "confed") : NULL, *lo = w->type == J_OBJ ? json_get(w, "lo") : NULL,
                  *hi = w->type == J_OBJ ? json_get(w, "hi") : NULL, *ex = w->type == J_OBJ ? json_get(w, "exclude") : NULL, *m;
            static const char *const CONFS[6] = { "uefa", "caf", "conmebol", "concacaf", "afc", "ofc" };
            int ci = -1, k, a, b;
            if (w->type != J_OBJ || !cf || cf->type != J_STR || !lo || lo->type != J_NUM || !hi || hi->type != J_NUM) {
                ERR(w, p2, "selector %d: window is {confed, lo, hi[, exclude]}", si); bad = 1; continue; }
            for (k = 0; k < 6; k++) if (!strcmp(cf->str, CONFS[k])) ci = k;
            a = (int)lo->num; b = (int)hi->num;
            if (ci < 0) { ERR(cf, p2, "selector %d: confed is one of uefa caf conmebol concacaf afc ofc", si); bad = 1; continue; }
            if (a < 1 || b < a || b > 255) { ERR(w, p2, "selector %d: window lo..hi is 1 <= lo <= hi <= 255", si); bad = 1; continue; }
            if (json_get(s, "count")) { JNode *cc = json_get(s, "count"); if (cc->type != J_NUM || (int)cc->num != b - a + 1) { ERR(cc, p2, "selector %d: count says %d, the window holds %d", si, cc->type == J_NUM ? (int)cc->num : -1, b - a + 1); bad = 1; } }
            put_koen(c, cur_stage, SWC_KOEN_WIN, 0, ci, 0xFFFF, a, b, b - a + 1, si);
            c->v4_used = 1;
            if (ex) {
                if (ex->type != J_ARR) { ERR(ex, p2, "selector %d: exclude is a list of FIFA codes", si); bad = 1; }
                else for (m = ex->child; m; m = m->next) {
                    int sl = 0;
                    if (m->type != J_STR) { ERR(m, p2, "selector %d: a FIFA code is a string", si); continue; }
                    if (c->ntreg) { sl = nt_slot(c, m->str); if (sl < 0) { ERR(m, p2, "selector %d: \"%s\" is not in the NT registry", si, m->str); sl = 0; } }
                    put_koen(c, cur_stage, SWC_KOEN_SKIP, 0, sl, 0xFFFF, 1, 0, 1, si);
                }
            }
            total += b - a + 1;
            ref_check(c, json_get(s, "ref"), p2, "entrants selector");
            unknown_keys(c, s, p2);
            continue;
        }
        from = need(c, s, "from", J_STR, p2);
        cnt = need(c, s, "count", J_NUM, p2);
        if (!int_in(c, cnt, "count", p2, 1, 64, &n)) bad = 1;
        total += (int)n;
        rk = json_get(s, "rank"); wh = json_get(s, "where"); gp = json_get(s, "group_pos");
        if (from && !strncmp(from->str, "rank:", 5)) {      /* an interim overall ranking of the world's `rankings` */
            JNode *rks = json_get(c->root, "rankings"), *rkm = NULL, *q;
            int a = 0, b = 0, band_lo = 0, band_hi = 0, cum = 0, rix = -1, lgc = 0xFFFF, wmask = 0, i2 = 0, exs = -1, exm = 0, fill;
            JNode *ex, *fl;
            if (rks && rks->type == J_ARR) for (q = rks->child; q; q = q->next, i2++) { JNode *id = json_get(q, "id"); if (id && id->type == J_STR && !strcmp(id->str, from->str + 5)) { rkm = q; rix = i2; } }
            if (!rkm) { ERR(from, p2, "selector %d: no ranking \"%s\" in the world's 'rankings'", si, from->str + 5); bad = 1; continue; }
            if (!rk || rk->type != J_STR || !places_range(rk->str, &a, &b) || b > 255) { ERR(s, p2, "selector %d: 'rank' is a place range such as \"11-12\"", si); bad = 1; continue; }
            ex = json_get(s, "exclude_positions"); fl = json_get(s, "fill");
            if (ex) {                                        /* WC26 play-offs (engine_min 4): skip the EQ winners / runners-up */
                JNode *ef = ex->type == J_OBJ ? json_get(ex, "from") : NULL, *eg = ex->type == J_OBJ ? json_get(ex, "group_pos") : NULL, *sts, *s0;
                char *colon = ef && ef->type == J_STR ? strchr(ef->str, ':') : NULL, cid[200];
                int k = -1, isg = 0;
                if (!colon || (size_t)(colon - ef->str) >= sizeof cid) ERR(ex, p2, "selector %d: exclude_positions is {from: \"competition:stage\" (a groups stage), group_pos}", si);
                else {
                    memcpy(cid, ef->str, (size_t)(colon - ef->str)); cid[colon - ef->str] = 0;
                    if ((k = find_comp(c, cid)) >= 0) {
                        sts = json_get(c->comps[k], "stages");
                        for (s0 = sts && sts->type == J_ARR ? sts->child : NULL; s0; s0 = s0->next) {
                            JNode *id = json_get(s0, "id"), *ty = json_get(s0, "type");
                            if (id && id->type == J_STR && !strcmp(id->str, colon + 1)) isg = ty && ty->type == J_STR && !strcmp(ty->str, "groups");
                        }
                        exs = stage_gindex(c, k, colon + 1);
                    }
                    if (exs < 0 || !isg) { ERR(ef, p2, "selector %d: exclude_positions.from \"%s\" is not a groups stage of this world", si, ef->str); exs = -1; bad = 1; }
                }
                if (eg) { exm = pos_mask_of(eg); if (exm & ~15) { ERR(eg, p2, "selector %d: exclude_positions.group_pos is 1..4", si); exm = 0; } }
                if (!exm) { ERR(ex, p2, "selector %d: exclude_positions names its group_pos (1..4)", si); bad = 1; }
                if (ex->type == J_OBJ) unknown_keys(c, ex, p2);
            }
            if (fl && (fl->type != J_BOOL || !ex)) ERR(fl, p2, "selector %d: fill is true, beside exclude_positions (the best others complete the count)", si);
            fill = fl && fl->type == J_BOOL && fl->b;
            if (json_get(rkm, "stored")) {                   /* POF (engine_min 8, MC 236 / 240): the group winners of another spec's stored final_overall */
                JNode *sto = json_get(rkm, "stored"), *gpos = wh && wh->type == J_OBJ ? json_get(wh, "group_pos") : NULL;
                int kind = 0, comp = 0, add = 0, sb = 0;
                if (!ex) { ERR(s, p2, "selector %d: a stored ranking (\"%s\") is read with exclude_positions (its group winners outside those positions)", si, from->str + 5); sb = 1; }
                if (fill) { ERR(fl, p2, "selector %d: no fill on a stored ranking (fewer winners than count is refused, never completed)", si); sb = 1; }
                if (!wh || wh->type != J_OBJ || json_get(wh, "league") || !gpos || gpos->type != J_NUM || gpos->num != 1) {
                    ERR(wh ? wh : s, p2, "selector %d: a stored ranking keeps its group winners only: 'where' is {\"group_pos\": 1}", si); sb = 1; }
                if (wh && wh->type == J_OBJ) unknown_keys(c, wh, p2);
                if (b > SWC_STORED_FINAL_OVERALL_N) { ERR(rk, p2, "selector %d: rank %s: the stored ranking has %d places", si, rk->str, SWC_STORED_FINAL_OVERALL_N); sb = 1; }
                else if (b - a + 1 < n) { ERR(rk, p2, "selector %d: rank %s has %d places, fewer than count %ld", si, rk->str, b - a + 1, n); sb = 1; }
                if (sto->type != J_STR || strncmp(sto->str, "rank:", 5) || !strchr(sto->str, '/') || stored_self(c, sto->str) || !band_source(c, sto, c->cur_ci, p2, &kind, &comp, &add))
                    sb = 1;                                  /* (the ranking's own error names the source) */
                if (!sb && exs >= 0 && exm) { put_koen(c, cur_stage, SWC_KOEN_RANK, add & 0xFF, exs, comp, a, b, (int)n, si | exm << 4); c->v4_used = c->v8_used = 1; }
                bad |= sb;
                ref_check(c, json_get(s, "ref"), p2, "entrants selector");
                unknown_keys(c, s, p2);
                continue;
            }
            if (!ex && b - a + 1 != n) { ERR(rk, p2, "selector %d: rank %s has %d places, count says %ld", si, rk->str, b - a + 1, n); bad = 1; }
            if (ex && b - a + 1 < n) { ERR(rk, p2, "selector %d: rank %s has %d places, fewer than count %ld", si, rk->str, b - a + 1, n); bad = 1; }
            if (wh && wh->type == J_OBJ) {
                JNode *lg = json_get(wh, "league"), *il = json_get(json_get(rkm, "interim_overall"), "leagues"), *gpos = json_get(wh, "group_pos");
                if (!lg || lg->type != J_STR) ERR(wh, p2, "selector %d: where.league names a league competition", si);
                else if (il && il->type == J_ARR) {
                    JNode *l; int found = 0;
                    for (l = il->child; l; l = l->next) {
                        int cn = l->type == J_STR ? nations_count(c, l->str) : 0;
                        if (l->type == J_STR && !strcmp(l->str, lg->str)) { found = 1; band_lo = cum + 1; band_hi = cum + (cn > 0 ? cn : 0); lgc = find_comp(c, l->str); }
                        cum += cn > 0 ? cn : 0;
                    }
                    if (!found) { ERR(lg, p2, "selector %d: league \"%s\" is not in the ranking's interim_overall.leagues", si, lg->str); bad = 1; }
                    else if (ex && (a < band_lo || b > cum)) { ERR(rk, p2, "selector %d: ranks %d-%d lie outside %d-%d (%s's band on)", si, a, b, band_lo, cum, lg->str); bad = 1; }
                    else if (!ex && (a < band_lo || b > band_hi)) { ERR(rk, p2, "selector %d: ranks %d-%d lie outside %s's interim band %d-%d", si, a, b, lg->str, band_lo, band_hi); bad = 1; }
                }
                if (gpos && (gpos->type != J_NUM || gpos->num < 1 || gpos->num > 8)) ERR(gpos, p2, "selector %d: where.group_pos is 1..8", si);
                else wmask = pos_mask_of(gpos);
                unknown_keys(c, wh, p2);
            } else if (wh) ERR(wh, p2, "selector %d: 'where' is an object {league, group_pos}", si);
            else ERR(s, p2, "selector %d: a ranking selector needs 'where' {league}", si);
            if (ex) { put_koen(c, cur_stage, SWC_KOEN_RANK, wmask, exs < 0 ? 0 : exs, lgc, a, b, (int)n, si | (fill ? SWC_KOEN_F_FILL : 0) | exm << 4); c->v4_used = 1; }
            else put_koen(c, cur_stage, SWC_KOEN_RANK, wmask, rix, lgc, a, b, (int)n, si);
        } else if (from) {                                   /* "<competition>:<stage>" + group_pos */
            char *colon = strchr(from->str, ':'), cid[200];
            int k, src_stage = -1;
            if (!colon || (size_t)(colon - from->str) >= sizeof cid) { ERR(from, p2, "selector %d: from is \"competition:stage\" or \"rank:<id>\"", si); bad = 1; continue; }
            memcpy(cid, from->str, (size_t)(colon - from->str)); cid[colon - from->str] = 0;
            k = find_comp(c, cid);
            if (k < 0) { ERR(from, p2, "selector %d: no competition \"%s\" in this world", si, cid); bad = 1; continue; }
            src_stage = stage_gindex(c, k, colon + 1);
            if (json_get(s, "result")) {                      /* the winners / losers of a knockout stage, ordered by a ranking */
                JNode *rs2 = json_get(s, "result"), *ob = json_get(s, "order_by");
                int rix2 = ob && ob->type == J_STR ? ranking_index(c, ob->str) : -1, take2 = rs2->type == J_STR ? (!strcmp(rs2->str, "winners") ? 1 : !strcmp(rs2->str, "losers") ? 2 : !strcmp(rs2->str, "byes") ? 3 : 0) : 0;
                if (take2 == 3) {                             /* GAP-7 (engine_min 6): the ranked byes of `from`'s round 0, in rank order (seed k), no order_by */
                    if (src_stage < 0 || src_stage >= (int)sizeof c->rbye_n || !c->rbye_n[src_stage] || k != c->cur_ci) { ERR(from, p2, "selector %d: result \"byes\" names a stage of this competition with ranked_byes", si); bad = 1; }
                    else if (n != c->rbye_n[src_stage]) { ERR(cnt, p2, "selector %d: the stage has %d ranked byes, count says %ld", si, c->rbye_n[src_stage], n); bad = 1; }
                    else { put_koen(c, cur_stage, SWC_KOEN_RESULT, 0, src_stage, 0xFFFF, 3, 0, (int)n, si); c->v6_used = 1; }
                    if (ob) ERR(ob, p2, "selector %d: the byes come in rank order (no order_by)", si);
                } else {
                if (c->cur_seats && ob && ob->type == J_STR && !strcmp(ob->str, "tie")) rix2 = 0xFFFF;   /* CI-C: a seats cup's winners in tie order (the deciders' order; league 0xFFFF) */
                if (!take2) ERR(rs2, p2, "selector %d: result is \"winners\", \"losers\" or \"byes\"", si);
                if (rix2 < 0) ERR(s, p2, c->cur_seats ? "selector %d: order_by is \"tie\" in a seats cup" : "selector %d: order_by names a ranking of the world's 'rankings'", si);
                if (src_stage < 0) { ERR(from, p2, "selector %d: no stage \"%s\" in %s", si, colon + 1, cid); bad = 1; }
                else if (n != ((const StageInfo *)c->stinfo)[src_stage].last_ties) { ERR(cnt, p2, "selector %d: the stage's last round has %d ties, count says %ld", si, ((const StageInfo *)c->stinfo)[src_stage].last_ties, n); bad = 1; }
                if (src_stage >= 0 && rix2 >= 0 && take2) { put_koen(c, cur_stage, SWC_KOEN_RESULT, k != c->cur_ci ? k + 1 : 0, src_stage, rix2, take2, 0, (int)n, si); if (k != c->cur_ci) c->v4_used = 1; }   /* (pos_mask = the source's comp + 1 when it is another competition: engine_min 4) */
                }
                json_get(s, "group_pos");
            } else if (json_get(s, "take")) {                  /* the n best / worst at a group position across the groups, ordered by a ranking */
                JNode *tk = json_get(s, "take"), *nn = json_get(s, "n"), *ob = json_get(s, "order_by");
                int rix2 = ob && ob->type == J_STR ? ranking_index(c, ob->str) : -1, take2 = tk->type == J_STR ? (!strcmp(tk->str, "best") ? 1 : !strcmp(tk->str, "worst") ? 2 : 0) : 0;
                int ng2 = 0, np2 = pos_mask_of(gp), np3 = 0, q2;
                JNode *sts = json_get(c->comps[k], "stages"), *st0 = sts && sts->type == J_ARR ? sts->child : NULL;
                if (!take2) ERR(tk, p2, "selector %d: take is \"best\" or \"worst\"", si);
                if (rix2 < 0) ERR(s, p2, "selector %d: order_by names a ranking of the world's 'rankings'", si);
                if (!nn || nn->type != J_NUM || nn->num < 1 || nn->num > 64 || (long)nn->num != n) { ERR(s, p2, "selector %d: n (1..64) must equal count", si); bad = 1; }
                if (!np2) ERR(s, p2, "selector %d: take needs group_pos (the positions compared)", si);
                for (q2 = 0; q2 < 8; q2++) np3 += (np2 >> q2) & 1;
                for (; st0; st0 = st0->next) { JNode *id = json_get(st0, "id"); if (id && id->type == J_STR && !strcmp(id->str, colon + 1)) { JNode *gr = json_get(st0, "groups"); ng2 = gr && gr->type == J_NUM ? (int)gr->num : 1; } }
                if (!ng2 || src_stage < 0) { ERR(from, p2, "selector %d: no stage \"%s\" in %s", si, colon + 1, cid); bad = 1; }
                else if (n > (long)np3 * ng2) { ERR(cnt, p2, "selector %d: only %d teams at those positions, count says %ld", si, np3 * ng2, n); bad = 1; }
                {   JNode *sk = json_get(s, "skip");                 /* BSKIP (engine_min 7, MC 01/12 item 47): the first `skip` of the ordered list passed over */
                    long sv = 0;
                    if (sk && (sk->type != J_NUM || sk->num < 1 || sk->num > 63 || (double)(long)sk->num != sk->num)) { ERR(sk, p2, "selector %d: skip (1..63) = how many of the ordered list are passed over", si); bad = 1; }
                    else if (sk) sv = (long)sk->num;
                    if (sv && ng2 && src_stage >= 0 && sv + n > (long)np3 * ng2) { ERR(sk, p2, "selector %d: only %d teams at those positions, skip %ld + count %ld", si, np3 * ng2, sv, n); bad = 1; }
                    if (rix2 >= 0 && take2 && np2 && src_stage >= 0) { put_koen(c, cur_stage, SWC_KOEN_BEST, np2, src_stage, rix2, take2, (int)sv, (int)n, si); if (sv) c->v7_used = 1; }
                }
            } else
            if (!gp) ERR(s, p2, "selector %d: a stage selector needs group_pos (a number or a list)", si);
            else {
                int cntpos = gp->type == J_ARR ? gp->n : 1, ng = 0;
                JNode *sts = json_get(c->comps[k], "stages"), *st0 = sts && sts->type == J_ARR ? sts->child : NULL, *g;
                for (; st0; st0 = st0->next) { JNode *id = json_get(st0, "id"); if (id && id->type == J_STR && !strcmp(id->str, colon + 1)) { JNode *gr = json_get(st0, "groups"); ng = gr && gr->type == J_NUM ? (int)gr->num : 1; } }
                if (!ng) { ERR(from, p2, "selector %d: no stage \"%s\" in %s", si, colon + 1, cid); bad = 1; }
                else if (n != (long)cntpos * ng) { ERR(cnt, p2, "selector %d: %d position(s) x %d groups = %d teams, count says %ld", si, cntpos, ng, cntpos * ng, n); bad = 1; }
                if (gp->type == J_ARR) for (g = gp->child; g; g = g->next) if (g->type != J_NUM || g->num < 1 || g->num > 8) ERR(g, p2, "selector %d: group_pos is 1..8", si);
                if (!pos_mask_of(gp)) { ERR(gp, p2, "selector %d: group_pos is 1..8", si); bad = 1; }
            }
            if (src_stage >= 0 && !json_get(s, "take") && !json_get(s, "result")) put_koen(c, cur_stage, SWC_KOEN_POS, pos_mask_of(gp), src_stage, 0xFFFF, 0, 0, (int)n, si);
        }
        ref_check(c, json_get(s, "ref"), p2, "entrants selector");
        unknown_keys(c, s, p2);
      }
      if (arr) unknown_keys(c, os, p2);
    }
    if (!bad && stage_teams && total != stage_teams) ERR(en, p2, "selectors take %d teams, the stage has %d", total, stage_teams);
    return total;
}

/* count of teams a band source yields (for "each place exactly once"); -1 when it cannot be told */
static int bsrc_count(C *c, JNode *src, int *kind, int *ref, int *pmask, int *dmask)
{
    JNode *kd = json_get(src, "kind");
    *kind = -1; *ref = 0; *pmask = 0; *dmask = 0;
    if (!kd || kd->type != J_STR) return -1;
    if (!strcmp(kd->str, "stage_winners") || !strcmp(kd->str, "stage_losers")) {
        JNode *cm = json_get(src, "comp"), *sg = json_get(src, "stage");
        int k, gi;
        *kind = !strcmp(kd->str, "stage_winners") ? SWC_BSRC_WINNERS : SWC_BSRC_LOSERS;
        if (!cm || cm->type != J_STR || !sg || sg->type != J_STR) return -1;
        k = find_comp(c, cm->str);
        if (k < 0) return -1;
        gi = stage_gindex(c, k, sg->str);
        if (gi < 0) return -1;
        *ref = gi;
        return ((const StageInfo *)c->stinfo)[gi].last_ties;
    }
    if (!strcmp(kd->str, "group_pos")) {
        JNode *lg = json_get(src, "league"), *gp = json_get(src, "group_pos"), *tk = json_get(src, "take"), *nn = json_get(src, "n"), *sts, *st0;
        int k, ng = 1, m, np = 0, i, take = 0;
        *kind = SWC_BSRC_GROUP_POS;
        if (!lg || lg->type != J_STR) return -1;
        k = find_comp(c, lg->str);
        if (k < 0) return -1;
        *ref = k;
        m = pos_mask_of(gp);
        if (!m) return -1;
        *pmask = m;
        for (i = 0; i < 8; i++) np += (m >> i) & 1;
        sts = json_get(c->comps[k], "stages"); st0 = sts && sts->type == J_ARR ? sts->child : NULL;
        if (st0) { JNode *gr = json_get(st0, "groups"); if (gr && gr->type == J_NUM) ng = (int)gr->num; }
        if (tk && tk->type == J_STR) { if (!strcmp(tk->str, "best")) take = 1; else if (!strcmp(tk->str, "worst")) take = 2; else if (strcmp(tk->str, "all")) return -1; }
        if (take) {
            if (!nn || nn->type != J_NUM || nn->num < 1 || nn->num > 255) return -1;
            *dmask = (take << 8) | (int)nn->num;
            return np * ng < (int)nn->num ? -1 : (int)nn->num;
        }
        *dmask = 0;
        return np * ng;
    }
    return -1;
}

/* the world's `rankings`: ONE definition of the individual / interim / final overall rankings, cited; encodes NRNK rows */
static void nt_rankings(C *c)
{
    JNode *rs = opt(c, c->root, "rankings", J_ARR, ""), *r;
    int ri = 0, nstored = 0;
    for (r = rs ? rs->child : NULL; r; r = r->next, ri++) {
        char p2[300];
        JNode *id, *ind, *it, *fo, *l, *sto;
        int interim_total = 0, headdone = 0;
        pathf(p2, sizeof p2, "rankings[%d]", ri);
        if (r->type != J_OBJ) { ERR(r, p2, "a ranking is an object"); continue; }
        id = need(c, r, "id", J_STR, p2);
        if (!c->nt_used) ERR(r, p2, "rankings belong to a spec with nations competitions");
        if ((sto = json_get(r, "stored"))) {               /* POF (engine_min 8, MC 240): another spec's stored record, read by a RANK EXCL selector only;
                                                              no NRNK rows, so after every computed ranking (the ranking numbers stay the HEAD order) */
            int kind = 0, comp = 0, add = 0;
            nstored++;
            if (sto->type != J_STR || strncmp(sto->str, "rank:", 5) || !strchr(sto->str, '/'))
                ERR(sto, p2, "stored: \"rank:<spec>/<comp>@<add>.<kind>\" (another spec's stored ranking, an earlier edition; e.g. rank:nt.unl/nt.unl.a@-1.final_overall)");
            else if (stored_self(c, sto->str)) ERR(sto, p2, "stored: %s names this spec: a stored ranking reads ANOTHER spec's record (this spec's own rankings are computed)", sto->str);
            else band_source(c, sto, 0, p2, &kind, &comp, &add);
            if (json_get(r, "individual") || json_get(r, "interim_overall") || json_get(r, "final_overall"))
                ERR(r, p2, "a stored ranking is {id, stored} only (its rules are the source spec's)");
            unknown_keys(c, r, p2);
            continue;
        }
        if (nstored) ERR(r, p2, "the stored rankings come after every computed ranking");
        ind = need(c, r, "individual", J_OBJ, p2);
        if (ind) {
            JNode *cr = need(c, ind, "criteria", J_ARR, p2), *ex = opt(c, ind, "exclude_vs_last", J_OBJ, p2), *q;
            int hflags = 0, hmask = 0, ci2 = 0;
            long vsp = 0;
            if (ex) {
                JNode *ps = need(c, ex, "positions", J_ARR, p2), *wn = need(c, ex, "when", J_STR, p2), *g;
                /* vs_position (append-only, MC 22/11): WHICH placed team's results are discarded, from the cited text (UNL Art. 19.01:
                   the 4th; EURO 2016 qualifying: the 6th, a group of 5 keeps all); never "the last" by default */
                int_in(c, need(c, ex, "vs_position", J_NUM, p2), "exclude_vs_last.vs_position", p2, 1, 8, &vsp);
                for (g = ps ? ps->child : NULL; g; g = g->next) if (g->type != J_NUM || g->num < 1 || g->num > 8) ERR(g, p2, "exclude_vs_last.positions: 1..8");
                hmask = pos_mask_of(ps);
                hflags = SWC_NRNK_F_EXCL;
                if (wn && strcmp(wn->str, "unequal_group_sizes") && strcmp(wn->str, "always")) ERR(wn, p2, "exclude_vs_last.when: \"unequal_group_sizes\" or \"always\" (the cited text decides)");
                else if (wn && !strcmp(wn->str, "always")) hflags |= SWC_NRNK_F_ALWAYS;
                unknown_keys(c, ex, p2);
            }
            put_nrnk(c, ri, SWC_NRNK_HEAD, 0, hflags, hmask, ex ? (int)vsp : 0, 0); headdone = 1;
            for (q = cr ? cr->child : NULL; q; q = q->next, ci2++) {
                int code = -1, i, w = 0;
                JNode *cn = q;
                if (q->type == J_OBJ) {                           /* {criterion, when}: when = how many teams are level at that step */
                    JNode *wh = opt(c, q, "when", J_STR, p2);
                    static const char *const WH[] = { "always", "more_than_two", "exactly_two" };
                    cn = need(c, q, "criterion", J_STR, p2);
                    if (wh) { for (w = 0; w < 3 && strcmp(WH[w], wh->str); w++) { } if (w == 3) { ERR(wh, p2, "criteria when: always, more_than_two or exactly_two"); w = 0; } }
                    unknown_keys(c, q, p2);
                }
                if (cn && cn->type == J_STR && !strcmp(cn->str, "group_position")) code = SWC_NRNK_CRIT_GROUP_POSITION;
                for (i = 1; cn && cn->type == J_STR && code < 0 && i < NE(TIEBS); i++) if (!strcmp(TIEBS[i], cn->str)) code = i;
                if (code < 0) ERR(cn ? cn : q, p2, "individual.criteria: unknown criterion");
                else if (w && strncmp(cn->str, "head_to_head", 12)) ERR(cn, p2, "criteria when applies to the head-to-head criteria only");
                else put_nrnk(c, ri, SWC_NRNK_CRIT, ci2, code | (w << 12), 0, 0, 0);
            }
            if (cr && !cr->n) ERR(cr, p2, "individual.criteria: at least one");
            ref_check(c, json_get(ind, "ref"), p2, "individual ranking");
            unknown_keys(c, ind, p2);
        }
        (void)headdone;
        it = opt(c, r, "interim_overall", J_OBJ, p2);          /* absent: a comparator-only ranking (order_by) */
        if (json_get(r, "final_overall") && !it) ERR(r, p2, "final_overall needs interim_overall");
        if (it) {
            JNode *ls = need(c, it, "leagues", J_ARR, p2);
            int li = 0;
            for (l = ls ? ls->child : NULL; l; l = l->next, li++) {
                int cn = l->type == J_STR ? nations_count(c, l->str) : -1;
                if (cn < 0) ERR(l, p2, "interim_overall.leagues: \"%s\" is not a nations competition of this world", l->type == J_STR ? l->str : "?");
                else { interim_total += cn; put_nrnk(c, ri, SWC_NRNK_LEAGUE, li, find_comp(c, l->str), 0, 0, 0); }
            }
            ref_check(c, json_get(it, "ref"), p2, "interim overall ranking");
            unknown_keys(c, it, p2);
        }
        fo = opt(c, r, "final_overall", J_OBJ, p2);
        if (fo) {
            JNode *bs = need(c, fo, "bands", J_ARR, p2), *b;
            int *seen = calloc((size_t)interim_total + 2, sizeof(int)), bi = 0;
            for (b = bs ? bs->child : NULL; b; b = b->next, bi++) {
                JNode *pl = b->type == J_OBJ ? need(c, b, "places", J_STR, p2) : NULL, *srcs = b->type == J_OBJ ? need(c, b, "sources", J_ARR, p2) : NULL, *sx;
                int a = 0, e = 0, k, sum = 0, ns = 0, ok = 1;
                if (b->type != J_OBJ) { ERR(b, p2, "a band is an object {places, sources}"); continue; }
                if (pl && (!places_range(pl->str, &a, &e) || e > 255)) { ERR(pl, p2, "band %d: places such as \"5-8\"", bi); continue; }
                for (k = a; pl && k <= e; k++) {
                    if (k > interim_total) { ERR(pl, p2, "band %d: place %d is past the %d ranked teams", bi, k, interim_total); break; }
                    if (seen[k]++) { ERR(pl, p2, "band %d: place %d is in two bands", bi, k); break; }
                }
                if (pl) put_nrnk(c, ri, SWC_NRNK_BAND, bi, a | (e << 8), srcs ? srcs->n : 0, 0, 0);
                for (sx = srcs ? srcs->child : NULL; sx; sx = sx->next, ns++) {
                    int kind, ref2, pm, dm, cnt;
                    if (sx->type != J_OBJ) { ERR(sx, p2, "band %d: a source is an object {kind, ...}", bi); ok = 0; continue; }
                    cnt = bsrc_count(c, sx, &kind, &ref2, &pm, &dm);
                    if (cnt < 0) { ERR(sx, p2, "band %d source %d: kind stage_winners | stage_losers {comp, stage} or group_pos {league, group_pos, take all|best|worst, n} naming things of this world", bi, ns); ok = 0; }
                    else { sum += cnt; put_nrnk(c, ri, SWC_NRNK_BSRC, bi, kind, ref2, pm, dm); }
                    json_get(sx, "comp"); json_get(sx, "stage"); json_get(sx, "league"); json_get(sx, "group_pos"); json_get(sx, "take"); json_get(sx, "n");
                    unknown_keys(c, sx, p2);
                }
                if (pl && ok && sum != e - a + 1) ERR(pl, p2, "band %d: the sources give %d teams for %d places", bi, sum, e - a + 1);
                json_get(b, "label");
                unknown_keys(c, b, p2);
            }
            { int k, first_gap = 0;
              for (k = 1; k <= interim_total; k++) if (!seen[k]) { first_gap = k; break; }
              if (bs && first_gap) ERR(bs, p2, "final_overall: place %d is in no band (the bands must tile 1..%d)", first_gap, interim_total); }
            free(seen);
            ref_check(c, json_get(fo, "ref"), p2, "final overall ranking");
            unknown_keys(c, fo, p2);
        }
        (void)id;
        unknown_keys(c, r, p2);
    }
}


/* "A-D" / "C" -> groups lo..hi (0-based), 0 on success */
static int group_span(C *c, JNode *g, const char *path, int ngroups, int *lo, int *hi)
{
    const char *t = g->str;
    if (g->type != J_STR || !(t[0] >= 'A' && t[0] <= 'Z') || (t[1] && (t[1] != '-' || !(t[2] >= 'A' && t[2] <= 'Z') || t[3]))) {
        ERR(g, path, "groups is a letter or a span \"A-D\""); return -1;
    }
    *lo = t[0] - 'A'; *hi = t[1] ? t[2] - 'A' : *lo;
    if (*lo > *hi || *hi >= ngroups) { ERR(g, path, "groups %s: the stage has %d groups (A-%c)", t, ngroups, 'A' + ngroups - 1); return -1; }
    return 0;
}

/* NGDR (append-only 23/11): the group-allocation draw rules, each cited (EURO 2024 qualifying draw procedure, FIFA WC26 UEFA preliminary
   draw procedures). Rule objects: {groups, pot|tag|tags} a range (-> CAP 0 rows on the complement); {cap, pot|tag|tags, groups?} at most cap
   per group; {clash: [a, b]}; {travel: [a, b], max} (one max per stage); {define_tag, nations} a tag of the spec (bits 3..7). Built-in
   tags: qf_winner, qf_loser (the UNL QF placeholders), unl_po (the UNL PO participants). Every rule has a 'ref'. */
static void group_draw(C *c, JNode *v, const char *path, int ngroups, int maxpot)
{
    static const char *const BUILTIN[] = { "qf_winner", "qf_loser", "unl_po" };
    const char *tagn[8] = { 0 };
    JNode *r;
    int i = 0, k, me = (int)(c->stag.n / sizeof(SwcStage)), tmax = -1, ntag = 3, npair = 0, ncap = 0;
    uint16_t px[32], py[32];
    char p3[380];
    for (k = 0; k < 3; k++) tagn[k] = BUILTIN[k];
    if (!v->n) ERR(v, path, "group_draw: at least one rule (or leave the member out)");
    for (r = v->child; r; r = r->next, i++) {                          /* the spec's tags first: a rule may name one defined later */
        JNode *d = r->type == J_OBJ ? json_get(r, "define_tag") : NULL;
        if (!d) continue;
        snprintf(p3, sizeof p3, "%s[%d]", path, i);
        if (d->type != J_STR || !*d->str) { ERR(d, p3, "define_tag is a name"); continue; }
        for (k = 0; k < ntag; k++) if (!strcmp(tagn[k], d->str)) break;
        if (k < ntag) { ERR(d, p3, "tag \"%s\" defined twice (or a built-in tag)", d->str); continue; }
        if (ntag == 8) { ERR(d, p3, "at most 5 tags of the spec (bits 3..7)"); continue; }
        tagn[ntag++] = d->str;
    }
    for (r = v->child, i = 0; r; r = r->next, i++) {
        JNode *gs, *cap, *cl, *tr, *dt, *pt, *tg, *tgs, *mx, *nat, *q;
        SwcGdr g;
        int lo = 0, hi = ngroups - 1, bad = 0, nk;
        unsigned mask = 0;
        snprintf(p3, sizeof p3, "%s[%d]", path, i);
        if (r->type != J_OBJ) { ERR(r, p3, "a group_draw rule is an object"); continue; }
        ref_check(c, json_get(r, "ref"), p3, "group_draw rule");
        gs = opt(c, r, "groups", J_STR, p3); cap = opt(c, r, "cap", J_NUM, p3); cl = opt(c, r, "clash", J_ARR, p3);
        tr = opt(c, r, "travel", J_ARR, p3); dt = json_get(r, "define_tag"); pt = opt(c, r, "pot", J_NUM, p3);
        tg = opt(c, r, "tag", J_STR, p3); tgs = opt(c, r, "tags", J_ARR, p3); mx = opt(c, r, "max", J_NUM, p3);
        nat = opt(c, r, "nations", J_ARR, p3);
        nk = (cap != NULL) + (cl != NULL) + (tr != NULL) + (dt != NULL) + (gs && !cap);
        if (nk != 1) { ERR(r, p3, "a rule is one of: a range {groups, pot|tag}, cap, clash, travel, define_tag"); unknown_keys(c, r, p3); continue; }
        memset(&g, 0, sizeof g);
        g.stage = (uint16_t)me;
        if (gs && group_span(c, gs, p3, ngroups, &lo, &hi)) bad = 1;
        if (cap || gs) {                                                /* the class: pots and tags */
            long pv;
            if (pt) { if (int_in(c, pt, "pot", p3, 0, maxpot, &pv)) mask |= 0x100u << pv; else bad = 1; }
            if (tg || tgs) {
                JNode *one = tg, *it = tgs ? tgs->child : NULL;
                do {
                    JNode *t = one ? one : it;
                    if (!t) break;
                    if (t->type != J_STR) { ERR(t, p3, "a tag is a name"); bad = 1; }
                    else { for (k = 0; k < ntag && strcmp(tagn[k], t->str); k++) {} if (k == ntag) { ERR(t, p3, "unknown tag \"%s\" (built-in qf_winner, qf_loser, unl_po, or a define_tag)", t->str); bad = 1; } else mask |= 1u << k; }
                    if (one) one = NULL; else it = it->next;
                } while (one || it);
            }
            if (!mask && !bad) { ERR(r, p3, "the rule names its teams: pot, tag or tags"); bad = 1; }
            g.kind = SWC_GDR_CAP; g.x = (uint16_t)mask;
            if (cap) {
                long a;
                if (!int_in(c, cap, "cap", p3, 1, 15, &a)) bad = 1;
                g.a = (uint8_t)a; g.lo = (uint8_t)lo; g.hi = (uint8_t)hi;
                if (!bad && ++ncap > 8) { ERR(cap, p3, "at most 8 cap rules in one stage's draw (the engine's look-ahead keeps 8)"); bad = 1; }
                if (!bad) bput(&c->ngdr, &g, sizeof g);
            } else if (!bad) {                                          /* range: never outside lo..hi */
                if (lo > 0) { g.lo = 0; g.hi = (uint8_t)(lo - 1); bput(&c->ngdr, &g, sizeof g); }
                if (hi < ngroups - 1) { g.lo = (uint8_t)(hi + 1); g.hi = (uint8_t)(ngroups - 1); bput(&c->ngdr, &g, sizeof g); }
                if (!lo && hi == ngroups - 1) ERR(gs, p3, "a range over every group says nothing");
            }
        } else if (cl || tr) {
            JNode *pr = cl ? cl : tr;
            int x, y;
            if (pr->n != 2 || pr->child->type != J_STR || pr->child->next->type != J_STR) { ERR(pr, p3, "%s is a pair of FIFA codes", cl ? "clash" : "travel"); unknown_keys(c, r, p3); continue; }
            x = nt_slot(c, pr->child->str); y = nt_slot(c, pr->child->next->str);
            if (x < 0 || y < 0) { ERR(pr, p3, "%s is not in the NT registry", x < 0 ? pr->child->str : pr->child->next->str); bad = 1; }
            else if (x == y) { ERR(pr, p3, "a pair of one nation"); bad = 1; }
            else {                                                      /* the engine keeps a stage's pairs in one 32-bit mask */
                for (k = 0; k < npair && !((px[k] == x && py[k] == y) || (px[k] == y && py[k] == x)); k++) {}
                if (k < npair) { ERR(pr, p3, "the pair %s / %s is listed twice", pr->child->str, pr->child->next->str); bad = 1; }
                else if (npair == 32) { ERR(pr, p3, "at most 32 clash + travel pairs in one stage's draw"); bad = 1; }
                else { px[npair] = (uint16_t)x; py[npair++] = (uint16_t)y; }
            }
            g.kind = SWC_GDR_PAIR; g.x = (uint16_t)x; g.y = (uint16_t)y;
            if (tr) {
                long a;
                if (!mx) { ERR(r, p3, "travel: 'max' pairs per group"); bad = 1; }
                else if (!int_in(c, mx, "max", p3, 1, 15, &a)) bad = 1;
                else if (tmax >= 0 && a != tmax) { ERR(mx, p3, "travel max %ld: the stage's travel pairs share one max (%d)", a, tmax); bad = 1; }
                else { tmax = (int)a; g.a = (uint8_t)a; }
            } else if (mx) { ERR(mx, p3, "a clash has no max (never together)"); bad = 1; }
            if (!bad) bput(&c->ngdr, &g, sizeof g);
        } else {                                                        /* define_tag */
            for (k = 3; k < ntag && (dt->type != J_STR || strcmp(tagn[k], dt->str)); k++) {}
            if (!nat || !nat->n) { ERR(r, p3, "define_tag lists its nations"); bad = 1; }
            for (q = nat ? nat->child : NULL; q; q = q->next) {
                int x = q->type == J_STR ? nt_slot(c, q->str) : -1;
                if (x < 0) { ERR(q, p3, "%s is not in the NT registry", q->type == J_STR ? q->str : "?"); bad = 1; continue; }
                g.kind = SWC_GDR_TAG; g.a = (uint8_t)k; g.x = (uint16_t)x;
                if (!bad && k < ntag) bput(&c->ngdr, &g, sizeof g);
            }
            (void)json_get(r, "define_tag");
        }
        unknown_keys(c, r, p3);
    }
    c->ko_used = 1;
}

/* the optional NT members of a stage: calendar {fifa_windows, days_per_md}, pots {from, snapshot}, h2h, tiebreakers_ref */
static void group_draw(C *c, JNode *v, const char *sp, int ngroups, int maxpot);

/* MC 388: the QF slot objects of a competition's group_nations (read without marking members used) */
static int qf_slots(JNode *cp)
{
    JNode *m, *st, *f, *g, *k;
    int n = 0;
    for (m = cp->child; m; m = m->next) if (m->key && !strcmp(m->key, "stages") && m->type == J_ARR)
        for (st = m->child; st; st = st->next) if (st->type == J_OBJ)
            for (f = st->child; f; f = f->next) if (f->key && !strcmp(f->key, "group_nations") && f->type == J_ARR)
                for (g = f->child; g; g = g->next) if (g->type == J_ARR) for (k = g->child; k; k = k->next) n += k->type == J_OBJ;
    return n;
}
/* MC 388 (engine_min 9; Reg. EURO 2026-28 art. 13.02(3)/(4)): a group_nations member that is a UNL QF tie's winner / loser, drawn as a
   placeholder: {"ko_slot": "<spec>/<comp>:<stage>", "tie": 1..8, "take": "winner" | "loser", "ref": ...}. Another spec of the build only;
   (ko_slot, tie, take) once in the stage. The adapter binds the source (the spec in the build, the stage = the comp's first knockout stage,
   tie <= its round-0 ties): swcc cannot see another spec. */
static void qf_slot(C *c, JNode *k, JNode *gn, int gi, const char *p2)
{
    JNode *ks = json_get(k, "ko_slot"), *ti = json_get(k, "tie"), *tk = json_get(k, "take"), *me = json_get(c->root, "id"), *g2, *k2;
    char buf[160], *sl, *co;
    int dup = 0;
    ref_check(c, json_get(k, "ref"), p2, "QF slot");
    unknown_keys(c, k, p2);
    if (!ks || ks->type != J_STR || strlen(ks->str) >= sizeof buf) { ERR(k, p2, "group %d: a QF slot names ko_slot \"<spec>/<comp>:<stage>\"", gi + 1); return; }
    strcpy(buf, ks->str);
    sl = strchr(buf, '/'); co = sl ? strchr(sl + 1, ':') : NULL;
    if (!sl || !co) { ERR(ks, p2, "group %d: ko_slot \"%s\" is \"<spec>/<comp>:<stage>\"", gi + 1, ks->str); return; }
    *sl = 0; *co = 0;
    if (!id_ok(buf, NULL) || !id_ok(sl + 1, NULL) || !id_ok(co + 1, NULL) || strchr(sl + 1, '/') || strchr(co + 1, ':')) {
        ERR(ks, p2, "group %d: ko_slot \"%s\": <spec>/<comp>:<stage> are three ids", gi + 1, ks->str); return; }
    if (me && me->type == J_STR && !strcmp(me->str, buf)) { ERR(ks, p2, "group %d: ko_slot \"%s\" is this spec itself (a slot names another spec's knockout)", gi + 1, ks->str); return; }
    if (!ti || ti->type != J_NUM || ti->num != (int)ti->num || ti->num < 1 || ti->num > 8) { ERR(ti ? ti : k, p2, "group %d: tie is 1..8 (the source round-0 tie order)", gi + 1); return; }
    if (!tk || tk->type != J_STR || (strcmp(tk->str, "winner") && strcmp(tk->str, "loser"))) { ERR(tk ? tk : k, p2, "group %d: take is \"winner\" or \"loser\"", gi + 1); return; }
    for (g2 = gn->child; g2; g2 = g2->next) if (g2->type == J_ARR) for (k2 = g2->child; k2; k2 = k2->next) if (k2->type == J_OBJ) {
        JNode *a = json_get(k2, "ko_slot"), *b = json_get(k2, "tie"), *d = json_get(k2, "take");
        dup += a && b && d && a->type == J_STR && b->type == J_NUM && d->type == J_STR && !strcmp(a->str, ks->str) && b->num == ti->num && !strcmp(d->str, tk->str);
    }
    if (dup > 1) ERR(k, p2, "group %d: QF slot %s tie %d %s listed %d times", gi + 1, ks->str, (int)ti->num, tk->str, dup);
}
/* MC 439 (A) / 440 (engine_min 10): "qf_real": {"ko_slot": "<spec>/<comp>:<stage>", "ties": [[home, away]..], "ref": ...} on a groups stage with
   QF slots = the REAL quarter-finalists of that knockout, tie order (1..n, n = the highest tie the stage's slots name), home first. The real draw
   excluded them, so none is a group member. One KOEN QFREAL row per side after the member rows; `ref` is checked, never emitted. */
static void qf_real(C *c, JNode *q, JNode *gn, int st_ix, const char *sp)
{
    JNode *ks = json_get(q, "ko_slot"), *ts = json_get(q, "ties"), *g, *k, *t;
    char p2[256];
    int ntie = 0, i, j, slots[16], n = 0;
    pathf(p2, sizeof p2, "%s.qf_real", sp);
    if (q->type != J_OBJ) { ERR(q, p2, "qf_real is {ko_slot, ties, ref}"); return; }
    ref_check(c, json_get(q, "ref"), p2, "qf_real");
    if (!ks || ks->type != J_STR) { ERR(q, p2, "qf_real names ko_slot \"<spec>/<comp>:<stage>\" (the knockout of the stage's QF slots)"); unknown_keys(c, q, p2); return; }
    for (g = gn->child; g; g = g->next) if (g->type == J_ARR) for (k = g->child; k; k = k->next) if (k->type == J_OBJ) {
        JNode *a = json_get(k, "ko_slot"), *b = json_get(k, "tie");
        if (a && b && a->type == J_STR && b->type == J_NUM && !strcmp(a->str, ks->str) && (int)b->num > ntie) ntie = (int)b->num;
    }
    if (!ntie) { ERR(ks, p2, "qf_real ko_slot \"%s\" names no knockout of this stage's QF slots", ks->str); unknown_keys(c, q, p2); return; }
    if (!ts || ts->type != J_ARR || ts->n != ntie) { ERR(ts ? ts : q, p2, "qf_real ties: %d [home, away] pairs (the stage's slots name ties 1..%d)", ntie, ntie); unknown_keys(c, q, p2); return; }
    for (t = ts->child, i = 0; t; t = t->next, i++) {
        if (t->type != J_ARR || t->n != 2 || t->child->type != J_STR || t->child->next->type != J_STR) { ERR(t, p2, "qf_real tie %d: [home, away] FIFA codes", i + 1); continue; }
        for (k = t->child, j = 0; k; k = k->next, j++) {
            int sl = c->ntreg ? nt_slot(c, k->str) : -1, m;
            JNode *g2, *k2;
            if (c->ntreg && sl < 0) { ERR(k, p2, "qf_real tie %d: \"%s\" is not in the NT registry", i + 1, k->str); continue; }
            for (m = 0; m < n; m++) if (slots[m] == sl && sl >= 0) ERR(k, p2, "qf_real tie %d: \"%s\" listed twice", i + 1, k->str);
            for (g2 = gn->child; g2; g2 = g2->next) if (g2->type == J_ARR) for (k2 = g2->child; k2; k2 = k2->next)
                if (k2->type == J_STR && !strcmp(k2->str, k->str)) ERR(k, p2, "qf_real tie %d: \"%s\" is a group member (the real draw excluded the quarter-finalists)", i + 1, k->str);
            if (n < 16) slots[n++] = sl;
            if (sl >= 0) {
                uint32_t off = str_add(c, ks->str);
                if (off >= 0x7FFF) { ERR(ks, p2, "ko_slot: string table past 32 KB"); continue; }
                put_koen(c, st_ix, SWC_KOEN_QFREAL, 0, sl, (int)(0x8000u | off), i + 1, j + 1, 1, 0);
            }
        }
    }
    unknown_keys(c, q, p2);
    c->v10_used = 1;
}
static void nt_stage(C *c, JNode *st, const char *sp, int type, int is_nt, SwcStage *s, JNode *cp)
{
    JNode *v, *m;
    char p2[340];
    int maxpot = -1;
    if ((v = opt(c, st, "calendar", J_OBJ, sp))) {
        JNode *fw, *dm, *wm;
        pathf(p2, sizeof p2, "%s.calendar", sp);
        if (!is_nt) ERR(v, p2, "calendar.fifa_windows belongs to a nations competition");
        if (json_get(v, "window") || json_get(v, "matchdays")) ERR(v, p2, "fifa_windows cannot be combined with window / matchdays in one stage");
        fw = need(c, v, "fifa_windows", J_ARR, p2);
        if (fw) {
            JNode *o;
            if (!fw->n) ERR(fw, p2, "fifa_windows: at least one window id");
            for (m = fw->child; m; m = m->next) {
                if (m->type != J_STR || !*m->str) { ERR(m, p2, "a window id is a non-empty string"); continue; }
                if (!window_id_ok(m->str)) { ERR(m, p2, "window id \"%s\": the format is w<yyyy>-<mm> (w2026-09)", m->str); continue; }
                if (!window_id_known(m->str)) { ERR(m, p2, "window id \"%s\" is not in the windows table (fifa_windows_2627.json: the keys come from tools/fifawin.py -inc)", m->str); continue; }
                for (o = fw->child; o != m; o = o->next) if (o->type == J_STR && !strcmp(o->str, m->str)) { ERR(m, p2, "window \"%s\" listed twice", m->str); break; }
            }
        }
        if ((dm = opt(c, v, "days_per_md", J_NUM, p2))) { long x; int_in(c, dm, "days_per_md", p2, 1, 40, &x); }
        if ((wm = json_get(v, "window_mds"))) {                       /* GAP-3: the matchdays this stage plays in a window it shares (CONCACAF R1 md 1-2, R2 md 3-4 in w2027-09) */
            if (wm->type != J_OBJ || !wm->n) ERR(wm, p2, "window_mds is {window: [first_md, last_md]}");
            else for (m = wm->child; m; m = m->next) {
                JNode *a = m->type == J_ARR && m->n == 2 ? m->child : NULL, *b = a ? a->next : NULL, *o;
                int in = 0;
                if (fw) for (o = fw->child; o; o = o->next) if (o->type == J_STR && !strcmp(o->str, m->key)) in = 1;
                if (!in) { ERR(m, p2, "window_mds: \"%s\" is not one of this stage's fifa_windows", m->key); continue; }
                if (!a || !b || a->type != J_NUM || b->type != J_NUM || !a->is_int || !b->is_int || a->num < 1 || b->num < a->num || b->num > 8) {
                    ERR(m, p2, "window_mds \"%s\": [first, last] matchdays, 1 <= first <= last <= 8", m->key); continue; }
                if (c->nwm < 128) {
                    const char *cf = json_get(cp, "country") && json_get(cp, "country")->type == J_STR ? json_get(cp, "country")->str : "";
                    snprintf(c->wm[c->nwm].conf, sizeof c->wm[0].conf, "%s", cf); snprintf(c->wm[c->nwm].win, sizeof c->wm[0].win, "%s", m->key);
                    snprintf(c->wm[c->nwm].stage, sizeof c->wm[0].stage, "%s", sp); c->wm[c->nwm].a = (int)a->num; c->wm[c->nwm].b = (int)b->num; c->nwm++;
                }
            }
        }
        unknown_keys(c, v, p2);
    }
    if ((v = json_get(st, "group_windows"))) {                       /* GAP-3: the windows each group plays in (UEFA: the 5-team groups start two windows earlier) */
        JNode *cal = json_get(st, "calendar"), *fw2 = cal ? json_get(cal, "fifa_windows") : NULL, *g, *w, *o;
        pathf(p2, sizeof p2, "%s.group_windows", sp);
        if (!is_nt) ERR(v, p2, "group_windows belongs to a nations competition");
        else if (type != SWC_ST_GROUPS && type != SWC_ST_LEAGUE_PHASE) ERR(v, p2, "group_windows goes on a groups or league_phase stage");
        else if (!fw2 || fw2->type != J_ARR) ERR(v, p2, "group_windows needs calendar.fifa_windows (the stage's windows)");
        else if (v->type != J_ARR || (s->groups && v->n != s->groups)) ERR(v, p2, "group_windows is one list of window ids per group (%d groups)", s->groups);
        else for (g = v->child; g; g = g->next) {
            int last = -1, k;
            if (g->type != J_ARR || !g->n) { ERR(g, p2, "a group's windows: a non-empty list of window ids"); continue; }
            for (w = g->child; w; w = w->next) {
                for (o = fw2->child, k = 0; o && !(o->type == J_STR && w->type == J_STR && !strcmp(o->str, w->str)); o = o->next) k++;
                if (!o) { ERR(w, p2, "group window \"%s\" is not one of the stage's fifa_windows", w->type == J_STR ? w->str : "?"); continue; }
                if (k <= last) ERR(w, p2, "a group's windows follow the stage's fifa_windows order, once each");
                last = k;
            }
        }
    }
    if ((v = json_get(st, "group_nations"))) {                       /* the real draw is done: fixed membership, XOR a draw source */
        JNode *g, *nat = json_get(json_get(cp, "participants"), "nations"), *sz = json_get(st, "sizes"), *pn;
        int gi = 0, pos = 0, gsz0 = -1, nslot = 0;
        pathf(p2, sizeof p2, "%s.group_nations", sp);
        if (!is_nt) ERR(v, p2, "group_nations belongs to a nations competition");
        if (type != SWC_ST_GROUPS && type != SWC_ST_LEAGUE_PHASE) ERR(v, p2, "group_nations goes on a groups or league_phase stage");
        if (json_get(st, "pots")) ERR(v, p2, "group_nations (fixed membership) and pots (a draw) are exclusive");
        if (v->type != J_ARR) { ERR(v, p2, "group_nations is a list of groups, each a list of FIFA codes (or QF slot objects {ko_slot, tie, take})"); return; }
        if (s->groups && v->n != s->groups) ERR(v, p2, "%d groups listed, 'groups' says %d", v->n, s->groups);
        pn = nat ? nat->child : NULL;
        for (g = v->child; g; g = g->next, gi++) {
            JNode *k; int cnt = 0;
            if (g->type != J_ARR) { ERR(g, p2, "group %d: a list of FIFA codes", gi + 1); continue; }
            for (k = g->child; k; k = k->next, cnt++, pos++) {
                JNode *o; int seen = 0;
                if (k->type == J_OBJ) { pos--; nslot++; qf_slot(c, k, v, gi, p2); continue; }   /* MC 388: a QF winner / loser slot (not a participant) */
                if (k->type != J_STR) { ERR(k, p2, "group %d: a FIFA code is a string", gi + 1); continue; }
                if (c->ntreg && nt_slot(c, k->str) < 0) ERR(k, p2, "group %d: \"%s\" is not in the NT registry", gi + 1, k->str);
                for (o = nat ? nat->child : NULL; o; o = o->next) if (o->type == J_STR && !strcmp(o->str, k->str)) seen = 1;
                if (!seen) ERR(k, p2, "group %d: \"%s\" is not in participants.nations", gi + 1, k->str);
                else if (!pn || pn->type != J_STR || strcmp(pn->str, k->str))
                    ERR(k, p2, "participants.nations must list the nations in group order (group %d: \"%s\" is out of place)", gi + 1, k->str);
                if (pn) pn = pn->next;
                { int n = 0; JNode *g2, *k2; for (g2 = v->child; g2; g2 = g2->next) if (g2->type == J_ARR) for (k2 = g2->child; k2; k2 = k2->next) if (k2->type == J_STR && !strcmp(k2->str, k->str)) n++;
                  if (n > 1) ERR(k, p2, "\"%s\" is in %d groups", k->str, n); }
            }
            if (sz) { JNode *e = sz->child; int i; for (i = 0; e && i < gi; i++) e = e->next;
                      if (e && e->type == J_NUM && (int)e->num != cnt) ERR(g, p2, "group %d has %d nations, sizes says %d", gi + 1, cnt, (int)e->num); }
            else { if (gsz0 < 0) gsz0 = cnt; else if (cnt != gsz0) ERR(g, p2, "group %d has %d nations, the others %d (give 'sizes' for unequal groups)", gi + 1, cnt, gsz0); }
        }
        if (nat && pos != nat->n) ERR(v, p2, "%d nations in groups, participants.nations has %d (a participant in no group)", pos, nat->n);
        if (nslot) {                                                  /* MC 388 (engine_min 9): every member a KOEN row, in group order */
            int st_ix = (int)(c->stag.n / sizeof(SwcStage)), ord = 0;
            if (type != SWC_ST_GROUPS) ERR(v, p2, "a QF slot (ko_slot) goes on a groups stage");
            for (g = v->child; g; g = g->next) if (g->type == J_ARR) {
                JNode *k;
                for (k = g->child; k; k = k->next) {
                    ord++;
                    if (k->type == J_STR) put_koen(c, st_ix, SWC_KOEN_FIXED, 0, c->ntreg && nt_slot(c, k->str) >= 0 ? nt_slot(c, k->str) : 0, 0xFFFF, ord, 0, 1, 0);
                    else if (k->type == J_OBJ) {
                        JNode *ks = json_get(k, "ko_slot"), *ti = json_get(k, "tie"), *tk = json_get(k, "take");
                        if (ks && ks->type == J_STR && ti && ti->type == J_NUM && tk && tk->type == J_STR) {
                            uint32_t off = str_add(c, ks->str);
                            if (off >= 0x7FFF) { ERR(ks, p2, "ko_slot: string table past 32 KB"); continue; }
                            put_koen(c, st_ix, SWC_KOEN_QFPH, 0, 0, (int)(0x8000u | off), (int)ti->num, strcmp(tk->str, "loser") ? 1 : 2, 1, 0);
                        }
                    }
                }
            }
            c->v9_used = 1;
        }
        if ((m = json_get(st, "qf_real"))) {                          /* MC 439 (A) / 440: the real quarter-finalists behind the slots */
            if (!nslot || type != SWC_ST_GROUPS) ERR(m, p2, "qf_real goes on a groups stage with QF slots (ko_slot members)");
            else qf_real(c, m, v, (int)(c->stag.n / sizeof(SwcStage)), sp);
        }
    } else if ((m = json_get(st, "qf_real"))) {
        ERR(m, sp, "qf_real goes on a groups stage with QF slots (ko_slot members in group_nations)");
    }
    if (type == SWC_ST_LEAGUE_PHASE && is_nt) {                       /* Swiss-style league phase: a fixed number of matches per team */
        JNode *fx = need(c, st, "fixtures", J_STR, sp), *mp = need(c, st, "matches_per_team", J_NUM, sp), *hp = need(c, st, "home_per_team", J_NUM, sp), *gn = json_get(st, "group_nations");
        long m = 0, h = 0;
        pathf(p2, sizeof p2, "%s", sp);
        if (fx) {
            if (!strcmp(fx->str, "draw_swiss")) ERR(fx, p2, "fixtures \"draw_swiss\" is reserved: no cited draw procedure exists yet (use \"prefill\" with the real fixtures)");
            else if (strcmp(fx->str, "prefill")) ERR(fx, p2, "fixtures is \"prefill\" (the pinned real fixtures)");
        }
        if (int_in(c, mp, "matches_per_team", p2, 1, 40, &m) & int_in(c, hp, "home_per_team", p2, 0, 40, &h)) {
            if (h * 2 != m) ERR(hp, p2, "home_per_team %ld and matches_per_team %ld: half at home, half away", h, m);
            else s->legs = (uint8_t)m;                                    /* a league_phase stage carries its matches per team in `legs` */
            if (gn && gn->type == J_ARR) { JNode *g; for (g = gn->child; g; g = g->next) if (g->type == J_ARR && g->n - 1 < m) ERR(g, p2, "matches_per_team %ld: a group of %d has only %d opponents", m, g->n, g->n - 1); }
        }
        if (!gn) ERR(st, p2, "a league_phase stage of nations names its groups (group_nations): the draw is made");
    } else if (type == SWC_ST_GROUPS && is_nt && json_get(st, "fixtures") && json_get(st, "fixtures")->type == J_STR && !strcmp(json_get(st, "fixtures")->str, "pot_pairs")) {   /* GAP-10 (MC 26/11, UNL 2028-29): "pot_pairs" */
        JNode *fx = need(c, st, "fixtures", J_STR, sp), *mp = need(c, st, "matches_per_team", J_NUM, sp), *hp = need(c, st, "home_per_team", J_NUM, sp);
        JNode *pr = json_get(json_get(st, "pots"), "rows"), *q;
        long m = 0, h = 0;
        (void)fx;                                                         /* (checked above: "pot_pairs") */
        int g = s->groups ? s->groups : 1, np = 0, ok = 1;
        if (s->legs != 1) ERR(st, sp, "fixtures \"pot_pairs\": legs 1 (the partner's two meetings are the template's)");
        if (!pr || pr->type != J_ARR) { ERR(st, sp, "fixtures \"pot_pairs\" needs pots.rows (two teams of each pot in a group)"); ok = 0; }
        else for (q = pr->child; q; q = q->next) {
            JNode *sz = json_get(q, "size");
            if (!sz || sz->type != J_NUM || (sz->num != 0 && (int)sz->num != 2 * g) || (sz->num == 0 && q->next)) {
                ERR(q, sp, "fixtures \"pot_pairs\": every pot holds 2 x groups = %d teams (the last may be the rest, size 0)", 2 * g); ok = 0; }
            np++;
        }
        if (ok && s->teams && s->teams != 2 * g * np) { ERR(st, sp, "fixtures \"pot_pairs\": %d teams, %d pots of %d", s->teams, np, 2 * g); ok = 0; }
        if (int_in(c, mp, "matches_per_team", sp, 1, 40, &m) & int_in(c, hp, "home_per_team", sp, 0, 40, &h)) {
            if (ok && m != 2 * np) ERR(mp, sp, "fixtures \"pot_pairs\": %d pots -> the partner twice + %d others once = %d matches, not %ld", np, 2 * np - 2, 2 * np, m);
            if (h * 2 != m) ERR(hp, sp, "home_per_team %ld and matches_per_team %ld: half at home, half away", h, m);
        }
        if (json_get(st, "group_nations")) ERR(st, sp, "fixtures \"pot_pairs\" goes with a draw (pots): the template places pot p at positions 2p, 2p + 1");
        s->flags |= SWC_SF_POTPAIRS;
        c->v5_used = 1;
    } else if (json_get(st, "fixtures") || json_get(st, "matches_per_team") || json_get(st, "home_per_team")) ERR(st, sp, "fixtures / matches_per_team / home_per_team belong to a league_phase stage of a nations competition (a groups stage takes only \"pot_pairs\")");
    if ((v = opt(c, st, "pots", J_OBJ, sp))) {
        JNode *fr, *sn;
        pathf(p2, sizeof p2, "%s.pots", sp);
        if (json_get(v, "ref")) ref_check(c, json_get(v, "ref"), p2, "pots");                 /* (validation only, 0 B) */
        if (!is_nt) ERR(v, p2, "pots.from \"fifa_ranking\" belongs to a nations competition");
        if (type != SWC_ST_GROUPS && type != SWC_ST_LEAGUE_PHASE) ERR(v, p2, "pots go on a groups or league_phase stage");
        JNode *rows = opt(c, v, "rows", J_ARR, p2), *pins = opt(c, v, "pins", J_ARR, p2);
        int fifa, rix = -1, skd = 0;
        fr = need(c, v, "from", J_STR, p2);
        fifa = fr && !strcmp(fr->str, "fifa_ranking");
        if (fr && !strncmp(fr->str, "stored:", 7)) {             /* GAP-10: a stored ranking of the previous edition */
            if (!(skd = stored_kind(fr->str + 7))) ERR(fr, p2, "pots.from \"stored:prev.<kind>\" (kinds: final_overall)");
            else c->v5_used = 1;
        } else if (fr && !fifa && strncmp(fr->str, "rank:", 5)) ERR(fr, p2, "pots.from is \"fifa_ranking\" or \"rank:<id>\" (a ranking of the world's 'rankings')");
        if (fr && !fifa && !strncmp(fr->str, "rank:", 5) && (rix = ranking_index(c, fr->str + 5)) < 0) ERR(fr, p2, "pots.from: no ranking \"%s\" in the world's 'rankings'", fr->str + 5);
        sn = json_get(v, "snapshot");
        if (fifa && !rows && (!sn || sn->type != J_STR || !*sn->str))         /* a pinned real draw (no rows): a cited snapshot */
            ERR(v, p2, "pots.from \"fifa_ranking\" needs a 'snapshot' id (never a live ranking)");
        if (rows && sn) ERR(sn, p2, "pots with rows cut from the game's own ranking at the draw: no snapshot (Davide 23/11: FIFA ranking computed in the game)");
        if (!fifa && sn) ERR(sn, p2, "pots.snapshot goes with from \"fifa_ranking\"");
        if (pins && !rows) ERR(pins, p2, "pots.pins go with pots.rows (a pin takes its place out of its pot's row)");
        if (rows) {                                          /* NPOT (append-only 23/11): the pot cut, from the cited draw procedure */
            JNode *q;
            int qi = 0, last = -1, prev_pre = 0, rest = 0, fixed = 0, bad = 0, me = (int)(c->stag.n / sizeof(SwcStage));
            int npin = 0, pinpot[16], pinused[16], prepot = -1;
            uint16_t ref = (uint16_t)(skd ? skd : fifa || rix < 0 ? 0 : rix);              /* FIFA: the game's ranking (E3 swrank_order), ref 0 */
            if (!is_nt || (type != SWC_ST_GROUPS && type != SWC_ST_LEAGUE_PHASE) || !fr || (!fifa && !skd && rix < 0)) bad = 1;
            if (skd && pins) { ERR(pins, p2, "pots from a stored ranking: no pins"); bad = 1; }
            if (!rows->n) { ERR(rows, p2, "pots.rows: at least one row"); bad = 1; }
            if (pins) {                                      /* PIN (Gold Cup 2027, 23/11): a nation into a pot whatever its rank; rows first */
                int slots[16], k;
                if (!pins->n) { ERR(pins, p2, "pots.pins: at least one pin"); bad = 1; }
                for (q = pins->child; q; q = q->next) {
                    JNode *na = need(c, q, "nation", J_STR, p2), *pt = need(c, q, "pot", J_NUM, p2);
                    long pot = 0; int sl = -1;
                    char p3[360];
                    snprintf(p3, sizeof p3, "%s.pins[%d]", p2, npin);
                    ref_check(c, json_get(q, "ref"), p3, "pot pin");
                    unknown_keys(c, q, p3);
                    if (!na || !pt || !int_in(c, pt, "pot", p3, 0, 15, &pot)) { bad = 1; continue; }
                    if ((sl = nt_slot(c, na->str)) < 0) { ERR(na, p3, "%s is not in the NT registry", na->str); bad = 1; continue; }
                    for (k = 0; k < npin && slots[k] != sl; k++) {}
                    if (k < npin) { ERR(na, p3, "%s is pinned twice", na->str); bad = 1; continue; }
                    if (npin == 16) { ERR(q, p3, "at most 16 pins in one stage's pots"); bad = 1; continue; }
                    slots[npin] = sl; pinpot[npin] = (int)pot; pinused[npin++] = 0;
                }
                for (k = 0; k < npin && !bad; k++) {
                    SwcPot r;
                    memset(&r, 0, sizeof r);
                    r.stage = (uint16_t)me; r.pot = (uint8_t)pinpot[k]; r.size = 1; r.flags = SWC_POT_PIN; r.ref = (uint16_t)slots[k];
                    bput(&c->npot, &r, sizeof r);
                }
            }
            for (q = rows->child; q; q = q->next, qi++) {
                JNode *pt = need(c, q, "pot", J_NUM, p2), *sz = opt(c, q, "size", J_NUM, p2), *pre = opt(c, q, "pre", J_STR, p2), *ti = opt(c, q, "tier", J_BOOL, p2);
                long pot = 0, size = 0;
                int tier = ti && ti->b, gs = -1;
                SwcPot r;
                char p3[360];
                snprintf(p3, sizeof p3, "%s.rows[%d]", p2, qi);
                if (skd && (pre || tier)) { ERR(q, p3, "pots from a stored ranking: plain rows only (no 'pre' / 'tier')"); bad = 1; }
                if (!int_in(c, pt, "pot", p3, 0, 15, &pot) || (sz && !int_in(c, sz, "size", p3, 0, 255, &size))) { bad = 1; continue; }
                if (rest) { ERR(q, p3, "a row after the 'rest' row (size 0)"); bad = 1; }
                if (pot < last || (qi == 0 && pot)) { ERR(pt, p3, "pots start at 0 and never go down (pot %ld after %d)", pot, last); bad = 1; }
                if (prev_pre && !tier) { ERR(q, p3, "a 'pre' row is followed by a 'tier' row (the tier fixes the count)"); bad = 1; }
                if (pre) {
                    char cid[64]; const char *colon = strchr(pre->str, ':'); int k;
                    if (qi) { ERR(pre, p3, "'pre' is the first row of the pots"); bad = 1; }
                    if (tier) { ERR(q, p3, "a row is 'pre' or 'tier', not both"); bad = 1; }
                    if (!colon || (size_t)(colon - pre->str) >= sizeof cid) { ERR(pre, p3, "pre is \"competition:stage\" (a knock-out stage whose entrants are the pre-set)"); bad = 1; }
                    else {
                        memcpy(cid, pre->str, (size_t)(colon - pre->str)); cid[colon - pre->str] = 0;
                        k = find_comp(c, cid);
                        if (k < 0) { ERR(pre, p3, "pre: no competition \"%s\" in this world", cid); bad = 1; }
                        else if ((gs = stage_gindex(c, k, colon + 1)) < 0) { ERR(pre, p3, "pre: no stage \"%s\" in %s", colon + 1, cid); bad = 1; }
                        else if (!comp_nations(c, k, 0)) { ERR(pre, p3, "pre: %s is not a nations competition", cid); bad = 1; }
                        else {
                            JNode *s0 = json_get(c->comps[k], "stages")->child, *ty, *id;
                            for (; s0; s0 = s0->next) if ((id = json_get(s0, "id")) && id->type == J_STR && !strcmp(id->str, colon + 1)) break;
                            ty = s0 ? json_get(s0, "type") : NULL;
                            if (!ty || ty->type != J_STR || (strcmp(ty->str, "knockout") && strcmp(ty->str, "playoff"))) { ERR(pre, p3, "pre: %s is not a knockout / playoff stage", pre->str); bad = 1; }
                        }
                    }
                } else if (tier) {
                    if (!qi) { ERR(q, p3, "a 'tier' row completes the previous pot: not the first row"); bad = 1; }
                    else if (!prev_pre) { ERR(q, p3, "a 'tier' row completes a 'pre' row (the row before it)"); bad = 1; }
                    if (!size) { ERR(q, p3, "a 'tier' row has a size"); bad = 1; }
                    fixed += (int)size;
                } else if (!sz) { ERR(q, p3, "a row has a size (0 = the rest)"); bad = 1; }
                else if (!size) rest = 1;
                else fixed += (int)size;
                if (!pre && !tier && qi && prev_pre) bad = 1;
                prev_pre = pre != NULL;
                last = (int)pot;
                if (pre || tier) prepot = (int)pot;
                else if (size) {                             /* the pins of this pot take their places out of its first plain row */
                    int k, n = 0;
                    for (k = 0; k < npin; k++) if (pinpot[k] == pot && !pinused[k]) { pinused[k] = 1; n++; }
                    if (n > size) { ERR(q, p3, "pot %ld: %d pins in a row of %ld", pot, n, size); bad = 1; }
                    size -= n;
                    if (!size) { unknown_keys(c, q, p3); continue; }         /* a pot of pins only: no plain row */
                } else { int k; for (k = 0; k < npin; k++) if (pinpot[k] == pot) pinused[k] = 1; }   /* the rest row takes what is left */
                memset(&r, 0, sizeof r);
                r.stage = (uint16_t)me; r.pot = (uint8_t)pot; r.size = (uint8_t)size;
                r.flags = (uint8_t)((pre ? SWC_POT_PRE : 0) | (tier ? SWC_POT_TIER : 0) | (!pre && fifa ? SWC_POT_FIFA : 0) | (!pre && skd ? SWC_POT_STORED : 0));
                r.ref = pre ? (uint16_t)(gs < 0 ? 0 : gs) : ref;
                if (!bad) bput(&c->npot, &r, sizeof r);
                unknown_keys(c, q, p3);
            }
            if (prev_pre) { ERR(rows, p2, "a 'pre' row is followed by a 'tier' row (the tier fixes the count)"); bad = 1; }
            { int k; for (k = 0; k < npin; k++) {
                if (pinpot[k] == prepot) { ERR(pins, p2, "pots.pins[%d]: pot %d is cut by 'pre' / 'tier' rows: no pin there", k, pinpot[k]); bad = 1; }
                else if (!pinused[k]) { ERR(pins, p2, "pots.pins[%d]: pot %d has no plain row to take the pin from", k, pinpot[k]); bad = 1; } } }
            if (!bad) maxpot = last;
            if (!bad && s->teams && (rest ? fixed >= s->teams : fixed != s->teams))
                ERR(rows, p2, "pots.rows hold %d fixed places%s, the stage has %d teams", fixed, rest ? " before the rest" : "", s->teams);
            if (!bad) c->ko_used = 1;
        }
        unknown_keys(c, v, p2);
    }
    if ((v = opt(c, st, "group_draw", J_ARR, sp))) {
        pathf(p2, sizeof p2, "%s.group_draw", sp);
        if (!is_nt || type != SWC_ST_GROUPS) ERR(v, p2, "group_draw goes on a groups stage of a nations competition");
        else if (maxpot < 0) ERR(v, p2, "group_draw needs the stage's pots with rows (the draw starts from the pots)");
        else group_draw(c, v, p2, s->groups, maxpot);
    }
    if ((v = opt(c, st, "h2h", J_STR, sp))) {
        if (type != SWC_ST_ROUND_ROBIN && type != SWC_ST_GROUPS) ERR(v, sp, "h2h goes on a round_robin or groups stage");
        else if (!strcmp(v->str, "recursive")) s->flags |= 2;
        else if (strcmp(v->str, "once")) ERR(v, sp, "h2h must be \"once\" or \"recursive\"");
    }
    if ((v = opt(c, st, "venue", J_STR, sp))) {             /* GAP-5 (26/11): a groups stage played at one neutral venue (AFC r4) */
        if (!is_nt || type != SWC_ST_GROUPS) ERR(v, sp, "venue goes on a groups stage of a nations competition");
        else if (!strcmp(v->str, "neutral")) s->flags |= SWC_SF_NEUTRAL;
        else if (strcmp(v->str, "home")) ERR(v, sp, "venue must be \"home\" or \"neutral\"");
    }
    if ((v = opt(c, st, "home_nations", J_ARR, sp))) {      /* GAP-8 (26/11): these nations at home, every other match neutral (WC finals) */
        int me = (int)(c->stag.n / sizeof(SwcStage)), nh = 0, k;
        uint16_t hx[16];
        JNode *q;
        if (!is_nt || type != SWC_ST_GROUPS) ERR(v, sp, "home_nations goes on a groups stage of a nations competition");
        else if (s->flags & SWC_SF_NEUTRAL) ERR(v, sp, "home_nations on a neutral venue: every match there is neutral, no nation is at home");
        else if (!v->n) ERR(v, sp, "home_nations lists at least one nation");
        else for (q = v->child; q; q = q->next) {
            int x = q->type == J_STR ? nt_slot(c, q->str) : -1;
            SwcGdr g;
            if (x < 0) { ERR(q, sp, "home_nations: %s is not in the NT registry", q->type == J_STR ? q->str : "?"); continue; }
            for (k = 0; k < nh && hx[k] != x; k++) {}
            if (k < nh) { ERR(q, sp, "home_nations: %s twice", q->str); continue; }
            if (nh == 16) { ERR(q, sp, "home_nations: at most 16"); break; }
            hx[nh++] = (uint16_t)x;
            memset(&g, 0, sizeof g); g.stage = (uint16_t)me; g.kind = SWC_GDR_HOME; g.x = (uint16_t)x;
            bput(&c->ngdr, &g, sizeof g);
        }
        c->ko_used = 1;
    }
    if ((v = opt(c, st, "home_first", J_ARR, sp))) {        /* the WC 2030 centenary matches (26/11): at home on matchday 1 only */
        int me = (int)(c->stag.n / sizeof(SwcStage)), nk = 0, k;
        uint16_t kx[16];
        JNode *q, *hn = json_get(st, "home_nations");
        if (!is_nt || type != SWC_ST_GROUPS) ERR(v, sp, "home_first goes on a groups stage of a nations competition");
        else if (s->flags & SWC_SF_NEUTRAL) ERR(v, sp, "home_first on a neutral venue: every match there is neutral");
        else if (!v->n) ERR(v, sp, "home_first lists at least one nation");
        else for (q = v->child; q; q = q->next) {
            int x = q->type == J_STR ? nt_slot(c, q->str) : -1;
            SwcGdr g;
            JNode *h;
            if (x < 0) { ERR(q, sp, "home_first: %s is not in the NT registry", q->type == J_STR ? q->str : "?"); continue; }
            for (h = hn && hn->type == J_ARR ? hn->child : NULL; h && !(h->type == J_STR && !strcmp(h->str, q->str)); h = h->next) {}
            if (h) { ERR(q, sp, "home_first: %s is in home_nations too (home in every match already)", q->str); continue; }
            for (k = 0; k < nk && kx[k] != x; k++) {}
            if (k < nk) { ERR(q, sp, "home_first: %s twice", q->str); continue; }
            if (nk == 16) { ERR(q, sp, "home_first: at most 16"); break; }
            kx[nk++] = (uint16_t)x;
            memset(&g, 0, sizeof g); g.stage = (uint16_t)me; g.kind = SWC_GDR_FIRST; g.x = (uint16_t)x;
            bput(&c->ngdr, &g, sizeof g);
        }
        c->ko_used = 1;
    }
    if ((v = opt(c, st, "qualify_skip", J_ARR, sp))) {      /* GAP-6 (26/11): results count, places skipped (CONMEBOL 2030 hosts) */
        int me = (int)(c->stag.n / sizeof(SwcStage)), nk = 0, k;
        uint16_t kx[16];
        JNode *q;
        if (!is_nt || type != SWC_ST_GROUPS) ERR(v, sp, "qualify_skip goes on a groups stage of a nations competition");
        else if (s->groups > 1) ERR(v, sp, "qualify_skip: a stage of one group (the places of one table)");
        else if (!v->n) ERR(v, sp, "qualify_skip lists at least one nation");
        else for (q = v->child; q; q = q->next) {
            int x = q->type == J_STR ? nt_slot(c, q->str) : -1;
            SwcGdr g;
            if (x < 0) { ERR(q, sp, "qualify_skip: %s is not in the NT registry", q->type == J_STR ? q->str : "?"); continue; }
            for (k = 0; k < nk && kx[k] != x; k++) {}
            if (k < nk) { ERR(q, sp, "qualify_skip: %s twice", q->str); continue; }
            if (nk == 16) { ERR(q, sp, "qualify_skip: at most 16"); break; }
            kx[nk++] = (uint16_t)x;
            memset(&g, 0, sizeof g); g.stage = (uint16_t)me; g.kind = SWC_GDR_SKIP; g.x = (uint16_t)x;
            bput(&c->ngdr, &g, sizeof g);
        }
        c->ko_used = 1;
    }
    if ((v = json_get(st, "tiebreakers_ref"))) ref_check(c, v, sp, "tiebreakers_ref");
}

/* the optional NT members of a competition: hosts, guests, out_rules, discipline */
static void nt_members(C *c, JNode *cp, int ci, SwcComp *rec, const char *path, StageInfo *st, int nst)
{
    JNode *parts = json_get(cp, "participants"), *nat = parts ? json_get(parts, "nations") : NULL, *v, *m;
    int is_nt = (rec->flags & SWC_CF_NATIONS) != 0, k;
    static const char *const KEYS[] = { "hosts", "guests", "out_rules", "discipline", "deductions" };
    for (k = 0; k < 5; k++)
        if (json_get(cp, KEYS[k]) && !is_nt) ERR(json_get(cp, KEYS[k]), path, "'%s' belongs to a nations competition (participants.nations)", KEYS[k]);
    if (!is_nt) return;
    {
        SwcNatComp nc;
        int have = 0, gi;
        memset(&nc, 0, sizeof nc);
        nc.comp = (uint16_t)ci;
        for (gi = 0; gi < 2; gi++) {
            const char *key = gi ? "guests" : "hosts";
            if (!(v = opt(c, cp, key, J_ARR, path))) continue;
            if (!nat) { ERR(v, path, "'%s' need a fixed participants.nations list", key); continue; }
            if (gi) nc.guest_first = (uint16_t)(c->natn.n / 2); else nc.host_first = (uint16_t)(c->natn.n / 2);
            for (m = v->child; m; m = m->next) {
                int sl;
                if (m->type != J_STR) { ERR(m, path, "%s: a FIFA code", key); continue; }
                code_in_nations(c, m, nat, path, gi ? "guest" : "host");
                sl = nt_slot(c, m->str);
                if (sl >= 0) { uint16_t u = (uint16_t)sl; bput(&c->natn, &u, 2); if (gi) nc.nguest++; else nc.nhost++; }
            }
            have = 1;
        }
        if (have) bput(&c->ntcp, &nc, sizeof nc);
    }
    if ((v = opt(c, cp, "deductions", J_ARR, path))) {      /* points deductions (append-only, MC 22/11): each one cited, never invented */
        int i = 0;
        if (!v->n) ERR(v, path, "deductions: at least one row (or leave the member out)");
        for (m = v->child; m; m = m->next, i++) {
            char dp[300];
            JNode *na, *pt;
            long pts = 0;
            int sl = -1;
            pathf(dp, sizeof dp, "%s.deductions[%d]", path, i);
            if (m->type != J_OBJ) { ERR(m, dp, "a row is an object {nation, points, ref}"); continue; }
            na = need(c, m, "nation", J_STR, dp); pt = need(c, m, "points", J_NUM, dp);
            if (na && c->ntreg && (sl = nt_slot(c, na->str)) < 0) ERR(na, dp, "nation \"%s\" is not in the NT registry", na->str);
            if (na && nat) code_in_nations(c, na, nat, dp, "deduction");
            int_in(c, pt, "points", dp, 1, 99, &pts);
            ref_check(c, json_get(m, "ref"), dp, "deduction");
            unknown_keys(c, m, dp);
            if (sl >= 0 && pts >= 1 && pts <= 99) {
                SwcNded d; d.comp = (uint16_t)ci; d.slot = (uint16_t)sl; d.points = (uint16_t)pts; d.pad = 0;
                bput(&c->nded, &d, sizeof d); c->ko_used = 1;
            }
        }
    }
    if ((v = opt(c, cp, "out_rules", J_ARR, path))) {
        static const char *const ST[] = { "withdrawn", "excluded" }, *const SG[] = { "group", "league", "knockout" },
                                *const RS[] = { "annulled", "awarded", "kept" };
        int seen[2][3] = {{0}}, i = 0;
        if (!v->n) ERR(v, path, "out_rules: at least one row (or leave the member out)");
        for (m = v->child; m; m = m->next, i++) {
            char op[300];
            JNode *a, *b, *r, *as, *pm;
            int si, gi2, ri;
            pathf(op, sizeof op, "%s.out_rules[%d]", path, i);
            if (m->type != J_OBJ) { ERR(m, op, "a row is an object"); continue; }
            a = need(c, m, "status", J_STR, op); b = need(c, m, "stage", J_STR, op); r = need(c, m, "results", J_STR, op);
            si = a ? enum_of(a->str, ST, 2) : -1; gi2 = b ? enum_of(b->str, SG, 3) : -1; ri = r ? enum_of(r->str, RS, 3) : -1;
            if (a && si < 0) ERR(a, op, "status must be withdrawn or excluded");
            if (b && gi2 < 0) ERR(b, op, "stage must be group, league or knockout");
            if (r && ri < 0) ERR(r, op, "results must be annulled, awarded or kept");
            if (si >= 0 && gi2 >= 0) { if (seen[si][gi2]++) ERR(m, op, "two rows for (%s, %s)", a->str, b->str); }
            as = opt(c, m, "awarded_score", J_ARR, op);
            if (ri == 1 && !as) ERR(m, op, "results \"awarded\" needs awarded_score [home, away]");
            if (ri >= 0 && ri != 1 && as) ERR(as, op, "awarded_score goes with results \"awarded\" only");
            if (as) { long h, w; if (as->n != 2 || !int_in(c, json_at(as, 0), "awarded_score", op, 0, 99, &h) || !int_in(c, json_at(as, 1), "awarded_score", op, 0, 99, &w)) ERR(as, op, "awarded_score is [home, away], two goals 0..99"); }
            if ((pm = opt(c, m, "played_min", J_NUM, op)) && (pm->num <= 0 || pm->num > 1)) ERR(pm, op, "played_min is a share of matches played, above 0 up to 1");
            ref_check(c, json_get(m, "ref"), op, "out_rules row");
            unknown_keys(c, m, op);
        }
    }
    if ((v = json_get(cp, "discipline"))) {
        if (v->type == J_STR) { if (strcmp(v->str, "off")) ERR(v, path, "discipline: \"off\" or an object"); }
        else if (v->type != J_OBJ) ERR(v, path, "discipline: \"off\" or an object");
        else {
            char dp[300];
            JNode *ys, *yr, *rm, *ci2;
            pathf(dp, sizeof dp, "%s.discipline", path);
            long x;
            ys = need(c, v, "yellow_suspension", J_NUM, dp); int_in(c, ys, "yellow_suspension", dp, 1, 20, &x);
            rm = need(c, v, "red_min_matches", J_NUM, dp); int_in(c, rm, "red_min_matches", dp, 1, 20, &x);
            yr = json_get(v, "yellow_reset_after");
            if (!yr) ERR(v, dp, "missing 'yellow_reset_after'");
            else if (yr->type != J_STR && yr->type != J_ARR) ERR(yr, dp, "yellow_reset_after is a list of stage ids (a single id or \"never\" still parses)");
            else {
                JNode *e = yr->type == J_STR ? yr : yr->child;
                int cnt = 0;
                for (; e; e = e->next, cnt++) {
                    int ok = 0, q;
                    if (e->type != J_STR) { ERR(e, dp, "yellow_reset_after: stage ids are strings"); continue; }
                    if (!strcmp(e->str, "never")) { if (yr->type == J_ARR && yr->n > 1) ERR(e, dp, "yellow_reset_after: \"never\" stands alone"); continue; }
                    for (q = 0; q < nst; q++) ok |= !strcmp(st[q].id, e->str);
                    if (!ok) ERR(e, dp, "yellow_reset_after: no stage \"%s\" in this competition (or \"never\")", e->str);
                    if (yr->type == J_STR) break;
                }
                if (yr->type == J_ARR && !cnt) ERR(yr, dp, "yellow_reset_after: at least one stage id");
            }
            if ((ci2 = opt(c, v, "carry_in_from", J_ARR, dp))) {
                for (m = ci2->child; m; m = m->next) {
                    int k2 = m->type == J_STR ? find_comp(c, m->str) : -1;
                    if (k2 < 0) ERR(m, dp, "carry_in_from: no competition \"%s\" in this world", m->type == J_STR ? m->str : "?");
                    else if (k2 == ci) ERR(m, dp, "carry_in_from: a competition cannot carry into itself");
                }
            }
            ref_check(c, json_get(v, "ref"), dp, "discipline");
            unknown_keys(c, v, dp);
        }
    }
}

/* the edition template of a nations competition / of the spec (Difficolta nt-editions-roll-50.md; MC 27/11: validated here, passed through to the sidecar / the roll, NOT read by the exe, 0 B):
   {period 1..8 (years between editions), edition >= 0, hosts [FIFA codes], centenary [FIFA codes]}; every code in the NT registry */
static void template_check(C *c, JNode *t, const char *path)
{
    static const char *const LISTS[2] = { "hosts", "centenary" };
    long x;
    int k;
    if (t->type != J_OBJ) { ERR(t, path, "template is an object {period, edition[, hosts, centenary]}"); return; }
    if (!c->ntreg) ERR(t, path, "template needs the NT registry (swcc --nt-registry FILE)");
    int_in(c, need(c, t, "period", J_NUM, path), "period", path, 1, 8, &x);
    int_in(c, need(c, t, "edition", J_NUM, path), "edition", path, 0, 1000, &x);
    for (k = 0; k < 2; k++) {
        JNode *l = opt(c, t, LISTS[k], J_ARR, path), *m;
        for (m = l ? l->child : NULL; m; m = m->next)
            if (m->type != J_STR || (c->ntreg && nt_slot(c, m->str) < 0)) ERR(m, path, "template.%s: \"%s\" is not in the NT registry", LISTS[k], m->type == J_STR ? m->str : "?");
    }
    unknown_keys(c, t, path);
}

static void do_comp(C *c, int ci, StageInfo *all_st, int *nall)
{
    JNode *cp = c->comps[ci], *id, *names, *kind, *country, *parts, *points, *stages, *outcomes, *modes, *level, *v;
    char path[256], p2[300];
    SwcComp rec;
    int k, teams = 0, first_stage = *nall;
    long x;
    c->cur_ci = ci;
    memset(&rec, 0, sizeof rec);
    rec.entr = (uint16_t)(c->entr.n / 2);
    pathf(path, sizeof path, "competitions[%d]", ci);
    if (cp->type != J_OBJ) { ERR(cp, path, "a competition is an object"); return; }
    id = need(c, cp, "id", J_STR, path);
    if (id) {
        pathf(path, sizeof path, "%s", id->str);
        if (!id_ok(id->str, NULL)) ERR(id, path, "competition id \"%s\": lower-case words joined by '.', '-' or '_'", id->str);
        if (find_comp(c, id->str) != ci) ERR(id, path, "competition id \"%s\" used twice", id->str);
        rec.id = str_add(c, id->str);
    }
    kind = need(c, cp, "kind", J_STR, path);
    if ((k = enum_member(c, kind, "kind", path, KINDS, NE(KINDS))) > 0) rec.kind = (uint8_t)k;
    country = need(c, cp, "country", J_STR, path);
    if (comp_nations(c, ci, 0)) {                                   /* a nations competition: country = the confederation code */
        rec.flags |= SWC_CF_NATIONS;
        rec.entr = (uint16_t)(c->natn.n / 2);
        c->nt_used = 1;
        if (!c->ntreg) ERR(cp, path, "a nations competition needs the NT registry (swcc --nt-registry FILE)");
        if (country) {
            if (enum_of(country->str, CONFS, 7) < 0) ERR(country, path, "country \"%s\": a nations competition names its confederation (UEFA, CAF, CONMEBOL, CONCACAF, AFC, OFC) or FIFA (a world-level competition)", country->str);
            rec.country = str_add(c, country->str);
        }
    } else if (country) {
        if (!c->countries || !json_get(c->countries, country->str)) ERR(country, path, "country \"%s\" is not in 'countries'", country->str);
        rec.country = str_add(c, country->str);
    }
    if ((level = opt(c, cp, "level", J_NUM, path)) && int_in(c, level, "level", path, 1, 32, &x)) rec.level = (uint8_t)x;
    if ((v = opt(c, cp, "refill", J_STR, path))) {
        if (strcmp(v->str, "pool")) ERR(v, path, "refill must be \"pool\" (clubs that leave the world are replaced from an off-world pool)");
        rec.flags |= 1;
    }
    if (rec.kind == SWC_K_LEAGUE && !level) ERR(cp, path, "a league needs its pyramid 'level'");
    names = need(c, cp, "names", J_OBJ, path);
    rec.name = names_rec(c, names, (country && !(rec.flags & SWC_CF_NATIONS)) ? country->str : NULL, path, rec.id);

    if ((parts = need(c, cp, "participants", J_OBJ, path))) {
        JNode *cnt = need(c, parts, "count", J_NUM, path), *list = opt(c, parts, "clubs", J_ARR, path),
              *from = opt(c, parts, "from", J_STR, path), *nlist = opt(c, parts, "nations", J_ARR, path), *rw,
              *seats = opt(c, parts, "seats", J_NUM, path);
        pathf(p2, sizeof p2, "%s.participants", path);
        if (int_in(c, cnt, "count", p2, 2, c->max_teams, &x)) teams = (int)x;
        c->cur_seats = 0;
        memset(c->seat_used, 0, sizeof c->seat_used);
        if (seats) {                                     /* CI-C (engine_min 6): a club cup of ENTRY SEATS 1..N; the exe maps seat -> club */
            long ns = 0;
            if (list || from || nlist) ERR(seats, p2, "'seats' is the whole participants list: no 'clubs', 'nations' or 'from' with it");
            else if (int_in(c, seats, "seats", p2, 2, 64, &ns) && teams && ns != teams) ERR(seats, p2, "%ld seats, 'count' says %d", ns, teams);
            else { c->cur_seats = (int)ns; rec.flags |= SWC_CF_SEATS; c->v6_used = c->ko_used = 1; }
        }
        else if (nlist && list) ERR(parts, p2, "'nations' and 'clubs' are exclusive in one competition");
        else if (!list == !from && !nlist) ERR(parts, p2, "give either 'clubs' (a fixed list), 'nations', 'seats' or 'from': \"link\" / \"confed\"");
        if (nlist) {
            JNode *m;
            int i = 0;
            int qs = qf_slots(cp);                       /* MC 388: a fixed-groups stage's QF slots count, they are not listed */
            if (teams && !from && nlist->n + qs != teams) {
                if (qs) ERR(nlist, p2, "%d nations listed + %d QF slots, 'count' says %d", nlist->n, qs, teams);
                else ERR(nlist, p2, "%d nations listed, 'count' says %d", nlist->n, teams);
            }
            if (teams && from && nlist->n >= teams) ERR(nlist, p2, "%d nations listed with a link, 'count' says %d: the link must bring the rest", nlist->n, teams);
            for (m = nlist->child; m; m = m->next, i++) {
                int sl;
                JNode *o;
                if (m->type != J_STR) { ERR(m, p2, "nations[%d] must be a FIFA code", i); continue; }
                sl = c->ntreg ? nt_slot(c, m->str) : -1;
                if (c->ntreg && sl < 0) { ERR(m, p2, "nation \"%s\" is not in the NT registry", m->str); continue; }
                for (o = nlist->child; o != m; o = o->next)
                    if (o->type == J_STR && !strcmp(o->str, m->str)) { ERR(m, p2, "nation \"%s\" listed twice", m->str); break; }
                if (sl >= 0) { uint16_t u = (uint16_t)sl; bput(&c->natn, &u, 2); rec.nentr++; }
            }
        }
        c->cur_band_kind = 0;
        c->cur_from_confed = 0; c->nexcl = 0; c->cur_conf = country ? enum_of(country->str, CONFS, 6) : -1;      /* (FIFA: none: no confederation window) */
        if (from && !strcmp(from->str, "confed")) {                          /* GAP-1: the confederation's nations in the registry, `exclude` removed, narrowed by the stages' rank windows */
            JNode *cf = opt(c, parts, "confed", J_STR, p2), *ex = opt(c, parts, "exclude", J_ARR, p2), *m;
            if (!(rec.flags & SWC_CF_NATIONS)) ERR(from, p2, "'from': \"confed\" belongs to a nations competition");
            if (!cf || !country || strcmp(cf->str, country->str)) ERR(parts, p2, "from \"confed\": 'confed' must be the competition's own confederation (country)");
            else c->cur_from_confed = 1;
            for (m = ex ? ex->child : NULL; m; m = m->next) {
                int sl = m->type == J_STR && c->ntreg ? nt_slot(c, m->str) : -1;
                if (sl < 0) { ERR(m, p2, "exclude: \"%s\" is not in the NT registry", m->type == J_STR ? m->str : "?"); continue; }
                if (c->nexcl < 24) c->excl[c->nexcl++] = (uint16_t)sl;
            }
            if (nlist) ERR(nlist, p2, "'nations' and from \"confed\" are exclusive");
            c->v4_used = 1;
        } else if (from && !strcmp(from->str, "rank_band")) {               /* GAP-10 (MC 26/11): places of a stored ranking of THIS competition's previous edition */
            JNode *sk = opt(c, parts, "stored", J_STR, p2), *pl = opt(c, parts, "places", J_STR, p2);
            int a2, b2, kd = 0, bc = 0xFFFF, ba = 0;
            c->cur_band_kind = 0;
            if (sk && !band_source(c, sk, ci, p2, &kd, &bc, &ba)) kd = -1;   /* (reported there) */
            if (!json_get(parts, "ref")) ref_check(c, NULL, p2, "rank_band");   /* required here (the band's rule); its shape is checked with the participants' ref below */
            if (!(rec.flags & SWC_CF_NATIONS)) ERR(from, p2, "'from': \"rank_band\" belongs to a nations competition");
            else if (kd < 0) ;
            else if (!sk) ERR(parts, p2, "from \"rank_band\" needs 'stored': \"prev.<kind>\" or \"rank:<comp>@<add>.<kind>\" (kinds: final_overall); relative editions only, never an absolute id");
            else if (!pl || !positions(pl->str, &a2, &b2) || a2 < 1 || b2 < a2 || b2 > SWC_STORED_FINAL_OVERALL_N)
                ERR(pl ? pl : parts, p2, "rank_band 'places' \"A-B\" inside 1-%d (the stored ranking's places)", SWC_STORED_FINAL_OVERALL_N);
            else if (teams && b2 - a2 + 1 != teams) ERR(pl, p2, "rank_band places %d-%d = %d nations, 'count' says %d", a2, b2, b2 - a2 + 1, teams);
            else if (nlist) ERR(nlist, p2, "'nations' and from \"rank_band\" are exclusive");
            else { c->cur_band_kind = kd; c->cur_band_lo = a2; c->cur_band_hi = b2; c->cur_band_comp = bc; c->cur_band_add = ba; c->v5_used = 1; }
        } else if (from && strcmp(from->str, "link")) ERR(from, p2, "'from' must be \"link\", \"confed\" or \"rank_band\" (entrants come from other competitions' outcomes / the confederation's ranking / a stored ranking)");
        c->cur_rw_lo = c->cur_rw_hi = 0; c->cur_link = -1;
        if (from && (rw = opt(c, parts, "rank_window", J_STR, p2))) {          /* "A-B": with a stage that has no entrants, the stage's WIN row (GAP-1b: next to the link's winners) */
            int a2, b2;
            if (!positions(rw->str, &a2, &b2) || a2 < 1 || b2 < a2 || b2 > 255) ERR(rw, p2, "rank_window \"%s\": write 'A-B' (places of the ranking at the draw week)", rw->str);
            else if (!strcmp(from->str, "link")) {
                JNode *src0 = json_get(parts, "source");
                c->cur_rw_lo = a2; c->cur_rw_hi = b2;
                if (src0 && src0->type == J_ARR && src0->child && src0->child->type == J_STR) c->cur_link = find_comp(c, src0->child->str);
            }
        }
        {
            JNode *src = opt(c, parts, "source", J_ARR, p2), *q;
            if (src && !from) ERR(src, p2, "'source' goes with \"from\": \"link\"");
            for (q = src ? src->child : NULL; q; q = q->next) {
                int k2 = q->type == J_STR ? find_comp(c, q->str) : -1;
                if (k2 < 0) ERR(q, p2, "source: no competition \"%s\"", q->type == J_STR ? q->str : "?");
                else { uint16_t pr2[2] = { (uint16_t)ci, (uint16_t)k2 }; bput(&c->srce, pr2, 4); }
            }
        }
        if (list) {
            JNode *m;
            int i = 0;
            if (rec.flags & SWC_CF_NATIONS) ERR(list, p2, "a nations competition lists 'nations', not 'clubs'");
            if (teams && list->n != teams) ERR(list, p2, "%d clubs listed, 'count' says %d", list->n, teams);
            for (m = list->child; m; m = m->next, i++) {
                int ix, j;
                JNode *o;
                if (m->type != J_STR) { ERR(m, p2, "clubs[%d] must be a club id", i); continue; }
                ix = find_club(c, m->str);
                if (ix < 0) { ERR(m, p2, "club \"%s\" is not in 'clubs'", m->str); continue; }
                for (j = 0, o = list->child; o != m; o = o->next, j++)
                    if (o->type == J_STR && !strcmp(o->str, m->str)) { ERR(m, p2, "club \"%s\" listed twice (clubs[%d])", m->str, j); break; }
                { uint16_t u = (uint16_t)ix; bput(&c->entr, &u, 2); rec.nentr++; }
            }
        }
        if (json_get(parts, "ref")) ref_check(c, json_get(parts, "ref"), p2, "participants");     /* (validation only: the citation of the membership rule; 0 B in the pack, MC 27/11) */
        unknown_keys(c, parts, p2);
    }
    if ((points = opt(c, cp, "points", J_OBJ, path))) {
        long w = 3, d = 1, l = 0;
        pathf(p2, sizeof p2, "%s.points", path);
        int_in(c, need(c, points, "win", J_NUM, p2), "win", p2, 0, 10, &w);
        int_in(c, need(c, points, "draw", J_NUM, p2), "draw", p2, 0, 10, &d);
        int_in(c, need(c, points, "loss", J_NUM, p2), "loss", p2, 0, 10, &l);
        rec.win = (uint8_t)w; rec.draw = (uint8_t)d; rec.loss = (uint8_t)l;
        unknown_keys(c, points, p2);
    } else { rec.win = 3; rec.draw = 1; }

    rec.first_stage = (uint16_t)(c->stag.n / sizeof(SwcStage));
    if ((stages = need(c, cp, "stages", J_ARR, path))) {
        JNode *st;
        int si = 0;
        if (!stages->n) ERR(stages, path, "a competition has at least one stage");
        for (st = stages->child; st; st = st->next, si++) {
            SwcStage s;
            JNode *sid, *type, *legs, *tb, *rounds, *groups, *entrants;
            int t, ntb = 0;
            char sp[320];
            memset(&s, 0, sizeof s);
            s.comp = (uint16_t)ci;
            s.groups = 1;
            s.teams = (uint16_t)teams;
            pathf(sp, sizeof sp, "%s.stages[%d]", path, si);
            if (st->type != J_OBJ) { ERR(st, sp, "a stage is an object"); continue; }
            sid = need(c, st, "id", J_STR, sp);
            if (sid) {
                char full[300];
                pathf(sp, sizeof sp, "%s.stages.%s", path, sid->str);
                if (!id_ok(sid->str, NULL) || strchr(sid->str, '.')) ERR(sid, sp, "stage id \"%s\": lower-case words joined by '-' or '_'", sid->str);
                if (stage_index(all_st + first_stage, *nall - first_stage, sid->str) >= 0) ERR(sid, sp, "stage id \"%s\" used twice", sid->str);
                pathf(full, sizeof full, "%s:%s", id ? id->str : "?", sid->str);
                s.id = str_add(c, full);
                s.purpose = swc_fnv1a(full, (uint32_t)strlen(full));
            }
            type = need(c, st, "type", J_STR, sp);
            t = enum_member(c, type, "type", sp, STYPES, NE(STYPES));
            if (t > 0) s.type = (uint8_t)t;
            all_st[*nall].groups = 1;
            if ((v = json_get(st, "schedule"))) {          /* a stage whose regulation / dates are unpublished: structure only (MC 19/11) */
                static const char *const NOPE[] = { "entrants", "teams", "legs", "rounds", "groups", "calendar", "window", "windows", "matchdays",
                    "fifa_windows", "pots", "pairs", "group_nations", "qf_real", "fixtures", "matches_per_team", "home_per_team", "tiebreakers", "date", "dates", NULL };
                int k2;
                if (v->type != J_STR || strcmp(v->str, "pending")) ERR(v, sp, "schedule must be \"pending\"");
                else {
                    for (k2 = 0; NOPE[k2]; k2++)
                        if (json_get(st, NOPE[k2])) ERR(json_get(st, NOPE[k2]), sp, "a schedule \"pending\" stage carries no '%s' (an unpublished stage has no counts, dates or selectors: nothing is invented)", NOPE[k2]);
                    if (!c->pending_stage) c->pending_stage = sid ? sid->str : "?";
                }
                json_get(st, "long_table"); json_get(st, "per_group"); json_get(st, "h2h"); json_get(st, "tiebreakers_ref");
                s.teams = 0; s.flags |= 4;
                unknown_keys(c, st, sp);
                bput(&c->stag, &s, sizeof s);
                all_st[*nall].id = sid ? sid->str : "";
                all_st[*nall].teams = 0;
                all_st[*nall].type = t;
                (*nall)++;
                rec.nstages++;
                continue;
            }
            entrants = json_get(st, "entrants");
            if (entrants && entrants->type == J_ARR) {
                if (!(rec.flags & (SWC_CF_NATIONS | SWC_CF_SEATS)) && !comp_nations(c, ci, 0)) ERR(entrants, sp, "entrants selectors belong to a nations competition or a seats cup");
                if (*nall == first_stage && !c->cur_seats) nt_entrants(c, entrants, sp, s.teams, (int)(c->stag.n / sizeof(SwcStage)));
                else if (*nall == first_stage) s.teams = (uint16_t)nt_entrants(c, entrants, sp, 0, (int)(c->stag.n / sizeof(SwcStage)));   /* CI-C: a seats cup's stage = its selectors */
                else s.teams = (uint16_t)nt_entrants(c, entrants, sp, 0, (int)(c->stag.n / sizeof(SwcStage)));   /* a later stage: its selectors say who plays */
                entrants = NULL;
            } else if (!entrants && c->cur_band_kind && *nall == first_stage && (rec.flags & SWC_CF_NATIONS) && s.teams) {
                put_koen(c, (int)(c->stag.n / sizeof(SwcStage)), SWC_KOEN_BAND, c->cur_band_add & 0xFF, c->cur_band_kind, c->cur_band_comp,
                         c->cur_band_lo, c->cur_band_hi, c->cur_band_hi - c->cur_band_lo + 1, 0);   /* GAP-10: the band of a stored ranking (its source + add) */
            } else if (!entrants && c->cur_from_confed && *nall == first_stage && (rec.flags & SWC_CF_NATIONS) && s.teams) {
                put_window(c, (int)(c->stag.n / sizeof(SwcStage)), c->cur_conf, 1, s.teams, 0, c->excl, c->nexcl);   /* the whole confederation (count nations) */
            } else if (!entrants && c->cur_rw_lo && c->cur_link >= 0 && c->cur_conf >= 0 && *nall == first_stage && (rec.flags & SWC_CF_NATIONS) && s.teams) {
                /* GAP-1b: a link + a ranking window: the winners of the source competition's last stage (RESULT, its tie count) + the window of
                   this confederation's ranking at the draw week (WIN): CONCACAF R2 = 11 R1 winners + 13 ranked 1-13; AFC R2 = 10 + 26 */
                JNode *sts = json_get(c->comps[c->cur_link], "stages"), *lastst = sts && sts->type == J_ARR ? sts->child : NULL, *lid;
                int rix = ranking_index(c, "ntrank"), win = c->cur_rw_hi - c->cur_rw_lo + 1, src_stage, here = (int)(c->stag.n / sizeof(SwcStage));
                while (lastst && lastst->next) lastst = lastst->next;
                lid = lastst ? json_get(lastst, "id") : NULL;
                src_stage = lid && lid->type == J_STR ? stage_gindex(c, c->cur_link, lid->str) : -1;
                if (rix < 0) rix = 0xFFFF;                          /* (a world with no 'ntrank' ranking: no order named; engine_min 4) */
                if (src_stage < 0 || src_stage >= *nall) ERR(st, sp, "rank_window with a link: the source competition's last stage is not compiled yet (sources first)");
                else if (((const StageInfo *)c->stinfo)[src_stage].type != SWC_ST_KNOCKOUT && ((const StageInfo *)c->stinfo)[src_stage].type != SWC_ST_PLAYOFF)
                    ERR(st, sp, "rank_window with a link: the source stage must be a knockout (its winners enter this stage)");
                else if (win + ((const StageInfo *)c->stinfo)[src_stage].last_ties != (int)s.teams)
                    ERR(st, sp, "rank_window %d-%d (%d teams) + %d winners of the source's last round = %d, the stage has %d teams", c->cur_rw_lo, c->cur_rw_hi, win,
                        ((const StageInfo *)c->stinfo)[src_stage].last_ties, win + ((const StageInfo *)c->stinfo)[src_stage].last_ties, (int)s.teams);
                else {
                    put_window(c, here, c->cur_conf, c->cur_rw_lo, c->cur_rw_hi, 0, c->excl, c->nexcl);
                    put_koen(c, here, SWC_KOEN_RESULT, c->cur_link + 1, src_stage, rix, 1, 0, ((const StageInfo *)c->stinfo)[src_stage].last_ties, 1);
                }
            } else entrants = opt(c, st, "entrants", J_STR, sp);
            if (entrants) {           /* "table#3-6" inside this competition */
                char *hash = strchr(entrants->str, '#');
                int a, b, ix;
                if (!hash || !positions(hash + 1, &a, &b)) ERR(entrants, sp, "entrants \"%s\": write 'stage#N', 'stage#N-M' or 'stage#LN-LM' (from the bottom)", entrants->str);
                else {
                    *hash = 0;
                    ix = stage_index(all_st + first_stage, *nall - first_stage, entrants->str);
                    if (ix < 0) ERR(entrants, sp, "entrants: no earlier stage \"%s\" in this competition", entrants->str);
                    else {
                        StageInfo *src = &all_st[first_stage + ix];
                        int lo = src->gmin ? src->gmin : src->teams, hi = src->gmax ? src->gmax : src->teams;
                        int n1 = pos_res(b, lo) - pos_res(a, lo) + 1, n2 = pos_res(b, hi) - pos_res(a, hi) + 1;
                        JNode *pg = opt(c, st, "per_group", J_BOOL, sp);
                        if (lo && (pos_res(a, lo) < 1 || pos_res(b, lo) > lo || n1 < 1))
                            ERR(entrants, sp, "entrants: positions outside stage \"%s\" (%d clubs per table)", entrants->str, lo);
                        else if (n1 != n2)
                            ERR(entrants, sp, "entrants: the range has %d clubs in a group of %d and %d in a group of %d: count both ends from the same side", n1, lo, n2, hi);
                        if (src->groups > 1 && (pg ? pg->b : t == SWC_ST_PLAYOFF)) {   /* one play-off per group */
                            all_st[*nall].per_group = 1;
                            all_st[*nall].groups = src->groups;
                            s.groups = (uint16_t)src->groups;
                            s.flags |= 1;
                            s.teams = (uint16_t)n1;
                        } else s.teams = (uint16_t)(n1 * src->groups);
                    }
                    *hash = '#';
                }
            }
            legs = opt(c, st, "legs", J_NUM, sp);
            if (legs && int_in(c, legs, "legs", sp, 1, 4, &x)) s.legs = (uint8_t)x;
            groups = opt(c, st, "groups", J_NUM, sp);
            if (groups && int_in(c, groups, "groups", sp, 1, 64, &x)) s.groups = (uint16_t)x;
            if (t == SWC_ST_GROUPS || t == SWC_ST_ROUND_ROBIN) {
                JNode *sz = opt(c, st, "sizes", J_ARR, sp), *q;
                int g = s.groups ? s.groups : 1;
                all_st[*nall].groups = g;
                if (sz) {
                    int sum = 0, mn = 999, mx = 0;
                    if (sz->n != g) ERR(sz, sp, "sizes: %d listed, 'groups' says %d", sz->n, g);
                    for (q = sz->child; q; q = q->next) {
                        long k = 0;
                        if (!int_in(c, q, "sizes[]", sp, 2, 255, &k)) continue;
                        sum += (int)k; mn = k < mn ? (int)k : mn; mx = k > mx ? (int)k : mx;
                        { uint16_t gr[2] = { (uint16_t)(c->stag.n / sizeof(SwcStage)), (uint16_t)k }; bput(&c->grps, gr, 4); }
                    }
                    if (s.teams && sum != s.teams) ERR(sz, sp, "sizes add up to %d, the stage has %d clubs", sum, s.teams);
                    all_st[*nall].gmin = mn; all_st[*nall].gmax = mx;
                } else {
                    if (g > 1 && s.teams % g) ERR(st, sp, "%d clubs do not split into %d equal groups: give 'sizes'", s.teams, g);
                    all_st[*nall].gmin = all_st[*nall].gmax = s.teams / g;
                }
            }
            if (t == SWC_ST_ROUND_ROBIN || t == SWC_ST_GROUPS) {
                int per;
                if (!legs) ERR(st, sp, "a %s stage needs 'legs' (meetings per pair)", STYPES[t]);
                tb = need(c, st, "tiebreakers", J_ARR, sp);
                s.tieb = tieb_list(c, tb, sp, &ntb);
                if (tb && !ntb) ERR(tb, sp, "tiebreakers: at least one criterion");
                per = all_st[*nall].gmax;
                if (per > c->long_table_rows)
                    ERR(st, sp, "%d clubs in one table: the host shows at most %d", per, c->long_table_rows);
                else if (per > c->table_rows && !(json_get(st, "long_table") && json_get(st, "long_table")->b))
                    ERR(st, sp, "%d clubs in one table: over %d needs \"long_table\": true (scrolling table)", per, c->table_rows);
                if (s.teams && s.teams < 2) ERR(st, sp, "a table needs at least 2 clubs");
            } else if (t == SWC_ST_LEAGUE_PHASE && (rec.flags & SWC_CF_NATIONS)) {          /* the table of a Swiss-style phase */
                tb = need(c, st, "tiebreakers", J_ARR, sp);
                s.tieb = tieb_list(c, tb, sp, &ntb);
                if (tb && !ntb) ERR(tb, sp, "tiebreakers: at least one criterion");
            } else if (t == SWC_ST_KNOCKOUT || t == SWC_ST_PLAYOFF) {
                JNode *r;
                int ri = 0, left = s.teams, prev_pr = -1;
                long prev_ties = 0;
                s.first_round = (uint16_t)(c->roun.n / sizeof(SwcRound));
                rounds = need(c, st, "rounds", J_ARR, sp);
                for (r = rounds ? rounds->child : NULL; r; r = r->next, ri++) {
                    SwcRound rr;
                    JNode *dec;
                    char rp[360];
                    int nd = 0, h, pr;
                    long ties = 0, rl = 1, byes = 0;
                    memset(&rr, 0, sizeof rr);
                    pathf(rp, sizeof rp, "%s.rounds[%d]", sp, ri);
                    if (r->type != J_OBJ) { ERR(r, rp, "a round is an object"); continue; }
                    int_in(c, need(c, r, "ties", J_NUM, rp), "ties", rp, 1, 1024, &ties);
                    int_in(c, need(c, r, "legs", J_NUM, rp), "legs", rp, 1, 2, &rl);
                    int_in(c, opt(c, r, "byes", J_NUM, rp), "byes", rp, 0, 1024, &byes);
                    h = enum_member(c, need(c, r, "home", J_STR, rp), "home", rp, HOMES, NE(HOMES));
                    pr = enum_member(c, need(c, r, "pairing", J_STR, rp), "pairing", rp, PAIRS, NE(PAIRS));
                    if (h >= 6 && !c->cur_seats) { ERR(r, rp, "home \"%s\" belongs to a seats cup (participants.seats)", HOMES[h]); h = 0; }
                    if (h >= 6 && json_get(r, "third_place")) ERR(json_get(r, "third_place"), rp, "no third_place on a \"%s\" round (its sources carry the ORIENT bit)", HOMES[h]);
                    if (h == 7 && rl != 2) ERR(r, rp, "home \"lowest_entry_second_leg\" is a two-legged round");
                    if (h == 6 && rl != 1) ERR(r, rp, "home \"lowest_entry\" is a single-match round (two legs: lowest_entry_second_leg)");
                    if (h == 8) {                           /* CI-C: the final's nominal home drawn = NEUTRAL + PATHS (the engine's per-tie coin; 0 B) */
                        if (ri == 0 || ties != 1 || rl != 1 || pr != 2 || prev_ties != 2) ERR(r, rp, "home \"neutral_drawn\": a later round of one single match with \"pairing\": \"bracket\"");
                        else { h = 3; pr = 5; c->paths_late = 1; }
                    }
                    dec = json_get(r, "decider");
                    if (!dec) ERR(r, rp, "missing 'decider': every round says how a level tie ends (e.g. [\"aggregate\", \"extra_time\", \"penalties\"])");
                    else if (dec->type != J_ARR) ERR(dec, rp, "'decider' must be an array");
                    rr.deci = code_list(c, &c->deci, dec, "decider", rp, DECIS, NE(DECIS), &nd);
                    if (dec && dec->type == J_ARR && !nd) ERR(dec, rp, "decider: at least one entry");
                    JNode *rbj = json_get(r, "ranked_byes");
                    if (rbj) {                              /* GAP-7 (engine_min 6): the round's `byes` = the best-ranked entrants (KODR RBYE) */
                        char rbp[400];
                        int sg = (int)(c->stag.n / sizeof(SwcStage));
                        long by = -1;
                        pathf(rbp, sizeof rbp, "%s.ranked_byes", rp);
                        if (rbj->type != J_OBJ) ERR(rbj, rbp, "ranked_byes is an object {by, ref}");
                        else if (!comp_nations(c, ci, 0) || ri != 0) ERR(rbj, rbp, "ranked_byes goes on round 0 of a nations knockout / play-off stage");
                        else if (byes < 1 || byes > 64) ERR(rbj, rbp, "ranked_byes: the round's 'byes' (1..64) says how many skip it");
                        else if (rl != 1 || (pr != 3 && pr != 5) || (pr == 5 && h != 3))
                            ERR(rbj, rbp, "ranked_byes: single matches, pairing \"fixed\" (the real draw) or \"paths\" (the pathways drawn, home neutral)");
                        else {
                            JNode *bj = need(c, rbj, "by", J_STR, rbp);
                            if (bj) by = !strcmp(bj->str, "fifa_ranking") ? 0 : !strcmp(bj->str, "order") ? 1 : -1;
                            if (bj && by < 0) ERR(bj, rbp, "by is \"fifa_ranking\" or \"order\" (the selectors' order)");
                            ref_check(c, json_get(rbj, "ref"), rbp, "ranked_byes");
                            unknown_keys(c, rbj, rbp);
                            if (by >= 0 && sg < (int)sizeof c->rbye_n) {
                                put_kodr(c, (int)(c->roun.n / sizeof(SwcRound)), SWC_KODR_RBYE, pr == 5 ? SWC_RBYE_F_PATHS : 0, 0xFF, (int)byes, (int)by);
                                c->rbye_n[sg] = (unsigned char)byes; c->v6_used = 1;
                            }
                        }
                    }
                    if (c->paths_late) c->paths_late = 0;    /* CI-C neutral_drawn: checked above (no nt_paths) */
                    else if (pr == 5 && rbj) {              /* GAP-7: the IC pathways draw (the engine's, from the RBYE row) */
                        if (json_get(r, "draw") || json_get(r, "pairs")) ERR(r, rp, "pairing \"paths\" with ranked_byes is drawn by the engine (no draw / pairs)");
                    } else if (pr == 5) {                     /* "paths" (engine_min 4): round 0 drawn, round 1 one tie per path */
                        if (!comp_nations(c, ci, 0)) ERR(r, rp, "pairing \"paths\" belongs to a nations competition");
                        else if (rl != 1) ERR(r, rp, "pairing \"paths\": single matches (legs 1)");
                        else if (ri == 0) {
                            if (h != 1) ERR(r, rp, "pairing \"paths\": round 0 home is \"better_placed\" (the pot 1 / pot 2 team hosts)");
                            nt_paths(c, r, rp, ties, (int)(c->roun.n / sizeof(SwcRound)), json_get(st, "entrants"), (int)(c->stag.n / sizeof(SwcStage)));
                        } else if (ri == 1 && prev_pr == 5) {
                            if (h != 0) ERR(r, rp, "pairing \"paths\": round 1 home is \"draw\" (drawn with the paths)");
                            if (ties * 2 != prev_ties) ERR(r, rp, "pairing \"paths\": round 1 has one tie per path (%ld), not %ld", prev_ties / 2, ties);
                            if (json_get(r, "draw") || json_get(r, "pairs")) ERR(r, rp, "pairing \"paths\": round 1 is drawn with round 0 (no draw / pairs)");
                        } else ERR(r, rp, "pairing \"paths\": round 0 (the paths) and round 1 (the path finals) only");
                    } else if (prev_pr == 5) ERR(r, rp, "after the path finals no further round");
                    else if ((comp_nations(c, ci, 0) || c->cur_seats) && (json_get(r, "draw") || json_get(r, "pairs") || json_get(r, "pairs_by_rank") || pr == 3 || pr == 4))
                        nt_round(c, r, rp, ties, pr, (int)(c->roun.n / sizeof(SwcRound)), json_get(st, "entrants"));
                    else if (json_get(r, "draw") || json_get(r, "pairs") || json_get(r, "pairs_by_rank") || pr == 4) ERR(r, rp, "draw / pairs / ranked pairing belong to a nations competition");
                    if ((comp_nations(c, ci, 0) || c->cur_seats) && pr == 2) {     /* bracket (23/11, Gold Cup 2025 Art. 12.10): round >= 1 of a nations stage only: tie i = the winners of ties 2i, 2i+1 */
                        if (ri == 0) ERR(r, rp, "pairing \"bracket\": round 0 of a nations stage has no earlier round (seeded / fixed / ranked / draw)");
                        else if (ties * 2 != prev_ties) ERR(r, rp, "pairing \"bracket\": %ld ties need %ld in the round before, not %ld", ties, ties * 2, prev_ties);
                        else if (rl != 1 && rl != 2) ERR(r, rp, "pairing \"bracket\": legs");
                    }
                    else if (comp_nations(c, ci, 0) && pr == 0 && ri == 0 && !json_get(r, "draw")) {
                        JNode *en0 = json_get(st, "entrants");      /* an open draw over league entrants (not over a stage's winners) */
                        if (en0 && en0->type == J_ARR)
                            ERR(r, rp, "an open round-0 draw over selector entrants: not in the nations stage driver (seeded / fixed / ranked)");
                    }
                    if (pr == 3 && (comp_nations(c, ci, 0) || c->cur_seats)) {
                        /* nations: the pairs (codes) were checked by nt_round */
                    } else if (pr == 3) {                   /* pairing "fixed": the draw as really made */
                        JNode *fx = need(c, r, "fixed", J_ARR, rp), *pair;
                        int fi = 0;
                        if (fx && fx->n != ties) ERR(fx, rp, "fixed: %d pairs listed, 'ties' says %ld", fx->n, ties);
                        for (pair = fx ? fx->child : NULL; pair; pair = pair->next, fi++) {
                            JNode *h1 = json_at(pair, 0), *a1 = json_at(pair, 1);
                            SwcFixed f;
                            int hx, ax;
                            if (pair->type != J_ARR || pair->n != 2 || h1->type != J_STR || a1->type != J_STR) {
                                ERR(pair, rp, "fixed[%d]: a pair is [\"home club id\", \"away club id\"]", fi);
                                continue;
                            }
                            hx = find_club(c, h1->str);
                            ax = find_club(c, a1->str);
                            if (hx < 0) ERR(h1, rp, "fixed[%d]: club \"%s\" is not in 'clubs'", fi, h1->str);
                            if (ax < 0) ERR(a1, rp, "fixed[%d]: club \"%s\" is not in 'clubs'", fi, a1->str);
                            if (hx >= 0 && hx == ax) ERR(a1, rp, "fixed[%d]: a club cannot play itself", fi);
                            if (ri == 0 && hx >= 0 && ax >= 0) {   /* first round: both must be participants, once */
                                const uint16_t *en = (const uint16_t *)c->entr.p + rec.entr;
                                int k2, inh = 0, ina = 0;
                                JNode *q;
                                for (k2 = 0; k2 < rec.nentr; k2++) { inh |= en[k2] == hx; ina |= en[k2] == ax; }
                                if (rec.nentr && (!inh || !ina)) ERR(pair, rp, "fixed[%d]: both clubs must be participants of the competition", fi);
                                for (q = fx->child; q != pair; q = q->next) {
                                    JNode *qh = json_at(q, 0), *qa = json_at(q, 1);
                                    if (q->type == J_ARR && q->n == 2 && qh->type == J_STR && qa->type == J_STR &&
                                        (!strcmp(qh->str, h1->str) || !strcmp(qa->str, h1->str) ||
                                         !strcmp(qh->str, a1->str) || !strcmp(qa->str, a1->str)))
                                        ERR(pair, rp, "fixed[%d]: a club is drawn twice in this round", fi);
                                }
                            }
                            f.round = (uint16_t)(c->roun.n / sizeof(SwcRound));
                            f.home = (uint16_t)(hx < 0 ? 0 : hx);
                            f.away = (uint16_t)(ax < 0 ? 0 : ax);
                            bput(&c->fixt, &f, sizeof f);
                        }
                    } else if (json_get(r, "fixed")) ERR(json_get(r, "fixed"), rp, "'fixed' pairs need \"pairing\": \"fixed\"");
                    if (left && ties * 2 + byes != left)
                        ERR(r, rp, "%ld ties + %ld byes take %ld clubs, %d reach this round", ties, byes, ties * 2 + byes, left);
                    left = (int)(ties + byes);
                    all_st[*nall].last_ties = (int)ties;
                    rr.ties = (uint16_t)ties;
                    rr.legs = (uint8_t)rl;
                    rr.home = (uint8_t)(h < 0 ? 0 : h);
                    rr.pairing = (uint8_t)(pr < 0 ? 0 : pr);
                    {                                       /* third_place (nations, append-only): its own decider list -> KODR THIRD */
                        JNode *tp = json_get(r, "third_place");
                        if (tp) {
                            char tpp[400];
                            int tn = 0;
                            uint16_t toff;
                            pathf(tpp, sizeof tpp, "%s.third_place", rp);
                            if (!comp_nations(c, ci, 0)) ERR(tp, tpp, "third_place belongs to a nations competition");
                            else if (tp->type != J_OBJ) ERR(tp, tpp, "third_place is an object {decider, ref}");
                            else if (ties != 1) ERR(tp, tpp, "third_place goes on a single-tie round (the final's), %ld ties here", ties);
                            else {
                                JNode *td = need(c, tp, "decider", J_ARR, tpp);
                                toff = code_list(c, &c->deci, td, "decider", tpp, DECIS, NE(DECIS), &tn);
                                if (td && !tn) ERR(td, tpp, "decider: at least one entry");
                                ref_check(c, json_get(tp, "ref"), tpp, "third_place");
                                unknown_keys(c, tp, tpp);
                                put_kodr(c, (int)(c->roun.n / sizeof(SwcRound)), SWC_KODR_THIRD, 0, toff, 0, 0);
                            }
                        }
                    }
                    if (json_get(r, "ref")) ref_check(c, json_get(r, "ref"), rp, "round");          /* (validation only, 0 B: the citation of the round's rule) */
                    unknown_keys(c, r, rp);
                    bput(&c->roun, &rr, sizeof rr);
                    s.nrounds++;
                    prev_pr = pr; prev_ties = ties;
                }
                if (rounds && !rounds->n) ERR(rounds, sp, "rounds: at least one");
                if (rounds && left != 1 && s.teams && t == SWC_ST_KNOCKOUT)    /* (a play-off may qualify several) */
                    ERR(rounds, sp, "the rounds end with %d clubs, not one winner", left);
            }
            json_get(st, "long_table");
            json_get(st, "per_group");
            nt_stage(c, st, sp, t, (rec.flags & SWC_CF_NATIONS) != 0, &s, cp);
            unknown_keys(c, st, sp);
            bput(&c->stag, &s, sizeof s);
            all_st[*nall].id = sid ? sid->str : "";
            all_st[*nall].teams = s.teams;
            all_st[*nall].type = t;
            (*nall)++;
            rec.nstages++;
            c->arena += 64u + (uint32_t)s.teams * 32u + (uint32_t)s.nrounds * 16u;
        }
    }
    rec.first_outc = (uint16_t)(c->outc.n / sizeof(SwcOutcome));
    if (c->cur_seats) {                                  /* CI-C: every seat 1..N enters the cup exactly once (twice: refused at the selector) */
        int k2;
        for (k2 = 1; k2 <= c->cur_seats; k2++) if (!c->seat_used[k2]) { ERR(cp, path, "seat %d never enters the cup (participants.seats %d)", k2, c->cur_seats); break; }
    }
    if ((outcomes = opt(c, cp, "outcomes", J_ARR, path))) {
        JNode *o;
        int oi = 0;
        for (o = outcomes->child; o; o = o->next, oi++) {
            SwcOutcome r;
            JNode *st, *pos, *tag, *zone, *to, *season, *rk;
            int a = 0, b = 0, sx, tg, z;
            char op[320];
            memset(&r, 0, sizeof r);
            r.target = 0xFFFF;
            pathf(op, sizeof op, "%s.outcomes[%d]", path, oi);
            if (o->type != J_OBJ) { ERR(o, op, "an outcome is an object"); continue; }
            st = need(c, o, "stage", J_STR, op);
            pos = need(c, o, "positions", J_STR, op);
            tag = need(c, o, "tag", J_STR, op);
            zone = opt(c, o, "zone", J_STR, op);
            to = opt(c, o, "to", J_STR, op);
            season = opt(c, o, "season", J_STR, op);
            rk = opt(c, o, "rank", J_OBJ, op);
            sx = st ? stage_index(all_st + first_stage, *nall - first_stage, st->str) : -1;
            if (st && sx < 0) ERR(st, op, "stage \"%s\" is not a stage of this competition", st->str);
            if (pos && !positions(pos->str, &a, &b)) ERR(pos, op, "positions \"%s\": write 'N', 'N-M' (1-based) or 'LN' (from the bottom)", pos->str);
            else if (pos && sx >= 0) {
                StageInfo *si = &all_st[first_stage + sx];
                int ko = si->type == SWC_ST_KNOCKOUT || si->type == SWC_ST_PLAYOFF;
                int lo = ko ? 2 : (si->gmin ? si->gmin : si->teams), hi = ko ? 2 : (si->gmax ? si->gmax : si->teams);
                if (ko && (a > 2 || b > 2)) ERR(pos, op, "positions \"%s\": a knockout stage ranks 1 (winners) and 2 (losers of the last round)", pos->str);
                else if (lo && (pos_res(a, lo) < 1 || pos_res(b, hi) > hi || pos_res(b, lo) < pos_res(a, lo)))
                    ERR(pos, op, "position %d, stage \"%s\" ranks %d clubs", pos_res(b, hi), st->str, hi);
            }
            tg = enum_member(c, tag, "tag", op, TAGS, NE(TAGS));
            z = zone ? enum_member(c, zone, "zone", op, ZONES, NE(ZONES)) : 0;
            if (to && !strcmp(to->str, "out")) r.target = 0xFFFE;         /* leaves the world */
            else if (to) {
                int t2 = find_comp(c, to->str);
                if (t2 < 0) ERR(to, op, "'to': no competition \"%s\" in this world", to->str);
                else if (t2 == ci && !season) ERR(to, op, "'to' its own competition needs \"season\": \"next\"");
                r.target = (uint16_t)(t2 < 0 ? 0xFFFF : t2);
            }
            if ((tg == SWC_TAG_PROMOTED || tg == SWC_TAG_RELEGATED) && !to) ERR(o, op, "a %s outcome needs 'to'", TAGS[tg]);
            if (season) {
                if (!strcmp(season->str, "next")) r.season = 1;
                else if (strcmp(season->str, "this")) ERR(season, op, "season must be \"this\" or \"next\"");
            }
            r.stage = (uint16_t)(sx < 0 ? 0 : rec.first_stage + sx);
            r.from = (uint8_t)a; r.to = (uint8_t)b;
            r.tag = (uint8_t)(tg < 0 ? 0 : tg);
            r.zone = (uint8_t)(z < 0 ? 0 : z);
            if (rk) {                                        /* ORNK (append-only 23/11): the best-N at one group position across the groups */
                JNode *rf = need(c, rk, "from", J_NUM, op), *rt = need(c, rk, "to", J_NUM, op), *rr = need(c, rk, "ranking", J_STR, op);
                int rix = rr ? ranking_index(c, rr->str) : -1, ok = 1, ng = 0, j;
                long lo = 0, hi = 0;
                const StageInfo *si = sx >= 0 ? &all_st[first_stage + sx] : NULL;
                if (sx < 0) ok = 0;
                if (!(rec.flags & SWC_CF_NATIONS)) { ERR(rk, op, "rank: an outcome rank range belongs to a nations competition"); ok = 0; }
                if (si && si->type != SWC_ST_GROUPS) { ERR(rk, op, "rank: the outcome's stage \"%s\" is not a groups stage", st->str); ok = 0; }
                else if (si) ng = si->groups;
                if (a != b || a < 1 || a > 127) { ERR(pos, op, "rank: positions must be one position counted from the top (\"N\"), as KOEN take best/worst"); ok = 0; }
                if (rr && rix < 0) { ERR(rr, op, "rank: ranking \"%s\" is not in the world's 'rankings'", rr->str); ok = 0; }
                if (!int_in(c, rf, "rank.from", op, 1, 64, &lo) | !int_in(c, rt, "rank.to", op, 1, 64, &hi)) ok = 0;
                else if (lo > hi) { ERR(rk, op, "rank: from %ld > to %ld", lo, hi); ok = 0; }
                else if (ng && hi > ng) { ERR(rk, op, "rank: to %ld, the stage has %d groups (one team per group at a position)", hi, ng); ok = 0; }
                if (ok)                                      /* a plain row at the same stage + position tags every team there: tagged twice */
                    for (j = rec.first_outc; j < (int)(c->outc.n / sizeof(SwcOutcome)); j++) {
                        const SwcOutcome *qo = (const SwcOutcome *)c->outc.p + j;
                        if (qo->stage == rec.first_stage + sx && !outc_ranked(c, j) && plain_covers(qo, a, si->gmin, si->gmax)) {
                            ERR(rk, op, "rank: outcomes[%d] is a plain row at position %d of this stage; with a ranked row a team is tagged twice", j - rec.first_outc, a); ok = 0; break;
                        }
                    }
                if (ok)                                      /* two ranked rows of one stage + position never overlap */
                    for (j = 0; j < (int)(c->ornk.n / sizeof(SwcOutRank)); j++) {
                        const SwcOutRank *q = (const SwcOutRank *)c->ornk.p + j;
                        const SwcOutcome *qo = (const SwcOutcome *)c->outc.p + q->outc;
                        if (qo->stage == rec.first_stage + sx && qo->from == a && !(hi < q->rank_lo || lo > q->rank_hi)) {
                            ERR(rk, op, "rank %ld-%ld overlaps rank %d-%d of another outcome at position %d", lo, hi, q->rank_lo, q->rank_hi, a); ok = 0; break;
                        }
                    }
                if (ok) {
                    SwcOutRank q; q.outc = (uint16_t)(c->outc.n / sizeof(SwcOutcome)); q.rank_lo = (uint8_t)lo; q.rank_hi = (uint8_t)hi; q.ranking = (uint16_t)rix; q.pad = 0;
                    bput(&c->ornk, &q, sizeof q); c->ko_used = 1;
                }
                unknown_keys(c, rk, op);
            } else if (sx >= 0 && a) {                       /* a plain row after a ranked row at a position it covers: tagged twice */
                const StageInfo *si = &all_st[first_stage + sx];
                int j;
                for (j = 0; j < (int)(c->ornk.n / sizeof(SwcOutRank)); j++) {
                    const SwcOutRank *q = (const SwcOutRank *)c->ornk.p + j;
                    const SwcOutcome *qo = (const SwcOutcome *)c->outc.p + q->outc;
                    if (qo->stage == rec.first_stage + sx && plain_covers(&r, qo->from, si->gmin, si->gmax)) {
                        ERR(o, op, "positions %s cover position %d, ranked by outcomes[%d]: a plain row and a ranked row tag a team twice", pos ? pos->str : "?", qo->from, q->outc - rec.first_outc); break;
                    }
                }
            }
            unknown_keys(c, o, op);
            bput(&c->outc, &r, sizeof r);
            rec.noutc++;
        }
    }
    if ((modes = opt(c, cp, "modes", J_ARR, path))) {
        JNode *m;
        SwcReg rg = { (uint16_t)ci, 0 };
        for (m = modes->child; m; m = m->next) {
            int e = enum_member(c, m, "mode", path, MODES, NE(MODES));
            if (e >= 0) rg.modes |= (uint16_t)(1u << e);
        }
        bput(&c->reg, &rg, sizeof rg);
    } else WARN(cp, path, "no 'modes': the competition is offered in no game mode (every world should be playable in all modes)");
    if ((v = json_get(cp, "_note"))) (void)v;
    if ((v = json_get(cp, "template"))) template_check(c, v, path);
    if ((v = opt(c, cp, "provisional", J_BOOL, path)) && v->type == J_BOOL && v->b)
        rec.flags |= SWC_CF_PROVISIONAL;                            /* (format pages only: SWC_CF_PROVISIONAL, no reader acts on it) */
    nt_members(c, cp, ci, &rec, path, all_st + first_stage, *nall - first_stage);
    unknown_keys(c, cp, path);
    bput(&c->comp, &rec, sizeof rec);
}

/* ---- link checks across competitions ----------------------------------------------------------------------------- */
static void check_links(C *c)
{
    /* every league keeps its size: the clubs that leave it (promoted, relegated, out of the world) = the clubs that
       come in; a league with "refill": "pool" is refilled from outside, so only its out-side is counted. A play-off
       whose participants come "from": "link" with a "source" counts its moves for its source leagues. */
    const SwcOutcome *o = (const SwcOutcome *)c->outc.p;
    const SwcComp *cm = (const SwcComp *)c->comp.p;
    const SwcStage *sg = (const SwcStage *)c->stag.p;
    const StageInfo *si = (const StageInfo *)c->stinfo;
    const uint16_t *src = (const uint16_t *)c->srce.p;
    int no = (int)(c->outc.n / sizeof *o), nsrc = (int)(c->srce.n / 4), i, j, k;
    int *out = calloc((size_t)c->ncomps + 1, sizeof *out), *in = calloc((size_t)c->ncomps + 1, sizeof *in);
    for (j = 0; j < no; j++) {
        const StageInfo *x = &si[o[j].stage];
        int ko = x->type == SWC_ST_KNOCKOUT || x->type == SWC_ST_PLAYOFF, n, from = sg[o[j].stage].comp, any = 0;
        if (o[j].tag != SWC_TAG_PROMOTED && o[j].tag != SWC_TAG_RELEGATED) continue;
        if (ko) n = ((o[j].from <= 1 && o[j].to >= 1) + (o[j].from <= 2 && o[j].to >= 2)) * x->last_ties * (x->per_group ? x->groups : 1);
        else n = (pos_res(o[j].to, x->gmin) - pos_res(o[j].from, x->gmin) + 1) * x->groups;
        for (k = 0; k < nsrc; k++)
            if (src[2 * k] == from && cm[src[2 * k + 1]].kind == SWC_K_LEAGUE) { out[src[2 * k + 1]] += n; any = 1; }
        if (!any) out[from] += n;
        if (o[j].target < c->ncomps) in[o[j].target] += n;
    }
    for (i = 0; i < c->ncomps; i++) {
        if (cm[i].kind != SWC_K_LEAGUE || (!in[i] && !out[i])) continue;
        if (cm[i].flags & 1 ? in[i] > out[i] : in[i] != out[i])
            ERR(c->comps[i], swc_str(&(SwcSpec){ .strs = (const char *)c->strs.p, .nstrs = (uint32_t)c->strs.n }, cm[i].id),
                "the league loses %d clubs and gains %d: its size would change%s", out[i], in[i],
                cm[i].flags & 1 ? " (more clubs come in than leave, even with its refill)" : "");
    }
    free(out);
    free(in);
}

/* ---- writer ------------------------------------------------------------------------------------------------------ */
static void pad4(Buf *b) { while (b->n & 3) bput(b, NULL, 1); }

/* Encodes n native records of layout l at src into big-endian bytes at dst (docs/format.md). */
static void encode(uint8_t *dst, const uint8_t *src, size_t n, const char *l)
{
    uint32_t rec = swc_layout_size(l);
    size_t i;
    for (i = 0; i < n; i++) {
        const char *f;
        uint32_t off = 0;
        for (f = l; *f; f++) {
            const uint8_t *q = src + i * rec + off;
            uint8_t *d = dst + i * rec + off;
            if (*f == '1') *d = *q;
            else if (*f == '2') { uint16_t v; memcpy(&v, q, 2); SWC_BE_WRITE_U16(d, v); }
            else { uint32_t v; memcpy(&v, q, 4); SWC_BE_WRITE_U32(d, v); }
            off += (uint32_t)(*f - '0');
        }
    }
}

static uint8_t *write_bin(C *c, int world, size_t *len)
{
    struct { uint32_t tag; Buf *b; } sec[] = {
        { SWC_S_STRS, &c->strs }, { SWC_S_NAME, &c->names }, { SWC_S_CLUB, &c->club }, { SWC_S_COMP, &c->comp },
        { SWC_S_STAG, &c->stag }, { SWC_S_ENTR, &c->entr }, { SWC_S_TIEB, &c->tieb }, { SWC_S_DECI, &c->deci },
        { SWC_S_ROUN, &c->roun }, { SWC_S_OUTC, &c->outc }, { SWC_S_REG, &c->reg }, { SWC_S_META, &c->meta },
        { SWC_S_FIXT, &c->fixt }, { SWC_S_GRPS, &c->grps }, { SWC_S_SRCE, &c->srce }, { SWC_S_NATN, &c->natn },
        { SWC_S_NTCP, &c->ntcp }, { SWC_S_KOEN, &c->koen }, { SWC_S_KODR, &c->kodr }, { SWC_S_NRNK, &c->nrnk }, { SWC_S_NDED, &c->nded }, { SWC_S_ORNK, &c->ornk }, { SWC_S_NPOT, &c->npot }, { SWC_S_NGDR, &c->ngdr } };
    int ns = (int)(sizeof sec / sizeof sec[0]), i;
    while (ns > 13 && !sec[ns - 1].b->n) ns--;           /* sections added after the first release: only when used */
    Buf out = { 0 };
    uint8_t *h;
    size_t body;
    bput(&out, NULL, 32 + (size_t)ns * 12);
    body = out.n;
    for (i = 0; i < ns; i++) {
        const char *l = swc_layout(sec[i].tag);
        uint8_t *e;
        size_t at;
        pad4(&out);
        at = out.n;
        bput(&out, NULL, sec[i].b->n);
        if (sec[i].b->n) {
            if (l) encode(out.p + at, sec[i].b->p, sec[i].b->n / swc_layout_size(l), l);
            else memcpy(out.p + at, sec[i].b->p, sec[i].b->n);
        }
        e = out.p + 32 + (size_t)i * 12;
        SWC_BE_WRITE_U32(e, sec[i].tag);
        SWC_BE_WRITE_U32(e + 4, at);
        SWC_BE_WRITE_U32(e + 8, sec[i].b->n);
    }
    pad4(&out);
    h = out.p;
    SWC_BE_WRITE_U32(h, SWC_MAGIC);
    SWC_BE_WRITE_U16(h + 4, SWC_FORMAT);
    SWC_BE_WRITE_U16(h + 6, c->v10_used ? SWC_VERSION_QFREAL : c->v9_used ? SWC_VERSION_QFPH : c->v8_used ? SWC_VERSION_POF : c->v7_used ? SWC_VERSION_BSKIP : c->v6_used ? SWC_VERSION_CI : c->v5_used ? SWC_VERSION_NT5 : c->v4_used ? SWC_VERSION_NT4 : c->ko_used ? SWC_VERSION_NT3 : c->nt_used ? SWC_VERSION_NT : 1);   /* engine_min: 1 for every spec without nations (byte-identical) */
    SWC_BE_WRITE_U32(h + 8, 0);
    SWC_BE_WRITE_U16(h + 12, world);
    SWC_BE_WRITE_U16(h + 14, ns);
    SWC_BE_WRITE_U32(h + 20, c->arena);
    SWC_BE_WRITE_U32(h + 24, out.n);
    SWC_BE_WRITE_U32(h + 28, 0);
    SWC_BE_WRITE_U32(h + 16, swc_fnv1a(out.p + body, (uint32_t)(out.n - body)));
    *len = out.n;
    return out.p;
}

/* ---- entry point ------------------------------------------------------------------------------------------------- */
int swcc_compile(const char *spec, size_t len, const char *name, const char *profile, size_t plen,
                 unsigned char **bin, size_t *blen, char **diag_out)
{
    C cc, *c = &cc;
    char err[256];
    JNode *proot, *v, *m;
    StageInfo *st = NULL;
    int nst = 0, i;
    long world = 0;
    memset(c, 0, sizeof *c);
    c->file = name ? name : "spec";
    if (bin) *bin = NULL;
    if (blen) *blen = 0;
    proot = json_parse(profile, plen, err, sizeof err);
    if (!proot) {
        const char *f = c->file;
        c->file = "profile";
        ERR(NULL, "profile", "%s", err);
        c->file = f;
    } else load_profile(c, proot);
    if (g_ntreg) {
        char e2[200];
        c->ntreg = json_parse(g_ntreg, g_ntreg_len, e2, sizeof e2);
        if (!c->ntreg) { const char *f = c->file; c->file = "nt-registry"; ERR(NULL, "nt-registry", "%s", e2); c->file = f; }
        else {
            JNode *sl = json_get(c->ntreg, "slots"), *r, *r2;
            c->nslots = sl && sl->type == J_ARR ? sl->n : 0;
            if (!c->nslots) c->ntreg = NULL;
            for (r = c->nslots ? sl->child : NULL; r; r = r->next) {      /* every slot < the count, once */
                JNode *n = json_get(r, "slot");
                if (!n || n->type != J_NUM || n->num < 0 || n->num >= c->nslots) { const char *f = c->file; c->file = "nt-registry"; ERR(r, "nt-registry", "a slot must be an integer below the registry's count (%d)", c->nslots); c->file = f; break; }
                for (r2 = sl->child; r2 != r; r2 = r2->next) { JNode *n2 = json_get(r2, "slot"); if (n2 && n2->num == n->num) { const char *f = c->file; c->file = "nt-registry"; ERR(r, "nt-registry", "slot %d twice", (int)n->num); c->file = f; break; } }
            }
        }
    }
    c->root = json_parse(spec, len, err, sizeof err);
    if (!c->root) {
        int l = 1, col = 1;
        char tmp[300];
        sscanf(err, "%d:%d:", &l, &col);
        snprintf(tmp, sizeof tmp, "%s:%d:%d: error: (syntax): %s\n", c->file, l, col, strchr(strchr(err, ':') + 1, ':') + 2);
        bput(&c->diag, tmp, strlen(tmp));
        c->errors++;
    }
    if (c->root && c->errors == 0) {
        if (c->root->type != J_OBJ) ERR(c->root, "", "the spec is a JSON object");
        else {
            if ((v = need(c, c->root, "schema", J_STR, "")) && strcmp(v->str, "swc/1"))
                ERR(v, "", "schema \"%s\": this compiler reads \"swc/1\"", v->str);
            if ((v = need(c, c->root, "id", J_STR, "")) && !id_ok(v->str, NULL)) ERR(v, "", "world id \"%s\": lower-case words joined by '.', '-' or '_'", v->str);
            int_in(c, opt(c, c->root, "host_world", J_NUM, ""), "host_world", "", 0, 65535, &world);
            {
                SwcMeta me;
                JNode *ver = opt(c, c->root, "version", J_STR, "");
                me.id = str_add(c, v && v->type == J_STR ? v->str : "");
                me.version = str_add(c, ver ? ver->str : "0");
                bput(&c->meta, &me, sizeof me);
            }
            if ((v = opt(c, c->root, "languages", J_ARR, ""))) {
                for (i = 0; i < c->nlangs; i++) {
                    int found = 0;
                    for (m = v->child; m; m = m->next) if (m->type == J_STR && !strcmp(m->str, c->langs[i])) found = 1;
                    if (!found) ERR(v, "languages", "the host needs language '%s'", c->langs[i]);
                }
            }
            c->countries = need(c, c->root, "countries", J_OBJ, "");
            for (m = c->countries ? c->countries->child : NULL; m; m = m->next) {
                char cpth[64];
                JNode *cn;
                pathf(cpth, sizeof cpth, "countries.%s", m->key);
                if (strlen(m->key) != 3 || m->key[0] < 'A' || m->key[0] > 'Z') ERR(m, cpth, "a country code is 3 upper-case letters (FIFA)");
                if (m->type != J_OBJ) { ERR(m, cpth, "a country is an object"); continue; }
                if ((cn = need(c, m, "names", J_OBJ, cpth))) {
                    for (i = 0; i < c->nlangs; i++) {
                        JNode *l = json_get(cn, c->langs[i]);
                        if (!l || l->type != J_STR) ERR(cn, cpth, "names: missing language '%s'", c->langs[i]);
                        else text_ok(c, l, cpth, "country name", l->str);
                    }
                    unknown_keys(c, cn, cpth);
                }
                unknown_keys(c, m, cpth);
            }
            if ((v = need(c, c->root, "clubs", J_ARR, ""))) {
                c->nclubs = v->n;
                c->clubs = calloc((size_t)v->n + 1, sizeof *c->clubs);
                for (i = 0, m = v->child; m; m = m->next) c->clubs[i++] = m;
                do_clubs(c, v);
            }
            if ((v = need(c, c->root, "competitions", J_ARR, ""))) {
                int total = 0;
                JNode *s;
                c->ncomps = v->n;
                c->comps = calloc((size_t)v->n + 1, sizeof *c->comps);
                for (i = 0, m = v->child; m; m = m->next) {
                    c->comps[i++] = m;
                    s = json_get(m, "stages");
                    total += s && s->type == J_ARR ? s->n : 0;
                }
                st = calloc((size_t)total + 1, sizeof *st);
                c->stinfo = st;
                for (i = 0; i < c->ncomps; i++) do_comp(c, i, st, &nst);
    { int i, j;                                                         /* GAP-3: two stages of one confederation that both split a window must not overlap in matchdays */
      for (i = 0; i < c->nwm; i++)
          for (j = i + 1; j < c->nwm; j++)
              if (!strcmp(c->wm[i].conf, c->wm[j].conf) && !strcmp(c->wm[i].win, c->wm[j].win) && c->wm[i].a <= c->wm[j].b && c->wm[j].a <= c->wm[i].b)
                  ERR(c->root, "", "window %s: %s md %d-%d and %s md %d-%d overlap (stages that share a window split its matchdays)",
                      c->wm[i].win, c->wm[i].stage, c->wm[i].a, c->wm[i].b, c->wm[j].stage, c->wm[j].a, c->wm[j].b); }
                if (c->errors == 0) check_links(c);
            }
            nt_rankings(c);
            if ((v = opt(c, c->root, "nt_registry", J_OBJ, ""))) {       /* {file, hash}: the registry the NT specs were written against */
                JNode *f = need(c, v, "file", J_STR, "nt_registry"), *hh = need(c, v, "hash", J_STR, "nt_registry");
                size_t q;
                if (hh && strlen(hh->str) != 8) ERR(hh, "nt_registry", "hash is 8 hex digits (the registry's FNV-1a)");
                for (q = 0; hh && hh->str[q] && q < 8; q++) if (!isxdigit((unsigned char)hh->str[q])) { ERR(hh, "nt_registry", "hash is 8 hex digits (the registry's FNV-1a)"); break; }
                if (hh && c->nt_used && c->ntreg) {                           /* ONE registry identity: equality with the registry's own hash */
                    JNode *rh = json_get(c->ntreg, "hash");
                    if (!rh || rh->type != J_STR || strlen(rh->str) != 8) ERR(hh, "nt_registry", "the registry file carries no 8-hex 'hash' (written by the mod's swnt.py): nothing to compare against");
                    else if (strcasecmp(rh->str, hh->str)) ERR(hh, "nt_registry", "hash %s differs from the registry's %s: the spec was written against another NT registry", hh->str, rh->str);
                }
                if (f && hh && c->nt_used && c->errors == 0) { str_add(c, f->str); str_add(c, hh->str); }
                unknown_keys(c, v, "nt_registry");
            } else if (c->nt_used) ERR(c->root, "", "a spec with nations competitions needs 'nt_registry' {file, hash}");
            if ((v = json_get(c->root, "template"))) template_check(c, v, "template");
            unknown_keys(c, c->root, "");
        }
    }
    c->arena += 4096u + (uint32_t)c->nclubs * 8u;
    if (c->errors == 0 && c->arena_max && c->arena > c->arena_max)
        ERR(c->root, "", "the engine would need %u bytes of arena, the host gives %u", c->arena, c->arena_max);
    if (c->errors == 0 && bin && c->pending_stage)
        ERR(c->root, "", "stage \"%s\" is schedule \"pending\": a real build refuses it (use validate: the regulation / dates are unpublished)", c->pending_stage);
    if (c->errors == 0 && bin) {
        size_t n;
        *bin = write_bin(c, (int)world, &n);
        if (blen) *blen = n;
    }
    bput(&c->diag, "", 1);
    if (diag_out) *diag_out = (char *)c->diag.p; else free(c->diag.p);
    json_free(c->root);
    json_free(proot);
    free(c->clubs); free(c->comps); free(st);
    free(c->strs.p); free(c->names.p); free(c->club.p); free(c->comp.p); free(c->stag.p); free(c->entr.p);
    free(c->tieb.p); free(c->deci.p); free(c->roun.p); free(c->outc.p); free(c->reg.p); free(c->meta.p); free(c->fixt.p); free(c->grps.p); free(c->srce.p); free(c->natn.p); free(c->ntcp.p); free(c->koen.p); free(c->kodr.p); free(c->nrnk.p); free(c->nded.p); free(c->ornk.p); free(c->npot.p); free(c->ngdr.p);
    return c->errors;
}

void swcc_free(void *p) { free(p); }
