/* Keep it smooth: does it give way, come back, and not swing? (steady.h) */
#include <stdio.h>
#include "steady.h"
static int bad;
#define OK(x, ...) do { if (!(x)) { bad = 1; printf("steady: " __VA_ARGS__); printf("\n"); } } while (0)
int main(void) {
    static const double COST[5] = { 1, .75, .62, .42, .25 };      /* what each step leaves of the work */
    { Steady s = { 0 }; for (int i = 0; i < 600; i++) steady_step(&s, 0, 9, 5); OK(s.step == 0, "fast enough, yet step %d", s.step); }
    { Steady s = { 0 }; for (int i = 0; i < 600; i++) steady_step(&s, .9, 6, 3); OK(s.step == 0, "the game itself is slow: step %d", s.step); }
    {   /* 20 ms of work: gives way within seconds, then hardly ever changes */
        Steady s = { 0 }; int changes = 0, was = 0, late_s = 0;
        for (int i = 0; i < 1800; i++) { double c = 20 * COST[s.step]; if (i > 10) late_s += c > 16.7; steady_step(&s, c > 16.7 ? 1 : 0, c, c); if (i > 10) changes += s.step != was; was = s.step; }
        OK(changes <= 9 && late_s <= 24, "swings: %d changes, %d late seconds in half an hour", changes, late_s);
    }
    {   /* a heavy place, then a light one: all of it comes back */
        Steady s = { 0 };
        for (int i = 0; i < 30; i++) { double c = 60 * COST[s.step]; steady_step(&s, c > 16.7, c, c); }
        OK(s.step == 4, "a heavy place: step %d", s.step);
        for (int i = 0; i < 200; i++) steady_step(&s, 0, 8 * COST[s.step], 3);
        OK(s.step == 0, "a light place after it: step %d", s.step);
    }
    { Steady s = { 0 }; for (int i = 0; i < 20; i++) steady_step(&s, .8, -1, 12); OK(s.step == 4, "no clock on the chip: step %d", s.step); for (int i = 0; i < 200; i++) steady_step(&s, 0, -1, 2); OK(s.step == 0, "...and back: step %d", s.step); }
    if (!bad) printf("steady: ok\n");
    return bad;
}
