/* What the app build (-DDQIX_MOBILE: Android) does differently from a PC program.
 *
 * The game's threads run on stacks of their own (threads.c), and Android's Java side must only be called from the
 * stack its thread started with. So there the whole game runs on a second stack, and the window, sound, buttons and
 * leaving (frontend_init, frontend_frame, rt_exit) are done back on the first one: host_call(). */
#pragma once
#ifdef DQIX_MOBILE
int mobile_run(int (*game)(int, char**), int argc, char** argv);   /* on the thread's own stack: the game, until it ends */
void host_call(void (*fn)(void));                                  /* run fn on that stack, then go on */
_Noreturn void mobile_exit(int code, const char* message);         /* message: shown first (NULL: none) */
void mobile_restart(void);                                         /* the app starts the game again (doesn't come back) */
#endif
