#include "menu.h"
#include "platform.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>
#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_opengl3.h"

/* the in-game settings panel (runtime/overlay.cpp) and the settings file (input.c) */
extern "C" {
extern int g_panel;                     /* panel.c */
int input_letters(uint32_t id);        /* input.c */
void input_letters_apply(uint32_t id);
void input_letters_set(uint32_t id, int nintendo);
extern int g_fullscreen;
int input_ini_set(const char *section, const char *key, const char *value);
void overlay_menu_begin(SDL_Window *win, void *gl_context);
void overlay_shutdown(void);
void overlay_set_open(int on);
int overlay_is_open(void);
int overlay_busy(void);
int overlay_event(const SDL_Event *e);
void overlay_draw(void);
void input_init(const char *ini_path);
}

namespace {

struct Art { GLuint tex = 0, soft = 0; int w = 0, h = 0; };   /* soft: small and blurred, for the backdrop */

#define GL_FN(type, name) type name = (type)SDL_GL_GetProcAddress(#name)
typedef void (APIENTRY *GenTexturesFn)(GLsizei, GLuint *);
typedef void (APIENTRY *BindTextureFn)(GLenum, GLuint);
typedef void (APIENTRY *TexParameteriFn)(GLenum, GLenum, GLint);
typedef void (APIENTRY *PixelStoreiFn)(GLenum, GLint);
typedef void (APIENTRY *TexImage2DFn)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *);
typedef void (APIENTRY *ViewportFn)(GLint, GLint, GLsizei, GLsizei);
typedef void (APIENTRY *ClearColorFn)(GLfloat, GLfloat, GLfloat, GLfloat);
typedef void (APIENTRY *ClearFn)(GLbitfield);

/* A small copy of the picture, blurred until its lettering can't be read: stretched over the
 * whole window behind the cards. Three passes of a box are close to a real blur. */
GLuint soft_copy(SDL_Surface *from) {
    const int w = 256, h = SDL_max(1, from->h * w / SDL_max(1, from->w)), radius = 4;
    SDL_Surface *half = SDL_ScaleSurface(from, w * 2, h * 2, SDL_SCALEMODE_LINEAR);
    SDL_Surface *s = half ? SDL_ScaleSurface(half, w, h, SDL_SCALEMODE_LINEAR) : nullptr;
    SDL_DestroySurface(half);
    if (!s) return 0;
    Uint8 *tmp = (Uint8 *)SDL_malloc((size_t)w * h * 4), *out = (Uint8 *)SDL_malloc((size_t)w * h * 4);
    GLuint tex = 0;
    if (tmp && out) {
        for (int y = 0; y < h; y++) SDL_memcpy(out + y * w * 4, (Uint8 *)s->pixels + y * s->pitch, (size_t)w * 4);
        for (int pass = 0; pass < 6; pass++) {
            const bool across = pass % 2 == 0;
            const int len = across ? w : h;
            for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) for (int c = 0; c < 3; c++) {
                int sum = 0;
                for (int k = -radius; k <= radius; k++) {
                    const int p = SDL_clamp((across ? x : y) + k, 0, len - 1);
                    sum += out[((across ? y : p) * w + (across ? p : x)) * 4 + c];
                }
                tmp[(y * w + x) * 4 + c] = (Uint8)((sum + radius) / (2 * radius + 1));
            }
            Uint8 *t = tmp; tmp = out; out = t;
        }
        for (int i = 0; i < w * h; i++) out[i * 4 + 3] = 255;
        GL_FN(GenTexturesFn, glGenTextures);
        GL_FN(BindTextureFn, glBindTexture);
        GL_FN(TexParameteriFn, glTexParameteri);
        GL_FN(TexImage2DFn, glTexImage2D);
        glGenTextures(1, &tex);
        glBindTexture(GL_TEXTURE_2D, tex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, 0x812F);   /* clamp to edge */
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, 0x812F);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, out);
    }
    SDL_free(tmp);
    SDL_free(out);
    SDL_DestroySurface(s);
    return tex;
}

/* The picked game's cover fills the window behind everything, dark, drifting slowly; the
 * others fade out as the choice moves. */
void backdrop(ImDrawList *d, const Art *art, int count, int sel, float *shown, float W, float H, float dt) {
    const float t = (float)(SDL_GetTicks() % 3600000) / 1000.0f;
    for (int i = 0; i < count; i++) {
        const float want = i == sel ? 1.0f : 0.0f;
        shown[i] += (want - shown[i]) * SDL_min(1.0f, dt * 5.0f);
        if (!art[i].soft || shown[i] < 0.004f) continue;
        /* fill the window whatever its shape, a little larger so that there is room to drift */
        const float s = SDL_max(W / art[i].w, H / art[i].h) * 1.15f;
        const float w = art[i].w * s, h = art[i].h * s;
        const float x = (W - w) * (0.5f + 0.35f * SDL_sinf(t * 0.11f)), y = (H - h) * (0.40f + 0.15f * SDL_sinf(t * 0.07f));
        d->AddImage((ImTextureID)art[i].soft, ImVec2(x, y), ImVec2(x + w, y + h), ImVec2(0, 0), ImVec2(1, 1),
                    IM_COL32(255, 255, 255, (int)(shown[i] * 200)));
    }
    const ImU32 edge = IM_COL32(8, 9, 12, 205), middle = IM_COL32(8, 9, 12, 45);
    d->AddRectFilledMultiColor(ImVec2(0, 0), ImVec2(W, H * 0.5f), edge, edge, middle, middle);
    d->AddRectFilledMultiColor(ImVec2(0, H * 0.5f), ImVec2(W, H), middle, middle, edge, edge);
}

Art load_art(const char *path) {
    Art art;
    if (!path || !*path) return art;
    SDL_Surface *raw = SDL_LoadPNG(path);
    if (!raw) return art;
    SDL_Surface *s = SDL_ConvertSurface(raw, SDL_PIXELFORMAT_RGBA32);
    SDL_DestroySurface(raw);
    if (!s) return art;
    GL_FN(GenTexturesFn, glGenTextures);
    GL_FN(BindTextureFn, glBindTexture);
    GL_FN(TexParameteriFn, glTexParameteri);
    GL_FN(PixelStoreiFn, glPixelStorei);
    GL_FN(TexImage2DFn, glTexImage2D);
    glGenTextures(1, &art.tex);
    glBindTexture(GL_TEXTURE_2D, art.tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, s->pitch / 4);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, s->w, s->h, 0, GL_RGBA, GL_UNSIGNED_BYTE, s->pixels);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    art.w = s->w;
    art.h = s->h;
    art.soft = soft_copy(s);
    SDL_DestroySurface(s);
    return art;
}

void centred(ImDrawList *d, float size, float cx, float y, ImU32 col, const char *text) {
    ImVec2 t = ImGui::GetFont()->CalcTextSizeA(size, FLT_MAX, 0.0f, text);
    d->AddText(ImGui::GetFont(), size, ImVec2(cx - t.x * 0.5f, y), col, text);
}

}  // namespace

int trilogy_menu(const MenuEntry *entries, int count, const char *ini_path, int *disc) {
    *disc = 0;
    input_init(ini_path);
    platform_gl_attributes();
    SDL_WindowFlags flags = SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
    if (ON_ANDROID) flags |= SDL_WINDOW_FULLSCREEN;
    else flags |= SDL_WINDOW_HIDDEN;
    SDL_Window *win = SDL_CreateWindow("Armored Core Gen 1 Trilogy", 1280, 720, flags);
    SDL_GLContext gl = win ? SDL_GL_CreateContext(win) : nullptr;
    int picked = -1;
    if (!gl) {
        /* no menu without OpenGL 3.3; the game reports that itself */
        if (win) SDL_DestroyWindow(win);
        for (int i = 0; i < count; i++) if (!entries[i].note) return i;
        return -1;
    }
    if (!ON_ANDROID) {
        if (g_fullscreen) platform_fullscreen(win, 1);
        SDL_ShowWindow(win);
        SDL_RaiseWindow(win);
    }
    SDL_GL_SetSwapInterval(1);
    overlay_menu_begin(win, gl);
    ImGuiIO &io = ImGui::GetIO();

    Art art[8];
    if (count > 8) count = 8;
    int sel = -1;
    for (int i = 0; i < count; i++) {
        art[i] = load_art(entries[i].art);
        if (sel < 0 && !entries[i].note) sel = i;
    }
    if (sel < 0) sel = 0;
    bool done = false;
    int on_button = 0;                  /* 1 settings, 2 games folder (Android) */
    float shown[8] = {};                /* how much of each game's backdrop is there */
    bool fullscreen = g_fullscreen != 0;
    enum { LEFT, RIGHT, UP, DOWN, ACCEPT, BACK };
    int choosing = -1, dsel = 0;        /* a two-disc game's card was picked: which disc? */
    auto pick = [&](int i) {
        sel = i;
        if (entries[i].discs) {
            choosing = i;
            dsel = entries[i].discs & 1 ? 0 : 1;
        } else {
            picked = i, done = true;
        }
    };
    auto pick_disc = [&](int d) {
        if (entries[choosing].discs & (1 << d)) *disc = d, picked = choosing, done = true;
    };
    auto act = [&](int what) {
        if (choosing >= 0) {
            if (what == BACK) choosing = -1;
            else if (what == ACCEPT) pick_disc(dsel);
            else if ((what == LEFT || what == RIGHT) && (entries[choosing].discs & (what == LEFT ? 1 : 2)))
                dsel = what == LEFT ? 0 : 1;
            return;
        }
        if (what == BACK) done = true;
        else if (what == UP) on_button = 0;
        else if (what == DOWN) on_button = on_button ? on_button : 1;
        else if (what == ACCEPT) {
            if (on_button == 2) platform_choose_games();
            else if (on_button) overlay_set_open(1);
            else if (!entries[sel].note) pick(sel);
        } else if (on_button) {
            if (ON_ANDROID) on_button = what == LEFT ? 1 : 2;
        } else {
            int dir = what == LEFT ? -1 : 1;
            for (int i = sel + dir; i >= 0 && i < count; i += dir)
                if (!entries[i].note) { sel = i; break; }
        }
    };

    SDL_Gamepad *pads[8] = {};
    int npads = 0, stick_x = 0, stick_y = 0;
    bool armed = false;                 /* accept was pressed here, act on release */
    ImVec2 last_mouse(-1, -1);
#ifdef ACRECOMP_AS_ANDROID              /* tests on a PC: a controller to ask about */
    if (SDL_getenv("AC_TEST_PAD")) {
        SDL_VirtualJoystickDesc pad;
        SDL_INIT_INTERFACE(&pad);
        pad.type = SDL_JOYSTICK_TYPE_GAMEPAD; pad.naxes = SDL_GAMEPAD_AXIS_COUNT; pad.nbuttons = SDL_GAMEPAD_BUTTON_COUNT; pad.name = "Test pad";
        SDL_AttachVirtualJoystick(&pad);
    }
#endif
    SDL_JoystickID ask = 0;             /* a controller whose letters are not known (input.c) */
    while (!done) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) { done = true; continue; }
            if (ask && !overlay_is_open()) {        /* which face button is the bottom one? */
                if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && e.gbutton.which == ask) {
                    if (e.gbutton.button == SDL_GAMEPAD_BUTTON_SOUTH || e.gbutton.button == SDL_GAMEPAD_BUTTON_EAST) {
                        input_letters_set(ask, e.gbutton.button == SDL_GAMEPAD_BUTTON_EAST);
                        ask = 0;
                    }
                    continue;
                }
                if (e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_MOUSE_BUTTON_UP) { ask = 0; continue; }  /* not now */
                if (e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION) continue;
            }
            if (overlay_is_open()) {
                const bool back = e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_AC_BACK;   /* (Esc, B: overlay.cpp) */
                if (back && !overlay_busy()) overlay_set_open(0);
                else {
                    if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_AC_BACK) {    /* closes the open list first */
                        e.key.key = SDLK_ESCAPE; e.key.scancode = SDL_SCANCODE_ESCAPE;
                        overlay_event(&e);
                        e.type = SDL_EVENT_KEY_UP; e.key.down = false;
                    }
                    overlay_event(&e);
                }
                armed = false;
                continue;
            }
            ImGui_ImplSDL3_ProcessEvent(&e);
            if (e.type == SDL_EVENT_GAMEPAD_ADDED && npads < 8) {
                input_letters_apply(e.gdevice.which);
                SDL_Gamepad *p = SDL_OpenGamepad(e.gdevice.which);
                if (p) pads[npads++] = p;
                if (ON_ANDROID && p && input_letters(e.gdevice.which) < 0) ask = e.gdevice.which;
            } else if (e.type == SDL_EVENT_KEY_DOWN) {
                SDL_Keycode k = e.key.key;
                if (k == SDLK_LEFT || k == SDLK_A) act(LEFT);
                else if (k == SDLK_RIGHT || k == SDLK_D) act(RIGHT);
                else if (k == SDLK_UP || k == SDLK_W) act(UP);
                else if (k == SDLK_DOWN || k == SDLK_S) act(DOWN);
                else if (e.key.repeat) continue;
                else if (k == SDLK_AC_BACK && choosing < 0) overlay_set_open(1);    /* as in the games */
                else if (k == SDLK_ESCAPE || k == SDLK_AC_BACK) act(BACK);
                else if (k == SDLK_F11 || (k == SDLK_RETURN && (e.key.mod & SDL_KMOD_ALT))) g_fullscreen = !g_fullscreen;
                else if (k == SDLK_RETURN || k == SDLK_SPACE) armed = true;
            } else if (e.type == SDL_EVENT_KEY_UP && armed &&
                       (e.key.key == SDLK_RETURN || e.key.key == SDLK_SPACE)) {
                armed = false;
                act(ACCEPT);
            } else if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
                if (e.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_LEFT) act(LEFT);
                else if (e.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_RIGHT) act(RIGHT);
                else if (e.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_UP) act(UP);
                else if (e.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_DOWN) act(DOWN);
                else if (e.gbutton.button == SDL_GAMEPAD_BUTTON_EAST) act(BACK);
                else if (e.gbutton.button == SDL_GAMEPAD_BUTTON_SOUTH) armed = true;
            } else if (e.type == SDL_EVENT_GAMEPAD_BUTTON_UP && armed &&
                       e.gbutton.button == SDL_GAMEPAD_BUTTON_SOUTH) {
                armed = false;
                act(ACCEPT);
            } else if (e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION &&
                       (e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTX || e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTY)) {
                const bool across = e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTX;
                int &held = across ? stick_x : stick_y;
                const int now = e.gaxis.value > 20000 ? 1 : e.gaxis.value < -20000 ? -1 : 0;
                if (now && now != held) act(across ? (now < 0 ? LEFT : RIGHT) : (now < 0 ? UP : DOWN));
                if (now || SDL_abs(e.gaxis.value) < 10000) held = now;
            }
        }

        static int panel_was = -1;          /* the second screen shows the title meanwhile */
        if (panel_was != g_panel) platform_panel_on(panel_was = g_panel);
        if ((g_fullscreen != 0) != fullscreen) {
            fullscreen = g_fullscreen != 0;
            platform_fullscreen(win, fullscreen);
            input_ini_set("graphics", "fullscreen", fullscreen ? "true" : "false");
        }
        const bool panel = overlay_is_open() != 0;
        int pw = 0, ph = 0;
        SDL_GetWindowSizeInPixels(win, &pw, &ph);
        GL_FN(ViewportFn, glViewport);
        GL_FN(ClearColorFn, glClearColor);
        GL_FN(ClearFn, glClear);
        glViewport(0, 0, pw, ph);
        glClearColor(0.04f, 0.043f, 0.055f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        if (panel) {
            overlay_draw();
            SDL_GL_SwapWindow(win);
            SDL_Delay(8);
            continue;
        }
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();
        const float W = io.DisplaySize.x, H = io.DisplaySize.y;
        const float u = SDL_min(W / 1280.0f, H / 720.0f);
        ImDrawList *d = ImGui::GetBackgroundDrawList();
        backdrop(d, art, count, sel, shown, W, H, io.DeltaTime);
        centred(d, 52 * u, W / 2, H * 0.10f, IM_COL32(235, 235, 238, 255), "ARMORED CORE");
        centred(d, 20 * u, W / 2, H * 0.10f + 60 * u, IM_COL32(240, 100, 80, 255), "GEN 1 TRILOGY");

        const bool mouse_moved = io.MousePos.x != last_mouse.x || io.MousePos.y != last_mouse.y;
        last_mouse = io.MousePos;
        const bool click = ImGui::IsMouseReleased(ImGuiMouseButton_Left);
        const ImU32 white = IM_COL32(235, 235, 238, 255), red = IM_COL32(205, 70, 55, 255);
        const ImU32 dim = IM_COL32(125, 128, 138, 255);
        /* a button-shaped box; true while the mouse is on it */
        auto box = [&](float x, float y, float w, float h, bool lit) {
            d->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + h),
                             lit ? IM_COL32(40, 26, 26, 255) : IM_COL32(20, 21, 25, 255), 6 * u);
            d->AddRect(ImVec2(x, y), ImVec2(x + w, y + h),
                       lit ? red : IM_COL32(45, 47, 55, 255), 6 * u, 0, lit ? 3 * u : 1.5f);
            return ImGui::IsMouseHoveringRect(ImVec2(x, y), ImVec2(x + w, y + h), false);
        };
        const float cw = 300 * u, ch = 380 * u, gap = 40 * u;
        const bool chooser = choosing >= 0;     /* as it was when this frame began */
        float x = (W - (count * cw + (count - 1) * gap)) / 2;
        const float y = H * 0.27f;
        for (int i = 0; i < count; i++, x += cw + gap) {
            const bool ready = !entries[i].note;
            const bool over = ImGui::IsMouseHoveringRect(ImVec2(x, y), ImVec2(x + cw, y + ch), false);
            if (over && ready && choosing < 0) {
                if (mouse_moved) sel = i, on_button = 0;
                if (click) pick(i);
            }
            d->AddRectFilled(ImVec2(x, y), ImVec2(x + cw, y + ch),
                             i == sel && !on_button ? IM_COL32(40, 26, 26, 255) : IM_COL32(20, 21, 25, 255), 8 * u);
            d->AddRect(ImVec2(x, y), ImVec2(x + cw, y + ch),
                       i == sel && !on_button ? IM_COL32(205, 70, 55, 255) : IM_COL32(45, 47, 55, 255), 8 * u, 0,
                       i == sel && !on_button ? 3 * u : 1.5f);
            float ty = y + ch / 2 - 12 * u;
            if (art[i].tex) {
                const float box_w = cw - 30 * u, box_h = ch - 90 * u;
                const float s = SDL_min(box_w / art[i].w, box_h / art[i].h);
                const ImVec2 a(x + (cw - art[i].w * s) / 2, y + 15 * u + (box_h - art[i].h * s) / 2);
                d->AddImage((ImTextureID)art[i].tex, a, ImVec2(a.x + art[i].w * s, a.y + art[i].h * s),
                            ImVec2(0, 0), ImVec2(1, 1), ready ? IM_COL32_WHITE : IM_COL32(90, 90, 90, 255));
                ty = y + ch - 62 * u;
            }
            centred(d, 22 * u, x + cw / 2, ty,
                    ready ? IM_COL32(235, 235, 238, 255) : IM_COL32(110, 112, 120, 255), entries[i].title);
            if (!ready)
                centred(d, 16 * u, x + cw / 2, ty + 30 * u, IM_COL32(110, 112, 120, 255), entries[i].note);
        }
        for (int b = 1; b <= (ON_ANDROID ? 2 : 1); b++) {
            const float bw = 220 * u, bh = 46 * u, by = y + ch + 28 * u;
            const float cx = W / 2 + (ON_ANDROID ? (b == 1 ? -1 : 1) * (bw / 2 + 14 * u) : 0);
            if (box(cx - bw / 2, by, bw, bh, on_button == b) && !chooser && choosing < 0) {
                if (mouse_moved) on_button = b;
                if (click) { if (b == 1) overlay_set_open(1); else platform_choose_games(); }
            }
            centred(d, 20 * u, cx, by + 12 * u, white, b == 1 ? "SETTINGS" : "GAMES FOLDER");
        }
        if (chooser) {
            static const char *const name[2] = { "DISC 1", "DISC 2" };
            static const char *const what[2] = { "Story and Arena", "EX Arena" };
            const float pw2 = 640 * u, ph2 = 270 * u, px = (W - pw2) / 2, py = (H - ph2) / 2;
            d->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), IM_COL32(0, 0, 0, 205));
            d->AddRectFilled(ImVec2(px, py), ImVec2(px + pw2, py + ph2), IM_COL32(16, 17, 21, 255), 10 * u);
            d->AddRect(ImVec2(px, py), ImVec2(px + pw2, py + ph2), IM_COL32(45, 47, 55, 255), 10 * u, 0, 1.5f);
            centred(d, 28 * u, W / 2, py + 26 * u, white, entries[choosing].title);
            const float dw = 270 * u, dh = 130 * u;
            for (int n = 0; n < 2; n++) {
                const float dx = px + 35 * u + n * (dw + 30 * u), dy = py + 90 * u;
                const bool there = entries[choosing].discs & (1 << n);
                if (box(dx, dy, dw, dh, dsel == n) && there) {
                    if (mouse_moved) dsel = n;
                    if (click) pick_disc(n);
                }
                centred(d, 30 * u, dx + dw / 2, dy + 32 * u, there ? white : dim, name[n]);
                centred(d, 17 * u, dx + dw / 2, dy + 82 * u, dim, there ? what[n] : "Disc not found");
            }
            centred(d, 15 * u, W / 2, py + ph2 - 32 * u, dim, ON_ANDROID ? "Bottom button: play     Right button: back" : "Enter or A: play     Esc or B: back");
        } else if (ask) {
            const float pw2 = 640 * u, ph2 = 250 * u, px = (W - pw2) / 2, py = (H - ph2) / 2;
            d->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), IM_COL32(0, 0, 0, 205));
            d->AddRectFilled(ImVec2(px, py), ImVec2(px + pw2, py + ph2), IM_COL32(16, 17, 21, 255), 10 * u);
            d->AddRect(ImVec2(px, py), ImVec2(px + pw2, py + ph2), IM_COL32(45, 47, 55, 255), 10 * u, 0, 1.5f);
            centred(d, 28 * u, px + pw2 * 0.60f, py + 62 * u, white, "Press the bottom button");
            centred(d, 17 * u, px + pw2 * 0.60f, py + 116 * u, dim, "The lowest of the four on the right,");
            centred(d, 17 * u, px + pw2 * 0.60f, py + 140 * u, dim, "where Cross is on a PlayStation pad.");
            centred(d, 17 * u, px + pw2 * 0.60f, py + 176 * u, dim, "Asked once, so every button is in its place.");
            const ImVec2 c(px + 118 * u, py + ph2 / 2);
            for (int i = 0; i < 4; i++) {
                const ImVec2 b(c.x + (i == 1 ? 46 : i == 3 ? -46 : 0) * u, c.y + (i == 0 ? 46 : i == 2 ? -46 : 0) * u);
                if (i == 0) d->AddCircleFilled(b, 24 * u, red, 32);
                else d->AddCircle(b, 24 * u, dim, 32, 2 * u);
            }
        } else {
            centred(d, 16 * u, W / 2, H - 34 * u, IM_COL32(180, 183, 192, 255), ON_ANDROID ? "D-pad: choose     Bottom button: select     Right button: quit     Back: settings" : "Arrows or d-pad: choose     Enter or A: select     Esc or B: quit");
        }
        ImGui::Render();

        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        SDL_GL_SwapWindow(win);
        SDL_Delay(8);
    }

    overlay_shutdown();
    for (int i = 0; i < npads; i++) SDL_CloseGamepad(pads[i]);
    SDL_GL_DestroyContext(gl);
    SDL_DestroyWindow(win);
    SDL_GL_ResetAttributes();

    /* the game opens controllers when told they were added: tell it again */
    SDL_PumpEvents();
    SDL_FlushEvents(SDL_EVENT_FIRST + 1, SDL_EVENT_LAST);
    int n = 0;
    SDL_JoystickID *ids = SDL_GetGamepads(&n);
    for (int i = 0; ids && i < n; i++) {
        SDL_Event add;
        SDL_zero(add);
        add.type = SDL_EVENT_GAMEPAD_ADDED;
        add.gdevice.which = ids[i];
        SDL_PushEvent(&add);
    }
    SDL_free(ids);
    return picked;
}

/* A picture as a texture (tex: the one to fill again, or 0), for the save states' page. The
 * game's renderer is running meanwhile: what it had set is put back. */
extern "C" unsigned picture_texture(unsigned tex, const uint32_t *rgba, int w, int h) {
    typedef void (APIENTRY *GetIntegervFn)(GLenum, GLint *);
    GL_FN(GenTexturesFn, glGenTextures);
    GL_FN(BindTextureFn, glBindTexture);
    GL_FN(TexParameteriFn, glTexParameteri);
    GL_FN(PixelStoreiFn, glPixelStorei);
    GL_FN(TexImage2DFn, glTexImage2D);
    GL_FN(GetIntegervFn, glGetIntegerv);
    GLuint t = tex;
    GLint bound = 0, row = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &bound);
    glGetIntegerv(GL_UNPACK_ROW_LENGTH, &row);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    if (!t) glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, 0x812F);   /* clamp to edge */
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, 0x812F);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, row);
    glBindTexture(GL_TEXTURE_2D, (GLuint)bound);
    return t;
}
