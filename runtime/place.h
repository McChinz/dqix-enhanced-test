#ifndef PLACE_H
#define PLACE_H
/* Where the player is and what time it is there, read from the game's own lighting (place.c). For the HD-2D look. */
enum { TOD_NIGHT, TOD_MORNING, TOD_DAY, TOD_EVENING };       /* the game's own order */
typedef struct {
    int known;          /* the game's lighting could be read (else: from the map's file name, and by day) */
    int inside;         /* a room, a cave */
    int time;           /* TOD_* */
    int timeless;       /* its colours are the same at every hour: underground, most likely */
    int battle;
    int mode;           /* the game's: 1 towns, buildings, caves; 2 fields and battlefields */
    char map[8];
} Place;
const Place* place_now(void);
int  place_override(void);             /* this place, by the player's own choice: 0 none, 1 outside, 2 inside */
void place_set_override(int how);      /* ...kept in places.txt */
/* The names of the textures in memory that say "window": is this one of them? (by TEXIMAGE_PARAM) */
int  place_window_texture(uint32_t texparam);
int  place_water_texture(uint32_t texparam);       /* ...or "water", "sea" */
int  place_fire_texture(uint32_t texparam);        /* ...or that say "fire", "lamp" */
#endif
