/* In-game settings overlay (Dear ImGui). F1, or Start + Select on a gamepad,
 * opens it; the game is paused while it is open. Every change is written to
 * acrecomp.ini at once (comments are kept) and takes effect immediately. */
#include "glr.h"
#include "platform.h"
#include "state.h"
#include <SDL3/SDL.h>
#include <imgui.h>
#include <imgui_internal.h>   /* SetFocusID, NavInitWindow */
#include <imgui_impl_sdl3.h>
#include <imgui_impl_opengl3.h>
#include <initializer_list>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

extern "C" {
int input_letters(uint32_t id);        /* input.c */
void input_letters_apply(uint32_t id);
void input_letters_set(uint32_t id, int nintendo);
int hplus_level(void);
void hplus_set_level(int level);
int game_has_language_menu(void);
const char *game_title(void);
int game_can_import(void);
void memcard_slot2(int which);
int memcard_slot2_now(void);
int game_has_logo_copy(void);
int game_screen_lines(void);
extern int g_battery_saver;
#define MAX_SCALE (ON_ANDROID ? 5 : 8)      /* as in hw.h */
extern int g_render_scale, g_linear_filter, g_widescreen, g_fullscreen, g_hide_logo_shadow, g_pause_unfocused, g_gpu_renderer, g_antialias, g_skip_intros, g_interp;
void host_reshow(void);
int host_lowered(void);
int glr_samples(void);
void glr_to_window(void);
extern int g_battery_saver;
int host_screen_scale(void);
void gpu_set_scale(int scale);
int gpu_scale(void);
void host_toggle_fullscreen(void);
const char *input_button_name(int i);
int input_button_count(void);
const char *input_ini_path(void);
void input_reload(void);
void input_hold_buttons(void);
void input_pad_layout(int console);
int input_ini_set(const char *section, const char *key, const char *value);
const char *input_ini_get(const char *section, const char *key, const char *def);
int input_ini_keys_for(const char *section, const char *button, char (*keys_out)[48], int max);
}


static void help_text(const char *fmt, ...) IM_FMTARGS(1);
static SDL_Window *ov_win;
static int select_tab = -1;   /* tests: open on this tab */
static bool ov_ready, ov_open, ov_quit, ov_to_menu;
static bool in_menu;          /* opened from the game picker: no game is running yet */
static float cur_scale = 1;   /* the style's current scale */

/* Waiting for a key / gamepad control to bind to a PS1 button. */
static enum { LISTEN_NONE, LISTEN_KEY, LISTEN_PAD } listen_kind;
static int listen_btn;
static bool listen_menu;   /* the key goes to [menu_keys] */

/* Buttons in a friendlier order than the pad's bit order, with what they do in this game. */
static const struct { const char *name, *label; } BUTTONS[] = {
    {"up", "Up (forward)"}, {"down", "Down (back)"}, {"left", "Left (turn left)"}, {"right", "Right (turn right)"},
    {"l1", "L1 (strafe left)"}, {"r1", "R1 (strafe right)"}, {"l2", "L2 (look up)"}, {"r2", "R2 (look down)"},
    {"cross", "Cross (boost)"}, {"square", "Square (right weapon)"}, {"triangle", "Triangle (left weapon)"},
    {"circle", "Circle (switch weapon)"}, {"start", "Start"}, {"select", "Select"},
};
static const int NB = sizeof BUTTONS / sizeof BUTTONS[0];

/* ---- looks: the game picker's colours ---- */

static int page;            /* the section shown: an index into PAGES */

static void apply_theme(float scale) {
    ImGuiStyle &st = ImGui::GetStyle();
    st = ImGuiStyle();
    ImGui::StyleColorsDark();
    st.FontSizeBase = 18;
    st.WindowPadding = ImVec2(12, 9);
    st.FramePadding = ImVec2(10, 6);
    st.ItemSpacing = ImVec2(10, 9);
    st.ItemInnerSpacing = ImVec2(10, 6);
    st.CellPadding = ImVec2(8, 5);
    st.ScrollbarSize = 12;
    st.GrabMinSize = 12;
    st.WindowRounding = 12;
    st.ChildRounding = 0;
    st.FrameRounding = 6;
    st.PopupRounding = 8;
    st.GrabRounding = 4;
    st.ScrollbarRounding = 6;
    st.WindowBorderSize = 1;
    st.PopupBorderSize = 1;
    st.FrameBorderSize = 1;

    const ImVec4 bg(0.063f, 0.067f, 0.082f, 1), field(0.110f, 0.116f, 0.137f, 1), hover(0.157f, 0.163f, 0.188f, 1);
    const ImVec4 line(0.176f, 0.184f, 0.216f, 1), red(0.804f, 0.275f, 0.216f, 1), red_dark(0.255f, 0.133f, 0.122f, 1);
    const ImVec4 red_mid(0.40f, 0.17f, 0.15f, 1), text(0.922f, 0.922f, 0.933f, 1), dim(0.50f, 0.515f, 0.56f, 1);
    ImVec4 *c = st.Colors;
    c[ImGuiCol_Text] = text;
    c[ImGuiCol_TextDisabled] = dim;
    c[ImGuiCol_WindowBg] = bg;
    c[ImGuiCol_ChildBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_PopupBg] = field;
    c[ImGuiCol_Border] = line;
    c[ImGuiCol_Separator] = line;
    c[ImGuiCol_FrameBg] = field;
    c[ImGuiCol_FrameBgHovered] = hover;
    c[ImGuiCol_FrameBgActive] = red_dark;
    c[ImGuiCol_Button] = field;
    c[ImGuiCol_ButtonHovered] = red_dark;
    c[ImGuiCol_ButtonActive] = red_mid;
    c[ImGuiCol_Header] = red_dark;
    c[ImGuiCol_HeaderHovered] = hover;
    c[ImGuiCol_HeaderActive] = red_mid;
    c[ImGuiCol_CheckMark] = red;
    c[ImGuiCol_SliderGrab] = red;
    c[ImGuiCol_SliderGrabActive] = ImVec4(0.92f, 0.36f, 0.29f, 1);
    c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarGrab] = line;
    c[ImGuiCol_ScrollbarGrabHovered] = hover;
    c[ImGuiCol_ScrollbarGrabActive] = red_mid;
    c[ImGuiCol_TableHeaderBg] = field;
    c[ImGuiCol_TableRowBgAlt] = ImVec4(1, 1, 1, 0.025f);
    c[ImGuiCol_TableBorderLight] = line;
    c[ImGuiCol_NavCursor] = red;
    st.ScaleAllSizes(scale);
}

extern "C" void overlay_init(SDL_Window *win, void *gl_context) {
    if (ov_ready) return;
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO &io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
    /* Windows' own font where there is one; ImGui's built-in one otherwise */
    if (SDL_GetPathInfo("C:/Windows/Fonts/segoeui.ttf", nullptr))
        io.Fonts->AddFontFromFileTTF("C:/Windows/Fonts/segoeui.ttf", 18.0f);
    else if (ON_ANDROID && SDL_GetPathInfo("/system/fonts/Roboto-Regular.ttf", nullptr))
        io.Fonts->AddFontFromFileTTF("/system/fonts/Roboto-Regular.ttf", 18.0f);
    apply_theme(1);
    ov_win = win;
    ImGui_ImplSDL3_InitForOpenGL(win, gl_context);
    ImGui_ImplOpenGL3_Init(IMGUI_GLSL);
    ImGui_ImplSDL3_SetGamepadMode(ImGui_ImplSDL3_GamepadMode_Manual, nullptr, 0);   /* pad_read does it */
    ov_ready = true;
}

extern "C" int overlay_is_open(void) { return ov_open; }
extern "C" void overlay_select_tab(int tab) { select_tab = tab; }
extern "C" { int (*g_to_menu)(void); }
extern "C" int overlay_quit_requested(void) {
    if (ov_to_menu) {
        ov_to_menu = false;
        if (g_to_menu && g_to_menu()) ov_quit = true;
    }
    return ov_quit;
}
static void pad_open(void);
extern "C" void overlay_set_open(int on) {
    if (on && !ov_open) pad_open();
    if (!on && ov_open && !in_menu) input_hold_buttons();   /* the press that closed it is not for the game */
    ov_open = on != 0;
    listen_kind = LISTEN_NONE;
}

/* The game picker shows this same panel before a game is started. */
extern "C" void overlay_menu_begin(SDL_Window *win, void *gl_context) {
    overlay_init(win, gl_context);
    in_menu = true;
}

/* A key or button is being bound, or a list is open: Esc and B belong to that. */
extern "C" int overlay_busy(void) {
    return listen_kind != LISTEN_NONE || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup);
}

extern "C" void overlay_shutdown(void) {
    if (!ov_ready) return;
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
    ov_ready = ov_open = in_menu = false;
    cur_scale = 1;
}

static void set_and_reload(const char *section, const char *key, const char *value) {
    input_ini_set(section, key, value);
    input_reload();
}

/* ---- CRT presets ---- */
static const char *const CRT_MASKS[] = {"none", "grille", "slot", "shadow"};
struct CrtLook { int mask; float scanlines, strength, glow, curve, soft; };
static const struct { const char *name, *help; CrtLook v; } CRT_PRESETS[] = {
    {"CRT-Royale style", "The default, close to RetroArch's crt-royale.", {2, 1.0f, 0.7f, 0.2f, 0.0f, 0.8f}},
    {"Trinitron", "A good flat TV: fine vertical stripes, clear lines.", {1, 0.85f, 0.7f, 0.15f, 0.0f, 0.7f}},
    {"Living room TV", "An older TV: curved glass, soft, more glow.", {2, 0.8f, 0.8f, 0.45f, 0.5f, 1.0f}},
    {"PC monitor", "Sharp, almost no lines, a fine dot pattern.", {3, 0.25f, 0.8f, 0.1f, 0.15f, 0.2f}},
    {"Light touch", "Visible lines, but little pattern and glow.", {2, 0.7f, 0.25f, 0.1f, 0.0f, 0.6f}},
    {"Beaver's CRT Preset", "Sharp, with soft lines and a faint stripe pattern.", {1, 0.6f, 0.2f, 0.1f, 0.0f, 0.2f}},
};
enum { CRT_OFF = -1, CRT_BEAVER = 5 };
static const int N_CRT = (int)(sizeof CRT_PRESETS / sizeof CRT_PRESETS[0]);

static CrtLook crt_now(void) { return {g_crt_mask, g_crt_scanlines, g_crt_mask_strength, g_crt_glow, g_crt_curve, g_crt_soft}; }

static int crt_preset_of(const CrtLook &a) {   /* -1: the player's own values */
    auto eq = [](float x, float y) { return x - y < 0.004f && y - x < 0.004f; };
    for (int i = 0; i < N_CRT; i++) {
        const CrtLook &b = CRT_PRESETS[i].v;
        if (a.mask == b.mask && eq(a.scanlines, b.scanlines) && eq(a.strength, b.strength) && eq(a.glow, b.glow) &&
            eq(a.curve, b.curve) && eq(a.soft, b.soft)) return i;
    }
    return -1;
}

static void crt_apply(const CrtLook &v) {
    const struct { const char *key; float x; } f[] = {{"crt_scanlines", v.scanlines}, {"crt_mask_strength", v.strength},
        {"crt_glow", v.glow}, {"crt_curve", v.curve}, {"crt_softness", v.soft}};
    input_ini_set("graphics", "crt_mask", CRT_MASKS[v.mask]);
    for (const auto &e : f) {
        char s[32];
        snprintf(s, sizeof s, "%.2f", e.x);
        input_ini_set("graphics", e.key, s);
    }
    input_ini_set("graphics", "crt_detail", NULL);
    input_reload();
}

static void crt_keep_own(const CrtLook &v) {
    char s[96];
    snprintf(s, sizeof s, "%d %.2f %.2f %.2f %.2f %.2f", v.mask, v.scanlines, v.strength, v.glow, v.curve, v.soft);
    input_ini_set("graphics", "crt_own", s);
    input_ini_set("graphics", "crt_custom", NULL);
}

/* The list of presets. The player's own values are kept (crt_own) when a preset
 * replaces them, and can be picked again (crt_custom: the older form, with "detail", the
 * reverse of softness, last). */
static void crt_presets(void) {
    CrtLook now = crt_now(), own = {};
    int cur = crt_preset_of(now);
    const char *kept = input_ini_get("graphics", "crt_own", "");
    bool older = !*kept;
    if (older) kept = input_ini_get("graphics", "crt_custom", "");
    bool have_own = sscanf(kept, "%d %f %f %f %f %f", &own.mask, &own.scanlines,
                           &own.strength, &own.glow, &own.curve, &own.soft) == 6 && own.mask >= 0 && own.mask <= 3;
    if (older) own.soft = 1 - own.soft;
    if (!ImGui::BeginCombo("Preset", cur < 0 ? "My own" : CRT_PRESETS[cur].name)) return;
    for (int i = 0; i < N_CRT; i++) {
        if (ImGui::Selectable(CRT_PRESETS[i].name, i == cur) && i != cur) {
            if (cur < 0) crt_keep_own(now);
            crt_apply(CRT_PRESETS[i].v);
        }
        if (ImGui::IsItemHovered()) help_text("%s", CRT_PRESETS[i].help);
    }
    if (cur < 0) ImGui::Selectable("My own", true);
    else if (have_own) {
        if (ImGui::Selectable("My own", false)) crt_apply(own);
        if (ImGui::IsItemHovered()) help_text("Your last own settings.");
    }
    ImGui::EndCombo();
}

/* Events while open. Returns 1 when the overlay used the event. */
/* ---- moving through the settings with a controller (or the arrow keys) ----
 *
 * Two columns, as on a console: the sections, and the settings of the one chosen. Up and down
 * move, and in the sections show each at once. Right or the bottom button goes into the
 * settings, the right (or top) button goes back: to the sections, then out. L1 and R1 change
 * the section from anywhere. ImGui does the moving within a column; its own idea of a
 * controller (the first one only, no left stick) is not used. */
enum { P_UP, P_DOWN, P_LEFT, P_RIGHT, P_OK, P_BACK, P_L1, P_R1, P_N };
static struct {
    bool down[P_N], was[P_N];
    double next[P_N];           /* the next repeat of left or right on a slider */
    bool armed;                 /* everything was let go since the settings opened */
    bool shown;                 /* the last thing used was not the mouse */
    int column;                 /* 0: sections, 1: settings */
    int go;                     /* put the mark there: 1 sections, 2 the settings' first line */
    int back;                   /* a step back was asked for */
    bool slider, on_slider;     /* the mark is on a slider: this picture, the one before */
    int turn;                   /* its left (-1) or right (1) */
    bool inside;                /* a list, a question or a value was open before this press */
    ImGuiID at;                 /* where the mark was when left or right was pressed */
    int edge, wait;             /* -1, 1: pressed, see in a moment whether it moved */
} nav;

static const char *test_nav;    /* AC_NAV=down,ok,...: tests press these */
static int test_step;
extern "C" int overlay_test_done(void) {
    if (!test_nav) { test_nav = SDL_getenv("AC_NAV"); if (!test_nav) test_nav = ""; }
    return !*test_nav;
}

static void pad_open(void) {
    SDL_zero(nav);
    nav.go = 1;
    int n = 0;
    SDL_JoystickID *ids = SDL_GetGamepads(&n);
    SDL_free(ids);
    nav.shown = n > 0 || ON_ANDROID;
}

static bool pad_inside(void) {
    return listen_kind != LISTEN_NONE || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup) || ImGui::GetCurrentContext()->ActiveId != 0;
}

static void nav_edge(int way) { nav.edge = way; nav.wait = 3; nav.at = ImGui::GetCurrentContext()->NavId; }

/* Before ImGui::NewFrame: what the controllers do, all of them. */
static void pad_read(void) {
    ImGuiIO &io = ImGui::GetIO();
    bool d[P_N] = {};
    float scroll = 0;
    int n = 0;
    SDL_JoystickID *ids = SDL_GetGamepads(&n);
    for (int i = 0; ids && i < n; i++) {
        SDL_Gamepad *g = SDL_GetGamepadFromID(ids[i]);
        if (!g) g = SDL_OpenGamepad(ids[i]);
        if (!g) continue;
        static const SDL_GamepadButton b[P_N] = {SDL_GAMEPAD_BUTTON_DPAD_UP, SDL_GAMEPAD_BUTTON_DPAD_DOWN, SDL_GAMEPAD_BUTTON_DPAD_LEFT,
            SDL_GAMEPAD_BUTTON_DPAD_RIGHT, SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER};
        for (int k = 0; k < P_N; k++) d[k] |= SDL_GetGamepadButton(g, b[k]);
        d[P_BACK] |= SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_NORTH);
        /* the left stick, one direction at a time; easier to hold than to start */
        const float x = SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTX) / 32767.0f, y = SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTY) / 32767.0f;
        const bool across = SDL_fabsf(x) > SDL_fabsf(y);
        const int k = across ? (x < 0 ? P_LEFT : P_RIGHT) : (y < 0 ? P_UP : P_DOWN);
        if (SDL_max(SDL_fabsf(x), SDL_fabsf(y)) > (nav.was[k] ? 0.4f : 0.6f)) d[k] = true;
        const float r = SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_RIGHTY) / 32767.0f;
        if (SDL_fabsf(r) > 0.25f) scroll = r;
    }
    SDL_free(ids);
    static SDL_Joystick *fake;          /* tests: AC_TEST_PAD=1 presses them on a made-up controller */
    if (test_nav && *test_nav && SDL_getenv("AC_TEST_PAD")) {
        if (!fake) {
            SDL_VirtualJoystickDesc v;
            SDL_INIT_INTERFACE(&v);
            v.type = SDL_JOYSTICK_TYPE_GAMEPAD; v.naxes = SDL_GAMEPAD_AXIS_COUNT; v.nbuttons = SDL_GAMEPAD_BUTTON_COUNT; v.name = "Test pad";
            fake = SDL_OpenJoystick(SDL_AttachVirtualJoystick(&v));
            return;
        }
        static const struct { const char *name; int button, axis, value; } press[] = {
            {"up", SDL_GAMEPAD_BUTTON_DPAD_UP, -1, 0}, {"down", SDL_GAMEPAD_BUTTON_DPAD_DOWN, -1, 0}, {"left", SDL_GAMEPAD_BUTTON_DPAD_LEFT, -1, 0},
            {"right", SDL_GAMEPAD_BUTTON_DPAD_RIGHT, -1, 0}, {"ok", SDL_GAMEPAD_BUTTON_SOUTH, -1, 0}, {"back", SDL_GAMEPAD_BUTTON_EAST, -1, 0},
            {"r1", SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, -1, 0}, {"sdown", -1, SDL_GAMEPAD_AXIS_LEFTY, 30000}, {"sup", -1, SDL_GAMEPAD_AXIS_LEFTY, -30000},
            {"sright", -1, SDL_GAMEPAD_AXIS_LEFTX, 30000}, {"sleft", -1, SDL_GAMEPAD_AXIS_LEFTX, -30000}, {"scroll", -1, SDL_GAMEPAD_AXIS_RIGHTY, 30000}};
        const char *end = SDL_strchr(test_nav, ',');
        const size_t len = end ? (size_t)(end - test_nav) : SDL_strlen(test_nav);
        for (auto &t : press) if (SDL_strlen(t.name) == len && !SDL_strncmp(t.name, test_nav, len)) {
            if (t.axis < 0) SDL_SetJoystickVirtualButton(fake, t.button, test_step < 2);
            else SDL_SetJoystickVirtualAxis(fake, t.axis, (Sint16)(test_step < 2 ? t.value : 0));
        }
        if (++test_step >= 6) { test_step = 0; test_nav += len + (end ? 1 : 0); }
    } else if (test_nav && *test_nav) { /* down for two pictures, up for two */
        static const char *const names[P_N] = {"up", "down", "left", "right", "ok", "back", "l1", "r1"};
        const char *end = SDL_strchr(test_nav, ',');
        const size_t len = end ? (size_t)(end - test_nav) : SDL_strlen(test_nav);
        for (int k = 0; k < P_N; k++) if (test_step < 2 && SDL_strlen(names[k]) == len && !SDL_strncmp(names[k], test_nav, len)) d[k] = true;
        if (++test_step >= 5) { test_step = 0; test_nav += len + (end ? 1 : 0); }
        n = 1;
    }
    bool any = false;
    for (bool k : d) any |= k;
    if (!any) nav.armed = true;
    if (!nav.armed || listen_kind != LISTEN_NONE) { SDL_zero(d); nav.armed = false; }

    const bool inside = pad_inside();
    const double now = (double)SDL_GetTicks() / 1000.0;
    if (any && nav.armed) {
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;
        if (!nav.shown) { nav.shown = true; if (!inside && !ImGui::GetCurrentContext()->NavId) nav.go = nav.column + 1; }
    }
    if (io.MouseDelta.x != 0 || io.MouseDelta.y != 0) nav.shown = false;
    for (int k = 0; k < P_N; k++) { nav.was[k] = nav.down[k]; nav.down[k] = d[k]; }
    auto pressed = [](int k) { return nav.down[k] && !nav.was[k]; };

    if (n) io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
    io.AddKeyEvent(ImGuiKey_GamepadDpadUp, d[P_UP]);
    io.AddKeyEvent(ImGuiKey_GamepadDpadDown, d[P_DOWN]);
    io.AddKeyEvent(ImGuiKey_GamepadFaceDown, d[P_OK]);
    io.AddKeyEvent(ImGuiKey_GamepadL1, d[P_L1]);
    io.AddKeyEvent(ImGuiKey_GamepadR1, d[P_R1]);
    io.AddKeyAnalogEvent(ImGuiKey_GamepadLStickUp, scroll < 0, scroll < 0 ? -scroll : 0);     /* (ImGui scrolls with it) */
    io.AddKeyAnalogEvent(ImGuiKey_GamepadLStickDown, scroll > 0, scroll > 0 ? scroll : 0);
    /* back: ImGui closes what is open; else it is ours */
    static bool closing;
    if (pressed(P_BACK)) { closing = inside; if (!inside) nav.back = 1; }
    io.AddKeyEvent(ImGuiKey_GamepadFaceRight, d[P_BACK] && closing);
    /* left and right: a slider under the mark takes them */
    const bool own = nav.on_slider && !inside;
    for (int k = P_LEFT; k <= P_RIGHT; k++) {
        const int way = k == P_LEFT ? -1 : 1;
        if (own && nav.down[k]) {
            if (pressed(k)) { nav.turn = way; nav.next[k] = now + 0.35; }
            else if (now >= nav.next[k]) { nav.turn = way; nav.next[k] = now + 0.05; }
        }
        io.AddKeyEvent(k == P_LEFT ? ImGuiKey_GamepadDpadLeft : ImGuiKey_GamepadDpadRight, d[k] && !own);
        if (pressed(k) && !own && !inside) nav_edge(way);
    }
    nav.inside = inside;
    nav.on_slider = nav.slider;
    nav.slider = false;
}

/* What a setting does. By the mouse as usual; with a controller at the foot of the page, where
 * it covers nothing. */
static char help_now[600];
static void help_text(const char *fmt, ...) {
    char s[600];
    va_list a;
    va_start(a, fmt);
    SDL_vsnprintf(s, sizeof s, fmt, a);
    va_end(a);
    if (!nav.shown) { ImGui::SetTooltip("%s", s); return; }
    for (char *c = s; *c; c++) if (*c == '\n') *c = ' ';
    SDL_strlcpy(help_now, s, sizeof help_now);
}

/* After a slider is drawn: is the mark on it, and which way was it turned? */
static int slider_turn(void) {
    if (!ImGui::IsItemFocused()) return 0;
    nav.slider = true;
    const int t = ImGui::IsItemActive() ? 0 : nav.turn;
    nav.turn = 0;
    return t;
}

extern "C" int overlay_event(const SDL_Event *e) {
    if (!ov_ready || !ov_open) return 0;
    if (listen_kind == LISTEN_KEY && e->type == SDL_EVENT_KEY_DOWN && !e->key.repeat) {
        if (e->key.scancode != SDL_SCANCODE_ESCAPE) {
            const char *name = SDL_GetScancodeName(e->key.scancode);
            if (name && *name) set_and_reload(listen_menu ? "menu_keys" : "keyboard", name, BUTTONS[listen_btn].name);
        }
        listen_kind = LISTEN_NONE;
        return 1;
    }
    if (listen_kind == LISTEN_KEY && e->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) { listen_kind = LISTEN_NONE; return 1; }   /* never mind */
    if (listen_kind == LISTEN_PAD) {
        const char *ctl = nullptr;
        char axis[48];
        if (e->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN)
            ctl = SDL_GetGamepadStringForButton((SDL_GamepadButton)e->gbutton.button);
        else if (e->type == SDL_EVENT_GAMEPAD_AXIS_MOTION && (e->gaxis.value > 24000 || e->gaxis.value < -24000)) {
            SDL_GamepadAxis ax = (SDL_GamepadAxis)e->gaxis.axis;
            const char *an = SDL_GetGamepadStringForAxis(ax);
            if (ax == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || ax == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) ctl = an;
            else if (an) { snprintf(axis, sizeof axis, "%s%c", an, e->gaxis.value < 0 ? '-' : '+'); ctl = axis; }
        } else if (e->type == SDL_EVENT_KEY_DOWN && e->key.scancode == SDL_SCANCODE_ESCAPE) {
            listen_kind = LISTEN_NONE;
            return 1;
        }
        if (ctl) {
            set_and_reload("gamepad", ctl, BUTTONS[listen_btn].name);
            listen_kind = LISTEN_NONE;
            return 1;
        }
        if (e->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || e->type == SDL_EVENT_GAMEPAD_BUTTON_UP ||
            e->type == SDL_EVENT_GAMEPAD_AXIS_MOTION) return 1;
    }
    if (e->type == SDL_EVENT_KEY_DOWN) {
        const SDL_Scancode k = e->key.scancode;
        const bool inside = pad_inside(), left = k == SDL_SCANCODE_LEFT;
        if (k == SDL_SCANCODE_ESCAPE && !inside) { if (!e->key.repeat) nav.back = 1; return 1; }
        if ((left || k == SDL_SCANCODE_RIGHT) && !inside) {
            if (nav.on_slider) { nav.turn = left ? -1 : 1; return 1; }
            if (!e->key.repeat) nav_edge(left ? -1 : 1);
        }
        if (left || k == SDL_SCANCODE_RIGHT || k == SDL_SCANCODE_UP || k == SDL_SCANCODE_DOWN) nav.shown = true;
    }
    ImGui_ImplSDL3_ProcessEvent(e);
    return 1;
}

static bool ini_bool(const char *sec, const char *key, bool def) {
    const char *v = input_ini_get(sec, key, def ? "true" : "false");
    return !SDL_strcasecmp(v, "true") || !strcmp(v, "1") || !SDL_strcasecmp(v, "yes");
}

static void checkbox(const char *label, const char *sec, const char *key, bool def, const char *help) {
    bool v = ini_bool(sec, key, def);
    if (ImGui::Checkbox(label, &v)) set_and_reload(sec, key, v ? "true" : "false");
    if (help && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) help_text("%s", help);
}

/* A setting the battery saver holds down: off and greyed out while it is on. */
static void held(const char *label, const char *sec, const char *key, bool def, const char *help) {
    if (!g_battery_saver) { checkbox(label, sec, key, def, help); return; }
    bool off = false;
    ImGui::BeginDisabled();
    ImGui::Checkbox(label, &off);
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) help_text("Off while the battery saver is on.");
}

/* A setting for something only some discs have: greyed out, with why, on the others. */
static void only_on(bool has, const char *why_not, void (*draw)(const char *help), const char *help) {
    ImGui::BeginDisabled(!has);
    draw(has ? help : why_not);
    ImGui::EndDisabled();
}

static void slider(const char *label, const char *sec, const char *key, float def, float lo, float hi, const char *fmt) {
    char d[32];
    snprintf(d, sizeof d, "%g", def);
    float v = (float)SDL_atof(input_ini_get(sec, key, d));
    bool set = ImGui::SliderFloat(label, &v, lo, hi, fmt);
    if (const int t = slider_turn()) {
        const float step = !strcmp(fmt, "%.0f") ? 1.0f : !strcmp(fmt, "%.1f") ? 0.1f : hi - lo > 2 ? 0.1f : hi - lo > 0.7f ? 0.05f : 0.01f;
        v = SDL_clamp((SDL_floorf(v / step + 0.5f) + (float)t) * step, lo, hi);
        set = true;
    }
    if (set) {
        char out[32];
        snprintf(out, sizeof out, "%.2f", v);
        set_and_reload(sec, key, out);
    }
}

/* At 1x and with the software renderer nothing of the graphics card's copy is shown: put the
 * last plain picture behind the menu. */
static void change_scale(int scale) {
    if (in_menu) return;   /* the game reads it when it starts */
    gpu_set_scale(scale);
    if (!g_gpu_renderer || gpu_scale() <= 1) host_reshow();
}

/* ---- graphics presets ---- */
/* The settings a preset sets, with their defaults. Not who draws the picture or fullscreen:
 * those depend on the PC. The CRT shader is kept apart (crt). */
static const struct { const char *sec, *key, *def; } GFX_KEYS[] = {
    {"graphics", "resolution_scale", "3"}, {"graphics", "antialias", "4x"}, {"graphics", "filter", "linear"},
    {"graphics", "widescreen", "false"}, {"graphics", "full_detail", "true"}, {"graphics", "subpixel", "true"},
    {"graphics", "perspective", "true"}, {"graphics", "smooth_motion", "true"}, {"graphics", "double_sided", "true"},
    {"graphics", "model_depth", "true"}, {"graphics", "smooth_textures", "false"}, {"graphics", "smooth_menus", "false"},
    {"graphics", "smooth_text", "false"}, {"options", "hide_logo_shadow", "false"},
};
static const int N_GFX_KEYS = (int)(sizeof GFX_KEYS / sizeof GFX_KEYS[0]);

/* The values in GFX_KEYS' order, and the CRT preset used (CRT_OFF: no shader). */
static const struct { const char *name, *help, *v[N_GFX_KEYS]; int crt; } GFX_PRESETS[] = {
    {"Original PS1", "The picture as the PlayStation drew it: 320 pixels wide, 4:3,\nwithout any of the improvements.",
     {"1", "off", "nearest", "false", "false", "false", "false", "false", "false", "false", "false", "false", "false", "false"}, CRT_OFF},
    {"Standard", "What the game starts with the first time.",
     {"3", "4x", "linear", "false", "true", "true", "true", "true", "true", "true", "false", "false", "false", "false"}, CRT_OFF},
    {"Beaver's preset", "The highest resolution, widescreen, smooth motion and\nthe CRT shader with Beaver's CRT Preset.",
     {"8", "off", "nearest", "true", "true", "true", "true", "true", "true", "true", "false", "false", "false", "true"}, CRT_BEAVER},
};
static const int N_GFX = (int)(sizeof GFX_PRESETS / sizeof GFX_PRESETS[0]);

static const char *gfx_value(int k) {   /* as it is now; yes/no settings always "true" or "false" */
    const char *d = GFX_KEYS[k].def;
    if (!strcmp(d, "true") || !strcmp(d, "false")) return ini_bool(GFX_KEYS[k].sec, GFX_KEYS[k].key, d[0] == 't') ? "true" : "false";
    return input_ini_get(GFX_KEYS[k].sec, GFX_KEYS[k].key, d);
}

static int gfx_preset_now(void) {       /* -1: the player's own mix */
    int crt = g_crt ? crt_preset_of(crt_now()) : CRT_OFF;
    for (int i = 0; i < N_GFX; i++) {
        if ((g_crt != 0) != (GFX_PRESETS[i].crt != CRT_OFF) || crt != GFX_PRESETS[i].crt) continue;
        int k = 0;
        while (k < N_GFX_KEYS && !SDL_strcasecmp(gfx_value(k), GFX_PRESETS[i].v[k])) k++;
        if (k == N_GFX_KEYS) return i;
    }
    return -1;
}

static void gfx_apply(const char *const *v, const CrtLook *crt) {
    for (int k = 0; k < N_GFX_KEYS; k++) input_ini_set(GFX_KEYS[k].sec, GFX_KEYS[k].key, v[k]);
    input_ini_set("graphics", "crt", crt ? "true" : "false");
    if (crt) {                          /* else its sliders stay as they are */
        CrtLook now = crt_now();
        if (crt_preset_of(now) < 0) crt_keep_own(now);
        crt_apply(*crt);
    }
    input_reload();
    change_scale(g_render_scale);
}

/* As with the CRT shader's presets, the player's own mix is kept when a preset replaces it
 * (graphics_own: the values of GFX_KEYS, then the CRT shader on/off and its look). */
static void gfx_keep_own(void) {
    char s[256] = "";
    for (int k = 0; k < N_GFX_KEYS; k++) { SDL_strlcat(s, gfx_value(k), sizeof s); SDL_strlcat(s, " ", sizeof s); }
    CrtLook c = crt_now();
    size_t n = strlen(s);
    snprintf(s + n, sizeof s - n, "%d %d %.2f %.2f %.2f %.2f %.2f", g_crt != 0, c.mask, c.scanlines, c.strength, c.glow, c.curve, c.soft);
    input_ini_set("graphics", "graphics_own", s);
}

static bool gfx_own(bool apply) {       /* false: none kept */
    char s[256], *rest = nullptr;
    const char *v[N_GFX_KEYS];
    CrtLook c = {};
    int on = 0;
    SDL_strlcpy(s, input_ini_get("graphics", "graphics_own", ""), sizeof s);
    for (int k = 0; k < N_GFX_KEYS; k++)
        if (!(v[k] = SDL_strtok_r(k ? nullptr : s, " ", &rest))) return false;
    if (!rest || sscanf(rest, "%d %d %f %f %f %f %f", &on, &c.mask, &c.scanlines, &c.strength, &c.glow, &c.curve, &c.soft) != 7 ||
        c.mask < 0 || c.mask > 3) return false;
    if (apply) gfx_apply(v, on ? &c : nullptr);
    return true;
}

static void gfx_pick(int i) {
    if (gfx_preset_now() < 0) gfx_keep_own();
    gfx_apply(GFX_PRESETS[i].v, GFX_PRESETS[i].crt == CRT_OFF ? nullptr : &CRT_PRESETS[GFX_PRESETS[i].crt].v);
}

static void gfx_presets(void) {
    int cur = gfx_preset_now();
    bool open = ImGui::BeginCombo("Preset", cur < 0 ? "My own" : GFX_PRESETS[cur].name);
    if (!open) {
        if (ImGui::IsItemHovered()) help_text("Changes the settings below and the CRT tab at once.\nYour own settings are kept and can be picked again.");
        return;
    }
    for (int i = 0; i < N_GFX; i++) {
        if (ImGui::Selectable(GFX_PRESETS[i].name, i == cur) && i != cur) gfx_pick(i);
        if (ImGui::IsItemHovered()) help_text("%s", GFX_PRESETS[i].help);
    }
    if (cur < 0) ImGui::Selectable("My own", true);
    else if (gfx_own(false)) {
        if (ImGui::Selectable("My own", false)) gfx_own(true);
        if (ImGui::IsItemHovered()) help_text("Your last own settings.");
    }
    ImGui::EndCombo();
}

static void tab_graphics(void) {
    const bool saving = g_battery_saver != 0;
    bool want = saving;
    if (ImGui::Checkbox("Battery saver", &want)) {
        set_and_reload("graphics", "battery_saver", want ? "true" : "false");
        change_scale(g_render_scale);
    }
    if (ImGui::IsItemHovered())
        help_text("A cooler device and a longer battery: the picture at 3x,\nwithout smooth motion, the CRT shader or smoothed\ntextures, and less anti-aliasing. Your own settings\ncome back when you switch it off.");
    if (!saving) gfx_presets();
    ImGui::Separator();
    int scale = in_menu || host_lowered() ? g_render_scale : gpu_scale();
    ImGui::TextWrapped("Internal resolution: the 3D is drawn at this multiple of 320x%d. Higher is sharper%s.",
                       in_menu ? 240 : game_screen_lines(), g_gpu_renderer ? "" : " and uses more CPU");
    ImGui::BeginDisabled(saving);
    if (ImGui::SliderInt("Resolution scale", &scale, 1, MAX_SCALE, "%dx")) {
        char v[8];
        snprintf(v, sizeof v, "%d", scale);
        set_and_reload("graphics", "resolution_scale", v);
        change_scale(scale);
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::TextDisabled("(%dx%d)", 320 * scale, (in_menu ? 240 : game_screen_lines()) * scale);
    if (host_lowered()) ImGui::TextWrapped("Drawn at %dx now, not %dx: \"Keep it smooth\" is on.", host_lowered(), g_render_scale);
    if (const int fit = host_screen_scale()) {
        if (fit < MAX_SCALE) {
            ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
            ImGui::TextWrapped("%dx is all this screen can show. More only smooths edges.", fit);
            ImGui::PopStyleColor();
        }
    }
    if (g_gpu_renderer)
        checkbox("Keep it smooth", "graphics", "keep_smooth", true,
                 "If this device can't keep up in a mission, the resolution\ngoes down by itself, only as far as needed. Handhelds\nalso never draw more than their screen can show.\nSwitch it off to always get the resolution you set.");
    int renderer = g_gpu_renderer ? 0 : 1;
    const char *renderers[] = {"Graphics card (OpenGL)", "Software (CPU)"};
    if (ImGui::Combo("Renderer", &renderer, renderers, 2)) {
        set_and_reload("graphics", "renderer", renderer ? "software" : "gpu");
        change_scale(g_render_scale);
    }
    if (ImGui::IsItemHovered())
        help_text("Who draws the sharper picture. Both give the same result;\nthe graphics card is much faster at high scales.");
    if (g_gpu_renderer) {
        static const int aa_values[] = {0, 2, 4, 8};
        const char *aa_names[] = {"Off", "2x MSAA", "4x MSAA", "8x MSAA"};
        int aa = 0;
        for (int i = 0; i < 4; i++) if (g_antialias >= aa_values[i]) aa = i;
        ImGui::BeginDisabled(saving);
        if (ImGui::Combo("Anti-aliasing", &aa, aa_names, 4)) {
            const char *v[] = {"off", "2x", "4x", "8x"};
            set_and_reload("graphics", "antialias", v[aa]);
            if (!in_menu) gpu_set_scale(g_render_scale);
        }
        ImGui::EndDisabled();
        if (!in_menu && gpu_scale() > 1 && g_antialias > 1 && glr_samples() < g_antialias) {
            if (glr_samples() > 1) ImGui::TextWrapped("%dx MSAA is the most used at this resolution.", glr_samples());
            else ImGui::TextWrapped("Not used at this resolution: it is sharp enough without.");
        }
        if (ImGui::IsItemHovered())
            help_text("Smooths the jagged edges of 3D polygons.\nAt high resolution scales the graphics card may\nuse fewer samples (memory).");
    }
    int filter = g_linear_filter ? 0 : 1;
    const char *filters[] = {"Smooth (linear)", "Sharp (nearest)"};
    if (ImGui::Combo("Scaling filter", &filter, filters, 2)) set_and_reload("graphics", "filter", filter ? "nearest" : "linear");
    checkbox("Widescreen (16:9 hack)", "graphics", "widescreen", false,
             "Missions show more of the scene at the sides. Above 1x the\nHUD keeps its proportions (at 1x it is stretched). The garage\nand menus get a wider background (GPU renderer, above 1x).");
    checkbox("Detailed models at any distance", "graphics", "full_detail", true,
             "The original swaps distant objects (such as enemy ACs)\nfor cut-down models and leaves out objects past each\nmission's draw distance (trees, crates, buildings);\nthis keeps them all, detailed.");
    checkbox("Sub-pixel precision", "graphics", "subpixel", true,
             "Above 1x, polygons use the exact positions the game\ncomputed instead of whole pixels: less wobble, and\nfar-away models no longer lose tiny triangles.");
    checkbox("Perspective-correct textures", "graphics", "perspective", true,
             "Above 1x, lines on floors and walls stay straight\ninstead of bending as on the PS1.\nNeeds sub-pixel precision.");
    if (g_gpu_renderer)
        held("Smooth motion", "graphics", "smooth_motion", true,
                 "The game draws a new picture every 2-3 video frames.\nIn between, the 3D is shown part of the way to where\nit moves next, so motion looks smoother (missions,\nabove 1x). The picture is up to one game frame later.\nLock markers also stay right on their target instead of\ntrailing behind it.");
    checkbox("Two-sided models", "graphics", "double_sided", true,
             "Draws the back of thin one-sided parts of distant\nmodels too, so far-away ACs don't show flickering\nholes as they turn.");
    if (g_gpu_renderer) {
        held("Smooth textures in missions", "graphics", "smooth_textures", false,
                 "Above 1x, blends the textures' pixels instead of\nshowing them as squares. Softer than the PS1.");
        held("Smooth menu pictures", "graphics", "smooth_menus", false,
                 "Above 1x, enlarges the title picture, menu backgrounds,\nicons and the garage smoothly.");
        held("Smooth text and cockpit display", "graphics", "smooth_text", false,
                 "Above 1x, letters, numbers and the radar get smooth,\nstill sharp outlines instead of square steps.");
    }
    if (g_gpu_renderer)
        checkbox("Keep machine parts in order", "graphics", "model_depth", true,
                 "Above 1x. The original sorts parts only roughly, so\nsome (like the boosters on your AC's back) blinked out\nbehind others at certain angles.");
    bool fs = g_fullscreen != 0;
    if (!ON_ANDROID && ImGui::Checkbox("Fullscreen (F11, Alt+Enter)", &fs)) {
        host_toggle_fullscreen();
        input_ini_set("graphics", "fullscreen", g_fullscreen ? "true" : "false");
    }
    if (!in_menu) only_on(game_has_logo_copy(), "Only the European disc draws this copy;\nthis disc shows the logo once.",
            [](const char *help) { checkbox("Hide the Raven's Nest logo's offset copy", "options", "hide_logo_shadow", false, help); },
            "The original game draws an offset copy behind the logo\nshown when entering the garage.");
}

static void tab_crt(void) {
    held("CRT Shader", "graphics", "crt", false,
             "Makes the picture look like an old TV's: scanlines,\ncoloured phosphor stripes and glow.\nBest in fullscreen. Replaces the scaling filter.");
    ImGui::BeginDisabled(!g_crt);
    crt_presets();
    slider("Scanlines", "graphics", "crt_scanlines", 1.0f, 0, 1, "%.2f");
    const char *mask_names[] = {"None", "Aperture grille (Trinitron)", "Slot mask (most TVs)", "Shadow mask (monitors)"};
    int mask = g_crt_mask;
    if (ImGui::Combo("Phosphor mask", &mask, mask_names, 4)) set_and_reload("graphics", "crt_mask", CRT_MASKS[mask]);
    if (g_crt_mask) slider("Mask strength", "graphics", "crt_mask_strength", 0.7f, 0, 1, "%.2f");
    slider("Glow", "graphics", "crt_glow", 0.2f, 0, 1, "%.2f");
    slider("Curved glass", "graphics", "crt_curve", 0, 0, 1, "%.2f");
    slider("Softness", "graphics", "crt_softness", g_crt_soft, 0, 1, "%.2f");
    if (ImGui::IsItemHovered()) help_text("0: as sharp as without the CRT shader.\n1: as soft as a TV, which only has the PS1's own lines.\nWith everything at 0 the picture is unchanged.");
    ImGui::EndDisabled();
}

static void volume_slider(const char *label, const char *key, const char *help) {
    int v = SDL_atoi(input_ini_get("sound", key, "100"));
    bool set = ImGui::SliderInt(label, &v, 0, 100, "%d%%", ImGuiSliderFlags_AlwaysClamp);
    if (const int t = slider_turn()) { v = SDL_clamp((v + (t > 0 ? 0 : 4)) / 5 * 5 + t * 5, 0, 100); set = true; }
    if (set) {
        char s[8];
        snprintf(s, sizeof s, "%d", v);
        set_and_reload("sound", key, s);
    }
    if (help && ImGui::IsItemHovered()) help_text("%s", help);
}

static void tab_sound(void) {
    ImGui::TextWrapped("These come on top of the game's own sound options. You will hear the change when you resume.");
    volume_slider("Overall volume", "volume", "Everything, movies included.");
    volume_slider("Music", "music", nullptr);
    volume_slider("Voices", "voices", "Radio messages, briefings and other speech.");
    volume_slider("Sound effects", "effects", nullptr);
    checkbox("Cleaner sound", "sound", "clean_sound", true,
             "Clearer music with more treble, and no crackle when\neverything is loud at once. Off: closer to the console.");
    if (ImGui::Button("All to 100%")) {
        for (const char *key : {"volume", "music", "voices", "effects"}) input_ini_set("sound", key, "100");
        input_reload();
    }
}

static SDL_JoystickID first_pad(void) {
    int n = 0;
    SDL_JoystickID *ids = SDL_GetGamepads(&n), id = ids && n ? ids[0] : 0;
    SDL_free(ids);
    return id;
}

/* The settings file's name for a gamepad control, in plain words. */
static const char *pad_words(const char *key) {
    static const char *const words[][2] = {
        {"a", "A / Cross"}, {"b", "B / Circle"}, {"x", "X / Square"}, {"y", "Y / Triangle"},
        {"leftshoulder", "LB / L1"}, {"rightshoulder", "RB / R1"}, {"lefttrigger", "LT / L2"}, {"righttrigger", "RT / R2"},
        {"leftstick", "Left stick click"}, {"rightstick", "Right stick click"}, {"start", "Start"}, {"back", "Back"},
        {"dpup", "D-pad up"}, {"dpdown", "D-pad down"}, {"dpleft", "D-pad left"}, {"dpright", "D-pad right"},
        {"lefty-", "Left stick up"}, {"lefty+", "Left stick down"}, {"leftx-", "Left stick left"}, {"leftx+", "Left stick right"},
        {"righty-", "Right stick up"}, {"righty+", "Right stick down"}, {"rightx-", "Right stick left"}, {"rightx+", "Right stick right"}};
    static const char *const nintendo[4] = {"B / Cross", "A / Circle", "Y / Square", "X / Triangle"};
    const bool other = ON_ANDROID && first_pad() && input_letters(first_pad()) == 1;
    for (auto &w : words) if (!SDL_strcasecmp(w[0], key)) return other && &w - words < 4 ? nintendo[&w - words] : w[1];
    return key;
}

static void tab_controls(void) {
    static Uint64 asked;                /* waits 8 seconds for the press */
    if (listen_kind == LISTEN_NONE) asked = SDL_GetTicks();
    else if (SDL_GetTicks() - asked > 8000) listen_kind = LISTEN_NONE;
    ImGui::TextWrapped("Click + and press a key or gamepad control to add it; click a binding if you want to remove it. Esc, or waiting, cancels. "
                       "Outside missions (menus, garage, pause screen) the keyboard uses the \"Keys in menus\" column.");
    if (listen_kind != LISTEN_NONE)
        ImGui::TextColored(ImVec4(1, 0.8f, 0.2f, 1), "Press a %s for %s...", listen_kind == LISTEN_KEY ? "key" : "gamepad button or stick direction",
                           BUTTONS[listen_btn].label);
    if (!ImGui::BeginTable("binds", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp))
        return;
    ImGui::TableSetupColumn("PS1 button", ImGuiTableColumnFlags_WidthStretch, 1.15f);
    ImGui::TableSetupColumn("Keys in missions", ImGuiTableColumnFlags_WidthStretch, 1.0f);
    ImGui::TableSetupColumn("Keys in menus", ImGuiTableColumnFlags_WidthStretch, 1.15f);
    ImGui::TableSetupColumn("Controller", ImGuiTableColumnFlags_WidthStretch, 2.4f);
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
    ImGui::TableHeadersRow();
    ImGui::PopItemFlag();
    for (int b = 0; b < NB; b++) {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(BUTTONS[b].label);
        for (int col = 0; col < 3; col++) {
            ImGui::TableNextColumn();
            const char *sec = col == 0 ? "keyboard" : col == 1 ? "menu_keys" : "gamepad";
            char keys[16][48];
            int n = input_ini_keys_for(sec, BUTTONS[b].name, keys, 16);
            ImGui::PushID(b * 3 + col);
            for (int i = 0; i < n; i++) {
                ImGui::PushID(i);
                const char *shown = col == 2 ? pad_words(keys[i]) : keys[i];
                if (ImGui::SmallButton(shown)) ImGui::OpenPopup("remove");   /* asks: a slip used to lose a direction */
                if (ImGui::BeginPopup("remove")) {
                    ImGui::Text("Remove \"%s\" from this button?", shown);
                    if (ImGui::Button("Remove")) { set_and_reload(sec, keys[i], nullptr); ImGui::CloseCurrentPopup(); }
                    ImGui::SameLine();
                    if (ImGui::Button("Keep")) ImGui::CloseCurrentPopup();
                    ImGui::EndPopup();
                }
                ImGui::PopID();
                ImGui::SameLine();
            }
            if (ImGui::SmallButton("+")) { listen_kind = col < 2 ? LISTEN_KEY : LISTEN_PAD; listen_btn = b; listen_menu = col == 1; }
            ImGui::PopID();
        }
    }
    ImGui::EndTable();
}

static void button_combo(const char *label, const char *key, const char *def) {
    const char *cur = input_ini_get("mouse", key, def);
    if (ImGui::BeginCombo(label, cur)) {
        if (ImGui::Selectable("none", !SDL_strcasecmp(cur, "none"))) set_and_reload("mouse", key, "none");
        for (int b = 0; b < NB; b++)
            if (ImGui::Selectable(BUTTONS[b].label, !SDL_strcasecmp(cur, BUTTONS[b].name))) set_and_reload("mouse", key, BUTTONS[b].name);
        ImGui::EndCombo();
    }
}

static void tab_mouse(void) {
    ImGui::TextWrapped("Click in the game window to capture the mouse; Esc releases it. Moving it turns and looks.");
    slider("Sensitivity", "mouse", "sensitivity", 1.0f, 0.1f, 5.0f, "%.2f");
    checkbox("Invert Y", "mouse", "invert_y", false, nullptr);
    ImGui::SeparatorText("Buttons");
    button_combo("Left button", "left", "square");
    button_combo("Right button", "right", "triangle");
    button_combo("Middle button", "middle", "circle");
    button_combo("Wheel", "wheel", "circle");
    button_combo("Back (X1)", "x1", "none");
    button_combo("Forward (X2)", "x2", "none");
    ImGui::SeparatorText("In menus (no need to capture the mouse)");
    button_combo("Left button##menu", "menu_left", "cross");
    button_combo("Right button##menu", "menu_right", "triangle");
    button_combo("Middle button##menu", "menu_middle", "none");
    checkbox("Wheel moves up and down", "mouse", "menu_wheel", true, nullptr);
}

static void tab_gamepad(void) {
    ImGui::TextWrapped("Layouts put every controller button back at once. Single buttons are on the Controls page.");
    if (ImGui::Button("PlayStation layout")) { input_pad_layout(1); }
    if (ImGui::IsItemHovered())
        help_text("The default. Every button where the original has it: L1/R1 strafe, L2/R2 look,\nsquare fires, circle is the blade, triangle switches weapon. The sticks still move and aim.");
    ImGui::SameLine();
    if (ImGui::Button("Two-stick layout")) { input_pad_layout(0); }
    if (ImGui::IsItemHovered())
        help_text("Left stick moves, right stick aims. Triggers fire, left shoulder boosts,\nright shoulder switches weapon, click the right stick to look straight ahead.");
    if (ON_ANDROID && first_pad()) {
        bool nintendo = input_letters(first_pad()) == 1;
        if (ImGui::Checkbox("The bottom button is lettered B, as on Nintendo's", &nintendo)) input_letters_set(first_pad(), nintendo);
    }
    ImGui::Spacing();
    bool direct = SDL_strcasecmp(input_ini_get("options", "stick_aim", "direct"), "direct") == 0;
    if (ImGui::Checkbox("Right stick aims directly (smooth, like the mouse)", &direct))
        set_and_reload("options", "stick_aim", direct ? "direct" : "buttons");
    slider("Turn speed", "options", "stick_turn_speed", 24, 4, 60, "%.0f");
    slider("Look speed", "options", "stick_look_speed", 16, 4, 60, "%.0f");
    slider("Aim response", "options", "aim_curve", 1.6f, 1.0f, 3.0f, "%.1f");
    if (ImGui::IsItemHovered()) help_text("1.0: turning goes straight with the stick.\nHigher: finer aim near the middle, faster at the edge.");
    bool vib = !!SDL_strcasecmp(input_ini_get("options", "vibration", "true"), "false") && !!strcmp(input_ini_get("options", "vibration", "true"), "0");
    if (ImGui::Checkbox("Vibration", &vib)) set_and_reload("options", "vibration", vib ? "true" : "false");
    if (ImGui::IsItemHovered())
        help_text("Hits, hard landings and the like. Project Phantasma and Master of Arena\nshake the controller themselves, and have a switch for it in their own options.\nThe first Armored Core had no vibration: there it is an addition.");
    checkbox("Invert look", "options", "invert_look", false, nullptr);
    ImGui::Spacing();
    slider("Aim dead zone", "options", "aim_deadzone", 0.12f, 0.0f, 0.4f, "%.2f");
    if (ImGui::IsItemHovered()) help_text("Raise it if the view drifts with the stick let go.");
    slider("Walk dead zone", "options", "deadzone", 0.25f, 0.05f, 0.6f, "%.2f");
}

static void tab_general(void) {
    if (ON_ANDROID)
        checkbox("Show armour, weapons and radar on the second screen", "options", "second_screen", true,
                 "For handhelds with two screens. During missions the other one\nshows a map with radar, your armour, energy and ammunition.");
    if (!ON_ANDROID) {
        checkbox("Pause when the window is in the background", "options", "pause_unfocused", true, nullptr);
        char playing[96];
        snprintf(playing, sizeof playing, "Show \"Playing %s\" in Discord", in_menu ? "Armored Core" : game_title());
        checkbox(playing, "options", "discord", true,
                 "Tells the Discord app on this computer that you are playing,\nand whether you are in a mission. Nothing is sent anywhere else.");
    }
    static const char *const lang_names[] = {"Ask at every start", "English", "Fran\xC3\xA7" "ais", "Deutsch", "Italiano", "Espa\xC3\xB1ol"};
    static const char *const lang_keys[] = {"ask", "english", "french", "german", "italian", "spanish"};
    const char *lang_now = input_ini_get("options", "language", "ask");
    int lang = 0;
    for (int i = 1; i < 6; i++) if (!SDL_strcasecmp(lang_now, lang_keys[i])) lang = i;
    static int lang_sel;
    lang_sel = lang;
    if (!in_menu) only_on(game_has_language_menu(), "Only the European disc has a language menu;\nthis disc is in English.",
            [](const char *help) {
                if (ImGui::Combo("Game language", &lang_sel, lang_names, 6)) set_and_reload("options", "language", lang_keys[lang_sel]);
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) help_text("%s", help);
            },
            "With a language chosen, the language menu at the start is skipped.\nTakes effect at the next start.");
    checkbox("Skip intros", "options", "skip_intros", true,
             "Go straight to the title screen (no Sony and From Software logos, no opening\nmovie; on the European disc, after the piracy notice and the language menu).\nTakes effect at the next start.");
    ImGui::Spacing();
    ImGui::TextDisabled("Settings file: %s", input_ini_path());
    ImGui::TextDisabled("Delete it to get the defaults back.");
}

static void tab_debug(void) {
    ImGui::TextWrapped("These change how the game plays.");
    checkbox("Player can't be destroyed", "debug", "invincible", false,
             "Hits no longer lower your armour.\nYou can still fail a mission in other ways, such as\nrunning out of time or leaving the area.");
    checkbox("Enemies frozen", "debug", "freeze_enemies", false,
             "Enemies stand still and don't shoot. They can still be\ndestroyed. Shots already in the air keep going.");
    if (in_menu) {
        ImGui::TextDisabled("Human Plus is set from this menu while playing.");
        return;
    }
    int hp = hplus_level();
    static const char *const hp_names[] = {"Off", "Level 1", "Level 2", "Level 3"};
    if (ImGui::SliderInt("Human Plus", &hp, 0, 3, hp_names[SDL_clamp(hp, 0, 3)], ImGuiSliderFlags_NoInput)) hplus_set_level(hp);
    if (const int t = slider_turn()) hplus_set_level(SDL_clamp(hp + t, 0, 3));
    if (ImGui::IsItemHovered())
        help_text("The pilot's upgrades from going 50,000 C into debt and losing a mission,\n"
                          "without that: as if operated on 1, 4 or 6 times. Part of the pilot's\n"
                          "data, so it is saved with the game. Takes effect from the next mission.");
}

/* ---- save states ---- */
extern "C" unsigned picture_texture(unsigned tex, const uint32_t *rgba, int w, int h);   /* menu.cpp */

/* the slots' pictures, as textures; read again when a slot has changed */
static struct { bool used; char when[48]; unsigned tex; } slots[STATE_SLOTS];

static void slots_read(void) {
    static int seen = -1;
    if (seen == state_changes()) return;
    seen = state_changes();
    static StateInfo info;
    for (int i = 0; i < STATE_SLOTS; i++) {
        auto &s = slots[i];
        s.used = state_info(i, &info) != 0;
        if (!s.used) continue;
        SDL_DateTime t;
        if (SDL_TimeToDateTime((SDL_Time)info.time * 1000000000, &t, true)) {
            static const char *const months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
            snprintf(s.when, sizeof s.when, "%d %s, %02d:%02d", t.day, months[SDL_clamp(t.month, 1, 12) - 1], t.hour, t.minute);
        } else s.when[0] = 0;
        s.tex = picture_texture(s.tex, info.rgba, STATE_TW, STATE_TH);
    }
}

/* A question before something that can't be undone; true once it is answered with yes. */
static bool ask(const char *id, const char *what, const char *more, const char *yes) {
    bool ok = false;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16 * cur_scale, 14 * cur_scale));
    const bool open = ImGui::BeginPopup(id);
    ImGui::PopStyleVar();
    if (!open) return false;
    ImGui::TextUnformatted(what);
    if (more) ImGui::TextDisabled("%s", more);
    if (ImGui::Button(yes)) { ok = true; ImGui::CloseCurrentPopup(); }
    ImGui::SameLine();
    if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
    return ok;
}

static void tab_states(void) {
    slots_read();
    const float u = cur_scale, h = 78 * u, w = h * 4 / 3, bw = 82 * u;
    for (int i = 0; i < STATE_SLOTS; i++) {
        auto &s = slots[i];
        ImGui::PushID(i);
        const ImVec2 a = ImGui::GetCursorScreenPos();
        const float wide = ImGui::GetContentRegionAvail().x, top = ImGui::GetCursorPosY();
        ImDrawList *d = ImGui::GetWindowDrawList();
        if (s.used) d->AddImageRounded((ImTextureID)s.tex, a, ImVec2(a.x + w, a.y + h), ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, 5 * u);
        else d->AddRectFilled(a, ImVec2(a.x + w, a.y + h), IM_COL32(28, 30, 35, 255), 5 * u);
        d->AddRect(a, ImVec2(a.x + w, a.y + h), IM_COL32(45, 47, 55, 255), 5 * u);
        ImGui::SetCursorPos(ImVec2(w + 16 * u, top + 14 * u));
        if (i) ImGui::Text("Slot %d", i);
        else ImGui::TextUnformatted("Quick slot");
        ImGui::SetCursorPosX(w + 16 * u);
        ImGui::TextDisabled("%s", s.used ? s.when : "Empty");
        ImGui::SetCursorPos(ImVec2(wide - 3 * bw - 2 * 8 * u - 4 * u, top + h / 2 - ImGui::GetFrameHeight() / 2));
        bool save = false;
        if (ImGui::Button("Save", ImVec2(bw, 0))) { if (s.used) ImGui::OpenPopup("replace"); else save = true; }
        if (ask("replace", "Replace the state in this slot?", nullptr, "Replace")) save = true;
        ImGui::BeginDisabled(!s.used);
        ImGui::SameLine(0, 8 * u);
        if (ImGui::Button("Load", ImVec2(bw, 0))) ImGui::OpenPopup("load");
        ImGui::SameLine(0, 8 * u);
        if (ImGui::Button("Delete", ImVec2(bw, 0))) ImGui::OpenPopup("delete");
        ImGui::EndDisabled();
        if (ask("load", "Go back to this state?", "What you did since then is lost.\nSaves on the memory card stay.", "Load")) {
            state_load(i);
            overlay_set_open(0);
        }
        if (ask("delete", "Delete this state?", nullptr, "Delete")) state_delete(i);
        if (save) { state_save(i); overlay_set_open(0); }
        ImGui::SetCursorPos(ImVec2(0, top + h + 10 * u));
        ImGui::Dummy(ImVec2(1, 1));
        ImGui::PopID();
    }
    if (!ON_ANDROID) ImGui::TextDisabled("While playing: F5 saves to the quick slot, F9 loads it.");
    ImGui::TextDisabled("Keep saving in the game too: an update of this program may not\nbe able to read older states. Memory card saves always work.");
}

/* ---- carrying a pilot over ---- */
static void tab_carry(void) {
    static MemcardPilot list[32];
    static int n, last = -10;
    static Uint64 read_at;
    static char said[160];
    static bool again;
    const int frame = ImGui::GetFrameCount();
    if (frame > last + 1) said[0] = 0;
    if (again || frame > last + 1 || SDL_GetTicks() - read_at > 2000) {
        again = false;
        n = memcard_pilots(list, 32); read_at = SDL_GetTicks(); }
    last = frame;
    ImGui::TextWrapped("Your saves from the games before this one. Bring a pilot over, then choose LOAD GAME in the game's main menu. "
                       "Save there afterwards: from then on the pilot belongs to this game too. The old save stays as it is.");
    ImGui::Spacing();
    if (!n) ImGui::TextDisabled("No saves from the earlier games found yet.");
    const float bw = 150 * cur_scale;
    for (int i = 0; i < n; i++) {
        const MemcardPilot &p = list[i];
        ImGui::PushID(i);
        ImGui::AlignTextToFramePadding();
        if (p.sorties >= 0) ImGui::Text("%s, save %c", p.game, p.letter);
        else ImGui::Text("%s, %s", p.game, p.name);
        ImGui::SameLine();
        if (p.sorties >= 0) ImGui::TextDisabled("%d %s", p.sorties, p.sorties == 1 ? "mission" : "missions");
        else ImGui::TextUnformatted("");
        ImGui::SameLine(ImGui::GetContentRegionAvail().x + ImGui::GetCursorPosX() - bw - 4 * cur_scale);
        const bool bring = p.here != 1;
        if (ImGui::Button(p.here == 1 ? "Remove copy###carry" : p.here == 2 ? "Bring newer###carry" : "Bring over###carry", ImVec2(bw, 0))) {
            const int got = memcard_carry(i, bring);
            if (got < 0) SDL_strlcpy(said, "The game is using the memory card just now. Resume, wait a moment and try again.", sizeof said);
            else if (!got) SDL_strlcpy(said, "Both memory cards are full. Delete a save in the game first.", sizeof said);
            else if (bring) SDL_snprintf(said, sizeof said, "Done. In the game: LOAD GAME, then SLOT %d.", got);
            else SDL_strlcpy(said, "The copy is gone. The original save is still there.", sizeof said);
            again = true;
        }
        ImGui::PopID();
    }
    ImGui::Spacing();
    if (said[0]) ImGui::TextColored(ImVec4(1, 0.8f, 0.2f, 1), "%s", said);
}

/* A line at the bottom of the picture for a moment, while playing. */
static char toast[96];
static Uint64 toast_until;
extern "C" void overlay_toast(const char *text) {
    SDL_strlcpy(toast, text, sizeof toast);
    toast_until = SDL_GetTicks() + 2200;
}
extern "C" void overlay_toast_draw(void) {
    if (!ov_ready || ov_open || !toast_until) return;
    const Uint64 now = SDL_GetTicks();
    if (now >= toast_until) { toast_until = 0; return; }
    const float a = SDL_min(1.0f, (float)(toast_until - now) / 400.0f);
    ImGuiIO &io = ImGui::GetIO();
    const int flags = io.ConfigFlags;
    io.ConfigFlags = ImGuiConfigFlags_NoMouse | ImGuiConfigFlags_NoMouseCursorChange;
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    ImGui::NewFrame();
    const float u = SDL_max(1.0f, io.DisplaySize.y / 720.0f), size = 20 * u;
    const ImVec2 t = ImGui::GetFont()->CalcTextSizeA(size, FLT_MAX, 0, toast);
    const ImVec2 p(io.DisplaySize.x / 2 - t.x / 2, io.DisplaySize.y - t.y - 46 * u);
    ImDrawList *d = ImGui::GetForegroundDrawList();
    d->AddRectFilled(ImVec2(p.x - 18 * u, p.y - 10 * u), ImVec2(p.x + t.x + 18 * u, p.y + t.y + 10 * u), IM_COL32(12, 13, 17, (int)(215 * a)), 8 * u);
    d->AddText(ImGui::GetFont(), size, p, IM_COL32(236, 236, 238, (int)(255 * a)), toast);
    ImGui::Render();
    glr_to_window();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    io.ConfigFlags = flags;
}

/* The buttons' names as they are on the controller in use. */
static void pad_hint(void) {
    int n = 0;
    SDL_JoystickID *ids = SDL_GetGamepads(&n);
    SDL_Gamepad *gp = ids && n ? SDL_GetGamepadFromID(ids[0]) : nullptr;
    const bool nintendo = gp && ON_ANDROID && input_letters(ids[0]) == 1;
    SDL_free(ids);
    if (!nav.shown) { ImGui::TextDisabled("Changes save as you go."); return; }
    if (!gp) { ImGui::TextDisabled("Space: select    Esc: back    Page Up / Down: section"); return; }
    const bool ps = SDL_GetGamepadButtonLabel(gp, SDL_GAMEPAD_BUTTON_SOUTH) == SDL_GAMEPAD_BUTTON_LABEL_CROSS;
    ImGui::TextDisabled("%s: select    %s: back    %s: section", ps ? "Cross" : nintendo ? "B" : "A", ps ? "Circle" : nintendo ? "A" : "B",
                        ps ? "L1 / R1" : "L1 / R1 (LB / RB)");
}

/* Draw the overlay on top of what is already rendered (call before present). */
extern "C" void overlay_draw(void) {
    if (!ov_ready || !ov_open) return;
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    ImGuiContext &g = *ImGui::GetCurrentContext();
    pad_read();
    ImGui::NewFrame();
    /* left or right with nothing on that side: the other column */
    if (nav.edge && --nav.wait <= 0) {
        if (!pad_inside() && g.NavId == nav.at && (nav.column == 1) == (nav.edge < 0)) nav.go = nav.edge < 0 ? 1 : 2;
        nav.edge = 0;
    }
    ImGuiIO &io = ImGui::GetIO();
    /* the display's scale factor, or larger in a big window (1x per 720 lines) */
    float want = io.DisplaySize.y / 720.0f, dpi = SDL_GetWindowDisplayScale(ov_win);
    if (ON_ANDROID) want = io.DisplaySize.y / 660.0f;   /* a small screen held close: by its height alone */
    else if (want < dpi) want = dpi;
    if (want < 1) want = 1;
    if (want != cur_scale) {
        apply_theme(want);
        cur_scale = want;
    }
    io.FontGlobalScale = want;
    const ImGuiStyle &st = ImGui::GetStyle();
    const float u = want;
    static const struct { const char *name, *about; void (*draw)(void); int tab; } PAGES[] = {
        {"Save states", "Save anywhere, and go back to it", tab_states, 8},   /* first; these two not in the picker */
        {"Carry over", "Bring a pilot from an earlier game", tab_carry, 9},
        {"Graphics", "How the game is drawn", tab_graphics, 0},
        {"CRT filter", "The look of an old television", tab_crt, 5},
        {"Sound", "Volume levels", tab_sound, 7},
        {"Controls", "Keyboard and controller buttons", tab_controls, 1},
#if !ON_ANDROID
        {"Mouse", "Aiming with the mouse", tab_mouse, 2},
#endif
        {"Controller", "Sticks and aiming", tab_gamepad, 3},
        {"General", "Everything else", tab_general, 4},
        {"Cheats", "Shortcuts for playing around", tab_debug, 6},
    };
    const int PAGE_COUNT = (int)(sizeof PAGES / sizeof PAGES[0]);
    for (int i = 0; i < PAGE_COUNT; i++) if (select_tab == PAGES[i].tab) page = i;
    select_tab = -1;
    const int first = in_menu ? 2 : 0;
    const bool carry = !in_menu && memcard_has_earlier();
    if (page < first) page = first;
    if (page == 1 && !carry) page = 2;
    /* L1 / R1 (or Page Up / Down) step through the sections */
    if (listen_kind == LISTEN_NONE && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup)) {
        const int was = page;
        if (ImGui::IsKeyPressed(ImGuiKey_GamepadL1, false) || ImGui::IsKeyPressed(ImGuiKey_PageUp, false))
            page = page <= first ? PAGE_COUNT - 1 : page == 2 && !carry ? 0 : page - 1;
        if (ImGui::IsKeyPressed(ImGuiKey_GamepadR1, false) || ImGui::IsKeyPressed(ImGuiKey_PageDown, false))
            page = page + 1 >= PAGE_COUNT ? first : page == 0 && !carry ? 2 : page + 1;
        if (page != was) nav.go = nav.column + 1;
        /* back: to the sections, then out */
        if (nav.back) { if (nav.column) nav.go = 1; else overlay_set_open(0); }
    }
    nav.back = 0;

    ImGui::GetBackgroundDrawList()->AddRectFilled(ImVec2(0, 0), io.DisplaySize, IM_COL32(0, 0, 0, 150));
    ImVec2 size(SDL_min(io.DisplaySize.x * 0.92f, 1120 * u), SDL_min(io.DisplaySize.y * 0.90f, 660 * u));
    ImGui::SetNextWindowSize(size, ImGuiCond_Always);
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x / 2, io.DisplaySize.y / 2), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::Begin("###settings", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize |
                 ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();

    /* left: the sections, and the way out at the bottom */
    const float side = 210 * u, pad = 14 * u, row = 42 * u;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.040f, 0.043f, 0.055f, 1));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad, pad));
    ImGui::BeginChild("side", ImVec2(side, 0), ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGuiWindow *const side_win = ImGui::GetCurrentWindow();
    if (g.NavWindow == side_win) nav.column = 0;
    ImGui::PushFont(nullptr, 24);
    ImGui::TextUnformatted("SETTINGS");
    ImGui::PopFont();
    ImGui::TextDisabled(in_menu ? "All games" : "Game paused");
    ImGui::Dummy(ImVec2(0, 6 * u));
    ImGui::PushStyleVar(ImGuiStyleVar_SelectableTextAlign, ImVec2(0.0f, 0.5f));
    for (int i = first; i < PAGE_COUNT; i++) {
        if (i == 1 && !carry) continue;
        const ImVec2 at = ImGui::GetCursorScreenPos();
        ImGui::PushStyleColor(ImGuiCol_Text, i == page ? st.Colors[ImGuiCol_Text] : ImVec4(0.66f, 0.68f, 0.72f, 1));
        ImGui::Indent(10 * u);
        if (ImGui::Selectable(PAGES[i].name, i == page, 0, ImVec2(0, row - st.ItemSpacing.y))) {
            page = i;
            if (nav.down[P_OK] || nav.was[P_OK]) nav.go = 2;
        }
        if (nav.go == 1 && i == page) {
            ImGui::SetFocusID(ImGui::GetItemID(), side_win);
            nav.go = 0; nav.column = 0;
        } else if (nav.shown && !nav.go && i != page && ImGui::IsItemFocused()) page = i;   /* shown as one moves */
        ImGui::Unindent(10 * u);
        ImGui::PopStyleColor();
        if (i == page)
            ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(at.x, at.y - 2 * u), ImVec2(at.x + 4 * u, at.y + row - st.ItemSpacing.y + 2 * u),
                                                      IM_COL32(205, 70, 55, 255), 2 * u);
    }
    ImGui::PopStyleVar();
    const bool to_menu = !in_menu && g_to_menu;
    const float buttons = (in_menu ? 1 : to_menu ? 3 : 2) * (row + st.ItemSpacing.y);
    if (ImGui::GetContentRegionAvail().y > buttons)
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + ImGui::GetContentRegionAvail().y - buttons);
    if (ImGui::Button(in_menu ? "Back" : ON_ANDROID ? "Resume" : "Resume (F1)", ImVec2(-1, row))) overlay_set_open(0);
    if (to_menu) {
        if (ImGui::Button("Choose game", ImVec2(-1, row))) ImGui::OpenPopup("to_menu");
        if (ImGui::BeginPopup("to_menu")) {
            ImGui::TextUnformatted("Leave this game and go back to the game menu?");
            ImGui::TextDisabled("Anything since your last save is lost.");
            if (ImGui::Button("Leave")) { ov_to_menu = true; ImGui::CloseCurrentPopup(); }
            ImGui::SameLine();
            if (ImGui::Button("Stay")) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
    }
    if (!in_menu && ImGui::Button("Quit game", ImVec2(-1, row))) ov_quit = true;
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();

    /* right: the section's settings */
    ImGui::SameLine(0, 0);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(26 * u, 18 * u));
    ImGui::BeginChild("page", ImVec2(0, 0), ImGuiChildFlags_AlwaysUseWindowPadding,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PushFont(nullptr, 28);
    ImGui::TextUnformatted(PAGES[page].name);
    ImGui::PopFont();
    ImGui::TextDisabled("%s", PAGES[page].about);
    ImGui::Separator();
    ImGui::PopStyleVar();
    const float line = ImGui::GetTextLineHeight(), help = nav.shown && PAGES[page].tab < 8 ? line * 4 + 8 * u : 0;
    const float footer = ImGui::GetTextLineHeightWithSpacing() + help;
    help_now[0] = 0;
    char scroll_id[24];
    snprintf(scroll_id, sizeof scroll_id, "rows%d", page);   /* each section keeps its own scroll */
    ImGui::BeginChild(scroll_id, ImVec2(0, -footer));
    ImGuiWindow *const rows = ImGui::GetCurrentWindow();
    if (g.NavWindow == rows) nav.column = 1;
    if (nav.go == 2) {                  /* the first line that can be used */
        ImGui::SetNavWindow(rows);
        ImGui::NavInitWindow(rows, true);
        ImGui::SetScrollY(0);
        nav.go = 0; nav.column = 1;
    }
    ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x * 0.48f);
    PAGES[page].draw();
    ImGui::PopItemWidth();
    ImGui::EndChild();
    if (help > 0) {
        const float y = ImGui::GetCursorPosY();
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.74f, 0.76f, 0.80f, 1));
        ImGui::TextWrapped("%s", help_now);
        ImGui::PopStyleColor();
        ImGui::SetCursorPosY(y + help);
    }
    pad_hint();
    ImGui::EndChild();
    ImGui::End();
    /* the mark never gets lost: back into its column when what it was on is gone */
    if (nav.shown) {
        ImGui::SetNavCursorVisible(true);
        g.NavHighlightItemUnderNav = true;
        const bool lost = !pad_inside() && ((g.NavWindow != side_win && g.NavWindow != rows) || !g.NavId) && !g.NavInitRequest && !g.NavInitResult.ID;
        static int frames;
        frames = lost ? frames + 1 : 0;
        if (frames > 2) { nav.go = frames > 5 ? 1 : nav.column + 1; }
    }
    ImGui::Render();
    glr_to_window();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}
