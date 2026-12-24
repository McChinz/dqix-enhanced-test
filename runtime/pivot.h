#ifndef PIVOT_H
#define PIVOT_H
#include <stdint.h>
/* The free camera: the right stick takes it all the way round the hero, and up and down (pivot.c). */
extern int g_freecam;                     /* the setting */
extern int g_freecam_flip;                /* up and down the other way round */
extern float g_pivot_dist;                /* how far from the camera the hero is, in the eye's space (gl_render.c); 0: not known */
void pivot_step(void);                    /* a new list of polygons begins */
void pivot_apply(int32_t proj[16]);       /* a projection was loaded: tilted */
const int32_t* pivot_base(void);          /* ...what it was before (the game's own view); NULL: none in perspective yet */
void pivot_reset(void);                   /* back to the game's own height */
void pivot_eye(float cam[3], float hero[3]);   /* the camera and the hero in the space of the game's own view */
int  pivot_play(void);                    /* the hero is free to walk: no talk, no menu, no scene */
int  pivot_on(void);                      /* tilted at all */
#endif
