/* See mobile.h. */
#ifdef DQIX_MOBILE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "SDL.h"
#include "ctx.h"
#include "mobile.h"
#include "nds.h"
#undef getenv
#ifdef __ANDROID__
#include <android/log.h>
#include <jni.h>
#endif

static ucontext_t g_host_ctx, g_game_ctx;
static int g_on_host = 1, g_done, g_code, g_argc;
static char** g_args;
static int (*g_game)(int, char**);
static void (*g_req)(void);

static void game_entry(void) {
    g_code = g_game(g_argc, g_args);
    g_done = 1; g_on_host = 1;
    swapcontext(&g_game_ctx, &g_host_ctx);
    abort();
}
int mobile_run(int (*game)(int, char**), int argc, char** argv) {
    static const size_t SIZE = 8u << 20;
    g_game = game; g_argc = argc; g_args = argv;
    getcontext(&g_game_ctx);
    g_game_ctx.uc_stack.ss_sp = malloc(SIZE); g_game_ctx.uc_stack.ss_size = SIZE; g_game_ctx.uc_link = NULL;
    makecontext(&g_game_ctx, game_entry, 0);
    while (!g_done) {
        g_on_host = 0;
        swapcontext(&g_host_ctx, &g_game_ctx);
        g_on_host = 1;
        if (g_req) { void (*fn)(void) = g_req; g_req = NULL; fn(); }
    }
    return g_code;
}
/* The game may ask from any of its threads' stacks: it goes on exactly there. */
void host_call(void (*fn)(void)) {
    if (g_on_host) { fn(); return; }
    g_req = fn;
    swapcontext(&g_game_ctx, &g_host_ctx);
}

static int g_exit_code; static char g_exit_text[700];
static void do_exit(void) {
    if (g_exit_text[0]) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Dragon Quest IX", g_exit_text, NULL);
    exit(g_exit_code);
}
_Noreturn void mobile_exit(int code, const char* message) {
    g_exit_code = code; snprintf(g_exit_text, sizeof g_exit_text, "%s", message ? message : "");
    host_call(do_exit);
    abort();
}
void mobile_restart(void) {
#ifdef __ANDROID__
    JNIEnv* env = (JNIEnv*)SDL_AndroidGetJNIEnv();
    jobject act = (jobject)SDL_AndroidGetActivity();
    jclass cls = (*env)->GetObjectClass(env, act);
    jmethodID m = (*env)->GetMethodID(env, cls, "restartGame", "()V");
    if (m) (*env)->CallVoidMethod(env, act, m);
    (*env)->DeleteLocalRef(env, cls); (*env)->DeleteLocalRef(env, act);
#endif
    exit(0);
}

#ifdef __ANDROID__
/* However the game ends, its activity goes too: the app's first screen is under it. */
static void finish_activity(void) {
    JNIEnv* env = (JNIEnv*)SDL_AndroidGetJNIEnv();
    jobject act = env ? (jobject)SDL_AndroidGetActivity() : NULL;
    if (!act) return;
    jclass cls = (*env)->GetObjectClass(env, act);
    jmethodID m = (*env)->GetMethodID(env, cls, "finish", "()V");
    if (m) (*env)->CallVoidMethod(env, act, m);
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
}
#endif

/* The app's entry (SDL calls it on a thread of its own). argv[1]: the game's folder (made by the app). */
int dqix_main(int argc, char** argv);
int chdir(const char*);
int SDL_main(int argc, char** argv) {
    const char* dir = argc > 1 ? argv[1] : ".";
    if (chdir(dir) != 0) { fprintf(stderr, "no folder %s\n", dir); return 1; }
#ifdef __ANDROID__
    atexit(finish_activity);
    remove("previous-run.log"); rename("last-run.log", "previous-run.log");
    if (freopen("last-run.log", "w", stderr)) setvbuf(stderr, NULL, _IOLBF, 0);
    if (!freopen("last-run.log", "a", stdout)) __android_log_print(ANDROID_LOG_WARN, "DQIX", "no log file");
#endif
    static char* args[] = { "dqix", "data/dqix.nds", "data/code", "0", "2", "dqix.sav", NULL };
    if (argc > 2) args[3] = argv[2];                            /* tests: stop after so many frames */
    int r = mobile_run(dqix_main, 6, args);
    exit(r);
}
#ifndef __ANDROID__
int main(int argc, char** argv) { return SDL_main(argc, argv); }    /* the app's build tried on a PC (tests/direct) */
#endif
#endif
