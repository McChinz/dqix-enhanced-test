/* See smooth3d.h. */
#include "smooth3d.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifdef DQIX_MOBILE
int g_smooth_models = 1, g_smooth_scenery = 1, g_scene_shade = 1;
#else
int g_smooth_models = 0, g_smooth_scenery = 0, g_scene_shade = 0;                  /* (PC: off until the player turns it on) */
#endif

#define POLYS 8192                        /* (before culling: more than the 2048 a frame can show) */
#define PROJS 1024
#define HASH 32768                        /* a power of two, over 4 * POLYS / 2 points in practice */
#define STRENGTH 0.7f                     /* 0 flat, 1 all of the curve */

typedef struct { float eye[4][3], n[4][3], at[4][5]; int pt[4]; float up[3], f[3], bulge; uint8_t nv, sent, curves, scene, persp, mode, seen, any; uint16_t proj; uint32_t tex, pal; int16_t mat; int32_t roll; uint8_t water, alpha; } Pol;   /* scene: curves as scenery */
typedef struct { float m[16], vp[4]; } Proj;
typedef struct { int32_t key[3]; float n[3], sum, g[3], gsum, soft, blade, bulge; int next; uint8_t used, hard, sent, near, scene, model; } Point;   /* g: the faces' own directions; near: a polygon here curves; soft: how much this one curves things, 0 (hard) to 1 */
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
    p->nv = (uint8_t)nverts; p->proj = (uint16_t)k; p->sent = 1;
    for (int i = 0; i < nverts; i++) { memcpy(p->eye[i], c[i].eye, 12); memcpy(p->n[i], c[i].n, 12); memcpy(p->at[i], c[i].at, 20); if (!c[i].sent) p->sent = 0; }
    /* curved: lit models (a normal at every corner) and cel-shaded ones (worked out from their polygons, if none were
     * sent), seen in perspective. The rest (scenery with colours of its own, pictures, windows) stays as it is. */
    int persp = q.m[3] != 0 || q.m[7] != 0 || q.m[11] != 0;
    int seen = persp && ((attr >> 16) & 31) != 0, any = 0;
    for (int i = 0; i < nverts; i++) any |= c[i].sent;
    p->persp = (uint8_t)persp; p->mode = (uint8_t)mode; p->bulge = 0;
    memcpy(p->up, c[0].up, 12);
    p->tex = p->pal = 0; p->mat = -1; p->roll = 0; p->water = 0; p->alpha = (uint8_t)((attr >> 16) & 31);
    p->seen = (uint8_t)seen; p->any = (uint8_t)any;             /* (what curves: smooth_prepare, so a setting can change under a still picture) */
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

static float ramp(float x, float a, float b) {                  /* 0 at a, 1 at b (either way round), smooth between */
    x = (x - a) / (b - a);
    return x <= 0 ? 0 : x >= 1 ? 1 : x * x * (3 - 2 * x);
}
static float dot(const float* a, const float* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

/* How far x is from the triangle (Ericson, Real-Time Collision Detection, 5.1.5). */
static float tri_dist(const float* x, const float* a, const float* b, const float* c) {
    float ab[3], ac[3], ap[3], bp[3], cp[3], q[3];
    for (int k = 0; k < 3; k++) { ab[k] = b[k] - a[k]; ac[k] = c[k] - a[k]; ap[k] = x[k] - a[k]; bp[k] = x[k] - b[k]; cp[k] = x[k] - c[k]; }
    float d1 = dot(ab, ap), d2 = dot(ac, ap), d3 = dot(ab, bp), d4 = dot(ac, bp), d5 = dot(ab, cp), d6 = dot(ac, cp);
    float va = d3 * d6 - d5 * d4, vb = d5 * d2 - d1 * d6, vc = d1 * d4 - d3 * d2, v = 0, w = 0;
    if (d1 <= 0 && d2 <= 0) ;
    else if (d3 >= 0 && d4 <= d3) v = 1;
    else if (vc <= 0 && d1 >= 0 && d3 <= 0) v = d1 / (d1 - d3);
    else if (d6 >= 0 && d5 <= d6) w = 1;
    else if (vb <= 0 && d2 >= 0 && d6 <= 0) w = d2 / (d2 - d6);
    else if (va <= 0 && d4 - d3 >= 0 && d5 - d6 >= 0) { w = (d4 - d3) / ((d4 - d3) + (d5 - d6)); v = 1 - w; }
    else { float s = va + vb + vc; if (s != 0) { v = vb / s; w = vc / s; } }
    for (int k = 0; k < 3; k++) q[k] = ap[k] - ab[k] * v - ac[k] * w;
    return sqrtf(dot(q, q));
}

typedef struct { float x; int pt; } ByX;
static ByX g_byx[POLYS * 4];
static int by_x(const void* a, const void* b) { float x = ((const ByX*)a)->x, y = ((const ByX*)b)->x; return x < y ? -1 : x > y; }
static float eye_of(const Point* q, int k) { return (float)q->key[k] / 1024.0f; }

/* Scenery: which points may curve, and how much. */
static void scenery(Bank* b) {
    int any = 0;
    for (int i = 0; i < b->n; i++) {
        Pol* p = &b->p[i];
        if (!p->scene) continue;
        float lu = sqrtf(dot(p->up, p->up)), level = lu > 0 ? fabsf(dot(p->f, p->up)) / lu : 0;
        float side = ramp(level, 0.6f, 0.4f);                   /* the ground and roofs: 0 */
        for (int k = 0; k < p->nv; k++) { Point* q = &b->pts[p->pt[k]]; q->soft *= side; }
    }
    for (int i = 0; i < b->n; i++) {                            /* how far each polygon would bulge */
        Pol* p = &b->p[i];
        if (!p->scene) continue;
        for (int k = 0; k < p->nv; k++) {
            const Point* q = &b->pts[p->pt[k]];
            if (q->soft <= 0) continue;
            for (int j = 0; j < p->nv; j++) {
                float e[3] = { p->eye[j][0] - p->eye[k][0], p->eye[j][1] - p->eye[k][1], p->eye[j][2] - p->eye[k][2] };
                p->bulge = fmaxf(p->bulge, 0.5f * STRENGTH * fabsf(dot(e, q->n)));
            }
        }
        for (int k = 0; k < p->nv; k++) { Point* q = &b->pts[p->pt[k]]; q->bulge = fmaxf(q->bulge, p->bulge); }
        any |= p->bulge > 0;
    }
    if (!any) return;
    int n = 0;
    for (int i = 0; i < b->npts; i++) if (b->pts[i].scene) { g_byx[n].x = eye_of(&b->pts[i], 0); g_byx[n++].pt = i; }
    qsort(g_byx, (size_t)n, sizeof *g_byx, by_x);
    float most = 0;
    for (int i = 0; i < n; i++) most = fmaxf(most, b->pts[g_byx[i].pt].bulge);
    /* other points lying on a polygon: something flat on a wall, or a neighbour's corner along an edge. Neither side curves */
    for (int i = 0; i < b->n; i++) {
        Pol* p = &b->p[i];
        if (!p->scene) continue;
        float lo[3], hi[3], size = 0;
        for (int c = 0; c < 3; c++) {
            lo[c] = hi[c] = p->eye[0][c];
            for (int k = 1; k < p->nv; k++) { lo[c] = fminf(lo[c], p->eye[k][c]); hi[c] = fmaxf(hi[c], p->eye[k][c]); }
            size = fmaxf(size, hi[c] - lo[c]);
        }
        float reach = 2 * fmaxf(p->bulge, most) + 0.004f;
        int a = 0, z = n;
        while (a < z) { int m = (a + z) / 2; if (g_byx[m].x < lo[0] - reach) a = m + 1; else z = m; }
        for (; a < n && g_byx[a].x <= hi[0] + reach; a++) {
            Point* q = &b->pts[g_byx[a].pt];
            float bulge = fmaxf(p->bulge, q->bulge), r = 2 * bulge + 0.004f;
            if (!(bulge > 0)) continue;
            float x[3] = { eye_of(q, 0), eye_of(q, 1), eye_of(q, 2) };
            if (x[1] < lo[1] - r || x[1] > hi[1] + r || x[2] < lo[2] - r || x[2] > hi[2] + r || x[0] < lo[0] - r || x[0] > hi[0] + r) continue;
            int own = 0;
            for (int k = 0; k < p->nv; k++) own |= p->pt[k] == g_byx[a].pt;
            if (own) continue;
            float d = tri_dist(x, p->eye[0], p->eye[1], p->eye[2]);
            if (p->nv == 4) d = fminf(d, tri_dist(x, p->eye[0], p->eye[2], p->eye[3]));
            float along = ramp(fabsf(dot(q->n, p->f)), 0.6f, 0.8f);      /* it faces the same way */
            /* only what lies on the face counts for a parallel one: the next face round a pillar is near it too */
            float in = 1;
            if (d > 0) { float off = fabsf((x[0] - p->eye[0][0]) * p->f[0] + (x[1] - p->eye[0][1]) * p->f[1] + (x[2] - p->eye[0][2]) * p->f[2]); in = ramp(off / d, 0.7f, 0.95f); }
            float keep = 1 - along * (1 - ramp(d / bulge, 1, 2)) * (d < 0.002f ? 1 : in);
            if (p->bulge > 0) keep = fminf(keep, ramp(d, 0.002f + 0.002f * size, 0.004f + 0.004f * size));   /* on it exactly */
            if (keep >= 1) continue;
            q->soft *= keep;
            for (int k = 0; k < p->nv; k++) b->pts[p->pt[k]].soft *= keep;
        }
    }
}

int smooth_in_view(int bank, int id) { const Bank* b = &g_bank[bank & 1]; return id >= 1 && id <= b->n && b->p[id - 1].persp; }
int smooth_is_scene(int bank, int id) {
    const Bank* b = &g_bank[bank & 1];
    return id >= 1 && id <= b->n && b->p[id - 1].persp && b->p[id - 1].mode != 2;
}
/* ---------------------------------------------------------------- windows
 * A wall's polygon is looked at through its texture on a 24 x 24 grid (kept by what it is made of, and looked at again
 * now and then: a place's textures come in while it is already drawn, and may change with the hour). A pane is what is
 * bright there, in one block, on a darker wall; or a whole small bright polygon in a room that is darker; or a texture
 * that is called a window. */
void (*smooth_texel)(uint32_t, uint32_t, int, int, uint16_t*, uint8_t*);
int (*smooth_window_name)(uint32_t);
void smooth_tex(int bank, int id, uint32_t param, uint32_t pal, int32_t roll) { Bank* b = &g_bank[bank & 1]; if (id >= 1 && id <= b->n) { Pol* p = &b->p[id - 1]; p->tex = param; p->pal = pal; p->roll = roll; } }
typedef struct { uint32_t key; float s0, s1, t0, t1, lum, w, col[3]; uint8_t used, kind, seen, framed; int next, wait, last; } Pane;   /* kind: 0 none, 1 a pane, 2 bright all over */
#define PANES 4096
#define GRID 24
static Pane g_pane[PANES]; static int g_npane, g_turn;
static uint32_t mix(uint32_t h, uint32_t v) { h ^= v; h *= 0x01000193u; return h ^ h >> 15; }
/* Both lists forget what hasn't been in the picture for a while once they fill up, never what is in it: emptied whole, all the
 * light went out and came back, every few seconds where a texture runs along (each step of it is a new entry). */
#define FORGET(T, list, size, count, now) do { static T kept_[size]; int n_ = 0, age_ = 240; \
    for (; age_ >= 0; age_ -= 80) { n_ = 0; for (int i = 0; i < size; i++) if (list[i].used && now - list[i].last <= age_) kept_[n_++] = list[i]; if (n_ <= size / 2) break; } \
    if (n_ > size * 3 / 4) n_ = 0; \
    memset(list, 0, sizeof list); count = n_; \
    for (int i = 0; i < n_; i++) { int at_ = (int)(kept_[i].key % size); while (list[at_].used) at_ = (at_ + 1) % size; list[at_] = kept_[i]; } } while (0)
static void pane_look(const Pol* p, Pane* e) {
    e->kind = e->framed = 0; e->lum = 0;
    float sum[3] = { 0, 0, 0 };
    static uint8_t bright[GRID][GRID]; float lum = 0; int n = 0, nb = 0, clear = 0, named = smooth_window_name && smooth_window_name(p->tex);
    for (int y = 0; y < GRID; y++) for (int x = 0; x < GRID; x++) {
        float s = ((float)x + 0.5f) / GRID, t = ((float)y + 0.5f) / GRID, uv[2];
        bright[y][x] = 0;
        if (p->nv == 3 && s + t > 1) continue;
        for (int c = 0; c < 2; c++) uv[c] = p->nv == 3 ? p->at[0][3 + c] * (1 - s - t) + p->at[1][3 + c] * s + p->at[2][3 + c] * t
                                  : (p->at[0][3 + c] * (1 - s) + p->at[1][3 + c] * s) * (1 - t) + (p->at[3][3 + c] * (1 - s) + p->at[2][3 + c] * s) * t;
        uint16_t col = 0; uint8_t al = 0;
        smooth_texel(p->tex, p->pal, (int)floorf(uv[0] * 16), (int)floorf(uv[1] * 16), &col, &al);
        if (!al) { clear++; continue; }
        float l = ((float)(col & 31) * 0.30f + (float)(col >> 5 & 31) * 0.55f + (float)(col >> 10 & 31) * 0.15f) / 31;
        n++; lum += l; bright[y][x] = l > 0.70f; nb += bright[y][x];
        if (bright[y][x]) for (int c = 0; c < 3; c++) sum[c] += (float)(col >> 5 * c & 31) / 31;
    }
    if (!n || clear * 100 > (n + clear) * 12) return;            /* a cut-out picture (a person, a flame) is no pane */
    e->lum = lum / (float)n;
    for (int c = 0; c < 3; c++) e->col[c] = nb ? sum[c] / (float)nb : 1;
    if (nb > n * 85 / 100) { e->kind = named ? 1 : e->col[0] - e->col[2] > 0.42f ? 0 : 2; e->s0 = e->t0 = 0; e->s1 = e->t1 = 1; return; }
    /* the biggest block of bright squares (a window's own bars, one square wide, don't part it) */
    static uint8_t mark[GRID][GRID]; static uint16_t stack[GRID * GRID * 4]; int best = 0;
    memset(mark, 0, sizeof mark);
    for (int i = 0; i < GRID * GRID; i++) {
        if (!bright[i / GRID][i % GRID] || mark[i / GRID][i % GRID]) continue;
        int top = 0, count = 0, x0 = GRID, x1 = -1, y0 = GRID, y1 = -1;
        stack[top++] = (uint16_t)i; mark[i / GRID][i % GRID] = 1;
        while (top) {
            int q = stack[--top], x = q % GRID, y = q / GRID;
            count++; if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; if (y > y1) y1 = y;
            for (int dy = -2; dy <= 2; dy++) for (int dx = -2; dx <= 2; dx++) {
                int a = x + dx, b = y + dy;
                if (a < 0 || b < 0 || a >= GRID || b >= GRID || mark[b][a] || !bright[b][a]) continue;
                mark[b][a] = 1; stack[top++] = (uint16_t)(b * GRID + a);
            }
        }
        int box = (x1 - x0 + 1) * (y1 - y0 + 1);
        if (count < 6 || count * 100 < box * 45 || count <= best) continue;
        best = count; e->kind = 1; e->framed = box > GRID * GRID / 2 && !named;   /* mostly window: only if it is a small polygon, not a whole wall */
        e->s0 = (float)x0 / GRID; e->s1 = (float)(x1 + 1) / GRID; e->t0 = (float)y0 / GRID; e->t1 = (float)(y1 + 1) / GRID;
    }
    if (e->kind && !named && e->col[0] - e->col[2] > 0.42f) e->kind = 0;      /* gold, not glass */
    /* bright spots on a wall that is bright itself (plaster, snow), or a few pale bricks: no window */
    if (e->kind == 1 && !named) { float in = (e->col[0] * 0.30f + e->col[1] * 0.55f + e->col[2] * 0.15f), rest = (lum - in * (float)nb) / (float)(n - nb); if (rest > 0.60f || in - rest < 0.25f) e->kind = 0; }
    if (!e->kind && named) { e->kind = 1; e->s0 = e->t0 = 0; e->s1 = e->t1 = 1; }   /* a dark one: by night */
}
static void spot(const Pol* p, float s, float t, float out[3]) {
    for (int c = 0; c < 3; c++) out[c] = p->nv == 3 ? p->eye[0][c] + (p->eye[1][c] - p->eye[0][c]) * s + (p->eye[2][c] - p->eye[0][c]) * t
        : (p->eye[0][c] * (1 - s) + p->eye[1][c] * s) * (1 - t) + (p->eye[3][c] * (1 - s) + p->eye[2][c] * s) * t;
}
/* ---------------------------------------------------------------- flames and lamps, and the camera */
int (*smooth_fire_name)(uint32_t);
#define MATS 512
static int32_t g_mat[2][MATS][16]; static int g_nmat[2];
void smooth_pos(int bank, int id, const int32_t m[16]) {
    Bank* b = &g_bank[bank & 1]; int k = g_nmat[bank & 1] - 1, stop = k - 24;    /* (each model draws in a row: looked for among the last few) */
    if (id < 1 || id > b->n) return;
    if (id == 1) { k = -1; stop = -1; g_nmat[bank & 1] = 0; }
    int32_t (*t)[16] = g_mat[bank & 1];
    for (; k >= 0 && k > stop; k--) if (!memcmp(t[k], m, 64)) { b->p[id - 1].mat = (int16_t)k; return; }
    if (g_nmat[bank & 1] < MATS) { memcpy(t[g_nmat[bank & 1]], m, 64); b->p[id - 1].mat = (int16_t)g_nmat[bank & 1]++; }
}
int smooth_camera(int bank, float m[12]) {
    static float was[12]; static int have;
    const Bank* b = &g_bank[bank & 1]; int n = g_nmat[bank & 1], most = 0, pick = -1; static int count[MATS]; float near = 1e30f, got[12];
    memset(count, 0, sizeof count);
    for (int i = 0; i < b->n; i++) if (b->p[i].persp && b->p[i].mode != 2 && b->p[i].mat >= 0) { int c = ++count[b->p[i].mat]; if (c > most) most = c; }
    /* several models may tie for the most: stay with the one that moved least since the last picture */
    for (int k = 0; k < n; k++) {
        if (!count[k] || count[k] * 4 < most || (!have && count[k] < most)) continue;
        const int32_t* t = g_mat[bank & 1][k]; float a[12], d = 0, l = sqrtf((float)t[4] * t[4] + (float)t[5] * t[5] + (float)t[6] * t[6]);
        if (!(l > 0)) continue;
        for (int r = 0; r < 3; r++) {
            float s = sqrtf((float)t[4 * r] * t[4 * r] + (float)t[4 * r + 1] * t[4 * r + 1] + (float)t[4 * r + 2] * t[4 * r + 2]);
            if (!(s > 0)) s = 1;
            for (int c = 0; c < 3; c++) a[3 * r + c] = (float)t[4 * r + c] / s;      /* turned, not stretched: lengths are the eye's */
        }
        for (int c = 0; c < 3; c++) a[9 + c] = (float)t[12 + c] / 4096;
        for (int c = 0; c < 9; c++) d += (a[c] - was[c]) * (a[c] - was[c]) * 100;
        for (int c = 9; c < 12; c++) d += (a[c] - was[c]) * (a[c] - was[c]);
        if (!have) d = 0;
        if (d < near) { near = d; pick = k; memcpy(got, a, sizeof got); }
    }
    if (pick < 0) { have = 0; return 0; }
    memcpy(was, got, sizeof was); memcpy(m, got, sizeof got); have = 1;
    return 1;
}
float smooth_hero(int bank, const int32_t P[16]) {
    const Bank* b = &g_bank[bank & 1]; double s = 0, n = 0;
    for (int i = 0; i < b->n; i++) {
        const Pol* p = &b->p[i];
        if (!p->persp || !p->seen) continue;
        float c[3] = { 0, 0, 0 };
        for (int k = 0; k < p->nv; k++) for (int j = 0; j < 3; j++) c[j] += p->eye[k][j] / (float)p->nv;
        float w = (c[2] * (float)P[11] + (float)P[15]) / 4096;
        if (!(w > 0.01f) || !(c[2] < 0)) continue;
        float x = c[0] * (float)P[0] / 4096 / w * 128, y = c[1] * (float)P[5] / 4096 / w * 96 + 8;       /* from the hero's place, in DS pixels */
        double k = exp(-(double)(x * x + y * y) / (2 * 22 * 22)) * (p->mode == 2 ? 6 : 1);
        s += k / -c[2]; n += k;
    }
    return n > 1e-3 ? (float)(n / s) : 0;
}
int smooth_hero_there(int bank, const int32_t P[16]) {
    const Bank* b = &g_bank[bank & 1]; int here = 0, all = 0;
    for (int i = 0; i < b->n; i++) {
        const Pol* p = &b->p[i];
        if (!p->persp || !p->seen || p->mode != 2) continue;
        float c[3] = { 0, 0, 0 };
        for (int k = 0; k < p->nv; k++) for (int j = 0; j < 3; j++) c[j] += p->eye[k][j] / (float)p->nv;
        float w = (c[2] * (float)P[11] + (float)P[15]) / 4096;
        if (!(w > 0.01f)) continue;
        float x = c[0] * (float)P[0] / 4096 / w * 128, y = c[1] * (float)P[5] / 4096 / w * 96 + 8;
        all++; here += x * x / (14 * 14) + y * y / (26 * 26) < 1;
    }
    return here >= 4 ? 1 : all >= 4 ? 0 : -1;
}
typedef struct { uint32_t key; float col[3], avg[4]; int32_t roll; uint8_t used, kind, blue, rolls, seen, other; int next, wait, last; } Fire;   /* kind: 1 a lamp, 2 a flame */
#define FIRES 1024
static Fire g_fire[FIRES]; static int g_nfire, g_fturn;
static void fire_look(const Pol* p, Fire* e) {
    int n = 0, warm = 0, bright = 0, orange = 0, dark = 0, all = 0, format = (int)(p->tex >> 26 & 7), named = format && smooth_fire_name && smooth_fire_name(p->tex);
    float sum[3] = { 0, 0, 0 }, lum = 0, vc[3], top = 0;
    for (int c = 0; c < 3; c++) { vc[c] = 0; for (int k = 0; k < p->nv; k++) vc[c] += p->at[k][c]; if (vc[c] > top) top = vc[c]; }
    for (int c = 0; c < 3; c++) vc[c] = top > 0 ? vc[c] / top : 1;     /* its tint, not its dimness: the game darkens everything at night */
    e->kind = 0; e->blue = 0; memset(e->avg, 0, sizeof e->avg);
    int blue = 0;
    if (!format && !(top > 20.0f * p->nv)) return;
    for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) {
        float s = ((float)x + 0.5f) / 16, t = ((float)y + 0.5f) / 16, uv[2], c3[3] = { vc[0], vc[1], vc[2] };
        if (p->nv == 3 && s + t > 1) continue;
        all++;
        if (format) {
            for (int c = 0; c < 2; c++) uv[c] = p->nv == 3 ? p->at[0][3 + c] * (1 - s - t) + p->at[1][3 + c] * s + p->at[2][3 + c] * t
                                      : (p->at[0][3 + c] * (1 - s) + p->at[1][3 + c] * s) * (1 - t) + (p->at[3][3 + c] * (1 - s) + p->at[2][3 + c] * s) * t;
            uint16_t col = 0; uint8_t al = 0;
            smooth_texel(p->tex, p->pal, (int)floorf(uv[0] * 16), (int)floorf(uv[1] * 16), &col, &al);
            if (al < 4) continue;
            for (int c = 0; c < 3; c++) c3[c] *= (float)(col >> 5 * c & 31) / 31;
        }
        float r = c3[0], g = c3[1], b = c3[2], l = r * 0.30f + g * 0.55f + b * 0.15f;
        n++; lum += l; for (int c = 0; c < 3; c++) sum[c] += c3[c];
        warm += (r > 0.62f && r >= g - 0.02f && g >= b - 0.02f && r - b > 0.22f && l > 0.40f) || l > 0.88f;
        blue += (b > r + 0.10f && b >= g - 0.07f && b > 0.22f) || (l > 0.80f && b >= r - 0.03f);      /* (with its foam) */
        bright += l > 0.72f; orange += r > 0.75f && g < 0.72f && r - b > 0.4f; dark += l < 0.30f;
    }
    if (!n) return;
    for (int c = 0; c < 3; c++) e->avg[c] = sum[c] / (float)n;
    e->avg[3] = (float)n / (float)all;
    e->blue = format && blue * 100 >= n * 80 && e->avg[2] > e->avg[0] + 0.10f && n * 100 >= all * 90;
    if (n < 8) return;
    lum /= (float)n;
    float wide = (sum[0] - sum[2]) / (float)n;                  /* how warm it is altogether */
    if (named && lum > 0.35f) e->kind = 2;
    else if (format && warm * 100 >= n * 82 && bright * 100 >= n * 18 && orange * 100 >= n * 10 && dark * 100 <= n * 4 && n * 100 <= all * 92) e->kind = 2;
    else if (warm * 100 >= n * 88 && lum > 0.72f && wide > 0.24f) e->kind = 1;
    float m = fmaxf(sum[0], fmaxf(sum[1], sum[2]));
    e->col[0] = 1; e->col[1] = fminf(0.85f, fmaxf(0.50f, sum[1] / m)); e->col[2] = fminf(0.62f, fmaxf(0.18f, sum[2] / m));
}
/* Looked at again: a texture can be away for a moment while the game moves others in. What was seen before stays until two looks
 * in a row say the same other thing, so no light goes off and on. */
static void fire_again(const Pol* p, Fire* e) {
    Fire was = *e; fire_look(p, e);
    if (!(was.avg[3] > 0)) return;                              /* the first time */
    if (!(e->avg[3] > 0)) { *e = was; return; }                 /* nothing there now */
    if (e->kind == was.kind && e->blue == was.blue) { e->other = 0; return; }
    int now = 1 + e->kind * 2 + e->blue;
    if (was.other == now) { e->other = 0; return; }
    *e = was; e->other = (uint8_t)now; e->wait = 15;
}
static Fire* fire_of(const Pol* p, int* looks) {
    float top = 0; uint32_t h = mix(mix(0x811C9DC5u, p->tex), p->pal);
    for (int j = 0; j < 3; j++) top = fmaxf(top, p->at[0][j]);
    for (int j = 0; j < 3; j++) h = mix(h, top > 0 ? (uint32_t)(int)(p->at[0][j] / top * 8) : 8);
    int at = (int)(h % FIRES);                                  /* by its texture alone: a flame's picture may run across it */
    for (int t = 0; t < 64; t++, at = (at + 1) % FIRES) {
        if (g_fire[at].used && g_fire[at].key != h) continue;
        Fire* e = &g_fire[at];
        if (!e->used) { memset(e, 0, sizeof *e); e->used = 1; e->key = h; e->wait = 15; e->next = g_fturn; g_nfire++; }
        e->last = g_fturn;
        if (g_fturn >= e->next && *looks < 150) { fire_again(p, e); (*looks)++; e->next = g_fturn + e->wait; if (e->wait < 480) e->wait *= 2; }
        return e;
    }
    return NULL;
}
static void fires_turn(void) { g_fturn++; if (g_nfire > FIRES * 3 / 4) FORGET(Fire, g_fire, FIRES, g_nfire, g_fturn); }
int (*smooth_water_name)(uint32_t);
int smooth_water_look(int bank, int outside) {
    Bank* b = &g_bank[bank & 1]; int looks = 0, n = 0;
    if (!smooth_texel) return 0;
    fires_turn();
    for (int i = 0; i < b->n; i++) {
        Pol* p = &b->p[i]; p->water = 0;
        if (!p->persp || p->mode == 2 || !p->seen || !(p->tex >> 26 & 7)) continue;
        float u[3], v[3], f[3];
        for (int j = 0; j < 3; j++) { u[j] = p->eye[p->nv - 2][j] - p->eye[0][j]; v[j] = p->eye[p->nv - 1][j] - p->eye[p->nv == 4 ? 1 : 0][j]; }
        f[0] = u[1] * v[2] - u[2] * v[1]; f[1] = u[2] * v[0] - u[0] * v[2]; f[2] = u[0] * v[1] - u[1] * v[0];
        float l = sqrtf(dot(f, f) * dot(p->up, p->up));
        if (!(l > 0) || fabsf(dot(f, p->up)) < 0.94f * l) continue;      /* level, within 20 degrees */
        Fire* e = fire_of(p, &looks);
        if (!e) continue;
        if (e->seen && p->roll != e->roll) { if (e->rolls < 200) e->rolls++; }      /* (a texture that runs along: twice is enough to tell) */
        e->roll = p->roll; e->seen = 1;
        int named = smooth_water_name && smooth_water_name(p->tex);
        if (named || (e->blue && (outside || e->rolls >= 2 || p->alpha < 31))) { p->water = 1; n++; }
    }
    return n;
}
int smooth_is_water(int bank, int id) { const Bank* b = &g_bank[bank & 1]; return id >= 1 && id <= b->n && b->p[id - 1].water; }
int smooth_tint(int bank, int id, float c[4]) {
    const Bank* b = &g_bank[bank & 1]; static int looks, turn;
    if (id < 1 || id > b->n || !smooth_texel) return 0;
    if (turn != g_fturn) { turn = g_fturn; looks = 0; }
    const Pol* p = &b->p[id - 1]; const Fire* e = fire_of(p, &looks); float top = 0;
    if (!e) return 0;
    for (int j = 0; j < 3; j++) { float m = 0; for (int k = 0; k < p->nv; k++) m += p->at[k][j]; top = fmaxf(top, m / (float)p->nv / 31); }
    for (int j = 0; j < 3; j++) c[j] = e->avg[j] * fminf(top, 1);
    c[3] = e->avg[3] * (float)p->alpha / 31;
    return c[3] > 0;
}
/* How bright the scene is by itself, 0 to 1: its scenery's own colours, each by the room it takes up in the picture. */
float smooth_bright(int bank) {
    const Bank* b = &g_bank[bank & 1]; double sum = 0, all = 0, whole = 0; int looks = 0;
    if (!smooth_texel) return -1;
    for (int i = 0; i < b->n; i++) {
        const Pol* p = &b->p[i];
        if (!p->persp || p->mode == 2 || !p->seen || p->alpha < 16) continue;
        float u[3], v[3], f[3], c[3] = { 0, 0, 0 }; double at = 0;
        for (int j = 0; j < 3; j++) { u[j] = p->eye[p->nv - 2][j] - p->eye[0][j]; v[j] = p->eye[p->nv - 1][j] - p->eye[p->nv == 4 ? 1 : 0][j]; }
        for (int k = 0; k < p->nv; k++) for (int j = 0; j < 3; j++) c[j] += p->eye[k][j] / (float)p->nv;
        f[0] = u[1] * v[2] - u[2] * v[1]; f[1] = u[2] * v[0] - u[0] * v[2]; f[2] = u[0] * v[1] - u[1] * v[0];
        float r = sqrtf(dot(c, c)); if (!(r > 0)) continue;
        double k = fabs((double)dot(f, c)) / ((double)r * r * r); if (!(k > 0)) continue;
        if (k > 1) k = 1;                                       /* (one that runs past the eye) */
        whole += k;
        const Fire* e = fire_of(p, &looks); if (!e || !(e->avg[3] > 0)) continue;       /* (its texture not there yet) */
        float top[3] = { 0, 0, 0 };
        for (int j = 0; j < 3; j++) { for (int q = 0; q < p->nv; q++) top[j] += p->at[q][j] / (31.0f * (float)p->nv); }
        at = fmax(top[0], fmax(top[1], top[2]));
        all += k; sum += k * fmin(at, 1) * (e->avg[0] * 0.30 + e->avg[1] * 0.55 + e->avg[2] * 0.15);
    }
    return all > whole * 0.7 ? (float)(sum / all) : -1;
}
static int crosses(const float* o, const float* d, const float* a, const float* b, const float* c) {   /* the way from o along d (0 to 1) through a triangle (Moller-Trumbore) */
    float e1[3], e2[3], p[3], t[3], q[3];
    for (int k = 0; k < 3; k++) { e1[k] = b[k] - a[k]; e2[k] = c[k] - a[k]; t[k] = o[k] - a[k]; }
    p[0] = d[1] * e2[2] - d[2] * e2[1]; p[1] = d[2] * e2[0] - d[0] * e2[2]; p[2] = d[0] * e2[1] - d[1] * e2[0];
    float det = dot(e1, p); if (fabsf(det) < 1e-12f) return 0;
    float u = dot(t, p) / det; if (u < 0 || u > 1) return 0;
    q[0] = t[1] * e1[2] - t[2] * e1[1]; q[1] = t[2] * e1[0] - t[0] * e1[2]; q[2] = t[0] * e1[1] - t[1] * e1[0];
    float v = dot(d, q) / det; if (v < 0 || u + v > 1) return 0;
    float s = dot(e2, q) / det; return s > 0.02f && s < 0.97f;
}
int smooth_hides(int bank, int id, const float cam[3], const float pt[][3], int npt, float unit) {
    const Bank* b = &g_bank[bank & 1];
    if (id < 1 || id > b->n) return -1;
    const Pol* p = &b->p[id - 1];
    if (!p->persp || p->mode == 2 || p->water) return -1;
    float lu = sqrtf(dot(p->up, p->up)), hi = -1e30f, lo = 1e30f;
    if (!(lu > 0)) return -1;
    for (int k = 0; k < p->nv; k++) { float d[3] = { p->eye[k][0] - pt[0][0], p->eye[k][1] - pt[0][1], p->eye[k][2] - pt[0][2] }, h = dot(d, p->up) / lu; hi = fmaxf(hi, h); lo = fminf(lo, h); }
    if (hi < 0.06f * unit) return -1;                           /* below his head: the ground, a step, a low fence */
    if (lo < 0.05f * unit) {                                    /* a slope of the ground reaches down to him: it stays */
        float u[3], v[3], f[3];
        for (int j = 0; j < 3; j++) { u[j] = p->eye[1][j] - p->eye[0][j]; v[j] = p->eye[p->nv - 1][j] - p->eye[0][j]; }
        f[0] = u[1] * v[2] - u[2] * v[1]; f[1] = u[2] * v[0] - u[0] * v[2]; f[2] = u[0] * v[1] - u[1] * v[0];
        if (fabsf(dot(f, p->up)) > 0.55f * lu * sqrtf(dot(f, f))) return -1;
    }
    if (p->nv == 4 && (p->tex >> 26 & 7)) {                      /* a person: a flat picture, its rows level with the screen's whichever way the camera turns, see-through round it. Never cut */
        float w = 0, h = 0; int level = 0;
        for (int k = 0; k < 4; k++) {
            const float *a = p->eye[k], *q = p->eye[(k + 1) & 3]; float x = fabsf(q[0] - a[0]), y = fabsf(q[1] - a[1]), z = fabsf(q[2] - a[2]);
            if (x > 0 && y < 0.03f * x && z < 0.03f * x) { level++; w = fmaxf(w, x); } else h = fmaxf(h, sqrtf(x * x + y * y + z * z));
        }
        if (level == 2 && w < 0.45f * unit && h < 0.45f * unit && smooth_texel) {
            static const float AT[5][2] = { { 0.04f, 0.04f }, { 0.96f, 0.04f }, { 0.04f, 0.96f }, { 0.96f, 0.96f }, { 0.5f, 0.55f } }; int clear[5] = { 0 };
            for (int k = 0; k < 5; k++) {
                float u = AT[k][0], v = AT[k][1], uv[2]; uint16_t col = 0; uint8_t al = 0;
                for (int c = 0; c < 2; c++) uv[c] = (p->at[0][3 + c] * (1 - u) + p->at[1][3 + c] * u) * (1 - v) + (p->at[3][3 + c] * (1 - u) + p->at[2][3 + c] * u) * v;
                smooth_texel(p->tex, p->pal, (int)floorf(uv[0] * 16), (int)floorf(uv[1] * 16), &col, &al); clear[k] = al < 4;
            }
            if (clear[0] + clear[1] + clear[2] + clear[3] >= 2 && !clear[4]) return -1;
        }
    }
    int n = 0;
    for (int i = 0; i < npt; i++) {
        float d[3] = { pt[i][0] - cam[0], pt[i][1] - cam[1], pt[i][2] - cam[2] };
        n += crosses(cam, d, p->eye[0], p->eye[1], p->eye[2]) || (p->nv == 4 && crosses(cam, d, p->eye[0], p->eye[2], p->eye[3]));
    }
    return n;
}
int smooth_lamps(int bank, SmLamp* out, int max, float biggest) {
    const Bank* b = &g_bank[bank & 1]; int no = 0, looks = 0; static struct { uint32_t tex; float a[3], wide; } of[96]; if (max > 96) max = 96;
    if (!smooth_texel) return 0;
    fires_turn();
    for (int i = 0; i < b->n; i++) {
        const Pol* p = &b->p[i];
        if (!p->persp || p->mode == 2 || !p->seen) continue;
        float c[3] = { 0, 0, 0 }, r = 0;
        for (int k = 0; k < p->nv; k++) for (int j = 0; j < 3; j++) c[j] += p->eye[k][j] / (float)p->nv;
        for (int k = 0; k < p->nv; k++) { float d[3] = { p->eye[k][0] - c[0], p->eye[k][1] - c[1], p->eye[k][2] - c[2] }; r = fmaxf(r, dot(d, d)); }
        r = sqrtf(r);
        if (!(r > 0) || r > biggest) continue;
        Fire* e = fire_of(p, &looks);
        if (!e || !e->kind) continue;
        if (e->kind == 1) {                                     /* not a bright floor, path or roof */
            float u[3], v[3], f[3];
            for (int j = 0; j < 3; j++) { u[j] = p->eye[1][j] - p->eye[0][j]; v[j] = p->eye[2][j] - p->eye[0][j]; }
            f[0] = u[1] * v[2] - u[2] * v[1]; f[1] = u[2] * v[0] - u[0] * v[2]; f[2] = u[0] * v[1] - u[1] * v[0];
            float l = sqrtf(dot(f, f) * dot(p->up, p->up));
            if (!(l > 0) || fabsf(dot(f, p->up)) > 0.7f * l) continue;
        }
        int same = -1;
        for (int k = 0; k < no; k++) { float d[3] = { out[k].c[0] - c[0], out[k].c[1] - c[1], out[k].c[2] - c[2] }, lim = 1.6f * fmaxf(out[k].size, r); if (dot(d, d) < lim * lim) { same = k; break; } }
        if (same >= 0) {                                        /* another side, or another tongue of the same */
            SmLamp* q = &out[same]; float w = r / (q->size + r) * 0.5f;
            for (int j = 0; j < 3; j++) q->c[j] += (c[j] - q->c[j]) * w;
            float t = 0; for (int j = 0; j < 3; j++) t += (c[j] - of[same].a[j]) * (c[j] - of[same].a[j]);
            of[same].wide = fmaxf(of[same].wide, sqrtf(t) + r);
            q->size = fmaxf(q->size, r); q->flame |= e->kind == 2;
        } else if (no < max) { of[no].tex = p->tex; of[no].wide = r; memcpy(of[no].a, c, sizeof c); SmLamp* q = &out[no++]; memcpy(q->c, c, sizeof c); q->size = r; memcpy(q->col, e->col, sizeof q->col); q->flame = e->kind == 2; }
    }
    /* A fire stands by itself. Pieces of the same picture side by side are a railing, a border, a gilded edge: none of them. */
    static uint8_t row[96]; int kept = 0;
    for (int i = 0; i < no; i++) {
        row[i] = of[i].wide > out[i].size * 2.2f;
        for (int k = 0; k < no && !row[i]; k++) if (k != i && of[k].tex == of[i].tex) {
            float d[3] = { out[k].c[0] - out[i].c[0], out[k].c[1] - out[i].c[1], out[k].c[2] - out[i].c[2] }, lim = 3.2f * fmaxf(out[k].size, out[i].size);
            if (dot(d, d) < lim * lim) row[i] = 1;
        }
    }
    for (int i = 0; i < no; i++) if (!row[i]) { out[i].tex = of[i].tex; if (kept != i) { SmLamp t = out[i]; out[kept] = t; } kept++; }
    return kept;
}
int smooth_windows(int bank, SmWindow* out, int max, float middle[3], int fresh) {
    Bank* b = &g_bank[bank & 1];
    static struct { const Pol* p; Pane* e; float area; } wall[POLYS]; int nw = 0, looks = 0, made = 0;
    double mid[3] = { 0, 0, 0 }, total = 0, lum = 0, looked = 0; int n = 0;
    if (fresh) { memset(g_pane, 0, sizeof g_pane); g_npane = 0; } else if (g_npane > PANES * 3 / 4) FORGET(Pane, g_pane, PANES, g_npane, g_turn);
    if (!smooth_texel) return 0;
    g_turn++;
    for (int i = 0; i < PANES; i++) g_pane[i].seen = 0;
    for (int i = 0; i < b->n; i++) {
        const Pol* p = &b->p[i];
        if (!p->persp || p->mode == 2 || !p->seen) continue;
        float a[3], c[3], f[3];
        for (int k = 0; k < 3; k++) { a[k] = p->eye[p->nv - 1][k] - p->eye[0][k]; c[k] = p->eye[p->nv - 2][k] - p->eye[0][k]; if (p->nv == 4) { a[k] = p->eye[3][k] - p->eye[1][k]; } }
        f[0] = a[1] * c[2] - a[2] * c[1]; f[1] = a[2] * c[0] - a[0] * c[2]; f[2] = a[0] * c[1] - a[1] * c[0];
        float area = sqrtf(dot(f, f)) * 0.5f, lu = sqrtf(dot(p->up, p->up));
        for (int k = 0; k < 3; k++) mid[k] += p->eye[0][k];
        n++;
        if (!(area > 0) || !(lu > 0) || fabsf(dot(f, p->up)) > 0.35f * 2 * area * lu || !(p->tex >> 26 & 7)) continue;
        uint32_t h = mix(mix(0x811C9DC5u, p->tex), p->pal);
        for (int k = 0; k < p->nv; k++) h = mix(mix(h, (uint32_t)(int)(p->at[k][3] * 16)), (uint32_t)(int)(p->at[k][4] * 16));
        int at = (int)(h % PANES); Pane* e = NULL;
        for (int t = 0; t < 64; t++, at = (at + 1) % PANES) {
            if (g_pane[at].used && g_pane[at].key != h) continue;
            e = &g_pane[at];
            if (!e->used) {
                if (made >= 40 && g_turn > 60) { e = NULL; break; }   /* (water runs over its polygons: a new piece of picture each time) */
                e->used = 1; e->key = h; e->wait = 15; e->next = g_turn; g_npane++; made++;
            }
            e->last = g_turn;
            if (g_turn >= e->next && looks < 150) { Pane was = *e; pane_look(p, e); if (was.lum > 0 && !(e->lum > 0)) *e = was; looks++; e->next = g_turn + e->wait; if (e->wait < 480) e->wait *= 2; }
            break;
        }
        if (!e) continue;
        total += area; lum += area * e->lum; looked++;
        if (e->kind) { wall[nw].p = p; wall[nw].e = e; wall[nw++].area = area; }
    }
    for (int k = 0; k < 3; k++) middle[k] = n ? (float)(mid[k] / n) : 0;
    float room = total > 0 ? (float)(lum / total) : 1; int no = 0;
    for (int i = 0; i < nw; i++) {
        Pane* e = wall[i].e; const Pol* p = wall[i].p;
        if ((e->kind == 2 && room > 0.55f) || ((e->kind == 2 || e->framed) && wall[i].area > total * 0.06)) continue;
        if (!e->seen) { e->seen = 1; e->w += (1 - e->w) * 0.15f; }
        SmWindow q; float x0[3], x1[3], y0[3], y1[3], sm = (e->s0 + e->s1) / 2, tm = (e->t0 + e->t1) / 2;
        spot(p, sm, tm, q.c); spot(p, e->s0, tm, x0); spot(p, e->s1, tm, x1); spot(p, sm, e->t0, y0); spot(p, sm, e->t1, y1);
        for (int k = 0; k < 3; k++) { q.h[k] = (x1[k] - x0[k]) / 2; q.v[k] = (y1[k] - y0[k]) / 2; }
        q.w = e->w; memcpy(q.col, e->col, sizeof q.col);
        float size = sqrtf(dot(q.h, q.h) * dot(q.v, q.v)); int same = -1, small = -1; float least = 1e30f;
        if (!(size > 0)) continue;
        for (int k = 0; k < no; k++) {
            float d[3] = { out[k].c[0] - q.c[0], out[k].c[1] - q.c[1], out[k].c[2] - q.c[2] }, sz = sqrtf(dot(out[k].h, out[k].h) * dot(out[k].v, out[k].v));
            if (dot(d, d) < 0.25f * fminf(size, sz)) same = k;
            if (sz < least) { least = sz; small = k; }
        }
        if (same >= 0) continue;
        if (no < max) out[no++] = q; else if (size > least) out[small] = q;
    }
    return no;
}
void smooth_redo(int bank) { g_bank[bank & 1].ready = 0; }
void smooth_stats(int bank, int out[6]) {
    const Bank* b = &g_bank[bank & 1];
    memset(out, 0, 6 * sizeof *out);
    out[0] = b->n; out[5] = b->nproj;
    for (int i = 0; i < b->n; i++) { const Pol* p = &b->p[i]; out[1] += p->persp; out[2] += p->scene && p->bulge > 0; out[3] += p->curves && !p->scene; out[4] += p->mode == 2; }
}
int smooth_up(int bank, float up[3]) {
    const Bank* b = &g_bank[bank & 1];
    float c[8][3]; int n[8], nc = 0, best = -1;
    for (int i = 0; i < b->n; i++) {
        const Pol* p = &b->p[i];
        float l = sqrtf(p->up[0] * p->up[0] + p->up[1] * p->up[1] + p->up[2] * p->up[2]);
        if (!p->persp || !(l > 0)) continue;
        int k = 0;
        for (; k < nc; k++) if ((c[k][0] * p->up[0] + c[k][1] * p->up[1] + c[k][2] * p->up[2]) / l > 0.995f) break;
        if (k == nc) { if (nc == 8) continue; for (int j = 0; j < 3; j++) c[k][j] = p->up[j] / l; n[nc++] = 0; }
        n[k]++;
    }
    for (int k = 0; k < nc; k++) if (best < 0 || n[k] > n[best]) best = k;
    if (best < 0) return 0;
    memcpy(up, c[best], 12);
    return 1;
}
int smooth_view(int bank, float m[16], float vp[4]) {
    const Bank* b = &g_bank[bank & 1];
    static int count[PROJS]; int best = -1;
    memset(count, 0, sizeof count);
    for (int i = 0; i < b->n; i++) if (b->p[i].persp) { int k = b->p[i].proj; count[k]++; if (best < 0 || count[k] > count[best]) best = k; }
    if (best < 0) return 0;
    memcpy(m, b->proj[best].m, sizeof b->proj[best].m); memcpy(vp, b->proj[best].vp, sizeof b->proj[best].vp);
    return 1;
}

void smooth_prepare(int bank) {
    Bank* b = &g_bank[bank & 1];
    if (b->ready) return;
    b->ready = 1; b->npts = 0;
    for (int i = 0; i < b->n; i++) {
        Pol* p = &b->p[i];
        p->bulge = 0;
        p->scene = (uint8_t)(g_smooth_scenery && p->seen && !p->any && p->mode != 2);
        p->curves = (uint8_t)(p->scene || (g_smooth_models && p->seen && (p->sent || p->mode == 2)));
    }
    if (!g_smooth_models && !g_smooth_scenery) return;          /* (noted for the shading only) */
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
        memcpy(p->f, f, sizeof f); unit(p->f);
        for (int k = 0; k < p->nv; k++) {
            Point* q = &b->pts[p->pt[k] = point_at(b, p->eye[k])];
            if (p->scene) q->scene = 1; else q->model = 1;
            for (int c = 0; c < 3; c++) q->g[c] += f[c];
            q->gsum += area;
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
        if (!q->used || !(q->sum > 0) || (q->sent && l < q->sum * 0.9f)) q->hard = 1;
        else for (int c = 0; c < 3; c++) q->n[c] /= l;
        /* and what is pointed stays pointed, whatever normals came with it: the tip of a spear, the edge of a blade, a horn.
         * There the faces look away from each other (a square limb's edge is at 0.71, a blade's at 0.35, a tip's near 0) */
        q->soft = q->hard || !(q->gsum > 0) ? 0 : ramp(sqrtf(dot(q->g, q->g)) / q->gsum, 0.45f, 0.65f);
        q->blade = 1;
        if (q->scene) {                                         /* worked out by area: a six-sided trunk still counts as round */
            if (q->hard || q->model) q->soft = 0;
            else q->soft = ramp(l / q->sum, 0.80f, 0.86f);
        }
    }
    /* a blade or a spear's head as a whole: the faces that end in something sharp are left alone (thin things would otherwise
     * sink in, and show their other side through) */
    for (int i = 0; i < b->n; i++) {
        const Pol* p = &b->p[i];
        float s = 1;
        for (int k = 0; k < p->nv; k++) { const Point* q = &b->pts[p->pt[k]]; if (q->gsum > 0) s = fminf(s, ramp(sqrtf(dot(q->g, q->g)) / q->gsum, 0.3f, 0.5f)); }
        for (int k = 0; k < p->nv; k++) { Point* q = &b->pts[p->pt[k]]; q->blade = fminf(q->blade, s); }
    }
    for (int i = 0; i < b->npts; i++) b->pts[i].soft *= b->pts[i].blade;
    if (g_smooth_scenery) scenery(b);
    for (int i = 0; i < b->npts; i++) b->pts[i].hard = b->pts[i].soft <= 0;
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
    for (int c = 0; c < 3; c++) move[c] -= w * d * q->soft * q->n[c];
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
    if (p->scene && level > 3) level = 3;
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
