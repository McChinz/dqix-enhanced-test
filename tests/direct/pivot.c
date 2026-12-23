/* pivot.c: the hero stays where he is on the picture, it glides back to nothing, goes the way the game's camera goes, and keeps out of sessions. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "nds.h"
#include "pivot.h"
uint64_t g_frame = 1; int g_fe_rstick_x, g_fe_rstick_y;
static int walk = 1, session; static float game;                /* the game's own camera: turned so far */
char* rt_getenv(const char* n) { (void)n; return NULL; }
int input_free(void) { return walk; }
int session_running(void) { return session; }
int gpu3d_camera(int32_t* pos, int32_t* proj) {
    float c = cosf(game), s = sinf(game), cp = cosf(.6f), sp = sinf(.6f), m[9] = { c, s * sp, -s * cp, 0, cp, sp, s, -c * sp, c * cp };
    memset(pos, 0, 64); memset(proj, 0, 64);
    for (int r = 0; r < 3; r++) for (int k = 0; k < 3; k++) pos[4 * r + k] = (int32_t)(m[3 * r + k] * 4096);
    return 1;
}
static const int32_t P[16] = { 5530, 0, 0, 0, 0, 7373, 0, 0, 0, 0, -4138, -4096, 0, 0, -8234, 0 };
static void run(int n, int turn, float by) { for (int i = 0; i < n; i++) { g_frame += 2; game += by; pivot_step(turn); } }
static void see(const int32_t* m, const float* e, float* x, float* y) {
    float c[4]; for (int k = 0; k < 4; k++) c[k] = e[0] * m[k] + e[1] * m[4 + k] + e[2] * m[8 + k] + m[12 + k];
    *x = c[0] / c[3]; *y = c[1] / c[3];
}
static int bad;
static void ok(const char* what, int good) { printf("%s pivot: %s\n", good ? "ok  " : "FAIL", what); bad |= !good; }
int main(void) {
    g_pivot = 1; g_pivot_dist = 10;
    int32_t m[16]; float x, y, x0, y0, far[3] = { 0, 2, -30 }, hero[3] = { 0, -0.083f * 10 / 1.8f, -10 };
    run(5, 0, 0); memcpy(m, P, 64); pivot_apply(m); ok("nothing without the stick", !memcmp(m, P, 64));
    see(P, far, &x0, &y0);
    g_fe_rstick_y = -32767; run(60, 0, 0); memcpy(m, P, 64); pivot_apply(m); see(m, far, &x, &y); ok("stick up: looks up, the distance comes down", y < y0 - 0.05f);
    float hx, hy; see(P, hero, &hx, &hy); see(m, hero, &x, &y); ok("the hero stays put", fabsf(x - hx) < 0.004f && fabsf(y - hy) < 0.004f);
    g_fe_rstick_y = 0; run(120, 0, 0); memcpy(m, P, 64); pivot_apply(m); ok("let go: back to exactly the game's view", !memcmp(m, P, 64));
    g_fe_rstick_x = 32767; run(60, 1, 0); memcpy(m, P, 64); pivot_apply(m); see(m, far, &x, &y); ok("stick right: the distance goes left", x < x0 - 0.03f);
    see(m, hero, &x, &y); ok("...and the hero stays put", fabsf(x - hx) < 0.004f && fabsf(y - hy) < 0.004f);
    run(40, 1, -0.02f); run(60, 1, 0); memcpy(m, P, 64); pivot_apply(m); see(m, far, &x, &y); float one = x;
    run(40, 1, 0.02f); run(60, 1, 0); memcpy(m, P, 64); pivot_apply(m); see(m, far, &x, &y); ok("it goes round the way the game does", (one - x0) * (x - x0) < 0);
    walk = 0; run(150, 0, 0); memcpy(m, P, 64); pivot_apply(m); ok("not in a battle or a menu", !memcmp(m, P, 64));
    walk = session = 1; run(60, 0, 0); memcpy(m, P, 64); pivot_apply(m); ok("not in a session", !memcmp(m, P, 64));
    int32_t flat[16] = { 4096, 0, 0, 0, 0, 4096, 0, 0, 0, 0, -4096, 0, 0, 0, 0, 4096 }, keep[16]; session = 0; run(60, 0, 0); memcpy(keep, flat, 64); pivot_apply(flat); ok("flat pictures (windows, text) stay", !memcmp(keep, flat, 64));
    return bad;
}
