/* place.c against a made-up memory: does it tell a field, a town, a room, a cave and a battle apart, and the hour? */
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "nds.h"
#include "place.h"
uint8_t g_main_ram[MAIN_RAM_MAX]; uint32_t g_main_ram_size = 4u << 20; uint64_t g_frame = 1; char g_scene_map[32];
char* rt_getenv(const char* n) { (void)n; return NULL; }
static uint8_t rom[16] = "xxxxxxxxxxxxYDQE"; uint8_t* g_rom = rom; size_t g_rom_size = 16;
#define AT(a) (g_main_ram + ((a) - 0x02000000u))
static void w32(uint32_t a, uint32_t v) { memcpy(AT(a), &v, 4); }
static void w16(uint32_t a, uint32_t v) { memcpy(AT(a), &v, 2); }
static int bad;
/* sky: the colour past the map's edges by day; same: at every hour */
static void set(const char* map, int mode, int tod, uint32_t sky, int same) {
    uint32_t lm = 0x02107930, zone = 0x02200000, info = 0x02210000, get = usa_main(0x02050454); float t = 100;
    memset(g_main_ram, 0, g_main_ram_size);
    w32(get, 0xE59F0000); w32(get + 4, 0xE12FFF1E); w32(get + 8, lm);
    w32(lm, zone); memcpy(AT(lm + 0x94), &t, 4); w32(lm + 0x98, (uint32_t)tod);
    w32(zone + 8, info); memcpy(AT(info + 5), map, strlen(map) + 1);
    w32(zone + 0x410, (uint32_t)mode);
    for (int i = 0; i < 4; i++) { w16(zone + 0x10C + 0x8C + (uint32_t)i * 2, i == 2 || same ? sky : 0); w16(zone + 0x10C + 0xC4 + (uint32_t)i * 2, same ? 0x7FFF : 0x4210u + (uint32_t)i); }
    g_frame++;
}
static void want(const char* what, int known, int inside, int time, int timeless) {
    const Place* p = place_now();
    int ok = p->known == known && p->inside == inside && p->time == time && p->timeless == timeless;
    printf("%s %s: %s, time %d\n", ok ? "ok  " : "FAIL", what, p->inside ? "inside" : "outside", p->time); bad |= !ok;
}
int main(void) {
    char dir[] = "/tmp/placeXXXXXX"; if (!mkdtemp(dir) || chdir(dir)) return 1;
    for (int eur = 0; eur < 2; eur++) {
        rom[15] = eur ? 'P' : 'E';
        set("F02", 2, 0, 0, 0); want("place: a field by night", 1, 0, TOD_NIGHT, 0);
        set("M03", 1, 3, 0, 0); want("place: a town in the evening", 1, 0, TOD_EVENING, 0);
        set("M03M04", 1, 2, 0, 0); want("place: a house in it by day", 1, 1, TOD_DAY, 0);
        set("X01M01", 1, 1, 25 << 10 | 18 << 5 | 9, 0); want("place: a part of a place under a morning sky", 1, 0, TOD_MORNING, 0);
        set("D04M02", 1, 2, 0, 1); want("place: a cave", 1, 1, TOD_DAY, 1);
        set("B01M13", 2, 2, 0, 0); want("place: a battle in the cave", 1, 1, TOD_DAY, 1);
        set("F02", 2, 2, 0, 0); want("place: the field again", 1, 0, TOD_DAY, 0);
        set("B01M13", 2, 2, 0, 0); want("place: a battle there", 1, 0, TOD_DAY, 0);
    }
    set("M03M04", 1, 2, 0, 0); place_now(); place_set_override(1); g_frame++; want("place: a room the player calls outdoors", 1, 0, TOD_DAY, 0);
    bad |= place_override() != 1; place_set_override(0); g_frame++; want("place: ...and takes back", 1, 1, TOD_DAY, 0);
    memset(g_main_ram, 0xFF, g_main_ram_size); strcpy(g_scene_map, "D07M01"); g_frame++; want("place: nothing to read: by the map's file", 0, 1, TOD_DAY, 0);
    for (uint32_t i = 0; i < g_main_ram_size; i++) g_main_ram[i] = (uint8_t)(i * 2654435761u >> 13);
    set("M03M04", 1, 2, 0, 0);
    /* a TEX0 block with two textures */
    uint32_t b = 0x02300000; memcpy(AT(b), "TEX0", 4); w32(b + 4, 0x200); w32(b + 8, 0x0100); w16(b + 14, 0x3C);
    uint32_t d = b + 0x3C; *AT(d + 1) = 2; w16(d + 6, 8 + 12); uint32_t e = d + 20; w16(e, 8); w16(e + 2, 4 + 16);
    w32(e + 4, 3u << 26 | 0x40); w32(e + 12, 3u << 26 | 0x80); memcpy(AT(e + 20), "taimatu1", 8); memcpy(AT(e + 36), "Mado_a", 6);
    for (int i = 0; i < 200; i++) { g_frame++; place_now(); }
    int ok = place_window_texture(3u << 26 | 0x180 | 3 << 16) && !place_window_texture(3u << 26 | 0x140) && place_fire_texture(3u << 26 | 0x140) && !place_fire_texture(3u << 26 | 0x180);
    printf("%s place: the textures called a window and a torch\n", ok ? "ok  " : "FAIL"); bad |= !ok;
    return bad;
}
