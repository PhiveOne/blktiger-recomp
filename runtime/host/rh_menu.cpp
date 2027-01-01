// rh_menu.cpp - rh_menu.h on recomp-common's menu. Part of the recomp host; GPL-3.0-or-later.
#include "rh_menu.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

#include "recomp-common/menu.h"
#include "rh_cheats.h"
#include "rh_config.h"
#include "rh_input.h"
#include "rh_states.h"
#include "rh_ui.h"

namespace {

struct Feature {
    recomp::MenuFeature row;
    std::function<int()> get;
    std::function<void(int)> set;
};
struct Command {
    recomp::MenuCommand row;
    std::function<int()> run; // an RH_MENU_* result
};

recomp::Menu menu;
std::vector<Feature> features;
std::vector<Command> commands;
std::string title_text;
int player;               // the player the Controls page shows
int bind_kind, bind_which; // RH_BIND_*
uint32_t shown_controls = (1u << RH_NCTRL) - 1;
int players = 2;
std::string control_names[RH_NCTRL];
const RhMenuExtra *extras;
unsigned display_features = RH_MENU_ROTATE;
std::string shape_name = "Original",
            shape_about = "The cabinet monitor's shape (4:3 or 16:9), or the picture's pixels square.";
int nextras;
bool stale; // (the rows to build again, once the menu is out of the call that changed them)

// ---- the look: the family's (ajax-recomp's), the browser's 8x8 capitals and its colours -----------------------

// The menu asks for text `size` pixels tall (a capital's height): the font's capitals are 7 font pixels, so it draws
// at a whole scale near size / 7.
class Font8 final : public recomp::MenuFont {
public:
    float Width(const char *s, float size) const override { return float(rh_ui_text8_width(s, Scale(size))); }
    void Draw(uint32_t *pixels, int width, int height, float x, float y, float size, uint32_t color,
              const char *s) const override {
        rh_ui_text8(pixels, width, height, int(x + 0.5f), int(y + 0.5f), Scale(size), color, s);
    }

private:
    static int Scale(float size) {
        const int scale = int(size / 7.0f + 0.5f);
        return scale < 1 ? 1 : scale;
    }
};
const Font8 font8;

recomp::MenuColors family_colors() { // 0xAABBGGRR
    recomp::MenuColors c;
    c.shade = 0;                  // (none: the runner dims the game itself, Display > Game dimming)
    c.panel = 0xFF311A10u;        // navy
    c.bar = 0xFF3769B6u;          // the orange strip along the top,
    c.barHeight = 8;              // as tall as the save state browser's (9 of its 640 pixels, shown at 90 %)
    c.border = 0;                 // (no outline round the panel)
    c.heading = 0xFF6BC6F6u;      // gold
    c.text = 0xFFEAF1F2u;         // white
    c.dim = 0xFF967C6Fu;          // grey-blue
    c.on = 0xFF6BC6F6u;           // gold
    c.danger = 0xFF808CFFu;
    c.divider = 0xFF816455u;
    c.selectFill = 0xFF885A3Eu;   // the row chosen: blue
    c.selectBorder = 0xFF6BC6F6u; // with a gold outline
    c.selectText = 0xFF6BC6F6u;
    c.description = 0xFFEAF1F2u;
    c.hint = 0xFFA08374u;
    return c;
}

// ---- helpers ----------------------------------------------------------------------------------------------

std::vector<std::string> numbered(int from, int to, int step, const char *format) {
    std::vector<std::string> v;
    char b[32];
    for (int n = from; n <= to; n += step) {
        snprintf(b, sizeof b, format, n);
        v.push_back(b);
    }
    return v;
}

// The values from `from` to `to` in steps of `step`, as numbered() names them
std::vector<int> stepped(int from, int to, int step) {
    std::vector<int> v;
    for (int n = from; n <= to; n += step) v.push_back(n);
    return v;
}

// The place of the value in a list of values (the nearest when it is not in it)
int place_of(int value, const std::vector<int> &values) {
    int best = 0;
    for (size_t i = 0; i < values.size(); i++)
        if (std::abs(values[i] - value) < std::abs(values[best] - value)) best = int(i);
    return best;
}

void feature(const char *page, const char *title, const char *description, std::vector<std::string> choices,
             std::function<int()> get, std::function<void(int)> set) {
    features.push_back({recomp::MenuFeature{page, title, description, std::move(choices)}, std::move(get), std::move(set)});
}
// a choice among values: the row shows `names`, the setting holds `values`
void valued(const char *page, const char *title, const char *description, std::vector<std::string> names,
            std::vector<int> values, int *setting, int apply) {
    features.push_back({recomp::MenuFeature{page, title, description, std::move(names)},
                        [setting, values] { return place_of(*setting, values); },
                        [setting, values, apply](int i) {
                            *setting = values[size_t(i)];
                            if (apply >= 0) rh_menu_host_apply(apply);
                        }});
}
void toggle(const char *page, const char *title, const char *description, int *setting, int apply = -1) {
    features.push_back({recomp::MenuFeature{page, title, description}, [setting] { return *setting ? 1 : 0; },
                        [setting, apply](int v) {
                            *setting = v != 0;
                            if (apply >= 0) rh_menu_host_apply(apply);
                        }});
}
void command(const char *page, const std::string &title, const char *description, std::function<int()> run) {
    commands.push_back({recomp::MenuCommand{page, title, description}, std::move(run)});
}

std::string upper(std::string s) {
    for (char &c : s) c = char(toupper(static_cast<unsigned char>(c)));
    return s;
}
std::string key_name(int sc) {
    const char *n = sc > 0 ? rh_menu_host_key_name(sc) : "";
    return n && *n ? upper(n) : "-";
}
// Controller inputs by place: A is the bottom face button on any controller
std::string button_name(int b) {
    static const char *const names[] = {"A",  "B",     "X",       "Y",         "BACK",      "GUIDE",      "START",
                                        "L3", "R3",    "LB",      "RB",        "D-PAD UP",  "D-PAD DOWN", "D-PAD LEFT",
                                        "D-PAD RIGHT", "MISC", "PADDLE 1", "PADDLE 2", "PADDLE 3", "PADDLE 4", "TOUCHPAD"};
    return b >= 0 && b < int(sizeof names / sizeof *names) ? names[b] : "-";
}
std::string pad_name(const RhPad &p) {
    if (p.kind == RH_PAD_BUTTON) return button_name(p.code);
    if (p.kind != RH_PAD_AXIS) return "-";
    static const char *const sticks[4][2] = {{"LS LEFT", "LS RIGHT"}, {"LS UP", "LS DOWN"}, {"RS LEFT", "RS RIGHT"},
                                             {"RS UP", "RS DOWN"}};
    if (p.code >= 0 && p.code < 4) return sticks[p.code][p.dir > 0];
    return p.code == 4 ? "LT" : p.code == 5 ? "RT" : "-";
}
std::string control_title(int c) {
    if (!control_names[c].empty()) return control_names[c];
    static const char *const titles[RH_NCTRL] = {"Button 1", "Button 2", "Button 3", "Button 4", "Button 5",
                                                 "Button 6", "Start",    "Coin",     "Up",       "Down",
                                                 "Left",     "Right",    "Test",     "Service",  "Combo 1",
                                                 "Combo 2",  "Combo 3",  "Combo 4"};
    return titles[c];
}
std::string padded(std::string s, size_t n) {
    while (s.size() < n) s += ' ';
    return s;
}

const char *const hotkey_titles[RH_NHK] = {"Esc menu", "Save state", "Load state", "Fast forward", "Fullscreen",
                                           "State browser", "Rewind"};
bool state_hotkey(int hk) { return hk == RH_HK_SAVE || hk == RH_HK_LOAD || hk == RH_HK_STATES || hk == RH_HK_REWIND; }

std::string hotkey_pad(int hk) {
    const int b = rh_cfg.hotkey[hk].button;
    std::string s;
    if (b == RH_BTN_CLASSIC) {
        const char *name = rh_input_classic_name(hk);
        if (!*name) return "-";
        s = std::string(name) + (rh_input_classic_free(hk) ? "" : " (USED)");
    } else {
        s = b >= 0 ? button_name(b) : "-";
    }
    if (state_hotkey(hk) && !rh_cfg.pad_shortcuts && s != "-") s += " (OFF)";
    return s;
}

// ---- the pages ------------------------------------------------------------------------------------------------

const char *const kDisplay = "Display", *const kGraphics = "Graphics", *const kAudio = "Audio",
                  *const kStates = "States", *const kCheats = "Cheats", *const kControls = "Controls",
                  *const kHotkeys = "Hotkeys", *const kButtons = "Buttons", *const kRapid = "Rapid fire",
                  *const kShader = "Shader settings";

void build() {
    features.clear();
    commands.clear();
    RhConfig &c = rh_cfg;

    valued(kDisplay, "Screen mode", "In a window, a borderless window over the whole screen, or the screen's own mode.",
           {"Windowed", "Borderless fullscreen", "Exclusive fullscreen"}, {0, 1, 2}, &c.fullscreen, RH_APPLY_FULLSCREEN);
    valued(kDisplay, "Window scale", "The window's size, in times the game's picture.", numbered(1, 6, 1, "%dx"),
           {1, 2, 3, 4, 5, 6}, &c.window_scale, RH_APPLY_WINDOW);
    valued(kDisplay, "Aspect ratio", shape_about.c_str(), {shape_name, "Square pixels"}, {0, 1}, &c.aspect, RH_APPLY_WINDOW);
    if (display_features & RH_MENU_ROTATE)
        valued(kDisplay, "Rotate", "Turns the picture, for a monitor on its side.",
               {"None", "Clockwise", "Upside down", "Counter-clockwise"}, {0, 1, 2, 3}, &c.rotate, RH_APPLY_WINDOW);
    valued(kDisplay, "Game dimming behind the menu", "How dark the game is behind the menu.", numbered(0, 100, 10, "%d%%"),
           {0, 10, 20, 30, 40, 50, 60, 70, 80, 90, 100}, &c.dim, -1);
    valued(kDisplay, "Menu opacity", "How much of the game shows through the menu.", numbered(30, 100, 5, "%d%%"),
           {30, 35, 40, 45, 50, 55, 60, 65, 70, 75, 80, 85, 90, 95, 100}, &c.opacity, -1); /* (steps of 5: the default 75) */
    valued(kDisplay, "Hide mouse in fullscreen after", "The pointer goes after this long without moving.",
           numbered(1, 10, 1, "%d s"), {1, 2, 3, 4, 5, 6, 7, 8, 9, 10}, &c.mouse_hide, -1);

    toggle(kGraphics, "Integer scaling", "The picture only at whole multiples of its size (sharp, with borders).",
           &c.integer_scale);
    valued(kGraphics, "Frame pacing",
           "VRR: the game's 60 Hz with vsync (G-Sync, FreeSync). VSYNC: a 60/120/240 Hz display paces the game. "
           "Timer: the game's 60 Hz, vsync off.",
           {"VRR", "VSync", "Timer"}, {RH_PACE_VRR, RH_PACE_VSYNC, RH_PACE_TIMER}, &c.pacing, RH_APPLY_PACING);
    toggle(kGraphics, "Performance overlay", "Frame times and speed in a corner (F10).", &c.perf_overlay);
    valued(kGraphics, "Overlay position", "The corner the performance overlay goes in.",
           {"Top left", "Top right", "Bottom left", "Bottom right"}, {0, 1, 2, 3}, &c.perf_corner, -1);
    // Graphics > Shader and its page, as pcenginerecomp's pause menu has them (its display shader, display.hlsl)
    valued(kGraphics, "Shader", "A look for the picture.", {"Off", "Sharp", "CRT", "Smooth", "LCD", "Monochrome", "CRT with mask"},
           {0, 1, 2, 3, 4, 5, 6}, &c.shader, RH_APPLY_SHADER);
    valued(kShader, "Scanlines", "How dark the lines between the picture's lines are.", numbered(0, 100, 2, "%d%%"),
           stepped(0, 100, 2), &c.shader_scanline, RH_APPLY_SHADER_PARAMS);
    valued(kShader, "Mask", "The strength of the CRT's phosphor mask.", numbered(0, 100, 2, "%d%%"), stepped(0, 100, 2),
           &c.shader_mask, RH_APPLY_SHADER_PARAMS);
    valued(kShader, "Grid", "The strength of the LCD's grid.", numbered(0, 100, 2, "%d%%"), stepped(0, 100, 2),
           &c.shader_grid, RH_APPLY_SHADER_PARAMS);
    valued(kShader, "Vignette", "How much the corners darken.", numbered(0, 100, 2, "%d%%"), stepped(0, 100, 2),
           &c.shader_vignette, RH_APPLY_SHADER_PARAMS);
    valued(kShader, "Brightness", "The picture's brightness.", numbered(50, 200, 5, "%d%%"), stepped(50, 200, 5),
           &c.shader_brightness, RH_APPLY_SHADER_PARAMS);
    valued(kShader, "Saturation", "The picture's colour.", numbered(0, 200, 5, "%d%%"), stepped(0, 200, 5),
           &c.shader_saturation, RH_APPLY_SHADER_PARAMS);
    valued(kShader, "Softness", "A slight blur of the picture.", numbered(0, 100, 5, "%d%%"), stepped(0, 100, 5),
           &c.softness, RH_APPLY_EFFECTS);
    valued(kShader, "Persistence", "How long the last frames glow on.", numbered(0, 100, 5, "%d%%"), stepped(0, 100, 5),
           &c.persistence, RH_APPLY_EFFECTS);

    toggle(kAudio, "Sound", "The game's sound on or off.", &c.audio_on, RH_APPLY_AUDIO);
    valued(kAudio, "Volume", "How loud the game is.", numbered(0, 100, 10, "%d%%"),
           {0, 10, 20, 30, 40, 50, 60, 70, 80, 90, 100}, &c.volume, RH_APPLY_AUDIO);

    command(kStates, "State browser", "The nine slots with their pictures (F7).", [] { return int(RH_MENU_STATES); });
    command(kStates, "Rewind", "Back to a moment of the last minutes of play (F8).", [] { return int(RH_MENU_REWIND); });
    toggle(kStates, "Rewind on", "Keeps snapshots of the game to go back to (memory: a snapshot is the whole game).",
           &c.rewind_on, RH_APPLY_REWIND);
    valued(kStates, "Snapshots kept", "How many snapshots rewind keeps.", {"5", "10", "20", "30", "60"}, {5, 10, 20, 30, 60},
           &c.rewind_depth, RH_APPLY_REWIND);
    valued(kStates, "Snapshot interval", "The time between rewind's snapshots.", {"0.25 s", "0.5 s", "1 s", "2 s", "5 s"},
           {15, 30, 60, 120, 300}, &c.rewind_interval, RH_APPLY_REWIND);
    // The time the hold bar takes to fill: 0 to 10 s in quarters of a second
    std::vector<std::string> holds{"At once"};
    for (int quarters = 1; quarters <= 40; quarters++) {
        char b[16];
        snprintf(b, sizeof b, "%g s", quarters * 0.25);
        holds.push_back(b);
    }
    features.push_back({recomp::MenuFeature{kStates, "Hold to load",
                                            "How long F1-F9 or the load button is held to load: the time the bar takes to fill.",
                                            holds},
                        [] { return place_of(int(rh_cfg.load_hold * 100 + 0.5f), stepped(0, 1000, 25)); },
                        [](int i) {
                            rh_cfg.load_hold = i * 0.25f;
                            rh_menu_host_apply(RH_APPLY_LOAD_HOLD);
                        }});
    toggle(kStates, "Controller state shortcuts", "Player 1's controller saves, loads and opens the browser and rewind.",
           &c.pad_shortcuts);
    valued(kStates, "Save / load buttons", "What the controller's do: save and load the slot, or open the state browser.",
           {"Use the slot", "Open browser"}, {0, 1}, &c.selector, -1);

    toggle(kCheats, "Cheats on", "All the cheats below at once, each keeping its own switch.", &c.cheats_on);
    for (int i = 0; i < rh_cheats_count(); i++) {
        std::string d = rh_cheats_valid(i) ? std::string(rh_cheats_code(i))
                                           : "Not understood (not applied): " + std::string(rh_cheats_code(i));
        if (rh_cheats_custom(i)) d += "  (your file)";
        feature(kCheats, rh_cheats_name(i), d.c_str(), {}, [i] { return rh_cheats_enabled(i); },
                [i](int v) { rh_cheats_set_enabled(i, v); });
    }
    std::string where = std::string("Reads the cheat files again: ") + rh_cheats_custom_path();
    command(kCheats, "Reload cheat files", where.c_str(), [] {
        rh_cheats_reload();
        rh_menu_refresh();
        char b[64];
        snprintf(b, sizeof b, "%d cheats", rh_cheats_count());
        menu.Note(b);
        return int(RH_MENU_OPEN);
    });

    if (players > 1)
        feature(kControls, "Player", "Whose controls the rows below are.", numbered(1, players, 1, "Player %d"),
                [] { return player; },
                [](int v) {
                    player = v;
                    rh_menu_refresh();
                });
    feature(kControls, "Input device", "What this player plays with (the n-th controller connected is player n's).",
            {"None", "Keyboard", "Controller", "Both"}, [] { return rh_cfg.player[player].device; },
            [](int v) { rh_cfg.player[player].device = v; });
    feature(kControls, "Stick deadzone", "How far a stick moves before it counts.", numbered(10, 50, 5, "%d%%"),
            [] { return place_of(rh_cfg.player[player].deadzone, {10, 15, 20, 25, 30, 35, 40, 45, 50}); },
            [](int i) { rh_cfg.player[player].deadzone = 10 + 5 * i; });
    for (int b = 0; b < RH_NCTRL; b++) {
        if (!(shown_controls >> b & 1)) continue;
        const RhPlayer &p = rh_cfg.player[player];
        std::string t = padded(control_title(b), 10) + key_name(p.key[b]) + " / " + pad_name(p.pad[b]);
        command(kButtons, t, "Enter, then press a key or controller input for it (Esc: as it was, Delete: none).",
                [b] {
                    bind_kind = RH_BIND_CONTROL;
                    bind_which = b;
                    return int(RH_MENU_OPEN);
                });
    }
    // one rate for every button (settings.ini [rapid_fire] has one each: the row shows the first button's)
    feature(kRapid, "Rapid fire rate", "How many times a second a rapid fire button presses.", numbered(1, 30, 1, "%d"),
            [] {
                for (int b = RH_B1; b <= RH_B6; b++)
                    if (shown_controls >> b & 1) return rh_cfg.rapid_rate[b] - 1;
                return rh_cfg.rapid_rate[RH_B1] - 1;
            },
            [](int i) {
                for (int b = RH_B1; b <= RH_B6; b++) rh_cfg.rapid_rate[b] = i + 1;
            });
    for (int b = RH_B1; b <= RH_B6; b++) {
        if (!(shown_controls >> b & 1)) continue;
        std::string t = control_title(b);
        feature(kRapid, t.c_str(), "While held, it presses again and again.",
                {}, [b] { return int(rh_cfg.player[player].rapid[b]); },
                [b](int v) { rh_cfg.player[player].rapid[b] = (unsigned char)(v != 0); });
    }
    command(kButtons, "Defaults for this player", "This player's keys and controller as they first were.", [] {
        rh_cfg.player[player] = rh_config_default_player(player);
        rh_menu_refresh();
        return int(RH_MENU_OPEN);
    });

    for (int hk = 0; hk < RH_NHK; hk++) {
        std::string t = padded(hotkey_titles[hk], 14) + key_name(rh_cfg.hotkey[hk].key) + " / " + hotkey_pad(hk);
        const char *about = hk == RH_HK_MENU     ? "Opens this menu."
                            : hk == RH_HK_SAVE   ? "Saves the slot chosen on the first page."
                            : hk == RH_HK_LOAD   ? "Held, loads the slot chosen on the first page."
                            : hk == RH_HK_FF     ? "Held, the game runs four times as fast."
                            : hk == RH_HK_STATES ? "The state browser."
                            : hk == RH_HK_REWIND ? "Rewind."
                                                 : "Fullscreen or a window.";
        std::string d = std::string(about) +
                        " Enter, then press a key or player 1's controller button (Esc: as it was, Delete: none). "
                        "USED: the game has that button.";
        command(kHotkeys, t, d.c_str(),
                [hk] {
                    bind_kind = RH_BIND_HOTKEY;
                    bind_which = hk;
                    return int(RH_MENU_OPEN);
                });
    }
    command(kHotkeys, "Original shortcuts",
            "LB save, hold RB load, Back+RB browser, Back+R3 rewind, Back fast forward (where the game leaves them free).",
            [] {
                for (int hk : {RH_HK_SAVE, RH_HK_LOAD, RH_HK_STATES, RH_HK_REWIND, RH_HK_FF})
                    rh_cfg.hotkey[hk].button = RH_BTN_CLASSIC;
                rh_menu_refresh();
                return int(RH_MENU_OPEN);
            });

    for (int i = 0; i < nextras; i++) {
        const RhMenuExtra *e = &extras[i];
        std::vector<std::string> names;
        for (int k = 0; e->choices && k < e->nchoices; k++) names.push_back(e->choices[k]);
        feature(e->category, e->title, e->description ? e->description : "", names,
                [e] { return e->get ? e->get(e->id) : 0; }, [e](int v) {
                    if (e->set) e->set(e->id, v);
                });
    }
}

void configure() {
    build();
    recomp::MenuConfig cfg;
    cfg.title = title_text;
    using R = recomp::MenuRow;
    cfg.groups = {{R(R::Resume)}, {R(R::Save), R(R::Load), R(R::Slot)}, {R(R::Pages)}, {R(R::Reset), R(R::Quit)}};
    for (const Feature &f : features) cfg.features.push_back(f.row);
    for (const Command &c : commands) cfg.commands.push_back(c.row);
    cfg.pages = {recomp::MenuPage{kShader, kGraphics, "The shader's strengths and the picture's softness.", false, {}, "Shader"},
                 recomp::MenuPage{kButtons, kControls, "This player's key and controller input for each control.", false},
                 recomp::MenuPage{kRapid, kControls, "Buttons that press again and again while held.", false},
                 recomp::MenuPage{kHotkeys, kControls, "The runner's own keys and buttons.", false},
                 recomp::MenuPage{kControls, "", "Keys, controllers and rapid fire.", false},
                 recomp::MenuPage{kStates, "", "The browser, rewind and the state buttons.", false}};
    cfg.value = [](size_t i) { return i < features.size() ? features[i].get() : 0; };
    cfg.setValue = [](size_t i, int v) {
        if (i < features.size()) features[i].set(v);
    };
    cfg.muted = [] { return !rh_cfg.audio_on; };
    cfg.setMuted = [](bool m) {
        rh_cfg.audio_on = !m;
        rh_menu_host_apply(RH_APPLY_AUDIO);
    };
    cfg.confirmName = "Enter or A";
    cfg.closeName = "Esc or B";
    cfg.slots = 9;
    menu.Configure(std::move(cfg));
}

void fresh() {
    if (stale && menu.IsOpen()) configure();
    stale = false;
}

int handle(recomp::Menu::Chosen ch) {
    rh_cfg.slot = menu.Slot();
    fresh();
    switch (ch.kind) {
    case recomp::Menu::Chosen::Save:
        if (rh_menu_host_save(menu.Slot())) {
            menu.Close();
            return RH_MENU_RESUME;
        }
        menu.Note("Not saved: see the message in the corner");
        break;
    case recomp::Menu::Chosen::Load:
        if (rh_menu_host_load(menu.Slot())) {
            menu.Close();
            return RH_MENU_RESUME;
        }
        menu.Note("Not loaded: see the message in the corner");
        break;
    case recomp::Menu::Chosen::Quit: menu.Close(); return RH_MENU_QUIT;
    case recomp::Menu::Chosen::Reset: rh_menu_host_reset(); break;
    case recomp::Menu::Chosen::Command:
        if (ch.id >= 0 && size_t(ch.id) < commands.size()) {
            const int r = commands[size_t(ch.id)].run();
            if (r != RH_MENU_OPEN) menu.Close();
            if (bind_kind != RH_BIND_NONE) menu.Note("Press a key or button ... (Esc: as it was, Delete: none)");
            return r;
        }
        break;
    default: break;
    }
    return menu.IsOpen() ? RH_MENU_OPEN : RH_MENU_RESUME;
}

void bound() {
    bind_kind = RH_BIND_NONE;
    rh_menu_refresh();
    menu.Note("");
}

} // namespace

extern "C" {

void rh_menu_extras(const RhMenuExtra *rows, int count) { extras = rows, nextras = rows ? count : 0; }
void rh_menu_controls(uint32_t mask, int n) {
    shown_controls = mask;
    players = n < 1 ? 1 : n > RH_MAX_PLAYERS ? RH_MAX_PLAYERS : n;
    if (player >= players) player = 0;
}
void rh_menu_display(unsigned features, const char *name, const char *about) {
    display_features = features;
    shape_name = name ? name : "Original";
    shape_about = about ? about : "The cabinet monitor's shape (4:3 or 16:9), or the picture's pixels square.";
}
void rh_menu_control_name(int control, const char *name) {
    if (control >= 0 && control < RH_NCTRL) control_names[control] = name ? name : "";
}

void rh_menu_open(const char *title) {
    title_text = title ? title : "";
    bind_kind = RH_BIND_NONE;
    menu.SetFont(&font8);
    menu.SetColors(family_colors());
    configure();
    menu.SetSlot(rh_cfg.slot);
    menu.Open();
}
int rh_menu_is_open(void) { return menu.IsOpen(); }
void rh_menu_close(void) {
    bind_kind = RH_BIND_NONE;
    menu.Close();
}
void rh_menu_refresh(void) { stale = true; }

int rh_menu_buttons(unsigned pressed) {
    if (bind_kind != RH_BIND_NONE) return RH_MENU_OPEN;
    return handle(menu.Buttons(pressed));
}

int rh_menu_mouse(int what, float x, float y) {
    if (bind_kind != RH_BIND_NONE) return RH_MENU_OPEN;
    static const recomp::MenuMouse m[] = {recomp::MenuMouse::Move, recomp::MenuMouse::Click, recomp::MenuMouse::Back,
                                          recomp::MenuMouse::WheelUp, recomp::MenuMouse::WheelDown};
    if (what < 0 || what > 4) return RH_MENU_OPEN;
    return handle(menu.Mouse(m[what], x, y));
}

void rh_menu_draw(uint32_t *pixels, int width, int height) {
    if (bind_kind == RH_BIND_CONTROL) {
        std::string n = "Press a key or controller input for " + control_title(bind_which) + " (player " +
                        std::to_string(player + 1) + "). Esc: as it was, Delete: none";
        menu.Note(n);
    } else if (bind_kind == RH_BIND_HOTKEY) {
        menu.Note(std::string("Press a key or controller button for ") + hotkey_titles[bind_which] +
                  ". Esc: as it was, Delete: none");
    }
    fresh();
    menu.Draw(pixels, width, height);
}

int rh_menu_binding(int *p, int *which) {
    if (p) *p = player;
    if (which) *which = bind_which;
    return bind_kind;
}

void rh_menu_bind_key(int sc) {
    enum { ESCAPE = 41, DELETE = 76 };
    if (bind_kind == RH_BIND_NONE) return;
    if (sc == ESCAPE) return bound();
    if (bind_kind == RH_BIND_CONTROL) {
        RhPlayer &p = rh_cfg.player[player];
        if (sc == DELETE) {
            p.key[bind_which] = 0;
            p.pad[bind_which] = RhPad{RH_PAD_NONE, 0, 0};
        } else {
            for (int &k : p.key) // (one key drives one control of a player)
                if (k == sc) k = 0;
            p.key[bind_which] = sc;
        }
    } else {
        if (sc == DELETE) {
            rh_cfg.hotkey[bind_which] = RhHotkey{0, RH_BTN_NONE};
        } else {
            for (RhHotkey &h : rh_cfg.hotkey) // (one key does one thing)
                if (h.key == sc) h.key = 0;
            rh_cfg.hotkey[bind_which].key = sc;
        }
        if (rh_cfg.hotkey[RH_HK_MENU].key <= 0) rh_cfg.hotkey[RH_HK_MENU].key = ESCAPE; // (the menu stays reachable)
    }
    bound();
}

void rh_menu_bind_button(int button) {
    if (bind_kind == RH_BIND_CONTROL) {
        RhPlayer &p = rh_cfg.player[player];
        for (RhPad &q : p.pad)
            if (q.kind == RH_PAD_BUTTON && q.code == button) q = RhPad{RH_PAD_NONE, 0, 0};
        p.pad[bind_which] = RhPad{RH_PAD_BUTTON, button, 0};
    } else if (bind_kind == RH_BIND_HOTKEY) {
        for (RhHotkey &h : rh_cfg.hotkey)
            if (h.button == button) h.button = RH_BTN_NONE;
        rh_cfg.hotkey[bind_which].button = button;
    } else {
        return;
    }
    bound();
}

void rh_menu_bind_axis(int axis, int dir) {
    if (bind_kind != RH_BIND_CONTROL) return; // (sticks and triggers are no hotkeys)
    RhPlayer &p = rh_cfg.player[player];
    for (RhPad &q : p.pad)
        if (q.kind == RH_PAD_AXIS && q.code == axis && q.dir == dir) q = RhPad{RH_PAD_NONE, 0, 0};
    p.pad[bind_which] = RhPad{RH_PAD_AXIS, axis, dir};
    bound();
}

} // extern "C"
