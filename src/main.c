/* acrecomp entry point.
 *
 *   acrecomp                               play: finds the discs in Discs/ and shows the menu
 *   acrecomp --smoke                       init SDL and the runtime, then exit
 *   acrecomp --boot EXE --cue CUE [opts]   run the recompiled game with these files
 *
 * "Armored Core.exe" ("Armored Core" on Linux) is the same program without a console
 * window (ACRECOMP_PLAYER); it writes its messages to acrecomp.log.
 *
 *     --headless       no window
 *     --frames N       exit after N video frames
 *     --dump FILE.bmp  save the last frame when exiting
 *     --shots N        with --dump, also save FILE-NNNNN.bmp every N frames
 *     --saves DIR      memory card folder (default: the disc's, game.txt: saves, saves-us, saves-phantasma)
 *     --import-saves DIR  the earlier game's folder (default: the disc's; none with --saves)
 *     --slot2 F:N      from frame F slot 2 holds the earlier game's card N (1, 2; 0: its own)
 *     --disc ID        with several discs in game/, play this one (ac1-eu, ac1-us; default: the first)
 *     --trace-from N   start tracing at frame N
 *     --turbo          don't pace to 50 (60) fps (hold Tab for the same in a window)
 *     --press F:BTN    hold pad button BTN (start, cross, up, ...) for 6 frames from frame F
 *     --wav FILE       also write the audio to FILE (works with --headless)
 *     --mute           no audio output
 *     --stall N        headless: stop (exit 4) if the picture is unchanged for N frames
 *                      after the last --press (default 500; 0 = never)
 *     --config FILE    controls file (default acrecomp.ini, written on first run)
 *     --aim F:DX:DY:N  move the mouse by DX,DY counts each frame for N frames (tests)
 *     --ramdump F:FILE save main RAM to FILE at frame F (for finding game variables)
 *     --scale N        internal resolution scale 1-8 (headless default 1)
 *     --widescreen     16:9 hack
 *     --full-detail 0|1 detailed models at any distance (default 1)
 *     --subpixel 0|1    sub-pixel vertex positions above 1x (default 1)
 *     --perspective 0|1 textures with correct perspective above 1x (default 1)
 *     --double-sided 0|1 models drawn two-sided (default 1)
 *     --trace          log hardware and BIOS activity
 */
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <direct.h>
#else
#include <unistd.h>
#endif
#ifdef _WIN32
/* Laptops with two graphics chips give a program the weak one unless its exe exports these
 * (NVIDIA Optimus, AMD switchable graphics). A choice in Windows' own graphics settings still wins. */
__declspec(dllexport) DWORD NvOptimusEnablement = 1;
__declspec(dllexport) DWORD AmdPowerXpressRequestHighPerformance = 1;
#endif

#include "game.h"
#include "menu.h"
#include "setup.h"
#include "platform.h"
#include "state.h"
#ifdef ACRECOMP_PREPARE
#include "translate/prepare.h"
#endif
static unsigned char probe[0x200000];


int cdrom_open(const char *cue_path);
void cdrom_set_discs(const char *first, const char *second);
unsigned cdrom_load_file(const char *name, unsigned char *buf, unsigned max);
void host_error(const char *text);
void runtime_init(void);
int runtime_function_count(void);
int runtime_boot(const char *exe_path, const char *cue_path);
void memcard_init(const char *dir, const char *import_dir);
void memcard_backup(const char *dir);
extern int (*g_to_menu)(void);   /* overlay.cpp */
void host_audio_close(void);

extern int g_headless, g_frame_limit, g_trace;
extern int g_language;
int language_from_name(const char *name);
extern int g_render_scale, g_widescreen, g_full_detail, g_subpixel, g_perspective, g_double_sided, g_gpu_renderer, g_antialias, g_skip_intros, g_interp;
void host_video_init(void);
void gpu_set_scale(int scale);
extern const char *g_dump_path;
extern int g_shot_every, g_turbo, g_trace_from, g_mute;
extern const char *g_wav_path;
extern int g_stall_frames;
void diag_start_watchdog(void);
void input_init(const char *ini_path);
void input_reload(void);
void input_set_graphics(const char *kv);
int host_add_press(const char *spec);
int host_add_ramdump(const char *spec);
int host_add_slot2(const char *spec);
int host_add_aim(const char *spec);

#ifdef ACRECOMP_PLAYER
static int has_terminal(void) {
#ifdef _WIN32
    return 0;
#else
    return isatty(2);
#endif
}
#endif

/* Make dir (UTF-8) the working folder, so saves/ and acrecomp.ini are found there. */
static int enter_folder(const char *dir) {
#ifdef _WIN32
    wchar_t *w = (wchar_t *)SDL_iconv_string("UTF-16LE", "UTF-8", dir, SDL_strlen(dir) + 1);
    int ok = w && _wchdir(w) == 0;
    SDL_free(w);
    return ok;
#else
    return chdir(dir) == 0;
#endif
}

/* The built-in disc whose program is on the disc image now open, or NULL. */
static const GameInfo *probe_disc(void) {
    for (unsigned g = 0; g < recomp_game_count; g++)
        if (cdrom_load_file(recomp_games[g]->exe, probe, sizeof probe) ||
            (recomp_games[g]->exe2 && cdrom_load_file(recomp_games[g]->exe2, probe, sizeof probe)))
            return recomp_games[g];
    return NULL;
}

#ifdef ACRECOMP_DISC
static const char *const only_disc = ACRECOMP_DISC;   /* a program for one game: never plays another */
#else
static const char *const only_disc = NULL;
#endif

/* "Armored Core (Europe, SCES-00842)", for every disc built in */
static void list_discs(char *out, size_t size) {
    out[0] = 0;
    for (unsigned g = 0; g < recomp_game_count; g++) {
        size_t n = strlen(out);
        if (only_disc && SDL_strcasecmp(only_disc, recomp_games[g]->id)) continue;
        snprintf(out + n, size - n, "%s%s (%s, %s)", n ? (g + 1 == recomp_game_count ? " or " : ", ") : "",
                 recomp_games[g]->title, recomp_games[g]->region, recomp_games[g]->volume);
    }
}

/* The cards on the menu. */
enum { SLOT_AC1, SLOT_PP, SLOT_MOA, SLOTS };
static const char *const slot_title[SLOTS] = { "ARMORED CORE", "PROJECT PHANTASMA", "MASTER OF ARENA" };

static int slot_of(const GameInfo *g) {
    return !SDL_strncasecmp(g->id, "ac1-", 4) ? SLOT_AC1 : !SDL_strncasecmp(g->id, "acpp-", 5) ? SLOT_PP : SLOT_MOA;
}

/* With both releases of Armored Core there: the one named by --disc, else the lowest rank
 * (game.txt: the US release first, as its saves carry over to Project Phantasma). */
static const char *want_disc;
static int disc_rank(const GameInfo *g) {
    if (want_disc && !SDL_strcasecmp(want_disc, g->id)) return -1;
    return (int)g->rank;
}

typedef struct { const GameInfo *game; char cue[1100], cue2[1100]; } Found;   /* cue2: disc 2 */

/* Look for disc images in <dir><name>/ and one folder below it. Returns how many .cue files
 * there were. */
static int scan_discs(const char *name, Found found[SLOTS]) {
    static const char *const patterns[] = { "*.cue", "*/*.cue" };
    int total = 0;
    for (int p = 0; p < 2; p++) {
        int n = 0;
        char **names = SDL_GlobDirectory(name, patterns[p], SDL_GLOB_CASEINSENSITIVE, &n);
        for (int i = 0; names && i < n; i++) {
            char path[1100];
            snprintf(path, sizeof path, "%s/%s", name, names[i]);
            total++;
            const GameInfo *g = cdrom_open(path) ? probe_disc() : NULL;
            if (!g) continue;
            Found *f = &found[slot_of(g)];
            if (g->exe2 && cdrom_load_file(g->exe2, probe, sizeof probe)) {
                if (!f->cue2[0]) SDL_strlcpy(f->cue2, path, sizeof f->cue2);
                if (!f->game) f->game = g;
                continue;
            }
            if (!f->game || !f->cue[0] || disc_rank(g) < disc_rank(f->game)) {
                f->game = g;
                SDL_strlcpy(f->cue, path, sizeof f->cue);
            }
        }
        SDL_free(names);
    }
    return total;
}

static const char *games_dir;       /* --games DIR (Android) */

/* Started without files (double-click): look for Discs/ (or game/, as in the source folder)
 * next to the program or in a folder above it. That folder becomes the working folder.
 * Returns 1 if a disc was found, 0 without disc images, -1 if none is one we know. */
static int find_games(Found found[SLOTS]) {
    char dir[1024];
    int rc = 0;
    if (ON_ANDROID) {                   /* the folder is given (--home) */
        int cues = games_dir ? scan_discs(games_dir, found) : 0;        /* the folder the player chose */
        if (!cues) cues = scan_discs(platform_path("game"), found) + scan_discs(platform_path("Discs"), found);
        for (int s = 0; s < SLOTS; s++) if (found[s].game) return 1;
        return cues ? -1 : 0;
    }
    SDL_strlcpy(dir, SDL_GetBasePath() ? SDL_GetBasePath() : "./", sizeof dir);
    for (char *end = dir + strlen(dir); end > dir; ) {
        if (enter_folder(dir)) {
            int cues = scan_discs("Discs", found);
            if (!cues) cues = scan_discs("game", found);
            if (cues) rc = -1;
            for (int s = 0; s < SLOTS; s++) if (found[s].game) rc = 1;
        }
        if (rc) break;
        /* the folder above */
        do *end-- = 0; while (end > dir && end[-1] != '/' && end[-1] != '\\');
        if (end > dir) *end = 0;
    }
    if (!rc) enter_folder(SDL_GetBasePath() ? SDL_GetBasePath() : "./");
    return rc;
}

/* Saves/<game>/ holds each game's memory cards. */
static const char *save_folder(const char *old_name) {
    if (!old_name) return NULL;
    if (!strcmp(old_name, "saves-us")) return platform_path("Saves/Armored Core");
    if (!strcmp(old_name, "saves-phantasma")) return platform_path("Saves/Project Phantasma");
    if (!strcmp(old_name, "saves-moa")) return platform_path("Saves/Master of Arena");
    return platform_path("Saves/Armored Core (Europe)");
}

/* Move cards and settings from where earlier builds kept them; never over an existing one. */
static void move_old(const char *from, const char *to) {
    if (SDL_GetPathInfo(from, NULL) && !SDL_GetPathInfo(to, NULL)) SDL_RenamePath(from, to);
}

static void tidy_folders(void) {
    static const char *const old[] = { "saves-us", "saves-phantasma", "saves" };
    SDL_CreateDirectory(platform_path("Saves"));
    if (ON_ANDROID) return;             /* no earlier builds there */
    for (int i = 0; i < 3; i++) move_old(old[i], save_folder(old[i]));
    move_old("acrecomp.ini", "Saves/settings.ini");
}

/* Start this program again, without arguments: at the game picker. A fresh start leaves
 * nothing of the last game behind. Called while our window is still there, as Windows only
 * lets the program in front put another one in front. */
static int start_again(void) {
#ifdef __ANDROID__
    return platform_restart();
#elif defined(_WIN32)
    static wchar_t path[4096];
    DWORD n = GetModuleFileNameW(NULL, path, 4096);
    if (!n || n >= 4096) return 0;
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    if (!CreateProcessW(path, NULL, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
        fprintf(stderr, "[menu] could not start again (error %lu)\n", GetLastError());
        return 0;
    }
    AllowSetForegroundWindow(pi.dwProcessId);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return 1;
#else
    const char *args[] = { "/proc/self/exe", NULL };
    char path[4096];
    ssize_t n = readlink(args[0], path, sizeof path - 1);
    if (n > 0) { path[n] = 0; args[0] = path; }
    SDL_Process *p = SDL_CreateProcess(args, false);
    if (!p) fprintf(stderr, "[menu] could not start again: %s\n", SDL_GetError());
    return p != NULL;
#endif
}

#ifdef ACRECOMP_PREPARE
/* A job of prepare.cpp, in a process of its own: play a disc without a window up to a frame,
 * save that picture and leave. */
static void end_job(void) { _exit(7); }
static void picture_job(const char *cue, const char *bmp, int frame, int skip_intros, char *why, unsigned size) {
    extern char *g_translate_why;
    char cards[1200];
    (void)size;
    atexit(end_job);                    /* nothing of the app's own may run at the end */
    g_translate_why = why;
    g_headless = g_turbo = g_mute = 1;
    g_frame_limit = frame; g_dump_path = bmp; g_stall_frames = 0;
    g_render_scale = 1; g_gpu_renderer = 0; g_interp = 0; g_skip_intros = skip_intros;
    const GameInfo *g = cdrom_open(cue) ? probe_disc() : NULL;
    if (!g) { snprintf(why, size, "The disc image can't be read."); return; }
    runtime_select_game(g);
    snprintf(cards, sizeof cards, "%s-cards", bmp);
    SDL_CreateDirectory(cards);
    state_folder(cards);
    memcard_init(cards, NULL);
    gpu_set_scale(1);
    runtime_boot(NULL, cue);
}
static void remove_folder(const char *dir) {
    int n = 0;
    char **names = SDL_GlobDirectory(dir, "*", 0, &n);
    char path[2400];
    for (int i = 0; names && i < n; i++) { snprintf(path, sizeof path, "%s/%s", dir, names[i]); SDL_RemovePath(path); }
    SDL_free(names);
    SDL_RemovePath(dir);
}
/* Before the picker: 0 if the player left. A disc that can't be used is taken out. */
static int prepare(Found found[SLOTS]) {
    PrepareGame games[SLOTS];
    int bad[SLOTS];
    static char why[SLOTS][400];
    const char *art = platform_path("system/art");
    for (int s = 0; s < SLOTS; s++) {
        games[s].id = found[s].game ? found[s].game->id : "";
        games[s].title = slot_title[s];
        games[s].cue = !found[s].game ? "" : found[s].cue[0] ? found[s].cue : found[s].cue2;
    }
    if (!prepare_games(games, SLOTS, art, picture_job, bad, why)) return 0;
    for (int s = 0; s < SLOTS; s++) {
        for (int k = 0; k < 2 && games[s].cue[0]; k++) {
            char dir[1400];
            snprintf(dir, sizeof dir, "%s/%s-%s.bmp-cards", art, games[s].id, k ? "scene" : "title");
            if (SDL_GetPathInfo(dir, NULL)) remove_folder(dir);
        }
        if (bad[s]) {
            fprintf(stderr, "[prepare] %s\n", why[s]);
            host_error(why[s]);
            found[s].game = NULL;
        }
    }
    return 1;
}
#endif

static int run(int argc, char **argv) {
    const char *exe = NULL, *cue = NULL, *saves_dir = NULL, *import_dir = NULL, *config = "acrecomp.ini";
    int smoke = 0, cli_scale = 0, cli_widescreen = -1, cli_detail = -1, cli_subpixel = -1, cli_persp = -1, cli_double = -1, cli_renderer = -1, cli_aa = -1, cli_skip = -1, cli_lang = -2, cli_smooth = -1;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--smoke")) smoke = 1;
        else if (!strcmp(argv[i], "--home") && i + 1 < argc) {
            if (!platform_set_home(argv[++i])) SDL_Log("can't use the folder %s", argv[i]);
        }
        else if (!strcmp(argv[i], "--games") && i + 1 < argc) games_dir = argv[++i];
        else if (!strcmp(argv[i], "--boot") && i + 1 < argc) exe = argv[++i];
        else if (!strcmp(argv[i], "--cue") && i + 1 < argc) cue = argv[++i];
        else if (!strcmp(argv[i], "--disc") && i + 1 < argc) want_disc = argv[++i];
        else if (!strcmp(argv[i], "--headless")) g_headless = 1;
        else if (!strcmp(argv[i], "--frames") && i + 1 < argc) g_frame_limit = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--dump") && i + 1 < argc) g_dump_path = argv[++i];
        else if (!strcmp(argv[i], "--shots") && i + 1 < argc) g_shot_every = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--turbo")) g_turbo = 1;
        else if (!strcmp(argv[i], "--trace-from") && i + 1 < argc) g_trace_from = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--saves") && i + 1 < argc) saves_dir = argv[++i];
        else if (!strcmp(argv[i], "--import-saves") && i + 1 < argc) import_dir = argv[++i];
        else if (!strcmp(argv[i], "--slot2") && i + 1 < argc) {
            if (!host_add_slot2(argv[++i])) { fprintf(stderr, "bad --slot2 %s\n", argv[i]); return 2; }
        }
        else if (!strcmp(argv[i], "--press") && i + 1 < argc) {
            if (!host_add_press(argv[++i])) { fprintf(stderr, "bad --press %s\n", argv[i]); return 2; }
        }
        else if ((!strcmp(argv[i], "--save-state") || !strcmp(argv[i], "--load-state")) && i + 1 < argc) {   /* tests */
            int load = argv[i][2] == 'l';
            if (!state_test(argv[++i], load)) { fprintf(stderr, "bad state %s\n", argv[i]); return 2; }
        }
        else if (!strcmp(argv[i], "--trace")) g_trace = 1;
        else if (!strcmp(argv[i], "--wav") && i + 1 < argc) g_wav_path = argv[++i];
        else if (!strcmp(argv[i], "--mute")) g_mute = 1;
        else if (!strcmp(argv[i], "--discs") && i + 2 < argc) { cdrom_set_discs(argv[i + 1], argv[i + 2]); i += 2; }   /* tests */
        else if (!strcmp(argv[i], "--config") && i + 1 < argc) config = argv[++i];
        else if (!strcmp(argv[i], "--aim") && i + 1 < argc) {
            if (!host_add_aim(argv[++i])) { fprintf(stderr, "bad --aim %s\n", argv[i]); return 2; }
        }
        else if (!strcmp(argv[i], "--ramdump") && i + 1 < argc) {
            if (!host_add_ramdump(argv[++i])) { fprintf(stderr, "bad --ramdump %s\n", argv[i]); return 2; }
        }
        else if (!strcmp(argv[i], "--stall") && i + 1 < argc) g_stall_frames = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--scale") && i + 1 < argc) cli_scale = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--widescreen")) cli_widescreen = 1;
        else if (!strcmp(argv[i], "--full-detail") && i + 1 < argc) cli_detail = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--perspective") && i + 1 < argc) cli_persp = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--subpixel") && i + 1 < argc) cli_subpixel = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--double-sided") && i + 1 < argc) cli_double = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--skip-intros") && i + 1 < argc) cli_skip = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--language") && i + 1 < argc) cli_lang = language_from_name(argv[++i]);
        else if (!strcmp(argv[i], "--antialias") && i + 1 < argc) cli_aa = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--set") && i + 1 < argc) input_set_graphics(argv[++i]);
        else if (!strcmp(argv[i], "--smooth-motion") && i + 1 < argc) cli_smooth = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--renderer") && i + 1 < argc) { i++; cli_renderer = !strcmp(argv[i], "gpu"); }
    }

    platform_init();
    /* gamepads keep working while the window is in the background (with
     * pause_unfocused = false; otherwise the game is paused anyway) */
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    if (!SDL_Init((g_headless ? 0 : SDL_INIT_VIDEO | SDL_INIT_AUDIO) | SDL_INIT_GAMEPAD)) {
        SDL_Log("SDL_Init failed: %s", SDL_GetError());
        return 1;
    }
    if (!recomp_game_count) {           /* the download: it makes the games from the player's discs first */
        enter_folder(SDL_GetBasePath() ? SDL_GetBasePath() : "./");
        int made = setup_main();
        SDL_Quit();
        return made;
    }
    runtime_init();
    SDL_Log("%d recompiled functions linked", runtime_function_count());

    int count = 0;
    SDL_JoystickID *pads = SDL_GetGamepads(&count);
    SDL_Log("%d gamepad(s) connected", count);
    SDL_free(pads);

    int rc = 0;
    static char found_cue[1100];
    const char *card_dir = NULL, *card_import = NULL;
    int menu_shown = 0;
    if (!exe && !cue && !smoke) {
        static Found found[SLOTS];
        int got = find_games(found);
        tidy_folders();
#ifdef ACRECOMP_PLAYER
        /* no console: keep the messages of this run in a file */
        if (!has_terminal() && freopen(platform_path("Saves/last-run.log"), "w", stderr)) setvbuf(stderr, NULL, _IONBF, 0);
#endif
        if (!strcmp(config, "acrecomp.ini")) config = platform_path(ON_ANDROID ? "Saves/settings-android.ini" : "Saves/settings.ini");   /* copied Windows settings don't suit a handheld */
        if (got != 1) {
            char msg[700], discs[400];
            list_discs(discs, sizeof discs);
            if (got) snprintf(msg, sizeof msg, "The disc images in the \"Discs\" folder could not be read, or are not "
                              "discs this program was built for: %s.", discs);
            else if (ON_ANDROID) snprintf(msg, sizeof msg, "No disc image found. Copy the .cue and .bin files of your discs to %s. "
                          "This app was built for %s.", platform_path("game"), discs);
            else snprintf(msg, sizeof msg, "No disc image found. Put the .cue and .bin files of your discs in a folder "
                          "named \"Discs\" next to this program. It was built for %s.", discs);
            host_error(msg);
            SDL_Quit();
            return 1;
        }
#ifdef ACRECOMP_PREPARE
        if (!want_disc && !g_headless && !prepare(found)) { SDL_Quit(); return 0; }
#endif
        int pick = -1, disc = 0;
        if (want_disc || g_headless) {      /* asked for one by name, or a test: no menu */
            for (int s = SLOTS - 1; s >= 0; s--)
                if (found[s].game && (pick < 0 || disc_rank(found[s].game) <= disc_rank(found[pick].game))) pick = s;
        } else {
            MenuEntry entries[SLOTS];
            static char art[SLOTS][1100];
            for (int s = 0; s < SLOTS; s++) {
                entries[s].title = slot_title[s];
                entries[s].note = found[s].game ? NULL : "Disc not found";
                art[s][0] = 0;
                entries[s].discs = found[s].game && found[s].game->exe2
                                 ? (found[s].cue[0] ? 1 : 0) | (found[s].cue2[0] ? 2 : 0) : 0;
                if (found[s].game) {        /* a picture next to the disc, with the same name */
                    SDL_strlcpy(art[s], found[s].cue[0] ? found[s].cue : found[s].cue2, sizeof art[s] - 4);
                    char *dot = strrchr(art[s], '.');
                    if (dot) strcpy(dot, ".png");
                    if (!dot || !SDL_GetPathInfo(art[s], NULL))   /* made from the disc by build.py */
                        snprintf(art[s], sizeof art[s], "%s/%s.png", platform_path("system/art"), found[s].game->id);
                }
                entries[s].art = art[s];
            }
            pick = trilogy_menu(entries, SLOTS, config, &disc);
            menu_shown = 1;
            g_to_menu = start_again;
        }
        if (pick < 0) { SDL_Quit(); return 0; }
        SDL_strlcpy(found_cue, disc || !found[pick].cue[0] ? found[pick].cue2 : found[pick].cue, sizeof found_cue);
        cue = found_cue;
        cdrom_set_discs(found[pick].cue, found[pick].cue2);
        cdrom_open(cue);
        runtime_select_game(found[pick].game);
        card_dir = save_folder(GI->saves);
        card_import = save_folder(GI->import_saves);
        SDL_CreateDirectory(card_dir);
    } else if (exe || cue) {
        /* tests: --boot build/<disc>/disc/PROGRAM picks the disc by its program, --cue by its contents */
        const GameInfo *g = NULL;
        const char *base = exe ? SDL_max(strrchr(exe, '/'), strrchr(exe, '\\')) : NULL;
        base = base ? base + 1 : exe;
        for (unsigned i = 0; exe && i < recomp_game_count && !g; i++)
            if (!SDL_strcasecmp(base, recomp_games[i]->exe)) g = recomp_games[i];
        if (!g && cue && cdrom_open(cue)) g = probe_disc();
        if (g) runtime_select_game(g);
        else fprintf(stderr, "[boot] disc not recognised; running %s\n", GI->id);
    }
    if (exe || cue) {
        if (saves_dir) card_dir = saves_dir, card_import = NULL;
        else if (!card_dir) card_dir = GI->saves, card_import = GI->import_saves;
        if (!g_headless) memcard_backup(card_dir);
        state_folder(card_dir);
        /* the games whose pilots this one can load, newest first */
        const char *first = getenv("AC_EARLIER");       /* tests: a folder with Phantasma's cards */
        const int later = !strcmp(GI->id, "moa-us") ? 2 : !strcmp(GI->id, "acpp-us") ? 1 : 0;
        if (later == 2) memcard_earlier("Project Phantasma", "SLUS-00670", first ? first : save_folder("saves-phantasma"));
        if (later) memcard_earlier("Armored Core", "SCUS-94182", save_folder("saves-us"));
        memcard_init(card_dir, import_dir ? import_dir : card_import);
        /* the menu has loaded the settings already: read them afresh, not on top */
        if (!g_headless && menu_shown) input_reload();
        else if (!g_headless) input_init(config);
        else g_render_scale = 1;           /* tests compare pictures at the original size */
        if (cli_scale) g_render_scale = cli_scale;
        if (cli_widescreen >= 0) g_widescreen = cli_widescreen;
        if (cli_detail >= 0) g_full_detail = cli_detail;
        if (cli_subpixel >= 0) g_subpixel = cli_subpixel;
        if (cli_persp >= 0) g_perspective = cli_persp;
        if (cli_double >= 0) g_double_sided = cli_double;
        if (cli_renderer >= 0) g_gpu_renderer = cli_renderer;
        if (cli_aa >= 0) g_antialias = cli_aa;
        if (cli_smooth >= 0) g_interp = cli_smooth;
        else if (g_headless) g_interp = 0;        /* tests compare the game's own pictures */
        if (cli_lang > -2) g_language = cli_lang;
        if (cli_skip >= 0) g_skip_intros = cli_skip;
        else if (g_headless) g_skip_intros = 0;   /* test scripts are timed for the full intro */
        /* the window (and OpenGL); headless runs only need it to draw above 1x on the graphics card */
        if (!g_headless || (g_gpu_renderer && g_render_scale > 1)) {
            if (g_headless && !SDL_InitSubSystem(SDL_INIT_VIDEO)) { SDL_Log("no video: %s", SDL_GetError()); return 1; }
            host_video_init();
        }
        gpu_set_scale(g_render_scale);
        diag_start_watchdog();
        rc = runtime_boot(exe, cue);
    }
    host_audio_close();
    SDL_Quit();
    return rc;
}

int main(int argc, char **argv) {
    int rc = run(argc, argv);
    if (ON_ANDROID) platform_exit(rc);
    return rc;
}
