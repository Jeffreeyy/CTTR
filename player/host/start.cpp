#include "start.hpp"
#ifdef CTTR_PORTABLE
#include "optimize.hpp"
#endif
#include "race.hpp"
#include "disc_input.hpp"
#ifdef CTTR_INTERPRETED_DISC
#include "disc_labels.hpp"
#endif
#include "platform/os.hpp"
#include <SDL.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <commdlg.h>
#endif

namespace cttr {
namespace fs = std::filesystem;
using cttr::machine::os::path;
using cttr::machine::os::utf8;

#ifdef __APPLE__
std::string choose_iso();
#elif defined(_WIN32)
static std::string choose_iso() {
    std::wstring name(32768, L'\0');
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.lpstrTitle = L"Select your Crash Tag Team Racing (USA) ISO";
    dialog.lpstrFilter = L"PS2 disc image (*.iso)\0*.iso\0\0";
    dialog.lpstrFile = name.data();
    dialog.nMaxFile = static_cast<DWORD>(name.size());
    dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_DONTADDTORECENT;
    if (GetOpenFileNameW(&dialog)) return utf8(name.c_str());
    if (CommDlgExtendedError()) throw std::runtime_error("Could not open the ISO picker.");
    return {};
}
#else
// File drop works without a desktop-specific helper or a command shell.
static std::string choose_iso() {
    if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0) throw std::runtime_error(SDL_GetError());
    auto* window = SDL_CreateWindow("CTTR  |  Drop your Crash Tag Team Racing (USA) ISO here",
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 600, 180, 0);
    if (!window) {
        const std::string reason = SDL_GetError();
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
        throw std::runtime_error(reason);
    }
    SDL_EventState(SDL_DROPFILE, SDL_ENABLE);
    std::string selected;
    SDL_Event event;
    while (SDL_WaitEvent(&event)) {
        if (event.type == SDL_QUIT || (event.type == SDL_WINDOWEVENT &&
            event.window.event == SDL_WINDOWEVENT_CLOSE) ||
            (event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_ESCAPE)) break;
        if (event.type == SDL_DROPFILE) {
            selected = event.drop.file;
            SDL_free(event.drop.file);
            break;
        }
    }
    SDL_DestroyWindow(window);
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
    return selected;
}
#endif

static fs::path sdl_path(char* value) {
    if (!value) throw std::runtime_error(SDL_GetError());
    std::string copy(value);
    SDL_free(value);
    return path(copy);
}

static void default_env(const char* key, const std::string& value) {
    if (cttr::machine::os::env(key).empty()) cttr::machine::os::set_env(key, value);
}

static void settings(const fs::path& profile, bool interactive) {
    default_env("PS2_WINDOW_TITLE", "Crash Tag Team Racing");
#ifdef _WIN32
    if (interactive) default_env("CTTR_LOBBY_URL", "wss://cttr-lobby.cttr-lobby.workers.dev");
#endif
    default_env("CTTR_GEOMETRY", "1");
#ifdef PS2_GS_PCSX2
    default_env("PS2_GS", "pcsx2");
#ifdef _WIN32
    default_env("PS2_GS_API", "d3d12");
#else
    default_env("PS2_GS_API", "vulkan");
#endif
    default_env("CTTR_RENDER", cttr::machine::os::env("PS2_GS") == "pcsx2" ? "1" : "0");
#elif defined(PS2_GPU)
    default_env("PS2_GS", "classic");
    default_env("CTTR_RENDER", "0");
#else
    default_env("PS2_GS", "software");
    default_env("CTTR_RENDER", "0");
#endif
    // The development launcher supplies the complete graphics/control preset.
    if (!interactive || !cttr::machine::os::env("CTTR_PREFS").empty()) return;
    if (cttr::machine::os::env("PS2_KEYS").empty()) {
        fs::create_directories(profile / "controls");
        default_env("CTTR_PC_CONTROLS", utf8(profile / "controls"));
    }
    default_env("CTTR_PREFS", utf8(profile / "preferences.txt"));
    if (cttr::machine::os::env("CTTR_RENDER") == "1") {
        default_env("CTTR_VIEW", "3840x2160");
        default_env("PS2_SCALE", "6");
        default_env("CTTR_HUD", "100");
        default_env("CTTR_AF", "16");
        for (auto key : {"CTTR_MIPS", "CTTR_WORLD", "CTTR_GPU", "CTTR_ADVANCED", "CTTR_LIGHT",
                         "CTTR_SHADOWS", "CTTR_FXAA", "CTTR_SUBPIXEL", "CTTR_DETAIL", "CTTR_GRADE"})
            default_env(key, "1");
    }
}

int Launch::fail(const std::string& message) const {
    std::fprintf(stderr, "[cttr] %s\n", message.c_str());
    if (interactive) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "CTTR", message.c_str(), nullptr);
    return 1;
}

// A nonnegative return is an exit status. Otherwise main consumes normalized UTF-8 options.
int Launch::prepare(int& argc, char**& argv) try {
    SDL_SetMainReady();
    arguments.emplace_back(argv[0]);
    bool choose = false;
#ifdef CTTR_PORTABLE
    bool interpreter = false, optimize = false;
#endif
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg.starts_with("-psn_")) continue;
#ifdef _WIN32
        if (arg=="--race" && i+1<argc) {
            online::game=online::openRace(argv[++i]);
            if (!online::game) return 1;
            machine::os::set_env("PS2_MULTITAP","0");
            machine::os::set_env("PS2_EE_SPEED","100");
            const auto& game=*online::game;
            if (!online::validMode(game.mode) || game.seat>=game.count || game.count>online::capacity) return 1;
            const auto title=std::string(online::modeName(game.mode))+" - "+game.racers[game.seat].name+
                (game.host?" (Host)":"")+" - F10 cancels for everyone";
            machine::os::set_env("PS2_WINDOW_TITLE",title);
            continue;
        }
#endif
        if (arg == "--choose") { choose = true; continue; }
#ifdef CTTR_PORTABLE
        if (arg == "--interpreter") { interpreter = true; continue; }
        if (arg == "--optimize") { optimize = true; continue; }
#endif
        if (arg == "--check-iso") { check_only = true; continue; }
        if (arg == "--prepare-cache") { prepare_cache = true; check_only = true; continue; }
        if (arg == "--disc" || arg == "--game-dir") {
            if (++i == argc) return fail("Missing path for " + arg);
            (arg == "--disc" ? disc : profile) = path(argv[i]);
        } else if (i == 1 && !arg.starts_with("-")) {
            disc = path(arg);
        } else arguments.emplace_back(arg);
    }
    auto has = [&](const char* flag) {
        return std::find(arguments.begin() + 1, arguments.end(), flag) != arguments.end();
    };
#ifdef CTTR_PORTABLE
    if (optimize && (interpreter || check_only || has("--frames") || online::game)) return fail("Use --optimize with --disc only.");
    if (optimize) check_only = true;
#endif
    interactive = !check_only && !has("--frames");
    if (profile.empty()) {
        profile = path(cttr::machine::os::env("CTTR_USER_DIR"));
        if (profile.empty() && (!check_only || prepare_cache)) profile = sdl_path(SDL_GetPrefPath("CTTR", "Player"));
        if (!interactive && !check_only) profile /= "tests";
    }
    if (!check_only) {
        profile = fs::absolute(profile).lexically_normal();
        fs::create_directories(profile);
    }
    if (disc.empty() && interactive && !choose) {
        std::string last;
        std::ifstream saved(profile / "disc.txt", std::ios::binary);
        if (std::getline(saved, last)) {
            std::error_code ec;
            if (fs::is_regular_file(path(last), ec)) disc = path(last);
        }
        if (disc.empty()) {
            auto base = sdl_path(SDL_GetBasePath());
#ifdef __APPLE__
            // SDL returns MyApp.app/Contents/Resources/ for a bundle.
            if (base.filename().empty()) base = base.parent_path();
            if (base.filename() == "Resources") base = base.parent_path().parent_path().parent_path();
#endif
            for (auto name : {"CTTR.iso", "disc.iso", "Crash Tag Team Racing (USA).iso"}) {
                if (fs::is_regular_file(base / name)) { disc = base / name; break; }
            }
        }
    }
    if (interactive && (disc.empty() || choose)) {
        disc = path(choose_iso());
        if (disc.empty()) return 0;
    }
    if (disc.empty() || !fs::is_regular_file(disc))
        return fail("Select a readable Crash Tag Team Racing (USA) ISO with --disc.");
    disc = fs::absolute(disc).lexically_normal();
#ifdef CTTR_PORTABLE
    if (optimize || (!check_only && !interpreter && !online::game)) {
        const auto status = accelerate(sdl_path(SDL_GetBasePath()), disc, profile, arguments, optimize, interactive);
        if (status >= 0) return status;
    }
#endif
    if (interactive && !has("--window") && !has("--fullscreen")) arguments.emplace_back("--window");
    if (!check_only) {
        settings(profile, interactive);
        if (!has("--record") && !has("--no-record")) arguments.emplace_back("--no-record");
        arguments.insert(arguments.end(), {"--game-dir", utf8(profile)});
    }
    arguments.insert(arguments.end(), {"--disc", utf8(disc)});
    argc = static_cast<int>(arguments.size());
    for (auto& arg : arguments) raw.push_back(arg.data());
    raw.push_back(nullptr);
    argv = raw.data();
    return -1;
} catch (const std::exception& e) {
    return fail(e.what());
}

static std::uint32_t crc32(const std::vector<std::uint8_t>& bytes) {
    static constexpr auto table = [] {
        std::array<std::uint32_t, 256> values{};
        for (unsigned i = 0; i < 256; ++i) {
            unsigned n = i;
            for (int j = 0; j < 8; ++j) n = (n >> 1) ^ ((n & 1) ? 0xedb88320u : 0u);
            values[i] = n;
        }
        return values;
    }();
    std::uint32_t n = 0xffffffffu;
    for (auto b : bytes) n = (n >> 8) ^ table[(n ^ b) & 255];
    return ~n;
}

bool Launch::accept(std::string_view program, const std::vector<std::uint8_t>& elf) {
    if (program.find("SLUS_211.91") == std::string_view::npos ||
        elf.size() != 4928124 || crc32(elf) != 0x8e6ed2ffu) {
        fail("This build requires the original US disc (SLUS-21191). Select another ISO with --choose.");
        return false;
    }
    std::memcpy(disc_words.data(), elf.data() + 0x1000, sizeof(disc_words));
#ifdef CTTR_INTERPRETED_DISC
    disc::index(elf);
#endif
    if (prepare_cache || (interactive && cttr::machine::os::env("CTTR_RENDER") == "1" &&
                          cttr::machine::os::env("CTTR_CASTERS").empty())) {
        try {
            const auto cache = profile / "tracks";
            cache_tracks(disc, cache);
            default_env("CTTR_CASTERS", utf8(cache));
        } catch (const std::exception& e) {
            std::fprintf(stderr, "[cttr] track cache unavailable: %s\n", e.what());
            if (prepare_cache) return false;
        }
    }
    if (interactive) {
        std::ofstream out(profile / "disc.txt", std::ios::binary);
        if (!(out << utf8(disc))) std::fprintf(stderr, "[cttr] could not remember ISO path\n");
    }
    return true;
}
}
