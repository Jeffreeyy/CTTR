#include "window.hpp"
#include "native/menu_state.hpp"
#include "native/device_input.hpp"
#include "native/prompt_textures.hpp"
#include "native/menu_timing.hpp"
#include "native/title_prompt.hpp"
#include "big_stack_thread.hpp"
#include "stick_map.hpp"

#include "platform/system.hpp"
#include "native/view.hpp"

#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <psapi.h>
#include "race_window.hpp"
#endif
#include <SDL.h>
#include <SDL_syswm.h>
// Xlib exports Status as a macro. Keep it out of the lobby and quick menu headers.
#ifdef Status
#undef Status
#endif
#include "match_surface.hpp"
#ifdef __APPLE__
#include <SDL_metal.h>
#include <mach/mach.h>
#endif
#ifndef _WIN32
#include <sys/resource.h>
#include <unistd.h>
#endif
#ifdef __linux__
#include <csignal>
#include <cerrno>
#include <cstring>
#include <sys/prctl.h>
#include <sys/syscall.h>
#ifdef __GLIBC__
#include <execinfo.h>
#endif
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <functional>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>

#include "keymap.hpp"
#include "quickmenu.hpp"
#include "native/controllers.hpp"
#include "platform/crash.hpp"
#include "platform/hitch.hpp"
#include "platform/os.hpp"
#include "platform/video.hpp"
#include "stretch.hpp"
#include "../runtime/src/gs/backend.hpp"
namespace cttr::machine::gs {
bool backend_automatic();  // gs.cpp: PCSX2's renderer was chosen at the start because the classic one has no real graphics chip here
}

#include "native/pc_keys.hpp"
#ifdef _WIN32
bool cttr::display::sleepForFrame(std::chrono::nanoseconds left) {
    // The guest clock and renderer wait independently. Sharing a timer
    // would let one thread replace the other's pending deadline.
    struct Timer {
        HANDLE handle = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                              TIMER_MODIFY_STATE | SYNCHRONIZE);
        ~Timer() { if (handle) CloseHandle(handle); }
    };
    static thread_local Timer timer;
    if (!timer.handle) return false;
    // Leave a short margin for wake latency and the final clock check.
    const auto sleep = left - std::chrono::microseconds(550);
    if (sleep < std::chrono::microseconds(100)) return false;
    LARGE_INTEGER due;
    due.QuadPart = -(sleep.count() / 100);  // relative, in 100 ns units
    return SetWaitableTimer(timer.handle, &due, 0, nullptr, nullptr, FALSE) &&
           WaitForSingleObject(timer.handle, INFINITE) == WAIT_OBJECT_0;
}
#endif

namespace {

enum Button : std::uint16_t {
    kSelect = 1u << 0, kL3 = 1u << 1, kR3 = 1u << 2, kStart = 1u << 3,
    kUp = 1u << 4, kRight = 1u << 5, kDown = 1u << 6, kLeft = 1u << 7,
    kL2 = 1u << 8, kR2 = 1u << 9, kL1 = 1u << 10, kR1 = 1u << 11,
    kTriangle = 1u << 12, kCircle = 1u << 13, kCross = 1u << 14, kSquare = 1u << 15,
};

struct PadBinding {
    SDL_GameControllerButton button;
    std::uint16_t mask;
};

constexpr PadBinding kPadButtons[] = {
    {SDL_CONTROLLER_BUTTON_A, kCross},          {SDL_CONTROLLER_BUTTON_B, kCircle},
    {SDL_CONTROLLER_BUTTON_X, kSquare},         {SDL_CONTROLLER_BUTTON_Y, kTriangle},
    {SDL_CONTROLLER_BUTTON_LEFTSHOULDER, kL1},  {SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, kR1},
    {SDL_CONTROLLER_BUTTON_LEFTSTICK, kL3},     {SDL_CONTROLLER_BUTTON_RIGHTSTICK, kR3},
    {SDL_CONTROLLER_BUTTON_BACK, kSelect},      {SDL_CONTROLLER_BUTTON_START, kStart},
    {SDL_CONTROLLER_BUTTON_DPAD_UP, kUp},       {SDL_CONTROLLER_BUTTON_DPAD_DOWN, kDown},
    {SDL_CONTROLLER_BUTTON_DPAD_LEFT, kLeft},   {SDL_CONTROLLER_BUTTON_DPAD_RIGHT, kRight},
};

SDL_Window *g_window = nullptr;
#ifdef __APPLE__
SDL_MetalView g_metal_view = nullptr;
#endif
SDL_Renderer *g_renderer = nullptr;
SDL_Texture *g_texture = nullptr;
SDL_AudioDeviceID g_audio = 0;
ps2sound::SoundPipe *g_pipe = nullptr;  // the game's sound: pushed by the emulation thread, played (and stretched) by the device thread, host/stretch.hpp
// the keyboard drives the first controller port along with the first game controller, a second one is player 2; with
// PS2_MULTITAP=1 the first four controllers fill the first port's four multitap slots
SDL_GameController *g_pads[4] = {};
Uint32 select_since[4] = {}, select_tap_until[4] = {};
bool select_combo[4] = {};
// PS2_PAD_LOG=1 prints every change of what the controller ports send to the game, and every rumble request
bool g_pad_log = false;
std::uint32_t g_tex_w = 0, g_tex_h = 0;
std::uint64_t g_last = 0;
std::vector<std::uint32_t> g_pixels;
bool g_gpu_present = false;

// Where the window thread is in its own loop ("asking the system for events", "drawing") and since when. Always on: two stores per
// step. The Linux watchdog prints it when no frame comes, so a window thread that is stuck in one call names the call (docs/linux.md,
// "The window freeze").
std::atomic<const char *> g_window_stage{nullptr};
std::atomic<std::int64_t> g_window_stage_since_ns{0};
void window_stage(const char *name) {
    g_window_stage_since_ns.store(cttr::machine::hitch::now_ns(), std::memory_order_relaxed);
    g_window_stage.store(name, std::memory_order_release);
}

// --- keyboard and mouse (host/keymap.cpp, docs/keys.md) ---
//
// Which key works which button comes from keys.ini (written with the defaults on the first start, read again when the window
// gets the focus back after the file changed). The arrow keys are the D-pad only: they used to push the left stick as well, and
// a menu that reads both moved two entries for one press.
keymap::Config g_keys = keymap::defaults();
keymap::Config g_otherKeys;
bool g_otherAim=true;
cttr::input::Profiles g_pc;
cttr::pause::Pointer g_pause_pointer;
cttr::pause::RootCursor g_root_cursor;
bool g_click_multiplayer=false;
unsigned g_pause_page=0;
cttr::glyph::Layout g_icons;
bool g_gunner=false;
cttr::ui::AxisActivity g_activity[4];
cttr::input::Mode g_play_mode{};
bool g_edit_layout=false;
int g_game_row=-1;
cttr::pause::Pointer g_game_pointer;
void open_menu(const char* why,bool from_pause,bool board=false,bool lobby=false);
// Order matches the game's button bits, shared by controller capture and hints.
constexpr int actions[]={
    keymap::Select,keymap::L3,keymap::R3,keymap::Start,keymap::DpadUp,keymap::DpadRight,
    keymap::DpadDown,keymap::DpadLeft,keymap::L2,keymap::R2,keymap::L1,keymap::R1,
    keymap::Triangle,keymap::Circle,keymap::Cross,keymap::Square
};

namespace glyph=cttr::glyph;
constexpr int pad_actions[]={glyph::cross,glyph::circle,glyph::square,glyph::triangle,
    glyph::l1,glyph::r1,glyph::l2,glyph::r2,glyph::l3,glyph::r3,glyph::start,glyph::select,
    glyph::up,glyph::down,glyph::left,glyph::right};
void refresh_prompts();
bool g_title=false,g_lobby=false;
cttr::ui::Device g_primary=cttr::ui::Device::keyboard;
void track_input(const SDL_Event& e);
bool g_pc_click=false;
std::string g_keys_path;
std::filesystem::file_time_type g_keys_time{};
int g_mouse_sum_x = 0, g_mouse_sum_y = 0;  // mouse counts since the last sample (only while the mouse pushes a stick)
Uint32 g_mouse_sample = 0;
double g_mouse_vx = 0.0, g_mouse_vy = 0.0;  // counts per millisecond, smoothed
Uint32 g_wheel_up_until = 0, g_wheel_down_until = 0;
int g_last_dx = 0, g_last_dy = -1;  // the last direction the walk keys gave, for a roll without one

// The picture look (F2): how the picture is enlarged and smoothed for the window (display only, the game and the saved pictures do not
// change). The choice sits in keys.ini ('look = ...'); PS2_LOOK=0..5 or a look word overrides it for a run and is not written.
int g_look = keymap::kDefaultLook;
bool g_look_forced = false;
constexpr int kOverscanCount = 5;  // 0=off, 1=3%, 2=5%, 3=7%, 4=10%
int g_overscan = 0;

void apply_video_options() {
    cttr::machine::set_video_options(static_cast<std::uint32_t>(g_look) | (static_cast<std::uint32_t>(g_overscan) << 8));
}

// The title shows the speed; for a few seconds after F5, F8 or F9 a message is put in front of it.
std::string g_speed_title = "CTTR " CTTR_VERSION;
std::uint64_t g_speed_start = 0;
std::string g_game_title;  // optional PS2_WINDOW_TITLE, supplied by the launcher
std::string g_notice_text;
Uint32 g_notice_until = 0;
// A short tone mixed into the game's sound says that a key worked, which the title cannot do in full screen. 0 none, else the kind of
// the message (1 saved, 2 loaded, 3 report written, 4 trouble). PS2_NO_BEEP=1 turns it off.
std::atomic<int> g_beep_request{0};
bool g_beep_on = true;

// Only focus loss stops the EE thread. The pause scene keeps drawing
// while its settings are active and consumes the menu's inputs.
quickmenu::Menu g_menu;
bool g_board_wheel=false;
cttr::online::Client g_online;
bool g_lan=false;
std::string g_lobby_url,g_nickname;
cttr::online::Status g_room;
std::string g_room_note;
Uint32 g_room_note_until=0;
cttr::pause::Shortcut g_shortcut;
std::atomic<bool> g_focus_hold{false};
#ifdef _WIN32
cttr::online::RaceWindow g_race_window;
cttr::online::MatchSurface g_surface;
bool g_in_race=false;
std::atomic<bool> g_match_audio{false};
Uint32 g_result_guard=0;
#endif
std::string g_key_note;  // the keys page's message line: what the last change did
Uint32 g_menu_opened_ticks = 0;
bool g_block_input[4] = {};
// A mouse click or key tap can begin and end between network samples.
// Retain the press through a single host menu sample.
unsigned g_browser_button=0;
Uint32 g_browser_until=0;
int g_stick_step[4] = {};  // the left stick moving the highlight: -1 up, 1 down, 0 near the middle
// The inner resolution (PS2_SCALE): the one of this run, and the one keys.ini holds for the next start (the menu changes that one).
int g_scale_now = 1, g_scale_next = 1;
bool g_renderer_locked = false, g_other_renderer = false;  // PS2_GS was set before the start; PCSX2's renderer drew when the scale was last looked at
bool g_scale_locked = false;  // PS2_SCALE was set before the start: keys.ini does not count
// The filter of upscaled 2D art (PS2_SHARP_2D: 0 soft, 1 sharp, 2 sharpest), the same way: this run's and keys.ini's for the next start.
int g_sharp_now = 1, g_sharp_next = 1;
bool g_sharp_locked = false;

void refresh_title() {
    std::string title = g_speed_title;
    if (!g_notice_text.empty()) title = g_notice_text + "   |   " + title;
    if (!g_game_title.empty()) title = g_game_title + "   |   " + title;
    SDL_SetWindowTitle(g_window, title.c_str());
}

bool create_renderer() {
    g_renderer = SDL_CreateRenderer(g_window, -1, SDL_RENDERER_ACCELERATED);
    if (!g_renderer) g_renderer = SDL_CreateRenderer(g_window, -1, SDL_RENDERER_SOFTWARE);
    if (!g_renderer) {
        std::fprintf(stderr, "SDL: %s\n", SDL_GetError());
        return false;
    }
    return true;
}

#ifdef __APPLE__
void destroy_metal_view() {
    if (!g_metal_view) return;
    SDL_Metal_DestroyView(g_metal_view);
    g_metal_view = nullptr;
}
#endif

bool attach_gpu() {
    if (std::getenv("PS2_SDL_RENDERER")) return false;
    SDL_SysWMinfo info;
    SDL_VERSION(&info.version);
    if (!SDL_GetWindowWMInfo(g_window, &info)) return false;
    cttr::machine::WindowTarget target;
    int w = 0, h = 0;
    SDL_GetWindowSizeInPixels(g_window, &w, &h);
    target.width = static_cast<std::uint32_t>(w);
    target.height = static_cast<std::uint32_t>(h);
    switch (info.subsystem) {
#if defined(__APPLE__) && defined(SDL_VIDEO_DRIVER_COCOA)
    case SDL_SYSWM_COCOA:
        g_metal_view = SDL_Metal_CreateView(g_window);
        if (!g_metal_view) return false;
        target.kind = cttr::machine::WindowTarget::Metal;
        target.surface = SDL_Metal_GetLayer(g_metal_view);
        break;
#endif
#if defined(SDL_VIDEO_DRIVER_X11)
    case SDL_SYSWM_X11:
        target.kind = cttr::machine::WindowTarget::X11;
        target.display = info.info.x11.display;
        target.window = static_cast<std::uint64_t>(info.info.x11.window);
        break;
#endif
#if defined(SDL_VIDEO_DRIVER_WAYLAND)
    case SDL_SYSWM_WAYLAND:
        target.kind = cttr::machine::WindowTarget::Wayland;
        target.display = info.info.wl.display;
        target.surface = info.info.wl.surface;
        break;
#endif
#if defined(SDL_VIDEO_DRIVER_WINDOWS)
    case SDL_SYSWM_WINDOWS:
        target.kind = cttr::machine::WindowTarget::Win32;
        target.display = info.info.win.hinstance;
        target.surface = info.info.win.window;
        break;
#endif
    default: return false;
    }
    const bool attached = cttr::machine::attach_window(target);
#ifdef __APPLE__
    if (!attached) destroy_metal_view();
#endif
    return attached;
}

// A controller's stick, stretched from the pad's round gate to the console's square one (host/stick_map.hpp). An axis the keyboard
// or the mouse already pushed (not 0x80) is left alone; the keyboard's own diagonal is shorter on purpose (push_stick).
void stick(int port, SDL_GameController *pad, SDL_GameControllerAxis ax, SDL_GameControllerAxis ay, std::uint8_t &x, std::uint8_t &y) {
    std::uint8_t px, py;
    int vx = SDL_GameControllerGetAxis(pad, ax), vy = SDL_GameControllerGetAxis(pad, ay);
    cttr::controllers[port].adjust(ax==SDL_CONTROLLER_AXIS_LEFTX ? 0 : 1, vx, vy);
    stick_map::to_bytes(vx, vy, px, py);
    if (x == 0x80) x = px;
    if (y == 0x80) y = py;
}

void rumble(int port) {
    static double last_strong[4] = {};
    static bool last_weak[4] = {};
    static Uint32 sent[4] = {};
    SDL_GameController *pad = g_pads[port];
    if (!pad) return;
    const auto& session=cttr::online::game;
    if (session && port!=0) return;
    const std::uint16_t motors = cttr::machine::pad_rumble(session && !session->host?1:port);
    const double strong = (motors >> 8) < 16 ? 0.0 : std::sqrt((motors >> 8) / 255.0);
    const bool weak = motors & 1u;
    const Uint32 now = SDL_GetTicks();
    if (std::fabs(strong - last_strong[port]) <= 0.08 && weak == last_weak[port] && (!(strong > 0.0 || weak) || now - sent[port] < 100)) return;
    if (g_pad_log && (strong != last_strong[port] || weak != last_weak[port]))
        std::fprintf(stderr, "[pad] frame %llu port %d rumble: large motor %u, small motor %s\n", static_cast<unsigned long long>(cttr::machine::frames_run()), port + 1,
                     motors >> 8, weak ? "on" : "off");
    last_strong[port] = strong;
    last_weak[port] = weak;
    sent[port] = now;
    const int strength = cttr::controllers[port].rumble * 65535 / 100;
    SDL_GameControllerRumble(pad, static_cast<Uint16>(strong * strength), weak ? strength : 0, strong > 0.0 || weak ? 200 : 0);
}

const char *pad_kind(SDL_GameController *pad) {
    switch (SDL_GameControllerGetType(pad)) {
    case SDL_CONTROLLER_TYPE_XBOX360: return "Xbox 360";
    case SDL_CONTROLLER_TYPE_XBOXONE: return "Xbox One/Series";
    case SDL_CONTROLLER_TYPE_PS3: return "DualShock 3";
    case SDL_CONTROLLER_TYPE_PS4: return "DualShock 4";
    case SDL_CONTROLLER_TYPE_PS5: return "DualSense";
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_PRO: return "Switch Pro";
    case SDL_CONTROLLER_TYPE_VIRTUAL: return "virtual";
    default: return "generic";
    }
}

const char *or_unknown(const char *name) { return name ? name : "a controller"; }

cttr::ui::Device pad_type(SDL_GameController* pad) {
    using cttr::ui::Device;
    Device type=Device::positions;
    switch (SDL_GameControllerGetType(pad)) {
    case SDL_CONTROLLER_TYPE_PS3: type=Device::ps3; break;
    case SDL_CONTROLLER_TYPE_PS4: type=Device::playstation; break;
    case SDL_CONTROLLER_TYPE_PS5: type=Device::ps5; break;
    case SDL_CONTROLLER_TYPE_XBOX360: type=Device::xbox360; break;
    case SDL_CONTROLLER_TYPE_XBOXONE: case SDL_CONTROLLER_TYPE_AMAZON_LUNA:
    case SDL_CONTROLLER_TYPE_GOOGLE_STADIA: case SDL_CONTROLLER_TYPE_NVIDIA_SHIELD: type=Device::xbox; break;
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_LEFT: type=Device::joyLeft; break;
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT: type=Device::joyRight; break;
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_PRO: type=Device::nintendo; break;
    default: break;
    }
    const std::string name=std::string(or_unknown(SDL_GameControllerName(pad)))+" "+
        or_unknown(SDL_JoystickName(SDL_GameControllerGetJoystick(pad)));
    type=cttr::ui::identify(type,name,SDL_GameControllerGetVendor(pad),SDL_GameControllerGetProduct(pad));
    if ((type==Device::joyLeft || type==Device::joyRight) &&
        SDL_GetHintBoolean(SDL_HINT_JOYSTICK_HIDAPI_VERTICAL_JOY_CONS,SDL_FALSE)) return Device::nintendo;
    return type;
}

void refresh_pad_type(int port) {
    namespace ui=cttr::ui;
    auto* pad=g_pads[port];
    ui::padDevice[port]=pad_type(pad);
    ui::padLabels[port]=SDL_GetHintBoolean(SDL_HINT_GAMECONTROLLER_USE_BUTTON_LABELS,SDL_TRUE);
    if (port==ui::activePad && !ui::pc(ui::device)) ui::device=ui::padDevice[port];
}

int pad_port(SDL_JoystickID id) {
    for (int i=0;i<4;i++)
        if (g_pads[i] && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(g_pads[i]))==id) return i;
    return -1;
}

// a new controller takes the first free port, the second one plugs in player 2; with a multitap there are four
void open_pad(int device) {
    // The pad test (host/pad_test.cpp) plugs virtual controllers in and expects them in the first ports: with PS2_PAD_NO_HARDWARE=1
    // a real controller that is plugged in stays out, so it cannot take a port from the test's own pads.
    static const bool no_hardware = [] {
        const std::string value = cttr::machine::os::env("PS2_PAD_NO_HARDWARE");
        return !value.empty() && value != "0";
    }();
    if (no_hardware && !SDL_JoystickIsVirtual(device)) return;
    const SDL_JoystickID id = SDL_JoystickGetDeviceInstanceID(device);
    for (SDL_GameController *pad : g_pads)
        if (pad && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pad)) == id) return;
    for (int port = 0; port < cttr::machine::pad_count(); ++port)
        if (!g_pads[port]) {
            g_pads[port] = SDL_GameControllerOpen(device);
            if (g_pads[port]) refresh_pad_type(port);
            if (g_pads[port]) std::fprintf(stderr, "[pad] %s (%s) in port %d\n", or_unknown(SDL_GameControllerName(g_pads[port])), pad_kind(g_pads[port]), port + 1);
            else std::fprintf(stderr, "[pad] cannot open controller %d: %s\n", device, SDL_GetError());
            return;
        }
    std::fprintf(stderr, "[pad] %s is not used: %s have a controller\n", or_unknown(SDL_GameControllerNameForIndex(device)),
                 cttr::machine::pad_count() == 4 ? "the four ports" : "both ports");
}

void close_pad(SDL_JoystickID id) {
    for (int port = 0; port < cttr::machine::pad_count(); ++port) {
        SDL_GameController *&pad = g_pads[port];
        if (!pad || SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pad)) != id) continue;
        std::fprintf(stderr, "[pad] %s unplugged from port %d\n", or_unknown(SDL_GameControllerName(pad)), port + 1);
        SDL_GameControllerClose(pad);
        pad = nullptr;
        g_activity[port]={};
        cttr::ui::padDevice[port]=cttr::ui::Device::positions;
        cttr::ui::padLabels[port]=false;
        if (!port) g_primary=cttr::ui::Device::keyboard;
        if (port==cttr::ui::activePad && !cttr::ui::pc(cttr::ui::device))
            cttr::ui::device=cttr::ui::Device::keyboard;
        select_since[port] = select_tap_until[port] = 0;
        select_combo[port] = false;
        // A waiting device may already be attached. Leave other players in place.
        for (int i=0; !pad && i<SDL_NumJoysticks(); ++i)
            if (SDL_IsGameController(i) && SDL_JoystickGetDeviceInstanceID(i)!=id) open_pad(i);
    }
}

// --- PS2_PAD_SCRIPT: virtual controllers, to test without hardware ---
//
// PS2_PAD_SCRIPT=<file> plugs in virtual game controllers (SDL's virtual joysticks, which go through the same game controller
// code as a real pad) and plays a sequence on them, one step per line, at a video frame of the game:
//   <frame> plug <n>                          plugs in virtual controller n (0 to 3)
//   <frame> unplug <n>                        pulls it out again
//   <frame> button <n> <name> <frames>        holds a button: a b x y back guide start leftstick rightstick leftshoulder
//                                             rightshoulder dpup dpdown dpleft dpright
//   <frame> axis <n> <name> <value> <frames>  holds a stick or a trigger: leftx lefty rightx righty from -32768 to 32767 (0 is
//                                             the middle, negative is left or up), lefttrigger righttrigger from 0 to 32767
// Lines starting with # are comments. Controller input then counts while the window is in the background too, so a test
// does not depend on which window has the focus.
struct Step {
    enum Kind { kPlug, kUnplug, kButton, kAxis, kKey, kMotion };
    std::uint64_t frame = 0, frames = 0;
    Kind kind = kPlug;
    int pad = 0, control = 0, value = 0;
};

struct Hold {
    std::uint64_t until = 0;
    int pad = 0, control = 0;
    bool axis = false;
};

struct VirtualPad {
    SDL_Joystick *joystick = nullptr;
    Uint16 low = 0, high = 0;
};

std::vector<Step> g_script;
std::vector<Step> g_pc_steps;
std::uint64_t g_last_motion_frame=~0ull;
std::size_t g_next_step = 0;
std::vector<Hold> g_holds;
VirtualPad g_virtual[4];

int SDLCALL virtual_rumble(void *user, Uint16 low, Uint16 high) {
    const int n = static_cast<int>(reinterpret_cast<std::intptr_t>(user));
    VirtualPad &v = g_virtual[n];
    if (low != v.low || high != v.high)
        std::fprintf(stderr, "[pad] frame %llu virtual controller %d rumbles: low %u high %u\n", static_cast<unsigned long long>(cttr::machine::frames_run()), n, low, high);
    v.low = low;
    v.high = high;
    return 0;
}

Sint16 raw_axis(int control, int value) {
    // the game controller layer maps a trigger's whole joystick range onto 0..32767, so a trigger at rest is the joystick minimum
    if (control == SDL_CONTROLLER_AXIS_TRIGGERLEFT || control == SDL_CONTROLLER_AXIS_TRIGGERRIGHT)
        return static_cast<Sint16>(std::clamp(value * 2 - 32768, -32768, 32767));
    return static_cast<Sint16>(std::clamp(value, -32768, 32767));
}

void load_pad_script(const std::string &path) {
    std::FILE *f = cttr::machine::os::open(path, "r");
    if (!f) {
        std::fprintf(stderr, "[pad] cannot read %s\n", path.c_str());
        return;
    }
    char line[256];
    int number = 0;
    while (std::fgets(line, sizeof line, f)) {
        ++number;
        char what[32] = {}, name[32] = {};
        unsigned long long frame = 0, frames = 0;
        int pad = 0, value = 0;
        if (line[0] == '#') continue;
        const int fields = std::sscanf(line, "%llu %31s %d %31s", &frame, what, &pad, name);
        if (fields <= 0) continue;
        Step step;
        step.frame = frame;
        step.pad = pad;
        const std::string w = what;
        bool ok = fields >= 3 && pad >= 0 && pad < 4;
        if (ok && (w == "plug" || w == "unplug")) step.kind = w == "plug" ? Step::kPlug : Step::kUnplug;
        else if (ok && w == "button" && std::sscanf(line, "%*u %*s %*d %*s %llu", &frames) == 1) {
            step.kind = Step::kButton;
            step.control = SDL_GameControllerGetButtonFromString(name);
            ok = step.control != SDL_CONTROLLER_BUTTON_INVALID;
        } else if (ok && w == "axis" && std::sscanf(line, "%*u %*s %*d %*s %d %llu", &value, &frames) == 2) {
            step.kind = Step::kAxis;
            step.control = SDL_GameControllerGetAxisFromString(name);
            step.value = value;
            ok = step.control != SDL_CONTROLLER_AXIS_INVALID;
        } else if (ok && g_pc.enabled() && pad==0 && w=="key" &&
                   std::sscanf(line,"%*u %*s %*d %*s %llu",&frames)==1) {
            step.kind=Step::kKey;
            step.control=std::string(name)=="LMB"?keymap::kMouseLeft:std::string(name)=="RMB"?keymap::kMouseRight:
                         std::string(name)=="MMB"?keymap::kMouseMiddle:int(SDL_GetScancodeFromName(name));
            ok=step.control!=0;
        } else if (ok && g_pc.enabled() && pad==0 && w=="motion" &&
                   std::sscanf(line,"%*u %*s %*d %*s %d %llu",&value,&frames)==2) {
            step.kind=Step::kMotion;
            step.control=std::string(name)=="x"?0:1;
            step.value=value;
            ok=std::abs(double(value))<=4096;
        } else ok = false;
        if (!ok) {
            std::fprintf(stderr, "[pad] %s line %d is not a step: %s", path.c_str(), number, line);
            continue;
        }
        step.frames = frames;
        g_script.push_back(step);
    }
    std::fclose(f);
    std::stable_sort(g_script.begin(), g_script.end(), [](const Step &a, const Step &b) { return a.frame < b.frame; });
    std::fprintf(stderr, "[pad] playing %zu steps from %s on virtual controllers\n", g_script.size(), path.c_str());
}

void plug_virtual(int n, bool on) {
    VirtualPad &v = g_virtual[n];
    if (on == (v.joystick != nullptr)) return;
    if (!on) {
        const SDL_JoystickID id = SDL_JoystickInstanceID(v.joystick);
        SDL_JoystickClose(v.joystick);
        v.joystick = nullptr;
        for (int i = 0; i < SDL_NumJoysticks(); ++i)
            if (SDL_JoystickGetDeviceInstanceID(i) == id) {
                SDL_JoystickDetachVirtual(i);
                break;
            }
        return;
    }
    static const char *const kNames[4] = {"CTTR virtual controller 0", "CTTR virtual controller 1", "CTTR virtual controller 2",
                                          "CTTR virtual controller 3"};
    SDL_VirtualJoystickDesc desc;
    SDL_zero(desc);
    desc.version = SDL_VIRTUAL_JOYSTICK_DESC_VERSION;
    desc.type = SDL_JOYSTICK_TYPE_GAMECONTROLLER;
    desc.naxes = SDL_CONTROLLER_AXIS_MAX;
    desc.nbuttons = SDL_CONTROLLER_BUTTON_DPAD_RIGHT + 1;
    desc.name = kNames[n];
    desc.userdata = reinterpret_cast<void *>(static_cast<std::intptr_t>(n));
    desc.Rumble = virtual_rumble;
    const int device = SDL_JoystickAttachVirtualEx(&desc);
    v.joystick = device >= 0 ? SDL_JoystickOpen(device) : nullptr;
    if (!v.joystick) {
        std::fprintf(stderr, "[pad] cannot attach virtual controller %d: %s\n", n, SDL_GetError());
        return;
    }
    SDL_JoystickSetVirtualAxis(v.joystick, SDL_CONTROLLER_AXIS_TRIGGERLEFT, SDL_JOYSTICK_AXIS_MIN);
    SDL_JoystickSetVirtualAxis(v.joystick, SDL_CONTROLLER_AXIS_TRIGGERRIGHT, SDL_JOYSTICK_AXIS_MIN);
}

// runs before SDL reads its events, which apply the values set here (and bring the plug and unplug events)
void play_pad_script() {
    const std::uint64_t now = cttr::machine::frames_run();
    for (auto h = g_holds.begin(); h != g_holds.end();) {
        if (now < h->until) {
            ++h;
            continue;
        }
        if (SDL_Joystick *j = g_virtual[h->pad].joystick) {
            if (h->axis) SDL_JoystickSetVirtualAxis(j, h->control, raw_axis(h->control, 0));
            else SDL_JoystickSetVirtualButton(j, h->control, SDL_RELEASED);
        }
        h = g_holds.erase(h);
    }
    for (; g_next_step < g_script.size() && g_script[g_next_step].frame <= now; ++g_next_step) {
        const Step &s = g_script[g_next_step];
        if (s.kind==Step::kKey || s.kind==Step::kMotion) {
            // The scripted held state drives the game. Send the initial
            // event through the same detection and capture path as SDL.
            SDL_Event e{};
            if (s.kind==Step::kMotion) {
                e.type=SDL_MOUSEMOTION;
                e.motion.xrel=s.control?0:s.value;
                e.motion.yrel=s.control?s.value:0;
                track_input(e);
            } else if (s.control>=keymap::kMouseLeft) {
                e.type=SDL_MOUSEBUTTONDOWN;
                e.button.button=s.control==keymap::kMouseLeft?SDL_BUTTON_LEFT:
                    s.control==keymap::kMouseRight?SDL_BUTTON_RIGHT:SDL_BUTTON_MIDDLE;
                SDL_PushEvent(&e);
            } else {
                e.type=SDL_KEYDOWN;
                e.key.keysym.scancode=SDL_Scancode(s.control);
                SDL_PushEvent(&e);
            }
            g_pc_steps.push_back(s);
            continue;
        }
        if (s.kind == Step::kPlug || s.kind == Step::kUnplug) {
            plug_virtual(s.pad, s.kind == Step::kPlug);
            continue;
        }
        SDL_Joystick *j = g_virtual[s.pad].joystick;
        if (!j) {
            std::fprintf(stderr, "[pad] frame %llu: virtual controller %d is not plugged in\n", static_cast<unsigned long long>(now), s.pad);
            continue;
        }
        if (s.kind == Step::kAxis) SDL_JoystickSetVirtualAxis(j, s.control, raw_axis(s.control, s.value));
        else SDL_JoystickSetVirtualButton(j, s.control, SDL_PRESSED);
        g_holds.push_back(Hold{now + s.frames, s.pad, s.control, s.kind == Step::kAxis});
    }
    std::erase_if(g_pc_steps,[&](const Step& s){return now-s.frame>=s.frames;});
    if (now!=g_last_motion_frame && !g_menu.is_open() && g_pc.mouseAllowed()) {
        for (auto& s:g_pc_steps) if (s.kind==Step::kMotion)
            g_pc.motion.move(s.control?0:s.value,s.control?s.value:0);
        g_last_motion_frame=now;
    }
}

// --- key and controller profiles ---

void apply_mouse_mode() {
    // a mouse that pushes a stick needs the pointer locked in the window, else it runs into the window's edge
    const bool want = g_window && g_pc.mouseAllowed() && (g_keys.mouse_stick != 0 || g_pc.turret()) && !g_menu.is_open() && (SDL_GetWindowFlags(g_window) & SDL_WINDOW_INPUT_FOCUS);
    if ((SDL_GetRelativeMouseMode() == SDL_TRUE) != want) SDL_SetRelativeMouseMode(want ? SDL_TRUE : SDL_FALSE);
    g_pc.motion.reset();
    cttr::input::orbit.release();
    cttr::input::turretMouse.release();
    g_wheel_up_until = g_wheel_down_until = 0;
    g_mouse_sum_x = g_mouse_sum_y = 0;
    g_mouse_vx = g_mouse_vy = 0.0;
}

void remember_keys_time() {
    std::error_code error;
    const auto t = std::filesystem::last_write_time(cttr::machine::os::path(g_keys_path), error);
    if (!error) g_keys_time = t;
}

bool read_keys(const std::string& path, std::string& text) {
    auto* f=cttr::machine::os::open(path,"rb");
    if (!f) return false;
    char buffer[4096];
    while (const auto n=std::fread(buffer,1,sizeof(buffer),f)) text.append(buffer,n);
    std::fclose(f);
    return true;
}

// Reads keys.ini; writes it with the defaults when it is missing. A line that cannot be read is logged and ignored.
void load_keys() {
    std::string text;
    const bool have=read_keys(g_keys_path,text);
    if (!have) {
        if (std::FILE *out = cttr::machine::os::open(g_keys_path, "w")) {
            const std::string defaults = g_pc.defaults();
            std::fwrite(defaults.data(), 1, defaults.size(), out);
            std::fclose(out);
            std::fprintf(stderr, "[keys] wrote %s with the default keys\n", g_keys_path.c_str());
        } else {
            std::fprintf(stderr, "[keys] cannot write %s: the default keys are used and cannot be changed\n", g_keys_path.c_str());
        }
    }
    keymap::Config config = g_pc.bindings();
    std::vector<std::string> problems;
    if (have) keymap::parse(text, config, problems);
    // The app may write its choice of the renderer before the game's first start: then the file becomes the full one with that choice.
    if (have && text.starts_with(keymap::kAppMark)) {
        if (std::FILE *out = cttr::machine::os::open(g_keys_path, "w")) {
            const std::string full = keymap::with_renderer(g_pc.defaults(), config.renderer == 1);
            std::fwrite(full.data(), 1, full.size(), out);
            std::fclose(out);
        }
    }
    for (const std::string &p : problems) std::fprintf(stderr, "[keys] %s, %s\n", g_keys_path.c_str(), p.c_str());
    g_keys = config;
    if(g_pc.enabled()) {
        g_pc.configure(text);
        // The two control diagrams can appear before the game switches
        // profiles. Read the other layout without applying its settings.
        auto other=g_pc;
        other.mode=g_pc.racing()?cttr::input::Mode::foot:cttr::input::Mode::race;
        g_otherKeys=other.bindings();
        g_otherAim=true;
        std::string source;
        if (read_keys(other.path(),source)) {
            std::vector<std::string> errors;
            keymap::parse(source,g_otherKeys,errors);
            g_otherAim=other.camera(source).gunner!=0;
        }
    }
    if (!g_look_forced && config.look >= 0) g_look = config.look;
    g_keys.look = g_look;
    apply_video_options();
    remember_keys_time();
    std::fprintf(stderr, "[keys] %s: %s%zu problem%s; mouse stick %s\n", g_keys_path.c_str(), have ? "read, " : "defaults, ", problems.size(),
                 problems.size() == 1 ? "" : "s", g_keys.mouse_stick == 0 ? "off" : g_keys.mouse_stick == 1 ? "left" : "right");
    apply_mouse_mode();
}

// when the window gets the focus back, and when the menu opens: pick up changes the player made to keys.ini
bool load_controller_file(bool initial) {
    static const auto path = cttr::machine::os::env("CTTR_CONTROLLERS");
    static std::filesystem::file_time_type stamp{};
    if (path.empty()) return true;
    std::error_code error;
    const auto modified = std::filesystem::last_write_time(cttr::machine::os::path(path),error);
    if (!initial && !error && modified==stamp) return true;
    auto* file = cttr::machine::os::open(path, "rb");
    int line = 0;
    const bool valid = file && cttr::load_controllers(file,line);
    if (file) std::fclose(file);
    if (!valid) {
        std::fprintf(stderr, "[pad] cannot read controller settings at %s line %d\n",path.c_str(),line);
        return false;
    }
    stamp = modified;
    std::fprintf(stderr, "[pad] controller settings loaded from %s\n", path.c_str());
    return true;
}

void reload_keys_if_changed() {
    if (g_keys_path.empty()) return;
    std::error_code error;
    const auto t = std::filesystem::last_write_time(cttr::machine::os::path(g_keys_path), error);
    if (error || t != g_keys_time) load_keys();  // missing: written again with the defaults
}

// A stick pushed by keys: all the way in a direction; two keys make a diagonal that is as far from the middle as a straight push
// (not 1.4 times as far, which the game would take as a push past the stick's circle).
void push_stick(int dx, int dy, std::uint8_t &x, std::uint8_t &y) {
    const bool diagonal = dx != 0 && dy != 0;
    if (dx) x = diagonal ? static_cast<std::uint8_t>(0x80 + dx * 90) : (dx < 0 ? 0x00 : 0xFF);
    if (dy) y = diagonal ? static_cast<std::uint8_t>(0x80 + dy * 90) : (dy < 0 ? 0x00 : 0xFF);
}

// the mouse as a stick: how fast it moves, sampled every 16 ms (the window thread runs more often than the game's frames)
void mouse_stick_value(std::uint8_t &x, std::uint8_t &y) {
    const Uint32 now = SDL_GetTicks();
    const Uint32 dt = now - g_mouse_sample;
    if (dt >= 16) {
        g_mouse_vx = g_mouse_vx * 0.5 + 0.5 * g_mouse_sum_x / dt;
        g_mouse_vy = g_mouse_vy * 0.5 + 0.5 * g_mouse_sum_y / dt;
        g_mouse_sum_x = g_mouse_sum_y = 0;
        g_mouse_sample = now;
    }
    const auto level = [&](double v) {
        double d = v * 60.0 * g_keys.mouse_speed;
        // past the game's own dead zone at once, so slow mouse moves still turn the camera
        if (std::abs(d) > 2.0) d += std::copysign(g_keys.mouse_deadzone * 127.0, d);
        return static_cast<std::uint8_t>(std::clamp(128.0 + d, 0.0, 255.0));
    };
    x = level(g_keys.mouse_invert & 1 ? -g_mouse_vx : g_mouse_vx);
    y = level(g_keys.mouse_invert & 2 ? -g_mouse_vy : g_mouse_vy);
}

// These inputs always navigate the original front end and pause pages.
// Keep the reader and the glyph resolver in sync after a gameplay rebind.
bool menu_reserved(int input) {
    return input==SDL_SCANCODE_BACKSPACE || input==SDL_SCANCODE_RETURN || input==SDL_SCANCODE_KP_ENTER ||
           input==keymap::kMouseLeft || input==keymap::kMouseRight ||
           input==keymap::kWheelUp || input==keymap::kWheelDown;
}

bool needs_start_fallback() {
    const auto& start=g_keys.inputs[keymap::Start];
    return std::all_of(start.begin(),start.end(),menu_reserved);
}

// the keyboard and the mouse as the first controller
void read_keyboard(std::uint16_t &pressed, std::uint8_t &lx, std::uint8_t &ly, std::uint8_t &rx, std::uint8_t &ry) {
    const Uint8 *keys = SDL_GetKeyboardState(nullptr);
    // mouse buttons only count while the window is the one in front (a click on another window is not for the game)
    const bool focus = !g_window || (SDL_GetWindowFlags(g_window) & SDL_WINDOW_INPUT_FOCUS);
    if (!focus && g_pc.enabled() && g_script.empty()) return;
    const Uint32 mouse = focus && !g_pc.released ? SDL_GetMouseState(nullptr, nullptr) : 0;
    const Uint32 now = SDL_GetTicks();
    const auto down = [&](int input) {
        for (const auto& step:g_pc_steps)
            if (step.kind==Step::kKey && step.control==input) return true;
        switch (input) {
        case keymap::kMouseLeft: return (mouse & SDL_BUTTON_LMASK) != 0;
        case keymap::kMouseMiddle: return (mouse & SDL_BUTTON_MMASK) != 0;
        case keymap::kMouseRight: return (mouse & SDL_BUTTON_RMASK) != 0;
        case keymap::kMouseX1: return (mouse & SDL_BUTTON_X1MASK) != 0;
        case keymap::kMouseX2: return (mouse & SDL_BUTTON_X2MASK) != 0;
        case keymap::kWheelUp: return static_cast<Sint32>(g_wheel_up_until - now) > 0;
        case keymap::kWheelDown: return static_cast<Sint32>(g_wheel_down_until - now) > 0;
        default: return input > 0 && input < SDL_NUM_SCANCODES && keys[input] != 0;
        }
    };
    const bool front=g_pc.paused || (g_pc.enabled() && g_pc.mode==cttr::input::Mode::menus);
    const bool gunner=g_pc.turret() && g_pc.mouseAllowed() && cttr::input::gunnerActive.load();
    if (front) {
        if (!down(keymap::kMouseLeft)) g_pc_click=false;
        if ((!g_pc_click && down(keymap::kMouseLeft)) || down(SDL_SCANCODE_RETURN) || down(SDL_SCANCODE_KP_ENTER)) pressed|=kCross;
        if (down(keymap::kMouseRight) || down(SDL_SCANCODE_BACKSPACE)) pressed|=(g_pause_page?kStart:kTriangle);
        using cttr::pause::Action;
        switch(g_pause_pointer.sample(cttr::pause::page.load(),cttr::machine::frames_run())) {
        case Action::up: pressed|=kUp;break;
        case Action::down: pressed|=kDown;break;
        case Action::confirm: pressed|=kCross;break;
        default: break;
        }
        if (down(keymap::kWheelUp)) pressed|=kUp;
        if (down(keymap::kWheelDown)) pressed|=kDown;
    }
    const auto any = [&](int action) {
        for (int input : g_keys.inputs[action])
            if (!(gunner && action==keymap::Circle && input==keymap::kMouseLeft) &&
                !(front && menu_reserved(input)) && down(input)) return true;
        return false;
    };
    for (unsigned i=0;i<std::size(actions);++i)
        if (any(actions[i])) pressed|=1u<<i;
    if (front && needs_start_fallback() && down(SDL_SCANCODE_ESCAPE)) pressed|=kStart;
    if (any(keymap::Rage)) pressed |= kL3 | kR3;
    // two opposite keys together cancel each other
    const int ldx = (any(keymap::LeftRight) ? 1 : 0) - (any(keymap::LeftLeft) ? 1 : 0);
    const int ldy = (any(keymap::LeftDown) ? 1 : 0) - (any(keymap::LeftUp) ? 1 : 0);
    const int rdx = (any(keymap::RightRight) ? 1 : 0) - (any(keymap::RightLeft) ? 1 : 0);
    const int rdy = (any(keymap::RightDown) ? 1 : 0) - (any(keymap::RightUp) ? 1 : 0);
    // The on-foot game applies its own axis response before testing run speed.
    if (g_pc.enabled() && g_pc.mode == cttr::input::Mode::foot && ldx && ldy) {
        lx = ldx < 0 ? 0 : 255;
        ly = ldy < 0 ? 0 : 255;
    } else push_stick(ldx, ldy, lx, ly);
    push_stick(rdx, rdy, rx, ry);
    if (ldx || ldy) {
        g_last_dx = ldx;
        g_last_dy = ldy;
    }
    // The roll: God of War's evade is a push of the right stick. While the roll key is held the walk keys push it too (the left
    // stick keeps its push, so Kratos faces the way he rolls); held with no walk key, it rolls the way he was last walking.
    if (any(keymap::Roll)) {
        const bool walking = ldx || ldy;
        push_stick(walking ? ldx : g_last_dx, walking ? ldy : g_last_dy, rx, ry);
    }
    if (g_pc.enabled() && ((pressed & kR3) || rdx || rdy)) cttr::input::orbit.release();
    if (!cttr::online::game && g_pc.mouseAllowed() && g_pc.direct(g_keys) && !g_menu.is_open()) {
        auto& motion=g_pc.motion;
        if (motion.dx || motion.dy) {
            cttr::input::orbit.move(motion.dx,motion.dy,g_keys.mouse_speed,g_keys.mouse_invert);
            motion.reset();
        }
    } else if (gunner && !g_menu.is_open()) {
        if (down(keymap::kMouseLeft)) pressed|=kR2;
        auto& motion=g_pc.motion;
        if (motion.dx || motion.dy)
            cttr::input::turretMouse.move(motion.dx,motion.dy,g_keys.mouse_speed,g_keys.mouse_invert);
        motion.reset();
    } else if (g_pc.turret() && g_pc.mouseAllowed() && down(keymap::kMouseMiddle)) {
        g_pc.motion.sample(cttr::machine::frames_run(),g_keys.mouse_speed,g_keys.mouse_deadzone,g_keys.mouse_invert);
        if (g_pc.motion.x!=128) lx=g_pc.motion.x;
        if (g_pc.motion.y!=128) ly=g_pc.motion.y;
    } else if (g_keys.mouse_stick && g_pc.mouseAllowed()) {
        std::uint8_t mx = 0x80, my = 0x80;
        if (g_pc.enabled()) {
            g_pc.motion.sample(cttr::machine::frames_run(),g_keys.mouse_speed,g_keys.mouse_deadzone,g_keys.mouse_invert);
            mx=g_pc.motion.x;
            my=g_pc.motion.y;
        } else mouse_stick_value(mx, my);
        std::uint8_t &sx = g_keys.mouse_stick == 1 ? lx : rx, &sy = g_keys.mouse_stick == 1 ? ly : ry;
        if (sx == 0x80) sx = mx;
        if (sy == 0x80) sy = my;
    } else if (g_pc.turret()) g_pc.motion.reset();
}

void poll_port(int port) {
    static bool plugged[4] = {};
    SDL_GameController *pad = g_pads[port];
    if (port > 0 && plugged[port] != (pad != nullptr)) {
        plugged[port] = pad != nullptr;
        cttr::machine::set_pad_connected(port, plugged[port]);
    }
    std::uint16_t pressed = 0;
    std::uint8_t l2 = 0xFF, r2 = 0xFF;
    std::uint8_t lx = 0x80, ly = 0x80, rx = 0x80, ry = 0x80;
    if (port == 0) read_keyboard(pressed, lx, ly, rx, ry);
    if (pad) {
        const auto& profile = cttr::controllers[port];
        for (const PadBinding &b : kPadButtons)
            if (b.button != SDL_CONTROLLER_BUTTON_BACK && b.button != SDL_CONTROLLER_BUTTON_START &&
                SDL_GameControllerGetButton(pad, b.button)) pressed |= profile.map(b.mask);
        // Select, then Start opens the quick menu, and the game must get neither. So the game gets this Select late: once it has been
        // held for 300 ms without Start, or as a short press when it is let go without Start. (Start first and then Select would
        // already have reached the game: the way is Select first.) A Select of the keyboard (Tab) is not held back.
        const bool sel = SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_BACK), st = SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_START);
        const Uint32 now = SDL_GetTicks();
        bool select_to_game = false;
        if (sel) {
            if (!select_since[port]) select_since[port] = now ? now : 1;
            if (st) select_combo[port] = true;
            select_to_game = !select_combo[port] && now - select_since[port] >= 300;
        } else {
            if (select_since[port] && !select_combo[port]) select_tap_until[port] = now + 80;
            select_since[port] = 0;
            select_combo[port] = false;
        }
        if (select_to_game || static_cast<Sint32>(select_tap_until[port] - now) > 0) pressed |= profile.map(kSelect);
        if (!sel && st) pressed |= profile.map(kStart);
        const auto trigger = [&](SDL_GameControllerAxis a, std::uint16_t source) {
            const int v = SDL_GameControllerGetAxis(pad, a);
            const int threshold = profile.trigger < 0 ? 2000 : profile.trigger;
            const auto bit = profile.map(source);
            if (!bit || v <= threshold) return;
            if (bit==kL2 || bit==kR2) {
                auto& pressure = bit==kL2 ? l2 : r2;
                const int start = profile.trigger < 0 ? 0 : threshold;
                const int level = std::max(1, (v-start)*255/(32767-start));
                pressure = static_cast<std::uint8_t>(std::max((pressed & bit) ? int(pressure) : 0,level));
            }
            pressed |= bit;
        };
        trigger(SDL_CONTROLLER_AXIS_TRIGGERLEFT, kL2);
        trigger(SDL_CONTROLLER_AXIS_TRIGGERRIGHT, kR2);
        stick(port, pad, SDL_CONTROLLER_AXIS_LEFTX, SDL_CONTROLLER_AXIS_LEFTY, lx, ly);
        stick(port, pad, SDL_CONTROLLER_AXIS_RIGHTX, SDL_CONTROLLER_AXIS_RIGHTY, rx, ry);
    }
    // Intercept the board and pause rows after mapping physical buttons
    // and acknowledged pointer clicks.
    if (!port && !g_menu.is_open() && !g_block_input[0] && !cttr::online::game) {
        const auto frame=cttr::machine::frames_run();
        if (g_shortcut.pulse(frame)) pressed = kStart;
        // A link to an original submenu uses the same acknowledged
        // navigation as a mouse click. Wait until Select was released.
        if (g_game_row>=0) {
            g_game_pointer.click(g_game_row,g_pause_page,frame);
            g_game_row=-1;
        }
        if (g_game_pointer.target>=0 && pressed) g_game_pointer.cancel();
        if (cttr::board::enabled && g_game_pointer.target<0) {
            const int direction=(pressed&kUp) || ly<50?-1:(pressed&kDown) || ly>205?1:0;
            if (g_root_cursor.step(g_pause_page,direction) && g_pause_pointer.target<0) {
                pressed&=~(kUp|kDown);
                ly=128;
            }
        }
        if (g_game_pointer.target>=0) {
            using cttr::pause::Action;
            switch (g_game_pointer.sample(g_pause_page,frame)) {
            case Action::up: pressed|=kUp;break;
            case Action::down: pressed|=kDown;break;
            case Action::confirm: pressed|=kCross;break;
            case Action::none: break;
            }
        } else if (!g_pause_page && (pressed&kCross) &&
                   cttr::board::handles(cttr::board::Input::confirm)) {
            // Consume the mapped confirmation before the PS2 network
            // configuration screen can receive it. Split Screen passes through.
            open_menu("Online / LAN",false,true);
        } else if (cttr::pause::settingsSelected(g_pause_page) && (pressed&kCross)) {
            if (g_pause_pointer.target==cttr::pause::settingsRow)
                cttr::pause::multiplayerFocus=g_click_multiplayer;
            g_pause_pointer.cancel();
            const bool lobby=cttr::board::enabled && cttr::pause::multiplayerFocus;
            open_menu(lobby?"Multiplayer":"Settings",true,false,lobby);
        }
    }
    if (const auto& game=cttr::online::game; game && game->ownerWindow) {
        // The native host board owns these controls. Do not send its
        // navigation to the hidden track menu or to the car.
        pressed&=~kStart;
        if (game->controlsOpen || !game->surfaceVisible) {
            g_block_input[port]=true;
            g_browser_button=0;
        } else if (!port && game->stage==cttr::online::Race::browser &&
                   (SDL_GetWindowFlags(g_window)&SDL_WINDOW_INPUT_FOCUS) &&
                   !SDL_TICKS_PASSED(SDL_GetTicks(),g_browser_until))
            pressed|=g_browser_button;
    }
    if (g_menu.is_open()) g_block_input[port] = true;
    if (g_block_input[port]) {
        if (!pressed) g_block_input[port] = false;  // all let go: from the next pass on the game gets this port again
        pressed = 0;
        lx = ly = rx = ry = 0x80;
        l2 = r2 = 0xFF;
    } else {
        rumble(port);  // while the game waits its rumble is not sent again, so it stops after 200 ms
    }
    if (!port && pad && g_pc.direct(g_keys) && (rx!=128 || ry!=128 || (pressed&kR3)))
        cttr::input::orbit.release();
    if (!port && cttr::input::gunnerActive.load())
        cttr::input::turretMouse.stick(lx,ly);
    static std::uint64_t last[4] = {~0ull, ~0ull, ~0ull, ~0ull};
    const std::uint64_t state = pressed | (static_cast<std::uint64_t>(rx) << 16) | (static_cast<std::uint64_t>(ry) << 24) | (static_cast<std::uint64_t>(lx) << 32) |
                                (static_cast<std::uint64_t>(ly) << 40) | (static_cast<std::uint64_t>(l2) << 48) | (static_cast<std::uint64_t>(r2) << 56);
    if (state == last[port]) return;
    last[port] = state;
    if (g_pad_log) {
        static const char *const kNames[16] = {"select", "l3", "r3", "start", "up", "right", "down", "left",
                                               "l2", "r2", "l1", "r1", "triangle", "circle", "cross", "square"};
        std::string names;
        for (int i = 0; i < 16; ++i)
            if (pressed & (1u << i)) names += std::string(" ") + kNames[i];
        std::fprintf(stderr, "[pad] frame %llu port %d buttons %04X%s, left stick %u %u, right stick %u %u, l2 %u r2 %u\n",
                     static_cast<unsigned long long>(cttr::machine::frames_run()), port + 1, pressed, names.empty() ? " none" : names.c_str(), lx, ly, rx, ry,
                     pressed & kL2 ? l2 : 0, pressed & kR2 ? r2 : 0);
    }
    cttr::machine::set_pad_pressure(8, l2, port);
    cttr::machine::set_pad_pressure(9, r2, port);
    cttr::machine::set_pad_buttons(pressed, port);
    cttr::machine::set_pad_axis(0, rx, port);
    cttr::machine::set_pad_axis(1, ry, port);
    cttr::machine::set_pad_axis(2, lx, port);
    cttr::machine::set_pad_axis(3, ly, port);
}

// keys.ini with some lines changed (`change` maps the file's text to the new text, e.g. with keymap::with_look), the other lines as they are
void rewrite_keys_file(const std::function<std::string(const std::string &)> &change, const char *what) {
    if (g_keys_path.empty()) return;
    std::string text;
    if (std::FILE *f = cttr::machine::os::open(g_keys_path, "rb")) {
        char buffer[4096];
        std::size_t n;
        while ((n = std::fread(buffer, 1, sizeof buffer, f)) > 0) text.append(buffer, n);
        std::fclose(f);
    } else {
        text = g_pc.defaults();
    }
    text = change(text);
    if (std::FILE *out = cttr::machine::os::open(g_keys_path, "wb")) {
        std::fwrite(text.data(), 1, text.size(), out);
        std::fclose(out);
        remember_keys_time();
    } else {
        std::fprintf(stderr, "[keys] cannot write %s: the %s is kept until the game closes\n", g_keys_path.c_str(), what);
    }
}

// F2: the next look (step -1: the one before, from the quick menu). The title says which one, and the choice goes into keys.ini (the
// other lines of the file stay as they are).
void cycle_look(int step = 1) {
    if (cttr::machine::gs::backend_on()) {  // PCSX2's renderer has no such looks
        g_notice_text = "Picture look (F2): not with this renderer";
        g_notice_until = SDL_GetTicks() + 4000;
        refresh_title();
        return;
    }
    g_look = (g_look + step + keymap::kLookCount) % keymap::kLookCount;
    g_keys.look = g_look;
    apply_video_options();
    g_notice_text = std::string("Picture look (F2): ") + keymap::look_name(g_look);
    g_notice_until = SDL_GetTicks() + 4000;
    refresh_title();
    std::fprintf(stderr, "[video] picture look %d: %s\n", g_look, keymap::look_name(g_look));
    if (g_look_forced) return;
    rewrite_keys_file([](const std::string &t) { return keymap::with_look(t, g_look); }, "look");
}

// --- the quick menu ---

void toggle_fullscreen() {
#ifdef _WIN32
    if (auto& game=cttr::online::game; game && game->ownerWindow) {
        game->toggleFullscreen=true;
        return;
    }
#endif
    const bool full = SDL_GetWindowFlags(g_window) & SDL_WINDOW_FULLSCREEN;
    SDL_SetWindowFullscreen(g_window, full ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP);
}

void update_display_rate() {
    SDL_DisplayMode mode{};
    const int index = SDL_GetWindowDisplayIndex(g_window);
    cttr::display::refreshHz = index >= 0 && SDL_GetCurrentDisplayMode(index, &mode) == 0 ? mode.refresh_rate : 0;
}

// How far the menu's resolution goes: the painter's memory for more than 4x would be too large, PCSX2's renderer takes 8.
int max_scale() {
    const cttr::machine::gs::Backend *b = cttr::machine::gs::backend_on() ? cttr::machine::gs::g_backend.load() : nullptr;
    return b ? static_cast<int>(b->max_scale) : 4;
}

// The resolution of now into keys.ini for the next start.
void keep_scale(int scale) {
    g_keys.scale = scale;
    rewrite_keys_file([scale](const std::string &t) { return keymap::with_scale(t, scale); }, "resolution");
}

void finish_layout_edit() {
    if (!g_edit_layout) return;
    g_edit_layout=false;
    g_pc.mode=g_play_mode;
    if (g_keys_path!=g_pc.path()) {
        g_keys_path=g_pc.path();
        load_keys();
    }
    refresh_prompts();
}

// Only the game renders the UI. Hand the EE a complete page for its next field.
void publish_menu() {
    if (!g_menu.is_open()) return;
    if (!g_menu.on_keys_page()) finish_layout_edit();
    g_scale_now = g_scale_next = static_cast<int>(cttr::machine::video_scale());
    quickmenu::Values v;
#ifdef _WIN32
    v.multiplayer=true;
    v.matchControls=g_race_window.link && g_race_window.link->controlsOpen.load();
#endif
    v.lobby=g_room;
#ifdef _WIN32
    // STOP can reach the room a few frames after the final acknowledgement.
    if (g_race_window.link && g_race_window.link->reason==cttr::online::Race::ended &&
        g_race_window.link->standings) v.lobby.match.clear();
#endif
    static cttr::garage::Catalog catalog;
    if (g_menu.choosing_mode() && g_room.canChooseMode()) {
        v.modePanel=catalog.modePanel(cttr::machine::os::path(cttr::machine::g_options.disc_path),
                                     unsigned(g_menu.draftMode));
    } else if (g_menu.in_garage() && g_room.slot<cttr::online::capacity && g_room.members[g_room.slot]) {
        const auto& pick=g_menu.choice;
        v.preview=catalog.load(cttr::machine::os::path(cttr::machine::g_options.disc_path),
                               pick.driver,pick.car,pick.cars);
    }
    v.nickname=g_nickname;
    v.lan=g_lan;
    v.configured=!g_lobby_url.empty();
    v.lobbyNote=g_room_note;
    v.look = keymap::look_name(g_look);
    v.scale_now = g_scale_now;
    v.sharp_next = g_sharp_next;
    v.sharp_locked = g_sharp_locked;
    v.overscan = g_overscan;
    v.widescreen = cttr::machine::widescreen_wanted();
    v.widescreen_built = cttr::machine::g_options.widescreen_built;
    v.fullscreen = SDL_GetWindowFlags(g_window) & SDL_WINDOW_FULLSCREEN;
    v.pc_profiles=g_pc.enabled();
    v.game_audio=cttr::pause::enabled(g_pause_page,cttr::pause::soundRow);
    if (g_menu.on_buttons_page()) {
        namespace ui=cttr::ui;
        const int player=ui::player;
        const auto type=ui::style(ui::padDevice[player]);
        const auto& pad=cttr::controllers[player];
        v.layout="Player "+std::to_string(player+1);
        for (int target:pad_actions) {
            const int source=pad.source(target);
            v.key_rows.push_back({g_pc.label(actions[target]),"Unbound"});
            v.key_rows.back().icons.push_back(ui::padIcon(type,source,player));
        }
        v.key_note=g_key_note;
        if (v.key_note.empty() && ui::profile) v.key_note="Controller file active. Changes last this session.";
    } else if (g_menu.on_keys_page()) {
        g_pc.menu(v.key_rows,g_keys);
        v.layout=g_pc.enabled()?(g_pc.racing()?"Racing":"On foot"):"Keyboard & mouse";
        v.key_note=g_key_note;
    }
    auto icons=g_icons;
    auto sheet=g_menu.game_page(v,&icons);
    glyph::publish(std::move(icons),cttr::ui::outline);
    if (g_menu.on_board()) cttr::board::publish(std::move(sheet));
    else cttr::pause::publishSheet(std::move(sheet));
}

void set_notice(const std::string &text) {
    g_notice_text = text;
    g_notice_until = SDL_GetTicks() + 5000;
    refresh_title();
}

#include "native/menu_host.inc"

void refresh_room() {
    bool redraw=false;
    if (g_online.changed()) {
        const auto room=g_online.status();
        if (room!=g_room) {
            if (room.phase!=g_room.phase || room.modeRevision!=g_room.modeRevision) g_room_note.clear();
            if (room.phase!=cttr::online::Phase::room || room.code!=g_room.code ||
                (!room.match.empty() && room.match!=g_room.match)) g_menu.clear_results();
            if (g_menu.is_open() && g_menu.on_lobby() && !room.error.empty() &&
                g_room.phase==cttr::online::Phase::connecting && !g_room.host)
                g_menu.retry_code(room.error);
            if (!g_menu.on_lobby() || !g_menu.is_open()) {
                if (!room.error.empty()) set_notice(room.error);
                else if (room.phase==cttr::online::Phase::room && room.host && room.size()!=g_room.size())
                    set_notice(room.size()>g_room.size()?"Player joined the lobby":"Player left the lobby");
            }
            g_room=room;
            redraw=true;
        }
    }
#ifdef _WIN32
    using cttr::online::Race;
    auto& race=g_race_window;
    // Warm up the standings behind the last race frame. Redrawing the
    // lobby only after process exit used to flash the stale setup page.
    if (race.link && race.link->reason==Race::ended && race.link->standings &&
        g_room.phase==cttr::online::Phase::room && !g_menu.showing_results()) {
        g_focus_hold=false;
        g_menu.show_results(*race.link);
        redraw=true;
    }
    if (race.exited()) {
        const auto why=race.link->reason.load();
        const bool complete=why==Race::ended && race.link->standings.load() &&
                            g_room.phase==cttr::online::Phase::room;
        if (complete) {
            if (!g_menu.is_open() && cttr::board::selection.load()!=cttr::board::Selection::away)
                open_menu("Match results",false,true);
            g_menu.show_results(*race.link);
            g_result_guard=SDL_GetTicks()+350;
            std::fprintf(stderr,"[race] final standings %08x, %u racers\n",
                         race.link->standings.load(),race.link->count);
        }
        race.link.reset();
        g_in_race=false;
        g_match_audio=false;
        g_focus_hold=false;
        g_speed_start=0;
        refresh_title();
        SDL_ShowCursor(SDL_ENABLE);
        g_board_wheel=false;
        g_room_note=complete?"":why==Race::mismatch?"Match out of sync":why==Race::timeout?"Other player timed out":
                    why==Race::failed?"Match could not start":"Match ended";
        g_room_note_until=SDL_GetTicks()+5000;
        for (auto& block:g_block_input) block=true;
        redraw=true;
    }
    if (!g_room.match.empty() && !race.link) {
        auto link=g_online.race();
        if (link && !link->reason) {
            std::wstring exe(32768,L'\0');
            exe.resize(GetModuleFileNameW(nullptr,exe.data(),DWORD(exe.size())));
            const auto& config=cttr::machine::g_options;
            const auto owner=cttr::online::windowHandle(g_window);
            if (!owner || !race.launch(link,exe,cttr::machine::os::path(config.disc_path),
                             cttr::machine::os::path(config.game_dir),L"",owner)) {
                link->end(Race::failed);
                g_room_note="Match could not start";
                g_room_note_until=SDL_GetTicks()+5000;
            } else {
                // A ready guest may have backed out to the Multiplayer
                // board or pause screen while the host pressed Start.
                if (!g_menu.is_open())
                    open_menu("Match setup",true,cttr::board::selection.load()!=cttr::board::Selection::away,true);
                else if (!g_menu.on_lobby())
                    g_menu.open_lobby(g_menu.on_board());
                g_board_wheel=false;
                std::fprintf(stderr,"[race] preparing player %u of %u\n",link->seat+1,link->count);
            }
            redraw=true;
        }
    }
    if (race.link && !race.link->reason) {
        const auto frame=race.link->frame.load();
        const auto stage=race.link->stage.load();
        // The match continues behind the host's Resume board. Drain the
        // original player's audio queue without mixing in its menu music.
        g_match_audio=stage==Race::browser || stage==Race::playing;
        const auto note=frame<cttr::online::barrier?
            "Loading - "+std::to_string(frame*100/cttr::online::barrier)+"%":
            stage==Race::loading?"Loading "+std::string(cttr::online::modeName(race.link->mode)):"Waiting for players";
        if (note!=g_room_note) {
            g_room_note=note;
            g_room_note_until=SDL_GetTicks()+5000;
            redraw=true;
        }
        if (race.link->toggleFullscreen.exchange(false)) toggle_fullscreen();
        const bool showing=race.link->surfaceVisible;
        static Uint32 nextTitle=0;
        if (showing && (!g_in_race || SDL_TICKS_PASSED(SDL_GetTicks(),nextTitle))) {
            // The lobby clock is paused. Report the active swap chain's
            // actual frame rate and notices in the original title bar.
            wchar_t title[384]{};
            const auto surface=reinterpret_cast<HWND>(race.link->surfaceWindow.load());
            if (GetWindowTextW(surface,title,int(std::size(title))))
                SetWindowTextW(cttr::online::windowHandle(g_window),title);
            nextTitle=SDL_GetTicks()+500;
        }
        if (showing!=g_in_race) {
            g_in_race=showing;
            g_focus_hold=showing;
            g_board_wheel=false;
            g_menu.reset_match_focus();
            if (!showing) {
                g_speed_start=0;
                refresh_title();
                SDL_ShowCursor(SDL_ENABLE);
            }
            redraw=true;
        }
    }
#endif
    if (g_room.match.empty() && !g_room_note.empty() && Sint32(SDL_GetTicks()-g_room_note_until)>=0) {
        g_room_note.clear();
        redraw=true;
    }
    if (redraw && g_menu.is_open()) publish_menu();
}

void open_menu(const char *why,bool from_pause,bool board,bool lobby) {
    if (g_menu.is_open() || (!board && !g_pause_page)) return;
    reload_keys_if_changed();
    g_pause_pointer.cancel();
    g_key_note.clear();
    cttr::ui::players=std::clamp(cttr::machine::pad_count(),1,4);
    g_shortcut.target=cttr::pause::Shortcut::none;
    g_board_wheel=false;
    if (board || lobby) g_menu.open_lobby(board);
    else g_menu.open(!from_pause);
    g_play_mode=g_pc.mode;
    g_menu.set_picture_entries(!cttr::machine::gs::backend_on());
#ifdef PS2_GPU
    g_menu.set_renderer_entry(cttr::machine::gs::offered_backend() && g_gpu_present);
#endif
    g_game_row=-1;
    g_game_pointer.cancel();
    g_menu_opened_ticks = SDL_GetTicks();
    SDL_SetRelativeMouseMode(SDL_FALSE);  // the pointer can click the entries
    SDL_ShowCursor(SDL_ENABLE);
    std::fprintf(stderr,"[menu] %s opens (%s) at frame %llu\n",board?"Multiplayer board":"pause page",why,
                 static_cast<unsigned long long>(cttr::machine::frames_run()));
    publish_menu();
}

void close_menu(const char *why) {
    if (!g_menu.is_open()) return;
    save_preferences();
    finish_layout_edit();
    if (g_menu.on_board()) cttr::board::publish({});
    else cttr::pause::publishSheet({});
    g_menu.close();
    refresh_prompts();
    g_speed_start = 0;  // exclude paused time from the first FPS reading after a settings change
    for (bool &blocked : g_block_input) blocked = true;
    SDL_ShowCursor(g_pc.released || g_pause_page?SDL_ENABLE:SDL_DISABLE);
    apply_mouse_mode();
    std::fprintf(stderr,"[menu] closed (%s) after %.1f s\n",why,(SDL_GetTicks()-g_menu_opened_ticks)/1000.0);
}

// the lines of keys.ini for these buttons, written with the keys now in force (comments and every other line stay as they are)
void write_key_lines(const std::vector<int> &actions) {
    if (actions.empty()) return;
    rewrite_keys_file(
        [&](const std::string &text) {
            std::string out = text;
            for (int a : actions) out = keymap::with_inputs(out, a, g_keys.inputs[a]);
            return out;
        },
        "new keys");
}

// Convert SDL's button numbers into keymap inputs.
int mouse_input(Uint8 button) {
    switch (button) {
    case SDL_BUTTON_LEFT: return keymap::kMouseLeft;
    case SDL_BUTTON_MIDDLE: return keymap::kMouseMiddle;
    case SDL_BUTTON_RIGHT: return keymap::kMouseRight;
    case SDL_BUTTON_X1: return keymap::kMouseX1;
    case SDL_BUTTON_X2: return keymap::kMouseX2;
    default: return 0;
    }
}

// Both capture modes consume input until a binding is chosen or cancelled.
bool capture_controller(const SDL_Event& e) {
    namespace ui=cttr::ui;
    const bool button=e.type==SDL_CONTROLLERBUTTONDOWN;
    const bool axis=e.type==SDL_CONTROLLERAXISMOTION;
    const bool cancel=(button && e.cbutton.button==SDL_CONTROLLER_BUTTON_GUIDE) ||
        (e.type==SDL_KEYDOWN && e.key.keysym.scancode==SDL_SCANCODE_ESCAPE) ||
        (e.type==SDL_MOUSEBUTTONDOWN && e.button.button==SDL_BUTTON_RIGHT);
    if (cancel) {
        g_menu.stop_capture();
        g_key_note="Nothing changed.";
    } else if (button || axis) {
        int physical=-1;
        if (button) {
            for (const auto& binding:kPadButtons)
                if (e.cbutton.button==binding.button) physical=std::countr_zero(binding.mask);
        } else if (e.caxis.value>16000) {
            if (e.caxis.axis==SDL_CONTROLLER_AXIS_TRIGGERLEFT) physical=cttr::glyph::l2;
            if (e.caxis.axis==SDL_CONTROLLER_AXIS_TRIGGERRIGHT) physical=cttr::glyph::r2;
        }
        if (physical<0) return true;
        if (pad_port(button?e.cbutton.which:e.caxis.which)!=ui::player) {
            g_key_note="Use the controller for player "+std::to_string(ui::player+1)+".";
        } else {
            const int target=pad_actions[g_menu.key_row()];
            cttr::controllers[ui::player].assign(target,physical);
            ui::rememberPad();
            g_menu.stop_capture();
            g_key_note=std::string(g_pc.label(actions[target]))+" bound to "+
                ui::padIcon(ui::hints(),physical,ui::player).label+".";
            if (ui::profile) g_key_note+=" Session only.";
            refresh_prompts();
        }
    } else return e.type==SDL_KEYDOWN || e.type==SDL_KEYUP || e.type==SDL_MOUSEBUTTONDOWN ||
                  e.type==SDL_MOUSEBUTTONUP || e.type==SDL_MOUSEWHEEL || e.type==SDL_MOUSEMOTION ||
                  e.type==SDL_CONTROLLERBUTTONUP;
    publish_menu();
    return true;
}

bool capture_event(const SDL_Event &e) {
    if (g_menu.on_buttons_page()) return capture_controller(e);
    int input = 0;
    switch (e.type) {
    case SDL_KEYDOWN:
        if (e.key.repeat) return true;
        if (e.key.keysym.scancode == SDL_SCANCODE_ESCAPE) {
            g_menu.stop_capture();
            g_key_note = "Nothing changed.";
            publish_menu();
            return true;
        }
        input = e.key.keysym.scancode;
        break;
    case SDL_MOUSEBUTTONDOWN: input = mouse_input(e.button.button); break;
    case SDL_MOUSEWHEEL: input = e.wheel.y > 0 ? keymap::kWheelUp : e.wheel.y < 0 ? keymap::kWheelDown : 0; break;
    case SDL_CONTROLLERBUTTONDOWN:
        g_menu.stop_capture();
        g_key_note = "Nothing changed.";
        publish_menu();
        return true;
    case SDL_KEYUP: case SDL_MOUSEBUTTONUP: case SDL_MOUSEMOTION: case SDL_CONTROLLERBUTTONUP: case SDL_CONTROLLERAXISMOTION: return true;
    default: return false;
    }
    if (input == 0) return true;
    std::vector<int> changed;
    std::string message;
    if (g_pc.enabled() && input==SDL_SCANCODE_F3) {
        g_key_note="F3 releases the mouse. Choose another key.";
        publish_menu();
        return true;
    }
    const int action = g_pc.rowAction(g_menu.key_row());
    if (!keymap::assign_input(g_keys, action, input, changed, message)) {
        g_key_note = message;  // (it stays waiting)
    } else {
        g_menu.stop_capture();
        g_key_note = std::string(g_pc.label(action))+" bound to "+keymap::input_name(input)+".";
        if (changed.size()>1 && changed[1]<g_pc.rowsCount()) g_key_note+=" Swapped with "+std::string(g_pc.label(changed[1]))+".";
        write_key_lines(changed);
        refresh_prompts();
        std::fprintf(stderr, "[menu] keys: %s\n", message.c_str());
    }
    publish_menu();
    return true;
}

// what an entry does; step is -1 or 1 for left and right (Enter and a click go forward)
void menu_command(quickmenu::Command c, int step) {
    using quickmenu::Command;
    switch (c) {
    case Command::none: publish_menu(); return;  // (Quit asked once: the entry shows the question)
    case Command::network:
        g_lan=!g_lan;
        g_online.leave();
        refresh_room();
        break;
    case Command::hostRoom: case Command::joinRoom: {
        g_online.connect(g_lan?"lan":g_lobby_url,c==Command::hostRoom?"":g_menu.code.digits,g_nickname);
        refresh_room();
        break;
    }
    case Command::leaveRoom:
        g_online.leave();
        refresh_room();
        break;
    case Command::startRace: g_online.start(); break;
    case Command::confirmMode: g_online.chooseMode(g_menu.draftMode); break;
    case Command::endRace:
        if (g_room.host && !g_room.slot && !g_room.match.empty()) g_online.stopRace();
        break;
    case Command::resumeRace:
#ifdef _WIN32
        if (g_race_window.link) g_race_window.link->controlsOpen=false;
#endif
        break;
    case Command::nickname:
        g_menu.draftName=g_nickname;
        if (!g_nickname.empty()) g_menu.nameGrid.cell=quickmenu::Menu::NameGrid::done;
        break;
    case Command::saveName: {
        g_nickname=g_menu.draftName;
        const auto path=cttr::machine::quick_folder("nickname.txt");
        if (auto* f=cttr::machine::os::open(path,"w")) {
            std::fprintf(f,"%s\n",g_nickname.c_str());
            std::fclose(f);
        } else set_notice("Could not save nickname");
        break;
    }
    case Command::confirmPick: g_online.pick(g_menu.choice.driver,g_menu.choice.car);break;
    case Command::ready:
        g_online.toggle();
        break;
    case Command::copyCode:
        g_room_note=SDL_SetClipboardText(g_room.code.c_str())==0?"Code copied":"Could not copy";
        g_room_note_until=SDL_GetTicks()+2500;
        break;
    case Command::pasteCode: {
        char* text=SDL_GetClipboardText();
        if (!text || !g_menu.code.paste(text)) g_menu.code.hint="Paste an 8 digit code";
        SDL_free(text);
        g_menu.focus_code();
        break;
    }
    case Command::adjust: g_menu.change(step); break;
    case Command::resume: {
        const bool start=g_menu.on_shortcuts();
        close_menu(start?"Resume":"Back");
        if (start) g_shortcut.request(cttr::pause::Shortcut::resume,cttr::machine::frames_run());
        return;
    }
    case Command::save:
        close_menu("Quick save");
        cttr::machine::quick_request(cttr::machine::QuickKey::save);
        return;
    case Command::load:
        close_menu("Quick load");
        cttr::machine::quick_request(cttr::machine::QuickKey::load);
        return;
    case Command::renderer:  // two of them: left, right and Enter all mean the other one
        close_menu("Renderer");
        cttr::machine::quick_request(cttr::machine::QuickKey::renderer);
        return;
    case Command::look: cycle_look(step); break;
    case Command::scale:
        if (cttr::view().width) {
            set_notice("Resolution fixed by CTTR launch settings");
            break;
        }
        g_scale_now = g_scale_next = (static_cast<int>(cttr::machine::video_scale()) - 1 + step + max_scale()) % max_scale() + 1;
        cttr::machine::set_video_scale(static_cast<std::uint32_t>(g_scale_next));
        keep_scale(g_scale_next);
        set_notice("Resolution " + std::to_string(g_scale_next) + "x" +
                   (g_scale_locked ? " (PS2_SCALE still sets the next start)" : ""));
        std::fprintf(stderr, "[menu] resolution switched live to %dx\n", g_scale_next);
        break;
    case Command::sharp_2d:
        if (g_sharp_locked) {
            set_notice("Text and menus are set by PS2_SHARP_2D; remove it to choose here");
            break;
        }
        g_sharp_next = (g_sharp_next + step + 3) % 3;
        g_keys.sharp_2d = g_sharp_next;
        rewrite_keys_file([](const std::string &t) { return keymap::with_sharp_2d(t, g_sharp_next); }, "2D art filter");
        set_notice(std::string("Text and menus: ") + keymap::sharp_2d_word(g_sharp_next) + (g_sharp_next == g_sharp_now ? "" : ", used when the game starts the next time"));
        std::fprintf(stderr, "[menu] 2D art %s for the next start (this run: %s)\n", keymap::sharp_2d_word(g_sharp_next), keymap::sharp_2d_word(g_sharp_now));
        break;
    case Command::overscan: {
        static const char *const kCrop[] = {"off", "3%", "5%", "7%", "10%"};
        g_overscan = (g_overscan + step + kOverscanCount) % kOverscanCount;
        apply_video_options();
        set_notice(std::string("Overscan crop: ") + kCrop[g_overscan]);
        std::fprintf(stderr, "[menu] overscan crop: %s\n", kCrop[g_overscan]);
        break;
    }
    case Command::widescreen: {
        if (cttr::view().width) {
            set_notice("Aspect ratio fixed by CTTR launch settings");
            break;
        }
        // takes effect at the game's next frame (the 16:9 stretch and the game's widescreen words together; cttr::machine::set_widescreen)
        if (cttr::machine::g_options.widescreen_built) {
            set_notice("Widescreen: 16:9 is built into this game");
            std::fprintf(stderr, "[menu] widescreen: 16:9 is built into this game, not switched\n");
            break;
        }
        const bool on = !cttr::machine::widescreen_wanted();
        cttr::machine::set_widescreen(on);
        g_keys.widescreen = on ? 1 : 0;
        set_notice(std::string("Widescreen: ") + (on ? "16:9" : "4:3"));
        std::fprintf(stderr, "[menu] widescreen %s\n", on ? "on" : "off");
        rewrite_keys_file([on](const std::string &t) { return keymap::with_widescreen(t, on); }, "widescreen setting");
        break;
    }
    case Command::fullscreen: toggle_fullscreen(); break;
    case Command::preferences: case Command::mix:
        g_game_row=c==Command::mix?cttr::pause::soundRow:cttr::pause::settingsRow;
        close_menu(c==Command::mix?"Game sound":"Game preferences");
        return;
    case Command::pad_keys: g_key_note.clear(); break;
    case Command::change_keys: case Command::race_keys:
        g_key_note.clear();
        if (g_pc.enabled()) {
            g_edit_layout=true;
            g_pc.mode=c==Command::race_keys?cttr::input::Mode::race:cttr::input::Mode::foot;
            if (g_keys_path!=g_pc.path()) {
                g_keys_path=g_pc.path();
                load_keys();
            }
        }
        break;
    case Command::key_edit:
        g_key_note.clear();
        if (!g_menu.on_buttons_page() && g_menu.key_row()>=g_pc.rowsCount() && g_menu.key_row()<g_pc.rows()) {
            g_menu.stop_capture();
            g_pc.adjust(g_keys,g_menu.key_row()-g_pc.rowsCount(),step<0?-1:1);
            rewrite_keys_file([](const std::string& text){return g_pc.writeSettings(text,g_keys);},"mouse settings");
        }
        break;
    case Command::key_defaults: {
        if (g_menu.on_buttons_page()) {
            auto& pad=cttr::controllers[cttr::ui::player];
            for (int i=0;i<16;i++) pad.binding[i]=1u<<i;
            cttr::ui::rememberPad();
            g_key_note="Controller bindings restored.";
            break;
        }
        std::vector<int> changed;
        if (g_pc.enabled()) {
            auto defaults=g_pc.bindings();
            for (int i=0;i<keymap::kChangeableCount;++i) {
                if (defaults.inputs[i]!=g_keys.inputs[i]) changed.push_back(i);
                g_keys.inputs[i]=defaults.inputs[i];
            }
            g_keys.mouse_stick=defaults.mouse_stick;
            g_keys.mouse_speed=defaults.mouse_speed;
            g_keys.mouse_deadzone=defaults.mouse_deadzone;
            g_keys.mouse_invert=defaults.mouse_invert;
            g_pc.released=false;
            g_pc.configure("");
            rewrite_keys_file([](const std::string& text){return g_pc.writeSettings(text,g_keys);},"mouse settings");
        } else keymap::restore_default_inputs(g_keys, changed);
        write_key_lines(changed);
        g_key_note = changed.empty() ? "These are the default keys already." : "The default keys are back.";
        std::fprintf(stderr, "[menu] the default keys are back (%zu button%s changed)\n", changed.size(), changed.size() == 1 ? "" : "s");
        break;
    }
    default: return; // page changes are handled by Menu
    case Command::quit:
        cttr::machine::halt("quit from the quick menu");
        close_menu("Quit the game");
        return;
    }
    publish_menu();
}

bool is_help_key(SDL_Scancode k) {
    const std::vector<int> &keys = g_keys.inputs[keymap::Help];
    return std::find(keys.begin(), keys.end(), static_cast<int>(k)) != keys.end();
}

bool is_menu_key(SDL_Scancode k) {
    const std::vector<int> &keys = g_keys.inputs[keymap::Menu];
    return k == SDL_SCANCODE_F1 || std::find(keys.begin(), keys.end(), static_cast<int>(k)) != keys.end();
}

// the pointer in window pixels (events can be in the SDL renderer's logical units; the mouse state is not)
bool menu_pointer_select() {
    int x = 0, y = 0, ww = 1, wh = 1;
    SDL_GetMouseState(&x, &y);
    SDL_GetWindowSize(g_window, &ww, &wh);
    if (g_menu.entering_name()) return g_menu.pick_name(x,y,ww,wh,cttr::view().ratio());
    const float aspect=cttr::view().ratio();
    const int row=cttr::pause::hit(x,y,ww,wh,aspect,g_menu.on_board());
    return g_menu.pick_row(row,x<ww/2?-1:1);
}

void menu_shortcut(cttr::pause::Shortcut::Target target) {
    using namespace cttr::pause;
    if (!g_pause_page) {
        if (target==Shortcut::utilities && cttr::board::handles(cttr::board::Input::shortcut)) {
            open_menu("Multiplayer shortcut",false,true);
            return;
        }
        if (!g_pc.paused && cttr::input::current.load()!=cttr::input::Mode::menus)
            g_shortcut.request(target,cttr::machine::frames_run());
        return;
    }
    const bool bindings=target==Shortcut::bindings;
    open_menu(bindings?"Bindings":"Shortcuts",bindings);
    if (bindings) {
        g_menu.open_bindings();
        menu_command(g_pc.racing()?quickmenu::Command::race_keys:quickmenu::Command::change_keys,1);
    }
}

// Handle digits before remapped shortcuts. Keep the eight slots editable
// without a keyboard, including a leading zero and corrections in the middle.
bool room_code_event(const SDL_Event& e) {
    using quickmenu::Command;
    auto& code=g_menu.code;
    const bool editing=g_menu.editing_digit();
    if (e.type==SDL_KEYDOWN) {
        const auto key=e.key.keysym.scancode;
        if (key==SDL_SCANCODE_V && (e.key.keysym.mod&KMOD_CTRL)) {
            if (!e.key.repeat) menu_command(Command::pasteCode,1);
            return true;
        }
        if (key>=SDL_SCANCODE_1 && key<=SDL_SCANCODE_0)
            code.type((key-SDL_SCANCODE_1+1)%10);
        else if (key>=SDL_SCANCODE_KP_1 && key<=SDL_SCANCODE_KP_0)
            code.type((key-SDL_SCANCODE_KP_1+1)%10);
        else if (key==SDL_SCANCODE_BACKSPACE) code.erase();
        else if (key==SDL_SCANCODE_DELETE) code={};
        else if (key==SDL_SCANCODE_TAB) {
            g_menu.move(e.key.keysym.mod&KMOD_SHIFT?-1:1);
            publish_menu();
            return true;
        } else if (editing && key==SDL_SCANCODE_LEFT) code.move(-1);
        else if (editing && key==SDL_SCANCODE_RIGHT) code.move(1);
        else if (editing && key==SDL_SCANCODE_UP) code.cycle(1);
        else if (editing && key==SDL_SCANCODE_DOWN) code.cycle(-1);
        else return false;
    } else if (e.type==SDL_CONTROLLERBUTTONDOWN) {
        const auto button=e.cbutton.button;
        if (button==SDL_CONTROLLER_BUTTON_X) {
            menu_command(Command::pasteCode,1);
            return true;
        }
        if (!editing) return false;
        if (button==SDL_CONTROLLER_BUTTON_DPAD_LEFT) code.move(-1);
        else if (button==SDL_CONTROLLER_BUTTON_DPAD_RIGHT) code.move(1);
        else if (button==SDL_CONTROLLER_BUTTON_DPAD_UP) code.cycle(1);
        else if (button==SDL_CONTROLLER_BUTTON_DPAD_DOWN) code.cycle(-1);
        else if (button==SDL_CONTROLLER_BUTTON_A && !cttr::online::validCode(code.digits) &&
                 (code.cursor<7 || code.digits[code.cursor]=='-')) {
            if (code.digits[code.cursor]=='-') code.type(0);
            else code.move(1);
        } else return false;
    } else return false;
    g_menu.focus_code();
    publish_menu();
    return true;
}

// Keys, buttons and the mouse for the menu. True when the event was the menu's (while it is open every key and button is).
bool menu_event(const SDL_Event &e) {
    using quickmenu::Command;
    if (!g_menu.is_open()) {
        if (e.type == SDL_KEYDOWN && !e.key.repeat && is_menu_key(e.key.keysym.scancode)) {
            menu_shortcut(cttr::pause::Shortcut::utilities);
            return true;
        }
        if (e.type == SDL_CONTROLLERBUTTONDOWN) {
            SDL_GameController *pad = SDL_GameControllerFromInstanceID(e.cbutton.which);
            const int b = e.cbutton.button;
            const bool both = pad && ((b == SDL_CONTROLLER_BUTTON_START && SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_BACK)) ||
                                      (b == SDL_CONTROLLER_BUTTON_BACK && SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_START)));
            if (b == SDL_CONTROLLER_BUTTON_GUIDE || both) {
                menu_shortcut(cttr::pause::Shortcut::utilities);
                return true;
            }
        }
        return false;
    }
    if (g_menu.loading_match()) {
        // Back dismisses a question, never the lobby or the match itself.
        if ((e.type==SDL_KEYDOWN && (is_menu_key(e.key.keysym.scancode) ||
             e.key.keysym.scancode==SDL_SCANCODE_F5 || e.key.keysym.scancode==SDL_SCANCODE_F8 ||
             e.key.keysym.scancode==SDL_SCANCODE_F9)) ||
            (e.type==SDL_CONTROLLERBUTTONDOWN && (e.cbutton.button==SDL_CONTROLLER_BUTTON_START ||
             e.cbutton.button==SDL_CONTROLLER_BUTTON_GUIDE))) return true;
    }
    const auto side = [](int step) {
        if (g_menu.choosing_mode()) {
            g_menu.move_mode(step,0);
            publish_menu();
            return;
        }
        if (g_menu.in_garage()) {
            g_menu.move(step);
            publish_menu();
            return;
        }
        if (g_menu.entering_name()) {
            g_menu.nameGrid.move(step,0);
            publish_menu();
            return;
        }
        const bool option=g_menu.on_keys_page() && !g_menu.on_buttons_page() &&
                          g_menu.key_row()>=g_pc.rowsCount() && g_menu.key_row()<g_pc.rows();
        menu_command(option?Command::key_edit:g_menu.side(),step);
    };
    const auto move = [](int step) {
        g_menu.move(step);
        publish_menu();
    };
    // Pop one page or leave Settings at its root.
    const auto back = [](const char *why) {
        if (g_menu.back()) publish_menu();
        else if (g_menu.on_shortcuts()) menu_command(Command::resume,1);
        else close_menu(why);
    };
    if (g_menu.capturing()) return capture_event(e);
    if (g_menu.entering_name() && e.type==SDL_KEYDOWN) {
        auto key=e.key.keysym.sym?e.key.keysym.sym:SDL_GetKeyFromScancode(e.key.keysym.scancode);
        if (key>=SDLK_KP_1 && key<=SDLK_KP_0) key='0'+(key-SDLK_KP_1+1)%10;
        if (key==SDLK_BACKSPACE || key==SDLK_DELETE || (key>='a' && key<='z') || (key>='0' && key<='9')) {
            g_menu.type_name(key==SDLK_DELETE?0:key==SDLK_BACKSPACE?'\b':char(key>='a'?key-32:key));
            // Direct typing makes Enter save. Arrow navigation keeps
            // Enter and Space available to press the highlighted key.
            g_menu.nameGrid.cell=quickmenu::Menu::NameGrid::done;
            publish_menu();
            return true;
        }
    }
    if (g_menu.entering_code() && room_code_event(e)) return true;
    if (g_menu.on_lobby() && g_room.phase==cttr::online::Phase::room && e.type==SDL_KEYDOWN &&
        e.key.keysym.scancode==SDL_SCANCODE_C && (e.key.keysym.mod&KMOD_CTRL)) {
        if (!e.key.repeat) menu_command(Command::copyCode,1);
        return true;
    }
    switch (e.type) {
    case SDL_KEYDOWN: {
        const SDL_Scancode k = e.key.keysym.scancode;
        if (!e.key.repeat && is_menu_key(k)) {
            if (g_menu.on_shortcuts()) menu_command(Command::resume,1);
            else close_menu("its key");
            return true;
        }
        switch (k) {
        case SDL_SCANCODE_PAGEUP: g_menu.turn_page(-1); publish_menu(); break;
        case SDL_SCANCODE_PAGEDOWN: g_menu.turn_page(1); publish_menu(); break;
        case SDL_SCANCODE_UP: case SDL_SCANCODE_W: move(-1); break;
        case SDL_SCANCODE_DOWN: case SDL_SCANCODE_S: move(1); break;
        case SDL_SCANCODE_LEFT: case SDL_SCANCODE_A: side(-1); break;
        case SDL_SCANCODE_RIGHT: case SDL_SCANCODE_D: side(1); break;
        case SDL_SCANCODE_RETURN: case SDL_SCANCODE_KP_ENTER: case SDL_SCANCODE_SPACE:
            if (!e.key.repeat) menu_command(g_menu.choose(), 1);
            break;
        case SDL_SCANCODE_ESCAPE: case SDL_SCANCODE_BACKSPACE:
            if (!e.key.repeat) back(k == SDL_SCANCODE_ESCAPE ? "Esc" : "Backspace");
            break;
        // the program's keys keep working; those that need the game running close the menu first
        case SDL_SCANCODE_F2: if (!e.key.repeat) menu_command(Command::look, 1); break;
        case SDL_SCANCODE_F5: if (!e.key.repeat) menu_command(Command::save, 1); break;
        case SDL_SCANCODE_F8: if (!e.key.repeat) menu_command(Command::load, 1); break;
        case SDL_SCANCODE_F9:
            if (!e.key.repeat) {
                close_menu("F9");
                cttr::machine::quick_request(cttr::machine::QuickKey::report);
            }
            break;
        case SDL_SCANCODE_F11: if (!e.key.repeat) menu_command(Command::fullscreen, 1); break;
        default: break;
        }
        return true;
    }
    case SDL_KEYUP: return true;
    case SDL_CONTROLLERBUTTONDOWN:
        switch (e.cbutton.button) {
        case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: g_menu.turn_page(-1); publish_menu(); break;
        case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: g_menu.turn_page(1); publish_menu(); break;
        case SDL_CONTROLLER_BUTTON_DPAD_UP: move(-1); break;
        case SDL_CONTROLLER_BUTTON_DPAD_DOWN: move(1); break;
        case SDL_CONTROLLER_BUTTON_DPAD_LEFT: side(-1); break;
        case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: side(1); break;
        case SDL_CONTROLLER_BUTTON_A: menu_command(g_menu.choose(), 1); break;  // Cross (the bottom button)
        case SDL_CONTROLLER_BUTTON_X:
            if (g_menu.entering_name()) { g_menu.type_name('\b'); publish_menu(); }
            break;
        case SDL_CONTROLLER_BUTTON_Y:
            back("Triangle");
            break;
        case SDL_CONTROLLER_BUTTON_B: back("Circle"); break;              // Circle (the right one)
        case SDL_CONTROLLER_BUTTON_GUIDE:
            if (g_menu.on_shortcuts()) menu_command(Command::resume,1);
            else close_menu("the Guide button");
            break;
        case SDL_CONTROLLER_BUTTON_START:
            if (g_menu.entering_name()) {
                g_menu.nameGrid.cell=quickmenu::Menu::NameGrid::done;
                menu_command(g_menu.choose(),1);
                break;
            }
            if (g_menu.on_board()) { close_menu("Start"); break; }
            close_menu("Start");
            g_shortcut.request(cttr::pause::Shortcut::resume,cttr::machine::frames_run());
            break;
        default: break;
        }
        return true;
    case SDL_CONTROLLERBUTTONUP: return true;
    case SDL_CONTROLLERAXISMOTION:
        if (e.caxis.axis == SDL_CONTROLLER_AXIS_LEFTY ||
            ((g_menu.entering_name() || g_menu.in_garage() || g_menu.choosing_mode()) && e.caxis.axis==SDL_CONTROLLER_AXIS_LEFTX)) {
            // the left stick moves the highlight once per push
            int port = 0;
            for (int p = 0; p < 4; ++p)
                if (g_pads[p] && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(g_pads[p])) == e.caxis.which) port = p;
            static int horizontal[4]{};
            const bool x=e.caxis.axis==SDL_CONTROLLER_AXIS_LEFTX;
            int &was = x?horizontal[port]:g_stick_step[port];
            const int now = e.caxis.value < -20000 ? -1 : e.caxis.value > 20000 ? 1 : (std::abs(e.caxis.value) < 8000 ? 0 : was);
            if (now && now != was) { if (x) side(now); else move(now); }
            was = now;
        }
        return true;
    case SDL_MOUSEMOTION:
        if (e.motion.xrel || e.motion.yrel) {
            g_board_wheel=false;
            if (menu_pointer_select()) publish_menu();
        }
        return true;
    case SDL_MOUSEBUTTONDOWN:
        if (e.button.button==SDL_BUTTON_LEFT && (g_menu.in_garage() || g_menu.choosing_mode()) && !g_board_wheel) {
            int x,y,w,h;
            SDL_GetMouseState(&x,&y);
            SDL_GetWindowSize(g_window,&w,&h);
            const auto aspect=cttr::view().ratio();
            menu_command(g_menu.choosing_mode()?g_menu.click_mode(x,y,w,h,aspect):g_menu.click_preview(x,y,w,h,aspect),1);
        } else if (e.button.button == SDL_BUTTON_LEFT && ((g_board_wheel && !g_menu.loading_match()) || menu_pointer_select()))
            menu_command(g_menu.choose(), g_menu.click_step());
        else if (e.button.button == SDL_BUTTON_RIGHT) back("the right mouse button");
        return true;
    case SDL_MOUSEBUTTONUP: return true;
    case SDL_MOUSEWHEEL:
        if (e.wheel.y) {
            // The board advertises wheel navigation and left-click to select.
            // Keep the highlighted row until the pointer actually moves.
            g_board_wheel=g_menu.on_board() || g_menu.in_garage() || g_menu.choosing_mode();
            if (g_menu.choosing_mode()) {
                g_menu.draftMode=cttr::online::Mode((unsigned(g_menu.draftMode)+(e.wheel.y>0?3:1))%4);
                publish_menu();
            } else move(e.wheel.y > 0 ? -1 : 1);
        }
        return true;
    default: return false;
    }
}

void show_notice() {
    cttr::machine::QuickNotice n;
    if (cttr::machine::quick_notice(n)) {
        if (n.kind == 5) {  // the choice stays for the next start
            refresh_prompts();
            const int renderer = cttr::machine::gs::backend_on();
            g_keys.renderer = renderer;
            rewrite_keys_file([renderer](const std::string &t) { return keymap::with_renderer(t, renderer); }, "renderer");
            if (g_renderer_locked) n.text += " (PS2_GS still sets the next start)";
            else if (!renderer && cttr::machine::gs::backend_automatic()) n.text += " (this PC still starts with PCSX2's: no graphics chip for the classic one)";
        }
        g_notice_text = n.text;
        g_notice_until = SDL_GetTicks() + (n.kind == 0 ? 5000u : 6000u);
        if (n.kind == 2) {cttr::input::orbit.release();cttr::input::turretMouse.release();g_pc.motion.reset();}
        if (n.kind == 2 && g_pipe) g_pipe->flush();  // the sound from before the load (the tone comes on top of the game's sound, so it stays)
        if (g_beep_on && n.kind > 0 && n.kind < 5) g_beep_request = n.kind;
        refresh_title();
    } else if (!g_notice_text.empty() && static_cast<Sint32>(SDL_GetTicks() - g_notice_until) >= 0) {
        g_notice_text.clear();
        refresh_title();
    }
}

// PS2_HITCH_LOG=<ms>: SDL_PollEvent also pumps the system's messages and looks for controllers; say when it, or the handling of
// one event, took long (docs/hitches.md).
bool timed_poll_event(SDL_Event &e) {
    window_stage("asking the system for window events (SDL_PollEvent)");
    if (!cttr::machine::hitch::on()) return SDL_PollEvent(&e) != 0;
    const auto t0 = cttr::machine::hitch::Clock::now();
    const bool got = SDL_PollEvent(&e) != 0;
    const double ms = cttr::machine::hitch::ms_since(t0);
    if (ms > cttr::machine::hitch::threshold_ms() / 3)
        std::fprintf(stderr, "[hitch] SDL_PollEvent took %.1f ms (it returned %s, event type 0x%x)%s", ms, got ? "an event" : "nothing", got ? e.type : 0u, "\n");
    return got;
}

struct EventTimer {
    Uint32 type;
    cttr::machine::hitch::Clock::time_point t0 = cttr::machine::hitch::on() ? cttr::machine::hitch::Clock::now() : cttr::machine::hitch::Clock::time_point{};
    ~EventTimer() {
        if (!cttr::machine::hitch::on()) return;
        const double ms = cttr::machine::hitch::ms_since(t0);
        if (ms > cttr::machine::hitch::threshold_ms() / 3) std::fprintf(stderr, "[hitch] handling the event of type 0x%x took %.1f ms%s", type, ms, "\n");
    }
};

void poll() {
    window_stage("window thread: starting a pass of poll()");
    refresh_room();
#ifdef _WIN32
    if (auto& game=cttr::online::game) {
        static HANDLE parent=OpenProcess(SYNCHRONIZE,FALSE,game->parent);
        if (!parent || WaitForSingleObject(parent,0)!=WAIT_TIMEOUT) game->end();
        g_surface.update(*game,g_window);
    }
#endif
    if (!g_menu.is_open()) {
        const auto mode=cttr::input::current.load(std::memory_order_relaxed);
        const bool atTitle=cttr::prompts::atTitle.load();
        const bool lobby=cttr::prompts::lobby.load();
        if (g_title!=atTitle || g_lobby!=lobby) {
            g_title=atTitle;
            g_lobby=lobby;
            refresh_prompts();
        }
        const bool paused=cttr::prompts::paused.load() || cttr::prompts::backHint.load();
        if (paused!=g_pc.paused) {
            g_pc.paused=paused;
            g_pause_pointer.cancel();
            refresh_prompts();
            apply_mouse_mode();
            if(g_pad_log) std::fprintf(stderr,"[cttr-input] pause=%d\n",int(paused));
        }
        const unsigned page=paused?cttr::pause::page.load():0;
        if (page!=g_pause_page) {
            g_pause_page=page;
            if (!page) g_pause_pointer.cancel();
            SDL_ShowCursor(page || g_pc.released ? SDL_ENABLE:SDL_DISABLE);
            if(g_pad_log) std::fprintf(stderr,"[pause] row=%u enabled=%x\n",page&15,page>>4);
        }
        if (g_pc.enabled() && mode!=g_pc.mode) {
            g_pc.mode=mode;
            g_pc.released=false;
            if (g_keys_path!=g_pc.path()) {
                g_keys_path=g_pc.path();
                load_keys();
            } else apply_mouse_mode();
            refresh_prompts();
            SDL_ShowCursor(page?SDL_ENABLE:SDL_DISABLE);
            std::fprintf(stderr,"[cttr-input] mode=%s file=%s\n",g_pc.racing()?"race":
                         mode==cttr::input::Mode::foot?"onfoot":"menus",g_keys_path.c_str());
        }
        if (g_gunner!=cttr::input::gunnerActive.load()) {
            g_gunner=cttr::input::gunnerActive.load();
            refresh_prompts();
        }
    }
    if (g_menu.is_open() && (g_menu.on_board()?cttr::board::selection.load()==cttr::board::Selection::away:
                                             !cttr::pause::page.load())) {
        // A state load or a scene change must not leave the controls captured.
        g_pause_page=0;
        close_menu("Menu scene closed");
    }
    const auto target=g_shortcut.update(g_pause_page,cttr::machine::frames_run());
    if (target!=cttr::pause::Shortcut::none) menu_shortcut(target);
    if (!g_script.empty()) play_pad_script();
    cttr::machine::quick_watchdog();
    SDL_Event e;
    while (timed_poll_event(e)) {
        window_stage("handling a window event");
        const EventTimer event_timer{e.type};
        if (e.type==SDL_KEYDOWN || e.type==SDL_CONTROLLERBUTTONDOWN ||
            e.type==SDL_MOUSEWHEEL || e.type==SDL_MOUSEBUTTONDOWN ||
            (e.type==SDL_WINDOWEVENT && e.window.event==SDL_WINDOWEVENT_FOCUS_LOST))
            g_pause_pointer.cancel();
        if (!g_menu.is_open() && g_pause_page && !g_pc.released && e.type==SDL_MOUSEBUTTONDOWN && e.button.button==SDL_BUTTON_LEFT) {
            int w=0,h=0;
            SDL_GetWindowSize(g_window,&w,&h);
            int row=cttr::pause::hit(e.button.x,e.button.y,w,h,cttr::view().ratio());
            if (cttr::board::enabled && cttr::pause::enabled(g_pause_page,cttr::pause::settingsRow)) {
                row=cttr::pause::rootHit(e.button.x,e.button.y,w,h,cttr::view().ratio());
                g_click_multiplayer=row==cttr::pause::settingsRow;
                if (row>cttr::pause::settingsRow) --row;
            }
            g_pc_click=true;
            g_pause_pointer.click(row,g_pause_page,cttr::machine::frames_run());
        }
        if (e.type == SDL_QUIT) {
            cttr::machine::halt("window closed");
            g_focus_hold=false;
            close_menu("the window was closed");
        }
#ifdef _WIN32
        if (g_in_race && !(e.type==SDL_WINDOWEVENT &&
            (e.window.event==SDL_WINDOWEVENT_SIZE_CHANGED || e.window.event==SDL_WINDOWEVENT_DISPLAY_CHANGED))) continue;
        if (g_menu.showing_results() && g_result_guard && !SDL_TICKS_PASSED(SDL_GetTicks(),g_result_guard) &&
            (e.type==SDL_KEYDOWN || e.type==SDL_CONTROLLERBUTTONDOWN || e.type==SDL_MOUSEBUTTONDOWN)) continue;
#endif
        if (e.type==SDL_WINDOWEVENT) {
            if (e.window.event==SDL_WINDOWEVENT_FOCUS_GAINED) g_focus_hold=false;
            if (e.window.event==SDL_WINDOWEVENT_FOCUS_LOST && !cttr::online::game && cttr::ui::pauseAway &&
                g_script.empty() && !g_menu.is_open() && cttr::machine::frames_run()>0)
                g_focus_hold=true;
        }
        track_input(e);
        if (cttr::online::game) {
            // Local state loads, quick menus and input edits would break lockstep.
            auto& game=*cttr::online::game;
            if (game.host && game.stage==cttr::online::Race::browser && game.surfaceVisible &&
                ((e.type==SDL_KEYDOWN && !e.key.repeat && (e.key.keysym.scancode==SDL_SCANCODE_RETURN ||
                  e.key.keysym.scancode==SDL_SCANCODE_KP_ENTER || e.key.keysym.scancode==SDL_SCANCODE_BACKSPACE)) ||
                 (e.type==SDL_MOUSEBUTTONDOWN && !g_pc.released && (e.button.button==SDL_BUTTON_LEFT ||
                  e.button.button==SDL_BUTTON_RIGHT)))) {
                const bool back=e.type==SDL_KEYDOWN?e.key.keysym.scancode==SDL_SCANCODE_BACKSPACE:
                                                   e.button.button==SDL_BUTTON_RIGHT;
                g_browser_button=back?kTriangle:kCross;
                g_browser_until=SDL_GetTicks()+65;
            }
            if (game.host && game.surfaceVisible &&
                ((e.type==SDL_KEYDOWN && !e.key.repeat && e.key.keysym.scancode==SDL_SCANCODE_ESCAPE) ||
                 (e.type==SDL_CONTROLLERBUTTONDOWN && e.cbutton.button==SDL_CONTROLLER_BUTTON_START)))
                game.controlsOpen=true;
            if (e.type==SDL_KEYDOWN && !e.key.repeat && e.key.keysym.scancode==SDL_SCANCODE_F11)
                toggle_fullscreen();
            if ((e.type==SDL_KEYDOWN || e.type==SDL_KEYUP) && e.key.keysym.scancode!=SDL_SCANCODE_F3) continue;
        } else if (menu_event(e)) continue;
        if (e.type == SDL_KEYDOWN && e.key.keysym.scancode == SDL_SCANCODE_F11 && !e.key.repeat) toggle_fullscreen();
        // F1 the quick menu (menu_event), F5 quick save, F8 quick load, F9 "something is wrong here" (the game's own buttons: keys.ini,
        // host/keymap.cpp); an optional help key opens the in-game binding editor
        if (e.type == SDL_KEYDOWN && !e.key.repeat) {
            if (!cttr::online::game && is_help_key(e.key.keysym.scancode)) {
                menu_shortcut(cttr::pause::Shortcut::bindings);
                continue;
            }
            if (e.key.keysym.scancode == SDL_SCANCODE_F2) cycle_look();
            if (e.key.keysym.scancode == SDL_SCANCODE_F5) cttr::machine::quick_request(cttr::machine::QuickKey::save);
            else if (e.key.keysym.scancode == SDL_SCANCODE_F8) cttr::machine::quick_request(cttr::machine::QuickKey::load);
            else if (e.key.keysym.scancode == SDL_SCANCODE_F9) cttr::machine::quick_request(cttr::machine::QuickKey::report);
        }
        if (g_pc.enabled() && e.type==SDL_KEYDOWN && !e.key.repeat && e.key.keysym.scancode==SDL_SCANCODE_F3) {
            g_pc.released=!g_pc.released;
            refresh_prompts();
            apply_mouse_mode();
            SDL_ShowCursor(g_pc.released || g_pause_page?SDL_ENABLE:SDL_DISABLE);
            set_notice(g_pc.released?"Pointer released - F3 to resume":"Game mouse active");
            continue;
        }
        if (e.type == SDL_WINDOWEVENT) {
            const bool resized = e.window.event == SDL_WINDOWEVENT_SIZE_CHANGED;
            const bool display_changed = e.window.event == SDL_WINDOWEVENT_DISPLAY_CHANGED;
            if (resized || display_changed) update_display_rate();
            if (resized || display_changed) {
                int w = 0, h = 0;
                SDL_GetWindowSizeInPixels(g_window, &w, &h);
                cttr::setDrawable(w,h);
                if (g_gpu_present && w>0 && h>0)
                    cttr::machine::resize_window(static_cast<std::uint32_t>(w), static_cast<std::uint32_t>(h));
            }
        }
        if (e.type == SDL_WINDOWEVENT && (e.window.event == SDL_WINDOWEVENT_FOCUS_GAINED || e.window.event == SDL_WINDOWEVENT_FOCUS_LOST)) {
            if (e.window.event == SDL_WINDOWEVENT_FOCUS_GAINED) {
                reload_keys_if_changed();
                if (!load_controller_file(false)) set_notice("Check controller file - kept previous settings");
            }
            apply_mouse_mode();
        }
        if (e.type==SDL_WINDOWEVENT && e.window.event==SDL_WINDOWEVENT_FOCUS_GAINED) {
            refresh_prompts();
            if (g_menu.is_open()) publish_menu();
        }
        if (e.type == SDL_MOUSEMOTION && g_keys.mouse_stick) {
            g_mouse_sum_x += e.motion.xrel;
            g_mouse_sum_y += e.motion.yrel;
            if (g_pc.enabled()) {
                if (g_pc.mouseAllowed() && SDL_GetRelativeMouseMode() && (SDL_GetWindowFlags(g_window)&SDL_WINDOW_INPUT_FOCUS))
                    g_pc.motion.move(g_mouse_sum_x,g_mouse_sum_y);
                g_mouse_sum_x=g_mouse_sum_y=0;
            }
        }
        if (e.type==SDL_MOUSEMOTION && !g_keys.mouse_stick && g_pc.turret() &&
            g_pc.mouseAllowed() && SDL_GetRelativeMouseMode() && (SDL_GetWindowFlags(g_window)&SDL_WINDOW_INPUT_FOCUS))
            g_pc.motion.move(e.motion.xrel,e.motion.yrel);
        if (e.type == SDL_MOUSEWHEEL && !g_pc.released) {
            // a turn of the wheel is a press of about a tenth of a second, which the game sees for a few frames
            (e.wheel.y > 0 ? g_wheel_up_until : g_wheel_down_until) = SDL_GetTicks() + 100;
        }
        if (e.type == SDL_CONTROLLERDEVICEADDED) {
            open_pad(e.cdevice.which);
            if (g_lobby) refresh_prompts();
            if (g_menu.is_open()) publish_menu();
        }
        if (e.type == SDL_CONTROLLERDEVICEREMOVED) {
            close_pad(e.cdevice.which);
            refresh_prompts();
            if (g_menu.is_open()) publish_menu();
        }
        if (e.type == SDL_CONTROLLERDEVICEREMAPPED) {
            const int port=pad_port(e.cdevice.which);
            if (port>=0) {
                refresh_pad_type(port);
                refresh_prompts();
                if (g_menu.is_open()) publish_menu();
            }
        }
        if (e.type == SDL_JOYDEVICEADDED && !SDL_IsGameController(e.jdevice.which))
            std::fprintf(stderr, "[pad] %s is not used: SDL knows no button layout for it (docs/CONTROLS.md: gamecontrollerdb.txt)\n",
                         or_unknown(SDL_JoystickNameForIndex(e.jdevice.which)));
    }
    window_stage("reading the controllers");
#ifdef _WIN32
    if (g_in_race) return;
#endif
    const auto after_events = cttr::machine::hitch::on() ? cttr::machine::hitch::Clock::now() : cttr::machine::hitch::Clock::time_point{};
    for (int port = 0; port < cttr::machine::pad_count(); ++port) poll_port(port);
    show_notice();
    if (cttr::machine::hitch::on() && cttr::machine::hitch::ms_since(after_events) > cttr::machine::hitch::threshold_ms() / 3)
        std::fprintf(stderr, "[hitch] reading the controllers and the notice took %.1f ms%s", cttr::machine::hitch::ms_since(after_events), "\n");
}

void show_pixels(const std::uint32_t *rgba, std::uint32_t w, std::uint32_t h) {
    static bool tex_wide = false;
    if (w != g_tex_w || h != g_tex_h || tex_wide != cttr::machine::g_options.widescreen) {
        if (w != g_tex_w || h != g_tex_h) {
            if (g_texture) SDL_DestroyTexture(g_texture);
            g_texture = SDL_CreateTexture(g_renderer, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING, static_cast<int>(w), static_cast<int>(h));
        }
        tex_wide = cttr::machine::g_options.widescreen;  // the quick menu can switch it while the game runs
        if (cttr::view().width) SDL_RenderSetLogicalSize(g_renderer,0,0);
        else SDL_RenderSetLogicalSize(g_renderer, static_cast<int>(w), static_cast<int>(w) * (tex_wide ? 9 : 3) / (tex_wide ? 16 : 4));
        g_tex_w = w;
        g_tex_h = h;
    }
    SDL_UpdateTexture(g_texture, nullptr, rgba, static_cast<int>(w * 4));
    SDL_RenderClear(g_renderer);
    SDL_RenderCopy(g_renderer, g_texture, nullptr, nullptr);
    SDL_RenderPresent(g_renderer);
}

void present() {
    if (g_gpu_present) {
        cttr::machine::present_frame();
        return;
    }
    std::uint32_t w = 0, h = 0;
    if (cttr::machine::display_frame(g_pixels, w, h)) show_pixels(g_pixels.data(), w, h);
}

double audio_seconds() { return static_cast<double>(SDL_GetPerformanceCounter()) / static_cast<double>(SDL_GetPerformanceFrequency()); }

double queued_ms() { return g_pipe ? g_pipe->queued_ms() : 0.0; }  // the game's sound waiting for the device, in milliseconds of game time

void write_audio_dumps();
void note_audio();

// PS2_NO_LIMIT=1 (docs/speed.md): a window run goes as fast as it can, with no wait for the sound device and no wait for the clock, to
// measure what the processor threads and the graphics chip can do. The sound plays out of step (it is dropped when it runs too far
// behind). Off unless set; "0" counts as off.
bool no_limit() {
    static const bool on = [] {
        const std::string value = cttr::machine::os::env("PS2_NO_LIMIT");
        const bool set = !value.empty() && value != "0";
        if (set) std::fprintf(stderr, "[pace] PS2_NO_LIMIT is set: the game runs with no speed limit; the sound plays out of step\n");
        return set;
    }();
    return on;
}

// PS2_PACE=audio: the sound device paces the game (the game waits while more than ~80 ms of sound is waiting), as before. A device
// that takes its sound in large blocks (wireless headsets over WASAPI) then makes the frames uneven: seven of 20 ms, one of 30 ms, one
// of 3 ms, about six times a second (measured with Urban Reign and a Corsair HS80), which shows as judder in every camera pan even
// at a steady 50 fps. By default the clock paces the game instead, one frame every 1/50 or 1/60 s, and the sound only steers that
// clock: frames up to 1% longer while more sound than kSteerMs is waiting, up to 1% shorter while less. The sound stretcher still
// covers a game that runs slow.
bool audio_paced() {
    static const bool on = cttr::machine::os::env("PS2_PACE") == "audio";
    return on;
}

constexpr double kSteerMs = 90.0;  // the sound the clock-paced game keeps waiting for the device: enough that a device taking large blocks does not dip it under the stretcher's gap guard (~45 ms with a 20 ms frame), which would stretch the sound for no reason

// Sleep for the coarse part of the wait, then yield until the frame edge.
// SDL_Delay alone can wake up a millisecond late.
void wait_until(std::uint64_t target) {
    const std::uint64_t frequency = SDL_GetPerformanceFrequency();
    for (;;) {
        const std::uint64_t now = SDL_GetPerformanceCounter();
        if (now >= target) return;
        const double left_ms = static_cast<double>(target - now) * 1000.0 / static_cast<double>(frequency);
#ifdef _WIN32
        if (left_ms > .65 && cttr::display::sleepForFrame(std::chrono::nanoseconds(std::int64_t(left_ms * 1e6)))) continue;
#endif
        if (left_ms > 2.0) SDL_Delay(static_cast<Uint32>(left_ms - 1.5));
        else std::this_thread::yield();
    }
}

void pace() {
    if (cttr::online::preparing() || no_limit()) return;
    static bool stuck = false;  // the device took no sound for a second; the clock paces the game until it takes some again
    if (g_audio && !audio_paced() && !stuck) {
        const bool menu = cttr::input::current.load(std::memory_order_relaxed) == cttr::input::Mode::menus;
        cttr::display::audioReserve(menu, g_pipe->queued_ms());
        g_pipe->frame(audio_seconds());
        const double started = audio_seconds();
        const double frequency = static_cast<double>(SDL_GetPerformanceFrequency());
        const double steer = std::clamp((g_pipe->queued_ms() - kSteerMs) / kSteerMs * 0.02, -0.01, 0.01);
        const auto period = static_cast<std::uint64_t>(frequency / (cttr::machine::g_options.pal ? 50.0 : 60000.0 / 1001.0) * (1.0 + steer));
        const std::uint64_t now = SDL_GetPerformanceCounter();
        // more than two frames behind (a load, a hold): start counting again from now rather than rushing to catch up
        static const bool gpu = cttr::machine::os::env("CTTR_GEOMETRY") == "1" && cttr::machine::os::env("CTTR_RENDER") == "1";
        static std::uint64_t last_edge = 0;
        if (gpu) cttr::display::periodUs.store(int(1000000. * period / frequency + .5), std::memory_order_relaxed);
        if (g_last && now < g_last + 2 * period) {
            g_last += period;
            // Keep the nominal clock. Repay a late frame over several
            // refreshes instead of presenting the next picture immediately.
            auto deadline = g_last;
            if (gpu && last_edge && deadline < last_edge + period * 7 / 8)
                deadline = last_edge + period * 7 / 8;
            wait_until(deadline);
        } else {
            g_last = now;
        }
        if (gpu) last_edge = SDL_GetPerformanceCounter();
        // a device that takes far less than the game makes (or none at all) must still hold the game: the old wait, as a ceiling
        const double hold = audio_seconds();
        while (g_pipe->queued_ms() > 3.0 * kSteerMs && audio_seconds() - hold < 1.0) SDL_Delay(1);
        const double waited = audio_seconds() - started;
        g_pipe->note_wait(waited);
        note_audio();
        if (audio_seconds() - hold >= 1.0) {
            std::fprintf(stderr, "[audio] the sound device took no sound for a second (unplugged?); the clock paces the game until it does\n");
            stuck = true;
        }
        return;
    }
    if (g_audio && !(stuck && g_pipe->full())) {
        // The audio device clock paces emulation: wait while more than ~80 ms of sound is waiting. The pipe times the game between
        // the frames (how much it slows down decides how much the sound is stretched) and does not count this wait as slowness.
        const bool menu = cttr::input::current.load(std::memory_order_relaxed) == cttr::input::Mode::menus;
        cttr::display::audioReserve(menu, g_pipe->queued_ms());
        g_pipe->frame(audio_seconds());
        const double started = audio_seconds();
        while (g_pipe->full() && audio_seconds() - started < 1.0) SDL_Delay(1);  // at most a second: a stopped device must not hold the game
        const double waited = audio_seconds() - started;
        g_pipe->note_wait(waited);
        note_audio();
        if (!stuck && waited >= 1.0) std::fprintf(stderr, "[audio] the sound device took no sound for a second (unplugged?); the clock paces the game until it does\n");
        stuck = waited >= 1.0;
        return;
    }
    const std::uint64_t frequency = SDL_GetPerformanceFrequency();
    const std::uint64_t period = cttr::machine::g_options.pal ? frequency / 50 : frequency * 1001 / 60000;  // NTSC fields are 59.94 a second (system.cpp, frame_cycles)
    const std::uint64_t now = SDL_GetPerformanceCounter();
    if (g_last && now - g_last < period) {
        SDL_Delay(static_cast<Uint32>((period - (now - g_last)) * 1000 / frequency));
        g_last += period;
    } else {
        g_last = now;
    }
}

double process_cpu_seconds() {
#ifdef _WIN32
    FILETIME created, exited, kernel, user;
    GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user);
    const auto ticks = [](const FILETIME &t) { return static_cast<double>((static_cast<std::uint64_t>(t.dwHighDateTime) << 32) | t.dwLowDateTime); };
    return (ticks(kernel) + ticks(user)) / 1e7;
#else
    rusage usage{};
    getrusage(RUSAGE_SELF, &usage);
    return static_cast<double>(usage.ru_utime.tv_sec + usage.ru_stime.tv_sec) + static_cast<double>(usage.ru_utime.tv_usec + usage.ru_stime.tv_usec) / 1e6;
#endif
}

double resident_mb() {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS counters{};
    GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof counters);
    return static_cast<double>(counters.WorkingSetSize) / (1024.0 * 1024.0);
#elif defined(__APPLE__)
    mach_task_basic_info_data_t info{};
    mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;
    if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO, reinterpret_cast<task_info_t>(&info), &count) != KERN_SUCCESS) return 0.0;
    return static_cast<double>(info.resident_size) / (1024.0 * 1024.0);
#else
    long pages = 0, resident = 0;
    if (std::FILE *f = std::fopen("/proc/self/statm", "r")) {
        if (std::fscanf(f, "%ld %ld", &pages, &resident) != 2) resident = 0;
        std::fclose(f);
    }
    return static_cast<double>(resident) * static_cast<double>(sysconf(_SC_PAGESIZE)) / (1024.0 * 1024.0);
#endif
}

void show_speed() {
    static std::uint64_t first_frame = 0;
    static double cpu_start = 0.0, gpu_start = 0.0;
    const std::uint64_t now = SDL_GetPerformanceCounter();
    const int cur_scale = static_cast<int>(cttr::machine::video_scale());
    const bool other = cttr::machine::gs::backend_on();
    if (cur_scale != g_scale_now) {
        g_scale_now = g_scale_next = cur_scale;
        if (other == g_other_renderer) keep_scale(cur_scale);  // else the painter cut it to its 4x for this run, or the other one has its own back
    }
    g_other_renderer = other;
    // The hardware renderer can present several interpolated frames per guest
    // tick. SDL and WebGPU still present once per call to show_speed().
    if (!other || !g_gpu_present) ++cttr::display::presented;
    if (!g_speed_start) {
        g_speed_start = now;
        first_frame = cttr::display::presented;
        cpu_start = process_cpu_seconds();
        gpu_start = cttr::machine::gpu_busy_ms();
    }
    const double seconds = static_cast<double>(now - g_speed_start) / static_cast<double>(SDL_GetPerformanceFrequency());
    if (seconds < 1.0) return;
    const auto frames = cttr::display::presented - first_frame;
    const double cpu = process_cpu_seconds(), gpu = cttr::machine::gpu_busy_ms();
    char title[192];
    const double queued = queued_ms();
    char stretched[40] = "";  // "audio 62 ms" is the game's sound waiting; when it is played slower, by how much
    if (g_pipe && g_pipe->tempo() < 0.995) std::snprintf(stretched, sizeof stretched, ", stretched x%.1f", 1.0 / g_pipe->tempo());
    std::snprintf(title, sizeof title, "CTTR " CTTR_VERSION "  %.1f fps  CPU %.0f%%  GPU %.0f%%  RAM %.0f MB  audio %.0f ms%s", static_cast<double>(frames) / seconds,
                  (cpu - cpu_start) / seconds * 100.0, (gpu - gpu_start) / (seconds * 10.0), resident_mb(), queued, stretched);
    g_speed_title = title;
    if (cttr::view().trace) std::fprintf(stderr, "[display] %s\n", title);
    refresh_title();
    g_speed_start = now;
    first_frame = cttr::display::presented;
    cpu_start = cpu;
    gpu_start = gpu;
}

// PS2_PRESENT_LOG=1: once a second, how long the emulation thread waited per frame for the window thread (post_present: the
// window thread is two pictures behind) and for the sound (pace), and how the window thread's time was spent (docs/speed.md).
struct WaitLog {
    using Clock = std::chrono::steady_clock;
    bool on = std::getenv("PS2_PRESENT_LOG") != nullptr;
    Clock::time_point since = Clock::now();
    double post = 0, sound = 0, seen_working = 0, seen_idle = 0;
    std::atomic<double> working{0}, idle{0};  // written by the window thread, read by the emulation thread
    std::uint32_t frames = 0;
    static double ms(Clock::time_point from) { return std::chrono::duration<double, std::milli>(Clock::now() - from).count(); }
    void emulation_frame() {
        if (++frames < 60) return;
        const double seconds = std::chrono::duration<double>(Clock::now() - since).count();
        std::fprintf(stderr, "[waits] %.1f frames/s; emulation thread per frame: waiting for the window thread %.2f ms, for the sound %.2f ms; window thread per second: rendering %.0f ms, no work %.0f ms\n",
                     frames / seconds, post / frames, sound / frames, (working.load() - seen_working) / seconds, (idle.load() - seen_idle) / seconds);
        since = Clock::now();
        post = sound = 0;
        seen_working = working.load();
        seen_idle = idle.load();
        frames = 0;
    }
};
WaitLog &waits() {  // made on first use, not when the program loads, so switches.txt can set PS2_PRESENT_LOG
    static WaitLog log;
    return log;
}

// PS2_FRAME_LOG=<file>: one line per emulated frame, to find what happens when a scene suddenly gets slow (docs/speed.md, the arena).
// Columns: frame number, milliseconds since the previous frame, CPU milliseconds all the threads used meanwhile, milliseconds the emulation
// thread waited for the window thread and for the sound, shapes drawn, vector programs run by the slow interpreter, sound queued (ms).
struct FrameLog {
    std::FILE *file = nullptr;
    std::uint64_t last_counter = 0, last_prims = 0, last_interpreted = 0;
    double last_cpu = 0;
    FrameLog() {
        const std::string path = cttr::machine::os::env("PS2_FRAME_LOG");
        if (!path.empty()) {
            file = cttr::machine::os::open(path, "w");
            if (file) std::fprintf(file, "frame wall_ms cpu_ms wait_window_ms wait_sound_ms shapes interpreted audio_ms\n");
        }
    }
    void frame(double wait_window_ms, double wait_sound_ms, double queued_ms) {
        const std::uint64_t now = SDL_GetPerformanceCounter();
        const double cpu = process_cpu_seconds();
        const std::uint64_t prims = cttr::machine::primitives_drawn(), interpreted = cttr::machine::vu1_interpreted_calls();
        if (last_counter)
            std::fprintf(file, "%llu %.2f %.2f %.2f %.2f %llu %llu %.0f\n", static_cast<unsigned long long>(cttr::machine::frames_run()),
                         static_cast<double>(now - last_counter) * 1000.0 / static_cast<double>(SDL_GetPerformanceFrequency()), (cpu - last_cpu) * 1000.0,
                         wait_window_ms, wait_sound_ms, static_cast<unsigned long long>(prims - last_prims), static_cast<unsigned long long>(interpreted - last_interpreted), queued_ms);
        last_counter = now;
        last_cpu = cpu;
        last_prims = prims;
        last_interpreted = interpreted;
        if (cttr::machine::frames_run() % 60 == 0) std::fflush(file);
    }
};
FrameLog &frame_log() {  // made on first use, so switches.txt can set PS2_FRAME_LOG
    static FrameLog log;
    return log;
}

void on_vblank() {
    show_speed();
    poll();
    present();
    pace();
    if (frame_log().file) frame_log().frame(0.0, 0.0, queued_ms());
    if (g_focus_hold.load()) {  // focus loss during single-threaded playback
        const double since = audio_seconds();
        while (g_focus_hold.load() && !cttr::machine::halted()) {
            poll();
            SDL_Delay(10);
        }
        if (g_pipe) g_pipe->note_wait(audio_seconds() - since);  // the wait is no slowness of the game: no stretched sound after it
        g_last = 0;
    }
}

// With threads, wait at the end of the frame until the game regains focus.
void hold_for_focus() {
    if (!g_focus_hold.load(std::memory_order_acquire)) return;
    const double since = audio_seconds();
    while (g_focus_hold.load(std::memory_order_acquire) && !cttr::machine::halted())
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    if (g_pipe) g_pipe->note_wait(audio_seconds() - since);  // the wait is no slowness of the game: no stretched sound after it
    g_last = 0;
}

// PS2_AUDIO_DUMP=<file.wav>: the sound exactly as the stretcher hands it to the sound device (no silence where it ran short),
// PS2_AUDIO_HEARD=<file.wav>: what the speaker got, silence included. 48000 Hz 16-bit stereo. The header is brought up to date
// about once a second, so a run that is killed keeps a file that plays up to there.
class WavOut {
public:
    ~WavOut() { close(); }
    bool open(const std::string &path) {
        file_ = cttr::machine::os::open(path, "wb");
        if (!file_) std::fprintf(stderr, "[audio] cannot write %s\n", path.c_str());
        path_ = path;
        if (file_) header();
        return file_ != nullptr;
    }
    void write(const std::int16_t *samples, std::size_t frames) {
        if (!file_ || frames_ + frames > (0xFFFFFFFFull - 36) / 4) return;
        std::fwrite(samples, 4, frames, file_);
        frames_ += frames;
        if (frames_ - synced_ >= 48000) header();
    }
    void close() {
        if (!file_) return;
        header();
        std::fclose(file_);
        file_ = nullptr;
        std::fprintf(stderr, "[audio] wrote %llu samples (%.2f s) to %s\n", static_cast<unsigned long long>(frames_), static_cast<double>(frames_) / 48000.0, path_.c_str());
    }

private:
    void header() {
        const std::uint32_t bytes = static_cast<std::uint32_t>(frames_ * 4);
        const std::uint32_t words[] = {0x46464952u, 36 + bytes, 0x45564157u, 0x20746D66u, 16, 0x00020001u, 48000, 48000 * 4, 0x00100004u, 0x61746164u, bytes};
        std::fseek(file_, 0, SEEK_SET);
        std::fwrite(words, 4, sizeof words / 4, file_);
        std::fseek(file_, 0, SEEK_END);
        std::fflush(file_);
        synced_ = frames_;
    }
    std::FILE *file_ = nullptr;
    std::string path_;
    std::uint64_t frames_ = 0, synced_ = 0;
};

WavOut g_dump, g_heard;

// PS2_AUDIO_PUSHLOG=<file>: when the sound chip pushed its sound and when each video frame ended (time in seconds, kind and size, waiting
// ms, frame), written at the end. tests/stretch_test.cpp replay <file> runs the sound pipe on the real timing (docs/sound.md).
struct PushLog {
    struct Row {
        double time;
        int kind, frames;
        float waiting;
        unsigned frame;
    };
    std::vector<Row> rows;
    std::string path = cttr::machine::os::env("PS2_AUDIO_PUSHLOG");
    void add(int kind, int frames, double now) {
        if (!path.empty()) rows.push_back({now, kind, frames, static_cast<float>(queued_ms()), static_cast<unsigned>(cttr::machine::frames_run())});
    }
    void write() {
        if (path.empty()) return;
        if (std::FILE *f = cttr::machine::os::open(path, "w")) {
            for (const Row &r : rows) std::fprintf(f, "%.6f %d %.1f %u\n", r.time, r.kind * 100000 + r.frames, static_cast<double>(r.waiting), r.frame);
            std::fclose(f);
        }
        path.clear();
    }
};
PushLog &pushlog() {  // made on first use, so switches.txt can set PS2_AUDIO_PUSHLOG
    static PushLog log;
    return log;
}

struct Tone {
    int hz, ms;
};
constexpr Tone kBeepSaved[] = {{1047, 90}};
constexpr Tone kBeepLoaded[] = {{784, 80}, {0, 40}, {1047, 80}};
constexpr Tone kBeepReport[] = {{1047, 70}, {0, 40}, {784, 70}, {0, 40}, {523, 110}};
constexpr Tone kBeepTrouble[] = {{196, 300}};
bool g_beep_running = false;

// Adds the tone that was asked for to the game's sound (48000 Hz stereo), in place. Runs on the sound device's thread.
void mix_beep(std::int16_t *samples, std::size_t frames) {
    static const Tone *seq = nullptr;
    static std::size_t count = 0, index = 0;
    static int left = 0, total = 0;
    static double phase = 0.0;
    if (const int kind = g_beep_request.exchange(0)) {
        seq = kind == 1 ? kBeepSaved : kind == 2 ? kBeepLoaded : kind == 3 ? kBeepReport : kBeepTrouble;
        count = kind == 1 ? std::size(kBeepSaved) : kind == 2 ? std::size(kBeepLoaded) : kind == 3 ? std::size(kBeepReport) : std::size(kBeepTrouble);
        index = 0;
        total = left = seq[0].ms * 48;
        phase = 0.0;
    }
    g_beep_running = seq != nullptr;
    for (std::size_t i = 0; seq && i < frames; ++i) {
        while (left == 0) {
            if (++index >= count) {
                seq = nullptr;
                g_beep_running = false;
                return;
            }
            total = left = seq[index].ms * 48;
            phase = 0.0;
        }
        const int position = total - left--;
        if (!seq[index].hz) continue;
        const double ramp = std::min({1.0, position / 240.0, left / 240.0});  // 5 ms in and out, so the tone does not click
        const int v = static_cast<int>(std::sin(phase) * ramp * 3500.0);
        phase += 2.0 * 3.14159265358979 * seq[index].hz / 48000.0;
        for (int ch = 0; ch < 2; ++ch) samples[i * 2 + ch] = static_cast<std::int16_t>(std::clamp(samples[i * 2 + ch] + v, -32768, 32767));
    }
}

// The sound chip's batches of 32 frames arrive here on the emulation thread.
void queue_audio(const std::int16_t *samples, std::size_t frames) {
    if (cttr::online::preparing()) return;
    const double now = audio_seconds();
    pushlog().add(0, static_cast<int>(frames), now);
    g_pipe->push(samples, frames, now);
}

// The sound device asks for its next block (its own thread): the pipe hands over the game's sound, stretched when the game is slow,
// and the tone for F5, F8 and F9 is mixed on top.
void audio_callback(void *, Uint8 *stream, int length) {
    static thread_local bool named = false;  // the sound device's own thread
    if (!named) {
        named = true;
        cttr::machine::crash::enter_thread(cttr::machine::crash::Thread::Sound);
    }
    cttr::machine::crash::test_poll(cttr::machine::crash::Thread::Sound);
    g_pipe->render(reinterpret_cast<std::int16_t *>(stream), static_cast<std::size_t>(length) / 4, audio_seconds(), mix_beep);
#ifdef _WIN32
    if (g_match_audio.load()) std::memset(stream,0,length);
#endif
    cttr::live::attenuate(reinterpret_cast<short*>(stream),length/2);
}

void write_audio_dumps() {
    static std::vector<std::int16_t> chunk;
    if (g_pipe->device_tap.on) {
        chunk.clear();
        g_pipe->device_tap.take(chunk);
        g_dump.write(chunk.data(), chunk.size() / 2);
    }
    if (g_pipe->heard_tap.on) {
        chunk.clear();
        g_pipe->heard_tap.take(chunk);
        g_heard.write(chunk.data(), chunk.size() / 2);
    }
}

// once per video frame (from pace): the dump files, and a line when the sound had to stop for lack of sound
void note_audio() {
    static std::uint64_t seen = 0, last_report = 0;
    write_audio_dumps();
    pushlog().add(1, 0, audio_seconds());
    const std::uint64_t dry = g_pipe->stats().dry;
    const std::uint64_t now = SDL_GetPerformanceCounter();
    if (dry > seen && (!last_report || now - last_report > 5 * SDL_GetPerformanceFrequency())) {
        std::fprintf(stderr, "[audio] the sound ran dry at frame %llu (%llu times so far): the game runs slower than real time%s\n", static_cast<unsigned long long>(cttr::machine::frames_run()),
                     static_cast<unsigned long long>(dry), g_pipe->config().stretch ? " than the sound can be stretched to" : "");
        last_report = now;
    }
    seen = dry;
}

// at the end of a window run: how much sound the game made, how it was played, and how much silence there was
void finish_audio() {
    if (g_audio && g_pipe) {
        SDL_CloseAudioDevice(g_audio);  // the device thread stops here
        g_audio = 0;
        write_audio_dumps();
        const ps2sound::PipeStats s = g_pipe->stats();
        const double wall = s.first >= 0.0 ? s.last - s.first : 0.0;
        std::fprintf(stderr, "[audio] the device got %.2f s of sound in %.2f s; the queue ran dry %llu times (about %.2f s of silence in between), %llu samples dropped\n",
                     static_cast<double>(s.pushed) / 48000.0, wall, static_cast<unsigned long long>(s.dry), static_cast<double>(s.silence) / 48000.0,
                     static_cast<unsigned long long>(s.dropped));
        if (g_pipe->config().stretch)
            std::fprintf(stderr, "[audio] stretching: %.2f s of game sound played as %.2f s, %.2f s of that stretched (slowest tempo x%.2f; %.2f s at the limit of x%.1f, where it runs dry like without stretching)\n",
                         s.consumed / 48000.0, static_cast<double>(s.played) / 48000.0, static_cast<double>(s.stretched) / 48000.0, 1.0 / s.slowest,
                         static_cast<double>(s.at_cap) / 48000.0, g_pipe->config().max_ratio);
        else
            std::fprintf(stderr, "[audio] stretching is off (PS2_AUDIO_STRETCH=0)\n");
        pushlog().write();
        g_dump.close();
        g_heard.close();
    }
}

}

void poll_input() { poll(); }

// Pump SDL events during graphics setup or a resolution change.
void while_window_answers(const std::function<void()> &work) {
    std::atomic<bool> finished{false};
    cttr::machine::host::BigStackThread helper([&] {
        work();
        finished.store(true);
    });
    while (!finished.load()) {
        SDL_PumpEvents();
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    helper.join();
}

bool open_window(bool fullscreen) {
    const std::string script = cttr::machine::os::env("PS2_PAD_SCRIPT"), pad_log = cttr::machine::os::env("PS2_PAD_LOG"), no_beep = cttr::machine::os::env("PS2_NO_BEEP");
    g_beep_on = no_beep.empty() || no_beep == "0";
    g_pad_log = !pad_log.empty() && pad_log != "0";
    if (!script.empty()) SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    g_pc.folder=cttr::machine::os::env("CTTR_PC_CONTROLS");
    if (g_pc.enabled()) {
        SDL_SetHint(SDL_HINT_MOUSE_RELATIVE_SCALING, "0");
        SDL_SetHint(SDL_HINT_MOUSE_RELATIVE_SYSTEM_SCALE, "0");
        SDL_SetHint(SDL_HINT_MOUSE_RELATIVE_MODE_WARP, "0");
    }
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER) != 0) {
        std::fprintf(stderr, "SDL: %s\n", SDL_GetError());
        return false;
    }
    // button layouts for pads SDL does not know by itself: a gamecontrollerdb.txt next to CTTR (SDL_GAMECONTROLLERCONFIG_FILE
    // and SDL_GAMECONTROLLERCONFIG work too)
    if (char *base = SDL_GetBasePath()) {
        const std::string db = std::string(base) + "gamecontrollerdb.txt";
        SDL_free(base);
        if (SDL_RWops *file = SDL_RWFromFile(db.c_str(), "rb")) std::fprintf(stderr, "[pad] %d button layouts from %s\n", SDL_GameControllerAddMappingsFromRW(file, 1), db.c_str());
    }
    if (!load_controller_file(true)) return false;
    if (!script.empty()) load_pad_script(script);
    g_keys_path = cttr::machine::os::env("PS2_KEYS");
    if (g_keys_path.empty()) g_keys_path = cttr::machine::quick_folder("keys.ini");  // in the profile, like the quick saves
    if (g_pc.enabled()) g_keys_path=g_pc.path();
    if (const std::string word = cttr::machine::os::env("PS2_LOOK"); !word.empty()) {
        for (int i = 0; i < keymap::kLookCount; ++i)
            if (word == keymap::look_word(i) || word == std::to_string(i)) g_look = i, g_look_forced = true;
        if (!g_look_forced) std::fprintf(stderr, "[video] PS2_LOOK=%s is not crisp, crisp_edges, soft, soft_edges, sharp, sharp_edges or 0 to 5, ignored\n", word.c_str());
    }
    load_keys();
    // Widescreen: the 'widescreen' line of keys.ini (the quick menu writes it) wins over --widescreen, so the player's last choice stays.
    if (g_keys.widescreen >= 0 && cttr::machine::g_options.widescreen_built) {
        std::fprintf(stderr, "[video] widescreen = %s in %s is ignored: this game's 16:9 patch is built in\n", g_keys.widescreen ? "on" : "off", g_keys_path.c_str());
    } else if (g_keys.widescreen >= 0) {
        cttr::machine::g_options.widescreen = g_keys.widescreen != 0;
        std::fprintf(stderr, "[video] widescreen %s from %s\n", g_keys.widescreen ? "on" : "off", g_keys_path.c_str());
    }
    // The inner resolution: PS2_SCALE when it is set, else the 'scale' line of keys.ini (the quick menu writes it), else 1. It is read
    // when the graphics start (run_window, after this), so setting it here is in time.
    g_scale_locked = !cttr::machine::os::env("PS2_SCALE").empty();
    if (!g_scale_locked && g_keys.scale >= 1) {
        cttr::machine::os::set_env("PS2_SCALE", std::to_string(g_keys.scale));
        std::fprintf(stderr, "[video] resolution %dx from %s (scale = %d)\n", g_keys.scale, g_keys_path.c_str(), g_keys.scale);
    }
    // Who draws, the same way: PS2_GS when it is set, else the 'renderer' line of keys.ini, else the painter.
    g_renderer_locked = !cttr::machine::os::env("PS2_GS").empty();
    if (!g_renderer_locked && g_keys.renderer == 1) {
        if (const char *name = cttr::machine::gs::offered_backend()) {
            cttr::machine::os::set_env("PS2_GS", name);
            std::fprintf(stderr, "[video] renderer %s from %s\n", name, g_keys_path.c_str());
        } else {
            std::fprintf(stderr, "[video] %s asks for the pcsx2 renderer, which is not in this program: the classic one draws\n", g_keys_path.c_str());
        }
    }
    // The picture pace (platform/pace.hpp): the 'pace' line of keys.ini, unless PS2_PACE is set. The runtime reads it at boot, after this.
    if (!g_keys.pace.empty() && cttr::machine::os::env("PS2_PACE").empty()) {
        cttr::machine::os::set_env("PS2_PACE", g_keys.pace);
        cttr::machine::os::set_env("PS2_PACE_FROM", g_keys_path);
    }
    g_scale_now = std::clamp(std::atoi(cttr::machine::os::env("PS2_SCALE").c_str()), 1, cttr::view().width ? 8 : 4);
    g_scale_next = g_scale_now;
    cttr::machine::set_video_scale(static_cast<std::uint32_t>(g_scale_now));
    // the 2D art filter the same way: PS2_SHARP_2D, else the 'sharp_2d' line of keys.ini, else sharp (gpu.cpp reads it at its start)
    g_sharp_locked = !cttr::machine::os::env("PS2_SHARP_2D").empty();
    if (!g_sharp_locked && g_keys.sharp_2d >= 0) cttr::machine::os::set_env("PS2_SHARP_2D", std::to_string(g_keys.sharp_2d));
    g_sharp_now = cttr::machine::os::env("PS2_SHARP_2D").empty() ? 1 : std::clamp(std::atoi(cttr::machine::os::env("PS2_SHARP_2D").c_str()), 0, 2);
    g_sharp_next = g_sharp_locked ? g_sharp_now : (g_keys.sharp_2d >= 0 ? g_keys.sharp_2d : g_sharp_now);
    Uint32 flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI | (fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0u);
#ifdef __APPLE__
    if (!std::getenv("PS2_SDL_RENDERER")) flags |= SDL_WINDOW_METAL;
#endif
    const bool hidden = cttr::machine::os::env("PS2_WINDOW_HIDDEN") == "1";  // for tests while somebody works on the PC: the window is never shown
    const bool waiting=bool(cttr::online::game);
    if (hidden || waiting) flags |= SDL_WINDOW_HIDDEN;
#ifdef _WIN32
    if (waiting && cttr::online::game->ownerWindow) flags=cttr::online::surfaceFlags;
#endif
    g_game_title = cttr::machine::os::env("PS2_WINDOW_TITLE");
    const std::string initial_title = g_game_title.empty() ? g_speed_title : g_game_title + "   |   " + g_speed_title;
    // A hidden timing run should exercise the requested swap chain as well
    // as the internal resolve. Keep the desktop window convenient for play.
    const bool output_test = hidden && cttr::view().width && cttr::machine::os::env("CTTR_OUTPUT_TEST")=="1";
    const auto& preset=cttr::configuredView();
    int window_height = output_test ? preset.height : 720;
    int window_width = output_test ? preset.width : preset.width ? int(720.f*preset.ratio()+.5f)
        : (cttr::machine::g_options.widescreen ? 1280 : 960);
    if (hidden) {
        // Reproduce a maximized desktop client including its non-16:9
        // aspect, while keeping the user's configured 4K render preset.
        const auto client=cttr::machine::os::env("CTTR_TEST_CLIENT");
        int w=0,h=0;
        if (std::sscanf(client.c_str(),"%dx%d",&w,&h)==2 && w>=640 && h>=360 && w<=8192 && h<=8192) {
            window_width=w;
            window_height=h;
        }
    }
    SDL_Rect desktop{};
    if (!hidden && !fullscreen && preset.width && SDL_GetDisplayUsableBounds(0,&desktop)==0) {
        window_height=std::min({window_height,desktop.h*9/10,int(desktop.w*.95f/preset.ratio())});
        window_width=int(window_height*preset.ratio()+.5f);
    }
    g_window = SDL_CreateWindow(initial_title.c_str(), SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, window_width, window_height, flags);
    if (!g_window) {
        std::fprintf(stderr, "SDL: %s\n", SDL_GetError());
        return false;
    }
#ifdef _WIN32
    if (waiting && !g_surface.attach(*cttr::online::game,g_window)) {
        std::fprintf(stderr,"[race] unable to attach to player window (%lu)\n",GetLastError());
        return false;
    }
#endif
    int pixel_width=0,pixel_height=0;
    SDL_GetWindowSizeInPixels(g_window,&pixel_width,&pixel_height);
    cttr::setDrawable(pixel_width,pixel_height);
    if (!hidden && !waiting) {
        SDL_ShowWindow(g_window);
        SDL_RaiseWindow(g_window);
    }
#ifdef _WIN32
    SDL_SysWMinfo wm_info;
    SDL_VERSION(&wm_info.version);
    if (!hidden && !waiting && SDL_GetWindowWMInfo(g_window, &wm_info) && wm_info.subsystem == SDL_SYSWM_WINDOWS) {
        ShowWindow(static_cast<HWND>(wm_info.info.win.window), SW_SHOWNORMAL);
        SetForegroundWindow(static_cast<HWND>(wm_info.info.win.window));
    }
#endif
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "linear");
    update_display_rate();
    g_lobby_url=cttr::machine::os::env("CTTR_LOBBY_URL");
    g_lan=g_lobby_url.empty();
    if (auto* f=cttr::machine::os::open(cttr::machine::quick_folder("nickname.txt"),"r")) {
        char name[16]{};
        if (std::fscanf(f,"%15s",name)==1 && cttr::online::validName(name)) g_nickname=name;
        std::fclose(f);
    }
#ifdef _WIN32
    cttr::board::enabled=!cttr::online::game;
#endif
    load_preferences();
    if (cttr::online::game) {
        cttr::ui::pauseAway=0;
        cttr::ui::players=2;
    }
    refresh_prompts();
    SDL_AudioSpec want{}, have{};
    want.freq = 48000;
    want.format = AUDIO_S16SYS;
    want.channels = 2;
    const bool native = cttr::machine::os::env("CTTR_RENDER") == "1";
    want.samples = native ? 512 : 1024;
    // PS2_AUDIO_STRETCH=0 plays the sound as it comes (silence where it runs short); PS2_AUDIO_STRETCH_MAX=<ratio> changes the limit
    static ps2sound::PipeConfig config;
    if (native) { config.restart_ms = kSteerMs; config.pace_ms = kSteerMs + 20.; config.protect_stalls = true; }
    const std::string stretch = cttr::machine::os::env("PS2_AUDIO_STRETCH"), stretch_max = cttr::machine::os::env("PS2_AUDIO_STRETCH_MAX");
    config.stretch = native ? stretch == "1" : stretch != "0";
    if (const double limit = std::atof(stretch_max.c_str()); limit >= 1.5 && limit <= 20.0) config.max_ratio = limit;
    static ps2sound::SoundPipe pipe(config);
    g_pipe = &pipe;
    want.callback = audio_callback;
    g_audio = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
    if (g_audio) {
        // SDL converts the 48000 Hz stereo queue to whatever the device itself runs at
        SDL_AudioSpec device{};
        char *name = nullptr;
        if (SDL_GetDefaultAudioInfo(&name, &device, 0) == 0)
            std::fprintf(stderr, "[audio] sound device %s (%s): %d Hz, %d channels; the game's sound is 48000 Hz stereo\n", name ? name : "?",
                         SDL_GetCurrentAudioDriver(), device.freq, device.channels);
        SDL_free(name);
        const std::string dump = cttr::machine::os::env("PS2_AUDIO_DUMP");
        if (!dump.empty() && g_dump.open(dump)) {
            g_pipe->device_tap.on = true;
            std::fprintf(stderr, "[audio] writing the sound that goes to the device to %s\n", dump.c_str());
        }
        const std::string heard = cttr::machine::os::env("PS2_AUDIO_HEARD");
        if (!heard.empty() && g_heard.open(heard)) {
            g_pipe->heard_tap.on = true;
            std::fprintf(stderr, "[audio] writing what the speaker plays (silence included) to %s\n", heard.c_str());
        }
        std::fprintf(stderr, "[audio] %s\n", config.stretch ? "when the game runs slower than real time its sound is played slower, with the same pitch (PS2_AUDIO_STRETCH=0 switches that off)"
                                          : "stretching is off: the sound is played as it comes, with silence where the game was too slow");
        SDL_PauseAudioDevice(g_audio, 0);
        cttr::machine::set_audio_sink(queue_audio);
    } else {
        std::fprintf(stderr, "[audio] no sound device: %s\n", SDL_GetError());
    }
    for (int i = 0; i < SDL_NumJoysticks(); ++i)
        if (SDL_IsGameController(i)) open_pad(i);
    SDL_ShowCursor(SDL_DISABLE);  // no pointer over the game (the title bar and the window's edge still show it)
    std::fprintf(stderr, "[menu] the quick menu: F1%s on the keyboard, hold Select then press Start (or Guide) on a controller\n",
                 g_keys.inputs[keymap::Menu].empty() ? "" : (" or " + keymap::input_name(g_keys.inputs[keymap::Menu][0])).c_str());
    refresh_title();
    apply_mouse_mode();
    return true;
}

#ifdef __linux__
// A window run whose game stops (no new frame) used to stay silent: the owner closed the window, nothing answered, the compositor's
// "not responding" window killed the process, and the log ended without a word about where the threads were. This watches the frame
// counter; after kWatchdogSeconds without a new frame it writes one line and the stack of every thread (each thread is sent SIGUSR2 and
// writes its own, which is what the unwinder needs), once per stall. Nothing here touches the game.
namespace {
constexpr int kWatchdogSeconds = 10;
std::atomic<int> g_stack_done{0};

void write_number(long long value) {
    char digits[24];
    int n = 0;
    unsigned long long v = value < 0 ? 0ull : static_cast<unsigned long long>(value);
    do digits[n++] = static_cast<char>('0' + v % 10);
    while ((v /= 10) && n < 23);
    char text[24];
    for (int i = 0; i < n; ++i) text[i] = digits[n - 1 - i];
    ssize_t ignored = write(2, text, static_cast<std::size_t>(n));
    (void)ignored;
}

void on_stack_request(int) {
    const int saved = errno;
    char name[32] = {};
    prctl(PR_GET_NAME, name, 0, 0, 0);
    ssize_t ignored = write(2, "[watchdog] thread ", 18);
    write_number(syscall(SYS_gettid));
    ignored = write(2, " (", 2);
    ignored = write(2, name, std::strlen(name));
    ignored = write(2, "):\n", 3);
    (void)ignored;
#ifdef __GLIBC__
    void *frames[48];
    const int count = backtrace(frames, 48);
    backtrace_symbols_fd(frames, count, 2);
#endif
    g_stack_done.fetch_add(1);
    errno = saved;
}

void report_threads(std::uint64_t frame, int stalled_seconds) {
    std::fprintf(stderr, "[watchdog] no new frame for %d s (stuck at frame %llu); the stack of every thread, as addresses in CTTR (addr2line -f -C -e CTTR <address>):\n", stalled_seconds,
                 static_cast<unsigned long long>(frame));
    {
        const cttr::machine::hitch::PresentStage &stage = cttr::machine::hitch::present_stage();
        const char *where = stage.name.load(std::memory_order_acquire);
        if (where)
            std::fprintf(stderr, "[watchdog] the window thread has been in \"%s\" for %.1f s\n", where,
                         static_cast<double>(cttr::machine::hitch::now_ns() - stage.since_ns.load(std::memory_order_relaxed)) / 1e9);
        else
            std::fprintf(stderr, "[watchdog] the window thread is not in the hand-over of a picture to the screen\n");
        const char *loop = g_window_stage.load(std::memory_order_acquire);
        if (loop)
            std::fprintf(stderr, "[watchdog] the window thread's loop has been in \"%s\" for %.1f s\n", loop,
                         static_cast<double>(cttr::machine::hitch::now_ns() - g_window_stage_since_ns.load(std::memory_order_relaxed)) / 1e9);
    }
    std::fflush(stderr);
    const pid_t self = getpid();
    std::error_code error;
    for (const auto &entry : std::filesystem::directory_iterator("/proc/self/task", error)) {
        const long tid = std::strtol(entry.path().filename().string().c_str(), nullptr, 10);
        if (tid <= 0 || tid == syscall(SYS_gettid)) continue;
        const int before = g_stack_done.load();
        if (syscall(SYS_tgkill, self, tid, SIGUSR2) != 0) continue;
        for (int waited = 0; g_stack_done.load() == before && waited < 500; ++waited) std::this_thread::sleep_for(std::chrono::milliseconds(2));
        if (g_stack_done.load() == before) std::fprintf(stderr, "[watchdog] thread %ld did not answer in 1 s (blocked inside the kernel)\n", tid);
    }
}

void watchdog() {
    cttr::machine::crash::enter_thread(cttr::machine::crash::Thread::Watchdog);
    std::signal(SIGUSR2, on_stack_request);
#ifdef __GLIBC__
    void *warm[2];
    backtrace(warm, 2);  // loads the unwinder now, not inside the handler
#endif
    std::uint64_t seen = cttr::machine::frames_run();
    auto since = std::chrono::steady_clock::now();
    bool reported = false;
    for (;;) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
        const std::uint64_t frame = cttr::machine::frames_run();
        const auto now = std::chrono::steady_clock::now();
        const int stalled = static_cast<int>(std::chrono::duration_cast<std::chrono::seconds>(now - since).count());
        if (g_focus_hold.load()) since = now;  // intentional pause while unfocused
        if (frame != seen) {
            if (reported) std::fprintf(stderr, "[watchdog] the game runs again at frame %llu after %d s\n", static_cast<unsigned long long>(frame), stalled);
            seen = frame;
            since = now;
            reported = false;
        } else if (!reported && stalled >= kWatchdogSeconds) {
            reported = true;
            report_threads(frame, stalled);
        }
    }
}
}  // namespace
#endif

int run_window(const std::function<int()> &emulate) {
#ifdef _WIN32
    // The graphics start compiles the shaders: about 4 s with DXC on the test laptop (7 s without an answer from the window), 37 s with FXC
    // on a weak PC (Tekken 5's log). Windows marks a window "not responding" after 5 s, so it runs as the cache loading does
    // (while_window_answers). The live resolution switch, the same kind of work, gets the same through while_busy (system.hpp). wgpu's
    // device, queue and pipelines may be made on any thread; the surface is made and set up below (attach_gpu), on this thread as before.
    // Only on Windows: the other systems keep their path as it was.
    while_window_answers([] { cttr::machine::init_graphics(); });
    cttr::machine::g_options.while_busy = while_window_answers;
#else
    cttr::machine::init_graphics();
#endif
    g_gpu_present = attach_gpu();
    g_other_renderer = cttr::machine::gs::backend_on();
    refresh_prompts();
    if (g_other_renderer) g_scale_now = g_scale_next = static_cast<int>(cttr::machine::video_scale());  // PS2_SCALE can say more than the painter's 4
    std::fprintf(stderr, "[window] %s\n", !g_gpu_present ? "presenting through SDL" : cttr::machine::gs::backend_on() ? "presented by PCSX2's renderer" : "presenting through WebGPU");
    if (g_other_renderer && cttr::machine::gs::backend_automatic()) {
        g_notice_text = "No graphics chip for the classic renderer here: PCSX2's draws.";
        g_notice_until = SDL_GetTicks() + 30000;
        refresh_title();
    }
    if (!g_gpu_present && !create_renderer()) return 1;
    const bool threads = !std::getenv("PS2_ONE_THREAD") && !std::getenv("PS2_TIME") && cttr::machine::g_options.frames_dir.empty();
    if (!threads) {
        cttr::machine::g_options.on_vblank = on_vblank;
        const int result = emulate();
        finish_audio();
        cttr::machine::gs::close_backend();
#ifdef __APPLE__
        destroy_metal_view();
#endif
        return result;
    }
    cttr::machine::g_options.on_vblank = [] {
        // Queue the picture at its deadline. Physics varies in cost on
        // alternate refreshes, so posting before the wait leaks that jitter.
        static const bool gpu_clock = cttr::machine::os::env("CTTR_GEOMETRY") == "1" && cttr::machine::os::env("CTTR_RENDER") == "1";
        static bool warmed = false;
        const bool early = gpu_clock && warmed;
        const auto begin = WaitLog::Clock::now();
        if (early) pace();
        const auto t0 = WaitLog::Clock::now();
        cttr::machine::post_present();
        const auto t1 = WaitLog::Clock::now();
        warmed = true;
        // The first GS post is synchronous. Prime the second picture
        // immediately, then clock subsequent posts at the refresh cadence.
        if (!gpu_clock) pace();
        hold_for_focus();
        static cttr::display::MenuTiming timing;
        timing.tick(gpu_clock && cttr::input::current.load(std::memory_order_relaxed) == cttr::input::Mode::menus,
                    unsigned(cttr::machine::frames_run()), begin, std::chrono::duration<double, std::milli>(t1-t0).count(),
                    g_audio ? queued_ms() : 1e6);
        const double sound_ms = WaitLog::ms(begin) - std::chrono::duration<double, std::milli>(t1 - t0).count();
        if (cttr::machine::hitch::on()) {  // PS2_HITCH_LOG=<ms>: a frame of the emulation thread that took long, and what it waited for (docs/hitches.md)
            static auto last = WaitLog::Clock::now();
            static double last_cpu = cttr::machine::hitch::thread_cpu_ms();
            const auto now = WaitLog::Clock::now();
            const double frame_ms = std::chrono::duration<double, std::milli>(now - last).count(), cpu = cttr::machine::hitch::thread_cpu_ms();
            if (frame_ms > cttr::machine::hitch::threshold_ms())
                std::fprintf(stderr, "[hitch] frame %llu took %.1f ms: waited for the window thread %.1f ms, for the sound %.1f ms; the emulation thread itself used %.1f ms of CPU; sound queued %.0f ms\n",
                             static_cast<unsigned long long>(cttr::machine::frames_run()), frame_ms, std::chrono::duration<double, std::milli>(t1 - t0).count(), sound_ms, cpu - last_cpu, queued_ms());
            last = now;
            last_cpu = cpu;
        }
        if (frame_log().file)
            frame_log().frame(std::chrono::duration<double, std::milli>(t1 - t0).count(), sound_ms, queued_ms());
        if (waits().on) {
            waits().post += std::chrono::duration<double, std::milli>(t1 - t0).count();
            waits().sound += sound_ms;
            waits().emulation_frame();
        }
    };
    cttr::machine::start_render_thread();
    if (!std::getenv("PS2_NO_VU_THREAD")) {
        cttr::machine::start_vu_thread();
        std::thread(cttr::machine::run_vu_thread).detach();
    }
#ifdef __linux__
    if (!std::getenv("PS2_NO_WATCHDOG")) std::thread(watchdog).detach();
#endif
    std::atomic<bool> done{false};
    int result = 0;
    cttr::machine::host::BigStackThread emulation([&] {
        result = emulate();
        done.store(true);
        cttr::machine::wake_render_thread();
    });
    const std::function<void(const std::uint32_t *, std::uint32_t, std::uint32_t)> copy = show_pixels, none;
    while (!done.load()) {
        if (cttr::machine::hitch::on()) {  // PS2_HITCH_LOG=<ms>: the window's own event handling
            const auto p0 = WaitLog::Clock::now();
            poll();
            const double p_ms = WaitLog::ms(p0);
            if (p_ms > cttr::machine::hitch::threshold_ms() / 3) std::fprintf(stderr, "[hitch] window event polling took %.1f ms (around frame %llu)\n", p_ms, static_cast<unsigned long long>(cttr::machine::frames_run()));
        } else {
            poll();
        }
        window_stage("drawing the pictures of the emulation (render_pending)");
        if (!waits().on) {
            if (cttr::machine::render_pending(g_gpu_present, g_gpu_present ? none : copy, show_speed, 8.0) == cttr::machine::Rendered::idle) {
                window_stage("waiting for the emulation to post work (wait_render_work)");
                cttr::machine::wait_render_work(4);
            }
            continue;
        }
        const auto t0 = WaitLog::Clock::now();
        const bool idle = cttr::machine::render_pending(g_gpu_present, g_gpu_present ? none : copy, show_speed, 8.0) == cttr::machine::Rendered::idle;
        const auto t1 = WaitLog::Clock::now();
        if (idle) {
            window_stage("waiting for the emulation to post work (wait_render_work)");
            cttr::machine::wait_render_work(4);
        }
        waits().working.store(waits().working.load() + std::chrono::duration<double, std::milli>(t1 - t0).count());
        if (idle) waits().idle.store(waits().idle.load() + WaitLog::ms(t1));
    }
    emulation.join();
#ifdef _WIN32
    if (const auto& game=cttr::online::game; game && game->ownerWindow &&
        game->reason==cttr::online::Race::ended && game->standings) {
        // Keep the last frame in the client area while the original board
        // restarts. Pump messages so moving or resizing the window is safe.
        const auto until=SDL_GetTicks()+240;
        while (!SDL_TICKS_PASSED(SDL_GetTicks(),until)) {
            SDL_PumpEvents();
            SDL_Delay(8);
        }
    }
#endif
    g_online.leave();
    finish_audio();  // Stop callbacks once their producer exits, before GPU teardown.
    cttr::machine::gs::close_backend();
#ifdef __APPLE__
    destroy_metal_view();
#endif
    SDL_Quit();
    if (cttr::machine::g_options.on_exit) cttr::machine::g_options.on_exit();  // the host's log copy hands over the last lines before the process ends
    std::fflush(nullptr);
    std::_Exit(result);
}
