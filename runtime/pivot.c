/* The right stick leans the camera: up and down tilt it, left and right swing it, a few degrees round the hero, and it
 * glides back when the stick is let go. The game knows nothing of it: the lean goes into the projection the scene is drawn
 * with, after the game's own camera, so where the hero walks and what a place allows stay as they are. (Left and right turn
 * the game's own camera too, as before: input.c stick_camera. This comes on top, and is all there is on the world map.)
 * The lean is the same for a whole list of polygons. Not in a session: the DS's box test answers for the view with the lean,
 * and every PC has to get the same answer. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nds.h"
#include "pivot.h"

#ifdef DQIX_MOBILE
int g_pivot = 1;
#else
int g_pivot = 0;
#endif
int g_pivot_flip;
float g_pivot_dist;
extern int g_fe_rstick_x, g_fe_rstick_y;
int input_free(void);                     /* input.c: the hero is free to walk */
int session_running(void);
int gpu3d_camera(int32_t* pos, int32_t* proj);
#define DEAD 7000.0f
#define DEG 0.01745329f

static float g_yaw, g_pitch, g_dist, g_up[3] = { 0, 1, 0 };   /* the lean now; the hero's distance, held while leaning; the world's up as the eye has it */
static int g_sense = 4;                   /* which way the game turns for R: learned from watching it; 4: as good as sure of "looks right" */

int pivot_on(void) { return fabsf(g_yaw) > 0.0004f || fabsf(g_pitch) > 0.0004f; }

/* v turned round the unit axis u */
static void turn3(const float* v, const float* u, float a, float out[3]) {
    float c = cosf(a), s = sinf(a), d = (u[0] * v[0] + u[1] * v[1] + u[2] * v[2]) * (1 - c);
    float x[3] = { u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0] };
    for (int k = 0; k < 3; k++) out[k] = v[k] * c + x[k] * s + u[k] * d;
}
static float stick(int v) { float m = fabsf((float)v); if (m < DEAD) return 0; m = (m - DEAD) / (32767 - DEAD); if (m > 1) m = 1; return v < 0 ? -m : m; }

void pivot_step(int turn) {
    static uint64_t was; static float side[3]; static int have;
    uint64_t gone = g_frame - was; was = g_frame;
    if (gone > 8) gone = 8;
    int32_t m[16], p[16];
    if (gpu3d_camera(m, p)) {
        float x[3], u[3], lx = 0, lu = 0;
        for (int k = 0; k < 3; k++) { x[k] = (float)m[k]; u[k] = (float)m[4 + k]; lx += x[k] * x[k]; lu += u[k] * u[k]; }
        if (lx > 0 && lu > 0) {
            lx = sqrtf(lx); lu = sqrtf(lu);
            for (int k = 0; k < 3; k++) { x[k] /= lx; u[k] /= lu; }
            if (u[1] > 0.1f) memcpy(g_up, u, sizeof u);
            /* the way the game's camera goes round for R and L, seen while it does: the swing must go with it, not against it */
            float a = u[0] * (side[1] * x[2] - side[2] * x[1]) + u[1] * (side[2] * x[0] - side[0] * x[2]) + u[2] * (side[0] * x[1] - side[1] * x[0]);
            if (have && turn && fabsf(a) > 0.004f && fabsf(a) < 0.15f) { g_sense += a * (float)turn > 0 ? 1 : -1; if (g_sense > 12) g_sense = 12; if (g_sense < -12) g_sense = -12; }
            memcpy(side, x, sizeof x); have = 1;
        }
    }
    static int test = -1; static float tx, ty;
    if (test < 0) { const char* e = getenv("DQIX_PIVOT"); test = e && sscanf(e, "%f,%f", &tx, &ty) == 2; }     /* tests: the stick held there, -1 to 1 */
    float sx = 0, sy = 0;
    if (g_pivot && !session_running() && (test || input_free())) { sx = test ? tx : stick(g_fe_rstick_x); sy = test ? ty : stick(g_fe_rstick_y); }
    if (g_pivot_flip) sy = -sy;
    float yaw = sx * (g_pivot == 2 ? 14 : 7) * DEG * (g_sense >= 0 ? 1.0f : -1.0f), pitch = sy * (g_pivot == 2 ? 18 : 9) * DEG;   /* stick up (negative): lower, looking up */
    /* never level with the ground, nor straight down: the game draws nothing there */
    float now = asinf(fminf(1, fmaxf(-1, g_up[2])));           /* how steeply the game looks down */
    float low = fminf(0, 14 * DEG - now), high = fmaxf(0, 78 * DEG - now);
    if (pitch < low) pitch = low;
    if (pitch > high) pitch = high;
    float k = 1 - powf(0.90f, (float)gone);
    g_yaw += (yaw - g_yaw) * k; g_pitch += (pitch - g_pitch) * k;
    if (!sx && fabsf(g_yaw) < 0.0006f) g_yaw = 0;
    if (!sy && fabsf(g_pitch) < 0.0006f) g_pitch = 0;
    if (!pivot_on() || !(g_dist > 0)) g_dist = g_pivot_dist;    /* (steady while it leans, or the lean would move what it is measured by) */
}

void pivot_apply(int32_t proj[16]) {
    float pw = -(float)proj[11] / 4096, py = (float)proj[5] / 4096;
    if (!pivot_on() || !(g_dist > 0) || !(pw > 0.01f) || !(py > 0.01f)) return;      /* (only a view in perspective, down the eye's -z) */
    float d = g_dist / pw, c[3] = { 0, -0.083f * g_dist / py, -d };                  /* the hero, as the eye has him */
    static const float X[3] = { 1, 0, 0 };
    double q[4][3], r[16];
    for (int i = 0; i < 3; i++) {
        float e[3] = { i == 0, i == 1, i == 2 }, a[3], b[3];
        turn3(e, g_up, g_yaw, a); turn3(a, X, g_pitch, b);
        for (int k = 0; k < 3; k++) q[i][k] = b[k];
    }
    for (int k = 0; k < 3; k++) q[3][k] = c[k] - (c[0] * q[0][k] + c[1] * q[1][k] + c[2] * q[2][k]);
    for (int i = 0; i < 4; i++) for (int k = 0; k < 4; k++)
        r[4 * i + k] = q[i][0] * proj[k] + q[i][1] * proj[4 + k] + q[i][2] * proj[8 + k] + (i == 3 ? proj[12 + k] : 0);
    for (int i = 0; i < 16; i++) proj[i] = (int32_t)lrint(r[i]);
}
