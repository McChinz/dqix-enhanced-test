/* The free camera. Round: the game's own camera, which L, R and the right stick turn (input.c stick_camera). It stops a
 * little to each side; the two checks that stop it (one on the world map, one in towns and dungeons) are taken out while
 * this is on: the known "turn the camera all the way round" code (cheats/codes/free-camera-rotation.txt), put in only
 * where the ROM has exactly the instructions it is meant for, so walking, sprites and what is drawn all go by it.
 * Up and down: the game has nothing of the kind, so the tilt goes into the projection the scene is drawn with, round the
 * hero, after the game's camera. The game knows nothing of it. It stays where it is left; a battle or a scene with a camera
 * of its own gets the game's view.
 * Not in a session: the DS's box test answers for the tilted view, and every PC has to get the same answers. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nds.h"
#include "pivot.h"
#include "place.h"

#ifdef DQIX_MOBILE
int g_freecam = 1;
#else
int g_freecam = 0;
#endif
int g_freecam_flip;
float g_pivot_dist;
extern int g_fe_rstick_x, g_fe_rstick_y;
int input_free(void);                     /* input.c: the hero is free to walk */
int session_running(void);
int gpu3d_camera(int32_t* pos, int32_t* proj);
void research_taint(const char* why);
#define DEAD 9000.0f
#define DEG 0.01745329f
#define LOWEST 13.0f                      /* degrees down from level: lower, and the camera is in the ground */
#define HIGHEST 64.0f                     /* higher, and the people, who are flat pictures, look squashed */

static float g_pitch, g_speed, g_up[3] = { 0, 1, 0 };          /* the tilt, how fast it moves; the world's up as the eye has it, by the game's camera */
static int32_t g_base[16]; static int g_have_base;

int pivot_on(void) { return fabsf(g_pitch) > 0.0004f; }
int pivot_play(void) {
    static int test = -2;                                      /* tests: DQIX_PLACE is somewhere to walk, unless DQIX_SCENE=1 */
    if (test == -2) test = getenv("DQIX_SCENE") ? !atoi(getenv("DQIX_SCENE")) : getenv("DQIX_PLACE") ? 1 : -1;
    return test >= 0 ? test : input_free();
}
void pivot_reset(void) { g_pitch = g_speed = 0; }
const int32_t* pivot_base(void) { return g_have_base ? g_base : NULL; }

/* The game's two limits, out or in. What is there decides (a snapshot may bring either). */
static void limits(int off) {
    static const uint32_t W[4][3] = { { 0x020A21E0u, 0, 0xE1A00000u }, { 0x020A21E8u, 0x11A08007u, 0xE1A00000u },
                                      { 0x020A2358u, 0, 0xEA000002u }, { 0x020A23C8u, 0xB1A06000u, 0xE1A00000u } };
    static uint32_t was[4];                                    /* (two of them have no published original: kept from the ROM as found) */
    uint8_t* at[4]; uint32_t now[4];
    for (int i = 0; i < 4; i++) { at[i] = g_main_ram + (usa_main(W[i][0]) - 0x02000000u); memcpy(&now[i], at[i], 4); }
    int plain = now[1] == W[1][1] && now[3] == W[3][1], open = 1;
    for (int i = 0; i < 4; i++) open &= now[i] == W[i][2];
    if (plain) { was[0] = now[0]; was[2] = now[2]; was[1] = W[1][1]; was[3] = W[3][1]; }
    if (off && plain) { for (int i = 0; i < 4; i++) memcpy(at[i], &W[i][2], 4); research_taint("the free camera was used"); }
    else if (!off && open && was[1]) for (int i = 0; i < 4; i++) memcpy(at[i], &was[i], 4);
}

void pivot_step(void) {
    static uint64_t was;
    uint64_t gone = g_frame - was; was = g_frame;
    if (gone > 8) gone = 8;
    int32_t m[16], p[16]; static float held;                   /* how steeply the game's camera looked when the hero was last free */
    int on = g_freecam && !session_running();
    limits(on);
    if (gpu3d_camera(m, p)) {
        float u[3], l = 0;
        for (int k = 0; k < 3; k++) { u[k] = (float)m[4 + k]; l += u[k] * u[k]; }
        if (l > 0) { l = sqrtf(l); if (u[1] / l > 0.1f) for (int k = 0; k < 3; k++) g_up[k] = u[k] / l; }
    }
    static int test = -1; static float ty;
    if (test < 0) { const char* e = getenv("DQIX_PIVOT"); test = e && sscanf(e, "%f", &ty) == 1; }      /* tests: tilted by so many degrees */
    if (test) { g_pitch = ty * DEG; return; }
    int walks = input_free(); float want = 0, now = asinf(fminf(1, fmaxf(-1, g_up[2])));
    if (on && walks) {
        float y = (float)g_fe_rstick_y, a = fabsf(y);
        if (a >= DEAD && a > 0.4f * fabsf((float)g_fe_rstick_x)) { want = fminf(1, (a - DEAD) / (32767 - DEAD)); if (y < 0) want = -want; }   /* (a push to the side doesn't tilt) */
        if (g_freecam_flip) want = -want;
        held = now;
    }
    /* talking or in a menu it stays; a battle, or a scene that moves the camera itself, gets the game's view back */
    int stay = on && (walks || (!place_now()->battle && fabsf(now - held) < 0.03f));
    if (!stay) { g_speed = 0; g_pitch *= powf(0.88f, (float)gone); if (!pivot_on()) g_pitch = 0; return; }
    g_speed += (want * 1.1f * DEG - g_speed) * (1 - powf(0.80f, (float)gone));   /* up to 66 degrees a second, eased */
    if (!want && fabsf(g_speed) < 0.02f * DEG) g_speed = 0;
    g_pitch += g_speed * (float)gone;                           /* stick up: lower, looking up */
    float low = fminf(0, LOWEST * DEG - now), high = fmaxf(0, HIGHEST * DEG - now);
    if (g_pitch < low) g_pitch = low;
    if (g_pitch > high) g_pitch = high;
}

void pivot_eye(float cam[3], float hero[3]) {
    float d = g_pivot_dist, pw = -(float)g_base[11] / 4096, py = (float)g_base[5] / 4096, cy = g_have_base ? -0.083f * d * pw / py : 0, c = cosf(g_pitch), s = sinf(g_pitch);
    hero[0] = 0; hero[1] = cy; hero[2] = -d;
    /* the tilt undone for the eye's own place: (0 - hero) turned back, and the hero added */
    cam[0] = 0; cam[1] = cy + (-cy * c + d * s); cam[2] = -d + (cy * s + d * c);
}

void pivot_apply(int32_t proj[16]) {
    float pw = -(float)proj[11] / 4096, py = (float)proj[5] / 4096, d = g_pivot_dist;
    if (!(pw > 0.01f) || !(py > 0.01f)) return;                 /* (only a view in perspective, down the eye's -z) */
    memcpy(g_base, proj, sizeof g_base); g_have_base = 1;
    if (!pivot_on() || !(d > 0)) return;
    float cy = -0.083f * d * pw / py, c = cosf(g_pitch), s = sinf(g_pitch);      /* the hero, as the eye has him: (0, cy, -d) */
    double q[4][3] = { { 1, 0, 0 }, { 0, c, s }, { 0, -s, c }, { 0, cy - (cy * c + d * s), -d - (cy * s - d * c) } }, r[16];
    for (int i = 0; i < 4; i++) for (int k = 0; k < 4; k++)
        r[4 * i + k] = q[i][0] * proj[k] + q[i][1] * proj[4 + k] + q[i][2] * proj[8 + k] + (i == 3 ? proj[12 + k] : 0);
    for (int i = 0; i < 16; i++) proj[i] = (int32_t)lrint(r[i]);
}
