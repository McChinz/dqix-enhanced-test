#ifndef PIVOT_H
#define PIVOT_H
#include <stdint.h>
/* The right stick leans the camera a little, round the hero, while it is held (pivot.c). */
extern int g_pivot;                       /* 0 off, 1 slight, 2 more */
extern int g_pivot_flip;                  /* up and down the other way round */
extern float g_pivot_dist;                /* how far away the hero is, in the picture's w (gl_render.c: focus_of); 0: not known */
void pivot_step(int turn);                /* a new list of polygons begins. turn: the game is turning its camera, 1 right (R), -1 left (L) */
void pivot_apply(int32_t proj[16]);       /* a projection was loaded: with the lean in it */
int  pivot_on(void);                      /* leaning at all */
#endif
