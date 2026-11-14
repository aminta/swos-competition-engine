/*
 * sr_swc.c -- the rules library's builders from a compiled spec (sr_swc.h).
 *
 * Copyright (c) 2026 Davide Lorigliola, Ben Baker. MIT licence (LICENSE).
 */
#include "sr_swc.h"

static int32_t same(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}

int32_t sr_split_from_swc(const SwcSpec *s, uint32_t comp, int32_t div, const char *const *routines, int32_t nroutines,
                          sr_split_spec *o)
{
    const SwcComp *c;
    uint32_t i, k;
    int32_t fd = 0, fp = 0;
    if (!s || !o || comp >= s->ncomps) return -1;
    c = &s->comps[comp];
    if (c->kind != SWC_K_LEAGUE || c->nentr < 2 || c->nentr > SR_SPLIT_N || !c->nstages || div < 0 || div > 255)
        return -1;
    {   /* (no memset in the library: field by field) */
        uint8_t *z = (uint8_t *)o;
        for (i = 0; i < sizeof *o; i++) z[i] = 0;
    }
    o->world = (uint8_t)s->h.world;
    o->file = (uint8_t)s->clubs[s->entr[c->entr]].host_file;
    o->div = (uint8_t)div;
    o->n = (uint8_t)c->nentr;
    for (i = 0; i < s->nweek; i++)
        if (s->week[i].comp == comp) {
            if (s->week[i].n > SR_SPLIT_DAYS) return -1;
            o->nweeks = s->week[i].n;
            for (k = 0; k < s->week[i].n; k++) o->weeks[k] = s->spby[s->week[i].at + k];
        }
    for (i = 0; i < s->nsplt; i++) {
        const SwcSplit *p = &s->splt[i];
        sr_split_stage *st;
        if (p->stage < c->first_stage || p->stage >= c->first_stage + c->nstages) continue;
        if (o->nstages >= SR_SPLIT_STAGES) return -1;
        st = &o->st[o->nstages++];
        st->fixtures = (uint8_t)((p->flags & SWC_SP_FIXED) != 0);
        st->after = p->after;
        st->reset = (uint8_t)((p->flags & SWC_SP_RESET) != 0);
        st->keep = (uint8_t)((p->flags & SWC_SP_KEEP) != 0);
        st->home = p->home;
        st->table = (uint8_t)(p->bank == 0xFF ? 0 : p->bank + 1);
        st->annual = (uint8_t)((p->flags & SWC_SP_ANNUAL) != 0);
        st->wins = (uint8_t)((p->flags & SWC_SP_WINS) != 0);
        if (p->routine != SWC_SP_NONE) {
            int32_t r = -1;
            for (int32_t j = 0; j < nroutines && r < 0; j++) if (routines[j] && same(routines[j], s->strs + p->routine)) r = j;
            if (r < 0 || r > 254) return -1;
            st->cb = (uint8_t)(r + 1);
        }
        if (st->fixtures) {
            uint32_t at = p->fix;
            if (p->zones != SWC_SP_NONE) {
                st->has_mem = 1;
                for (k = 0; k < c->nentr; k++) st->mem[k] = s->spby[p->zones + k];
            }
            st->nfdays = p->ndays;
            st->fday0 = (uint16_t)fd;
            for (k = 0; k < p->ndays; k++) {
                const uint8_t np = s->spby[at];
                if (fd >= SR_SPLIT_DAYS || fp + np > SR_SPLIT_FPAIRS) return -1;
                o->fcount[fd++] = np;
                for (uint32_t x = 0; x < 2u * np; x++) {
                    if (s->spby[at + 1 + x] >= c->nentr) return -1;
                    o->fpair[2 * fp + (int32_t)x] = s->spby[at + 1 + x];
                }
                fp += np;
                at += 1u + 2u * np;
            }
        } else {
            if (p->nsect > 4) return -1;
            st->ngroups = p->nsect;
            for (k = 0; k < p->nsect; k++) {
                const SwcSplitSection *g = &s->spsc[p->first_sect + k];
                st->groups[k] = (uint8_t)(g->to - g->from + 1);
                st->rounds[k] = g->rounds;
                st->points[k] = g->carry;
            }
            if (p->perm != SWC_SP_NONE) {
                st->has_perm = 1;
                for (k = 0; k < c->nentr; k++) st->perm[k] = s->spby[p->perm + k];
            }
        }
    }
    o->nfpairs = (uint16_t)fp;
    {
        const SwcStage *f = &s->stages[c->first_stage];
        int32_t fixed_first = 0;
        for (i = 0; i < s->nsplt; i++) if (s->splt[i].stage == c->first_stage) fixed_first = 1;
        o->games = (uint8_t)(f->type == SWC_ST_ROUND_ROBIN && !fixed_first ? f->legs : 0);
    }
    return 0;
}

int32_t sr_average_from_swc(const SwcSpec *s, uint32_t comp, sr_swc_average *o)
{
    uint32_t i, k;
    if (!s || !o || comp >= s->ncomps) return -1;
    for (i = 0; i < s->navrg; i++) {
        const SwcAverage *v = &s->avrg[i];
        if (v->comp != comp) continue;
        if (v->nhist > SR_PROMEDIO_CLUBS) return -1;
        o->comp = v->comp; o->to = v->to;
        o->seasons = v->seasons; o->newcomer = v->newcomer; o->matches = v->matches; o->n = (uint8_t)v->nhist;
        for (k = 0; k < v->nhist; k++) {
            const SwcAvgHist *x = &s->avhi[v->hist + k];
            o->h[k].glob = x->club;
            for (int32_t j = 0; j < SR_AVG_HIST; j++) {
                o->h[k].p[j] = x->p[j];
                o->h[k].m[j] = x->m[j];
            }
        }
        return 0;
    }
    return 1;
}
