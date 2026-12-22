/* What the ROM itself says: whether it is a hack made for a DS with 8 MB of memory.
 *
 * The ARM9 program carries a list of the blocks its start-up code copies to where they run
 * (ITCM and DTCM in the original game). Water's Edition adds blocks between 0x02400000 and
 * 0x027E0000, where a DS with 4 MB only has a mirror of its memory: they need the 8 MB. */
#include <stdlib.h>
#include <string.h>
#include "nds.h"

static uint32_t rd32(const uint8_t* p) { uint32_t v; memcpy(&v, p, 4); return v; }

/* The DS's backwards LZ (overlays, the ARM9 program). Size when unpacked; 0: not packed. */
uint32_t rom_blz_size(const uint8_t* in, uint32_t n) {
    if (n < 8) return 0;
    uint32_t extra = rd32(in + n - 4);
    if (!extra || extra > (32u << 20)) return 0;
    return n + extra;
}
int rom_blz_unpack(const uint8_t* in, uint32_t n, uint8_t* out, uint32_t outn) {
    if (n < 8 || rom_blz_size(in, n) != outn) return 0;
    uint32_t h = rd32(in + n - 8), enc = h & 0xFFFFFF, hdr = h >> 24;
    if (enc > n || hdr < 8 || hdr > enc) return 0;
    memcpy(out, in, n);
    uint32_t src = n - hdr, stop = n - enc, dst = outn;
    while (src > stop) {
        uint32_t flags = in[--src];
        for (int i = 0; i < 8 && src > stop; i++, flags <<= 1) {
            if (!(flags & 0x80)) { if (dst <= stop) return 0; out[--dst] = in[--src]; continue; }
            if (src < stop + 2) return 0;
            uint32_t a = in[--src], b = in[--src];
            uint32_t len = (a >> 4) + 3, disp = (((a & 15) << 8) | b) + 3;
            while (len--) {
                if (dst <= stop) return 1;                       /* (the end may cut the last copy) */
                dst--;
                if (dst + disp >= outn) return 0;
                out[dst] = out[dst + disp];
            }
        }
    }
    return 1;
}

static int scan(void) {
    if (!g_rom || g_rom_size < 0x200) return 0;
    uint32_t off = rd32(g_rom + 0x20), load = rd32(g_rom + 0x28), size = rd32(g_rom + 0x2C);
    if (off >= g_rom_size || size > g_rom_size - off || size < 0x40) return 0;
    const uint8_t* a9 = g_rom + off;
    static const uint8_t MAGIC[8] = { 0x21, 0x06, 0xC0, 0xDE, 0xDE, 0xC0, 0x06, 0x21 };   /* "nitrocode" */
    uint32_t m = 0;
    for (uint32_t i = 0x1C; i + 8 <= size && !m; i += 4) if (!memcmp(a9 + i, MAGIC, 8)) m = i;
    if (!m) return 0;
    uint32_t al = rd32(a9 + m - 0x1C), al_end = rd32(a9 + m - 0x18), packed = rd32(a9 + m - 0x08);
    uint8_t* un = NULL; uint32_t n = size;
    if (packed) {
        uint32_t pn = packed - load;
        if (pn > size) return 0;
        n = rom_blz_size(a9, pn);
        if (!n || !(un = malloc(n)) || !rom_blz_unpack(a9, pn, un, n)) { free(un); return 0; }
        a9 = un;
    }
    int found = 0;
    for (uint32_t a = al - load, e = al_end - load; a < e && e <= n && a + 12 <= n; a += 12) {
        uint32_t dst = rd32(a9 + a);
        if (dst >= 0x02400000u && dst < 0x027E0000u) found = 1;
    }
    free(un);
    return found;
}
int rom_wants_8mb(void) {
    static int known = -1;
    if (known < 0) known = scan();
    return known;
}
int rom_is_hack(void) { return rom_wants_8mb(); }
