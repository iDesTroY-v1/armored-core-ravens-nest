/* "Preparing your games": the app's first look at the player's discs.
 *
 * The games' code is translated anew at every start (translate.c, a fraction of a second).
 * What takes a moment is the pictures of the picker, which come from the player's own discs
 * too: a scene of each game's opening with its title. The games themselves draw them, without
 * a window, each in a process of its own (a game's variables can only be used once), some at
 * a time. The picture is put together as download/art.py does it on Windows. */
#include "prepare.h"
#include "platform.h"
#include "game.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>
#ifndef _WIN32
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#include <signal.h>
#endif
#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_opengl3.h"

extern "C" {
void overlay_menu_begin(SDL_Window *win, void *gl_context);
void overlay_shutdown(void);
extern volatile int *g_progress;        /* host.c: counts frames for whoever started us */
}

namespace {

/* ---- pictures: rows of floats, 0 to 255 ---- */

struct Pic {
    int w = 0, h = 0, n = 0;            /* n: numbers for each pixel */
    std::vector<float> v;
    Pic() {}
    Pic(int w_, int h_, int n_, float fill = 0) : w(w_), h(h_), n(n_), v((size_t)w_ * h_ * n_, fill) {}
    float &at(int x, int y, int c) { return v[((size_t)y * w + x) * n + c]; }
    float at(int x, int y, int c) const { return v[((size_t)y * w + x) * n + c]; }
};
float whole(float x) { return std::floor(std::clamp(x, 0.0f, 255.0f) + 0.5f); }

Pic load(const std::string &path) {
    SDL_Surface *raw = SDL_LoadBMP(path.c_str());
    SDL_Surface *s = raw ? SDL_ConvertSurface(raw, SDL_PIXELFORMAT_RGB24) : nullptr;
    SDL_DestroySurface(raw);
    if (!s) return Pic();
    Pic p(s->w, s->h, 3);
    for (int y = 0; y < s->h; y++) for (int i = 0; i < s->w * 3; i++) p.v[(size_t)y * s->w * 3 + i] = ((Uint8 *)s->pixels + y * s->pitch)[i];
    SDL_DestroySurface(s);
    return p;
}
Pic crop(const Pic &p, int x0, int y0, int x1, int y1) {
    Pic o(std::max(1, x1 - x0), std::max(1, y1 - y0), p.n);
    for (int y = 0; y < o.h; y++) for (int x = 0; x < o.w; x++) for (int c = 0; c < p.n; c++)
        o.at(x, y, c) = p.at(std::clamp(x + x0, 0, p.w - 1), std::clamp(y + y0, 0, p.h - 1), c);
    return o;
}
/* one direction: every new pixel from the old ones around it */
Pic along(const Pic &p, bool across, int size, float (*f)(float), float reach) {
    const int was = across ? p.w : p.h;
    const float scale = (float)was / size, wide = std::max(scale, 1.0f), r = reach * wide;
    Pic o(across ? size : p.w, across ? p.h : size, p.n);
    for (int i = 0; i < size; i++) {
        const float mid = (i + 0.5f) * scale;
        const int a = std::max(0, (int)(mid - r + 0.5f)), b = std::min(was, (int)(mid + r + 0.5f));
        std::vector<float> k(std::max(1, b - a));
        float sum = 0;
        for (int j = a; j < b; j++) sum += k[j - a] = f((j + 0.5f - mid) / wide);
        for (int q = 0; q < (across ? p.h : p.w); q++) for (int c = 0; c < p.n; c++) {
            float s = 0;
            for (int j = a; j < b; j++) s += k[j - a] * (across ? p.at(j, q, c) : p.at(q, j, c));
            (across ? o.at(i, q, c) : o.at(q, i, c)) = whole(s / sum);
        }
    }
    return o;
}
float sinc(float x) { x *= 3.14159265f; return std::fabs(x) < 1e-6f ? 1 : std::sin(x) / x; }
float lanczos(float x) { return std::fabs(x) < 3 ? sinc(x) * sinc(x / 3) : 0; }
Pic resized(const Pic &p, int w, int h) { return along(along(p, true, w, lanczos, 3), false, h, lanczos, 3); }
Pic blurred(const Pic &p, float sigma) {
    const int r = (int)std::ceil(sigma * 3);
    std::vector<float> k(2 * r + 1);
    float sum = 0;
    for (int i = -r; i <= r; i++) sum += k[i + r] = std::exp(-0.5f * i * i / (sigma * sigma));
    Pic a = p, b = p;
    for (int pass = 0; pass < 2; pass++) {
        for (int y = 0; y < p.h; y++) for (int x = 0; x < p.w; x++) for (int c = 0; c < p.n; c++) {
            float s = 0;
            for (int i = -r; i <= r; i++)
                s += k[i + r] * (pass ? a.at(x, std::clamp(y + i, 0, p.h - 1), c) : a.at(std::clamp(x + i, 0, p.w - 1), y, c));
            b.at(x, y, c) = s / sum;
        }
        std::swap(a, b);
    }
    return a;
}
Pic median(const Pic &p) {
    Pic o = p;
    for (int y = 0; y < p.h; y++) for (int x = 0; x < p.w; x++) for (int c = 0; c < p.n; c++) {
        float t[9];
        int n = 0;
        for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) t[n++] = p.at(std::clamp(x + i, 0, p.w - 1), std::clamp(y + j, 0, p.h - 1), c);
        std::nth_element(t, t + 4, t + 9);
        o.at(x, y, c) = t[4];
    }
    return o;
}
float grey(const Pic &p, int x, int y) { return 0.299f * p.at(x, y, 0) + 0.587f * p.at(x, y, 1) + 0.114f * p.at(x, y, 2); }

struct Style { const char *id; int frame; float centre; int tint[3]; };
const Style styles[] = {{"ac1-us", 6120, 0.45f, {230, 120, 40}}, {"acpp-us", 3070, 0.48f, {40, 190, 120}}, {"moa-us", 6500, 0.45f, {205, 40, 40}}};
const int TITLE_FRAME = 520, W = 720, H = 760;
const Style &style_of(const char *id) { for (const Style &s : styles) if (!SDL_strcmp(s.id, id)) return s; return styles[0]; }

/* The card: download/art.py, card() and title_of(). */
bool make_card(const Style &st, const std::string &scene_file, const std::string &title_file, const std::string &png) {
    const Pic scene = load(scene_file), title = load(title_file);
    if (!scene.w) return false;
    const Pic part = crop(scene, (int)(scene.w * 0.01f), (int)(scene.h * 0.02f), (int)(scene.w * 0.99f), (int)(scene.h * 0.98f));
    const int ph = (int)(H * 0.86f);
    Pic pic = median(resized(part, part.w * ph / part.h, ph));
    {   /* sharper */
        const Pic soft = blurred(pic, 2.4f);
        for (size_t i = 0; i < pic.v.size(); i++) { const float d = pic.v[i] - soft.v[i]; if (std::fabs(d) > 2) pic.v[i] = whole(pic.v[i] + d * 0.8f); }
    }
    const Pic little = resized(pic, 60, 60);
    std::vector<float> light;
    for (int y = 0; y < 60; y++) for (int x = 0; x < 60; x++) light.push_back(grey(little, x, y));
    std::sort(light.begin(), light.end());
    const float bright = std::min(1.7f, std::max(1.0f, 215 / std::max(light[(size_t)(3600 * 0.97f)], 1.0f)));
    double mean = 0;
    for (float &x : pic.v) x = whole(x * bright);
    for (int y = 0; y < pic.h; y++) for (int x = 0; x < pic.w; x++) mean += grey(pic, x, y);
    const float m = whole((float)(mean / ((double)pic.w * pic.h)));
    for (float &x : pic.v) x = whole(m + (x - m) * 1.08f);

    Pic out(W, H, 3);
    const int left = std::clamp((int)(pic.w * st.centre - W / 2.0f), 0, std::max(0, pic.w - W));
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) for (int c = 0; c < 3; c++) {
        static const float empty[3] = {6, 7, 10};
        float v = y < ph && x + left < pic.w ? pic.at(x + left, y, c) : empty[c];
        const float a = std::clamp((y / (float)H - 0.42f) / 0.38f, 0.0f, 1.0f), b = std::clamp((y / (float)H - 0.80f) / 0.20f, 0.0f, 1.0f) * 150 / 255;
        v += (std::floor(st.tint[c] * 0.20f) - v) * a;
        v += ((c == 2 ? 6 : 4) - v) * b;
        out.at(x, y, c) = v;
    }
    /* the title: the lettering at the top of the title screen, above the small print */
    if (title.w) {
        const int th = (int)(title.h * 0.562f);
        int x0 = title.w, y0 = th, x1 = 0, y1 = 0;
        Pic solid(title.w, th, 1);
        for (int y = 0; y < th; y++) for (int x = 0; x < title.w; x++) {
            const float s = std::clamp((grey(title, x, y) - 14) * 5, 0.0f, 255.0f);
            solid.at(x, y, 0) = s;
            if (s > 60) { x0 = std::min(x0, x); x1 = std::max(x1, x + 1); y0 = std::min(y0, y); y1 = std::max(y1, y + 1); }
        }
        if (x1 > x0 && y1 > y0) {
            Pic rgb = crop(title, x0, y0, x1, y1), mask = crop(solid, x0, y0, x1, y1);
            const float k = std::min(W * 0.90f / rgb.w, H * 0.36f / rgb.h);
            const int w = (int)(rgb.w * k), h = (int)(rgb.h * k), ax = (W - w) / 2, ay = (int)(H * 0.955f) - h;
            rgb = resized(rgb, w, h); mask = resized(mask, w, h);
            Pic glow(W, H, 1);
            for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) if (y + ay >= 0) glow.at(x + ax, y + ay, 0) = mask.at(x, y, 0);
            glow = blurred(glow, 14);
            for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) for (int c = 0; c < 3; c++) out.at(x, y, c) *= 1 - glow.at(x, y, 0) * 0.85f / 255;
            for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) for (int c = 0; c < 3 && y + ay >= 0; c++) {
                float &v = out.at(x + ax, y + ay, c);
                v += (rgb.at(x, y, c) - v) * mask.at(x, y, 0) / 255;
            }
        }
    }
    for (int y = H - 7; y < H; y++) for (int x = 0; x < W; x++) for (int c = 0; c < 3; c++) out.at(x, y, c) = (float)st.tint[c];

    SDL_Surface *s = SDL_CreateSurface(W, H, SDL_PIXELFORMAT_RGB24);
    if (!s) return false;
    for (int y = 0; y < H; y++) for (int i = 0; i < W * 3; i++) ((Uint8 *)s->pixels + y * s->pitch)[i] = (Uint8)whole(out.v[(size_t)y * W * 3 + i]);
    const std::string part_file = png + ".part";
    const bool ok = SDL_SavePNG(s, part_file.c_str()) && SDL_RenamePath(part_file.c_str(), png.c_str());
    SDL_DestroySurface(s);
    return ok;
}

/* ---- the screen ---- */

#define GL_FN(type, name) type name = (type)SDL_GL_GetProcAddress(#name)
typedef void (APIENTRY *ViewportFn)(GLint, GLint, GLsizei, GLsizei);
typedef void (APIENTRY *ClearColorFn)(GLfloat, GLfloat, GLfloat, GLfloat);
typedef void (APIENTRY *ClearFn)(GLbitfield);
void centred(ImDrawList *d, float size, float cx, float y, ImU32 col, const char *text) {
    const ImVec2 t = ImGui::GetFont()->CalcTextSizeA(size, FLT_MAX, 0.0f, text);
    d->AddText(ImGui::GetFont(), size, ImVec2(cx - t.x * 0.5f, y), col, text);
}

struct Shared { volatile int frame; char why[400]; };      /* written by a job, read here */
struct Job { int game, frame, skip; std::string bmp; Shared *s; int pid = 0; bool done = false; };

}  // namespace

#ifndef _WIN32
int prepare_games(const PrepareGame *games, int n, const char *art_dir,
                  void (*run)(const char *cue, const char *bmp, int frame, int skip_intros, char *why, unsigned size),
                  int *bad, char (*why)[400]) {
    std::vector<Job> jobs;
    const std::string dir = art_dir;
    std::vector<int> state(n, 0);          /* 0 nothing to do, 1 at work, 2 ready */
    int total = 0;
    SDL_CreateDirectory(art_dir);
    Shared *shared = (Shared *)mmap(nullptr, sizeof(Shared) * 2 * n, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    if (shared == MAP_FAILED) return 1;
    for (int i = 0; i < n; i++) {
        bad[i] = 0; why[i][0] = 0;
        if (!games[i].cue[0] || SDL_GetPathInfo((dir + "/" + games[i].id + ".png").c_str(), nullptr)) continue;
        state[i] = 1;
        for (int k = 0; k < 2; k++) {      /* the title first: soon there, and it shows whether the disc is good */
            Job j;
            j.game = i; j.skip = !k; j.frame = k ? style_of(games[i].id).frame : TITLE_FRAME;
            j.bmp = dir + "/" + games[i].id + (k ? "-scene.bmp" : "-title.bmp");
            j.s = &shared[i * 2 + k];
            total += j.frame;
            jobs.push_back(j);
        }
    }
    if (jobs.empty()) { munmap(shared, sizeof(Shared) * 2 * n); return 1; }
    std::stable_sort(jobs.begin(), jobs.end(), [](const Job &a, const Job &b) { return a.skip > b.skip; });

    platform_gl_attributes();
    SDL_WindowFlags flags = SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
    if (ON_ANDROID) flags |= SDL_WINDOW_FULLSCREEN;
    SDL_Window *win = SDL_CreateWindow("Armored Core Gen 1 Trilogy", 1280, 720, flags);
    SDL_GLContext gl = win ? SDL_GL_CreateContext(win) : nullptr;
    if (!gl) { if (win) SDL_DestroyWindow(win); munmap(shared, sizeof(Shared) * 2 * n); return 1; }      /* the menu says what is wrong */
    SDL_GL_SetSwapInterval(1);
    overlay_menu_begin(win, gl);
    ImGuiIO &io = ImGui::GetIO();

    const int cores = std::clamp(SDL_GetNumLogicalCPUCores() - 2, 1, 4);
    bool quit = false;
    float part = 0;
    const char *shot = SDL_getenv("AC_SETUP_SHOT");      /* tests: a picture after so many drawn */
    int drawn = 0;
    const Uint64 t0 = SDL_GetTicks();
    while (!quit) {
        for (SDL_Event e; SDL_PollEvent(&e); ) {
            ImGui_ImplSDL3_ProcessEvent(&e);
            if (e.type == SDL_EVENT_QUIT) quit = true;
        }
        /* the jobs: start, look after */
        int running = 0, left = 0;
        for (Job &j : jobs) if (j.pid > 0) {
            int code = 0;
            if (waitpid(j.pid, &code, WNOHANG) != j.pid) { running++; continue; }
            j.pid = 0; j.done = true;
            if (j.s->why[0]) { bad[j.game] = 1; SDL_strlcpy(why[j.game], j.s->why, 400); }
            else if (!WIFEXITED(code) || WEXITSTATUS(code)) fprintf(stderr, "[prepare] %s: ended with %x\n", games[j.game].id, code);
        }
        for (Job &j : jobs) {
            if (j.done || j.pid) continue;
            if (bad[j.game]) { j.done = true; continue; }
            if (running >= cores) { left++; continue; }
            fflush(nullptr);
            const pid_t p = fork();
            if (p == 0) {                  /* only the C code of the game runs here: no window, no Android */
                g_progress = &j.s->frame;
                run(games[j.game].cue, j.bmp.c_str(), j.frame, j.skip, j.s->why, sizeof j.s->why);
                _exit(6);
            }
            if (p < 0) { j.done = true; fprintf(stderr, "[prepare] no new process\n"); continue; }
            j.pid = p; running++;
        }
        for (int i = 0; i < n; i++) {      /* both pictures of a game there: its card */
            if (state[i] != 1) continue;
            bool all = true;
            for (const Job &j : jobs) if (j.game == i && !j.done) all = false;
            if (!all) continue;
            const std::string base = dir + "/" + games[i].id;
            if (!bad[i]) make_card(style_of(games[i].id), base + "-scene.bmp", base + "-title.bmp", base + ".png");
            SDL_RemovePath((base + "-scene.bmp").c_str());
            SDL_RemovePath((base + "-title.bmp").c_str());
            state[i] = 2;
        }
        if (!running && !left && std::none_of(state.begin(), state.end(), [](int s) { return s == 1; })) break;
        float gone = 0;
        for (const Job &j : jobs) gone += j.done ? j.frame : std::min((int)j.s->frame, j.frame);
        part = std::max(part, gone / total);

        int pw = 0, ph = 0;
        SDL_GetWindowSizeInPixels(win, &pw, &ph);
        GL_FN(ViewportFn, glViewport); GL_FN(ClearColorFn, glClearColor); GL_FN(ClearFn, glClear);
        glViewport(0, 0, pw, ph);
        glClearColor(0.04f, 0.043f, 0.055f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();
        const float w = io.DisplaySize.x, h = io.DisplaySize.y, u = std::min(w / 1280.0f, h / 720.0f);
        ImDrawList *d = ImGui::GetBackgroundDrawList();
        const ImU32 white = IM_COL32(235, 235, 238, 255), red = IM_COL32(205, 70, 55, 255), dim = IM_COL32(150, 153, 163, 255), green = IM_COL32(120, 210, 145, 255);
        centred(d, 52 * u, w / 2, h * 0.10f, white, "ARMORED CORE");
        centred(d, 20 * u, w / 2, h * 0.10f + 60 * u, IM_COL32(240, 100, 80, 255), "GEN 1 TRILOGY");
        const float cw = 300 * u, ch = 110 * u, gap = 40 * u, y = h * 0.32f;
        float x = (w - (n * cw + (n - 1) * gap)) / 2;
        for (int i = 0; i < n; i++, x += cw + gap) {
            const bool here = games[i].cue[0] != 0, good = here && !bad[i];
            float mine = 0, all = 1;
            for (const Job &j : jobs) if (j.game == i) { mine += j.done ? j.frame : std::min((int)j.s->frame, j.frame); all += j.frame; }
            d->AddRectFilled(ImVec2(x, y), ImVec2(x + cw, y + ch), good ? IM_COL32(24, 32, 27, 255) : IM_COL32(20, 21, 25, 255), 8 * u);
            d->AddRect(ImVec2(x, y), ImVec2(x + cw, y + ch), good ? IM_COL32(80, 170, 105, 255) : bad[i] ? red : IM_COL32(45, 47, 55, 255), 8 * u, 0, 1.5f * u);
            centred(d, 22 * u, x + cw / 2, y + 26 * u, here ? white : dim, games[i].title);
            char t[40];
            SDL_snprintf(t, sizeof t, "%d%%", (int)(100 * mine / all));
            centred(d, 17 * u, x + cw / 2, y + 62 * u, good ? green : dim, !here ? "Not on this device" : bad[i] ? "Can't be used" : state[i] == 1 ? t : "Ready");
        }
        const float ty = y + ch + 50 * u, bw = 980 * u, bh = 14 * u, bx = (w - bw) / 2;
        centred(d, 24 * u, w / 2, ty, white, "Preparing your games. This happens only once.");
        d->AddRectFilled(ImVec2(bx, ty + 60 * u), ImVec2(bx + bw, ty + 60 * u + bh), IM_COL32(28, 30, 36, 255), 7 * u);
        if (part > 0.012f) d->AddRectFilled(ImVec2(bx, ty + 60 * u), ImVec2(bx + bw * std::min(part, 1.0f), ty + 60 * u + bh), red, 7 * u);
        centred(d, 17 * u, w / 2, h - 60 * u, dim, "This app contains no games. Everything here is made from your own discs.");
        ImGui::Render();
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        if (shot && ++drawn == SDL_atoi(shot)) {
            typedef void (APIENTRY *ReadPixelsFn)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *);
            GL_FN(ReadPixelsFn, glReadPixels);
            std::vector<Uint8> px((size_t)pw * ph * 4);
            glReadPixels(0, 0, pw, ph, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
            SDL_Surface *s = SDL_CreateSurfaceFrom(pw, ph, SDL_PIXELFORMAT_XBGR8888, px.data(), pw * 4);
            if (s) { SDL_FlipSurface(s, SDL_FLIP_VERTICAL); SDL_SaveBMP(s, platform_path("Saves/setup.bmp")); SDL_DestroySurface(s); }
        }
        SDL_GL_SwapWindow(win);
        SDL_Delay(8);
    }
    for (Job &j : jobs) if (j.pid > 0) { kill(j.pid, SIGKILL); waitpid(j.pid, nullptr, 0); }
    fprintf(stderr, "[prepare] %.1f s\n", (double)(SDL_GetTicks() - t0) / 1000);
    overlay_shutdown();
    SDL_GL_DestroyContext(gl);
    SDL_DestroyWindow(win);
    SDL_GL_ResetAttributes();
    munmap(shared, sizeof(Shared) * 2 * n);
    return !quit;
}
#else
int prepare_games(const PrepareGame *, int n, const char *, void (*)(const char *, const char *, int, int, char *, unsigned), int *bad, char (*why)[400]) {
    for (int i = 0; i < n; i++) { bad[i] = 0; why[i][0] = 0; }
    return 1;
}
#endif
