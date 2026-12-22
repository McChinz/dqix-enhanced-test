/* See smooth3d.h. */
#include "smooth3d.h"
#include <math.h>
#include <string.h>

#ifdef DQIX_MOBILE
int g_smooth_models = 1;
#else
int g_smooth_models = 0;                  /* (PC: off until the player turns it on) */
#endif

#define POLYS 8192                        /* (before culling: more than the 2048 a frame can show) */
#define PROJS 64
#define HASH 32768                        /* a power of two, over 4 * POLYS / 2 points in practice */
#define STRENGTH 0.7f                     /* 0 flat, 1 all of the curve */

typedef struct { float eye[4][3], n[4][3], at[4][5]; int pt[4]; uint8_t nv, sent, curves; uint8_t proj; } Pol;
typedef struct { float m[16], vp[4]; } Proj;
typedef struct { int32_t key[3]; float n[3], sum; int next; uint8_t used, hard, sent, near; } Point;   /* near: a polygon here curves */
typedef struct { Pol p[POLYS]; int n; Proj proj[PROJS]; int nproj; Point* pts; int npts, ready; } Bank;
static Point g_points[2][POLYS * 4];
static Bank g_bank[2] = { { .pts = g_points[0] }, { .pts = g_points[1] } };
static int g_head[HASH];

void smooth_clear(int bank) { Bank* b = &g_bank[bank & 1]; b->n = b->nproj = b->npts = b->ready = 0; }

int smooth_note(int bank, const SmCorner* c, int nverts, uint32_t attr, const int32_t proj[16], const uint32_t viewport[6]) {
    Bank* b = &g_bank[bank & 1];
    if (b->n >= POLYS || nverts < 3 || nverts > 4) return 0;
    uint32_t mode = (attr >> 4) & 3;
    if (mode == 3) return 0;                                    /* shadow volumes: not a surface */
    Proj q;
    for (int i = 0; i < 16; i++) q.m[i] = (float)proj[i] / 4096.0f;
    q.vp[0] = (float)viewport[0]; q.vp[1] = (float)viewport[3]; q.vp[2] = (float)viewport[4]; q.vp[3] = (float)viewport[5];
    int k = b->nproj - 1;
    while (k >= 0 && memcmp(&b->proj[k], &q, sizeof q)) k--;
    if (k < 0) { if (b->nproj >= PROJS) return 0; k = b->nproj++; b->proj[k] = q; }
    Pol* p = &b->p[b->n];
    p->nv = (uint8_t)nverts; p->proj = (uint8_t)k; p->sent = 1;
    for (int i = 0; i < nverts; i++) { memcpy(p->eye[i], c[i].eye, 12); memcpy(p->n[i], c[i].n, 12); memcpy(p->at[i], c[i].at, 20); if (!c[i].sent) p->sent = 0; }
    /* curved: lit models (a normal at every corner) and cel-shaded ones (worked out from their polygons, if none were
     * sent), seen in perspective. The rest (scenery with colours of its own, pictures, windows) stays as it is. */
    int persp = q.m[3] != 0 || q.m[7] != 0 || q.m[11] != 0;
    p->curves = (uint8_t)(persp && ((attr >> 16) & 31) != 0 && (p->sent || mode == 2));
    return ++b->n;
}

static int unit(float* v) {
    float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (!(l > 1e-9f)) return 0;
    v[0] /= l; v[1] /= l; v[2] /= l;
    return 1;
}
static int point_at(Bank* b, const float* e) {
    int32_t k[3];                                               /* within a 1/1024: joints that two bones move differ by a rounding */
    for (int i = 0; i < 3; i++) k[i] = (int32_t)lrintf(e[i] * 1024.0f);
    uint32_t h = ((uint32_t)k[0] * 73856093u ^ (uint32_t)k[1] * 19349663u ^ (uint32_t)k[2] * 83492791u);
    h = (h ^ h >> 15) & (HASH - 1);
    for (int i = g_head[h]; i >= 0; i = b->pts[i].next) if (!memcmp(b->pts[i].key, k, sizeof k)) return i;
    Point* p = &b->pts[b->npts];
    memset(p, 0, sizeof *p);
    memcpy(p->key, k, sizeof k); p->next = g_head[h]; p->sent = 1;
    return g_head[h] = b->npts++;
}

void smooth_prepare(int bank) {
    Bank* b = &g_bank[bank & 1];
    if (b->ready) return;
    b->ready = 1; b->npts = 0;
    memset(g_head, -1, sizeof g_head);
    for (int i = 0; i < b->n; i++) {
        Pol* p = &b->p[i];
        float f[3], u[3], v[3];                                 /* the polygon's own direction, as long as its area */
        const float* e2 = p->eye[p->nv - 1];
        int far = p->nv == 4;
        for (int k = 0; k < 3; k++) {
            u[k] = far ? p->eye[2][k] - p->eye[0][k] : p->eye[1][k] - p->eye[0][k];
            v[k] = far ? p->eye[3][k] - p->eye[1][k] : e2[k] - p->eye[0][k];
        }
        f[0] = u[1] * v[2] - u[2] * v[1]; f[1] = u[2] * v[0] - u[0] * v[2]; f[2] = u[0] * v[1] - u[1] * v[0];
        float area = sqrtf(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
        for (int k = 0; k < p->nv; k++) {
            Point* q = &b->pts[p->pt[k] = point_at(b, p->eye[k])];
            if (!p->curves) { q->hard = 1; continue; }
            float n[3], w = 1;
            if (p->sent) { memcpy(n, p->n[k], sizeof n); if (!unit(n)) { q->hard = 1; continue; } }
            else { if (!(area > 0)) continue; memcpy(n, f, sizeof n); unit(n); w = area; q->sent = 0; }
            for (int c = 0; c < 3; c++) q->n[c] += n[c] * w;
            q->sum += w; q->used = 1;
        }
    }
    for (int i = 0; i < b->npts; i++) {
        Point* q = &b->pts[i];
        float l = sqrtf(q->n[0] * q->n[0] + q->n[1] * q->n[1] + q->n[2] * q->n[2]);
        /* how well they agree: 1 all the same. Sent ones differ only on purpose; worked-out ones do around any limb */
        if (!q->used || !(q->sum > 0) || l < q->sum * (q->sent ? 0.9f : 0.55f)) q->hard = 1;
        else for (int c = 0; c < 3; c++) q->n[c] /= l;
    }
    for (int i = 0; i < b->n; i++) {
        const Pol* p = &b->p[i];
        int soft = 0;
        if (p->curves) for (int k = 0; k < p->nv; k++) soft |= !b->pts[p->pt[k]].hard;
        if (soft) for (int k = 0; k < p->nv; k++) b->pts[p->pt[k]].near = 1;
    }
    /* ...and a polygon cut up for its neighbour's sake has its other edges cut too: on to the next one, until none is left */
    for (int again = 1; again; ) {
        again = 0;
        for (int i = 0; i < b->n; i++) {
            const Pol* p = &b->p[i];
            if (!p->curves) continue;
            int near = 0;
            for (int k = 0; k < p->nv; k++) near += b->pts[p->pt[k]].near;
            if (near >= 2 && near < p->nv) { for (int k = 0; k < p->nv; k++) b->pts[p->pt[k]].near = 1; again = 1; }
        }
    }
}

static void bend(const float* p, const float* corner, const Point* q, float w, float* move) {
    if (q->hard) return;                                        /* p onto the corner's tangent plane: how far, along its normal */
    float d = (p[0] - corner[0]) * q->n[0] + (p[1] - corner[1]) * q->n[1] + (p[2] - corner[2]) * q->n[2];
    for (int c = 0; c < 3; c++) move[c] -= w * d * q->n[c];
}

static int triangle(const Bank* B, const Pol* p, const int ix[3], int level, float half_w, float side, SmVtx* out) {
    const Point* q[3]; const float* e[3];
    for (int i = 0; i < 3; i++) { q[i] = &B->pts[p->pt[ix[i]]]; e[i] = p->eye[ix[i]]; }
    /* hard all round, and no curved neighbour at any edge: nothing to do. (Flat ones beside curved ones are cut up too: the
     * neighbour's edge has points along it, and an edge without them would show gaps.) */
    if (level > 1 && q[0]->hard && q[1]->hard && q[2]->hard && q[0]->near + q[1]->near + q[2]->near < 2) return 0;
    /* the corners' shares are added in the order of their points' numbers, not of the corners: both polygons at an edge then
     * get the very same number, whichever way round they list it */
    int o[3] = { 0, 1, 2 };
    for (int s = 0; s < 2; s++) for (int t = 0; t < 2 - s; t++) if (p->pt[ix[o[t]]] > p->pt[ix[o[t + 1]]]) { int z = o[t]; o[t] = o[t + 1]; o[t + 1] = z; }
    const Proj* m = &B->proj[p->proj];
    SmVtx grid[(SMOOTH_MAX_LEVEL + 1) * (SMOOTH_MAX_LEVEL + 2) / 2];
    int g = 0;
    for (int i = 0; i <= level; i++) for (int j = 0; j <= level - i; j++) {
        float w[3] = { (float)(level - i - j) / (float)level, (float)i / (float)level, (float)j / (float)level };
        float x[3], mv[3] = { 0, 0, 0 };
        for (int k = 0; k < 3; k++) { x[k] = 0; for (int s = 0; s < 3; s++) x[k] += w[o[s]] * e[o[s]][k]; }
        for (int s = 0; s < 3; s++) if (w[o[s]] > 0) bend(x, e[o[s]], q[o[s]], w[o[s]], mv);
        for (int k = 0; k < 3; k++) x[k] += STRENGTH * mv[k];
        float cl[4];
        for (int k = 0; k < 4; k++) cl[k] = x[0] * m->m[k] + x[1] * m->m[4 + k] + x[2] * m->m[8 + k] + m->m[12 + k];
        SmVtx* v = &grid[g++];
        float W = cl[3];                                        /* (the viewport as wide_screen_pos has it, kept in clip space) */
        v->pos[0] = ((cl[0] + W) * m->vp[2] * 0.5f + (m->vp[0] + side) * W) / half_w - W;
        v->pos[1] = W - ((W - cl[1]) * m->vp[3] * 0.5f + m->vp[1] * W) / 96.0f;
        v->pos[2] = cl[2]; v->pos[3] = W;
        memcpy(v->bary, w, sizeof w);
        for (int k = 0; k < 5; k++) v->at[k] = w[0] * p->at[ix[0]][k] + w[1] * p->at[ix[1]][k] + w[2] * p->at[ix[2]][k];
    }
#define AT(i, j) grid[(i) * (2 * level + 3 - (i)) / 2 + (j)]
    int n = 0;
    for (int i = 0; i < level; i++) for (int j = 0; j < level - i; j++) {
        out[n++] = AT(i, j); out[n++] = AT(i + 1, j); out[n++] = AT(i, j + 1);
        if (j < level - i - 1) { out[n++] = AT(i + 1, j); out[n++] = AT(i + 1, j + 1); out[n++] = AT(i, j + 1); }
    }
#undef AT
    return n;
}

int smooth_polygon(int bank, int id, int level, float half_w, float side, SmVtx* out) {
    const Bank* B = &g_bank[bank & 1];
    if (id < 1 || id > B->n || !B->ready) return 0;
    const Pol* p = &B->p[id - 1];
    if (!p->curves) return 0;
    if (level > SMOOTH_MAX_LEVEL) level = SMOOTH_MAX_LEVEL;
    int n = 0, any = 0;
    for (int k = 1; k + 1 < p->nv; k++) {
        const int ix[3] = { 0, k, k + 1 };
        int m = triangle(B, p, ix, level, half_w, side, out + n);
        if (m) any = 1; else m = triangle(B, p, ix, 1, half_w, side, out + n);
        int ext = 1 | (k + 2 == p->nv ? 2 : 0) | (k == 1 ? 4 : 0);
        for (int i = 0; i < m; i++) out[n + i].ext = ext;
        n += m;
    }
    return any ? n : 0;
}
