/* PIDMAP.W<world> (the player identity map, Mod tools/cpumarket/pidmap.py; design: mercato-pid.md, MC 12-13/11):
   the reader the host uses at career load. Freestanding: no libc. */
#include "swosmarket.h"

static uint32_t rd32(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint32_t rd24(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16; }

int sm_pidmap_open(SmPidMap *m, const uint8_t *buf, uint32_t n)
{
    uint32_t i, h = 0x811C9DC5u, npid, nret;
    if (!m || !buf || n < SM_PIDMAP_HEADER) return SM_E_ARG;
    if (buf[0] != 'P' || buf[1] != 'I' || buf[2] != 'D' || buf[3] != 'M' || buf[4] != SM_PIDMAP_FMT) return SM_E_ARG;
    npid = rd32(buf + 16);
    nret = rd32(buf + 20);
    if (npid > SM_PID_NONE || nret > npid || n != SM_PIDMAP_HEADER + 3u * npid + 41u * nret) return SM_E_ARG;
    for (i = SM_PIDMAP_HEADER; i < n; i++) h = (h ^ buf[i]) * 0x01000193u;
    if (h != rd32(buf + 24)) return SM_E_ARG;
    m->loc = buf + SM_PIDMAP_HEADER;
    m->ret = m->loc + 3u * npid;
    m->npid = npid;
    m->nret = nret;
    m->world = buf[5];
    m->lineage = rd32(buf + 8);
    m->ver = (uint16_t)(buf[12] | buf[13] << 8);
    return SM_OK;
}

uint32_t sm_pidmap_loc(const SmPidMap *m, uint32_t pid)
{
    return pid < m->npid ? rd24(m->loc + 3u * pid) : SM_PID_NONE;
}

const uint8_t *sm_pidmap_retired(const SmPidMap *m, uint32_t pid)
{
    uint32_t lo = 0, hi = m->nret;
    while (lo < hi) {                            /* pid order */
        uint32_t k = (lo + hi) / 2, p = rd24(m->ret + 41u * k);
        if (p == pid) return m->ret + 41u * k + 3u;
        if (p < pid) lo = k + 1; else hi = k;
    }
    return 0;
}
