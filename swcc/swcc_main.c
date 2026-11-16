/* swcc CLI:  swcc validate SPEC.json [--profile P.json]
              swcc compile  SPEC.json [--profile P.json] -o OUT.SWC [--c NAME]
                            (--c NAME: write OUT as a C source: const unsigned char NAME[] + NAME_size, the same bytes,
                             to bake a pack into a host's build)
              swcc dump     OUT.SWC                       (reads it back through the reference reader, format/) */
#include "swcc.h"
#include "slot4.h"
#include "../format/swc_format.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char *slurp(const char *path, size_t *n)
{
    FILE *f = fopen(path, "rb");
    char *b;
    long k;
    if (!f) { perror(path); exit(2); }
    fseek(f, 0, SEEK_END);
    k = ftell(f);
    fseek(f, 0, SEEK_SET);
    b = malloc((size_t)k + 1);
    if (!b || fread(b, 1, (size_t)k, f) != (size_t)k) { fprintf(stderr, "%s: read error\n", path); exit(2); }
    fclose(f);
    b[k] = 0;
    *n = (size_t)k;
    return b;
}

/* the pool files a spec names: relative to the spec's own directory */
static char *load_near(const char *path, const char *from, size_t *n)
{
    char full[4096];
    const char *slash = strrchr(from, '/');
    FILE *f;
    char *b;
    long k;
    if (path[0] == '/' || !slash) snprintf(full, sizeof full, "%s", path);
    else snprintf(full, sizeof full, "%.*s/%s", (int)(slash - from), from, path);
    if (!(f = fopen(full, "rb"))) return NULL;
    fseek(f, 0, SEEK_END);
    k = ftell(f);
    fseek(f, 0, SEEK_SET);
    b = malloc((size_t)k + 1);
    if (!b || fread(b, 1, (size_t)k, f) != (size_t)k) { fclose(f); free(b); return NULL; }
    fclose(f);
    b[k] = 0;
    *n = (size_t)k;
    return b;
}

static int dump(const char *path)
{
    size_t n;
    char *raw = slurp(path, &n);
    void *b = malloc(n + 4);
    SwcSpec s;
    SwcStatus st;
    uint32_t i;
    memcpy(b, raw, n);
    {
        static SwcArena a;
        void *mem = malloc(n + 4096);
        swc_init(&a, mem, (uint32_t)n + 4096);
        st = swc_spec_open(&s, b, (uint32_t)n, &a);
    }
    if (st != SWC_OK) { fprintf(stderr, "%s: not a valid spec (status %d)\n", path, st); return 1; }
    printf("%s: format %u, engine >= %u, world %u, %u bytes, hash %08x, arena %u\n", path, s.h.format,
           s.h.engine_min, s.h.world, s.h.length, s.h.hash, s.h.arena);
    if (s.nmeta) printf("  pack %s version %s\n", swc_str(&s, s.meta[0].id), swc_str(&s, s.meta[0].version));
    printf("  %u clubs, %u competitions, %u stages, %u rounds, %u outcomes, %u modes entries, %u names, %u fixed pairs\n",
           s.nclubs, s.ncomps, s.nstages, s.nrounds, s.noutc, s.nreg, s.nnames, s.nfixt);
    for (i = 0; i < s.nsect; i++)                       /* v1.3 sections: printed only when present */
        printf("  second teams of %s: level %u or lower\n", swc_str(&s, s.sect[i].country), s.sect[i].highest);
    for (i = 0; i < s.nsecf; i++)
        printf("  second teams of %s: floor level %u (below it: out of the world)\n", swc_str(&s, s.secf[i].country), s.secf[i].highest);
    for (i = 0; i < s.nprnt; i++)
        printf("  second team %s of %s\n", swc_str(&s, s.clubs[s.prnt[i].club].id), swc_str(&s, s.clubs[s.prnt[i].parent].id));
    for (i = 0; i < s.ncomps; i++) {
        const SwcComp *c = &s.comps[i];
        uint32_t j;
        printf("  %-28s kind %u level %u, %u stages, %u fixed clubs, %u outcomes  [%s / %s]\n", swc_str(&s, c->id),
               c->kind, c->level, c->nstages, c->nentr, c->noutc, swc_str(&s, s.names[c->name].str[1][0]),
               swc_str(&s, s.names[c->name].str[1][1]));
        for (j = 0; j < s.nweek; j++)                   /* v1.9 */
            if (s.week[j].comp == i) {
                uint32_t q;
                printf("    weeks:");
                for (q = 0; q < s.week[j].n && s.week[j].at + q < s.nspby; q++) printf(" %u", s.spby[s.week[j].at + q]);
                printf("\n");
            }
        for (j = 0; j < c->nstages; j++) {
            const SwcStage *g = &s.stages[c->first_stage + j];
            uint32_t k;
            printf("    %-34s type %u, %u clubs, legs %u, %u rounds\n", swc_str(&s, g->id), g->type, g->teams, g->legs, g->nrounds);
            if (g->flags & SWC_STF_WINNER_RESTS) printf("      schedule: winner_rests\n");
            for (k = 0; k < s.nfixt; k++)
                if (s.fixt[k].round >= g->first_round && s.fixt[k].round < g->first_round + g->nrounds)
                    printf("      round %u: %s v %s\n", s.fixt[k].round - g->first_round + 1,
                           swc_str(&s, s.clubs[s.fixt[k].home].name), swc_str(&s, s.clubs[s.fixt[k].away].name));
            for (k = 0; k < s.ngdrw; k++)                    /* v1.5 */
                if (s.gdrw[k].stage == c->first_stage + j) {
                    uint32_t q;
                    printf("      draw: pots %u, separate %u, protect", s.gdrw[k].pots, s.gdrw[k].separate);
                    for (q = s.gdrw[k].protect; q < (uint32_t)s.gdrw[k].protect + s.gdrw[k].nprotect; q++)
                        printf(" %s-%s", swc_str(&s, s.prot[q].a), swc_str(&s, s.prot[q].b));
                    printf("%s\n", s.gdrw[k].nprotect ? "" : " none");
                }
            for (k = 0; k < s.nkent; k++)
                if (s.kent[k].stage == c->first_stage + j)
                    printf("      entrants: %s %s %u-%u, group %u\n", swc_str(&s, s.stages[s.kent[k].src].id),
                           s.kent[k].kind == SWC_KE_BEST_OF ? "best of place" : "places", s.kent[k].from, s.kent[k].to,
                           s.kent[k].group);
            for (k = 0; k < s.nsplt; k++)                    /* v1.9 (S4) */
                if (s.splt[k].stage == c->first_stage + j) {
                    const SwcSplit *p = &s.splt[k];
                    uint32_t q;
                    printf("      %s after day %u, home %u, bank ", p->flags & SWC_SP_FIXED ? "fixed" : "split", p->after, p->home);
                    if (p->bank == 0xFF) printf("none"); else printf("%u", p->bank);
                    printf(", flags%s%s%s%s%s%s, routine %s\n", p->flags & SWC_SP_RESET ? " reset" : "",
                           p->flags & SWC_SP_KEEP ? " keep" : "", p->flags & SWC_SP_ANNUAL ? " annual" : "",
                           p->flags & SWC_SP_WINS ? " wins" : "", p->flags & SWC_SP_FIXED ? " fixed" : "",
                           p->flags & SWC_SP_ROUNDING ? " rounding" : "", p->routine == SWC_SP_NONE ? "none" : swc_str(&s, p->routine));
                    if (p->flags & SWC_SP_FIXED) printf("        %u days%s\n", p->ndays, p->zones == SWC_SP_NONE ? "" : ", zones");
                    for (q = p->first_sect; q < (uint32_t)p->first_sect + p->nsect; q++)
                        printf("        places %u-%u: rounds %u, carry %u%s\n", s.spsc[q].from, s.spsc[q].to, s.spsc[q].rounds,
                               s.spsc[q].carry, s.spsc[q].flags & 1 ? ", neutral" : "");
                    if (p->perm != SWC_SP_NONE) {
                        printf("        places:");
                        for (q = 0; q < c->nentr && p->perm + q < s.nspby; q++) printf(" %u", s.spby[p->perm + q] + 1u);
                        printf("\n");
                    }
                }
            for (k = 0; k < s.navrg; k++)
                if (s.avrg[k].stage == c->first_stage + j)
                    printf("      average: seasons %u, newcomer %u, metric %u, %u matches, relegates to %s, %u history rows\n",
                           s.avrg[k].seasons, s.avrg[k].newcomer, s.avrg[k].metric, s.avrg[k].matches,
                           swc_str(&s, s.comps[s.avrg[k].to].id), s.avrg[k].nhist);
            for (k = 0; k < g->nrounds; k++)
                if (s.rounds[g->first_round + k].avoid)
                    printf("      round %u avoids %s%s\n", k + 1, s.rounds[g->first_round + k].avoid & SWC_AV_SAME_GROUP ? "same group " : "",
                           s.rounds[g->first_round + k].avoid & SWC_AV_ASSOCIATION ? "association" : "");
        }
    }
    return 0;
}

int main(int argc, char **argv)
{
    const char *cmd = argc > 1 ? argv[1] : "", *spec = NULL, *prof = NULL, *out = NULL, *cname = NULL;
    char *ptext, *stext, *diag;
    size_t pn, sn, bn = 0;
    unsigned char *bin = NULL;
    int i, errors;
    if (!strcmp(cmd, "dump") && argc == 3) return dump(argv[2]);
    if (!strcmp(cmd, "slot4") && argc == 3) {          /* milestone C: the slot-4 windows, fport --json's form */
        char err[256] = "", *w, *t = slurp(argv[2], &sn);
        if (!t) { fprintf(stderr, "swcc: cannot read %s\n", argv[2]); return 2; }
        w = swcc_slot4(t, sn, err, sizeof err);
        free(t);
        if (!w) { fprintf(stderr, "%s:%s\n", argv[2], err); return 1; }
        puts(w);
        free(w);
        return 0;
    }
    if (strcmp(cmd, "validate") && strcmp(cmd, "compile")) {
        fprintf(stderr, "usage (schema swc/1.10): swcc validate|compile SPEC.json [--profile P.json] [-o OUT.SWC] | swcc dump OUT.SWC | swcc slot4 SPEC.json\n");
        return 2;
    }
    for (i = 2; i < argc; i++) {
        if (!strcmp(argv[i], "--profile") && i + 1 < argc) prof = argv[++i];
        else if (!strcmp(argv[i], "-o") && i + 1 < argc) out = argv[++i];
        else if (!strcmp(argv[i], "--c") && i + 1 < argc) cname = argv[++i];
        else spec = argv[i];
    }
    if (!spec || (!strcmp(cmd, "compile") && !out)) { fprintf(stderr, "swcc: missing SPEC or -o\n"); return 2; }
    if (!prof) prof = SWCC_DEFAULT_PROFILE;
    swcc_set_loader(load_near);
    ptext = slurp(prof, &pn);
    stext = slurp(spec, &sn);
    errors = swcc_compile(stext, sn, spec, ptext, pn, out ? &bin : NULL, &bn, &diag);
    fputs(diag, stderr);
    if (!errors && out) {
        FILE *f = fopen(out, "wb");
        if (!f) { perror(out); return 2; }
        if (cname) {
            size_t k;
            fprintf(f, "/* Generated by swcc from %s: a compiled competition spec (big-endian, docs/format.md). */\n"
                       "const unsigned char %s[%zu] = {", spec, cname, bn);
            for (k = 0; k < bn; k++) fprintf(f, "%s0x%02x,", k % 16 ? " " : "\n    ", bin[k]);
            fprintf(f, "\n};\nconst unsigned int %s_size = %zu;\n", cname, bn);
        } else if (fwrite(bin, 1, bn, f) != bn) { perror(out); return 2; }
        fclose(f);
        printf("%s: %zu bytes\n", out, bn);
    } else if (!errors) printf("%s: valid\n", spec);
    else fprintf(stderr, "%s: %d error(s)\n", spec, errors);
    swcc_free(diag);
    swcc_free(bin);
    return errors ? 1 : 0;
}
