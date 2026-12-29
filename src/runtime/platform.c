/* What differs between a PC and Android: folders, leaving and restarting the program, and
 * the kind of OpenGL. The Java side is android/java/. */
#include "platform.h"
#include "hw.h"

#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef _WIN32
#include <unistd.h>
#endif

void host_audio_close(void);
extern volatile int *g_progress;

static char home[1024];

int platform_set_home(const char *dir) {
#ifdef _WIN32
    (void)dir;
    return 0;
#else
    if (chdir(dir) != 0) return 0;
    SDL_strlcpy(home, dir, sizeof home);
    size_t n = strlen(home);
    while (n > 1 && home[n - 1] == '/') home[--n] = 0;
    return 1;
#endif
}

const char *platform_path(const char *path) {
    if (!home[0] || !path || !*path || *path == '/') return path;
    char *full = NULL;
    return SDL_asprintf(&full, "%s/%s", home, path) > 0 ? full : path;   /* few and short: kept */
}

void platform_gl_attributes(void) {
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, GLES ? 0 : 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, GLES ? SDL_GL_CONTEXT_PROFILE_ES : SDL_GL_CONTEXT_PROFILE_CORE);
}

/* Windows: not SDL's fullscreen. NVIDIA's driver (AMD's too) gives an OpenGL window of exactly
 * the screen's size the whole screen for itself ("exclusive"). With HDR on that changes how the
 * monitor is driven, and after the game it could stay dim until HDR was switched off and on.
 * A window without a border and one line taller than the screen looks the same and is left to
 * Windows to show, which keeps HDR as it is. */
void platform_fullscreen(SDL_Window *w, int on) {
#if defined _WIN32 && !ON_ANDROID
    const int borderless = 1;
#else
    const int borderless = !ON_ANDROID && getenv("AC_BORDERLESS") != NULL;   /* tests */
#endif
    static SDL_Window *filled;
    static SDL_Rect was;
    SDL_Rect r;
    if (!borderless) { SDL_SetWindowFullscreen(w, on != 0); return; }
    if (on) {
        if (filled == w || !SDL_GetDisplayBounds(SDL_GetDisplayForWindow(w), &r)) return;
        if (SDL_GetWindowFlags(w) & SDL_WINDOW_MAXIMIZED) { SDL_RestoreWindow(w); SDL_SyncWindow(w); }
        SDL_GetWindowPosition(w, &was.x, &was.y);
        SDL_GetWindowSize(w, &was.w, &was.h);
        filled = w;
        SDL_SetHint("SDL_BORDERLESS_WINDOWED_STYLE", "0");   /* nothing left of the frame: Windows 11 would round the corners */
        SDL_SetWindowBordered(w, false);
        SDL_SetWindowResizable(w, false);
        SDL_SetWindowPosition(w, r.x, r.y);
        SDL_SetWindowSize(w, r.w, r.h + 1);
        SDL_RaiseWindow(w);
    } else if (filled == w) {
        filled = NULL;
        SDL_SetWindowResizable(w, true);
        SDL_SetWindowBordered(w, true);
        SDL_SetWindowSize(w, was.w, was.h);
        SDL_SetWindowPosition(w, was.x, was.y);
    }
}

#ifdef __ANDROID__
#include <dlfcn.h>
#include <jni.h>
#include <signal.h>
#include <ucontext.h>

int overlay_is_open(void);

/* Call a method without arguments of our activity (android/java/.../GameActivity.java). */
static int call_activity(const char *name) {
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    jobject activity = (jobject)SDL_GetAndroidActivity();
    if (!env || !activity) return 0;
    jclass cls = (*env)->GetObjectClass(env, activity);
    jmethodID m = (*env)->GetMethodID(env, cls, name, "()V");
    if (m) (*env)->CallVoidMethod(env, activity, m);
    int ok = m && !(*env)->ExceptionCheck(env);
    if (!ok) (*env)->ExceptionClear(env);
    (*env)->DeleteLocalRef(env, cls);
    (*env)->DeleteLocalRef(env, activity);
    return ok;
}

/* In the background the game stands still: that is not a hang (diag.c). */
static bool SDLCALL on_event(void *data, SDL_Event *e) {
    (void)data;
    if (e->type == SDL_EVENT_WILL_ENTER_BACKGROUND) diag_pause(1);
    else if (e->type == SDL_EVENT_DID_ENTER_FOREGROUND) diag_pause(overlay_is_open());
    return true;
}

/* A crash leaves its place in Saves/last-run.log (addresses in libmain.so); then Android
 * gets it as usual. */
static const int CRASHES[] = { SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT };
static struct sigaction before[5];

static void place(const char *name, uintptr_t at) {
    Dl_info in;
    if (dladdr((void *)at, &in) && in.dli_fname) {
        const char *file = strrchr(in.dli_fname, '/');
        fprintf(stderr, "[crash] %s %s+0x%lx %s\n", name, file ? file + 1 : in.dli_fname,
                (unsigned long)(at - (uintptr_t)in.dli_fbase), in.dli_sname ? in.dli_sname : "");
    } else fprintf(stderr, "[crash] %s 0x%lx\n", name, (unsigned long)at);
}

static void on_crash(int sig, siginfo_t *info, void *ctx) {
    static volatile sig_atomic_t seen;
    if (!seen) {
        seen = 1;
        fprintf(stderr, "[crash] signal %d, address %p\n", sig, info->si_addr);
#ifdef __aarch64__
        const ucontext_t *u = ctx;
        place("at", (uintptr_t)u->uc_mcontext.pc);
        place("from", (uintptr_t)u->uc_mcontext.regs[30]);
#else
        (void)ctx;
#endif
    }
    for (int i = 0; i < 5; i++) if (CRASHES[i] == sig) sigaction(sig, &before[i], NULL);
    if (info->si_code <= 0) raise(sig);     /* sent, not caused: it would not come again */
}

static void watch_crashes(void) {
    struct sigaction a = { .sa_sigaction = on_crash, .sa_flags = SA_SIGINFO | SA_ONSTACK };
    for (int i = 0; i < 5; i++) sigaction(CRASHES[i], &a, &before[i]);
}

/* SDL's messages go to Saves/last-run.log with ours, not to Android's log. */
static void SDLCALL to_log(void *data, int category, SDL_LogPriority priority, const char *text) {
    (void)data; (void)category; (void)priority;
    fprintf(stderr, "%s\n", text);
}

void platform_init(void) {
    watch_crashes();
    SDL_SetLogOutputFunction(to_log, NULL);
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");       /* Back opens the settings */
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
    SDL_AddEventWatch(on_event, NULL);
}

void platform_exit(int code) {
    if (g_progress) { fflush(NULL); _exit(code); }      /* a job of prepare.cpp: the app goes on without it */
    /* The next start must not find this one's variables, so the whole process goes, after
     * Android has been told that its window is closing. */
    host_audio_close();
    fflush(NULL);
    call_activity("leave");
    SDL_Delay(300);
    _exit(code);
}

int platform_restart(void) { return call_activity("restart"); }
void platform_choose_games(void) { call_activity("chooseGames"); }

void platform_panel_on(int on) {
    call_activity(on ? "panelOn" : "panelOff");
}

void platform_panel(const int *v, int n, char names[][24]) {
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    jobject activity = (jobject)SDL_GetAndroidActivity();
    if (!env || !activity) return;
    char all[PANEL_WEAPONS * 24 + 1];
    all[0] = 0;
    for (int i = 0; i < v[14] && i < PANEL_WEAPONS; i++) { SDL_strlcat(all, names[i], sizeof all); SDL_strlcat(all, "|", sizeof all); }
    jclass cls = (*env)->GetObjectClass(env, activity);
    jmethodID m = (*env)->GetMethodID(env, cls, "panel", "([ILjava/lang/String;)V");
    jintArray a = m ? (*env)->NewIntArray(env, n) : NULL;
    jstring s = m ? (*env)->NewStringUTF(env, all) : NULL;
    if (a && s) {
        (*env)->SetIntArrayRegion(env, a, 0, n, v);
        (*env)->CallVoidMethod(env, activity, m, a, s);
    }
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    if (a) (*env)->DeleteLocalRef(env, a);
    if (s) (*env)->DeleteLocalRef(env, s);
    (*env)->DeleteLocalRef(env, cls);
    (*env)->DeleteLocalRef(env, activity);
}

void platform_panel_map(const short *v, int pieces) {
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    jobject activity = (jobject)SDL_GetAndroidActivity();
    if (!env || !activity) return;
    jclass cls = (*env)->GetObjectClass(env, activity);
    jmethodID m = (*env)->GetMethodID(env, cls, "panelMap", "([S)V");
    jshortArray a = m ? (*env)->NewShortArray(env, pieces * 6) : NULL;
    if (a) {
        (*env)->SetShortArrayRegion(env, a, 0, pieces * 6, v);
        (*env)->CallVoidMethod(env, activity, m, a);
        (*env)->DeleteLocalRef(env, a);
    }
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    (*env)->DeleteLocalRef(env, cls);
    (*env)->DeleteLocalRef(env, activity);
}

void platform_vibrate(int strength) {
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    jobject activity = (jobject)SDL_GetAndroidActivity();
    if (!env || !activity) return;
    jclass cls = (*env)->GetObjectClass(env, activity);
    jmethodID m = (*env)->GetMethodID(env, cls, "vibrate", "(I)V");
    if (m) (*env)->CallVoidMethod(env, activity, m, (jint)strength);
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    (*env)->DeleteLocalRef(env, cls);
    (*env)->DeleteLocalRef(env, activity);
}
#else
void platform_init(void) {}
void platform_exit(int code) { if (g_progress) { fflush(NULL); _Exit(code); } exit(code); }
void platform_choose_games(void) {}
int platform_restart(void) { return 0; }
void platform_vibrate(int strength) { (void)strength; }
void platform_panel_on(int on) { (void)on; }
void platform_panel_map(const short *v, int pieces) {
    const char *e = getenv("AC_PANEL_LOG");
    char name[512];
    if (!e) return;
    SDL_snprintf(name, sizeof name, "%s.map", e);
    FILE *f = fopen(name, "w");
    if (!f) return;
    for (int i = 0; i < pieces * 6; i++) fprintf(f, "%d%c", v[i], i % 6 == 5 ? '\n' : ' ');
    fclose(f);
}
void platform_panel(const int *v, int n, char names[][24]) {   /* tests: AC_PANEL_LOG=FILE, for Panel.java on a PC */
    static FILE *f;
    if (!f) { const char *e = getenv("AC_PANEL_LOG"); if (!e || !(f = fopen(e, "w"))) return; }
    for (int i = 0; i < n; i++) fprintf(f, "%d ", v[i]);
    for (int i = 0; i < v[14]; i++) fprintf(f, "|%s", names[i]);
    fputc('\n', f);
    fflush(f);
}
#endif
