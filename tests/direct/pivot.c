/* pivot.c: the free camera's tilt keeps the hero in place, stays where it is left and within bounds, and gives way to battles,
 * scenes and sessions; the game's limits go out and come back exactly, and only where they are what they should be. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "nds.h"
#include "pivot.h"
#include "place.h"
uint8_t g_main_ram[MAIN_RAM_MAX]; uint32_t g_main_ram_size = 4u << 20;
uint64_t g_frame = 1; int g_fe_rstick_x, g_fe_rstick_y;
static uint8_t rom[16] = "xxxxxxxxxxxxYDQE"; uint8_t* g_rom = rom; size_t g_rom_size = 16;
static int walk = 1, session; static float down = .6f; static Place place;
char* rt_getenv(const char* n) { (void)n; return NULL; }
int input_free(void) { return walk; }
int session_running(void) { return session; }
void research_taint(const char* w) { (void)w; }
const Place* place_now(void) { return &place; }
int gpu3d_camera(int32_t* pos, int32_t* proj) {
    memset(pos, 0, 64); memset(proj, 0, 64);
    pos[0] = 4096; pos[5] = (int32_t)(cosf(down) * 4096); pos[6] = (int32_t)(sinf(down) * 4096); pos[9] = -pos[6]; pos[10] = pos[5];
    return 1;
}
static const int32_t P[16] = { 5530, 0, 0, 0, 0, 7373, 0, 0, 0, 0, -4138, -4096, 0, 0, -8234, 0 };
static int32_t m[16];
static void run(int n) { for (int i = 0; i < n; i++) { g_frame += 2; pivot_step(); } memcpy(m, P, 64); pivot_apply(m); }
static float see(const int32_t* q, const float* e) { float c[4]; for (int k = 0; k < 4; k++) c[k] = e[0] * q[k] + e[1] * q[4 + k] + e[2] * q[8 + k] + q[12 + k]; return c[1] / c[3]; }
static int bad;
static void ok(const char* what, int good) { printf("%s free camera: %s\n", good ? "ok  " : "FAIL", what); bad |= !good; }
static uint32_t at(uint32_t a) { uint32_t v; memcpy(&v, g_main_ram + (usa_main(a) - 0x02000000u), 4); return v; }
static void put(uint32_t a, uint32_t v) { memcpy(g_main_ram + (usa_main(a) - 0x02000000u), &v, 4); }
static void game(void) { put(0x020A21E0, 0x01234567); put(0x020A21E8, 0x11A08007); put(0x020A2358, 0x89ABCDEF); put(0x020A23C8, 0xB1A06000); }
static int limits_in(void) { return at(0x020A21E0) == 0x01234567 && at(0x020A21E8) == 0x11A08007 && at(0x020A2358) == 0x89ABCDEF && at(0x020A23C8) == 0xB1A06000; }
static int limits_out(void) { return at(0x020A21E0) == 0xE1A00000 && at(0x020A21E8) == 0xE1A00000 && at(0x020A2358) == 0xEA000002 && at(0x020A23C8) == 0xE1A00000; }
int main(void) {
    float far[3] = { 0, 2, -30 }, hero[3] = { 0, -0.083f * 10 / 1.8f, -10 }, y0 = see(P, far), h = see(P, hero);
    g_freecam = 1; g_pivot_dist = 10;
    for (int eur = 0; eur < 2; eur++) {
        rom[15] = eur ? 'P' : 'E'; memset(g_main_ram, 0, sizeof g_main_ram); game();
        run(3); ok("the game's limits go out", limits_out());
        session = 1; run(1); ok("...and come back for a session", limits_in()); session = 0;
        g_freecam = 0; run(1); ok("...and stay in when it is off", limits_in()); g_freecam = 1;
        put(0x020A21E8, 0x12345678); run(2); ok("another program is left alone", at(0x020A21E8) == 0x12345678 && at(0x020A2358) == 0x89ABCDEF); game();
    }
    run(3); ok("nothing without the stick", !memcmp(m, P, 64));
    g_fe_rstick_y = -32767; run(12); g_fe_rstick_y = 0; run(30);
    float y1 = see(m, far); ok("stick up: lower, looking up", y1 < y0 - 0.05f); ok("the hero stays put", fabsf(see(m, hero) - h) < 0.004f);
    run(200); ok("it stays where it is left", fabsf(see(m, far) - y1) < 0.002f);
    walk = 0; run(100); ok("...also while talking", fabsf(see(m, far) - y1) < 0.002f);
    down = .9f; run(100); ok("a scene with a camera of its own: the game's view", !memcmp(m, P, 64)); down = .6f; walk = 1;
    g_fe_rstick_y = 32767; run(400); g_fe_rstick_y = 0; run(60); ok("the hero stays put from above", fabsf(see(m, hero) - h) < 0.004f);
    ok("not over the top", see(m, (float[3]){ 0, -0.5f, -14 }) > h);
    walk = 0; place.battle = 1; run(100); ok("a battle: the game's view", !memcmp(m, P, 64)); walk = 1; place.battle = 0;
    g_fe_rstick_x = 32767; g_fe_rstick_y = 9500; run(60); ok("a push to the side doesn't tilt", !memcmp(m, P, 64));
    int32_t flat[16] = { 4096, 0, 0, 0, 0, 4096, 0, 0, 0, 0, -4096, 0, 0, 0, 0, 4096 }, keep[16];
    g_fe_rstick_x = 0; g_fe_rstick_y = -32767; run(12); memcpy(keep, flat, 64); pivot_apply(flat); ok("flat pictures (windows, text) stay", !memcmp(keep, flat, 64) && memcmp(m, P, 64));
    return bad;
}
