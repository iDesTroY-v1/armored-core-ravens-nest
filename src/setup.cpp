/* The first start of the program people download. It holds no game: only this screen, which
 * finds the player's own discs in game/, has their code translated and compiled on this PC
 * (system/builder/build.py) and then starts the result, system/Trilogy.exe. Every later start
 * goes straight there, until discs are added or taken away or the program is updated. */
#include "setup.h"
#include "platform.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>
#ifdef _WIN32
#include <windows.h>
#endif
#include <string>
#include <vector>
#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_opengl3.h"

extern "C" {
void overlay_menu_begin(SDL_Window *win, void *gl_context);
void overlay_shutdown(void);
int cdrom_open(const char *cue_path);
unsigned cdrom_load_file(const char *name, unsigned char *buf, unsigned max);
}

namespace {

#ifdef _WIN32
#define EXE ".exe"
#define PYTHON "system/python/pythonw.exe"
#else
#define EXE ""
#define PYTHON "python3"
#endif
const char *const PROGRAM = "system/Trilogy" EXE, *const BUILT = "system/built.txt";

/* the discs we know, by the program on them */
struct Known { const char *exe; int game; bool second; };
const Known known[] = {{"SCUS_941.82", 0, false}, {"SCES_008.42", 0, false}, {"SLUS_006.70", 1, false},
                       {"SLUS_010.30", 2, false}, {"SLUS_010.81", 2, true}};
const char *const title[3] = {"ARMORED CORE", "PROJECT PHANTASMA", "MASTER OF ARENA"};

struct Discs {
    std::string sign;                  /* names and sizes: changes when a disc comes or goes */
    int cues = 0;
    bool copying = false;              /* one is still being copied in */
    bool there[3] = {}, second = false;
};

/* Windows gives a file its full size before the copying is done, but the copier keeps it open. */
bool being_copied(const std::string &f) {
#ifdef _WIN32
    wchar_t *w = (wchar_t *)SDL_iconv_string("UTF-16LE", "UTF-8", f.c_str(), f.size() + 1);
    if (!w) return false;
    HANDLE h = CreateFileW(w, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    const bool held = h == INVALID_HANDLE_VALUE && GetLastError() == ERROR_SHARING_VIOLATION;
    if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
    SDL_free(w);
    return held;
#else
    (void)f;
    return false;
#endif
}

/* What is in game/ and the folders in it. identify: also open the images. */
Discs look(bool identify) {
    Discs out;
    std::vector<std::string> files;
    for (const char *pattern : {"*", "*/*"}) {
        int n = 0;
        char **names = SDL_GlobDirectory("game", pattern, 0, &n);
        for (int i = 0; names && i < n; i++) files.push_back(std::string("game/") + names[i]);
        SDL_free(names);
    }
    std::string text;
    size_t size = 0;
    if (char *v = (char *)SDL_LoadFile("system/builder/version.txt", &size)) { text.assign(v, size); SDL_free(v); }
    for (std::string &f : files) {
        const char *dot = SDL_strrchr(f.c_str(), '.');
        const bool cue = dot && !SDL_strcasecmp(dot, ".cue"), bin = dot && !SDL_strcasecmp(dot, ".bin");
        SDL_PathInfo info;
        if ((!cue && !bin) || !SDL_GetPathInfo(f.c_str(), &info)) continue;
        for (char &c : f) if (c == '\\') c = '/';
        text += f + " " + std::to_string((unsigned long long)info.size) + "\n";
        if (being_copied(f)) { out.copying = true; text += "copying\n"; }
        if (!cue) continue;
        out.cues++;
        if (!identify || !cdrom_open(f.c_str())) continue;
        static unsigned char probe[0x200000];
        for (const Known &k : known)
            if (cdrom_load_file(k.exe, probe, sizeof probe)) { if (k.second) out.second = true; else out.there[k.game] = true; }
    }
    char hash[32];
    SDL_snprintf(hash, sizeof hash, "%08x%08x", (unsigned)SDL_murmur3_32(text.data(), text.size(), 1), (unsigned)SDL_murmur3_32(text.data(), text.size(), 2));
    out.sign = hash;
    return out;
}

bool ready(const std::string &sign) {
    size_t n = 0;
    char *t = (char *)SDL_LoadFile(BUILT, &n);
    const bool same = t && sign == t;
    SDL_free(t);
    return same && SDL_GetPathInfo(PROGRAM, nullptr);
}

bool play(void) {
    const std::string full = std::string(SDL_GetBasePath() ? SDL_GetBasePath() : "") + PROGRAM;
    const char *args[] = {full.c_str(), nullptr};
    SDL_Process *p = SDL_CreateProcess(args, false);
    if (!p) return false;
    SDL_DestroyProcess(p);             /* only lets go of it */
    return true;
}

#define GL_FN(type, name) type name = (type)SDL_GL_GetProcAddress(#name)
typedef void (APIENTRY *ViewportFn)(GLint, GLint, GLsizei, GLsizei);
typedef void (APIENTRY *ClearColorFn)(GLfloat, GLfloat, GLfloat, GLfloat);
typedef void (APIENTRY *ClearFn)(GLbitfield);

void centred(ImDrawList *d, float size, float cx, float y, ImU32 col, const char *text) {
    const ImVec2 t = ImGui::GetFont()->CalcTextSizeA(size, FLT_MAX, 0.0f, text);
    d->AddText(ImGui::GetFont(), size, ImVec2(cx - t.x * 0.5f, y), col, text);
}

struct Builder {
    SDL_Process *p = nullptr;
    std::string line, step = "Getting ready", error;
    float part = 0;
    bool done = false;

    void start(void) {
        *this = Builder();
        const char *args[] = {PYTHON, "system/builder/build.py", nullptr};
        SDL_PropertiesID props = SDL_CreateProperties();
        SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, (void *)args);
        SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
        SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_NULL);
        SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_NUMBER, SDL_PROCESS_STDIO_NULL);
        p = SDL_CreateProcessWithProperties(props);
        SDL_DestroyProperties(props);
        if (!p) error = "The files in the \"system\" folder are not complete. Unpack the whole download again.";
    }
    /* lines from build.py: "P 0.42 text", "E text", "D" */
    void take(const std::string &l) {
        if (l[0] == 'P' && l.size() > 2) {
            part = (float)SDL_atof(l.c_str() + 2);
            const size_t at = l.find(' ', 2);
            if (at != std::string::npos) step = l.substr(at + 1);
        } else if (l[0] == 'E' && l.size() > 2) error = l.substr(2);
        else if (l[0] == 'D') done = true;
    }
    void poll(void) {
        if (!p) return;
        SDL_IOStream *io = SDL_GetProcessOutput(p);
        char buf[512];
        size_t n;
        while (io && (n = SDL_ReadIO(io, buf, sizeof buf)) > 0)
            for (size_t i = 0; i < n; i++) {
                if (buf[i] == '\r') continue;
                if (buf[i] != '\n') { line += buf[i]; continue; }
                if (!line.empty()) take(line);
                line.clear();
            }
        int code = 0;
        if (io && SDL_GetIOStatus(io) == SDL_IO_STATUS_NOT_READY && !SDL_WaitProcess(p, false, &code)) return;
        if (!SDL_WaitProcess(p, false, &code)) return;
        SDL_DestroyProcess(p);
        p = nullptr;
        if (!done && error.empty()) error = "Something went wrong. Saves\\setup.log says what.";
    }
    void stop(void) {
        if (!p) return;
        SDL_KillProcess(p, true);
        SDL_DestroyProcess(p);
        p = nullptr;
    }
};

}  // namespace

extern "C" int setup_main(void) {
    SDL_CreateDirectory("game");
    SDL_CreateDirectory("Saves");
    if (ready(look(false).sign) && play()) return 0;

    platform_gl_attributes();
    SDL_Window *win = SDL_CreateWindow("Armored Core Gen 1 Trilogy", 1280, 720, SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    SDL_GLContext gl = win ? SDL_GL_CreateContext(win) : nullptr;
    if (!gl) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Armored Core Gen 1 Trilogy", "The graphics could not be started (OpenGL 3.3). Updating the graphics driver may help.", win);
        return 1;
    }
    SDL_GL_SetSwapInterval(1);
    overlay_menu_begin(win, gl);
    ImGuiIO &io = ImGui::GetIO();

    Discs discs = look(true);
    Builder build;
    const char *shot = SDL_getenv("AC_SETUP_SHOT");     /* tests: a picture after so many drawn, then on by itself */
    int drawn = 0, rc = 0;
    Uint64 looked = SDL_GetTicks(), began = 0;
    bool quit = false, busy = false, started = false;
    std::string sign;                                   /* the discs being prepared */
    auto begin = [&] { sign = discs.sign; build.start(); busy = started = true; began = SDL_GetTicks(); };
    auto all = [&] { return discs.there[0] && discs.there[1] && discs.there[2] && !discs.copying; };
    if (all()) begin();

    while (!quit) {
        bool accept = false;
        for (SDL_Event e; SDL_PollEvent(&e); ) {
            ImGui_ImplSDL3_ProcessEvent(&e);
            if (e.type == SDL_EVENT_QUIT || (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_ESCAPE && !busy)) quit = true;
            if (e.type == SDL_EVENT_KEY_DOWN && (e.key.key == SDLK_RETURN || e.key.key == SDLK_SPACE) && !e.key.repeat) accept = true;
            if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && e.gbutton.button == SDL_GAMEPAD_BUTTON_SOUTH) accept = true;
            if (e.type == SDL_EVENT_GAMEPAD_ADDED) SDL_OpenGamepad(e.gdevice.which);
        }
        if (busy) {
            build.poll();
            if (build.done && !build.p) {
                SDL_SaveFile(BUILT, sign.data(), sign.size());   /* a disc added meanwhile: the next start */
                if (play()) break;
                build.done = false; build.error = "The game could not be started. Is an antivirus program holding it back?";
            }
            if (!build.error.empty() && !build.p) busy = false;
        } else if (SDL_GetTicks() - looked > 1500) {
            looked = SDL_GetTicks();
            const Discs now = look(false);
            if (now.sign != discs.sign) { discs = look(true); started = false; if (all()) begin(); }
        }
        const int games = discs.there[0] + discs.there[1] + discs.there[2];

        int pw = 0, ph = 0;
        SDL_GetWindowSizeInPixels(win, &pw, &ph);
        GL_FN(ViewportFn, glViewport); GL_FN(ClearColorFn, glClearColor); GL_FN(ClearFn, glClear);
        glViewport(0, 0, pw, ph);
        glClearColor(0.04f, 0.043f, 0.055f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();
        const float W = io.DisplaySize.x, H = io.DisplaySize.y, u = SDL_min(W / 1280.0f, H / 720.0f);
        ImDrawList *d = ImGui::GetBackgroundDrawList();
        const ImU32 white = IM_COL32(235, 235, 238, 255), red = IM_COL32(205, 70, 55, 255), dim = IM_COL32(150, 153, 163, 255);
        const bool click = ImGui::IsMouseReleased(ImGuiMouseButton_Left);
        centred(d, 52 * u, W / 2, H * 0.10f, white, "ARMORED CORE");
        centred(d, 20 * u, W / 2, H * 0.10f + 60 * u, IM_COL32(240, 100, 80, 255), "GEN 1 TRILOGY");

        const float cw = 300 * u, ch = 110 * u, gap = 40 * u, y = H * 0.32f;
        float x = (W - (3 * cw + 2 * gap)) / 2;
        for (int i = 0; i < 3; i++, x += cw + gap) {
            const bool here = discs.there[i];
            d->AddRectFilled(ImVec2(x, y), ImVec2(x + cw, y + ch), here ? IM_COL32(24, 32, 27, 255) : IM_COL32(20, 21, 25, 255), 8 * u);
            d->AddRect(ImVec2(x, y), ImVec2(x + cw, y + ch), here ? IM_COL32(80, 170, 105, 255) : IM_COL32(45, 47, 55, 255), 8 * u, 0, 1.5f * u);
            centred(d, 22 * u, x + cw / 2, y + 26 * u, here ? white : dim, title[i]);
            const char *note = !here ? (i == 2 && discs.second ? "Disc 1 is missing" : "Not found yet") :
                               i == 2 ? (discs.second ? "Found, both discs" : "Found, disc 1 only") : "Found";
            centred(d, 17 * u, x + cw / 2, y + 62 * u, here ? IM_COL32(120, 210, 145, 255) : dim, note);
        }
        auto button = [&](float cx, float by, const char *text, bool lit) {
            const float bw = 330 * u, bh = 52 * u;
            const ImVec2 a(cx - bw / 2, by), b(cx + bw / 2, by + bh);
            const bool over = ImGui::IsMouseHoveringRect(a, b, false);
            d->AddRectFilled(a, b, over || lit ? IM_COL32(40, 26, 26, 255) : IM_COL32(20, 21, 25, 255), 6 * u);
            d->AddRect(a, b, over || lit ? red : IM_COL32(45, 47, 55, 255), 6 * u, 0, (over || lit ? 3 : 1.5f) * u);
            centred(d, 20 * u, cx, by + 15 * u, white, text);
            return over && click;
        };
        float ty = y + ch + 50 * u;
        if (busy) {
            const float bw = 980 * u, bh = 14 * u, bx = (W - bw) / 2;
            centred(d, 24 * u, W / 2, ty, white, "Preparing your games. This happens only once.");
            centred(d, 17 * u, W / 2, ty + 40 * u, dim, build.step.c_str());
            d->AddRectFilled(ImVec2(bx, ty + 78 * u), ImVec2(bx + bw, ty + 78 * u + bh), IM_COL32(28, 30, 36, 255), 7 * u);
            if (build.part > 0.004f) d->AddRectFilled(ImVec2(bx, ty + 78 * u), ImVec2(bx + bw * SDL_min(build.part, 1.0f), ty + 78 * u + bh), red, 7 * u);
            char t[96];
            const Uint64 s = (SDL_GetTicks() - began) / 1000;
            SDL_snprintf(t, sizeof t, "%d%%     %d:%02d", (int)(build.part * 100), (int)(s / 60), (int)(s % 60));
            centred(d, 17 * u, W / 2, ty + 104 * u, dim, t);
            centred(d, 16 * u, W / 2, H - 60 * u, dim, "The code comes from your own discs and is translated for this PC. This can take 15 minutes or more. You can close");
            centred(d, 16 * u, W / 2, H - 38 * u, dim, "this window: what is finished is kept, and the next start goes on from there.");
        } else {
            if (!build.error.empty() && started) {
                centred(d, 22 * u, W / 2, ty, IM_COL32(240, 100, 80, 255), "That did not work");
                centred(d, 17 * u, W / 2, ty + 36 * u, white, build.error.c_str());
            } else if (discs.copying) {
                centred(d, 24 * u, W / 2, ty, white, "Copying your discs...");
                centred(d, 17 * u, W / 2, ty + 38 * u, dim, "This goes on by itself when they are there.");
            } else if (!games) {
                centred(d, 24 * u, W / 2, ty, white, "Put your own Armored Core discs into the \"game\" folder");
                centred(d, 17 * u, W / 2, ty + 38 * u, dim, discs.cues ? "None of the discs in there is one of these three games (American release)." :
                        "A .cue and a .bin file for each disc. They are found as soon as they are there.");
            } else {
                centred(d, 24 * u, W / 2, ty, white, games == 1 ? "One game found" : games == 2 ? "Two games found" : "All three games found");
                centred(d, 17 * u, W / 2, ty + 38 * u, dim, "You can start with what is there and add the others whenever you like.");
            }
            const float by = ty + 96 * u;
            if (discs.copying) accept = false;
            else if (games) {
                if (button(W / 2 - 185 * u, by, started ? "Try again" : "Start", true) || accept) begin();
                if (button(W / 2 + 185 * u, by, "Open the game folder", false)) SDL_OpenURL((std::string("file:///") + (SDL_GetBasePath() ? SDL_GetBasePath() : "") + "game").c_str());
            } else if (button(W / 2, by, "Open the game folder", true) || accept)
                SDL_OpenURL((std::string("file:///") + (SDL_GetBasePath() ? SDL_GetBasePath() : "") + "game").c_str());
        }
        ImGui::Render();
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        if (shot && ++drawn == SDL_atoi(shot)) {
            typedef void (APIENTRY *ReadPixelsFn)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *);
            GL_FN(ReadPixelsFn, glReadPixels);
            std::vector<Uint8> px((size_t)pw * ph * 4);
            glReadPixels(0, 0, pw, ph, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
            SDL_Surface *s = SDL_CreateSurfaceFrom(pw, ph, SDL_PIXELFORMAT_XBGR8888, px.data(), pw * 4);
            if (s) { SDL_FlipSurface(s, SDL_FLIP_VERTICAL); SDL_SaveBMP(s, "Saves/setup.bmp"); SDL_DestroySurface(s); }
        }
        SDL_GL_SwapWindow(win);
        SDL_Delay(8);
    }
    build.stop();
    overlay_shutdown();
    SDL_GL_DestroyContext(gl);
    SDL_DestroyWindow(win);
    return rc;
}
