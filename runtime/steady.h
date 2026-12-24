/* Keep it smooth (frontend_sdl.c, steady_frame): how much of the look's detail to leave out, decided once a second.
 * late: the part of the pictures that came too late; chip: the graphics chip's ms for one (below 0: not known); draw: the
 * drawing calls' ms, which grow when the chip can't follow. Only what the graphics are to blame for counts. */
#pragma once
typedef struct { int step, quiet, good, back, second, up_at; } Steady;   /* step: 0 everything .. 4 (gl_render_calm) */
static int steady_step(Steady* s, double late, double chip, double draw) {
    s->second++;
    if (!s->back) { s->back = 30; s->up_at = -1000; }
    if (s->quiet > 0) { s->quiet--; return s->step; }           /* (just changed: let it settle) */
    int ours = chip >= 0 ? chip > 12.5 : draw > 8;
    if (ours && (late > 0.15 || chip > 15.5)) {
        s->good = 0;
        if (s->step < 4) {
            s->step++; s->quiet = 1;
            if (s->second - s->up_at < 60 && s->back < 1800) s->back *= 4;   /* gone back too soon: wait longer the next time */
        }
    } else if (s->step > 0 && late < 0.02 && (chip >= 0 ? chip < (s->step > 2 ? 6.5 : 9.5) : draw < 4)) {
        if (++s->good >= s->back) { s->good = 0; s->step--; s->quiet = 1; s->up_at = s->second; }
    } else s->good = 0;
    return s->step;
}
