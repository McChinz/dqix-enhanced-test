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
    return bad || curved;
}
