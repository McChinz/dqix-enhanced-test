/* Smooth models (runtime/smooth3d.c): closed low-polygon shapes must stay closed. Every edge of every small triangle has to
 * be another's edge the other way round, to the last bit; and a box's corners must not move. Then the time it takes. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "smooth3d.h"

typedef struct { float a[4], b[4]; } Edge;
static int cmp(const void* x, const void* y) { return memcmp(x, y, sizeof(Edge)); }
static const int32_t PROJ[16] = { 5530, 0, 0, 0, 0, 7373, 0, 0, 0, 0, -4378, -4096, 0, 0, -8474, 0 };
static const uint32_t VP[6] = { 0, 0, 255, 0, 256, 192 };
static float rnd(void) { return (float)rand() / (float)RAND_MAX; }

static SmCorner corner(const float* m, const float* p, const float* n, int sent) {
    SmCorner c; memset(&c, 0, sizeof c); c.sent = sent;
    for (int k = 0; k < 3; k++) { c.eye[k] = p[0] * m[k] + p[1] * m[3 + k] + p[2] * m[6 + k] + m[9 + k]; c.n[k] = 512 * (n[0] * m[k] + n[1] * m[3 + k] + n[2] * m[6 + k]); }
    return c;
}
/* one polygon of scenery (no normals) or of a model */
static int poly(const float* m, float p[][3], int nv, const float (*n)[3]) {
    static const float Z[3] = { 0, 0, 0 };
    SmCorner c[4];
    for (int k = 0; k < nv; k++) { c[k] = corner(m, p[k], n ? n[k] : Z, n != NULL); for (int j = 0; j < 3; j++) c[k].up[j] = m[3 + j]; }
    return smooth_note(1, c, nv, 0x1F0080, PROJ, VP);
}
/* how far polygon id goes from its own plane, in units of its model */
static float bulge(int id, const float* m, float p[][3]) {
    static SmVtx v[SMOOTH_MAX_VTX];
    int n = smooth_polygon(1, id, 4, 171, 43, v);
    float e[3][3], f[3], most = 0;
    for (int k = 0; k < 3; k++) for (int j = 0; j < 3; j++) e[k][j] = p[k][0] * m[j] + p[k][1] * m[3 + j] + p[k][2] * m[6 + j] + m[9 + j];
    for (int j = 0; j < 3; j++) { e[1][j] -= e[0][j]; e[2][j] -= e[0][j]; }
    f[0] = e[1][1] * e[2][2] - e[1][2] * e[2][1]; f[1] = e[1][2] * e[2][0] - e[1][0] * e[2][2]; f[2] = e[1][0] * e[2][1] - e[1][1] * e[2][0];
    float l = sqrtf(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
    for (int i = 0; i < n; i++) {                               /* back from clip space (see VP, PROJ and triangle()) */
        float W = v[i].pos[3], x = (((v[i].pos[0] + W) * 171 - 43 * W) / 128 - W) / (5530 / 4096.f), y = v[i].pos[1] / (7373 / 4096.f), z = -W;
        float d = fabsf((x - e[0][0]) * f[0] + (y - e[0][1]) * f[1] + (z - e[0][2]) * f[2]) / l;
        if (d > most) most = d;
    }
    return most;
}
static int check(const char* what, float got, float lo, float hi) {
    int good = got >= lo && got <= hi;
    printf("%s %s: %.4f\n", good ? "ok  " : "FAIL", what, got);
    return !good;
}
/* a pillar of n sides on a floor; a window on side 0, off by that much (0: none) */
static float pillar(const float* m, int n, float window, float* floor_, float* next) {
    float s[16][4][3], fl[4][3] = { { -3, 0, -3 }, { -3, 0, 3 }, { 3, 0, 3 }, { 3, 0, -3 } }; int id[16], idf;
    smooth_clear(1);
    idf = poly(m, fl, 4, NULL);
    for (int i = 0; i < n; i++) {
        for (int k = 0; k < 4; k++) { float a = 6.2831853f * (float)((i + (k == 1 || k == 2)) % n) / (float)n; s[i][k][0] = cosf(a); s[i][k][1] = k < 2 ? 3 : 0; s[i][k][2] = sinf(a); }
        id[i] = poly(m, s[i], 4, NULL);
    }
    if (window > 0) {
        float w[4][3], c = cosf(3.14159265f / (float)n), a = 3.14159265f / (float)n;
        for (int k = 0; k < 4; k++) { float t = (k == 1 || k == 2 ? .15f : -.15f), r = c + window; w[k][0] = r * cosf(a) - t * sinf(a); w[k][1] = k < 2 ? 2 : 1; w[k][2] = r * sinf(a) + t * cosf(a); }
        poly(m, w, 4, NULL);
    }
    smooth_prepare(1);
    if (floor_) *floor_ = bulge(idf, m, fl);
    if (next) *next = bulge(id[n / 2], m, s[n / 2]);
    return bulge(id[0], m, s[0]);
}
static int scenery(void) {
    int bad = 0;
    float ca = cosf(.5f), sa = sinf(.5f), m[12] = { 1, 0, 0, 0, ca, sa, 0, -sa, ca, .3f, -.5f, -9 }, fl, next;
    bad += check("scenery: an eight-sided pillar gets round", pillar(m, 8, 0, &fl, &next), .03f, .09f);
    bad += check("scenery: ...the ground under it stays flat", fl, 0, .0005f);
    bad += check("scenery: a six-sided one too", pillar(m, 6, 0, &fl, &next), .05f, .14f);
    bad += check("scenery: a square one stays square", pillar(m, 4, 0, &fl, &next), 0, .0005f);
    bad += check("scenery: a wall with a window on it stays behind it", pillar(m, 8, .01f, &fl, &next), 0, .01f);
    bad += check("scenery: ...and the far side is still round", next, .03f, .09f);
    /* a spear's head: six sides to a point, whose one normal points along it */
    smooth_clear(1);
    float p[6][3][3]; int id[6]; float most = 0;
    for (int i = 0; i < 6; i++) {
        float n[3][3] = { { 0, 1, 0 } };
        for (int k = 0; k < 3; k++) { float a = 6.2831853f * (float)((i + (k == 1)) % 6) / 6; p[i][k][0] = k ? .2f * cosf(a) : 0; p[i][k][1] = k ? 0 : 1; p[i][k][2] = k ? .2f * sinf(a) : 0;
            if (k) { n[k][0] = cosf(a); n[k][1] = .2f; n[k][2] = sinf(a); } }
        id[i] = poly(m, p[i], 3, (const float (*)[3])n);
    }
    smooth_prepare(1);
    for (int i = 0; i < 6; i++) most = fmaxf(most, bulge(id[i], m, p[i]));
    bad += check("a spear's head stays as it is", most, 0, .0005f);
    return bad;
}
/* a lumpy ball of n x m quads (triangles at its ends as quads with a corner twice), its corners listed from a random one */
static int ball(int n, int m, int sent, int mixed, const float* mt) {
    int count = 0;
    for (int j = 0; j < m; j++) for (int i = 0; i < n; i++) {
        SmCorner c[4]; int s = rand() % 4;
        for (int k = 0; k < 4; k++) {
            int a = (i + (k == 1 || k == 2)) % n, b = j + (k >= 2);
            float t = 3.14159265f * (float)b / (float)m, f = 6.2831853f * (float)a / (float)n;
            if (b == 0 || b == m) f = 0;
            float r = b == 0 || b == m ? 1 : 1 + .2f * sinf((float)(a * 7 + b * 3));
            float d[3] = { sinf(t) * cosf(f), cosf(t), sinf(t) * sinf(f) }, p[3] = { r * d[0], r * d[1], r * d[2] };
            c[(k + s) % 4] = corner(mt, p, d, sent);
        }
        uint32_t attr = mixed && (i + j) % 5 == 0 ? 0x1F0080 : sent ? 0x1F0081 : 0x1F00A0;   /* mixed: scenery without normals joins in */
        if (mixed && attr == 0x1F0080) for (int k = 0; k < 4; k++) c[k].sent = 0;
        if (smooth_note(0, c, 4, attr, PROJ, VP)) count++;
    }
    return count;
}
int main(void) {
    g_smooth_models = g_smooth_scenery = 1;
    int odd = scenery();
    static SmVtx v[SMOOTH_MAX_VTX]; static Edge e[2000000];
    int bad = 0; long tris = 0;
    for (int t = 0; t < 400; t++) {
        float a = rnd() * 6.3f, b = rnd() * 6.3f, ca = cosf(a), sa = sinf(a), cb = cosf(b), sb = sinf(b);
        float mt[12] = { cb, sa * sb, -ca * sb, 0, ca, sa, sb, -sa * cb, ca * cb, rnd() * 4 - 2, rnd() * 3 - 1.5f, -2.5f - rnd() * 6 };
        smooth_clear(0);
        int n = ball(3 + rand() % 8, 2 + rand() % 6, t & 1, t % 3 == 2, mt), ne = 0;
        smooth_prepare(0);
        for (int i = 1; i <= n; i++) {
            int nv = smooth_polygon(0, i, 4, 171, 43, v);
            if (!nv) nv = smooth_polygon(0, i, 1, 171, 43, v);      /* drawn as it is: its own edges */
            for (int k = 0; k < nv; k += 3) for (int q = 0; q < 3; q++) {
                Edge x; memcpy(x.a, v[k + q].pos, 16); memcpy(x.b, v[k + (q + 1) % 3].pos, 16);
                if (memcmp(x.a, x.b, 16)) e[ne++] = x;
            }
            tris += nv / 3;
        }
        if (t % 3 == 2) continue;                               /* (mixed ones: only that nothing breaks; open where the scenery is) */
        qsort(e, (size_t)ne, sizeof *e, cmp);
        for (int i = 0; i < ne; i++) { Edge r; memcpy(r.a, e[i].b, 16); memcpy(r.b, e[i].a, 16); if (!bsearch(&r, e, (size_t)ne, sizeof *e, cmp)) { if (!bad) printf("shape %d: an open edge\n", t); bad++; } }
    }
    printf("%s closed shapes stay closed (%ld small triangles, %d open edges)\n", bad ? "FAIL" : "ok  ", tris, bad);
    /* a box */
    smooth_clear(1); int curved = 0;
    float id[12] = { 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, -6 };
    for (int ax = 0; ax < 3; ax++) for (int s = -1; s <= 1; s += 2) {
        SmCorner c[4]; float n[3] = { 0 }; n[ax] = (float)s; static const int U[4] = { -1, 1, 1, -1 }, V[4] = { -1, -1, 1, 1 };
        for (int k = 0; k < 4; k++) { float p[3]; p[ax] = (float)s; p[(ax + 1) % 3] = (float)(U[k] * s); p[(ax + 2) % 3] = (float)V[k]; c[k] = corner(id, p, n, 1); }
        smooth_note(1, c, 4, 0x1F0081, PROJ, VP);
    }
    smooth_prepare(1);
    for (int i = 1; i <= 6; i++) curved += smooth_polygon(1, i, 4, 171, 43, v) != 0;
    printf("%s a box stays a box\n", curved ? "FAIL" : "ok  ");
    /* the time: as many polygons as the DS can show, twice that sent */
    struct timespec t0, t1; clock_gettime(CLOCK_MONOTONIC, &t0);
    for (int r = 0; r < 100; r++) {
        smooth_clear(0); int n = 0;
        for (int k = 0; k < 40; k++) { id[9] = (float)k; n += ball(10, 10, 1, 0, id); }
        smooth_prepare(0);
        for (int i = 1; i <= n / 2; i++) smooth_polygon(0, i, 4, 171, 43, v);
    }
    clock_gettime(CLOCK_MONOTONIC, &t1);
    printf("     %.2f ms a frame at the DS's limit of 2048 polygons\n", ((double)(t1.tv_sec - t0.tv_sec) * 1e3 + (double)(t1.tv_nsec - t0.tv_nsec) / 1e6) / 100);
    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (int r = 0; r < 100; r++) {                             /* the same of scenery: 170 pillars of 12 sides */
        smooth_clear(0); int n = 0;
        for (int k = 0; k < 340; k++) for (int i = 0; i < 12; i++) {
            SmCorner c[4]; float q[4][3], none[3] = { 0, 0, 0 };
            for (int j = 0; j < 4; j++) { float a = 6.2831853f * (float)((i + (j == 1 || j == 2)) % 12) / 12; q[j][0] = .4f * cosf(a) + (float)(k % 18); q[j][1] = j < 2; q[j][2] = .4f * sinf(a) - (float)(k / 18); }
            id[9] = -9;
            for (int j = 0; j < 4; j++) { c[j] = corner(id, q[j], none, 0); c[j].up[1] = 1; }
            n += smooth_note(0, c, 4, 0x1F0080, PROJ, VP) != 0;
        }
        smooth_prepare(0);
        for (int i = 1; i <= n / 2; i++) smooth_polygon(0, i, 3, 171, 43, v);
    }
    clock_gettime(CLOCK_MONOTONIC, &t1);
    printf("     %.2f ms a frame of the same in scenery\n", ((double)(t1.tv_sec - t0.tv_sec) * 1e3 + (double)(t1.tv_nsec - t0.tv_nsec) / 1e6) / 100);
    return bad || curved || odd;
}
