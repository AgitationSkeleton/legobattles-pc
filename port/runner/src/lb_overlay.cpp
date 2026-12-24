// lb_overlay.cpp - the LEGO Battles ImGui layer.
//
// Part of legobattles-decomp. Not an upstream ndsrecomp file; see
// port/runner/README.md.
//
// HONESTY RULE: every change to the code that supports the recomp port is
// based on a strict understanding of the decomp, never guessed or pretended.
//
// Every control below is real UI with real persisted state, but most of them
// do not yet reach the simulation, because the ROM work that would tell us
// WHERE to reach has not been done for them. Rather than ship switches that
// look functional and do nothing, each one carries an explicit state:
//
//   WIRED      the control changes the running game
//   READ       the ROM location is known (docs/ cites it) but not hooked up
//   UNSEEN     the whole chain is present and traced -- widget, accessor and
//              consumer -- but it has never been WATCHED taking effect,
//              because the harness cannot stage the situation it needs. It is
//              untested, not known-broken. See the note above the enum.
//   BLOCKED    the ROM IS read and the change is understood, but no mechanism
//              this port has can apply it. docs/143 counted which addresses the
//              recompiler dispatches to: gameplay functions have zero, so an
//              override on them never runs. A control in this state is honest
//              about being inert -- it is not a to-do, it is a dependency on
//              recompiler coverage.
//
// The badge is drawn next to the control. When something becomes WIRED the
// badge goes away. Nothing here fabricates an effect.
//
// UNREAD -- "the ROM has not been read for this yet" -- USED TO BE A FIFTH
// STATE AND IS GONE. Its last two users were the Unlock Santa and Unlock All
// Maps checkboxes, and docs/239 closed them by reading the cheat registry
// rather than by wiring them: 79 of the 155 records share the single string id
// 0x0af1, "Unnamed Cheat Code", and there is no Santa record and no map record
// to set at all. Both controls were REMOVED (see tab_cheats) instead of being
// re-badged, which left the state with no members, no badge renderer reachable
// for it, and nothing in the port naming it. A state no control can be in is
// not a state, so it is deleted rather than kept as an empty slot a future
// sweep has to re-investigate.

#include "lb_overlay.h"
#include "lb_field.h"
#include "lb_xdelta.h"   /* docs/474: Maps > Patches */
#include "lb_pack.h"     /* docs/490: Balance > Content packs */
#include "io.h"          /* legobattles-decomp: save manager tab */
extern "C" {
#include "runtime_arm.h"   /* SG-0035: bus_read/write for Action Replay */
}

// The adaptive surface's own geometry, for the corrected minimap box in
// draw_top_screen. Declared here rather than by including gpu3d.h because
// these five are all this file wants, and the band accessors are the same
// ones lb_hud.cpp declares this way.
//
// THE TWO GROUPS HAVE DIFFERENT LINKAGE and it is not cosmetic: gpu3d.h
// carries no extern "C" wrapper, so the nds_gpu3d_* pair are C++ symbols,
// while the lb_* three are defined extern "C" in lb_widemap.cpp. Declaring
// either group the other way links against a name that does not exist.
uint16_t nds_gpu3d_output_width();
uint16_t nds_gpu3d_output_height();
extern "C" {
int lb_band_left(int output_width);        /* src/lb_widemap.cpp */
int lb_band_top(int output_height);        /* src/lb_widemap.cpp */
int lb_teams_army_scroll_info(int* top, int* rows);   /* src/lb_teams.cpp, docs/450 */
void lb_teams_army_scroll(int rows);
int lb_widemap_cam_px(int* x, int* y);     /* src/lb_widemap.cpp */
}
namespace { void draw_army_scroll(); }   // docs/450, below
namespace { void draw_store_prices(); }  // SG-0099 (docs/482), below
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <vector>

#include "imgui.h"
#include "imgui_impl_sdl2.h"
#include "imgui_impl_sdlrenderer2.h"

#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <cfloat>   // FLT_MIN, used for a stretch-to-fit button
#include <cmath>    // std::floor/std::ceil: the Top Screen panel's 4:3 snap
#include <chrono>   /* legobattles-decomp: lb_field_bench_tick */
#include <ctime>    /* docs/388: the save cache's timestamps */
#include <atomic>   /* docs/396: the Reset request */
#include <cctype>   /* docs/443 */
#include <filesystem>   /* SG-0034: mods/palettes */
extern "C" const char* lb_mods_dir(void);   /* lb_mods.cpp */
#include <random>   /* docs/443: the player id */
#include <set>      /* docs/443: the scores page's banned units */
#include <mutex>    /* docs/413: the notice, set from the emulation thread */
#include <thread>   /* docs/430: the update check's own thread */
#include <zlib.h>   /* BR-0116: the save record's CRC32 */
void lb_mapbrowser_draw(SDL_Renderer* renderer);   /* docs/431: lb_mapfetch.cpp */
void lb_leveledit_draw(SDL_Renderer* renderer);    /* the level editor: lb_leveledit.cpp */
void lb_unitlab_draw(SDL_Renderer* renderer);      /* Balance > Custom units: lb_unitlab.cpp */
void lb_unitlab_draw_community(SDL_Renderer* renderer);   /* Balance > Community units */
void lb_community_draw(SDL_Renderer* renderer);    /* community levels: lb_leveledit.cpp */

// lb_https.cpp (WinHTTP); defined outside any namespace.
bool lb_https_request(const std::string& host, int port, const std::string& method,
                      const std::string& path, const std::string& body,
                      std::string* reply, std::string* error);
extern "C" int lb_demo_playing(void);   /* lb_demo.cpp */
extern "C" void lb_quick_request(int action);   /* lb_patches.cpp */
extern "C" int lb_top_buttons(int* out, int max);   /* lb_patches.cpp, SG-0006 */
extern "C" int lb_v2_group_count(void);                     /* lb_patches.cpp, docs/506 */
extern "C" int lb_v2_group_hp(int k, int* hp, int* maxhp);  /* lb_patches.cpp, docs/506 */
extern "C" int lb_top_minimap(void);                /* lb_patches.cpp */
extern "C" int lb_top_occupants(void);              /* lb_patches.cpp */
extern "C" unsigned lb_top_battle_seq(void);        /* lb_patches.cpp, docs/506 */
extern "C" int lb_top_pane(void);                   /* lb_patches.cpp, docs/506 */
extern "C" int lb_top_suspended(void);              /* lb_patches.cpp, docs/506 */
extern "C" int lb_setting_v2_hud_bar(void);         /* below, docs/506 */
extern "C" int lb_setting_v2_hud_minimap(void);
extern "C" int lb_setting_v2_hud_card(void);
extern "C" int lb_v2_hud_image(int which, const uint32_t** px, int* w, int* h);   /* lb_visuals.cpp */
extern "C" int lb_v2_hud_read_bar(const uint32_t* top, char out[3][16]);          /* lb_visuals.cpp */
extern "C" unsigned lb_level_ordinal(void);                                       /* lb_patches.cpp */
extern "C" int lb_v2_red_list(uint32_t* out, int max, int* off);                  /* lb_patches.cpp */
extern "C" int lb_v2_bp_cost(uint32_t bp);
extern "C" int lb_v2_queue(int rects[3][4]);
extern "C" int lb_v2_red_open(void);
extern "C" uint32_t lb_v2_selected_entity(void);   /* lb_patches.cpp */
extern "C" int lb_v2_train_progress(void);
extern "C" int lb_overlay_field_rect(int* x, int* y, int* w, int* h, int* guest_width, int* guest_height);
namespace { void v2_cmd_tick(); }   /* below, docs/506: a command key's blue button */
namespace { void v2_jaime_keys(); }   /* below, docs/506: his layout for his controls */
extern "C" int lb_rules_host_pace(void);           /* lb_teams.cpp, docs/459 */
// docs/493: the LEGO Battles menu style (lb_skin.cpp).
int g_skin_live = 0;   // 1 while the style is applied (set by the style rebuild)
extern "C" int lb_skin_prepare(SDL_Renderer* r);
extern "C" ImFont* lb_skin_font(void);
extern "C" void lb_skin_style(ImGuiStyle* st);
extern "C" void lb_skin_hooks(int on);
// SG-0118: the Unit Lab's sharing name (lb_unitlab.cpp), kept in settings.json.
extern "C" const char* lb_unitlab_author(void);
extern "C" void lb_unitlab_set_author(const char* s);

namespace {

// UNSEEN exists because READ was being used for two different things.
//
// READ means "the ROM location is known but nothing is hooked up". That is a
// gap in the PORT. attack_boost_ranged is not that: its whole chain is present
// and traced -- widget, accessor, and a consumer at lb_patches.cpp that adds
// the delta -- and the only thing missing is having WATCHED it fire. Twelve
// minutes of passive free play produced zero ranged attacks at all (a counter
// in projectile_damage_override proves that, rather than the boost silently
// failing), so the harness cannot exercise it; it needs a battle driven to real
// combat with a boosted ranged unit shooting.
//
// Badging that READ told the player "this control does not affect the game
// yet", which is a stronger claim than the evidence supports and the opposite
// of what the code shows.
// READ and BLOCKED currently have no members either, but unlike UNREAD they
// are still REACHABLE states: a control whose ROM location is cited but not
// hooked up, or one understood and not applicable, can legitimately appear
// again. UNREAD could not -- see the note at the top of the file.
enum Status { WIRED, READ, UNSEEN, BLOCKED };

// The cartridge's own allowance bytes (docs/58, docs/68), shown beside each
// box so a player can see what they are changing from.
constexpr int kShippedCap[10] = {1, 20, 4, 7, 14, 29, 20, 8, 0, 5};

bool g_ready = false;
// Closed on launch. The settings panel is a menu, not part of the game, and it
// covers the field it is meant to configure; F1 or Esc opens it. The Top Screen
// panel is separate (g_top_visible) and stays up, because in Enhanced that
// panel IS the top screen rather than an overlay over it.
bool g_visible = false;
bool g_logged_draw = false;

// ImGui does not rescale itself when the window does. Without this the panel is
// unreadable at 3x and enormous at 1x, because the font and every padding are
// in pixels. Applied on change rather than every frame: rebuilding the style is
// not free and the value only moves when a slider does.
float g_ui_scale = 1.0f;
bool  g_ui_scale_dirty = true;

// ---------------------------------------------------------------------------
// Settings state. Enhanced rendering is the default and the multiplayer name
// defaults to "Player".
// ---------------------------------------------------------------------------
struct Settings {
    // Rendering
    bool enhanced = true;          // "Default enhanced"
    // Move the in-field HUD out to the widened screen's own edges. A corner
    // button belongs in the corner; widening the picture moves the corner.
    // docs/212 classified which 3D quads are HUD by panning the camera.
    // Optional HUD magnification. The in-field buttons are sized for a
    // 256-px screen and look tiny on a wide one.
    float hud_scale = 1.0f;
    // SG-0011: DS Vanilla's two screens, each as a share of the stacked
    // layout (1.0 each is the DS's own, equal sizes).
    float top_scale = 1.0f, bottom_scale = 1.0f;
    // Guest pixels per window pixel. The surface is sized window/scale, so
    // a bigger window spends the extra on FIELD OF VIEW at a constant
    // magnification instead of enlarging the same picture.
    //
    // 2.0, NOT the 4.0 this shipped with, and the change is a bug fix rather
    // than a taste. The sizing is capped from below so the DS's own 256x192
    // always fits, which means the setting is only HONOURED in windows of at
    // least 256*scale x 192*scale. At 4.0 that is 1024x768, so every window
    // up to and including a 1024x768 one showed exactly the DS's field --
    // measured 1.06x, 1.05x, 1.04x across 640x480, 800x600 and 1024x768,
    // with magnification climbing 2.25x -> 3.74x. A window growing 60% and
    // buying nothing but bigger pixels is precisely the fault of the game
    // being simply blown up to the new window size. At 2.0 the cap binds
    // only below 512x384, which no real window is, so the field grows with
    // the window everywhere it can.
    float pixel_scale = 2.0f;
    // THE GAME'S OWN PACING (docs/351). The cartridge re-waits for a VBlank
    // only when a pass took under 20 ms, and under this port's ARM9 timing a
    // pass takes ~14 ms, so the game steps 1, 2, 1, 2 refreshes apart, which
    // reads as moving, then being pulled back. On: a two-frame threshold,
    // passes 2 VBlanks apart (30.4 steps/s measured, 80% even). It is the
    // default despite the cost: the game runs ~19% fewer simulation steps a
    // second than the port did, which is probably the DS's own pace. Off: the
    // cartridge's 20 ms, exactly as emulated.
    bool steady_cadence = true;
    // docs/387: the terrain's palette (0 Per-Mod, 1 Vanilla, 2 FactionWars,
    // 3 Random) and a forced tileset (0 Off, 1 Castle, 2 Pirates, 3 Mars,
    // 4 Random).
    int level_palette = 0;
    // SG-0034: a palette file (mods/palettes/<name>.nclr) for King, Pirate and
    // Mars levels; "" for none (Level Palettes decides).
    char custom_pal[3][64] = {"", "", ""};
    int mod_palette = 0;   // docs/410: 0 the same, else Level Palettes' mode + 1
    bool smooth_models = false;   // docs/411: 3D models without edge marking, AA on
    // docs/506: VISUALS 2.0 -- Jaime A. Vives' presentation improvements, every
    // part its own switch, all off by default (Visuals 1.0). "Visuals 2.0" in
    // the menu turns every part on; the choice shown is derived from the parts.
    bool v2_movie_theatre = false;   // films large in the main window
    bool v2_movie_upscale = false;   // films cleaned and doubled (Anime4K)
    bool v2_fireworks = false;       // phase 2: fireworks over a won battle
    bool v2_spell_shake = false;     // phase 2: a shake for Fireball, Artillery, Space Laser
    // phase 3: Jaime's HUD, each part on its own. Positions: the minimap
    // panel's from the window's left and bottom edges, the card's from its
    // right and top edges, -1 for his defaults.
    bool v2_hud_bar = false;         // the studded resource bar along the top
    bool v2_hud_minimap = false;     // the minimap in a studded frame, bottom-left
    bool v2_hud_card = false;        // the selection card, top-right
    int v2_mm_x = -1, v2_mm_y = -1;
    int v2_card_x = -1, v2_card_y = -1;
    int res3d = 0;                // docs/434: 3D resolution, 0 Native, 1 2x, 2 3x, 3 4x
    // docs/415: online chat. Toasts for received messages, the swear filter
    // (chat and players' names), and the key that opens the chat box.
    bool chat_toasts = true;
    bool swear_filter = true;
    int chat_key = SDL_SCANCODE_T;
    int swap_key = 0;             // SG-0012: swap the two screens; 0 = unbound
    // SG-0049: the battle shortcuts' keys (scancodes; 0 = unbound): items 1-9,
    // Deselect, the blue menu, the second (red/yellow/white) menu.
    int quick_bind[12] = {SDL_SCANCODE_1, SDL_SCANCODE_2, SDL_SCANCODE_3, SDL_SCANCODE_4,
                          SDL_SCANCODE_5, SDL_SCANCODE_6, SDL_SCANCODE_7, SDL_SCANCODE_8,
                          SDL_SCANCODE_9, SDL_SCANCODE_SPACE, SDL_SCANCODE_B, 0};
    // SG-0074: each shortcut's mouse button too (SDL button numbers 2..5:
    // middle, right, Mouse 4, Mouse 5; 0 = none). Right-click deselects,
    // Mouse 5 opens the blue menu and Mouse 4 the second one, as before.
    int quick_mouse[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, SDL_BUTTON_RIGHT, SDL_BUTTON_X2, SDL_BUTTON_X1};
    int force_tileset = 0;
    // docs/383: Space and right-click deselect,
    // Mouse 5 opens the blue brick menu and Mouse 4 the red/yellow/white one.
    // Each runs the cartridge's own callback for that button (lb_patches.cpp,
    // view_update_override), not a tap. On by default; false leaves those
    // inputs alone.
    bool quick_keys = true;
    bool tas_keys = false;   // SG-0027: F5 pause, F6 one frame (offline)
    // BR-0041: holding Tab in a single-player battle runs ff_speed emulated
    // frames per presented frame. Offline, and not while a demo records or
    // plays. Only acts while Tab is held.
    bool ff_battle = true;
    int  ff_speed = 4;
    // SG-0072: the Top Screen panel in a window of its own, so the main window
    // is clear. Enhanced only (DS Vanilla already shows both screens). Off by
    // default. Closing that window turns this off again.
    bool top_own_window = false;
    // SG-0147: that window at a fixed size (off: any size, freely resized).
    bool top_win_fixed = false;
    int  top_win_w = 512;
    int  top_win_h = 384;
    // docs/398: while the blue brick's list is the open one, 1-9 pick from it
    // instead of the second brick's list. On by default.
    bool quick_keys_blue = true;
    // docs/451: a blue, red or yellow list stays open when a unit of the
    // selection dies, while the rest of the selection still has items for it.
    // Presentation only (the HUD's own state). On by default.
    bool tabs_stay_open = true;
    // SG-0154 (docs/509): Attack Move. An Attack order tapped on no unit or
    // building goes to the nearest enemy you can see within 4 cells of the
    // tap. Decided on this machine when the order is made, so the order sent
    // is the retargeted one; recorded in replays (kind 33). Off by default.
    bool attack_move = false;
    // SG-0006: click a unit in a building's queue, on the Top Screen panel, to
    // cancel it. The game's own cancel command; safe online. On by default:
    // it only reaches a button the game already has.
    bool cancel_queue_click = true;
    // docs/506: Jaime A. Vives' controls, as shortcuts with nothing bound by
    // default (the V2Act list below): a key (scancode, with Ctrl 1<<16, Shift
    // 1<<17, Alt 1<<18) and a mouse button (2..5) each, 0 for none.
    int v2_key[16] = {0};
    int v2_mouse[16] = {0};
    // docs/384, the Team Builder and Ban Units tabs. A team is the army
    // screen's nine slots as blueprint indices (lb_overlay.h, LbTeam); both
    // start as Free Play's default, King's. Presets are "Name=p0,...,p8;..."
    // and bans a comma list of blueprint indices.
    int team_working[LB_TEAM_SLOTS] = {0, 2, 3, 4, 5, 6, 7, 8, 9};
    int enemy_team[LB_TEAM_SLOTS] = {0, 2, 3, 4, 5, 6, 7, 8, 9};
    char team_presets[2048] = "";
    // SG-0035: Action Replay codes ("|" stands for a newline in the file) and
    // the named sets saved from them.
    char ar_codes[8192] = "";
    char ar_sets[16384] = "";
    char banned_units[512] = "";
    // docs/429: map bans ("s5,h<hash>" tokens), the units banned on some maps
    // only ("bp:tok+tok;..."), the ban preset in force and its banned maps,
    // the Random map entries and Random team (tourney). All off/empty = vanilla.
    char banned_maps[512] = "";
    char unit_map_bans[768] = "";
    char ban_preset[96] = "";
    char ban_preset_maps[512] = "";
    bool random_maps = false;
    bool tourney_team = false;
    bool tourney_rules = false;   // SG-0155: every gameplay option at its default
    // docs/388: the last five armies read from the save, newest first, as
    // "YYYY-MM-DD HH:MM=p0,...,p8;...". Kept by save_cache_tick, never by a
    // control: a way back after Set Team (or the game) replaces the army.
    char team_save_cache[640] = "";
    // How the guest surface meets a window of a different shape.
    // false = FILL: scale until the window is covered and crop the excess.
    // true  = FIT : show every rendered column and bar what is left over.
    //
    // STALE AS WRITTEN, and corrected here rather than left to mislead. It
    // said "the port renders 448 columns whatever the window is, so on a 16:9
    // window FILL discards about a hundred of them". That has not been true
    // since docs/215: the surface is sized to the window's own aspect, so
    // fitting and filling produce the same rectangle and there is nothing left
    // to choose between. lb_setting_fit_all() and LB_FIT are removed outright:
    // the accessor had no caller, so the knob it advertised did nothing.
    // `zoom` and `wide_fill` USED TO LIVE HERE and are gone, for the same
    // reason lb_setting_fit_all() was removed: a setting no control can reach
    // is not a setting.
    //
    // Both shaped draw_wide_field, which is a DIAGNOSTIC -- it returns at once
    // unless g_wide_field, and that is only set by LB_WIDE_FIELD. Neither had a
    // widget anywhere in the panel and neither had an accessor, so the only way
    // to give either a non-default value was hand-editing settings.json. They
    // were persisted and loaded, which made them look like options in the file
    // while being unreachable from the UI.
    //
    // The diagnostic keeps both knobs as env overrides beside the switch that
    // turns it on: LB_WIDE_SPAN (DS screens wide, default 3) and LB_WIDE_FIT=1
    // (fit and letterbox instead of cover and crop). See draw_wide_field.

    // Rebalance / mods
    // 0 vanilla, 1 Rebalance, 2 FactionWars, 3 Funlite. The three are
    // third-party romhacks; the port reads the player's own copy rather than
    // shipping their content.
    int  balance_patch = 0;

    // Enhancement toggles (HOST-DECIDED, lobby-carried)
    // One setting, not two checkboxes. "Patch the glitch" and "hotwire
    // anything" are mutually exclusive by definition -- one narrows the target
    // filter and the other removes it -- so a dropdown states that instead of
    // letting both be ticked and needing a warning about which wins.
    int  hotwire_mode = 0;         // 0 vanilla, 1 specials only, 2 anything
    bool hotwire_neutrals = false; // SG-0045: also neutral units, in single-player missions
    int  hotwire_transport = 0;    // 0 vanilla, 1 kill occupants, 2 convert them
    // docs/406: the Earth/Alien attack spell's EMP disables transports too
    // (lb_patches.cpp, kEmpTransports). Online, the host's.
    bool emp_transports = false;
    bool many_mines = true;   // SG-0077: up to 32 mine spots a map
    // docs/453 (SG-0044): a hero stunned by ESP/EMP can still cast spells
    // (lb_patches.cpp, entity_state_override). Online, the host's.
    bool stun_cast = false;
    // docs/488 (SG-0111): foot, ranged and mounted units may repair and help
    // build (lb_patches.cpp repair_cloak). Online, the host's ('R' page).
    bool any_unit_repairs = false;
    // docs/488 (SG-0107): a team may have one of each hero at a time, however
    // high the hero limit (produce_step_override). Online, the host's.
    bool unique_heroes = false;
    // docs/497 (SG-0123): a group move order spreads its units over slots
    // round the tapped cell (smart_move_factory). Online, the host's ('R').
    bool smart_move = false;
    // SG-0127: a Thunder Hammer thrown at a unit explodes on it (stock: it
    // fizzles; apply_thunder_fix). Online, the host's ('R').
    bool thunder_fix = false;
    // SG-0169: a unit can board only its own army's transport (the
    // cartridge's boarding never asks whose it is; own_transport_override).
    // Online, the host's ('R').
    bool own_transports = false;
    // SG-0131: the A* planner's per-tick budget raised (apply_fast_path).
    // Online, the host's ('R').
    bool fast_path = false;
    // docs/469: Prevent Phantom Ties. On (default): online, every machine
    // plays the host's cheats (BR-0011). Off: each its own, as on a DS --
    // where two machines' Super Magic / Far Reaching differ, ESP and EMP
    // stun for different lengths and the match splits (a phantom tie).
    bool phantom_guard = true;
    // docs/406: the AI rebuilds its hero after every death, not once
    // (lb_patches.cpp, kAiHeroRebuild). Offline only.
    bool ai_hero_rebuild = false;
    bool ai_more_mines = false;     // SG-0032 (docs/444): the AI builds more mines and bridges
    bool ai_cross_fire = false;     // SG-0051 (docs/457): the computers attack each other
    bool ai_bridges = false;        // SG-0071 (docs/464): the AI builds bridges even where it needs none
    bool ai_shipyards = false;      // SG-0078 (docs/471): AI build sites beside water on maps with none
    bool ai_finish_upgrades = false; // BR-0070 (docs/472): the AI does not re-order a tower that is upgrading
    bool ai_keep_bridges = false;   // SG-0089 (docs/472): the AI never retires its bridges
    bool ai_stuck_bridges = false;  // SG-0090 (docs/472): the AI's need-driven bridges on every map
    bool ai_fewer_farms = false;    // SG-0146: the AI builds one farm at a time, only when full
    bool ai_gold_trees = false;     // SG-0136 (docs/512): the AI fells the trees in its way to a Gold Brick
    bool ai_transports_on_request = false;  // SG-0091 (docs/478): no transport nobody asked for
    // docs/408: a hotwired transport stops taking its old owner's orders
    // (lb_patches.cpp, release_stolen_transport).
    bool transport_release = false;
    // docs/410: the Wolf, Robot and Shark in armies (lb_teams.cpp, cand_on;
    // their prices, lb_patches.cpp kCreaturePrices). Online, the host's.
    bool creatures = false;
    // docs/437: owned creatures are tinted in their owner's team colour
    // (lb_patches.cpp, creature_tint). Needs `creatures`; this machine's own.
    bool creature_tint = true;
    // docs/454 (SG-0041): the top screen's unit portraits in their owner's
    // team colour (lb_patches.cpp, lb_top_postprocess); this machine's own.
    bool portrait_tint = true;
    // The Wolf's and the Shark's battle portraits are their heads, not the
    // battle sheet's sack and lantern (lb_patches.cpp, portrait_tint_refresh).
    bool creature_portraits = true;
// docs/486: the top screen's big unit card (and the victory/defeat picture)
// in the owner's team colour (lb_patches.cpp, card_tint_refresh). Off by default.
bool card_tint = false;
    // docs/412: teal as a seventh team colour (colour 6). The host's rule
    // online (LB_RULE_TEAL); see lb_teal_live().
    bool teal_colour = false;
    // How teal looks: 0 the cartridge's own unused shades (white, pale teal,
    // teal), the default; 1 the port's saturated ramp. This machine's own.
    int teal_style = 0;
    // docs/489: a custom team colour, shown in place of this player's stock
    // colour (display only), and the host rule that allows custom colours
    // online. Both off by default.
    bool custom_colour = false;
    int custom_colour_rgb = 0x8C5528;   // 0xRRGGBB
    bool custom_colour_host = false;
    // docs/436: the army slot each creature falls under (Wolf, Robot, Shark):
    // 0 the default, else 1 + the Team Builder slot (0 Hero, 2 Close Combat,
    // 3 Ranged, 4 Mounted, 5/6/7 Special One/Two/Three). Online, the host's.
    int  creature_slot[4] = {0, 0, 0, 0};
    // SG-0098 (docs/480): each creature's "Unlocked with" (Wolf, Robot, Shark,
    // Monkey, creature_slot's order): a stock unit whose unlock it follows on
    // the army screen, as a custom unit's unlocked_with does (SG-0096); 0
    // always available (the default, as before). This machine's own: it only
    // limits what this save may pick, never the simulation.
    int  creature_unlock[4] = {0, 0, 0, 0};
    // SG-0102 (docs/480): studs credited to the profile for a won Free Play
    // battle (0 off, the default). Offline, not spectated, no cheat on.
    int  free_play_win_studs = 0;
    // SG-0081 (docs/483): the start the player's army takes in Free Play,
    // 0 Automatic (the game's own deal, the default) or start 1..4.
    int  start_position = 0;
    // SG-0104 (docs/480): stock units the Randomizer opponent never fields,
    // "bp,bp,..." like banned_units. Free Play only; empty = vanilla.
    char random_army_bans[512] = "";
    // SG-0120 (docs/494): custom units the Randomizer never fields, by their
    // mods/units folder name ("folder,folder,..."), which stays the unit's
    // when the set is rebuilt in another order (its blueprint 551+n+k does
    // not). Kept apart from the list above so an older build, which reads
    // every entry there as a number, never sees a name.
    char random_army_bans_custom[2048] = "";
    // SG-0099 (docs/482): LEGO Store prices of your own, "unit:price,..." by
    // stock unit index (its minifig card's price, +0x68). Empty: the
    // cartridge's prices. Front end only: it changes what the store asks
    // from this save's studs, never a battle.
    char store_prices[1024] = "";
    int  attack_boost_ranged = 0;  // 0 vanilla, 1 ranged units benefit too
    bool fix_hotwired_healing = false;
    // docs/385: the monkey cage (cosmetic, this machine only), on by default.
    bool fix_monkey_cage = true;
    // SG-0141 (docs/510): each extra hero of an army gets a sprite sheet of
    // its own (cosmetic, this machine only), off by default.
    bool hero_sheets = false;
    // docs/385: with several heroes selected, the HUD's spells are those of
    // the hero from this player's own army, not the first one selected
    // (lb_patches.cpp, hero_hud_override). On by default.
    bool own_hero_spells = true;
    // docs/396: WHICH builder the others match -- 0 off, 1..6 King, Wizard,
    // Pirate, Imperial, Earth, Alien. It was a checkbox for the Imperial one.
    int same_builders = 0;
    // Per build-limit class, defaulted to the SHIPPED bytes rather than to 0.
    //
    // 0 still means "keep the cartridge's byte", and apply_caps() still
    // restores the shipped value when a box is cleared -- the behaviour is
    // identical either way, because the default now IS the shipped value. What
    // changes is what the panel shows on a fresh install: ten zeroes said
    // nothing about what the game actually allows, so the defaults are the
    // real shipped numbers. kShippedCap is the same table the "(shipped %d)"
    // label beside each box reads, so the two cannot drift apart.
    //
    // Classes 5 and 9 keep their entries here even though the panel no longer
    // shows them: the array is indexed by class and lb_setting_cap() is called
    // with a class number. See the note beside kCapName.
    //
    // ELEMENT-BY-ELEMENT FROM kShippedCap, not a second copy of the same ten
    // numbers. A duplicated literal is a literal that drifts, and the panel
    // prints kShippedCap right beside each box -- so a drift would show as a
    // box whose value and whose "(shipped N)" label disagree on a fresh
    // install, which reads as a bug in the game rather than in this line.
    int  cap[10] = {kShippedCap[0], kShippedCap[1], kShippedCap[2],
                    kShippedCap[3], kShippedCap[4], kShippedCap[5],
                    kShippedCap[6], kShippedCap[7], kShippedCap[8],
                    kShippedCap[9]};

    // Cheats.
    //
    // The cartridge's own 18 cheats (docs/171). Each has a dedicated byte in
    // the global flags block, so these are the game's switches rather than
    // anything this port invents. LOBBY-CARRIED: every one of them changes the
    // simulation, so in a multiplayer game the host decides and a joining
    // client must conform or the lockstep desyncs.
    bool cheat[18] = {false};
    // docs/406: the cheats' owner tests pass for every owner, so the AI
    // gets them too (lb_patches.cpp, kAiCheats). Offline only.
    bool ai_cheats = false;
    // docs/433: with ai_cheats, the cheats go to the AI only (not the player).
    bool ai_cheats_only = false;
    // SG-0017: the computer's heroes cast targeted ("tap") spells too
    // (lb_patches.cpp, apply_ai_tap_spells). Offline only.
    bool ai_tap_spells = false;
    // SG-0002: the computer plays the player's side in Free Play, so two
    // computer players fight (lb_patches.cpp, apply_ai_spectate). Offline only.
    bool ai_spectate = false;
    // docs/414: more than one computer opponent in Free Play (1 = the game's
    // own), the army of the second and third (0..5 a faction, 6 Custom,
    // 7 Randomizer) and whether the computers team up against the player
    // (lb_patches.cpp, the Start handler's carrier). Offline only.
    int  ai_opponents = 1;
    int  ai_opp_army[2] = {2, 3};
    int  ai_opp_colour[2] = {0, 0};   // 0 automatic, else 1 + the colour list's index
    bool ai_opp_teams = false;
    // SG-0033: the team Computer Player 3 fields when its army is Custom: a
    // Team Builder preset by name, or "" for the Enemy Team (as before).
    char ai_opp_team[48] = "";
    // SG-0115 (docs/495): one computer player in an online match, a host
    // rule: on, its army (0..5 a faction), colour (0 automatic, else 1 + the
    // colour index, 0 red .. 6 teal) and side (LB_CPUO_SIDE_*). Off by default.
    bool cpu_online = false;
    int  cpu_online_army = 1;
    int  cpu_online_colour = 0;
    int  cpu_online_side = 0;
    // SG-0036: the Gold Rush target in bricks (0 = the game's 10,000), and
    // the panel of every army's bricks in a Gold Rush match.
    int  gold_rush_target = 0;
    bool gold_rush_view = true;

    bool unlock_units = false;
    bool unlock_extras = false;   // the cheat codes (red bricks)
    // docs/407: the rest of what a profile earns (lb_patches.cpp,
    // apply_unlocks): the Free Play maps, the concept art, every campaign.
    bool unlock_maps = false;
    bool unlock_art = false;
    bool unlock_campaigns = false;

    // Music
    int  music_mode = 0;           // 0 vanilla, 1 random, 2 faction, 3 map,
                                   // 4..9 always one side (docs/387)
    // docs/427: the notification sound, local only (never the emulated DS).
    int  notify_sound = 1;         // 0 off, 1 Group set (default) .. 8 Magic
    int  notify_volume = 60;       // percent
    int  cunit_volume = 100;       // BR-0047: custom unit sounds, percent of the normalised level
    bool remember_volumes = true;  // SG-0112: the game's music/effects volumes, kept between launches
    char unit_author[25] = "";   // SG-0118: the name shared custom units carry
    int  menu_style = 1;           // docs/493: 0 the port's, 1 LEGO Battles (cut from the cartridge); the default since 0.4.20
    int  music_volume = -1;        // SG-0112: last applied, 0..127 (-1 none yet)
    int  sfx_volume = -1;
    bool own_research_sound = true;   // BR-0067: research chimes only for this player's own army
    bool hide_fogged_specials = true; // BR-0063: enemy specials hidden while their cell is fogged
    // SG-0130: a fixed window size (off: the window resizes freely).
    bool fixed_window = false;
    int  fixed_window_w = 1280;
    int  fixed_window_h = 720;
    bool big_sprite_pool = true;      // docs/479: sheets past the DS's 33 slots get slots of their own
    bool native_logic = true;         // docs/479: hot cartridge routines as host code (game speed)
    bool faster_cpu = true;           // docs/484: an emulated ARM9 faster than the DS's (game speed)

    // Cosmetic, CLIENT-LOCAL (docs/356): what this machine's text calls the
    // Space Criminal Leader -- 0 the cartridge's own words, 1 Kranxx,
    // 2 Plisken. Never lobby-carried: only screens read the table it edits.
    int  criminal_leader_name = 0;
    // docs/392, the same kind: what this machine's text calls the Pirates'
    // Plantation -- 0 the cartridge's word, 1 Hide-Away, 2 Storehouse.
    int  plantation_name = 0;
    // docs/425, the same kind: 0 the cartridge's word, 1 the new name.
    int  rename_claw_tank = 0;    // Crystal Reaper
    int  rename_gemma = 0;        // Doctor Kelvin
    int  rename_broadside = 0;    // Governor Tyranny
    int  rename_assault_ship = 0; // Dragon Cruiser
    int  rename_attack_ship = 0; // Crystal Extractor
    int  rename_earth_transport = 0; // Recon Dropship
    int  rename_alien_transport = 0; // Hyper Carrier
    int  rename_starfighter = 0; // Switch Fighter
    int  rename_starship1 = 0;  // Rocket
    // SG-0021: the Pirate prototypes' names.
    int  rename_pirate_buildings = 0; // Shanty Shack -> Tavern, Plantation -> Shanty Shack
    int  rename_bounty = 0;           // Brickbeard's Bounty -> Flying Dutchman
    // SG-0128: this machine's own names for any unit or building, by the
    // name's LOC string id: "id=text|id=text" (text never holds '|').
    char custom_names[4096] = "";
    // docs/392: the choice Free Play's opponent screen opens on -- 0..5 the
    // six factions in the game's order (King, Wizard, Pirate, Imperial,
    // Earth, Alien), 6 Custom, 7 Random. 1, Wizard, is the cartridge's own.
    int  default_opponent = 1;
    // docs/384/393: Free Play's opponent selector also offers Custom (the
    // Team Builder's enemy team) and Randomizer. Off: the game's six.
    bool extra_opponents = true;
    // The audit of always-on changes (2026-11-01): each now a setting, on.
    bool wheel_zoom = true;          // the mouse wheel sets Magnification
    bool lobby_map_fix = true;       // docs/455: the lobby's map label follows the map
    bool lobby_server_label = true;  // SG-0029: "Game Lobby (server)" while hosting/joined
    bool mod_maps = true;            // docs/391/413: mod and editor maps join the lists

    // Multiplayer
    // docs/394: the public master server, a Cloudflare Worker
    // (services/master-server-cloudflare), on plain HTTP port 80. The local
    // Python one (services/master-server) still works: 127.0.0.1, 28555.
    char master_host[128] = "lbserver.viosarcade.xyz";
    // docs/419: list on and browse both known servers; and HTTPS first.
    // docs/424: Both is the default.
    bool master_both = true;
    // docs/424: set once a person picks a server in the menu; until then a
    // file on the default server is moved to Both (it was the old default).
    bool master_choice = false;
    bool master_https = true;
    bool match_picture = true;     // docs/428
    bool match_picture_tint = true;   // SG-0055: the picture's icons in each player's team colour
    bool scores_opt_out = false;   // SG-0018: keep out of the score tables
    char player_id[40] = "";       // docs/443: random, 32 hex; made on first use, never shown
    // Record every session to lb-session-*.lbdemo. Off by default;
    // lb_demo reads it from the file at the first vblank, before the
    // settings load (lb_settings_file_bool).
    bool record_sessions = false;
    bool discord_status = true;    // docs/430: Discord Rich Presence
    bool discord_hero = true;      // docs/430: ... with the hero as the small image
    bool discord_invites = true;   // docs/466 (SG-0056): Discord invites to my lobby
    bool update_check = true;      // docs/430: look for a newer release at startup
    bool auto_update = false;      // docs/435: and install it by itself
    // docs/420: a lobby's mod map this machine lacks is fetched from the archive.
    bool fetch_maps = true;
    bool auto_rejoin = true;    // the lobby joined again after the reset that loads a host's content
    bool fast_link = true;      // docs/423: the host-level WH
    int  master_port = 80;
    char player_name[32] = "Player";
    // The multiplayer player name is derived from the save file's name. On,
    // the name advertised is the loaded
    // profile's own -- the cartridge names its local player from that profile
    // (FUN_0204F674 -> 0x02154E2D, copied into the lobby record by
    // FUN_020F5EC8), so it is the name the other players already see in the
    // game's lobby. player_name above is only used when this is off, or
    // before any profile is loaded.
    bool name_from_save = true;
    bool skip_intro = false;      // SG-0016: fast-forward the boot logos to the title
    // The game's own Host screen advertises the lobby,
    // and its own Join screen reaches the master server's lobbies, with no
    // button in this panel. lb_net_auto_tick does both.
    bool auto_advertise = true;
    bool auto_browse = true;
    int news_seen = 0;   // SG-0151: the newest announcement already announced
    // docs/405: ask the router to forward the port (UPnP) when hosting.
    bool upnp = true;
    // docs/501: Direct IP play (no master server, no account), and the last
    // address typed for it.
    bool direct_play = false;
    char direct_peer[128] = "";
    // DELIBERATELY NOT PERSISTED, and this is the only field of this struct
    // that is not. Saying so here so a future sweep does not read the gap as
    // an oversight and "fix" it.
    //
    // It is not a name the player chooses, the way master_host and
    // player_name are. It is a SESSION TOKEN THE SERVER ISSUES: the master
    // server mints four random Crockford-Base32 characters per advertised
    // lobby (services/master-server/master_server.py:59-60 CROCKFORD /
    // CODE_LENGTH, :122-132 new_code), and drops the lobby when nobody has
    // heartbeated it for ninety seconds (:55 TTL_SECONDS, :166-177 expire).
    // The only thing this field is read by is "Join by code", which does a
    // GET /lobby/<code> for a host address (lb_net.cpp:405).
    //
    // So a code restored at the next launch is dead by construction: the
    // lobby it named stopped existing ninety seconds after its host quit.
    // Worse than useless, in fact -- new_code only avoids codes some CURRENT
    // lobby holds, so once expiry frees those four characters the server can
    // and will hand them to a DIFFERENT host. A remembered code would then
    // silently point a player at a stranger's game, which is a wrong answer
    // rather than a stale one.
    //
    // Ephemeral is the correct behaviour, not a missing feature.
    char room_code[8] = "";
};
Settings g_set;

// SG-0155: TOURNAMENT RULES. On, every option that changes the game (the ones
// a host sends its players: the rule flags, the second rule flags, the
// hotwire and transport options, the ranged boost, the cheats, the unit caps,
// the balance pack, Same Builders, and the player's own Balance values) plays
// at its default, offline and online, without touching the player's own
// choices, which come back when it is turned off. The performance options
// (Native Game Logic, Faster CPU), the look and the map and unit bans are
// not part of it. LB_TOURNEY_RULES=0|1 forces it (test aid).
extern "C" int lb_setting_tourney_rules(void) {
    static int forced = -2;
    if (forced == -2) {
        const char* v = std::getenv("LB_TOURNEY_RULES");
        forced = v ? (std::atoi(v) ? 1 : 0) : -1;
    }
    return forced >= 0 ? forced : (g_set.tourney_rules ? 1 : 0);
}
// The settings a gameplay option reads: the player's, or the defaults.
static const Settings& play_set() {
    static const Settings defaults{};
    return lb_setting_tourney_rules() ? defaults : g_set;
}

// The name this machine advertises: the loaded profile's when asked for and
// when there is one, otherwise the typed one.
const char* mp_player_name() {
    static char name[32];
    if (g_set.name_from_save && lb_net_profile_name(name, (int)sizeof name) > 0)
        return name;
    return g_set.player_name;
}

// Defined with the wide-field drawing further down; declared here because the
// Display tab needs to say whether Zoom currently has anything to act on.
extern bool g_wide_field;
// The shared dump frame counter, so the panel's whole-map dump and the
// compositor's own dumps number the same frame identically. See lb_widemap.cpp.
extern "C" unsigned lb_dump_frame_get(void);

// src/lb_filedlg.cpp. Its own TU because <windows.h> cannot be included here.
// saving==0 opens an existing file, !=0 chooses a destination. Returns 1 and
// overwrites buf on success; leaves buf alone on cancel.
extern "C" int lb_pick_save_file(char* buf, int cap, int saving);
extern "C" int lb_pick_json_file(char* buf, int cap, int saving);   // docs/404

// ---- persistence ----------------------------------------------------------
//
// Settings and the ImGui layout live BESIDE THE EXECUTABLE, not in the working
// directory: the launcher may be started from anywhere, and a settings file
// that appears wherever the shortcut happened to point is not persistence.
// SDL_GetBasePath() is the executable's directory.
//
// The format is flat JSON written by hand. Pulling in a JSON library for two
// dozen scalars would be a dependency for its own sake, and the reader below
// only has to understand what the writer emits.
namespace {

std::string settings_dir() {
    static std::string dir;
    if (dir.empty()) {
        char* base = SDL_GetBasePath();
        dir = base ? base : "";
        if (base) SDL_free(base);
    }
    return dir;
}

std::string settings_path(const char* leaf) { return settings_dir() + leaf; }

// Scan a flat JSON blob for "key" and return the text just past its colon.
const char* json_find(const std::string& s, const char* key) {
    std::string pat = std::string("\"") + key + "\"";
    size_t at = s.find(pat);
    if (at == std::string::npos) return nullptr;
    at = s.find(':', at + pat.size());
    if (at == std::string::npos) return nullptr;
    return s.c_str() + at + 1;
}

void json_get_bool(const std::string& s, const char* key, bool* out) {
    if (const char* p = json_find(s, key)) {
        while (*p == ' ') ++p;
        *out = (*p == 't' || *p == '1');
    }
}
void json_get_int(const std::string& s, const char* key, int* out) {
    if (const char* p = json_find(s, key)) *out = std::atoi(p);
}
void json_get_float(const std::string& s, const char* key, float* out) {
    if (const char* p = json_find(s, key)) *out = (float)std::atof(p);
}
void json_get_str(const std::string& s, const char* key, char* out, size_t cap) {
    const char* p = json_find(s, key);
    if (!p) return;
    while (*p && *p != '"') ++p;
    if (!*p) return;
    ++p;
    size_t n = 0;
    while (*p && *p != '"' && n + 1 < cap) {
        if (*p == '\\' && p[1]) ++p;      // the writer escapes " and backslash
        out[n++] = *p++;
    }
    out[n] = 0;
}
void json_get_bools(const std::string& s, const char* key, bool* out, int n) {
    const char* p = json_find(s, key);
    if (!p) return;
    while (*p && *p != '[') ++p;
    if (!*p) return;
    ++p;
    for (int i = 0; i < n && *p; ++i) {
        while (*p == ' ' || *p == ',') ++p;
        if (*p == ']' || !*p) break;
        out[i] = (*p == 't' || *p == '1');
        while (*p && *p != ',' && *p != ']') ++p;
    }
}
void json_get_ints(const std::string& s, const char* key, int* out, int n) {
    const char* p = json_find(s, key);
    if (!p) return;
    while (*p && *p != '[') ++p;
    if (!*p) return;
    ++p;
    for (int i = 0; i < n && *p; ++i) {
        while (*p == ' ' || *p == ',') ++p;
        if (*p == ']' || !*p) break;
        out[i] = std::atoi(p);
        while (*p && *p != ',' && *p != ']') ++p;
    }
}

void json_put_str(std::string& o, const char* key, const char* v, bool comma) {
    o += "  \"";
    o += key;
    o += "\": \"";
    for (const char* p = v; *p; ++p) {
        if (*p == '"' || *p == '\\') o += '\\';
        o += *p;
    }
    o += comma ? "\",\n" : "\"\n";
}

}  // namespace

// settings.json's text for the settings as they are now (docs/490: the content
// pack's settings preset reads its keys from this too).
static std::string settings_text() {
    char buf[128];
    std::string o = "{\n";
    o += "  \"_comment\": \"LEGO Battles port settings. Written beside the "
         "executable.\",\n";
    std::snprintf(buf, sizeof buf, "  \"enhanced\": %s,\n",
                  g_set.enhanced ? "true" : "false"); o += buf;
    std::snprintf(buf, sizeof buf, "  \"ui_scale\": %.4f,\n", g_ui_scale); o += buf;
    // THE TWO SCALE SETTINGS WERE NOT PERSISTED, and both are on the Display
    // tab beside settings that were -- so a session that changed them and a
    // session that did not wrote the same file, and the panel came back with
    // the sliders reset while everything around them had been remembered.
    //
    // Magnification is the worse of the two to lose, because it is the control
    // that decides whether a bigger window buys field of view (docs/229): a
    // player who turns it down to see more of the battlefield gets 2.0 back
    // only until the next launch. "Wired" has to mean the setting survives the
    // session, not merely that moving the slider does something while it is
    // open.
    std::snprintf(buf, sizeof buf, "  \"pixel_scale\": %.4f,\n",
                  g_set.pixel_scale); o += buf;
    std::snprintf(buf, sizeof buf, "  \"hud_scale\": %.4f,\n",
                  g_set.hud_scale); o += buf;
    std::snprintf(buf, sizeof buf, "  \"top_scale\": %.4f,\n  \"bottom_scale\": %.4f,\n",
                  g_set.top_scale, g_set.bottom_scale); o += buf;
    std::snprintf(buf, sizeof buf, "  \"steady_cadence\": %s,\n",
                  g_set.steady_cadence ? "true" : "false"); o += buf;
    std::snprintf(buf, sizeof buf, "  \"level_palette\": %d,\n",
                  g_set.level_palette); o += buf;
    json_put_str(o, "custom_pal_king", g_set.custom_pal[0], true);     // SG-0034
    json_put_str(o, "custom_pal_pirate", g_set.custom_pal[1], true);
    json_put_str(o, "custom_pal_mars", g_set.custom_pal[2], true);
    std::snprintf(buf, sizeof buf, "  \"mod_palette\": %d,\n",
                  g_set.mod_palette); o += buf;   // docs/410
    std::snprintf(buf, sizeof buf, "  \"smooth_models\": %s,\n",
                  g_set.smooth_models ? "true" : "false"); o += buf;   // docs/411
    std::snprintf(buf, sizeof buf, "  \"v2_movie_theatre\": %s,\n",
                  g_set.v2_movie_theatre ? "true" : "false"); o += buf;   // docs/506
    std::snprintf(buf, sizeof buf, "  \"v2_movie_upscale\": %s,\n",
                  g_set.v2_movie_upscale ? "true" : "false"); o += buf;   // docs/506
    std::snprintf(buf, sizeof buf, "  \"v2_fireworks\": %s,\n",
                  g_set.v2_fireworks ? "true" : "false"); o += buf;
    std::snprintf(buf, sizeof buf, "  \"v2_spell_shake\": %s,\n",
                  g_set.v2_spell_shake ? "true" : "false"); o += buf;
    // Two writes: one would overflow `buf` (128) and cut the file mid-key.
    std::snprintf(buf, sizeof buf, "  \"v2_hud_bar\": %s,\n  \"v2_hud_minimap\": %s,\n  \"v2_hud_card\": %s,\n",
                  g_set.v2_hud_bar ? "true" : "false", g_set.v2_hud_minimap ? "true" : "false",
                  g_set.v2_hud_card ? "true" : "false"); o += buf;
    std::snprintf(buf, sizeof buf, "  \"v2_mm_x\": %d,\n  \"v2_mm_y\": %d,\n  \"v2_card_x\": %d,\n  \"v2_card_y\": %d,\n",
                  g_set.v2_mm_x, g_set.v2_mm_y, g_set.v2_card_x, g_set.v2_card_y); o += buf;
    std::snprintf(buf, sizeof buf, "  \"res3d\": %d,\n",
                  g_set.res3d); o += buf;   // docs/434
    std::snprintf(buf, sizeof buf, "  \"chat_toasts\": %s,\n",
                  g_set.chat_toasts ? "true" : "false"); o += buf;   // docs/415
    std::snprintf(buf, sizeof buf, "  \"swear_filter\": %s,\n",
                  g_set.swear_filter ? "true" : "false"); o += buf;   // docs/415
    std::snprintf(buf, sizeof buf, "  \"chat_key\": %d,\n",
                  g_set.chat_key); o += buf;   // docs/415
    std::snprintf(buf, sizeof buf, "  \"swap_key\": %d,\n",
                  g_set.swap_key); o += buf;   // SG-0012
    {   // SG-0049
        std::string q;
        for (int i = 0; i < 12; ++i) q += (i ? "," : "") + std::to_string(g_set.quick_bind[i]);
        o += "  \"quick_bind\": \"" + q + "\",\n";
        std::string m;   // SG-0074
        for (int i = 0; i < 12; ++i) m += (i ? "," : "") + std::to_string(g_set.quick_mouse[i]);
        o += "  \"quick_mouse\": \"" + m + "\",\n";
    }
    std::snprintf(buf, sizeof buf, "  \"force_tileset\": %d,\n",
                  g_set.force_tileset); o += buf;
    std::snprintf(buf, sizeof buf, "  \"quick_keys\": %s,\n",
                  g_set.quick_keys ? "true" : "false"); o += buf;
    std::snprintf(buf, sizeof buf, "  \"tas_keys\": %s,\n",
                  g_set.tas_keys ? "true" : "false"); o += buf;   // SG-0027
    std::snprintf(buf, sizeof buf, "  \"ff_battle\": %s,\n",
                  g_set.ff_battle ? "true" : "false"); o += buf;   // BR-0041
    std::snprintf(buf, sizeof buf, "  \"ff_speed\": %d,\n",
                  g_set.ff_speed); o += buf;   // BR-0041
    std::snprintf(buf, sizeof buf, "  \"top_own_window\": %s,\n",
                  g_set.top_own_window ? "true" : "false"); o += buf;   // SG-0072
    std::snprintf(buf, sizeof buf, "  \"top_win_fixed\": %s,\n  \"top_win_w\": %d,\n  \"top_win_h\": %d,\n",
                  g_set.top_win_fixed ? "true" : "false", g_set.top_win_w, g_set.top_win_h); o += buf;   // SG-0147
    std::snprintf(buf, sizeof buf, "  \"quick_keys_blue\": %s,\n",
                  g_set.quick_keys_blue ? "true" : "false"); o += buf;
    std::snprintf(buf, sizeof buf, "  \"tabs_stay_open\": %s,\n",
                  g_set.tabs_stay_open ? "true" : "false"); o += buf;   // docs/451
    std::snprintf(buf, sizeof buf, "  \"attack_move\": %s,\n",
                  g_set.attack_move ? "true" : "false"); o += buf;   // SG-0154
    {   // docs/506: Jaime's controls' bindings, "a,b,..." of sixteen
        std::string q, m;
        for (int i = 0; i < 16; ++i) {
            q += (i ? "," : "") + std::to_string(g_set.v2_key[i]);
            m += (i ? "," : "") + std::to_string(g_set.v2_mouse[i]);
        }
        o += "  \"v2_key\": \"" + q + "\",\n";
        o += "  \"v2_mouse\": \"" + m + "\",\n";
    }
    std::snprintf(buf, sizeof buf, "  \"cancel_queue_click\": %s,\n",
                  g_set.cancel_queue_click ? "true" : "false"); o += buf;   // SG-0006
    // docs/384
    for (int which = 0; which < 2; ++which) {
        const int* t = which ? g_set.enemy_team : g_set.team_working;
        o += which ? "  \"enemy_team\": [" : "  \"team_working\": [";
        for (int i = 0; i < LB_TEAM_SLOTS; ++i) {
            std::snprintf(buf, sizeof buf, "%s%d", i ? ", " : "", t[i]);
            o += buf;
        }
        o += "],\n";
    }
    json_put_str(o, "team_presets", g_set.team_presets, true);
    json_put_str(o, "ar_codes", g_set.ar_codes, true);   // SG-0035
    json_put_str(o, "ar_sets", g_set.ar_sets, true);
    json_put_str(o, "ai_opp_team", g_set.ai_opp_team, true);
    std::snprintf(buf, sizeof buf, "  \"gold_rush_target\": %d,\n  \"gold_rush_view\": %s,\n",
                  g_set.gold_rush_target, g_set.gold_rush_view ? "true" : "false"); o += buf;
    json_put_str(o, "team_save_cache", g_set.team_save_cache, true);
    json_put_str(o, "banned_units", g_set.banned_units, true);
    json_put_str(o, "banned_maps", g_set.banned_maps, true);          // docs/429
    json_put_str(o, "unit_map_bans", g_set.unit_map_bans, true);
    json_put_str(o, "ban_preset", g_set.ban_preset, true);
    json_put_str(o, "ban_preset_maps", g_set.ban_preset_maps, true);
    std::snprintf(buf, sizeof buf, "  \"random_maps\": %s,\n",
                  g_set.random_maps ? "true" : "false"); o += buf;
    std::snprintf(buf, sizeof buf, "  \"tourney_team\": %s,\n",
                  g_set.tourney_team ? "true" : "false"); o += buf;
    std::snprintf(buf, sizeof buf, "  \"tourney_rules\": %s,\n",
                  g_set.tourney_rules ? "true" : "false"); o += buf;   // SG-0155
    std::snprintf(buf, sizeof buf, "  \"balance_patch\": %d,\n",
                  g_set.balance_patch); o += buf;
    std::snprintf(buf, sizeof buf, "  \"hotwire_mode\": %d,\n",
                  g_set.hotwire_mode); o += buf;
    std::snprintf(buf, sizeof buf, "  \"hotwire_neutrals\": %s,\n",
                  g_set.hotwire_neutrals ? "true" : "false"); o += buf;   // SG-0045
    std::snprintf(buf, sizeof buf, "  \"hotwire_transport\": %d,\n",
                  g_set.hotwire_transport); o += buf;
    std::snprintf(buf, sizeof buf, "  \"emp_transports\": %s,\n",
                  g_set.emp_transports ? "true" : "false"); o += buf;   // docs/406
    std::snprintf(buf, sizeof buf, "  \"many_mines\": %s,\n",
                  g_set.many_mines ? "true" : "false"); o += buf;   // SG-0077
    std::snprintf(buf, sizeof buf, "  \"stun_cast\": %s,\n",
                  g_set.stun_cast ? "true" : "false"); o += buf;   // docs/453
    std::snprintf(buf, sizeof buf, "  \"any_unit_repairs\": %s,\n",
                  g_set.any_unit_repairs ? "true" : "false"); o += buf;   // docs/488
    std::snprintf(buf, sizeof buf, "  \"unique_heroes\": %s,\n",
                  g_set.unique_heroes ? "true" : "false"); o += buf;   // docs/488
    std::snprintf(buf, sizeof buf, "  \"smart_move\": %s,\n",
                  g_set.smart_move ? "true" : "false"); o += buf;   // docs/497
    std::snprintf(buf, sizeof buf, "  \"thunder_fix\": %s,\n",
                  g_set.thunder_fix ? "true" : "false"); o += buf;   // SG-0127
    std::snprintf(buf, sizeof buf, "  \"own_transports\": %s,\n",
                  g_set.own_transports ? "true" : "false"); o += buf;   // SG-0169
    std::snprintf(buf, sizeof buf, "  \"fast_path\": %s,\n",
                  g_set.fast_path ? "true" : "false"); o += buf;     // SG-0131
    std::snprintf(buf, sizeof buf, "  \"phantom_guard\": %s,\n",
                  g_set.phantom_guard ? "true" : "false"); o += buf;   // docs/469
    std::snprintf(buf, sizeof buf, "  \"ai_hero_rebuild\": %s,\n",
                  g_set.ai_hero_rebuild ? "true" : "false"); o += buf;
    std::snprintf(buf, sizeof buf, "  \"ai_more_mines\": %s,\n",
                  g_set.ai_more_mines ? "true" : "false"); o += buf;   // SG-0032
    std::snprintf(buf, sizeof buf, "  \"ai_cross_fire\": %s,\n",
                  g_set.ai_cross_fire ? "true" : "false"); o += buf;   // SG-0051
    std::snprintf(buf, sizeof buf, "  \"ai_bridges\": %s,\n",
                  g_set.ai_bridges ? "true" : "false"); o += buf;   // SG-0071
    std::snprintf(buf, sizeof buf, "  \"ai_shipyards\": %s,\n",
                  g_set.ai_shipyards ? "true" : "false"); o += buf;   // SG-0078
    std::snprintf(buf, sizeof buf, "  \"ai_finish_upgrades\": %s,\n",
                  g_set.ai_finish_upgrades ? "true" : "false"); o += buf;   // BR-0070
    std::snprintf(buf, sizeof buf, "  \"ai_keep_bridges\": %s,\n",
                  g_set.ai_keep_bridges ? "true" : "false"); o += buf;   // SG-0089
    std::snprintf(buf, sizeof buf, "  \"ai_stuck_bridges\": %s,\n",
                  g_set.ai_stuck_bridges ? "true" : "false"); o += buf;   // SG-0090
    std::snprintf(buf, sizeof buf, "  \"ai_fewer_farms\": %s,\n",
                  g_set.ai_fewer_farms ? "true" : "false"); o += buf;   // SG-0146
    std::snprintf(buf, sizeof buf, "  \"ai_gold_trees\": %s,\n",
                  g_set.ai_gold_trees ? "true" : "false"); o += buf;   // SG-0136
    std::snprintf(buf, sizeof buf, "  \"ai_transports_on_request\": %s,\n",
                  g_set.ai_transports_on_request ? "true" : "false"); o += buf;   // SG-0091
    std::snprintf(buf, sizeof buf, "  \"transport_release\": %s,\n",
                  g_set.transport_release ? "true" : "false"); o += buf;
    std::snprintf(buf, sizeof buf, "  \"creatures\": %s,\n",
                  g_set.creatures ? "true" : "false"); o += buf;   // docs/410
    std::snprintf(buf, sizeof buf, "  \"creature_tint\": %s,\n",
                  g_set.creature_tint ? "true" : "false"); o += buf;   // docs/437
    std::snprintf(buf, sizeof buf, "  \"portrait_tint\": %s,\n",
                  g_set.portrait_tint ? "true" : "false"); o += buf;   // docs/454
    std::snprintf(buf, sizeof buf, "  \"card_tint\": %s,\n",
                  g_set.card_tint ? "true" : "false"); o += buf;   // docs/486
    std::snprintf(buf, sizeof buf, "  \"creature_portraits\": %s,\n",
                  g_set.creature_portraits ? "true" : "false"); o += buf;
    std::snprintf(buf, sizeof buf, "  \"teal_colour\": %s,\n",
                  g_set.teal_colour ? "true" : "false"); o += buf;     // docs/412
    std::snprintf(buf, sizeof buf, "  \"teal_style\": %d,\n", g_set.teal_style); o += buf;
    std::snprintf(buf, sizeof buf, "  \"custom_colour\": %s,\n",
                  g_set.custom_colour ? "true" : "false"); o += buf;   // docs/489
    std::snprintf(buf, sizeof buf, "  \"custom_colour_rgb\": %d,\n", g_set.custom_colour_rgb & 0xFFFFFF); o += buf;
    std::snprintf(buf, sizeof buf, "  \"custom_colour_host\": %s,\n",
                  g_set.custom_colour_host ? "true" : "false"); o += buf;
    std::snprintf(buf, sizeof buf, "  \"creature_slots\": [%d, %d, %d, %d],\n",
                  g_set.creature_slot[0], g_set.creature_slot[1],
                  g_set.creature_slot[2], g_set.creature_slot[3]); o += buf;   // docs/436
    std::snprintf(buf, sizeof buf, "  \"creature_unlock_with\": [%d, %d, %d, %d],\n",
                  g_set.creature_unlock[0], g_set.creature_unlock[1],
                  g_set.creature_unlock[2], g_set.creature_unlock[3]); o += buf;   // SG-0098
    std::snprintf(buf, sizeof buf, "  \"free_play_win_studs\": %d,\n",
                  g_set.free_play_win_studs); o += buf;                            // SG-0102
    std::snprintf(buf, sizeof buf, "  \"start_position\": %d,\n",
                  g_set.start_position); o += buf;                                 // SG-0081
    json_put_str(o, "random_army_bans", g_set.random_army_bans, true);             // SG-0104
    json_put_str(o, "random_army_bans_custom", g_set.random_army_bans_custom, true);   // SG-0120
    json_put_str(o, "store_prices", g_set.store_prices, true);                     // SG-0099
    std::snprintf(buf, sizeof buf, "  \"attack_boost_ranged\": %d,\n",
                  g_set.attack_boost_ranged); o += buf;
    std::snprintf(buf, sizeof buf, "  \"fix_hotwired_healing\": %s,\n",
                  g_set.fix_hotwired_healing ? "true" : "false"); o += buf;
    std::snprintf(buf, sizeof buf, "  \"fix_monkey_cage\": %s,\n",
                  g_set.fix_monkey_cage ? "true" : "false"); o += buf;
    std::snprintf(buf, sizeof buf, "  \"hero_sheets\": %s,\n",
                  g_set.hero_sheets ? "true" : "false"); o += buf;   // SG-0141
    std::snprintf(buf, sizeof buf, "  \"own_hero_spells\": %s,\n",
                  g_set.own_hero_spells ? "true" : "false"); o += buf;
    std::snprintf(buf, sizeof buf, "  \"same_builders_from\": %d,\n",
                  g_set.same_builders); o += buf;   // docs/396
    o += "  \"cap\": [";
    for (int i = 0; i < 10; ++i) {
        std::snprintf(buf, sizeof buf, "%s%d", i ? ", " : "", g_set.cap[i]);
        o += buf;
    }
    o += "],\n  \"cheat\": [";
    for (int i = 0; i < 18; ++i) {
        o += i ? ", " : "";
        o += g_set.cheat[i] ? "true" : "false";
    }
    o += "],\n";
    std::snprintf(buf, sizeof buf, "  \"ai_cheats\": %s,\n",
                  g_set.ai_cheats ? "true" : "false"); o += buf;   // docs/406
    std::snprintf(buf, sizeof buf, "  \"ai_cheats_only\": %s,\n",
                  g_set.ai_cheats_only ? "true" : "false"); o += buf;   // docs/433
    std::snprintf(buf, sizeof buf, "  \"ai_tap_spells\": %s,\n",
                  g_set.ai_tap_spells ? "true" : "false"); o += buf;   // SG-0017
    std::snprintf(buf, sizeof buf, "  \"ai_spectate\": %s,\n",
                  g_set.ai_spectate ? "true" : "false"); o += buf;   // SG-0002
    std::snprintf(buf, sizeof buf, "  \"ai_opponents\": %d,\n",
                  g_set.ai_opponents); o += buf;                     // docs/414
    std::snprintf(buf, sizeof buf, "  \"ai_opp_army\": [%d, %d],\n",
                  g_set.ai_opp_army[0], g_set.ai_opp_army[1]); o += buf;
    std::snprintf(buf, sizeof buf, "  \"ai_opp_colour\": [%d, %d],\n",
                  g_set.ai_opp_colour[0], g_set.ai_opp_colour[1]); o += buf;
    std::snprintf(buf, sizeof buf, "  \"ai_opp_teams\": %s,\n",
                  g_set.ai_opp_teams ? "true" : "false"); o += buf;
    std::snprintf(buf, sizeof buf, "  \"cpu_online\": %s,\n",
                  g_set.cpu_online ? "true" : "false"); o += buf;    // SG-0115
    std::snprintf(buf, sizeof buf, "  \"cpu_online_army\": %d,\n",
                  g_set.cpu_online_army); o += buf;
    std::snprintf(buf, sizeof buf, "  \"cpu_online_colour\": %d,\n",
                  g_set.cpu_online_colour); o += buf;
    std::snprintf(buf, sizeof buf, "  \"cpu_online_side\": %d,\n",
                  g_set.cpu_online_side); o += buf;
    std::snprintf(buf, sizeof buf, "  \"unlock_units\": %s,\n",
                  g_set.unlock_units ? "true" : "false"); o += buf;
    std::snprintf(buf, sizeof buf, "  \"unlock_extras\": %s,\n",
                  g_set.unlock_extras ? "true" : "false"); o += buf;
    std::snprintf(buf, sizeof buf, "  \"unlock_maps\": %s,\n",
                  g_set.unlock_maps ? "true" : "false"); o += buf;   // docs/407
    std::snprintf(buf, sizeof buf, "  \"unlock_art\": %s,\n",
                  g_set.unlock_art ? "true" : "false"); o += buf;
    std::snprintf(buf, sizeof buf, "  \"unlock_campaigns\": %s,\n",
                  g_set.unlock_campaigns ? "true" : "false"); o += buf;
    std::snprintf(buf, sizeof buf, "  \"music_mode\": %d,\n",
                  g_set.music_mode); o += buf;
    std::snprintf(buf, sizeof buf, "  \"notify_sound\": %d,\n",
                  g_set.notify_sound); o += buf;   // docs/427
    std::snprintf(buf, sizeof buf, "  \"notify_volume\": %d,\n",
                  g_set.notify_volume); o += buf;
    std::snprintf(buf, sizeof buf, "  \"cunit_volume\": %d,\n",
                  g_set.cunit_volume); o += buf;   // BR-0047
    std::snprintf(buf, sizeof buf, "  \"remember_volumes\": %s,\n",
                  g_set.remember_volumes ? "true" : "false"); o += buf;   // SG-0112
    std::snprintf(buf, sizeof buf, "  \"music_volume\": %d,\n", g_set.music_volume); o += buf;
    std::snprintf(buf, sizeof buf, "  \"menu_style\": %d,\n", g_set.menu_style); o += buf;   // docs/493
    std::snprintf(buf, sizeof buf, "  \"sfx_volume\": %d,\n", g_set.sfx_volume); o += buf;
    std::snprintf(buf, sizeof buf, "  \"own_research_sound\": %s,\n",
                  g_set.own_research_sound ? "true" : "false"); o += buf;   // BR-0067
    std::snprintf(buf, sizeof buf, "  \"hide_fogged_specials\": %s,\n",
                  g_set.hide_fogged_specials ? "true" : "false"); o += buf;   // BR-0063
    std::snprintf(buf, sizeof buf, "  \"fixed_window\": %s,\n  \"fixed_window_w\": %d,\n  \"fixed_window_h\": %d,\n",
                  g_set.fixed_window ? "true" : "false", g_set.fixed_window_w, g_set.fixed_window_h); o += buf;   // SG-0130
    std::snprintf(buf, sizeof buf, "  \"big_sprite_pool\": %s,\n",
                  g_set.big_sprite_pool ? "true" : "false"); o += buf;   // docs/479
    std::snprintf(buf, sizeof buf, "  \"native_logic\": %s,\n",
                  g_set.native_logic ? "true" : "false"); o += buf;      // docs/479
    std::snprintf(buf, sizeof buf, "  \"faster_cpu\": %s,\n",
                  g_set.faster_cpu ? "true" : "false"); o += buf;        // docs/484
    std::snprintf(buf, sizeof buf, "  \"criminal_leader_name\": %d,\n",
                  g_set.criminal_leader_name); o += buf;
    std::snprintf(buf, sizeof buf, "  \"plantation_name\": %d,\n",
                  g_set.plantation_name); o += buf;
    std::snprintf(buf, sizeof buf, "  \"rename_claw_tank\": %d,\n",
                  g_set.rename_claw_tank); o += buf;
    std::snprintf(buf, sizeof buf, "  \"rename_gemma\": %d,\n",
                  g_set.rename_gemma); o += buf;
    std::snprintf(buf, sizeof buf, "  \"rename_broadside\": %d,\n",
                  g_set.rename_broadside); o += buf;
    std::snprintf(buf, sizeof buf, "  \"rename_assault_ship\": %d,\n",
                  g_set.rename_assault_ship); o += buf;
    std::snprintf(buf, sizeof buf, "  \"rename_attack_ship\": %d,\n",
                  g_set.rename_attack_ship); o += buf;
    std::snprintf(buf, sizeof buf, "  \"rename_earth_transport\": %d,\n",
                  g_set.rename_earth_transport); o += buf;
    std::snprintf(buf, sizeof buf, "  \"rename_alien_transport\": %d,\n",
                  g_set.rename_alien_transport); o += buf;
    std::snprintf(buf, sizeof buf, "  \"rename_starfighter\": %d,\n",
                  g_set.rename_starfighter); o += buf;
    std::snprintf(buf, sizeof buf, "  \"rename_starship1\": %d,\n",
                  g_set.rename_starship1); o += buf;
    std::snprintf(buf, sizeof buf, "  \"rename_pirate_buildings\": %d,\n",
                  g_set.rename_pirate_buildings); o += buf;   // SG-0021
    std::snprintf(buf, sizeof buf, "  \"rename_bounty\": %d,\n",
                  g_set.rename_bounty); o += buf;
    std::snprintf(buf, sizeof buf, "  \"default_opponent\": %d,\n",
                  g_set.default_opponent); o += buf;
    std::snprintf(buf, sizeof buf, "  \"extra_opponents\": %s,\n",
                  g_set.extra_opponents ? "true" : "false"); o += buf;   // docs/384
    json_put_str(o, "custom_names", g_set.custom_names, true);   // SG-0128
    std::snprintf(buf, sizeof buf, "  \"wheel_zoom\": %s,\n", g_set.wheel_zoom ? "true" : "false"); o += buf;
    std::snprintf(buf, sizeof buf, "  \"lobby_map_fix\": %s,\n", g_set.lobby_map_fix ? "true" : "false"); o += buf;
    std::snprintf(buf, sizeof buf, "  \"lobby_server_label\": %s,\n",
                  g_set.lobby_server_label ? "true" : "false"); o += buf;
    std::snprintf(buf, sizeof buf, "  \"mod_maps\": %s,\n", g_set.mod_maps ? "true" : "false"); o += buf;
    std::snprintf(buf, sizeof buf, "  \"skip_intro\": %s,\n",
                  g_set.skip_intro ? "true" : "false"); o += buf;   // SG-0016
    std::snprintf(buf, sizeof buf, "  \"name_from_save\": %s,\n",
                  g_set.name_from_save ? "true" : "false"); o += buf;
    std::snprintf(buf, sizeof buf, "  \"auto_advertise\": %s,\n",
                  g_set.auto_advertise ? "true" : "false"); o += buf;
    std::snprintf(buf, sizeof buf, "  \"news_seen\": %d,\n", g_set.news_seen); o += buf;   // SG-0151
    std::snprintf(buf, sizeof buf, "  \"auto_browse\": %s,\n",
                  g_set.auto_browse ? "true" : "false"); o += buf;
    std::snprintf(buf, sizeof buf, "  \"upnp\": %s,\n",
                  g_set.upnp ? "true" : "false"); o += buf;
    std::snprintf(buf, sizeof buf, "  \"direct_play\": %s,\n",
                  g_set.direct_play ? "true" : "false"); o += buf;   // docs/501
    json_put_str(o, "direct_peer", g_set.direct_peer, true);
    json_put_str(o, "master_host", g_set.master_host, true);
    json_put_str(o, "unit_author", g_set.unit_author, true);   // SG-0118
    std::snprintf(buf, sizeof buf, "  \"master_both\": %s,\n",
                  g_set.master_both ? "true" : "false"); o += buf;   // docs/419
    std::snprintf(buf, sizeof buf, "  \"master_choice\": %s,\n",
                  g_set.master_choice ? "true" : "false"); o += buf;   // docs/424
    std::snprintf(buf, sizeof buf, "  \"master_https\": %s,\n",
                  g_set.master_https ? "true" : "false"); o += buf;   // docs/419
    std::snprintf(buf, sizeof buf, "  \"match_picture\": %s,\n",
                  g_set.match_picture ? "true" : "false"); o += buf;   // docs/428
    std::snprintf(buf, sizeof buf, "  \"match_picture_tint\": %s,\n",
                  g_set.match_picture_tint ? "true" : "false"); o += buf;   // SG-0055
    std::snprintf(buf, sizeof buf, "  \"scores_opt_out\": %s,\n",
                  g_set.scores_opt_out ? "true" : "false"); o += buf;   // SG-0018
    json_put_str(o, "player_id", g_set.player_id, true);   // docs/443
    std::snprintf(buf, sizeof buf, "  \"record_sessions\": %s,\n",
                  g_set.record_sessions ? "true" : "false"); o += buf;
    std::snprintf(buf, sizeof buf, "  \"discord_status\": %s,\n",
                  g_set.discord_status ? "true" : "false"); o += buf;   // docs/430
    std::snprintf(buf, sizeof buf, "  \"discord_hero\": %s,\n",
                  g_set.discord_hero ? "true" : "false"); o += buf;
    std::snprintf(buf, sizeof buf, "  \"discord_invites\": %s,\n",
                  g_set.discord_invites ? "true" : "false"); o += buf;   // docs/466
    std::snprintf(buf, sizeof buf, "  \"update_check\": %s,\n",
                  g_set.update_check ? "true" : "false"); o += buf;
    std::snprintf(buf, sizeof buf, "  \"auto_update\": %s,\n",
                  g_set.auto_update ? "true" : "false"); o += buf;   // docs/435
    std::snprintf(buf, sizeof buf, "  \"fetch_maps\": %s,\n",
                  g_set.fetch_maps ? "true" : "false"); o += buf;   // docs/420
    std::snprintf(buf, sizeof buf, "  \"auto_rejoin\": %s,\n",
                  g_set.auto_rejoin ? "true" : "false"); o += buf;
    std::snprintf(buf, sizeof buf, "  \"fast_link\": %s,\n",
                  g_set.fast_link ? "true" : "false"); o += buf;    // docs/423
    std::snprintf(buf, sizeof buf, "  \"master_port\": %d,\n",
                  g_set.master_port); o += buf;
    // docs/404: the Balance tab's values, "record:field=value,...".
    {
        static char bal[32768];
        lb_balance_custom_text(bal, (int)sizeof bal);
        json_put_str(o, "balance_custom", bal, true);
    }
    json_put_str(o, "player_name", g_set.player_name, false);
    o += "}\n";
    return o;
}

static void settings_write_text(const std::string& o) {
    const std::string path = settings_path("settings.json");
    // Write to a temporary and rename, so an interrupted write cannot leave a
    // truncated settings file where a valid one used to be.
    const std::string tmp = path + ".tmp";
    if (FILE* f = std::fopen(tmp.c_str(), "wb")) {
        std::fwrite(o.data(), 1, o.size(), f);
        std::fclose(f);
        std::remove(path.c_str());
        std::rename(tmp.c_str(), path.c_str());
    }
}

extern "C" void lb_settings_save(void) { settings_write_text(settings_text()); }

// One on/off setting read straight from settings.json, for a caller that runs
// before lb_settings_load (the session recorder starts at the first vblank).
// `dflt` when the file or the key is missing.
extern "C" int lb_settings_file_bool(const char* key, int dflt) {
    FILE* f = std::fopen(settings_path("settings.json").c_str(), "rb");
    if (!f) return dflt;
    std::string s;
    char chunk[4096];
    size_t n;
    while ((n = std::fread(chunk, 1, sizeof chunk, f)) > 0) s.append(chunk, n);
    std::fclose(f);
    bool v = dflt != 0;
    json_get_bool(s, key, &v);
    return v ? 1 : 0;
}

extern "C" void lb_settings_load(void) {
    const std::string path = settings_path("settings.json");
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return;
    std::string s;
    char chunk[4096];
    size_t n;
    while ((n = std::fread(chunk, 1, sizeof chunk, f)) > 0) s.append(chunk, n);
    std::fclose(f);

    json_get_bool(s, "enhanced", &g_set.enhanced);
    json_get_float(s, "ui_scale", &g_ui_scale);
    g_ui_scale_dirty = true;
    // Matching the save side; see the note there. A missing key leaves the
    // default, so a settings file written before these were persisted still
    // loads and simply keeps 2.0 and 1.0.
    json_get_float(s, "pixel_scale", &g_set.pixel_scale);
    json_get_float(s, "hud_scale", &g_set.hud_scale);
    json_get_float(s, "top_scale", &g_set.top_scale);          // SG-0011
    json_get_float(s, "bottom_scale", &g_set.bottom_scale);
    // A file written before this key existed keeps the default (steady).
    json_get_bool(s, "steady_cadence", &g_set.steady_cadence);
    json_get_int(s, "level_palette", &g_set.level_palette);   // docs/387
    json_get_str(s, "custom_pal_king", g_set.custom_pal[0], sizeof g_set.custom_pal[0]);   // SG-0034
    json_get_str(s, "custom_pal_pirate", g_set.custom_pal[1], sizeof g_set.custom_pal[1]);
    json_get_str(s, "custom_pal_mars", g_set.custom_pal[2], sizeof g_set.custom_pal[2]);
    json_get_int(s, "force_tileset", &g_set.force_tileset);   // docs/387
    if (g_set.level_palette < 0 || g_set.level_palette > 3) g_set.level_palette = 0;
    json_get_int(s, "mod_palette", &g_set.mod_palette);   // docs/410
    json_get_bool(s, "smooth_models", &g_set.smooth_models);   // docs/411
    json_get_bool(s, "v2_movie_theatre", &g_set.v2_movie_theatre);   // docs/506
    json_get_bool(s, "v2_movie_upscale", &g_set.v2_movie_upscale);
    json_get_bool(s, "v2_fireworks", &g_set.v2_fireworks);
    json_get_bool(s, "v2_spell_shake", &g_set.v2_spell_shake);
    json_get_bool(s, "v2_hud_bar", &g_set.v2_hud_bar);
    json_get_bool(s, "v2_hud_minimap", &g_set.v2_hud_minimap);
    json_get_bool(s, "v2_hud_card", &g_set.v2_hud_card);
    json_get_int(s, "v2_mm_x", &g_set.v2_mm_x);
    json_get_int(s, "v2_mm_y", &g_set.v2_mm_y);
    json_get_int(s, "v2_card_x", &g_set.v2_card_x);
    json_get_int(s, "v2_card_y", &g_set.v2_card_y);
    json_get_int(s, "res3d", &g_set.res3d);   // docs/434
    if (g_set.res3d < 0 || g_set.res3d > 3) g_set.res3d = 0;
    json_get_bool(s, "chat_toasts", &g_set.chat_toasts);       // docs/415
    json_get_bool(s, "swear_filter", &g_set.swear_filter);     // docs/415
    json_get_int(s, "chat_key", &g_set.chat_key);              // docs/415
    if (g_set.chat_key <= 0 || g_set.chat_key >= SDL_NUM_SCANCODES)
        g_set.chat_key = SDL_SCANCODE_T;
    json_get_int(s, "swap_key", &g_set.swap_key);              // SG-0012
    if (g_set.swap_key < 0 || g_set.swap_key >= SDL_NUM_SCANCODES) g_set.swap_key = 0;
    {   // SG-0049: "a,b,c,..." -- twelve scancodes; a short or bad list keeps the defaults
        char q[160] = "";
        json_get_str(s, "quick_bind", q, sizeof q);
        int v[12], n = 0;
        for (const char* c = q; *c && n < 12;) {
            char* end = nullptr;
            const long x = std::strtol(c, &end, 10);
            if (end == c) break;
            v[n++] = (x >= 0 && x < SDL_NUM_SCANCODES) ? (int)x : 0;
            c = *end == ',' ? end + 1 : end;
        }
        if (n == 12)
            for (int i = 0; i < 12; ++i) g_set.quick_bind[i] = v[i];
    }
    {   // SG-0074: the shortcuts' mouse buttons, the same shape; 2..5 or 0
        char q[160] = "";
        json_get_str(s, "quick_mouse", q, sizeof q);
        int v[12], n = 0;
        for (const char* c = q; *c && n < 12;) {
            char* end = nullptr;
            const long x = std::strtol(c, &end, 10);
            if (end == c) break;
            v[n++] = (x >= SDL_BUTTON_MIDDLE && x <= SDL_BUTTON_X2) ? (int)x : 0;
            c = *end == ',' ? end + 1 : end;
        }
        if (n == 12)
            for (int i = 0; i < 12; ++i) g_set.quick_mouse[i] = v[i];
    }
    if (g_set.mod_palette < 0 || g_set.mod_palette > 4) g_set.mod_palette = 0;
    if (g_set.force_tileset < 0 || g_set.force_tileset > 4) g_set.force_tileset = 0;
    json_get_bool(s, "quick_keys", &g_set.quick_keys);   // docs/383, default on
    if (std::getenv("LB_V2_JAIMEKEYS")) v2_jaime_keys();   // docs/506 test aid: his layout for this run
    json_get_bool(s, "tas_keys", &g_set.tas_keys);       // SG-0027
    json_get_bool(s, "ff_battle", &g_set.ff_battle);     // BR-0041
    json_get_int(s, "ff_speed", &g_set.ff_speed);        // BR-0041
    if (g_set.ff_speed < 2 || g_set.ff_speed > 8) g_set.ff_speed = 4;
    json_get_bool(s, "top_own_window", &g_set.top_own_window);   // SG-0072
    json_get_bool(s, "top_win_fixed", &g_set.top_win_fixed);     // SG-0147
    json_get_int(s, "top_win_w", &g_set.top_win_w);
    json_get_int(s, "top_win_h", &g_set.top_win_h);
    json_get_bool(s, "quick_keys_blue", &g_set.quick_keys_blue);   // docs/398
    json_get_bool(s, "tabs_stay_open", &g_set.tabs_stay_open);   // docs/451
    json_get_bool(s, "attack_move", &g_set.attack_move);         // SG-0154
    json_get_bool(s, "cancel_queue_click", &g_set.cancel_queue_click);   // SG-0006
    {   // docs/506: Jaime's controls' bindings; a short or bad list keeps none
        char q[256] = "", m[160] = "";
        json_get_str(s, "v2_key", q, sizeof q);
        json_get_str(s, "v2_mouse", m, sizeof m);
        int vk[16], vm[16], nk = 0, nm = 0;
        for (const char* c = q; *c && nk < 16;) {
            char* end = nullptr;
            const long x = std::strtol(c, &end, 10);
            if (end == c) break;
            vk[nk++] = (x >= 0 && (x & 0xFFFF) < SDL_NUM_SCANCODES && x < (1 << 19)) ? (int)x : 0;
            c = *end == ',' ? end + 1 : end;
        }
        for (const char* c = m; *c && nm < 16;) {
            char* end = nullptr;
            const long x = std::strtol(c, &end, 10);
            if (end == c) break;
            vm[nm++] = (x >= SDL_BUTTON_MIDDLE && x <= SDL_BUTTON_X2) ? (int)x : 0;
            c = *end == ',' ? end + 1 : end;
        }
        if (nk == 16)
            for (int i = 0; i < 16; ++i) g_set.v2_key[i] = vk[i];
        if (nm == 16)
            for (int i = 0; i < 16; ++i) g_set.v2_mouse[i] = vm[i];
    }
    // docs/384; a file without them keeps King's team and no presets or bans.
    json_get_ints(s, "team_working", g_set.team_working, LB_TEAM_SLOTS);
    json_get_ints(s, "enemy_team", g_set.enemy_team, LB_TEAM_SLOTS);
    json_get_str(s, "team_presets", g_set.team_presets, sizeof g_set.team_presets);
    json_get_str(s, "ar_codes", g_set.ar_codes, sizeof g_set.ar_codes);   // SG-0035
    json_get_str(s, "ar_sets", g_set.ar_sets, sizeof g_set.ar_sets);
    json_get_str(s, "ai_opp_team", g_set.ai_opp_team, sizeof g_set.ai_opp_team);
    json_get_int(s, "gold_rush_target", &g_set.gold_rush_target);
    if (g_set.gold_rush_target < 0 || g_set.gold_rush_target > 1000000) g_set.gold_rush_target = 0;
    json_get_bool(s, "gold_rush_view", &g_set.gold_rush_view);
    json_get_str(s, "team_save_cache", g_set.team_save_cache,
                 sizeof g_set.team_save_cache);   // docs/388
    json_get_str(s, "banned_units", g_set.banned_units, sizeof g_set.banned_units);
    json_get_str(s, "banned_maps", g_set.banned_maps, sizeof g_set.banned_maps);   // docs/429
    json_get_str(s, "unit_map_bans", g_set.unit_map_bans, sizeof g_set.unit_map_bans);
    json_get_str(s, "ban_preset", g_set.ban_preset, sizeof g_set.ban_preset);
    json_get_str(s, "ban_preset_maps", g_set.ban_preset_maps, sizeof g_set.ban_preset_maps);
    json_get_bool(s, "random_maps", &g_set.random_maps);
    json_get_bool(s, "tourney_team", &g_set.tourney_team);
    json_get_bool(s, "tourney_rules", &g_set.tourney_rules);   // SG-0155
    json_get_int(s, "balance_patch", &g_set.balance_patch);
    json_get_int(s, "hotwire_mode", &g_set.hotwire_mode);
    json_get_bool(s, "hotwire_neutrals", &g_set.hotwire_neutrals);   // SG-0045
    json_get_int(s, "hotwire_transport", &g_set.hotwire_transport);
    json_get_bool(s, "emp_transports", &g_set.emp_transports);   // docs/406
    json_get_bool(s, "many_mines", &g_set.many_mines);           // SG-0077
    json_get_bool(s, "stun_cast", &g_set.stun_cast);             // docs/453
    json_get_bool(s, "any_unit_repairs", &g_set.any_unit_repairs);   // docs/488
    json_get_bool(s, "unique_heroes", &g_set.unique_heroes);         // docs/488
    json_get_bool(s, "smart_move", &g_set.smart_move);               // docs/497
    json_get_bool(s, "thunder_fix", &g_set.thunder_fix);             // SG-0127
    json_get_bool(s, "own_transports", &g_set.own_transports);       // SG-0169
    json_get_bool(s, "fast_path", &g_set.fast_path);                 // SG-0131
    json_get_bool(s, "phantom_guard", &g_set.phantom_guard);     // docs/469
    json_get_bool(s, "ai_hero_rebuild", &g_set.ai_hero_rebuild);
    json_get_bool(s, "ai_more_mines", &g_set.ai_more_mines);   // SG-0032
    json_get_bool(s, "ai_cross_fire", &g_set.ai_cross_fire);   // SG-0051
    json_get_bool(s, "ai_bridges", &g_set.ai_bridges);         // SG-0071
    json_get_bool(s, "ai_shipyards", &g_set.ai_shipyards);     // SG-0078
    json_get_bool(s, "ai_finish_upgrades", &g_set.ai_finish_upgrades);   // BR-0070
    json_get_bool(s, "ai_keep_bridges", &g_set.ai_keep_bridges);         // SG-0089
    json_get_bool(s, "ai_stuck_bridges", &g_set.ai_stuck_bridges);       // SG-0090
    json_get_bool(s, "ai_transports_on_request", &g_set.ai_transports_on_request);   // SG-0091
    json_get_bool(s, "ai_fewer_farms", &g_set.ai_fewer_farms);           // SG-0146
    json_get_bool(s, "ai_gold_trees", &g_set.ai_gold_trees);             // SG-0136
    json_get_bool(s, "transport_release", &g_set.transport_release);
    json_get_bool(s, "creatures", &g_set.creatures);   // docs/410
    json_get_bool(s, "creature_tint", &g_set.creature_tint);   // docs/437
    json_get_bool(s, "portrait_tint", &g_set.portrait_tint);   // docs/454
    json_get_bool(s, "card_tint", &g_set.card_tint);           // docs/486
    json_get_bool(s, "creature_portraits", &g_set.creature_portraits);
    json_get_bool(s, "teal_colour", &g_set.teal_colour);       // docs/412
    json_get_int(s, "teal_style", &g_set.teal_style);
    if (g_set.teal_style < 0 || g_set.teal_style > 2) g_set.teal_style = 0;   // docs/485: 2 Red/Dark Blue
    json_get_bool(s, "custom_colour", &g_set.custom_colour);   // docs/489
    json_get_int(s, "custom_colour_rgb", &g_set.custom_colour_rgb);
    g_set.custom_colour_rgb &= 0xFFFFFF;
    json_get_bool(s, "custom_colour_host", &g_set.custom_colour_host);
    json_get_ints(s, "creature_slots", g_set.creature_slot, 4);   // docs/436
    for (int& c : g_set.creature_slot)
        if (c < 0 || c > 8 || c <= 2) c = 0;   // 1 + slot; Hero (1) and Builder (2) are not offered
    json_get_ints(s, "creature_unlock_with", g_set.creature_unlock, 4);   // SG-0098
    for (int& u : g_set.creature_unlock)
        if (u < 0 || u > 181) u = 0;   // a stock unit (the getter refuses a creature)
    json_get_int(s, "free_play_win_studs", &g_set.free_play_win_studs);   // SG-0102
    g_set.free_play_win_studs = std::max(0, std::min(10000, g_set.free_play_win_studs));
    json_get_int(s, "start_position", &g_set.start_position);             // SG-0081
    if (g_set.start_position < 0 || g_set.start_position > 4) g_set.start_position = 0;
    json_get_str(s, "random_army_bans", g_set.random_army_bans, sizeof g_set.random_army_bans);   // SG-0104
    json_get_str(s, "random_army_bans_custom", g_set.random_army_bans_custom,
                 sizeof g_set.random_army_bans_custom);                                            // SG-0120
    json_get_str(s, "store_prices", g_set.store_prices, sizeof g_set.store_prices);   // SG-0099
    json_get_int(s, "attack_boost_ranged", &g_set.attack_boost_ranged);
    if (g_set.attack_boost_ranged == 1) g_set.attack_boost_ranged = 2;   // BR-0019: the old "On"
    json_get_bool(s, "fix_hotwired_healing", &g_set.fix_hotwired_healing);
    json_get_bool(s, "fix_monkey_cage", &g_set.fix_monkey_cage);   // docs/385
    json_get_bool(s, "hero_sheets", &g_set.hero_sheets);           // SG-0141
    json_get_bool(s, "own_hero_spells", &g_set.own_hero_spells);   // docs/385
    {   // docs/396: the old checkbox meant "match the Imperial builder" (4)
        bool old = false;
        json_get_bool(s, "same_builders", &old);
        if (old) g_set.same_builders = 4;
        json_get_int(s, "same_builders_from", &g_set.same_builders);
        if (g_set.same_builders < 0 || g_set.same_builders > 6) g_set.same_builders = 0;
    }
    json_get_ints(s, "cap", g_set.cap, 10);
    json_get_bools(s, "cheat", g_set.cheat, 18);
    json_get_bool(s, "ai_cheats", &g_set.ai_cheats);   // docs/406
    json_get_bool(s, "ai_cheats_only", &g_set.ai_cheats_only);   // docs/433
    json_get_bool(s, "ai_tap_spells", &g_set.ai_tap_spells);   // SG-0017
    json_get_bool(s, "ai_spectate", &g_set.ai_spectate);       // SG-0002
    json_get_int(s, "ai_opponents", &g_set.ai_opponents);      // docs/414
    json_get_ints(s, "ai_opp_army", g_set.ai_opp_army, 2);
    json_get_bool(s, "ai_opp_teams", &g_set.ai_opp_teams);
    json_get_ints(s, "ai_opp_colour", g_set.ai_opp_colour, 2);
    for (int& c : g_set.ai_opp_colour) if (c < 0 || c > 7) c = 0;
    if (g_set.ai_opponents < 1) g_set.ai_opponents = 1;
    if (g_set.ai_opponents > 2) g_set.ai_opponents = 2;
    for (int& a : g_set.ai_opp_army) if (a < 0 || a > 7) a = 2;
    json_get_bool(s, "cpu_online", &g_set.cpu_online);          // SG-0115
    json_get_int(s, "cpu_online_army", &g_set.cpu_online_army);
    json_get_int(s, "cpu_online_colour", &g_set.cpu_online_colour);
    json_get_int(s, "cpu_online_side", &g_set.cpu_online_side);
    if (g_set.cpu_online_army < 0 || g_set.cpu_online_army > 5) g_set.cpu_online_army = 1;
    if (g_set.cpu_online_colour < 0 || g_set.cpu_online_colour > 7) g_set.cpu_online_colour = 0;
    if (g_set.cpu_online_side < 0 || g_set.cpu_online_side > 3) g_set.cpu_online_side = 0;
    json_get_bool(s, "unlock_units", &g_set.unlock_units);
    json_get_bool(s, "unlock_extras", &g_set.unlock_extras);
    json_get_bool(s, "unlock_maps", &g_set.unlock_maps);           // docs/407
    json_get_bool(s, "unlock_art", &g_set.unlock_art);
    json_get_bool(s, "unlock_campaigns", &g_set.unlock_campaigns);
    json_get_int(s, "music_mode", &g_set.music_mode);
    json_get_int(s, "notify_sound", &g_set.notify_sound);       // docs/427
    json_get_int(s, "notify_volume", &g_set.notify_volume);
    json_get_bool(s, "remember_volumes", &g_set.remember_volumes);   // SG-0112
    json_get_int(s, "music_volume", &g_set.music_volume);
    json_get_int(s, "menu_style", &g_set.menu_style);   // docs/493
    if (g_set.menu_style < 0 || g_set.menu_style > 1) g_set.menu_style = 1;
    json_get_int(s, "sfx_volume", &g_set.sfx_volume);
    if (g_set.music_volume > 127) g_set.music_volume = 127;
    if (g_set.sfx_volume > 127) g_set.sfx_volume = 127;
    g_set.notify_sound = std::max(0, std::min(8, g_set.notify_sound));
    g_set.notify_volume = std::max(0, std::min(100, g_set.notify_volume));
    json_get_int(s, "cunit_volume", &g_set.cunit_volume);   // BR-0047
    json_get_bool(s, "own_research_sound", &g_set.own_research_sound);   // BR-0067
    json_get_bool(s, "hide_fogged_specials", &g_set.hide_fogged_specials);   // BR-0063
    json_get_bool(s, "fixed_window", &g_set.fixed_window);       // SG-0130
    json_get_int(s, "fixed_window_w", &g_set.fixed_window_w);
    json_get_int(s, "fixed_window_h", &g_set.fixed_window_h);
    json_get_bool(s, "big_sprite_pool", &g_set.big_sprite_pool);             // docs/479
    json_get_bool(s, "native_logic", &g_set.native_logic);                   // docs/479
    json_get_bool(s, "faster_cpu", &g_set.faster_cpu);                       // docs/484
    g_set.cunit_volume = std::max(0, std::min(200, g_set.cunit_volume));
    // A file written before this key existed keeps the default (off).
    json_get_int(s, "criminal_leader_name", &g_set.criminal_leader_name);
    json_get_int(s, "plantation_name", &g_set.plantation_name);     // docs/392
    json_get_int(s, "rename_claw_tank", &g_set.rename_claw_tank);   // docs/425
    json_get_int(s, "rename_gemma", &g_set.rename_gemma);
    json_get_int(s, "rename_broadside", &g_set.rename_broadside);
    json_get_int(s, "rename_assault_ship", &g_set.rename_assault_ship);
    json_get_int(s, "rename_attack_ship", &g_set.rename_attack_ship);
    json_get_int(s, "rename_earth_transport", &g_set.rename_earth_transport);
    json_get_int(s, "rename_alien_transport", &g_set.rename_alien_transport);
    json_get_int(s, "rename_starfighter", &g_set.rename_starfighter);
    json_get_int(s, "rename_starship1", &g_set.rename_starship1);
    json_get_int(s, "rename_pirate_buildings", &g_set.rename_pirate_buildings);   // SG-0021
    json_get_int(s, "rename_bounty", &g_set.rename_bounty);
    json_get_int(s, "default_opponent", &g_set.default_opponent);   // docs/392
    json_get_bool(s, "extra_opponents", &g_set.extra_opponents);     // docs/384
    json_get_bool(s, "wheel_zoom", &g_set.wheel_zoom);
    json_get_str(s, "custom_names", g_set.custom_names, sizeof g_set.custom_names);   // SG-0128
    json_get_bool(s, "lobby_map_fix", &g_set.lobby_map_fix);
    json_get_bool(s, "lobby_server_label", &g_set.lobby_server_label);
    json_get_bool(s, "mod_maps", &g_set.mod_maps);
    json_get_str(s, "master_host", g_set.master_host, sizeof g_set.master_host);
    json_get_str(s, "unit_author", g_set.unit_author, sizeof g_set.unit_author);   // SG-0118
    lb_unitlab_set_author(g_set.unit_author);
    json_get_bool(s, "master_both", &g_set.master_both);     // docs/419
    json_get_bool(s, "master_choice", &g_set.master_choice); // docs/424
    json_get_bool(s, "master_https", &g_set.master_https);   // docs/419
    json_get_bool(s, "match_picture", &g_set.match_picture);   // docs/428
    json_get_bool(s, "match_picture_tint", &g_set.match_picture_tint);   // SG-0055
    json_get_bool(s, "scores_opt_out", &g_set.scores_opt_out);   // SG-0018
    json_get_str(s, "player_id", g_set.player_id, sizeof g_set.player_id);   // docs/443
    json_get_bool(s, "record_sessions", &g_set.record_sessions);
    json_get_bool(s, "discord_status", &g_set.discord_status);   // docs/430
    json_get_bool(s, "discord_hero", &g_set.discord_hero);
    json_get_bool(s, "discord_invites", &g_set.discord_invites);   // docs/466
    json_get_bool(s, "update_check", &g_set.update_check);
    json_get_bool(s, "auto_update", &g_set.auto_update);   // docs/435
    json_get_bool(s, "fetch_maps", &g_set.fetch_maps);       // docs/420
    json_get_bool(s, "auto_rejoin", &g_set.auto_rejoin);
    json_get_bool(s, "fast_link", &g_set.fast_link);         // docs/423
    json_get_int(s, "master_port", &g_set.master_port);
    // docs/394: a file that still holds the OLD default (the local Python
    // server, which every build wrote before there was a public one) moves to
    // the public server. Anything else was typed by a person and is kept.
    if (std::strcmp(g_set.master_host, "127.0.0.1") == 0 &&
        g_set.master_port == 28555) {
        std::snprintf(g_set.master_host, sizeof g_set.master_host, "%s",
                      "lbserver.viosarcade.xyz");
        g_set.master_port = 80;
    }
    // docs/424: Both became the default. A file nobody chose a server in,
    // still on the default server, follows it; a person's choice is kept.
    if (!g_set.master_choice && g_set.master_port == 80 &&
        std::strcmp(g_set.master_host, "lbserver.viosarcade.xyz") == 0)
        g_set.master_both = true;
    json_get_str(s, "player_name", g_set.player_name, sizeof g_set.player_name);
    {   // docs/404
        static char bal[32768];
        bal[0] = 0;
        json_get_str(s, "balance_custom", bal, sizeof bal);
        // TEST AID: LB_BALANCE_CUSTOM="rec:field=value,..." sets them instead,
        // without writing the player's settings.json from a harness.
        if (const char* t = std::getenv("LB_BALANCE_CUSTOM"))
            std::snprintf(bal, sizeof bal, "%s", t);
        lb_balance_custom_parse(bal);
    }
    // A file written before these keys existed keeps the defaults (all on).
    json_get_bool(s, "name_from_save", &g_set.name_from_save);
    json_get_bool(s, "skip_intro", &g_set.skip_intro);   // SG-0016
    json_get_bool(s, "auto_advertise", &g_set.auto_advertise);
    json_get_bool(s, "auto_browse", &g_set.auto_browse);
    json_get_int(s, "news_seen", &g_set.news_seen);   // SG-0151
    json_get_bool(s, "upnp", &g_set.upnp);   // docs/405, default on
    json_get_bool(s, "direct_play", &g_set.direct_play);   // docs/501
    json_get_str(s, "direct_peer", g_set.direct_peer, sizeof g_set.direct_peer);

    // Clamp anything a hand-edited file could put out of range.
    if (g_ui_scale < 0.75f || g_ui_scale > 3.0f) g_ui_scale = 1.0f;
    if (g_set.balance_patch < 0 || g_set.balance_patch > lb_balance_pack_count())
        g_set.balance_patch = 0;
    if (g_set.criminal_leader_name < 0 || g_set.criminal_leader_name > 2)
        g_set.criminal_leader_name = 0;
    if (g_set.plantation_name < 0 || g_set.plantation_name > 2)
        g_set.plantation_name = 0;
    if (g_set.rename_claw_tank < 0 || g_set.rename_claw_tank > 1)
        g_set.rename_claw_tank = 0;
    if (g_set.rename_gemma < 0 || g_set.rename_gemma > 1) g_set.rename_gemma = 0;
    if (g_set.rename_broadside < 0 || g_set.rename_broadside > 1)
        g_set.rename_broadside = 0;
    if (g_set.rename_assault_ship < 0 || g_set.rename_assault_ship > 1) g_set.rename_assault_ship = 0;
    if (g_set.rename_attack_ship < 0 || g_set.rename_attack_ship > 1) g_set.rename_attack_ship = 0;
    if (g_set.rename_earth_transport < 0 || g_set.rename_earth_transport > 1) g_set.rename_earth_transport = 0;
    if (g_set.rename_alien_transport < 0 || g_set.rename_alien_transport > 1) g_set.rename_alien_transport = 0;
    if (g_set.rename_starfighter < 0 || g_set.rename_starfighter > 1) g_set.rename_starfighter = 0;
    if (g_set.rename_starship1 < 0 || g_set.rename_starship1 > 1) g_set.rename_starship1 = 0;
    if (g_set.rename_pirate_buildings < 0 || g_set.rename_pirate_buildings > 1)
        g_set.rename_pirate_buildings = 0;
    if (g_set.rename_bounty < 0 || g_set.rename_bounty > 1) g_set.rename_bounty = 0;
    if (g_set.default_opponent < 0 || g_set.default_opponent > 7)
        g_set.default_opponent = 1;
    std::fprintf(stderr, "[lb_settings] loaded %s\n", path.c_str());
}


// ---------------------------------------------------------------------------

// Hover text for the control just emitted.
//
// THE SHIPWRIGHT PATTERN, after the brief hover text of Shipwright's ImGui
// options: a terse label on screen; the explanation only when the pointer asks
// for it.
//
// The rule applied throughout this file: AT MOST THREE LINES in a tooltip, and
// nothing on screen but the control's own name. Everything longer than that is
// design rationale -- why an address was chosen, which doc proved it, what was
// tried and failed -- and it belongs in a code comment or a docs/ entry where
// it is read once by whoever changes the code, not printed at the player every
// time they open a tab.
// The menu search's jump (draw_menu_search): the setting it found is outlined
// for a moment and scrolled into view. help() follows almost every setting, so
// it is where the widget just drawn can be compared with the one wanted.
const char* g_search_focus = nullptr;
int g_search_focus_frames = 0;
bool g_search_scroll = false;

void help(const char* text) {
    if (g_search_focus_frames > 0 && g_search_focus && ImGui::GetItemID() == ImGui::GetID(g_search_focus)) {
        const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
        if (g_search_scroll) {
            ImGui::SetScrollHereY(0.35f);
            g_search_scroll = false;
        }
        const int alpha = std::min(255, g_search_focus_frames * 4);   // fades over the last second
        ImGui::GetWindowDrawList()->AddRect(ImVec2(a.x - 5.0f, a.y - 3.0f), ImVec2(b.x + 5.0f, b.y + 3.0f),
                                            IM_COL32(255, 210, 60, alpha), 4.0f, 0, 3.0f);
    }
    ImGui::SetItemTooltip("%s", text);
}

// KEEP A PANEL INSIDE THE WINDOW.
//
// imgui restores each window's position and size from imgui.ini, and those were
// saved against whatever the application window was at the time. Shrink it --
// which this port positively encourages, the entire adaptive-size feature is
// about resizing -- and a panel remembered from a bigger one hangs off the
// right edge. Captured in exp-mapfix/overlay.png: the tab bar ended in "Mus"
// and every slider label was past the edge, which reads as a truncated UI
// rather than as a stranded window, and sent one fix at the sliders instead.
//
// Call immediately after Begin(). Size is clamped to the viewport first, then
// the position is pulled back, so the whole panel stays reachable.
void keep_on_screen() {
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float mx = vp->WorkSize.x - 8.0f;
    const float my = vp->WorkSize.y - 8.0f;
    ImVec2 s = ImGui::GetWindowSize();
    if ((mx > 0.0f && s.x > mx) || (my > 0.0f && s.y > my)) {
        if (mx > 0.0f && s.x > mx) s.x = mx;
        if (my > 0.0f && s.y > my) s.y = my;
        ImGui::SetWindowSize(s);
    }
    ImVec2 p = ImGui::GetWindowPos();
    const float x1 = vp->WorkPos.x + vp->WorkSize.x;
    const float y1 = vp->WorkPos.y + vp->WorkSize.y;
    if (p.x + s.x > x1) p.x = x1 - s.x;
    if (p.y + s.y > y1) p.y = y1 - s.y;
    if (p.x < vp->WorkPos.x) p.x = vp->WorkPos.x;
    if (p.y < vp->WorkPos.y) p.y = vp->WorkPos.y;
    ImGui::SetWindowPos(p);
}

// A slider that stops short of the panel edge, so its right-hand label fits.
void slider_width() {
    const float avail = ImGui::GetContentRegionAvail().x;
    float w = avail - 120.0f;
    if (w < avail * 0.45f) w = avail * 0.45f;
    ImGui::SetNextItemWidth(w);
}

void badge(Status s) {
    if (s == WIRED) return;
    ImGui::SameLine();
    if (s == READ) {
        ImGui::TextColored(ImVec4(0.95f, 0.75f, 0.25f, 1.0f), "[read, not wired]");
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Found in the ROM, but this control does\n"
                              "not affect the game yet.");
    } else if (s == UNSEEN) {
        ImGui::TextColored(ImVec4(0.55f, 0.80f, 0.95f, 1.0f),
                           "[wired, not yet seen firing]");
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Hooked up but never seen working: the tests\n"
                              "can't set up the situation. Untested, not broken.");
    } else {
        // BLOCKED, and the only state left: WIRED returned above and the enum
        // has four members. The trailing branch that used to be here drew
        // "[unread]" for a state that no longer exists -- see the note at the
        // top of the file -- so it could not be reached and is removed with it.
        ImGui::TextColored(ImVec4(0.70f, 0.55f, 0.95f, 1.0f), "[blocked]");
        if (ImGui::IsItemHovered())
            // The old text here said the recompiler never dispatches to
            // gameplay addresses, citing docs/143. That diagnosis is RETRACTED
            // in the tree (lb_patches.cpp, beside kOverrideTable): there are no
            // direct lifted-to-lifted calls at all, every transfer goes through
            // runtime_dispatch, and those addresses were always reachable -- the
            // feature was dead because kOverrideTable was unsorted and broke the
            // binary search, which is fixed and now held by a static_assert.
            // Saying otherwise in the UI repeated a wrong conclusion at the
            // player.
            ImGui::SetTooltip(
                "Understood, but the port can't hook it yet.");
    }
}

// ── Rebindable keyboard input ──────────────────────────────────────────────
//
// frontend.cpp's key_bit() is a twelve-case switch from SDL scancode to DS key
// bit. This table replaces it wholesale rather than being consulted first: a
// partial override would leave the shipped key working alongside the new one,
// so rebinding A from Z to J would give TWO keys that press A.
//
// The defaults below are exactly that switch, which is the reference for what
// "unbound back to normal" means.
struct KeyAction {
    const char* name;
    const char* id;          // stable key for the settings file
    uint16_t bit;
    int default_scancode;
    int default_pad;         // SDL_GameControllerButton
};
const KeyAction kActions[] = {
    {"A",      "a",      1u << 0,  SDL_SCANCODE_Z,         SDL_CONTROLLER_BUTTON_A},
    {"B",      "b",      1u << 1,  SDL_SCANCODE_X,         SDL_CONTROLLER_BUTTON_B},
    // docs/396: X, Y and R moved off S, A and W, which are the camera's
    // W/A/S/D aliases for the D-pad (lb_binding_key_bit).
    {"X",      "x",      1u << 10, SDL_SCANCODE_C,         SDL_CONTROLLER_BUTTON_X},
    {"Y",      "y",      1u << 11, SDL_SCANCODE_V,         SDL_CONTROLLER_BUTTON_Y},
    {"L",      "l",      1u << 9,  SDL_SCANCODE_Q,         SDL_CONTROLLER_BUTTON_LEFTSHOULDER},
    {"R",      "r",      1u << 8,  SDL_SCANCODE_E,         SDL_CONTROLLER_BUTTON_RIGHTSHOULDER},
    {"Start",  "start",  1u << 3,  SDL_SCANCODE_RETURN,    SDL_CONTROLLER_BUTTON_START},
    {"Select", "select", 1u << 2,  SDL_SCANCODE_BACKSPACE, SDL_CONTROLLER_BUTTON_BACK},
    {"Up",     "up",     1u << 6,  SDL_SCANCODE_UP,        SDL_CONTROLLER_BUTTON_DPAD_UP},
    {"Down",   "down",   1u << 7,  SDL_SCANCODE_DOWN,      SDL_CONTROLLER_BUTTON_DPAD_DOWN},
    {"Left",   "left",   1u << 5,  SDL_SCANCODE_LEFT,      SDL_CONTROLLER_BUTTON_DPAD_LEFT},
    {"Right",  "right",  1u << 4,  SDL_SCANCODE_RIGHT,     SDL_CONTROLLER_BUTTON_DPAD_RIGHT},
};
constexpr int kActionCount = (int)(sizeof(kActions) / sizeof(kActions[0]));

int g_binding[kActionCount];
int g_pad_binding[kActionCount];
bool g_bindings_ready = false;
int g_rebinding = -1;        // action waiting for a KEY, or -1
int g_rebinding_pad = -1;    // action waiting for a PAD BUTTON, or -1
bool g_rebinding_chat = false;   // docs/415: the chat key waits for a key
bool g_rebinding_swap = false;   // SG-0012: the swap key waits for a key
// docs/506: Jaime A. Vives' controls (the "Jaime A. Vives' controls" list).
enum V2Act {
    kV2Hero, kV2Mute, kV2Stop, kV2Attack, kV2Unload, kV2SelHero, kV2SelBuilder, kV2SelArmy,
    kV2Set1, kV2Set2, kV2Set3, kV2Rec1, kV2Rec2, kV2Rec3, kV2Pan, kV2Send, kV2N
};
const char* const kV2Names[kV2N] = {
    "Camera to your hero", "Music on and off", "Stop", "Attack", "Unload one unit",
    "Select your hero", "Select the next builder", "Select your army",
    "Store control group 1", "Store control group 2", "Store control group 3",
    "Select control group 1", "Select control group 2", "Select control group 3",
    "Pan the camera (hold and drag)", "Send the selection (click a minimap)"};
const char* const kV2Help[kV2N] = {
    "The camera to your hero, by the game's own minimap tap.",
    "The music off, and on again. Only your speakers hear it; the game's volume\nis not changed. Works in menus too.",
    "Presses the blue menu's Stop (opening the menu first).",
    "Presses the blue menu's Attack (opening the menu first); then click the target.",
    "Unloads one unit from the selected transport (its own unload button).",
    "Selects your hero and brings the camera to it.",
    "Selects your next builder and brings the camera to it.",
    "Selects every unit that moves but builders, and brings the camera to them.",
    "Stores the selection as control group 1.", "Stores the selection as control group 2.",
    "Stores the selection as control group 3.",
    "Selects control group 1 again.", "Selects control group 2 again.", "Selects control group 3 again.",
    "Hold it and drag the mouse: the camera moves, as if the DS d-pad were held.",
    "Click a spot on a minimap with it: the selection goes there."};
int g_rebinding_v2 = -1;         // docs/506: the action waiting for a key, or -1
int g_rebinding_v2_mouse = -1;   // docs/506: the action waiting for a mouse button
constexpr int kV2Ctrl = 1 << 16, kV2Shift = 1 << 17, kV2Alt = 1 << 18;
const char* v2_key_name(int v, char* buf, size_t cap) {
    if (!(v & 0xFFFF)) return "(none)";
    std::snprintf(buf, cap, "%s%s%s%s", (v & kV2Ctrl) ? "Ctrl+" : "", (v & kV2Shift) ? "Shift+" : "",
                  (v & kV2Alt) ? "Alt+" : "", SDL_GetScancodeName((SDL_Scancode)(v & 0xFFFF)));
    return buf;
}
// His layout. A key or button it takes leaves the shortcut it was on.
void v2_jaime_keys() {
    static const int keys[kV2N] = {SDL_SCANCODE_SPACE, SDL_SCANCODE_M, SDL_SCANCODE_H, SDL_SCANCODE_X,
                                   SDL_SCANCODE_U, SDL_SCANCODE_E, SDL_SCANCODE_B, SDL_SCANCODE_Q,
                                   kV2Ctrl | SDL_SCANCODE_1, kV2Ctrl | SDL_SCANCODE_2, kV2Ctrl | SDL_SCANCODE_3,
                                   SDL_SCANCODE_F1, SDL_SCANCODE_F2, SDL_SCANCODE_F3, 0, 0};
    static const int mouse[kV2N] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, SDL_BUTTON_MIDDLE, SDL_BUTTON_RIGHT};
    for (int i = 0; i < kV2N; ++i) {
        g_set.v2_key[i] = keys[i];
        g_set.v2_mouse[i] = mouse[i];
        for (int j = 0; j < 12; ++j) {
            if (keys[i] && g_set.quick_bind[j] == keys[i]) g_set.quick_bind[j] = 0;
            if (mouse[i] && g_set.quick_mouse[j] == mouse[i]) g_set.quick_mouse[j] = 0;
        }
    }
}

int g_rebinding_quick = -1;      // SG-0049: the shortcut waiting for a key, or -1
int g_rebinding_quick_mouse = -1;   // SG-0074: the shortcut waiting for a mouse button
const char* mouse_button_name(int b) {
    switch (b) {
        case SDL_BUTTON_MIDDLE: return "Middle click";
        case SDL_BUTTON_RIGHT: return "Right click";
        case SDL_BUTTON_X1: return "Mouse 4";
        case SDL_BUTTON_X2: return "Mouse 5";
        default: return "(no mouse)";
    }
}
std::atomic<int> g_screens_swapped{0};   // SG-0012: this session's swap state
bool g_chat_eat_text = false;    // docs/415: swallow the opening key's text

void settings_load();

void bindings_init_once() {
    if (g_bindings_ready) return;
    for (int i = 0; i < kActionCount; ++i) {
        g_binding[i] = kActions[i].default_scancode;
        g_pad_binding[i] = kActions[i].default_pad;
    }
    g_bindings_ready = true;
    settings_load();         // a saved file overrides the defaults
    // docs/396: a file saved with the OLD defaults for X, Y and R (S, A, W)
    // moves to the new ones, so W/A/S/D become the camera keys there too. A
    // binding the player chose themselves is anything else, and is kept.
    int ix = -1, iy = -1, ir = -1;
    for (int i = 0; i < kActionCount; ++i) {
        if (kActions[i].bit == (1u << 10)) ix = i;
        if (kActions[i].bit == (1u << 11)) iy = i;
        if (kActions[i].bit == (1u << 8)) ir = i;
    }
    if (ix >= 0 && iy >= 0 && ir >= 0 && g_binding[ix] == SDL_SCANCODE_S &&
        g_binding[iy] == SDL_SCANCODE_A && g_binding[ir] == SDL_SCANCODE_W) {
        g_binding[ix] = kActions[ix].default_scancode;
        g_binding[iy] = kActions[iy].default_scancode;
        g_binding[ir] = kActions[ir].default_scancode;
        std::fprintf(stderr, "[lb_overlay] bindings: X/Y/R moved from S/A/W to "
                             "C/V/E; W/A/S/D now move the camera\n");
    }
}

// ── Settings persistence ───────────────────────────────────────────────────
//
// A plain key=value file beside the executable. Deliberately not TOML or JSON:
// the runner already parses one TOML file for the title config, and adding a
// parser to store thirty scalars would be more machinery than the job needs.
//
// UNKNOWN KEYS ARE IGNORED and missing ones keep their default, so an older or
// newer file never prevents the port from starting. Bindings are stored by a
// stable id rather than by index, so reordering kActions cannot silently
// reassign somebody's controls.
const char* kSettingsFile = "lb_settings.ini";

// TWO FILES USED TO STORE OVERLAPPING SUBSETS OF THE SAME SETTINGS, and that
// is a bug waiting rather than a redundancy.
//
// `settings.json` beside the executable is written automatically whenever
// g_set changes, and read at overlay init. This .ini was written only when the
// "Save settings" button was pressed, and read at bindings init -- so it was
// usually STALE, and whichever of the two loads ran second decided what the
// player got. The subsets were not equal either: the .ini had the key and pad
// bindings, which the JSON does not, and the JSON had the cheats, unlocks and
// scales, which the .ini did not.
//
// So the .ini keeps the one thing it uniquely owns -- the bindings -- and
// everything else has exactly one home. Existing files still load: the reader
// ignores keys it no longer recognises, which was already its documented
// behaviour, so a settings line left over from the old format is simply
// dropped rather than being allowed to overwrite the JSON's newer value.
void settings_save() {
    std::FILE* fh = std::fopen(kSettingsFile, "w");
    if (!fh) return;
    std::fprintf(fh, "# LEGO Battles port key and controller bindings.\n");
    std::fprintf(fh, "# Every OTHER setting lives in settings.json beside the "
                     "executable, which is written automatically.\n");
    for (int i = 0; i < kActionCount; ++i) {
        std::fprintf(fh, "key_%s=%d\n", kActions[i].id, g_binding[i]);
        std::fprintf(fh, "pad_%s=%d\n", kActions[i].id, g_pad_binding[i]);
    }
    std::fclose(fh);
    // SAY SO. A save button that writes in silence is indistinguishable from
    // one that failed to open the file, which is exactly the report this panel
    // should never provoke.
    std::fprintf(stderr, "[lb_overlay] bindings saved to %s\n", kSettingsFile);
}

void settings_load() {
    std::FILE* fh = std::fopen(kSettingsFile, "r");
    if (!fh) return;
    char line[512];
    while (std::fgets(line, (int)sizeof(line), fh)) {
        if (line[0] == '#' || line[0] == '\n') continue;
        char* eq = std::strchr(line, '=');
        if (!eq) continue;
        *eq = '\0';
        char* value = eq + 1;
        // strip the newline rather than storing it in a name
        for (char* p = value; *p; ++p)
            if (*p == '\n' || *p == '\r') { *p = '\0'; break; }

        const char* key = line;
        // BINDINGS ONLY. See the note on settings_save: every other key that
        // used to live here now has its single home in settings.json, and an
        // old file's leftover lines are ignored rather than being allowed to
        // overwrite a newer value from there.
        if (!std::strncmp(key, "key_", 4) || !std::strncmp(key, "pad_", 4)) {
            const bool pad = (key[0] == 'p');
            for (int i = 0; i < kActionCount; ++i)
                if (!std::strcmp(key + 4, kActions[i].id)) {
                    (pad ? g_pad_binding : g_binding)[i] = std::atoi(value);
                    break;
                }
        }
    }
    std::fclose(fh);
    std::fprintf(stderr, "[lb_overlay] bindings loaded from %s\n",
                 kSettingsFile);
}

// BR-0011 / BR-0015: while joined, the host's hotwire, build-limit, cheat and
// attack/healing settings are in force; the widgets show them and are locked.
LbHostSettings g_hs;
bool host_locked() { return lb_rules_host_settings(&g_hs) >= 0; }
void host_lock_begin(bool l) { if (l) ImGui::BeginDisabled(); }
void host_lock_end(bool l) { if (l) ImGui::EndDisabled(); }
void host_lock_note(bool l) {
    if (l) {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextDisabled("The host's setting applies in its lobby and match. Yours returns when you leave.");
        ImGui::PopTextWrapPos();
    }
}

void host_note() {
    ImGui::TextDisabled("Online, the host decides.");
    ImGui::Separator();
}

// OPEN A CHOSEN TAB, so a run can photograph one without clicking at it.
//
// `LB_PANEL_TAB=Enhancements` (any tab's exact label) selects that tab on the
// first frame the panel is drawn. It exists because photographing a tab was
// otherwise a guessing game and the guessing was silently losing:
// tools/lb_exp.py's --overlay walked a CAPTURED mouse by a relative delta,
// which never reached imgui at all, and the resulting screenshot was simply of
// whichever tab was already open. `exp-savetab2/overlay-tab.png` -- from the
// run named after the Saves tab -- shows the Display tab.
//
// Switching that to the absolute `action="click"` the debug server already
// offers did reach imgui, and immediately proved how fragile aiming is: the
// first corrected click landed on the "DS Vanilla" radio instead of the tab
// row and turned Enhanced OFF, which `settings.json` then persisted. A stray
// click silently disabling the feature under test is exactly the sort of thing
// that invalidates later runs without anyone noticing.
//
// Naming the tab removes the aiming problem entirely.
// docs/396: the menu draws one section at a time (draw_panels), and names it
// here while it does; then a "tab" is simply that section's controls.
const char* g_menu_id = nullptr;

bool tab_begin(const char* label) {
    if (g_menu_id) return std::strcmp(g_menu_id, label) == 0;
    static const char* want = nullptr;
    static bool resolved = false, applied = false;
    if (!resolved) { want = std::getenv("LB_PANEL_TAB"); resolved = true; }
    ImGuiTabItemFlags flags = 0;
    if (want && !applied && std::strcmp(want, label) == 0) {
        flags = ImGuiTabItemFlags_SetSelected;
        applied = true;                 // first frame only, or it cannot be left
    }
    return ImGui::BeginTabItem(label, nullptr, flags);
}

// docs/396: the other half -- a menu section has no tab item to end.
void tab_end() {
    if (!g_menu_id) ImGui::EndTabItem();
}

// docs/427: one or two plain lines at the top of a page: what it does, how to
// use it, and whether it reaches online play or stays on this machine.
void guide(const char* text) {
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    ImGui::TextWrapped("%s", text);
    ImGui::PopStyleColor();
    ImGui::Spacing();
}

void tab_display() {
    if (!tab_begin("Display")) return;

    int mode = g_set.enhanced ? 0 : 1;
    ImGui::RadioButton("Enhanced", &mode, 0);
    ImGui::SameLine();
    ImGui::RadioButton("DS Vanilla", &mode, 1);
    g_set.enhanced = (mode == 0);
    // ONE TOGGLE, deliberately. Adaptive window size is a single feature even
    // though several things have to be right for it to work, and splitting it
    // into a row of checkboxes made the parts look optional when they are not.
    // The one thing kept separate is HUD scale, below: how big you want the
    // buttons is a preference, not part of getting the window size right.
    //
    // The two captions this replaced said the field fills the window at its
    // own aspect and named the 1024x512 ceiling. Both are now on the
    // Magnification tooltip, beside the slider that actually decides them.
    badge(WIRED);

    // SG-0130: a fixed window size, with presets and a custom entry.
    {
        ImGui::Checkbox("Fixed Window Size", &g_set.fixed_window);
        help("Keeps the game window at the size chosen here, and stops it\n"
             "being resized by dragging its edges. Off, the window resizes\n"
             "freely, as before. Enhanced fills whatever size it is.");
        ImGui::BeginDisabled(!g_set.fixed_window);
        static const int kSizes[][2] = {{768, 576},   {1024, 768},  {1280, 720},  {1366, 768},
                                        {1600, 900},  {1920, 1080}, {2560, 1080}, {2560, 1440},
                                        {3440, 1440}, {3840, 2160}};
        char cur[32];
        std::snprintf(cur, sizeof cur, "%d x %d", g_set.fixed_window_w, g_set.fixed_window_h);
        ImGui::SetNextItemWidth(160.0f * g_ui_scale);
        if (ImGui::BeginCombo("Preset##fixedwin", cur)) {
            for (const auto& s : kSizes) {
                char item[48];
                std::snprintf(item, sizeof item, "%d x %d%s", s[0], s[1],
                              s[0] == 768 ? " (DS x3)" : s[0] == 1024 ? " (DS x4)" : "");
                if (ImGui::Selectable(item, s[0] == g_set.fixed_window_w && s[1] == g_set.fixed_window_h)) {
                    g_set.fixed_window_w = s[0];
                    g_set.fixed_window_h = s[1];
                }
            }
            ImGui::EndCombo();
        }
        static int cw = 0, ch = 0;
        if (cw == 0) { cw = g_set.fixed_window_w; ch = g_set.fixed_window_h; }
        ImGui::SetNextItemWidth(90.0f * g_ui_scale);
        ImGui::InputInt("##fixedw", &cw, 0, 0);
        ImGui::SameLine();
        ImGui::TextUnformatted("x");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(90.0f * g_ui_scale);
        ImGui::InputInt("##fixedh", &ch, 0, 0);
        ImGui::SameLine();
        if (ImGui::Button("Use Custom Size")) {
            g_set.fixed_window_w = std::clamp(cw, 256, 7680);
            g_set.fixed_window_h = std::clamp(ch, 192, 4320);
            cw = g_set.fixed_window_w;
            ch = g_set.fixed_window_h;
        }
        help("Any width and height, at least 256 x 192 (the DS screen).");
        ImGui::EndDisabled();
        badge(WIRED);
    }

    // docs/506: VISUALS 2.0. Every part of it is listed in v2_parts(); the
    // choice shown is 1.0 when all are off, 2.0 when all are on.
    {
        bool* parts[] = {&g_set.v2_movie_theatre, &g_set.v2_movie_upscale, &g_set.v2_fireworks,
                         &g_set.v2_spell_shake, &g_set.v2_hud_bar, &g_set.v2_hud_minimap,
                         &g_set.v2_hud_card};
        int on = 0;
        for (bool* b : parts) on += *b ? 1 : 0;
        const int n = (int)(sizeof parts / sizeof parts[0]);
        ImGui::TextUnformatted("Visuals");
        ImGui::SameLine();
        if (ImGui::RadioButton("Visuals 1.0", on == 0))
            for (bool* b : parts) *b = false;
        ImGui::SameLine();
        if (ImGui::RadioButton("Visuals 2.0", on == n))
            for (bool* b : parts) *b = true;
        if (on > 0 && on < n) {
            ImGui::SameLine();
            ImGui::TextDisabled("(a mix)");
        }
        help("Visuals 1.0: the port's look as it has been.\n"
             "Visuals 2.0: presentation improvements by Jaime A. Vives, adapted\n"
             "from his own LEGO Battles PC port. Every part can be switched on\n"
             "or off by itself below. Only you see them; online and replays are\n"
             "not affected.");
        badge(WIRED);
        ImGui::TextDisabled("Visuals 2.0 by Jaime A. Vives");
        if (ImGui::TreeNode("Visuals 2.0 parts")) {
            ImGui::Checkbox("Cutscene Theatre", &g_set.v2_movie_theatre);
            help("The story films fill the main window instead of the small Top\n"
                 "Screen panel, with their pause, play and skip buttons in a strip\n"
                 "below. Needs Enhanced mode.");
            badge(WIRED);
            ImGui::BeginDisabled(!g_set.v2_movie_theatre);
            ImGui::Checkbox("Cutscene Upscaling", &g_set.v2_movie_upscale);
            help("Cleans up the films' block noise and doubles their resolution\n"
                 "with Anime4K (by bloc97, MIT licence), as Jaime A. Vives' port\n"
                 "does. Runs on a spare core while a film plays. Needs Cutscene\n"
                 "Theatre.");
            ImGui::EndDisabled();
            badge(WIRED);
            ImGui::Checkbox("Victory Fireworks", &g_set.v2_fireworks);
            help("Fireworks go off over the battlefield when you win a battle.");
            badge(WIRED);
            ImGui::Checkbox("Spell Screen Shake", &g_set.v2_spell_shake);
            help("The screen shakes briefly for Fireball, Artillery and Space Laser.\n"
                 "(Earthquake already shakes it on the DS, so it is left as it is.)\n"
                 "Needs Enhanced mode.");
            badge(WIRED);
            ImGui::Checkbox("HUD: Resource Bar", &g_set.v2_hud_bar);
            help("Jaime's studded bar along the top of the window in battle: bricks,\n"
                 "minifigures and the third count with their spinning icons, and the\n"
                 "battle's time. Needs Enhanced mode.");
            badge(WIRED);
            ImGui::Checkbox("HUD: Minimap Panel", &g_set.v2_hud_minimap);
            help("The minimap in a studded frame, bottom-left. Click it to move the\n"
                 "camera; drag its frame to move the panel. Needs Enhanced mode.");
            badge(WIRED);
            ImGui::Checkbox("HUD: Selection Card", &g_set.v2_hud_card);
            help("The selected unit's card, top-right: its name, portrait and health,\n"
                 "and the build costs or queue when there are some. Click it as you\n"
                 "would the Top Screen; drag its frame to move it. With the Minimap\n"
                 "Panel also on, these replace the Top Screen panel in battle.\n"
                 "Needs Enhanced mode.");
            badge(WIRED);
            if (ImGui::SmallButton("Reset HUD panel positions")) {
                g_set.v2_mm_x = g_set.v2_mm_y = g_set.v2_card_x = g_set.v2_card_y = -1;
            }
            help("Puts the minimap panel and the selection card back where Jaime's\n"
                 "port has them.");
            ImGui::TreePop();
        }
    }

    // docs/411: the 3D models (ships, siege, specials) without the outline
    // and with smoothed edges. Off is the game's own look.
    ImGui::Checkbox("Smooth 3D Models", &g_set.smooth_models);
    help("Draws ships, siege and special units with smooth edges and no\n"
         "dark outline. Only you see it.");
    badge(WIRED);
    // BR-0063 (docs/477): the cartridge draws a transport or siege unit when
    // any corner of its model's box is in sight, so one standing in the fog
    // shows through it.
    ImGui::Checkbox("Hide Enemy Specials in Fog", &g_set.hide_fogged_specials);
    help("The game draws another army's ships, siege and special units when any\n"
         "part of the model is near ground you can see, so they show through the\n"
         "fog. On, one is drawn only when the ground it stands on is in sight,\n"
         "as for every other unit. Off, as on the DS. Only you see it.");
    badge(WIRED);
    // docs/479: the DS has 33 unit sprite slots; a big match can want more.
    ImGui::Checkbox("Larger Sprite Pool", &g_set.big_sprite_pool);
    help("The DS has room for 33 unit sprite sheets. With three armies, creatures\n"
         "or custom units a match can need more, and the game then drew the units\n"
         "that did not fit with another unit's sprites. On, every sheet gets a slot\n"
         "of its own, and 3D units (transports, specials) get 24 model slots\n"
         "instead of 12, so none is drawn invisible in a three-army match.\n"
         "Off, as on the DS: the armies share the sheets they have in\n"
         "common. Takes effect at the next battle. Only you see it.");
    badge(WIRED);

    // docs/434 (BR-0003): the 3D layer drawn at a higher resolution, so the
    // models are sharp when the picture is shown larger than the game draws it.
    {
        const char* res[] = {"Native", "2x", "3x", "4x"};
        slider_width();
        ImGui::Combo("3D resolution", &g_set.res3d, res, IM_ARRAYSIZE(res));
        help("Draws the 3D models (ships, siege, specials) at a higher\n"
             "resolution so they stay sharp in a large window.\n"
             "2x is free; higher costs speed. Needs Enhanced mode. Only you see it.");
        badge(WIRED);
    }

    ImGui::Spacing();
    // LEAVE ROOM FOR THE LABEL. imgui puts a slider's label to its RIGHT and
    // does not shrink the slider to fit it, so at the panel's default width
    // these read "Magnific" and "HUD scal" -- captured in exp-mapviewer's
    // overlay.png. Naming a width that stops short of the edge is what makes
    // the label legible.
    slider_width();
    ImGui::SliderFloat("UI scale", &g_ui_scale, 0.75f, 3.0f, "%.2fx");
    help("Size of this panel.");
    // THE ONE MUTATING CONTROL IN THE PANEL WITH NO badge() CALL, on purpose.
    // The badge vocabulary is about whether a control reaches the SIMULATION,
    // and this one is not trying to: it scales the settings panel itself.
    // Badging it WIRED would draw nothing (badge returns early for WIRED) but
    // would assert it belongs to the same audit as Cheats and Build limits,
    // and it does not. Its chain is complete for what it is -- slider ->
    // g_ui_scale -> the "ui_scale" key in settings.json -> the style rebuild
    // in lb_overlay_draw -- and it has no consumer outside this file BY
    // DEFINITION, because there is nothing outside this file for it to reach.
    if (ImGui::IsItemDeactivatedAfterEdit()) g_ui_scale_dirty = true;
    // docs/493: the game's own look for these panels, cut from the cartridge.
    {
        const char* styles[] = {"Port", "LEGO Battles"};
        slider_width();
        if (ImGui::Combo("Menu style", &g_set.menu_style, styles, 2)) g_ui_scale_dirty = true;
        help("LEGO Battles: the game's font, brick buttons and colours, taken\n"
             "from your cartridge. Pixel art stays sharp at whole sizes, so\n"
             "the UI scale is rounded to 1x, 2x or 3x in this style.\n"
             "Only you see it.");
    }

    ImGui::Spacing();
    slider_width();
    ImGui::SliderFloat("Magnification", &g_set.pixel_scale, 1.0f, 8.0f,
                       "%.1fx");
    // The seven help lines this replaced spelled out both caps at length. The
    // detail belongs here, where it is available to anyone changing the code
    // and is not read out at the player every time the tab is opened:
    //
    //   * Upper cap: the renderer tops out at 1024x512 guest pixels -- a
    //     vertex-format limit, not a preference -- so past that point a larger
    //     window scales the picture up again instead of showing more field.
    //   * Lower cap: the DS's own 256x192 must always fit, so a window smaller
    //     than 256x192 times this setting cannot honour it and drops to
    //     whatever does fit. At the old default of 4.0 that made several window
    //     sizes show the SAME field at different zooms -- the fault,
    //     and the reason the field-of-view readout below sits beside this.
    help("How big each game pixel is drawn. A bigger window shows more\n"
         "of the map. Limits: 1024x512 game pixels max, 256x192 min.");
    badge(WIRED);
    ImGui::Checkbox("Mouse Wheel Zooms", &g_set.wheel_zoom);
    help("Turning the mouse wheel over the battlefield changes Magnification.");
    badge(WIRED);
    // SHOW THE THREE NUMBERS THE SETTING ACTUALLY CONTROLS.
    //
    // A magnification slider whose effect is invisible until you resize the
    // window and squint is an unfinished control, and this one hid the exact
    // failure the setting exists to fix: at the old default of 4.0 a 640x480 and a
    // 1024x768 window both showed 1.0x the DS's field, one of them merely
    // larger. Printing field-of-view beside magnification makes that legible
    // at a glance -- FOV 1.00x with the window growing IS "blown up".
    {
        int fx = 0, fy = 0, fw = 0, fh = 0, gw = 0, gh = 0;
        if (lb_overlay_field_rect(&fx, &fy, &fw, &fh, &gw, &gh) && gw > 0 &&
            gh > 0) {
            ImGui::Text("  now: %dx%d game pixels, %.2fx magnification, "
                        "%.2fx / %.2fx the DS's view",
                        gw, gh, (double)fw / (double)gw,
                        (double)gw / 256.0, (double)gh / 192.0);
            if (gw >= 1024 || gh >= 512)
                ImGui::TextDisabled("  at the 1024x512 limit: a larger "
                                    "window now just scales up.");
        }
    }
    ImGui::Spacing();
    slider_width();
    ImGui::SliderFloat("HUD scale", &g_set.hud_scale, 1.0f, 3.0f, "%.2fx");
    // The in-field buttons are 3D geometry, not sprites -- OBJ is disabled
    // outright in gameplay -- and they are authored for a 256-px screen, so
    // they look tiny on a big one. Kept separate from Enhanced on purpose:
    // how big you want the buttons is a taste, not part of making the window
    // size work.
    help("Size of the on-screen game buttons.");
    badge(WIRED);

    if (!g_set.enhanced) {   // SG-0011: DS Vanilla's two screens
        ImGui::Spacing();
        struct Row { const char* label; const char* id; float* v; };
        const Row rows[2] = {{"Top screen size", "##top_scale", &g_set.top_scale},
                             {"Bottom screen size", "##bottom_scale", &g_set.bottom_scale}};
        for (const Row& r : rows) {
            float pct = *r.v * 100.0f;
            ImGui::PushID(r.id);
            {   // a slider, then a box to type a value, then the label
                const float avail = ImGui::GetContentRegionAvail().x;
                float w = avail - 230.0f;
                if (w < 120.0f) w = 120.0f;
                ImGui::SetNextItemWidth(w);
                if (ImGui::SliderFloat("##sl", &pct, 25.0f, 200.0f, "%.0f%%"))
                    *r.v = pct / 100.0f;
                ImGui::SameLine();
                ImGui::SetNextItemWidth(60.0f);
                if (ImGui::InputFloat("##typed", &pct, 0.0f, 0.0f, "%.0f"))
                    *r.v = pct / 100.0f;
                ImGui::SameLine();
                ImGui::TextUnformatted(r.label);
            }
            ImGui::PopID();
            if (*r.v < 0.25f) *r.v = 0.25f;
            if (*r.v > 2.0f) *r.v = 2.0f;
            help("Size of this screen in DS Vanilla. 100% each matches the DS.\n"
                 "Both screens always fit the window. Ctrl+click or use the box\n"
                 "to type a value. Only you see it.");
        }
        if (ImGui::Button("Reset screen sizes")) g_set.top_scale = g_set.bottom_scale = 1.0f;
        badge(WIRED);
    }

    ImGui::Spacing();
    ImGui::Checkbox("Steady game pacing (30 Hz)", &g_set.steady_cadence);
    // docs/351. The cartridge's loop re-waits for a VBlank only when a pass
    // took under 20 ms; this port's ARM9 finishes a pass in ~14 ms, so the
    // game steps 1, 2, 1, 2 refreshes apart. On: two refreshes every pass.
    // Chain: checkbox -> g_set.steady_cadence -> "steady_cadence" in
    // settings.json -> lb_setting_steady_cadence -> lb_cadence_effective ->
    // get_ms_override (lb_patches.cpp), consulted on every pass. A replay
    // plays at the pacing it was recorded with, whatever this says.
    // BR-0089: off is pace 21, the cartridge's rule on a clock calibrated to
    // a melonDS stopwatch (get_ms_override); the raw clock ran ~30% fast.
    help("On: smooth, even game steps, 30 a second.\n"
         "Off: the cartridge's own uneven steps, at about the pace\n"
         "melonDS plays at (units build and move about 6% faster).\n"
         "Online, everyone plays at the host's choice.");
    badge(WIRED);
    // docs/459: joined, the host's pace applies (lb_cadence_effective).
    if (const int hp = lb_rules_host_pace(); hp > 0)
        ImGui::TextDisabled("  In this lobby the host's pacing applies: %s.",
                            hp == 30 ? "steady 30 Hz" : "the cartridge's (uneven, a little faster)");

    // docs/387: a Level Palettes option (Per-Mod/Vanilla/FactionWars/Random,
    // default Per-Mod) and Force Tileset (Off/Castle/Pirates/Mars/Random,
    // default Off). lb_palette.cpp rewrites
    // the level palette's main-RAM copy the game uploads from, so it changes
    // during a battle; lb_patches.cpp's map_parse_override renames the map's
    // tileset as it loads, so that one applies from the next battle.
    ImGui::Separator();
    guide("Level Palettes: the colours maps are drawn in. Only you see them.");
    const char* palettes[] = {"Per-Mod", "Vanilla", "FactionWars / FunLite2", "Random"};
    ImGui::Combo("Level Palettes", &g_set.level_palette, palettes,
                 IM_ARRAYSIZE(palettes));
    help("Terrain colours. FactionWars is that romhack's recolour (also used\n"
         "by REbalance and FunLite2, minus FunLite2's black King water).\n"
         "Random picks one per level. Per-Mod uses the ROM's own palettes.\n"
         "Changes at once, even mid-battle. Only you see it.");
    badge(WIRED);
    // SG-0034: the player's own palette files, one per world.
    {
        static std::vector<std::string> files;
        static Uint64 listed = 0;
        if (SDL_GetTicks64() - listed > 3000 || listed == 0) {   // the folder, every few seconds
            listed = SDL_GetTicks64();
            files.clear();
            std::error_code ec;
            const std::filesystem::path dir = std::filesystem::u8path(lb_mods_dir()) / "palettes";
            for (const auto& e : std::filesystem::directory_iterator(dir, ec)) {
                if (!e.is_regular_file(ec)) continue;
                const auto u8 = [](const std::filesystem::path& p) {   // C++20: u8string is char8_t
                    const auto s = p.u8string();
                    return std::string(reinterpret_cast<const char*>(s.c_str()), s.size());
                };
                std::string ext = u8(e.path().extension());
                for (char& c : ext) c = (char)std::tolower((unsigned char)c);
                if (ext == ".nclr") files.push_back(u8(e.path().filename()));
            }
            std::sort(files.begin(), files.end());
        }
        static const char* const kWorld[3] = {"King levels", "Pirate levels", "Mars levels"};
        for (int w = 0; w < 3; ++w) {
            char* cur = g_set.custom_pal[w];
            ImGui::SetNextItemWidth(220.0f * g_ui_scale);
            char id[48];
            std::snprintf(id, sizeof id, "%s palette file##cpal%d", kWorld[w], w);
            if (ImGui::BeginCombo(id, cur[0] ? cur : "(none)")) {
                if (ImGui::Selectable("(none)", !cur[0])) cur[0] = '\0';
                for (const std::string& f : files)
                    if (ImGui::Selectable(f.c_str(), f == cur))
                        std::snprintf(cur, sizeof g_set.custom_pal[w], "%s", f.c_str());
                ImGui::EndCombo();
            }
        }
        help("Put .nclr palette files in mods/palettes and pick one per world.\n"
             "It overrides Level Palettes for that world. Only you see it.");
        badge(WIRED);
        if (files.empty())
            ImGui::TextDisabled("  No .nclr files in %s/palettes yet.", lb_mods_dir());
    }
    // docs/410: a separate choice for the mods folder's maps.
    const char* modpals[] = {"Same as Level Palettes", "Per-Mod", "Vanilla",
                             "FactionWars / FunLite2", "Random"};
    ImGui::Combo("Mod Map Palettes", &g_set.mod_palette, modpals,
                 IM_ARRAYSIZE(modpals));
    help("Colours for maps from the mods folder, if you want them\n"
         "different from the stock maps.");
    badge(WIRED);
    const char* tilesets[] = {"Off", "Castle", "Pirates", "Mars", "Random"};
    ImGui::Combo("Force Tileset", &g_set.force_tileset, tilesets,
                 IM_ARRAYSIZE(tilesets));
    help("Draws every map with this world's tileset. Looks only; gameplay\n"
         "is unchanged. From the next battle, single player only.");
    badge(WIRED);
    // docs/391: what the mods folder gave, read once at launch.
    ImGui::Separator();
    ImGui::Checkbox("Use Mod and Editor Maps", &g_set.mod_maps);
    help("Maps from the mods folder (.nds files, map folders, your Level\n"
         "Editor maps) join Free Play and the lobby, two-player ones too.\n"
         "Off: the game's own maps only; maps a host sends you still load.\n"
         "Read when the game starts or the maps are loaded again.");
    badge(WIRED);
    ImGui::TextDisabled("Mod maps: %s", lb_mods_status());
    help("Put mod ROMs (.nds) in a \"mods\" folder beside the game. Their\n"
         "multiplayer maps are added to Free Play's map list. Read at startup.");
    badge(WIRED);
    ImGui::Separator();
    // SG-0016: the logos run on the game's own clock and cannot be tapped
    // through, so the boot is simply run at full speed until the title shows.
    ImGui::Checkbox("Skip the intro screens", &g_set.skip_intro);
    help("Fast-forwards the opening logos to the title screen.");
    badge(WIRED);
    tab_end();
}

void draw_balance_pack();         // docs/404, below
void draw_after_balance_pack();
void tab_enhancements() {
    if (!tab_begin("Enhancements")) return;
    host_note();

    // docs/392: a drop-down for the default Free Play opponent, since the
    // game's Free Play menu always defaults to Wizard. The
    // portrait's frame is the whole of the choice (FUN_020C0374 reads only
    // it), and the Wizard comes from UI/FE/OpponentSetup.bin; lb_patches.cpp
    // sets it as the screen finishes building (opponent_setup_override).
    // docs/384/393: the two opponents the game does not have.
    ImGui::Checkbox("Custom and Randomizer Opponents", &g_set.extra_opponents);
    help("Free Play's opponent choice also offers Custom (the Team Builder's\n"
         "enemy team) and Randomizer (a new army each match). Off: the game's\n"
         "six factions only.");
    badge(WIRED);
    ImGui::Text("Default Free Play Opponent");
    // docs/393: the dropdown's random choice is labelled "Randomizer".
    const char* opponents[] = {"King", "Wizard", "Pirate", "Imperial",
                               "Earth", "Alien", "Custom", "Randomizer"};
    if (!g_set.extra_opponents && g_set.default_opponent > 5) g_set.default_opponent = 1;
    ImGui::Combo("##default_opponent", &g_set.default_opponent, opponents,
                 g_set.extra_opponents ? IM_ARRAYSIZE(opponents) : 6);
    help("The opponent Free Play starts on. The game's default is Wizard.\n"
         "Custom is the Team Builder's enemy team; Randomizer is a new\n"
         "army each match.");
    badge(WIRED);
    // SG-0105 (docs/480): the Random map entry of docs/429, also offered here
    // beside the other Free Play choices (the same setting as Balance > Ban
    // Maps' "Add Random to the map lists").
    ImGui::Checkbox("Random Map in the Map Lists", &g_set.random_maps);
    help("Adds \"Random\" at the top of the Free Play and multiplayer map\n"
         "lists. It picks one of the listed maps that isn't banned (Balance >\n"
         "Ban Maps), mod maps included. Online, the host picks and everyone\n"
         "plays that map. Same setting as Ban Maps' \"Add Random\".");
    badge(WIRED);
    // SG-0102 (docs/480): studs for a won Free Play battle.
    ImGui::SetNextItemWidth(120.0f * g_ui_scale);
    if (ImGui::InputInt("Studs for Free Play Wins", &g_set.free_play_win_studs, 50, 500))
        g_set.free_play_win_studs = std::max(0, std::min(10000, g_set.free_play_win_studs));
    help("Adds this many studs to your profile each time you win a Free Play\n"
         "battle. 0: off (the game gives none). Not given online, while the\n"
         "computer plays your side, or with any red brick cheat on. The game\n"
         "holds at most 65,535 studs.");
    badge(WIRED);
    draw_store_prices();   // SG-0099 (docs/482)
    // SG-0081 (docs/483): stage 3 of the match setup deals the starts.
    {
        const char* starts[] = {"Automatic", "Start 1", "Start 2", "Start 3", "Start 4"};
        if (g_set.start_position < 0 || g_set.start_position > 4) g_set.start_position = 0;
        ImGui::SetNextItemWidth(160.0f * g_ui_scale);
        ImGui::Combo("Start Position", &g_set.start_position, starts, IM_ARRAYSIZE(starts));
        help("Where your army starts in Free Play. Automatic: the game's own\n"
             "choice. A start the map does not have becomes its last one.\n"
             "The computers take the other starts. Not used online.");
        badge(WIRED);
    }
    ImGui::Separator();

    // docs/406: FUN_0208A5C0 freed a dead hero's build record from the army
    // list instead of the hero's, so the AI's second hero was its last.
    ImGui::Checkbox("The AI Rebuilds Its Hero Every Time", &g_set.ai_hero_rebuild);
    help("Normally the computer rebuilds its hero only once. On, it\n"
         "rebuilds it after every death. Free Play only.");
    badge(WIRED);
    // SG-0032 (docs/444): the AI's mine want never passes 1 and its bridge cap is 1 or 2.
    ImGui::Checkbox("The AI Builds More Mines And Bridges", &g_set.ai_more_mines);
    help("Normally the computer builds one mine and one or two bridges.\n"
         "On, it builds a mine at every free mine spot it can reach and up\n"
         "to three bridges. Free Play only.");
    badge(WIRED);
    // SG-0071 (docs/464): the bridge planner returns at once on a map with
    // fewer than five land regions, and builds the first bridge only.
    ImGui::Checkbox("The AI Builds Bridges On Any Map", &g_set.ai_bridges);
    help("Normally the computer builds bridges only on maps that cut the\n"
         "land into five or more pieces, and then only when it needs one.\n"
         "On, it also bridges maps that do not need transports, once it\n"
         "has the builders, and keeps going up to eight bridges. Free\n"
         "Play only.");
    badge(WIRED);
    // SG-0078 (docs/471): the AI's shipyard needs a group-6 build site; seven
    // stock Free Play maps with water have none.
    ImGui::Checkbox("The AI Builds Shipyards On Any Map", &g_set.ai_shipyards);
    help("The computer builds a shipyard only at the map's own AI build\n"
         "sites, and some maps with water have none, so armies whose\n"
         "special units are boats (Clipper, Brickbeard's Bounty, ...)\n"
         "never field them there. On, such a map gets build sites beside\n"
         "its water. Free Play only.");
    badge(WIRED);
    // BR-0070 (docs/472): the tower-upgrade planner FUN_02095FE4 orders the
    // nearest tower again while it is still upgrading, which cancels it.
    ImGui::Checkbox("The AI Finishes Tower Upgrades", &g_set.ai_finish_upgrades);
    help("The computer keeps choosing the same tower to upgrade, and a\n"
         "new order cancels the upgrade already running, so long upgrades\n"
         "(Tower III, more so in FunLite2) rarely finish. On, a tower that\n"
         "is already upgrading is left alone until it is done. Free Play\n"
         "only.");
    badge(WIRED);
    // SG-0089 (docs/472): FUN_02094758 retires a bridge nobody has touched
    // for 2200 ticks, every 2200 ticks.
    ImGui::Checkbox("The AI Keeps Its Bridges", &g_set.ai_keep_bridges);
    help("Normally the computer retires a bridge that has stood unused for\n"
         "a while, even one it needs to reach you. On, it never retires a\n"
         "bridge. Free Play only.");
    badge(WIRED);
    // SG-0090 (docs/472): the bridge builder FUN_02095470 returns at once on
    // a map with fewer than five AI build sites, need or no need.
    ImGui::Checkbox("The AI Bridges When It Is Stuck", &g_set.ai_stuck_bridges);
    help("When the computer keeps failing to reach the places it wants to\n"
         "build or attack, it builds a bridge at the free bridge spot\n"
         "nearest its goal, but only on maps with many AI build sites. On,\n"
         "it does this on every map, up to three bridges. It still bridges\n"
         "only when stuck (Bridges On Any Map bridges anyway). Free Play\n"
         "only.");
    badge(WIRED);
    // SG-0091 (docs/478): the category picker FUN_0208BF90 trains a transport
    // on spec on maps with many AI build sites; it moves only when a squad
    // cannot walk to its goal, and it takes one of the four special slots.
    ImGui::Checkbox("The AI Builds Transports Only When Needed", &g_set.ai_transports_on_request);
    help("Normally the computer builds a transport on maps with many AI\n"
         "build sites even when it can walk everywhere, and the transport\n"
         "then sits idle, using one of its special unit slots. On, it\n"
         "builds a transport only when it needs to cross water, and uses\n"
         "the slot for a siege unit instead. Transports it already has are\n"
         "kept. Free Play only.");
    badge(WIRED);
    // SG-0146: the farm step's "rich" want of 2 free slots (kAiFewerFarms).
    ImGui::Checkbox("The AI Builds Fewer Farms", &g_set.ai_fewer_farms);
    help("Normally a computer with plenty of bricks keeps two unit slots\n"
         "free, so it keeps building farms, even past the unit cap where\n"
         "they add nothing (and without end when it has the red-brick\n"
         "cheats). On, it builds one farm at a time, only when it has no\n"
         "free slot. Free Play only.");
    badge(WIRED);
    // SG-0136 (docs/512): the squad move FUN_0208FFF4 sends to a Gold Brick
    // (kAiGoldMoveRet) becomes an attack order, which fells blocking trees.
    ImGui::Checkbox("The AI Clears Trees To Gold Bricks", &g_set.ai_gold_trees);
    help("Normally the computer sends its units to a Gold Brick with a plain\n"
         "move, and a plain move stops at the first tree in the way; only\n"
         "now and then does one unit go back and attack a tree. On, the\n"
         "units go with an attack order, so each one cuts down the trees\n"
         "that block it and walks on to the brick. Free Play only.");
    badge(WIRED);
    // docs/479: late in a big match the cartridge needs more than the DS's
    // processor, and the whole game slows down (docs/475). The hottest
    // routines run as PC code, with the same results.
    ImGui::Checkbox("Native Game Logic", &g_set.native_logic);
    help("Late in big battles the game needs more than the DS's processor\n"
         "and runs slower than normal speed. On, the busiest parts of the\n"
         "game's own logic run as PC code, with exactly the same results,\n"
         "so the game keeps its normal speed. Off, the DS's timing.\n"
         "Online, the host's choice is used. Replays keep the choice they\n"
         "were recorded with.");
    {
        const int live = lb_native_logic_live();
        if (live != (g_set.native_logic ? 1 : 0)) {
            ImGui::SameLine();
            ImGui::TextDisabled("(host: %s)", live ? "On" : "Off");
        }
    }
    badge(WIRED);
    // docs/484: the DS's ARM9 runs at 67 MHz; a PC can emulate a faster one.
    ImGui::Checkbox("Faster CPU", &g_set.faster_cpu);
    help("In the biggest battles a DS's processor cannot keep up and the\n"
         "whole game slows down. With this on, the emulated processor\n"
         "speeds up as far as the battle needs (up to four times a DS's),\n"
         "so the game keeps its normal speed; smaller battles run on the\n"
         "DS's own speed. Off, the DS's own processor speed and timing.\n"
         "Online, the host's choice is used. Replays keep the choice they\n"
         "were recorded with.");
    {
        const int live = lb_faster_cpu_live();
        if (live != (g_set.faster_cpu ? 1 : 0)) {
            ImGui::SameLine();
            ImGui::TextDisabled("(host: %s)", live ? "On" : "Off");
        }
    }
    badge(WIRED);
    // SG-0002: AI vs AI.
    ImGui::Checkbox("AI Plays My Side (Spectate)", &g_set.ai_spectate);
    help("The computer plays your side too, and you watch with the map\n"
         "revealed. You can still give orders. From the next battle.\n"
         "Free Play only, not online.");
    badge(WIRED);
    ImGui::Spacing();
    ImGui::Text("Attack Boost Reaches Ranged Units");
    // BR-0019/0020: the old "On" (value 1) boosted only a hit in flight, which
    // Free Play's arrows never are, so a player who chose it saw nothing. The
    // choice is now Off or On, On being value 2; value 1 survives only for
    // recordings and older hosts that carry it.
    const char* atk_modes[] = {"Off (vanilla)", "On (no blast)"};
    {
        const bool lk = host_locked();
        host_lock_begin(lk);
        int atk = (lk ? g_hs.attack_boost : g_set.attack_boost_ranged) ? 1 : 0;
        ImGui::Combo("##attack_boost_ranged", &atk, atk_modes, IM_ARRAYSIZE(atk_modes));
        if (!lk) g_set.attack_boost_ranged = atk ? 2 : 0;
        host_lock_end(lk);
        host_lock_note(lk);
    }
    help("Vanilla Attack Boost only buffs melee. On, it also boosts shots\n"
         "that hit their target (pure ranged units do double damage), but\n"
         "not splash damage. Online, the host's setting applies.");
    badge(UNSEEN);
    // The reasoning behind this setting lived in TEN TextDisabled lines, which
    // the panel then followed with a two-line summary of the same thing.
    // Labels are kept short, so the detail moved here, where it is still
    // readable by anyone changing the code and is not read out at the player
    // every time they open the tab:
    //
    //   * entity+0x170 is the runtime melee damage and equals blueprint+0x68
    //     exactly (docs/146). Melee damage comes from the attacker's buffed
    //     stats; ranged damage comes from the projectile's OWN blueprint,
    //     which never reads them.
    //   * Ranged units have melee_damage 0, so a naive buff would zero them.
    //     "On" therefore adds the buff's DELTA -- buffed minus the blueprint's
    //     melee_damage -- to the shot, so a hero with melee_damage 0 keeps its
    //     projectile damage instead of being zeroed (docs/95).
    //   * The override is installed and the dispatch mechanism is proven
    //     (docs/175), but projectile_damage_override has not been SEEN firing.
    //
    //     THE REST OF THIS NOTE USED TO SAY the address has zero dispatching
    //     call sites (docs/143) so an override there never runs. That is
    //     retracted in the tree beside kOverrideTable: there are no direct
    //     lifted-to-lifted calls anywhere, every transfer goes through
    //     runtime_dispatch, and the feature was dead because kOverrideTable was
    //     unsorted. It also promised a caveat "below in the UI" that no longer
    //     exists. So the note argued the opposite of what the code shows.
    //
    //     WHAT IS ACTUALLY TRUE: the chain is complete -- widget, accessor, and
    //     a consumer that adds the delta -- and nothing has watched it fire. A
    //     counter added to projectile_damage_override shows why: twelve minutes
    //     of passive free play produced ZERO ranged attacks, so the boost had
    //     nothing to act on. Settling it needs a battle driven to real combat
    //     with a boosted ranged unit shooting. Badged UNSEEN, not READ.
    ImGui::Spacing();

    {   // docs/396: a choice of builder, not only the Imperial one
        static const char* const kFrom[7] = {"Off", "King", "Wizard", "Pirate",
                                             "Imperial", "Earth", "Alien"};
        ImGui::Combo("Make All Builders The Same", &g_set.same_builders, kFrom, 7);
    }
    // With a balance patch active this equalises to the PATCHED builder,
    // because the patch is applied first. See apply_same_builders.
    help(g_set.balance_patch != 0
         ? "Every builder gets the chosen one's stats, as patched.\n"
           "Applies outside a battle or lobby; Off undoes it."
         : "Every builder gets the chosen one's stats (speed, cost,\n"
           "health, damage, yield and so on).\n"
           "Applies outside a battle or lobby; Off undoes it.");
    badge(WIRED);
    // docs/386: a change made in a battle or lobby waits; say so.
    if (lb_patches_blueprint_base() &&
        lb_same_builders_applied() != lb_setting_same_builders()) {
        const char* why = lb_blueprint_edit_blocked();
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextDisabled("  waiting: %s", why ? why : "next frame");
        ImGui::PopTextWrapPos();
    }


    ImGui::Separator();
    // SG-0036: Gold Rush's goal, and every army's bricks on screen.
    {
        int goal = g_set.gold_rush_target > 0 ? g_set.gold_rush_target : 10000;
        ImGui::SetNextItemWidth(220.0f * g_ui_scale);
        if (ImGui::SliderInt("Gold Rush target", &goal, 1000, 100000, "%d bricks",
                             ImGuiSliderFlags_AlwaysClamp)) {
            goal = (goal + 250) / 500 * 500;
            g_set.gold_rush_target = goal == 10000 ? 0 : goal;
        }
        help("Bricks needed to win a Gold Rush match. Default 10,000.\n"
             "Online, the host's applies. Ctrl+click to type a number.");
        badge(WIRED);
        {
            const int host = lb_rules_host_gold_target();
            if (host >= 0)
                ImGui::TextDisabled("In this lobby, the host's: %d bricks", host > 0 ? host : 10000);
        }
        ImGui::Checkbox("Show every army's bricks in Gold Rush", &g_set.gold_rush_view);
        help("Shows each army's bricks against the target in Gold Rush.");
        badge(WIRED);
    }

    ImGui::Separator();
    // docs/404: the packs moved to the Balance menu, beside the player's own
    // values (draw_balance_pack).
    ImGui::Text("Balance Patch: %s", lb_balance_name(g_set.balance_patch));
    ImGui::SameLine();
    ImGui::TextDisabled("(change it in the Balance menu)");

    // COSMETIC AND THIS MACHINE'S ONLY -- see below.
    draw_after_balance_pack();
}

// SG-0001: the hotwire, EMP and healing options, in Balance > Spells.
void tab_balance_spells() {
    if (!tab_begin("Balance Spells")) return;
    guide("Rules for the Hotwire, EMP and Heal spells. Online, the host's choices apply.");
    ImGui::Text("Hotwire targets");
    const char* hotwire_modes[] = {
        "Vanilla",
        "Specials only",
        "Anything (cheat)"};
    const bool hw_lock = host_locked();   // BR-0011
    host_lock_begin(hw_lock);
    {
        int hm = hw_lock ? g_hs.hotwire_mode : g_set.hotwire_mode;
        ImGui::Combo("##hotwire_mode", &hm, hotwire_modes, IM_ARRAYSIZE(hotwire_modes));
        if (!hw_lock) g_set.hotwire_mode = hm;
    }
    // docs/392: the targeting rule is in the stylus tap (func_020A9350's
    // filter, tags 0x2B enemy + 0x3B transport-or-special), not only in the
    // validator func_0207B73C (docs/236's farm cap). Anything requires 0x2B
    // twice, so a tap takes any enemy, and also drops the farm cap; Specials
    // only refuses, as the validator's 0 would, a hotwire whose target is not
    // category 5 or 6, which is exactly the glitch (cast_spell_override).
    help("Vanilla: enemy transports and specials, plus a glitch that steals\n"
         "whatever is under a special's corner. Specials only: no glitch.\n"
         "Anything (cheat): any enemy unit, hero or building, no farm limit.");
    badge(WIRED);
    // SG-0045 / docs/452: this machine's, and only ever in a single-player
    // mission, so no host rule carries it.
    ImGui::Checkbox("Hotwire Neutral Units In Missions", &g_set.hotwire_neutrals);
    help("Single-player missions only. Hotwire can also take units and\n"
         "buildings of a team the computer is not playing. Off: as in the\n"
         "game. Has no effect with Anything, online or in Free Play.");
    badge(WIRED);

    ImGui::Spacing();
    ImGui::Text("Transport Occupants");
    const char* transport_modes[] = {
        "Off (vanilla)",
        "Destroy them",
        "Hotwire them"};
    // docs/392: both live. When a transport is hotwired its occupants are
    // destroyed with the game's own immediate kill (FUN_0205E78C, the call a
    // dying transport makes on its occupants) or handed to the new owner by
    // its own SetOwner, one guest call at a time (set_owner_override). The
    // greyed-out "Destroy them" waited on a resumable call chain; the hop
    // pattern of docs/383 is that.
    if (g_set.hotwire_transport < 0 || g_set.hotwire_transport > 2)
        g_set.hotwire_transport = 0;
    {
        int ht = hw_lock ? g_hs.hotwire_transport : g_set.hotwire_transport;
        ImGui::Combo("##hotwire_transport", &ht, transport_modes,
                     IM_ARRAYSIZE(transport_modes));
        if (!hw_lock) g_set.hotwire_transport = ht;
    }
    help("What happens to units inside a hotwired transport.\n"
         "Off: they stay with the old owner, as in the game.");
    badge(WIRED);
    // docs/408: the computer player that owned it kept ordering it about.
    {
        bool tr = hw_lock ? g_hs.transport_release != 0 : g_set.transport_release;
        ImGui::Checkbox("Hotwired Transports Leave Their Old Owner", &tr);
        if (!hw_lock) g_set.transport_release = tr;
    }
    help("Normally a transport stolen from the computer keeps following\n"
         "its old owner's orders for a while. On, it stops at once.");
    badge(WIRED);
    ImGui::Spacing();
    // docs/406: FUN_020775F0 collects the EMP's victims by category 6 only;
    // the patch lets category 5 (transports) in as well.
    ImGui::Checkbox("EMP Disables Transports", &g_set.emp_transports);
    help("EMP normally hits special units only. On, it hits transports too.\n"
         "Online, the host's setting applies.");
    badge(WIRED);
    if (lb_rules_host_flags() >= 0)
        ImGui::TextDisabled("In this lobby, the host's: %s",
                            lb_emp_transports_live() ? "On" : "Off");
    ImGui::Spacing();
    // SG-0077 (docs/471): Map::LoadMines keeps 10 spots and drops the rest.
    ImGui::Checkbox("More Than 10 Mine Spots", &g_set.many_mines);
    help("A map can have up to 32 mine, quarry or well cap spots. Off: the\n"
         "game's own limit of 10; spots past the tenth are not usable.\n"
         "Stock maps have 10 or fewer, so they play the same either way.\n"
         "Online, the host's setting applies.");
    badge(WIRED);
    if (lb_rules_host_flags() >= 0)
        ImGui::TextDisabled("In this lobby, the host's: %s", lb_many_mines_live() ? "On" : "Off");
    ImGui::Spacing();

    // docs/453 (SG-0044): the stun is a freeze order in the unit's order
    // slot; the game refuses spells for it in the HUD and in the AI hero.
    ImGui::Checkbox("Stunned Heroes Can Cast", &g_set.stun_cast);
    help("ESP and EMP normally stop a hero casting. On, a stunned hero\n"
         "can still cast. Online, the host's setting applies.");
    badge(WIRED);
    if (lb_rules_host_flags() >= 0)
        ImGui::TextDisabled("In this lobby, the host's: %s",
                            lb_stun_cast_live() ? "On" : "Off");
    ImGui::Spacing();

    // docs/488 (SG-0111): the hero/builder test of the repair and help-build
    // orders, read as a builder for foot, ranged and mounted units.
    ImGui::Checkbox("Soldiers Repair Buildings", &g_set.any_unit_repairs);
    help("Foot, ranged and mounted units can repair your damaged buildings\n"
         "and help build new ones, as builders do. Select them and tap the\n"
         "building: the game gives the order to the whole selection. Off:\n"
         "only heroes, builders and units whose Repairs trait is ticked\n"
         "(Balance > Traits, per unit). Online, the host's setting applies.");
    badge(WIRED);
    if (lb_rules_host_flags2() >= 0)
        ImGui::TextDisabled("In this lobby, the host's: %s",
                            lb_any_unit_repairs_live() ? "On" : "Off");
    ImGui::Spacing();

    // docs/497 (SG-0123): a group order's units each get their own cell.
    ImGui::Checkbox("Smarter Unit Movement", &g_set.smart_move);
    help("A move order for several units gives each one its own spot in a\n"
         "block round the place you tapped, so they spread out instead of\n"
         "all heading for the same tile and crowding round it. Off: every\n"
         "unit is sent to the tapped tile, as in the game. Applies to the\n"
         "computer's orders too. Online, the host's setting applies.");
    badge(WIRED);
    if (lb_rules_host_flags2() >= 0)
        ImGui::TextDisabled("In this lobby, the host's: %s",
                            lb_smart_move_live() ? "On" : "Off");
    ImGui::Spacing();

    // SG-0127: the hammer's hit test asks the wrong team (apply_thunder_fix).
    ImGui::Checkbox("Fix Thunder Hammer", &g_set.thunder_fix);
    help("In the game, a Thunder Hammer thrown at a unit fizzles when it\n"
         "reaches it, and only a hammer thrown at the ground explodes: its\n"
         "hit test checks the target's team against itself (Fireball checks\n"
         "the caster's). On: the hammer explodes on the unit it hits, with\n"
         "its own blast (Balance > Spell Values, Thunder Hammer). Online, the\n"
         "host's setting applies.");
    badge(WIRED);
    if (lb_rules_host_flags2() >= 0)
        ImGui::TextDisabled("In this lobby, the host's: %s",
                            lb_thunder_fix_live() ? "On" : "Off");
    ImGui::Spacing();

    // SG-0169: boarding never asks whose transport it is.
    ImGui::Checkbox("Units Board Only Their Own Transports", &g_set.own_transports);
    help("In the game, units can be sent into an enemy's transport and they\n"
         "get in. On: a unit ordered into another player's transport does not\n"
         "board it. Online, the host's setting applies.");
    badge(WIRED);
    if (lb_rules_host_flags2() >= 0)
        ImGui::TextDisabled("In this lobby, the host's: %s",
                            lb_own_transports_live() ? "On" : "Off");
    ImGui::Spacing();

    // SG-0131: the A* planner's per-tick budget (apply_fast_path).
    ImGui::Checkbox("Faster Pathfinding", &g_set.fast_path);
    help("Units stop at a mountain, trees or water for seconds before going\n"
         "round. That wait is the game's route planner, which only gets a\n"
         "tiny amount of work each moment, shared by every unit. On: it\n"
         "finds the way round at once, so units set off round obstacles\n"
         "straight away. Off: as in the game. Online, the host's setting\n"
         "applies.");
    badge(WIRED);
    if (lb_rules_host_flags2() >= 0)
        ImGui::TextDisabled("In this lobby, the host's: %s",
                            lb_fast_path_live() ? "On" : "Off");
    ImGui::Spacing();

    {
        bool fh = hw_lock ? g_hs.fix_healing != 0 : g_set.fix_hotwired_healing;
        ImGui::Checkbox("Fix Hotwired Healing", &fh);
        if (!hw_lock) g_set.fix_hotwired_healing = fh;
    }
    help("Heal normally skips hotwired units. On, it heals them too.\n"
         "Online, the host's setting applies.");
    badge(WIRED);
    host_lock_end(hw_lock);
    host_lock_note(hw_lock);

    // SG-0017 step 1: the AI's single-target spells.
    ImGui::Spacing();
    ImGui::Checkbox("AI Uses Targeted Spells", &g_set.ai_tap_spells);
    help("Computer heroes also cast spells aimed at a unit (damage, boosts,\n"
         "Hotwire, EMP), not just area and self spells. Hotwire is cast on\n"
         "an enemy siege or special unit near a computer hero. Recordings\n"
         "keep it. Not online.");
    badge(WIRED);
    tab_end();
}

// docs/488 (SG-0079): the spell table's values, in Balance > Spell Values.
// Records 210.. (lb_balance.cpp), one per spell id; the cells are the
// Balance tab's own (bal_cell), so a value is recorded, sent by a host and
// reverted like every other.
void bal_cell(int kind, int rec, int field, bool locked);
void tab_balance_spell_values() {
    if (!tab_begin("Balance Spell Values")) return;
    guide("Each spell's damage, hit chance, ranges, mana cost, duration and startup. "
          "Online, the host's balance applies.");
    const int first = lb_balance_record_first(LB_BAL_SPELLTAB);
    const int count = lb_balance_record_count(LB_BAL_SPELLTAB);
    const int nf = lb_balance_field_count(LB_BAL_SPELLTAB);
    if (lb_balance_value(first + 1, LB_BAL_SPELL_TAP) < 0) {
        ImGui::TextDisabled("The spell table is read once the game is running.");
        tab_end();
        return;
    }
    const bool locked = lb_balance_custom_blocked() != nullptr;
    if (locked) ImGui::TextDisabled("%s", lb_balance_custom_blocked());
    static const char* const kTips[] = {
        "Damage per hit when the spell starts (record +4). Damage spells only: "
        "Earthquake, Thunder Hammer, Roar, the swarms, Coconut Storm, Artillery, "
        "Arrow Volley, Space Laser, Cluster Bomb and the Fireball and Lightning impacts. "
        "Each frame, every victim in the area is hit with the hit chance.",
        "Damage per hit when the spell ends (record +2); it changes evenly in between.",
        "Chance in percent that a victim is hit on a frame, at the start (record +5).",
        "The hit chance at the end (record +3).",
        "How far from the hero the spell can be aimed, in tiles (record +6). "
        "Long Range Magic adds half.",
        "The area's radius in tiles (record +7). A damage spell's area grows from "
        "nothing to this over its duration.",
        "Mana it costs (record +0xC). The hero needs more mana than this.",
        "How long it lasts in frames, 30 a second (record +0x12): a damage spell's "
        "life, a boost's length, ESP's and EMP's stun. Super Magic adds half. At least 1.",
        "Frames a damage spell waits before it first hurts a victim, added to its "
        "life. In the game's code, not its table: 0 for every spell but Monkey Swarm 15, "
        "Coconut Storm, Artillery, Space Laser and Cluster Bomb 20, Arrow Volley 10."};
    if (ImGui::BeginTable("balspelltab", 1 + nf,
                          ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
                              ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY |
                              ImGuiTableFlags_SizingFixedFit)) {
        ImGui::TableSetupScrollFreeze(1, 1);
        ImGui::TableSetupColumn("Spell");
        for (int f = 0; f < nf; ++f)
            ImGui::TableSetupColumn(lb_balance_field_name(LB_BAL_SPELLTAB, f));
        ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
        for (int c = 0; c < nf + 1; ++c) {
            ImGui::TableSetColumnIndex(c);
            ImGui::TableHeader(ImGui::TableGetColumnName(c));
            if (c >= 1 && c - 1 < (int)(sizeof kTips / sizeof kTips[0]) && ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", kTips[c - 1]);
        }
        // Id 0 is no spell; 3 (Area Heal) no hero's brick offers (docs/408),
        // but a pack can give it, so it stays.
        for (int id = 1; id < count; ++id) {
            const int rec = first + id;
            char name[64];
            lb_balance_record_name(rec, name, (int)sizeof name);
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::Text("%s (%d)", name, id);
            for (int f = 0; f < nf; ++f) {
                ImGui::TableNextColumn();
                bal_cell(LB_BAL_SPELLTAB, rec, f, locked);
            }
        }
        ImGui::EndTable();
    }
    badge(WIRED);
    tab_end();
}

// SG-0001: the build limits, in Balance > Unit Caps.
void tab_balance_caps() {
    if (!tab_begin("Balance Caps")) return;
    guide("How many heroes, units, towers and buildings each player can have. Online, the host's limits apply.");
    ImGui::Text("Build limits");
    // The allowance table at 0x02126D94 is one byte per build-limit CLASS,
    // not per unit type, which is why the names below are classes.
    help("0 keeps the game's value; max 255. Each limit covers a whole\n"
         "class, not one unit type. Takes effect at once.");
    // THE THREE UNNAMED CLASSES, SETTLED BY READING func_020860A8.
    //
    // docs/58 and docs/68 left 4, 5 and 9 unnamed, and the boxes went out
    // labelled "class 4", "class 5" and "class 9" -- three numbers the player
    // was invited to change with nothing to tell them what they did. The
    // dispatcher answers all three.
    //
    // It is a jump table on the class. At 020860C4 `addls pc, pc, fp, lsl #2`
    // reads PC as 020860CC, so the arms are:
    //
    //     0 -> 20860F0   1 -> 2086140   2 -> 20861B4   3 -> 2086210
    //     4 -> 2086254   5 -> 2086348   6 -> 2086104   7 -> 2086118
    //     8 -> 208612C   and `cmp fp,#8` drops 9 through to 20860C8 -> 2086348
    //
    // CLASSES 5 AND 9 ARE INERT, and that is not an inference. 2086348 is
    //
    //     mov r0, #0
    //     pop {...pc}
    //
    // -- it returns zero without ever touching the allowance byte, while every
    // other arm exits via 2086350, which loads the byte and returns
    // allowance - used. Class 5 is routed there by the table and class 9 is out
    // of the table's range, so both land on it. Their shipped bytes, 29 and 5,
    // are never read by anything. Raising them cannot raise a limit, because
    // no limit is being consulted. So the boxes are GONE rather than relabelled
    // "does nothing" -- a control that cannot act is worse than no control.
    //
    // CLASS 4 IS THE BUILDING CAP. Its arm walks the owner's entities and
    // counts by the category byte at +0x5C, through two filters: the first
    // (sub #0xd / cmp #6) drops 13, 14, 15, 17 and 19; the second (cmp #0x13)
    // keeps only 8..19. What survives both is 8, 9, 10, 11, 12, 16 and 18 --
    // Mill, Mine, Farm, Barracks, VehicleCenter, Shipyard, Gate, per the
    // measured table in tools/lb_blueprints.py. The categories it drops are
    // exactly the ones with classes of their own: Towers (13-15, class 3),
    // Bridges (17, class 7), Walls (19, class 6). Units and the Base (0-7) are
    // never counted by it.
    //
    // docs/405: NO "GATES" LINE. Class 8 counts gates (GateH/GateV, category
    // 18, blueprints 127/128), and the cartridge ships it at 0: no faction's
    // roster has a gate, and nothing in the game places one (docs/367: the
    // factory builds a Sim::Gate for category 18, which no build list
    // offers). A limit on a building nobody can build was only confusing.
    static const char* kCapName[10] = {
        "Heroes", "Minifigures", "Specials", "Towers", "Buildings",
        nullptr, "Walls", "Bridges", nullptr, nullptr};
    const bool cap_lock = host_locked();
    host_lock_note(cap_lock);
    for (int i = 0; i < 10; ++i) {
        if (!kCapName[i]) continue;          // 5, 8 and 9: see above
        ImGui::PushID(i);
        ImGui::SetNextItemWidth(120.0f);
        if (cap_lock) {
            int hv = g_hs.caps[i];   // BR-0015: the host's, locked
            ImGui::BeginDisabled();
            ImGui::InputInt(kCapName[i], &hv);
            ImGui::EndDisabled();
        } else {
            ImGui::InputInt(kCapName[i], &g_set.cap[i]);
            if (g_set.cap[i] < 0) g_set.cap[i] = 0;
            if (g_set.cap[i] > 255) g_set.cap[i] = 255;
        }
        if (i == 4)
            help("Mill, Mine, Farm, Barracks, Vehicle Center and Shipyard.\n"
                 "Towers, Walls and Bridges have their own limits.");
        ImGui::SameLine();
        ImGui::TextDisabled("(shipped %d)", kShippedCap[i]);
        ImGui::PopID();
    }
    badge(WIRED);
    // docs/488 (SG-0107): with a raised hero limit, not two of the same hero.
    ImGui::Spacing();
    ImGui::Checkbox("One Of Each Hero", &g_set.unique_heroes);
    help("With the hero limit above 1, a team still has only one of each\n"
         "hero at a time: a second copy waits in the queue until the first\n"
         "one dies. Heroes of other kinds (custom hero units) still count\n"
         "towards the limit. Online, the host's setting applies.");
    badge(WIRED);
    if (lb_rules_host_flags2() >= 0)
        ImGui::TextDisabled("In this lobby, the host's: %s",
                            lb_unique_heroes_live() ? "On" : "Off");
    tab_end();
}

// docs/404: the balance packs, in Balance > Presets.
void draw_balance_pack() {
    ImGui::Text("Balance Patch");
    ImGui::Combo("##balance_patch", &g_set.balance_patch,
                 [](void*, int i) { return lb_balance_name(i); }, nullptr,
                 lb_balance_pack_count() + 1);
    // Only the STAT changes are bundled. These mods also alter maps and
    // tilesets -- REbalance ships 14 custom maps -- and those are not
    // distributed here; see docs/101 for what each pack contains.
    // docs/386: live outside a battle and a lobby (it used to need a restart).
    help("Stat changes only; the packs' custom maps aren't included.\n"
         "A change made in a battle or lobby waits until you leave it.");
    // WIRED, and measured rather than read off the code. The badge said READ,
    // "the ROM location is known but not hooked up", which understated it: the
    // chain is this combo -> lb_setting_balance_patch -> lb_patches.cpp:3195 at
    // the blueprint load -> lb_balance_apply, which writes the pack's bytes
    // into the game with bus_write_u8. A run with the Rebalance pack selected
    // reports
    //
    //     [lb_balance] Rebalance applied: 520 runs, 830 of 835 bytes changed
    //                                     (5 already matched vanilla)
    //
    // and a vanilla run prints no such line at all, which is the control.
    //
    // An earlier note here read "830 of 835" as five bytes the loader failed to
    // write. It is not a shortfall: lb_balance_apply writes only where the
    // current byte DIFFERS, so the counter is bytes CHANGED and the remaining
    // five are bytes the pack and vanilla already agree on. Nothing is missing.
    //
    // RETRACTED, docs/386: something WAS missing. The pack was applied the
    // frame the blueprint block's fingerprint matched, while the loader was
    // still writing its later records (145..199 differed from the finished
    // block), so the loader overwrote the pack's changes there, and the "5
    // already matched" were bytes of that unfinished block. Applied once the
    // block has settled, all 835 change ("835 of 835", run t386c).
    badge(WIRED);
    // docs/386: what is in the game now, and why a change is not yet.
    if (!lb_patches_blueprint_base()) {
        if (g_set.balance_patch > 0)
            ImGui::TextDisabled("  %d bytes, applied when the game loads",
                                lb_balance_byte_count(g_set.balance_patch));
    } else if (lb_balance_applied_slot() != g_set.balance_patch) {
        const char* why = lb_blueprint_edit_blocked();
        ImGui::PushTextWrapPos(0.0f);   // the panel is narrow
        ImGui::TextDisabled("  in the game: %s; the change waits: %s",
                            lb_balance_name(lb_balance_applied_slot()),
                            why ? why : "next frame");
        ImGui::PopTextWrapPos();
    } else if (g_set.balance_patch > 0) {
        ImGui::TextDisabled("  applied: %s",
                            lb_balance_name(lb_balance_applied_slot()));
    }
}

// The rest of the Enhancements section, after the balance pack moved out.
void draw_after_balance_pack() {
    // COSMETIC AND THIS MACHINE'S ONLY, unlike everything above it -- hence
    // the "(this machine only)" beside the label, in a tab that opens with
    // "Host-decided". apply_leader_name in lb_patches.cpp rewrites the loaded
    // LOC table in guest RAM, which only screens read (docs/356).
    //
    // WIRED, and seen: with LB_LEADER_NAME=2 the harness's Free Play route logs
    // `[lb_leader] "Plisken": 9 string(s) rewritten`, and with the hero
    // selected the top screen's unit panel reads "Plisken" under his portrait
    // (docs/356 s6). The cheat-keyboard route in docs/356 is the other place
    // it shows.
    // (The two LOC-table renames that were here moved to the Renames section,
    // tab_renames below.)

    // docs/385: an enhancement, on by default, that fixes the monkey cage.
    // Cosmetic and this machine's only, like the name above:
    // apply_cage_fix in lb_patches.cpp corrects one word of
    // Unit_BuildBillboard's cage choice, which only picks a picture.
    ImGui::Separator();
    ImGui::Checkbox("Fix the Monkey Cage", &g_set.fix_monkey_cage);
    ImGui::SameLine();
    ImGui::TextDisabled("(this machine only)");
    help("Caught monkeys (Monkey Business) show the monkey cage the game\n"
         "has but never uses, instead of the Space Criminal's. Looks only.");
    badge(WIRED);

    // SG-0141 (docs/510): an army's heroes all draw from ONE sprite sheet
    // (FUN_0202DE70, a slot per army), which holds the direction and action
    // of whichever hero last turned. With this on, the level load makes extra
    // hero sheets in the larger pool's table and each extra hero draws from
    // its own (lb_patches.cpp, "SG-0141"). Pictures only; recorded for
    // replays (kind 34) because it changes what the cartridge loads.
    // HELD BACK (docs/508): the extra sheets hang the level teardown (the
    // pool's slot free on a copy reads freed memory). Not in the menu, and a
    // saved value is ignored; LB_HERO_SHEETS=1 still forces it (test aid).

    // docs/385: the spells of the menu vary when several heroes are
    // selected; "Prioritize Own Hero Spells" always defers to the hero
    // matching the one picked for Free Play.
    ImGui::Separator();
    ImGui::Checkbox("Prioritize Own Hero Spells", &g_set.own_hero_spells);
    help("With several heroes selected (say, yours and a hotwired one), the\n"
         "yellow brick shows your own hero's spells instead of whichever\n"
         "hero was picked first. Only changes your menu.");
    badge(WIRED);
    tab_end();
}

// docs/425: Enhancements > Renames. Every cosmetic rename, all Off (the
// cartridge's own words) by default; each is this machine's text only.
// Plantation and Space Criminal Leader edit the loaded LOC table in place
// (apply_plantation_name / apply_leader_name, docs/392, docs/356); the other
// three are longer than the words they replace, so string_from_id_override in
// lb_patches.cpp supplies the rewritten text as it is fetched.
// SG-0128: custom_names holds "id=text|id=text". These read and write it.
std::vector<std::pair<int, std::string>> custom_names_list() {
    std::vector<std::pair<int, std::string>> out;
    const char* p = g_set.custom_names;
    while (*p) {
        const char* end = std::strchr(p, '|');
        const std::string item(p, end ? (size_t)(end - p) : std::strlen(p));
        const size_t eq = item.find('=');
        if (eq != std::string::npos && eq > 0) {
            const int id = std::atoi(item.substr(0, eq).c_str());
            const std::string text = item.substr(eq + 1);
            if (id > 0 && !text.empty()) out.emplace_back(id, text);
        }
        if (!end) break;
        p = end + 1;
    }
    return out;
}
std::string custom_names_get(int id) {
    for (const auto& e : custom_names_list())
        if (e.first == id) return e.second;
    return "";
}
// Set (or with "" remove) the name for string id `id`.
void custom_names_set(int id, const char* text) {
    std::string o;
    bool done = false;
    for (const auto& e : custom_names_list()) {
        std::string t = e.second;
        if (e.first == id) {
            done = true;
            t = text;
        }
        if (t.empty()) continue;
        const std::string item = std::to_string(e.first) + "=" + t;
        if (o.size() + item.size() + 2 >= sizeof g_set.custom_names) break;
        if (!o.empty()) o += '|';
        o += item;
    }
    if (!done && text && *text) {
        const std::string item = std::to_string(id) + "=" + text;
        if (o.size() + item.size() + 2 < sizeof g_set.custom_names) {
            if (!o.empty()) o += '|';
            o += item;
        }
    }
    std::snprintf(g_set.custom_names, sizeof g_set.custom_names, "%s", o.c_str());
}

void tab_renames() {
    if (!tab_begin("Renames")) return;
    guide("Change the names of some characters, units and buildings. Only you see "
          "them, and gameplay is unchanged. An open screen updates when reopened.");

    // docs/356: apply_leader_name; seen with LB_LEADER_NAME=2 (9 strings).
    ImGui::Separator();
    ImGui::Text("Change Space Criminal Leader Name");
    ImGui::SameLine();
    ImGui::TextDisabled("(this machine only)");
    const char* leader_names[] = {"Off", "Kranxx", "Plisken"};
    ImGui::Combo("##criminal_leader_name", &g_set.criminal_leader_name,
                 leader_names, IM_ARRAYSIZE(leader_names));
    help("Renames the Space Criminal Leader.");
    badge(WIRED);

    // docs/392: "Plantation" -> "Hide-Away" or "Storehouse" (string 445, the
    // building's name, and 866-868, "Build a Plantation").
    ImGui::Text("Change Pirate Plantation Name");
    ImGui::SameLine();
    ImGui::TextDisabled("(this machine only)");
    const char* plantation_names[] = {"Off", "Hide-Away", "Storehouse"};
    ImGui::Combo("##plantation_name", &g_set.plantation_name,
                 plantation_names, IM_ARRAYSIZE(plantation_names));
    help("Renames the Pirates' farm building (translated in each language).");
    badge(WIRED);

    // docs/425: the three whole-word renames.
    ImGui::Separator();
    ImGui::Text("Rename Claw Tank");
    ImGui::SameLine();
    ImGui::TextDisabled("(this machine only)");
    const char* claw_names[] = {"Off", "Crystal Reaper"};
    ImGui::Combo("##rename_claw_tank", &g_set.rename_claw_tank,
                 claw_names, IM_ARRAYSIZE(claw_names));
    help("\"Claw Tank\" becomes \"Crystal Reaper\".");
    badge(WIRED);

    ImGui::Text("Rename Gemma");
    ImGui::SameLine();
    ImGui::TextDisabled("(this machine only)");
    const char* gemma_names[] = {"Off", "Doctor Kelvin"};
    ImGui::Combo("##rename_gemma", &g_set.rename_gemma,
                 gemma_names, IM_ARRAYSIZE(gemma_names));
    help("\"Gemma\" becomes \"Doctor Kelvin\" (the credits are unchanged).");
    badge(WIRED);

    ImGui::Text("Rename Broadside");
    ImGui::SameLine();
    ImGui::TextDisabled("(this machine only)");
    const char* broadside_names[] = {"Off", "Governor Tyranny"};
    ImGui::Combo("##rename_broadside", &g_set.rename_broadside,
                 broadside_names, IM_ARRAYSIZE(broadside_names));
    help("\"Broadside\" becomes \"Governor Tyranny\". The ship Lady Broadside\n"
         "keeps its name.");
    badge(WIRED);

    ImGui::Separator();
    ImGui::Text("Rename Alien Assault Ship");
    ImGui::SameLine();
    ImGui::TextDisabled("(this machine only)");
    const char* rename_assault_ship_names[] = {"Off", "Dragon Cruiser"};
    ImGui::Combo("##rename_assault_ship", &g_set.rename_assault_ship,
                 rename_assault_ship_names, IM_ARRAYSIZE(rename_assault_ship_names));
    help("\"Alien Assault Ship\" becomes \"Dragon Cruiser\".");
    badge(WIRED);

    ImGui::Text("Rename Alien Attack Ship");
    ImGui::SameLine();
    ImGui::TextDisabled("(this machine only)");
    const char* rename_attack_ship_names[] = {"Off", "Crystal Extractor"};
    ImGui::Combo("##rename_attack_ship", &g_set.rename_attack_ship,
                 rename_attack_ship_names, IM_ARRAYSIZE(rename_attack_ship_names));
    help("\"Alien Attack Ship\" becomes \"Crystal Extractor\".");
    badge(WIRED);

    ImGui::Text("Rename Earth Transport Ship");
    ImGui::SameLine();
    ImGui::TextDisabled("(this machine only)");
    const char* rename_earth_transport_names[] = {"Off", "Recon Dropship"};
    ImGui::Combo("##rename_earth_transport", &g_set.rename_earth_transport,
                 rename_earth_transport_names, IM_ARRAYSIZE(rename_earth_transport_names));
    help("\"Earth Transport Ship\" becomes \"Recon Dropship\".");
    badge(WIRED);

    ImGui::Text("Rename Alien Transport Ship");
    ImGui::SameLine();
    ImGui::TextDisabled("(this machine only)");
    const char* rename_alien_transport_names[] = {"Off", "Hyper Carrier"};
    ImGui::Combo("##rename_alien_transport", &g_set.rename_alien_transport,
                 rename_alien_transport_names, IM_ARRAYSIZE(rename_alien_transport_names));
    help("\"Alien Transport Ship\" becomes \"Hyper Carrier\".");
    badge(WIRED);

    ImGui::Text("Rename Starfighter");
    ImGui::SameLine();
    ImGui::TextDisabled("(this machine only)");
    const char* rename_starfighter_names[] = {"Off", "Switch Fighter"};
    ImGui::Combo("##rename_starfighter", &g_set.rename_starfighter,
                 rename_starfighter_names, IM_ARRAYSIZE(rename_starfighter_names));
    help("\"Starfighter\" becomes \"Switch Fighter\".");
    badge(WIRED);

    ImGui::Text("Rename Starship 1");
    ImGui::SameLine();
    ImGui::TextDisabled("(this machine only)");
    const char* rename_starship1_names[] = {"Off", "Rocket"};
    ImGui::Combo("##rename_starship1", &g_set.rename_starship1,
                 rename_starship1_names, IM_ARRAYSIZE(rename_starship1_names));
    help("\"Starship 1\" becomes \"Rocket\".");
    badge(WIRED);

    // SG-0021: the names the Pirate buildings had in the game's prototypes,
    // where they were the other way round. The two go together, or two
    // buildings would share a name.
    ImGui::Text("Pirate buildings: prototype names");
    ImGui::SameLine();
    ImGui::TextDisabled("(this machine only)");
    const char* rename_pirate_buildings_names[] = {"Off", "Tavern and Shanty Shack"};
    ImGui::Combo("##rename_pirate_buildings", &g_set.rename_pirate_buildings,
                 rename_pirate_buildings_names, IM_ARRAYSIZE(rename_pirate_buildings_names));
    help("Names from the Pirate prototypes: the Shanty Shack becomes \"Tavern\"\n"
         "and the Plantation becomes \"Shanty Shack\". The Plantation name\n"
         "option above wins if set.");
    badge(WIRED);

    ImGui::Text("Rename Brickbeard's Bounty");
    ImGui::SameLine();
    ImGui::TextDisabled("(this machine only)");
    const char* rename_bounty_names[] = {"Off", "Flying Dutchman"};
    ImGui::Combo("##rename_bounty", &g_set.rename_bounty, rename_bounty_names,
                 IM_ARRAYSIZE(rename_bounty_names));
    help("From the Pirate prototypes: \"Brickbeard's Bounty\" becomes\n"
         "\"Flying Dutchman\".");
    badge(WIRED);

    // SG-0128: any unit or building, any name (custom_names_*).
    ImGui::Separator();
    ImGui::Text("Custom Names");
    ImGui::SameLine();
    ImGui::TextDisabled("(this machine only)");
    help("Give any unit or building a name of your own. It shows in the game's\n"
         "menus and on the info screen wherever that name is used. Only you\n"
         "see it: online players, Discord and the servers keep the game's\n"
         "names. Letters, digits and punctuation (no accented letters).");
    badge(WIRED);
    {
        static std::vector<std::pair<int, std::string>> units;   // name id, the cartridge's name
        static std::vector<int> bps;
        if (units.empty()) {
            for (int bp = 0; bp < 202; ++bp) {
                const int id = lb_teams_unit_name_id(bp);
                const char* n = lb_teams_unit_name_stock(bp);
                if (id <= 0 || !n || !*n) continue;
                bool seen = false;
                for (const auto& u : units) seen = seen || u.first == id;
                if (seen) continue;
                units.emplace_back(id, n);
                bps.push_back(bp);
            }
            std::vector<size_t> order(units.size());
            for (size_t i = 0; i < order.size(); ++i) order[i] = i;
            std::sort(order.begin(), order.end(),
                      [](size_t a, size_t b) { return units[a].second < units[b].second; });
            std::vector<std::pair<int, std::string>> u2;
            for (size_t i : order) u2.push_back(units[i]);
            units.swap(u2);
        }
        static int pick = 0;
        static char text[48] = "";
        if (units.empty()) {
            ImGui::TextDisabled("The unit list appears once the game's data is loaded.");
        } else {
            if (pick >= (int)units.size()) pick = 0;
            ImGui::SetNextItemWidth(220.0f * g_ui_scale);
            if (ImGui::BeginCombo("##custom_name_unit", units[(size_t)pick].second.c_str())) {
                for (int i = 0; i < (int)units.size(); ++i)
                    if (ImGui::Selectable(units[(size_t)i].second.c_str(), i == pick)) {
                        pick = i;
                        const std::string cur = custom_names_get(units[(size_t)i].first);
                        std::snprintf(text, sizeof text, "%s", cur.c_str());
                    }
                ImGui::EndCombo();
            }
            ImGui::SameLine();
            ImGui::SetNextItemWidth(200.0f * g_ui_scale);
            ImGui::InputTextWithHint("##custom_name_text", "new name", text, sizeof text,
                                     ImGuiInputTextFlags_CallbackCharFilter,
                                     [](ImGuiInputTextCallbackData* d) -> int {
                                         return (d->EventChar < 32 || d->EventChar > 126 || d->EventChar == '|') ? 1 : 0;
                                     });
            ImGui::SameLine();
            if (ImGui::Button("Set##custom_name") && text[0]) {
                custom_names_set(units[(size_t)pick].first, text);
                settings_save();
            }
        }
        // The names set so far, each with a button to take it away.
        const std::vector<std::pair<int, std::string>> set = custom_names_list();
        for (const auto& e : set) {
            const char* stock = "";
            for (const auto& u : units)
                if (u.first == e.first) stock = u.second.c_str();
            ImGui::PushID(e.first);
            if (ImGui::SmallButton("Remove")) {
                custom_names_set(e.first, "");
                settings_save();
            }
            ImGui::SameLine();
            ImGui::Text("%s  ->  %s", *stock ? stock : ("text " + std::to_string(e.first)).c_str(),
                        e.second.c_str());
            ImGui::PopID();
        }
    }
    tab_end();
}

// The cartridge's 18 cheats, in the order of the flags-block bytes they set,
// so the index IS the byte. Names are the game's own LOC strings and the
// codes are the ones in the cartridge's record table (docs/171); nothing here
// is transcribed from a walkthrough.
struct CheatDef { const char* name; const char* code; };
static const CheatDef kCheats[] = {
    {"Reveal Map",            "SKQMXPL"},   // flags[0]
    {"One Hit Kill (Heroes)", "AVMPWHK"},
    {"Fast Building",         "QMSLPOE"},
    {"Fast Magic",            "JRTPASX"},
    {"Double LEGO Bricks",    "BGQOYRT"},
    {"Show Minikit",          "LJYQRAC"},
    {"Show LEGO Studs",       "CPLYREK"},
    {"Regenerating Health",   "ABABLRX"},
    {"Long Range Magic",      "ZPWJFUQ"},
    {"Super Magic",           "DWFTBNS"},
    {"Show Red Bricks",       "RTGYPKC"},   // flags[10]
    // docs/406: from here the record and the byte part. FUN_020088D4's jump
    // table sends records 11..17 to bytes 16, 17, 11, 12, 13, 14, 15, and the
    // readers agree: byte 11 is FUN_020531F8's harvest time, 12 the unit cap
    // (FUN_02085E78), 13 the hero's health, 14 the mining yield (FUN_0206D7F0),
    // 15 the visibility test beside Reveal Map's (FUN_02025C14), 16 the tower
    // upgrade (category 13), 17 the doubled blast. This list had the record
    // order, so ticking Upgraded Towers turned Fast Harvesting on.
    {"Fast Harvesting",       "PQZLJOB"},   // flags[11]
    {"Full Unit Cap",         "UMSXIRQ"},
    {"Invincible Hero",       "HJCRAWK"},
    {"Fast Mining",           "KVBPQRJ"},
    {"Show Enemies",          "IBGOFWX"},
    {"Upgraded Towers",       "EDRFTGY"},
    {"Super Explosions",      "THNBGRE"},   // flags[17]
};
static const int kCheatCount = (int)(sizeof(kCheats) / sizeof(kCheats[0]));

extern "C" int lb_ar_hash_live(void);   // below: the enabled set's hash, 0 none
extern "C" int lb_ar_active(void);      // below: codes are enabled AND allowed

// ── SG-0035: ACTION REPLAY CODES ─────────────────────────────────────────────
//
// Codes are lines of two 8-hex-digit words (`02012345 000003E7`). Each named
// entry is compiled to its list of words and run once per VBlank on the ARM9
// bus (lb_ar_apply_frame, from lb_patches_on_vblank). RECORDINGS DO NOT CARRY
// AR CODES: a replay played with codes on can diverge from the recording.
//
// The interpreter is melonDS's (src/AREngine.cpp, AREngine::RunCheat), op for
// op, so a code behaves here as it does there. The first version was written
// from the usual AR notes and differed (reported by a player, docs/447): a
// false condition skipped one line instead of everything up to its D0/D2; D2
// ended the code instead of resetting and carrying on; D6-D8 stepped the data
// register instead of the offset; C0 ran b times instead of b+1; a
// conditional added the offset to its address; E wrote its words big-endian;
// D4's sub-operations and D9-DB, C5, C6 and F were missing.
//
// One difference is kept on purpose: memory is main RAM only (0x02000000 and
// its mirrors up to 0x02FFFFFF); writes elsewhere are dropped and reads give 0.
// C4 stops the code, as melonDS does; an op melonDS does not know stops it
// too, and the menu shows it.
struct ArEntry { std::string name; bool on = true; std::string text; };

struct ArProg {
    std::vector<uint32_t> w;   // word pairs, as melonDS's ARCode::Code
    int unknown = 0;           // lines that are not two hex words, or ops melonDS stops on
    std::string unknown_first;
    int lines() const { return (int)(w.size() / 2); }
};

std::mutex g_ar_mu;

std::string ar_trim(const std::string& s) {
    size_t b = 0, e = s.size();
    while (b < e && std::isspace((unsigned char)s[b])) ++b;
    while (e > b && std::isspace((unsigned char)s[e - 1])) --e;
    return s.substr(b, e - b);
}

std::vector<std::string> ar_lines(const std::string& t) {
    std::vector<std::string> v;
    size_t p = 0;
    while (p <= t.size()) {
        size_t e = t.find('\n', p);
        if (e == std::string::npos) e = t.size();
        std::string l = t.substr(p, e - p);
        if (!l.empty() && l.back() == '\r') l.pop_back();
        v.push_back(l);
        p = e + 1;
    }
    return v;
}

// Two words from a line, or false.
bool ar_words(const std::string& line, uint32_t* a, uint32_t* b) {
    uint64_t v = 0;
    int n = 0;
    for (char c : line) {
        int d;
        if (c >= '0' && c <= '9') d = c - '0';
        else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
        else if (c == ' ' || c == '\t' || c == ',') continue;
        else return false;
        if (n >= 16) return false;
        v = (v << 4) | (uint64_t)d;
        ++n;
    }
    if (n != 16) return false;
    *a = (uint32_t)(v >> 32);
    *b = (uint32_t)v;
    return true;
}

// Does melonDS run this op (rather than stop the code on it)?
bool ar_known(uint32_t a) {
    const unsigned op = a >> 24;
    if (op < 0xC0 || op >= 0xE0) return true;
    switch (op) {
        case 0xC0: case 0xC5: case 0xC6:
        case 0xD0: case 0xD1: case 0xD2: case 0xD3: case 0xD4: case 0xD5: case 0xD6:
        case 0xD7: case 0xD8: case 0xD9: case 0xDA: case 0xDB: case 0xDC:
            return true;
        default:
            return false;
    }
}

ArProg ar_compile(const std::string& text) {
    ArProg p;
    auto note = [&](const std::string& l) {
        if (p.unknown++ == 0) p.unknown_first = l;
    };
    // E's data lines are words like any other, so every line is just read.
    for (const std::string& raw : ar_lines(text)) {
        const std::string l = ar_trim(raw);
        if (l.empty() || l[0] == '#' || l[0] == ';' || l[0] == '[') continue;
        uint32_t a, b;
        if (!ar_words(l, &a, &b)) { note(l); continue; }
        p.w.push_back(a);
        p.w.push_back(b);
    }
    // Flag an op melonDS would stop on; E's data words are not ops.
    for (size_t i = 0; i + 1 < p.w.size(); i += 2) {
        const uint32_t a = p.w[i], b = p.w[i + 1];
        if ((a >> 28) == 0xEu) { i += 2 * (size_t)((b + 7u) / 8u); continue; }
        if (!ar_known(a)) {
            char s[24];
            std::snprintf(s, sizeof s, "%08X %08X", (unsigned)a, (unsigned)b);
            note(s);
        }
    }
    return p;
}

std::vector<ArEntry> ar_entries_parse(const std::string& in) {
    std::vector<ArEntry> v;
    for (const std::string& raw : ar_lines(in)) {
        const std::string l = ar_trim(raw);
        if (l.empty()) continue;
        if (l[0] == '[') {
            ArEntry e;
            const size_t c = l.find(']');
            e.name = ar_trim(l.substr(1, c == std::string::npos ? std::string::npos : c - 1));
            if (e.name.empty()) e.name = "Code";
            v.push_back(e);
            continue;
        }
        if (v.empty()) { ArEntry e; e.name = "Imported"; v.push_back(e); }
        if (l == "#off") { v.back().on = false; continue; }
        v.back().text += l + "\n";
    }
    return v;
}

std::string ar_entries_write(const std::vector<ArEntry>& v, bool state) {
    std::string o;
    for (const ArEntry& e : v) {
        o += "[" + e.name + "]\n";
        if (state && !e.on) o += "#off\n";
        o += e.text;
        if (!e.text.empty() && e.text.back() != '\n') o += "\n";
        if (!state) o += "\n";
    }
    return o;
}

std::string ar_clean_name(std::string n) {
    for (char& c : n) if (c == '[' || c == ']' || c == '|' || c == '\n' || c == '\r') c = ' ';
    n = ar_trim(n);
    return n.empty() ? std::string("Code") : n;
}

// The settings string stores a newline as '|'.
std::string ar_to_store(std::string s) {
    for (char& c : s) { if (c == '|') c = '/'; else if (c == '\n') c = '|'; }
    return s;
}
std::string ar_from_store(std::string s) {
    for (char& c : s) if (c == '|') c = '\n';
    return s;
}

std::vector<ArEntry> ar_current() {
    std::lock_guard<std::mutex> lk(g_ar_mu);
    return ar_entries_parse(ar_from_store(g_set.ar_codes));
}

bool ar_commit(const std::vector<ArEntry>& v) {
    const std::string s = ar_to_store(ar_entries_write(v, true));
    if (s.size() + 1 > sizeof g_set.ar_codes) return false;
    std::lock_guard<std::mutex> lk(g_ar_mu);
    std::snprintf(g_set.ar_codes, sizeof g_set.ar_codes, "%s", s.c_str());
    return true;
}

// Named sets: "=Name" then the entries, in the same text form.
struct ArSet { std::string name, body; };
std::vector<ArSet> ar_sets_parse() {
    std::vector<ArSet> v;
    for (const std::string& l : ar_lines(ar_from_store(g_set.ar_sets))) {
        if (!l.empty() && l[0] == '=') { v.push_back({ar_trim(l.substr(1)), ""}); continue; }
        if (!v.empty()) v.back().body += l + "\n";
    }
    return v;
}
bool ar_sets_write(const std::vector<ArSet>& v) {
    std::string s;
    for (const ArSet& x : v) s += "=" + x.name + "\n" + x.body;
    s = ar_to_store(s);
    if (s.size() + 1 > sizeof g_set.ar_sets) return false;
    std::snprintf(g_set.ar_sets, sizeof g_set.ar_sets, "%s", s.c_str());
    return true;
}

// ── running ──
// Main RAM and its mirrors (the DS's 4 MB repeats up to 0x02FFFFFF).
inline bool ar_ram(uint32_t a, uint32_t n) {
    return a >= 0x02000000u && a < 0x03000000u && (a & 0x003FFFFFu) + n <= 0x00400000u;
}
inline uint32_t ar_fold(uint32_t a) { return 0x02000000u | (a & 0x003FFFFFu); }
uint32_t ar_r32(uint32_t a) { return ar_ram(a, 4) ? bus_read_u32(ar_fold(a)) : 0u; }
uint32_t ar_r16(uint32_t a) { return ar_ram(a, 2) ? bus_read_u16(ar_fold(a)) : 0u; }
uint32_t ar_r8(uint32_t a) { return ar_ram(a, 1) ? bus_read_u8(ar_fold(a)) : 0u; }
void ar_w32(uint32_t a, uint32_t v) { if (ar_ram(a, 4)) bus_write_u32(ar_fold(a), v); }
void ar_w16(uint32_t a, uint32_t v) { if (ar_ram(a, 2)) bus_write_u16(ar_fold(a), (uint16_t)v); }
void ar_w8(uint32_t a, uint32_t v) { if (ar_ram(a, 1)) bus_write_u8(ar_fold(a), (uint8_t)v); }

// melonDS AREngine::RunCheat, with *budget bounding the lines run per frame.
void ar_run(const ArProg& p, int* budget) {
    const std::vector<uint32_t>& w = p.w;
    const size_t n = w.size() & ~(size_t)1;
    size_t code = 0;
    uint32_t offset = 0, datareg = 0, cond = 1, condstack = 0;
    size_t loopstart = 0;
    uint32_t loopcount = 0, loopcond = 1, loopcondstack = 0;
    uint32_t c5count = 0;
    auto push = [&](bool t) {
        condstack = (condstack << 1) | cond;
        cond = t ? 1u : 0u;
    };
    while (code < n && *budget > 0) {
        --*budget;
        const uint32_t a = w[code], b = w[code + 1];
        code += 2;
        const unsigned op = a >> 24;
        if (((op < 0xD0 && op != 0xC5) || op > 0xD2) && !cond) {
            if ((op & 0xF0) == 0xE0)
                for (uint32_t i = 0; i < b; i += 8) code += 2;
            continue;
        }
        const uint32_t x = a & 0x0FFFFFFFu;
        const uint32_t caddr = x ? x : offset;   // a conditional's address
        switch (op >> 4) {
            case 0x0: ar_w32(x + offset, b); continue;
            case 0x1: ar_w16(x + offset, b & 0xFFFFu); continue;
            case 0x2: ar_w8(x + offset, b & 0xFFu); continue;
            case 0x3: push(b > ar_r32(caddr)); continue;
            case 0x4: push(b < ar_r32(caddr)); continue;
            case 0x5: push(b == ar_r32(caddr)); continue;
            case 0x6: push(b != ar_r32(caddr)); continue;
            case 0x7: case 0x8: case 0x9: case 0xA: {
                const uint32_t chk = ar_r16(caddr) & ~(b >> 16) & 0xFFFFu;
                const uint32_t y = b & 0xFFFFu;
                const unsigned t = op >> 4;
                push(t == 0x7 ? y > chk : t == 0x8 ? y < chk : t == 0x9 ? y == chk : y != chk);
                continue;
            }
            case 0xB: offset = ar_r32(x + offset); continue;
            case 0xE: {
                // b bytes from the following words, each word stored as a
                // little-endian u32 as melonDS stores it.
                uint32_t dst = x + offset, left = b;
                while (left >= 8 && code + 1 < n) {
                    ar_w32(dst, w[code]); dst += 4;
                    ar_w32(dst, w[code + 1]); dst += 4;
                    code += 2;
                    left -= 8;
                }
                if (left > 0 && code + 1 < n) {
                    uint8_t bytes[8];
                    for (int i = 0; i < 8; ++i)
                        bytes[i] = (uint8_t)(w[code + (size_t)(i >> 2)] >> (8 * (i & 3)));
                    int k = 0;
                    if (left >= 4) { ar_w32(dst, w[code]); dst += 4; k = 4; left -= 4; }
                    while (left > 0) { ar_w8(dst++, bytes[k++]); --left; }
                    code += 2;
                }
                continue;
            }
            case 0xF: {
                uint32_t src = offset, dst = x, left = b;
                while (left >= 4) { ar_w32(dst, ar_r32(src)); src += 4; dst += 4; left -= 4; }
                while (left > 0) { ar_w8(dst++, ar_r8(src++)); --left; }
                continue;
            }
            default: break;
        }
        switch (op) {
            case 0xC0:
                loopstart = code; loopcount = b; loopcond = cond; loopcondstack = condstack;
                break;
            case 0xC5:
                ++c5count;
                if (!cond) break;
                push((c5count & (b & 0xFFFFu)) == (b >> 16));
                break;
            case 0xC6: ar_w32(b, offset); break;
            case 0xD0: cond = condstack & 1u; condstack >>= 1; break;
            case 0xD1:
                if (loopcount > 0) { --loopcount; code = loopstart; }
                else { cond = loopcond; condstack = loopcondstack; }
                break;
            case 0xD2:
                if (loopcount > 0) { --loopcount; code = loopstart; }
                else { offset = 0; datareg = 0; condstack = 0; cond = 1; }
                break;
            case 0xD3: offset = b; break;
            case 0xD4: {
                const uint32_t sh = b & 0xFFu;
                switch (a & 0xFFu) {
                    case 0x00: datareg += b; break;
                    case 0x01: datareg |= b; break;
                    case 0x02: datareg &= b; break;
                    case 0x03: datareg ^= b; break;
                    case 0x04: datareg = sh > 31 ? 0u : datareg << sh; break;
                    case 0x05: datareg = sh > 31 ? 0u : datareg >> sh; break;
                    case 0x06: {
                        const unsigned r = b & 0x1Fu;
                        if (r) datareg = (datareg >> r) | (datareg << (32 - r));
                        break;
                    }
                    case 0x07:
                        datareg = (uint32_t)(sh > 31 ? ((int32_t)datareg >> 31) : ((int32_t)datareg >> sh));
                        break;
                    case 0x08: datareg *= b; break;
                    default: break;
                }
                break;
            }
            case 0xD5: datareg = b; break;
            case 0xD6: ar_w32(b + offset, datareg); offset += 4; break;
            case 0xD7: ar_w16(b + offset, datareg & 0xFFFFu); offset += 2; break;
            case 0xD8: ar_w8(b + offset, datareg & 0xFFu); offset += 1; break;
            case 0xD9: datareg = ar_r32(b + offset); break;
            case 0xDA: datareg = ar_r16(b + offset); break;
            case 0xDB: datareg = ar_r8(b + offset); break;
            case 0xDC: offset += b; break;
            default: return;   // C4, and anything melonDS does not know: it stops the code
        }
    }
}

// The compiled enabled entries, rebuilt when the stored text changes.
struct ArLive {
    std::string src;
    std::vector<ArProg> progs;
    uint32_t hash = 0;
};
ArLive g_ar_live;

void ar_refresh_locked() {
    if (g_ar_live.src == g_set.ar_codes) return;
    g_ar_live.src = g_set.ar_codes;
    g_ar_live.progs.clear();
    uint32_t h = 2166136261u;
    for (const ArEntry& e : ar_entries_parse(ar_from_store(g_ar_live.src))) {
        if (!e.on) continue;
        ArProg p = ar_compile(e.text);
        if (p.w.empty()) continue;
        auto mix = [&](uint32_t v) { for (int i = 0; i < 4; ++i) h = (h ^ ((v >> (8 * i)) & 0xFF)) * 16777619u; };
        for (uint32_t v : p.w) mix(v);
        g_ar_live.progs.push_back(std::move(p));
    }
    g_ar_live.hash = g_ar_live.progs.empty() ? 0u : (h ? h : 1u);
}

void tab_action_replay() {
    if (!tab_begin("Action Replay")) return;
    guide("Action Replay cheat codes. Offline only. While a code is on, scores aren't "
          "reported. Recordings don't save codes, so a replay may not match.");
    static char name_buf[48] = "";
    static char text_buf[2048] = "";
    static int editing = -1;
    static char set_name[48] = "";
    static int set_sel = -1;
    static std::string status;
    std::vector<ArEntry> v = ar_current();
    bool dirty = false;

    if (lb_ar_hash_live() != 0) {
        if (lb_ar_active())
            ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.3f, 1.0f),
                               "Codes are on: scores won't be reported.");
        else
            ImGui::TextColored(ImVec4(1.0f, 0.5f, 0.3f, 1.0f),
                               "Codes are ticked but paused: offline only.");
    } else {
        ImGui::TextDisabled("No code is ticked.");
    }
    ImGui::Separator();
    ImGui::TextUnformatted("Codes");
    if (v.empty()) ImGui::TextDisabled("(none yet: add one below, or Import)");
    int del = -1;
    for (int i = 0; i < (int)v.size(); ++i) {
        ImGui::PushID(i);
        if (ImGui::Checkbox("##on", &v[(size_t)i].on)) dirty = true;
        ImGui::SameLine();
        const ArProg pr = ar_compile(v[(size_t)i].text);
        ImGui::Text("%s  (%d line%s)", v[(size_t)i].name.c_str(), pr.lines(),
                    pr.lines() == 1 ? "" : "s");
        ImGui::SameLine();
        if (ImGui::SmallButton("Edit")) {
            editing = i;
            std::snprintf(name_buf, sizeof name_buf, "%s", v[(size_t)i].name.c_str());
            std::snprintf(text_buf, sizeof text_buf, "%s", v[(size_t)i].text.c_str());
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("Delete")) del = i;
        if (pr.unknown) {
            ImGui::TextColored(ImVec4(1.0f, 0.5f, 0.3f, 1.0f),
                               "    %d bad or unsupported line(s); first: %s",
                               pr.unknown, pr.unknown_first.c_str());
        }
        ImGui::PopID();
    }
    if (del >= 0) {
        v.erase(v.begin() + del);
        if (editing == del) editing = -1;
        else if (editing > del) --editing;
        dirty = true;
    }

    ImGui::Separator();
    ImGui::TextUnformatted(editing >= 0 ? "Edit code" : "Add code");
    ImGui::InputText("Name", name_buf, sizeof name_buf);
    ImGui::InputTextMultiline("##artext", text_buf, sizeof text_buf, ImVec2(-FLT_MIN, 110.0f));
    help("One line per code, two 8-digit hex words: 02012345 000003E7\n"
         "Blank lines and lines starting with # are ignored.");
    if (ImGui::Button(editing >= 0 ? "Save changes" : "Add")) {
        ArEntry e;
        e.name = ar_clean_name(name_buf);
        for (const std::string& l : ar_lines(text_buf)) {
            const std::string t = ar_trim(l);
            if (!t.empty()) e.text += t + "\n";
        }
        if (editing >= 0 && editing < (int)v.size()) { e.on = v[(size_t)editing].on; v[(size_t)editing] = e; }
        else v.push_back(e);
        editing = -1;
        name_buf[0] = text_buf[0] = 0;
        dirty = true;
    }
    if (editing >= 0) {
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) { editing = -1; name_buf[0] = text_buf[0] = 0; }
    }

    ImGui::Separator();
    ImGui::TextUnformatted("Import / export");
    const std::string file = settings_path("ar_codes.txt");
    if (ImGui::Button("Import ar_codes.txt")) {
        FILE* f = std::fopen(file.c_str(), "rb");
        if (!f) status = "Import: " + file + " was not found.";
        else {
            std::string t;
            char b[4096];
            size_t n;
            while ((n = std::fread(b, 1, sizeof b, f)) > 0) t.append(b, n);
            std::fclose(f);
            std::vector<ArEntry> in = ar_entries_parse(t);
            for (ArEntry& e : in) { e.name = ar_clean_name(e.name); e.on = false; v.push_back(e); }
            status = "Imported " + std::to_string(in.size()) + " code(s), not ticked.";
            dirty = true;
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Export ar_codes.txt")) {
        FILE* f = std::fopen(file.c_str(), "wb");
        if (!f) status = "Export: could not write " + file;
        else {
            const std::string t = ar_entries_write(v, false);
            std::fwrite(t.data(), 1, t.size(), f);
            std::fclose(f);
            status = "Exported " + std::to_string(v.size()) + " code(s) to " + file;
        }
    }
    help("A text file in the game folder in the usual Action Replay layout:\n"
         "[Name] on its own line, then the code lines.");

    ImGui::Separator();
    ImGui::TextUnformatted("Code sets");
    std::vector<ArSet> sets = ar_sets_parse();
    const char* shown = (set_sel >= 0 && set_sel < (int)sets.size()) ? sets[(size_t)set_sel].name.c_str() : "(choose a set)";
    ImGui::SetNextItemWidth(220.0f);
    if (ImGui::BeginCombo("##arsets", shown)) {
        for (int i = 0; i < (int)sets.size(); ++i)
            if (ImGui::Selectable(sets[(size_t)i].name.c_str(), i == set_sel)) {
                set_sel = i;
                std::snprintf(set_name, sizeof set_name, "%s", sets[(size_t)i].name.c_str());
            }
        ImGui::EndCombo();
    }
    ImGui::InputText("Set name", set_name, sizeof set_name);
    if (ImGui::Button("Save set")) {
        const std::string nm = ar_clean_name(set_name);
        ArSet s{nm, ar_entries_write(v, true)};
        bool found = false;
        for (ArSet& x : sets) if (x.name == nm) { x = s; found = true; }
        if (!found) sets.push_back(s);
        status = ar_sets_write(sets) ? "Saved set " + nm + "." : "Too many saved sets: delete one.";
        for (int i = 0; i < (int)sets.size(); ++i) if (sets[(size_t)i].name == nm) set_sel = i;
    }
    ImGui::SameLine();
    if (ImGui::Button("Load set") && set_sel >= 0 && set_sel < (int)sets.size()) {
        v = ar_entries_parse(sets[(size_t)set_sel].body);
        status = "Loaded set " + sets[(size_t)set_sel].name + ".";
        editing = -1;
        dirty = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("Delete set") && set_sel >= 0 && set_sel < (int)sets.size()) {
        status = "Deleted set " + sets[(size_t)set_sel].name + ".";
        sets.erase(sets.begin() + set_sel);
        ar_sets_write(sets);
        set_sel = -1;
    }
    ImGui::SameLine();
    if (ImGui::Button("Reset (clear all codes)")) {
        v.clear();
        editing = -1;
        status = "All codes cleared.";
        dirty = true;
    }
    if (!status.empty()) ImGui::TextDisabled("%s", status.c_str());
    if (dirty && !ar_commit(v)) status = "Too many codes for the settings file: delete some.";
    tab_end();
}

void tab_cheats() {
    if (!tab_begin("Cheats")) return;


    // Hotwire Anything moved to the Enhancements tab, as one option of the
    // Hotwire targets dropdown: it and Patch the glitch are mutually
    // exclusive, and one setting states that without two checkboxes that can
    // disagree. The three-line notice that said so here has served its turn.
    //
    // The cartridge's own cheats. docs/171: record i of the table at
    // 0x02125FF4 names cheat i, and func_020088D4's jump table reads
    // flags[i] for every case 0..17 -- so the mapping is the game's, not a
    // guess. Verified live: setting flags[0] revealed the whole minimap.
    // BR-0011: the host's cheats ride in the rules datagram's S page, and a
    // joiner plays with those, not its own.
    ImGui::TextDisabled("Online, the host's cheats apply to everyone (Multiplayer: Prevent Phantom Ties).");
    ImGui::Spacing();
    const bool cheat_lock = host_locked();
    host_lock_note(cheat_lock);
    if (ImGui::BeginTable("cheats", 3,
                          ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
                          ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("Cheat");
        ImGui::TableSetupColumn("Code");
        ImGui::TableSetupColumn("Flag");
        ImGui::TableHeadersRow();
        for (int i = 0; i < kCheatCount; ++i) {
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::PushID(i);
            if (cheat_lock) {
                bool hv = (g_hs.cheats >> i) & 1u;   // BR-0011: the host's, locked
                ImGui::BeginDisabled();
                ImGui::Checkbox(kCheats[i].name, &hv);
                ImGui::EndDisabled();
            } else {
                ImGui::Checkbox(kCheats[i].name, &g_set.cheat[i]);
            }
            ImGui::PopID();
            ImGui::TableSetColumnIndex(1);
            ImGui::TextDisabled("%s", kCheats[i].code);
            ImGui::TableSetColumnIndex(2);
            ImGui::TextDisabled("flags[%d]", i);
        }
        ImGui::EndTable();
    }
    badge(WIRED);
    ImGui::Spacing();
    host_lock_begin(cheat_lock);
    if (ImGui::Button("Enable every cheat")) {
        for (int i = 0; i < kCheatCount; ++i) g_set.cheat[i] = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("Disable every cheat")) {
        for (int i = 0; i < kCheatCount; ++i) g_set.cheat[i] = false;
    }
    host_lock_end(cheat_lock);
    ImGui::Spacing();
    // docs/406: each gameplay cheat tests that the unit is the local
    // player's (owner byte against FUN_020A2230's); kAiCheats passes that
    // test for every owner. Super Magic and Long Range Magic have no test.
    // docs/433: one choice of who the ticked cheats help: you (the game's own),
    // you and the AI (docs/406), or the AI only (a handicap).
    ImGui::Text("The Cheats Help");
    {
        const char* who[] = {"Me (vanilla)", "Me and the AI", "The AI only"};
        int w = !g_set.ai_cheats ? 0 : (g_set.ai_cheats_only ? 2 : 1);
        ImGui::Combo("##cheats_help", &w, who, IM_ARRAYSIZE(who));
        g_set.ai_cheats = w != 0;
        g_set.ai_cheats_only = w == 2;
    }
    help("Who gets the gameplay cheats ticked above. \"The AI only\" makes\n"
         "the game harder. Super Magic and Long Range Magic always help\n"
         "everyone. With \"The AI only\", Reveal Map, Show Enemies and the\n"
         "Show Minikit, LEGO Studs and Red Bricks cheats are\n"
         "not applied (the computer plays without fog). Not online.");
    badge(WIRED);

    ImGui::Separator();
    // docs/407: WHAT A PROFILE EARNS, set where the game keeps it. The live
    // state is the UnlockableManager (*0x021585A8): four 289-bit arrays,
    // committed A/B at +4/+0x14 and their working copies at +0x24/+0x34, one
    // bit per collectable slot (A = unlocked, B = bought or owned). The game
    // builds the save from them at its next save; it is not written here.
    // Campaigns are each mission's +0x15F and the 91-bit array at 0x02154E18.
    // apply_unlocks in lb_patches.cpp; only ever SETS, so unticking a box
    // locks nothing again.
    ImGui::Text("Unlocks");
    help("Unlocks on the current profile, saved at the game's next save.\n"
         "Unticking doesn't lock anything again.");
    ImGui::Checkbox("Unlock All Units", &g_set.unlock_units);
    help("All 85 characters and vehicles, so every unit can go in a\n"
         "Custom Army (Santa too).");
    badge(WIRED);
    ImGui::Checkbox("Unlock All Maps", &g_set.unlock_maps);
    help("All 30 Free Play and multiplayer maps.");
    badge(WIRED);
    ImGui::Checkbox("Unlock All Cheat Codes", &g_set.unlock_extras);
    help("All 18 red-brick cheats, ready in Extras > Cheat Codes.");
    badge(WIRED);
    ImGui::Checkbox("Unlock All Concept Art", &g_set.unlock_art);
    help("All 66 pieces in Extras > Concept Art.");
    badge(WIRED);
    ImGui::Checkbox("Complete Every Campaign", &g_set.unlock_campaigns);
    help("Marks all 90 story missions done and unlocks every cutscene.");
    badge(WIRED);

    ImGui::Spacing();
    if (ImGui::Button("Unlock All")) {
        g_set.unlock_units = g_set.unlock_extras = g_set.unlock_maps =
            g_set.unlock_art = g_set.unlock_campaigns = true;
    }
    help("Ticks every box above. Handy for getting a new profile ready\n"
         "for online play.");
    badge(WIRED);
    tab_end();
}

void tab_input() {
    if (!tab_begin("Input")) return;
    bindings_init_once();

    ImGui::TextDisabled("Click a binding to rebind; Esc cancels.");
    badge(WIRED);
    ImGui::Separator();

    // docs/383/385: the battle shortcuts. Each runs the cartridge's own
    // callback for the button (lb_patches.cpp, view_update_override).
    ImGui::Checkbox("Battle shortcuts", &g_set.quick_keys);
    help("Right-click also deselects. Mouse 5 (forward) opens the blue brick\n"
         "menu and Mouse 4 (back) the red, yellow or white one; change\n"
         "them under Shortcut keys.\n"
         "Item keys pick that item from the red, yellow or white brick menu\n"
         "(a building or spell, left to right); with Shift, items 10-18.\n"
         "The keypad's digits always work too. Keys bound to DS buttons keep\n"
         "working as those buttons.");
    if (ImGui::TreeNode("Shortcut keys")) {   // SG-0049
        static const char* const kQuickNames[12] = {
            "Item 1", "Item 2", "Item 3", "Item 4", "Item 5", "Item 6", "Item 7", "Item 8", "Item 9",
            "Deselect", "Open blue menu", "Open red/yellow menu"};
        for (int i = 0; i < 12; ++i) {
            ImGui::PushID(i);
            const char* name = g_rebinding_quick == i ? "press a key..."
                               : g_set.quick_bind[i] ? SDL_GetScancodeName((SDL_Scancode)g_set.quick_bind[i])
                                                     : "(none)";
            if (ImGui::Button(name, ImVec2(120.0f * g_ui_scale, 0))) {
                g_rebinding_quick = i;
                g_rebinding_quick_mouse = -1;
            }
            ImGui::SameLine();
            // SG-0074: and a mouse button (middle, right, Mouse 4, Mouse 5).
            const char* mname = g_rebinding_quick_mouse == i ? "press a button..."
                                : mouse_button_name(g_set.quick_mouse[i]);
            if (ImGui::Button(mname, ImVec2(120.0f * g_ui_scale, 0))) {
                g_rebinding_quick_mouse = i;
                g_rebinding_quick = -1;
            }
            ImGui::SameLine();
            ImGui::TextUnformatted(kQuickNames[i]);
            ImGui::PopID();
        }
        if (ImGui::Button("Default keys")) {
            const Settings d;
            for (int i = 0; i < 12; ++i) {
                g_set.quick_bind[i] = d.quick_bind[i];
                g_set.quick_mouse[i] = d.quick_mouse[i];
            }
        }
        ImGui::TextDisabled("Click a key or mouse button to change it; Esc cancels,\n"
                            "Delete clears. The left button is the touch screen and\n"
                            "cannot be bound.");
        ImGui::TreePop();
    }
    // docs/506: Jaime A. Vives' controls, nothing bound until the player binds it.
    if (ImGui::TreeNode("Jaime A. Vives' controls")) {
        ImGui::TextDisabled("From Jaime A. Vives' LEGO Battles PC port. Nothing is bound\n"
                            "until you bind it. Each uses the game's own buttons and\n"
                            "inputs, so all are safe online.");
        for (int i = 0; i < kV2N; ++i) {
            ImGui::PushID(1000 + i);
            char kn[64];
            const char* name = g_rebinding_v2 == i ? "press a key..." : v2_key_name(g_set.v2_key[i], kn, sizeof kn);
            if (ImGui::Button(name, ImVec2(120.0f * g_ui_scale, 0))) {
                g_rebinding_v2 = i;
                g_rebinding_v2_mouse = -1;
            }
            ImGui::SameLine();
            const char* mname = g_rebinding_v2_mouse == i ? "press a button..." : mouse_button_name(g_set.v2_mouse[i]);
            if (ImGui::Button(mname, ImVec2(120.0f * g_ui_scale, 0))) {
                g_rebinding_v2_mouse = i;
                g_rebinding_v2 = -1;
            }
            ImGui::SameLine();
            ImGui::TextUnformatted(kV2Names[i]);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", kV2Help[i]);
            ImGui::PopID();
        }
        if (ImGui::Button("Use Jaime's keys")) v2_jaime_keys();
        help("Binds his layout: Space camera to your hero, M music, H stop,\n"
             "X attack, U unload, E hero, B builder, Q army, Ctrl+1-3 store and\n"
             "F1-F3 select control groups, middle-drag pan, right-click a minimap\n"
             "to send. Those keys and buttons leave the shortcuts above they were\n"
             "on; in a battle X, Q and F1 are his rather than DS B, DS L and this\n"
             "menu, which keep them everywhere else.");
        ImGui::SameLine();
        if (ImGui::Button("Clear all")) {
            for (int i = 0; i < kV2N; ++i) g_set.v2_key[i] = g_set.v2_mouse[i] = 0;
        }
        ImGui::TreePop();
    }
    // SG-0027: pause and frame advance, for slow play and tool-assisted runs.
    ImGui::Checkbox("TAS controls", &g_set.tas_keys);
    help("F5: pause or resume. F6 while paused: advance one frame.\n"
         "Offline only.");
    // BR-0041: Tab fast-forward inside a battle.
    ImGui::Checkbox("Hold Tab to fast-forward battles", &g_set.ff_battle);
    badge(WIRED);
    help("Holding Tab used to speed up only the menus: in a battle the\n"
         "emulator was already the limit. Now it runs several game frames\n"
         "for each one drawn. Single-player only; ignored online and while\n"
         "a demo is recording or replaying, so nothing can go out of step.");
    if (g_set.ff_battle) {
        ImGui::SliderInt("Fast-forward speed", &g_set.ff_speed, 2, 8, "%dx");
        if (g_set.ff_speed < 2) g_set.ff_speed = 2;
        if (g_set.ff_speed > 8) g_set.ff_speed = 8;
    }
    ImGui::Checkbox("Number keys pick from the open blue menu", &g_set.quick_keys_blue);
    help("When the blue brick menu is open, 1-9 pick from it instead.");
    ImGui::Checkbox("Keep brick menus open when a unit dies", &g_set.tabs_stay_open);
    help("An open blue, red or yellow brick menu used to close whenever a\n"
         "selected unit died. It now stays open while the units left in the\n"
         "selection still have items in it, and closes if they have none.\n"
         "Only changes your menu; nothing is sent to other players.");
    ImGui::Checkbox("Attack Move", &g_set.attack_move);
    help("Attack from the blue brick, then tap the ground near the enemy:\n"
         "the order goes to the nearest enemy you can see within 4 cells\n"
         "of the tap (units before buildings). Enemies hidden by fog are\n"
         "never picked. With none in reach the tap does what it always did.\n"
         "A tap on a unit or building is not changed. Safe online: the\n"
         "order is chosen on your machine before it is sent.");
    ImGui::Checkbox("Clickable top screen", &g_set.cancel_queue_click);
    help("Click the Top Screen panel like a touch screen: cancel a queued\n"
         "unit (bricks back), drop a unit from the selection, or move the\n"
         "camera on the minimap. Safe online. Needs the Top Screen panel.");
    ImGui::Separator();
    {   // SG-0012: swap the two screens, from a key or this button.
        const char* key = g_rebinding_swap
                              ? "press a key..."
                              : (g_set.swap_key ? SDL_GetScancodeName((SDL_Scancode)g_set.swap_key)
                                                : "(none)");
        char label[64];
        std::snprintf(label, sizeof label, "Swap screens key: %s###swapkey",
                      (key && *key) ? key : "(none)");
        if (ImGui::Button(label)) g_rebinding_swap = !g_rebinding_swap;
        ImGui::SameLine();
        {   // SG-0012: the DS layouts only; Enhanced has one field, not two screens
            const bool enh = g_set.enhanced;
            if (enh) ImGui::BeginDisabled();
            if (ImGui::Button("Swap screens")) lb_request_swap_screens();
            if (enh) ImGui::EndDisabled();
            if (enh && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip("Only in DS Vanilla. Enhanced has one screen.");
        }
        ImGui::SameLine();
        if (ImGui::Button("Clear key")) g_set.swap_key = 0;
        help("DS Vanilla only: swaps the two screens. Press again to swap back.\n"
             "No key is set by default.");
        badge(WIRED);
    }
    ImGui::Separator();

    if (ImGui::BeginTable("binds", 4,
                          ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
                          ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("DS button");
        ImGui::TableSetupColumn("Key");
        ImGui::TableSetupColumn("Controller");
        ImGui::TableSetupColumn("Shipped key");
        ImGui::TableHeadersRow();
        for (int i = 0; i < kActionCount; ++i) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(kActions[i].name);

            ImGui::TableNextColumn();
            ImGui::PushID(i);
            const char* label =
                (g_rebinding == i)
                    ? "press a key..."
                    : SDL_GetScancodeName((SDL_Scancode)g_binding[i]);
            if (ImGui::Button((label && *label) ? label : "(none)",
                              ImVec2(-FLT_MIN, 0.0f)))
                g_rebinding = (g_rebinding == i) ? -1 : i;
            ImGui::PopID();

            ImGui::TableNextColumn();
            ImGui::PushID(1000 + i);
            const char* pad =
                (g_rebinding_pad == i)
                    ? "press a button..."
                    : SDL_GameControllerGetStringForButton(
                          (SDL_GameControllerButton)g_pad_binding[i]);
            if (ImGui::Button((pad && *pad) ? pad : "(none)", ImVec2(-FLT_MIN, 0.0f)))
                g_rebinding_pad = (g_rebinding_pad == i) ? -1 : i;
            ImGui::PopID();

            ImGui::TableNextColumn();
            ImGui::TextDisabled(
                "%s", SDL_GetScancodeName((SDL_Scancode)kActions[i].default_scancode));
        }
        ImGui::EndTable();
    }

    ImGui::Spacing();
    if (ImGui::Button("Reset all to shipped")) {
        for (int i = 0; i < kActionCount; ++i) {
            g_binding[i] = kActions[i].default_scancode;
            g_pad_binding[i] = kActions[i].default_pad;
        }
        g_rebinding = g_rebinding_pad = -1;
    }
    ImGui::SameLine();
    if (ImGui::Button("Save bindings")) settings_save();
    // CORRECTED IN PLACE. This said "Settings are saved on demand, not
    // automatically", which described neither file: the bindings were on
    // demand and everything else had been autosaving to settings.json all
    // along. A panel that misdescribes where a setting goes is as much an
    // unfinished control as one that is not wired at all.
    //
    // The touch screen is the mouse and is not rebindable: the main window is
    // the stylus by design.
    help("Bindings save only when you press this.\n"
         "All other settings save automatically.");
    badge(WIRED);
    ImGui::SameLine();
    ImGui::TextDisabled("to %s", kSettingsFile);
    tab_end();
}

void account_status_line();   // docs/501, below
// SG-0151: COMMUNITY ANNOUNCEMENTS. The main server keeps up to ten posts by
// the moderators (GET /news; services/master-server-cloudflare). They are
// read once at startup and every 10 minutes while the game runs, shown under
// Network > Multiplayer, and a post newer than the last one announced gets a
// notice once. A moderator signed in with Discord can post and take one down
// there (the server checks who may). LB_NEWS=0 turns the reading off (the
// harness sets LB_UPDATE_CHECK=0, which does too); LB_NEWS_HOST=host:port
// reads another server (tests).
struct NewsItem { int id = 0; long long time = 0; std::string title, text, by; };
std::mutex g_news_mu;
std::vector<NewsItem> g_news;            // under g_news_mu
std::string g_news_note;                 // under g_news_mu
std::atomic<bool> g_news_busy{false};
std::atomic<int> g_news_gen{0};
static void news_host(std::string* host, int* port) {
    *host = "lbserver.viosarcade.xyz";
    *port = 80;
    if (const char* v = std::getenv("LB_NEWS_HOST")) {
        const char* c = std::strrchr(v, ':');
        if (c) { host->assign(v, (size_t)(c - v)); *port = std::atoi(c + 1); }
        else *host = v;
    }
}
static bool news_enabled() {
    const char* n = std::getenv("LB_NEWS");
    if (n) return n[0] != '0';
    const char* u = std::getenv("LB_UPDATE_CHECK");
    return !(u && u[0] == '0') || std::getenv("LB_NEWS_HOST");
}
// One JSON string value starting at the quote at s[i]; i moves past it.
static std::string news_jstr(const std::string& s, size_t& i) {
    std::string out;
    if (i >= s.size() || s[i] != '"') return out;
    for (++i; i < s.size() && s[i] != '"'; ++i) {
        char c = s[i];
        if (c == '\\' && i + 1 < s.size()) {
            c = s[++i];
            if (c == 'n') c = '\n';
            else if (c == 't') c = ' ';
            else if (c == 'u' && i + 4 < s.size()) {
                const unsigned cp = (unsigned)std::strtoul(s.substr(i + 1, 4).c_str(), nullptr, 16);
                i += 4;
                if (cp < 0x80) out += (char)cp;
                else if (cp < 0x800) { out += (char)(0xC0 | (cp >> 6)); out += (char)(0x80 | (cp & 0x3F)); }
                else { out += (char)(0xE0 | (cp >> 12)); out += (char)(0x80 | ((cp >> 6) & 0x3F)); out += (char)(0x80 | (cp & 0x3F)); }
                continue;
            }
        }
        out += c;
    }
    ++i;
    return out;
}
static std::vector<NewsItem> news_parse(const std::string& r) {
    std::vector<NewsItem> out;
    size_t i = r.find("\"news\":[");
    if (i == std::string::npos) return out;
    i += 8;
    while (i < r.size() && r[i] != ']') {
        if (r[i] != '{') { ++i; continue; }
        NewsItem it;
        ++i;
        while (i < r.size() && r[i] != '}') {
            if (r[i] != '"') { ++i; continue; }
            const std::string key = news_jstr(r, i);
            while (i < r.size() && (r[i] == ':' || r[i] == ' ')) ++i;
            if (i < r.size() && r[i] == '"') {
                const std::string v = news_jstr(r, i);
                if (key == "title") it.title = v;
                else if (key == "text") it.text = v;
                else if (key == "by") it.by = v;
            } else {
                const long long v = std::strtoll(r.c_str() + i, nullptr, 10);
                if (key == "id") it.id = (int)v;
                else if (key == "time") it.time = v;
                while (i < r.size() && r[i] != ',' && r[i] != '}') ++i;
            }
        }
        if (it.id > 0 && !it.title.empty()) out.push_back(it);
        if (out.size() >= 10) break;
    }
    return out;
}
static std::string news_json_esc(const char* t) {
    std::string o;
    for (const char* p = t; *p; ++p) {
        const unsigned char c = (unsigned char)*p;
        if (c == '"' || c == '\\') { o += '\\'; o += (char)c; }
        else if (c == '\n') o += "\\n";
        else if (c >= 0x20) o += (char)c;
    }
    return o;
}
// kind 0: read; 1: post {title,text}; 2: remove {id}.
static void news_run(int kind, std::string body) {
    std::string host;
    int port = 80;
    news_host(&host, &port);
    std::vector<char> buf(1u << 16);
    std::string note;
    if (kind != 0) {
        const int n = lb_net_http_post(host.c_str(), port, kind == 1 ? "/news" : "/news/remove",
                                       body.c_str(), buf.data(), (int)buf.size());
        const std::string r = n >= 0 ? std::string(buf.data(), (size_t)n) : std::string();
        if (n < 0) note = std::string("Could not reach the server (") + buf.data() + ").";
        else if (r.find("\"ok\":true") != std::string::npos) note = kind == 1 ? "Posted." : "Taken down.";
        else {
            size_t k = r.find("\"error\":");
            note = "Refused";
            if (k != std::string::npos) { k += 8; note += ": " + news_jstr(r, k); }
        }
    }
    const int n = lb_net_http_get(host.c_str(), port, "/news", buf.data(), (int)buf.size());
    {
        std::lock_guard<std::mutex> lk(g_news_mu);
        if (n >= 0) g_news = news_parse(std::string(buf.data(), (size_t)n));
        else if (note.empty()) note = std::string("Could not read the announcements (") + buf.data() + ").";
        std::fprintf(stderr, "[lb_news] %s: %d announcement(s)%s%s%s\n", host.c_str(), n >= 0 ? (int)g_news.size() : -1,
                     g_news.empty() ? "" : ", newest #", g_news.empty() ? "" : std::to_string(g_news.front().id).c_str(),
                     note.empty() ? "" : (" (" + note + ")").c_str());
        std::fflush(stderr);
        g_news_note = note;
    }
    ++g_news_gen;
    g_news_busy = false;
}
static void news_start(int kind, const std::string& body) {
    if (g_news_busy.exchange(true)) return;
    std::thread(news_run, kind, body).detach();
}
static void news_tick() {
    static double next_at = 2.0;   // a moment after startup
    static int seen_gen = 0;
    if (!news_enabled()) return;
    const double now = ImGui::GetCurrentContext() ? ImGui::GetTime() : 0.0;
    if (now >= next_at && !g_news_busy.load()) {
        next_at = now + 600.0;
        news_start(0, "");
    }
    const int gen = g_news_gen.load();
    if (gen == seen_gen) return;
    seen_gen = gen;
    std::lock_guard<std::mutex> lk(g_news_mu);
    if (!g_news.empty() && g_news.front().id > g_set.news_seen) {
        const std::string t = std::string("Announcement: ") + lb_swear_shown(g_news.front().title.c_str()) +
                              " (Esc > Network > Multiplayer)";
        lb_overlay_notice(t.c_str());
        g_set.news_seen = g_news.front().id;
    }
}
static void news_draw() {
    ImGui::SeparatorText("Community announcements");
    std::vector<NewsItem> items;
    std::string note;
    {
        std::lock_guard<std::mutex> lk(g_news_mu);
        items = g_news;
        note = g_news_note;
    }
    ImGui::BeginDisabled(g_news_busy.load());
    if (ImGui::Button("Refresh announcements")) news_start(0, "");
    ImGui::EndDisabled();
    if (!note.empty()) { ImGui::SameLine(); ImGui::TextDisabled("%s", note.c_str()); }
    if (items.empty()) ImGui::TextDisabled("No announcements.");
    for (const NewsItem& it : items) {
        char when[32] = "";
        const std::time_t tt = (std::time_t)it.time;
        if (std::tm* lt = std::localtime(&tt)) std::strftime(when, sizeof when, "%Y-%m-%d", lt);
        ImGui::PushID(it.id);
        ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.35f, 1.0f), "#%d %s", it.id, lb_swear_shown(it.title.c_str()));
        ImGui::SameLine();
        ImGui::TextDisabled("%s%s%s", when, it.by.empty() ? "" : " - ", lb_swear_shown(it.by.c_str()));
        ImGui::TextWrapped("%s", lb_swear_shown(it.text.c_str()));
        ImGui::PopID();
    }
    if (ImGui::TreeNode("Moderators: post an announcement")) {
        static char title[81] = "", text[601] = "";
        static int remove_id = 0;
        ImGui::InputText("Title", title, sizeof title);
        ImGui::InputTextMultiline("Text", text, sizeof text, ImVec2(-1.0f, ImGui::GetTextLineHeight() * 5));
        ImGui::BeginDisabled(g_news_busy.load() || !title[0] || !text[0]);
        if (ImGui::Button("Post")) {
            news_start(1, std::string("{\"title\":\"") + news_json_esc(title) + "\",\"text\":\"" +
                              news_json_esc(text) + "\"}");
            title[0] = text[0] = '\0';
        }
        ImGui::EndDisabled();
        ImGui::InputInt("Announcement number", &remove_id);
        ImGui::BeginDisabled(g_news_busy.load() || remove_id <= 0);
        if (ImGui::Button("Take it down")) news_start(2, "{\"id\":" + std::to_string(remove_id) + "}");
        ImGui::EndDisabled();
        help("Only the server's moderators, signed in with Discord, can post or\n"
             "take down; anyone else's request is refused. The number of each\n"
             "post is shown in the list as #N.");
        ImGui::TreePop();
    }
}

void tab_multiplayer() {
    if (!tab_begin("Multiplayer")) return;
    account_status_line();
    guide("Pick a server and how you connect. One player hosts; the others join from "
          "the game's menu. Match the host's Both servers and fast link settings. "
          "The relay kicks in if a direct link fails.");
    ImGui::Checkbox("Lobby Shows the Current Map", &g_set.lobby_map_fix);
    help("The game's lobby can keep showing the previous match's map until the\n"
         "host picks again. On: the label follows the lobby's map. Looks only.");
    badge(WIRED);
    ImGui::SameLine();
    ImGui::Checkbox("Show the Lobby's Server", &g_set.lobby_server_label);
    help("While hosting or joined, a line in the lobby names the server it is on.");
    badge(WIRED);

    // SG-0155: one switch for the agreed rules, without undoing the player's own.
    {
        const bool was = g_set.tourney_rules;
        ImGui::Checkbox("Tournament Rules", &g_set.tourney_rules);
        if (g_set.tourney_rules != was) {
            lb_balance_custom_touch();
            lb_settings_save();
        }
        help("On: every option that changes the game plays at its default, here\n"
             "and in the lobbies you host -- the rule options, hotwire and\n"
             "transport options, the ranged boost, the red-brick cheats, the unit\n"
             "caps, the balance pack, Same Builders and your own Balance values.\n"
             "A Gold Brick is worth 400 bricks, the tournaments' rule (the game's is 1000).\n"
             "Your own choices are kept and come back when you turn it off.\n"
             "Not changed: performance (Native Game Logic, Faster CPU), looks,\n"
             "and the map and unit bans. A change waits until you leave a battle\n"
             "or lobby, as balance changes do.");
        badge(WIRED);
        if (lb_setting_tourney_rules() && !g_set.tourney_rules)
            ImGui::TextDisabled("Forced on by LB_TOURNEY_RULES.");
        else if (g_set.tourney_rules)
            ImGui::TextDisabled("Tournament Rules are on: gameplay options play at their defaults; Gold Bricks pay 400.");
    }
    news_draw();   // SG-0151

    // docs/469: the phantom tie. ESP's and EMP's stun length (Super Magic) and
    // every spell's range (Far Reaching) read the machine's OWN cheat flags, so
    // two DSes with different cheats run the same command differently.
    ImGui::Checkbox("Prevent Phantom Ties", &g_set.phantom_guard);
    help("A phantom tie is the two games of a match drifting apart. One cause\n"
         "is measured: spell stun length and range follow each machine's own\n"
         "cheats, so two players with different cheats see different fights.\n"
         "On (default): everyone plays the host's cheats. Off: each machine\n"
         "plays its own, as on a DS. As a host, yours applies to the lobby.");
    badge(WIRED);
    if (lb_rules_host_flags() >= 0)
        ImGui::TextDisabled("In this lobby, the host's: %s", lb_phantom_guard_live() ? "On" : "Off");

    // docs/400: the known servers by name; Custom shows the fields.
    {
        struct Known { const char* label; const char* host; int port; };
        static const Known kKnown[] = {
            {"lbserver.viosarcade.xyz", "lbserver.viosarcade.xyz", 80},
            {"king.legobattles.win", "king.legobattles.win", 28555},
        };
        const int nk = (int)(sizeof kKnown / sizeof kKnown[0]);
        int cur = nk;   // Custom
        for (int i = 0; i < nk; ++i)
            if (std::strcmp(g_set.master_host, kKnown[i].host) == 0 &&
                g_set.master_port == kKnown[i].port)
                cur = i;
        static bool custom_open = false;
        if (cur < nk) custom_open = false;
        // docs/419: "Both" is the first server with the second beside it.
        const bool both = g_set.master_both && cur == 0 && !custom_open;
        const char* shown = both ? "Both (default)"
                          : (cur < nk && !custom_open) ? kKnown[cur].label : "Custom";
        if (ImGui::BeginCombo("Master server", shown)) {
            for (int i = 0; i < nk; ++i)
                if (ImGui::Selectable(kKnown[i].label, cur == i && !custom_open && !both)) {
                    std::snprintf(g_set.master_host, sizeof g_set.master_host,
                                  "%s", kKnown[i].host);
                    g_set.master_port = kKnown[i].port;
                    g_set.master_both = false;
                    g_set.master_choice = true;   // docs/424
                    custom_open = false;
                }
            if (ImGui::Selectable("Both (default)", both)) {
                std::snprintf(g_set.master_host, sizeof g_set.master_host, "%s",
                              kKnown[0].host);
                g_set.master_port = kKnown[0].port;
                g_set.master_both = true;
                g_set.master_choice = true;   // docs/424
                custom_open = false;
            }
            if (ImGui::Selectable("Custom", (cur == nk || custom_open) && !both)) {
                custom_open = true;
                g_set.master_both = false;
                g_set.master_choice = true;   // docs/424
            }
            ImGui::EndCombo();
        }
        help("Where lobbies are listed. It also connects players, so most\n"
             "routers need no port forwarding. king.legobattles.win is run by\n"
             "another player and may be offline. Both uses both servers.");
        badge(WIRED);

        // docs/425 item 7: a ping per server -- one /health round trip each,
        // timed on a worker thread (as the game itself talks to it: HTTPS
        // when that is on). Once when the page first opens, then on demand.
        {
            struct Ping { std::string label; int ms = -2; };   // -2 not asked, -1 no answer
            static std::mutex mu;
            static std::vector<Ping> pings;
            static std::atomic<bool> busy{false};
            static bool asked = false;
            const bool go = ImGui::Button("Ping servers");
            if ((go || !asked) && !busy.exchange(true)) {
                asked = true;
                std::vector<std::pair<std::string, int>> targets;
                for (int i = 0; i < nk; ++i) targets.push_back({kKnown[i].host, kKnown[i].port});
                if (cur == nk) targets.push_back({g_set.master_host, g_set.master_port});
                {
                    std::lock_guard<std::mutex> lk(mu);
                    pings.clear();
                    for (auto& t : targets) pings.push_back({t.first, -2});
                }
                std::thread([targets]() {
                    for (size_t i = 0; i < targets.size(); ++i) {
                        static char buf[1024];
                        const auto t0 = std::chrono::steady_clock::now();
                        const int n = lb_net_http_get(targets[i].first.c_str(), targets[i].second,
                                                      "/health", buf, (int)sizeof buf);
                        const int ms = (int)std::chrono::duration_cast<std::chrono::milliseconds>(
                                           std::chrono::steady_clock::now() - t0).count();
                        const bool ok = n > 0 && std::strstr(buf, "\"ok\"") != nullptr;
                        std::lock_guard<std::mutex> lk(mu);
                        if (i < pings.size()) pings[i].ms = ok ? ms : -1;
                    }
                    busy = false;
                }).detach();
            }
            help("Lower is better. No answer means the server may be offline.");
            std::lock_guard<std::mutex> lk(mu);
            for (const Ping& p : pings) {
                ImGui::SameLine();
                if (p.ms == -2) ImGui::TextDisabled("%s: ...", p.label.c_str());
                else if (p.ms < 0) ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.4f, 1.0f),
                                                      "%s: no answer", p.label.c_str());
                else ImGui::Text("%s: %d ms", p.label.c_str(), p.ms);
            }
        }
        if (cur == nk || custom_open) {
            ImGui::InputText("Address", g_set.master_host,
                             IM_ARRAYSIZE(g_set.master_host));
            ImGui::InputInt("Port", &g_set.master_port);
        }
        ImGui::Checkbox("Use HTTPS with the master server", &g_set.master_https);
        help("Uses an encrypted connection when the server supports it.");
        ImGui::Checkbox("Share Match Telemetry", &g_set.match_picture);
        help("When you host, sends a match summary (teams, units, map, bans)\n"
             "to the server's Discord log.");
        ImGui::BeginDisabled(!g_set.match_picture);
        ImGui::Checkbox("Team-Colour Portraits in the Match Picture", &g_set.match_picture_tint);
        help("Draws each player's unit icons in that player's team colour in\n"
             "the match summary, by the same rules as Team-Colour Unit\n"
             "Portraits. Off keeps them red.");
        badge(WIRED);   // SG-0055
        ImGui::EndDisabled();
        ImGui::Checkbox("Fetch a host's mod map I don't have", &g_set.fetch_maps);
        help("Downloads a host's mod map you're missing from the community\n"
             "archive into mods/maps/_archive. Restart the game to use it.");
        ImGui::Checkbox("Rejoin after loading the host's content", &g_set.auto_rejoin);
        help("When a host's custom units or maps arrive, the game resets to\n"
             "load them. On, it then walks back to the same lobby and joins it\n"
             "by itself. Off, you join again by hand.");
        ImGui::Checkbox("Fast online link", &g_set.fast_link);
        help("Keeps online matches at full speed. Every player needs the same\n"
             "setting. Applies the next time you host or join.\n"
             "Off uses the original DS wireless protocol.");
    }

    ImGui::Separator();
    ImGui::Checkbox("Use the save's profile name", &g_set.name_from_save);
    help("Untick to use a different name online.");
    badge(WIRED);   // docs/396: seen in the host lobby
    if (g_set.name_from_save) {
        // Read-only mirror of the loaded profile. Not g_set.player_name, which
        // stays what the player last typed for when this is unticked.
        char shown[32];
        if (lb_net_profile_name(shown, (int)sizeof shown) <= 0)
            std::snprintf(shown, sizeof shown, "%s", "(no profile loaded yet)");
        ImGui::BeginDisabled();
        ImGui::InputText("Player name", shown, sizeof shown,
                         ImGuiInputTextFlags_ReadOnly);
        ImGui::EndDisabled();
    } else {
        // docs/396: up to 10 characters, as the game's own name entry.
        ImGui::InputText("Player name", g_set.player_name, 11);
        help("The name other players see. Your save keeps its own name\n"
             "unless you write this one into it.");
        if (ImGui::Button("Write this name into the save")) {
            lb_request_profile_rename(g_set.player_name);
            g_set.name_from_save = true;   // the profile now carries it
        }
        help("Renames the loaded profile. Saved next time you reach the main menu.");
    }
    ImGui::InputText("Room code", g_set.room_code, IM_ARRAYSIZE(g_set.room_code));
    help("Name is how an advertised lobby is listed.\n"
         "Code is what Join by code looks up.");
    badge(WIRED);

    // docs/415: chat.
    ImGui::SeparatorText("Chat");
    ImGui::Checkbox("Chat toasts", &g_set.chat_toasts);
    help("Pops up other players' messages for a few seconds while the\n"
         "chat box is closed.");
    ImGui::Checkbox("Swear filter", &g_set.swear_filter);
    help("Replaces swear words in chat and player names with \"ziff\".\n"
         "Only changes what you see.");
    {
        const char* key = g_rebinding_chat
                              ? "press a key..."
                              : SDL_GetScancodeName((SDL_Scancode)g_set.chat_key);
        char label[64];
        std::snprintf(label, sizeof label, "Chat key: %s###chatkey",
                      (key && *key) ? key : "(none)");
        if (ImGui::Button(label)) g_rebinding_chat = !g_rebinding_chat;
        help("Opens chat in an online lobby or match. Enter sends, Esc closes.");
    }
    badge(WIRED);   // docs/415: runs ch415a/b

    // The game's own screens drive the master server.
    ImGui::SeparatorText("Master server");
    ImGui::Checkbox("Advertise when the game hosts", &g_set.auto_advertise);
    help("Lists your lobby on the master server when you host from the\n"
         "game's menu. It comes off when the match starts or you leave.");
    badge(WIRED);   // docs/400: run t400b
    // docs/405
    ImGui::Checkbox("Open the port on my router when hosting (UPnP)", &g_set.upnp);
    help("Asks your router to open the game's port while you host. Some\n"
         "routers have UPnP off. Most connections work without it.");
    badge(WIRED);
    if (const char* u = lb_net_upnp_text())
        if (*u) ImGui::TextDisabled("  %s", u);
    {   // docs/424: the master server's relay, for when nothing else connects
        char r[160];
        if (lb_relay_status(r, (int)sizeof r) > 0 && std::strcmp(r, "off") != 0)
            ImGui::TextDisabled("  Relay: %s", r);
    }
    ImGui::Checkbox("Game's Join screen uses the master server",
                    &g_set.auto_browse);
    help("The game's Join screen shows online lobbies from the master server.");
    badge(WIRED);   // docs/400: run t400b
    ImGui::TextDisabled("Game network: %s", lb_net_guest_state_text());

    ImGui::Spacing();
    // BR-0110: the list is what the server said when it was last asked (the
    // Join screen asks every 5 s while it is open, this button once). Shown
    // here later, a crashed host's lobby stayed listed on this machine only.
    // While a list is on show it is asked for again every 10 s, and its age
    // is shown.
    static double s_browsed_at = -1.0;
    const double now_s = ImGui::GetTime();
    ImGui::BeginDisabled(lb_net_busy() != 0);
    if (ImGui::Button("Browse lobbies")) {
        lb_net_refresh_lobbies(g_set.master_host, g_set.master_port);
        s_browsed_at = now_s;
    }
    ImGui::EndDisabled();
    badge(WIRED);
    ImGui::SameLine();
    ImGui::TextDisabled("%s", lb_net_status());

    const int n = lb_net_lobby_count();
    if (n > 0 && s_browsed_at < 0.0) s_browsed_at = now_s;   // a list the Join screen fetched
    if (n > 0 && lb_net_busy() == 0 && now_s - s_browsed_at >= 10.0) {
        lb_net_refresh_lobbies(g_set.master_host, g_set.master_port);
        s_browsed_at = now_s;
    }
    if (n > 0) ImGui::TextDisabled("Refreshed %d s ago; refreshes every 10 s while shown.",
                                   (int)(now_s - s_browsed_at));
    if (n > 0 && ImGui::BeginTable("lobbies", 7,
                                   ImGuiTableFlags_Borders |
                                   ImGuiTableFlags_RowBg |
                                   ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("Code");
        ImGui::TableSetupColumn("Name");
        ImGui::TableSetupColumn("Host");
        ImGui::TableSetupColumn("Map");
        ImGui::TableSetupColumn("Players");
        ImGui::TableSetupColumn("Address");
        ImGui::TableSetupColumn("");
        ImGui::TableHeadersRow();
        for (int i = 0; i < n; ++i) {
            LbLobby lobby{};
            if (!lb_net_lobby_at(i, &lobby)) continue;
            ImGui::TableNextRow();
            ImGui::TableNextColumn(); ImGui::TextUnformatted(lobby.code);
            // docs/415: the swear filter covers the names lobbies carry.
            ImGui::TableNextColumn(); ImGui::TextUnformatted(lb_swear_shown(lobby.name));
            ImGui::TableNextColumn(); ImGui::TextUnformatted(lb_swear_shown(lobby.host_name));
            ImGui::TableNextColumn(); ImGui::TextUnformatted(lobby.map_name);
            ImGui::TableNextColumn();
            ImGui::Text("%d/%d", lobby.players, lobby.max_players);
            ImGui::TableNextColumn();
            ImGui::Text("%s:%d", lobby.address, lobby.port);
            // A row already carries the address, so joining from the list
            // needs no second round trip -- unlike "Join by code", which has
            // to ask the directory again.
            ImGui::TableNextColumn();
            ImGui::PushID(i);
            if (ImGui::SmallButton("Join")) lb_net_join_index(i);
            ImGui::PopID();
        }
        ImGui::EndTable();
    }

    ImGui::Spacing();
    if (lb_net_is_hosting()) {
        if (ImGui::Button("Stop advertising")) lb_net_stop_hosting();
        ImGui::SameLine();
        ImGui::Text("Room code: %s", lb_net_host_code());
    } else {
        // The port this instance ACTUALLY listens on, not a constant. A lobby
        // advertising a port nobody is bound to is a directory entry and
        // nothing else -- and the 28700 this used to fall back to when local
        // wireless was off is exactly what a 2026-09-24 test advertised
        // (the master server's log). No port, no button.
        const unsigned short wp = lb_net_wireless_port();
        ImGui::BeginDisabled(lb_net_busy() != 0 || wp == 0);
        if (ImGui::Button("Advertise a lobby")) {
            lb_net_announce(g_set.master_host, g_set.master_port,
                            "LEGO Battles", mp_player_name(), "",
                            (int)wp, 1, 3);
        }
        ImGui::EndDisabled();
    }
    // Three players maximum, which the ROM confirms: Play3PlayerMP is in the
    // achievement table (docs/97).
    help("Lists a lobby on the master server. Three players max.");
    badge(WIRED);
    ImGui::SameLine();
    ImGui::TextDisabled("%s", lb_net_host_status());

    ImGui::Spacing();
    ImGui::BeginDisabled(lb_net_busy() != 0);
    if (ImGui::Button("Join by code"))
        lb_net_join_by_code(g_set.master_host, g_set.master_port,
                            g_set.room_code);
    ImGui::EndDisabled();
    help("Finds the host with this code and connects you to it.");
    badge(WIRED);
    ImGui::TextDisabled("  then join from the game's own Multiplayer > Join "
                        "screen");
    // docs/501: Direct IP play -- no master server, no account.
    ImGui::Spacing();
    ImGui::Checkbox("Direct IP play (no master server)", &g_set.direct_play);
    help("Play by address, without the master servers or a Discord account.\n"
         "The host opens the game's Host screen and gives the others their\n"
         "public address and the UDP port shown below; that port must reach\n"
         "the host (UPnP, or forward it on the router). Joiners connect here,\n"
         "then join from the game's Multiplayer > Join screen. No lobby list,\n"
         "relay, scores or uploads.");
    badge(WIRED);
    if (g_set.direct_play) {
        ImGui::SetNextItemWidth(220.0f * g_ui_scale);
        ImGui::InputTextWithHint("##directpeer", "address:port", g_set.direct_peer,
                                 IM_ARRAYSIZE(g_set.direct_peer));
        ImGui::SameLine();
        if (ImGui::Button("Connect")) lb_net_direct_join(g_set.direct_peer);
        char ds[256];
        if (lb_net_direct_status(ds, (int)sizeof ds) > 0) ImGui::TextWrapped("%s", ds);
        ImGui::TextDisabled("Hosting: open the game's Host screen; this machine listens while it is open.");
    }
    ImGui::Spacing();
    {
        const unsigned short wp = lb_net_wireless_port();
        if (wp)
            ImGui::Text("This machine listens on UDP %u", (unsigned)wp);
        else
            ImGui::TextDisabled(
                "Local wireless is off: start with --local-wireless on "
                "(play.bat does)");
        const char* peer = lb_net_peer_text();
        if (peer && *peer)
            ImGui::Text("Peer: %s", peer);
        else
            ImGui::TextDisabled("Not connected to another player yet.");
        // docs/400: what the router gave this machine, and whether anything
        // has come back -- a dead link must not look like a slow one.
        char pub[40];
        if (lb_net_public_text(pub, (int)sizeof pub))
            ImGui::Text("Public address: %s", pub);
        else
            ImGui::TextDisabled("Public address: found when you host or join");
        unsigned sent = 0, recvd = 0;
        lb_net_link_stats(&sent, &recvd);
        if (peer && *peer) {
            if (recvd)
                ImGui::TextColored(ImVec4(0.45f, 0.85f, 0.45f, 1.0f),
                                   "Connected: %u packet(s) received", recvd);
            else
                ImGui::TextColored(ImVec4(0.95f, 0.65f, 0.3f, 1.0f),
                                   "Nothing from the other player yet "
                                   "(%u sent)", sent);
        }
    }
    // Two instances on ONE machine need no peer at all: different
    // --instance-index values find each other over loopback, which is how
    // docs/216 got two players into one battle.
    tab_end();
}

// ── Save manager ───────────────────────────────────────────────────────────
//
// An ImGui save menu that can load/export a LEGO Battles save file from any
// region.
//
// FROM ANY REGION is the whole point and the only subtle part. A LEGO Battles
// save is 512 bytes beginning with the tag `XXX_BATTLE_SAVES`, and the three
// character prefix is a COMPILE-TIME CONSTANT in the game binary --
// func_0204b1d4 writes 'A', 'F', 'E' as literal immediates. It is not derived
// from the console's region at runtime. So a save from a cartridge whose build
// used a different prefix is rejected by this one, and the game shows empty
// profile slots rather than any error. tools/lb_save.py established that, and
// that the checksum does not cover the tag, so rewriting the prefix is enough
// and nothing else in the file needs touching.
//
// Import therefore RETAGS to whatever prefix the running image already uses,
// which is read from the live save rather than assumed.
namespace {

char g_save_path[512] = "";
std::string g_save_msg;
bool g_save_msg_bad = false;

const uint32_t kSaveSize = 512;
const uint32_t kTagLen = 16;

// BR-0116: A SAVE FOR A DS. The army record is part of each profile's bit
// stream (docs/23): the stream starts at record byte 0x0F, MSB first, and
// after 67 bits of profile fields come nine u16 picks -- siege 1-3 and the
// transport (record +0x00..+0x06), then hero, builder, close combat, ranged
// and mounted (+0x08..+0x10). A pick of 551 or more is a custom unit
// (lb_cunits.cpp), which a DS does not have: its army screen crashes on it.
// Each such pick becomes King's own for that slot (FUN_020B83D4's default,
// lb_teams.cpp kKingDefault). The record's first four bytes are then its
// checksum again: FUN_0204BD3C's CRC32 of bytes 4..241 followed by the page
// word at +0x1C, which is 0 here (checked against real saves: both records,
// little-endian). Returns how many picks changed.
int save_army_to_stock(std::vector<uint8_t>* s) {
    static const uint16_t kKing[9] = {6, 7, 8, 9, 0, 2, 3, 4, 5};   // stream order
    constexpr size_t kRec = 242, kBase = 0x10;
    int changed = 0;
    for (int slot = 0; slot < 2; ++slot) {
        const size_t r = kBase + (size_t)slot * kRec;
        if (r + kRec > s->size()) break;
        uint8_t* rec = s->data() + r;
        auto get = [&](size_t bit, int n) {
            uint32_t v = 0;
            for (int i = 0; i < n; ++i, ++bit) v = (v << 1) | ((rec[bit >> 3] >> (7 - (bit & 7))) & 1u);
            return v;
        };
        auto put = [&](size_t bit, int n, uint32_t v) {
            for (int i = n - 1; i >= 0; --i, ++bit) {
                const uint8_t m = (uint8_t)(0x80u >> (bit & 7));
                if ((v >> i) & 1u) rec[bit >> 3] |= m; else rec[bit >> 3] &= (uint8_t)~m;
            }
        };
        const size_t picks = 0x0Fu * 8u + 67u;
        int here = 0;
        for (int i = 0; i < 9; ++i) {
            const uint32_t p = get(picks + 16u * (size_t)i, 16);
            if (p >= 551u && p != 0xFFFFu) { put(picks + 16u * (size_t)i, 16, kKing[i]); ++here; }
        }
        if (!here) continue;
        static const uint8_t zero[4] = {0, 0, 0, 0};
        uLong c = crc32(0L, Z_NULL, 0);
        c = crc32(c, rec + 4, (uInt)(kRec - 4));
        c = crc32(c, zero, 4);
        for (int k = 0; k < 4; ++k) rec[k] = (uint8_t)(c >> (8 * k));
        changed += here;
    }
    return changed;
}

// The live save image, or null before the cartridge is up.
const uint8_t* live_save(uint32_t* size) {
    const uint8_t* data = nullptr;
    uint32_t sz = 0;
    bool dirty = false;
    if (!nds_io_cartridge_save_snapshot(&data, &sz, &dirty)) return nullptr;
    if (size) *size = sz;
    return data;
}

}  // namespace

char g_demo_path[512] = "demo.lbdemo";

// A demo is a RECORDING OF WHAT THE CONSOLE RECEIVED, replayed frame for frame.
//
// It exists because every automated probe this port has written for the touch
// screen has had to guess something -- where a sprite's clickable pixels are,
// what deselects, whether the thing selected is the thing aimed at -- and each
// guess produced a confident wrong answer at least once (docs/214, docs/217,
// docs/218). A player guesses none of it. Record once, replay for ever.
void tab_demo() {
    if (!tab_begin("Demo")) return;
    // What is stored is what the CONSOLE received -- touch, buttons, and this
    // port's own out-of-band coordinate -- indexed by frame, so a replay lands
    // every input on the frame it was made on however fast the host runs, and
    // at any window size.
    ImGui::TextDisabled("Record your play, then replay it exactly.");
    ImGui::Separator();
    ImGui::Checkbox("Record every session", &g_set.record_sessions);
    help("Records each session to a new lb-session-*.lbdemo beside the game,\n"
         "so bugs can be replayed. From the next start. Off by default.");
    ImGui::Separator();
    ImGui::InputText("File", g_demo_path, IM_ARRAYSIZE(g_demo_path));
    help("Saved as you play, so closing the window loses nothing.\n"
         "LB_DEMO_REC / LB_DEMO_PLAY do the same from the command line.");
    const int st = lb_demo_state();
    ImGui::BeginDisabled(st != 0);
    if (ImGui::Button("Record")) lb_demo_start_record(g_demo_path);
    ImGui::SameLine();
    if (ImGui::Button("Play")) lb_demo_start_play(g_demo_path);
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(st == 0);
    if (ImGui::Button("Stop")) lb_demo_stop();
    ImGui::EndDisabled();
    badge(WIRED);
    ImGui::Text("%s -- frame %u, %u event(s)",
                lb_demo_status(), lb_demo_frame(), lb_demo_event_count());
    ImGui::TextDisabled("  start from the title screen to capture a whole "
                        "session");
    tab_end();
}

void tab_saves() {
    if (!tab_begin("Saves")) return;
    guide("Import a save from a cartridge or another emulator (any region), or export "
          "a copy of yours. Pick the file with Browse, then press the button.");

    uint32_t live_size = 0;
    const uint8_t* live = live_save(&live_size);
    if (!live) {
        ImGui::TextDisabled("No cartridge save is loaded yet.");
        tab_end();
        return;
    }

    char tag[17] = {0};
    std::memcpy(tag, live, kTagLen < 16 ? kTagLen : 16);
    for (int i = 0; i < 16; ++i)
        if (tag[i] < 32 || tag[i] > 126) tag[i] = '.';
    ImGui::Text("Live save: %u bytes, tag \"%s\"", live_size, tag);
    const bool tag_ok =
        live_size >= kTagLen &&
        std::memcmp(live + 3, "_BATTLE_SAVES", 13) == 0;
    if (!tag_ok)
        ImGui::TextDisabled("  Tag does not look like a LEGO Battles save.");

    ImGui::Separator();
    // LB_SAVE_PATH pre-fills the field, so Export and Import can be exercised
    // without typing into an imgui text box.
    //
    // Everything else on this tab could be verified by pressing a button, but
    // these two refuse without a path and there is no file picker, so the only
    // way to reach them from a harness was synthetic keystrokes into a focused
    // InputText -- fragile, and fragile UI driving is exactly what produced a
    // year of screenshots of the wrong tab (see tab_begin above). The same
    // shape as LB_DEMO_REC and LB_PANEL_TAB: name the input, do not aim at it.
    {
        static bool seeded = false;
        if (!seeded) {
            seeded = true;
            if (const char* p = std::getenv("LB_SAVE_PATH")) {
                std::snprintf(g_save_path, sizeof g_save_path, "%s", p);
            }
        }
    }
    ImGui::InputText("Save file", g_save_path, sizeof(g_save_path));
    badge(WIRED);   // consumed by Export/Import below
    ImGui::SetItemTooltip("Full path to a .sav file. LB_SAVE_PATH presets it.");
    if (ImGui::Button("Browse...")) {
        lb_pick_save_file(g_save_path, (int)sizeof g_save_path, 0);
    }
    ImGui::SetItemTooltip("Pick an existing .sav to import.");
    ImGui::SameLine();
    if (ImGui::Button("Save as...")) {
        lb_pick_save_file(g_save_path, (int)sizeof g_save_path, 1);
    }
    ImGui::SetItemTooltip("Choose where Export writes.");

    if (ImGui::Button("Export live save")) {
        g_save_msg.clear();
        g_save_msg_bad = false;
        if (g_save_path[0] == '\0') {
            g_save_msg = "Give a path first.";
            g_save_msg_bad = true;
        } else if (FILE* f = std::fopen(g_save_path, "wb")) {
            // BR-0116: custom units in the saved army become King's own pick
            // for that slot, so the file loads on a DS.
            std::vector<uint8_t> out(live, live + live_size);
            const int swapped = save_army_to_stock(&out);
            const size_t wrote = std::fwrite(out.data(), 1, out.size(), f);
            std::fclose(f);
            if (wrote == live_size) {
                g_save_msg = "Exported " + std::to_string(live_size) +
                             " bytes." +
                             (swapped ? " " + std::to_string(swapped) +
                                            " custom unit(s) in your army were saved as King's, "
                                            "for a DS."
                                      : std::string());
            } else {
                g_save_msg = "Short write; the file is incomplete.";
                g_save_msg_bad = true;
            }
        } else {
            g_save_msg = "Could not open that path for writing.";
            g_save_msg_bad = true;
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Import (retag to this build)")) {
        g_save_msg.clear();
        g_save_msg_bad = false;
        FILE* f = g_save_path[0] ? std::fopen(g_save_path, "rb") : nullptr;
        if (!f) {
            g_save_msg = "Could not open that path for reading.";
            g_save_msg_bad = true;
        } else {
            // docs/401: an emulator's or flashcart's file may be padded (with
            // 0xFF to 8 KB and beyond) or carry DeSmuME's footer; the game's
            // bytes are at the front. Read it all and keep the save's size.
            std::vector<uint8_t> buf;
            {
                uint8_t chunk[4096];
                size_t n = 0;
                while ((n = std::fread(chunk, 1, sizeof chunk, f)) > 0 &&
                       buf.size() < (1u << 20))
                    buf.insert(buf.end(), chunk, chunk + n);
            }
            std::fclose(f);
            size_t got = buf.size();
            if (got > live_size && live_size >= kTagLen &&
                std::memcmp(buf.data() + 3, "_BATTLE_SAVES", 13) == 0)
                got = live_size;
            if (got != live_size) {
                // Refuse rather than pad. A file that is not the right size is
                // not this game's save, and importing it would leave the
                // profile slots empty with no error shown.
                g_save_msg = "That file is " + std::to_string(got) +
                             " bytes; this save is " +
                             std::to_string(live_size) + ".";
                g_save_msg_bad = true;
            } else if (std::memcmp(buf.data() + 3, "_BATTLE_SAVES", 13) != 0) {
                g_save_msg = "That file has no _BATTLE_SAVES tag.";
                g_save_msg_bad = true;
            } else {
                const char from[4] = {char(buf[0]), char(buf[1]),
                                      char(buf[2]), 0};
                // Retag to the prefix this build already uses, taken from the
                // live save rather than hard-coded, so it is right for whatever
                // region the port was built for.
                // docs/401: a NEW player's live save is blank (0xFF), and
                // retagging to that wrote a tag the game refuses -- the
                // import "did not apply". Then the build's own constant is
                // used: AFE, which func_0204B1D4 writes as immediates.
                const char want[3] = {tag_ok ? (char)live[0] : 'A',
                                      tag_ok ? (char)live[1] : 'F',
                                      tag_ok ? (char)live[2] : 'E'};
                buf[0] = (uint8_t)want[0];
                buf[1] = (uint8_t)want[1];
                buf[2] = (uint8_t)want[2];
                if (nds_io_cartridge_save_restore(buf.data(), live_size)) {
                    // docs/401: and load it now, by the game's own restart
                    // (docs/396), unless a match or a wireless session is on.
                    int cx = 0, cy = 0;
                    const bool busy = lb_field_camera(&cx, &cy) ||
                                      lb_net_guest_state() > 0;
                    if (!busy) lb_request_game_reset();
                    g_save_msg = std::string("Imported (retagged ") + from +
                                 " -> " + want[0] + want[1] + want[2] + "). " +
                                 (busy ? "Leave the match or the lobby, then "
                                         "press Reset to load it."
                                       : "The game restarts to load it.");
                } else {
                    g_save_msg = "Import failed: the save was refused.";
                    g_save_msg_bad = true;
                }
            }
        }
    }

    if (!g_save_msg.empty()) {
        if (g_save_msg_bad)
            ImGui::TextColored(ImVec4(1.0f, 0.5f, 0.4f, 1.0f), "%s",
                               g_save_msg.c_str());
        else
            ImGui::TextColored(ImVec4(0.5f, 1.0f, 0.5f, 1.0f), "%s",
                               g_save_msg.c_str());
    }

    ImGui::Separator();
    // Import overwrites the live save image and marks it dirty, so the runner
    // writes it out on its next flush.
    //
    // No unlock-everything button here, on purpose: the four bytes at the
    // start of each profile record are a checksum the game verifies, and
    // clearing the unlock bits without recomputing it does not fail quietly --
    // the game reports "The LEGO Battles data is corrupted and will be
    // deleted" and does exactly that (docs/207). Importing a whole save is the
    // safe way to change unlocks; the checksum travels with its own data.
    // docs/401
    ImGui::TextDisabled("The game restarts to load an imported save.");
    ImGui::TextDisabled("Your save is saves\\LEGO Battles.sav, whatever your "
                        "ROM is called.");
    tab_end();
}

// ---- docs/384: TEAM BUILDER AND BAN UNITS ---------------------------------
//
// The grid mimics the Free Play army
// screen (UI/FE/CustomizeArmy.bin): the nine slot buttons where the game has
// them, beside a 5x5 grid of the selected slot's other units, in the order the
// game lists them, with the game's own head icons (lb_teams.cpp).
SDL_Renderer* g_team_renderer = nullptr;   // this frame's, from lb_overlay_draw
SDL_Renderer* g_overlay_renderer = nullptr;   // docs/396: for event coordinates

struct TeamPreset {
    std::string name;
    LbTeam team;
};

// "Name=p0,...,p8;..." -- the presets, and (docs/388) the save cache.
std::vector<TeamPreset> teams_parse(const char* p) {
    std::vector<TeamPreset> out;
    while (*p) {
        const char* eq = std::strchr(p, '=');
        const char* end = std::strchr(p, ';');
        if (!end) end = p + std::strlen(p);
        if (eq && eq < end) {
            TeamPreset tp;
            tp.name.assign(p, (size_t)(eq - p));
            int v[LB_TEAM_SLOTS];
            int n = 0;
            for (const char* q = eq + 1; q < end && n < LB_TEAM_SLOTS; ++n) {
                v[n] = std::atoi(q);
                while (q < end && *q != ',') ++q;
                if (q < end) ++q;
            }
            for (int i = 0; i < LB_TEAM_SLOTS; ++i)
                tp.team.pick[i] = (unsigned short)(i < n ? v[i] : 0);
            if (!tp.name.empty() && lb_teams_valid(&tp.team)) out.push_back(tp);
        }
        p = *end ? end + 1 : end;
    }
    return out;
}

bool teams_write(const std::vector<TeamPreset>& list, char* dst, size_t cap) {
    std::string o;
    for (const TeamPreset& tp : list) {
        if (!o.empty()) o += ';';
        o += tp.name;
        o += '=';
        for (int i = 0; i < LB_TEAM_SLOTS; ++i) {
            if (i) o += ',';
            o += std::to_string(tp.team.pick[i]);
        }
    }
    if (o.size() + 1 > cap) return false;
    std::snprintf(dst, cap, "%s", o.c_str());
    return true;
}

std::vector<TeamPreset> presets_parse() { return teams_parse(g_set.team_presets); }

bool presets_write(const std::vector<TeamPreset>& list) {
    return teams_write(list, g_set.team_presets, sizeof g_set.team_presets);
}

bool same_team(const LbTeam& a, const LbTeam& b) {
    for (int i = 0; i < LB_TEAM_SLOTS; ++i)
        if (a.pick[i] != b.pick[i]) return false;
    return true;
}

// docs/388: THE SAVE'S LAST FIVE ARMIES -- a recent cache, at most five, that
// the panel cannot override, of teams loaded from the save file with a date
// timestamp: a quick revert if the save's team is overwritten. Once a second,
// whether or not the tab is open:
// the loaded profile's army, when the game has committed one and it is not
// King's default (always in the list already), goes to the front stamped
// with the time it was read. A team met again moves to the front with a new
// stamp; the sixth falls off. The autosave persists it with the rest.
void save_cache_tick() {
    static int tick = 0;
    if (++tick < 60) return;
    tick = 0;
    LbTeam save;
    int confirmed = 0;
    if (!lb_teams_read_save(&save, &confirmed) || !confirmed ||
        lb_teams_is_default(&save))
        return;
    std::vector<TeamPreset> cache = teams_parse(g_set.team_save_cache);
    if (!cache.empty() && same_team(cache.front().team, save)) return;
    for (size_t i = 0; i < cache.size(); ++i)
        if (same_team(cache[i].team, save)) {
            cache.erase(cache.begin() + (long)i);
            break;
        }
    char when[32] = "?";
    const std::time_t now = std::time(nullptr);
    if (const std::tm* lt = std::localtime(&now))
        std::strftime(when, sizeof when, "%Y-%m-%d %H:%M", lt);
    cache.insert(cache.begin(), TeamPreset{when, save});
    if (cache.size() > 5) cache.resize(5);
    teams_write(cache, g_set.team_save_cache, sizeof g_set.team_save_cache);
}

LbTeam team_of(const int* v) {
    LbTeam t;
    for (int i = 0; i < LB_TEAM_SLOTS; ++i) t.pick[i] = (unsigned short)v[i];
    if (!lb_teams_valid(&t)) lb_teams_king_default(&t);
    return t;
}

void team_put(int* v, const LbTeam& t) {
    for (int i = 0; i < LB_TEAM_SLOTS; ++i) v[i] = t.pick[i];
}

const char* faction_name(int f) {
    static const char* const k[7] = {"King", "Wizard", "Pirate",
                                     "Imperial", "Earth", "Alien",
                                     "Neutral"};   // docs/410: the creatures
    return (f >= 0 && f < 7) ? k[f] : "?";
}

// One head, as a button. `grey` draws it from the greyscale sheet; `alpha`
// is the game's translucency for a unit that is unlocked but not bought
// (button byte +0x0C = 10 of 31). Returns true when clicked.
bool unit_button(const char* id, int bp, float size, bool grey, float alpha,
                 bool selected) {
    // docs/410: the battle HUD's heads first (the front end's grid cut gives
    // the creatures and two pirates someone else's); a locked one is dimmed.
    SDL_Texture* hud = lb_teams_hud_atlas(g_team_renderer);
    SDL_Texture* tex = lb_teams_atlas(g_team_renderer, grey ? 1 : 0);
    float u0, v0, u1, v1;
    const ImVec4 bg = selected ? ImVec4(0.95f, 0.75f, 0.15f, 1.0f)
                               : ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
    bool hit;
    if (hud && lb_teams_hud_icon_uv(bp, &u0, &v0, &u1, &v1)) {
        const float k = grey ? 0.4f : 1.0f;
        hit = ImGui::ImageButton(id, (ImTextureID)(intptr_t)hud,
                                 ImVec2(size, size), ImVec2(u0, v0),
                                 ImVec2(u1, v1), bg, ImVec4(k, k, k, alpha));
    } else if (tex && lb_teams_icon_uv(bp, &u0, &v0, &u1, &v1)) {
        hit = ImGui::ImageButton(id, (ImTextureID)(intptr_t)tex,
                                 ImVec2(size, size), ImVec2(u0, v0),
                                 ImVec2(u1, v1), bg,
                                 ImVec4(1.0f, 1.0f, 1.0f, alpha));
    } else {
        // No heads yet (before the game has booted): the button still works.
        ImGui::PushID(id);
        hit = ImGui::Button(lb_teams_unit_name(bp), ImVec2(size + 8, size + 8));
        ImGui::PopID();
    }
    return hit;
}

void unit_tooltip(int bp, int state) {
    if (!ImGui::IsItemHovered()) return;
    const char* st = state == 2   ? ""
                     : state == 1 ? "\nNot bought on this save"
                     : state == 0 ? "\nNot unlocked on this save"
                                  : "";
    ImGui::SetTooltip("%s (%s)%s", lb_teams_unit_name(bp),
                      faction_name(lb_teams_unit_faction(bp)), st);
}

// The army screen, drawn at `s` ImGui pixels per native pixel: the slot panel
// on the left, the selected slot's other units in the 5x5 grid on the right.
void team_screen(LbTeam* team, int* slot, float s) {
    const ImVec2 origin = ImGui::GetCursorPos();
    const float cell = 24.0f * s;
    for (int k = 0; k < LB_TEAM_SLOTS; ++k) {
        int x = 0, y = 0;
        lb_teams_slot_pos(k, &x, &y);
        ImGui::SetCursorPos(ImVec2(origin.x + (x - 20) * s, origin.y + (y - 11) * s));
        char id[16];
        std::snprintf(id, sizeof id, "##slot%d", k);
        const int bp = team->pick[k];
        const int st = lb_teams_unit_state(bp);
        if (unit_button(id, bp, cell, false, st == 1 ? 10.0f / 31.0f : 1.0f,
                        *slot == k))
            *slot = k;
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s: %s", lb_teams_slot_label(k),
                              lb_teams_unit_name(bp));
    }
    // The grid: the slot's candidates in the game's order, less the one in
    // the slot, as FUN_020B96FC fills it. A pick swaps in. More than the 25
    // cells (custom units, docs/450): the grid scrolls by rows.
    int g = 0;
    const int n = lb_teams_slot_count(*slot);
    int shown = 0;
    for (int k = 0; k < n; ++k)
        if (lb_teams_slot_unit(*slot, k) != team->pick[*slot]) ++shown;
    const bool scroll = shown > 25;
    ImVec2 gorigin = origin;
    if (scroll) {
        ImGui::SetCursorPos(ImVec2(origin.x + (112 - 20) * s, origin.y));
        ImGui::BeginChild("##gridscroll", ImVec2(28.0f * 5 * s + ImGui::GetStyle().ScrollbarSize + 4.0f, 28.0f * 5 * s),
                          ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground);
        gorigin = ImVec2(-(112 - 20) * s, 0.0f);
    }
    for (int k = 0; k < n; ++k) {
        const int bp = lb_teams_slot_unit(*slot, k);
        if (bp == team->pick[*slot]) continue;
        const float x = (112 - 20 + 28 * (g % 5)) * s, y = (28 * (g / 5)) * s;
        ImGui::SetCursorPos(ImVec2(gorigin.x + x, gorigin.y + y));
        char id[16];
        std::snprintf(id, sizeof id, "##grid%d", bp);
        const int st = lb_teams_unit_state(bp);
        // Unlocked but not bought: translucent, as the game draws it. Not
        // unlocked: the game shows the faction emblem; here the grey head.
        if (unit_button(id, bp, cell, st == 0, st == 1 ? 10.0f / 31.0f : 1.0f,
                        false))
            team->pick[*slot] = (unsigned short)bp;
        unit_tooltip(bp, st);
        ++g;
    }
    if (scroll) ImGui::EndChild();
    ImGui::SetCursorPos(ImVec2(origin.x, origin.y + 146.0f * s));
    ImGui::Dummy(ImVec2(236.0f * s, 1.0f));
}

// SG-0099 (docs/482): the store_prices list, parsed. unit -> price.
std::vector<std::pair<int, int>> store_prices_parse(const char* text) {
    std::vector<std::pair<int, int>> v;
    for (const char* p = text; p && *p;) {
        int unit = -1, price = -1, used = 0;
        if (std::sscanf(p, "%d:%d%n", &unit, &price, &used) == 2 && unit >= 0 && unit < 182 &&
            price >= 1 && price <= 65535) {
            bool dup = false;
            for (auto& e : v)
                if (e.first == unit) { e.second = price; dup = true; }
            if (!dup) v.push_back({unit, price});
        }
        while (*p && *p != ',') ++p;
        if (*p) ++p;
    }
    return v;
}

// SG-0099 (docs/482): a price of your own for each unit the LEGO Store sells.
// The store reads its minifig card's +0x68 (FUN_020CEE4C's test,
// FUN_020CEFB8's purchase); lb_patches.cpp writes these there.
void draw_store_prices() {
    if (!ImGui::CollapsingHeader("LEGO Store Prices")) return;
    help("What the LEGO Store asks for each unit, in studs. Empty: the game's\n"
         "price. Applies to the store screens at once. Only this save's studs\n"
         "are affected, so it needs no host and no replay. Units with no\n"
         "price in the game (the King's starting army) are not listed.");
    badge(WIRED);
    std::vector<std::pair<int, int>> list = store_prices_parse(g_set.store_prices);
    bool changed = false;
    int shown = 0;
    if (ImGui::BeginTable("##storeprices", 3,
                          ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY |
                              ImGuiTableFlags_SizingFixedFit,
                          ImVec2(0.0f, 260.0f * g_ui_scale))) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("Unit");
        ImGui::TableSetupColumn("Game's price");
        ImGui::TableSetupColumn("Yours");
        ImGui::TableHeadersRow();
        for (int unit = 0; unit < 182; ++unit) {
            const int stock = lb_store_stock_price(unit);
            if (stock <= 0) continue;
            ++shown;
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(lb_teams_unit_name(unit));
            ImGui::TableNextColumn();
            ImGui::Text("%d", stock);
            ImGui::TableNextColumn();
            auto it = std::find_if(list.begin(), list.end(), [&](const std::pair<int, int>& e) { return e.first == unit; });
            int v = it != list.end() ? it->second : 0;
            ImGui::PushID(unit);
            ImGui::SetNextItemWidth(90.0f * g_ui_scale);
            if (ImGui::InputInt("##sp", &v, 0, 0, ImGuiInputTextFlags_EnterReturnsTrue)) {
                v = std::max(0, std::min(65535, v));
                if (it != list.end()) list.erase(it);
                if (v > 0) list.push_back({unit, v});
                changed = true;
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("0 or empty: the game's price (%d).", stock);
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    if (!shown)
        ImGui::TextDisabled("The prices appear once the game has loaded its unit data.");
    if (ImGui::Button("Game's prices##sp")) {
        list.clear();
        changed = true;
    }
    ImGui::SameLine();
    ImGui::TextDisabled("%d price(s) of your own.", (int)list.size());
    if (changed) {
        std::sort(list.begin(), list.end());
        std::string o;
        for (const auto& e : list) {
            if (!o.empty()) o += ',';
            o += std::to_string(e.first) + ":" + std::to_string(e.second);
        }
        std::snprintf(g_set.store_prices, sizeof g_set.store_prices, "%s", o.c_str());
    }
}

extern "C" int lb_cunits_of_battle(int bp);       /* lb_cunits.cpp */
extern "C" const char* lb_cunits_folder(int k);   /* lb_cunits.cpp */

// SG-0120 (docs/494): a comma list of folder names, split.
static std::vector<std::string> split_folders(const char* s) {
    std::vector<std::string> v;
    std::string cur;
    for (const char* p = s; ; ++p) {
        if (!*p || *p == ',') {
            if (!cur.empty() && std::find(v.begin(), v.end(), cur) == v.end()) v.push_back(cur);
            cur.clear();
            if (!*p) break;
        } else {
            cur += *p;
        }
    }
    return v;
}

// SG-0104 (docs/480): the units the Randomizer opponent never fields, as a
// grid of heads like Ban Units; a click toggles one. SG-0120 (docs/494): the
// enabled custom units are listed in their slots too, stored by folder name
// (random_army_bans_custom), since their blueprint moves when the set changes
// (BR-0066).
void draw_random_army_bans() {
    if (!ImGui::CollapsingHeader("Never in Random Armies")) return;
    help("Units the Randomizer opponent never fields (Free Play, and Computer\n"
         "Player 3 on Randomizer). Click a unit to keep it out; click again\n"
         "to allow it. If every unit of a slot is kept out, that slot draws\n"
         "from all of them. Custom units are listed with the others and kept\n"
         "by their folder, so a choice stays with the unit when units are\n"
         "added or removed. Your own team and online games are not affected.");
    badge(WIRED);
    std::vector<int> list;
    for (const char* p = g_set.random_army_bans; *p;) {
        const int bp = std::atoi(p);
        if (bp >= 0 && bp < 192) list.push_back(bp);
        while (*p && *p != ',') ++p;
        if (*p) ++p;
    }
    std::vector<std::string> clist = split_folders(g_set.random_army_bans_custom);
    bool cchanged = false;
    const float size = 24.0f * g_ui_scale;
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(1.0f, 1.0f));
    const float pitch = size + 2.0f + ImGui::GetStyle().ItemSpacing.x;
    int per_row = (int)(ImGui::GetContentRegionAvail().x / pitch);
    if (per_row < 4) per_row = 4;
    bool changed = false;
    for (int slot = 0; slot < LB_TEAM_SLOTS; ++slot) {
        ImGui::TextDisabled("%s", lb_teams_slot_label(slot));
        const int n = lb_teams_slot_count(slot);
        int shown = 0;
        for (int k = 0; k < n; ++k) {
            const int bp = lb_teams_slot_unit(slot, k);
            if (bp < 0) continue;
            if (bp >= 192) {   // SG-0120: a custom unit, by its folder
                const int ck = lb_cunits_of_battle(bp);
                const char* folder = ck >= 0 ? lb_cunits_folder(ck) : "";
                if (!folder || !*folder) continue;
                if (shown++ % per_row) ImGui::SameLine();
                auto it = std::find(clist.begin(), clist.end(), std::string(folder));
                const bool out = it != clist.end();
                char id[16];
                std::snprintf(id, sizeof id, "##rab%d", bp);
                if (unit_button(id, bp, size, out, out ? 10.0f / 31.0f : 1.0f, false)) {
                    if (out) clist.erase(it);
                    else clist.push_back(folder);
                    cchanged = true;
                }
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s (custom unit, folder %s)%s", lb_teams_unit_name(bp), folder,
                                      out ? "\nNever in random armies" : "");
                continue;
            }
            if (shown++ % per_row) ImGui::SameLine();
            auto it = std::find(list.begin(), list.end(), bp);
            const bool out = it != list.end();
            char id[16];
            std::snprintf(id, sizeof id, "##rab%d", bp);
            if (unit_button(id, bp, size, out, out ? 10.0f / 31.0f : 1.0f, false)) {
                if (out) list.erase(it);
                else list.push_back(bp);
                changed = true;
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s%s", lb_teams_unit_name(bp),
                                  out ? "\nNever in random armies" : "");
        }
    }
    ImGui::PopStyleVar();
    if (ImGui::Button("Allow all##rab")) {
        list.clear();
        clist.clear();
        changed = true;
        cchanged = true;
    }
    ImGui::SameLine();
    ImGui::TextDisabled("%d unit(s) kept out.", (int)(list.size() + clist.size()));
    if (cchanged) {
        // A folder whose unit is not enabled now keeps its entry, so turning
        // the unit back on keeps it out again.
        std::string o;
        for (const std::string& f : clist) {
            if (o.size() + f.size() + 1 >= sizeof g_set.random_army_bans_custom) break;
            if (!o.empty()) o += ',';
            o += f;
        }
        std::snprintf(g_set.random_army_bans_custom, sizeof g_set.random_army_bans_custom, "%s", o.c_str());
    }
    if (changed) {
        std::sort(list.begin(), list.end());
        std::string o;
        for (int bp : list) {
            if (!o.empty()) o += ',';
            o += std::to_string(bp);
        }
        std::snprintf(g_set.random_army_bans, sizeof g_set.random_army_bans, "%s", o.c_str());
    }
}

// docs/489: the custom team colour: the picker, its presets, the closest stock
// colour, the host rule, and what is in force now.
ImVec4 cc_vec(unsigned rgb) {
    return ImVec4(((rgb >> 16) & 255u) / 255.0f, ((rgb >> 8) & 255u) / 255.0f, (rgb & 255u) / 255.0f, 1.0f);
}
void draw_custom_colour() {
    struct Preset { const char* name; unsigned rgb; bool ds; };   // ds: rgb is a BGR555 mid shade
    // Canon: the colours the game's own art is drawn in before a level gives it
    // a team colour (Sprites/KingFaction.NCLR: bank 2 blue, the King's army art;
    // bank 4 green; bank 6 orange; the unused banks 10 teal and 13 red), and the
    // faction accents of the headshots (docs/454's rules: the aliens' green, the
    // Earth soldiers' orange, the Space Police's blue).
    static const Preset kCanon[] = {
        {"King's art blue (KingFaction bank 2)", 0x6920u, true},
        {"Art green (KingFaction bank 4)", 0x02C6u, true},
        {"Art orange (KingFaction bank 6)", 0x027Fu, true},
        {"Alien green (the aliens' headshots)", 0x02CEu, true},
        {"Earth orange (the Earth soldiers' headshots)", 0x02FFu, true},
        {"Space Police blue (their collars)", 0x4880u, true},
        {"Unused teal (KingFaction bank 10)", 0x6B73u, true},
        {"Unused red (KingFaction bank 13)", 0x08BFu, true},
    };
    static const Preset kMore[] = {
        {"Brown", 0x8C5528u, false}, {"Lime", 0x96E628u, false},  {"Pink", 0xFF78BEu, false},
        {"Cyan", 0x20C8E0u, false},  {"Navy", 0x203C8Cu, false},  {"Gold", 0xD8A820u, false},
        {"Maroon", 0x801828u, false}, {"Olive", 0x707820u, false}, {"White", 0xE8E8E8u, false},
        {"Black", 0x303030u, false},
    };
    unsigned live_rgb = 0;
    const int live = lb_setting_custom_colour(&live_rgb);
    const bool forced = std::getenv("LB_CUSTOM_COLOUR") != nullptr;
    ImGui::Checkbox("Custom team colour", &g_set.custom_colour);
    help("Draws your team in a colour of your choice instead of your stock\n"
         "colour. You still pick a stock colour on the colour screen; only how\n"
         "it is drawn changes: units, buildings, walls, the minimap, portraits\n"
         "and cards. Walls change from the next level, the rest at once.\n"
         "Too close to another team's colour, it is moved a little, or shown\n"
         "stock. Online only if the host allows it (below); everyone then sees\n"
         "everyone's custom colours.");
    badge(WIRED);
    // The picker in plain view: a hue wheel, then R/G/B and hex entry. (It was
    // one swatch that opened the wheel on a click, which players did not find.)
    float col[3] = {((g_set.custom_colour_rgb >> 16) & 255) / 255.0f, ((g_set.custom_colour_rgb >> 8) & 255) / 255.0f,
                    (g_set.custom_colour_rgb & 255) / 255.0f};
    auto b = [](float v) { return (int)std::lround(std::min(1.0f, std::max(0.0f, v)) * 255.0f); };
    ImGui::SetNextItemWidth(170.0f * g_ui_scale);
    if (ImGui::ColorPicker3("##custom_colour_wheel", col,
                            ImGuiColorEditFlags_PickerHueWheel | ImGuiColorEditFlags_NoSidePreview |
                                ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel))
        g_set.custom_colour_rgb = (b(col[0]) << 16) | (b(col[1]) << 8) | b(col[2]);
    ImGui::SetNextItemWidth(220.0f * g_ui_scale);
    if (ImGui::ColorEdit3("RGB##custom_colour_rgb", col, ImGuiColorEditFlags_DisplayRGB))
        g_set.custom_colour_rgb = (b(col[0]) << 16) | (b(col[1]) << 8) | b(col[2]);
    ImGui::SetNextItemWidth(220.0f * g_ui_scale);
    if (ImGui::ColorEdit3("Hex##custom_colour_hex", col, ImGuiColorEditFlags_DisplayHex | ImGuiColorEditFlags_NoPicker))
        g_set.custom_colour_rgb = (b(col[0]) << 16) | (b(col[1]) << 8) | b(col[2]);
    ImGui::TextDisabled("Drawn as:");
    // The three shades the game will draw with (light, mid, dark).
    const unsigned rgb = forced ? live_rgb : (unsigned)g_set.custom_colour_rgb & 0xFFFFFFu;
    unsigned short sh[3];
    lb_custompal_ramp(rgb, sh);
    for (int i = 0; i < 3; ++i) {
        ImGui::SameLine();
        char id[16];
        std::snprintf(id, sizeof id, "##ccsh%d", i);
        ImGui::ColorButton(id, cc_vec(lb_custompal_rgb_of(sh[i])), ImGuiColorEditFlags_NoTooltip,
                           ImVec2(16.0f * g_ui_scale, 16.0f * g_ui_scale));
    }
    if (forced)
        ImGui::TextDisabled("Forced by LB_CUSTOM_COLOUR: %s, #%06X.", live ? "on" : "off", live_rgb);
    // The closest stock colour, by OKLab distance x100 (the closest stock pair is 16.9).
    {
        static const char* const kNames[7] = {"Red", "Blue", "Green", "Yellow", "Purple", "Grey", "Teal"};
        int best = 0;
        double bd = 1e9;
        for (int c = 0; c < (lb_teal_live() ? 7 : 6); ++c) {
            const double d = lb_custompal_delta(rgb, lb_custompal_stock_mid(c));
            if (d < bd) { bd = d; best = c; }
        }
        if (bd < 10.0)
            ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.35f, 1.0f),
                               "Very close to %s (%.1f): against a %s team it is moved or shown stock.",
                               kNames[best], bd, kNames[best]);
        else if (bd < 17.0)
            ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.3f, 1.0f),
                               "Close to %s (%.1f): may be hard to tell from a %s team.", kNames[best], bd,
                               kNames[best]);
        else
            ImGui::TextDisabled("Closest stock colour: %s (%.1f).", kNames[best], bd);
    }
    // Presets.
    auto row = [&](const Preset* p, int n, const char* tag) {
        for (int i = 0; i < n; ++i) {
            const unsigned v = p[i].ds ? lb_custompal_rgb_of((unsigned short)p[i].rgb) : p[i].rgb;
            if (i) ImGui::SameLine();
            char id[64];
            std::snprintf(id, sizeof id, "%s##cc%s%d", p[i].name, tag, i);
            if (ImGui::ColorButton(id, cc_vec(v), 0, ImVec2(18.0f * g_ui_scale, 18.0f * g_ui_scale)))
                g_set.custom_colour_rgb = (int)v;
        }
    };
    ImGui::TextDisabled("Canon:");
    ImGui::SameLine();
    row(kCanon, (int)IM_ARRAYSIZE(kCanon), "c");
    help("The game's own art colours: the shades its sprites are drawn in before\n"
         "a level gives them a team colour, the two team palettes it never used,\n"
         "and the factions' accent colours from their headshots.");
    ImGui::TextDisabled("More:");
    ImGui::SameLine();
    row(kMore, (int)IM_ARRAYSIZE(kMore), "m");
    // The host rule.
    ImGui::Checkbox("Allow custom team colours online (host)", &g_set.custom_colour_host);
    help("When you host: players' custom colours are allowed, and everyone sees\n"
         "them. Colours too close to another player's are moved or refused.\n"
         "Off: everyone is drawn in the stock colours.");
    badge(WIRED);
    {
        int page[7];
        const int host = lb_custompal_host_page(page);
        if (host >= 0) ImGui::TextDisabled("In this lobby, the host's: %s", host ? "Allowed" : "Not allowed");
    }
    // What is in force now.
    int now[7];
    if (lb_custompal_resolved(now) > 0) {
        static const char* const kNames[7] = {"Red", "Blue", "Green", "Yellow", "Purple", "Grey", "Teal"};
        ImGui::TextDisabled("Drawn now:");
        for (int c = 0; c < 7; ++c) {
            if (now[c] < 0) continue;
            ImGui::SameLine();
            char id[24];
            std::snprintf(id, sizeof id, "##ccnow%d", c);
            ImGui::ColorButton(id, cc_vec((unsigned)now[c]), ImGuiColorEditFlags_NoTooltip,
                               ImVec2(14.0f * g_ui_scale, 14.0f * g_ui_scale));
            ImGui::SameLine();
            ImGui::TextDisabled("for %s", kNames[c]);
        }
    }
}

void tab_team_builder() {
    if (!tab_begin("Team Builder")) return;
    static int slot = 0, preset = 0;
    static std::string preset_label;   // docs/388: the choice, by name
    static char name[32] = "";
    static std::string msg;
    static bool msg_bad = false;
    LbTeam team = team_of(g_set.team_working);

    // docs/414: the extra computer players of Free Play. They are set here,
    // beside the armies, because the game's opponent screen has room for one
    // opponent only (a third row of faction and colour widgets would be new UI
    // records, as the Custom portraits were in docs/390).
    guide("Add a second computer opponent to Free Play. Offline only.");
    {
        static const char* const kArmies[] = {"King", "Wizard", "Pirate", "Imperial",
                                              "Earth", "Alien", "Custom (Enemy Team)",
                                              "Randomizer"};
        static const char* const kColours[] = {"Automatic", "Blue", "Red", "Green",
                                               "Yellow", "Purple", "Grey", "Teal"};
        const int n_colours = lb_teal_live() ? 8 : 7;   // docs/412: Teal only while on
        if (g_set.ai_opp_colour[0] >= n_colours) g_set.ai_opp_colour[0] = 0;
        ImGui::Text("Computer Player 3");
        bool on3 = g_set.ai_opponents >= 2;
        if (ImGui::Checkbox("On##ai3", &on3)) g_set.ai_opponents = on3 ? 2 : 1;
        help("A second computer opponent with its own base. The first is still\n"
             "chosen on the opponent screen. The map needs a free start spot.\n"
             "Applies when the battle starts.");
        badge(WIRED);
        ImGui::BeginDisabled(!on3);
        ImGui::SetNextItemWidth(180.0f * g_ui_scale);
        ImGui::Combo("Army##ai3", &g_set.ai_opp_army[0], kArmies, IM_ARRAYSIZE(kArmies));
        help("A faction's army, the Enemy Team below (Custom), or a new\n"
             "random army each match.");
        // SG-0033: a Custom third player can field one of your saved teams,
        // so the two computers can have different custom armies.
        if (g_set.ai_opp_army[0] == 6) {
            const std::vector<TeamPreset> saved = presets_parse();
            const bool found = !g_set.ai_opp_team[0] ||
                std::any_of(saved.begin(), saved.end(), [](const TeamPreset& p) {
                    return p.name == g_set.ai_opp_team; });
            const std::string shown = !g_set.ai_opp_team[0] ? "Enemy Team"
                                    : found ? std::string(g_set.ai_opp_team)
                                            : std::string(g_set.ai_opp_team) + " (deleted: Enemy Team)";
            ImGui::SetNextItemWidth(180.0f * g_ui_scale);
            if (ImGui::BeginCombo("Team##ai3", shown.c_str())) {
                if (ImGui::Selectable("Enemy Team", !g_set.ai_opp_team[0]))
                    g_set.ai_opp_team[0] = '\0';
                for (const TeamPreset& p : saved)
                    if (ImGui::Selectable((p.name + "##ai3t").c_str(), p.name == g_set.ai_opp_team))
                        std::snprintf(g_set.ai_opp_team, sizeof g_set.ai_opp_team, "%s", p.name.c_str());
                ImGui::EndCombo();
            }
            help("The Enemy Team, or one of your saved teams, so each computer\n"
                 "can have its own custom army.");
        }
        ImGui::SetNextItemWidth(180.0f * g_ui_scale);
        ImGui::Combo("Colour##ai3", &g_set.ai_opp_colour[0], kColours, n_colours);
        help("If the colour is taken, or Automatic, it gets the first free one.");
        ImGui::Checkbox("Allied with the other computers##ai3", &g_set.ai_opp_teams);
        help("On: the computers team up against you. Off: free-for-all.");
        // SG-0051 (docs/457): free-for-all computers otherwise hunt only you.
        ImGui::BeginDisabled(g_set.ai_opp_teams);
        ImGui::Checkbox("Computers attack each other's bases##ai3", &g_set.ai_cross_fire);
        help("Normally each computer sends its army only at you and fights\n"
             "the other computer only when they meet. On, each computer\n"
             "targets the nearest enemy base, the other computer's included.\n"
             "Not while the computers are allied. Free Play only.");
        badge(WIRED);
        ImGui::EndDisabled();
        ImGui::EndDisabled();
    }
    // SG-0115 (docs/495): one computer player in an online match. A host
    // rule: the host's choice is sent to every joiner, who sees it here
    // read-only. Three teams at most (docs/414), so a lobby of three players
    // has no room for it.
    if (std::getenv("LB_CPU_ONLINE")) {   // HELD BACK: a test aid until the computer gets its army
    ImGui::Separator();
    {
        static const char* const kArmies[] = {"King", "Wizard", "Pirate", "Imperial",
                                              "Earth", "Alien"};
        static const char* const kColours[] = {"Automatic", "Red", "Blue", "Green",
                                               "Yellow", "Purple", "Grey", "Teal"};
        static const char* const kSides[] = {"Free for all", "With player 1 (the host)",
                                             "With player 2", "Against both players"};
        const int n_colours = lb_teal_live() ? 8 : 7;
        if (g_set.cpu_online_colour >= n_colours) g_set.cpu_online_colour = 0;
        const int host = lb_rules_host_cpu_online();   // -1 unless joined
        ImGui::Text("Computer Player (online)");
        ImGui::BeginDisabled(host >= 0);
        ImGui::Checkbox("Add computer player##cpuo", &g_set.cpu_online);
        help("Hosting an online lobby: adds one computer player to the match,\n"
             "with its own base. Every player's game seats the same computer,\n"
             "so the match stays in step. Two players at most: three armies\n"
             "is the most a match can hold. Applies when the match starts.");
        badge(WIRED);
        ImGui::BeginDisabled(!g_set.cpu_online);
        ImGui::SetNextItemWidth(180.0f * g_ui_scale);
        ImGui::Combo("Army##cpuo", &g_set.cpu_online_army, kArmies, IM_ARRAYSIZE(kArmies));
        ImGui::SetNextItemWidth(180.0f * g_ui_scale);
        ImGui::Combo("Colour##cpuo", &g_set.cpu_online_colour, kColours, n_colours);
        help("If the colour is taken, or Automatic, it gets the first free one.");
        ImGui::SetNextItemWidth(180.0f * g_ui_scale);
        ImGui::Combo("Side##cpuo", &g_set.cpu_online_side, kSides, IM_ARRAYSIZE(kSides));
        help("Free for all: everyone fights everyone. With a player: that player\n"
             "and the computer are allies. Against both: the two players are\n"
             "allies against the computer.");
        ImGui::EndDisabled();
        ImGui::EndDisabled();
        if (host >= 0) {
            if (host & 1) {
                const int a = (host >> 1) & 7, c = (host >> 4) & 7, s = (host >> 7) & 3;
                ImGui::TextDisabled("In this lobby, the host's: On, %s, %s, %s",
                                    a < 6 ? kArmies[a] : "?", c < 8 ? kColours[c] : "?", kSides[s]);
            } else {
                ImGui::TextDisabled("In this lobby, the host's: Off");
            }
        }
        const int humans = lb_cpu_online_lobby_humans();
        const int want = host >= 0 ? (host & 1) : (lb_net_is_hosting() ? (lb_setting_cpu_online_packed() & 1) : 0);
        if (want && humans >= 3)
            ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.3f, 1.0f),
                               "Three players are in this lobby: no computer player\n"
                               "will be added (three armies at most).");
        int id = -1, h = -1, a = -1, c = -1, s = -1;
        if (lb_cpu_online_seated(&id, &h, &a, &c, &s))
            ImGui::TextDisabled("Seated in the last match: computer player id %d (team %d), %s", id, h,
                                a >= 0 && a < 6 ? kArmies[a] : "?");
    }
    }   // LB_CPU_ONLINE (held back)
    draw_random_army_bans();   // SG-0104
    ImGui::Separator();

    // docs/410: the neutral creatures as army units, at real prices.
    ImGui::Checkbox("Neutral Creatures in Armies", &g_set.creatures);
    help("Adds the Wolf, Robot and Monkey (Close Combat) and the Shark\n"
         "(Special Two) to armies. Costs: Wolf 200 (build 420), Robot 80\n"
         "(270), Shark 400 (660). The Shark is built at a Shipyard.\n"
         "Online, the host's setting applies.");
    badge(WIRED);
    if (lb_rules_host_flags() >= 0)
        ImGui::TextDisabled("In this lobby, the host's: %s",
                            lb_creatures_live() ? "On" : "Off");
    // docs/412: teal as a seventh team colour.
    ImGui::Checkbox("Teal team colour", &g_set.teal_colour);
    help("Adds Teal as a seventh team colour.\n"
         "Online, the host's setting applies.");
    badge(WIRED);
    if (lb_rules_host_flags() >= 0)
        ImGui::TextDisabled("In this lobby, the host's: %s",
                            lb_teal_live() ? "On" : "Off");
    {
        // docs/485: a third style, the cartridge's other unused team palette
        // (KingFaction.NCLR bank 13: red shades, dark blue where the others are grey).
        static const char* const kTealStyles[] = {"White/Teal (Original)", "Teal (PC Port)",
                                                  "Red/Dark Blue (Unused)"};
        ImGui::SameLine();
        ImGui::SetNextItemWidth(190.0f * g_ui_scale);
        ImGui::Combo("##teal_style", &g_set.teal_style, kTealStyles, IM_ARRAYSIZE(kTealStyles));
        help("Original is the game's unused, mostly white teal. PC Port is a\n"
             "full teal like the other colours. Red/Dark Blue is the game's other\n"
             "unused team palette: red, with dark blue where units are grey.\n"
             "Only you see it. From the next level.");
    }
    draw_custom_colour();   // docs/489
    // docs/454 (SG-0041): the selection portraits on the top screen.
    ImGui::Checkbox("Team-Colour Unit Portraits", &g_set.portrait_tint);
    help("The small round portraits of the selected units on the top screen\n"
         "take their owner's team colour, like the units do. Off: the game's\n"
         "own red and blue. Only you see it.");
    badge(WIRED);
    // docs/486: the big unit card on the top screen.
    ImGui::Checkbox("Team-coloured unit cards", &g_set.card_tint);
    help("The large card of the selected unit or building on the top screen,\n"
         "and your hero's victory/defeat picture, take the owner's team colour\n"
         "(the team parts only; faces, weapons and the backdrop stay). Neutral\n"
         "units stay as they are. Off: the game's own art. Only you see it.");
    badge(WIRED);
    ImGui::Checkbox("Proper Creature Portraits", &g_set.creature_portraits);
    help("The Wolf and the Shark show their own heads on the top screen when\n"
         "selected. The game's battle art has a lantern and a sack in their place.\n"
         "Only you see it.");
    badge(WIRED);
    // docs/437: owned creatures take their owner's team colour.
    ImGui::BeginDisabled(!g_set.creatures);
    ImGui::Checkbox("Tint creatures by team", &g_set.creature_tint);
    ImGui::EndDisabled();
    help("Owned creatures show their owner's team colour. Wild ones don't.\n"
         "Needs the option above. Only you see it.");
    badge(WIRED);
    // docs/436: which army slot each creature falls under.
    {
        static const char* const kWho[4] = {"Wolf", "Robot", "Shark", "Monkey"};
        static const int kDef[4] = {2, 2, 6, 2};   // where docs/410 put them
        static const int kSlotsOffered[] = {2, 3, 4, 5, 6, 7};   // Hero: docs/436, not offered; Mounted: docs/438; the Specials for the three, docs/437: not loadable
        const bool joined = lb_rules_host_flags() >= 0;
        const int shown = joined ? lb_creature_slots_live() : lb_setting_creature_slots();
        ImGui::BeginDisabled(joined || !g_set.creatures);
        for (int i = 0; i < 4; ++i) {
            const int code = (shown >> (4 * i)) & 15;
            int cur = code ? code - 1 : kDef[i];
            if (!lb_creature_slot_allowed(i, cur)) cur = kDef[i];
            char label[64];
            std::snprintf(label, sizeof label, "%s is", kWho[i]);
            ImGui::SetNextItemWidth(150.0f * g_ui_scale);
            std::string shown_name = lb_teams_slot_label(cur);
            if (!code) shown_name += " (default)";
            if (ImGui::BeginCombo(label, shown_name.c_str())) {
                for (int s : kSlotsOffered) {
                    if (!lb_creature_slot_allowed(i, s)) continue;
                    std::string nm = lb_teams_slot_label(s);
                    if (s == kDef[i]) nm += " (default)";
                    nm += "##cs" + std::to_string(s);
                    if (ImGui::Selectable(nm.c_str(), s == cur))
                        g_set.creature_slot[i] = s == kDef[i] ? 0 : s + 1;
                }
                ImGui::EndCombo();
            }
        }
        ImGui::EndDisabled();
        help("Which army slot each creature uses. The Wolf, Robot and Monkey\n"
             "can be Close Combat, Ranged or Mounted; the Shark only a Special.\n"
             "Needs the option above. Online, the host's setting applies.");
        badge(WIRED);
        // SG-0098 (docs/480): each creature unlocked with a stock unit, as a
        // custom unit's "Unlocked with" (SG-0096). lb_teams_unit_state reads it.
        ImGui::SeparatorText("Creature Unlocks");
        ImGui::BeginDisabled(!g_set.creatures);
        for (int i = 0; i < 4; ++i) {
            int& cur = g_set.creature_unlock[i];
            const std::string shown_name = cur > 0
                ? std::string(lb_teams_unit_name(cur)) + " (" + std::to_string(cur) + ")"
                : std::string("None (always available)");
            char label[64];
            std::snprintf(label, sizeof label, "%s unlocked with", kWho[i]);
            ImGui::SetNextItemWidth(220.0f * g_ui_scale);
            if (ImGui::BeginCombo(label, shown_name.c_str())) {
                if (ImGui::Selectable("None (always available)##cu", cur == 0)) cur = 0;
                for (int s = 0; s < LB_TEAM_SLOTS; ++s) {
                    const int n = lb_teams_slot_count(s);
                    for (int k = 0; k < n; ++k) {
                        const int bp = lb_teams_slot_unit(s, k);
                        if (bp <= 0 || bp > 181 || bp == 169 || bp == 138 || bp == 155 || bp == 153)
                            continue;   // stock units with a minifig only
                        const std::string nm = std::string(lb_teams_unit_name(bp)) + " (" +
                                               std::to_string(bp) + ")##cu" + std::to_string(bp);
                        if (ImGui::Selectable(nm.c_str(), cur == bp)) cur = bp;
                    }
                }
                ImGui::EndCombo();
            }
        }
        ImGui::EndDisabled();
        help("A creature can be picked on the army screen only once the unit\n"
             "named here is unlocked on your save, like a custom unit's\n"
             "\"Unlocked with\". None: always available, as before. The\n"
             "computer's armies are not limited. Only your save is affected.");
        badge(WIRED);
    }
    ImGui::Separator();

    // The dropdown: King (Free Play's default), the save's team when it is
    // not King's, the save's recent armies (docs/388), then the player's own
    // presets. Everything before the presets is read-only here.
    std::vector<TeamPreset> list;
    {
        TeamPreset king;
        king.name = "King (default)";
        lb_teams_king_default(&king.team);
        list.push_back(king);
        LbTeam save;
        int confirmed = 0;
        if (lb_teams_read_save(&save, &confirmed) && confirmed &&
            !lb_teams_is_default(&save))
            list.push_back(TeamPreset{"Save File Team", save});
        for (const TeamPreset& c : teams_parse(g_set.team_save_cache))
            list.push_back(TeamPreset{"Recent save team, " + c.name, c.team});
    }
    const size_t builtin = list.size();
    std::vector<TeamPreset> mine = presets_parse();
    list.insert(list.end(), mine.begin(), mine.end());
    // A new recent entry shifts every index after it, so the choice is kept
    // by its label.
    if (!preset_label.empty()) {
        preset = 0;
        for (size_t i = 0; i < list.size(); ++i)
            if (list[i].name == preset_label) { preset = (int)i; break; }
    }
    if (preset >= (int)list.size()) preset = 0;

    // docs/388: choosing a team in the dropdown loads it; there is no Load
    // button.
    ImGui::SetNextItemWidth(230.0f * g_ui_scale);
    if (ImGui::BeginCombo("##preset", list[(size_t)preset].name.c_str())) {
        for (size_t i = 0; i < list.size(); ++i) {
            if (i == builtin && i > 0) ImGui::Separator();
            if (ImGui::Selectable(list[i].name.c_str(), (int)i == preset)) {
                preset = (int)i;
                preset_label = list[i].name;
                team = list[i].team;
                msg = "Loaded " + list[i].name + ".";
                msg_bad = false;
            }
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    if (ImGui::Button("Randomize")) {
        lb_teams_randomize(&team, lb_teams_unit_state(0) >= 0 ? 1 : 0);
        msg = "Each slot drawn at random.";
        msg_bad = false;
    }
    help("Pick a team from the list to load it. Randomize picks each slot\n"
         "from the units your save has.\n\n"
         "\"Recent save team\" entries are your save's last five armies, kept\n"
         "automatically in case one gets replaced. They can't be deleted.");
    ImGui::SetNextItemWidth(170.0f * g_ui_scale);
    ImGui::InputTextWithHint("##name", "preset name", name, sizeof name);
    ImGui::SameLine();
    if (ImGui::Button("Save")) {
        std::string nm;
        for (const char* c = name; *c; ++c)
            if (*c != '=' && *c != ';' && *c != '"' && *c != '\\') nm += *c;
        if (nm.empty() && preset >= (int)builtin)
            nm = list[(size_t)preset].name;   // overwrite the one selected
        if (nm.empty()) {
            msg = "Give the preset a name.";
            msg_bad = true;
        } else {
            bool found = false;
            for (TeamPreset& tp : mine)
                if (tp.name == nm) { tp.team = team; found = true; }
            if (!found) mine.push_back(TeamPreset{nm, team});
            if (presets_write(mine)) {
                msg = "Saved \"" + nm + "\".";
                msg_bad = false;
                preset = (int)builtin;
                for (size_t i = 0; i < mine.size(); ++i)
                    if (mine[i].name == nm) preset = (int)(builtin + i);
                preset_label = nm;
                name[0] = 0;
            } else {
                msg = "Too many presets to store.";
                msg_bad = true;
            }
        }
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(preset < (int)builtin);
    if (ImGui::Button("Delete")) {
        const std::string nm = list[(size_t)preset].name;
        mine.erase(mine.begin() + (preset - (int)builtin));
        presets_write(mine);
        preset = 0;
        preset_label.clear();
        msg = "Deleted \"" + nm + "\".";
        msg_bad = false;
    }
    ImGui::EndDisabled();
    ImGui::Separator();

    if (!lb_teams_atlas(g_team_renderer, 0))
        ImGui::TextDisabled("%s", lb_teams_icons_status());
    const float s = 1.5f * g_ui_scale;
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(1.0f, 1.0f));
    team_screen(&team, &slot, s);
    ImGui::PopStyleVar();
    ImGui::Text("%s: %s", lb_teams_slot_label(slot),
                lb_teams_unit_name(team.pick[slot]));
    ImGui::Separator();

    const char* blocked = lb_teams_set_team_blocked();
    ImGui::BeginDisabled(blocked != nullptr);
    if (ImGui::Button("Set Team")) {
        char buf[160];
        msg_bad = !lb_teams_set_team(&team, buf, sizeof buf);
        msg = buf;
    }
    ImGui::EndDisabled();
    if (blocked && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", blocked);
    ImGui::SameLine();
    if (ImGui::Button("Set Enemy Team")) {
        team_put(g_set.enemy_team, team);
        msg = "Free Play's Custom opponent is now this team.";
        msg_bad = false;
    }
    help("Set Team saves this as your army. Only units you've unlocked and\n"
         "bought; not in a battle (or paused), lobby, or while hosting.\n\n"
         "Set Enemy Team is Free Play's Custom opponent (the crown).");
    if (blocked) ImGui::TextDisabled("Set Team: %s", blocked);
    if (!msg.empty()) {
        if (msg_bad)
            ImGui::TextColored(ImVec4(1.0f, 0.5f, 0.4f, 1.0f), "%s", msg.c_str());
        else
            ImGui::TextColored(ImVec4(0.5f, 1.0f, 0.5f, 1.0f), "%s", msg.c_str());
    }
    // The enemy team as it stands.
    ImGui::TextDisabled("Custom opponent:");
    const LbTeam enemy = team_of(g_set.enemy_team);
    for (int k = 0; k < LB_TEAM_SLOTS; ++k) {
        ImGui::SameLine();
        char id[16];
        std::snprintf(id, sizeof id, "##enemy%d", k);
        unit_button(id, enemy.pick[k], 16.0f * g_ui_scale, false, 1.0f, false);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s: %s", lb_teams_slot_label(k),
                              lb_teams_unit_name(enemy.pick[k]));
    }
    badge(WIRED);
    team_put(g_set.team_working, team);
    tab_end();
}

// The ban list as bits over blueprints 0..191, from g_set.banned_units.
void bans_bits(unsigned char bits[24]) {
    std::memset(bits, 0, 24);
    for (const char* p = g_set.banned_units; *p;) {
        const int bp = std::atoi(p);
        if (bp >= 0 && bp < 192 && !lb_teams_is_king_default(bp))
            bits[bp >> 3] |= (unsigned char)(1u << (bp & 7));
        while (*p && *p != ',') ++p;
        if (*p) ++p;
    }
}

void bans_store(const unsigned char bits[24]) {
    std::string o;
    for (int bp = 0; bp < 192; ++bp)
        if ((bits[bp >> 3] >> (bp & 7)) & 1) {
            if (!o.empty()) o += ',';
            o += std::to_string(bp);
        }
    std::snprintf(g_set.banned_units, sizeof g_set.banned_units, "%s", o.c_str());
}

// docs/410: the ban list as a file, like the Balance values: the blueprint
// numbers, with the names beside them for a reader (ignored on import).
bool bans_export(const char* path, const unsigned char bits[24]) {
    std::string names;
    for (int bp = 0; bp < 192; ++bp)
        if ((bits[bp >> 3] >> (bp & 7)) & 1) {
            if (!names.empty()) names += ", ";
            names += lb_teams_unit_name_stock(bp);
        }
    std::string o = "{\n  \"lb_bans\": 1,\n";
    json_put_str(o, "banned_units", g_set.banned_units, true);
    json_put_str(o, "names", names.c_str(), false);
    o += "}\n";
    FILE* f = std::fopen(path, "wb");
    const bool ok = f && std::fwrite(o.data(), 1, o.size(), f) == o.size();
    if (f) std::fclose(f);
    return ok;
}
// Into g_set.banned_units and `bits`; the count of banned units, or -1 when
// the file is not a ban list.
int bans_import(const char* path, unsigned char bits[24]) {
    std::string s;
    if (FILE* f = std::fopen(path, "rb")) {
        char chunk[4096];
        size_t got;
        while ((got = std::fread(chunk, 1, sizeof chunk, f)) > 0 && s.size() < (1u << 16))
            s.append(chunk, got);
        std::fclose(f);
    }
    if (s.find("\"lb_bans\"") == std::string::npos ||
        s.find("\"banned_units\"") == std::string::npos)
        return -1;
    char list[512] = "";
    json_get_str(s, "banned_units", list, sizeof list);
    std::snprintf(g_set.banned_units, sizeof g_set.banned_units, "%s", list);
    bans_bits(bits);   // drops anything out of range, and the King team
    bans_store(bits);
    int n = 0;
    for (int bp = 0; bp < 192; ++bp) n += (bits[bp >> 3] >> (bp & 7)) & 1;
    return n;
}

// docs/419: LB_BAN_ROUNDTRIP=<path> exports the current list there, clears
// it, imports the file back and logs whether the list came back the same:
// the Export and Import buttons' own code, without their file dialogs.
// LB_BAN_ROUNDTRIP_SET=<list> first sets a list to try. Test aid only.
void bans_roundtrip_if_asked() {
    static bool done = false;
    const char* path = std::getenv("LB_BAN_ROUNDTRIP");
    if (done || !path || !lb_teams_unit_name(1)) return;
    done = true;
    const std::string mine = g_set.banned_units;   // put back afterwards
    if (const char* set = std::getenv("LB_BAN_ROUNDTRIP_SET"))
        std::snprintf(g_set.banned_units, sizeof g_set.banned_units, "%s", set);
    unsigned char bits[24], back[24];
    bans_bits(bits);
    bans_store(bits);
    const std::string before = g_set.banned_units;
    const bool wrote = bans_export(path, bits);
    g_set.banned_units[0] = '\0';
    const int n = bans_import(path, back);
    std::fprintf(stderr, "[lb_bans] round trip through %s: wrote %s, read %d unit(s), "
                 "list %s (\"%s\" -> \"%s\")\n", path, wrote ? "yes" : "NO", n,
                 before == g_set.banned_units && std::memcmp(bits, back, 24) == 0
                     ? "IDENTICAL" : "DIFFERS",
                 before.c_str(), g_set.banned_units);
    std::fflush(stderr);
    std::snprintf(g_set.banned_units, sizeof g_set.banned_units, "%s", mine.c_str());
}

// ---- docs/429: map bans, per-map unit bans, ban presets ---------------------

bool ban_preset_apply(int i, std::string* msg);
bool ban_preset_export(const char* path);
bool ban_preset_import(const char* path);

// Once per frame: this machine's map settings to lb_mapbans.cpp (parsed only
// when they changed). Test aids, all off by default: LB_RANDOM_MAPS=1 adds the
// Random entries, LB_TOURNEY_TEAM=1 turns Random team (tourney) on, and
// LB_TEST_BAN_PRESET=<index> applies that bundled preset once the game can
// name its units.
void maps_sync_local() {
    static std::string last;
    static bool preset_done = false;
    if (!preset_done) {
        if (const char* p = std::getenv("LB_TEST_BAN_PRESET")) {
            std::string m;
            if (ban_preset_apply(std::atoi(p), &m)) {
                preset_done = true;
                std::fprintf(stderr, "[lb_maps] test preset %s: %s\n", p, m.c_str());
                std::fflush(stderr);
            } else if (m.find("not ") == std::string::npos) {
                preset_done = true;   // a real failure: do not retry forever
            }
        } else {
            preset_done = true;
        }
    }
    // LB_BANPRESET_ROUNDTRIP=<path>: once a preset is in force, export it, clear
    // the lists, import the file and log whether they came back the same.
    if (const char* path = std::getenv("LB_BANPRESET_ROUNDTRIP")) {
        static bool rt_done = false;
        if (!rt_done && g_set.ban_preset[0]) {
            rt_done = true;
            {   // the stored order is by blueprint: compare like with like
                unsigned char nb[24];
                bans_bits(nb);
                bans_store(nb);
            }
            const std::string a = std::string(g_set.banned_units) + "|" + g_set.banned_maps +
                                  "|" + g_set.unit_map_bans + "|" + g_set.ban_preset + "|" +
                                  g_set.ban_preset_maps;
            const bool wrote = ban_preset_export(path);
            g_set.banned_units[0] = g_set.banned_maps[0] = g_set.unit_map_bans[0] = '\0';
            g_set.ban_preset[0] = g_set.ban_preset_maps[0] = '\0';
            const bool read = ban_preset_import(path);
            const std::string b = std::string(g_set.banned_units) + "|" + g_set.banned_maps +
                                  "|" + g_set.unit_map_bans + "|" + g_set.ban_preset + "|" +
                                  g_set.ban_preset_maps;
            std::fprintf(stderr, "[lb_maps] ban preset round trip through %s: wrote %s, "
                         "read %s, lists %s (\"%s\")\n", path, wrote ? "yes" : "NO",
                         read ? "yes" : "NO", a == b ? "IDENTICAL" : "DIFFER", b.c_str());
            std::fflush(stderr);
        }
    }
    // LB_PANEL_OPEN_AT=<seconds>: opens the settings panel once, that long after
    // launch (a held two-instance test photographs a joiner's pages this way).
    if (const char* v = std::getenv("LB_PANEL_OPEN_AT")) {
        static const auto t0 = std::chrono::steady_clock::now();
        static bool opened = false;
        if (!opened && std::chrono::duration<double>(std::chrono::steady_clock::now() - t0)
                               .count() >= std::atof(v)) {
            opened = true;
            g_visible = true;
        }
    }
    // LB_BANNED_MAPS=<tokens> sets the map bans (for example every stock map,
    // "s1,s2,...,s30", to list only mod maps); LB_UNIT_MAP_BANS the per-map
    // unit bans.
    if (const char* v = std::getenv("LB_BANNED_MAPS"))
        std::snprintf(g_set.banned_maps, sizeof g_set.banned_maps, "%s", v);
    if (const char* v = std::getenv("LB_UNIT_MAP_BANS"))
        std::snprintf(g_set.unit_map_bans, sizeof g_set.unit_map_bans, "%s", v);
    if (const char* v = std::getenv("LB_BANNED_UNITS"))
        std::snprintf(g_set.banned_units, sizeof g_set.banned_units, "%s", v);
    if (const char* v = std::getenv("LB_RANDOM_MAPS")) g_set.random_maps = std::atoi(v) != 0;
    if (const char* v = std::getenv("LB_TOURNEY_TEAM")) g_set.tourney_team = std::atoi(v) != 0;
    std::string key = std::string(g_set.banned_maps) + "|" + g_set.unit_map_bans + "|" +
                      g_set.ban_preset_maps + "|" + (g_set.ban_preset[0] ? "1" : "0") +
                      (g_set.tourney_team ? "t" : "-") + (g_set.random_maps ? "r" : "-") +
                      std::to_string(lb_mods_count());
    if (key == last) return;
    last = key;
    lb_maps_set_local(g_set.banned_maps, g_set.unit_map_bans, g_set.ban_preset_maps,
                      g_set.ban_preset[0] ? 1 : 0, g_set.tourney_team ? 1 : 0,
                      g_set.random_maps ? 1 : 0);
}


std::string g_bp_msg;          // the presets section's last result
bool g_bp_msg_bad = false;
int g_bp_choice = 1;           // the preset picker
char g_bp_path[512] = "ban-preset.json";

// The tokens of a '+' list, one by one.
void tok_split(const std::string& s, char sep, std::vector<std::string>* out) {
    size_t a = 0;
    while (a <= s.size()) {
        size_t b = s.find(sep, a);
        if (b == std::string::npos) b = s.size();
        if (b > a) out->push_back(s.substr(a, b - a));
        a = b + 1;
    }
}

// A ban preset as a file: the three lists (language-independent numbers and
// hashes) with the names beside them for a reader, ignored on import.
bool ban_preset_export(const char* path) {
    char units[512], maps_names[1024], umb_names[1024];
    units[0] = '\0';
    for (int bp = 0, first = 1; bp < 192; ++bp) {
        unsigned char b[24];
        bans_bits(b);
        if (!((b[bp >> 3] >> (bp & 7)) & 1)) continue;
        std::snprintf(units + std::strlen(units), sizeof units - std::strlen(units),
                      "%s%s", first ? "" : ", ", lb_teams_unit_name_stock(bp));
        first = 0;
    }
    lb_maps_names_of(g_set.banned_maps, maps_names, sizeof maps_names);
    std::string um;
    std::vector<std::string> es;
    tok_split(g_set.unit_map_bans, ';', &es);
    for (const std::string& e : es) {
        const size_t c = e.find(':');
        if (c == std::string::npos) continue;
        lb_maps_names_of(e.c_str() + c + 1, umb_names, sizeof umb_names);
        if (!um.empty()) um += "; ";
        um += std::string(lb_teams_unit_name_stock(std::atoi(e.c_str()))) + " on " + umb_names;
    }
    std::string names = std::string("Units: ") + units + ". Maps: " + maps_names +
                        ". On some maps only: " + um + ".";
    std::string o = "{\n  \"lb_ban_preset\": 1,\n";
    json_put_str(o, "name", g_set.ban_preset[0] ? g_set.ban_preset : "My bans", true);
    json_put_str(o, "banned_units", g_set.banned_units, true);
    json_put_str(o, "banned_maps", g_set.banned_maps, true);
    json_put_str(o, "unit_map_bans", g_set.unit_map_bans, true);
    json_put_str(o, "names", names.c_str(), false);
    o += "}\n";
    FILE* f = std::fopen(path, "wb");
    const bool ok = f && std::fwrite(o.data(), 1, o.size(), f) == o.size();
    if (f) std::fclose(f);
    return ok;
}

bool ban_preset_import(const char* path) {
    std::string s;
    if (FILE* f = std::fopen(path, "rb")) {
        char chunk[4096];
        size_t got;
        while ((got = std::fread(chunk, 1, sizeof chunk, f)) > 0 && s.size() < (1u << 16))
            s.append(chunk, got);
        std::fclose(f);
    }
    if (s.find("\"lb_ban_preset\"") == std::string::npos) return false;
    char name[96] = "Imported";
    json_get_str(s, "name", name, sizeof name);
    g_set.banned_units[0] = g_set.banned_maps[0] = g_set.unit_map_bans[0] = '\0';
    json_get_str(s, "banned_units", g_set.banned_units, sizeof g_set.banned_units);
    json_get_str(s, "banned_maps", g_set.banned_maps, sizeof g_set.banned_maps);
    json_get_str(s, "unit_map_bans", g_set.unit_map_bans, sizeof g_set.unit_map_bans);
    unsigned char bits[24];
    bans_bits(bits);    // drops anything out of range, and the King team
    bans_store(bits);
    std::snprintf(g_set.ban_preset, sizeof g_set.ban_preset, "%s", name);
    std::snprintf(g_set.ban_preset_maps, sizeof g_set.ban_preset_maps, "%s",
                  g_set.banned_maps);
    return true;
}

// Preset `i` applied to the lists. Bundled "None" clears every ban and leaves no
// preset active.
bool ban_preset_apply(int i, std::string* msg) {
    char units[512], maps[512], umb[768], note[160];
    if (!lb_maps_preset_resolve(i, units, sizeof units, maps, sizeof maps, umb,
                                sizeof umb, note, sizeof note)) {
        *msg = note;
        return false;
    }
    std::snprintf(g_set.banned_units, sizeof g_set.banned_units, "%s", units);
    std::snprintf(g_set.banned_maps, sizeof g_set.banned_maps, "%s", maps);
    std::snprintf(g_set.unit_map_bans, sizeof g_set.unit_map_bans, "%s", umb);
    if (i == 0) {
        g_set.ban_preset[0] = '\0';
        g_set.ban_preset_maps[0] = '\0';
    } else {
        std::snprintf(g_set.ban_preset, sizeof g_set.ban_preset, "%s",
                      lb_maps_preset_name(i));
        std::snprintf(g_set.ban_preset_maps, sizeof g_set.ban_preset_maps, "%s", maps);
    }
    *msg = i == 0 ? std::string("Cleared: no bans.")
                  : std::string("Applied \"") + lb_maps_preset_name(i) + "\". " + note;
    return true;
}

// The Presets section at the foot of Ban Units and Ban Maps.
void draw_ban_presets(bool idle) {
    ImGui::Separator();
    ImGui::TextUnformatted("Presets");
    guide("A preset sets all unit and map bans at once; you can tweak them after. "
          "Export and Import save bans to a file. Online, the host's bans apply.");
    ImGui::BeginDisabled(!idle);
    const int n = lb_maps_preset_count();
    ImGui::SetNextItemWidth(360.0f * g_ui_scale);
    if (ImGui::BeginCombo("Preset", lb_maps_preset_name(g_bp_choice))) {
        for (int i = 0; i < n; ++i)
            if (ImGui::Selectable(lb_maps_preset_name(i), i == g_bp_choice))
                g_bp_choice = i;
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    if (ImGui::Button("Apply")) g_bp_msg_bad = !ban_preset_apply(g_bp_choice, &g_bp_msg);
    ImGui::SetItemTooltip("Replaces your unit and map bans with the preset's.");
    ImGui::TextDisabled("In force: %s", g_set.ban_preset[0] ? g_set.ban_preset
                                                            : "None (your own bans)");
    ImGui::InputText("File", g_bp_path, sizeof g_bp_path);
    if (ImGui::Button("Export bans (.json)...") &&
        lb_pick_json_file(g_bp_path, (int)sizeof g_bp_path, 1)) {
        g_bp_msg_bad = !ban_preset_export(g_bp_path);
        g_bp_msg = g_bp_msg_bad ? "Could not write that file." : "Exported the bans.";
    }
    ImGui::SetItemTooltip("Saves all unit and map bans to a file.");
    ImGui::SameLine();
    if (ImGui::Button("Import bans (.json)...") &&
        lb_pick_json_file(g_bp_path, (int)sizeof g_bp_path, 0)) {
        g_bp_msg_bad = !ban_preset_import(g_bp_path);
        g_bp_msg = g_bp_msg_bad ? "That is not a ban preset file."
                                : std::string("Imported \"") + g_set.ban_preset + "\".";
    }
    ImGui::SetItemTooltip("Loads a file made by Export. It replaces your bans.");
    ImGui::Spacing();
    ImGui::Checkbox("Random team (tourney)", &g_set.tourney_team);
    help("Everyone in a game you host, and Free Play's Random opponent, gets\n"
         "a random army with no banned units. Any unit can be drawn, bought\n"
         "or not. Online, every player gets the same teams.");
    if (g_set.tourney_team) {
        ImGui::SameLine();
        ImGui::TextDisabled("Seed: %u", lb_maps_current_seed());
    }
    ImGui::EndDisabled();
    if (!g_bp_msg.empty())
        ImGui::TextColored(g_bp_msg_bad ? ImVec4(1.0f, 0.5f, 0.4f, 1.0f)
                                        : ImVec4(0.6f, 0.9f, 0.6f, 1.0f),
                           "%s", g_bp_msg.c_str());
}

// One unit's maps, for the right-click popup and the table's Edit.
int g_umb_unit = -1;
bool g_umb_request = false;   // OpenPopup must run at the page's own ID level

void draw_umb_popup(bool idle) {
    if (g_umb_request) {
        g_umb_request = false;
        ImGui::OpenPopup("Ban on maps");
    }
    if (!ImGui::BeginPopup("Ban on maps")) return;
    const int bp = g_umb_unit;
    ImGui::Text("%s", lb_teams_unit_name(bp));
    guide("Tick the maps this unit is banned on. It stays allowed on the others.");
    ImGui::BeginDisabled(!idle);
    char toks[256];
    lb_maps_umb_get(g_set.unit_map_bans, bp, toks, sizeof toks);
    std::string cur = toks;
    bool changed = false;
    // SG-0103 (docs/483): whole map categories, as tokens of the same list
    // (lb_mapbans.cpp classifies the match's map from its file).
    {
        auto has = [&](const char* tok) {
            std::vector<std::string> v;
            tok_split(cur, '+', &v);
            return std::find(v.begin(), v.end(), std::string(tok)) != v.end();
        };
        auto put = [&](const char* tok, bool on) {
            std::vector<std::string> v;
            tok_split(cur, '+', &v);
            auto it = std::find(v.begin(), v.end(), std::string(tok));
            if (on && it == v.end()) v.push_back(tok);
            if (!on && it != v.end()) v.erase(it);
            cur.clear();
            for (const std::string& t : v) {
                if (!cur.empty()) cur += '+';
                cur += t;
            }
            changed = true;
        };
        bool land = has("cL"), water = has("cW"), large = has("cX");
        if (ImGui::Checkbox("All Land Maps", &land)) put("cL", land);
        help("Banned on every map that is not a water map, mod maps included.");
        if (ImGui::Checkbox("All Water Maps", &water)) put("cW", water);
        help("Banned on every map where a tenth or more of the ground is\n"
             "water, mod maps included.");
        if (ImGui::Checkbox("All Large Maps (128)", &large)) put("cX", large);
        help("Banned on every map 128 tiles wide or tall (no stock map is).\n"
             "Online, the host's choices apply.");
        badge(WIRED);
    }
    ImGui::BeginChild("##umbmaps", ImVec2(340.0f * g_ui_scale, 280.0f * g_ui_scale), true);
    const int count = lb_maps_count();
    for (int i = 0; i < count; ++i) {
        char tok[32], name[64];
        int players = 0;
        if (!lb_maps_entry(i, tok, sizeof tok, name, sizeof name, &players)) continue;
        std::vector<std::string> v;
        tok_split(cur, '+', &v);
        bool on = std::find(v.begin(), v.end(), std::string(tok)) != v.end();
        std::string label = name;
        if (i >= 30) label += " (mod)";
        if (ImGui::Checkbox(label.c_str(), &on)) {
            auto it = std::find(v.begin(), v.end(), std::string(tok));
            if (on && it == v.end()) v.push_back(tok);
            if (!on && it != v.end()) v.erase(it);
            cur.clear();
            for (const std::string& t : v) {
                if (!cur.empty()) cur += '+';
                cur += t;
            }
            changed = true;
        }
    }
    ImGui::EndChild();
    if (changed) lb_maps_umb_set(g_set.unit_map_bans, sizeof g_set.unit_map_bans, bp,
                                 cur.c_str());
    if (ImGui::Button("Clear")) {
        lb_maps_umb_set(g_set.unit_map_bans, sizeof g_set.unit_map_bans, bp, "");
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Done")) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

void tab_ban_units() {
    if (!tab_begin("Ban Units")) return;
    const int net = lb_net_guest_state();
    const bool idle = (net == 0 || net == -1);
    const bool joined = net == 9 || net == 6 || net == 7 || net == 5 || net == 12;
    guide("Banned units can't be used in games you host; a player who brings one gets "
          "King's unit instead. Click a unit to ban it everywhere, right-click to ban it "
          "on some maps or kinds of map (land, water, large). Online, the host's bans apply.");
    ImGui::TextDisabled("The King team is the default and can't be banned.");
    unsigned char bits[24];
    bans_bits(bits);
    unsigned char shown[24];
    std::memcpy(shown, bits, sizeof shown);
    unsigned from = 0;
    const bool got = joined && lb_teams_received_bans(shown, 24, &from);
    char rmaps[512] = "", rumb[768] = "";
    const bool got_maps = joined && lb_maps_received(rmaps, sizeof rmaps, rumb, sizeof rumb);
    const char* umb_shown = joined ? (got_maps ? rumb : "") : g_set.unit_map_bans;
    if (joined)
        ImGui::TextColored(ImVec4(0.9f, 0.8f, 0.4f, 1.0f),
                           got ? "Showing the host's bans for this game."
                               : "Waiting for the host's bans.");
    else if (!idle)
        ImGui::TextColored(ImVec4(0.9f, 0.8f, 0.4f, 1.0f),
                           "Hosting: these bans are sent to players who join. "
                           "They are fixed until you leave.");
    ImGui::Separator();
    const float size = 24.0f * 1.25f * g_ui_scale;
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(1.0f, 1.0f));
    const float pitch = size + 2.0f + ImGui::GetStyle().ItemSpacing.x;
    int per_row = (int)(ImGui::GetContentRegionAvail().x / pitch);
    if (per_row < 4) per_row = 4;
    bool changed = false;
    ImGui::BeginDisabled(!idle);
    for (int slot = 0; slot < LB_TEAM_SLOTS; ++slot) {
        ImGui::TextDisabled("%s", lb_teams_slot_label(slot));
        const int n = lb_teams_slot_count(slot);
        for (int k = 0; k < n; ++k) {
            const int bp = lb_teams_slot_unit(slot, k);
            if (k % per_row) ImGui::SameLine();
            const bool king = lb_teams_is_king_default(bp) != 0;
            const bool banned = !king && ((shown[bp >> 3] >> (bp & 7)) & 1);
            char toks[256];
            const bool on_maps = !king && lb_maps_umb_get(umb_shown, bp, toks, sizeof toks);
            char id[16];
            std::snprintf(id, sizeof id, "##ban%d", bp);
            ImGui::BeginDisabled(king);
            if (unit_button(id, bp, size, banned,
                            banned ? 10.0f / 31.0f : on_maps ? 0.55f : 1.0f,
                            false) && !king) {
                bits[bp >> 3] ^= (unsigned char)(1u << (bp & 7));
                changed = true;
            }
            ImGui::EndDisabled();
            if (!king && ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
                g_umb_unit = bp;
                g_umb_request = true;
            }
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                char where[512] = "";
                if (on_maps) lb_maps_names_of(toks, where, sizeof where);
                ImGui::SetTooltip("%s (%s)%s%s%s", lb_teams_unit_name(bp),
                                  faction_name(lb_teams_unit_faction(bp)),
                                  king ? "\nThe King team can't be banned."
                                       : banned ? "\nBanned everywhere" : "",
                                  on_maps ? "\nBanned on: " : "", where);
            }
        }
    }
    ImGui::PopStyleVar();
    if (ImGui::Button("Allow all")) {
        std::memset(bits, 0, sizeof bits);
        g_set.unit_map_bans[0] = '\0';
        changed = true;
    }
    ImGui::SetItemTooltip("Clears all unit bans, including per-map ones.");
    // docs/410: the list as a file, like the Balance values: the blueprint
    // numbers, with the names beside them for a reader (ignored on import).
    static char path[512] = "bans.json";
    static std::string msg;
    static bool msg_bad = false;
    ImGui::SameLine();
    if (ImGui::Button("Export...") &&
        lb_pick_json_file(path, (int)sizeof path, 1)) {
        msg_bad = !bans_export(path, bits);
        msg = msg_bad ? "Could not write that file." : "Exported the ban list.";
    }
    ImGui::SameLine();
    if (ImGui::Button("Import...") &&
        lb_pick_json_file(path, (int)sizeof path, 0)) {
        const int n = bans_import(path, bits);
        if (n < 0) {
            msg = "That is not a ban list file.";
            msg_bad = true;
        } else {
            changed = true;
            msg = "Imported " + std::to_string(n) + " banned unit(s).";
            msg_bad = false;
        }
    }
    ImGui::EndDisabled();
    badge(WIRED);
    if (!msg.empty())
        ImGui::TextColored(msg_bad ? ImVec4(1.0f, 0.5f, 0.4f, 1.0f)
                                   : ImVec4(0.6f, 0.9f, 0.6f, 1.0f),
                           "%s", msg.c_str());
    if (changed) bans_store(bits);
    // docs/429: the units banned on some maps only, with the maps beside them.
    {
        std::vector<std::string> es;
        tok_split(umb_shown, ';', &es);
        if (!es.empty()) {
            ImGui::Spacing();
            ImGui::TextDisabled("Banned on some maps only (right-click a unit to change):");
            if (ImGui::BeginTable("##umbtab", 3, ImGuiTableFlags_RowBg |
                                  ImGuiTableFlags_SizingStretchProp)) {
                ImGui::TableSetupColumn("Unit", ImGuiTableColumnFlags_WidthStretch, 1.0f);
                ImGui::TableSetupColumn("Banned on", ImGuiTableColumnFlags_WidthStretch, 3.0f);
                ImGui::TableSetupColumn("##edit", ImGuiTableColumnFlags_WidthFixed, 70.0f * g_ui_scale);
                ImGui::TableHeadersRow();
                for (const std::string& e : es) {
                    const size_t c = e.find(':');
                    if (c == std::string::npos) continue;
                    const int bp = std::atoi(e.c_str());
                    char where[1024];
                    lb_maps_names_of(e.c_str() + c + 1, where, sizeof where);
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(lb_teams_unit_name(bp));
                    ImGui::TableNextColumn();
                    ImGui::TextWrapped("%s", where);
                    ImGui::TableNextColumn();
                    ImGui::PushID(bp);
                    ImGui::BeginDisabled(!idle);
                    if (ImGui::SmallButton("Edit")) {
                        g_umb_unit = bp;
                        g_umb_request = true;
                    }
                    ImGui::EndDisabled();
                    ImGui::PopID();
                }
                ImGui::EndTable();
            }
        }
    }
    draw_umb_popup(idle);
    draw_ban_presets(idle);
    tab_end();
}

// docs/429: Balance > Ban Maps.
void tab_ban_maps() {
    if (!tab_begin("Ban Maps")) return;
    const int net = lb_net_guest_state();
    const bool idle = (net == 0 || net == -1);
    const bool joined = net == 9 || net == 6 || net == 7 || net == 5 || net == 12;
    guide("Ticked maps are removed from the map list in Free Play and games you host. "
          "Online, the host's list applies.");
    char rmaps[512] = "", rumb[768] = "";
    const bool got = joined && lb_maps_received(rmaps, sizeof rmaps, rumb, sizeof rumb);
    const char* list = joined ? (got ? rmaps : "") : g_set.banned_maps;
    if (joined)
        ImGui::TextColored(ImVec4(0.9f, 0.8f, 0.4f, 1.0f),
                           got ? "Showing the host's map bans for this game."
                               : "Waiting for the host's map bans.");
    else if (!idle)
        ImGui::TextColored(ImVec4(0.9f, 0.8f, 0.4f, 1.0f),
                           "Hosting: these bans are sent to players who join. "
                           "They are fixed until you leave.");
    ImGui::BeginDisabled(!idle);
    ImGui::Checkbox("Add Random to the map lists", &g_set.random_maps);
    help("Adds \"Random\" to the map lists; it picks a map that isn't banned.\n"
         "With a ban preset on, \"Random (tourney)\" picks from that preset's maps.");
    ImGui::EndDisabled();
    ImGui::Separator();
    const int count = lb_maps_count();
    int banned_n = 0;
    ImGui::BeginDisabled(!idle);
    const float col_x0 = ImGui::GetCursorPosX();
    const float col_w = ImGui::GetContentRegionAvail().x * 0.5f;
    for (int i = 0; i < count; ++i) {
        char tok[32], name[64];
        int players = 0;
        if (!lb_maps_entry(i, tok, sizeof tok, name, sizeof name, &players)) continue;
        if (i == 30) ImGui::TextDisabled("Mod maps (from your mods folder)");
        if (i < 30 && (i & 1)) ImGui::SameLine(col_x0 + col_w);   // two columns
        bool on = lb_maps_list_has(list, tok) != 0;
        banned_n += on;
        char label[160];
        std::snprintf(label, sizeof label, "%s  (%d players)##map%d", name, players, i);
        if (ImGui::Checkbox(label, &on) && idle)
            lb_maps_list_toggle(g_set.banned_maps, sizeof g_set.banned_maps, tok);
    }
    if (ImGui::Button("Allow all")) g_set.banned_maps[0] = '\0';
    ImGui::SetItemTooltip("Clears the map bans.");
    ImGui::EndDisabled();
    ImGui::TextDisabled("%d map(s) banned. At most 16 mod maps can be banned.", banned_n);
    badge(WIRED);
    draw_ban_presets(idle);
    tab_end();
}

void tab_music() {
    if (!tab_begin("Music")) return;
    // Measured: on a castle map with an EARTH builder on the field, the
    // game's own side word reads 0 (King).
    ImGui::TextDisabled("The stock game always plays the King tracks in Free Play "
                        "and multiplayer.");
    ImGui::Separator();
    // docs/387: 4..9 always play one faction's music, whatever the map.
    const char* modes[] = {"Vanilla (King tracks)", "Random",
                           "Faction-aligned", "Map-specific",
                           "Always King", "Always Wizard", "Always Pirate",
                           "Always Imperial", "Always Earth", "Always Alien"};
    ImGui::Combo("Mode", &g_set.music_mode, modes, IM_ARRAYSIZE(modes));
    // Faction-aligned reads the side off YOUR BUILDER's blueprint: there is
    // exactly one builder per faction and every side has one, so it still
    // works in a campaign mission that starts without a hero. Map-specific
    // reads the tileset the level actually loaded -- King, Pirate or Mars --
    // which is what "castle / pirate / space" means to the cartridge.
    help("Faction-aligned: your faction's music.\n"
         "Map-specific: one of the map's two factions, picked each match.\n"
         "Random: any faction, picked each match.\n"
         "Always <faction>: that faction's music in every battle.");
    badge(WIRED);
    ImGui::Spacing();
    // WHAT IS ACTUALLY PLAYING, read back from the game rather than from what
    // this port asked for. "The setting is wired" and "the setting took
    // effect" are different claims and only the second one is audible.
    {
        int side = -1, kind = -1, strm = -1;
        lb_music_state(&side, &kind, &strm);
        static const char* const kSideName[6] = {
            "King", "Wizard", "Pirate", "Imperial", "Earth", "Alien"};
        static const char* const kKindName[4] = {
            "calm", "battle", "victory", "defeat"};
        ImGui::Text("Now: side %d (%s), %s, STRM base %d",
                    side,
                    (side >= 0 && side < 6) ? kSideName[side] : "?",
                    (kind >= 0 && kind < 4) ? kKindName[kind] : "?",
                    strm);
        const int want = lb_music_wanted_side();
        if (want < 0)
            ImGui::TextDisabled("  This port is not overriding it.");
        else
            ImGui::TextDisabled("  This port wants side %d (%s).", want,
                                (want < 6) ? kSideName[want] : "?");
    }
    ImGui::Spacing();
    // docs/427: the notification sound -- local only, its own audio device.
    ImGui::Separator();
    guide("Notification sound: plays when a chat message or notice arrives.");
    {
        const char* items[9];
        for (int i = 0; i < 9; ++i) items[i] = lb_sfx_choice_name(i);
        ImGui::Combo("Notification sound", &g_set.notify_sound, items, 9);
        ImGui::SliderInt("Volume##notify", &g_set.notify_volume, 0, 100, "%d%%");
        if (ImGui::Button("Play")) lb_sfx_preview();
        ImGui::SetItemTooltip("Plays the chosen sound.");
    }
    ImGui::Spacing();
    // BR-0047: the sounds of custom units (Balance > Custom units), mixed by
    // the host (lb_cunits.cpp). Each is peak-normalised when it loads; this
    // scales that level.
    ImGui::Separator();
    guide("Custom unit sounds: the WAV files of units made in the custom unit lab.");
    ImGui::SliderInt("Custom Unit Sound Volume", &g_set.cunit_volume, 0, 200, "%d%%");
    help("How loud custom units' own sounds play. 100% is the level every\n"
         "custom sound is normalised to, close to the game's own effects.\n"
         "Only you hear this; it is not sent to other players.");
    badge(WIRED);
    ImGui::Spacing();
    // SG-0112: the cartridge restores its saved volumes only once a profile
    // is loaded; LanguageSelect starts every boot at 127/127/50.
    ImGui::Checkbox("Remember Music And Effects Volume", &g_set.remember_volumes);
    help("The game's own Options volumes apply from the moment the game\n"
         "starts, instead of the full volume the intro and title screens\n"
         "always started at. Saving in the game's Options still decides\n"
         "what a profile keeps. Only you hear this.");
    badge(WIRED);
    ImGui::Spacing();
    // BR-0067 (docs/477): the cartridge plays the "upgrade complete" chime
    // for every army's upgrades, wherever they are.
    ImGui::Checkbox("Hear Only Your Own Upgrades", &g_set.own_research_sound);
    help("The game plays the \"upgrade complete\" chime for every army's\n"
         "upgrades, the computers' included, wherever they are on the map.\n"
         "On, you hear it only for your own. Off, as on the DS.\n"
         "Only you hear this; it is not sent to other players.");
    badge(WIRED);
    ImGui::Spacing();
    // HOW IT WORKS, kept here rather than printed at the player.
    //
    // The cartridge picks a track with func_02089c38(side, kind), a nested
    // jump table whose arms are `movs r0, #imm; bx lr` -- which is why
    // docs/98's six searches for the base ids as DATA all failed. The 24
    // immediates read out of it match the SDAT's faction sets exactly,
    // including that Imperial has seven calm tracks and nine battle ones. The
    // side it is called with is one word at 0x0214B41C+0x0C, and that word is
    // what this setting writes.
    tab_end();
}

// ── The top screen, as an overlay panel ────────────────────────────────────
//
// The main game window is the touch screen; the top screen is a movable and
// scalable ImGui overlay that starts in the lower-right corner.
//
// The pixels arrive from present_screens each frame. They cannot be drawn from
// the existing top-screen texture because that belongs to the TOP renderer and
// this overlay is bound to the bottom one, so they are re-uploaded into a
// texture of our own.
const void* g_top_pixels = nullptr;
// The panel's own scrubbed copy of the top screen, with the cartridge's camera
// box painted out. Never the frontend's buffer: see draw_top_screen.
std::vector<uint32_t> g_top_scrub;
// DID THIS FRAME'S TOP SCREEN ACTUALLY CONTAIN THE CARTRIDGE'S CAMERA BOX?
//
// Doubles as "is the minimap on the top screen right now", which is the real
// precondition for drawing the corrected box -- see draw_top_screen.
bool g_top_box_found = false;
int g_top_w = 0, g_top_h = 0;
SDL_Texture* g_top_tex = nullptr;
int g_top_tex_w = 0, g_top_tex_h = 0;
// LB_NOTOP=1 starts with the top-screen panel hidden.
//
// It is a HARNESS switch, and it exists because that panel has now broken two
// probes in the same way. ImGui windows swallow the clicks under them, the
// panel is drawn in the middle of the host window, and the guest's native 256
// columns are drawn in the middle too -- so a probe that clicks an in-band
// target through the frontend aims straight underneath it. The last one lost a
// whole run to it: a click grid around the hero reported 0 hits from 25 clicks
// that never reached the game at all, which reads as "selection is broken"
// when it is the probe that is.
//
// Only the INITIAL value. The checkbox still owns it from there, so nothing
// about the interactive UI changes.
bool g_top_visible = [] {
    const char* v = std::getenv("LB_NOTOP");
    return !(v && v[0] != '0');
}();

// The window's coverage in map pixels, published by draw_wide_field() so the
// minimap overlay can draw the box the cartridge cannot.
float g_view_x0 = 0.0f, g_view_y0 = 0.0f, g_view_x1 = 0.0f, g_view_y1 = 0.0f;
bool g_view_valid = false;

// Map a click to where the player actually pointed.
//
// With the wide field up, the window shows a REGION OF THE MAP, not the stock
// 256x192 screen, so the frontend's window-to-guest mapping sends the touch to
// an unrelated place -- clicks landing nowhere near the cursor. draw_wide_field
// publishes the covered region; this converts a normalised window position
// through it and back into guest screen coordinates, which is what the
// simulation expects.
//
// (u, v) are fractions of the window. Returns 0 when the wide field is not up,
// leaving the stock path alone.
extern "C" int lb_overlay_wide_touch(float u, float v, int* tx, int* ty) {
    if (!g_wide_field || !g_view_valid) return 0;
    int camx = 0, camy = 0;
    if (!lb_field_camera(&camx, &camy)) return 0;
    const float mx = g_view_x0 + u * (g_view_x1 - g_view_x0);
    const float my = g_view_y0 + v * (g_view_y1 - g_view_y0);
    int sx = (int)(mx - (float)camx);
    int sy = (int)(my - (float)camy);
    // Outside the camera the guest has no touch coordinate to give: the
    // simulation only accepts a point on its own screen. Clamping keeps the
    // click on the nearest edge rather than teleporting it somewhere arbitrary.
    if (sx < 0) sx = 0;
    if (sx > 255) sx = 255;
    if (sy < 0) sy = 0;
    if (sy > 191) sy = 191;
    if (tx) *tx = sx;
    if (ty) *ty = sy;
    return 1;
}
// FIND THE CARTRIDGE'S CAMERA BOX INSTEAD OF PREDICTING IT (docs/346).
//
// The defect: sometimes the original camera bounding box was still visible on
// the minimap alongside the one which represents the adaptive game window's
// aspect.
//
// The erase used to PREDICT where the cartridge drew its box -- from
// lb_widemap_cam_px(), the live pixel camera -- and scrub only within +/-2 px
// of that. Three ways that misses, each producing exactly "sometimes":
//
//   * that accessor returns invalid on ~1% of frames (docs/341), and the whole
//     erase was skipped on those;
//   * the cartridge draws its box with the camera IT used for that frame, and
//     during a pan the live reading can be a camera step away -- more than the
//     2 px margin covers on the minimap;
//   * lb_field_map_to_minimap() documents that it takes MAP coordinates and
//     adds the camera->map offset itself, and it was being handed the camera.
//
// And a miss did double damage: g_top_box_found (erased >= 8) is also the gate
// for drawing the CORRECTED box, so on a missed frame the original stayed and
// the corrected one could vanish.
//
// The box is a one-pixel near-white outline, (251,251,251) per docs/180, about
// 16x18 on the minimap, and nothing else inside the minimap is that bright
// (terrain tops out at (130,162,113)). So: within the minimap's own extent,
// take the first horizontal run of >= 12 such pixels as the top edge, confirm
// a matching run 12..24 rows below as the bottom edge, and return that
// rectangle. No camera involved.
extern "C" int lb_widemap_map_px(int* w, int* h);   // lb_widemap.cpp
static bool lb_find_cartridge_box(const uint32_t* src, int* ox0, int* oy0,
                                  int* ox1, int* oy1) {
    auto is_box = [](uint32_t px) {
        return ((px >> 16) & 0xFFu) >= 200u && ((px >> 8) & 0xFFu) >= 200u &&
               (px & 0xFFu) >= 200u;
    };
    // The minimap's extent: the map's corners through the same fit, with a
    // generous margin, clamped to the screen. Without a map size the whole
    // screen would include the white resource-bar digits, so refuse instead.
    int mw = 0, mh = 0;
    if (!lb_widemap_map_px(&mw, &mh) || mw <= 0 || mh <= 0) return false;
    float ax = 0.0f, ay = 0.0f, bx = 0.0f, by = 0.0f;
    lb_field_map_to_minimap(-64, -64, &ax, &ay);
    lb_field_map_to_minimap(mw + 64, mh + 64, &bx, &by);
    int rx0 = (int)ax, ry0 = (int)ay, rx1 = (int)bx, ry1 = (int)by;
    if (rx0 < 0) rx0 = 0;
    if (ry0 < 0) ry0 = 0;
    if (rx1 > 255) rx1 = 255;
    if (ry1 > 191) ry1 = 191;
    if (rx1 <= rx0 || ry1 <= ry0) return false;

    int tx0 = -1, tx1 = -1, ty = -1;
    for (int y = ry0; y <= ry1 && ty < 0; ++y) {
        int run = 0;
        for (int x = rx0; x <= rx1 + 1; ++x) {
            if (x <= rx1 && is_box(src[y * 256 + x])) {
                ++run;
                continue;
            }
            if (run >= 12) {
                tx0 = x - run;
                tx1 = x - 1;
                ty = y;
                break;
            }
            run = 0;
        }
    }
    if (ty < 0) return false;
    // The bottom edge: most of the same columns, 12..24 rows further down.
    const int need = (tx1 - tx0 + 1) * 3 / 4;
    for (int y = ty + 12; y <= ty + 24 && y <= ry1; ++y) {
        int cnt = 0;
        for (int x = tx0; x <= tx1; ++x)
            if (is_box(src[y * 256 + x])) ++cnt;
        if (cnt >= need) {
            *ox0 = tx0 - 1;
            *oy0 = ty - 1;
            *ox1 = tx1 + 1;
            *oy1 = y + 1;
            return true;
        }
    }
    return false;
}

// THE TOP SCREEN PANEL ONLY COMES IN THE DS SCREEN'S SHAPE.
//
// The floating top-screen panel is constrained to the DS screen's aspect, so
// it cannot be stretched into a shape that leaves empty space.
//
// The panel used to resize to any shape while the picture was FITTED inside
// it, so every shape but 4:3 was part picture and part bare panel. The
// imgui.ini beside the exe in port/runner/build had saved Size=338,214: at 1x
// that is a 322x179 content region, which the fit filled with a 238.7x179
// picture and 83 empty columns. Even the out-of-the-box size was one row off:
// 228 minus the 19-px title bar and 2 x 8 padding is 193 rows for a 192-row
// picture, so the default panel carried a 1-px strip under it.
//
// So the WINDOW is constrained, because that is where the empty space came
// from. imgui runs this callback on every size it is about to use -- the
// re-check at the top of every Begin, which is also how a size restored from
// imgui.ini reaches it on the first frame, and every drag of a grip or border
// (CalcWindowSizeAfterConstraint in imgui.cpp) -- and it returns a size whose
// content region holds the picture exactly.
//
// WHAT SURROUNDS THE PICTURE, read from the live style so the UI scale slider
// is honoured. ScaleAllSizes truncates every padding and imgui rounds the font
// size, so all of these are whole pixels at every scale:
//   * the title bar, GetFrameHeight(), which is exactly how imgui sizes it
//     (TitleBarHeight = FontSize + 2 * FramePadding.y);
//   * WindowPadding on each side;
//   * Image()'s own border, ImageBorderSize on each side (0 in this style).
// WindowBorderSize is left out on purpose: the border is drawn over the
// padding, and the content origin and extent (CursorStartPos,
// ContentRegionRect) are computed from WindowPadding alone.
//
// WHOLE STEPS, NOT A FREE SCALE. imgui truncates the returned size to whole
// pixels, and at 4:3 only a width that is a multiple of 4 has a whole-pixel
// height. So the size is a count of steps of the picture's shape in lowest
// terms -- 4x3 -- which keeps both sides integral AND the ratio exact. Native
// is 64 steps. (A shape that does not reduce to small terms would get coarse
// steps but keep its ratio; this panel is only ever handed 256x192, because
// the port widens the bottom screen and not the top -- apply_hooks.py 3c2.)
//
// WHICH AXIS DRIVES. A size can follow only one of the mouse's coordinates:
//   * An edge drag follows that edge. imgui sets the resize cursor for the
//     grip or border it is holding immediately before it asks for the
//     constrained size (UpdateWindowManualResize), so the cursor names it.
//     Guessing from which component of the size changed is not good enough:
//     in a corner drag either component equals the current size on any frame
//     the mouse happens to sit on that edge's line, and the frame would be
//     misread as an edge drag of the other axis -- a one-frame jump.
//   * A corner drag puts the corner at the aspect-correct point NEAREST the
//     mouse: the projection of the desired size onto the 4:3 diagonal. It
//     grows and shrinks alike in every direction and depends only on where
//     the mouse is, so it cannot oscillate. "Whichever axis changed more since
//     last frame" does -- modelled, not captured: with the mouse HELD STILL
//     after a mostly-rightward drag it alternated 392x317 / 324x266 every
//     frame. Once a frame follows x, the y the mouse points at can be further
//     from the new height than the mouse moved, so the next frame follows y,
//     and the one after that x again.
//   * No change at all -- the per-frame re-check, and so a restored size --
//     keeps the largest picture that fits inside the size as it stands, and
//     never grows the panel by itself. The 338x214 above comes back as
//     252x212: the picture it already showed, less the empty columns.
//
// THE FLOOR AND THE CAP live here too, in whole steps, because a clamp applied
// to each axis afterwards is exactly what would bend the ratio. The floor is
// the quarter scale the old constraint rectangle enforced (see the note at the
// call), raised if need be to imgui's own WindowMinSize, which imgui applies
// AFTER this callback. The cap is the host window's work area less the same
// 8 px keep_on_screen() and the clamp after Begin shrink to, so neither of
// those has to squeeze the panel off 4:3. Where the two conflict -- a host
// window smaller than the smallest panel -- the floor wins, as it did before.
//
// IT MUST STAY A PURE FUNCTION OF ITS INPUTS. imgui also calls it at the top
// of every Begin for an auto-fit estimate that it discards unless the window
// is auto-fitting (CalcWindowAutoFitSize -> CalcWindowSizeAfterConstraint), so
// any state kept here would be advanced by calls that resize nothing.
struct TopScreenFit {
    int w, h;   // the picture, in guest pixels: 256x192
};

static void top_screen_size_cb(ImGuiSizeCallbackData* data) {
    const TopScreenFit* fit = static_cast<const TopScreenFit*>(data->UserData);
    const ImGuiStyle& style = ImGui::GetStyle();

    // One step is the picture's shape in lowest terms: 256x192 -> 4x3, and
    // native size is `steps` (64) of them.
    int steps = fit->w, rem = fit->h;
    while (rem != 0) {
        const int t = steps % rem;
        steps = rem;
        rem = t;
    }
    const float uw = (float)(fit->w / steps);
    const float uh = (float)(fit->h / steps);

    const float edge_w = 2.0f * (style.WindowPadding.x + style.ImageBorderSize);
    const float edge_h = ImGui::GetFrameHeight() +
                         2.0f * (style.WindowPadding.y + style.ImageBorderSize);

    const ImVec2 want = data->DesiredSize;
    const ImVec2 have = data->CurrentSize;
    const float kx = (want.x - edge_w) / uw;   // the desired size, in steps
    const float ky = (want.y - edge_h) / uh;
    const bool moved_x = std::fabs(want.x - have.x) >= 0.5f;
    const bool moved_y = std::fabs(want.y - have.y) >= 0.5f;

    float k;
    if (!moved_x && !moved_y) {
        // Fit inside, rounding down. A size that is already whole steps
        // divides exactly; the epsilon is belt and braces for the / 3.
        k = std::floor(std::min(kx, ky) + 0.001f);
    } else {
        const float corner =
            (kx * uw * uw + ky * uh * uh) / (uw * uw + uh * uh);
        const ImGuiMouseCursor cursor = ImGui::GetMouseCursor();
        if (cursor == ImGuiMouseCursor_ResizeEW)
            k = kx;                     // left or right border
        else if (cursor == ImGuiMouseCursor_ResizeNS)
            k = ky;                     // top or bottom border
        else if (cursor == ImGuiMouseCursor_ResizeNWSE ||
                 cursor == ImGuiMouseCursor_ResizeNESW)
            k = corner;                 // lower-right or lower-left grip
        else
            // Not a mouse drag -- imgui's keyboard window resize, or its
            // per-Begin auto-fit estimate -- so follow whichever component
            // actually changed.
            k = !moved_y ? kx : !moved_x ? ky : corner;
        k = std::floor(k + 0.5f);
    }

    // The cap, skipped while the work area is degenerate: the SDL2 backend
    // reports a minimised window as 0x0 (imgui_impl_sdl2.cpp, NewFrame), and a
    // cap computed from that would shrink the panel to its floor on minimise.
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float lim_w = vp->WorkSize.x - 8.0f;
    const float lim_h = vp->WorkSize.y - 8.0f;
    if (lim_w > 0.0f && lim_h > 0.0f) {
        const float kmax = std::floor(std::min((lim_w - edge_w) / uw,
                                               (lim_h - edge_h) / uh));
        if (k > kmax) k = kmax;
    }
    float kmin = std::ceil((float)steps * 0.25f);
    kmin = std::max(kmin, std::ceil((style.WindowMinSize.x - edge_w) / uw));
    kmin = std::max(kmin, std::ceil((style.WindowMinSize.y - edge_h) / uh));
    if (k < kmin) k = kmin;

    data->DesiredSize = ImVec2(k * uw + edge_w, k * uh + edge_h);
}

// SG-0027: the TAS pause. The frontend asks lb_tas_hold_frame once per frame;
// a frame advance lets exactly one frame through. Online it never holds.
bool g_tas_paused = false;
bool g_tas_step = false;

void draw_tas_label() {
    if (!g_tas_paused) return;
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.5f,
                                   vp->WorkPos.y + vp->WorkSize.y - 8.0f),
                            ImGuiCond_Always, ImVec2(0.5f, 1.0f));
    ImGui::SetNextWindowBgAlpha(0.8f);
    const ImGuiWindowFlags f = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                               ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
                               ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoInputs;
    if (ImGui::Begin("##taspause", nullptr, f))
        ImGui::TextUnformatted("PAUSED  (F5 resume, F6 one frame)");
    ImGui::End();
}

// SG-0029: which master server a lobby is on, as the game's own lobby screen
// cannot say: the owner's two known servers by the names the owner chose, the
// other player's by its name, and any other by its host name; top right, while
// this machine is in a lobby (hosting: state 2, joined: 5). The game's "Game
// Lobby" is ten characters with no room to add the name.
const char* const kMainServerName = "Vio";                // lb-public-ok (the owner's choice)
const char* const kFallbackServerName = "Vio fallback";   // lb-public-ok
std::string server_label(const std::string& h) {
    if (h.find("lbfallback.viosarcade.xyz") != std::string::npos) return kFallbackServerName;
    if (h.find("lbserver.viosarcade.xyz") != std::string::npos) return kMainServerName;
    if (h.find("king.legobattles.win") != std::string::npos) return "King";
    return h;   // "" when not known
}

void draw_lobby_server_label() {
    if (!g_set.lobby_server_label) return;
    const int st = lb_net_guest_state();
    if (st != 2 && st != 5) return;
    std::string text;
    if (st == 2) {   // hosting: listed on this machine's server, and the other with Both
        const std::string a = lb_net_fallback_on() ? std::string(kFallbackServerName)
                                                   : server_label(g_set.master_host);
        char xh[128] = "";
        int xp = 0;
        const std::string b = lb_net_extra_server(xh, sizeof xh, &xp) ? server_label(xh) : "";
        if (a.empty()) return;
        text = "Game Lobby (" + a + (!b.empty() && a != b ? " + " + b : "") + ")";
    } else {          // joined: the server its Join screen found it on
        char ph[128] = "";
        lb_net_peer_server(ph, sizeof ph);
        std::string a = server_label(ph);
        if (a.empty()) return;
        if (lb_net_fallback_on() && a == kMainServerName) a = kFallbackServerName;
        text = "Game Lobby (" + a + ")";
    }
    // Top right, opaque: the game's own title sits top centre in a single-screen
    // layout and mid-window when the screens are stacked, and a label laid
    // half over it read as a smudge (sg29a).
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x - 8.0f, vp->WorkPos.y + 8.0f),
                            ImGuiCond_Always, ImVec2(1.0f, 0.0f));
    ImGui::SetNextWindowBgAlpha(0.9f);
    const ImGuiWindowFlags f = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                               ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
                               ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoInputs;
    if (ImGui::Begin("##lobbyserver", nullptr, f)) ImGui::TextUnformatted(text.c_str());
    ImGui::End();
}

// SG-0036: in a LEGO Gold Rush match, each army's bricks against the target,
// top centre, while "Show every army's bricks in Gold Rush" is on.
void draw_gold_panel() {
    if (!g_set.gold_rush_view) return;
    int goal = 10000;
    unsigned bricks[4] = {};
    int owner[4] = {}, defeated[4] = {};
    const int n = lb_gold_rush_view(&goal, bricks, owner, defeated);
    if (n <= 0) return;
    if (goal <= 0) goal = 10000;
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.5f, vp->WorkPos.y + 6.0f),
                            ImGuiCond_Always, ImVec2(0.5f, 0.0f));
    ImGui::SetNextWindowBgAlpha(0.6f);
    const ImGuiWindowFlags f = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                               ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
                               ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoInputs;
    if (ImGui::Begin("##goldrush", nullptr, f)) {
        ImGui::Text("Gold Rush: first to %d bricks", goal);
        for (int i = 0; i < n; ++i) {
            char label[64];
            std::snprintf(label, sizeof label, "%u%s", bricks[i], defeated[i] ? " (out)" : "");
            ImGui::Text("Army %d", owner[i] + 1);
            ImGui::SameLine(70.0f * g_ui_scale);
            ImGui::ProgressBar(std::min(1.0f, (float)bricks[i] / (float)goal),
                               ImVec2(160.0f * g_ui_scale, 0.0f), label);
        }
    }
    ImGui::End();
}

// ---- SG-0072: THE TOP SCREEN IN ITS OWN OS WINDOW --------------------------
//
// The vendored ImGui has the multi-viewport machinery, but its SDL_Renderer
// backend (imgui_impl_sdlrenderer2) has no viewport support, so a panel cannot
// be dragged out of the game window that way. Instead this is a second
// SDL_Window with a renderer of its own that shows the same top-screen pixels
// the panel would (the scrubbed copy included) and takes the same clicks:
// the selection panel's buttons and the minimap are requested through
// lb_quick_request exactly as the panel's InvisibleButtons do.
//
// The picture is drawn through SDL_RenderSetLogicalSize(top w, top h): the
// window may be any shape, the picture letterboxes and keeps its aspect, and
// SDL hands this window's mouse events over in picture pixels, which is what
// lb_top_buttons describes. Closing the window turns the setting off, so the
// panel comes back in the game window. Created without taking focus.
static SDL_Window* g_main_window = nullptr;
static SDL_Window* g_top_win = nullptr;
static SDL_Renderer* g_top_wren = nullptr;
static SDL_Texture* g_top_wtex = nullptr;
static int g_top_wtex_w = 0, g_top_wtex_h = 0;
static Uint32 g_top_win_id = 0;
static bool g_top_win_drag = false;
static int g_top_win_last = -1;
// Set when the window is closed, so an LB_TOP_OWN=1 start does not reopen it.
static bool g_top_env_off = false;

// LB_TOP_OWN=0|1 overrides the setting (a test aid).
static bool top_own_wanted() {
    static const int env = [] {
        const char* v = std::getenv("LB_TOP_OWN");
        return v ? (v[0] != '0' ? 1 : 0) : -1;
    }();
    if (env >= 0 && !g_top_env_off) return env == 1;
    return g_set.top_own_window;
}
extern "C" int lb_setting_top_own_window(void) { return top_own_wanted() ? 1 : 0; }

static void top_own_destroy() {
    if (g_top_wtex) { SDL_DestroyTexture(g_top_wtex); g_top_wtex = nullptr; }
    g_top_wtex_w = g_top_wtex_h = 0;
    if (g_top_wren) { SDL_DestroyRenderer(g_top_wren); g_top_wren = nullptr; }
    if (g_top_win) { SDL_DestroyWindow(g_top_win); g_top_win = nullptr; }
    g_top_win_id = 0;
    g_top_win_drag = false;
}

static bool top_own_create(SDL_Renderer* main_ren) {
    int disp = g_main_window ? SDL_GetWindowDisplayIndex(g_main_window) : 0;
    if (disp < 0) disp = 0;
    int w = g_top_w * 2, h = g_top_h * 2;
    int x = SDL_WINDOWPOS_UNDEFINED, y = SDL_WINDOWPOS_UNDEFINED;
    SDL_Rect b{};
    if (SDL_GetDisplayUsableBounds(disp, &b) == 0 && b.w > 0 && b.h > 0) {
        if (w > b.w / 2 || h > b.h / 2) { w = g_top_w; h = g_top_h; }
        x = b.x + b.w - w - 40;   // the display's top-right, clear of the game
        y = b.y + 40;
    }
    // SG-0147: a fixed size opens at that size, not resizable.
    if (g_set.top_win_fixed) {
        w = std::clamp(g_set.top_win_w, 128, 7680);
        h = std::clamp(g_set.top_win_h, 96, 4320);
        if (b.w > 0) x = b.x + std::max(0, b.w - w - 40);
    }
    SDL_SetHint(SDL_HINT_WINDOW_NO_ACTIVATION_WHEN_SHOWN, "1");
    g_top_win = SDL_CreateWindow("LEGO Battles - Top Screen", x, y, w, h,
                                 g_set.top_win_fixed ? 0 : SDL_WINDOW_RESIZABLE);
    SDL_SetHint(SDL_HINT_WINDOW_NO_ACTIVATION_WHEN_SHOWN, "0");
    if (!g_top_win) {
        std::fprintf(stderr, "[lb_topwin] window failed: %s\n", SDL_GetError());
        return false;
    }
    // Not the GL driver: a second GL renderer would take the current context
    // from the frontend's own GL window.
    SDL_RendererInfo ri{};
    const bool gl = SDL_GetRendererInfo(main_ren, &ri) == 0 && ri.name &&
                    std::strstr(ri.name, "opengl") != nullptr;
    g_top_wren = gl ? nullptr : SDL_CreateRenderer(g_top_win, -1, SDL_RENDERER_ACCELERATED);
    if (!g_top_wren) g_top_wren = SDL_CreateRenderer(g_top_win, -1, SDL_RENDERER_SOFTWARE);
    if (!g_top_wren) {
        std::fprintf(stderr, "[lb_topwin] renderer failed: %s\n", SDL_GetError());
        SDL_DestroyWindow(g_top_win);
        g_top_win = nullptr;
        return false;
    }
    g_top_win_id = SDL_GetWindowID(g_top_win);
    std::fprintf(stderr, "[lb_topwin] opened %dx%d at %d,%d\n", w, h, x, y);
    return true;
}

// The corrected camera box, in minimap pixels, or false when none applies.
// The same rectangle the panel computes below (see the long note there).
static bool top_camera_box(float* ax, float* ay, float* bx, float* by) {
    float vx0 = g_view_x0, vy0 = g_view_y0, vx1 = g_view_x1, vy1 = g_view_y1;
    bool have = g_wide_field && g_view_valid;
    if (!have) {
        const int ow = (int)nds_gpu3d_output_width();
        const int oh = (int)nds_gpu3d_output_height();
        int cx = 0, cy = 0;
        if (ow > 256 && lb_widemap_cam_px(&cx, &cy)) {
            vx0 = (float)(cx - lb_band_left(ow));
            vy0 = (float)(cy - lb_band_top(oh));
            vx1 = vx0 + (float)ow;
            vy1 = vy0 + (float)oh;
            have = true;
        }
    }
    if (!have || !g_top_box_found) return false;
    lb_field_map_to_minimap((int)vx0, (int)vy0, ax, ay);
    lb_field_map_to_minimap((int)vx1, (int)vy1, bx, by);
    return true;
}

// Visuals 2.0: the minimap as last drawn by the game, its camera box taken out.
uint32_t g_v2_clean[96 * 96];
bool g_v2_have_clean = false;
// Is the top screen's right pane (136..231 x 40..135) the minimap right now?
// Seen in play: clicking off a factory, the game drew its minimap there
// a frame before its pane mode said so, and the card kept that frame as its
// unit icons -- the minimap tiled over the prices. Most pixels equal to the
// last clean minimap means it is the minimap.
//
// Only the minimap's own marks count: its empty ground (the most common colour,
// unexplored dark) is the same colour as the builds pane's background, which
// alone made every builds pane look like the minimap.
static bool v2_pane_is_minimap(const uint32_t* top) {
    if (!g_v2_have_clean || !top) return false;
    const uint32_t bg = g_v2_clean[95 * 96 + 95];   // a corner: outside the map's disc
    int marks = 0, same = 0;
    for (int yy = 0; yy < 96; yy += 2)
        for (int xx = 0; xx < 96; xx += 2) {
            const uint32_t c = g_v2_clean[yy * 96 + xx];
            if (c == bg) continue;
            ++marks;
            if (top[(40 + yy) * 256 + 136 + xx] == c) ++same;
        }
    return marks >= 40 && same * 10 > marks * 7;
}

// docs/506: the box Visuals 2.0's minimap draws, from the live camera every
// frame (top_camera_box also needs the game's small box found this frame).
static bool v2_live_box(float* ax, float* ay, float* bx, float* by) {
    float vx0 = g_view_x0, vy0 = g_view_y0, vx1 = g_view_x1, vy1 = g_view_y1;
    bool have = g_wide_field && g_view_valid;
    if (!have) {
        const int ow = (int)nds_gpu3d_output_width();
        const int oh = (int)nds_gpu3d_output_height();
        int cx = 0, cy = 0;
        if (lb_widemap_cam_px(&cx, &cy)) {
            const int w = ow > 256 ? ow : 256, h = oh > 192 ? oh : 192;
            vx0 = (float)(cx - (ow > 256 ? lb_band_left(ow) : 0));
            vy0 = (float)(cy - (oh > 192 ? lb_band_top(oh) : 0));
            vx1 = vx0 + (float)w;
            vy1 = vy0 + (float)h;
            have = true;
        }
    }
    if (!have) return false;
    // docs/508: the cartridge's own mapping for this map's size, and the box
    // kept on the map: a wide view at a map's corner reaches past its edge,
    // and on a custom map of another size the fit drew it off the minimap.
    float ex = 0.0f, ey = 0.0f;
    if (lb_field_map_to_minimap_exact(vx0, vy0, ax, ay, &ex, &ey) &&
        lb_field_map_to_minimap_exact(vx1, vy1, bx, by, nullptr, nullptr)) {
        *ax = std::clamp(*ax, 136.0f, ex);
        *bx = std::clamp(*bx, 136.0f, ex);
        *ay = std::clamp(*ay, 40.0f, ey);
        *by = std::clamp(*by, 40.0f, ey);
        return *bx > *ax && *by > *ay;
    }
    lb_field_map_to_minimap((int)vx0, (int)vy0, ax, ay);
    lb_field_map_to_minimap((int)vx1, (int)vy1, bx, by);
    return true;
}

static void top_own_draw(SDL_Renderer* main_ren, const void* src) {
    if (!g_top_win && !top_own_create(main_ren)) {
        g_set.top_own_window = false;   // could not open: back to the panel
        g_top_env_off = true;
        return;
    }
    {   // SG-0147: the fixed size, applied as it is changed (and released when off).
        static int applied_w = -1, applied_h = -1;
        static bool applied_fixed = false;
        if (g_set.top_win_fixed) {
            const int fw = std::clamp(g_set.top_win_w, 128, 7680);
            const int fh = std::clamp(g_set.top_win_h, 96, 4320);
            if (!applied_fixed || fw != applied_w || fh != applied_h) {
                SDL_SetWindowResizable(g_top_win, SDL_FALSE);
                SDL_SetWindowSize(g_top_win, fw, fh);
                applied_w = fw;
                applied_h = fh;
                applied_fixed = true;
            }
        } else if (applied_fixed) {
            SDL_SetWindowResizable(g_top_win, SDL_TRUE);
            applied_fixed = false;
        }
    }
    SDL_Renderer* r = g_top_wren;
    if (!g_top_wtex || g_top_wtex_w != g_top_w || g_top_wtex_h != g_top_h) {
        if (g_top_wtex) SDL_DestroyTexture(g_top_wtex);
        g_top_wtex = SDL_CreateTexture(r, SDL_PIXELFORMAT_ARGB8888,
                                       SDL_TEXTUREACCESS_STREAMING,
                                       g_top_w, g_top_h);
        g_top_wtex_w = g_top_w;
        g_top_wtex_h = g_top_h;
        if (!g_top_wtex) return;
        SDL_SetTextureBlendMode(g_top_wtex, SDL_BLENDMODE_NONE);
        SDL_RenderSetLogicalSize(r, g_top_w, g_top_h);
    }
    if (SDL_GetWindowFlags(g_top_win) & SDL_WINDOW_HIDDEN) {
        SDL_SetHint(SDL_HINT_WINDOW_NO_ACTIVATION_WHEN_SHOWN, "1");
        SDL_ShowWindow(g_top_win);
        SDL_SetHint(SDL_HINT_WINDOW_NO_ACTIVATION_WHEN_SHOWN, "0");
    }
    SDL_UpdateTexture(g_top_wtex, nullptr, src, g_top_w * (int)sizeof(uint32_t));
    SDL_SetRenderDrawColor(r, 0, 0, 0, 255);
    SDL_RenderClear(r);
    SDL_RenderCopy(r, g_top_wtex, nullptr, nullptr);
    float ax = 0, ay = 0, bx = 0, by = 0;
    if (top_camera_box(&ax, &ay, &bx, &by)) {
        SDL_SetRenderDrawColor(r, 255, 255, 255, 255);
        SDL_Rect rc{(int)ax, (int)ay, (int)(bx - ax), (int)(by - ay)};
        SDL_RenderDrawRect(r, &rc);
        if (rc.w > 2 && rc.h > 2) {   // two pixels thick, like the panel's
            SDL_Rect in{rc.x + 1, rc.y + 1, rc.w - 2, rc.h - 2};
            SDL_RenderDrawRect(r, &in);
        }
    }
    SDL_RenderPresent(r);
}

// A minimap press or drag at picture pixel (lx, ly): the same request the
// panel sends, once per changed cell.
static void top_own_minimap(int lx, int ly) {
    lx -= 136;
    ly -= 40;
    lx = lx < 0 ? 0 : (lx > 95 ? 95 : lx);
    ly = ly < 0 ? 0 : (ly > 95 ? 95 : ly);
    const int cell = ly * 96 + lx;
    if (cell == g_top_win_last) return;
    g_top_win_last = cell;
    lb_quick_request(1000 + cell);
}

// Events for the second window. True when consumed. Keys are not: they fall
// through, so the game keeps working while this window has the focus.
static bool top_own_event(const SDL_Event* e) {
    if (!g_top_win) return false;
    switch (e->type) {
    case SDL_WINDOWEVENT:
        if (e->window.windowID != g_top_win_id) return false;
        if (e->window.event == SDL_WINDOWEVENT_CLOSE) {
            g_set.top_own_window = false;   // the panel returns to the game window
            g_top_env_off = true;
            top_own_destroy();
        } else if (e->window.event == SDL_WINDOWEVENT_LEAVE) {
            g_top_win_drag = false;
        }
        return true;
    case SDL_MOUSEMOTION:
        if (e->motion.windowID != g_top_win_id) return false;
        if (g_top_win_drag && lb_top_minimap())
            top_own_minimap(e->motion.x, e->motion.y);
        return true;
    case SDL_MOUSEBUTTONUP:
        if (e->button.windowID != g_top_win_id) return false;
        if (e->button.button == SDL_BUTTON_LEFT) g_top_win_drag = false;
        return true;
    case SDL_MOUSEBUTTONDOWN: {
        if (e->button.windowID != g_top_win_id) return false;
        const bool L = e->button.button == SDL_BUTTON_LEFT;
        const bool R = e->button.button == SDL_BUTTON_RIGHT;
        if ((!L && !R) || !g_set.cancel_queue_click) return true;
        const int lx = e->button.x, ly = e->button.y;
        int btn[24 * 5];
        const int nb = lb_top_buttons(btn, 24);
        for (int k = 0; k < nb; ++k) {
            const int id = btn[k * 5];
            const int x0 = btn[k * 5 + 1], y0 = btn[k * 5 + 2];
            const int x1 = btn[k * 5 + 3], y1 = btn[k * 5 + 4];
            if (x1 <= x0 || y1 <= y0) continue;
            if (lx >= x0 && lx < x1 && ly >= y0 && ly < y1) {
                lb_quick_request(id >= 730 && id <= 732 ? 40 + (id - 730)
                                                        : 50 + (id - 713));
                return true;
            }
        }
        if (L && lb_top_minimap() && lx >= 136 && lx < 232 && ly >= 40 &&
            ly < 136) {
            g_top_win_drag = true;
            g_top_win_last = -1;
            top_own_minimap(lx, ly);
        }
        return true;
    }
    default:
        return false;
    }
}

extern "C" int lb_visuals_theatre_active(void);   // lb_visuals.cpp, docs/506
extern "C" void lb_visuals_overlay(void);
// The ImGui mouse index of the button bound to "Send the selection", or -1.
static int v2_send_button() {
    switch (g_set.v2_mouse[kV2Send]) {
        case SDL_BUTTON_RIGHT: return ImGuiMouseButton_Right;
        case SDL_BUTTON_MIDDLE: return ImGuiMouseButton_Middle;
        case SDL_BUTTON_X1: return 3;
        case SDL_BUTTON_X2: return 4;
        default: return -1;
    }
}
// docs/506, Jaime's right-click on the minimap: the camera to that point of the
// cartridge's minimap square (its own tap), then, once it has moved, a plain
// left click in the middle of the game's view (v2_send_tick) -- the tap a
// player would make to send the selection there.
static int g_v2_send_frames = 0;
static uint32_t g_v2_win_id = 0;   // the main window, for the click
static void v2_send_to(int lx, int ly) {
    if (!lb_top_minimap()) return;
    lb_quick_request(1000 + ly * 96 + lx);
    g_v2_send_frames = 14;
}
static void v2_send_tick() {
    // The pointer moves to the spot eight frames before the end, so that the
    // panel it was over (ImGui) has let it go before the press (a press while
    // ImGui holds the mouse is not a touch). Down four frames before the end,
    // up at the end: a press shorter than one of the game's 30 Hz updates may
    // never be seen (measured: a one-frame click sent nobody anywhere).
    if (g_v2_send_frames <= 0) return;
    --g_v2_send_frames;
    if (g_v2_send_frames != 8 && g_v2_send_frames != 4 && g_v2_send_frames != 0) return;
    int fx = 0, fy = 0, fw = 0, fh = 0, gw = 0, gh = 0;
    if (!g_v2_win_id || !lb_overlay_field_rect(&fx, &fy, &fw, &fh, &gw, &gh) || gw <= 0 || gh <= 0) return;
    // The middle of the game's own 256x192 view, inside the widened surface.
    const float s = (float)fw / (float)gw;
    const int bl = gw > 256 ? lb_band_left(gw) : 0, bt = gh > 192 ? lb_band_top(gh) : 0;
    const int x = fx + (int)((float)(bl + 128) * s), y = fy + (int)((float)(bt + 96) * s);
    SDL_Event e{};
    e.type = g_v2_send_frames == 4 ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP;
    e.button.windowID = g_v2_win_id;
    e.button.button = SDL_BUTTON_LEFT;
    e.button.state = e.type == SDL_MOUSEBUTTONDOWN ? SDL_PRESSED : SDL_RELEASED;
    e.button.clicks = 1;
    e.button.x = x;
    e.button.y = y;
    SDL_Event m{};
    m.type = SDL_MOUSEMOTION;
    m.motion.windowID = g_v2_win_id;
    m.motion.x = x;
    m.motion.y = y;
    if (g_v2_send_frames == 8) {   // only the move, this time
        SDL_PushEvent(&m);
        return;
    }
    if (e.type == SDL_MOUSEBUTTONDOWN) SDL_PushEvent(&m);
    SDL_PushEvent(&e);
}

// THE TOP SCREEN'S CLICKABLE SPOTS (SG-0006), over a picture of the top
// screen whose guest (0,0) is at `img0`, `sx` x `sy` window pixels per guest
// pixel. Only spots inside the guest rect (cx0,cy0)..(cx1,cy1) are made: the
// Visuals 2.0 PC HUD (docs/506) shows the top screen in pieces.
//
// The DS has no touch on its top screen, so the cartridge's own buttons there
// -- the selected units' portraits, the production queue, and the minimap --
// never get a pen event. A click here asks the game to run the handler it
// already has for that spot (lb_patches.cpp: kQuickInfo for the buttons,
// kQuickMinimap for the minimap); the game declines unless it would take the
// click itself. lb_top_buttons lists only the buttons it would take NOW.
//
// Each spot is an InvisibleButton, so a press on one is a click on an item and
// does not start dragging the panel by its picture, which a press on the bare
// Image does.
static void top_click_spots(ImVec2 img0, float sx, float sy, float cx0, float cy0, float cx1,
                            float cy1) {
    if (!g_set.cancel_queue_click || sx <= 0.0f || sy <= 0.0f) return;
    int btn[24 * 5];
    const int nb = lb_top_buttons(btn, 24);
    for (int k = 0; k < nb; ++k) {
        const int id = btn[k * 5];
        const float x0 = (float)btn[k * 5 + 1], y0 = (float)btn[k * 5 + 2];
        const float x1 = (float)btn[k * 5 + 3], y1 = (float)btn[k * 5 + 4];
        if (x1 <= x0 || y1 <= y0) continue;
        const float mx = (x0 + x1) * 0.5f, my = (y0 + y1) * 0.5f;
        if (mx < cx0 || mx >= cx1 || my < cy0 || my >= cy1) continue;   // not in this piece
        ImGui::SetCursorScreenPos(ImVec2(img0.x + x0 * sx, img0.y + y0 * sy));
        ImGui::PushID(id);
        ImGui::InvisibleButton("##topbtn", ImVec2((x1 - x0) * sx, (y1 - y0) * sy),
                               ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
        if (ImGui::IsItemHovered()) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            const bool occupant = id >= 730 && lb_top_occupants();
            ImGui::SetTooltip(id >= 730 && id <= 732 && !occupant
                                  ? "Click to cancel this unit\nand get its bricks back"
                              : id >= 730 ? "Click to unload this unit\nfrom the transport"
                              : id <= 721 ? "Click to take this unit\nout of the selection"
                                          : "Click to use this button");
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) ||
                ImGui::IsMouseClicked(ImGuiMouseButton_Right))
                lb_quick_request(id >= 730 && id <= 732 ? 40 + (id - 730) : 50 + (id - 713));
        }
        ImGui::PopID();
    }
    // The minimap: the 96x96 square at (136,40) the cartridge's own tap
    // handler takes. A click, or a drag across it, centres the camera.
    if (lb_top_minimap() && cx0 <= 136.0f && cy0 <= 40.0f && cx1 >= 232.0f && cy1 >= 136.0f) {
        ImGui::SetCursorScreenPos(ImVec2(img0.x + 136.0f * sx, img0.y + 40.0f * sy));
        ImGui::InvisibleButton("##topmap", ImVec2(96.0f * sx, 96.0f * sy),
                               ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
        if (ImGui::IsItemHovered() && v2_send_button() >= 0 && ImGui::IsMouseClicked(v2_send_button())) {
            const ImVec2 mp = ImGui::GetIO().MousePos;
            v2_send_to(std::clamp((int)std::floor((mp.x - img0.x) / sx) - 136, 0, 95),
                       std::clamp((int)std::floor((mp.y - img0.y) / sy) - 40, 0, 95));
        }
        if (ImGui::IsItemHovered() || ImGui::IsItemActive()) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            if (!ImGui::IsItemActive()) ImGui::SetTooltip("Click to move the camera here");
        }
        if (ImGui::IsItemActive() && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            const ImVec2 mp = ImGui::GetIO().MousePos;
            int lx = (int)std::floor((mp.x - img0.x) / sx) - 136;
            int ly = (int)std::floor((mp.y - img0.y) / sy) - 40;
            lx = lx < 0 ? 0 : (lx > 95 ? 95 : lx);
            ly = ly < 0 ? 0 : (ly > 95 ? 95 : ly);
            static int last_x = -1, last_y = -1;
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) || lx != last_x || ly != last_y) {
                last_x = lx;
                last_y = ly;
                lb_quick_request(1000 + ly * 96 + lx);
            }
        }
    }
}

// ── docs/506 phase 3: Visuals 2.0's HUD, Jaime A. Vives' layout ────────────
//
// His port's battle HUD, part by part, each its own setting:
//
//   the resource bar   a studded team-colour baseplate 48 px tall across the
//                      top, a 544 px tray centred on it (snapped to the 16 px
//                      stud grid) with four cells: bricks, minifigures, the
//                      third count, each behind its spinning icon, and the
//                      battle's time. (His BGM and FOG buttons are left out.)
//   the minimap panel  a 192x208 studded frame, bottom-left (64 px in, 8 up),
//                      holding a 146x146 slate panel with the minimap
//   the selection card top-right under the bar (16 px in, 64 down): a header
//                      slate with the name, a 146x146 slate with the portrait
//                      and health, and, when the game shows build costs or a
//                      queue, a 162x146 slate with them; 384x256, or 192x256
//                      without that third panel
//
// Sizes, positions and colours are his, in window pixels, as his renderer
// draws them. The art is his too, decoded from the ROM as he decodes it
// (lb_visuals.cpp: the stud tile, the DS HUD digits, the spinning icons). What
// fills it is the cartridge's own: the values are read off its top screen's
// resource bar (the same digit tiles), and the minimap, the name, the portrait
// and the costs or queue are its top screen's own pictures, so they are
// always exactly what the game says. A click on them goes where a click on
// the Top Screen panel goes (top_click_spots, the game's own handlers).
//
// The minimap panel and the card can be dragged by their frames, and remember
// where; "Reset HUD panel positions" puts them back. With both of them on, they
// replace the Top Screen panel in battle; otherwise the panel stays as well.
// The bar pushes the bottom screen's top-anchored HUD (the brick strips and
// lists) down by its own height (lb_v2_hud_top_inset, read by lb_hud.cpp), so
// it covers none of it.
//
// Battle or not is lb_top_battle_seq, the battle view's heartbeat. Outside a
// battle (menus, films, the pause screens) nothing here is drawn and the
// panel is as it always was.

// Anything selected? The name banner holds white text, or the left pane a
// portrait; both are dark with nothing selected.
static bool pc_hud_selected(const uint32_t* top) {
    int white = 0, bright = 0;
    for (int y = 6; y < 31; ++y)
        for (int x = 12; x < 212; ++x) {
            const uint32_t p = top[y * 256 + x];
            if (((p >> 16) & 0xFF) > 200 && ((p >> 8) & 0xFF) > 200 && (p & 0xFF) > 200) ++white;
        }
    for (int y = 44; y < 132; y += 2)
        for (int x = 26; x < 118; x += 2) {
            const uint32_t p = top[y * 256 + x];
            const int r = (int)((p >> 16) & 0xFF), g = (int)((p >> 8) & 0xFF), b = (int)(p & 0xFF);
            if (r + g + b > 330) ++bright;
        }
    return white >= 12 || bright >= 60;
}

namespace {

std::atomic<int> g_v2_inset{0};          // guest rows under the bar, for lb_hud
std::atomic<uint32_t> g_v2_inset_ms{0};  // when it was last set

struct V2Tex {
    SDL_Texture* t = nullptr;
    int w = 0, h = 0;
};
V2Tex g_v2_img[4];                 // lb_v2_hud_image 0..3
SDL_Renderer* g_v2_ren = nullptr;
SDL_Texture* g_v2_map = nullptr;   // the minimap as last drawn by the game, 96x96
SDL_Texture* g_v2_title = nullptr; // the name banner's text, keyed, 208x26
bool g_v2_map_ok = false;
int g_v2_drag = 0;                 // 1 the minimap panel, 2 the card

void v2_textures(SDL_Renderer* ren) {
    if (g_v2_ren == ren) return;
    g_v2_ren = ren;   // a new renderer: the old textures went with the old one
    for (V2Tex& t : g_v2_img) t = V2Tex{};
    g_v2_map = g_v2_title = nullptr;
    g_v2_map_ok = false;
    for (int k = 0; k < 4; ++k) {
        const uint32_t* px = nullptr;
        int w = 0, h = 0;
        if (!lb_v2_hud_image(k, &px, &w, &h)) continue;
        SDL_Texture* t = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, w, h);
        if (!t) continue;
        SDL_UpdateTexture(t, nullptr, px, w * 4);
        SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(t, SDL_ScaleModeNearest);
        g_v2_img[k] = V2Tex{t, w, h};
    }
    g_v2_map = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, 96, 96);
    g_v2_title = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, 208, 26);
    if (g_v2_title) SDL_SetTextureBlendMode(g_v2_title, SDL_BLENDMODE_BLEND);
}

inline ImTextureID v2_id(SDL_Texture* t) { return (ImTextureID)(intptr_t)t; }

// THE TEAM'S COLOUR. Jaime's port has two
// schemes, red and blue; this one draws in the local player's own team colour.
// A stock red or blue team keeps his exact colours; any other (purple, orange,
// a custom colour) takes his red scheme recoloured: each colour's lightness
// against his red brick's body scales the team's middle shade, darker toward
// black and lighter toward white.
extern "C" int lb_local_team_shades(unsigned short out[3]);   /* lb_patches.cpp */
bool g_v2_tint = false;              // this frame: a team colour that is neither stock red nor blue
int g_v2_tr = 198, g_v2_tg = 34, g_v2_tb = 28;   // its middle shade
ImU32 v2_team_map(ImU32 c) {
    const int r = (int)(c & 255u), g = (int)((c >> 8) & 255u), b = (int)((c >> 16) & 255u);
    const unsigned a = c >> 24;
    const float lm = (198.0f + 34.0f + 28.0f) / 3.0f;   // his red body's lightness
    const float t = ((float)(r + g + b) / 3.0f) / lm;
    float R, G, B;
    if (t <= 1.0f) {
        R = g_v2_tr * t; G = g_v2_tg * t; B = g_v2_tb * t;
    } else {
        const float f = std::min(1.0f, (t - 1.0f) / (255.0f / lm - 1.0f));
        R = g_v2_tr + (255.0f - g_v2_tr) * f;
        G = g_v2_tg + (255.0f - g_v2_tg) * f;
        B = g_v2_tb + (255.0f - g_v2_tb) * f;
    }
    auto cl = [](float v) { return (unsigned)std::clamp((int)std::lround(v), 0, 255); };
    return IM_COL32(cl(R), cl(G), cl(B), a);
}
// His red colour, his blue one, or the team's.
inline ImU32 v2_col(ImU32 red_c, ImU32 blue_c, bool red) {
    return g_v2_tint ? v2_team_map(red_c) : (red ? red_c : blue_c);
}
// Reads the team this frame; returns red-or-not for his two schemes.
bool v2_team_scheme(bool guess_red) {
    unsigned short sh[3] = {0, 0, 0};
    g_v2_tint = false;
    if (!lb_local_team_shades(sh)) return guess_red;
    if (sh[1] == 0x005Cu) return true;    // stock red
    if (sh[1] == 0x6920u) return false;   // stock blue
    auto ch = [](unsigned v5) { const unsigned v6 = v5 << 1; return (int)((v6 << 2) | (v6 >> 4)); };
    g_v2_tr = ch(sh[1] & 31u);
    g_v2_tg = ch((sh[1] >> 5) & 31u);
    g_v2_tb = ch((sh[1] >> 10) & 31u);
    g_v2_tint = true;
    return true;
}
// The studded plate in the team's colour: his red plate, recoloured, made again
// whenever the colour changes.
SDL_Texture* v2_tinted_plate(SDL_Renderer* ren) {
    static SDL_Texture* tex = nullptr;
    static SDL_Renderer* tex_ren = nullptr;
    static int key = -1;
    const int k = (g_v2_tr << 16) | (g_v2_tg << 8) | g_v2_tb;
    if (tex && tex_ren == ren && key == k) return tex;
    const uint32_t* px = nullptr;
    int w = 0, h = 0;
    if (!lb_v2_hud_image(3, &px, &w, &h) || w <= 0 || h <= 0) return nullptr;
    if (tex && tex_ren == ren) SDL_DestroyTexture(tex);
    tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, w, h);
    tex_ren = ren;
    key = k;
    if (!tex) return nullptr;
    std::vector<uint32_t> out((size_t)w * (size_t)h);
    for (size_t i = 0; i < out.size(); ++i) {
        const uint32_t p = px[i];   // 0xAARRGGBB
        const ImU32 m = v2_team_map(IM_COL32((p >> 16) & 255u, (p >> 8) & 255u, p & 255u, p >> 24));
        out[i] = (m & 0xFF00FF00u) | ((m & 255u) << 16) | ((m >> 16) & 255u);
    }
    SDL_UpdateTexture(tex, nullptr, out.data(), w * 4);
    SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(tex, SDL_ScaleModeNearest);
    return tex;
}

void v2_fill(ImDrawList* dl, float x, float y, float w, float h, ImU32 c) {
    dl->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + h), c);
}
// SDL_RenderDrawRect's one-pixel outline, inside the rect.
void v2_outline(ImDrawList* dl, float x, float y, float w, float h, ImU32 c) {
    dl->AddRect(ImVec2(x + 0.5f, y + 0.5f), ImVec2(x + w - 0.5f, y + h - 0.5f), c, 0.0f, 0, 1.0f);
}

void v2_baseplate(ImDrawList* dl, float x, float y, float w, float h, bool red) {
    const V2Tex& t = red && g_v2_img[3].t ? g_v2_img[3] : g_v2_img[2];
    SDL_Texture* tt = g_v2_tint ? v2_tinted_plate(g_v2_ren) : t.t;
    if (!tt) {
        v2_fill(dl, x, y, w, h, v2_col(IM_COL32(178, 28, 24, 255), IM_COL32(32, 82, 168, 255), red));
        return;
    }
    dl->PushClipRect(ImVec2(x, y), ImVec2(x + w, y + h), true);
    for (float ty = y; ty < y + h; ty += 32.0f)
        for (float tx = x; tx < x + w; tx += 32.0f)
            dl->AddImage(v2_id(tt), ImVec2(tx, ty), ImVec2(tx + 32.0f, ty + 32.0f));
    dl->PopClipRect();
}

// His draw_slate_panel: the #24202C recessed panel, in a team-colour beveled
// brick frame when `bevel`.
void v2_slate(ImDrawList* dl, float x, float y, float w, float h, bool red, bool bevel) {
    if (bevel) {
        const float b = 6.0f;
        const ImU32 outer = v2_col(IM_COL32(56, 10, 12, 255), IM_COL32(12, 26, 56, 255), red);
        const ImU32 body = v2_col(IM_COL32(198, 34, 28, 255), IM_COL32(54, 134, 206, 255), red);
        const ImU32 hi_t = v2_col(IM_COL32(252, 126, 114, 255), IM_COL32(126, 200, 248, 255), red);
        const ImU32 hi_l = v2_col(IM_COL32(236, 92, 82, 255), IM_COL32(96, 174, 236, 255), red);
        const ImU32 lo = v2_col(IM_COL32(114, 12, 14, 255), IM_COL32(22, 62, 118, 255), red);
        const ImU32 inner = v2_col(IM_COL32(44, 12, 14, 255), IM_COL32(14, 22, 42, 255), red);
        v2_fill(dl, x - b - 1, y - b - 1, w + 2 * (b + 1), h + 2 * (b + 1), outer);
        v2_fill(dl, x - b, y - b, w + 2 * b, h + 2 * b, body);
        v2_fill(dl, x - b, y - b, w + 2 * b, 2, hi_t);
        v2_fill(dl, x - b, y - b, 2, h + 2 * b, hi_l);
        v2_fill(dl, x - b, y + h + b - 2, w + 2 * b, 2, lo);
        v2_fill(dl, x + w + b - 2, y - b, 2, h + 2 * b, lo);
        v2_outline(dl, x - 1, y - 1, w + 2, h + 2, inner);
    }
    v2_fill(dl, x, y, w, h, IM_COL32(36, 32, 44, 255));
    v2_fill(dl, x, y, w, 2, IM_COL32(20, 18, 28, 255));
    v2_fill(dl, x, y, 2, h, IM_COL32(24, 20, 32, 255));
    v2_fill(dl, x, y + h - 1, w, 1, IM_COL32(54, 48, 66, 255));
    v2_outline(dl, x, y, w, h, IM_COL32(14, 12, 20, 255));
}

// His HUD digits: the DS glyphs at `scale`, his advances, a one-step shadow.
bool v2_glyph(char ch, int* gx, int* gy, int* adv) {
    static const char kOrder[] = "12345" "67890" "/-+.:";
    static const int kAdv[15] = {5, 6, 6, 6, 6, 6, 6, 6, 6, 6, 8, 6, 6, 4, 4};
    for (int k = 0; k < 15; ++k)
        if (kOrder[k] == ch) {
            *gx = (k % 5) * 8;
            *gy = (k / 5) * 8;
            *adv = kAdv[k];
            return true;
        }
    return false;
}
int v2_digits_w(const char* s, int scale) {
    int w = 0;
    for (; *s; ++s) {
        const char ch = *s;
        w += (ch == ' ' || ch == ':' || ch == '.' ? 4 : ch == '/' ? 8 : ch == '1' ? 5 : 6) * scale;
    }
    return w;
}
void v2_digits(ImDrawList* dl, float x, float y, const char* s, ImU32 col, int scale) {
    const V2Tex& t = g_v2_img[0];
    if (!t.t) return;
    auto pass = [&](float ox, float oy, ImU32 c) {
        float cx = x + ox;
        for (const char* p = s; *p; ++p) {
            if (*p == ' ') {
                cx += 4.0f * (float)scale;
                continue;
            }
            int gx = 0, gy = 0, adv = 6;
            if (!v2_glyph(*p, &gx, &gy, &adv)) continue;
            // ON WHOLE PIXELS ("100" read "'00" otherwise). A cost
            // centred under its icon lands on a half pixel, and nearest
            // sampling then drops a one-pixel stroke -- the 1's stem.
            const float dx = std::floor(cx - (float)(((8 - adv) / 2) * scale));
            const float dy = std::floor(y + oy);
            dl->AddImage(v2_id(t.t), ImVec2(dx, dy), ImVec2(dx + 8.0f * scale, dy + 8.0f * scale),
                         ImVec2(gx / 40.0f, gy / 24.0f), ImVec2((gx + 8) / 40.0f, (gy + 8) / 24.0f), c);
            cx += (float)(adv * scale);
        }
    };
    pass((float)scale, (float)scale, IM_COL32(0, 0, 0, (col >> IM_COL32_A_SHIFT) & 0xFF));
    pass(0.0f, 0.0f, col);
}

// His spinning icons from GameAnims: 0 the brick (4 frames), 1 the star and
// 2 the minifig head (12 frames each).
void v2_icon(ImDrawList* dl, int which, float x, float y, float size, float t) {
    const V2Tex& a = g_v2_img[1];
    if (!a.t) return;
    const int frame = which == 0 ? int(t * 5.0f) % 4 : int(t * 8.0f) % 12;
    const float sy = which == 0 ? 3.0f : which == 1 ? 27.0f : 52.0f;
    const float sx = (float)(frame * 16);
    dl->AddImage(v2_id(a.t), ImVec2(x, y), ImVec2(x + size, y + size), ImVec2(sx / a.w, sy / a.h),
                 ImVec2((sx + 16.0f) / a.w, (sy + 16.0f) / a.h));
}

const ImGuiWindowFlags kV2Flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                  ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground |
                                  ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav |
                                  ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollbar;

// A press on a panel's frame (not on one of its buttons) starts a drag; the
// panel follows the mouse until the button is let go, then it is saved.
void v2_drag(int id, int* ox, int* oy, int sx, int sy) {
    if (ImGui::IsWindowHovered() && !ImGui::IsAnyItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
        g_v2_drag = id;
    if (g_v2_drag != id) return;
    if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        const ImVec2 d = ImGui::GetIO().MouseDelta;
        *ox += (int)std::lround(d.x) * sx;
        *oy += (int)std::lround(d.y) * sy;
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
    } else {
        g_v2_drag = 0;
        settings_save();
    }
}

}  // namespace

// Guest rows the bottom screen's top-anchored HUD moves down by, so the bar
// covers none of it (lb_hud.cpp). 0 unless the bar was drawn in the last fifth
// of a second.
extern "C" int lb_v2_hud_top_inset(void) {
    if (SDL_GetTicks() - g_v2_inset_ms.load() > 200u) return 0;
    return g_v2_inset.load();
}

// Returns true when it has drawn the minimap panel and the card in place of
// the Top Screen panel.
static bool pc_hud_draw(const uint32_t* top, SDL_Renderer* ren) {
    const bool want_bar = lb_setting_v2_hud_bar() != 0, want_mm = lb_setting_v2_hud_minimap() != 0,
               want_card = lb_setting_v2_hud_card() != 0;
    if (!(want_bar || want_mm || want_card) || !top || g_top_w != 256 || g_top_h != 192 || !g_top_tex || !ren)
        return false;
    static unsigned last_seq = 0;
    static int still = 1000;
    const unsigned seq = lb_top_battle_seq();
    if (seq != last_seq) {
        last_seq = seq;
        still = 0;
    } else if (still < 1000) {
        ++still;
    }
    if (still > 20 || lb_top_suspended()) return false;   // not in a live battle
    v2_textures(ren);

    // Blue for King, Pirates and Space; red for Wizards, Imperials and Aliens,
    // as his port. The game's own board says which: its studs at (0..15,
    // 144..159) are in the team's colour.
    int rs = 0, bs = 0;
    for (int y = 144; y < 160; ++y)
        for (int x = 0; x < 16; ++x) {
            rs += (int)((top[y * 256 + x] >> 16) & 255);
            bs += (int)(top[y * 256 + x] & 255);
        }
    // Then the local player's own team colour, when it can be read (a pause
    // dims the board, which flashed the guess blue).
    const bool red = v2_team_scheme(rs > bs);
    const float t = (float)(SDL_GetTicks() % 1000000u) / 1000.0f;

    // The battle's time: counted while the battle runs (its view updating),
    // from the level's start.
    static unsigned ordinal = ~0u;
    static double secs = 0.0;
    static uint32_t last_ms = 0;
    const uint32_t now = SDL_GetTicks();
    if (lb_level_ordinal() != ordinal) {
        ordinal = lb_level_ordinal();
        secs = 0.0;
    } else if (still <= 2) {
        secs += std::min(0.25, (double)(now - last_ms) / 1000.0);
    }
    last_ms = now;

    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float W = vp->WorkSize.x, H = vp->WorkSize.y, X0 = vp->WorkPos.x, Y0 = vp->WorkPos.y;
    const ImU32 edge = v2_col(IM_COL32(54, 10, 12, 255), IM_COL32(10, 22, 52, 255), red);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(1.0f, 1.0f));

    // ---- the resource bar -------------------------------------------------
    if (want_bar) {
        constexpr float kBarH = 48.0f;
        ImGui::SetNextWindowPos(ImVec2(X0, Y0), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(W, kBarH + 2.0f), ImGuiCond_Always);
        if (ImGui::Begin("##v2hud_bar", nullptr, kV2Flags)) {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            v2_baseplate(dl, X0, Y0, W, kBarH, red);
            v2_fill(dl, X0, Y0 + kBarH, W, 2, v2_col(IM_COL32(58, 10, 12, 255), IM_COL32(12, 26, 58, 255), red));
            const float tow = 544.0f, toh = kBarH;
            const float tox = X0 + (float)std::max(16, (((int)W - 544) / 2 / 16) * 16), toy = Y0;
            v2_fill(dl, tox, toy, tow, toh, v2_col(IM_COL32(56, 10, 12, 255), IM_COL32(12, 26, 58, 255), red));
            v2_fill(dl, tox + 1, toy + 1, tow - 2, toh - 2, v2_col(IM_COL32(198, 34, 28, 255), IM_COL32(54, 134, 206, 255), red));
            v2_fill(dl, tox + 1, toy + 1, tow - 2, 2, v2_col(IM_COL32(252, 126, 114, 255), IM_COL32(126, 200, 248, 255), red));
            v2_fill(dl, tox + 1, toy + toh - 3, tow - 2, 2, v2_col(IM_COL32(114, 12, 14, 255), IM_COL32(22, 62, 118, 255), red));
            const float tx = tox + 5, ty = toy + 5, tw = tow - 10, th = toh - 10;
            v2_fill(dl, tx, ty, tw, th, IM_COL32(36, 32, 44, 255));
            v2_outline(dl, tx, ty, tw, th, IM_COL32(14, 12, 20, 255));
            const float c[4] = {tx, tx + 148, tx + 292, tx + 424};
            for (int k = 1; k < 4; ++k) {
                v2_fill(dl, c[k], ty, 2, th, IM_COL32(18, 16, 26, 255));
                v2_fill(dl, c[k] + 2, ty + 1, 1, th - 2, IM_COL32(56, 50, 68, 255));
            }
            const float icon_y = ty + (th - 24.0f) / 2.0f, text_y = ty + (th - 16.0f) / 2.0f;
            char vals[3][16];
            lb_v2_hud_read_bar(top, vals);
            // A count at its cap, as he colours it.
            auto full = [](const char* v) {
                const char* sl = std::strchr(v, '/');
                return sl && sl != v && std::atoi(v) >= std::atoi(sl + 1) && std::atoi(sl + 1) > 0;
            };
            v2_icon(dl, 0, c[0] + 14, icon_y, 24, t);
            v2_digits(dl, c[0] + 46, text_y, vals[0], IM_COL32(255, 255, 255, 255), 2);
            v2_icon(dl, 2, c[1] + 14, icon_y, 24, t);
            v2_digits(dl, c[1] + 46, text_y, vals[1], full(vals[1]) ? IM_COL32(255, 110, 90, 255) : IM_COL32(255, 255, 255, 255), 2);
            v2_icon(dl, 1, c[2] + 14, icon_y, 24, t);
            v2_digits(dl, c[2] + 46, text_y, vals[2], full(vals[2]) ? IM_COL32(255, 185, 90, 255) : IM_COL32(255, 255, 255, 255), 2);
            char tbuf[16];
            const int sec = (int)secs;
            std::snprintf(tbuf, sizeof tbuf, "%02d:%02d", sec / 60, sec % 60);
            v2_digits(dl, c[3] + (tx + tw - c[3] - (float)v2_digits_w(tbuf, 2)) / 2.0f, text_y, tbuf,
                      IM_COL32(255, 255, 255, 255), 2);
        }
        ImGui::End();
        // The bottom screen's top-anchored HUD starts under the bar.
        int fx = 0, fy = 0, fw = 0, fh = 0, gw = 0, gh = 0;
        if (lb_overlay_field_rect(&fx, &fy, &fw, &fh, &gw, &gh) && fh > 0 && gh > 0) {
            const float rows = (kBarH + 2.0f - (float)fy) * (float)gh / (float)fh;
            g_v2_inset = rows > 0.0f ? (int)std::ceil(rows) : 0;
            g_v2_inset_ms = SDL_GetTicks();
        }
    }

    // ---- the minimap panel -----------------------------------------------
    if (want_mm) {
        const float s = 146.0f / 96.0f;
        if (g_v2_map && lb_top_minimap() && lb_top_pane() == 0) {   // the game is drawing it: keep a copy
            // WITHOUT THE GAME'S CAMERA BOX (in play it did not
            // move while the camera did). The cartridge plots its box into the
            // minimap, which it redraws a quarter of the rows per update, so
            // in motion the box is torn or gone (docs/370). Its white (the DS
            // 7FFF, drawn as 251,251,251) is taken out -- the last clean pixel
            // there, else the one to the left -- and the box is drawn below
            // from the live camera instead. A white the map itself has (snow)
            // stays white: its last clean pixel was white too.
            uint32_t* clean = g_v2_clean;
            bool& have_clean = g_v2_have_clean;
            static uint32_t buf[96 * 96];
            // docs/508: the history is the LAST battle's otherwise: a new round
            // then restored its marks (red lines in undiscovered ground) where
            // the new camera box first stood. Dropped when the game has not drawn
            // its minimap for 2 s (menus, loading, a pause): it is rebuilt.
            {
                static uint32_t last_ms = 0u;
                const uint32_t now_ms = SDL_GetTicks();
                if (last_ms == 0u || now_ms - last_ms > 2000u) {
                    std::memset(g_v2_clean, 0, sizeof g_v2_clean);
                    have_clean = false;
                }
                last_ms = now_ms;
            }
            // docs/508: a white pixel with no clean history (the start of a
            // round) takes the minimap's commonest colour, the undiscovered
            // dark. Copying its left neighbour smeared whatever stood there (a
            // red base) along the box's rows.
            uint32_t fill = 0u;
            {
                uint32_t cand[8] = {};
                int votes[8] = {};
                for (int yy = 0; yy < 96; yy += 3)
                    for (int xx = 0; xx < 96; xx += 3) {
                        const uint32_t c = top[(40 + yy) * 256 + 136 + xx];
                        if ((c & 0xFFFFFFu) == 0xFBFBFBu) continue;
                        int k = 0;
                        while (k < 8 && votes[k] && cand[k] != c) ++k;
                        if (k < 8) { cand[k] = c; ++votes[k]; }
                    }
                int best = 0;
                for (int k = 1; k < 8; ++k) if (votes[k] > votes[best]) best = k;
                fill = votes[best] ? cand[best] : 0xFF000000u;
            }
            for (int yy = 0; yy < 96; ++yy)
                for (int xx = 0; xx < 96; ++xx) {
                    uint32_t c = top[(40 + yy) * 256 + 136 + xx];
                    if ((c & 0xFFFFFFu) == 0xFBFBFBu) {
                        const uint32_t was = clean[yy * 96 + xx];
                        if (have_clean && was && (was & 0xFFFFFFu) != 0xFBFBFBu) c = was;
                        else c = fill;
                    } else {
                        clean[yy * 96 + xx] = c;
                    }
                    buf[yy * 96 + xx] = c;
                }
            have_clean = true;
            SDL_UpdateTexture(g_v2_map, nullptr, buf, 96 * 4);
            g_v2_map_ok = true;
        }
        int ox = g_set.v2_mm_x < 0 ? 64 : g_set.v2_mm_x, oy = g_set.v2_mm_y < 0 ? 8 : g_set.v2_mm_y;
        ox = std::clamp(ox, 0, std::max(0, (int)W - 192));
        oy = std::clamp(oy, 0, std::max(0, (int)H - 208));
        const float fx = X0 + (float)ox, fy = Y0 + H - 208.0f - (float)oy;
        ImGui::SetNextWindowPos(ImVec2(fx, fy), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(192.0f + 5.0f, 208.0f + 5.0f), ImGuiCond_Always);
        if (ImGui::Begin("##v2hud_map", nullptr, kV2Flags)) {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            v2_fill(dl, fx + 4, fy + 4, 192, 208, IM_COL32(0, 0, 0, 130));
            v2_baseplate(dl, fx, fy, 192, 208, red);
            v2_outline(dl, fx - 1, fy - 1, 194, 210, edge);
            const float mx = fx + 23, my = fy + 23;
            v2_slate(dl, mx, my, 146, 146, red, true);
            if (g_v2_map_ok) dl->AddImage(v2_id(g_v2_map), ImVec2(mx, my), ImVec2(mx + 146, my + 146));
            float ax = 0, ay = 0, bx = 0, by = 0;
            // The corrected box only when the Top Screen panel would draw it:
            // the game's own small box was found and erased this frame. When
            // the game draws the widened box itself (docs/370) it is already in
            // the picture, and a second box was drawn over it.
            if (g_v2_map_ok && v2_live_box(&ax, &ay, &bx, &by)) {
                dl->PushClipRect(ImVec2(mx, my), ImVec2(mx + 146, my + 146), true);
                const float x0 = std::round(mx + (ax - 136.0f) * s), y0 = std::round(my + (ay - 40.0f) * s);
                const float cw = std::max(10.0f, std::round((bx - ax) * s)), ch = std::max(10.0f, std::round((by - ay) * s));
                for (int b = 0; b < 3; ++b)
                    v2_outline(dl, x0 + b, y0 + b, cw - 2 * b, ch - 2 * b, IM_COL32(255, 255, 255, 255));
                dl->PopClipRect();
            }
            // A click (or a drag) on it moves the camera, through the game's
            // own minimap handler. In play it took clicks only
            // while the game's minimap was up, and a building's builds pane
            // covers that one while this panel stays; request 30000 + cell
            // is the same tap without that refusal (lb_patches.cpp).
            if (g_set.cancel_queue_click && g_v2_map_ok) {
                ImGui::SetCursorScreenPos(ImVec2(mx, my));
                ImGui::InvisibleButton("##v2map", ImVec2(146, 146),
                                       ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
                if (ImGui::IsItemHovered() && v2_send_button() >= 0 && ImGui::IsMouseClicked(v2_send_button())) {
                    const ImVec2 mp = ImGui::GetIO().MousePos;
                    v2_send_to(std::clamp((int)std::floor((mp.x - mx) / s), 0, 95),
                               std::clamp((int)std::floor((mp.y - my) / s), 0, 95));
                }
                if (ImGui::IsItemHovered() || ImGui::IsItemActive()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                if (ImGui::IsItemActive() && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                    const ImVec2 mp = ImGui::GetIO().MousePos;
                    const int lx = std::clamp((int)std::floor((mp.x - mx) / s), 0, 95);
                    const int ly = std::clamp((int)std::floor((mp.y - my) / s), 0, 95);
                    static int last_x = -1, last_y = -1;
                    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) || lx != last_x || ly != last_y) {
                        last_x = lx;
                        last_y = ly;
                        lb_quick_request(30000 + ly * 96 + lx);
                    }
                }
            }
            v2_drag(1, &ox, &oy, 1, -1);
            if (g_v2_drag == 1) {
                g_set.v2_mm_x = ox;
                g_set.v2_mm_y = oy;
            }
        }
        ImGui::End();
    }

    // ---- the selection card ----------------------------------------------
    const int pane = lb_top_pane();
    if (want_card && (pane != 0 || pc_hud_selected(top))) {
        const bool right_box = pane != 0;   // build costs, or a building's builds and queue
        // A building with something to train: his icon grid with the costs,
        // and his queue strip under the card (80 px more of it).
        uint32_t units[9];
        int unit_off[9] = {0};
        // Opening the red list (a number key, a click here) turns the game's
        // pane into its Build Costs (mode 1); for the building that was on
        // show, the panel stays, with the icons and the queue as last drawn.
        static uint32_t prod_ent = 0;
        const uint32_t sel_ent = lb_v2_selected_entity();
        const bool listing = pane == 1 && lb_v2_red_open() && sel_ent && sel_ent == prod_ent;
        const int nunits = (pane == 2 || listing) ? lb_v2_red_list(units, 9, unit_off) : 0;
        const bool prod = nunits > 0;
        if (pane == 2 && prod) prod_ent = sel_ent;
        // His multi-selection card: wide, "N Units
        // Selected" in the header and a grid of the group's portraits.
        // THE PANE IS TAKEN ONLY ONCE IT HAS SETTLED (otherwise
        // clicking off a factory left the minimap tiled over its prices). On
        // the frame the selection changes the game can already draw the next
        // pane while +0x394 still names the old one, and that frame was kept
        // as the icons. Three frames of the same pane and the same selected
        // unit first.
        static int settle = 0, settle_pane = -1;
        static uint32_t settle_sel = 0;
        if (pane == settle_pane && sel_ent == settle_sel) {
            if (settle < 1000) ++settle;
        } else {
            settle = 0;
            settle_pane = pane;
            settle_sel = sel_ent;
        }
        const bool pane_settled = settle >= 3 && (pane == 2 || pane == 1);
        const int ngroup = lb_v2_group_count();
        const bool multi = ngroup > 1 && !prod;
        const float cw = (right_box || multi) ? 384.0f : 192.0f, chh = 256.0f + (prod ? 80.0f : 0.0f);
        int ox = g_set.v2_card_x < 0 ? 16 : g_set.v2_card_x, oy = g_set.v2_card_y < 0 ? 64 : g_set.v2_card_y;
        ox = std::clamp(ox, 0, std::max(0, (int)W - (int)cw));
        oy = std::clamp(oy, 0, std::max(0, (int)H - (int)chh));
        const float x = X0 + W - cw - (float)ox, y = Y0 + (float)oy;
        ImGui::SetNextWindowPos(ImVec2(x - 1, y - 1), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(cw + 6, chh + 6), ImGuiCond_Always);
        if (ImGui::Begin("##v2hud_card", nullptr, kV2Flags)) {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            v2_fill(dl, x + 4, y + 4, cw, chh, IM_COL32(0, 0, 0, 120));
            v2_baseplate(dl, x, y, cw, chh, red);
            v2_outline(dl, x - 1, y - 1, cw + 2, chh + 2, edge);
            // The header: the game's own name text, keyed off its banner.
            const float hx = x + 23, hy = y + 23, hw = cw - 46, hh = 34;
            v2_slate(dl, hx, hy, hw, hh, red, true);
            if (multi) {
                char ht[32];
                std::snprintf(ht, sizeof ht, "%d Units Selected", ngroup);
                ImFont* f = ImGui::GetFont();
                // His header text is his font at 2x (16 px tall); ours is the
                // overlay's pixel font at twice its own size, smaller if long.
                float fs = ImGui::GetFontSize() * 2.0f;
                ImVec2 ts = f->CalcTextSizeA(fs, FLT_MAX, 0.0f, ht);
                if (ts.x > hw - 10.0f) {
                    fs = ImGui::GetFontSize();
                    ts = f->CalcTextSizeA(fs, FLT_MAX, 0.0f, ht);
                }
                const float tx = hx + std::max(4.0f, std::floor((hw - ts.x) / 2.0f)), ty = hy + std::floor((hh - ts.y) / 2.0f);
                dl->AddText(f, fs, ImVec2(tx + 2, ty + 2), IM_COL32(0, 0, 0, 255), ht);
                dl->AddText(f, fs, ImVec2(tx, ty), IM_COL32(255, 255, 255, 255), ht);
            } else if (g_v2_title) {
                static uint32_t buf[208 * 26];
                int x0 = 208, y0 = 26, x1 = -1, y1 = -1;
                for (int yy = 0; yy < 26; ++yy)
                    for (int xx = 0; xx < 208; ++xx) {
                        const uint32_t c = top[(6 + yy) * 256 + 8 + xx];
                        // The name is white; the banner's frame has bright red
                        // and pink, which are not text.
                        const int mn = std::min({(int)((c >> 16) & 255), (int)((c >> 8) & 255), (int)(c & 255)});
                        const bool ink = mn > 170;
                        buf[yy * 208 + xx] = ink ? (c | 0xFF000000u) : 0u;
                        if (ink) {
                            x0 = std::min(x0, xx);
                            x1 = std::max(x1, xx);
                            y0 = std::min(y0, yy);
                            y1 = std::max(y1, yy);
                        }
                    }
                SDL_UpdateTexture(g_v2_title, nullptr, buf, 208 * 4);
                if (x1 >= x0) {
                    const float bw = (float)(x1 - x0 + 1), bh = (float)(y1 - y0 + 1);
                    // His sizes: twice the font when it fits, else once; the
                    // game's font runs a little wider than his, so a long
                    // name in the narrow card is scaled down to fit.
                    float sc = bw * 2.0f <= hw - 10.0f ? 2.0f : 1.0f;
                    if (bw * sc > hw - 8.0f) sc = (hw - 8.0f) / bw;
                    SDL_SetTextureScaleMode(g_v2_title, sc == std::floor(sc) ? SDL_ScaleModeNearest : SDL_ScaleModeLinear);
                    const float dx = hx + std::max(4.0f, std::floor((hw - bw * sc) / 2.0f));
                    const float dy = hy + std::floor((hh - bh * sc) / 2.0f);
                    dl->AddImage(v2_id(g_v2_title), ImVec2(dx, dy), ImVec2(dx + bw * sc, dy + bh * sc),
                                 ImVec2(x0 / 208.0f, y0 / 26.0f), ImVec2((x1 + 1) / 208.0f, (y1 + 1) / 26.0f));
                }
            }
            if (multi) {
                // His grid: one 338x146 slate, six portraits to a row in 52-px
                // cells 4 px apart, each the game's own 24x24 head (as it drew
                // it in its group pane, team colours and all) at 2x, with his
                // eight-block health bar under it.
                const float gpx = x + 23, gpy = y + 87;
                v2_slate(dl, gpx, gpy, 338, 146, red, true);
                int btn[24 * 5];
                const int nb = lb_top_buttons(btn, 24);
                const float gx0 = gpx + (338.0f - (6.0f * 52.0f + 5.0f * 4.0f)) / 2.0f, gy0 = gpy + 7.0f;
                const int shown = std::min(ngroup, 9);   // the game's pane holds nine
                for (int k = 0; k < shown; ++k) {
                    const float cx = gx0 + (float)((k % 6) * 56), cy = gy0 + (float)((k / 6) * 70);
                    for (int b = 0; b < nb; ++b) {
                        if (btn[b * 5] != 713 + k) continue;
                        const int hx = btn[b * 5 + 1] + ((btn[b * 5 + 3] - btn[b * 5 + 1] + 1) - 24) / 2;
                        const int hy = btn[b * 5 + 2];
                        dl->AddImage(v2_id(g_top_tex), ImVec2(cx + 2, cy + 2), ImVec2(cx + 50, cy + 50),
                                     ImVec2(hx / 256.0f, hy / 192.0f), ImVec2((hx + 24) / 256.0f, (hy + 24) / 192.0f));
                        break;
                    }
                    int hp = 0, mx = 0;
                    if (lb_v2_group_hp(k, &hp, &mx) && mx > 0) {
                        const float frac = std::clamp((float)hp / (float)mx, 0.0f, 1.0f);
                        const int bucket = std::min(4, (int)(frac * 100.0f) / 20);
                        const ImU32 fill = bucket >= 2 ? IM_COL32(0, 238, 0, 255)
                                         : bucket == 1 ? IM_COL32(246, 218, 16, 255) : IM_COL32(238, 28, 28, 255);
                        const ImU32 empty = bucket >= 2 ? IM_COL32(0, 68, 0, 255)
                                          : bucket == 1 ? IM_COL32(96, 86, 16, 255) : IM_COL32(76, 12, 12, 255);
                        const float bx = cx + 1, by = cy + 54;
                        v2_fill(dl, bx, by, 50, 8, IM_COL32(0, 0, 0, 255));
                        const int filled = hp <= 0 ? 0 : (int)std::ceil(frac * 8.0f);
                        for (int sgi = 0; sgi < 8; ++sgi)
                            v2_fill(dl, bx + 2 + (float)(sgi * 6), by + 2, 4, 4, sgi < filled ? fill : empty);
                    }
                    // docs/508: a click takes this unit out of the selection, as a
                    // click on its head in the Top Screen panel does (request
                    // 50 + k: the game's own handler for group button 713 + k).
                    if (g_set.cancel_queue_click) {
                        bool live = false;
                        for (int b = 0; b < nb && !live; ++b) live = btn[b * 5] == 713 + k;
                        if (live) {
                            ImGui::SetCursorScreenPos(ImVec2(cx, cy));
                            ImGui::PushID(713 + k);
                            ImGui::InvisibleButton("##v2grp", ImVec2(52.0f, 64.0f),
                                                   ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
                            if (ImGui::IsItemHovered()) {
                                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                                ImGui::SetTooltip("Click to take this unit\nout of the selection");
                                if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) ||
                                    ImGui::IsMouseClicked(ImGuiMouseButton_Right))
                                    lb_quick_request(50 + k);
                            }
                            ImGui::PopID();
                        }
                    }
                }
                if (ngroup > shown) {   // his "+N" on the last portrait
                    char more[12];
                    std::snprintf(more, sizeof more, "+%d", ngroup - shown);
                    const float cx = gx0 + (float)(((shown - 1) % 6) * 56), cy = gy0 + (float)(((shown - 1) / 6) * 70);
                    const float mw = (float)v2_digits_w(more, 1);
                    v2_fill(dl, cx + 52 - mw - 6, cy + 52 - 12, mw + 6, 12, IM_COL32(0, 0, 0, 210));
                    v2_digits(dl, cx + 52 - mw - 3, cy + 52 - 10, more, IM_COL32(255, 236, 80, 255), 1);
                }
            } else {
                // The portrait and health (the game's left pane, 96x96 at (24,40)).
                const float s = 146.0f / 96.0f;
                const float lx = x + 23, ly = y + 87;
                v2_slate(dl, lx, ly, 146, 146, red, true);
                // The game draws a multi-selection's portraits from the pane's
                // top left (three across, health bars under them); in his card the
                // group sits in the middle. So what the game drew there (anything
                // but the pane's own dark ground) is found and centred; a single
                // portrait fills the pane and does not move.
                float dx = 0.0f, dy = 0.0f;
                {
                    const uint32_t bg = top[134 * 256 + 118];   // the pane's ground, bottom right
                    int bx0 = 120, by0 = 136, bx1 = 23, by1 = 39;
                    for (int yy = 40; yy < 136; ++yy)
                        for (int xx = 24; xx < 120; ++xx) {
                            const uint32_t c = top[yy * 256 + xx];
                            const int d = std::abs((int)((c >> 16) & 255) - (int)((bg >> 16) & 255)) +
                                          std::abs((int)((c >> 8) & 255) - (int)((bg >> 8) & 255)) +
                                          std::abs((int)(c & 255) - (int)(bg & 255));
                            if (d > 60) {
                                bx0 = std::min(bx0, xx);
                                bx1 = std::max(bx1, xx);
                                by0 = std::min(by0, yy);
                                by1 = std::max(by1, yy);
                            }
                        }
                    if (bx1 >= bx0 && (bx1 - bx0 < 80 || by1 - by0 < 80)) {
                        dx = std::floor(((24.0f + 120.0f) / 2.0f - (float)(bx0 + bx1 + 1) / 2.0f) * s);
                        dy = std::floor(((40.0f + 136.0f) / 2.0f - (float)(by0 + by1 + 1) / 2.0f) * s);
                    }
                }
                dl->PushClipRect(ImVec2(lx, ly), ImVec2(lx + 146, ly + 146), true);
                dl->AddImage(v2_id(g_top_tex), ImVec2(lx + dx, ly + dy), ImVec2(lx + dx + 146, ly + dy + 146),
                             ImVec2(24.0f / 256.0f, 40.0f / 192.0f), ImVec2(120.0f / 256.0f, 136.0f / 192.0f));
                dl->PopClipRect();
                top_click_spots(ImVec2(lx + dx - 24.0f * s, ly + dy - 40.0f * s), s, s, 24.0f, 40.0f, 120.0f, 136.0f);
                // The costs or the queue (the game's right pane, 96x96 at (136,40)).
                if (prod) {
                    // His production panel: the units this building trains, as
                    // the game's own icons (its "Builds" pane draws them 24x24 at
                    // (144 + 32 col, 64 + 32 row)) at 38 px, three to a row, each
                    // with its cost under it; greyed when the bricks are short.
                    // A click trains it, as the red list's item does (request
                    // 11 + i, the "item N" shortcut).
                    const float rx = x + 199, ry = y + 87;
                    v2_slate(dl, rx, ry, 162, 146, red, true);
                    char vals[3][16];
                    lb_v2_hud_read_bar(top, vals);
                    const int bricks = std::atoi(vals[0]);
                    // The icons as the game last drew them in its "Builds" pane:
                    // kept while its red list is shut, because opening it (as a
                    // click here does) turns that pane into its Build Costs.
                    static SDL_Texture* icons = nullptr;
                    static SDL_Renderer* icons_ren = nullptr;
                    static bool have_icons = false;
                    if (icons_ren != ren) {
                        icons = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, 64, 72);
                        icons_ren = ren;
                        have_icons = false;
                    }
                    if (icons && pane == 2 && pane_settled && !lb_v2_red_open()) {
                        SDL_UpdateTexture(icons, nullptr, top + 64 * 256 + 144, 256 * 4);   // x 144..207, y 64..135
                        have_icons = true;
                    }
                    for (int i = 0; i < nunits && i < 6; ++i) {
                        const float ix = rx + 10 + (float)((i % 3) * 50), iy = ry + 6 + (float)((i / 3) * 54);
                        // The game's Builds pane lays them out TWO to a row
                        // (measured on a barracks: x 144 and 176, rows 32 apart).
                        const float sx = (float)(144 + 32 * (i % 2)), sy = (float)(64 + 32 * (i / 2));
                        const int cost = lb_v2_bp_cost(units[i]);
                        const bool ok = cost >= 0 && bricks >= cost && !unit_off[i];
                        if (have_icons && sy + 24.0f <= 136.0f)
                            dl->AddImage(v2_id(icons), ImVec2(ix, iy), ImVec2(ix + 38, iy + 38),
                                         ImVec2((sx - 144.0f) / 64.0f, (sy - 64.0f) / 72.0f),
                                         ImVec2((sx - 144.0f + 24.0f) / 64.0f, (sy - 64.0f + 24.0f) / 72.0f),
                                         ok ? IM_COL32(255, 255, 255, 255) : IM_COL32(150, 155, 165, 255));
                        if (cost >= 0) {
                            char cb[12];
                            std::snprintf(cb, sizeof cb, "%d", cost);
                            const float tw = (float)v2_digits_w(cb, 1);
                            v2_digits(dl, ix + std::max(0.0f, (38.0f - tw) / 2.0f), iy + 40, cb,
                                      ok ? IM_COL32(255, 255, 255, 255) : IM_COL32(150, 155, 165, 255), 1);
                        }
                        if (g_set.cancel_queue_click) {
                            ImGui::SetCursorScreenPos(ImVec2(ix, iy));
                            ImGui::PushID(900 + i);
                            ImGui::InvisibleButton("##v2train", ImVec2(38, 51));
                            if (ImGui::IsItemHovered()) {
                                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                                if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) lb_quick_request(11 + i);
                            }
                            ImGui::PopID();
                        }
                    }
                    // His queue strip: three slate boxes on the same baseplate,
                    // each holding the game's own picture of that queued unit with
                    // his red cancel mark; a click cancels it (request 40 + slot,
                    // the queue button's own handler).
                    int qr[3][4];
                    int nq = lb_v2_queue(qr);
                    const float qby = y + 256.0f;
                    // Each queued unit's picture, as the game last drew it: the
                    // square at the TOP of its slot (the slot runs on below it, in
                    // the game's purple), kept so the open red list (which hides the
                    // queue) shows it still.
                    static SDL_Texture* qtex = nullptr;
                    static SDL_Renderer* qtex_ren = nullptr;
                    static int q_kept = 0, q_side[3] = {0, 0, 0};
                    if (qtex_ren != ren) {
                        qtex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, 96, 32);
                        qtex_ren = ren;
                        q_kept = 0;
                    }
                    if (qtex && pane == 2 && pane_settled) {
                        static uint32_t qbuf[96 * 32];
                        std::fill(qbuf, qbuf + 96 * 32, 0u);
                        for (int qi = 0; qi < nq; ++qi) {
                            // The 24x24 head, centred across the slot at its top,
                            // as the game draws it (the portraits' rule): the
                            // slot's left corner was a strip of its purple.
                            // Its top outline (eight black pixels, columns 8..15 of
                        // its first row) found near the button's centre, as the
                        // recolour finds it: the button is wider than the head.
                        int x0 = qr[qi][0] + ((qr[qi][2] - qr[qi][0] + 1) - 24) / 2, y0 = qr[qi][1];
                        {
                            auto blk = [&](int X, int Y) {
                                return X >= 0 && X <= 255 && Y >= 0 && Y <= 191 &&
                                       (top[Y * 256 + X] & 0xFFFFFFu) == 0x181818u;
                            };
                            bool hit = false;
                            for (int dy = -4; dy <= 4 && !hit; ++dy)
                                for (int dx = -8; dx <= 8 && !hit; ++dx) {
                                    const int X = x0 + dx, Y = qr[qi][1] + dy;
                                    bool run = !blk(X + 7, Y) && !blk(X + 16, Y);
                                    for (int i = 8; i <= 15 && run; ++i) run = blk(X + i, Y);
                                    if (run) { x0 = X; y0 = Y; hit = true; }
                                }
                        }
                        const int side = 24;
                            q_side[qi] = side;
                            for (int yy = 0; yy < side; ++yy)
                                for (int xx = 0; xx < side; ++xx)
                                    // Inside the round head only: his queue shows the
                                    // head on the slate, without the slot's backdrop.
                                    if (x0 + xx >= 0 && x0 + xx < 256 && y0 + yy >= 0 && y0 + yy < 192 &&
                                        (2 * xx - 23) * (2 * xx - 23) + (2 * yy - 23) * (2 * yy - 23) <= 25 * 25)
                                        qbuf[yy * 96 + qi * 32 + xx] = top[(y0 + yy) * 256 + x0 + xx];
                        }
                        SDL_UpdateTexture(qtex, nullptr, qbuf, 96 * 4);
                        q_kept = nq;
                    } else if (listing) {
                        nq = q_kept;
                    }
                    // His red brick progress bar beside the strip while training:
                    // eight studded segments, lit as the unit comes along.
                    const int prog = nq > 0 ? lb_v2_train_progress() : -1;
                    if (prog >= 0) {
                        const float bx0 = x + 220, by0 = qby + 20, bw = 142, bh = 24;
                        v2_fill(dl, bx0, by0, bw, bh, IM_COL32(8, 10, 16, 255));
                        const float iw = bw - 4, ih = bh - 4, pitch = iw / 8.0f;
                        const int lit = (int)std::lround(prog / 1000.0 * 8.0);
                        for (int sgi = 0; sgi < 8; ++sgi) {
                            const float sx0 = bx0 + 2 + std::round(sgi * pitch), nx = bx0 + 2 + std::round((sgi + 1) * pitch);
                            const float sw = std::max(4.0f, nx - sx0 - 1);
                            const bool on = sgi < lit;
                            const ImU32 body = on ? IM_COL32(222, 34, 34, 255) : IM_COL32(104, 118, 140, 255);
                            const ImU32 hi = on ? IM_COL32(255, 126, 118, 255) : IM_COL32(158, 172, 194, 255);
                            const ImU32 lo = on ? IM_COL32(126, 12, 16, 255) : IM_COL32(62, 72, 90, 255);
                            const ImU32 stud = on ? IM_COL32(248, 66, 58, 255) : IM_COL32(132, 146, 168, 255);
                            v2_fill(dl, sx0, by0 + 2, sw, ih, body);
                            v2_fill(dl, sx0, by0 + 2, sw, 2, hi);
                            v2_fill(dl, sx0, by0 + 2 + ih - 2, sw, 2, lo);
                            v2_fill(dl, sx0 + sw - 1, by0 + 2, 1, ih, lo);
                            const float stw = std::max(3.0f, std::floor(sw / 2)), sth = std::max(2.0f, std::floor(ih / 3));
                            const float stx = sx0 + std::floor((sw - stw) / 2), sty = by0 + 3;
                            v2_fill(dl, stx, sty, stw, sth, stud);
                            v2_fill(dl, stx, sty, std::max(1.0f, std::floor(stw / 2)), 1, IM_COL32(245, 235, 235, 220));
                        }
                    }
                    for (int qi = 0; qi < 3; ++qi) {
                        const float bx = x + 23 + (float)(qi * 64), by = qby + 7;
                        v2_slate(dl, bx, by, 50, 50, red, true);
                        if (qi >= nq) continue;
                        if (qtex && q_side[qi] > 0)
                            dl->AddImage(v2_id(qtex), ImVec2(bx + 4, by + 4), ImVec2(bx + 46, by + 46),
                                         ImVec2((float)(qi * 32) / 96.0f, 0.0f),
                                         ImVec2((float)(qi * 32 + q_side[qi]) / 96.0f, (float)q_side[qi] / 32.0f));
                        const float cx = bx + 50 - 16, cy = by + 50 - 16;
                        v2_fill(dl, cx, cy, 15, 15, IM_COL32(225, 26, 26, 255));
                        v2_outline(dl, cx, cy, 15, 15, IM_COL32(18, 12, 14, 255));
                        v2_outline(dl, cx + 2, cy + 2, 11, 11, IM_COL32(18, 12, 14, 255));
                        dl->AddLine(ImVec2(cx + 3, cy + 3), ImVec2(cx + 11, cy + 11), IM_COL32(18, 12, 14, 255), 1.0f);
                        dl->AddLine(ImVec2(cx + 4, cy + 3), ImVec2(cx + 11, cy + 10), IM_COL32(18, 12, 14, 255), 1.0f);
                        if (g_set.cancel_queue_click) {
                            ImGui::SetCursorScreenPos(ImVec2(bx, by));
                            ImGui::PushID(950 + qi);
                            ImGui::InvisibleButton("##v2cancel", ImVec2(50, 50));
                            if (ImGui::IsItemHovered()) {
                                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                                ImGui::SetTooltip("Click to cancel this unit\nand get its bricks back");
                                if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) lb_quick_request(40 + qi);
                            }
                            ImGui::PopID();
                        }
                    }
                } else if (right_box) {
                    const float rx = x + 199, ry = y + 87;
                    v2_slate(dl, rx, ry, 162, 146, red, true);
                    const float px = rx + 8;
                    // Not the minimap: the panel of its own shows that (the
                    // owner's "double minimap").
                    if (pane_settled) {
                        dl->AddImage(v2_id(g_top_tex), ImVec2(px, ry), ImVec2(px + 146, ry + 146),
                                     ImVec2(136.0f / 256.0f, 40.0f / 192.0f), ImVec2(232.0f / 256.0f, 136.0f / 192.0f));
                        top_click_spots(ImVec2(px - 136.0f * s, ry - 40.0f * s), s, s, 136.0f, 40.0f, 232.0f, 136.0f);
                    }
                }
            }
            v2_drag(2, &ox, &oy, -1, 1);
            if (g_v2_drag == 2) {
                g_set.v2_card_x = ox;
                g_set.v2_card_y = oy;
            }
        }
        ImGui::End();
    }
    ImGui::PopStyleVar(3);
    return want_mm && want_card;
}

void draw_top_screen(SDL_Renderer* renderer) {
    if (renderer)
        if (SDL_Window* win = SDL_RenderGetWindow(renderer)) g_v2_win_id = SDL_GetWindowID(win);
    v2_send_tick();   // docs/506
    // SG-0072: the window follows the setting, the overlay checkbox, and
    // Enhanced. Not wanted: closed. Wanted but the panel is hidden: hidden.
    const bool own = top_own_wanted() && g_set.enhanced;
    if (g_top_win) {
        if (!own) top_own_destroy();
        else if (!g_top_visible) SDL_HideWindow(g_top_win);
    }
    if (!g_top_visible || !g_top_pixels || g_top_w <= 0 || g_top_h <= 0) return;
    // DS Vanilla shows the top screen above the bottom one already.
    if (!g_set.enhanced) return;
    // docs/506: a film in the cutscene theatre is already in the main window.
    if (lb_visuals_theatre_active()) return;

    if (!g_top_tex || g_top_tex_w != g_top_w || g_top_tex_h != g_top_h) {
        if (g_top_tex) SDL_DestroyTexture(g_top_tex);
        g_top_tex = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888,
                                      SDL_TEXTUREACCESS_STREAMING,
                                      g_top_w, g_top_h);
        g_top_tex_w = g_top_w;
        g_top_tex_h = g_top_h;
        if (!g_top_tex) return;
        SDL_SetTextureBlendMode(g_top_tex, SDL_BLENDMODE_NONE);
    }
    // ERASE THE CARTRIDGE'S OWN CAMERA BOX.
    //
    // The game draws a 16x18 white indicator for the 256x192 it can show. With
    // the adaptive surface covering most of the battlefield that box is simply
    // wrong, and the corrected one is drawn over the panel below -- so the
    // player was left looking at two boxes: the yellow outline of the expanded
    // view did not hide the original white one.
    //
    // INTO A PRIVATE COPY, NOT THE FRAMEBUFFER. g_top_pixels is a pointer to
    // the frontend's own buffer, and lb_field's shroud readback samples that
    // same top screen every frame -- it classifies (251,251,251) as explored
    // ground. Scrubbing in place would rewrite the input of an unrelated
    // measurement. The copy costs one 192 KB memcpy, and only while the panel
    // is open.
    //
    // Both the colour and the geometry are measured, not chosen. docs/180 read
    // the outline as (251,251,251), 64 px, and fitted the map->minimap
    // transform against that same indicator; 256*ax = 15.3 and 192*ay = 17.5
    // predicted its 16.0 x 17.7 size, which is the check that the rect below
    // lands where the box actually is.
    const void* top_src = g_top_pixels;
    // NOT WHILE THE CARTRIDGE DRAWS THE WIDENED BOX ITSELF (docs/370). Its box
    // is then the right one: shown as drawn, neither scrubbed (the finder
    // would take a 13-25 px tall box for the old one) nor overdrawn (the
    // corrected box below needs g_top_box_found).
    if (lb_minimap_box_live()) g_top_box_found = false;
    if (g_top_w == 256 && g_top_h == 192 && !lb_minimap_box_live()) {
        int x0 = 0, y0 = 0, x1 = -1, y1 = -1;
        bool located =
            lb_find_cartridge_box((const uint32_t*)g_top_pixels, &x0, &y0,
                                  &x1, &y1);
        // LB_MMTRACE=1: the found box beside the rectangle the OLD code would
        // have predicted, per frame, so the old miss rate is measured on the
        // same frames rather than argued.
        {
            static const bool mm_trace = std::getenv("LB_MMTRACE") != nullptr;
            if (mm_trace) {
                int pcx = 0, pcy = 0, px0 = -1, py0 = -1, px1 = -1, py1 = -1;
                const int pvalid = lb_widemap_cam_px(&pcx, &pcy);
                if (pvalid) {
                    float ax = 0.0f, ay = 0.0f, bx = 0.0f, by = 0.0f;
                    lb_field_map_to_minimap(pcx, pcy, &ax, &ay);
                    lb_field_map_to_minimap(pcx + 256, pcy + 192, &bx, &by);
                    px0 = (int)ax - 2; py0 = (int)ay - 2;
                    px1 = (int)bx + 2; py1 = (int)by + 2;
                }
                // Did the old rectangle contain the whole found box?
                const int covers = located && pvalid && px0 <= x0 + 1 &&
                                   py0 <= y0 + 1 && px1 >= x1 - 1 &&
                                   py1 >= y1 - 1;
                std::fprintf(stderr,
                    "[lb_mm] frame %u found %d box %d,%d..%d,%d  old %d "
                    "rect %d,%d..%d,%d  old_covers %d\n",
                    lb_dump_frame_get(), located ? 1 : 0, x0, y0, x1, y1,
                    pvalid, px0, py0, px1, py1, covers);
            }
        }
        // IS IT THE CAMERA BOX, OR JUST SOMETHING WHITE AND SQUARE?
        //
        // docs/347 item 2: the custom minimap-width white square showed even
        // while the minimap was not visible on the top screen, e.g. while a
        // unit or building was selected. The unit page has
        // white-outlined elements (a white frame around a portrait slot), so
        // "a white box was found" is not "the minimap is up". The cartridge's
        // box sits where the camera says; measured over 5,018 minimap frames,
        // its centre was within 5 px of the camera's prediction every time and
        // within 2 px on 97.6%. A white frame on the unit page sits at a fixed
        // UI position. So a found box is accepted only within 8 px of the
        // prediction -- or, on a frame with no valid camera reading, only as a
        // continuation of last frame's accepted box.
        //
        // And NO FALLBACK when nothing is found: the old code then scrubbed
        // the white pixels wherever the camera said, which on the unit page
        // meant scrubbing the page, and reported the minimap as up.
        static bool prev_ok = false;
        static int prev_cx2 = 0, prev_cy2 = 0;   // doubled centre
        if (located) {
            const int fcx2 = x0 + x1, fcy2 = y0 + y1;
            int pcx = 0, pcy = 0;
            if (lb_widemap_cam_px(&pcx, &pcy)) {
                float ax = 0.0f, ay = 0.0f, bx = 0.0f, by = 0.0f;
                lb_field_map_to_minimap(pcx, pcy, &ax, &ay);
                lb_field_map_to_minimap(pcx + 256, pcy + 192, &bx, &by);
                const int dx = std::abs(fcx2 - (int)(ax + bx));
                const int dy = std::abs(fcy2 - (int)(ay + by));
                located = dx <= 16 && dy <= 16;   // 8 px, in doubled units
            } else {
                located = prev_ok && std::abs(fcx2 - prev_cx2) <= 4 &&
                          std::abs(fcy2 - prev_cy2) <= 4;
            }
            if (located) {
                prev_cx2 = fcx2;
                prev_cy2 = fcy2;
            }
        }
        prev_ok = located;
        g_top_box_found = false;   // set below only when a box is erased
        if (located) {
            if (x0 < 0) x0 = 0;
            if (y0 < 0) y0 = 0;
            if (x1 > 255) x1 = 255;
            if (y1 > 191) y1 = 191;
            if (x1 > x0 && y1 > y0) {
                g_top_scrub.assign((const uint32_t*)g_top_pixels,
                                   (const uint32_t*)g_top_pixels + 256 * 192);
                // The outline only. Terrain tops out at (130,162,113) in the
                // sampled palette, so "every channel >= 200 and near-grey" can
                // only be the indicator.
                auto is_box = [](uint32_t px) {
                    const int r = (int)((px >> 16) & 0xFF);
                    const int g = (int)((px >> 8) & 0xFF);
                    const int b = (int)(px & 0xFF);
                    return r >= 200 && g >= 200 && b >= 200;
                };
                const uint32_t* src = (const uint32_t*)g_top_pixels;
                int erased = 0;
                for (int y = y0; y <= y1; ++y) {
                    for (int x = x0; x <= x1; ++x) {
                        if (!is_box(src[y * 256 + x])) continue;
                        ++erased;
                        // Average the neighbours that are NOT the outline. The
                        // box is one pixel wide, so a 3x3 window around any of
                        // its pixels is mostly minimap, and the result reads as
                        // the panel closing over it rather than as a hole.
                        unsigned rs = 0, gs = 0, bs = 0, n = 0;
                        for (int dy = -1; dy <= 1; ++dy) {
                            for (int dx = -1; dx <= 1; ++dx) {
                                const int nx = x + dx, ny = y + dy;
                                if (nx < 0 || nx > 255 || ny < 0 || ny > 191)
                                    continue;
                                const uint32_t q = src[ny * 256 + nx];
                                if (is_box(q)) continue;
                                rs += (q >> 16) & 0xFF;
                                gs += (q >> 8) & 0xFF;
                                bs += q & 0xFF;
                                ++n;
                            }
                        }
                        if (n) {
                            g_top_scrub[y * 256 + x] =
                                0xFF000000u | ((rs / n) << 16) |
                                ((gs / n) << 8) | (bs / n);
                        }
                    }
                }
                top_src = g_top_scrub.data();
                // THE CARTRIDGE'S BOX IS THE PROOF THE MINIMAP IS UP.
                //
                // A 16x18 outline is ~64 px, so 8 is a generous floor that
                // still cannot be reached by stray bright pixels.
                g_top_box_found = erased >= 8;
            }
        }
    }
    if (own) {   // SG-0072: shown in the second window instead of the panel
        top_own_draw(renderer, top_src);
        if (g_top_win) return;
    }
    SDL_UpdateTexture(g_top_tex, nullptr, top_src,
                      g_top_w * (int)sizeof(uint32_t));
    // docs/506: Visuals 2.0's PC HUD replaces the panel in battle.
    if (pc_hud_draw((const uint32_t*)top_src, renderer)) return;

    // Lower-right on first run, by design. Movable and
    // resizable after that, and ImGui remembers it for the session.
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float w = (float)g_top_w, h = (float)g_top_h;

    // Default to native size, but never wider than 40% of the window nor
    // taller than half of it: at native 256x192 this is comfortable on a
    // 896x384 bottom screen and still sane if the player shrinks the window.
    float s = 1.0f;
    const float max_w = vp->WorkSize.x * 0.40f;
    const float max_h = vp->WorkSize.y * 0.50f;
    if (w + 16.0f > max_w) s = max_w / (w + 16.0f);
    if ((h + 36.0f) * s > max_h) s = max_h / (h + 36.0f);
    const float pw = (w + 16.0f) * s, ph = (h + 36.0f) * s;

    ImGui::SetNextWindowPos(
        ImVec2(vp->WorkPos.x + vp->WorkSize.x - pw - 24.0f,
               vp->WorkPos.y + vp->WorkSize.y - ph - 24.0f),
        ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(pw, ph), ImGuiCond_FirstUseEver);

    // A FLOOR, because a degenerate saved size is permanent otherwise.
    //
    // The clamp further down only ever SHRINKS the panel, so nothing could
    // rescue one that had been saved too small. Found in this port's own
    // imgui.ini: `[Window][Top Screen] Size=272,32`. 32 px is less than the
    // title bar plus padding, so the content region came out ~0 tall, the
    // picture fitted into it went to ~0, and the panel rendered as a blank
    // strip -- for the whole session, and for every session after it, since
    // imgui writes the size straight back out again. That is what the
    // top-screen panel had been in every capture until this was fixed.
    //
    // Quarter scale rather than the full default: a player who deliberately
    // made it small keeps a small panel, they just cannot make it a panel
    // that shows nothing. imgui applies constraints to the restored size as
    // well as to dragging, so an already-broken ini self-heals on load.
    //
    // AND NOW A SHAPE. That floor used to be this call's minimum rectangle,
    // (w/4 + 16, h/4 + 36). A rectangle bounds each axis on its own, so above
    // the floor the panel could still be dragged into any shape at all -- the
    // empty space. The floor and the 4:3 ratio are both applied by
    // top_screen_size_cb, in whole steps of the picture's shape and from the
    // live style rather than the 16/36 estimated here. The rectangle is left
    // wide open so the callback sees each size exactly as imgui proposes it.
    //
    // `top_fit` is read during Begin() and not after it (imgui clears the
    // next-window data inside Begin), so a local is enough.
    TopScreenFit top_fit = {g_top_w, g_top_h};
    ImGui::SetNextWindowSizeConstraints(ImVec2(0.0f, 0.0f),
                                        ImVec2(FLT_MAX, FLT_MAX),
                                        top_screen_size_cb, &top_fit);

    // NO SCROLLBAR, because the picture IS the content region and a scrollbar
    // could only take width away from it. imgui decides the bar from LAST
    // frame's content against THIS frame's padding (Begin, "SCROLLBAR
    // VISIBILITY" in imgui.cpp), so on the frame the UI scale slider grows the
    // padding, last frame's picture plus the new padding reads as overflow: a
    // vertical bar would take ScrollbarSize columns for that frame and the
    // picture would be drawn squeezed. Nothing in this panel ever scrolls.
    if (ImGui::Begin("Top Screen", &g_top_visible,
                     ImGuiWindowFlags_NoScrollbar)) {
        keep_on_screen();
        // KEEP IT ON SCREEN WHEN THE WINDOW SHRINKS.
        //
        // The placement above is FirstUseEver, so it is chosen once and ImGui
        // then remembers it for the session. Resize the window smaller and the
        // panel stays at its old coordinates, hanging off the bottom-right --
        // at 640x480 it ends up half outside with its contents unreachable.
        //
        // Clamping here rather than forcing the position every frame keeps the
        // panel where the player dragged it: it only moves when it would
        // otherwise be off the edge, and it only shrinks when it no longer
        // fits at all.
        const ImVec2 cur_pos = ImGui::GetWindowPos();
        const ImVec2 cur_size = ImGui::GetWindowSize();
        const float lim_w = vp->WorkSize.x - 8.0f;
        const float lim_h = vp->WorkSize.y - 8.0f;
        if (cur_size.x > lim_w || cur_size.y > lim_h) {
            const float fit = std::min(lim_w / cur_size.x, lim_h / cur_size.y);
            ImGui::SetWindowSize(ImVec2(cur_size.x * fit, cur_size.y * fit));
        }
        const ImVec2 size_now = ImGui::GetWindowSize();
        float px = cur_pos.x, py = cur_pos.y;
        const float max_x = vp->WorkPos.x + vp->WorkSize.x - size_now.x - 4.0f;
        const float max_y = vp->WorkPos.y + vp->WorkSize.y - size_now.y - 4.0f;
        if (px > max_x) px = max_x;
        if (py > max_y) py = max_y;
        if (px < vp->WorkPos.x + 4.0f) px = vp->WorkPos.x + 4.0f;
        if (py < vp->WorkPos.y + 4.0f) py = vp->WorkPos.y + 4.0f;
        if (px != cur_pos.x || py != cur_pos.y)
            ImGui::SetWindowPos(ImVec2(px, py));

        // THE PICTURE IS THE CONTENT REGION, not a fit inside it.
        //
        // It used to be scaled by min(avail.x / w, avail.y / h) and drawn at
        // that size, so whatever the other axis had left over was bare panel.
        // top_screen_size_cb now makes the region itself whole 4x3 steps, so
        // the fit and the region are the same rectangle -- and drawing AT the
        // region, rather than at a fit recomputed from it, means no float
        // rounding can open a 1-px strip along either edge. Image() adds
        // ImageBorderSize on each side of the size it is given (ImageWithBg in
        // imgui_widgets.cpp), so that comes off first; it is 0 in this style.
        //
        // The camera box below maps through the same two factors, so it sits
        // on the picture exactly as drawn.
        const float ib = ImGui::GetStyle().ImageBorderSize;
        const ImVec2 avail = ImGui::GetContentRegionAvail();
        const ImVec2 pic(avail.x - 2.0f * ib, avail.y - 2.0f * ib);
        const float sx = pic.x / w, sy = pic.y / h;
        ImGui::Image((ImTextureID)(intptr_t)g_top_tex, pic);
        const ImVec2 pic_item0 = ImGui::GetItemRectMin();   // before any later item

        // THE TOP SCREEN, CLICKABLE (SG-0006, and the owner's "the top screen
        // cannot be clicked"). The DS has no touch on its top screen, so the
        // cartridge's own buttons there -- the selected units' portraits, the
        // production queue, and the minimap -- never get a pen event. A click
        // here asks the game to run the handler it already has for that spot
        // (lb_patches.cpp: kQuickInfo for the buttons, kQuickMinimap for the
        // minimap); the game declines unless it would take the click itself.
        // lb_top_buttons lists only the buttons it would take NOW.
        //
        // Each spot is an InvisibleButton, so a press on one is a click on an
        // item and does not start dragging the panel by its picture, which a
        // press on the bare Image does.
        if (sx > 0.0f && sy > 0.0f) {
            const ImVec2 i0 = pic_item0;
            top_click_spots(ImVec2(i0.x + ib, i0.y + ib), sx, sy, 0.0f, 0.0f, 256.0f, 192.0f);
        }

        // The corrected camera box. The cartridge draws its own indicator sized
        // to the 256x192 it can show; once the window is covering a 21:9
        // surface with most of the battlefield, that box is simply wrong -- it
        // marks a small square inside an area the player is already looking at.
        //
        // Drawn over the panel rather than into the guest's framebuffer: the
        // top screen is the game's own output and the port does not repaint it.
        // (lb_field's shroud readback SAMPLES that framebuffer's minimap, so
        // painting a box into it would be read back as terrain.)
        //
        // IT USED TO REQUIRE g_wide_field, AND THAT IS WHY NOBODY EVER SAW IT.
        //
        // g_wide_field is the whole-battlefield panel -- a separate host-side
        // renderer that is OFF in ordinary play. So in a normal enhanced
        // session, which is the only mode the adaptive surface runs in, the
        // condition was false every frame and the only indicator on screen was
        // the cartridge's fixed one. The corrected box existed, was measured,
        // was documented in docs/180, and was unreachable.
        //
        // The adaptive surface knows exactly what it covers without the wide
        // field being up: the guest's own view starts at the camera, the band
        // says how far left and up of it the surface reaches, and the surface's
        // own size says how much ground that is. Same rectangle, from the
        // renderer that is actually running.
        float vx0 = g_view_x0, vy0 = g_view_y0;
        float vx1 = g_view_x1, vy1 = g_view_y1;
        bool have_rect = g_wide_field && g_view_valid;
        if (!have_rect) {
            const int ow = (int)nds_gpu3d_output_width();
            const int oh = (int)nds_gpu3d_output_height();
            int cx = 0, cy = 0;
            if (ow > 256 && lb_widemap_cam_px(&cx, &cy)) {
                const float x0 = (float)(cx - lb_band_left(ow));
                const float y0 = (float)(cy - lb_band_top(oh));
                vx0 = x0;
                vy0 = y0;
                vx1 = x0 + (float)ow;
                vy1 = y0 + (float)oh;
                have_rect = true;
            }
        }
        // ONLY WHILE THE MINIMAP IS ACTUALLY ON THE TOP SCREEN.
        //
        // The report was "draws even while a unit is selected which hides the
        // minimap", and the first attempt at this gated on "is anything
        // selected" via the in-field HUD quad count. That rule is WRONG, and a
        // capture said so: selecting the player's BASE puts 6 HUD quads on
        // screen while the top screen still shows the minimap, so the box would
        // have been hidden in a state where it is perfectly valid. "Selected"
        // and "the minimap is gone" are not the same condition.
        //
        // The cartridge's own camera box is the honest signal, and it costs
        // nothing extra because the scrub above is already looking for it: the
        // game draws that box only as part of the minimap, so finding it proves
        // the minimap is up AND says where the camera is. When a unit panel
        // replaces the minimap there is no box to find, and the corrected one
        // stays away with it.
        if (have_rect && !g_top_box_found) have_rect = false;
        if (have_rect) {
            // The picture's own corner, inside Image()'s border.
            const ImVec2 item0 = pic_item0;
            const ImVec2 img0(item0.x + ib, item0.y + ib);
            float ax = 0.0f, ay = 0.0f, bx = 0.0f, by = 0.0f;
            lb_field_map_to_minimap((int)vx0, (int)vy0, &ax, &ay);
            lb_field_map_to_minimap((int)vx1, (int)vy1, &bx, &by);
            // WHITE, to match the cartridge's own indicator.
            //
            // It was IM_COL32(255, 240, 64, 255) -- yellow -- from when this
            // box and the debug aspect outline both needed to be told apart
            // from the game's. It is not a debug aid any more, it is the
            // player's view indicator, so it looks like the one it replaces:
            // white, to match the vanilla one.
            ImGui::GetWindowDrawList()->AddRect(
                ImVec2(img0.x + ax * sx, img0.y + ay * sy),
                ImVec2(img0.x + bx * sx, img0.y + by * sy),
                IM_COL32(255, 255, 255, 255), 0.0f, 0, 2.0f);
        }
    }
    ImGui::End();
}

// -- the whole-battlefield view ---------------------------------------------
//
// docs/167: the emulated 2D path can never show more field than the DS does,
// because BG1/BG2 are a scroll double-buffer and only one screen's worth of
// terrain is ever in VRAM. docs/168/172: the level grid describes the WHOLE
// map, so lb_field draws it host-side with no DS limit at all.
//
// This is the consumer. It also meets the requirement that the camera box
// show what the window actually covers: the rectangle is computed
// from the located camera cell and the guest viewport, not from a fixed 16x18
// box like the cartridge's own minimap.
LbFieldInfo g_field_info;
// The located map chain, cached for lb_field_map_chain(). Deliberately NOT
// g_field_located, which churns -- see the note on that accessor.
uint32_t g_chain_map = 0;
int g_chain_w = 0, g_chain_h = 0;
bool g_field_located = false;
SDL_Texture* g_field_tex = nullptr;
int g_field_tex_w = 0, g_field_tex_h = 0;
// Frames until the whole-level texture is decoded again. 0 forces it now.
int g_field_redraw = 0;
std::vector<uint32_t> g_field_px;
// LB_FIELDPANEL=1 opens the battlefield panel at startup. The panel's code
// only runs when it is drawn, so without this a headless run proves nothing
// about it either way.
bool g_field_visible = std::getenv("LB_FIELDPANEL") != nullptr;

// -- the wide field, drawn as the WINDOW's content --------------------------
//
// This is the actual goal rather than a panel beside it: the whole
// battlefield filling a 1920x1080 or 21:9 ultrawide window. The frontend blits the
// guest's 256x192 screen first and the overlay draws after it, so covering the
// window here replaces the stock view.
//
// Terrain is STATIC for a level, so it is rendered once and kept; only the
// guest's live output and the learned unit sprites are composited per frame.
// Re-rendering 1.5M pixels of terrain every frame would be pure waste.
std::vector<uint32_t> g_wide_terrain;    // rendered once per level
std::vector<uint32_t> g_wide_frame;      // terrain + guest + sprites, per frame
SDL_Texture* g_wide_tex = nullptr;
int g_wide_w = 0, g_wide_h = 0;
bool g_wide_field = false;

void draw_wide_field(SDL_Renderer* renderer) {
    // LB_WIDE_FIELD=1 starts in wide mode without having to tick the box, the
    // same way LB_BALANCE and LB_CHEATS exist.
    static int forced = -1;
    if (forced < 0) {
        forced = std::getenv("LB_WIDE_FIELD") ? 1 : 0;
        if (forced) g_wide_field = true;
    }
    if (!g_wide_field || !renderer) return;
    if (!g_field_located) {
        // RATE-LIMITED, and it matters. lb_field_locate() copies and scans 4 MB
        // of main RAM; it fails whenever there is no level up, which is every
        // frame the player spends in a menu. Retrying it per frame would make
        // simply having this option enabled turn the front end to treacle -- a
        // bug the player would meet before ever seeing the feature work.
        static int retry = 0;
        if (--retry > 0) return;
        retry = 90;
        g_field_located = lb_field_locate(&g_field_info);
        if (!g_field_located) return;
        g_wide_terrain.clear();
    }
    // A level change moves the tables and the grid, so a located level has to
    // be re-checked or the map would be drawn from stale addresses.
    if ((ImGui::GetFrameCount() % 60) == 0 &&
        !lb_field_still_valid(&g_field_info)) {
        g_field_located = false;
        g_wide_terrain.clear();
        return;
    }

    int mw = 0, mh = 0;
    lb_field_size(&g_field_info, &mw, &mh);
    if (mw <= 0 || mh <= 0) { g_field_located = false; return; }

    // The base: terrain plus shroud. Neither changes per frame -- terrain never
    // does, and the shroud only when a unit reveals new ground -- so rebuilding
    // it every frame was pure waste. It cost a 6 MB memcpy, up to 1.5M shroud
    // writes and a 6 MB texture upload EVERY FRAME, which is where the frame
    // rate went.
    static int base_gen = -1;
    lb_field_refresh_shroud(&g_field_info);
    const int gen = lb_field_shroud_generation();
    bool rebuilt = false;
    if (g_wide_terrain.size() != (size_t)mw * (size_t)mh) {
        g_wide_terrain.assign((size_t)mw * (size_t)mh, 0u);
        // WHOLE MAP HERE. The window is a global and lb_hostterrain_prepare
        // sets it to the camera rect every frame; this panel draws the
        // entire map, so it has to clear it or it would inherit a window
        // and render a strip.
        lb_field_set_window(0, 0, 0, 0);
        lb_field_render(&g_field_info, g_wide_terrain.data());
        g_wide_frame.assign((size_t)mw * (size_t)mh, 0u);
        base_gen = -1;
    }
    if (base_gen != gen) {
        base_gen = gen;
        lb_field_apply_shroud(&g_field_info, g_wide_terrain.data());
        std::memcpy(g_wide_frame.data(), g_wide_terrain.data(),
                    g_wide_frame.size() * sizeof(uint32_t));
        rebuilt = true;
    }

    if (!g_wide_tex || g_wide_w != mw || g_wide_h != mh) {
        if (g_wide_tex) SDL_DestroyTexture(g_wide_tex);
        // STATIC, not STREAMING.
        //
        // A streaming texture is internally double-buffered: SDL_UpdateTexture
        // with a rect writes one buffer, the next frame presents the other, and
        // everything outside the updated rect is whatever that buffer last held.
        // With partial updates that renders the map as vertical bands -- the
        // uploaded rectangles in terrain, everything else black -- which is
        // exactly what shipped. STATIC is the access mode for a texture updated
        // by rect and keeps the untouched pixels.
        g_wide_tex = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888,
                                       SDL_TEXTUREACCESS_STATIC, mw, mh);
        g_wide_w = mw; g_wide_h = mh;
        if (!g_wide_tex) return;
        SDL_SetTextureBlendMode(g_wide_tex, SDL_BLENDMODE_NONE);
        rebuilt = true;
    }

    // Only the camera rectangle and the entities move, so only those are
    // restored from the base, recomposited and uploaded. Last frame's rectangles
    // are restored too, or a unit would smear a trail across the map.
    struct Rect { int x, y, w, h; };
    static std::vector<Rect> prev_dirty;
    std::vector<Rect> dirty;
    const int kPad = 64;                    // covers the learned-sprite patch
    int dcx = 0, dcy = 0;
    if (lb_field_camera(&dcx, &dcy))
        dirty.push_back({dcx - 2, dcy - 2, 256 + 4, 192 + 4});
    int ow = 0, oc = 0, ex = 0, ey = 0;
    for (int i = 0; i < 64 && lb_field_entity_at(i, &ow, &oc, &ex, &ey); ++i)
        dirty.push_back({ex - kPad / 2, ey - kPad / 2, kPad, kPad});

    auto clamp_rect = [&](Rect r) {
        if (r.x < 0) { r.w += r.x; r.x = 0; }
        if (r.y < 0) { r.h += r.y; r.y = 0; }
        if (r.x + r.w > mw) r.w = mw - r.x;
        if (r.y + r.h > mh) r.h = mh - r.y;
        return r;
    };
    if (!rebuilt) {
        for (Rect r : prev_dirty) {
            r = clamp_rect(r);
            for (int y = 0; y < r.h; ++y)
                std::memcpy(&g_wide_frame[(size_t)(r.y + y) * mw + r.x],
                            &g_wide_terrain[(size_t)(r.y + y) * mw + r.x],
                            (size_t)r.w * sizeof(uint32_t));
        }
    }
    lb_field_composite_guest(&g_field_info, g_wide_frame.data());

    // A full refresh every half second regardless. Partial texture updates are
    // backend-dependent, and the last attempt shipped a map drawn as vertical
    // bands because one backend did not keep the untouched pixels. A periodic
    // full upload costs little at this rate and means a backend that behaves
    // differently degrades to a visible seam for a few frames rather than to an
    // unusable picture.
    static int full_refresh = 0;
    if (--full_refresh <= 0) {
        full_refresh = 30;
        rebuilt = true;
    }

    if (rebuilt) {
        SDL_UpdateTexture(g_wide_tex, nullptr, g_wide_frame.data(),
                          mw * (int)sizeof(uint32_t));
    } else {
        for (Rect r : prev_dirty) dirty.push_back(r);
        for (Rect r : dirty) {
            r = clamp_rect(r);
            if (r.w <= 0 || r.h <= 0) continue;
            const SDL_Rect sr{r.x, r.y, r.w, r.h};
            SDL_UpdateTexture(g_wide_tex, &sr,
                              &g_wide_frame[(size_t)r.y * mw + r.x],
                              mw * (int)sizeof(uint32_t));
        }
    }
    prev_dirty.clear();
    for (Rect r : dirty) prev_dirty.push_back(r);

    // Keep the map's aspect -- never stretch -- but choose WHICH axis binds.
    //
    // Fitting the whole map inside the window (the smaller scale) letterboxes,
    // and the battlefield is 1536x1008, about 3:2. In a 21:9 window that leaves
    // very wide pillars, and those are the black bars at issue. The goal is
    // the whole battlefield OR AS MUCH OF IT AS FITS SCALEWISE, which is the
    // larger scale: cover the window and crop the overflow. There
    // are no bars because the picture is always at least as large as the window.
    //
    // The camera-follow below already clamps whichever axis overflows, so the
    // crop tracks what the player is looking at rather than the map's centre.
    const ImGuiViewport* vp = ImGui::GetMainViewport();

    // The scale comes from a VIEW REGION, not from the whole map.
    //
    // Deriving it from the map meant the picture was always exactly as big as
    // the window, so there was nothing to scroll: at a 1600x885 window against a
    // 1536x1008 map the cover scale is 1.04 and the map fills horizontally to
    // within four percent. The camera moved, the units moved, and the map could
    // not -- which is precisely the fault: a static picture of the map with the
    // unit layer panning over it. It was not a bug in the panning code; there
    // was no room to pan.
    //
    // `zoom` is now how many DS SCREENS WIDE the player sees. At 3 the view is
    // 768x576 map pixels -- three times the field of view the cartridge gives,
    // still far smaller than the 1536x1008 map, so both axes have room to move
    // and the view tracks the camera the way a scrolling RTS view should.
    // LB_WIDE_SPAN and LB_WIDE_FIT, beside the LB_WIDE_FIELD that turns this
    // whole path on. These were Settings fields with no widget and no accessor,
    // which made them look like options in settings.json while being reachable
    // only by hand-editing it; env vars say plainly that they belong to a
    // diagnostic.
    static float span = -1.0f;
    static bool fit = false;
    if (span < 0.0f) {
        const char* sv = std::getenv("LB_WIDE_SPAN");
        span = sv ? (float)std::atof(sv) : 3.0f;
        if (span < 0.25f || span > 8.0f) span = 3.0f;
        fit = std::getenv("LB_WIDE_FIT") != nullptr;
    }
    const float view_w = 256.0f * span, view_h = 192.0f * span;
    const float kx = vp->WorkSize.x / view_w, ky = vp->WorkSize.y / view_h;
    float k = !fit ? (kx > ky ? kx : ky) : (kx < ky ? kx : ky);

    // Never smaller than covering the whole map, or a large span would shrink
    // the picture below the window and put the black bars back.
    const float k_cover_map = (vp->WorkSize.x / (float)mw > vp->WorkSize.y / (float)mh)
                                  ? vp->WorkSize.x / (float)mw
                                  : vp->WorkSize.y / (float)mh;
    if (!fit && k < k_cover_map) k = k_cover_map;
    const float w = mw * k, h = mh * k;
    int camx = 0, camy = 0;
    const bool have_cam = lb_field_camera(&camx, &camy);
    float cxp = vp->WorkPos.x + (vp->WorkSize.x - w) * 0.5f;
    float cyp = vp->WorkPos.y + (vp->WorkSize.y - h) * 0.5f;
    if (have_cam && w > vp->WorkSize.x) {
        cxp = vp->WorkPos.x + vp->WorkSize.x * 0.5f - (camx + 128) * k;
        const float lo = vp->WorkPos.x + vp->WorkSize.x - w, hi = vp->WorkPos.x;
        if (cxp < lo) cxp = lo;
        if (cxp > hi) cxp = hi;
    }
    if (have_cam && h > vp->WorkSize.y) {
        cyp = vp->WorkPos.y + vp->WorkSize.y * 0.5f - (camy + 96) * k;
        const float lo = vp->WorkPos.y + vp->WorkSize.y - h, hi = vp->WorkPos.y;
        if (cyp < lo) cyp = lo;
        if (cyp > hi) cyp = hi;
    }
    const ImVec2 p0(cxp, cyp);

    // What the window actually covers, in map pixels. The minimap's camera
    // square should match the window's aspect and what it covers, and
    // the cartridge's own indicator cannot: it is drawn for a 256x192 view, so
    // in an ultrawide window showing most of the battlefield it reports a small
    // box in the middle of ground the player can already see.
    g_view_x0 = (vp->WorkPos.x - p0.x) / k;
    g_view_y0 = (vp->WorkPos.y - p0.y) / k;
    g_view_x1 = g_view_x0 + vp->WorkSize.x / k;
    g_view_y1 = g_view_y0 + vp->WorkSize.y / k;
    if (g_view_x0 < 0.0f) g_view_x0 = 0.0f;
    if (g_view_y0 < 0.0f) g_view_y0 = 0.0f;
    if (g_view_x1 > (float)mw) g_view_x1 = (float)mw;
    if (g_view_y1 > (float)mh) g_view_y1 = (float)mh;
    g_view_valid = true;

    ImDrawList* bg = ImGui::GetBackgroundDrawList();
    bg->AddRectFilled(vp->WorkPos,
                      ImVec2(vp->WorkPos.x + vp->WorkSize.x,
                             vp->WorkPos.y + vp->WorkSize.y),
                      IM_COL32(16, 16, 20, 255));
    bg->AddImage((ImTextureID)(intptr_t)g_wide_tex, p0,
                 ImVec2(p0.x + w, p0.y + h));
}

// LB_MAPDUMP, LIFTED OUT OF THE BATTLEFIELD PANEL (docs/291).
//
// This dump used to live inside draw_battlefield, after its own AddRect, which
// made it need the panel OPEN -- and opening the panel makes ImGui take the
// mouse, so lb_overlay_wants_mouse() suppresses guest touch delivery and the
// harness route never reaches a battle. Measured: with LB_FIELDPANEL=1 the run
// produced zero dumps of any kind and logged `map=0x0px geom=0` with
// `peak 0/2048 polygons`. The audit needed a battle, reaching a battle needed
// the panel shut, and the dump needed it open.
//
// Nothing here actually wanted ImGui. mw/mh come from lb_field_size, the view
// rect from lb_field_camera_rect and lb_overlay_field_rect, and the pixels from
// lb_field_render -- all plain calls. So it runs per frame from
// lb_overlay_draw instead, with the panel shut and the route intact, and
// tools/lb_bandaudit.py can pair lb_map with lb_comp and lb_layers again.
//
// COST WHEN OFF IS ONE getenv, CACHED, AND ONE INTEGER COMPARE. The expensive
// parts -- lb_field_locate scanning main RAM, and lb_field_render decoding the
// whole level -- happen only on a frame that is actually dumping, which is one
// frame in LB_MAPDUMP.
// PHASE 2 OF docs/325: THE FIELD'S BASE LAYER, DRAWN FROM THE LEVEL GRID.
//
// Phase 1 measured the cost and it is 1.256 ms for the WHOLE map per frame, so
// there is no caching to design and this can simply run.
//
// STAGED DELIBERATELY. This supplies the compositor's BASE pixel -- what it
// would otherwise take from the palette backdrop -- and does NOT yet suppress
// BG1. Inside the guest's own 256 columns BG1 still draws over it, so the
// native picture is untouched and only the bands change. That makes the first
// step verifiable against the current build by screenshot: identical in the
// middle, real terrain at the sides. Suppressing BG1 is the next step, once
// this one is seen to be right.
//
// LB_HOSTTERRAIN=1. Off by default: it is a render path change.
bool g_ht_ready = false;
// Set when the shroud applied to the host field came from the located map
// record, which is the precondition for letting lb_widemap stop
// reconstructing fog for the band columns.
bool g_ht_fogged = false;
int g_ht_w = 0, g_ht_h = 0, g_ht_cx = 0, g_ht_cy = 0;
unsigned g_ht_band_seen = 0;      // band pixels where the host had terrain
unsigned g_ht_band_kept = 0;      // ...and the final pixel still was it
int g_ht_note_row = -1;           // which output row those two describe
unsigned g_ht_native_seen = 0;    // same inside the guest's own 256 columns
unsigned g_ht_native_kept = 0;
unsigned g_ht_calls = 0, g_ht_hits = 0;
unsigned g_ht_rej_notready = 0, g_ht_rej_range = 0;
int g_ht_first_dy = 0;   // dy of the first row asked for that was off the map

extern "C" int lb_hostterrain_prepare(void) {
    static int on = -1;
    if (on < 0) {
        // OFF BY DEFAULT since 2026-09-20. It was on from docs/325 phase 2,
        // "verified by a composited frame with terrain continuous through both
        // bands and no shroud wall at the native boundary" -- and that
        // verification was on a level where lb_field_locate SUCCEEDED. On
        // another level locate failed until 5263b07b, so this path had never
        // actually run there, and the day it did a screenshot showed a
        // battlefield that is 96% shroud hatch at 10.6 FPS with the crystal
        // fields tiled wrong. docs/334.
        //
        // THREE SEPARATE FAULTS, ALL DOWNSTREAM OF THIS SWITCH:
        //
        //   * the shroud. 9af03fa2 sized the mask from the map instead of a
        //     constant 64x63, which is correct, and it means the game's own
        //     record -- 8,856 of 9,216 cells hidden -- is applied to the whole
        //     map for the first time. Faithful, and a grey wall.
        //   * the metatiles. 5263b07b relocated the tables by pointer chain
        //     (split at 0214B9D0+2, secondary at map+0x33C). A wrong split
        //     resolves every index above it to the wrong entry, which draws as
        //     one tile repeated across a region -- the crystal fields.
        //   * the cost. A whole-map render and shroud pass, measured at
        //     2.587 ms/frame whole-map and 0.430 ms clipped on that route.
        //
        // And it buys almost nothing even when it works: measured contributing
        // ONE band pixel in 672 on the middle output row, because lb_widemap's
        // band synthesis overdraws it. The port was paying for two terrain
        // renderers and showing one.
        //
        // LB_HOSTTERRAIN=1 turns it back on for whoever fixes the above.
        const char* v = std::getenv("LB_HOSTTERRAIN");
        on = (v && v[0] == '1') ? 1 : 0;
    }
    g_ht_ready = false;
    if (!on) return 0;
    if (!g_field_located) {
        // RATE-LIMITED, and the first version of this was not: lb_field_locate
        // copies and scans 4 MB of main RAM, and it FAILS on every frame the
        // player is not in a battle. Retrying per frame measured **29.3 fps
        // against 57** -- the whole cost of enabling this was paid in menus,
        // where it cannot even do anything. The sibling panel above carries
        // the same rate limit and the same warning; I read it after writing
        // the bug.
        static int retry = 0;
        if (--retry > 0) return 0;
        retry = 90;
        g_field_located = lb_field_locate(&g_field_info);
        if (!g_field_located) return 0;
        // Cache the chain for lb_field_map_chain(), which lb_widemap_fill
        // consults from the vblank hook where the map pointer reads 0.
        g_chain_map = g_field_info.map_obj;
        g_chain_w = g_field_info.grid_w;
        g_chain_h = g_field_info.grid_h;
    }
    lb_field_size(&g_field_info, &g_ht_w, &g_ht_h);
    if (g_ht_w <= 0 || g_ht_h <= 0) { g_field_located = false; return 0; }
    // The camera the same way the map dump refreshes it: the game's own state
    // (docs/174), which keeps working over unexplored ground where terrain
    // matching has nothing to match.
    int cam_dummy = 0;
    (void)(lb_field_camera(&cam_dummy, &cam_dummy) ||
           lb_field_track_camera(&g_field_info));
    g_field_px.resize((size_t)g_ht_w * (size_t)g_ht_h);

    // ONLY THE WINDOW THE COMPOSITOR SAMPLES.
    //
    // lb_hostterrain_row maps surface x to `g_ht_cx + (x - extra)`, so nothing
    // outside the camera rect plus the bands is ever read. Rendering and
    // shrouding the whole 1536x1024 map every frame -- which is what this did
    // -- is 1.57M pixel writes for the render, up to 1.5M more for the shroud,
    // and 4,096 fog-cell reads, nearly all of it thrown away.
    //
    // docs/325 phase 1 called the visible-rect design unnecessary on a 1.256 ms
    // measurement of the render ALONE at a 512x192 guest. Making locate succeed
    // turned this path on for that level for the first time, and it
    // measured 26.9 fps. One generous margin of a metatile each side covers the
    // half-open edges and any sub-tile scroll.
    {
        int sw = (int)nds_gpu3d_output_width();
        int sh = (int)nds_gpu3d_output_height();
        if (sw < 256) sw = 256;
        if (sh < 192) sh = 192;
        const int extra = (sw - 256) / 2;
        const int extra_y = (sh - 192) / 2;
        int cx = 0, cy = 0;
        lb_field_camera_rect(&g_field_info, &cx, &cy);
        lb_field_set_window(cx - extra - 24, cy - extra_y - 16,
                            cx - extra + sw + 24, cy - extra_y + sh + 16);
    }
    lb_field_render(&g_field_info, g_field_px.data());

    // THE FIELD IS RENDERED FULLY REVEALED, so the shroud has to go on before
    // anyone samples it. Phase 2 shipped this path without it: the host terrain
    // supplies the compositor's base pixel for the band columns, so every band
    // pixel was showing unexplored ground. In the native columns the guest's own
    // BG1/BG2 overdraw it and the omission is invisible, which is why a frame
    // that looked correct was not -- the bands were the only place it showed,
    // and there it reads as terrain the player has not earned.
    //
    // Applying it over the WHOLE map, not just the bands, is deliberate: the
    // native columns are overdrawn by the guest anyway, so there is nothing to
    // gain from masking the work and a seam to lose if the mask is off by a
    // pixel.
    //
    // Source is the located map record (docs/247) via lb_field's shroud, not
    // the minimap readback -- see refresh_from_record in lb_field.cpp.
    lb_field_refresh_shroud(&g_field_info);
    lb_field_apply_shroud(&g_field_info, g_field_px.data());
    g_ht_fogged = lb_field_shroud_from_record() != 0;

    // LB_FIELDDUMP=1 writes the host field ITSELF, once, after the shroud has
    // been applied to it.
    //
    // This separates two things a composited frame cannot: "the shroud never
    // went on" and "the shroud went on and the compositor did not use this
    // buffer". A frame showing 1536 px of revealed terrain while the record
    // reports 3619 of 4032 cells hidden is consistent with both, and counting
    // colours cannot tell them apart either -- the same trap phase 2 hit.
    {
        static int on = -1;
        if (on < 0) {
            const char* v = std::getenv("LB_FIELDDUMP");
            on = (v && v[0] && v[0] != '0') ? 1 : 0;
        }
        static int warm = 0;
        if (on && ++warm == 600) {
            if (std::FILE* f = std::fopen("lb_field_fogged.ppm", "wb")) {
                std::fprintf(f, "P6\n%d %d\n255\n", g_ht_w, g_ht_h);
                const size_t n = (size_t)g_ht_w * (size_t)g_ht_h;
                for (size_t i = 0; i < n; ++i) {
                    const uint32_t p = g_field_px[i];
                    const unsigned char rgb[3] = {
                        (unsigned char)((p >> 16) & 0xFF),
                        (unsigned char)((p >> 8) & 0xFF),
                        (unsigned char)(p & 0xFF)};
                    std::fwrite(rgb, 1, 3, f);
                }
                std::fclose(f);
                std::fprintf(stderr,
                             "[lb_fielddump] wrote lb_field_fogged.ppm "
                             "%dx%d\n", g_ht_w, g_ht_h);
                std::fflush(stderr);
            }
        }
    }

    lb_field_camera_rect(&g_field_info, &g_ht_cx, &g_ht_cy);
    lb_itcm_watch();   /* LB_ITCMWATCH=1; see lb_field.cpp */

    // The SAME fields lb_widemap's gate reads, from the MAIN thread, at the
    // same cadence. The gate reports map=00000000 while lb_field's chain reads
    // 022BD750 as a valid 64x64 map; printing both from known-different threads
    // is what tells a threading problem from a timing one.
    {
        static int on = -1;
        if (on < 0) {
            const char* v = std::getenv("LB_BANDWHY");
            on = (v && v[0] && v[0] != '0') ? 1 : 0;
        }
        if (on) {
            static unsigned n = 0;
            if ((n++ % 60u) == 0u) lb_field_gate_probe();
        }
    }

    // LB_CAMTRACE=1: one line per frame, the guest's camera beside the host's.
    //
    // WHY NOT MEASURE THE PICTURE. Consecutive-frame pixel deltas cannot decide
    // this: both the terrain and the fog are 8 px tiled patterns, so a shift by
    // a whole tile produces a BYTE-IDENTICAL region. Measured on one recording,
    // the band region held 6 to 48 distinct colours with the top four covering
    // 81-90% of it. A delta of 0.0 there means "moved by a multiple of the tile
    // period" exactly as much as it means "did not move", and reading it as the
    // latter nearly produced a fix for a bug that was never demonstrated.
    //
    // The camera numbers have no such ambiguity. If the host's rect equals the
    // guest's camera every frame, the two halves of the picture are positioned
    // identically and there is no relative shake to find, whatever the pixels
    // happen to look like.
    {
        static int on = -1;
        if (on < 0) {
            const char* v = std::getenv("LB_CAMTRACE");
            on = (v && v[0] && v[0] != '0') ? 1 : 0;
        }
        if (on) {
            static unsigned n = 0;
            int gx = 0, gy = 0;
            const int have = lb_field_camera(&gx, &gy) ? 1 : 0;
            // The band too, and the picture's own top-left in the world
            // (camera minus band): that is what the player sees move. The
            // camera alone moves through docs/373's dead zone at a map edge
            // while the picture stands still.
            const int bx = lb_shown_band_x(), by = lb_shown_band_y();
            std::fprintf(stderr,
                         "[lb_camtrace] f=%u guest=%d,%d(%d) host=%d,%d "
                         "hofs=%u vofs=%u band=%d,%d picture=%d,%d\n",
                         n++, gx, gy, have, g_ht_cx, g_ht_cy,
                         nds_io_debug_read(9, 0x04000014u, 16),
                         nds_io_debug_read(9, 0x04000016u, 16),
                         bx, by, gx - bx, gy - by);
            std::fflush(stderr);
        }
    }
    g_ht_ready = true;

    // Report the PREVIOUS frame's row and reset, so the counters are always a
    // whole row from one frame rather than a smear across several.
    // PRINT EVEN WHEN THE COUNTS ARE ZERO. The first version required a
    // non-zero count and printed nothing at all, which cannot be told apart
    // from "never ran" -- a blank readout is a question, and this project has
    // lost measurements to exactly that before.
    //
    // `calls` is here because the frame rate says this is running more than
    // once a frame: 22.4 fps against a 57 baseline is far more than the
    // 1.256 ms Phase 1 measured for one whole-map render. If calls climbs
    // faster than frames, the composite is entered more than once per frame
    // and the render needs a per-frame guard rather than a per-call one.
    static unsigned n = 0;
    static unsigned calls = 0;
    ++calls;
    if ((++n % 60u) == 0u) {
        std::fprintf(stderr,
                     "[lb_hostterrain] row %d: band %u/%u kept, native %u/%u "
                     "kept  (cam %d,%d  map %dx%d  prepares %u)\n",
                     g_ht_note_row,
                     g_ht_band_kept, g_ht_band_seen,
                     g_ht_native_kept, g_ht_native_seen,
                     g_ht_cx, g_ht_cy, g_ht_w, g_ht_h, calls);
        std::fprintf(stderr,
                     "[lb_hostterrain]   rows: %u asked, %u served, "
                     "%u not-ready, %u off-map (first dy %d)\n",
                     g_ht_calls, g_ht_hits, g_ht_rej_notready,
                     g_ht_rej_range, g_ht_first_dy);
        std::fflush(stderr);
        g_ht_calls = g_ht_hits = 0;
        g_ht_rej_notready = g_ht_rej_range = 0;
    }
    g_ht_band_seen = g_ht_band_kept = 0;
    g_ht_native_seen = g_ht_native_kept = 0;
    return 1;
}

// dx, dy are offsets from the guest window's top-left in MAP PIXELS, so the
// caller passes (x - extra, y - extra_y) and the bands come out negative or
// past the width -- which is the whole point.
//
// lb_field_render writes 0xFFRRGGBB and the compositor works in packed 6-bit
// (r | g<<8 | b<<16). The conversion back is exact: to_rgb32 builds each
// channel as (c6 << 2) | (c6 >> 4), and >> 2 recovers c6 for every c6 < 64.
// The VALIDATED map chain, as located on the main render path.
//
// lb_widemap_fill() runs in the VBLANK hook, and at that moment the pointer at
// 0x02156CB0 reads 0 -- measured, same thread, same run, while a probe at
// composite time reads 022BD750 with w=64 h=64. So the fill cannot read the
// map for itself where it is called, and every gate applied to that read fails:
// `fill ok=0 bail2=1711` over ~1800 frames, which left g_map_w at 0 and made
// band_compute() take its span/2 fallback forever -- the 4 px band alternation
// seen as shake.
//
// This hands the fill the values captured where they ARE valid. Returns 0 until
// a level is located, which is the honest answer during menus.
// CACHED SEPARATELY FROM g_field_located, which churns. That flag is cleared
// by the overlay panel's per-frame lb_field_still_valid() check and only
// restored when prepare re-locates, which is rate-limited to once every 90
// frames -- so at any given vblank it is usually false even though the map has
// been located and host terrain is drawing. Reading it here returned chain=0 on
// every sample while [lb_hostterrain] was logging happily.
//
// These are set whenever a locate SUCCEEDS and are not cleared by that churn.
// The map object address is stable for a battle; docs/247 records that it moves
// BETWEEN battles, which a fresh locate updates. Declared beside g_field_info.
extern "C" int lb_field_map_chain(uint32_t* map, int* w, int* h) {
    if (!g_chain_map || g_chain_w <= 0 || g_chain_h <= 0) return 0;
    if (map) *map = g_chain_map;
    if (w) *w = g_chain_w;
    if (h) *h = g_chain_h;
    return 1;
}

extern "C" int lb_hostterrain_active(void) { return g_ht_ready ? 1 : 0; }

// True only when the host field is both ready AND carries the record-sourced
// shroud. A caller that stops drawing its own fog on the strength of this
// must not be left with no fog at all on a frame where the record did not
// validate, which is the state between battles and mid-load.
extern "C" int lb_hostterrain_fogged(void) {
    return (g_ht_ready && g_ht_fogged) ? 1 : 0;
}

// ONE FETCH PER ROW INSTEAD OF ONE CALL PER PIXEL.
//
// lb_hostterrain_pixel was called 98,304 times a frame -- every pixel, through
// a non-inlined extern "C" boundary, to do two bounds checks and one array
// read. The row is contiguous in the map buffer, so the caller can have a
// pointer and the x range once and index it directly: 450 calls a frame
// instead of 98,304.
//
// Returns 0 when this output row has no map behind it at all, in which case
// the caller leaves the whole row on the palette backdrop.
// THE COUNTERS LIVE HERE, not in lb_hostterrain_pixel, which is dead.
//
// They were written for the per-pixel API and left behind when this row API
// replaced it. For two days every log read `sampler: 0 calls, 0 hits` -- which
// says "the compositor never asks for host terrain", the exact failure this
// subsystem has had before -- while the compositor was in fact asking once per
// output row and being served. docs/330 nearly filed it as a regression.
//
// Rows, not pixels: `calls` is rows asked for, `hits` is rows served.
extern "C" int lb_hostterrain_row(int dy, const uint32_t** row,
                                  int* dx_lo, int* dx_hi) {
    ++g_ht_calls;
    if (!g_ht_ready) { ++g_ht_rej_notready; return 0; }
    if (!row || !dx_lo || !dx_hi) return 0;
    const int wy = g_ht_cy + dy;
    if (wy < 0 || wy >= g_ht_h) {
        ++g_ht_rej_range;
        if (g_ht_rej_range == 1u) g_ht_first_dy = dy;
        return 0;
    }
    ++g_ht_hits;
    *row = g_field_px.data() + (size_t)wy * (size_t)g_ht_w;
    // The x range, in the caller's dx space, for which g_ht_cx + dx is on the
    // map. Half-open: [dx_lo, dx_hi).
    *dx_lo = -g_ht_cx;
    *dx_hi = g_ht_w - g_ht_cx;
    return 1;
}

// ONE COMPOSITED FRAME, ONCE. The counters cannot answer the last question.
//
// `band 80/256 kept` is consistent with two very different worlds: the band is
// mostly unexplored and BG2 is correctly drawing shroud over the terrain, or
// something is wrongly painting over it. Only looking settles that, and every
// other route to a picture failed for reasons unrelated to this change -- the
// harness's end-of-run captures are all the "Defeated!" screen because the
// route never issues orders, and LB_DUMP_EVERY starved the frontend until the
// debug server refused input.
//
// A single frame costs one write and nothing per frame afterwards. Written
// raw as PPM beside the run's other output, which lb_exp already converts.
extern "C" void lb_hostterrain_dump_once(const uint32_t* px, int w, int h) {
    static bool done = false;
    if (done || !px || w <= 0 || h <= 0) return;
    // Wait for the field to have been up a while, so the frame is a battle in
    // progress rather than the first frame it happened to locate on.
    static int warm = 0;
    if (!g_ht_ready) return;
    if (++warm < 600) return;
    done = true;
    std::FILE* f = std::fopen("lb_hostterrain.ppm", "wb");
    if (!f) return;
    std::fprintf(f, "P6\n%d %d\n255\n", w, h);
    for (int i = 0; i < w * h; ++i) {
        const uint32_t c = px[i];
        const unsigned char rgb[3] = {
            (unsigned char)((c >> 16) & 0xFFu),
            (unsigned char)((c >> 8) & 0xFFu),
            (unsigned char)(c & 0xFFu)};
        std::fwrite(rgb, 1, 3, f);
    }
    std::fclose(f);
    std::fprintf(stderr, "[lb_hostterrain] dumped one %dx%d frame\n", w, h);
    std::fflush(stderr);
}

// DEAD SINCE THE ROW API REPLACED IT, and kept only as the readable statement
// of the mapping that lb_hostterrain_row does in bulk. Nothing calls it: the
// compositor asked per pixel -- 98,304 crossings of an extern "C" boundary per
// frame for two bounds checks and an array read -- and that was hoisted to one
// call per output row. Its counters moved with it; leaving them here is what
// made every log say `sampler: 0 calls` (docs/330).
extern "C" int lb_hostterrain_pixel(int dx, int dy, uint32_t* packed6) {
    if (!g_ht_ready) return 0;
    if (!packed6) return 0;
    const int wx = g_ht_cx + dx;
    const int wy = g_ht_cy + dy;
    if (wx < 0 || wy < 0 || wx >= g_ht_w || wy >= g_ht_h) return 0;
    const uint32_t c = g_field_px[(size_t)wy * (size_t)g_ht_w + (size_t)wx];
    *packed6 = ((c >> 18) & 0x3Fu)
             | (((c >> 10) & 0x3Fu) << 8)
             | (((c >> 2) & 0x3Fu) << 16);
    return 1;
}

// DID IT ACTUALLY REACH THE SCREEN? Counted, because screenshots would not.
//
// Six attempts to verify Phase 2 by picture failed on harness mechanics, none
// of them to do with this change: the route never issues orders, so the AI
// wins and every end-of-run capture is the "Defeated!" screen; the mid-battle
// captures only happen if the route gets far enough, which it often does not;
// and turning on the frame dumper made the frontend too slow for the harness's
// own touch delivery ("debug server refused touch: frontend busy or frozen").
//
// The question is not visual anyway. It is: does a band pixel end up carrying
// the colour the host map supplied, or does something overdraw it? That is a
// comparison, and a comparison can be counted.
//
// ONE ROW, THE MIDDLE ONE. A whole frame would need atomics -- the row body is
// fanned out across workers -- and one row is ~1,700 compares, which is
// nothing. One row is also enough: the question is whether the path works at
// all.
//
// IT WAS `y == 96`, A CONSTANT, and that is not comparable across window
// sizes. At the 1280x720 this was written against, row 96 sat in the field and
// read `band 109/384 kept`. At an 1855x988 window the same constant lands
// near the top of the picture and reads `band 0/672 kept` -- which looks like
// the subsystem failing at that size and is not evidence of it (docs/330).
// output_height/2 is in the field at every size, so two runs can be compared.
// The caller passes the row it chose so the log can say which one it was.
extern "C" void lb_hostterrain_note(int row, int in_band, uint32_t out_rgb32,
                                    uint32_t ht_rgb32) {
    g_ht_note_row = row;
    if (in_band) {
        ++g_ht_band_seen;
        if (out_rgb32 == ht_rgb32) ++g_ht_band_kept;
    } else {
        ++g_ht_native_seen;
        if (out_rgb32 == ht_rgb32) ++g_ht_native_kept;
    }
}

// PHASE 1 OF docs/325: WHAT DOES HOST-SIDE TERRAIN COST PER FRAME?
//
// The native-renderer plan turns on one number nobody has: lb_field_render
// decodes the whole level from the grid and today runs on LB_MAPDUMP frames
// only, which is one frame in 240. Per frame at 3440x1440 it is either
// affordable -- in which case the rest of the plan is wiring -- or it is not,
// and a visible-rect-plus-dirty-cache design has to come first. The plan says
// explicitly: do not design the cache before measuring.
//
// This measures the render alone, not the locate: lb_field_locate scans 4 MB
// and is a once-per-level cost that the plan never proposed paying per frame.
//
// LB_FIELDBENCH=1. Off by default and free when off: one cached getenv and an
// integer compare, on a path that already runs per frame.
void lb_field_bench_tick() {
    static int on = -1;
    if (on < 0) {
        const char* v = std::getenv("LB_FIELDBENCH");
        on = (v && v[0] == '1') ? 1 : 0;
    }
    if (!on) return;
    if (!g_field_located) {
        g_field_located = lb_field_locate(&g_field_info);
        if (!g_field_located) return;
    }
    int mw = 0, mh = 0;
    lb_field_size(&g_field_info, &mw, &mh);
    if (mw <= 0 || mh <= 0) { g_field_located = false; return; }
    g_field_px.resize((size_t)mw * (size_t)mh);

    // BOTH WINDOWS, IN THE SAME FRAME.
    //
    // Every end-to-end fps comparison today was confounded by machine load --
    // another project's processes on this box cost ~30% at one point, and
    // single-run fps swung 43-50 with no code change at all. Timing the
    // whole-map render and the clipped render back to back inside one frame
    // removes that: whatever else the machine is doing affects both equally.
    //
    // The window lb_hostterrain_prepare set for this frame is saved and
    // restored, so the "clipped" case measures exactly what the game renders.
    int sw0 = 0, sw1 = 0, sh0 = 0, sh1 = 0;
    lb_field_get_window(&sw0, &sh0, &sw1, &sh1);

    lb_field_set_window(0, 0, 0, 0);
    const auto tf0 = std::chrono::steady_clock::now();
    lb_field_render(&g_field_info, g_field_px.data());
    const auto tf1 = std::chrono::steady_clock::now();

    lb_field_set_window(sw0, sh0, sw1, sh1);
    const auto t0 = std::chrono::steady_clock::now();
    lb_field_render(&g_field_info, g_field_px.data());
    const auto t1 = std::chrono::steady_clock::now();

    static double full_acc = 0.0;
    full_acc += std::chrono::duration<double, std::milli>(tf1 - tf0).count();

    static double acc = 0.0;
    static double worst = 0.0;
    static unsigned n = 0;
    const double ms =
        std::chrono::duration<double, std::milli>(t1 - t0).count();
    acc += ms;
    if (ms > worst) worst = ms;
    if ((++n % 120u) == 0u) {
        // A 60 fps budget is 16.7 ms for EVERYTHING, so the mean matters and
        // the worst matters more -- a spike that blows the budget once every
        // two seconds is what a player sees as a stutter, and a mean hides it.
        std::fprintf(stderr,
                     "[lb_fieldbench] map %dx%d  WHOLE-MAP mean %.3f ms | "
                     "CLIPPED mean %.3f ms  worst %.3f ms  over %u frames "
                     "(60fps budget 16.7 ms/frame TOTAL)\n",
                     mw, mh, full_acc / (double)n, acc / (double)n, worst, n);
        std::fflush(stderr);
    }
}

void lb_map_dump_tick() {
    static int mevery = -1;
    if (mevery < 0) {
        const char* v = std::getenv("LB_MAPDUMP");
        mevery = v ? std::atoi(v) : 0;
        if (mevery == 1) mevery = 240;
    }
    if (mevery <= 0) return;

    // The SHARED counter, so lb_map pairs with lb_comp and lb_layers by frame.
    const int f = (int)lb_dump_frame_get();
    static int last_dumped = -1;
    if (f == last_dumped || (f % mevery) != 0) return;

    // Locating scans main RAM, so it is attempted only on a dump frame and
    // only while still unlocated -- the same once-per-level cost the panel
    // pays, not a per-frame one.
    if (!g_field_located) {
        g_field_located = lb_field_locate(&g_field_info);
        if (!g_field_located) return;
    }
    int mw = 0, mh = 0;
    lb_field_size(&g_field_info, &mw, &mh);
    if (mw <= 0 || mh <= 0) { g_field_located = false; return; }

    // Refresh the camera the same way the panel does. The camera comes from
    // the game's own state (docs/174), so this keeps working over unexplored
    // ground where terrain matching has nothing to match.
    int cam_dummy = 0;
    (void)(lb_field_camera(&cam_dummy, &cam_dummy) ||
           lb_field_track_camera(&g_field_info));

    g_field_px.resize((size_t)mw * (size_t)mh);
    lb_field_render(&g_field_info, g_field_px.data());

    int cx = 0, cy = 0;
    lb_field_camera_rect(&g_field_info, &cx, &cy);
    int vw = 256, vh = 192, dummy = 0;
    if (!lb_overlay_field_rect(&dummy, &dummy, &dummy, &dummy, &vw, &vh)) {
        vw = 256;
        vh = 192;
    }

    last_dumped = f;
    const char* dir = std::getenv("LB_DUMP_ADAPTIVE");
    char path[300];
    std::snprintf(path, sizeof path, "%s%slb_map-%dx%d-%d.ppm",
                  dir ? dir : ".", dir ? "/" : "", mw, mh, f);
    if (std::FILE* mf = std::fopen(path, "wb")) {
        std::fprintf(mf, "P6\n%d %d\n255\n", mw, mh);
        std::vector<uint8_t> row((size_t)mw * 3u);
        for (int y = 0; y < mh; ++y) {
            for (int x = 0; x < mw; ++x) {
                const uint32_t v = g_field_px[(size_t)y * mw + x];
                row[(size_t)x * 3u + 0u] = (uint8_t)(v >> 16);
                row[(size_t)x * 3u + 1u] = (uint8_t)(v >> 8);
                row[(size_t)x * 3u + 2u] = (uint8_t)v;
            }
            std::fwrite(row.data(), 1, row.size(), mf);
        }
        std::fclose(mf);
    }
    std::snprintf(path, sizeof path, "%s%slb_map-%dx%d-%d.txt",
                  dir ? dir : ".", dir ? "/" : "", mw, mh, f);
    if (std::FILE* tf = std::fopen(path, "w")) {
        std::fprintf(tf, "cx %d\ncy %d\nvw %d\nvh %d\nmw %d\nmh %d\n",
                     cx, cy, vw, vh, mw, mh);
        std::fclose(tf);
    }
    std::fprintf(stderr,
                 "[lb_mapdump] frame %d: map %dx%d, surface %dx%d at "
                 "map (%d,%d)\n", f, mw, mh, vw, vh, cx, cy);
    std::fflush(stderr);
}

void draw_battlefield(SDL_Renderer* renderer) {
    if (!g_field_visible || !renderer) return;

    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowSize(ImVec2(vp->WorkSize.x * 0.6f, vp->WorkSize.y * 0.6f),
                             ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Battlefield", &g_field_visible)) { ImGui::End(); return; }
    keep_on_screen();

    if (!g_field_located) {
        ImGui::TextDisabled("Locating the level grid...");
        if (ImGui::Button("Locate now") || ImGui::GetFrameCount() % 120 == 0)
            g_field_located = lb_field_locate(&g_field_info);
        ImGui::TextDisabled("This runs once per level.");
        ImGui::End();
        return;
    }

    // The located cell goes stale the moment the player scrolls, so the camera
    // box is re-matched each frame.
    //
    // Tracking CAN legitimately fail, and dropping back to a full re-locate on
    // every such frame would be ruinous -- lb_field_locate() scans main RAM.
    // The failure is not a bug in the matcher: terrain matching has nothing to
    // match against when the view is over unexplored ground, because the shroud
    // replaces the level's own tiles. So the box is kept and flagged stale
    // rather than thrown away.
    // The camera comes from the game's own state now (docs/174), so this no
    // longer depends on terrain matching and keeps working over unexplored
    // ground. The terrain tracker is kept only to refresh the located cell for
    // the fallback path.
    int cam_dummy = 0;
    const bool tracked = lb_field_camera(&cam_dummy, &cam_dummy) ||
                         lb_field_track_camera(&g_field_info);

    int mw = 0, mh = 0;
    lb_field_size(&g_field_info, &mw, &mh);
    if (mw <= 0 || mh <= 0) { g_field_located = false; ImGui::End(); return; }

    if (!g_field_tex || g_field_tex_w != mw || g_field_tex_h != mh) {
        if (g_field_tex) SDL_DestroyTexture(g_field_tex);
        g_field_tex = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888,
                                        SDL_TEXTUREACCESS_STREAMING, mw, mh);
        g_field_tex_w = mw; g_field_tex_h = mh;
        if (!g_field_tex) { ImGui::End(); return; }
        SDL_SetTextureBlendMode(g_field_tex, SDL_BLENDMODE_NONE);
        g_field_redraw = 0;                 // a new texture holds nothing yet
    }

    // NOT EVERY FRAME. This decodes the WHOLE level out of VRAM and uploads it:
    // on the Free Play map that is 1536x1024 pixels, 1.5M of them, and doing it
    // sixty times a second cost five frames per second whenever the panel was
    // open -- measured, 44.9 -> 39.95. It is an overview of terrain that
    // changes when a building goes up or the shroud lifts, so twice a second
    // is more than the picture can actually show. The camera box below is
    // drawn every frame, and that is the part that has to track.
    if (--g_field_redraw <= 0) {
        g_field_redraw = 30;
        g_field_px.resize((size_t)mw * (size_t)mh);
        lb_field_render(&g_field_info, g_field_px.data());
        SDL_UpdateTexture(g_field_tex, nullptr, g_field_px.data(),
                          mw * (int)sizeof(uint32_t));
    }

    ImGui::Text("%d x %d px  (%d x %d metatiles)", mw, mh,
                g_field_info.grid_w, g_field_info.grid_h);
    ImGui::SameLine();
    if (ImGui::SmallButton("Re-locate")) {
        g_field_located = false;
        g_field_redraw = 0;                 // and decode it again immediately
    }
    if (!tracked) {
        ImGui::SameLine();
        ImGui::TextDisabled("(camera box stale: view is over unmatched ground)");
    }

    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float sx = avail.x / (float)mw, sy = avail.y / (float)mh;
    const float sc = sx < sy ? sx : sy;
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    ImGui::Image((ImTextureID)(intptr_t)g_field_tex,
                 ImVec2((float)mw * sc, (float)mh * sc));

    ImDrawList* dl = ImGui::GetWindowDrawList();

    // The camera rectangle, in map pixels. The guest viewport is the adaptive
    // width by the DS height, so a widened window really does cover more map
    // and the box grows with it -- which is the point of drawing it from the
    // located camera rather than from a fixed-size box.
    int cx = 0, cy = 0;
    lb_field_camera_rect(&g_field_info, &cx, &cy);
    int vw = 256, vh = 192, dummy = 0;
    if (!lb_overlay_field_rect(&dummy, &dummy, &dummy, &dummy, &vw, &vh)) {
        vw = 256;
        vh = 192;
    }
    dl->AddRect(ImVec2(origin.x + cx * sc, origin.y + cy * sc),
                ImVec2(origin.x + (cx + vw) * sc, origin.y + (cy + vh) * sc),
                IM_COL32(255, 255, 255, 230), 0.0f, 0, 2.0f);

    // The LB_MAPDUMP block that used to sit here is now
    // lb_map_dump_tick(), called per frame from lb_overlay_draw. It
    // needed this panel OPEN, and an open panel takes the mouse, so the
    // harness route could never reach a battle to dump one. docs/291.

    // Live entities. lb_field_entity_at() reports positions in the
    // simulation's world space; docs/169 measured the constant offset between
    // that and the level array's frame.
    int owner = 0, cat = 0, ex = 0, ey = 0;
    for (int i = 0; lb_field_entity_at(i, &owner, &cat, &ex, &ey); ++i) {
        static const ImU32 col[4] = {IM_COL32(255, 70, 70, 255),
                                     IM_COL32(70, 160, 255, 255),
                                     IM_COL32(80, 220, 80, 255),
                                     IM_COL32(240, 220, 60, 255)};
        const float r = (cat >= 7 ? 7.0f : 4.0f) * (sc < 1.0f ? 1.0f : sc);
        const ImVec2 c(origin.x + ex * sc, origin.y + ey * sc);
        dl->AddRect(ImVec2(c.x - r, c.y - r), ImVec2(c.x + r, c.y + r),
                    col[owner & 3], 0.0f, 0, 2.0f);
    }
    ImGui::End();
}

// ---- docs/396: THE MENU, laid out as Ship of Harkinian's ------------------
//
// One floating window of ten tabs became SoH's modern menu (soh/SohGui/
// Menu.cpp, Menu::DrawElement): the whole window dimmed behind it, a block
// centred in it (90% of a large window, never wider than 16:9), a header row
// of categories with Quit, Reset and Close at its right, a white rule, a
// sidebar of the selected category's sections, a second rule, and the
// selected section's controls. Esc or F1 opens and closes it, as before;
// Ctrl+R resets the game, as SoH's does.
//
// The sections are the old tabs' own drawing functions, unchanged: in menu
// mode tab_begin() answers "is this the section on show" instead of drawing
// a tab, and tab_end() closes nothing. LB_PANEL_TAB still names one (a tab's
// label, as before).
struct MenuSection { const char* label; const char* id; void (*draw)(); };
struct MenuHeader { const char* label; std::vector<MenuSection> sections; };

void section_windows() {
    if (!tab_begin("Windows")) return;
    ImGui::Checkbox("Show the top screen overlay", &g_top_visible);
        badge(WIRED);   // g_top_visible gates draw_top_screen
    // SG-0072: the panel as its own OS window.
    ImGui::Checkbox("Top Screen in its own window", &g_set.top_own_window);
    badge(WIRED);
    if (g_set.top_own_window) g_top_env_off = false;
    help("Moves the Top Screen panel out of the game window into a window of\n"
         "its own, so you can drag it to another monitor or beside the game\n"
         "and keep the battlefield clear. Clicks work as on the panel (cancel\n"
         "queue, unload, minimap). Resize it freely: the picture keeps its\n"
         "shape. Closing that window puts the panel back. Enhanced only.");
    // SG-0147: that window at a size of the player's choosing.
    {
        ImGui::BeginDisabled(!g_set.top_own_window);
        ImGui::Checkbox("Fixed Top Screen Window Size", &g_set.top_win_fixed);
        help("Keeps the Top Screen window at the size chosen here, and stops\n"
             "it being resized by dragging its edges. Off, it resizes freely.");
        ImGui::BeginDisabled(!g_set.top_win_fixed);
        static const int kTopSizes[][2] = {{256, 192}, {512, 384}, {768, 576}, {1024, 768}};
        char cur[32];
        std::snprintf(cur, sizeof cur, "%d x %d", g_set.top_win_w, g_set.top_win_h);
        ImGui::SetNextItemWidth(160.0f * g_ui_scale);
        if (ImGui::BeginCombo("Preset##topwin", cur)) {
            for (int i = 0; i < 4; ++i) {
                char item[48];
                std::snprintf(item, sizeof item, "%d x %d (DS x%d)", kTopSizes[i][0], kTopSizes[i][1], i + 1);
                if (ImGui::Selectable(item, kTopSizes[i][0] == g_set.top_win_w &&
                                                kTopSizes[i][1] == g_set.top_win_h)) {
                    g_set.top_win_w = kTopSizes[i][0];
                    g_set.top_win_h = kTopSizes[i][1];
                }
            }
            ImGui::EndCombo();
        }
        static int tw = 0, th = 0;
        if (tw == 0) { tw = g_set.top_win_w; th = g_set.top_win_h; }
        ImGui::SetNextItemWidth(90.0f * g_ui_scale);
        ImGui::InputInt("##topw", &tw, 0, 0);
        ImGui::SameLine();
        ImGui::TextUnformatted("x");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(90.0f * g_ui_scale);
        ImGui::InputInt("##toph", &th, 0, 0);
        ImGui::SameLine();
        if (ImGui::Button("Use Custom Size##topwin")) {
            g_set.top_win_w = std::clamp(tw, 128, 7680);
            g_set.top_win_h = std::clamp(th, 96, 4320);
            tw = g_set.top_win_w;
            th = g_set.top_win_h;
        }
        help("Any width and height, at least 128 x 96. The picture keeps its\n"
             "shape inside it.");
        ImGui::EndDisabled();
        ImGui::EndDisabled();
        badge(WIRED);
    }
        // THE "WIDE FIELD" VIEWER NO LONGER HAS A CONTROL HERE.
        //
        // Two rules settle it: adaptive window size is ONE toggle, and no
        // ImGui setting or button remains unwired or incomplete. This was
        // three more toggles for the same wish -- a
        // whole-map view drawn by the port, plus "fill the window (crop)" and
        // "view width (DS screens)" to shape it -- and it carried its own
        // label saying NOT PLAYABLE, because clicks landed in the wrong place,
        // the in-field HUD stayed at native screen positions, scrolling slid
        // units across a fixed picture, and it cost ~1.5M pixel writes and a
        // 6 MB upload per frame.
        //
        // Enhanced now delivers what it was reaching for and delivers it
        // properly: the field is rendered at the window's own size, so the
        // terrain, fog, units, effects and HUD all extend to the real edges,
        // clicks map through the same rect the picture is drawn into, and the
        // HUD anchors to the window's own corners (docs/212, docs/215). A
        // second, worse route to the same place is not a setting.
        //
        // The code is still there and still reachable with LB_WIDE_FIELD=1,
        // because it is the only thing that draws the WHOLE level at once and
        // that is useful when investigating the map. It is a diagnostic now,
        // not an option, which is why it is behind a variable and not a box.
        // LB_FIELDPANEL=1 opens it at startup, so the panel can be exercised
        // headlessly. It only executes when it is DRAWN, so a run that never
        // opens it is no evidence at all about whether it works -- which is
        // how "map viewer doesn't fetch properly" went unnoticed.
        ImGui::Checkbox("Show the whole battlefield (panel)", &g_field_visible);
        badge(WIRED);   // g_field_visible gates draw_battlefield
        help("Shows the whole level in a panel. The white box is what the\n"
             "game window shows.");
    tab_end();
}

// ── docs/404: THE BALANCE MENU ─────────────────────────────────────────────
//
// Every unit's and building's values, by faction, read from the game's own
// blueprints and edited in place (lb_balance.cpp's top layer, over the pack
// and Same-builders); their attacks' damage; and the packs and files. A value
// the player set is drawn yellow, and a right-click puts the one beneath it
// back. Online the cells are locked: both machines must run one rule set.
const char* const kBalFactions[7] = {"King", "Wizard", "Pirate", "Imperial",
                                     "Earth", "Alien", "Neutral and story"};
const char* const kBalCategory[20] = {
    "Hero", "Builder", "Melee", "Ranged", "Mounted", "Transport", "Special",
    "Base", "Mill", "Mine", "Farm", "Barracks", "Vehicle Center", "Tower",
    "Tower 2", "Tower 3", "Shipyard", "Bridge", "Gate", "Wall"};
// Short column labels, in lb_balance.cpp's field order, and what each means.
const char* const kBalUnitCols[10] = {"Cost", "Build", "Health", "Mana",
                                      "Speed", "Melee", "Spread", "Interval",
                                      "Range", "Yield"};
const char* const kBalUnitTips[10] = {
    "Bricks to build it.",
    "Build time (higher is slower).",
    "Hit points.",
    "A hero's mana.",
    "Tiles per second, or the Entities Editor's number with \"Speed as stored value\".",
    "Melee damage, the low end.",
    "Melee damage spread: max damage is damage + spread.",
    "Ticks between attacks (30 a second).",
    // BR-0009: the reach test (FUN_020519D4) and its peers read range only on
    // the ranged branch; a unit with no projectile (+0x66 = 0xFFFF) never
    // reads it. FunLite raises the minikit specials' ranges (Dwarf, Troll,
    // their kings, Ninja) without a projectile, so the change does nothing.
    "Attack range. Only used by units with a projectile; melee units\n"
    "ignore it. Set a projectile in Traits to make it count.",
    "Mine: bricks it pays out. Builder: bricks per tree chop (0 = the game's 75; "
    "Mill bonus and Double LEGO Bricks still apply). Other units: unused."};
int g_bal_faction = 0;
int g_bal_filter = 0;   // 0 all, 1 units, 2 buildings
bool g_bal_speed_raw = false;   // docs/425 item 3: Speed as the stored value
char g_bal_path[512] = "balance.json";
// BR-0114: the balance buttons share g_bal_path, so the Save dialog opened
// with the last file's extension ("balance.json" for an Entities.ebp). Each
// button gives the name its own extension first; a name with another
// extension of these (or none) is changed, anything else is left alone.
void bal_path_ext(const char* ext) {
    char* name = g_bal_path;
    for (char* p = g_bal_path; *p; ++p)
        if (*p == '/' || *p == '\\') name = p + 1;
    char* dot = std::strrchr(name, '.');
    if (dot) {
        static const char* const kOurs[] = {".json", ".ebp", ".txt", ".nds"};
        bool ours = false;
        for (const char* k : kOurs) ours = ours || SDL_strcasecmp(dot, k) == 0;
        if (!ours) return;
        *dot = '\0';
    }
    const size_t len = std::strlen(g_bal_path);
    if (len + std::strlen(ext) + 1 <= sizeof g_bal_path) std::strcat(g_bal_path, ext);
}
std::string g_bal_msg;
bool g_bal_msg_bad = false;

int bal_faction_of(int rec) {
    char name[48];
    if (lb_balance_record_name(rec, name, (int)sizeof name) < 2 || name[1] != '_')
        return 6;
    static const char kPrefix[6] = {'K', 'W', 'P', 'I', 'E', 'A'};
    for (int f = 0; f < 6; ++f)
        if (name[0] == kPrefix[f]) return f;
    return 6;
}

// docs/408: the bridges come in pairs, the horizontal and vertical piece of
// each size (121/122 small, 123/124 medium, 125/126 large) with the same
// values, so one row shows the pair and a change writes both. The gates
// (127/128) are never built (docs/405) and are not listed.
int bal_twin(int rec) {
    return (rec == 121 || rec == 123 || rec == 125) ? rec + 1 : -1;
}
bool bal_unlisted(int rec) {
    // And two placeholders with no values at all: 137 MarsFalvour ("REMOVE
    // THIS") and 139 SpaceCriminalShipColor (no name).
    return rec == 122 || rec == 124 || rec == 126 || rec == 127 || rec == 128 ||
           rec == 137 || rec == 139;
}
const char* bal_row_name(int rec) {
    if (rec == 121) return "Bridge (small)";
    if (rec == 123) return "Bridge (medium)";
    if (rec == 125) return "Bridge (large)";
    return lb_teams_unit_name(rec);
}
void bal_set(int rec, int field, int v) {
    lb_balance_custom_set(rec, field, v);
    const int twin = bal_twin(rec);
    if (twin >= 0) lb_balance_custom_set(twin, field, v);
}

// One editable value. Enter commits it; a right-click on a yellow one puts
// the value beneath it back.
void bal_cell(int kind, int rec, int field, bool locked) {
    const int live = lb_balance_value(rec, field);
    ImGui::PushID(rec * 32 + field);
    if (live < 0) {
        ImGui::TextDisabled("-");
        ImGui::PopID();
        return;
    }
    const int custom = lb_balance_custom_get(rec, field);
    const bool speed = std::strcmp(lb_balance_field_name(kind, field), "Speed") == 0;
    if (custom >= 0)
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.82f, 0.25f, 1.0f));
    ImGui::SetNextItemWidth(speed ? 64.0f : 58.0f);
    ImGui::BeginDisabled(locked);
    if (speed && g_bal_speed_raw) {
        int v = live;   // the Entities Editor's own number
        if (ImGui::InputInt("##v", &v, 0, 0, ImGuiInputTextFlags_EnterReturnsTrue))
            bal_set(rec, field, v < 1 ? 1 : v);
    } else if (speed) {
        float tps = (float)live * 30.0f / 4096.0f;
        if (ImGui::InputFloat("##v", &tps, 0.0f, 0.0f, "%.2f",
                              ImGuiInputTextFlags_EnterReturnsTrue)) {
            long raw = std::lround(tps * 4096.0f / 30.0f);
            if (raw < 1) raw = 1;
            bal_set(rec, field, (int)raw);
        }
    } else {
        int v = live;
        if (ImGui::InputInt("##v", &v, 0, 0, ImGuiInputTextFlags_EnterReturnsTrue)) {
            const int mx = lb_balance_field_max(kind, field);
            bal_set(rec, field, v < 0 ? 0 : (v > mx ? mx : v));
        }
    }
    ImGui::EndDisabled();
    // docs/425 item 3: a speed says both of its numbers.
    if (speed && custom < 0 && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%.2f tiles per second; stored value %d.",
                          (float)live * 30.0f / 4096.0f, live);
    if (custom >= 0) {
        ImGui::PopStyleColor();
        if (ImGui::IsItemHovered()) {
            const int b = lb_balance_base(rec, field);
            if (speed)
                ImGui::SetTooltip("Yours: %.2f tiles per second (stored %d). Original: "
                                  "%.2f (%d). Right-click to restore.",
                                  (float)live * 30.0f / 4096.0f, live,
                                  (float)b * 30.0f / 4096.0f, b);
            else
                ImGui::SetTooltip("Yours. Original: %d. Right-click to "
                                  "restore.", b);
        }
        if (!locked && ImGui::IsItemClicked(ImGuiMouseButton_Right))
            bal_set(rec, field, -1);
    }
    ImGui::PopID();
}

// docs/408: an on/off field (a projectile's flags), as a tick box.
void bal_flag(int rec, int field, bool locked) {
    const int live = lb_balance_value(rec, field);
    const int custom = lb_balance_custom_get(rec, field);
    ImGui::PushID(rec * 32 + field);
    bool on = live > 0;
    if (custom >= 0)
        ImGui::PushStyleColor(ImGuiCol_CheckMark, ImVec4(1.0f, 0.82f, 0.25f, 1.0f));
    ImGui::BeginDisabled(locked || live < 0);
    if (ImGui::Checkbox("##f", &on)) bal_set(rec, field, on ? 1 : 0);
    ImGui::EndDisabled();
    if (custom >= 0) {
        ImGui::PopStyleColor();
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Yours. Original: %s. Right-click to "
                              "restore.", lb_balance_base(rec, field) ? "on" : "off");
        if (!locked && ImGui::IsItemClicked(ImGuiMouseButton_Right))
            bal_set(rec, field, -1);
    }
    ImGui::PopID();
}

// SG-0073 (docs/470): a spell byte, Normal / Immune / Always (0, 1, 2).
void bal_tri(int rec, int field, bool locked) {
    static const char* const kTri[3] = {"Normal", "Immune", "Always"};
    const int live = lb_balance_value(rec, field);
    const int custom = lb_balance_custom_get(rec, field);
    const int cur = live >= 0 && live <= 2 ? live : 0;
    ImGui::PushID(rec * 32 + field);
    if (custom >= 0) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.82f, 0.25f, 1.0f));
    ImGui::BeginDisabled(locked || live < 0);
    ImGui::SetNextItemWidth(84.0f);
    if (ImGui::BeginCombo("##t", kTri[cur])) {
        for (int s = 0; s < 3; ++s)
            if (ImGui::Selectable(kTri[s], s == cur)) bal_set(rec, field, s);
        ImGui::EndCombo();
    }
    ImGui::EndDisabled();
    if (custom >= 0) {
        ImGui::PopStyleColor();
        if (ImGui::IsItemHovered()) {
            const int b = lb_balance_base(rec, field);
            ImGui::SetTooltip("Yours. Original: %s. Right-click to restore.", kTri[b >= 0 && b <= 2 ? b : 0]);
        }
        if (!locked && ImGui::IsItemClicked(ImGuiMouseButton_Right))
            bal_set(rec, field, -1);
    }
    ImGui::PopID();
}

// docs/481: a three-way port byte with its own value names (Trained at, Speed
// icon, Transport): 0 Automatic and two forced values. `usable` false draws it
// greyed out (Trained at for a unit no factory or shipyard lists).
void bal_pick3(int rec, int field, const char* const names[3], bool locked, bool usable) {
    const int live = lb_balance_value(rec, field);
    const int custom = lb_balance_custom_get(rec, field);
    const int cur = live >= 0 && live <= 2 ? live : 0;
    ImGui::PushID(rec * 64 + field);
    if (custom >= 0) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.82f, 0.25f, 1.0f));
    ImGui::BeginDisabled(locked || live < 0 || !usable);
    ImGui::SetNextItemWidth(118.0f);
    if (ImGui::BeginCombo("##p3", names[cur])) {
        for (int s = 0; s < 3; ++s)
            if (ImGui::Selectable(names[s], s == cur)) bal_set(rec, field, s);
        ImGui::EndCombo();
    }
    ImGui::EndDisabled();
    if (custom >= 0) {
        ImGui::PopStyleColor();
        if (ImGui::IsItemHovered()) {
            const int b = lb_balance_base(rec, field);
            ImGui::SetTooltip("Yours. Original: %s. Right-click to restore.", names[b >= 0 && b <= 2 ? b : 0]);
        }
        if (!locked && ImGui::IsItemClicked(ImGuiMouseButton_Right))
            bal_set(rec, field, -1);
    }
    ImGui::PopID();
}

// docs/482 (SG-0097): a damage bonus against structures. Stored 0 for
// Automatic, else LB_BAL_BONUS_ZERO + bonus; shown as "Auto" or a signed
// number. `stock` names what Automatic does for this unit (tooltip).
void bal_bonus(int rec, int field, bool locked, const char* stock) {
    const int live = lb_balance_value(rec, field);
    const int custom = lb_balance_custom_get(rec, field);
    const bool autom = live < 1 || live > LB_BAL_BONUS_MAX;
    ImGui::PushID(rec * 64 + field);
    if (custom >= 0) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.82f, 0.25f, 1.0f));
    ImGui::BeginDisabled(locked || live < 0);
    if (autom) {
        if (ImGui::Button("Auto##bb", ImVec2(64.0f, 0.0f))) bal_set(rec, field, LB_BAL_BONUS_ZERO);
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("Automatic: %s\nClick to set a number of your own.", stock);
    } else {
        int b = live - LB_BAL_BONUS_ZERO;
        ImGui::SetNextItemWidth(46.0f);
        if (ImGui::InputInt("##bb", &b, 0, 0, ImGuiInputTextFlags_EnterReturnsTrue)) {
            b = std::max(1 - LB_BAL_BONUS_ZERO, std::min(LB_BAL_BONUS_MAX - LB_BAL_BONUS_ZERO, b));
            bal_set(rec, field, b + LB_BAL_BONUS_ZERO);
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%+d against every building, wall, gate and bridge.\n"
                              "Automatic would be: %s\n"
                              "Right-click to restore; A sets Automatic.", b, stock);
        ImGui::SameLine(0.0f, 2.0f);
        if (ImGui::SmallButton("A##bba")) bal_set(rec, field, 0);
    }
    ImGui::EndDisabled();
    if (custom >= 0) {
        ImGui::PopStyleColor();
        if (!locked && ImGui::IsItemClicked(ImGuiMouseButton_Right)) bal_set(rec, field, -1);
    }
    ImGui::PopID();
}

// The lock and the hint, above each table.
bool bal_header(bool picks = false) {
    if (!lb_patches_blueprint_base()) {
        ImGui::TextDisabled("Values appear once the game reaches its "
                            "title screen.");
        return false;
    }
    if (const char* why = lb_balance_custom_blocked()) {
        ImGui::TextColored(ImVec4(0.95f, 0.65f, 0.3f, 1.0f), "Locked: %s.", why);
        // docs/418: online, whose numbers are in force, named by the seed
        // both machines compare.
        if (lb_balance_host_on()) {
            ImGui::TextDisabled("Using the host's balance: %s, %d value(s) "
                                "(seed %016llX)%s.",
                                lb_balance_name(lb_balance_host_slot()),
                                lb_balance_host_size(), lb_balance_host_seed(),
                                lb_balance_host_set_current() ? "" : ", being applied");
        } else {
            const int s = lb_balance_effective_slot(), b = lb_balance_effective_builders();
            ImGui::TextDisabled("Players who join get yours: %s, %d value(s) "
                                "(seed %016llX).", lb_balance_name(s),
                                lb_balance_custom_size(), lb_balance_local_seed(s, b));
        }
        return true;
    }
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextDisabled(picks ? "Pick a spell. It applies at once, even mid-battle. "
                                "Yellow = changed; right-click to restore."
                              : "Type a value and press Enter. It applies at once, "
                                "even mid-battle. Yellow = changed; right-click "
                                "to restore.");
    ImGui::PopTextWrapPos();
    return true;
}

void tab_balance_units() {
    if (!tab_begin("Balance Units")) return;
    guide("Change a unit's cost, health, damage and speed. Online, the host's "
          "balance applies.");
    static bool faction_env = false;   // LB_BAL_FACTION=0..7, a test aid
    if (!faction_env) {
        faction_env = true;
        if (const char* v = std::getenv("LB_BAL_FACTION")) g_bal_faction = std::atoi(v);
        if (std::getenv("LB_BAL_SPEED_RAW")) g_bal_speed_raw = true;   // test aid
    }
    if (bal_header()) {
        const bool locked = lb_balance_custom_blocked() != nullptr;
        ImGui::SetNextItemWidth(170.0f);
        ImGui::Combo("Faction", &g_bal_faction, kBalFactions, 7);
        ImGui::SameLine();
        const char* filters[] = {"Everything", "Units", "Buildings"};
        ImGui::SetNextItemWidth(130.0f);
        ImGui::Combo("Show", &g_bal_filter, filters, 3);
        ImGui::SameLine();
        ImGui::Checkbox("Speed as stored value", &g_bal_speed_raw);   // docs/425 item 3
        help("Shows Speed as the Entities Editor's number instead of tiles\n"
             "per second. Hover a speed to see both.");
        // The stat columns; the spell fields after them have their own
        // section (tab_balance_heroes).
        const int nf = LB_BAL_SPELL_FIELD0;
        SDL_Texture* atlas = lb_teams_hud_atlas(g_team_renderer)   /* docs/408 */;
        if (ImGui::BeginTable("balunits", nf + 3,
                              ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
                                  ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY |
                                  ImGuiTableFlags_SizingFixedFit,
                              ImVec2(0.0f, 0.0f))) {
            ImGui::TableSetupScrollFreeze(2, 1);
            ImGui::TableSetupColumn("##icon");
            ImGui::TableSetupColumn("Name");
            for (int f = 0; f < nf && f < 10; ++f)
                ImGui::TableSetupColumn(kBalUnitCols[f]);
            ImGui::TableSetupColumn("Attack");
            ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
            for (int c = 0; c < nf + 3; ++c) {
                ImGui::TableSetColumnIndex(c);
                ImGui::TableHeader(ImGui::TableGetColumnName(c));
                if (c >= 2 && c < nf + 2 && ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s", kBalUnitTips[c - 2]);
            }
            const int n = lb_balance_record_count(LB_BAL_UNITS);
            for (int rec = 0; rec < n; ++rec) {
                if (bal_faction_of(rec) != g_bal_faction) continue;
                if (bal_unlisted(rec)) continue;   // docs/408
                const int cat = lb_balance_record_category(rec);
                const bool building = cat >= 7;
                if ((g_bal_filter == 1 && building) || (g_bal_filter == 2 && !building))
                    continue;
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                float u0, v0, u1, v1;
                if (atlas && lb_teams_hud_icon_uv(rec, &u0, &v0, &u1, &v1))
                    ImGui::Image((ImTextureID)(intptr_t)atlas, ImVec2(24.0f, 24.0f),
                                 ImVec2(u0, v0), ImVec2(u1, v1));
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(bal_row_name(rec));
                ImGui::SameLine();
                ImGui::TextDisabled("%s", cat >= 0 && cat < 20 ? kBalCategory[cat] : "");
                for (int f = 0; f < nf; ++f) {
                    ImGui::TableNextColumn();
                    bal_cell(LB_BAL_UNITS, rec, f, locked);
                }
                ImGui::TableNextColumn();
                const int p = lb_balance_record_projectile(rec);
                char pname[48] = "";
                if (p >= 0) lb_balance_record_name(p, pname, (int)sizeof pname);
                ImGui::TextDisabled("%s", pname);
            }
            ImGui::EndTable();
        }
    }
    tab_end();
}

// docs/426: the Entities Editor's other unit fields, in their own section.
void tab_balance_traits() {
    if (!tab_begin("Balance Traits")) return;
    guide("Change where a unit can go, its size, its shot and its sight. Online, the "
          "host's balance applies.");
    if (bal_header()) {
        const bool locked = lb_balance_custom_blocked() != nullptr;
        SDL_Texture* atlas = lb_teams_hud_atlas(g_team_renderer);
        static const char* const kCols[] = {
            "Land", "Water", "Trees", "Bld collision", "Land<->water", "Not water-only",
            "Hitbox", "Uninteract.", "Speed: none", "Projectile", "AI priority",
            "Defogged", "Mountains", "Hotwire imm.", "EMP imm.", "ESP imm.",
            "Build effect", "Trained at", "Speed icon", "Transport",
            "Melee vs bldg", "Shot vs bldg", "Collision layer", "Repairs"};
        static const char* const kTips[] = {
            "Can walk on land.",
            "Can enter water. Ticking Land or Water also sets the next three "
            "columns, as the Entities Editor does.",
            "Can walk through trees.",
            "Collides with buildings. The editor sets 0 for units with Land and "
            "Water, else 1.",
            "Can cross between land and water. The editor sets 1 with Land and Water.",
            "The editor's BoatAntiFlag: on for everything except ships and "
            "Shipyards. Ticking Water without Land clears it.",
            "Hitbox size.",
            "Uninteractable. Unconfirmed: may do nothing.",
            "No speed, like the Entities Editor's NONE.",
            "The projectile a ranged unit fires, or Melee. Units that fire one "
            "have Melee damage 0. Spare projectiles 1-4 start as copies of the "
            "Arrow: edit one in Balance Attacks and point a unit at it.",
            "AI priority in combat.",
            "How far the unit clears the fog; FF clears the map. Units only "
            "auto-attack within this, so raise it along with Range.",
            // docs/463: the port's own per-unit capabilities.
            "Can walk over mountains and cliffs (terrain class 5), which no unit "
            "can in the stock game. Tick it with Land.",
            "The Hotwire spell cannot take it.",
            "The EMP skips it (specials, and transports with EMP Disables Transports).",
            "The ESP skips it (the ESP stuns heroes, builders and soldiers).",
            "The brick animation shown while this unit is trained: 0 automatic "
            "(its faction's), 1 human, 2 skeleton (the Wizards'), 3 alien.",
            // docs/481 (SG-0100, SG-0101, SG-0106).
            "Transports and siege/special units only. Automatic: a unit that moves "
            "only on water comes from the Shipyard, any other from the Special "
            "Factory. Special Factory / Shipyard: only that building lists it, for "
            "you and the computer. Where it comes out still follows its movement: "
            "give a Shipyard unit Water and a Special Factory unit Land.",
            "The icon over the unit while it is speed-boosted. Automatic: wheels "
            "for transports and siege/special units, legs for every other unit.",
            "Whether it may board a transport. Automatic: any unit that cannot "
            "enter water may (flyers and ships cannot). Can board / Cannot board "
            "force it either way. A transport still holds at most 4 foot, mounted "
            "and hero units and 2 siege/special units.",
            // docs/482 (SG-0097).
            "Melee damage against buildings, walls, gates and bridges, added to "
            "Melee damage (a hit never does less than 1). Automatic: the game's "
            "own table -- builders +20 against every building, heroes +15 against "
            "a Base, foot, ranged and mounted units -10 against most buildings, "
            "campaign heroes and creatures 0. A number here replaces that table "
            "for every building. Ranged units do not use it.",
            "Added to the damage of this unit's projectiles when they land on a "
            "building, wall, gate or bridge (in an explosion, scaled down with "
            "the distance like the rest of it). Automatic: nothing, as in the "
            "game. A shot whose shooter has died on the way gets no bonus.",
            // docs/488 (SG-0116).
            "Which units it bumps into and stacks with. Ground: soldiers, "
            "vehicles and buildings. Air: flyers. Bridge: bridges and gates. "
            "Units on different layers pass through each other. Automatic: "
            "the unit's own (from Bld collision and Land<->water). Where it "
            "can walk is still Land, Water and Trees.",
            // docs/494 (SG-0119).
            "Repairs damaged buildings and helps build unfinished ones, like a "
            "builder. Tap the building with it selected; no builder is needed "
            "in the selection. Foot, ranged and mounted units only (ships, "
            "vehicles and specials have no work animation). Heroes and builders "
            "always can. Balance > Spells > Soldiers Repair Buildings turns it "
            "on for every foot, ranged and mounted unit at once."};
        static const char* const kTrainedNames[3] = {"Automatic", "Special Factory", "Shipyard"};
        static const char* const kIconNames[3] = {"Automatic", "Legs", "Wheels"};
        static const char* const kBoardNames[3] = {"Automatic", "Can board", "Cannot board"};
        const int nc = 24;
        if (ImGui::BeginTable("baltraits", 2 + nc,
                              ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
                                  ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY |
                                  ImGuiTableFlags_SizingFixedFit)) {
            ImGui::TableSetupScrollFreeze(2, 1);
            ImGui::TableSetupColumn("##icon");
            ImGui::TableSetupColumn("Name");
            for (int c = 0; c < nc; ++c) ImGui::TableSetupColumn(kCols[c]);
            ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
            for (int c = 0; c < nc + 2; ++c) {
                ImGui::TableSetColumnIndex(c);
                ImGui::TableHeader(ImGui::TableGetColumnName(c));
                if (c >= 2 && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", kTips[c - 2]);
            }
            // Fields: F+0 Land, 1 Water, 2 Trees, 3 Bld collision, 4 Land<->water,
            // 5 Hitbox, 6 Uninteractable, 7 Projectile, 8 AI priority, 9 Defogged,
            // 10 Water-only.
            const int F = LB_BAL_TRAIT_FIELD0;
            const int n = lb_balance_record_count(LB_BAL_UNITS);
            for (int rec = 0; rec < n; ++rec) {
                if (bal_unlisted(rec)) continue;
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                float u0, v0, u1, v1;
                if (atlas && lb_teams_hud_icon_uv(rec, &u0, &v0, &u1, &v1))
                    ImGui::Image((ImTextureID)(intptr_t)atlas, ImVec2(24.0f, 24.0f),
                                 ImVec2(u0, v0), ImVec2(u1, v1));
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(bal_row_name(rec));
                // Land, Water: a change also sets the dependent flags, as the editor does.
                for (int k = 0; k < 2; ++k) {
                    ImGui::TableNextColumn();
                    const int was = lb_balance_custom_get(rec, F + k);
                    const int wasv = lb_balance_value(rec, F + k);
                    bal_flag(rec, F + k, locked);
                    const int now = lb_balance_custom_get(rec, F + k);
                    if (now >= 0 && (now != was) && wasv >= 0) {
                        // BR-0027: the click just stored a custom value, but
                        // lb_balance_value reads RAM, which only takes it on the
                        // next patcher tick. Read the stored value first, or
                        // ticking Water sees Water still off and writes
                        // Land<->water 0 / Bld collision 1 (no crossing).
                        const int cl = lb_balance_custom_get(rec, F);
                        const int cw = lb_balance_custom_get(rec, F + 1);
                        const bool l = (cl >= 0 ? cl : lb_balance_value(rec, F)) > 0;
                        const bool w = (cw >= 0 ? cw : lb_balance_value(rec, F + 1)) > 0;
                        bal_set(rec, F + 3, (l && w) ? 0 : 1);
                        bal_set(rec, F + 4, (l && w) ? 1 : 0);
                        // BoatAntiFlag is 0 for a water-only unit, 1 otherwise.
                        bal_set(rec, F + 10, (w && !l) ? 0 : 1);
                    }
                }
                ImGui::TableNextColumn(); bal_flag(rec, F + 2, locked);
                ImGui::TableNextColumn(); bal_flag(rec, F + 3, locked);
                ImGui::TableNextColumn(); bal_flag(rec, F + 4, locked);
                ImGui::TableNextColumn(); bal_flag(rec, F + 10, locked);
                ImGui::TableNextColumn(); bal_cell(LB_BAL_UNITS, rec, F + 5, locked);
                ImGui::TableNextColumn(); bal_flag(rec, F + 6, locked);
                ImGui::TableNextColumn();   // Speed: none
                {
                    const int sp = LB_BAL_SPEED_FIELD;
                    const int live = lb_balance_value(rec, sp);
                    const int custom = lb_balance_custom_get(rec, sp);
                    ImGui::PushID(rec * 32 + 30);
                    bool none = live == 0xFFFF;
                    ImGui::BeginDisabled(locked || (live < 0 && custom < 0));
                    if (ImGui::Checkbox("##none", &none))
                        bal_set(rec, sp, none ? 0xFFFF : -1);
                    ImGui::EndDisabled();
                    ImGui::PopID();
                }
                ImGui::TableNextColumn();   // Projectile
                {
                    const int fld = F + 7;
                    const int live = lb_balance_value(rec, fld);
                    const int custom = lb_balance_custom_get(rec, fld);
                    ImGui::PushID(rec * 32 + fld);
                    if (custom >= 0)
                        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.82f, 0.25f, 1.0f));
                    char cur[48] = "Melee";
                    const int first = lb_balance_record_first(LB_BAL_ATTACKS);
                    const int cnt = lb_balance_record_count(LB_BAL_ATTACKS);
                    if (live >= first && live < first + cnt)
                        lb_balance_record_name(live, cur, (int)sizeof cur);
                    else if (live >= 0 && live != 0xFFFF)
                        std::snprintf(cur, sizeof cur, "#%d", live);
                    ImGui::SetNextItemWidth(130.0f);
                    ImGui::BeginDisabled(locked || live < 0);
                    if (ImGui::BeginCombo("##proj", cur)) {
                        if (ImGui::Selectable("Melee", live == 0xFFFF))
                            bal_set(rec, fld, 0xFFFF);
                        for (int p = first; p < first + cnt; ++p) {
                            char nm[48];
                            lb_balance_record_name(p, nm, (int)sizeof nm);
                            char item[64];
                            std::snprintf(item, sizeof item, "%s##%d", nm, p);
                            if (ImGui::Selectable(item, p == live)) bal_set(rec, fld, p);
                        }
                        ImGui::EndCombo();
                    }
                    ImGui::EndDisabled();
                    if (custom >= 0) {
                        ImGui::PopStyleColor();
                        if (!locked && ImGui::IsItemClicked(ImGuiMouseButton_Right))
                            bal_set(rec, fld, -1);
                    }
                    ImGui::PopID();
                }
                ImGui::TableNextColumn(); bal_cell(LB_BAL_UNITS, rec, F + 8, locked);
                ImGui::TableNextColumn(); bal_cell(LB_BAL_UNITS, rec, F + 9, locked);
                // docs/463: Mountains, Hotwire/EMP/ESP immune, Build effect.
                for (int k = 0; k < 4; ++k) {
                    ImGui::TableNextColumn();
                    if (k == 0) bal_flag(rec, LB_BAL_PORT_FIELD0 + k, locked);
                    else bal_tri(rec, LB_BAL_PORT_FIELD0 + k, locked);   // SG-0073
                }
                ImGui::TableNextColumn();
                bal_cell(LB_BAL_UNITS, rec, LB_BAL_PORT_FIELD0 + 4, locked);
                // docs/481: Trained at (categories 5/6 only), Speed icon, Transport.
                const int cat = lb_balance_record_category(rec);
                ImGui::TableNextColumn();
                bal_pick3(rec, LB_BAL_PORT_FIELD0 + 5, kTrainedNames, locked, cat == 5 || cat == 6);
                ImGui::TableNextColumn();
                bal_pick3(rec, LB_BAL_PORT_FIELD0 + 6, kIconNames, locked, true);
                ImGui::TableNextColumn();
                bal_pick3(rec, LB_BAL_PORT_FIELD0 + 7, kBoardNames, locked, true);
                // docs/482 (SG-0097): Melee vs bldg, Shot vs bldg.
                char stock[128] = "the game's table";
                int lo = 0, hi = 0;
                if (lb_stock_building_bonus(rec, &lo, &hi)) {
                    if (lo == hi) std::snprintf(stock, sizeof stock, "%+d against the factions' buildings (the game's table)", lo);
                    else std::snprintf(stock, sizeof stock, "%+d to %+d against the factions' buildings (the game's table; walls, gates, bridges 0)", lo, hi);
                }
                ImGui::TableNextColumn();
                bal_bonus(rec, LB_BAL_PORT_FIELD0 + 8, locked, stock);
                ImGui::TableNextColumn();
                bal_bonus(rec, LB_BAL_PORT_FIELD0 + 9, locked, "no bonus (the game has none for projectiles)");
                // docs/488 (SG-0116): the occupancy layers, 0 automatic or a mask.
                ImGui::TableNextColumn();
                {
                    static const char* const kLayer[8] = {
                        "Automatic", "Ground", "Air", "Ground + air", "Bridge",
                        "Ground + bridge", "Air + bridge", "All three"};
                    const int field = LB_BAL_LAYER_FIELD;
                    const int live = lb_balance_value(rec, field);
                    const int custom = lb_balance_custom_get(rec, field);
                    const int cur = live >= 0 && live <= 7 ? live : 0;
                    ImGui::PushID(rec * 64 + field);
                    if (custom >= 0) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.82f, 0.25f, 1.0f));
                    ImGui::BeginDisabled(locked || live < 0);
                    ImGui::SetNextItemWidth(118.0f);
                    if (ImGui::BeginCombo("##layer", kLayer[cur])) {
                        for (int s = 0; s < 8; ++s)
                            if (ImGui::Selectable(kLayer[s], s == cur)) bal_set(rec, field, s);
                        ImGui::EndCombo();
                    }
                    ImGui::EndDisabled();
                    if (custom >= 0) {
                        ImGui::PopStyleColor();
                        if (ImGui::IsItemHovered()) {
                            const int b = lb_balance_base(rec, field);
                            ImGui::SetTooltip("Yours. Original: %s. Right-click to restore.",
                                              kLayer[b >= 0 && b <= 7 ? b : 0]);
                        }
                        if (!locked && ImGui::IsItemClicked(ImGuiMouseButton_Right))
                            bal_set(rec, field, -1);
                    }
                    ImGui::PopID();
                }
                // docs/494 (SG-0119): Repairs, categories 2..4 only.
                ImGui::TableNextColumn();
                if (cat >= 2 && cat <= 4) {
                    const int field = LB_BAL_REPAIR_FIELD;
                    const int live = lb_balance_value(rec, field);
                    const int custom = lb_balance_custom_get(rec, field);
                    ImGui::PushID("repairs");
                    ImGui::PushID(rec);
                    bool on = live == 1;
                    if (custom >= 0)
                        ImGui::PushStyleColor(ImGuiCol_CheckMark, ImVec4(1.0f, 0.82f, 0.25f, 1.0f));
                    ImGui::BeginDisabled(locked || live < 0);
                    if (ImGui::Checkbox("##rep", &on)) bal_set(rec, field, on ? 1 : 0);
                    ImGui::EndDisabled();
                    if (custom >= 0) {
                        ImGui::PopStyleColor();
                        if (ImGui::IsItemHovered())
                            ImGui::SetTooltip("Yours. Original: %s. Right-click to restore.",
                                              lb_balance_base(rec, field) == 1 ? "on" : "off");
                        if (!locked && ImGui::IsItemClicked(ImGuiMouseButton_Right))
                            bal_set(rec, field, -1);
                    }
                    ImGui::PopID();
                    ImGui::PopID();
                } else {
                    ImGui::TextDisabled(cat == 0 || cat == 1 ? "always" : "-");
                }
            }
            ImGui::EndTable();
        }
    }
    tab_end();
}

void tab_balance_attacks() {
    if (!tab_begin("Balance Attacks")) return;
    if (bal_header()) {
        const bool locked = lb_balance_custom_blocked() != nullptr;
        ImGui::TextDisabled("Ranged and special attacks. Each hit deals damage "
                            "between the two values.");
        // docs/408: what each field does, from the code that reads it.
        static const char* const kTips[] = {
            "Damage to what it touches or hits on the way.",
            "",
            "Damage where it lands, including the blast if it explodes.",
            "",
            "Flight speed, tiles per second. Applies from the next shot.",
            "Its contact damage reaches buildings.",
            "It can touch flying units.",
            "It can touch ground units, bridges and gates.",
            "Its contact damage reaches walls.",
            "Its contact damage hurts its own side too.",
            "It damages enemies it passes over, not just its target.\n"
            "With Stopped by enemies off, it pierces.",
            "Impassable ground (cliffs, deep water) stops it.",
            "Buildings stop it; off, it flies over them.",
            "Its own side's units stop it.",
            "The first enemy unit it touches stops it.",
            "Walls stop it.",
            "It explodes where it lands, hitting what is near.",
            "Shots fly over trees instead of stopping at them.",
            "What the shot looks like. Ninja star, Flaming cannonball and Large arrow are "
            "unused in the game. Shots are shared between units: to change one unit's "
            "look only, give it a Spare projectile (Balance Traits)."};
        static const char* const kSprites[14] = {
            "None (invisible)", "Arrow", "Bullet", "Ballista bolt", "Cannonball",
            "Plasma ball", "Ninja star", "Gift", "Tower fireball", "Flaming cannonball",
            "Laser cannon shot", "Laser", "Large arrow", "Boulder"};
        const int nf = lb_balance_field_count(LB_BAL_ATTACKS);
        if (ImGui::BeginTable("balattacks", nf + 2,
                              ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
                                  ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY |
                                  ImGuiTableFlags_SizingFixedFit)) {
            ImGui::TableSetupScrollFreeze(1, 1);
            // docs/438: the Sprite column is shown first, so it is on screen
            // without scrolling the damage and flag columns past.
            int ord[64], no = 0;
            for (int f = 0; f < nf && no < 64; ++f)
                if (std::strcmp(lb_balance_field_name(LB_BAL_ATTACKS, f), "Sprite") == 0)
                    ord[no++] = f;
            for (int f = 0; f < nf && no < 64; ++f)
                if (std::strcmp(lb_balance_field_name(LB_BAL_ATTACKS, f), "Sprite") != 0)
                    ord[no++] = f;
            ImGui::TableSetupColumn("Attack");
            for (int k = 0; k < no; ++k)
                ImGui::TableSetupColumn(lb_balance_field_name(LB_BAL_ATTACKS, ord[k]));
            ImGui::TableSetupColumn("Used by");
            ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
            for (int c = 0; c < no + 2; ++c) {
                ImGui::TableSetColumnIndex(c);
                ImGui::TableHeader(ImGui::TableGetColumnName(c));
                const int f = (c >= 1 && c <= no) ? ord[c - 1] : -1;
                if (f >= 0 && f < nf && f < (int)IM_ARRAYSIZE(kTips) &&
                    kTips[f][0] && ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s", kTips[f]);
            }
            const int first = lb_balance_record_first(LB_BAL_ATTACKS);
            const int n = lb_balance_record_count(LB_BAL_ATTACKS);
            const int units = lb_balance_record_count(LB_BAL_UNITS);
            for (int rec = first; rec < first + n; ++rec) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                char name[48] = "";
                lb_balance_record_name(rec, name, (int)sizeof name);
                ImGui::TextUnformatted(name);
                for (int k = 0; k < no; ++k) {
                    const int f = ord[k];
                    ImGui::TableNextColumn();
                    if (std::strcmp(lb_balance_field_name(LB_BAL_ATTACKS, f), "Sprite") == 0) {
                        // docs/438: the animation set, by name
                        const int live = lb_balance_value(rec, f);
                        const int custom = lb_balance_custom_get(rec, f);
                        ImGui::PushID(rec * 32 + f);
                        if (custom >= 0)
                            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.82f, 0.25f, 1.0f));
                        ImGui::SetNextItemWidth(150.0f);
                        ImGui::BeginDisabled(locked || live < 0);
                        if (ImGui::BeginCombo("##spr", live >= 0 && live < 14 ? kSprites[live] : "?")) {
                            for (int s = 0; s < 14; ++s) {
                                char item[48];
                                std::snprintf(item, sizeof item, "%s##%d", kSprites[s], s);
                                if (ImGui::Selectable(item, s == live)) bal_set(rec, f, s);
                            }
                            ImGui::EndCombo();
                        }
                        ImGui::EndDisabled();
                        if (custom >= 0) {
                            ImGui::PopStyleColor();
                            if (!locked && ImGui::IsItemClicked(ImGuiMouseButton_Right))
                                bal_set(rec, f, -1);
                        }
                        ImGui::PopID();
                    } else if (lb_balance_field_max(LB_BAL_ATTACKS, f) == 1)
                        bal_flag(rec, f, locked);
                    else
                        bal_cell(LB_BAL_ATTACKS, rec, f, locked);
                }
                ImGui::TableNextColumn();
                if (rec == 202) {   // docs/438: the spells' own shot, not a spare
                    ImGui::TextDisabled("the Fireball and Thunder Hammer spells");
                } else {
                    // SG-0137: every unit that fires it. The cell shows four and
                    // "+N more"; hovering it lists them all.
                    std::vector<std::string> users;
                    for (int u = 0; u < units; ++u)
                        if (lb_balance_record_projectile(u) == rec) users.emplace_back(lb_teams_unit_name(u));
                    std::string cell, all;
                    for (size_t i = 0; i < users.size(); ++i) {
                        if (i < 4) cell += (i ? ", " : "") + users[i];
                        all += (i ? "\n" : "") + users[i];
                    }
                    if (users.size() > 4) cell += "  +" + std::to_string(users.size() - 4) + " more";
                    if (!cell.empty()) {
                        ImGui::TextDisabled("%s", cell.c_str());
                        if (users.size() > 4 && ImGui::IsItemHovered())
                            ImGui::SetTooltip("Used by %d units:\n%s", (int)users.size(), all.c_str());
                    }
                }
            }
            ImGui::EndTable();
        }
    }
    tab_end();
}

// docs/408: which hero casts what. A hero's five slots are spell ids at
// blueprint +0x72 (docs/106); the yellow brick lists them in slot order and
// an empty slot (0) shows nothing. The names are the game's own
// (lb_teams_spell_name); these English ones stand in before its text loads.
// Id 3 (Area Heal) is skipped by the yellow brick's filler (FUN_020DC004's
// `cmp r0,#3`) unless a hero holds it (SG-0125); 0x21/0x22 are impact
// payloads and are not offered.
const char* lb_spell_name(int id) {
    if (id == 0) return "(empty)";
    if (const char* s = lb_teams_spell_name(id)) return s;
    static const char* const kEn[0x21] = {
        "(empty)", "Unit Heal", "Unit Heal", "Area Heal", "Unit Speed Boost",
        "Area Speed Boost", "Unit Damage Boost", "Area Damage Boost",
        "Unit Armour Boost", "Area Armour Boost", "Forest Spawn",
        "Crystal Cache", "Jungle Growth", "Earthquake", "Fireball", "Lightning",
        "Thunder Hammer", "Mining Buff", "Roar", "Logging Buff", "Monkey Swarm",
        "Crab Swarm", "Coconut Storm", "Artillery", "Trade Winds",
        "Arrow Volley", "Teleport", "EMP", "Space Laser", "ESP", "Tracking",
        "Cluster Bomb", "Hot Wire"};
    return id > 0 && id <= 0x20 ? kEn[id] : "?";
}
// SG-0125: Area Heal (3) is offered too; the brick lists it while a hero
// holds it (lb_patches.cpp, lb_area_heal_tick).
bool lb_spell_offered(int id) {
    return id == 0 || (id >= 1 && id <= 0x20);
}

void tab_balance_heroes() {
    if (!tab_begin("Balance Heroes")) return;
    if (bal_header(true)) {
        const bool locked = lb_balance_custom_blocked() != nullptr;
        ImGui::TextDisabled("Each hero's five spell slots, in yellow brick "
                            "order.");
        SDL_Texture* atlas = lb_teams_hud_atlas(g_team_renderer)   /* docs/408 */;
        if (ImGui::BeginTable("balheroes", 2 + LB_BAL_SPELLS,
                              ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
                                  ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY |
                                  ImGuiTableFlags_SizingFixedFit)) {
            ImGui::TableSetupScrollFreeze(2, 1);
            ImGui::TableSetupColumn("##icon");
            ImGui::TableSetupColumn("Hero");
            for (int s = 0; s < LB_BAL_SPELLS; ++s)
                ImGui::TableSetupColumn(lb_balance_field_name(LB_BAL_UNITS,
                                                              LB_BAL_SPELL_FIELD0 + s));
            ImGui::TableHeadersRow();
            const int n = lb_balance_record_count(LB_BAL_UNITS);
            for (int rec = 0; rec < n; ++rec) {
                if (lb_balance_record_category(rec) != 0) continue;   // heroes
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                float u0, v0, u1, v1;
                if (atlas && lb_teams_hud_icon_uv(rec, &u0, &v0, &u1, &v1))
                    ImGui::Image((ImTextureID)(intptr_t)atlas, ImVec2(24.0f, 24.0f),
                                 ImVec2(u0, v0), ImVec2(u1, v1));
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(lb_teams_unit_name(rec));
                for (int s = 0; s < LB_BAL_SPELLS; ++s) {
                    ImGui::TableNextColumn();
                    const int field = LB_BAL_SPELL_FIELD0 + s;
                    const int live = lb_balance_value(rec, field);
                    const int custom = lb_balance_custom_get(rec, field);
                    ImGui::PushID(rec * 32 + field);
                    if (custom >= 0)
                        ImGui::PushStyleColor(ImGuiCol_Text,
                                              ImVec4(1.0f, 0.82f, 0.25f, 1.0f));
                    ImGui::SetNextItemWidth(150.0f);
                    ImGui::BeginDisabled(locked);
                    if (ImGui::BeginCombo("##sp", lb_spell_name(live < 0 ? 0 : live))) {
                        for (int id = 0; id <= 0x22; ++id) {
                            if (!lb_spell_offered(id)) continue;
                            char item[64];
                            // Ids 1 and 2 are both "Unit Heal"; 2's record
                            // casts at once (target mask 0x40, FUN_020A92D4).
                            std::snprintf(item, sizeof item, "%s%s##%d",
                                          lb_spell_name(id),
                                          id == 2 ? " (instant)" : "", id);
                            if (ImGui::Selectable(item, id == live))
                                lb_balance_custom_set(rec, field, id);
                            // docs/441: both Unit Heals use the HUD's first
                            // spell button (spell record +1 = 0), so a hero
                            // holding both shows only the later slot's.
                            if ((id == 1 || id == 2) && ImGui::IsItemHovered())
                                ImGui::SetTooltip("Both Unit Heals share a button; a hero "
                                                  "with both shows only the later one.\n"
                                                  "Unit Heal needs a target; the "
                                                  "instant one heals around the hero.");
                        }
                        ImGui::EndCombo();
                    }
                    ImGui::EndDisabled();
                    if (custom >= 0) {
                        ImGui::PopStyleColor();
                        if (ImGui::IsItemHovered())
                            ImGui::SetTooltip("Yours. Original: %s. Right-click "
                                              "to restore.",
                                              lb_spell_name(lb_balance_base(rec, field)));
                        if (!locked && ImGui::IsItemClicked(ImGuiMouseButton_Right))
                            lb_balance_custom_set(rec, field, -1);
                    }
                    ImGui::PopID();
                }
            }
            ImGui::EndTable();
        }
    }
    tab_end();
}

// The "Export my balance" file: the Balance Presets pack and every value the
// player changed. docs/490: a content pack's balance.json is this file.
std::string balance_file_text() {
    static char text[32768];
    lb_balance_custom_text(text, (int)sizeof text);
    std::string o = "{\n  \"lb_balance\": 1,\n";
    char b[64];
    std::snprintf(b, sizeof b, "  \"pack\": %d,\n", g_set.balance_patch);
    o += b;
    json_put_str(o, "values", text, false);
    o += "}\n";
    return o;
}

// Such a file applied: the pack (when in range) and the values. The number of
// values, or -1 when `s` is not a balance file.
int balance_file_apply(const std::string& s) {
    if (s.find("\"lb_balance\"") == std::string::npos) return -1;
    static char text[32768];
    text[0] = 0;
    json_get_str(s, "values", text, sizeof text);
    int pack = g_set.balance_patch;
    json_get_int(s, "pack", &pack);
    if (pack >= 0 && pack <= lb_balance_pack_count()) g_set.balance_patch = pack;
    return lb_balance_custom_parse(text);
}

void tab_balance_presets() {
    if (!tab_begin("Balance Presets")) return;
    guide("Pick a mod's balance, or import one from a mod's .nds. Your own changes "
          "stay on top. Online, the host's balance applies.");
    draw_balance_pack();
    ImGui::Separator();
    ImGui::Text("Your values: %d", lb_balance_custom_size());
    help("Your changes, applied on top of the pack. They apply at once,\n"
         "even mid-battle (not online).");
    ImGui::SameLine();
    ImGui::BeginDisabled(lb_balance_custom_size() == 0 ||
                         lb_balance_custom_blocked() != nullptr);
    if (ImGui::Button("Clear all")) lb_balance_custom_clear_all();
    ImGui::EndDisabled();
    // docs/416: values in the game's code rather than a blueprint.
    if (lb_patches_blueprint_base()) {
        const int rec = lb_balance_record_first(LB_BAL_GLOBALS);
        const bool locked = lb_balance_custom_blocked() != nullptr;
        ImGui::Spacing();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Gold Brick value");
        ImGui::SameLine();
        bal_cell(LB_BAL_GLOBALS, rec, 0, locked);
        help("Bricks a team gets for a Gold Brick. Default 1000 (smaller\n"
             "rewards scale to match). Offline only.");
    }
    ImGui::Spacing();
    ImGui::InputText("File", g_bal_path, sizeof g_bal_path);
    if (ImGui::Button("Export my balance (.json)...") && (bal_path_ext(".json"), true)) {
        if (lb_pick_json_file(g_bal_path, (int)sizeof g_bal_path, 1)) {
            const std::string o = balance_file_text();
            FILE* f = std::fopen(g_bal_path, "wb");
            g_bal_msg_bad = !f || std::fwrite(o.data(), 1, o.size(), f) != o.size();
            if (f) std::fclose(f);
            g_bal_msg = g_bal_msg_bad ? "Could not write that file."
                                      : "Exported " +
                                            std::to_string(lb_balance_custom_size()) +
                                            " value(s).";
        }
    }
    ImGui::SetItemTooltip("Saves the chosen preset and every value you changed.");
    ImGui::SameLine();
    // The reverse of Import from ROM: this cartridge's own Entities.ebp with
    // your values written in.
    if (ImGui::Button("Export as Entities.ebp...") && (bal_path_ext(".ebp"), true)) {
        if (lb_pick_ebp_save_file(g_bal_path, (int)sizeof g_bal_path)) {
            char msg[320];
            g_bal_msg_bad = lb_balance_export_ebp(g_bal_path, msg, (int)sizeof msg) < 0;
            g_bal_msg = msg;
        }
    }
    ImGui::SetItemTooltip("Saves this cartridge's own Entities.ebp with your values\n"
                          "in it. Only what the Balance menus cover; presets are not.");
    ImGui::SameLine();
    // SG-0144: spells and the Gold Brick are not in Entities.ebp.
    if (ImGui::Button("Export spells and Gold Brick as cheat codes...") && (bal_path_ext(".txt"), true)) {
        if (lb_pick_text_save_file(g_bal_path, (int)sizeof g_bal_path)) {
            char msg[320];
            g_bal_msg_bad = lb_balance_export_ar(g_bal_path, msg, (int)sizeof msg) < 0;
            g_bal_msg = msg;
        }
    }
    ImGui::SetItemTooltip("Saves your spell and Gold Brick values as Action Replay\n"
                          "codes (a text file), for a DS cheat device, a flashcart's\n"
                          "cheat menu or an emulator. An Entities.ebp cannot hold\n"
                          "them: they are in the game's code.");
    ImGui::SameLine();
    ImGui::BeginDisabled(lb_balance_custom_blocked() != nullptr);
    if (ImGui::Button("Import my balance (.json)...") && (bal_path_ext(".json"), true)) {
        if (lb_pick_json_file(g_bal_path, (int)sizeof g_bal_path, 0)) {
            std::string s;
            if (FILE* f = std::fopen(g_bal_path, "rb")) {
                char chunk[4096];
                size_t got;
                while ((got = std::fread(chunk, 1, sizeof chunk, f)) > 0 &&
                       s.size() < (1u << 20))
                    s.append(chunk, got);
                std::fclose(f);
            }
            const int n = balance_file_apply(s);
            if (n < 0) {
                g_bal_msg = "That is not a balance file.";
                g_bal_msg_bad = true;
            } else {
                g_bal_msg = "Imported " + std::to_string(n) + " value(s) and the " +
                            lb_balance_name(g_set.balance_patch) + " pack.";
                g_bal_msg_bad = false;
            }
        }
    }
    ImGui::SetItemTooltip("Loads a file made by Export.");
    ImGui::SameLine();
    // docs/426: every byte of a ROM's or Entities.ebp's blueprint that differs
    // from the game's own and falls in a menu field becomes your value, on Vanilla.
    if (ImGui::Button("Import from ROM...")) {
        if (lb_pick_balance_rom_file(g_bal_path, (int)sizeof g_bal_path)) {
            char msg[320];
            const int n = lb_balance_import_file(g_bal_path, msg, (int)sizeof msg);
            if (n >= 0) g_set.balance_patch = 0;
            g_bal_msg = msg;
            g_bal_msg_bad = n < 0;
        }
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Reads a mod's balance from its .nds or Entities.ebp.\n"
                          "It replaces your changed values and sets the pack to Vanilla.");
    ImGui::EndDisabled();
    if (!g_bal_msg.empty())
        ImGui::TextColored(g_bal_msg_bad ? ImVec4(1.0f, 0.5f, 0.4f, 1.0f)
                                         : ImVec4(0.5f, 1.0f, 0.5f, 1.0f),
                           "%s", g_bal_msg.c_str());
    ImGui::Spacing();
    ImGui::TextDisabled("Credits");   // docs/426
    ImGui::TextUnformatted("FactionWars by Alpha47");
    ImGui::TextUnformatted("Vanil+ by RynCat");
    ImGui::TextUnformatted("Rebalance by RynCat");
    ImGui::TextUnformatted("FunLite by Dream-Foxtrot");
    ImGui::TextUnformatted("Fusion by NinjaGoat");
    tab_end();
}

// ---- docs/430, SG-0013: UPDATE CHECK ---------------------------------------------
//
// GitHub's releases/latest of the public repository, over WinHTTP
// (lb_https_request), on a thread of its own. The result is only ever shown;
// nothing is downloaded or installed. At startup (when allowed) the check is
// quiet unless a different, newer-looking release exists.
struct UpdateInfo {
    int state = 0;   // 0 not checked, 1 checking, 2 done, 3 failed
    std::string tag, name, notes, url, error;
    std::string asset;    // docs/435: the release's game zip (not the source zip)
    bool newer = false;   // a release that differs from this build and is not older
};
std::mutex g_upd_mu;
UpdateInfo g_upd;
std::atomic<bool> g_upd_busy{false};
constexpr const char* kReleasesUrl = "https://github.com/AgitationSkeleton/legobattles-pc/releases";

// The string value of the first "key": in a JSON text, unescaped.
std::string upd_json_str(const std::string& s, const char* key) {
    const std::string pat = std::string("\"") + key + "\"";
    size_t p = s.find(pat);
    while (p != std::string::npos) {
        size_t q = p + pat.size();
        while (q < s.size() && (s[q] == ' ' || s[q] == ':')) ++q;
        if (q < s.size() && s[q] == '"') {
            std::string out;
            for (++q; q < s.size() && s[q] != '"'; ++q) {
                if (s[q] == '\\' && q + 1 < s.size()) {
                    const char c = s[++q];
                    if (c == 'n') out += '\n';
                    else if (c == 'r') {}
                    else if (c == 't') out += ' ';
                    else if (c == 'u' && q + 4 < s.size()) {
                        const unsigned cp = (unsigned)std::strtoul(s.substr(q + 1, 4).c_str(), nullptr, 16);
                        out += cp < 0x80 ? std::string(1, (char)cp) : std::string("?");
                        q += 4;
                    } else out += c;
                } else out += s[q];
            }
            return out;
        }
        p = s.find(pat, p + 1);
    }
    return std::string();
}

// "playtest-2026-10-23 (abc123)" -> 20261023; 0 when there is no date.
unsigned upd_date_of(const std::string& v) {
    for (size_t i = 0; i + 10 <= v.size(); ++i)
        if (std::isdigit((unsigned char)v[i]) && v.compare(i + 4, 1, "-") == 0 &&
            v.compare(i + 7, 1, "-") == 0 && std::isdigit((unsigned char)v[i + 9]))
            return (unsigned)(std::atoi(v.substr(i, 4).c_str()) * 10000 +
                              std::atoi(v.substr(i + 5, 2).c_str()) * 100 +
                              std::atoi(v.substr(i + 8, 2).c_str()));
    return 0;
}

void upd_run(bool quiet) {
    std::string reply, error;
    const bool ok = lb_https_request("api.github.com", 443, "GET",
                                     // The list, newest first: releases/latest
                                     // skips pre-releases, and every early
                                     // build was one.
                                     "/repos/AgitationSkeleton/legobattles-pc/releases?per_page=1",
                                     "", &reply, &error);
    UpdateInfo r;
    if (!ok) {
        r.state = 3;
        r.error = "Could not reach GitHub (" + error + ").";
    } else if (reply.find("\"tag_name\"") == std::string::npos) {
        r.state = 2;   // a 404: no release has been published yet
        r.error = "No release has been published yet.";
    } else {
        r.state = 2;
        r.tag = upd_json_str(reply, "tag_name");
        r.name = upd_json_str(reply, "name");
        r.notes = upd_json_str(reply, "body");
        r.url = upd_json_str(reply, "html_url");
        if (r.url.compare(0, 8, "https://") != 0) r.url = kReleasesUrl;
        if (r.notes.size() > 1500) r.notes = r.notes.substr(0, 1500) + "...";
        const std::string mine = lb_port_version();
        const unsigned dm = upd_date_of(mine), dr = upd_date_of(r.tag + " " + r.name);
        // Dates when both builds have one; otherwise any difference counts.
        // A tag is "v0.1.0-beta.8"; version.txt holds "0.1.0-beta.8".
        const std::string bare = (!r.tag.empty() && (r.tag[0] == 'v' || r.tag[0] == 'V'))
                                     ? r.tag.substr(1) : r.tag;
        r.newer = (dm && dr) ? dr > dm : (!bare.empty() && mine.find(bare) == std::string::npos);
        // docs/435: the game zip among the assets (the other is the source).
        const std::string key = "\"browser_download_url\":";
        for (size_t p = reply.find(key); p != std::string::npos; p = reply.find(key, p + 1)) {
            const size_t q0 = reply.find('"', p + key.size());
            const size_t q1 = q0 == std::string::npos ? q0 : reply.find('"', q0 + 1);
            if (q1 == std::string::npos) break;
            const std::string u = reply.substr(q0 + 1, q1 - q0 - 1);
            if (u.size() > 4 && u.compare(u.size() - 4, 4, ".zip") == 0 &&
                u.find("runner-source") == std::string::npos &&
                u.find("/LegoBattles-PC-") != std::string::npos)
                r.asset = u;
        }
    }
    std::fprintf(stderr, "[lb_update] %s: %s tag \"%s\" newer=%d (this build \"%s\")%s%s\n",
                 quiet ? "startup check" : "check", r.state == 3 ? "failed" : "ok",
                 r.tag.c_str(), r.newer ? 1 : 0, lb_port_version(),
                 r.error.empty() ? "" : " - ", r.error.c_str());
    std::fflush(stderr);
    {
        std::lock_guard<std::mutex> lk(g_upd_mu);
        g_upd = r;
    }
    if (quiet && r.newer) {
        // docs/435: Install updates automatically downloads and installs it;
        // the new version runs from the next start.
        if (g_set.auto_update && !r.asset.empty() &&
            lb_update_start(r.asset.c_str(), r.tag.c_str())) {
            const std::string msg = "Installing " + r.tag + " (you run " + lb_port_version() +
                                    "). Settings > General says when it is ready.";
            lb_overlay_notice(msg.c_str());
        } else {
            const std::string msg = "A newer version is available: " + r.tag +
                                    " (you run " + lb_port_version() +
                                    "). Settings > General can install it.";
            lb_overlay_notice(msg.c_str());
        }
    }
    g_upd_busy = false;
}

void upd_start(bool quiet) {
    if (g_upd_busy.exchange(true)) return;
    {
        std::lock_guard<std::mutex> lk(g_upd_mu);
        g_upd.state = 1;
    }
    std::thread([quiet]() { upd_run(quiet); }).detach();
}

// Once, a few seconds in, when the setting is on (LB_UPDATE_CHECK=0 skips it).
void upd_startup_tick() {
    static unsigned long long at = 0;
    static bool done = false;
    if (done || !g_ready) return;
    if (!at) at = SDL_GetTicks64() + 6000ull;
    if (SDL_GetTicks64() < at) return;
    done = true;
    const char* e = std::getenv("LB_UPDATE_CHECK");
    if (g_set.update_check && !(e && e[0] == '0')) upd_start(true);
}

void tab_general() {
    if (!tab_begin("General")) return;
    guide("Version, updates and Discord status.");
    ImGui::Text("Version: %s", lb_port_version());
    ImGui::Spacing();
    UpdateInfo u;
    {
        std::lock_guard<std::mutex> lk(g_upd_mu);
        u = g_upd;
    }
    ImGui::BeginDisabled(u.state == 1);
    if (ImGui::Button("Check for updates")) upd_start(false);
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("Checks GitHub for a newer release. Doesn't download anything.");
    if (u.state == 1) ImGui::TextUnformatted("Checking...");
    else if (u.state == 3) ImGui::TextColored(ImVec4(1.0f, 0.5f, 0.4f, 1.0f), "%s", u.error.c_str());
    else if (u.state == 2 && u.tag.empty()) ImGui::TextUnformatted(u.error.c_str());
    else if (u.state == 2) {
        ImGui::Text("Newest release: %s%s%s", u.tag.c_str(), u.name.empty() ? "" : "  -  ",
                    u.name.c_str());
        ImGui::TextColored(u.newer ? ImVec4(0.5f, 1.0f, 0.5f, 1.0f) : ImVec4(0.8f, 0.8f, 0.8f, 1.0f),
                           "%s", u.newer ? "A newer version is available." :
                                           "You're up to date.");
        if (!u.notes.empty()) {
            ImGui::BeginChild("lb_upd_notes", ImVec2(0, 150), ImGuiChildFlags_Borders);
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextUnformatted(u.notes.c_str());
            ImGui::PopTextWrapPos();
            ImGui::EndChild();
        }
        if (ImGui::Button("Open download page")) SDL_OpenURL(u.url.c_str());
        // docs/435: or download and install it here.
        if (u.newer && !u.asset.empty()) {
            ImGui::SameLine();
            const bool can = lb_update_supported() != 0;
            char umsg[256];
            const int us = lb_update_state(umsg, (int)sizeof umsg);
            ImGui::BeginDisabled(!can || us == 1 || us == 2 || us == 3);
            if (ImGui::Button("Install update")) lb_update_start(u.asset.c_str(), u.tag.c_str());
            ImGui::EndDisabled();
            ImGui::SetItemTooltip("Downloads and installs the new version.\n"
                                  "Your settings, saves, ROM and mods are kept.");
            if (!can)
                ImGui::TextDisabled("Only works in the downloaded release.");
        }
    }
    {
        char umsg[256];
        const int us = lb_update_state(umsg, (int)sizeof umsg);
        if (us == 1 || us == 2) ImGui::TextUnformatted(umsg);
        if (us == 4) ImGui::TextColored(ImVec4(1.0f, 0.5f, 0.4f, 1.0f), "%s", umsg);
        if (us == 3) {
            ImGui::TextColored(ImVec4(0.5f, 1.0f, 0.5f, 1.0f), "%s", umsg);
            if (ImGui::Button("Restart now")) lb_update_restart();
        }
    }
    ImGui::Checkbox("Check for updates at startup", &g_set.update_check);
    help("Tells you at startup if a newer release is out.");
    ImGui::BeginDisabled(!g_set.update_check);
    ImGui::Checkbox("Install updates automatically", &g_set.auto_update);
    help("Downloads and installs new releases at startup; they run from the\n"
         "next start. Your settings, saves, ROM and mods are kept.");
    ImGui::EndDisabled();
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::TextDisabled("Discord");
    ImGui::Checkbox("Discord status", &g_set.discord_status);
    help("Shows what you're doing in your Discord status, if the Discord\n"
         "app is running.");
    ImGui::BeginDisabled(!g_set.discord_status);
    ImGui::Checkbox("Show my hero in Discord status", &g_set.discord_hero);
    help("Adds your hero's picture to your Discord status.");
    ImGui::Checkbox("Discord invites to my lobby", &g_set.discord_invites);
    help("While your lobby is open with a free seat, your Discord status gets a\n"
         "\"Ask to join\" button, and friends can join your lobby from Discord.\n"
         "Uses the same status as above; it does nothing with the status off.\n"
         "Turning it on also lets Discord start the game from an invite.");
    badge(WIRED);
    ImGui::EndDisabled();
    tab_end();
}

// ---- SG-0018: Network > Scores ---------------------------------------------------
// The master server's score tables (services/master-server-cloudflare/src/scores.js):
// one table per balance ruleset, filtered by bans, fetched on a worker thread.

struct ScoreRow {
    std::string name;
    std::string preset;             // SG-0039: the "All" table's rows only
    int hero = -1, matches = 0, wins = 0, losses = 0;
    int units_built = 0, units_lost = 0, units_killed = 0;
    int buildings_built = 0, buildings_lost = 0, buildings_killed = 0, bricks = 0;
};
struct ScRuleset {
    std::string name, preset;       // "Rebalance 1.18.1", "Rebalance" (docs/443)
    int matches = 0;
};
struct ScoreState {
    int state = 0;                  // 0 not asked, 1 asking, 2 shown, 3 failed
    std::string error;
    std::vector<ScRuleset> rulesets;
    std::vector<ScoreRow> rows;
};
std::mutex g_sc_mu;
ScoreState g_sc;
std::atomic<bool> g_sc_busy{false};

// A number or a string field of one flat JSON object.
int sc_num(const std::string& o, const char* key) {
    const std::string pat = std::string("\"") + key + "\":";
    const size_t p = o.find(pat);
    return p == std::string::npos ? 0 : std::atoi(o.c_str() + p + pat.size());
}

std::string sc_url(const std::string& s) {
    static const char* hex = "0123456789ABCDEF";
    std::string o;
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '.' || c == '_') o += (char)c;
        else { o += '%'; o += hex[c >> 4]; o += hex[c & 15]; }
    }
    return o;
}

// Each {...} in the array that follows `key`.
std::vector<std::string> sc_objects(const std::string& s, const char* key) {
    std::vector<std::string> out;
    size_t p = s.find(std::string("\"") + key + "\":[");
    if (p == std::string::npos) return out;
    p = s.find('[', p);
    int depth = 0;
    size_t start = 0;
    bool str = false;
    for (size_t i = p + 1; i < s.size(); ++i) {
        const char c = s[i];
        if (str) {
            if (c == '\\') ++i;
            else if (c == '"') str = false;
            continue;
        }
        if (c == '"') str = true;
        else if (c == '{') { if (depth++ == 0) start = i; }
        else if (c == '}') { if (--depth == 0) out.push_back(s.substr(start, i - start + 1)); }
        else if (c == ']' && depth == 0) break;
    }
    return out;
}

// A GET to the master server; the reply, or an empty string with `error`.
std::string sc_get(const std::string& host, int port, const std::string& path,
                   std::string* error) {
    std::vector<char> buf(256 * 1024);
    const int n = lb_net_http_get(host.c_str(), port, path.c_str(), buf.data(), (int)buf.size());
    if (n < 0) {
        *error = buf.data()[0] ? buf.data() : "no answer";
        return std::string();
    }
    return std::string(buf.data(), (size_t)n);
}

void sc_run(std::string host, int port, std::string query) {
    ScoreState r;
    std::string error;
    const std::string list = sc_get(host, port, "/scores/rulesets", &error);
    const std::string table = error.empty() ? sc_get(host, port, "/scores" + query, &error)
                                            : std::string();
    if (!error.empty()) {
        r.state = 3;
        r.error = "Could not reach the master server (" + error + ").";
    } else if (table.find("\"rows\"") == std::string::npos) {
        r.state = 3;
        r.error = "This master server keeps no score tables.";
    } else {
        r.state = 2;
        for (const std::string& o : sc_objects(list, "rulesets")) {
            ScRuleset rs;
            rs.name = upd_json_str(o, "ruleset");
            rs.preset = upd_json_str(o, "preset");
            rs.matches = sc_num(o, "matches");
            if (rs.preset.empty()) rs.preset = rs.name;   // a server before docs/443
            if (!rs.name.empty()) r.rulesets.push_back(rs);
        }
        for (const std::string& o : sc_objects(table, "rows")) {
            ScoreRow row;
            row.name = upd_json_str(o, "name");
            row.preset = upd_json_str(o, "preset");
            row.hero = o.find("\"hero\":-1") != std::string::npos ? -1 : sc_num(o, "hero");
            row.matches = sc_num(o, "matches");
            row.wins = sc_num(o, "wins");
            row.losses = sc_num(o, "losses");
            row.units_built = sc_num(o, "units_built");
            row.units_lost = sc_num(o, "units_lost");
            row.units_killed = sc_num(o, "units_killed");
            row.buildings_built = sc_num(o, "buildings_built");
            row.buildings_lost = sc_num(o, "buildings_lost");
            row.buildings_killed = sc_num(o, "buildings_killed");
            row.bricks = sc_num(o, "bricks");
            r.rows.push_back(row);
        }
    }
    std::fprintf(stderr, "[lb_scores] table %s: %s, %zu row(s), %zu ruleset(s) at %llu ms%s%s\n",
                 query.c_str(), r.state == 2 ? "ok" : "failed", r.rows.size(),
                 r.rulesets.size(), (unsigned long long)SDL_GetTicks64(),
                 r.error.empty() ? "" : " - ", r.error.c_str());
    std::fflush(stderr);
    {
        std::lock_guard<std::mutex> lk(g_sc_mu);
        g_sc = r;
    }
    g_sc_busy = false;
}

// A head from the battle HUD's sheet, as a picture (no button).
void hero_image(int bp, float size) {
    SDL_Texture* hud = lb_teams_hud_atlas(g_team_renderer);
    float u0, v0, u1, v1;
    if (bp >= 0 && hud && lb_teams_hud_icon_uv(bp, &u0, &v0, &u1, &v1))
        ImGui::Image((ImTextureID)(intptr_t)hud, ImVec2(size, size), ImVec2(u0, v0),
                     ImVec2(u1, v1));
    else
        ImGui::Dummy(ImVec2(size, size));
}

// docs/443: what the page is showing. One table per balance preset (a family: all
// of its versions, or one), matches played without or with unit bans, and with
// bans the units that were all banned (or exactly those).
struct ScPick {
    std::string family;             // the tab
    std::string version;            // "" every version, else one ruleset
    int bans = 0;                   // 0 matches without unit bans, 1 with
    std::set<int> units;            // with bans: all of these were banned
    bool exact = false;             // ... and nothing else
    std::string preset_name;        // a ban preset applied, while `units` still equals it
    std::set<int> preset_units;
    std::string note;               // the picker's last message
};
ScPick g_scp;

// Remove me from the scores table (a worker thread; the result is shown).
struct ScForget {
    int state = 0;                  // 0 idle, 1 asking, 2 done, 3 failed
    int removed = 0;
    std::string error;
};
std::mutex g_scf_mu;
ScForget g_scf;
std::atomic<bool> g_scf_busy{false};

void sc_forget_run(std::vector<std::pair<std::string, int>> servers, std::string key) {
    ScForget r;
    const std::string body = "{\"player_key\":\"" + key + "\"}";
    bool any_ok = false;
    for (size_t i = 0; i < servers.size(); ++i) {
        std::vector<char> buf(8192);
        const int n = lb_net_http_post(servers[i].first.c_str(), servers[i].second,
                                       "/scores/forget", body.c_str(), buf.data(),
                                       (int)buf.size());
        const std::string reply = n >= 0 ? std::string(buf.data(), (size_t)n) : std::string();
        const bool ok = reply.find("\"ok\":true") != std::string::npos;
        std::fprintf(stderr, "[lb_scores] forget at %s:%d: %s\n", servers[i].first.c_str(),
                     servers[i].second,
                     n < 0 ? buf.data() : reply.substr(0, 100).c_str());
        if (ok) { any_ok = true; r.removed += sc_num(reply, "results"); }
        else if (i == 0) {   // the first server's trouble is the player's; a second one without tables is quiet
            r.error = n < 0 ? std::string("Could not reach the master server (") + buf.data() + ")."
                            : upd_json_str(reply, "error");
            if (r.error.empty()) r.error = "This master server keeps no score tables.";
        }
    }
    std::fflush(stderr);
    r.state = any_ok ? 2 : 3;
    if (any_ok) r.error.clear();
    std::lock_guard<std::mutex> lk(g_scf_mu);
    g_scf = r;
    g_scf_busy = false;
}

// A word for each unit, as in "Archer, Catapult and 2 more".
std::string sc_names(const std::set<int>& units) {
    std::vector<std::string> n;
    for (int bp : units) n.push_back(lb_teams_unit_name(bp));
    if (n.size() <= 3) {
        std::string o;
        for (size_t i = 0; i < n.size(); ++i)
            o += (i == 0 ? "" : i + 1 == n.size() ? " and " : ", ") + n[i];
        return o;
    }
    return n[0] + ", " + n[1] + " and " + std::to_string(n.size() - 2) + " more";
}

bool sc_apply_ban_preset(int i) {
    char units[512], maps[512], umb[768], note[160];
    if (!lb_maps_preset_resolve(i, units, sizeof units, maps, sizeof maps, umb, sizeof umb,
                                note, sizeof note)) {
        g_scp.note = note;
        return false;
    }
    g_scp.units.clear();
    for (const char* p = units; *p;) {
        const int bp = std::atoi(p);
        if (bp >= 0 && bp < 4096 && g_scp.units.size() < 64) g_scp.units.insert(bp);
        while (*p && *p != ',') ++p;
        if (*p) ++p;
    }
    g_scp.preset_units = g_scp.units;
    g_scp.preset_name = i > 0 ? lb_maps_preset_name(i) : "";
    g_scp.exact = i > 0;   // under exactly that preset's rules
    g_scp.note = i > 0 ? std::string("Applied \"") + lb_maps_preset_name(i) + "\"." : "Cleared.";
    return true;
}

// "Choose units...": the fieldable units as icons with names and tick boxes.
void sc_unit_popup() {
    ImGui::SetNextWindowSize(ImVec2(620.0f * g_ui_scale, 520.0f * g_ui_scale), ImGuiCond_Appearing);
    if (!ImGui::BeginPopup("Choose banned units")) return;
    ImGui::TextUnformatted("Units that were banned");
    guide("Tick units to show matches where all of them were banned.");
    {   // Apply preset
        static int choice = 0;
        const int n = lb_maps_preset_count();
        ImGui::SetNextItemWidth(330.0f * g_ui_scale);
        if (ImGui::BeginCombo("##scpreset", n > 0 ? lb_maps_preset_name(choice) : "")) {
            for (int i = 0; i < n; ++i)
                if (ImGui::Selectable(lb_maps_preset_name(i), i == choice)) choice = i;
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        if (ImGui::Button("Apply preset")) sc_apply_ban_preset(choice);
        ImGui::SetItemTooltip("Uses a ban preset's units and ticks \"Exactly this ban list\".");
    }
    if (ImGui::Button("Use my current ban list")) {
        g_scp.units.clear();
        for (const char* p = g_set.banned_units; *p;) {
            const int bp = std::atoi(p);
            if (bp >= 0 && bp < 192 && !lb_teams_is_king_default(bp) && g_scp.units.size() < 64)
                g_scp.units.insert(bp);
            while (*p && *p != ',') ++p;
            if (*p) ++p;
        }
        g_scp.preset_name.clear();
        g_scp.note = "Using your ban list.";
    }
    ImGui::SameLine();
    if (ImGui::Button("Clear")) { g_scp.units.clear(); g_scp.preset_name.clear(); g_scp.note.clear(); }
    ImGui::SameLine();
    ImGui::Checkbox("Exactly this ban list", &g_scp.exact);
    ImGui::SetItemTooltip("Off: these units were banned, maybe with others.\n"
                          "On: only these units were banned.");
    if (!g_scp.note.empty()) { ImGui::SameLine(); ImGui::TextDisabled("%s", g_scp.note.c_str()); }
    ImGui::Separator();
    // (A popup sizes itself to its content, so the list has a size of its own.)
    ImGui::BeginChild("##scunits", ImVec2(600.0f * g_ui_scale, 360.0f * g_ui_scale), true);
    const float icon = ImGui::GetTextLineHeight() * 1.5f;
    for (int slot = 0; slot < LB_TEAM_SLOTS; ++slot) {
        ImGui::TextDisabled("%s", lb_teams_slot_label(slot));
        if (!ImGui::BeginTable(("##scg" + std::to_string(slot)).c_str(), 3,
                               ImGuiTableFlags_SizingStretchSame)) continue;
        const int n = lb_teams_slot_count(slot);
        for (int k = 0; k < n; ++k) {
            const int bp = lb_teams_slot_unit(slot, k);
            if (lb_teams_is_king_default(bp)) continue;   // cannot be banned
            ImGui::TableNextColumn();
            hero_image(bp, icon);
            ImGui::SameLine();
            bool on = g_scp.units.count(bp) != 0;
            const bool full = !on && g_scp.units.size() >= 64;
            ImGui::BeginDisabled(full);
            if (ImGui::Checkbox((std::string(lb_teams_unit_name(bp)) + "##scu" + std::to_string(bp)).c_str(), &on)) {
                if (on) g_scp.units.insert(bp); else g_scp.units.erase(bp);
                if (g_scp.units != g_scp.preset_units) g_scp.preset_name.clear();
            }
            ImGui::EndDisabled();
        }
        ImGui::EndTable();
    }
    ImGui::EndChild();
    ImGui::Text("%zu unit(s) chosen", g_scp.units.size());
    ImGui::SameLine();
    if (ImGui::Button("Done")) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

// SG-0039: each preset's colour in the "All" table. The known ones are fixed;
// any other family gets one from its name, the same every time.
ImVec4 sc_preset_colour(const std::string& p) {
    static const struct { const char* name; ImVec4 c; } kKnown[] = {
        {"Vanilla", ImVec4(0.85f, 0.85f, 0.85f, 1.0f)},
        {"Vanil+", ImVec4(0.55f, 0.80f, 1.00f, 1.0f)},
        {"FactionWars", ImVec4(1.00f, 0.55f, 0.45f, 1.0f)},
        {"FunLite", ImVec4(1.00f, 0.85f, 0.35f, 1.0f)},
        {"Rebalance", ImVec4(0.55f, 0.95f, 0.55f, 1.0f)},
        {"Custom Rules", ImVec4(0.85f, 0.60f, 1.00f, 1.0f)},
    };
    for (const auto& k : kKnown)
        if (p == k.name) return k.c;
    unsigned h = 2166136261u;
    for (char ch : p) h = (h ^ (unsigned char)ch) * 16777619u;
    float r, g, b;
    ImGui::ColorConvertHSVtoRGB((float)(h % 360u) / 360.0f, 0.45f, 1.0f, r, g, b);
    return ImVec4(r, g, b, 1.0f);
}

// ---------------------------------------------------------------- docs/501 --
// THE DISCORD ACCOUNT. Online play through the official servers, and
// publishing maps, units and scores, need a Discord sign-in. The account
// token lives in auth.json beside settings.json -- never in settings.json,
// which players copy around as presets -- and lb_net.cpp sends it to the main
// server only, over HTTPS (everything else gets a short play token). Signing
// in is a browser hand-off that comes back to this machine (RFC 8252): the
// game listens on 127.0.0.1, opens https://<main server>/auth/start?state=
// <random>&port=<that port>, the player approves on Discord, the browser is
// sent to the listener with a one-time ticket, and the token is collected with
// it over HTTPS.
extern "C" void lb_setting_master(char* host, int cap, int* port);   /* below */
constexpr const char* kAuthHost = "lbserver.viosarcade.xyz";
constexpr int kAuthPort = 80;
struct Acct { std::string token, name, id; long long exp = 0; };
std::mutex g_acct_mu;
Acct g_acct;                         // under g_acct_mu
std::string g_acct_note;             // under g_acct_mu: the sign-in's last word
std::atomic<int> g_acct_flow{0};     // 1 while waiting for the browser
std::atomic<bool> g_acct_cancel{false};

// The token's expiry (its payload's "exp", seconds), 0 when unreadable.
long long acct_token_exp(const std::string& t) {
    const size_t a = t.find('.');
    const size_t b = a == std::string::npos ? std::string::npos : t.find('.', a + 1);
    if (b == std::string::npos) return 0;
    std::string out;
    int val = 0, bits = -8;
    for (size_t i = a + 1; i < b; ++i) {
        const char c = t[i];
        const int d = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26
                    : c >= '0' && c <= '9' ? c - '0' + 52 : c == '-' ? 62 : c == '_' ? 63 : -1;
        if (d < 0) break;
        val = (val << 6) | d;
        bits += 6;
        if (bits >= 0) { out += (char)((val >> bits) & 0xFF); bits -= 8; }
    }
    const size_t k = out.find("\"exp\":");
    return k == std::string::npos ? 0 : std::strtoll(out.c_str() + k + 6, nullptr, 10);
}

bool acct_expired(const Acct& a) {
    return !a.token.empty() && a.exp > 0 && (long long)std::time(nullptr) >= a.exp;
}

void acct_store(const Acct& a) {
    {
        std::lock_guard<std::mutex> lk(g_acct_mu);
        g_acct = a;
    }
    lb_net_set_auth(a.token.c_str());
    const std::string path = settings_path("auth.json");
    if (a.token.empty()) { std::remove(path.c_str()); return; }
    std::string o = "{\n";
    json_put_str(o, "token", a.token.c_str(), true);
    json_put_str(o, "name", a.name.c_str(), true);
    json_put_str(o, "id", a.id.c_str(), false);
    o += "}\n";
    if (FILE* f = std::fopen(path.c_str(), "wb")) {
        std::fwrite(o.data(), 1, o.size(), f);
        std::fclose(f);
    }
}

void acct_load_once() {
    static bool done = false;
    if (done) return;
    done = true;
    FILE* f = std::fopen(settings_path("auth.json").c_str(), "rb");
    if (!f) return;
    std::string s;
    char chunk[1024];
    size_t n;
    while ((n = std::fread(chunk, 1, sizeof chunk, f)) > 0 && s.size() < 65536) s.append(chunk, n);
    std::fclose(f);
    static char tok[2100], name[128], id[32];
    tok[0] = name[0] = id[0] = 0;
    json_get_str(s, "token", tok, sizeof tok);
    json_get_str(s, "name", name, sizeof name);
    json_get_str(s, "id", id, sizeof id);
    Acct a;
    a.token = tok;
    a.name = name;
    a.id = id;
    a.exp = acct_token_exp(a.token);
    {
        std::lock_guard<std::mutex> lk(g_acct_mu);
        g_acct = a;
    }
    lb_net_set_auth(a.token.c_str());
}

void acct_flow_run(std::string state, long long sock) {
    const unsigned long long t0 = SDL_GetTicks64();
    std::string note = "Sign-in timed out. Try again.";
    char ticket[64] = "";
    int got = 0;
    while (!g_acct_cancel.load() && SDL_GetTicks64() - t0 < 10ull * 60 * 1000) {
        got = lb_net_signin_wait(sock, state.c_str(), 500, ticket, (int)sizeof ticket);
        if (got != 0) break;
    }
    lb_net_signin_close(sock);
    if (got == 1) {
        std::vector<char> buf(8192);
        const int n = lb_net_signin_finish(state.c_str(), ticket, buf.data(), (int)buf.size());
        const std::string r = n >= 0 ? std::string(buf.data(), (size_t)n) : std::string();
        const std::string tok = upd_json_str(r, "token");
        if (!tok.empty()) {
            Acct a;
            a.token = tok;
            a.name = upd_json_str(r, "name");
            a.id = upd_json_str(r, "id");
            a.exp = acct_token_exp(tok);
            acct_store(a);
            lb_net_auth_problem_clear();
            note = "Signed in as " + (a.name.empty() ? std::string("?") : a.name) + ".";
            std::fprintf(stderr, "[lb_auth] signed in\n");
        } else {
            note = n < 0 ? "The sign-in server could not be reached securely (HTTPS). Try again."
                         : "The sign-in was not completed. Try again.";
        }
    } else if (got < 0) {
        note = "The sign-in failed on this machine. Try again.";
    }
    if (g_acct_cancel.load()) note = "Sign-in cancelled.";
    {
        std::lock_guard<std::mutex> lk(g_acct_mu);
        g_acct_note = note;
    }
    g_acct_flow = 0;
}

void acct_begin() {
    if (g_acct_flow.exchange(1)) return;
    g_acct_cancel = false;
    int port = 0;
    const long long sock = lb_net_signin_listen(&port);
    if (sock < 0) {
        std::lock_guard<std::mutex> lk(g_acct_mu);
        g_acct_note = "The sign-in could not start on this machine (no local port).";
        g_acct_flow = 0;
        return;
    }
    std::random_device rd;   // MinGW-w64 UCRT: rand_s, the OS's generator
    static const char* hex = "0123456789abcdef";
    std::string state;
    for (int i = 0; i < 32; ++i) state += hex[rd() & 15u];
    {
        std::lock_guard<std::mutex> lk(g_acct_mu);
        g_acct_note = "Finish signing in in your browser. Waiting...";
    }
    // Test aid: LB_AUTH_TEST_HOST (lb_net.cpp) is the main server for a test.
    const char* test = std::getenv("LB_AUTH_TEST_HOST");
    const std::string base = test && *test ? std::string("http://") + test : std::string("https://") + kAuthHost;
    const std::string url = base + "/auth/start?state=" + state + "&port=" + std::to_string(port);
    if (test && *test) {
        // A test plays the browser: the address goes to the log, no browser opens.
        std::fprintf(stderr, "[lb_auth] test: sign in at %s\n", url.c_str());
        std::fflush(stderr);
    } else if (SDL_OpenURL(url.c_str()) != 0) {
        std::lock_guard<std::mutex> lk(g_acct_mu);
        g_acct_note = "Could not open a browser. Open this address yourself: " + url;
    }
    std::thread(acct_flow_run, state, sock).detach();
}

// The refusal banner: the official servers' last "sign in" / "update".
void auth_problem_banner() {
    char pb[600];
    if (lb_net_auth_problem(pb, (int)sizeof pb) <= 0) return;
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextColored(ImVec4(1.0f, 0.55f, 0.4f, 1.0f), "%s", pb);
    ImGui::PopTextWrapPos();
    if (ImGui::SmallButton("OK##authproblem")) lb_net_auth_problem_clear();
}

// Multiplayer's first line: who is signed in, or how to.
void account_status_line() {
    Acct a;
    {
        std::lock_guard<std::mutex> lk(g_acct_mu);
        a = g_acct;
    }
    const ImVec4 amber(1.0f, 0.8f, 0.35f, 1.0f);
    if (lb_name_has_slur(mp_player_name()))
        ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.4f, 1.0f),
                           "Your profile name is not allowed online. Change it in the game's options.");
    if (g_set.direct_play) {
        ImGui::TextDisabled("Direct IP play: no master server, no account needed.");
    } else if (a.token.empty() || acct_expired(a)) {
        ImGui::TextColored(amber, a.token.empty()
                                      ? "Online play through the official servers needs a Discord sign-in."
                                      : "Your Discord sign-in has expired.");
        ImGui::SameLine();
        ImGui::BeginDisabled(g_acct_flow.load() != 0);
        if (ImGui::SmallButton("Sign in with Discord")) acct_begin();
        ImGui::EndDisabled();
    } else {
        ImGui::TextDisabled("Signed in with Discord as %s (Network > Account)", a.name.c_str());
    }
    auth_problem_banner();
}

// My uploads: the maps and units this account published, on the configured
// master server (where uploads go).
struct MyUp {
    bool unit = false;
    int id = 0;
    std::string name, author, status;
    bool hidden = false;
    int downloads = 0, likes = 0;
};
std::mutex g_mine_mu;
std::vector<MyUp> g_mine;          // under g_mine_mu
std::string g_mine_note;           // under g_mine_mu
bool g_mine_loaded = false;        // under g_mine_mu
std::atomic<bool> g_mine_busy{false};

// The flat objects of a JSON array "key": [ {...}, ... ].
std::vector<std::string> json_objects(const std::string& r, const char* key) {
    std::vector<std::string> v;
    const size_t k = r.find(std::string("\"") + key + "\":[");
    if (k == std::string::npos) return v;
    int depth = 0;
    size_t start = 0;
    bool str = false;
    for (size_t i = r.find('[', k) + 1; i < r.size(); ++i) {
        const char c = r[i];
        if (str) {
            if (c == '\\') ++i;
            else if (c == '"') str = false;
            continue;
        }
        if (c == '"') str = true;
        else if (c == '{') { if (depth++ == 0) start = i; }
        else if (c == '}') { if (--depth == 0) v.push_back(r.substr(start, i - start + 1)); }
        else if (c == ']' && depth == 0) break;
    }
    return v;
}

std::string json_quote(const std::string& v) {
    std::string o = "\"";
    for (unsigned char c : v) {
        if (c == '"' || c == '\\') { o += '\\'; o += (char)c; }
        else if (c < 0x20) o += ' ';
        else o += (char)c;
    }
    return o + "\"";
}

void mine_run(std::string path, std::string body) {
    char host[128];
    int port = 80;
    lb_setting_master(host, sizeof host, &port);
    std::string note;
    if (!path.empty()) {
        std::vector<char> buf(16384);
        const int n = lb_net_http_post(host, port, path.c_str(), body.c_str(), buf.data(), (int)buf.size());
        const std::string r = n >= 0 ? std::string(buf.data(), (size_t)n) : std::string();
        if (n < 0) note = std::string("Could not reach the master server (") + buf.data() + ").";
        else if (r.find("\"ok\":true") == std::string::npos) {
            note = upd_json_str(r, "error");
            if (note.empty()) note = "The server refused that.";
        }
    }
    std::vector<char> buf(1u << 20);
    const int n = lb_net_http_post(host, port, "/levels/mine", "{}", buf.data(), (int)buf.size());
    std::vector<MyUp> list;
    bool ok = false;
    if (n >= 0) {
        const std::string r(buf.data(), (size_t)n);
        if (r.find("\"ok\":true") != std::string::npos) {
            ok = true;
            for (int u = 0; u < 2; ++u)
                for (const std::string& o : json_objects(r, u ? "units" : "levels")) {
                    MyUp m;
                    m.unit = u == 1;
                    m.id = sc_num(o, "id");
                    m.name = upd_json_str(o, "name");
                    m.author = upd_json_str(o, "author");
                    m.status = upd_json_str(o, "status");
                    m.hidden = sc_num(o, "hidden") != 0;
                    m.downloads = sc_num(o, "downloads");
                    m.likes = sc_num(o, "likes");
                    list.push_back(m);
                }
        } else if (note.empty()) {
            note = upd_json_str(r, "error");
            if (note.empty() || note == "no such endpoint")
                note = "This master server keeps no uploads (pick lbserver.viosarcade.xyz).";
        }
    } else if (note.empty()) {
        note = std::string("Could not reach the master server (") + buf.data() + ").";
    }
    std::lock_guard<std::mutex> lk(g_mine_mu);
    if (ok) { g_mine = list; g_mine_loaded = true; }
    g_mine_note = note;
    g_mine_busy = false;
}

void mine_go(const std::string& path, const std::string& body) {
    if (g_mine_busy.exchange(true)) return;
    std::thread(mine_run, path, body).detach();
}

const char* mine_status_text(const MyUp& m) {
    if (m.status == "pending") return "Waiting for a moderator";
    if (m.status == "rejected") return "Rejected";
    if (m.status == "banned") return "Taken down";
    if (m.hidden) return "Hidden";
    if (m.status == "approved") return "Published";
    return m.status.c_str();
}

void my_uploads_ui(bool signed_in) {
    ImGui::SeparatorText("My uploads");
    if (!signed_in) {
        ImGui::TextDisabled("Sign in to see and manage the maps and units you publish.");
        return;
    }
    static bool asked = false;
    if (!asked) { asked = true; mine_go("", ""); }
    ImGui::BeginDisabled(g_mine_busy.load());
    if (ImGui::Button("Refresh##mine")) mine_go("", "");
    ImGui::EndDisabled();
    help("Maps (Maps > Level Editor) and units (Balance > Unit Lab) you published\n"
         "with this account. Hide takes one off the lists without deleting it.\n"
         "Uploads from before Discord sign-in are legacy uploads: they stay\n"
         "downloadable and belong to no account.");
    if (g_mine_busy.load()) { ImGui::SameLine(); ImGui::TextDisabled("Asking..."); }
    std::vector<MyUp> list;
    std::string note;
    bool loaded;
    {
        std::lock_guard<std::mutex> lk(g_mine_mu);
        list = g_mine;
        note = g_mine_note;
        loaded = g_mine_loaded;
    }
    if (!note.empty()) ImGui::TextColored(ImVec4(1.0f, 0.55f, 0.4f, 1.0f), "%s", note.c_str());
    if (loaded && list.empty()) ImGui::TextDisabled("Nothing published with this account yet.");
    if (list.empty()) return;
    static int rename_at = -1;
    static char rename_buf[64] = "";
    static int delete_at = -1;
    if (ImGui::BeginTable("##mine", 5, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("Kind");
        ImGui::TableSetupColumn("Name");
        ImGui::TableSetupColumn("State");
        ImGui::TableSetupColumn("Downloads / likes");
        ImGui::TableSetupColumn("");
        ImGui::TableHeadersRow();
        for (int i = 0; i < (int)list.size(); ++i) {
            const MyUp& m = list[(size_t)i];
            const std::string kind = m.unit ? "/units/" : "/levels/";
            const std::string idj = "\"id\":" + std::to_string(m.id);
            ImGui::PushID(i);
            ImGui::TableNextRow();
            ImGui::TableNextColumn(); ImGui::TextUnformatted(m.unit ? "Unit" : "Map");
            ImGui::TableNextColumn(); ImGui::TextUnformatted(m.name.c_str());
            ImGui::TableNextColumn(); ImGui::TextUnformatted(mine_status_text(m));
            ImGui::TableNextColumn(); ImGui::Text("%d / %d", m.downloads, m.likes);
            ImGui::TableNextColumn();
            ImGui::BeginDisabled(g_mine_busy.load());
            if (m.status != "banned") {
                if (ImGui::SmallButton(m.hidden ? "Show" : "Hide"))
                    mine_go(kind + "hide", "{" + idj + ",\"hidden\":" + (m.hidden ? "false" : "true") + "}");
                ImGui::SameLine();
                if (ImGui::SmallButton("Rename")) {
                    rename_at = i;
                    std::snprintf(rename_buf, sizeof rename_buf, "%s", m.name.c_str());
                    ImGui::OpenPopup("Rename upload");
                }
                ImGui::SameLine();
            }
            if (ImGui::SmallButton("Delete")) { delete_at = i; ImGui::OpenPopup("Delete upload"); }
            ImGui::EndDisabled();
            if (ImGui::BeginPopupModal("Rename upload", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
                ImGui::InputText("Name", rename_buf, sizeof rename_buf);
                if (ImGui::Button("Save") && rename_at >= 0 && rename_at < (int)list.size()) {
                    const MyUp& r = list[(size_t)rename_at];
                    mine_go(std::string(r.unit ? "/units/" : "/levels/") + "edit",
                            "{\"id\":" + std::to_string(r.id) + ",\"name\":" + json_quote(rename_buf) + "}");
                    ImGui::CloseCurrentPopup();
                }
                ImGui::SameLine();
                if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }
            if (ImGui::BeginPopupModal("Delete upload", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
                ImGui::TextUnformatted("Delete this upload from the server? This can't be undone.");
                ImGui::TextDisabled("Hide keeps it, off the lists, instead.");
                if (ImGui::Button("Delete") && delete_at >= 0 && delete_at < (int)list.size()) {
                    const MyUp& r = list[(size_t)delete_at];
                    mine_go(std::string(r.unit ? "/units/" : "/levels/") + "delete",
                            "{\"id\":" + std::to_string(r.id) + "}");
                    ImGui::CloseCurrentPopup();
                }
                ImGui::SameLine();
                if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
}

// Scores: hide / show this account's rows (Network > Scores).
std::mutex g_sch_mu;
std::string g_sch_note;            // under g_sch_mu
std::atomic<bool> g_sch_busy{false};
void sc_hide_run(bool hide) {
    std::vector<char> buf(8192);
    const int n = lb_net_http_post(g_set.master_host, g_set.master_port, "/scores/hide",
                                   hide ? "{\"hidden\":true}" : "{\"hidden\":false}", buf.data(),
                                   (int)buf.size());
    const std::string r = n >= 0 ? std::string(buf.data(), (size_t)n) : std::string();
    std::string note;
    if (n < 0) note = std::string("Could not reach the master server (") + buf.data() + ").";
    else if (r.find("\"ok\":true") != std::string::npos)
        note = hide ? "Your results are hidden." : "Your results are shown.";
    else {
        note = upd_json_str(r, "error");
        if (note.empty() || note == "no such endpoint") note = "This master server keeps no score tables.";
    }
    std::lock_guard<std::mutex> lk(g_sch_mu);
    g_sch_note = note;
    g_sch_busy = false;
}
void sc_hide_go(bool hide) {
    if (g_sch_busy.exchange(true)) return;
    std::thread(sc_hide_run, hide).detach();
}

void tab_account() {
    if (!tab_begin("Account")) return;
    guide("Online play through the official servers, and publishing maps, units and scores, "
          "need a Discord sign-in. Direct IP play and self-hosted servers don't.");
    Acct a;
    std::string note;
    {
        std::lock_guard<std::mutex> lk(g_acct_mu);
        a = g_acct;
        note = g_acct_note;
    }
    const bool flow = g_acct_flow.load() != 0;
    if (!a.token.empty()) {
        ImGui::Text("Signed in with Discord as %s", a.name.empty() ? "?" : a.name.c_str());
        if (acct_expired(a))
            ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.35f, 1.0f), "This sign-in has expired: sign in again.");
        if (ImGui::Button("Sign out")) {
            lb_net_signout(a.token.c_str());   // voids this account's tokens on the server too
            acct_store(Acct());
            std::lock_guard<std::mutex> lk(g_acct_mu);
            g_acct_note = "Signed out.";
        }
        ImGui::SameLine();
    }
    if (flow) {
        if (ImGui::Button("Cancel sign-in")) g_acct_cancel = true;
    } else if (ImGui::Button(a.token.empty() ? "Sign in with Discord" : "Sign in again")) {
        acct_begin();
    }
    help("Opens Discord in your browser. Approve LEGO Battles PC there; the\n"
         "browser comes back to the game on this computer, which finishes on its\n"
         "own. The game only learns your Discord name and id. A sign-in lasts 30\n"
         "days; Sign out ends it everywhere.");
    if (!note.empty()) ImGui::TextWrapped("%s", note.c_str());
    auth_problem_banner();
    ImGui::Spacing();
    my_uploads_ui(!a.token.empty() && !acct_expired(a));
    tab_end();
}

void tab_scores() {
    if (!tab_begin("Scores")) return;
    guide("Top online players, with one table per balance preset, with or without unit "
          "bans. Matches with cheats on don't count.");
    ImGui::Checkbox("Keep me out of the score tables", &g_set.scores_opt_out);
    help("Stops your future matches being counted. Past results stay.");
    ImGui::SameLine();
    if (ImGui::Button("Remove me from the scores table")) ImGui::OpenPopup("Remove my results");
    ImGui::SetItemTooltip("Deletes your Discord account's results from the master server(s).\n"
                          "Legacy results (from before Discord sign-in) belong to no account.");
    if (ImGui::BeginPopupModal("Remove my results", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted("Remove every result you have in the online score tables?");
        ImGui::TextDisabled("This can't be undone. To keep future matches out too, tick\n"
                            "\"Keep me out of the score tables\".");
        if (ImGui::Button("Remove my results") && !g_scf_busy.exchange(true)) {
            {
                std::lock_guard<std::mutex> lk(g_scf_mu);
                g_scf = ScForget();
                g_scf.state = 1;
            }
            std::vector<std::pair<std::string, int>> servers;
            servers.push_back({g_set.master_host, g_set.master_port});
            char xh[128];
            int xp = 0;
            if (lb_net_extra_server(xh, sizeof xh, &xp)) servers.push_back({xh, xp});
            std::thread(sc_forget_run, servers, std::string(lb_setting_player_key())).detach();
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    {
        ScForget f;
        {
            std::lock_guard<std::mutex> lk(g_scf_mu);
            f = g_scf;
        }
        if (f.state == 1) ImGui::TextDisabled("Removing...");
        if (f.state == 2) {
            ImGui::TextColored(ImVec4(0.6f, 0.9f, 0.6f, 1.0f), "%s",
                               f.removed > 0 ? ("Removed " + std::to_string(f.removed) +
                                                (f.removed == 1 ? " result." : " results.")).c_str()
                                             : "Nothing to remove.");
            if (!g_set.scores_opt_out) {
                ImGui::SameLine();
                if (ImGui::Button("Also keep me out of future score tables")) g_set.scores_opt_out = true;
            }
        }
        if (f.state == 3) ImGui::TextColored(ImVec4(1.0f, 0.5f, 0.4f, 1.0f), "%s", f.error.c_str());
    }
    // docs/501: hide or show this account's rows on the tables (nothing deleted).
    {
        ImGui::BeginDisabled(g_sch_busy.load());
        if (ImGui::Button("Hide my results")) sc_hide_go(true);
        ImGui::SameLine();
        if (ImGui::Button("Show my results")) sc_hide_go(false);
        ImGui::EndDisabled();
        help("Hides every result of your Discord account from the online tables,\n"
             "or shows them again. Nothing is deleted. Needs a Discord sign-in\n"
             "(Network > Account).");
        std::string note;
        {
            std::lock_guard<std::mutex> lk(g_sch_mu);
            note = g_sch_note;
        }
        if (!note.empty()) { ImGui::SameLine(); ImGui::TextDisabled("%s", note.c_str()); }
    }
    ImGui::Spacing();

    static std::string asked = "\x01";
    ScoreState s;
    {
        std::lock_guard<std::mutex> lk(g_sc_mu);
        s = g_sc;
    }
    // The tabs: Vanilla, Vanil+, FactionWars, FunLite, Rebalance, Custom Rules, the
    // other presets the game knows, then any other family the server reports.
    // SG-0039: "All" first, every preset at once, one row per player and preset.
    std::vector<std::string> fams = {"All", "Vanilla", "Vanil+", "FactionWars", "FunLite",
                                     "Rebalance", "Custom Rules"};
    auto add_fam = [&](const std::string& f) {
        if (!f.empty() && std::find(fams.begin(), fams.end(), f) == fams.end()) fams.push_back(f);
    };
    for (int slot = 1; slot <= lb_balance_pack_count(); ++slot) add_fam(lb_balance_family(slot));
    {
        std::vector<std::string> more;
        for (const ScRuleset& r : s.rulesets)
            if (std::find(fams.begin(), fams.end(), r.preset) == fams.end() &&
                std::find(more.begin(), more.end(), r.preset) == more.end())
                more.push_back(r.preset);
        std::sort(more.begin(), more.end());
        for (const std::string& m : more) fams.push_back(m);
    }
    // The one in force on this machine opens first.
    static bool picked_first = false;
    std::string in_force = lb_balance_custom_size() > 0 ? "Custom Rules"
                                                       : lb_balance_family(g_set.balance_patch);
    if (g_scp.family.empty()) g_scp.family = in_force;
    if (ImGui::BeginTabBar("##scfam", ImGuiTabBarFlags_FittingPolicyScroll)) {
        for (const std::string& f : fams) {
            const bool first = !picked_first && f == g_scp.family;
            if (ImGui::BeginTabItem(f.c_str(), nullptr, first ? ImGuiTabItemFlags_SetSelected : 0)) {
                if (g_scp.family != f) { g_scp.family = f; g_scp.version.clear(); }
                ImGui::EndTabItem();
            }
        }
        picked_first = true;
        ImGui::EndTabBar();
    }
    const bool all = g_scp.family == "All";
    // The versions this family has on the server.
    std::vector<const ScRuleset*> versions;
    int family_matches = 0;
    for (const ScRuleset& r : s.rulesets) {
        if (all) family_matches += r.matches;
        else if (r.preset == g_scp.family) { versions.push_back(&r); family_matches += r.matches; }
    }
    auto version_label = [&](const std::string& n) {
        const std::string pre = g_scp.family + " ";
        return n.compare(0, pre.size(), pre) == 0 ? n.substr(pre.size()) : n;
    };
    if (versions.size() > 1 || (versions.size() == 1 && versions[0]->name != g_scp.family)) {
        ImGui::SetNextItemWidth(200.0f * g_ui_scale);
        if (ImGui::BeginCombo("Version", g_scp.version.empty() ? "All" : version_label(g_scp.version).c_str())) {
            if (ImGui::Selectable("All", g_scp.version.empty())) g_scp.version.clear();
            for (const ScRuleset* r : versions)
                if (ImGui::Selectable((version_label(r->name) + " (" + std::to_string(r->matches) +
                                       ")##scv" + r->name).c_str(), g_scp.version == r->name))
                    g_scp.version = r->name;
            ImGui::EndCombo();
        }
        help("Which version of this preset to count. All merges them.");
    }
    if (ImGui::RadioButton("Matches without unit bans", g_scp.bans == 0)) g_scp.bans = 0;
    ImGui::SameLine();
    if (ImGui::RadioButton("Matches with unit bans", g_scp.bans == 1)) g_scp.bans = 1;
    if (g_scp.bans == 1) {
        if (ImGui::Button("Choose units...")) ImGui::OpenPopup("Choose banned units");
        ImGui::SetItemTooltip("Pick the banned units to look for, or apply a ban preset.");
        sc_unit_popup();
        ImGui::SameLine();
        if (ImGui::Button("Clear##scclear")) { g_scp.units.clear(); g_scp.preset_name.clear(); g_scp.note.clear(); }
        ImGui::SameLine();
        ImGui::Checkbox("Exactly this ban list", &g_scp.exact);
        ImGui::SetItemTooltip("Off: these units were banned, maybe with others.\n"
                              "On: only these units were banned.");
        if (!g_scp.units.empty()) {
            int shown = 0;
            for (int bp : g_scp.units) {
                if (shown++ >= 8) break;
                hero_image(bp, ImGui::GetTextLineHeight() * 1.3f);
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", lb_teams_unit_name(bp));
                ImGui::SameLine();
            }
            ImGui::NewLine();
        }
    }
    {
        static int said = -1;
        if (said != s.state) {
            said = s.state;
            std::fprintf(stderr, "[lb_scores] page: state %d, %zu row(s) at %llu ms\n",
                         s.state, s.rows.size(), (unsigned long long)SDL_GetTicks64());
            std::fflush(stderr);
        }
    }

    std::string query = all ? std::string("?limit=200&by=preset")
                            : "?limit=100&preset=" + sc_url(g_scp.family);
    if (!g_scp.version.empty()) query += "&ruleset=" + sc_url(g_scp.version);
    query += g_scp.bans == 1 ? "&bans=on" : "&bans=off";
    if (g_scp.bans == 1 && !g_scp.units.empty()) {
        query += "&banned=";
        bool firstid = true;
        for (int bp : g_scp.units) { query += (firstid ? "" : ",") + std::to_string(bp); firstid = false; }
        if (g_scp.exact) query += "&exact=1";
    }
    const bool refresh = ImGui::Button("Refresh");
    if ((refresh || query != asked) && !g_sc_busy.exchange(true)) {
        asked = query;
        {
            std::lock_guard<std::mutex> lk(g_sc_mu);
            g_sc.state = 1;
        }
        const std::string host = g_set.master_host;
        const int port = g_set.master_port;
        std::thread([host, port, query]() { sc_run(host, port, query); }).detach();
    }
    ImGui::SameLine();
    ImGui::TextDisabled("%s", g_set.master_host);
    {   // What the table shows, in a line.
        std::string cap = all ? std::string("Every preset, each player's results per preset")
                              : g_scp.family;
        if (!g_scp.version.empty()) cap += " " + version_label(g_scp.version);
        if (g_scp.bans == 0) cap += " - matches without unit bans";
        else if (g_scp.units.empty()) cap += " - matches with unit bans";
        else if (!g_scp.preset_name.empty() && g_scp.units == g_scp.preset_units)
            cap += " - matches " + std::string(g_scp.exact ? "under the " + g_scp.preset_name + " bans"
                                                           : "that banned at least the " + g_scp.preset_name + " bans");
        else
            cap += " - matches where " + sc_names(g_scp.units) + " " +
                   (g_scp.units.size() == 1 ? "was" : "were") + " banned" +
                   (g_scp.exact ? " (and nothing else)" : "");
        if (s.state == 2)
            cap += " - " + std::to_string(s.rows.size()) +
                   (s.rows.size() >= (all ? 200u : 100u) ? "+" : "") +
                   (all ? (s.rows.size() == 1 ? " row" : " rows")
                        : (s.rows.size() == 1 ? " player" : " players"));
        ImGui::TextWrapped("%s", cap.c_str());
    }
    if (s.state == 1 || s.state == 0) ImGui::TextDisabled("Asking the master server...");
    if (s.state == 3) ImGui::TextWrapped("%s", s.error.c_str());
    if (s.state == 2 && s.rows.empty())
        ImGui::TextDisabled("%s", family_matches == 0
                                      ? ("No matches yet for " + g_scp.family + ".").c_str()
                                      : "No matches recorded here yet.");
    if (s.state == 2 && !s.rows.empty() &&
        ImGui::BeginTable("scores", all ? 12 : 11, ImGuiTableFlags_RowBg | ImGuiTableFlags_Borders |
                                            ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingFixedFit,
                          ImVec2(0.0f, ImGui::GetContentRegionAvail().y - 4.0f))) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("#");
        ImGui::TableSetupColumn("Player", ImGuiTableColumnFlags_WidthStretch);
        if (all) ImGui::TableSetupColumn("Preset");
        for (const char* c : {"Matches", "Wins", "Losses", "Win %", "Units destroyed", "Units lost",
                              "Buildings destroyed", "Buildings lost", "Bricks"})
            ImGui::TableSetupColumn(c);
        ImGui::TableHeadersRow();
        const float icon = ImGui::GetTextLineHeight() * 1.4f;
        for (size_t i = 0; i < s.rows.size(); ++i) {
            const ScoreRow& r = s.rows[i];
            ImGui::TableNextRow();
            ImGui::TableNextColumn(); ImGui::Text("%zu", i + 1);
            ImGui::TableNextColumn();
            hero_image(r.hero, icon);
            if (ImGui::IsItemHovered() && r.hero >= 0)
                ImGui::SetTooltip("Most played: %s", lb_teams_unit_name(r.hero));
            ImGui::SameLine();
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(r.name.c_str());
            if (all) {
                ImGui::TableNextColumn();
                ImGui::TextColored(sc_preset_colour(r.preset), "%s",
                                   r.preset.empty() ? "?" : r.preset.c_str());
            }
            ImGui::TableNextColumn(); ImGui::Text("%d", r.matches);
            ImGui::TableNextColumn(); ImGui::Text("%d", r.wins);
            ImGui::TableNextColumn(); ImGui::Text("%d", r.losses);
            ImGui::TableNextColumn();
            ImGui::Text("%d%%", r.matches ? (int)std::lround(100.0 * r.wins / r.matches) : 0);
            ImGui::TableNextColumn(); ImGui::Text("%d", r.units_killed);
            ImGui::TableNextColumn(); ImGui::Text("%d", r.units_lost);
            ImGui::TableNextColumn(); ImGui::Text("%d", r.buildings_killed);
            ImGui::TableNextColumn(); ImGui::Text("%d", r.buildings_lost);
            ImGui::TableNextColumn(); ImGui::Text("%d", r.bricks);
        }
        ImGui::EndTable();
    }
    tab_end();
}

// docs/431 (SG-0010): the community map archive, one map at a time.
SDL_Renderer* g_maps_ren = nullptr;   // set by lb_overlay_draw, for the thumbnails

void tab_map_archive() {
    if (!tab_begin("Maps")) return;
    guide("Community Free Play maps, plus beta and prototype maps. Download a map, then "
          "press Load new maps now. In a lobby, a map you're missing is fetched for you.");
    lb_mapbrowser_draw(g_maps_ren);
    tab_end();
}

// Community levels (lb_leveledit.cpp): the master server's approved uploads.
void tab_community_levels() {
    if (!tab_begin("Community levels")) return;
    guide("Levels shared by other players, approved by a moderator. Subscribe to one, then "
          "press Load new maps now to play it. Unsubscribe removes it.");
    lb_community_draw(g_maps_ren);
    tab_end();
}

// The level editor (lb_leveledit.cpp): make, open, save and export levels.
// Balance > Custom units (lb_unitlab.cpp, docs/448).
void tab_custom_units() {
    if (!tab_begin("Custom units")) return;
    guide("View every unit and building animated; Compare shows a second one beside it. "
          "Export saves a template to mods/units/export; make your own unit from it below "
          "and share it online. Other players' units are under Community units.");
    lb_unitlab_draw(g_maps_ren);
    tab_end();
}

void tab_community_units() {
    if (!tab_begin("Community units")) return;
    guide("Units other players shared. Subscribe to one to add it to your custom units; "
          "it is loaded the next time the game builds them.");
    lb_unitlab_draw_community(g_maps_ren);
    tab_end();
}

// ---- docs/490 (SG-0114): CONTENT PACKS ------------------------------------------
//
// Balance > Content packs. One .lbpack (lb_pack.cpp) with a mod's custom
// units, maps, Balance values and a preset of gameplay settings. The units and
// maps are files (lb_pack.cpp installs them); the other two live here: the
// Balance values are the Presets page's own "Export my balance" file
// (balance_file_text / balance_file_apply), and the settings preset is the
// chosen groups' keys of settings.json, applied by writing them into
// settings.json and loading it again (lb_settings_load), so each value is
// read, checked and clamped exactly as a settings file's always is.
extern "C" int lb_pick_pack_file(char* buf, int cap, int saving);   /* lb_filedlg.cpp */

// The settings a preset may carry: game rules a mod is balanced around. Never
// display, window, sound, controls, network, online identity or anything
// else personal.
const char* const kPackKeysRules[] = {
    "hotwire_mode", "hotwire_neutrals", "hotwire_transport", "emp_transports", "many_mines", "stun_cast",
    "any_unit_repairs", "unique_heroes", "smart_move", "thunder_fix", "own_transports", "fast_path", "phantom_guard", "transport_release", "attack_boost_ranged",
    "fix_hotwired_healing", "own_hero_spells", "same_builders_from", "start_position", "gold_rush_target",
    nullptr};
const char* const kPackKeysAi[] = {
    "ai_hero_rebuild", "ai_more_mines", "ai_cross_fire", "ai_bridges", "ai_shipyards", "ai_finish_upgrades",
    "ai_keep_bridges", "ai_stuck_bridges", "ai_transports_on_request", "ai_fewer_farms", "ai_gold_trees", "ai_cheats", "ai_cheats_only",
    "ai_tap_spells", nullptr};
const char* const kPackKeysCaps[] = {"cap", "cheat", nullptr};
const char* const kPackKeysBans[] = {
    "banned_units", "banned_maps", "unit_map_bans", "ban_preset", "ban_preset_maps", "random_maps",
    "tourney_team", "random_army_bans", "random_army_bans_custom", nullptr};
const char* const kPackKeysCreatures[] = {"creatures", "creature_slots", "creature_unlock_with", nullptr};
const char* const kPackKeysStore[] = {"store_prices", "free_play_win_studs", nullptr};

struct PackSetGroup {
    const char* name;
    const char* tip;
    const char* const* keys;
};
constexpr int kPackSetGroups = 6;
const PackSetGroup kPackGroups[kPackSetGroups] = {
    {"Gameplay rules", "Hotwiring, EMP on transports, mines, stun, repairs, unique heroes,\n"
                       "same builders, the attack boost, start position and Gold Rush.", kPackKeysRules},
    {"AI opponents", "Every AI toggle of Enhancements (rebuilding heroes, bridges, shipyards,\n"
                     "cheats and spells).", kPackKeysAi},
    {"Unit caps and cheats", "Balance > Unit Caps and the Cheats page's 18 cheats.", kPackKeysCaps},
    {"Bans and random teams", "Banned units and maps, per-map bans, the ban preset, random maps,\n"
                              "random teams and the Randomizer's bans.", kPackKeysBans},
    {"Creatures", "Creatures on or off, their army slots and what unlocks them.", kPackKeysCreatures},
    {"Store prices and rewards", "Your LEGO Store prices and the studs a Free Play win gives.", kPackKeysStore},
};

// The raw value token after "key": in a flat JSON text, as [*b, *e).
bool json_raw_span(const std::string& s, const char* key, size_t* b, size_t* e) {
    const char* p = json_find(s, key);
    if (!p) return false;
    size_t i = (size_t)(p - s.c_str());
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) ++i;
    size_t j = i;
    if (j < s.size() && s[j] == '"') {
        for (++j; j < s.size() && s[j] != '"'; ++j)
            if (s[j] == '\\') ++j;
        if (j >= s.size()) return false;
        ++j;
    } else if (j < s.size() && s[j] == '[') {
        while (j < s.size() && s[j] != ']') ++j;
        if (j >= s.size()) return false;
        ++j;
    } else {
        while (j < s.size() && s[j] != ',' && s[j] != '\n' && s[j] != '\r' && s[j] != '}') ++j;
        while (j > i && s[j - 1] == ' ') --j;
    }
    if (j == i) return false;
    *b = i;
    *e = j;
    return true;
}

// A value a preset may carry: a plain string (no quote, backslash or control
// character, so it can never end early and start another key), a list of
// numbers or true/false, or one number or true/false.
bool preset_value_ok(const std::string& v) {
    if (v.empty() || v.size() > 4096) return false;
    if (v.front() == '"') {
        if (v.size() < 2 || v.back() != '"') return false;
        for (size_t i = 1; i + 1 < v.size(); ++i) {
            const unsigned char c = (unsigned char)v[i];
            if (c < 0x20 || c == '"' || c == '\\') return false;
        }
        return true;
    }
    if (v.front() == '[') {
        if (v.size() < 2 || v.back() != ']') return false;
        for (size_t i = 1; i + 1 < v.size(); ++i) {
            const char c = v[i];
            if (!(std::isdigit((unsigned char)c) || std::islower((unsigned char)c) || c == ' ' || c == ',' ||
                  c == '-'))
                return false;
        }
        return true;
    }
    if (v.size() > 24) return false;
    for (char c : v)
        if (!(std::isdigit((unsigned char)c) || std::islower((unsigned char)c) || c == '-' || c == '.'))
            return false;
    return true;
}

// The preset of the ticked groups, as settings.json's own values.
std::string settings_preset_text(const bool* on, int* keys) {
    const std::string s = settings_text();
    std::string o = "{\n  \"lb_settings_preset\": 1,\n", groups;
    *keys = 0;
    for (int g = 0; g < kPackSetGroups; ++g) {
        if (!on[g]) continue;
        groups += std::string(groups.empty() ? "" : ", ") + kPackGroups[g].name;
        for (const char* const* k = kPackGroups[g].keys; *k; ++k) {
            size_t b = 0, e = 0;
            if (!json_raw_span(s, *k, &b, &e)) continue;
            const std::string v = s.substr(b, e - b);
            if (!preset_value_ok(v)) continue;   // e.g. a ban preset named with a quote
            o += std::string("  \"") + *k + "\": " + v + ",\n";
            ++*keys;
        }
    }
    json_put_str(o, "groups", groups.c_str(), false);
    o += "}\n";
    return o;
}

// The preset's keys (only those of the groups above) written into
// settings.json and the file loaded again. The number set, or -1 when `frag`
// is not a preset; `bad` counts values refused.
int settings_preset_apply(const std::string& frag, int* bad) {
    *bad = 0;
    if (frag.find("\"lb_settings_preset\"") == std::string::npos) return -1;
    std::string s = settings_text();
    int n = 0;
    for (const PackSetGroup& g : kPackGroups)
        for (const char* const* k = g.keys; *k; ++k) {
            size_t b = 0, e = 0;
            if (!json_raw_span(frag, *k, &b, &e)) continue;
            const std::string v = frag.substr(b, e - b);
            if (!preset_value_ok(v)) {
                ++*bad;
                continue;
            }
            size_t sb = 0, se = 0;
            if (json_raw_span(s, *k, &sb, &se)) s.replace(sb, se - sb, v);
            else s.insert(2, std::string("  \"") + *k + "\": " + v + ",\n");   // after "{\n"
            ++n;
        }
    if (n) {
        settings_write_text(s);
        lb_settings_load();
    }
    return n;
}

int preset_key_count(const std::string& frag) {
    int n = 0;
    for (const PackSetGroup& g : kPackGroups)
        for (const char* const* k = g.keys; *k; ++k) {
            size_t b = 0, e = 0;
            if (json_raw_span(frag, *k, &b, &e) && preset_value_ok(frag.substr(b, e - b))) ++n;
        }
    return n;
}

struct PackPage {
    bool listed = false;
    std::vector<LbPackUnitFolder> units;
    std::vector<LbPackMapFolder> maps;
    std::vector<char> unit_on, map_on;
    bool inc_units = true, inc_maps = true, inc_balance = true, inc_settings = false;
    bool group_on[kPackSetGroups] = {true, true, true, true, true, true};
    char name[64] = "My pack";
    char desc[256] = "";
    char path[1024] = "";
    std::string msg;
    bool bad = false;
    // The opened pack.
    bool open = false;
    std::string open_path, in_name, in_desc, in_groups;
    LbPackContents in;
    int in_values = 0, in_keys = 0, in_bal_pack = -1;
    bool do_units = true, do_maps = true, do_balance = false, do_settings = false;
    std::vector<std::string> report;
    bool report_bad = false;
    bool installed = false;   // something a Load new units now brings in
    bool loading = false;
};
PackPage g_pk;

void pack_log(const std::string& line) {
    std::fprintf(stderr, "[lb_pack] %s\n", line.c_str());
    std::fflush(stderr);
}

// What this machine can put in a pack. Enabled units start ticked; maps not.
void pack_list(PackPage& pg) {
    pg.units = lb_pack_list_units();
    pg.maps = lb_pack_list_maps();
    pg.unit_on.assign(pg.units.size(), 0);
    for (size_t i = 0; i < pg.units.size(); ++i) pg.unit_on[i] = pg.units[i].enabled ? 1 : 0;
    pg.map_on.assign(pg.maps.size(), 0);
    pg.listed = true;
}

bool pack_export(const std::string& path, const PackPage& pg, std::string* msg) {
    std::vector<LbPackEntry> e;
    std::vector<std::string> skipped;
    int nu = 0, nm = 0, keys = 0, values = 0;
    if (pg.inc_units)
        for (size_t i = 0; i < pg.units.size(); ++i) {
            if (!pg.unit_on[i]) continue;
            std::string why;
            if (lb_pack_add_unit(pg.units[i].folder, &e, &why)) ++nu;
            else skipped.push_back("unit " + pg.units[i].folder + ": " + why);
        }
    if (pg.inc_maps) {
        auto low = [](std::string s) {
            for (char& c : s) c = (char)std::tolower((unsigned char)c);
            return s;
        };
        std::set<std::string> leaves;   // two folders of one name get "(2)"
        for (size_t i = 0; i < pg.maps.size(); ++i) {
            if (!pg.map_on[i]) continue;
            std::string leaf = pg.maps[i].leaf;
            for (int n = 2; leaves.count(low(leaf)); ++n) leaf = pg.maps[i].leaf + " (" + std::to_string(n) + ")";
            std::string why;
            if (lb_pack_add_map(pg.maps[i], leaf, &e, &why)) {
                leaves.insert(low(leaf));
                ++nm;
            } else {
                skipped.push_back("map " + pg.maps[i].rel + ": " + why);
            }
        }
    }
    if (pg.inc_balance) {
        const std::string t = balance_file_text();
        e.push_back({"balance.json", std::vector<uint8_t>(t.begin(), t.end())});
        values = lb_balance_custom_size();
    }
    if (pg.inc_settings) {
        const std::string t = settings_preset_text(pg.group_on, &keys);
        if (keys) e.push_back({"settings.json", std::vector<uint8_t>(t.begin(), t.end())});
    }
    if (nu + nm == 0 && !pg.inc_balance && keys == 0) {
        *msg = "Nothing to export: tick some units, maps, the balance or settings groups.";
        for (const std::string& s : skipped) *msg += "\n" + s;
        pack_log("export " + path + " refused: nothing chosen");
        return false;
    }
    std::string m = "{\n  \"lb_pack\": 1,\n";
    json_put_str(m, "name", pg.name, true);
    json_put_str(m, "description", pg.desc, true);
    char b[160];
    std::snprintf(b, sizeof b,
                  "  \"units\": %d,\n  \"maps\": %d,\n  \"balance\": %s,\n  \"settings_keys\": %d\n}\n", nu, nm,
                  pg.inc_balance ? "true" : "false", keys);
    m += b;
    e.insert(e.begin(), LbPackEntry{"pack.json", std::vector<uint8_t>(m.begin(), m.end())});
    std::string why;
    if (!lb_pack_write(path, e, &why)) {
        *msg = "Could not export the pack: " + why + ".";
        pack_log("export " + path + " failed: " + why);
        return false;
    }
    char line[320];
    std::snprintf(line, sizeof line, "%d unit(s), %d map(s), balance %s (%d value(s)), settings %d key(s)", nu, nm,
                  pg.inc_balance ? "yes" : "no", values, keys);
    *msg = std::string("Exported ") + line + ".";
    for (const std::string& s : skipped) *msg += "\nLeft out: " + s;
    pack_log("export " + path + ": " + line + ", " + std::to_string(skipped.size()) + " left out");
    for (const std::string& s : skipped) pack_log("left out: " + s);
    return true;
}

bool pack_open(const std::string& path, PackPage& pg, std::string* msg) {
    pg.open = false;
    pg.report.clear();
    pg.installed = pg.loading = false;
    std::vector<LbPackEntry> e;
    std::string why;
    if (!lb_pack_read(path, &e, &why) || !lb_pack_split(e, &pg.in, &why)) {
        *msg = "Could not open the pack: " + why + ".";
        pack_log("open " + path + " failed: " + why);
        return false;
    }
    char name[96] = "", desc[512] = "", groups[256] = "";
    json_get_str(pg.in.manifest, "name", name, sizeof name);
    json_get_str(pg.in.manifest, "description", desc, sizeof desc);
    pg.in_name = name[0] ? name : "(unnamed)";
    pg.in_desc = desc;
    pg.in_values = 0;
    pg.in_bal_pack = -1;
    if (pg.in.has_balance) {
        static char v[32768];
        v[0] = 0;
        json_get_str(pg.in.balance, "values", v, sizeof v);
        for (const char* c = v; *c; ++c) pg.in_values += *c == '=';
        json_get_int(pg.in.balance, "pack", &pg.in_bal_pack);
    }
    pg.in_keys = pg.in.has_settings ? preset_key_count(pg.in.settings) : 0;
    if (pg.in.has_settings) json_get_str(pg.in.settings, "groups", groups, sizeof groups);
    pg.in_groups = groups;
    pg.do_units = !pg.in.units.empty();
    pg.do_maps = !pg.in.maps.empty();
    pg.do_balance = pg.do_settings = false;   // only when ticked
    pg.open = true;
    pg.open_path = path;
    char line[320];
    std::snprintf(line, sizeof line,
                  "opened %s: \"%s\": %d unit(s), %d map(s), balance %s (%d value(s)), settings %d key(s), "
                  "%d ignored",
                  path.c_str(), pg.in_name.c_str(), (int)pg.in.units.size(), (int)pg.in.maps.size(),
                  pg.in.has_balance ? "yes" : "no", pg.in_values, pg.in_keys, (int)pg.in.ignored.size());
    pack_log(line);
    for (const std::string& s : pg.in.ignored) pack_log("ignored: " + s);
    return true;
}

void pack_install(PackPage& pg, bool units, bool maps, bool balance, bool settings) {
    pg.report.clear();
    pg.report_bad = false;
    int loadable = 0, failed = 0;
    auto say = [&](const std::string& s, bool bad) {
        pg.report.push_back(s);
        if (bad) {
            pg.report_bad = true;
            ++failed;
        }
        pack_log(s);
    };
    if (units)
        for (size_t i = 0; i < pg.in.units.size(); ++i) {
            const std::string& want = pg.in.units[i].first;
            const std::string& shown = pg.in.unit_names[i].empty() ? want : pg.in.unit_names[i];
            std::string folder, why;
            const int r = lb_pack_install_unit(want, pg.in.units[i].second, &folder, &why);
            if (r == 1) say("Unit " + shown + ": installed as mods/units/" + folder + ".", false);
            else if (r == 2) say("Unit " + shown + ": already in mods/units/" + folder + " (ticked).", false);
            else say("Unit " + shown + ": not installed (" + why + ").", true);
            if (r > 0) ++loadable;
        }
    if (maps)
        for (const LbPackMap& m : pg.in.maps) {
            std::string folder, why;
            const int r = lb_pack_install_map(m, &folder, &why);
            if (r == 1) say("Map " + m.leaf + ": installed in " + folder + ".", false);
            else if (r == 2) say("Map " + m.leaf + ": already in " + folder + ".", false);
            else say("Map " + m.leaf + ": not installed (" + why + ").", true);
            if (r == 1) ++loadable;
        }
    const char* blocked = lb_balance_custom_blocked();
    // The settings first: loading settings.json again also reads the Balance
    // values it holds, which the pack's then replace.
    if (settings && pg.in.has_settings) {
        if (blocked) {
            say(std::string("Settings preset: not applied (") + blocked + ").", true);
        } else {
            int bad = 0;
            const int n = settings_preset_apply(pg.in.settings, &bad);
            if (n < 0) say("Settings preset: not a settings preset.", true);
            else say("Settings preset: applied " + std::to_string(n) + " setting(s)" +
                     (bad ? ", refused " + std::to_string(bad) + " bad value(s)" : std::string()) + ".", bad > 0);
        }
    }
    if (balance && pg.in.has_balance) {
        if (blocked) {
            say(std::string("Balance: not applied (") + blocked + ").", true);
        } else {
            const int n = balance_file_apply(pg.in.balance);
            if (n < 0) say("Balance: not a balance file.", true);
            else say("Balance: applied " + std::to_string(n) + " value(s) and the " +
                     lb_balance_name(g_set.balance_patch) + " pack.", false);
        }
    }
    if (pg.report.empty()) say("Nothing was ticked to install.", false);
    pg.installed = loadable > 0;
    pack_log("import done: " + std::to_string(pg.report.size()) + " line(s), " + std::to_string(failed) +
             " failed" + (pg.installed ? "; Load new units now to use the units and maps" : ""));
}

// TEST AIDS, once at start-up (after settings.json is loaded):
//   LB_PACK_EXPORT=<file>  a pack of every enabled custom unit, every map
//                          folder in mods/maps, the Balance values and every
//                          settings group.
//   LB_PACK_IMPORT=<file>  that pack opened and installed with every box
//                          ticked; LB_PACK_IMPORT_LOAD=1 also loads the new
//                          units and maps (Load new units now).
void pack_env_aids() {
    if (const char* p = std::getenv("LB_PACK_EXPORT")) {
        if (*p) {
            PackPage pg;
            pack_list(pg);
            pg.map_on.assign(pg.maps.size(), 1);
            pg.inc_units = pg.inc_maps = pg.inc_balance = pg.inc_settings = true;
            std::snprintf(pg.name, sizeof pg.name, "%s", "Test pack");
            std::string m;
            pack_export(p, pg, &m);
        }
    }
    if (const char* p = std::getenv("LB_PACK_IMPORT")) {
        if (*p) {
            std::string m;
            if (pack_open(p, g_pk, &m)) {
                pack_install(g_pk, true, true, true, true);
                if (g_pk.installed && std::getenv("LB_PACK_IMPORT_LOAD")) {
                    const int ok = lb_mods_request_rebuild();
                    pack_log(ok ? "loading the new units and maps (the game resets)"
                                : "could not load them now: restart the game");
                    g_pk.loading = ok != 0;
                }
            }
        }
    }
}

void tab_content_packs() {
    if (!tab_begin("Content packs")) return;
    guide("A content pack is one .lbpack file holding custom units, maps, Balance values and gameplay "
          "settings, to share a mod in one file. Importing installs only the parts you tick.");
    PackPage& pg = g_pk;
    if (!pg.listed) pack_list(pg);
    const ImVec4 good(0.5f, 1.0f, 0.5f, 1.0f), red(1.0f, 0.5f, 0.4f, 1.0f);

    ImGui::SeparatorText("Export a pack");
    ImGui::SetNextItemWidth(320.0f * g_ui_scale);
    ImGui::InputText("Pack name", pg.name, sizeof pg.name);
    help("Shown to whoever opens the pack.");
    ImGui::SetNextItemWidth(320.0f * g_ui_scale);
    ImGui::InputText("Description", pg.desc, sizeof pg.desc);
    help("One line about the mod: what it changes and who made it.");

    ImGui::Checkbox("Custom units", &pg.inc_units);
    help("The ticked folders of mods/units, each as a lobby sends it (at most 1 MB a unit).\n"
         "Your enabled units start ticked.");
    if (pg.inc_units) {
        if (pg.units.empty()) {
            ImGui::TextDisabled("    No custom units in mods/units.");
        } else {
            const float h = ImGui::GetTextLineHeightWithSpacing() * (float)std::min<size_t>(pg.units.size() + 1, 8);
            ImGui::BeginChild("##pkunits", ImVec2(0.0f, h), true);
            for (size_t i = 0; i < pg.units.size(); ++i) {
                const LbPackUnitFolder& u = pg.units[i];
                bool on = pg.unit_on[i] != 0;
                const std::string label = (u.name.empty() ? u.folder : u.name + "  (" + u.folder + ")") +
                                          (u.enabled ? "" : "  - not enabled") + "##pku" + std::to_string(i);
                if (ImGui::Checkbox(label.c_str(), &on)) pg.unit_on[i] = on ? 1 : 0;
            }
            ImGui::EndChild();
        }
    }
    ImGui::Checkbox("Maps", &pg.inc_maps);
    help("The ticked map folders of mods/maps: Level Editor saves, Community levels,\n"
         "map archive downloads. A map in the pack is installed under mods/maps/Packs.");
    if (pg.inc_maps) {
        if (pg.maps.empty()) {
            ImGui::TextDisabled("    No map folders in mods/maps.");
        } else {
            const float h = ImGui::GetTextLineHeightWithSpacing() * (float)std::min<size_t>(pg.maps.size() + 1, 8);
            ImGui::BeginChild("##pkmaps", ImVec2(0.0f, h), true);
            for (size_t i = 0; i < pg.maps.size(); ++i) {
                bool on = pg.map_on[i] != 0;
                const std::string label = pg.maps[i].rel + "##pkm" + std::to_string(i);
                if (ImGui::Checkbox(label.c_str(), &on)) pg.map_on[i] = on ? 1 : 0;
            }
            ImGui::EndChild();
        }
    }
    ImGui::Checkbox("Balance values", &pg.inc_balance);
    help("Your Balance Presets pack and every value you changed, the same file\n"
         "Balance > Presets' Export my balance writes.");
    ImGui::SameLine();
    ImGui::TextDisabled("(%d value(s), %s)", lb_balance_custom_size(), lb_balance_name(g_set.balance_patch));
    ImGui::Checkbox("Gameplay settings preset", &pg.inc_settings);
    help("Your current values of the ticked groups below. Display, window, sound,\n"
         "controls, network and personal settings never go in a pack.");
    if (pg.inc_settings) {
        ImGui::Indent();
        for (int g = 0; g < kPackSetGroups; ++g) {
            ImGui::PushID(g);
            ImGui::Checkbox(kPackGroups[g].name, &pg.group_on[g]);
            ImGui::SetItemTooltip("%s", kPackGroups[g].tip);
            ImGui::PopID();
        }
        ImGui::Unindent();
    }
    if (ImGui::Button("Refresh lists")) pack_list(pg);
    help("Reads mods/units and mods/maps again.");
    ImGui::SameLine();
    if (ImGui::Button("Export pack...") && lb_pick_pack_file(pg.path, (int)sizeof pg.path, 1))
        pg.bad = !pack_export(pg.path, pg, &pg.msg);
    help("Writes the ticked parts to one .lbpack file.");
    if (!pg.msg.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, pg.bad ? red : good);
        ImGui::TextWrapped("%s", pg.msg.c_str());
        ImGui::PopStyleColor();
    }

    ImGui::SeparatorText("Import a pack");
    if (ImGui::Button("Open pack...") && lb_pick_pack_file(pg.path, (int)sizeof pg.path, 0)) {
        std::string m;
        if (!pack_open(pg.path, pg, &m)) {
            pg.msg = m;
            pg.bad = true;
        } else {
            pg.msg.clear();
        }
    }
    help("Shows what a .lbpack holds. Nothing is installed until you press Install.");
    if (pg.open) {
        ImGui::Text("Pack: %s", pg.in_name.c_str());
        if (!pg.in_desc.empty()) ImGui::TextWrapped("%s", pg.in_desc.c_str());
        ImGui::TextDisabled("%s", pg.open_path.c_str());
        const char* blocked = lb_balance_custom_blocked();
        if (!pg.in.units.empty()) {
            ImGui::Checkbox("Install its custom units", &pg.do_units);
            help("Each goes to mods/units (a new folder name when one is taken; nothing is\n"
                 "overwritten) and is ticked in your custom units.");
            ImGui::SameLine();
            ImGui::TextDisabled("(%d)", (int)pg.in.units.size());
            for (size_t i = 0; i < pg.in.units.size(); ++i)
                ImGui::TextDisabled("    %s", pg.in.unit_names[i].empty() ? pg.in.units[i].first.c_str()
                                                                         : pg.in.unit_names[i].c_str());
        }
        if (!pg.in.maps.empty()) {
            ImGui::Checkbox("Install its maps", &pg.do_maps);
            help("Each goes to mods/maps/Packs. A folder that is taken is never overwritten.");
            ImGui::SameLine();
            ImGui::TextDisabled("(%d)", (int)pg.in.maps.size());
            for (const LbPackMap& m : pg.in.maps) ImGui::TextDisabled("    %s", m.leaf.c_str());
        }
        if (pg.in.has_balance) {
            ImGui::BeginDisabled(blocked != nullptr);
            ImGui::Checkbox("Apply its balance values", &pg.do_balance);
            help("Replaces your Balance values and the Balance Presets pack with the pack's.\n"
                 "Export yours first to keep them.");
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::TextDisabled("(%d value(s), %s)", pg.in_values,
                                pg.in_bal_pack >= 0 && pg.in_bal_pack <= lb_balance_pack_count()
                                    ? lb_balance_name(pg.in_bal_pack)
                                    : "unknown pack");
        }
        if (pg.in.has_settings && pg.in_keys > 0) {
            ImGui::BeginDisabled(blocked != nullptr);
            ImGui::Checkbox("Apply its settings preset", &pg.do_settings);
            help("Sets the pack's gameplay settings. Nothing else in your settings changes.");
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::TextDisabled("(%d setting(s): %s)", pg.in_keys, pg.in_groups.c_str());
        }
        if (blocked && (pg.in.has_balance || pg.in.has_settings)) ImGui::TextDisabled("%s", blocked);
        if (!pg.in.ignored.empty())
            ImGui::TextDisabled("%d file(s) in the pack are not used by this port.", (int)pg.in.ignored.size());
        if (ImGui::Button("Install"))
            pack_install(pg, pg.do_units, pg.do_maps, pg.do_balance && !blocked, pg.do_settings && !blocked);
        help("Installs the ticked parts. New units and maps are used after Load new units now.");
        if (!pg.report.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, pg.report_bad ? red : good);
            for (const std::string& s : pg.report) ImGui::TextWrapped("%s", s.c_str());
            ImGui::PopStyleColor();
        }
        if (pg.installed) {
            if (pg.loading) {
                ImGui::TextDisabled("Loading: the game returns to the title screen.");
            } else if (ImGui::Button("Load new units now")) {
                if (lb_mods_request_rebuild()) {
                    pg.loading = true;
                } else {
                    pg.report.push_back("Restart the game to load the new units and maps.");
                    pg.report_bad = true;
                }
            }
            help("Rebuilds the game with the pack's units and maps and returns to the title\n"
                 "screen. A match in progress ends.");
        }
    }
    tab_end();
}

void tab_level_editor() {
    if (!tab_begin("Level Editor")) return;
    lb_leveledit_draw(g_maps_ren);
    tab_end();
}

// docs/474: Maps > Patches. xdelta patches of the European ROM (rom/): the mod
// maps and custom units exported, or someone else's patch imported into
// mods/maps and mods/units. The work runs on lb_xdelta.cpp's thread.
extern "C" int lb_pick_xdelta_file(char* buf, int cap, int saving, int kind);   /* lb_filedlg.cpp */
extern "C" int lb_pick_rom_file(char* buf, int cap);                            /* lb_filedlg.cpp */
extern "C" int lb_mods_players(int k);                                          /* lb_mods.cpp */
extern "C" int lb_mods_world(int k);
extern "C" int lb_mods_slot(int k);
extern "C" int lb_mods_dims(int k, int* w, int* h);
extern "C" int lb_cunits_count(void);                                           /* lb_cunits.cpp */

struct XdeltaPage {
    int mode = 0;                         // 0 for this port, 1 stock slots
    std::vector<unsigned long long> hashes;   // the map set the rows below are for
    std::vector<int> slot, w, h;           // per mod map: its slot (0 left out), size
    std::vector<std::string> slot_names;   // "mp01  <name> (N players)", [0] "Leave out"
    std::vector<int> slot_players;
    char path[1024] = "";
    std::string loading_for;               // the report a Load was pressed for
};
XdeltaPage g_xd;

void tab_patches() {
    if (!tab_begin("Patches")) return;
    guide("xdelta patches of the European LEGO Battles ROM (the one in rom/). Export your mod maps and "
          "custom units as a patch to share, or import a patch someone made. Patches work with xdelta3, "
          "xdeltaUI and DeltaPatcher.");
    const bool busy = lb_xdelta_busy();
    const int nmaps = lb_mods_count(), nunits = lb_cunits_count();

    ImGui::SeparatorText("Export");
    ImGui::RadioButton("For this port", &g_xd.mode, 0);
    help("The cartridge the game is running now, exactly: every enabled mod map and custom\n"
         "unit. Players of this port import it below. The added maps and units need this\n"
         "port's code: on a DS or another emulator the game does not list them.");
    ImGui::SameLine();
    ImGui::RadioButton("For a DS or another emulator", &g_xd.mode, 1);
    help("Mod maps put in place of the game's own Free Play maps (one slot each), with their\n"
         "names, as the community's map patches do. Plays on real hardware and in any\n"
         "emulator. Custom units can't go in: they need this port's code.");
    if (g_xd.mode == 0) {
        ImGui::TextWrapped("Holds the %d mod map(s) and %d custom unit(s) the game runs now. To change the "
                           "set, turn maps or units on or off and load them (Load new maps / Load new units "
                           "now) before exporting.",
                           nmaps, nunits);
    } else {
        bool changed = (int)g_xd.hashes.size() != nmaps;
        for (int k = 0; !changed && k < nmaps; ++k) changed = g_xd.hashes[(size_t)k] != lb_mods_hash(k);
        // The slot names come from the game's map table in RAM: read again now
        // and then, in case the page was opened before the game set it up.
        static int names_age = 0;
        if (++names_age >= 120) {
            names_age = 0;
            g_xd.slot_names.clear();
        }
        if (changed) {
            g_xd.hashes.assign((size_t)nmaps, 0ull);
            g_xd.slot.assign((size_t)nmaps, 0);
            g_xd.w.assign((size_t)nmaps, 0);
            g_xd.h.assign((size_t)nmaps, 0);
            bool taken[31] = {false};
            for (int k = 0; k < nmaps; ++k) {
                g_xd.hashes[(size_t)k] = lb_mods_hash(k);
                const int s = lb_mods_slot(k);   // a map from slot NN goes back there
                if (s >= 1 && s <= 30 && !taken[s]) {
                    g_xd.slot[(size_t)k] = s;
                    taken[s] = true;
                }
                lb_mods_dims(k, &g_xd.w[(size_t)k], &g_xd.h[(size_t)k]);
            }
        }
        if (g_xd.slot_names.empty()) {
            g_xd.slot_names.assign(1, "Leave out");
            g_xd.slot_players.assign(1, 0);
            for (int s = 1; s <= 30; ++s) {
                char tok[32], name[64];
                int pl = 0;
                name[0] = 0;
                lb_maps_entry(s - 1, tok, sizeof tok, name, sizeof name, &pl);
                char b[128];
                std::snprintf(b, sizeof b, "mp%02d  %s (%d players)", s, name, pl);
                g_xd.slot_names.push_back(b);
                g_xd.slot_players.push_back(pl);
            }
        }
        ImGui::TextWrapped("Pick the Free Play map each mod map replaces. The game's own map table keeps "
                           "the slot's player count, so a slot with the same count is best.");
        if (nunits) ImGui::TextDisabled("Your %d custom unit(s) are not included: a DS can't run them.", nunits);
        if (!nmaps) ImGui::TextDisabled("No mod maps are loaded. Download or make some, then Load new maps now.");
        int used[31] = {0};
        for (int k = 0; k < nmaps; ++k) ++used[std::clamp(g_xd.slot[(size_t)k], 0, 30)];
        for (int k = 0; k < nmaps; ++k) {
            ImGui::PushID(k);
            int& s = g_xd.slot[(size_t)k];
            ImGui::SetNextItemWidth(300.0f);
            if (ImGui::BeginCombo("##xdslot", g_xd.slot_names[(size_t)std::clamp(s, 0, 30)].c_str())) {
                for (int i = 0; i <= 30; ++i)
                    if (ImGui::Selectable(g_xd.slot_names[(size_t)i].c_str(), i == s)) s = i;
                ImGui::EndCombo();
            }
            help("The stock Free Play map this one replaces in the patched ROM, or Leave out.");
            ImGui::SameLine();
            ImGui::Text("%s  (%d players)", lb_mods_name(k), lb_mods_players(k));
            if (s >= 1 && s <= 30) {
                std::string warn;
                if (used[s] > 1) warn += "Another map has this slot too. ";
                if (g_xd.slot_players[(size_t)s] && g_xd.slot_players[(size_t)s] != lb_mods_players(k))
                    warn += "The slot is listed for " + std::to_string(g_xd.slot_players[(size_t)s]) + " players. ";
                if (g_xd.w[(size_t)k] > 96 || g_xd.h[(size_t)k] > 96)
                    warn += "Larger than 96 cells: only this port can play it. ";
                if (!warn.empty()) ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.3f, 1.0f), "    %s", warn.c_str());
            }
            ImGui::PopID();
        }
    }
    ImGui::BeginDisabled(busy);
    if (ImGui::Button("Export xdelta patch...")) {
        std::snprintf(g_xd.path, sizeof g_xd.path, "%s",
                      g_xd.mode == 0 ? "LEGO Battles port mods.xdelta" : "LEGO Battles custom maps.xdelta");
        if (lb_pick_xdelta_file(g_xd.path, (int)sizeof g_xd.path, 1, 0)) {
            if (g_xd.mode == 0) {
                lb_xdelta_export_port(g_xd.path);
            } else {
                std::vector<LbSlotPick> picks;
                for (int k = 0; k < (int)g_xd.slot.size(); ++k)
                    if (g_xd.slot[(size_t)k] >= 1) picks.push_back({k, g_xd.slot[(size_t)k]});
                lb_xdelta_export_slots(g_xd.path, picks);
            }
        }
    }
    help("Writes an .xdelta file that turns the European LEGO Battles ROM into the ROM above.\n"
         "Making it takes a few seconds; the game keeps running.");
    ImGui::EndDisabled();

    ImGui::SeparatorText("Import");
    ImGui::BeginDisabled(busy);
    if (ImGui::Button("Import xdelta patch...")) {
        g_xd.path[0] = 0;
        if (lb_pick_xdelta_file(g_xd.path, (int)sizeof g_xd.path, 0, 0)) lb_xdelta_import(g_xd.path);
    }
    help("Applies a patch made for the European ROM (from this page, or a community map\n"
         "patch) to your ROM in memory and installs what it changed as mods: its maps in\n"
         "mods/maps/Imported, its custom units (and re-skinned units) in mods/units.\n"
         "Your ROM file is not changed. Anything else in the patch is listed, not imported.");
    const std::string failed = lb_xdelta_failed_patch();
    if (!failed.empty()) {
        ImGui::SameLine();
        if (ImGui::Button("Apply it to another ROM...")) {
            char rom[1024] = "";
            if (lb_pick_rom_file(rom, (int)sizeof rom)) lb_xdelta_import(failed, rom);
        }
        help("For a patch made for another release (the community's ROM hacks are built on\n"
             "the USA one): choose that ROM, your own dump of it. The patch is applied to it\n"
             "in memory and its maps and units are installed the same way. That ROM file is\n"
             "only read.");
    }
    if (lb_xdelta_have_patched()) {
        ImGui::SameLine();
        if (ImGui::Button("Save the patched ROM...")) {
            std::snprintf(g_xd.path, sizeof g_xd.path, "%s", "LEGO Battles (patched).nds");
            if (lb_pick_xdelta_file(g_xd.path, (int)sizeof g_xd.path, 1, 1)) lb_xdelta_save_patched(g_xd.path);
        }
        help("Writes the last imported patch's whole ROM, for another emulator, the mods folder\n"
             "(its Free Play maps are read from there too) or Balance > Presets' import from a ROM.");
    }
    ImGui::EndDisabled();

    if (busy) ImGui::Text("Working... %d%%", lb_xdelta_progress());
    bool bad = false, installed = false;
    const std::string msg = lb_xdelta_message(&bad, &installed);
    if (!msg.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, bad ? ImVec4(1, 0.5f, 0.4f, 1) : ImVec4(0.5f, 1, 0.5f, 1));
        ImGui::TextWrapped("%s", msg.c_str());
        ImGui::PopStyleColor();
    }
    if (installed && !busy) {
        if (g_xd.loading_for == msg) {
            ImGui::TextDisabled("Loading: the game resets to the title screen.");
        } else if (ImGui::Button("Load new maps and units now")) {
            if (lb_mods_request_rebuild()) g_xd.loading_for = msg;
        }
        help("Resets to the title screen with the imported maps and units in the game.\n"
             "Ends any match in progress.");
    }
    tab_end();
}

const std::vector<MenuHeader>& menu_headers() {
    static const std::vector<MenuHeader> k = {
        {"Settings", {{"General", "General", tab_general},
                      {"Display", "Display", tab_display},
                      {"Controls", "Input", tab_input},
                      {"Music", "Music", tab_music},
                      {"Saves", "Saves", tab_saves}}},
        {"Enhancements", {{"Gameplay", "Enhancements", tab_enhancements},
                          {"Renames", "Renames", tab_renames}}},
        // SG-0040: its own category, not one of Enhancements' pages.
        {"Team Builder", {{"Team Builder", "Team Builder", tab_team_builder}}},
        {"Balance", {{"Units", "Balance Units", tab_balance_units},
                     {"Heroes", "Balance Heroes", tab_balance_heroes},
                     {"Traits", "Balance Traits", tab_balance_traits},
                     {"Attacks", "Balance Attacks", tab_balance_attacks},
                     {"Spells", "Balance Spells", tab_balance_spells},
                     {"Spell Values", "Balance Spell Values", tab_balance_spell_values},   // docs/488
                     {"Unit Caps", "Balance Caps", tab_balance_caps},
                     {"Ban Units", "Ban Units", tab_ban_units},
                     {"Ban Maps", "Ban Maps", tab_ban_maps},
                     {"Presets", "Balance Presets", tab_balance_presets},
                     {"Custom units", "Custom units", tab_custom_units},
                     {"Community units", "Community units", tab_community_units},
                     {"Content packs", "Content packs", tab_content_packs}}},   // docs/490
        {"Cheats", {{"Cheats", "Cheats", tab_cheats},
                    {"Action Replay", "Action Replay", tab_action_replay}}},
        {"Network", {{"Multiplayer", "Multiplayer", tab_multiplayer},
                     {"Scores", "Scores", tab_scores},
                     {"Account", "Account", tab_account}}},
        {"Maps", {{"Map archive", "Maps", tab_map_archive},
                  {"Community levels", "Community levels", tab_community_levels},
                  {"Level Editor", "Level Editor", tab_level_editor},
                  {"Patches", "Patches", tab_patches}}},   // docs/474
        {"Tools", {{"Recordings", "Demo", tab_demo},
                   {"Windows", "Windows", section_windows}}},
    };
    return k;
}

int g_menu_header = 0;
int g_menu_section[16] = {};   // one per header in menu_headers() (8 since SG-0040)

// ── Search (as Ship of Harkinian's) ─────────────────────────────────────────
// The header's search box matches every setting's label and help text, read
// from the pages' source by tools/lb_menu_index.py into lb_menu_index.inc.
// Picking a result opens its page and outlines the setting (help()).
struct MenuIndexEntry { const char* header; const char* section; const char* label; const char* help; };
const MenuIndexEntry kMenuIndex[] = {
#include "lb_menu_index.inc"
};
char g_menu_search[64] = "";

std::string lower_ascii(std::string s) {
    for (char& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

void draw_menu_search(const std::vector<MenuHeader>& hs) {
    std::vector<std::string> words;
    {
        std::string w;
        for (const char* p = g_menu_search;; ++p) {
            if (*p == 0 || *p == ' ') {
                if (!w.empty()) words.push_back(lower_ascii(w));
                w.clear();
                if (*p == 0) break;
            } else {
                w += *p;
            }
        }
    }
    int shown = 0, found = 0;
    for (const MenuIndexEntry& e : kMenuIndex) {
        const std::string hay = lower_ascii(std::string(e.label) + " " + e.help + " " + e.section + " " + e.header);
        bool all = !words.empty();
        for (const std::string& w : words) all = all && hay.find(w) != std::string::npos;
        if (!all) continue;
        ++found;
        if (shown >= 80) continue;
        ++shown;
        ImGui::PushID(&e);
        char line[256];
        if (std::strcmp(e.label, e.section) == 0) std::snprintf(line, sizeof line, "%s > %s", e.header, e.section);
        else std::snprintf(line, sizeof line, "%s > %s:  %s", e.header, e.section, e.label);
        if (ImGui::Selectable(line)) {
            for (int h = 0; h < (int)hs.size(); ++h) {
                if (std::strcmp(hs[(size_t)h].label, e.header) != 0) continue;
                for (int s = 0; s < (int)hs[(size_t)h].sections.size(); ++s)
                    if (std::strcmp(hs[(size_t)h].sections[(size_t)s].label, e.section) == 0) {
                        g_menu_header = h;
                        g_menu_section[h] = s;
                    }
            }
            g_search_focus = e.label;
            g_search_focus_frames = 300;   // five seconds
            g_search_scroll = true;
            g_menu_search[0] = 0;
        }
        if (e.help[0]) {
            ImGui::Indent();
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 700.0f);
            ImGui::TextDisabled("%s", e.help);
            ImGui::PopTextWrapPos();
            ImGui::Unindent();
        }
        ImGui::PopID();
    }
    if (found == 0) ImGui::TextDisabled("Nothing matches \"%s\".", g_menu_search);
    else if (found > shown) ImGui::TextDisabled("%d more; type more of the name.", found - shown);
}
bool g_quit_ask = false, g_reset_ask = false;

// A header or sidebar entry: a full-width button, coloured when selected.
bool menu_entry(const char* label, bool selected, float width) {
    // docs/493: in the LEGO Battles style the entry is a brick, light when
    // selected and dark otherwise (the style's own button colours, which the
    // skin draws as the game's bars).
    if (g_skin_live) {
        if (!selected)
            ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
        const bool hit = ImGui::Button(label, ImVec2(width, 0));
        if (!selected) ImGui::PopStyleColor();
        return hit;
    }
    const ImVec4 sel(0.16f, 0.42f, 0.86f, 1.0f);
    ImGui::PushStyleColor(ImGuiCol_Button, selected ? sel : ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered,
                          selected ? sel : ImVec4(0.16f, 0.42f, 0.86f, 0.45f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, sel);
    const bool hit = ImGui::Button(label, ImVec2(width, 0));
    ImGui::PopStyleColor(3);
    return hit;
}

bool menu_red_button(const char* label, const char* tip) {
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.62f, 0.12f, 0.12f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.80f, 0.18f, 0.18f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.90f, 0.22f, 0.22f, 1.0f));
    const bool hit = ImGui::Button(label);
    ImGui::PopStyleColor(3);
    if (tip && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip);
    return hit;
}

// The first frame only: LB_PANEL_TAB names the section to open on.
void menu_apply_env_tab() {
    static bool done = false;
    if (done) return;
    done = true;
    const char* want = std::getenv("LB_PANEL_TAB");
    if (!want) return;
    const auto& hs = menu_headers();
    for (int h = 0; h < (int)hs.size(); ++h)
        for (int s = 0; s < (int)hs[h].sections.size(); ++s)
            if (std::strcmp(hs[h].sections[s].id, want) == 0) {
                g_menu_header = h;
                g_menu_section[h] = s;
            }
}

void draw_panels() {
    menu_apply_env_tab();
    const auto& hs = menu_headers();
    if (g_menu_header < 0 || g_menu_header >= (int)hs.size()) g_menu_header = 0;
    const MenuHeader& head = hs[(size_t)g_menu_header];
    int& sec = g_menu_section[g_menu_header];
    if (sec < 0 || sec >= (int)head.sections.size()) sec = 0;

    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize(vp->WorkSize);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0, 0, 0, 0.85f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    const ImGuiWindowFlags full = ImGuiWindowFlags_NoDecoration |
                                  ImGuiWindowFlags_NoMove |
                                  ImGuiWindowFlags_NoSavedSettings;
    if (!ImGui::Begin("LEGO Battles", &g_visible, full)) {
        ImGui::End();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();
        return;
    }
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();

    // The block: the whole window below 1280x800, else 90% of it, and never
    // wider than 16:9 (SoH's rule).
    const float ww = vp->WorkSize.x, wh = vp->WorkSize.y;
    ImVec2 size(ww, wh);
    if (ww > 1280.0f) size.x = std::min(ww * 0.9f, wh * 1.77f);
    if (wh > 800.0f) size.y = wh * 0.9f;
    ImGui::SetCursorPos(ImVec2((ww - size.x) * 0.5f, (wh - size.y) * 0.5f));
    ImGui::BeginChild("lb_menu_block", size, ImGuiChildFlags_None,
                      ImGuiWindowFlags_NoScrollbar);
    const ImGuiStyle& st = ImGui::GetStyle();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    // Header: the categories, then Quit / Reset / Close at the right. The row
    // is drawn at 1.35x, smaller when that does not fit the block (eight
    // categories since SG-0040 ran under Quit in a 1050 px window).
    float head_scale = 1.35f;
    {
        // Text widths at 1x scale with the font; padding and spacing do not.
        ImGui::SetWindowFontScale(1.0f);
        float text = ImGui::CalcTextSize("Reset").x + ImGui::CalcTextSize("Quit").x +
                     ImGui::CalcTextSize("Close").x;
        for (const MenuHeader& h : hs) text += ImGui::CalcTextSize(h.label).x;
        const float fixed = 20.0f * (float)hs.size() + 60.0f + 200.0f * 1.35f +   // + the search box
                            st.ItemSpacing.x * (float)(hs.size() + 3) + st.WindowPadding.x * 2;
        if (text > 0.0f && text * head_scale + fixed > size.x)
            head_scale = std::max(0.8f, (size.x - fixed) / text);
    }
    // docs/493: the LEGO Battles style's font is drawn at whole multiples of
    // its 13-px cell, so the header's scale is one too (the largest that fits).
    if (g_skin_live) {
        const float k = std::max(1.0f, std::round(ImGui::GetStyle().FramePadding.y / 2.0f));
        head_scale = std::max(1.0f, std::floor(head_scale * k + 0.001f)) / k;
    }
    ImGui::SetWindowFontScale(head_scale);
    // The style's own padding in the LEGO Battles style: its buttons are the
    // game's 17-px bars, and a taller frame only stretches them.
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,
                        g_skin_live ? ImGui::GetStyle().FramePadding : ImVec2(10.0f, 6.0f));
    for (int h = 0; h < (int)hs.size(); ++h) {
        if (h) ImGui::SameLine();
        const float w = ImGui::CalcTextSize(hs[h].label).x + 20.0f;
        if (menu_entry(hs[h].label, h == g_menu_header, w)) g_menu_header = h;
    }
    const float search_w = 200.0f * head_scale;
    const float bw = ImGui::CalcTextSize("Reset").x + ImGui::CalcTextSize("Quit").x +
                     ImGui::CalcTextSize("Close").x + 60.0f + st.ItemSpacing.x * 3 + search_w;
    ImGui::SameLine(std::max(ImGui::GetCursorPosX(), size.x - bw - st.WindowPadding.x));
    {
        static bool seeded = false;   // test aid: LB_MENU_SEARCH=<text> types it once
        if (!seeded) {
            seeded = true;
            if (const char* v = std::getenv("LB_MENU_SEARCH")) std::snprintf(g_menu_search, sizeof g_menu_search, "%s", v);
        }
    }
    if (ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_F)) ImGui::SetKeyboardFocusHere();
    ImGui::SetNextItemWidth(search_w);
    ImGui::InputTextWithHint("##menu_search", "Search (Ctrl+F)", g_menu_search, sizeof g_menu_search);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Find a setting by name or description");
    ImGui::SameLine();
    if (menu_red_button("Quit", "Close the game")) g_quit_ask = true;
    ImGui::SameLine();
    if (menu_red_button("Reset", "Restart the game from its title screen (Ctrl+R)"))
        g_reset_ask = true;
    ImGui::SameLine();
    if (ImGui::Button("Close")) g_visible = false;
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Close the menu (Esc)");
    ImGui::PopStyleVar();

    // The rule under the header.
    {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        // docs/493: the game's border blue, thinner, in the LEGO Battles style.
        const float th = g_skin_live ? 2.0f : 4.0f;
        dl->AddRectFilled(p, ImVec2(p.x + size.x - st.WindowPadding.x * 2, p.y + th),
                          g_skin_live ? IM_COL32(41, 74, 180, 255) : IM_COL32(255, 255, 255, 255), th * 0.5f);
        ImGui::Dummy(ImVec2(0, th + st.ItemSpacing.y));
    }

    // Sidebar, rule, section.
    const float sideW = size.x > 1600.0f ? size.x * 0.15f : 200.0f;
    const float bodyH = ImGui::GetContentRegionAvail().y;
    ImGui::BeginChild("lb_menu_side", ImVec2(sideW, bodyH));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,
                        g_skin_live ? ImGui::GetStyle().FramePadding : ImVec2(10.0f, 6.0f));   // docs/493
    for (int s = 0; s < (int)head.sections.size(); ++s)
        if (menu_entry(head.sections[s].label, s == sec, -1.0f)) sec = s;
    ImGui::PopStyleVar();
    ImGui::EndChild();
    ImGui::SetWindowFontScale(1.0f);
    ImGui::SameLine();
    {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float th = g_skin_live ? 2.0f : 4.0f;   // docs/493
        dl->AddRectFilled(p, ImVec2(p.x + th, p.y + bodyH),
                          g_skin_live ? IM_COL32(41, 74, 180, 255) : IM_COL32(255, 255, 255, 255), th * 0.5f);
        ImGui::Dummy(ImVec2(th, bodyH));
    }
    ImGui::SameLine();
    ImGui::BeginChild("lb_menu_body", ImVec2(0, bodyH));
    // A control is a column wide, not the whole body (SoH lays its widgets
    // out in columns): sliders the width of a 3440 window are unreadable.
    ImGui::PushItemWidth(std::min(ImGui::GetContentRegionAvail().x * 0.6f, 460.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 4.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(10.0f, 7.0f));
    if (g_search_focus_frames > 0) --g_search_focus_frames;
    if (g_menu_search[0]) {
        draw_menu_search(hs);
    } else {
        g_menu_id = head.sections[(size_t)sec].id;
        head.sections[(size_t)sec].draw();
        g_menu_id = nullptr;
    }
    ImGui::PopStyleVar(2);
    ImGui::PopItemWidth();
    ImGui::EndChild();

    // Confirmations, as SoH's modals.
    if (g_quit_ask) { ImGui::OpenPopup("Quit LEGO Battles?"); g_quit_ask = false; }
    if (g_reset_ask) { ImGui::OpenPopup("Reset the game?"); g_reset_ask = false; }
    if (ImGui::BeginPopupModal("Quit LEGO Battles?", nullptr,
                               ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted("Are you sure you want to quit?");
        if (menu_red_button("Quit", nullptr)) {
            std::fprintf(stderr, "[lb_overlay] Quit chosen\n");   // BR-0029
            SDL_Event q{};
            q.type = SDL_QUIT;
            SDL_PushEvent(&q);
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    if (ImGui::BeginPopupModal("Reset the game?", nullptr,
                               ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted("Restart from the title screen? Progress since the\n"
                               "game last saved is lost.");
        if (menu_red_button("Reset", nullptr)) {
            lb_request_game_reset();
            g_visible = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::EndChild();
    ImGui::End();
}

}  // namespace

// SG-0052: the spell names for the custom unit Stats tab (lb_unitlab.cpp).
extern "C" const char* lb_spell_label(int id) { return lb_spell_name(id); }
extern "C" int lb_spell_listed(int id) { return lb_spell_offered(id) ? 1 : 0; }

// ---------------------------------------------------------------------------

// docs/413: one message for the player, over the game, until OK or 20 s. Set
// from the emulation thread (a joiner missing the host's mod map), so it is
// handed over under a lock; the same text again does not restart it.
namespace {
std::mutex g_notice_mu;
std::string g_notice, g_notice_shown;
unsigned long long g_notice_until = 0;
void draw_notice() {
    {
        std::lock_guard<std::mutex> lk(g_notice_mu);
        if (!g_notice.empty()) {
            if (g_notice != g_notice_shown) {
                g_notice_shown = g_notice;
                g_notice_until = SDL_GetTicks64() + 20000ull;
            }
            g_notice.clear();
        }
    }
    if (g_notice_shown.empty() || SDL_GetTicks64() > g_notice_until) return;
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + 40.0f),
                            ImGuiCond_Always, ImVec2(0.5f, 0.0f));
    ImGui::SetNextWindowBgAlpha(0.92f);
    if (ImGui::Begin("##lb_notice", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                         ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
                         ImGuiWindowFlags_NoNav)) {
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 34.0f);
        ImGui::TextUnformatted(g_notice_shown.c_str());
        ImGui::PopTextWrapPos();
        if (ImGui::Button("OK")) g_notice_until = 0;
    }
    ImGui::End();
}
}  // namespace

extern "C" void lb_overlay_notice(const char* text) {
    if (!text || !*text) return;
    {
        std::lock_guard<std::mutex> lk(g_notice_mu);
        g_notice = text;
    }
    lb_sfx_notify();   // docs/427
}

extern "C" int lb_setting_auto_rejoin(void) { return g_set.auto_rejoin ? 1 : 0; }
extern "C" int lb_setting_notify_sound(void) { return g_set.notify_sound; }
extern "C" int lb_setting_notify_volume(void) { return g_set.notify_volume; }
// SG-0112: the game's music (0) and effects (1) volume, 0..127; -1 none or off.
extern "C" int lb_volume_remembered(int which) {
    if (!g_set.remember_volumes) return -1;
    return which ? g_set.sfx_volume : g_set.music_volume;
}
extern "C" void lb_volume_remember(int which, int v) {
    if (v < 0) v = 0;
    if (v > 127) v = 127;
    (which ? g_set.sfx_volume : g_set.music_volume) = v;
}

// BR-0047: custom unit sound volume, 0..200 percent. LB_CUNIT_VOLUME forces it.
// docs/479: LB_NATIVE_LOGIC=0|1 forces it.
extern "C" int lb_setting_native_logic(void) {
    static int forced = -2;
    if (forced == -2) {
        const char* v = std::getenv("LB_NATIVE_LOGIC");
        forced = v ? (std::atoi(v) ? 1 : 0) : -1;
    }
    return forced >= 0 ? forced : (g_set.native_logic ? 1 : 0);
}
// docs/484: LB_FASTER_CPU=0|1 forces it.
extern "C" int lb_setting_faster_cpu(void) {
    static int forced = -2;
    if (forced == -2) {
        const char* v = std::getenv("LB_FASTER_CPU");
        forced = v ? (std::atoi(v) ? 1 : 0) : -1;
    }
    return forced >= 0 ? forced : (g_set.faster_cpu ? 1 : 0);
}
// docs/479: LB_BIG_SPRITE_POOL=0|1 forces it.
extern "C" int lb_setting_big_sprite_pool(void) {
    static int forced = -2;
    if (forced == -2) {
        const char* v = std::getenv("LB_BIG_SPRITE_POOL");
        forced = v ? (std::atoi(v) ? 1 : 0) : -1;
    }
    return forced >= 0 ? forced : (g_set.big_sprite_pool ? 1 : 0);
}
// BR-0063: LB_HIDE_FOGGED_SPECIALS=0|1 forces it.
extern "C" int lb_setting_hide_fogged_specials(void) {
    static int forced = -2;
    if (forced == -2) {
        const char* v = std::getenv("LB_HIDE_FOGGED_SPECIALS");
        forced = v ? (std::atoi(v) ? 1 : 0) : -1;
    }
    return forced >= 0 ? forced : (g_set.hide_fogged_specials ? 1 : 0);
}
// BR-0067: LB_OWN_RESEARCH_SOUND=0|1 forces it.
extern "C" int lb_setting_own_research_sound(void) {
    static int forced = -2;
    if (forced == -2) {
        const char* v = std::getenv("LB_OWN_RESEARCH_SOUND");
        forced = v ? (std::atoi(v) ? 1 : 0) : -1;
    }
    return forced >= 0 ? forced : (g_set.own_research_sound ? 1 : 0);
}
extern "C" int lb_setting_cunit_volume(void) {
    static const char* v = std::getenv("LB_CUNIT_VOLUME");
    if (v) return std::max(0, std::min(200, std::atoi(v)));
    return g_set.cunit_volume;
}

extern "C" void lb_overlay_draw(SDL_Window* window, SDL_Renderer* renderer) {
    if (std::getenv("LB_DIAG")) {
        static int t2 = 0;
        if ((t2++ % 60) == 0)
            std::fprintf(stderr, "[lb_diag] draw win=%p ren=%p enhanced=%d wide=%d top_vis=%d top=%dx%d\n",
                         (void*)window, (void*)renderer, (int)g_set.enhanced,
                         (int)g_wide_field, (int)g_top_visible, g_top_w, g_top_h);
    }
    if (!window || !renderer) return;
    g_main_window = window;   // SG-0072
    g_maps_ren = renderer;   // docs/431
    // SG-0130: the fixed window size. Applied when it is turned on or its size
    // changes (not every frame, so a maximise or full screen is not fought);
    // dragging the edges is off while it holds. LB_WINDOW (tests) wins.
    {
        static bool was_on = false;
        static int at_w = 0, at_h = 0;
        static const bool env_size = std::getenv("LB_WINDOW") != nullptr;
        const bool on = g_set.fixed_window && !env_size;
        const int fw = std::clamp(g_set.fixed_window_w, 256, 7680);
        const int fh = std::clamp(g_set.fixed_window_h, 192, 4320);
        if (on && (!was_on || fw != at_w || fh != at_h)) {
            if (SDL_GetWindowFlags(window) & SDL_WINDOW_MAXIMIZED) SDL_RestoreWindow(window);
            SDL_SetWindowResizable(window, SDL_FALSE);
            SDL_SetWindowSize(window, fw, fh);
            // Kept on its display: centred there when it no longer fits where it is.
            const int d = std::max(0, SDL_GetWindowDisplayIndex(window));
            SDL_Rect r{};
            int x = 0, y = 0;
            SDL_GetWindowPosition(window, &x, &y);
            if (SDL_GetDisplayUsableBounds(d, &r) == 0 &&
                (x < r.x || y < r.y || x + fw > r.x + r.w || y + fh > r.y + r.h))
                SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED_DISPLAY(d), SDL_WINDOWPOS_CENTERED_DISPLAY(d));
            std::fprintf(stderr, "[lb_window] fixed window size %dx%d (SG-0130)\n", fw, fh);
            std::fflush(stderr);
            at_w = fw;
            at_h = fh;
        } else if (!on && was_on) {
            SDL_SetWindowResizable(window, SDL_TRUE);
            std::fprintf(stderr, "[lb_window] fixed window size off: resizable again\n");
            std::fflush(stderr);
        }
        was_on = on;
    }
    // Before any panel logic and independent of every panel's visibility, so
    // the band audit's reference dump lands whether or not anything is open.
    // See the note at its definition and docs/291.
    lb_field_bench_tick();  /* legobattles-decomp: docs/325 phase 1 */
    lb_map_dump_tick();
    lb_sfx_tick();   // docs/427: decode the chosen notification sound
    lb_matchpic_tick();   // docs/428: LB_MATCHPIC_TEST only
    upd_startup_tick();   // docs/430: the quiet update check
    news_tick();          // SG-0151: community announcements
    lb_discord_tick();    // docs/430: Discord Rich Presence

    if (g_ready) save_cache_tick();   // docs/388: the save's recent armies

    // Persist when something actually changed, not every frame: this writes
    // a file, and the values only move when a control does.
    {
        static size_t last_hash = 0;
        static int tick = 0;
        if (g_ready && ++tick >= 120) {
            tick = 0;
            // SG-0118: the Unit Lab's sharing name lives in lb_unitlab.cpp;
            // a copy here is what the hash sees and the file keeps.
            if (const char* a = lb_unitlab_author(); a && std::strcmp(a, g_set.unit_author) != 0)
                std::snprintf(g_set.unit_author, sizeof g_set.unit_author, "%s", a);
            size_t h = 1469598103934665603ull;
            const unsigned char* p = (const unsigned char*)&g_set;
            for (size_t i = 0; i < sizeof g_set; ++i) {
                h ^= p[i]; h *= 1099511628211ull;
            }
            // g_wide_field is a LEFTOVER TERM and is kept only so this hash
            // keeps its documented meaning of "everything the autosave
            // covers". It is no longer persisted or loaded -- see the note in
            // Settings -- and after startup it never changes: draw_wide_field
            // sets it once from LB_WIDE_FIELD and the checkbox that used to
            // own it was removed. So it can neither trigger a save nor
            // suppress one; it is inert, not a persisted field this misses.
            h ^= (size_t)(g_wide_field ? 1u : 0u); h *= 1099511628211ull;
            // docs/404: the Balance tab's values live in lb_balance.cpp.
            h ^= (size_t)lb_balance_custom_generation(); h *= 1099511628211ull;
            if (last_hash && h != last_hash) lb_settings_save();
            last_hash = h;
        }
    }

    if (!g_ready) {
        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        // ImGui keeps a pointer, so the string has to outlive this call.
        static std::string ini = settings_path("imgui.ini");
        ImGui::GetIO().IniFilename = ini.c_str();
        lb_settings_load();
        pack_env_aids();       // docs/490: LB_PACK_EXPORT / LB_PACK_IMPORT
        lb_update_cleanup();   // docs/435: the files the last update replaced
        ImGui::StyleColorsDark();
        if (!ImGui_ImplSDL2_InitForSDLRenderer(window, renderer)) {
            std::fprintf(stderr, "[lb_overlay] SDL2 backend init failed\n");
            ImGui::DestroyContext();
            return;
        }
        if (!ImGui_ImplSDLRenderer2_Init(renderer)) {
            std::fprintf(stderr, "[lb_overlay] SDLRenderer2 backend init failed\n");
            ImGui_ImplSDL2_Shutdown();
            ImGui::DestroyContext();
            return;
        }
        g_ready = true;
        // docs/396: text events, for typing on the game's keyboards (SDL2
        // starts them on the desktop already; this does not depend on it).
        SDL_StartTextInput();
        std::fprintf(stderr, "[lb_overlay] ready (F1 or Esc toggles)\n");

        // Prove the binding table gives the port's default layout. The overlay
        // REPLACES frontend.cpp's key_bit(), so if the table were wrong the
        // keyboard would simply stop working -- and no headless test can
        // press a key, because SDL input needs a real window. Checking the
        // mapping directly is the next best thing. (docs/396: the layout is
        // frontend.cpp's with X/Y/R on C/V/E and W/A/S/D as the D-pad; a
        // player's own saved bindings report as a mismatch, which is fine.)
        bindings_init_once();
        {
            struct { int sc; uint16_t bit; } expect[] = {
                {SDL_SCANCODE_Z, 1u << 0},  {SDL_SCANCODE_X, 1u << 1},
                {SDL_SCANCODE_BACKSPACE, 1u << 2}, {SDL_SCANCODE_RETURN, 1u << 3},
                {SDL_SCANCODE_RIGHT, 1u << 4}, {SDL_SCANCODE_LEFT, 1u << 5},
                {SDL_SCANCODE_UP, 1u << 6}, {SDL_SCANCODE_DOWN, 1u << 7},
                {SDL_SCANCODE_E, 1u << 8},  {SDL_SCANCODE_Q, 1u << 9},
                {SDL_SCANCODE_C, 1u << 10}, {SDL_SCANCODE_V, 1u << 11},
                {SDL_SCANCODE_W, 1u << 6},  {SDL_SCANCODE_A, 1u << 5},
                {SDL_SCANCODE_S, 1u << 7},  {SDL_SCANCODE_D, 1u << 4},
            };
            int bad = 0;
            for (const auto& e : expect)
                if ((uint16_t)lb_binding_key_bit(e.sc) != e.bit) ++bad;
            std::fprintf(stderr,
                         "[lb_overlay] key bindings: %d/%d match the shipped "
                         "layout%s\n",
                         (int)(sizeof(expect) / sizeof(expect[0])) - bad,
                         (int)(sizeof(expect) / sizeof(expect[0])),
                         bad ? "  <-- MISMATCH" : "");
        }

        // docs/424: LB_MASTER=host:port, a test aid -- this run's master
        // server alone (a local `wrangler dev`, say), never the public ones.
        if (const char* x = std::getenv("LB_MASTER")) {
            if (const char* c = std::strchr(x, ':')) {
                std::snprintf(g_set.master_host, sizeof g_set.master_host, "%.*s",
                              (int)(c - x), x);
                g_set.master_port = std::atoi(c + 1);
                g_set.master_both = false;
                // BR-0111: LB_TEST_WSS is a local server over HTTPS, so HTTPS stays on.
                g_set.master_https = std::getenv("LB_TEST_WSS") != nullptr;
            }
        }
        // docs/419: LB_EXTRA_SERVER is in place before the self-test runs.
        if (const char* x = std::getenv("LB_EXTRA_SERVER")) {
            if (const char* c = std::strchr(x, ':')) {
                char h[128];
                std::snprintf(h, sizeof h, "%.*s", (int)(c - x), x);
                lb_net_set_extra_server(h, std::atoi(c + 1));
            }
        }
        lb_net_selftest_if_asked();
        lb_net_apply_env_peer();
    }

    // Keep an advertised lobby alive. The server drops it after 90 s, and the
    // overlay is already called every frame, so this is cheaper than a timer
    // thread; the call itself returns immediately unless a beat is due.
    // docs/419: Both lists on and browses king.legobattles.win as well (the
    // Multiplayer tab's second known server), every frame, panel open or not.
    // LB_EXTRA_SERVER=host:port stands in for it (a test aid: two local
    // servers instead of the public ones).
    static const char* extra_env = std::getenv("LB_EXTRA_SERVER");
    if (extra_env && std::strchr(extra_env, ':')) {
        char h[128];
        std::snprintf(h, sizeof h, "%.*s", (int)(std::strchr(extra_env, ':') - extra_env),
                      extra_env);
        lb_net_set_extra_server(h, std::atoi(std::strchr(extra_env, ':') + 1));
    } else if (g_set.master_both) {
        lb_net_set_extra_server("king.legobattles.win", 28555);
    } else {
        lb_net_set_extra_server("", 0);
    }
    lb_net_host_tick((long long)SDL_GetTicks64());
    // The game's own Host and Join screens drive the
    // master server. Every frame, whatever panel is open, for the same reason
    // as the heartbeat above; it returns at once unless the game's network
    // state calls for something.
    // docs/501: Direct IP play leaves the master server out: no advertising,
    // no lobby list; the game's lobby listens on its own while it is open.
    acct_load_once();
    // Test aid: LB_SIGNIN_TEST=1 (with LB_AUTH_TEST_HOST) starts a sign-in at once.
    {
        static bool asked = std::getenv("LB_SIGNIN_TEST") != nullptr;
        if (asked) { asked = false; acct_begin(); }
    }
    // docs/502: a profile name with a slur goes nowhere online.
    const bool name_ok = !lb_name_has_slur(mp_player_name());
    lb_net_direct_tick(g_set.direct_play && name_ok ? 1 : 0);
    lb_net_auto_tick(g_set.master_host, g_set.master_port, mp_player_name(),
                     g_set.auto_advertise && !g_set.direct_play && name_ok ? 1 : 0,
                     g_set.auto_browse && !g_set.direct_play && name_ok ? 1 : 0,
                     (long long)SDL_GetTicks64());

    // Rescale the whole style when asked. ImGui sizes everything in pixels, so
    // a panel authored at 1x is unreadable once the window is scaled up. The
    // style is rebuilt from a pristine copy each time rather than multiplied
    // repeatedly, which would compound rounding on every change.
    // docs/493: the LEGO Battles menu style needs the cartridge, which is not
    // there for the first frames; until it is, the port's style stands and the
    // attempt is repeated once a second. LB_MENU_STYLE=0|1 forces it.
    int& skin_live = g_skin_live;
    {
        static const int env = [] {
            const char* v = std::getenv("LB_MENU_STYLE");
            return v ? (v[0] == '1' ? 1 : 0) : -1;
        }();
        const int want = env >= 0 ? env : g_set.menu_style;
        static unsigned retry = 0;
        if (want != skin_live && (want == 0 || ++retry % 60u == 1u)) g_ui_scale_dirty = true;
    }
    if (g_ui_scale_dirty) {
        g_ui_scale_dirty = false;
        static ImGuiStyle base_style;
        static bool base_saved = false;
        if (!base_saved) { base_style = ImGui::GetStyle(); base_saved = true; }
        static const int env = [] {
            const char* v = std::getenv("LB_MENU_STYLE");
            return v ? (v[0] == '1' ? 1 : 0) : -1;
        }();
        const int want = env >= 0 ? env : g_set.menu_style;
        ImFont* skin_font = nullptr;
        if (want == 1 && lb_skin_prepare(renderer)) skin_font = lb_skin_font();
        if (skin_font) {
            // Whole sizes only: the art and the 13-px font are drawn k x k.
            int k = (int)std::lround(g_ui_scale);
            k = k < 1 ? 1 : (k > 3 ? 3 : k);
            ImGuiStyle st;
            lb_skin_style(&st);
            st.ScaleAllSizes((float)k);
            ImGui::GetStyle() = st;
            ImGui::GetIO().FontGlobalScale = (float)k;
            ImGui::GetIO().FontDefault = skin_font;
            lb_skin_hooks(1);
            if (skin_live != 1)
                std::fprintf(stderr, "[lb_skin] menu style: LEGO Battles at %dx\n", k);
            skin_live = 1;
        } else {
            ImGuiStyle scaled = base_style;
            scaled.ScaleAllSizes(g_ui_scale);
            ImGui::GetStyle() = scaled;
            ImGui::GetIO().FontGlobalScale = g_ui_scale;
            ImGui::GetIO().FontDefault = nullptr;
            lb_skin_hooks(0);
            skin_live = 0;
        }
    }

    ImGui_ImplSDLRenderer2_NewFrame();
    ImGui_ImplSDL2_NewFrame();
    ImGui::NewFrame();
    draw_wide_field(renderer);
    draw_army_scroll();   // docs/450
    draw_top_screen(renderer);
    draw_battlefield(renderer);
    draw_notice();   // docs/413
    draw_gold_panel();   // SG-0036
    draw_lobby_server_label();   // SG-0029
    draw_tas_label();            // SG-0027
    // SG-0016: while Skip the intro screens fast-forwards the boot logos (they
    // ignore input and run on the game's own timers, so the boot is only run
    // faster), cover the window, so the player sees a short loading screen
    // and then the title, not the logos racing past.
    if (lb_boot_skip_wanted()) {
        ImDrawList* fg = ImGui::GetForegroundDrawList();
        const ImVec2 sz = ImGui::GetIO().DisplaySize;
        fg->AddRectFilled(ImVec2(0, 0), sz, IM_COL32(0, 0, 0, 255));
        const char* text = "Loading...";
        const ImVec2 ts = ImGui::CalcTextSize(text);
        fg->AddText(ImVec2((sz.x - ts.x) * 0.5f, (sz.y - ts.y) * 0.5f),
                    IM_COL32(200, 200, 200, 255), text);
    }
    lb_swear_selftest_if_asked();   // docs/415
    bans_roundtrip_if_asked();      // docs/419
    lb_chat_draw(renderer);         // docs/415
    // docs/384: the tabs draw heads with this renderer, and the enemy team
    // and the ban list reach lb_teams.cpp whether or not the panel is open.
    g_team_renderer = renderer;
    {
        // docs/410: LB_ENEMY_TEAM=<9 blueprints, the slots in order> sets the
        // Custom opponent's army once, for a headless test. Test aid only.
        static bool icons_done = false;
        if (const char* p = icons_done ? nullptr : std::getenv("LB_DUMP_ICONS")) {
            unsigned int probe[576];
            if (lb_teams_hud_icon_rgba(0, probe)) icons_done = true;
            if (icons_done) {
                // Test aid (SG-0080): LB_DUMP_ICONS=<bp>,<bp>... writes each unit's
                // 24x24 HUD icon to icon_<bp>.ppm in the working folder, plus a
                // line per colour (DS 15-bit) with its pixel count and box.
                int bp = 0, used = 0;
                while (std::sscanf(p, "%d%n", &bp, &used) == 1) {
                    p += used;
                    if (*p == ',') ++p;
                    unsigned int px[576];
                    if (!lb_teams_hud_icon_rgba(bp, px)) {
                        std::fprintf(stderr, "[lb_icons] %d: no icon\n", bp);
                        continue;
                    }
                    char name[32];
                    std::snprintf(name, sizeof name, "icon_%d.ppm", bp);
                    if (FILE* f = std::fopen(name, "wb")) {
                        std::fprintf(f, "P6 24 24 255\n");
                        for (int i = 0; i < 576; ++i) {
                            const unsigned c = px[i];
                            const unsigned char rgb[3] = {(unsigned char)(c & 0xFF), (unsigned char)((c >> 8) & 0xFF),
                                                          (unsigned char)((c >> 16) & 0xFF)};
                            std::fwrite(rgb, 1, 3, f);
                        }
                        std::fclose(f);
                    }
                    std::fprintf(stderr, "[lb_icons] %d written to %s\n", bp, name);
                }
                std::fflush(stderr);
            }
            }
        static bool enemy_env = false;
        if (!enemy_env) {
            enemy_env = true;
            if (const char* p = std::getenv("LB_ENEMY_TEAM")) {
                int v[LB_TEAM_SLOTS], k = 0, used = 0;
                while (k < LB_TEAM_SLOTS && std::sscanf(p, "%d%n", &v[k], &used) == 1) {
                    p += used;
                    if (*p == ',') ++p;
                    ++k;
                }
                if (k == LB_TEAM_SLOTS)
                    for (int i = 0; i < LB_TEAM_SLOTS; ++i) g_set.enemy_team[i] = v[i];
            }
        }
        // docs/436: LB_PLAYER_TEAM=<9 blueprints> does Set Team once, as soon
        // as the game lets it (a profile loaded, no battle, no army screen).
        // Test aid only.
        static int pt_v[LB_TEAM_SLOTS], pt_state = -1;   // -1 unread, 0 none, 1 waiting, 2 done
        if (pt_state < 0) {
            pt_state = 0;
            if (const char* p = std::getenv("LB_PLAYER_TEAM")) {
                int k = 0, used = 0;
                while (k < LB_TEAM_SLOTS && std::sscanf(p, "%d%n", &pt_v[k], &used) == 1) {
                    p += used;
                    if (*p == ',') ++p;
                    ++k;
                }
                if (k == LB_TEAM_SLOTS) pt_state = 1;
            }
        }
        if (pt_state == 1) {
            // Not team_of: it swaps an invalid team for the King default, and a
            // custom unit (551+) is not a candidate until its cartridge rebuild.
            LbTeam mine;
            for (int i = 0; i < LB_TEAM_SLOTS; ++i) mine.pick[i] = (unsigned short)pt_v[i];
            char why[160] = "";
            static char said[160] = "";
            if (lb_teams_set_team(&mine, why, (int)sizeof why)) pt_state = 2;
            else if (std::strcmp(why, said) != 0) {   // a test aid's refusal, once per reason
                std::snprintf(said, sizeof said, "%s", why);
                std::fprintf(stderr, "[lb_teams] LB_PLAYER_TEAM not set yet: %s\n", why);
                std::fflush(stderr);
            }
        }
        const LbTeam enemy = team_of(g_set.enemy_team);
        lb_teams_set_enemy(&enemy);
        unsigned char bits[24];
        bans_bits(bits);
        lb_teams_set_bans(bits, 24);
        maps_sync_local();   // docs/429
    }
    if (g_visible) draw_panels();
    v2_cmd_tick();          // docs/506: a command key's blue button
    lb_visuals_overlay();   // docs/506: Visuals 2.0's victory fireworks
    ImGui::Render();
    ImDrawData* draw = ImGui::GetDrawData();

    // Prove once, in the log, that geometry actually reached the renderer.
    // "The context initialised" and "the panel is on screen" are different
    // claims, and only the second one matters to a player.
    if (!g_logged_draw && draw && draw->TotalVtxCount > 0) {
        g_logged_draw = true;
        std::fprintf(stderr,
                     "[lb_overlay] drawing: %d vertices, %d indices, %d list(s)"
                     " at %.0fx%.0f\n",
                     draw->TotalVtxCount, draw->TotalIdxCount, draw->CmdListsCount,
                     draw->DisplaySize.x, draw->DisplaySize.y);
    }

    // docs/396: IN WINDOW PIXELS, WHATEVER LOGICAL SIZE THE FRONTEND SET.
    // DS Vanilla presents through SDL_RenderSetLogicalSize, which also scaled
    // this draw: ImGui laid itself out for the whole window and was then drawn
    // at the logical scale (2x on a 1920x1080 screen), so the panel ran off
    // the window and the control to turn Enhanced back on could be out of
    // reach -- a player had to delete settings.json. The logical size is
    // lifted for the overlay and put back after it.
    int lw = 0, lh = 0;
    SDL_RenderGetLogicalSize(renderer, &lw, &lh);
    if (lw > 0 && lh > 0) SDL_RenderSetLogicalSize(renderer, 0, 0);
    g_overlay_renderer = renderer;
    ImGui_ImplSDLRenderer2_RenderDrawData(draw, renderer);
    if (lw > 0 && lh > 0) SDL_RenderSetLogicalSize(renderer, lw, lh);
}

// ---- docs/383: BATTLE SHORTCUTS ------------------------------------------
//
// Space and right-click are bound to quick deselect by default, Mouse 5 opens
// the blue brick menu and Mouse 4 the red/yellow/white one. The first version
// pressed the button on the touchscreen; a shortcut must instead invoke the
// game's own function, not tap the screen.
//
// So a shortcut is only a REQUEST here. lb_patches.cpp runs it in the guest
// (view_update_override): the cartridge's own callback for that button, with
// the arguments its widget manager passes for a click, gated the way its pen
// path gates a click. The touchscreen is not involved: a shortcut works while
// the player is holding a press or dragging a box, and it cannot fall through
// to the field. A button that is not shown (nothing selected, no brick of that
// kind) makes it do nothing.
//
// docs/385: with the Space Criminal Leader selected, 4 on the number row or
// keypad arms Hotwire; 2 with a builder selected picks from its list -- the
// second brick's list, whichever colour the game shows. 1-9 ask for item N of
// that list (kQuickItem + N);
// lb_patches.cpp opens the list with the brick's callback if it is closed and
// then runs the item's, as a player's two taps would.
extern "C" void lb_quick_request(int action);   /* src/lb_patches.cpp */

namespace {
enum QuickAction { kQuickNone = -1, kQuickDeselect = 0, kQuickBlue = 1,
                   kQuickSecond = 2, kQuickItem = 10, kQuickItem2 = 30 };

// 1..9 for the item keys (SG-0049: as bound; the keypad's digits always),
// else 0.
int quick_digit(SDL_Scancode sc) {
    for (int i = 0; i < 9; ++i)
        if (g_set.quick_bind[i] && (int)sc == g_set.quick_bind[i]) return 1 + i;
    if (sc >= SDL_SCANCODE_KP_1 && sc <= SDL_SCANCODE_KP_9)
        return 1 + (int)(sc - SDL_SCANCODE_KP_1);
    return 0;
}

bool quick_in_battle() {
    int cx = 0, cy = 0;
    return lb_field_camera(&cx, &cy) != 0;
}

// Returns true when the event was a shortcut (and so is consumed).
extern "C" int lb_v2_blue_open(void);         // lb_patches.cpp, docs/506
extern "C" int lb_v2_blue_index(int id);
int g_v2_centre_frames = 0;   // frames until the camera goes to the selection
bool g_v2_ctrl_held = false;   // a Ctrl key is down (docs/506's Ctrl+1..3)
extern "C" int lb_v2_selection_minimap(int* lx, int* ly);   // lb_patches.cpp, docs/506
int g_v2_cmd_widget = 0;   // a blue button a command key is waiting to click
int g_v2_cmd_frames = 0;
// Once a frame: click the waiting blue button once its list is open.
void v2_cmd_tick() {
    // Jaime brings the camera to what a selection key picked: once the game
    // has taken the selection, the minimap tap (the game's own) at its first unit.
    if (g_v2_centre_frames > 0 && --g_v2_centre_frames == 0) {
        int lx = 0, ly = 0;
        if (lb_v2_selection_minimap(&lx, &ly)) lb_quick_request(1000 + ly * 96 + lx);
    }
    if (!g_v2_cmd_widget) return;
    if (--g_v2_cmd_frames <= 0) {
        g_v2_cmd_widget = 0;
        return;
    }
    static const bool log = std::getenv("LB_QUICKLOG") != nullptr;
    if (log)
        std::fprintf(stderr, "[lb_v2] command key: widget %d, %d frames left, blue open %d, index %d\n",
                     g_v2_cmd_widget, g_v2_cmd_frames, lb_v2_blue_open(), lb_v2_blue_index(g_v2_cmd_widget));
    if (!lb_v2_blue_open()) return;
    // The list may still be sliding in: wait until it lists the button (or
    // the frames run out -- this unit's list may not have it at all).
    const int n = lb_v2_blue_index(g_v2_cmd_widget);
    if (n <= 0) return;
    lb_quick_request(20 + n);   // blue item n
    g_v2_cmd_widget = 0;
}

// docs/506: the music mute (Jaime's M), read by the SPU mix (spu.cpp).
bool g_music_muted = false;
extern "C" int lb_music_muted(void) { return g_music_muted ? 1 : 0; }

// docs/506, Jaime's middle-drag: where the drag began, and where it is.
bool g_v2_pan_on = false;
int g_v2_pan_x0 = 0, g_v2_pan_y0 = 0, g_v2_pan_x = 0, g_v2_pan_y = 0;
extern "C" int lb_v2_pan_keys(void) {
    if (!g_v2_pan_on) return 0;
    // Grab semantics, as his: drag the mouse left and the view moves right.
    // The KEYINPUT bits: Right 0x10, Left 0x20, Up 0x40, Down 0x80.
    const int dx = g_v2_pan_x - g_v2_pan_x0, dy = g_v2_pan_y - g_v2_pan_y0, dead = 12;
    int bits = 0;
    if (dx < -dead) bits |= 0x10;
    if (dx > dead) bits |= 0x20;
    if (dy < -dead) bits |= 0x80;
    if (dy > dead) bits |= 0x40;
    return bits;
}

// ---- docs/506: Jaime's controls, as the player binds them -------------------
// Is a battle on (its view updating)? Every action but the music needs one;
// outside it a bound key keeps whatever job it otherwise has.
static bool v2_in_battle() {
    static unsigned seq = 0;
    static uint32_t ms = 0;
    if (lb_top_battle_seq() != seq) {
        seq = lb_top_battle_seq();
        ms = SDL_GetTicks();
    }
    return SDL_GetTicks() - ms < 500u;
}
// The action bound to this key event (with its modifiers), or -1.
static int v2_key_action(const SDL_Event* event) {
    if (event->type != SDL_KEYDOWN || event->key.repeat) return -1;
    const int sc = (int)event->key.keysym.scancode;
    const uint16_t mod = event->key.keysym.mod;
    const int v = sc | (((mod & KMOD_CTRL) || g_v2_ctrl_held) ? kV2Ctrl : 0) | ((mod & KMOD_SHIFT) ? kV2Shift : 0) |
                  ((mod & KMOD_ALT) ? kV2Alt : 0);
    for (int i = 0; i < kV2N; ++i)
        if ((g_set.v2_key[i] & 0xFFFF) && g_set.v2_key[i] == v) return i;
    return -1;
}
// Does a bound key take this event in a battle (so F1's menu, say, gives way)?
bool v2_takes_key(const SDL_Event* event) {
    const int a = v2_key_action(event);
    return a >= 0 && (a == kV2Mute || v2_in_battle());
}
static void v2_run(int a) {
    switch (a) {
        case kV2Hero: {   // the camera to the hero, by the game's own minimap tap
            const int local = (int)(bus_read_u32(0x02156A24u + 100u) & 0xFFu);
            int o = 0, c = 0, x = 0, y = 0;
            for (int i = 0; i < 512 && lb_field_entity_at(i, &o, &c, &x, &y); ++i) {
                if (o != local || c != 0) continue;
                float ax = 0.0f, ay = 0.0f;
                lb_field_map_to_minimap(x, y, &ax, &ay);
                const int lx = (int)ax - 136, ly = (int)ay - 40;
                if (lx >= 0 && lx < 96 && ly >= 0 && ly < 96) lb_quick_request(1000 + ly * 96 + lx);
                break;
            }
            break;
        }
        case kV2Mute: g_music_muted = !g_music_muted; break;
        case kV2Stop:
        case kV2Attack:   // the blue list's own button, by its widget id
            g_v2_cmd_widget = a == kV2Stop ? 616 : 619;
            g_v2_cmd_frames = 20;
            if (!lb_v2_blue_open()) lb_quick_request(kQuickBlue);
            break;
        case kV2Unload: lb_quick_request(50 + (733 - 713)); break;   // the first occupant's unload button
        case kV2SelHero: case kV2SelBuilder: case kV2SelArmy:
            lb_quick_request(20000 + (a - kV2SelHero));
            g_v2_centre_frames = 12;   // then the camera to it
            break;
        case kV2Set1: case kV2Set2: case kV2Set3: lb_quick_request(20010 + (a - kV2Set1)); break;
        case kV2Rec1: case kV2Rec2: case kV2Rec3:
            lb_quick_request(20020 + (a - kV2Rec1));
            g_v2_centre_frames = 12;
            break;
        default: break;
    }
}
// The pan: a bound button, or a bound key, held; the drag measured from where
// it began (lb_v2_pan_keys turns it into the d-pad).
static void v2_pan_begin() {
    int x = 0, y = 0;
    SDL_GetMouseState(&x, &y);
    const ImVec2 mp = ImGui::GetIO().MousePos;
    if (mp.x > -1000.0f) {
        x = (int)mp.x;
        y = (int)mp.y;
    }
    g_v2_pan_on = true;
    g_v2_pan_x0 = g_v2_pan_x = x;
    g_v2_pan_y0 = g_v2_pan_y = y;
}
bool v2_event(const SDL_Event* event, const ImGuiIO& io) {
    // Ctrl from its own key events as well as the modifier state: an event
    // pushed into the queue (a test harness, an injector) carries no modifiers.
    if ((event->type == SDL_KEYDOWN || event->type == SDL_KEYUP) &&
        (event->key.keysym.scancode == SDL_SCANCODE_LCTRL || event->key.keysym.scancode == SDL_SCANCODE_RCTRL))
        g_v2_ctrl_held = event->type == SDL_KEYDOWN;
    if (event->type == SDL_MOUSEMOTION && g_v2_pan_on) {
        g_v2_pan_x = event->motion.x;
        g_v2_pan_y = event->motion.y;
    }
    const int pan_key = g_set.v2_key[kV2Pan] & 0xFFFF, pan_btn = g_set.v2_mouse[kV2Pan];
    if (event->type == SDL_KEYUP && pan_key && (int)event->key.keysym.scancode == pan_key && g_v2_pan_on) {
        g_v2_pan_on = false;
        return true;
    }
    if (event->type == SDL_MOUSEBUTTONUP && pan_btn && event->button.button == pan_btn && g_v2_pan_on) {
        g_v2_pan_on = false;
        return true;
    }
    if (event->type == SDL_KEYDOWN && !io.WantCaptureKeyboard) {
        if (event->key.repeat) return v2_key_action(event) >= 0 && v2_in_battle();   // swallow a held key's repeats
        const int a = v2_key_action(event);
        if (a < 0 || (a != kV2Mute && !v2_in_battle())) return false;
        if (a == kV2Pan) v2_pan_begin();
        else if (a != kV2Send) v2_run(a);
        return true;
    }
    if (event->type == SDL_MOUSEBUTTONDOWN && event->button.button != SDL_BUTTON_LEFT && !io.WantCaptureMouse) {
        for (int a = 0; a < kV2N; ++a) {
            if (!g_set.v2_mouse[a] || event->button.button != g_set.v2_mouse[a]) continue;
            if (a == kV2Send) return false;   // the minimaps take it (ImGui)
            if (a != kV2Mute && !v2_in_battle()) return false;
            if (a == kV2Pan) v2_pan_begin();
            else v2_run(a);
            return true;
        }
    }
    if (event->type == SDL_MOUSEBUTTONUP && event->button.button != SDL_BUTTON_LEFT)
        for (int a = 0; a < kV2N; ++a)
            if (g_set.v2_mouse[a] && event->button.button == g_set.v2_mouse[a] && a != kV2Send) return true;
    return false;
}

bool quick_event(const SDL_Event* event, const ImGuiIO& io) {
    // BR-0043: no display-mode test. These are input conveniences that call
    // the game's own widget callbacks, which exist in DS Vanilla as well; only
    // the "Battle shortcuts" setting turns them off.
    if (v2_event(event, io)) return true;   // docs/506: Jaime's controls, as bound
    if (!g_set.quick_keys) return false;
    int action = kQuickNone;
    const int sc = event->type == SDL_KEYDOWN ? (int)event->key.keysym.scancode : -1;
    const bool key = event->type == SDL_KEYDOWN && event->key.repeat == 0 &&
                     !io.WantCaptureKeyboard && lb_binding_key_bit(sc) == 0;   // not a DS button
    if (false) {
    } else if (key && g_set.quick_bind[9] && sc == g_set.quick_bind[9]) {
        action = kQuickDeselect;
    } else if (key && g_set.quick_bind[10] && sc == g_set.quick_bind[10]) {
        action = kQuickBlue;     // SG-0049
    } else if (key && g_set.quick_bind[11] && sc == g_set.quick_bind[11]) {
        action = kQuickSecond;   // SG-0049
    } else if (event->type == SDL_KEYDOWN && event->key.repeat == 0 &&
               quick_digit(event->key.keysym.scancode) &&
               !io.WantCaptureKeyboard &&
               lb_binding_key_bit(event->key.keysym.scancode) == 0) {
        // BR-0033: Shift+N is item 9+N (requests 31..39, lb_patches.cpp).
        action = ((event->key.keysym.mod & KMOD_SHIFT) ? kQuickItem2 : kQuickItem) +
                 quick_digit(event->key.keysym.scancode);
    } else if ((event->type == SDL_MOUSEBUTTONDOWN ||
                event->type == SDL_MOUSEBUTTONUP) && !io.WantCaptureMouse) {
        // SG-0074: as bound (by default right-click deselects, Mouse 5 opens
        // the blue menu, Mouse 4 the second one).
        const int b = event->button.button;
        for (int i = 0; i < 12 && action == kQuickNone; ++i)
            if (b != SDL_BUTTON_LEFT && g_set.quick_mouse[i] == b)
                action = i < 9 ? kQuickItem + 1 + i : i == 9 ? kQuickDeselect : i == 10 ? kQuickBlue : kQuickSecond;
        if (action != kQuickNone && event->type == SDL_MOUSEBUTTONUP)
            return true;   // the release of a shortcut button: nothing more
    }
    if (action == kQuickNone) return false;
    if (quick_in_battle()) lb_quick_request(action);
    return true;
}
}  // namespace

extern "C" bool lb_overlay_event(const SDL_Event* event) {
    if (!g_ready || !event) return false;
    if (top_own_event(event)) return true;   // SG-0072: the Top Screen window

    // docs/415: the text event of the key that opened the chat comes after its
    // key event; it is not part of the message.
    if (event->type == SDL_TEXTINPUT && g_chat_eat_text) {
        g_chat_eat_text = false;
        return true;
    }
    if (event->type == SDL_KEYDOWN && g_chat_eat_text &&
        (int)event->key.keysym.scancode != g_set.chat_key)
        g_chat_eat_text = false;

    // docs/506: binding one of Jaime's controls. A key with the modifiers held
    // (a lone Ctrl, Shift or Alt waits for the key); a mouse button: middle,
    // right, Mouse 4 or 5. Esc cancels, Delete clears. What it takes leaves any
    // other of these, and the shortcuts above, it was on.
    if (g_rebinding_v2 >= 0 && event->type == SDL_KEYDOWN && event->key.repeat == 0) {
        const SDL_Scancode sc = event->key.keysym.scancode;
        if (sc == SDL_SCANCODE_LCTRL || sc == SDL_SCANCODE_RCTRL || sc == SDL_SCANCODE_LSHIFT ||
            sc == SDL_SCANCODE_RSHIFT || sc == SDL_SCANCODE_LALT || sc == SDL_SCANCODE_RALT) {
            if (sc == SDL_SCANCODE_LCTRL || sc == SDL_SCANCODE_RCTRL) g_v2_ctrl_held = true;
            return true;
        }
        if (event->key.keysym.sym != SDLK_ESCAPE) {
            const uint16_t mod = event->key.keysym.mod;
            const int v = sc == SDL_SCANCODE_DELETE ? 0
                          : (int)sc | (((mod & KMOD_CTRL) || g_v2_ctrl_held) ? kV2Ctrl : 0) |
                                ((mod & KMOD_SHIFT) ? kV2Shift : 0) | ((mod & KMOD_ALT) ? kV2Alt : 0);
            for (int i = 0; i < kV2N; ++i)
                if (i != g_rebinding_v2 && v && g_set.v2_key[i] == v) g_set.v2_key[i] = 0;
            for (int i = 0; i < 12; ++i)
                if (v && g_set.quick_bind[i] == v) g_set.quick_bind[i] = 0;
            g_set.v2_key[g_rebinding_v2] = v;
        }
        g_rebinding_v2 = -1;
        return true;
    }
    if (g_rebinding_v2_mouse >= 0) {
        if (event->type == SDL_MOUSEBUTTONDOWN && event->button.button != SDL_BUTTON_LEFT) {
            const int b = event->button.button;
            if (b >= SDL_BUTTON_MIDDLE && b <= SDL_BUTTON_X2) {
                for (int i = 0; i < kV2N; ++i)
                    if (i != g_rebinding_v2_mouse && g_set.v2_mouse[i] == b) g_set.v2_mouse[i] = 0;
                for (int i = 0; i < 12; ++i)
                    if (g_set.quick_mouse[i] == b) g_set.quick_mouse[i] = 0;
                g_set.v2_mouse[g_rebinding_v2_mouse] = b;
            }
            g_rebinding_v2_mouse = -1;
            return true;
        }
        if (event->type == SDL_MOUSEBUTTONUP && event->button.button != SDL_BUTTON_LEFT) return true;
        if (event->type == SDL_KEYDOWN && event->key.repeat == 0) {
            if (event->key.keysym.scancode == SDL_SCANCODE_DELETE) g_set.v2_mouse[g_rebinding_v2_mouse] = 0;
            if (event->key.keysym.scancode == SDL_SCANCODE_DELETE || event->key.keysym.sym == SDLK_ESCAPE) {
                g_rebinding_v2_mouse = -1;
                return true;
            }
        }
        if (event->type == SDL_MOUSEBUTTONDOWN && event->button.button == SDL_BUTTON_LEFT && !ImGui::IsAnyItemHovered())
            g_rebinding_v2_mouse = -1;
    }
    // SG-0074: a shortcut's mouse rebind takes the next middle, right, Mouse 4
    // or Mouse 5 press; a left click elsewhere cancels it, Esc too, Delete clears.
    if (g_rebinding_quick_mouse >= 0 && g_rebinding_quick_mouse < 12) {
        if (event->type == SDL_MOUSEBUTTONDOWN && event->button.button != SDL_BUTTON_LEFT) {
            const int b = event->button.button;
            if (b >= SDL_BUTTON_MIDDLE && b <= SDL_BUTTON_X2) {
                for (int i = 0; i < 12; ++i)
                    if (i != g_rebinding_quick_mouse && g_set.quick_mouse[i] == b)
                        g_set.quick_mouse[i] = 0;   // one button, one shortcut
                for (int i = 0; i < kV2N; ++i)
                    if (g_set.v2_mouse[i] == b) g_set.v2_mouse[i] = 0;   // docs/506
                g_set.quick_mouse[g_rebinding_quick_mouse] = b;
            }
            g_rebinding_quick_mouse = -1;
            return true;
        }
        if (event->type == SDL_MOUSEBUTTONUP && event->button.button != SDL_BUTTON_LEFT) return true;
        if (event->type == SDL_KEYDOWN && event->key.repeat == 0) {
            if (event->key.keysym.scancode == SDL_SCANCODE_DELETE)
                g_set.quick_mouse[g_rebinding_quick_mouse] = 0;
            if (event->key.keysym.scancode == SDL_SCANCODE_DELETE ||
                event->key.keysym.sym == SDLK_ESCAPE) {
                g_rebinding_quick_mouse = -1;
                return true;
            }
        }
        if (event->type == SDL_MOUSEBUTTONDOWN && event->button.button == SDL_BUTTON_LEFT &&
            !ImGui::IsAnyItemHovered())
            g_rebinding_quick_mouse = -1;
    }

    if (event->type == SDL_KEYDOWN && event->key.repeat == 0) {
        const SDL_Keycode k = event->key.keysym.sym;

        // A rebind in progress swallows the next key, INCLUDING F1, so that
        // every key on the keyboard can actually be bound. Esc cancels rather
        // than binding, because a player needs a way out that is not itself a
        // binding.
        if (g_rebinding >= 0 && g_rebinding < kActionCount) {
            if (k != SDLK_ESCAPE) {
                const int sc = (int)event->key.keysym.scancode;
                for (int i = 0; i < kActionCount; ++i)
                    if (i != g_rebinding && g_binding[i] == sc)
                        g_binding[i] = 0;   // one key cannot drive two buttons
                g_binding[g_rebinding] = sc;
            }
            g_rebinding = -1;
            return true;
        }
        // SG-0049: a shortcut's rebind. Esc cancels; Delete leaves it unbound.
        if (g_rebinding_quick >= 0 && g_rebinding_quick < 12) {
            if (k != SDLK_ESCAPE) {
                const int sc = (int)event->key.keysym.scancode;
                const int v = sc == SDL_SCANCODE_DELETE ? 0 : sc;
                for (int i = 0; i < 12; ++i)
                    if (i != g_rebinding_quick && v && g_set.quick_bind[i] == v)
                        g_set.quick_bind[i] = 0;   // one key, one shortcut
                for (int i = 0; i < kV2N; ++i)
                    if (v && g_set.v2_key[i] == v) g_set.v2_key[i] = 0;   // docs/506
                g_set.quick_bind[g_rebinding_quick] = v;
            }
            g_rebinding_quick = -1;
            return true;
        }
        // SG-0012: the swap key's rebind, the same way.
        if (g_rebinding_swap) {
            if (k != SDLK_ESCAPE) {
                const int sc = (int)event->key.keysym.scancode;
                for (int i = 0; i < kActionCount; ++i)
                    if (g_binding[i] == sc) g_binding[i] = 0;   // one key, one job
                g_set.swap_key = sc;
            }
            g_rebinding_swap = false;
            return true;
        }
        // SG-0012: the swap key calls the port's own swap, unless a text field
        // has the keyboard.
        if (g_set.swap_key && (int)event->key.keysym.scancode == g_set.swap_key &&
            !ImGui::GetIO().WantTextInput) {
            lb_request_swap_screens();
            return true;
        }
        // docs/415: the chat key's rebind, the same way.
        if (g_rebinding_chat) {
            if (k != SDLK_ESCAPE) g_set.chat_key = (int)event->key.keysym.scancode;
            g_rebinding_chat = false;
            return true;
        }
        // docs/415: Esc closes an open chat box before it opens the menu.
        if (k == SDLK_ESCAPE && lb_chat_is_open()) {
            lb_chat_close();
            return true;
        }
        // docs/415: the chat key opens the chat box, online only; offline, or
        // while a text field has the keyboard, it is an ordinary key.
        if ((int)event->key.keysym.scancode == g_set.chat_key && lb_chat_online() &&
            !lb_chat_is_open() && !ImGui::GetIO().WantTextInput) {
            lb_chat_open();
            g_chat_eat_text = true;   // the "t" this key types is not the message
            return true;
        }

        // SG-0027: F5 pause/resume, F6 one frame while paused. Offline only,
        // and not when the key is bound to a DS button.
        if (g_set.tas_keys && (k == SDLK_F5 || k == SDLK_F6) &&
            lb_net_guest_state() <= 0 &&
            lb_binding_key_bit((int)event->key.keysym.scancode) == 0) {
            if (k == SDLK_F5) {
                g_tas_paused = !g_tas_paused;
                g_tas_step = false;
            } else if (g_tas_paused) {
                g_tas_step = true;
            }
            return true;
        }

        // docs/506: F1 bound to one of Jaime's controls is that, in a battle;
        // the menu is still on Escape.
        if ((k == SDLK_F1 && !v2_takes_key(event)) || k == SDLK_ESCAPE) {
            g_visible = !g_visible;
            return true;
        }
        // docs/396: Ctrl+R resets the game, as SoH's does.
        if (k == SDLK_r && (event->key.keysym.mod & KMOD_CTRL)) {
            lb_request_game_reset();
            return true;
        }
    }

    if (event->type == SDL_CONTROLLERBUTTONDOWN &&
        g_rebinding_pad >= 0 && g_rebinding_pad < kActionCount) {
        const int b = (int)event->cbutton.button;
        for (int i = 0; i < kActionCount; ++i)
            if (i != g_rebinding_pad && g_pad_binding[i] == b)
                g_pad_binding[i] = -1;   // one button cannot drive two DS buttons
        g_pad_binding[g_rebinding_pad] = b;
        g_rebinding_pad = -1;
        return true;
    }

    // docs/396: TYPING ON THE GAME'S OWN KEYBOARDS. While the profile-name or
    // cheat-code keyboard is the screen, typed characters press its keys --
    // through the keys' own callback, in lb_patches.cpp -- and the letter,
    // digit, Space, Backspace and Enter keys are not DS buttons meanwhile, so
    // typing "wasd" does not also walk the cursor. Not while a panel field
    // has the keyboard.
    if (lb_keyboard_screen_active() &&
        !(g_visible && ImGui::GetIO().WantCaptureKeyboard)) {
        if (event->type == SDL_TEXTINPUT) {
            for (const char* p = event->text.text; *p; ++p)
                if ((unsigned char)*p >= 0x20 && (unsigned char)*p < 0x7F)
                    lb_keyboard_type(*p);
            return true;
        }
        if (event->type == SDL_KEYDOWN || event->type == SDL_KEYUP) {
            const SDL_Scancode sc = event->key.keysym.scancode;
            const bool typing =
                (sc >= SDL_SCANCODE_A && sc <= SDL_SCANCODE_0) ||
                (sc >= SDL_SCANCODE_MINUS && sc <= SDL_SCANCODE_SLASH) ||
                sc == SDL_SCANCODE_SPACE || sc == SDL_SCANCODE_BACKSPACE ||
                sc == SDL_SCANCODE_RETURN || sc == SDL_SCANCODE_KP_ENTER;
            if (typing) {
                if (event->type == SDL_KEYDOWN) {
                    if (sc == SDL_SCANCODE_BACKSPACE) lb_keyboard_type('\b');
                    else if (sc == SDL_SCANCODE_RETURN || sc == SDL_SCANCODE_KP_ENTER)
                        lb_keyboard_type('\r');
                }
                return true;
            }
        }
    }

    // docs/396: the overlay is drawn in window pixels (lb_overlay_draw), but
    // under a logical size (DS Vanilla) SDL hands mouse events over in
    // LOGICAL coordinates -- half the window's on a 1920x1080 screen -- so
    // ImGui's idea of the cursor was elsewhere. Its copy of the event goes back
    // to window pixels; the game's is untouched.
    SDL_Event lb_ev = *event;
    if (g_overlay_renderer) {
        int lw = 0, lh = 0;
        SDL_RenderGetLogicalSize(g_overlay_renderer, &lw, &lh);
        if (lw > 0 && lh > 0) {
            auto to_window = [](int* x, int* y) {
                int wx = *x, wy = *y;
                SDL_RenderLogicalToWindow(g_overlay_renderer, (float)*x, (float)*y,
                                          &wx, &wy);
                *x = wx;
                *y = wy;
            };
            if (lb_ev.type == SDL_MOUSEMOTION)
                to_window(&lb_ev.motion.x, &lb_ev.motion.y);
            else if (lb_ev.type == SDL_MOUSEBUTTONDOWN || lb_ev.type == SDL_MOUSEBUTTONUP)
                to_window(&lb_ev.button.x, &lb_ev.button.y);
        }
    }
    ImGui_ImplSDL2_ProcessEvent(&lb_ev);

    const ImGuiIO& io = ImGui::GetIO();
    if (quick_event(event, io)) return true;   // docs/383
    switch (event->type) {
        case SDL_MOUSEWHEEL:
            // THE WHEEL ZOOMS, which is what a PC RTS does and what this port
            // exists to become. It is bound to the SAME `pixel_scale` the
            // Magnification slider writes, so the two cannot disagree and the
            // value persists with the rest of the settings.
            //
            // Nothing else had to be built for this: frontend.cpp already
            // derives the guest surface from the scale every frame
            // (`win_w / scale`), and the 3D frustum follows from RenderWidth on
            // both axes. Zooming out is bounded by the world, not by this
            // clamp -- the pixel-scale floor beside lb_world_extent() stops it
            // once the whole map is in shot.
            //
            // The panel gets the wheel first: scrolling a settings list must
            // not also zoom the battlefield behind it.
            if (io.WantCaptureMouse) return true;
            if (event->wheel.y != 0 && g_set.wheel_zoom) {
                const float step = event->wheel.y > 0 ? 0.25f : -0.25f;
                float s = g_set.pixel_scale + step;
                if (s < 1.0f) s = 1.0f;
                if (s > 8.0f) s = 8.0f;   // the slider's own range
                g_set.pixel_scale = s;
                return true;
            }
            return false;
        case SDL_MOUSEBUTTONDOWN:
        case SDL_MOUSEBUTTONUP:
        case SDL_MOUSEMOTION:
            return io.WantCaptureMouse;
        case SDL_KEYDOWN:
        case SDL_KEYUP:
        case SDL_TEXTINPUT:
            return io.WantCaptureKeyboard;
        default:
            return false;
    }
}

// docs/484: whether the settings panel is up (the composite is not reused
// then: a setting may change what it shows).
extern "C" int lb_overlay_shown(void) { return g_visible ? 1 : 0; }

extern "C" bool lb_overlay_wants_mouse(void) {
    return g_ready && ImGui::GetIO().WantCaptureMouse;
}

// DELIBERATELY UNUSED, and unlike lb_overlay_wants_mouse above it is not a
// second gate anybody needs to add. Written down because "an exported entry
// point with zero call sites" is exactly the shape that hid the missing
// lb_overlay_shutdown caller, so the next sweep that finds this one should be
// able to stop here instead of re-deriving it.
//
// The keyboard is already fully captured, by event consumption rather than by
// a query:
//
//   * lb_overlay_event returns io.WantCaptureKeyboard for SDL_KEYDOWN,
//     SDL_KEYUP and SDL_TEXTINPUT (the switch above), and
//   * apply_hooks.py inserts `if (lb_overlay_event(&event)) continue;` as the
//     FIRST statement inside the frontend's `while (SDL_PollEvent(&event))`
//     (port/runner/tree/runner/src/frontend.cpp:2034), so a captured key never
//     reaches any of the runner's own handling.
//
// What makes that sufficient for the keyboard and NOT for the mouse is that
// the guest's key feed is purely event-driven, with no polled second route:
//
//   * frontend.cpp's key_bit() -- which this file replaces via
//     lb_binding_key_bit -- has exactly two call sites, frontend.cpp:2063 and
//     :2078, both reading event.key.keysym.scancode inside that same loop, and
//   * there is no SDL_GetKeyboardState or SDL_GetModState anywhere in
//     port/runner/tree/runner/src (grepped, zero hits).
//
// The mouse needed the extra gate because set_touch_from_mouse is a FUNCTION
// three call sites and the self-test paths reach, which is why apply_hooks.py
// calls it "belt and braces". There is no keyboard equivalent of that
// function, so there is nothing for this accessor to guard.
//
// Kept rather than deleted only because it is declared in lb_overlay.h next to
// lb_overlay_wants_mouse and costs nothing; if the header is ever trimmed,
// this is a safe thing to take with it.
extern "C" bool lb_overlay_wants_keyboard(void) {
    return g_ready && ImGui::GetIO().WantCaptureKeyboard;
}

extern "C" void lb_overlay_set_top_pixels(const void* pixels, int width,
                                          int height) {
    g_top_pixels = pixels;
    // LB_DIAG=1 reports what the frontend actually hands over, because the
    // debug server and the window disagreed about whether the top screen
    // was black and only one of them can be right.
    if (std::getenv("LB_DIAG")) {
        static int t = 0;
        if ((t++ % 60) == 0) {
            unsigned long long sum = 0;
            const uint32_t* p = (const uint32_t*)pixels;
            const int n = width * height;
            if (p) for (int i = 0; i < n; i += 7)
                sum += (p[i] & 0xFF) + ((p[i] >> 8) & 0xFF) + ((p[i] >> 16) & 0xFF);
            std::fprintf(stderr, "[lb_diag] top_pixels=%p %dx%d mean=%.1f\n",
                         pixels, width, height,
                         p && n ? (double)sum / (n / 7 * 3) : -1.0);
        }
    }
    g_top_w = width;
    g_top_h = height;
}

namespace {
int g_field_x = 0, g_field_y = 0, g_field_w = 0, g_field_h = 0;
int g_field_guest_w = 256;
int g_field_guest_h = 192;
}  // namespace

extern "C" void lb_overlay_set_field_rect(int x, int y, int w, int h,
                                          int guest_width,
                                          int guest_height) {
    g_field_x = x;
    g_field_y = y;
    g_field_w = w;
    g_field_h = h;
    g_field_guest_w = guest_width > 0 ? guest_width : 256;
    g_field_guest_h = guest_height > 0 ? guest_height : 192;
}

extern "C" int lb_overlay_field_rect(int* x, int* y, int* w, int* h,
                                     int* guest_width, int* guest_height) {
    if (g_field_w <= 0 || g_field_h <= 0) return 0;
    if (x) *x = g_field_x;
    if (y) *y = g_field_y;
    if (w) *w = g_field_w;
    if (h) *h = g_field_h;
    if (guest_width) *guest_width = g_field_guest_w;
    if (guest_height) *guest_height = g_field_guest_h;
    return 1;
}

namespace {
int g_tr_x = 0, g_tr_y = 0, g_tr_w = 0, g_tr_h = 0;   // DS Vanilla's touch screen

// docs/450: a point of the DS bottom screen (256x192, the cartridge's own
// coordinates) in window pixels, and window pixels per DS pixel. Enhanced draws
// the bottom screen in the field rect with the DS screen inside its bands;
// Vanilla in the touch rect.
bool native_to_window(float nx, float ny, float* wx, float* wy, float* scale) {
    if (lb_setting_enhanced() && g_field_w > 0 && g_field_h > 0) {
        const int gw = g_field_guest_w, gh = g_field_guest_h;
        const float sx = (float)g_field_w / (float)gw, sy = (float)g_field_h / (float)gh;
        *wx = (float)g_field_x + (nx + (float)lb_band_left(gw)) * sx;
        *wy = (float)g_field_y + (ny + (float)lb_band_top(gh)) * sy;
        *scale = sx;
        return true;
    }
    if (g_tr_w > 0 && g_tr_h > 0) {
        const float sx = (float)g_tr_w / 256.0f, sy = (float)g_tr_h / 192.0f;
        *wx = (float)g_tr_x + nx * sx;
        *wy = (float)g_tr_y + ny * sy;
        *scale = sx;
        return true;
    }
    return false;
}

// docs/450: the army screen's scroll bar, when a slot's list is longer than its
// five rows. It sits in the screen's empty strip between the swap button and
// the magnifier, beside the grid (CustomizeArmy.bin: the grid is x 112-252,
// y 11-151; the strip x 86-110, y 36-159), in the screen's own blue. Its
// arrows and the wheel move one row; the track pages; the thumb drags. The
// cartridge redraws the list itself (lb_teams.cpp).
void draw_army_scroll() {
    int top = 0, rows = 0;
    if (!lb_teams_army_scroll_info(&top, &rows) || rows <= 5) return;
    float x0, y0, x1, y1, k;
    if (!native_to_window(89.0f, 38.0f, &x0, &y0, &k) || !native_to_window(107.0f, 157.0f, &x1, &y1, &k)) return;
    {
        static int said = 0;
        if (said < 1) {
            ++said;
            std::fprintf(stderr, "[lb_army] scroll bar at %.0f,%.0f-%.0f,%.0f (%.2f px a DS pixel, %s)\n", x0, y0, x1, y1,
                         k, lb_setting_enhanced() ? "Enhanced" : "Vanilla");
            std::fflush(stderr);
        }
    }
    const int max_top = rows - 5;
    ImGuiIO& io = ImGui::GetIO();
    // The wheel over the grid.
    float gx0, gy0, gx1, gy1;
    if (native_to_window(112.0f, 11.0f, &gx0, &gy0, &k) && native_to_window(252.0f, 151.0f, &gx1, &gy1, &k) &&
        io.MousePos.x >= gx0 && io.MousePos.x < gx1 && io.MousePos.y >= gy0 && io.MousePos.y < gy1 &&
        io.MouseWheel != 0.0f && !io.WantCaptureMouse)
        lb_teams_army_scroll(io.MouseWheel > 0.0f ? -1 : 1);

    ImGui::SetNextWindowPos(ImVec2(x0, y0));
    ImGui::SetNextWindowSize(ImVec2(x1 - x0, y1 - y0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    const ImGuiWindowFlags fl = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground |
                                ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav;
    if (ImGui::Begin("##army_scroll", nullptr, fl)) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float w = x1 - x0, h = y1 - y0, btn = 16.0f * k, r = 3.0f * k;
        const ImU32 kFill = IM_COL32(32, 72, 190, 255), kHot = IM_COL32(64, 112, 230, 255),
                    kEdge = IM_COL32(150, 196, 255, 255), kTrack = IM_COL32(12, 28, 90, 220),
                    kThumb = IM_COL32(96, 156, 255, 255), kGlyph = IM_COL32(255, 255, 255, 255);
        auto arrow_button = [&](const char* id, float y, bool up) {
            ImGui::SetCursorScreenPos(ImVec2(x0, y));
            const bool hit = ImGui::InvisibleButton(id, ImVec2(w, btn));
            const bool hot = ImGui::IsItemHovered();
            const bool can = up ? top > 0 : top < max_top;
            dl->AddRectFilled(ImVec2(x0, y), ImVec2(x0 + w, y + btn), can && hot ? kHot : kFill, r);
            dl->AddRect(ImVec2(x0, y), ImVec2(x0 + w, y + btn), kEdge, r, 0, 1.0f * k);
            const float cx = x0 + w * 0.5f, cy = y + btn * 0.5f, a = 4.5f * k;
            const ImU32 g = can ? kGlyph : IM_COL32(150, 170, 220, 255);
            if (up) dl->AddTriangleFilled(ImVec2(cx, cy - a * 0.7f), ImVec2(cx + a, cy + a * 0.6f), ImVec2(cx - a, cy + a * 0.6f), g);
            else dl->AddTriangleFilled(ImVec2(cx - a, cy - a * 0.6f), ImVec2(cx + a, cy - a * 0.6f), ImVec2(cx, cy + a * 0.7f), g);
            if (hit && can) lb_teams_army_scroll(up ? -1 : 1);
        };
        arrow_button("##up", y0, true);
        arrow_button("##down", y1 - btn, false);
        // The track and its thumb.
        const float ty0 = y0 + btn + 2.0f * k, ty1 = y1 - btn - 2.0f * k, th = ty1 - ty0;
        dl->AddRectFilled(ImVec2(x0 + 3.0f * k, ty0), ImVec2(x1 - 3.0f * k, ty1), kTrack, r);
        const float hgt = std::max(8.0f * k, th * 5.0f / (float)rows);
        const float pos = ty0 + (th - hgt) * (float)top / (float)max_top;
        ImGui::SetCursorScreenPos(ImVec2(x0, ty0));
        ImGui::InvisibleButton("##track", ImVec2(w, th));
        static float grab = -1.0f;   // where in the thumb it was taken, or -1
        if (ImGui::IsItemActivated()) {
            const float my = io.MousePos.y;
            if (my >= pos && my < pos + hgt) grab = my - pos;
            else { grab = -1.0f; lb_teams_army_scroll(my < pos ? -4 : 4); }   // a page
        }
        if (ImGui::IsItemActive() && grab >= 0.0f && th > hgt) {
            const float f = (io.MousePos.y - grab - ty0) / (th - hgt);
            const int want = std::clamp((int)(f * (float)max_top + 0.5f), 0, max_top);
            if (want != top) lb_teams_army_scroll(want - top);
        }
        if (!ImGui::IsItemActive()) grab = -1.0f;
        dl->AddRectFilled(ImVec2(x0 + 3.0f * k, pos), ImVec2(x1 - 3.0f * k, pos + hgt), kThumb, r);
        dl->AddRect(ImVec2(x0 + 3.0f * k, pos), ImVec2(x1 - 3.0f * k, pos + hgt), kEdge, r, 0, 1.0f * k);
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
}
}  // namespace

extern "C" void lb_overlay_vanilla_layout(int win_w, int win_h, int w0, int w1,
                                          int* top, int* bot) {
    auto clampf = [](float v) { return v < 0.25f ? 0.25f : v > 2.0f ? 2.0f : v; };
    const float ts = clampf(g_set.top_scale), bs = clampf(g_set.bottom_scale);
    if (w0 < 1) w0 = 256;
    if (w1 < 1) w1 = 256;
    if (win_w < 1) win_w = 1;
    if (win_h < 1) win_h = 1;
    const float tw = (float)w0 * ts, bw = (float)w1 * bs;
    const float th = 192.0f * ts, bh = 192.0f * bs;
    float f = std::min((float)win_w / std::max(tw, bw), (float)win_h / (th + bh));
    const bool equal = std::fabs(ts - 1.0f) < 0.001f && std::fabs(bs - 1.0f) < 0.001f;
    if (equal && f >= 1.0f) f = std::floor(f);   // the DS's own pixels, crisp
    const int tW = std::max(1, (int)(tw * f + 0.5f)), tH = std::max(1, (int)(th * f + 0.5f));
    const int bW = std::max(1, (int)(bw * f + 0.5f)), bH = std::max(1, (int)(bh * f + 0.5f));
    const int y0 = (win_h - (tH + bH)) / 2;
    top[0] = (win_w - tW) / 2; top[1] = y0;      top[2] = tW; top[3] = tH;
    bot[0] = (win_w - bW) / 2; bot[1] = y0 + tH; bot[2] = bW; bot[3] = bH;
    // The touch panel is the screen showing the cartridge's bottom engine: the
    // physical top one while swapped.
    const int* t = lb_screens_swapped() ? top : bot;
    g_tr_x = t[0]; g_tr_y = t[1]; g_tr_w = t[2]; g_tr_h = t[3];
    {   // say it when the layout changes, so a run can be graded by numbers
        static int last[10] = {};
        const int now[10] = {win_w, win_h, top[0], top[1], top[2], top[3], bot[0],
                             bot[1], bot[2], bot[3]};
        if (std::memcmp(last, now, sizeof now) != 0) {
            std::memcpy(last, now, sizeof now);
            std::fprintf(stderr, "[lb_vanilla] window %dx%d: top %d,%d %dx%d, bottom %d,%d "
                         "%dx%d, touch on the %s\n", win_w, win_h, top[0], top[1], top[2],
                         top[3], bot[0], bot[1], bot[2], bot[3],
                         lb_screens_swapped() ? "top" : "bottom");
            std::fflush(stderr);
        }
    }
}

extern "C" int lb_overlay_touch_rect(int* x, int* y, int* w, int* h) {
    if (g_tr_w <= 0 || g_tr_h <= 0) return 0;
    if (x) *x = g_tr_x;
    if (y) *y = g_tr_y;
    if (w) *w = g_tr_w;
    if (h) *h = g_tr_h;
    return 1;
}

extern "C" int lb_overlay_mouse_in_touch_area(int x, int y, int band_left,
                                              int separate) {
    // 256x192 is the DS panel; named here rather than including the frontend's
    // constants, which would drag SDL headers into every user of this one.
    const int kW = 256, kH = 192;
    if (lb_setting_enhanced() && g_field_w > 0 && g_field_h > 0) {
        return x >= g_field_x && x < g_field_x + g_field_w &&
               y >= g_field_y && y < g_field_y + g_field_h;
    }
    if (!lb_setting_enhanced() && !separate && g_tr_w > 0 && g_tr_h > 0)   // BR-0010
        return x >= g_tr_x && x < g_tr_x + g_tr_w && y >= g_tr_y && y < g_tr_y + g_tr_h;
    return x >= band_left && x < band_left + kW && (separate || y >= kH);
}

extern "C" int lb_binding_key_bit(int scancode) {
    bindings_init_once();
    if (scancode == 0) return 0;
    for (int i = 0; i < kActionCount; ++i)
        if (g_binding[i] == scancode) return (int)kActions[i].bit;
    // docs/396: W/A/S/D are the D-pad too -- the camera keys, as the arrows --
    // unless the player bound one of them to a button above.
    switch (scancode) {
        case SDL_SCANCODE_W: return 1 << 6;   // Up
        case SDL_SCANCODE_A: return 1 << 5;   // Left
        case SDL_SCANCODE_S: return 1 << 7;   // Down
        case SDL_SCANCODE_D: return 1 << 4;   // Right
        default: return 0;
    }
}

// SG-0012: the port's own screen swap. It only flips a flag that the engine/
// screen routing (gpu2d.cpp, apply_hooks 0e2) reads when it files a scanline
// and when the compositor maps a screen back to its engine.
extern "C" void lb_request_swap_screens(void) {
    if (g_set.enhanced) {   // SG-0012: Enhanced has no second screen to swap with
        std::fprintf(stderr, "[lb_swap] not in Enhanced; use DS Vanilla\n");
        std::fflush(stderr);
        return;
    }
    const int now = g_screens_swapped.load() ? 0 : 1;
    g_screens_swapped.store(now);
    std::fprintf(stderr, "[lb_swap] screens %s\n", now ? "swapped" : "back to normal");
    std::fflush(stderr);
}
extern "C" int lb_screens_swapped(void) {
    static const bool env_once = [] {   // LB_SWAP=1: start swapped (a test aid)
        const char* v = std::getenv("LB_SWAP");
        if (v && std::atoi(v)) g_screens_swapped.store(1);
        return true;
    }();
    (void)env_once;
    return (!g_set.enhanced && g_screens_swapped.load()) ? 1 : 0;
}

// SG-0016: this machine's "Skip the intro screens" (LB_SKIP_INTRO=0|1 forces it).
extern "C" int lb_setting_skip_intro(void) {
    static int forced = -1;
    static bool read_env = false;
    if (!read_env) {
        read_env = true;
        if (const char* v = std::getenv("LB_SKIP_INTRO")) forced = std::atoi(v) ? 1 : 0;
    }
    return forced >= 0 ? forced : (g_set.skip_intro ? 1 : 0);
}

// docs/396: the menu's Reset. A demo being replayed owns the game, so it is
// refused then, as the battle shortcuts are.
static std::atomic<int> g_reset_req{0};
extern "C" void lb_request_game_reset(void) {
    if (lb_demo_playing()) return;
    g_reset_req.store(1);
}
extern "C" int lb_take_game_reset(void) {
    // LB_TEST_RESET_AT=<seconds>: the menu's Reset, pressed once at that
    // many seconds after start. Test aid only.
    static const char* at = std::getenv("LB_TEST_RESET_AT");
    static bool fired = false;
    if (at && !fired && SDL_GetTicks64() >= (unsigned long long)std::atoi(at) * 1000ull) {
        fired = true;
        std::fprintf(stderr, "[lb_reset] test aid: Reset pressed\n");
        lb_request_game_reset();
    }
    // LB_TEST_RESET_JOINED=<seconds>: the same Reset, that long after this
    // machine has joined a lobby (BR-0014's repro: a joiner that resets and
    // joins again). Test aid only.
    static const char* rj = std::getenv("LB_TEST_RESET_JOINED");
    static unsigned long long joined_at = 0;
    static bool rj_fired = false;
    if (rj && !rj_fired) {
        const int ns = lb_net_guest_state();
        const bool joined = ns == 5;   // a client in the host's lobby
        if (!joined) {
            joined_at = 0;
        } else {
            if (!joined_at) joined_at = SDL_GetTicks64();
            if (SDL_GetTicks64() - joined_at >= (unsigned long long)std::atoi(rj) * 1000ull) {
                rj_fired = true;
                std::fprintf(stderr, "[lb_reset] test aid: Reset pressed in the lobby\n");
                std::fflush(stderr);
                lb_request_game_reset();
            }
        }
    }
    // LB_TEST_QUIT_AT=<seconds>: this process ends then (a host that goes
    // away, for a joiner's leave path). Test aid only.
    static const char* quit_at = std::getenv("LB_TEST_QUIT_AT");
    if (quit_at && SDL_GetTicks64() >= (unsigned long long)std::atoi(quit_at) * 1000ull) {
        std::fprintf(stderr, "[lb_test] quitting now (LB_TEST_QUIT_AT)\n");
        std::fflush(stderr);
        std::_Exit(0);
    }
    return g_reset_req.exchange(0);
}

// docs/396: the multiplayer name lb_patches.cpp writes into the game's
// lobby copies -- the typed one, when "Use the save's profile name" is off;
// 0 (nothing to write) when it is on, so the profile's own name stands.
extern "C" int lb_setting_mp_name(char* out, int cap) {
    if (!out || cap <= 0) return 0;
    out[0] = 0;
    if (g_set.name_from_save || !g_set.player_name[0]) return 0;
    std::snprintf(out, (size_t)cap, "%s", g_set.player_name);
    return (int)std::strlen(out);
}

extern "C" int lb_binding_pad_bit(int button) {
    bindings_init_once();
    if (button < 0) return 0;
    for (int i = 0; i < kActionCount; ++i)
        if (g_pad_binding[i] == button) return (int)kActions[i].bit;
    return 0;
}

extern "C" int lb_setting_balance_patch(void) {
    return play_set().balance_patch;
}

// lb_setting_fit_all and its LB_FIT environment variable are REMOVED.
//
// It survived as an accessor no code called, carrying a comment that said it
// was "kept only so LB_FIT can still force the old behaviour for a comparison
// capture". With no caller, LB_FIT forced nothing: the comment described a
// capability that did not exist, which is worse than no knob at all -- a reader
// setting LB_FIT would have seen no change and had no way to tell why.
//
// Adaptive window size is ONE toggle by design, and the
// reason the choice went away is still true: the surface is sized to the
// window's own aspect (docs/215), so fitting and filling produce the same
// rectangle. lb_setting_enhanced is that one toggle.

extern "C" int lb_setting_enhanced(void) {
    return g_set.enhanced ? 1 : 0;
}

// docs/405: UPnP when hosting.
extern "C" int lb_setting_upnp(void) {
    return g_set.upnp ? 1 : 0;
}

// docs/398: number keys pick from the blue brick's list while it is open.
extern "C" int lb_setting_quick_blue(void) {
    return g_set.quick_keys_blue ? 1 : 0;
}

// BR-0041: extra emulated frames to run per presented frame while Tab turbo is
// on. 0 unless this is an offline single-player battle with no demo recording
// or playing. LB_FF=0 disables, LB_FF=2..8 forces a speed (test aid).
extern "C" int lb_ff_extra_frames(void) {
    static const int env = [] {
        const char* v = std::getenv("LB_FF");
        return v ? std::atoi(v) : -1;
    }();
    if (env == 0) return 0;
    if (env < 0 && !g_set.ff_battle) return 0;
    if (lb_net_guest_state() != 0 && lb_net_guest_state() != -1) return 0;
    if (lb_demo_state() != 0) return 0;
    int cx = 0, cy = 0;
    if (!lb_field_camera(&cx, &cy)) return 0;   // menus already run unpaced
    int n = env > 0 ? env : g_set.ff_speed;
    if (n < 2) n = 2;
    if (n > 8) n = 8;
    return n - 1;
}

// docs/451: HUD lists stay open when the selection shrinks.
extern "C" int lb_setting_tabs_stay_open(void) {
    return g_set.tabs_stay_open ? 1 : 0;
}

// SG-0154 (docs/509): Attack Move. What a tap runs is attack_move_effective
// in lb_patches.cpp (a replay's kind 33, else this).
extern "C" int lb_setting_attack_move(void) {
    static int forced = -2;   // LB_ATTACK_MOVE=0|1 forces it (test aid)
    if (forced == -2) {
        const char* v = std::getenv("LB_ATTACK_MOVE");
        forced = v ? (std::atoi(v) ? 1 : 0) : -1;
    }
    return forced >= 0 ? forced : (g_set.attack_move ? 1 : 0);
}

// docs/351: steady 30 Hz game pacing. Read every VBlank by apply_cadence
// through lb_cadence_effective, which lets an env override and a playing demo
// take precedence.
// docs/387. LB_PALETTE / LB_TILESET force them without the UI (test aids).
// docs/415. LB_SWEAR_FILTER=0|1 forces the filter (a test aid).
extern "C" int lb_setting_swear_filter(void) {
    static int forced = -2;
    if (forced == -2) {
        const char* v = std::getenv("LB_SWEAR_FILTER");
        forced = v ? (std::atoi(v) ? 1 : 0) : -1;
    }
    return forced >= 0 ? forced : (g_set.swear_filter ? 1 : 0);
}
extern "C" int lb_setting_chat_toasts(void) { return g_set.chat_toasts ? 1 : 0; }
extern "C" int lb_setting_fetch_maps(void) { return g_set.fetch_maps ? 1 : 0; }   // docs/420
extern "C" int lb_setting_fast_link(void) { return g_set.fast_link ? 1 : 0; }     // docs/423
extern "C" int lb_setting_match_picture(void) { return g_set.match_picture ? 1 : 0; }   // docs/428
// SG-0035: Action Replay. The hash of the enabled codes (0 when none), whether
// they are in force here, and the per-frame run. OFFLINE ONLY for now: only the
// host sends rules, so a host cannot tell whether its joiners run the same
// codes, and a host with codes against a joiner without them would desync the
// match. The host's hash still travels ('A' page) for a later two-way check.
extern "C" int lb_rules_host_ar_hash(unsigned* out);   /* src/lb_teams.cpp */
extern "C" int lb_ar_hash_live(void) {
    std::lock_guard<std::mutex> lk(g_ar_mu);
    ar_refresh_locked();
    return (int)g_ar_live.hash;
}
extern "C" int lb_ar_active(void) {
    unsigned host = 0;
    const int j = lb_rules_host_ar_hash(&host);
    if (lb_net_guest_state() > 0) return 0;   // hosting or joined: never
    std::lock_guard<std::mutex> lk(g_ar_mu);
    ar_refresh_locked();
    if (g_ar_live.progs.empty()) return 0;
    if (j >= 0 && host != g_ar_live.hash) return 0;
    return 1;
}
extern "C" void lb_ar_apply_frame(void) {
    unsigned host = 0;
    const int j = lb_rules_host_ar_hash(&host);
    if (lb_net_guest_state() > 0) return;   // hosting or joined: never
    std::lock_guard<std::mutex> lk(g_ar_mu);
    ar_refresh_locked();
    if (g_ar_live.progs.empty()) return;
    if (j >= 0 && host != g_ar_live.hash) return;
    int budget = 20000;
    for (const ArProg& p : g_ar_live.progs) ar_run(p, &budget);
}
// The hash for the rules datagram: this machine's enabled set.
extern "C" unsigned lb_setting_ar_hash(void) { return (unsigned)lb_ar_hash_live(); }

// SG-0018: LB_SCORES_OPT_OUT=0|1 forces it (a test aid).
extern "C" int lb_setting_scores_opt_out(void) {
    static const char* v = std::getenv("LB_SCORES_OPT_OUT");
    if (v && *v) return std::atoi(v) ? 1 : 0;
    return g_set.scores_opt_out ? 1 : 0;
}
// docs/443: the player's id, a random 128 bits as 32 hex characters, made the
// first time it is asked for and kept in the settings. It is never shown and goes
// only to the master servers (with a lobby, and with Remove me from the scores).
extern "C" const char* lb_setting_player_key(void) {
    bool ok = std::strlen(g_set.player_id) == 32;
    for (int i = 0; ok && i < 32; ++i) ok = std::isxdigit((unsigned char)g_set.player_id[i]) != 0;
    if (!ok) {
        std::random_device rd;
        static const char* hex = "0123456789abcdef";
        for (int i = 0; i < 32; ++i) g_set.player_id[i] = hex[rd() & 15u];
        g_set.player_id[32] = '\0';
        std::fprintf(stderr, "[lb_scores] made a player id\n");
        std::fflush(stderr);
    }
    return g_set.player_id;
}
extern "C" int lb_setting_discord_status(void) { return g_set.discord_status ? 1 : 0; }   // docs/430
extern "C" int lb_setting_discord_hero(void) { return g_set.discord_hero ? 1 : 0; }
// docs/466 (SG-0056). LB_DISCORD_INVITES=0|1 forces it.
extern "C" int lb_setting_discord_invites(void) {
    static int forced = -2;
    if (forced == -2) {
        const char* v = std::getenv("LB_DISCORD_INVITES");
        forced = v ? (std::atoi(v) ? 1 : 0) : -1;
    }
    return forced >= 0 ? forced : (g_set.discord_invites ? 1 : 0);
}
// docs/419. LB_MASTER_HTTPS=0|1 forces it (a test aid).
// The master server this machine uses (Network > master server), for the
// level editor's community levels.
extern "C" void lb_setting_master(char* host, int cap, int* port) {
    if (host && cap > 0) std::snprintf(host, (size_t)cap, "%s", g_set.master_host);
    if (port) *port = g_set.master_port;
}

extern "C" int lb_setting_master_https(void) {
    static int forced = -2;
    if (forced == -2) {
        const char* v = std::getenv("LB_MASTER_HTTPS");
        forced = v ? (std::atoi(v) ? 1 : 0) : -1;
    }
    return forced >= 0 ? forced : (g_set.master_https ? 1 : 0);
}
extern "C" const char* lb_overlay_player_name(void) { return mp_player_name(); }

// docs/506: Visuals 2.0's cutscene parts. LB_V2_THEATRE / LB_V2_UPSCALE = 0|1
// force them (test aids). The theatre needs Enhanced: DS Vanilla already shows
// the top screen, film and all.
static int lb_env_forced(const char* name) {
    const char* v = std::getenv(name);
    return v ? (std::atoi(v) ? 1 : 0) : -1;
}
extern "C" int lb_setting_v2_movie_theatre(void) {
    static const int forced = lb_env_forced("LB_V2_THEATRE");
    const int on = forced >= 0 ? forced : (g_set.v2_movie_theatre ? 1 : 0);
    return on && g_set.enhanced ? 1 : 0;
}
extern "C" int lb_setting_v2_fireworks(void) {
    static const int forced = lb_env_forced("LB_V2_FIREWORKS");
    return forced >= 0 ? forced : (g_set.v2_fireworks ? 1 : 0);
}
extern "C" int lb_setting_v2_spell_shake(void) {
    static const int forced = lb_env_forced("LB_V2_SHAKE");
    const int on = forced >= 0 ? forced : (g_set.v2_spell_shake ? 1 : 0);
    return on && g_set.enhanced ? 1 : 0;
}
// LB_V2_HUD forces all three parts (test aid).
extern "C" int lb_setting_v2_hud_bar(void) {
    static const int forced = lb_env_forced("LB_V2_HUD");
    const int on = forced >= 0 ? forced : (g_set.v2_hud_bar ? 1 : 0);
    return on && g_set.enhanced ? 1 : 0;
}
extern "C" int lb_setting_v2_hud_minimap(void) {
    static const int forced = lb_env_forced("LB_V2_HUD");
    const int on = forced >= 0 ? forced : (g_set.v2_hud_minimap ? 1 : 0);
    return on && g_set.enhanced ? 1 : 0;
}
extern "C" int lb_setting_v2_hud_card(void) {
    static const int forced = lb_env_forced("LB_V2_HUD");
    const int on = forced >= 0 ? forced : (g_set.v2_hud_card ? 1 : 0);
    return on && g_set.enhanced ? 1 : 0;
}
extern "C" int lb_setting_v2_movie_upscale(void) {
    static const int forced = lb_env_forced("LB_V2_UPSCALE");
    return forced >= 0 ? forced : (g_set.v2_movie_upscale ? 1 : 0);
}

extern "C" int lb_setting_smooth_models(void) {   // docs/411; LB_SMOOTH_MODELS
    static int forced = -2;
    if (forced == -2) {
        const char* v = std::getenv("LB_SMOOTH_MODELS");
        forced = v ? (std::atoi(v) ? 1 : 0) : -1;
    }
    return forced >= 0 ? forced : (g_set.smooth_models ? 1 : 0);
}

extern "C" int lb_setting_res3d(void) {   // docs/434; LB_RES3D=1..4, a test aid
    static int forced = -2;
    if (forced == -2) {
        const char* v = std::getenv("LB_RES3D");
        forced = v ? std::atoi(v) : -1;
        if (forced > 4) forced = 4;
    }
    if (forced >= 1) return forced;
    if (forced == 0) return 1;
    return 1 + (g_set.res3d < 0 ? 0 : g_set.res3d > 3 ? 3 : g_set.res3d);
}

extern "C" int lb_setting_mod_palette(void) {   // docs/410
    static int forced = -2;   // LB_MOD_PALETTE=0..4, a test aid
    if (forced == -2) {
        const char* v = std::getenv("LB_MOD_PALETTE");
        forced = v ? std::atoi(v) : -1;
    }
    const int m = forced >= 0 ? forced : g_set.mod_palette;
    return (m < 0 || m > 4) ? 0 : m;
}

extern "C" int lb_setting_level_palette(void) {
    static const int forced = [] {
        const char* v = std::getenv("LB_PALETTE");
        return v ? std::atoi(v) : -1;
    }();
    const int m = forced >= 0 ? forced : g_set.level_palette;
    return (m < 0 || m > 3) ? 0 : m;
}
// SG-0034: the palette file chosen for a world (0 King, 1 Pirate, 2 Mars), or
// "" for none. LB_CUSTOM_PAL=<file> forces one for every world (test aid).
// SG-0027: see draw_tas_label. LB_TAS_PAUSE_AT=<frame> pauses at that many
// frames held (test aid).
extern "C" int lb_tas_hold_frame(void) {
    if (lb_net_guest_state() > 0) {   // online: never
        g_tas_paused = false;
        g_tas_step = false;
        return 0;
    }
    static long long until = -2;
    static long long frames = 0;
    if (until == -2) {
        const char* v = std::getenv("LB_TAS_PAUSE_AT");
        until = v ? std::atoll(v) : -1;
    }
    ++frames;
    if (until >= 0 && frames == until) g_tas_paused = true;
    if (!g_tas_paused) return 0;
    if (g_tas_step) {
        g_tas_step = false;
        return 0;
    }
    return 1;
}

extern "C" const char* lb_setting_custom_palette(int world) {
    if (const char* v = std::getenv("LB_CUSTOM_PAL")) return v;
    if (world < 0 || world > 2) return "";
    return g_set.custom_pal[world];
}
extern "C" int lb_setting_force_tileset(void) {
    static const int forced = [] {
        const char* v = std::getenv("LB_TILESET");
        return v ? std::atoi(v) : -1;
    }();
    const int m = forced >= 0 ? forced : g_set.force_tileset;
    return (m < 0 || m > 4) ? 0 : m;
}

extern "C" int lb_setting_steady_cadence(void) {
    return g_set.steady_cadence ? 1 : 0;
}

static int hotwire_mode_effective(void);

extern "C" int lb_setting_patch_hotwire_glitch(void) {
    return hotwire_mode_effective() == 1 ? 1 : 0;
}

// BR-0011: while joined these follow the host's 'S' page (lb_teams.cpp).
extern "C" int lb_setting_attack_boost_ranged(void) {
    { LbHostSettings h; if (lb_rules_host_settings(&h) >= 0) return h.attack_boost; }   // BR-0011
    // LB_ATTACKBOOST=1 forces this on without the UI, the same test aid
    // LB_CHEATS, LB_BALANCE and LB_UNLOCKS have. It was the only enhancement
    // without one, which is why it is also the only one whose badge could not
    // be settled by a headless run.
    static int forced = -1;
    if (forced < 0) {
        const char* v = std::getenv("LB_ATTACKBOOST");
        forced = v ? std::atoi(v) : -1;
    }
    const int m = forced >= 0 ? forced : play_set().attack_boost_ranged;
    return m < 0 ? 0 : (m > 2 ? 2 : m);   // docs/433: 2 = not the blast
}

// LB_HOTWIRE_TRANSPORT=<0|1|2> forces the combo without the UI, so mode 1 --
// which is newly implemented and issues guest calls -- can be exercised
// headlessly. Same idiom as LB_HOTWIRE_MODE, LB_FORCE_CAP and LB_MUSIC_MODE.
extern "C" int lb_setting_hotwire_transport(void) {
    { LbHostSettings h; if (lb_rules_host_settings(&h) >= 0) return h.hotwire_transport; }   // BR-0011
    static int forced = -1;
    static bool read_env = false;
    if (!read_env) {
        read_env = true;
        if (const char* v = std::getenv("LB_HOTWIRE_TRANSPORT")) {
            const int n = std::atoi(v);
            if (n >= 0 && n <= 2) forced = n;
        }
    }
    return forced >= 0 ? forced : play_set().hotwire_transport;
}

// docs/406: this machine's EMP-on-transports choice (LB_EMP_TRANSPORTS=0|1
// forces it). The patch runs with lb_patches.cpp's effective value: a
// replay's, else the host's online, else this.
extern "C" int lb_setting_emp_transports(void) {
    static int forced = -2;
    if (forced == -2) {
        const char* v = std::getenv("LB_EMP_TRANSPORTS");
        forced = v ? (std::atoi(v) ? 1 : 0) : -1;
    }
    return forced >= 0 ? forced : (play_set().emp_transports ? 1 : 0);
}

// SG-0077: this machine's choice (LB_MANY_MINES=0|1 forces it); a match runs
// lb_many_mines_live: the host's online (an older host sends no bit: off).
extern "C" int lb_setting_many_mines(void) {
    static int forced = -2;
    if (forced == -2) {
        const char* v = std::getenv("LB_MANY_MINES");
        forced = v ? (std::atoi(v) ? 1 : 0) : -1;
    }
    return forced >= 0 ? forced : (play_set().many_mines ? 1 : 0);
}
extern "C" int lb_many_mines_live(void) {
    const int host = lb_rules_host_flags();
    if (host >= 0) return (host & LB_RULE_MANY_MINES) ? 1 : 0;
    return lb_setting_many_mines();
}

// docs/453: this machine's "stunned heroes can cast" choice (LB_STUN_CAST=0|1
// forces it). The patch runs with lb_stun_cast_live() (lb_patches.cpp): a
// replay's, else the host's online, else this.
extern "C" int lb_setting_stun_cast(void) {
    static int forced = -2;
    if (forced == -2) {
        const char* v = std::getenv("LB_STUN_CAST");
        forced = v ? (std::atoi(v) ? 1 : 0) : -1;
    }
    return forced >= 0 ? forced : (play_set().stun_cast ? 1 : 0);
}

// docs/488: Soldiers Repair Buildings (SG-0111, LB_ANY_REPAIR=0|1 forces it)
// and One Of Each Hero (SG-0107, LB_UNIQUE_HEROES=0|1), this machine's
// choices. What a match runs is lb_any_unit_repairs_live /
// lb_unique_heroes_live (lb_patches.cpp): a replay's, the host's, or these.
extern "C" int lb_setting_any_unit_repairs(void) {
    static int forced = -2;
    if (forced == -2) {
        const char* v = std::getenv("LB_ANY_REPAIR");
        forced = v ? (std::atoi(v) ? 1 : 0) : -1;
    }
    return forced >= 0 ? forced : (play_set().any_unit_repairs ? 1 : 0);
}
// docs/497 (SG-0123): Smarter Unit Movement, this machine's choice
// (LB_SMART_MOVE=0|1 forces it). What a match runs is lb_smart_move_live.
extern "C" int lb_setting_smart_move(void) {
    static int forced = -2;
    if (forced == -2) {
        const char* v = std::getenv("LB_SMART_MOVE");
        forced = v ? (std::atoi(v) ? 1 : 0) : -1;
    }
    return forced >= 0 ? forced : (play_set().smart_move ? 1 : 0);
}
// SG-0127: Fix Thunder Hammer, this machine's choice (LB_THUNDER_FIX=0|1
// forces it). What a match runs is lb_thunder_fix_live (lb_patches.cpp).
extern "C" int lb_setting_thunder_fix(void) {
    static int forced = -2;
    if (forced == -2) {
        const char* v = std::getenv("LB_THUNDER_FIX");
        forced = v ? (std::atoi(v) ? 1 : 0) : -1;
    }
    return forced >= 0 ? forced : (play_set().thunder_fix ? 1 : 0);
}
// SG-0169: Units Board Only Their Own Transports, this machine's choice
// (LB_OWN_TRANSPORTS=0|1 forces it); a match runs lb_own_transports_live.
extern "C" int lb_setting_own_transports(void) {
    static int forced = -2;
    if (forced == -2) {
        const char* v = std::getenv("LB_OWN_TRANSPORTS");
        forced = v ? (std::atoi(v) ? 1 : 0) : -1;
    }
    return forced >= 0 ? forced : (play_set().own_transports ? 1 : 0);
}
// SG-0131: Faster Pathfinding, this machine's choice (LB_FAST_PATH=0|1
// forces it). What a match runs is lb_fast_path_live (lb_patches.cpp).
extern "C" int lb_setting_fast_path(void) {
    static int forced = -2;
    if (forced == -2) {
        const char* v = std::getenv("LB_FAST_PATH");
        forced = v ? (std::atoi(v) ? 1 : 0) : -1;
    }
    return forced >= 0 ? forced : (play_set().fast_path ? 1 : 0);
}
extern "C" int lb_setting_unique_heroes(void) {
    static int forced = -2;
    if (forced == -2) {
        const char* v = std::getenv("LB_UNIQUE_HEROES");
        forced = v ? (std::atoi(v) ? 1 : 0) : -1;
    }
    return forced >= 0 ? forced : (play_set().unique_heroes ? 1 : 0);
}
// The second rule flags a host sends its players ('R' page, lb_teams.cpp).
extern "C" int lb_rules2_local_flags(void) {
    return (lb_setting_any_unit_repairs() ? LB_RULE2_ANY_REPAIR : 0) |
           (lb_setting_unique_heroes() ? LB_RULE2_UNIQUE_HEROES : 0) |
           (lb_setting_smart_move() ? LB_RULE2_SMART_MOVE : 0) |
           (lb_setting_thunder_fix() ? LB_RULE2_THUNDER_FIX : 0) |
           (lb_setting_own_transports() ? LB_RULE2_OWN_TRANSPORTS : 0) |   // SG-0169
           (lb_setting_fast_path() ? LB_RULE2_FAST_PATH : 0);
}

// docs/469: Prevent Phantom Ties, this machine's choice (LB_PHANTOM_GUARD=0|1
// forces it). What a match runs is lb_phantom_guard_live: the host's online.
extern "C" int lb_setting_phantom_guard(void) {
    static int forced = -2;
    if (forced == -2) {
        const char* v = std::getenv("LB_PHANTOM_GUARD");
        forced = v ? (std::atoi(v) ? 1 : 0) : -1;
    }
    return forced >= 0 ? forced : (play_set().phantom_guard ? 1 : 0);
}

// Joined: the host's (its flags carry LB_RULE_OWN_CHEATS when it is Off; an
// older host never sets it, so shared cheats, as before). Not joined: this
// machine's, which is what it sends as a host.
extern "C" int lb_phantom_guard_live(void) {
    const int host = lb_rules_host_flags();
    if (host >= 0) return (host & LB_RULE_OWN_CHEATS) ? 0 : 1;
    return lb_setting_phantom_guard();
}

// docs/408: LB_TRANSPORT_RELEASE=0|1 forces it.
extern "C" int lb_setting_transport_release(void) {
    { LbHostSettings h; if (lb_rules_host_settings(&h) >= 0) return h.transport_release; }   // BR-0011
    static int forced = -2;
    if (forced == -2) {
        const char* v = std::getenv("LB_TRANSPORT_RELEASE");
        forced = v ? (std::atoi(v) ? 1 : 0) : -1;
    }
    return forced >= 0 ? forced : (play_set().transport_release ? 1 : 0);
}

// SG-0032: LB_AI_MORE_MINES=0|1 forces it.
extern "C" int lb_setting_ai_more_mines(void) {
    static int forced = -2;
    if (forced == -2) {
        const char* v = std::getenv("LB_AI_MORE_MINES");
        forced = v ? (std::atoi(v) ? 1 : 0) : -1;
    }
    return forced >= 0 ? forced : (g_set.ai_more_mines ? 1 : 0);
}

// SG-0078: LB_AI_SHIPYARDS=0|1 forces it.
extern "C" int lb_setting_ai_shipyards(void) {
    static int forced = -2;
    if (forced == -2) {
        const char* v = std::getenv("LB_AI_SHIPYARDS");
        forced = v ? (std::atoi(v) ? 1 : 0) : -1;
    }
    return forced >= 0 ? forced : (g_set.ai_shipyards ? 1 : 0);
}

// SG-0071: LB_AI_BRIDGES=0|1 forces it.
extern "C" int lb_setting_ai_bridges(void) {
    static int forced = -2;
    if (forced == -2) {
        const char* v = std::getenv("LB_AI_BRIDGES");
        forced = v ? (std::atoi(v) ? 1 : 0) : -1;
    }
    return forced >= 0 ? forced : (g_set.ai_bridges ? 1 : 0);
}

// SG-0051: LB_AI_CROSS_FIRE=0|1 forces it.
extern "C" int lb_setting_ai_cross_fire(void) {
    static int forced = -2;
    if (forced == -2) {
        const char* v = std::getenv("LB_AI_CROSS_FIRE");
        forced = v ? (std::atoi(v) ? 1 : 0) : -1;
    }
    return forced >= 0 ? forced : (g_set.ai_cross_fire ? 1 : 0);
}

// docs/406: LB_AI_HERO_REBUILD=0|1 forces it.
extern "C" int lb_setting_ai_hero_rebuild(void) {
    static int forced = -2;
    if (forced == -2) {
        const char* v = std::getenv("LB_AI_HERO_REBUILD");
        forced = v ? (std::atoi(v) ? 1 : 0) : -1;
    }
    return forced >= 0 ? forced : (g_set.ai_hero_rebuild ? 1 : 0);
}

// BR-0070: LB_AI_FINISH_UPGRADES=0|1 forces it.
extern "C" int lb_setting_ai_finish_upgrades(void) {
    static int forced = -2;
    if (forced == -2) {
        const char* v = std::getenv("LB_AI_FINISH_UPGRADES");
        forced = v ? (std::atoi(v) ? 1 : 0) : -1;
    }
    return forced >= 0 ? forced : (g_set.ai_finish_upgrades ? 1 : 0);
}

// SG-0089: LB_AI_KEEP_BRIDGES=0|1 forces it.
extern "C" int lb_setting_ai_keep_bridges(void) {
    static int forced = -2;
    if (forced == -2) {
        const char* v = std::getenv("LB_AI_KEEP_BRIDGES");
        forced = v ? (std::atoi(v) ? 1 : 0) : -1;
    }
    return forced >= 0 ? forced : (g_set.ai_keep_bridges ? 1 : 0);
}

// SG-0090: LB_AI_STUCK_BRIDGES=0|1 forces it.
extern "C" int lb_setting_ai_stuck_bridges(void) {
    static int forced = -2;
    if (forced == -2) {
        const char* v = std::getenv("LB_AI_STUCK_BRIDGES");
        forced = v ? (std::atoi(v) ? 1 : 0) : -1;
    }
    return forced >= 0 ? forced : (g_set.ai_stuck_bridges ? 1 : 0);
}

// SG-0146: LB_AI_FEWER_FARMS=0|1 forces it.
extern "C" int lb_setting_ai_fewer_farms(void) {
    static int forced = -2;
    if (forced == -2) {
        const char* v = std::getenv("LB_AI_FEWER_FARMS");
        forced = v ? (std::atoi(v) ? 1 : 0) : -1;
    }
    return forced >= 0 ? forced : (g_set.ai_fewer_farms ? 1 : 0);
}

// SG-0136 (docs/512): LB_AI_GOLD_TREES=0|1 forces it.
extern "C" int lb_setting_ai_gold_trees(void) {
    static int forced = -2;
    if (forced == -2) {
        const char* v = std::getenv("LB_AI_GOLD_TREES");
        forced = v ? (std::atoi(v) ? 1 : 0) : -1;
    }
    return forced >= 0 ? forced : (g_set.ai_gold_trees ? 1 : 0);
}

// SG-0091 (docs/478): LB_AI_TRANSPORTS=0|1 forces it.
extern "C" int lb_setting_ai_transports_on_request(void) {
    static int forced = -2;
    if (forced == -2) {
        const char* v = std::getenv("LB_AI_TRANSPORTS");
        forced = v ? (std::atoi(v) ? 1 : 0) : -1;
    }
    return forced >= 0 ? forced : (g_set.ai_transports_on_request ? 1 : 0);
}

// docs/406: the rule flags a host sends its players (lb_teams.cpp).
extern "C" int lb_rules_local_flags(void) {
    return (lb_setting_emp_transports() ? LB_RULE_EMP_TRANSPORTS : 0) |
           (lb_setting_creatures() ? LB_RULE_CREATURES : 0) |   // docs/410
           (lb_setting_teal() ? LB_RULE_TEAL : 0) |             // docs/412
           (lb_setting_stun_cast() ? LB_RULE_STUN_CAST : 0) |   // docs/453
           (lb_setting_phantom_guard() ? 0 : LB_RULE_OWN_CHEATS) |  // docs/469
           (lb_setting_many_mines() ? LB_RULE_MANY_MINES : 0) |      // SG-0077
           (lb_setting_native_logic() ? LB_RULE_NATIVE_LOGIC : 0) |  // docs/479
           (lb_setting_faster_cpu() ? LB_RULE_FASTER_CPU : 0);       // docs/484
}

// docs/412: Teal team colour. LB_TEAL=0|1 forces it (LB_TEST_TEAL=1 too).
extern "C" int lb_setting_teal(void) {
    static int forced = -2;
    if (forced == -2) {
        const char* v = std::getenv("LB_TEAL");
        forced = v ? (std::atoi(v) ? 1 : 0) : (std::getenv("LB_TEST_TEAL") ? 1 : -1);
    }
    return forced >= 0 ? forced : (g_set.teal_colour ? 1 : 0);
}

// docs/412: 0 the cartridge's teal (default), 1 the port's ramp, 2 (docs/485)
// the cartridge's unused red/dark-blue palette. LB_TEAL_STYLE=0|1|2 forces it.
extern "C" int lb_setting_teal_style(void) {
    static const char* v = std::getenv("LB_TEAL_STYLE");
    const int s = v ? std::atoi(v) : g_set.teal_style;
    return s == 1 || s == 2 ? s : 0;
}

// docs/412: whether colour 6 (teal) is in play. Offline or hosting, this
// machine's setting; joined, the host's rule flag.
extern "C" int lb_teal_live(void) {
    const int host = lb_rules_host_flags();
    if (host >= 0) return (host & LB_RULE_TEAL) ? 1 : 0;
    return lb_setting_teal();
}

// docs/489: the custom team colour (display only). LB_CUSTOM_COLOUR=RRGGBB (or
// #RRGGBB) forces it on in that colour, a test aid; LB_CUSTOM_COLOUR=0 (or
// anything else) forces it off.
namespace {
int g_cc_forced = -2;
unsigned g_cc_forced_rgb = 0;
void custom_colour_env() {
    if (g_cc_forced != -2) return;
    g_cc_forced = -1;
    if (const char* v = std::getenv("LB_CUSTOM_COLOUR")) {
        const char* p = v[0] == '#' ? v + 1 : v;
        char* end = nullptr;
        const unsigned long x = std::strtoul(p, &end, 16);
        if (std::strlen(p) == 6 && end && *end == '\0') {
            g_cc_forced = 1;
            g_cc_forced_rgb = (unsigned)x & 0xFFFFFFu;
        } else {
            g_cc_forced = 0;
        }
    }
}
}  // namespace
extern "C" int lb_setting_custom_colour(unsigned* rgb) {
    custom_colour_env();
    if (g_cc_forced >= 0) {
        if (rgb) *rgb = g_cc_forced_rgb;
        return g_cc_forced;
    }
    if (rgb) *rgb = (unsigned)g_set.custom_colour_rgb & 0xFFFFFFu;
    return g_set.custom_colour ? 1 : 0;
}
// docs/489: the host rule allowing custom colours online. LB_CUSTOM_COLOUR_HOST=0|1 forces it.
extern "C" int lb_setting_custom_colour_host(void) {
    static int forced = -2;
    if (forced == -2) {
        const char* v = std::getenv("LB_CUSTOM_COLOUR_HOST");
        forced = v ? (std::atoi(v) ? 1 : 0) : -1;
    }
    return forced >= 0 ? forced : (g_set.custom_colour_host ? 1 : 0);
}

// docs/437: Tint creatures by team (default on). LB_CREATURE_TINT=0|1 forces it.
extern "C" int lb_setting_creature_portraits(void) { return g_set.creature_portraits ? 1 : 0; }

// SG-0055: team-colour icons in the match picture (default on). LB_MATCHPIC_TINT=0|1 forces it.
extern "C" int lb_setting_match_picture_tint(void) {
    static int forced = -2;
    if (forced == -2) {
        const char* v = std::getenv("LB_MATCHPIC_TINT");
        forced = v ? (std::atoi(v) ? 1 : 0) : -1;
    }
    return forced >= 0 ? forced : (g_set.match_picture_tint ? 1 : 0);
}

// docs/486: LB_CARD_TINT=0|1 forces it.
extern "C" int lb_setting_card_tint(void) {
    static int forced = -2;
    if (forced == -2) {
        const char* v = std::getenv("LB_CARD_TINT");
        forced = v ? (std::atoi(v) ? 1 : 0) : -1;
    }
    return forced >= 0 ? forced : (g_set.card_tint ? 1 : 0);
}

// docs/454: LB_PORTRAIT_TINT=0|1 forces it.
extern "C" int lb_setting_portrait_tint(void) {
    static int forced = -2;
    if (forced == -2) {
        const char* v = std::getenv("LB_PORTRAIT_TINT");
        forced = v ? (std::atoi(v) ? 1 : 0) : -1;
    }
    return forced >= 0 ? forced : (g_set.portrait_tint ? 1 : 0);
}

extern "C" int lb_setting_creature_tint(void) {
    static int forced = -2;
    if (forced == -2) {
        const char* v = std::getenv("LB_CREATURE_TINT");
        forced = v ? (std::atoi(v) ? 1 : 0) : -1;
    }
    return forced >= 0 ? forced : (g_set.creature_tint ? 1 : 0);
}

// docs/410: LB_CREATURES=0|1 forces it.
extern "C" int lb_setting_creatures(void) {
    static int forced = -2;
    if (forced == -2) {
        const char* v = std::getenv("LB_CREATURES");
        forced = v ? (std::atoi(v) ? 1 : 0) : -1;
    }
    return forced >= 0 ? forced : (play_set().creatures ? 1 : 0);
}

// docs/436: this machine's creature slots, packed 4 bits a creature (Wolf low):
// 0 the default, else 1 + the slot. LB_CREATURE_SLOTS=w,r,s forces them, each a
// slot index (0 Hero, 2 Close Combat, 3 Ranged, 4 Mounted, 5-7 Specials) or -1.
// SG-0036: the Gold Rush target (0 the game's own 10,000). LB_GOLD_TARGET=<n>
// forces it (test aid).
extern "C" int lb_setting_gold_rush_target(void) {
    static int forced = -2;
    if (forced == -2) {
        const char* v = std::getenv("LB_GOLD_TARGET");
        forced = v ? std::atoi(v) : -1;
    }
    const int t = forced >= 0 ? forced : g_set.gold_rush_target;
    return (t <= 0 || t > 1000000 || t == 10000) ? 0 : t;
}

extern "C" int lb_setting_creature_slots(void) {
    static int forced = -2;
    if (forced == -2) {
        forced = -1;
        if (const char* v = std::getenv("LB_CREATURE_SLOTS")) {
            int a[4] = {-1, -1, -1, -1};
            std::sscanf(v, "%d,%d,%d,%d", &a[0], &a[1], &a[2], &a[3]);
            forced = 0;
            for (int i = 0; i < 4; ++i) {
                const int c = (a[i] == 0 || (a[i] >= 3 && a[i] <= 7)) ? a[i] + 1 : 0;   // docs/436: Hero (0) only for LB_CREATURE_HERO
                forced |= c << (4 * i);
            }
        }
    }
    if (forced >= 0) return forced;
    return g_set.creature_slot[0] | (g_set.creature_slot[1] << 4) |
           (g_set.creature_slot[2] << 8) | (g_set.creature_slot[3] << 12);
}

// SG-0098 (docs/480): the stock unit whose unlock creature `unit` (169 Wolf,
// 138 Robot, 155 Shark, 153 Monkey) follows on the army screen, or 0 (always
// available). Never a creature or a custom unit: lb_teams_unit_state answers
// for the unit named, and a creature's own answer would be "always".
// LB_CREATURE_UNLOCK=w,r,s,m forces the four (stock indices, 0 none).
extern "C" int lb_setting_creature_unlock_with(int unit) {
    static const int kUnit[4] = {169, 138, 155, 153};   // creature_unlock's order
    static int forced[4] = {-2, -2, -2, -2};
    if (forced[0] == -2) {
        for (int& f : forced) f = -1;
        if (const char* v = std::getenv("LB_CREATURE_UNLOCK"))
            std::sscanf(v, "%d,%d,%d,%d", &forced[0], &forced[1], &forced[2], &forced[3]);
    }
    for (int i = 0; i < 4; ++i) {
        if (unit != kUnit[i]) continue;
        const int u = forced[i] >= 0 ? forced[i] : g_set.creature_unlock[i];
        if (u <= 0 || u > 181) return 0;
        for (int c : kUnit)
            if (u == c) return 0;
        return u;
    }
    return 0;
}

// SG-0102 (docs/480): the studs a won Free Play battle credits, 0 off.
// LB_FREE_PLAY_WIN_STUDS=<n> forces it (test aid).
extern "C" int lb_setting_free_play_win_studs(void) {
    static int forced = -2;
    if (forced == -2) {
        const char* v = std::getenv("LB_FREE_PLAY_WIN_STUDS");
        forced = v ? std::max(0, std::min(10000, std::atoi(v))) : -1;
    }
    return forced >= 0 ? forced : g_set.free_play_win_studs;
}

// SG-0081 (docs/483): the Free Play start the player chose, 0 Automatic or
// 1..4. LB_START_POSITION=<0..8> forces it (test aid; past the map's starts
// the patch clamps, with a log line).
extern "C" int lb_setting_start_position(void) {
    static int forced = -2;
    if (forced == -2) {
        const char* v = std::getenv("LB_START_POSITION");
        forced = v ? std::max(0, std::min(8, std::atoi(v))) : -1;
    }
    return forced >= 0 ? forced : g_set.start_position;
}

// SG-0104 (docs/480): is stock unit `bp` kept out of the Randomizer
// opponent's army? LB_RANDOM_ARMY_BANS=<bp,bp,...> forces the list.
extern "C" int lb_setting_random_army_banned(int bp) {
    static int forced = -2;
    static std::string forced_list;
    if (forced == -2) {
        const char* v = std::getenv("LB_RANDOM_ARMY_BANS");
        forced = v ? 1 : 0;
        if (v) forced_list = v;
    }
    // SG-0120 (docs/494): a custom unit is kept out by its folder name: in
    // random_army_bans_custom, or as a "c:<folder>" entry of the forced list.
    const int ck = lb_cunits_of_battle(bp);
    if (ck >= 0) {
        const char* folder = lb_cunits_folder(ck);
        if (!folder || !*folder) return 0;
        if (forced) {
            for (const std::string& f : split_folders(forced_list.c_str()))
                if (f.size() > 2 && f.compare(0, 2, "c:") == 0 && f.compare(2, std::string::npos, folder) == 0)
                    return 1;
            return 0;
        }
        for (const std::string& f : split_folders(g_set.random_army_bans_custom))
            if (f == folder) return 1;
        return 0;
    }
    const char* p = forced ? forced_list.c_str() : g_set.random_army_bans;
    while (*p) {
        if (*p >= '0' && *p <= '9' && std::atoi(p) == bp) return 1;
        while (*p && *p != ',') ++p;
        if (*p) ++p;
    }
    return 0;
}

// SG-0099 (docs/482): this machine's LEGO Store price for stock unit `unit`,
// or -1 for the game's. LB_STORE_PRICES="unit:price,..." forces the list
// (a test aid).
extern "C" int lb_setting_store_price(int unit) {
    static int forced = -2;
    static std::string forced_list;
    if (forced == -2) {
        const char* v = std::getenv("LB_STORE_PRICES");
        forced = v ? 1 : 0;
        if (v) forced_list = v;
    }
    for (const auto& e : store_prices_parse(forced ? forced_list.c_str() : g_set.store_prices))
        if (e.first == unit) return e.second;
    return -1;
}

// The "Fix Hotwired Healing" checkbox had NO getter: nothing in the port could
// read it. lb_setting_patch_hotwire_glitch is a different control -- it is
// hotwire_mode == 1, "Patch the glitch (specials only)", which filters what
// hotwire may TARGET and says nothing about healing.
extern "C" int lb_setting_fix_monkey_cage(void) {   // docs/385
    return g_set.fix_monkey_cage ? 1 : 0;
}

extern "C" int lb_setting_own_hero_spells(void) {   // docs/385
    return g_set.own_hero_spells ? 1 : 0;
}

// SG-0141 (docs/510): LB_HERO_SHEETS=0|1 forces it (a test aid).
extern "C" int lb_setting_hero_sheets(void) {
    static int forced = -2;
    if (forced == -2) {
        const char* v = std::getenv("LB_HERO_SHEETS");
        forced = v ? (std::atoi(v) ? 1 : 0) : -1;
    }
    return forced >= 0 ? forced : 0;   // held back (docs/508): not from settings.json
}

extern "C" int lb_setting_fix_hotwired_healing(void) {
    { LbHostSettings h; if (lb_rules_host_settings(&h) >= 0) return h.fix_healing; }   // BR-0011
    return play_set().fix_hotwired_healing ? 1 : 0;
}

// LB_HOTWIRE_MODE=<0|1|2> forces the combo without the UI, so the cheat can be
// measured headlessly and without writing the player's settings.json -- the same
// idiom as LB_FORCE_CAP, LB_PIXEL_SCALE and LB_HUDSCALE.
// This machine's Hotwire targets (LB_HOTWIRE_MODE forces it), as recorded.
extern "C" int lb_setting_hotwire_mode(void) {
    { LbHostSettings h; if (lb_rules_host_settings(&h) >= 0) return h.hotwire_mode; }   // BR-0011
    static int forced = -1;
    static bool read_env = false;
    if (!read_env) {
        read_env = true;
        if (const char* v = std::getenv("LB_HOTWIRE_MODE")) {
            const int n = std::atoi(v);
            if (n >= 0 && n <= 2) forced = n;
        }
    }
    return forced >= 0 ? forced : play_set().hotwire_mode;
}

// docs/392: the one the game runs with -- a replay's own, else this machine's.
// It changes what the simulation allows, so a recording carries it.
extern "C" int lb_demo_play_hotwire_mode(void);   /* src/lb_demo.cpp */
static int hotwire_mode_effective(void) {
    const int played = lb_demo_play_hotwire_mode();
    return played >= 0 ? played : lb_setting_hotwire_mode();
}

// SG-0045: this machine's. The game's use of it (hotwire_neutrals_live in
// lb_patches.cpp) takes a replay's value first and only counts in a
// single-player mission.
extern "C" int lb_setting_hotwire_neutrals(void) {
    return g_set.hotwire_neutrals ? 1 : 0;
}

extern "C" int lb_setting_hotwire_anything(void) {
    return hotwire_mode_effective() == 2 ? 1 : 0;
}

extern "C" int lb_setting_cap(int build_limit_class) {
    if (build_limit_class < 0 || build_limit_class >= 10) return 0;
    { LbHostSettings h; if (lb_rules_host_settings(&h) >= 0) return h.caps[build_limit_class]; }   // BR-0011

    // LB_FORCE_CAP=<class>:<value> sets one class without the UI, so a headless
    // run can verify the patch. Test aid only, like LB_AUTOPLAY.
    static int forced_class = -2;
    static int forced_value = 0;
    if (forced_class == -2) {
        forced_class = -1;
        if (const char* spec = std::getenv("LB_FORCE_CAP")) {
            int c = 0, v = 0;
            if (std::sscanf(spec, "%d:%d", &c, &v) == 2 && c >= 0 && c < 10) {
                forced_class = c;
                forced_value = v;
            }
        }
    }
    if (build_limit_class == forced_class) return forced_value;

    return play_set().cap[build_limit_class];
}

extern "C" int lb_setting_cheat(int index) {
    if (index < 0 || index >= kCheatCount) return 0;
    // LB_CHEATS=0,3,17 forces cheats on without the UI, so the wiring can be
    // verified headlessly. Test aid only, exactly like LB_BALANCE above it.
    static unsigned forced = 0u;
    static bool read_env = false;
    if (!read_env) {
        read_env = true;
        if (const char* spec = std::getenv("LB_CHEATS")) {
            const char* p = spec;
            while (*p) {
                if (*p >= '0' && *p <= '9') {
                    int v = 0;
                    while (*p >= '0' && *p <= '9') v = v * 10 + (*p++ - '0');
                    if (v >= 0 && v < 32) forced |= (1u << v);
                } else {
                    ++p;
                }
            }
        }
    }
    // docs/406: a replay runs on the recording's cheats (from sets=3).
    const int played = lb_demo_play_cheats();
    if (played >= 0) return (played >> index) & 1;
    // BR-0011: joined, the host's -- unless the host turned Prevent Phantom
    // Ties off (docs/469), when each machine plays its own, as on a DS.
    if (lb_phantom_guard_live()) {
        LbHostSettings h;
        if (lb_rules_host_settings(&h) >= 0) return (int)((h.cheats >> index) & 1u);
    }
    if (forced & (1u << index)) return 1;
    return play_set().cheat[index] ? 1 : 0;
}

extern "C" int lb_setting_cheat_count(void) { return kCheatCount; }
// BR-0011: joined, the host's cheats apply and the cartridge's own are held off.
extern "C" int lb_setting_cheats_locked(void) {
    return lb_rules_host_settings(nullptr) >= 0 && lb_phantom_guard_live() ? 1 : 0;   // docs/469
}

// docs/406: the cheats as a mask, bit i = flags[i], as recordings carry them.
extern "C" int lb_cheat_mask_live(void) {
    int m = 0;
    for (int i = 0; i < kCheatCount; ++i)
        if (lb_setting_cheat(i)) m |= 1 << i;
    return m;
}

// docs/406: the AI gets the red-brick cheats too (lb_patches.cpp, kAiCheats).
// LB_AI_CHEATS=0|1 forces it. Offline only; a replay's own when replaying.
extern "C" int lb_setting_ai_cheats(void) {
    static int forced = -2;
    if (forced == -2) {
        const char* v = std::getenv("LB_AI_CHEATS");
        // docs/433: 0 me, 1 me and the AI, 2 the AI only.
        forced = v ? std::min(std::max(std::atoi(v), 0), 2) : -1;
    }
    return forced >= 0 ? forced
                       : (g_set.ai_cheats ? (g_set.ai_cheats_only ? 2 : 1) : 0);
}

// SG-0017: the AI casts single-target spells. LB_AI_TAP_SPELLS=0|1 forces it.
// Offline only (lb_patches.cpp applies it only with no network). The single
// accessor for the host-rules page to carry.
extern "C" int lb_setting_ai_tap_spells(void) {
    static int forced = -2;
    if (forced == -2) {
        const char* v = std::getenv("LB_AI_TAP_SPELLS");
        forced = v ? (std::atoi(v) ? 1 : 0) : -1;
    }
    return forced >= 0 ? forced : (g_set.ai_tap_spells ? 1 : 0);
}

// SG-0002: the computer plays the player's side (Free Play, offline).
// LB_AI_SPECTATE=0|1 forces it. lb_patches.cpp applies it only with no network.
extern "C" int lb_setting_ai_spectate(void) {
    static int forced = -2;
    if (forced == -2) {
        const char* v = std::getenv("LB_AI_SPECTATE");
        forced = v ? (std::atoi(v) ? 1 : 0) : -1;
    }
    return forced >= 0 ? forced : (g_set.ai_spectate ? 1 : 0);
}

// docs/414: the extra computer opponents as one number (0 = the game's own
// single opponent): bits 0-1 the extra opponents (0..2), bits 2-4 the second
// opponent's army choice, bits 5-7 the third's (0..5 faction, 6 Custom,
// 7 Randomizer), bit 8 the computers teaming up. LB_AI_OPPONENTS=<1..3>,
// LB_AI_OPP_ARMY=<a>,<b> and LB_AI_OPP_TEAMS=0|1 force the parts. lb_patches.cpp
// applies it only offline; recordings carry it as kind 17.
// SG-0033: the saved team Computer Player 3 fields when its army is Custom;
// 0 (the Enemy Team) when none is chosen or the preset no longer exists.
// LB_AI_OPP_TEAM=<preset name> forces it (test aid).
extern "C" int lb_setting_ai_opp_team(LbTeam* out) {
    const char* env = std::getenv("LB_AI_OPP_TEAM");
    const char* want = env && *env ? env : g_set.ai_opp_team;
    if (!want[0] || !out) return 0;
    for (const TeamPreset& p : presets_parse())
        if (p.name == want) { *out = p.team; return 1; }
    return 0;
}

extern "C" int lb_setting_ai_opp_packed(void) {
    static int n = -2, a0 = -1, a1 = -1, teams = -1;
    if (n == -2) {
        n = -1;
        if (const char* v = std::getenv("LB_AI_OPPONENTS")) n = std::atoi(v);
        if (const char* v = std::getenv("LB_AI_OPP_ARMY")) {
            a0 = std::atoi(v);
            if (const char* c = std::strchr(v, ',')) a1 = std::atoi(c + 1);
        }
        if (const char* v = std::getenv("LB_AI_OPP_TEAMS")) teams = std::atoi(v) ? 1 : 0;
    }
    int opp = n >= 1 ? n : g_set.ai_opponents;
    if (opp < 1) opp = 1;
    if (opp > 2) opp = 2;   // three armies at most (docs/414)
    if (opp == 1) return 0;
    int x0 = a0 >= 0 ? a0 : g_set.ai_opp_army[0];
    int x1 = a1 >= 0 ? a1 : g_set.ai_opp_army[1];
    if (x0 < 0 || x0 > 7) x0 = 2;
    if (x1 < 0 || x1 > 7) x1 = 3;
    const int t = teams >= 0 ? teams : (g_set.ai_opp_teams ? 1 : 0);
    static int col0 = -2;
    if (col0 == -2) {   // LB_AI_OPP_COLOUR=<0..6>: the extra's colour (test aid)
        col0 = -1;
        if (const char* v = std::getenv("LB_AI_OPP_COLOUR")) col0 = std::atoi(v);
    }
    int c0 = col0 >= 0 ? col0 : g_set.ai_opp_colour[0];
    if (c0 < 0 || c0 > 7 || (c0 == 7 && !lb_teal_live())) c0 = 0;
    // At most one extra whatever the source (file, env, recording): docs/414.
    return (opp - 1) | (x0 << 2) | (x1 << 5) | (t << 8) | (c0 << 9) |
           (g_set.ai_opp_colour[1] << 12);
}

// SG-0115 (docs/495): the computer player a HOST seats in an online match,
// packed as lb_overlay.h says (0 off). Test aid LB_CPU_ONLINE=army,colour[,side]
// (army 0..5, colour 0 automatic or 1 + the colour index, side 0..3) forces it
// on with those values; LB_CPU_ONLINE=off forces it off.
extern "C" int lb_setting_cpu_online_packed(void) {
    static int forced = -2, fa = 1, fc = 0, fs = 0;
    if (forced == -2) {
        forced = -1;
        if (const char* v = std::getenv("LB_CPU_ONLINE")) {
            if (!std::strcmp(v, "off") || !std::strcmp(v, "0")) {
                forced = 0;
            } else {
                forced = 1;
                fa = std::atoi(v);
                if (const char* c = std::strchr(v, ',')) {
                    fc = std::atoi(c + 1);
                    if (const char* s = std::strchr(c + 1, ',')) fs = std::atoi(s + 1);
                }
            }
        }
    }
    // HELD BACK (docs/495): online, the computer is seated identically on every
    // machine and stays in sync, but its starting base and units are never
    // created (census: 0 things). Until that is solved it is a test aid only:
    // the menu's choice is ignored and hidden, LB_CPU_ONLINE turns it on.
    const bool on = forced == 1;
    if (!on) return 0;
    int a = forced == 1 ? fa : g_set.cpu_online_army;
    int c = forced == 1 ? fc : g_set.cpu_online_colour;
    int s = forced == 1 ? fs : g_set.cpu_online_side;
    if (a < 0 || a > 5) a = 1;
    if (c < 0 || c > 7 || (c == 7 && !lb_teal_live())) c = 0;
    if (s < 0 || s > 3) s = 0;
    return 1 | (a << 1) | (c << 4) | (s << 7);
}

// Which faction's music a match plays. 0 vanilla (the game untouched),
// 1 random, 2 faction-aligned by builder, 3 map-specific, 4..9 one side
// always (docs/387). Consumed by
// src/lb_music.cpp, which is where the reasoning lives.
extern "C" int lb_setting_music_mode(void) {
    static int forced = -1;
    static bool read_env = false;
    if (!read_env) {
        read_env = true;
        if (const char* v = std::getenv("LB_MUSIC_MODE"))
            forced = std::atoi(v);
    }
    const int m = forced >= 0 ? forced : g_set.music_mode;
    return (m < 0 || m > 9) ? 0 : m;   // docs/387: 4..9 one faction always
}

// SG-0133: close the settings menu (the level editor's "Play this map").
extern "C" void lb_overlay_close(void) { g_visible = false; }

// SG-0128: this machine's own name for LOC string id `id`, copied to `out`;
// 0 when there is none. string_from_id_override (lb_patches.cpp) asks it for
// every string the game fetches, so the parsed list is kept until the setting
// changes. LB_CUSTOM_NAMES="id=text|..." replaces the setting (test aid).
extern "C" int lb_custom_name(int id, char* out, int cap) {
    static char seen[sizeof g_set.custom_names] = "\x01";
    static std::vector<std::pair<int, std::string>> list;
    static const char* forced = std::getenv("LB_CUSTOM_NAMES");
    const char* now = forced ? forced : g_set.custom_names;
    if (!now[0] && list.empty()) return 0;
    if (std::strncmp(seen, now, sizeof seen) != 0) {
        std::snprintf(seen, sizeof seen, "%s", now);
        if (forced) {
            char keep[sizeof g_set.custom_names];
            std::snprintf(keep, sizeof keep, "%s", g_set.custom_names);
            std::snprintf(g_set.custom_names, sizeof g_set.custom_names, "%s", forced);
            list = custom_names_list();
            std::snprintf(g_set.custom_names, sizeof g_set.custom_names, "%s", keep);
        } else {
            list = custom_names_list();
        }
    }
    for (const auto& e : list)
        if (e.first == id) {
            std::snprintf(out, (size_t)cap, "%s", e.second.c_str());
            return 1;
        }
    return 0;
}

// docs/356: what this machine's text calls the Space Criminal Leader, 0 the
// cartridge's own words, 1 Kranxx, 2 Plisken. Read every VBlank by
// apply_leader_name in lb_patches.cpp. LB_LEADER_NAME=<0|1|2> forces it
// without the UI, the same test aid as LB_HOTWIRE_TRANSPORT and LB_MUSIC_MODE.
extern "C" int lb_setting_criminal_leader_name(void) {
    static int forced = -1;
    static bool read_env = false;
    if (!read_env) {
        read_env = true;
        if (const char* v = std::getenv("LB_LEADER_NAME")) {
            const int n = std::atoi(v);
            if (n >= 0 && n <= 2) forced = n;
        }
    }
    const int m = forced >= 0 ? forced : g_set.criminal_leader_name;
    return (m < 0 || m > 2) ? 0 : m;
}

// docs/392: the Pirate Plantation's name, 0 shipped, 1 Hide-Away, 2
// Storehouse. LB_PLANTATION_NAME=<0|1|2> forces it, like LB_LEADER_NAME.
extern "C" int lb_setting_plantation_name(void) {
    static int forced = -1;
    static bool read_env = false;
    if (!read_env) {
        read_env = true;
        if (const char* v = std::getenv("LB_PLANTATION_NAME")) {
            const int n = std::atoi(v);
            if (n >= 0 && n <= 2) forced = n;
        }
    }
    const int m = forced >= 0 ? forced : g_set.plantation_name;
    return (m < 0 || m > 2) ? 0 : m;
}

// docs/425: the cosmetic renames Claw Tank (0), Gemma (1), Broadside (2):
// 0 the cartridge's word, 1 the new one. LB_RENAME_CLAW_TANK / LB_RENAME_GEMMA
// / LB_RENAME_BROADSIDE=<0|1> force them, like LB_LEADER_NAME.
extern "C" int lb_setting_rename(int which) {
    // LB_RENAME_ALL=1 forces every rename on (test aid, SG-0003/SG-0014).
    static const char* const kEnv[11] = {"LB_RENAME_CLAW_TANK", "LB_RENAME_GEMMA",
                                         "LB_RENAME_BROADSIDE", "LB_RENAME_ASSAULT_SHIP",
                                         "LB_RENAME_ATTACK_SHIP", "LB_RENAME_EARTH_TRANSPORT",
                                         "LB_RENAME_ALIEN_TRANSPORT", "LB_RENAME_STARFIGHTER",
                                         "LB_RENAME_STARSHIP1", "LB_RENAME_PIRATE_BUILDINGS",
                                         "LB_RENAME_BOUNTY"};
    static int forced[11] = {-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1};
    static bool read_env = false;
    if (!read_env) {
        read_env = true;
        const char* all = std::getenv("LB_RENAME_ALL");
        for (int i = 0; i < 11; ++i) {
            if (all && std::atoi(all) == 1) forced[i] = 1;
            if (const char* v = std::getenv(kEnv[i])) {
                const int n = std::atoi(v);
                if (n >= 0 && n <= 1) forced[i] = n;
            }
        }
    }
    if (which < 0 || which > 10) return 0;
    const int own[11] = {g_set.rename_claw_tank, g_set.rename_gemma,
                         g_set.rename_broadside, g_set.rename_assault_ship,
                         g_set.rename_attack_ship, g_set.rename_earth_transport,
                         g_set.rename_alien_transport, g_set.rename_starfighter,
                         g_set.rename_starship1, g_set.rename_pirate_buildings,
                         g_set.rename_bounty};
    const int m = forced[which] >= 0 ? forced[which] : own[which];
    return (m < 0 || m > 1) ? 0 : m;
}

// docs/392: Free Play's opening opponent, 0..7 (lb_overlay.cpp's field).
// LB_DEFAULT_OPPONENT=<0..7> forces it.
extern "C" int lb_setting_extra_opponents(void);   // below
extern "C" int lb_setting_default_opponent(void) {
    static int forced = -1;
    static bool read_env = false;
    if (!read_env) {
        read_env = true;
        if (const char* v = std::getenv("LB_DEFAULT_OPPONENT")) {
            const int n = std::atoi(v);
            if (n >= 0 && n <= 7) forced = n;
        }
    }
    const int m = forced >= 0 ? forced : g_set.default_opponent;
    if (m > 5 && !lb_setting_extra_opponents()) return 1;   // the game's Wizard
    return (m < 0 || m > 7) ? 1 : m;
}

extern "C" int lb_setting_lobby_map_fix(void) { return g_set.lobby_map_fix ? 1 : 0; }
extern "C" int lb_setting_mod_maps(void) { return g_set.mod_maps ? 1 : 0; }

// docs/384: LB_EXTRA_OPPONENTS=0|1 forces it.
extern "C" int lb_setting_extra_opponents(void) {
    static int forced = -2;
    if (forced == -2) {
        const char* v = std::getenv("LB_EXTRA_OPPONENTS");
        forced = v ? (std::atoi(v) ? 1 : 0) : -1;
    }
    return forced >= 0 ? forced : (g_set.extra_opponents ? 1 : 0);
}

extern "C" float lb_setting_pixel_scale(void) {
    static float forced = -1.0f;
    static bool read_env = false;
    if (!read_env) {
        read_env = true;
        if (const char* v = std::getenv("LB_PIXEL_SCALE"))
            forced = (float)std::atof(v);
    }
    // docs/409: LB_TEST_ZOOM=<call>:<scale>,... changes the zoom as the wheel
    // does, at the given call of this function (one per presented frame), so
    // a recording with zoom in it can be made without input. Test aid only.
    static std::vector<std::pair<unsigned, float>> zooms;
    static bool zoom_env = false;
    static unsigned calls = 0;
    if (!zoom_env) {
        zoom_env = true;
        if (const char* p = std::getenv("LB_TEST_ZOOM")) {
            unsigned at = 0;
            float sc = 0.0f;
            int used = 0;
            while (std::sscanf(p, "%u:%f%n", &at, &sc, &used) == 2) {
                zooms.emplace_back(at, sc);
                p += used;
                if (*p == ',') ++p;
            }
        }
    }
    ++calls;
    for (const auto& z : zooms)
        if (z.first == calls) g_set.pixel_scale = z.second;
    const float s = forced > 0.0f ? forced : g_set.pixel_scale;
    return s < 1.0f ? 1.0f : (s > 16.0f ? 16.0f : s);
}

extern "C" float lb_setting_hud_scale(void) {
    static float forced = -1.0f;
    static bool read_env = false;
    if (!read_env) {
        read_env = true;
        if (const char* v = std::getenv("LB_HUDSCALE"))
            forced = (float)std::atof(v);
    }
    if (forced > 0.0f) return forced;
    return g_set.hud_scale;
}

extern "C" int lb_setting_hud_anchor(void) {
    // LB_HUDANCHOR=0 forces it off headlessly, so a capture can be taken
    // with and without the move and the two compared -- the same test aid as
    // LB_CHEATS and LB_BALANCE.
    static int forced = -1;
    if (forced < 0) {
        const char* v = std::getenv("LB_HUDANCHOR");
        forced = v ? std::atoi(v) : -1;
    }
    if (forced >= 0) return forced ? 1 : 0;
    // NOT a setting of its own. Anchoring the HUD is part of making the
    // window size work, not a separate feature to opt into -- so it follows
    // Enhanced. The env override stays for A/B captures.
    return lb_setting_enhanced();
}

// A DEVELOPER A/B KNOB, DELIBERATELY ENV-ONLY. Not a player setting, and this
// is the evidence for keeping it out of the panel rather than an omission.
//
// THE OLD COMMENT HERE IS RETRACTED. It said LB_VIEW_WIDTH and LB_FORCE_WIDTH
// are two halves of one feature -- "both are needed: a wider view with a 256 px
// raster has nowhere to put the extra columns" -- and that is measurably false.
// docs/183 captured the same point of the same save with the raster ALREADY
// widened (LB_FORCE_WIDTH=448, LB_BG_EXTEND=1), with and without this patch:
//
//     stock descriptor (32 wide): content reaches x=356 of 448
//     patched         (56 wide): content reaches x=356 of 448
//     difference: 171 pixels of 86016, all in the centre where units animate
//
// docs/192 repeated it and got output that is byte-identical, "the same five
// bands, to the column". So the two are not complements; the raster half is the
// whole of what a player sees, and this one is not needed for it.
//
// WHAT IT ACTUALLY DOES. 020333A4 is the width immediate of the cartridge's
// Set_View_Dimensions, and the setter reallocates from it, so patching it does
// work -- it correctly resizes the FOG/VISIBILITY viewport and nothing else.
// Read live with LB_VIEW_WIDTH=448 (docs/192, docs/202): the object at 02151F28
// goes stride 4 -> 7, width 0x20 -> 0x38, row table reallocated 02245258 ->
// 022452A0. And that changes no pixels, because the fog draw loop is still
// hard-coded to tx < 0x20 (docs/202), so a wider mask alone was never going to
// draw wider fog. docs/183's own verdict: "it correctly widens the fog viewport
// and, on its own, does nothing a player would see."
//
// WHAT SUPERSEDES IT for the thing a player wants. The widened picture is the
// adaptive path, and it is host-side: lb_setting_enhanced gates the whole
// feature (docs/239 counts 9 sites across 3 files), lb_widemap.cpp supplies the
// tile entries for the widened columns out of a host array, apply_cull_width
// moves the entity gather rect, and lb_setting_pixel_scale decides how much
// field a given window buys. None of those need this.
//
// AND IT IS NOT HARMLESS, which is what settles it. docs/231 tried it as a
// hypothesis for the out-of-band click refusal, twice (2026-09-05,
// 2026-09-06): LB_VIEW_WIDTH=392 left the left band at 0 of 10 selections
// against 3 of 10 in band, and widening to 512 "leaves the band at 0 of 4 AND
// DEGRADES THE IN-BAND CONTROL to 2 of 4, so it is neither the guard nor
// harmless". A knob that measurably makes selection WORSE inside the native
// columns is not something to hand a player a slider for.
//
// NOT ESTABLISHED, and stated rather than guessed: whether it can desync a
// multiplayer game. It is unlike every other widescreen control in this file --
// it rewrites a GUEST INSTRUCTION (bus_write_u32 at 020333A4, apply_view_width
// in lb_patches.cpp), so docs/85's argument that the port's rendering changes
// are client-local does not cover it, and nothing has tested two clients
// disagreeing about it. Settling that would need a two-instance lockstep run
// with the variable set on one side only. Until then, env-only is also the
// conservative answer.
extern "C" int lb_setting_view_width(void) {
    static int px = -1;
    if (px < 0) {
        const char* v = std::getenv("LB_VIEW_WIDTH");
        px = v ? std::atoi(v) : 0;
    }
    return px;
}

extern "C" int lb_setting_unlock_units(void) {
    // LB_UNLOCKS=units,extras forces these on headlessly, like LB_CHEATS.
    static int forced = -1;
    if (forced < 0) {
        const char* spec = std::getenv("LB_UNLOCKS");
        forced = (spec && std::strstr(spec, "units")) ? 1 : 0;
    }
    return (g_set.unlock_units || forced) ? 1 : 0;
}

extern "C" int lb_setting_unlock_extras(void) {
    static int forced = -1;
    if (forced < 0) {
        const char* spec = std::getenv("LB_UNLOCKS");
        forced = (spec && std::strstr(spec, "extras")) ? 1 : 0;
    }
    return (g_set.unlock_extras || forced) ? 1 : 0;
}

// docs/407: every unlock category by number, LB_UNLOCKS=<words> forcing them
// (units, extras, maps, art, campaigns, or all).
extern "C" int lb_setting_unlock(int kind) {
    static const char* const kWord[LB_UNLOCK_KINDS] = {
        "units", "extras", "maps", "art", "campaigns"};
    if (kind < 0 || kind >= LB_UNLOCK_KINDS) return 0;
    static int forced = -1;
    if (forced < 0) {
        forced = 0;
        if (const char* spec = std::getenv("LB_UNLOCKS"))
            for (int k = 0; k < LB_UNLOCK_KINDS; ++k)
                if (std::strstr(spec, kWord[k]) || std::strstr(spec, "all"))
                    forced |= 1 << k;
    }
    const bool on[LB_UNLOCK_KINDS] = {g_set.unlock_units, g_set.unlock_extras,
                                      g_set.unlock_maps, g_set.unlock_art,
                                      g_set.unlock_campaigns};
    return (on[kind] || ((forced >> kind) & 1)) ? 1 : 0;
}

extern "C" int lb_setting_same_builders(void) {
    // LB_FORCE_SAME_BUILDERS=1 turns this on without the UI, so a headless run
    // can verify the patch. Same role as LB_AUTOPLAY: a test aid, never on by
    // default. Without it the only way to exercise the feature is by hand.
    static int forced = -1;
    // docs/396: =1 still means the Imperial builder; =2..6 nothing new.
    if (forced < 0) forced = std::getenv("LB_FORCE_SAME_BUILDERS") ? 1 : 0;
    if (forced) return 4;

    // This COMPOSES with a balance patch rather than being suppressed by it.
    // The patch is applied first, so equalising to "the Imperial builder"
    // means the patched Imperial, which is what a player selecting both would
    // expect. lb_patches.cpp enforces that order.
    return play_set().same_builders;   // docs/396: 0, or the source builder 1..6
}

extern "C" void lb_overlay_shutdown(void) {
    if (!g_ready) return;
    lb_settings_save();
    // ALL THREE OF THE OVERLAY'S OWN TEXTURES, not two.
    //
    // g_wide_tex was missed here. That was invisible while this function had
    // no caller at all; now that destroy_presentation calls it
    // (port/runner/apply_hooks.py, "the overlay teardown finally has a
    // caller"), the omission has teeth, because destroy_presentation goes on
    // to SDL_DestroyRenderer the renderer all three were created from.
    //
    // Leaving g_wide_tex non-null across that leaves a pointer to a texture
    // whose renderer is gone. draw_wide_field's guard is
    // `if (!g_wide_tex || g_wide_w != mw || g_wide_h != mh)`, so on a
    // recreate at the SAME map size the guard is false and the next
    // SDL_UpdateTexture writes through the freed handle; at a different size
    // the SDL_DestroyTexture inside the guard double-frees it. The one
    // existing teardown-then-recreate -- the gl_top -> SDL fallback at
    // frontend.cpp -- runs BEFORE the first lb_overlay_draw, so g_ready is
    // false there and this is latent rather than live today. It is fixed
    // rather than noted because the widescreen path already recreates
    // textures mid-run (lb_fit_texture) and the next such caller would hit
    // it for real.
    //
    // The sizes are cleared as well as the pointer: the pointer alone is
    // enough for the guard, but a stale 0-size pair is the honest state after
    // the texture it described is gone.
    top_own_destroy();   // SG-0072
    if (g_top_tex) { SDL_DestroyTexture(g_top_tex); g_top_tex = nullptr; }
    if (g_field_tex) { SDL_DestroyTexture(g_field_tex); g_field_tex = nullptr; }
    if (g_wide_tex) { SDL_DestroyTexture(g_wide_tex); g_wide_tex = nullptr; }
    g_top_tex_w = g_top_tex_h = 0;
    g_field_tex_w = g_field_tex_h = 0;
    g_wide_w = g_wide_h = 0;
    lb_teams_shutdown();          // docs/384: the head sheets, same renderer
    g_team_renderer = nullptr;
    ImGui_ImplSDLRenderer2_Shutdown();
    ImGui_ImplSDL2_Shutdown();
    ImGui::DestroyContext();
    g_ready = false;
}

// ── docs/394: what a lobby announces ──────────────────────────────────────
//
// The build, for the master server's log and for telling playtest builds
// apart: version.txt beside the executable (tools/lb_dist.py writes it into a
// release), else when this was compiled.
#ifndef LB_PORT_VERSION
#define LB_PORT_VERSION "dev " __DATE__
#endif
extern "C" const char* lb_port_version(void) {
    static std::string version;
    if (version.empty()) {
        version = LB_PORT_VERSION;
        if (char* base = SDL_GetBasePath()) {
            const std::string path = std::string(base) + "version.txt";
            SDL_free(base);
            if (FILE* f = std::fopen(path.c_str(), "rb")) {
                char line[64] = "";
                if (std::fgets(line, sizeof line, f)) {
                    std::string v(line);
                    while (!v.empty() && (v.back() == '\n' || v.back() == '\r' ||
                                          v.back() == ' '))
                        v.pop_back();
                    if (!v.empty()) version = v;
                }
                std::fclose(f);
            }
        }
        // Test aid (docs/430): LB_VERSION_TEST=<text> stands in for the build, to
        // exercise the lobby's version warning with two copies of one build.
        if (const char* t = std::getenv("LB_VERSION_TEST"))
            if (*t) version = std::string(t).substr(0, 60);
    }
    return version.c_str();
}

// The host's settings that change the simulation, by the panel's own labels,
// as one JSON object. The master server prints them as they are, so it never
// has to know what a number means. Read from this machine's settings: in a
// match every machine must hold the same ones (docs/392), and this is what
// the host is running.
extern "C" const char* lb_net_lobby_options_json(void) {
    static std::string out;
    static const char* kHotwire[] = {"Vanilla", "Specials only", "Anything (cheat)"};
    static const char* kTransport[] = {"Off (vanilla)", "Destroy them", "Hotwire them"};
    static const char* kCapName[10] = {
        "Heroes", "Minifigures", "Specials", "Towers", "Buildings",
        nullptr, "Walls", "Bridges", nullptr, nullptr};   // docs/405: no gates
    auto pick = [](const char* const* names, int n, int v) {
        return (v >= 0 && v < n) ? names[v] : "?";
    };
    auto esc = [](const std::string& s) {
        std::string r = "\"";
        for (char c : s) {
            if (c == '"' || c == '\\') { r += '\\'; r += c; }
            else if ((unsigned char)c >= 0x20) r += c;
        }
        return r + "\"";
    };
    std::vector<std::pair<std::string, std::string>> kv;
    if (lb_setting_tourney_rules()) kv.push_back({"Tournament rules", "On"});   // SG-0155
    kv.push_back({"Balance patch", (play_set().balance_patch >= 0 && play_set().balance_patch <= lb_balance_pack_count())
                      ? lb_balance_name(play_set().balance_patch) : "?"});
    kv.push_back({"Hotwire targets", pick(kHotwire, 3, play_set().hotwire_mode)});
    kv.push_back({"Transport occupants", pick(kTransport, 3, play_set().hotwire_transport)});
    kv.push_back({"Hotwire neutrals in missions", g_set.hotwire_neutrals ? "On" : "Off"});
    kv.push_back({"EMP disables transports", play_set().emp_transports ? "On" : "Off"});
    kv.push_back({"More than 10 mine spots", play_set().many_mines ? "On" : "Off"});   // SG-0077
    kv.push_back({"Native game logic", g_set.native_logic ? "On" : "Off"});       // docs/479
    kv.push_back({"Faster CPU", g_set.faster_cpu ? "On" : "Off"});               // docs/484
    kv.push_back({"Prevent phantom ties", play_set().phantom_guard ? "On" : "Off"});   // docs/469
    kv.push_back({"Stunned heroes can cast", play_set().stun_cast ? "On" : "Off"});
    kv.push_back({"Soldiers repair buildings", play_set().any_unit_repairs ? "On" : "Off"});   // docs/488
    kv.push_back({"One of each hero", play_set().unique_heroes ? "On" : "Off"});               // docs/488
    kv.push_back({"Smarter unit movement", play_set().smart_move ? "On" : "Off"});             // docs/497
    kv.push_back({"Fix Thunder Hammer", play_set().thunder_fix ? "On" : "Off"});               // SG-0127
    kv.push_back({"Units board only their own transports", play_set().own_transports ? "On" : "Off"});   // SG-0169
    kv.push_back({"Faster pathfinding", play_set().fast_path ? "On" : "Off"});                 // SG-0131
    kv.push_back({"AI rebuilds its hero", g_set.ai_hero_rebuild ? "On" : "Off"});
    kv.push_back({"AI builds more mines", g_set.ai_more_mines ? "On" : "Off"});
    kv.push_back({"Computers attack each other", g_set.ai_cross_fire ? "On" : "Off"});   // SG-0051
    kv.push_back({"Computer player", (lb_setting_cpu_online_packed() & 1) ? "On" : "Off"});   // SG-0115
    kv.push_back({"AI bridges any map", g_set.ai_bridges ? "On" : "Off"});               // SG-0071
    kv.push_back({"AI shipyards any map", g_set.ai_shipyards ? "On" : "Off"});           // SG-0078
    kv.push_back({"AI fewer farms", g_set.ai_fewer_farms ? "On" : "Off"});               // SG-0146
    kv.push_back({"AI clears trees to Gold Bricks", g_set.ai_gold_trees ? "On" : "Off"});  // SG-0136
    kv.push_back({"AI finishes tower upgrades", g_set.ai_finish_upgrades ? "On" : "Off"});  // BR-0070
    kv.push_back({"AI keeps its bridges", g_set.ai_keep_bridges ? "On" : "Off"});          // SG-0089
    kv.push_back({"AI bridges when stuck", g_set.ai_stuck_bridges ? "On" : "Off"});        // SG-0090
    kv.push_back({"AI transports only when needed", g_set.ai_transports_on_request ? "On" : "Off"});  // SG-0091
    kv.push_back({"Hotwired transports leave", play_set().transport_release ? "On" : "Off"});
    kv.push_back({"Attack boost reaches ranged",
                  play_set().attack_boost_ranged >= 2 ? "On, no blast"
                  : play_set().attack_boost_ranged ? "On" : "Off"});
    kv.push_back({"Fix hotwired healing", g_set.fix_hotwired_healing ? "On" : "Off"});
    {
        static const char* const kFrom[7] = {"Off", "King", "Wizard", "Pirate",
                                             "Imperial", "Earth", "Alien"};
        const int f = play_set().same_builders;
        kv.push_back({"Same builders", kFrom[f >= 0 && f <= 6 ? f : 0]});
    }
    std::string caps;
    for (int i = 0; i < 10; ++i) {
        if (!kCapName[i] || play_set().cap[i] == kShippedCap[i]) continue;
        if (!caps.empty()) caps += ", ";
        caps += std::string(kCapName[i]) + " " + std::to_string(play_set().cap[i]);
    }
    kv.push_back({"Unit caps", caps.empty() ? "Shipped" : caps});
    std::string cheats;
    for (int i = 0; i < kCheatCount; ++i) {
        if (!play_set().cheat[i]) continue;
        if (!cheats.empty()) cheats += ", ";
        cheats += kCheats[i].name;
    }
    kv.push_back({"Cheats", cheats.empty() ? "None" : cheats});
    if (g_set.unlock_units) kv.push_back({"Unlock all units", "On"});
    if (g_set.unlock_maps) kv.push_back({"Unlock all maps", "On"});   // docs/407
    // The lists by name, as the game shows them, never as the settings' ids
    // and tokens ("133,179", "s5,h<hash>").
    auto unit_names = [](const char* ids, const char* sep) {
        std::string o;
        for (const char* p = ids; p && *p;) {
            const int bp = std::atoi(p);
            if (!o.empty()) o += sep;
            o += lb_teams_unit_name_stock(bp);
            while (*p && *p != ',') ++p;
            if (*p) ++p;
        }
        return o;
    };
    auto map_names = [](const char* toks) {
        static char buf[1024];
        lb_maps_names_of(toks, buf, (int)sizeof buf);
        return std::string(buf);
    };
    if (g_set.banned_units[0])
        kv.push_back({"Banned units", unit_names(g_set.banned_units, ", ")});
    if (g_set.banned_maps[0])
        kv.push_back({"Banned maps", map_names(g_set.banned_maps)});   // docs/429
    if (g_set.unit_map_bans[0]) {
        // "bp:tok+tok;bp:tok" -> "Sheriff: The Pond, Avast; ..."
        std::string o;
        const std::string umb = g_set.unit_map_bans;
        size_t at = 0;
        while (at < umb.size()) {
            size_t end = umb.find(';', at);
            if (end == std::string::npos) end = umb.size();
            const std::string one = umb.substr(at, end - at);
            const size_t colon = one.find(':');
            if (colon != std::string::npos) {
                if (!o.empty()) o += "; ";
                o += std::string(lb_teams_unit_name_stock(std::atoi(one.c_str()))) + ": " +
                     map_names(one.substr(colon + 1).c_str());
            }
            at = end + 1;
        }
        kv.push_back({"Units banned on some maps", o});
    }
    if (g_set.ban_preset[0]) kv.push_back({"Ban preset", g_set.ban_preset});
    if (g_set.random_maps) kv.push_back({"Random map entries", "On"});
    if (g_set.tourney_team) kv.push_back({"Random team (tourney)", "On"});
    out = "{";
    for (size_t i = 0; i < kv.size(); ++i) {
        if (i) out += ",";
        out += esc(kv[i].first) + ":" + esc(kv[i].second);
    }
    out += "}";
    return out.c_str();
}
