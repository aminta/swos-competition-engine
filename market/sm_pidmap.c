/* PIDMAP.W<world> (the player identity map, Mod tools/cpumarket/pidmap.py; design: mercato-pid.md, MC 12-13/11):
   the reader the host uses at career load. Freestanding: no libc. */
#include "swosmarket.h"

static uint32_t rd32(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint32_t rd24(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16; }

int sm_pidmap_open(SmPidMap *m, const uint8_t *buf, uint32_t n)
{
    uint32_t i, h = 0x811C9DC5u, npid, nret;
    if (!m || !buf || n < SM_PIDMAP_HEADER) return SM_E_ARG;
    if (rd32(buf) != SM_PIDMAP_MAGIC || buf[4] != SM_PIDMAP_FMT) return SM_E_ARG;
    npid = rd32(buf + SM_PIDMAP_O_NPID);
    nret = rd32(buf + SM_PIDMAP_O_NRET);
    if (npid > SM_PID_NONE || nret > npid || n != SM_PIDMAP_HEADER + SM_PIDMAP_LOC * npid + SM_PIDMAP_RET * nret)
        return SM_E_ARG;
    for (i = SM_PIDMAP_HEADER; i < n; i++) h = (h ^ buf[i]) * 0x01000193u;
    if (h != rd32(buf + SM_PIDMAP_O_FNV)) return SM_E_ARG;
    m->loc = buf + SM_PIDMAP_HEADER;
    m->ret = m->loc + SM_PIDMAP_LOC * npid;
    m->npid = npid;
    m->nret = nret;
    m->world = buf[SM_PIDMAP_O_WORLD];
    m->lineage = rd32(buf + SM_PIDMAP_O_LINEAGE);
    m->ver = (uint16_t)(buf[SM_PIDMAP_O_VER] | buf[SM_PIDMAP_O_VER + 1] << 8);
    return SM_OK;
}

uint32_t sm_pidmap_loc(const SmPidMap *m, uint32_t pid)
{
    return pid < m->npid ? rd24(m->loc + SM_PIDMAP_LOC * pid) : SM_PID_NONE;
}

const uint8_t *sm_pidmap_retired(const SmPidMap *m, uint32_t pid)
{
    uint32_t lo = 0, hi = m->nret;
    while (lo < hi) {                            /* pid order */
        uint32_t k = (lo + hi) / 2, p = rd24(m->ret + SM_PIDMAP_RET * k);
        if (p == pid) return m->ret + SM_PIDMAP_RET * k + SM_PIDMAP_LOC;
        if (p < pid) lo = k + 1; else hi = k;
    }
    return 0;
}
