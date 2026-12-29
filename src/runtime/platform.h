/* What differs between a PC and Android (platform.c). */
#ifndef PLATFORM_H
#define PLATFORM_H

/* ACRECOMP_AS_ANDROID: a PC build that behaves like the app, for testing */
#if defined __ANDROID__ || defined ACRECOMP_AS_ANDROID
#define ON_ANDROID 1
#else
#define ON_ANDROID 0
#endif
#define MAX_SCALE (ON_ANDROID ? 5 : 8)   /* 5x fills a 1080-line screen; more only slows a handheld down */

/* OpenGL ES 3 instead of OpenGL 3.3: always on Android; -DACRECOMP_GLES=ON tests it on a PC. */
#ifdef ACRECOMP_GLES
#define GLES 1
#define GL_NAME "OpenGL ES 3"
#define IMGUI_GLSL "#version 300 es"
#else
#define GLES 0
#define GL_NAME "OpenGL 3.3"
#define IMGUI_GLSL "#version 330 core"
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* Android: the folder that holds game/ and Saves/ becomes the working folder. */
int platform_set_home(const char *dir);
/* path, or on Android its full form: SDL's file functions look for a relative path among
 * the app's private files there. Stays valid. */
const char *platform_path(const char *path);

void platform_init(void);        /* before SDL_Init: hints */
void platform_gl_attributes(void);   /* the kind of OpenGL context to make next */
struct SDL_Window;
void platform_fullscreen(struct SDL_Window *w, int on);   /* fill the screen, or go back to a window */
void platform_exit(int code);    /* leave the program from anywhere */
void platform_vibrate(int strength);   /* Android: the device's own motor, 0-255 (0: stop) */
/* Android: the second screen, if there is one (panel.c) */
void platform_panel_on(int on);
void platform_panel(const int *v, int n, char names[][24]);
void platform_panel_map(const short *v, int pieces);
void platform_choose_games(void);   /* Android: ask again where the discs are; the app starts anew */
int platform_restart(void);      /* Android: start again at the game picker; 0 if that failed */

#ifdef __cplusplus
}
#endif
#endif
