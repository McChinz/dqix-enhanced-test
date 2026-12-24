/* Where the player is: outdoors or in a room, by day or by night.
 * The game keeps the colours of a place for each time of day in its LightingManager (one object, at a fixed address); the
 * layout is from the decompilation (github.com/DQIX/dqix-decomp: LightingManager.h, LightingInfo.h, Zone3D.h). Everything
 * is checked before it is believed: a ROM where it is elsewhere gets the map's file name (card.c) and daylight. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nds.h"
#include "place.h"

extern char g_scene_map[32];
#define GET_INSTANCE 0x02050454u        /* LightingManager::GetInstance: ldr r0, [pc]; bx lr; its address */
#define ZONE_LIGHT   0x10Cu             /* Zone3D::lighting_ */
#define LIGHT_MODE   (0x30Cu - 8u)      /* LightingInfo::maybeMode_ */

static int in_ram(uint32_t a, uint32_t n) { return a >= 0x02000000u && a - 0x02000000u <= g_main_ram_size - n; }
static uint32_t r32(uint32_t a) { uint32_t v = 0; if (in_ram(a, 4)) memcpy(&v, g_main_ram + (a - 0x02000000u), 4); return v; }
static uint16_t r16(uint32_t a) { uint16_t v = 0; if (in_ram(a, 2)) memcpy(&v, g_main_ram + (a - 0x02000000u), 2); return v; }
static float rf(uint32_t a) { uint32_t v = r32(a); float f; memcpy(&f, &v, 4); return f; }

/* ---------------------------------------------------------------- the player's own word on a place */
static struct { char map[8]; uint8_t inside; } g_own[256];
static int g_nown = -1;
static void own_load(void) {
    g_nown = 0;
    FILE* f = fopen("places.txt", "r");
    if (!f) return;
    char line[100], how[16], map[16];
    while (fgets(line, sizeof line, f) && g_nown < 256)
        if (line[0] != '#' && sscanf(line, "%15s %15s", how, map) == 2 && strlen(map) < 8 && (!strcmp(how, "inside") || !strcmp(how, "outside"))) {
            strcpy(g_own[g_nown].map, map); g_own[g_nown++].inside = how[0] == 'i';
        }
    fclose(f);
}
static int own_find(const char* map) { if (g_nown < 0) own_load(); for (int i = 0; i < g_nown; i++) if (!strcmp(g_own[i].map, map)) return i; return -1; }

/* ---------------------------------------------------------------- the map's name: F02 a field, C01 / M03 a town, M03M04 a
 * room or a floor of it, D04 a dungeon, B01M13 / Z02M01 a battlefield */
static int is_town(const char* m) { return strchr("CMSX", m[0]) && m[0] && !strchr(m + 1, 'M'); }
static int is_open_part(const char* m) {                     /* parts with a second M that are under the open sky */
    static const char* const OPEN[] = { "S01M01", "C02M01", "X05M04", "M01M12" };
    for (size_t i = 0; i < sizeof OPEN / sizeof *OPEN; i++) if (!strcmp(m, OPEN[i])) return 1;
    return 0;
}
static int is_name(const char* m) {
    size_t n = strlen(m);
    if (n < 3 || n > 6 || m[0] < 'A' || m[0] > 'Z') return 0;
    for (size_t i = 1; i < n; i++) if (!((m[i] >= '0' && m[i] <= '9') || (m[i] >= 'A' && m[i] <= 'Z'))) return 0;
    return 1;
}

/* ---------------------------------------------------------------- the textures' names (Nitro's TEX0 blocks, where the game
 * keeps them): a window is often called one. Their addresses count from the block's own place in texture memory. */
#define WIN_MAX 64
static uint32_t g_win[WIN_MAX], g_fire[WIN_MAX], g_water[WIN_MAX]; static int g_nwin, g_nfire, g_nwater;
#define TEX_KEY(p) ((p) & 0x3FF0FFFFu)       /* address, size, format */
static int says_window(const char* n) {
    static const char* const W[] = { "mado", "window", "garasu", "glass", "wind0", "_win", "win_", "win0", "sutend", "stain" };
    for (size_t i = 0; i < sizeof W / sizeof *W; i++) if (strstr(n, W[i])) return 1;
    return 0;
}
static int says_fire(const char* n) {
    static const char* const W[] = { "fire", "flame", "honoo", "taima", "torch", "lamp", "lantern", "candle", "rousoku", "kagari", "danro", "akari" };
    for (size_t i = 0; i < sizeof W / sizeof *W; i++) if (strstr(n, W[i])) return 1;
    return 0;
}
static int says_water(const char* n) {
    static const char* const W[] = { "mizu", "water", "umi0", "umi_", "_umi", "kawa", "taki", "nami", "sea0", "sea_", "_sea", "wave", "river", "lake" };
    for (size_t i = 0; i < sizeof W / sizeof *W; i++) if (strstr(n, W[i])) return !strstr(n, "kawara");      /* (roof tiles) */
    return 0;
}
static void names_scan(const Place* p, int say) {
    g_nwin = g_nfire = g_nwater = 0;
    int blocks = 0, names = 0; char line[1000]; int l = 0; line[0] = 0;
    for (uint32_t o = 0; o + 0x40 <= g_main_ram_size; o += 4) {
        const uint8_t* b = g_main_ram + o;
        if (b[0] != 'T' || b[1] != 'E' || b[2] != 'X' || b[3] != '0') continue;
        uint32_t base = 0x02000000u + o, size = r32(base + 4), key = r32(base + 8), dict = base + r16(base + 14);
        if (size < 0x40 || size > 0x200000 || r16(base + 14) < 0x3C || !in_ram(base, size)) continue;
        uint32_t n = in_ram(dict, 8) ? g_main_ram[dict + 1 - 0x02000000u] : 0, ent = dict + r16(dict + 6);
        uint32_t unit = r16(ent), nm = ent + r16(ent + 2);
        if (!n || unit < 8 || unit > 16 || ent <= dict || nm != ent + 4 + n * unit - 0 || !in_ram(nm, n * 16)) continue;
        blocks++;
        for (uint32_t i = 0; i < n; i++) {
            char s[17]; memcpy(s, g_main_ram + (nm + i * 16 - 0x02000000u), 16); s[16] = 0;
            int ok = s[0] != 0;
            for (char* c = s; *c; c++) { if (*c < 33 || *c > 126) ok = 0; if (*c >= 'A' && *c <= 'Z') *c = (char)(*c + 32); }
            if (!ok) continue;
            names++;
            if (l < 900) l += snprintf(line + l, sizeof line - (size_t)l, " %s", s);
            uint32_t par = r32(ent + 4 + i * unit);
            uint32_t k = TEX_KEY((par & ~0xFFFFu) | ((par + key) & 0xFFFFu));
            if (says_window(s) && g_nwin < WIN_MAX) g_win[g_nwin++] = k;
            else if (says_fire(s) && g_nfire < WIN_MAX) g_fire[g_nfire++] = k;
            else if (says_water(s) && g_nwater < WIN_MAX) g_water[g_nwater++] = k;
        }
    }
    if (say) fprintf(stderr, "place %s: %d texture blocks, %d names, %d windows, %d fires, %d waters:%s\n", p->map, blocks, names, g_nwin, g_nfire, g_nwater, line);
}
int place_window_texture(uint32_t texparam) { uint32_t k = TEX_KEY(texparam); for (int i = 0; i < g_nwin; i++) if (g_win[i] == k) return 1; return 0; }

int place_water_texture(uint32_t texparam) { uint32_t k = TEX_KEY(texparam); for (int i = 0; i < g_nwater; i++) if (g_water[i] == k) return 1; return 0; }
int place_fire_texture(uint32_t texparam) { uint32_t k = TEX_KEY(texparam); for (int i = 0; i < g_nfire; i++) if (g_fire[i] == k) return 1; return 0; }

/* ---------------------------------------------------------------- */
static Place g_now = { 0, 0, TOD_DAY, 0, 0, 0, "" };
static void look(Place* p) {
    memset(p, 0, sizeof *p); p->time = TOD_DAY;
    uint32_t get = usa_main(GET_INSTANCE), lm = r32(get + 8), zone = 0;
    if (r32(get) == 0xE59F0000u && r32(get + 4) == 0xE12FFF1Eu && in_ram(lm, 0x9C)) zone = r32(lm);
    uint32_t mode = zone && in_ram(zone, 0x420) ? r32(zone + ZONE_LIGHT + LIGHT_MODE) : 0, tod = r32(lm + 0x98);
    float timer = rf(lm + 0x94);
    if ((mode == 1 || mode == 2) && tod < 4 && timer >= 0 && timer < 100000.0f) {
        p->known = 1; p->mode = (int)mode; p->time = (int)tod;
        uint32_t info = r32(zone + 8);
        if (in_ram(info, 13)) { memcpy(p->map, g_main_ram + (info + 5 - 0x02000000u), 7); p->map[7] = 0; }
    }
    if (!is_name(p->map)) { p->map[0] = 0; if (is_name(g_scene_map)) snprintf(p->map, sizeof p->map, "%.7s", g_scene_map); }
    char k = p->map[0];
    p->battle = k == 'B' || k == 'Z';
    int sky = 0;
    if (mode == 1 && p->known) {
        uint32_t li = zone + ZONE_LIGHT; int same = 1;
        for (int i = 1; i < 4; i++) for (uint32_t c = 0xC4; c >= 0x8C; c -= 0x0E) if (r16(li + c + (uint32_t)i * 2) != r16(li + c)) same = 0;
        for (int i = 0; i < 12; i++) if (r32(li + 12u * (uint32_t)(i / 3) + 4u * (uint32_t)(i % 3)) != r32(li + 4u * (uint32_t)(i % 3))) same = 0;
        p->timeless = same;
        uint16_t c = r16(li + 0x8C + 2 * TOD_DAY); int r = c & 31, b = (c >> 10) & 31;
        sky = b >= 10 && b >= r;                              /* what shows past its edges by day: a sky, or the dark round a room */
    }
    p->inside = mode == 2 || k == 'F' || !k ? 0 : is_town(p->map) || is_open_part(p->map) ? 0 : !sky;
}
const Place* place_now(void) {
    static uint64_t at = ~0ull; static char seen[8] = "?"; static int scans; static uint64_t next; static Place last;
    if (at == g_frame) return &g_now;
    at = g_frame;
    Place p; look(&p);
    if (p.battle && last.map[0]) { p.inside = last.inside; p.timeless = last.timeless; }   /* a battle is where it was met */
    int own = own_find(p.battle && last.map[0] ? last.map : p.map);
    if (own >= 0) p.inside = g_own[own].inside;
    static int test = -1, tin, tt, tb;
    if (test < 0) { const char* e = getenv("DQIX_PLACE"); test = e && sscanf(e, "%d,%d,%d", &tin, &tt, &tb) >= 2; }   /* tests: inside, time, battle */
    if (test) { p.inside = tin; p.time = tt & 3; p.battle = tb & 1; if (tb & 2) p.timeless = 1; }
    if (!p.battle) last = p;
    if (strcmp(seen, p.map)) { snprintf(seen, sizeof seen, "%s", p.map); scans = 0; next = g_frame + 30; g_nwin = g_nfire = g_nwater = 0; }
    if (scans < 3 && g_frame >= next) { names_scan(&p, scans == 1); scans++; next = g_frame + 90; }
    g_now = p;
    return &g_now;
}
int place_override(void) { int i = own_find(g_now.map); return i < 0 ? 0 : g_own[i].inside ? 2 : 1; }
void place_set_override(int how) {
    if (!g_now.map[0]) return;
    int i = own_find(g_now.map);
    if (i < 0 && how && g_nown < 256) { i = g_nown++; strcpy(g_own[i].map, g_now.map); }
    if (i >= 0) { if (how) g_own[i].inside = how == 2; else g_own[i] = g_own[--g_nown]; }
    FILE* f = fopen("places.txt", "w");
    if (!f) return;
    fprintf(f, "# The HD-2D look: places you said are inside (light from the windows) or outside (sun and moon)\n");
    for (int k = 0; k < g_nown; k++) fprintf(f, "%s %s\n", g_own[k].inside ? "inside" : "outside", g_own[k].map);
    fclose(f);
    g_now.inside = how ? how == 2 : g_now.inside;
}
