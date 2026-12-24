/* Smooth models (Enhanced; Mods > McChinz Mods): the DS's low-polygon models drawn rounder.
 *
 * The geometry engine notes every polygon as the game sent it (before culling and clipping): its corners in the space
 * the lighting works in, and the normals sent with them. Each triangle is then drawn as many small ones, curved by the
 * normals at its corners (Phong tessellation, Boubekeur and Alexa 2008): outlines and folds get round, and textures and
 * colours stay where they were. The game itself never sees it.
 *
 * No holes: what happens along an edge depends only on its two end points, and each point has one normal for every
 * polygon that meets there. Where the normals there disagree (a box's corner), or a polygon without them joins in (the
 * scenery), the point is "hard": it doesn't curve anything, so sharp things stay sharp and joints stay closed. */
#pragma once
#include <stdint.h>

extern int g_smooth_models;               /* the settings */
/* ...and scenery (Mods > McChinz Mods): it comes without normals, so they are worked out from its polygons. Only what
 * is clearly round curves (trunks, pillars, rocks, towers). The ground never does: characters and their shadows are placed
 * on the flat one. Nor does a wall with something lying on it (a window, a sign), or a neighbour's corner halfway along an
 * edge. All of this fades in by degrees, so nothing flips between two shapes as the camera moves. */
extern int g_smooth_scenery;
extern int g_scene_shade;                 /* the same menu (drawn by gl_render.c; needs the view from here) */
#define SMOOTH_MAX_LEVEL 5

typedef struct { float eye[3], n[3], at[5], up[3]; int sent; } SmCorner;   /* at: colour (0..31), texel; sent: a normal came with it; up: the model's own up */

/* gpu3d.c, as polygons arrive. bank: 0 or 1, the list being filled */
void smooth_clear(int bank);
int smooth_note(int bank, const SmCorner* c, int nverts, uint32_t attr, const int32_t proj[16], const uint32_t viewport[6]);   /* its number + 1 (0: none left) */
void smooth_prepare(int bank);            /* a list is about to be drawn: the points' normals */

/* Polygon number id, whole (not cut by the screen), as small triangles, level * level for each of its one or two that curve:
 * how many vertices (three each), 0 if nothing of it curves (draw it as it is). pos: clip x, y, z, w as gl_render.c sends
 * them; at: as SmCorner; bary: the weights of the big triangle's corners; ext: which of its edges are the polygon's. */
typedef struct { float pos[4], at[5], bary[3]; int ext; } SmVtx;
int smooth_in_view(int bank, int id);      /* seen in perspective */
int smooth_is_scene(int bank, int id);     /* seen in perspective, and not cel-shaded: takes scenery shading */
void smooth_redo(int bank);               /* a setting changed: work the list out again */
void smooth_stats(int bank, int out[6]);  /* noted, in perspective, curving as scenery, as models, cel-shaded, projections (the log) */
int smooth_up(int bank, float up[3]);     /* which way is up in the scene (the most common one), in the eye's space */
/* The windows of a room (the HD-2D look's light indoors): bright panes in or on its walls, found from the textures. */
typedef struct { float c[3], h[3], v[3], w, col[3]; } SmWindow;      /* in the eye's space: the middle, half its width, half its height; w: 0 to 1, how much of it is in yet; col: of the glass */
extern void (*smooth_texel)(uint32_t param, uint32_t pal, int s, int t, uint16_t* color, uint8_t* alpha);
extern int (*smooth_window_name)(uint32_t param);            /* a texture that is called a window */
void smooth_tex(int bank, int id, uint32_t param, uint32_t pal, int32_t roll);   /* roll: how far its texture is moved along (by the texture matrix) */
int smooth_windows(int bank, SmWindow* out, int max, float middle[3], int fresh);   /* middle: of the room; fresh: a new place, forget the old ones */
/* Flames and lamps: small things drawn all in the colours of fire (or called so), wherever they are. */
typedef struct { float c[3], size, col[3]; int flame; uint32_t tex; } SmLamp;     /* in the eye's space */
extern int (*smooth_fire_name)(uint32_t param);
int smooth_lamps(int bank, SmLamp* out, int max, float biggest);
void smooth_pos(int bank, int id, const int32_t m[16]);       /* the position matrix it is drawn with */
float smooth_hero(int bank, const int32_t proj[16]);          /* how far the hero is: the middle of the game's own view (its projection), cel-shaded models first; 0: nothing there */
int smooth_camera(int bank, float m[12]);                     /* the camera, from what most of the scenery is drawn with: eye = x * m[0..2] + y * m[3..5] + z * m[6..8] + m[9..11] */
/* Water: level, blue, and moving, see-through or outdoors (or called so). */
extern int (*smooth_water_name)(uint32_t param);
int smooth_water_look(int bank, int outside);                 /* once per picture; how many polygons of it there are */
int smooth_is_water(int bank, int id);
int smooth_tint(int bank, int id, float rgba[4]);             /* a polygon's mean colour as drawn, and how much of it is there */
int smooth_hero_there(int bank, const int32_t proj[16]);      /* is a cel-shaded model (the hero) in the middle of the game's own view? 0: only elsewhere, -1: none anywhere */
float smooth_bright(int bank);                                /* how bright the scenery is by itself, 0 to 1; below 0: not known */
/* Does a polygon stand between the camera and the hero (points of him, in the eye's space)? It must be able to: not the
 * ground he walks on. How many of the points it hides; -1: it may never be cut away. unit: the picture's height at his place. */
int smooth_hides(int bank, int id, const float cam[3], const float pt[][3], int npt, float unit);
int smooth_view(int bank, float m[16], float vp[4]);   /* the projection most of the picture uses; 0: none in perspective */
#define SMOOTH_MAX_VTX (2 * 3 * SMOOTH_MAX_LEVEL * SMOOTH_MAX_LEVEL)
int smooth_polygon(int bank, int id, int level, float half_w, float side, SmVtx* out);
