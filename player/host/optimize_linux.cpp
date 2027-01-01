#include "optimize.hpp"
#include "platform/os.hpp"
#include <SDL.h>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <fstream>
#include <stdexcept>
#include <system_error>
#include <sys/wait.h>
#include <unistd.h>
#include <utility>

namespace cttr {
namespace fs = std::filesystem;
namespace {
fs::path cache_root() {
    fs::path root(machine::os::env("XDG_CACHE_HOME"));
    if (!root.is_absolute()) {
        root = machine::os::env("HOME");
        if (!root.is_absolute()) throw std::runtime_error("Cannot locate the Linux cache directory.");
        root /= ".cache";
    }
    return root / "CTTR/Accelerated";
}

// Keep the launcher process attached to the game. execv preserves its PID,
// exit status and log streams, even with spaces or shell characters in paths.
[[noreturn]] void launch(const fs::path& player, std::vector<std::string> args) {
    args[0] = player.string();
    std::vector<char*> raw;
    for (auto& arg : args) raw.push_back(arg.data());
    raw.push_back(nullptr);
    execv(player.c_str(), raw.data());
    throw std::system_error(errno, std::generic_category(), "Cannot start " + player.string());
}

// The launcher has no console. Show setup progress while Python builds the
// private player, and let Close interrupt the entire compiler process group.
bool prepare(const fs::path& package, const fs::path& disc, const fs::path& cache, bool interactive) {
    const auto pid = fork();
    if (pid < 0) throw std::system_error(errno, std::generic_category(), "Cannot start CTTR setup");
    if (pid == 0) {
        setpgid(0, 0);
        std::signal(SIGINT, SIG_DFL);
        execl("/usr/bin/python3", "python3", "-I", "-S", "-B", "-u", package.c_str(),
              disc.c_str(), cache.c_str(), static_cast<char*>(nullptr));
        _exit(127);
    }
    setpgid(pid, pid);
    SDL_Window* window = nullptr;
    if (interactive && SDL_InitSubSystem(SDL_INIT_VIDEO) == 0) {
        window = SDL_CreateWindow("CTTR  |  Preparing your game. This may take several minutes.",
                                  SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 540, 56, 0);
    }
    bool cancelled = false;
    unsigned shown = 0;
    int status = 0;
    for (;;) {
        const auto done = waitpid(pid, &status, window ? WNOHANG : 0);
        if (done == pid) break;
        if (done < 0) {
            if (errno == EINTR) continue;
            throw std::system_error(errno, std::generic_category(), "Cannot wait for CTTR setup");
        }
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (!cancelled && (event.type == SDL_QUIT || (event.type == SDL_WINDOWEVENT &&
                event.window.event == SDL_WINDOWEVENT_CLOSE))) {
                cancelled = true;
                kill(-pid, SIGINT);
            }
        }
        std::ifstream log(cache / "build.log");
        unsigned count = 0, total = 0;
        for (std::string line; std::getline(log, line);) {
            unsigned n, end;
            if (std::sscanf(line.c_str(), "%u / %u", &n, &end) == 2 && n <= end && end) {
                count = n;
                total = end;
            }
        }
        if (count != shown) {
            const auto title = "CTTR  |  Optimizing your game  " + std::to_string(count) +
                               " / " + std::to_string(total);
            SDL_SetWindowTitle(window, title.c_str());
            shown = count;
        }
        if (auto* surface = SDL_GetWindowSurface(window)) {
            SDL_FillRect(surface, nullptr, SDL_MapRGB(surface->format, 20, 26, 40));
            SDL_Rect bar{16, 20, surface->w - 32, 16};
            SDL_FillRect(surface, &bar, SDL_MapRGB(surface->format, 50, 60, 82));
            bar.w = total ? int(bar.w * double(count) / total) : 6;
            SDL_FillRect(surface, &bar, SDL_MapRGB(surface->format, 255, 171, 40));
            SDL_UpdateWindowSurface(window);
        }
        SDL_Delay(200);
    }
    if (window) SDL_DestroyWindow(window);
    if (interactive) SDL_QuitSubSystem(SDL_INIT_VIDEO);
    if (cancelled) return false;
    if (!WIFEXITED(status) || WEXITSTATUS(status))
        throw std::runtime_error("CTTR setup failed. Check your US ISO, Python 3.10+, Clang and C++ headers.\n"
                                 "See " + (cache / "build.log").string());
    return true;
}
}

int accelerate(const fs::path& base, const fs::path& disc, const fs::path& profile,
               const std::vector<std::string>& arguments, bool prepare_only, bool interactive) {
    const auto package = base / "CTTR";
    std::string id(32, '\0');
    std::ifstream manifest(package, std::ios::binary);
    if (!manifest.seekg(-32, std::ios::end).read(id.data(), 32) ||
        id.find_first_not_of("0123456789abcdef") != id.npos)
        throw std::runtime_error("Invalid Linux optimizer. Extract the complete player or use --interpreter.");
    const auto cache = cache_root() / id;
    const auto player = cache / "CTTR";
    if (!fs::is_regular_file(player) || !fs::is_regular_file(cache / "lib/libshaderc_shared.so.1")) {
        if (!interactive && !prepare_only) return -1;
        if (access("/usr/bin/python3", X_OK) || access("/usr/bin/clang++", X_OK)) {
            const char* message = "Install Python 3.10+ and Clang with C++ development files for faster play.\n"
                                  "On Ubuntu, run sudo apt install python3 clang build-essential";
            if (prepare_only) throw std::runtime_error(message);
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING, "CTTR  |  Using the slower interpreter", message, nullptr);
            return -1;
        }
        fs::create_directories(cache);
        fs::permissions(cache, fs::perms::owner_all);
        machine::os::FileLock lock;
        bool busy = false;
        std::string why;
        if (!lock.take((cache / "setup.lock").string(), busy, why))
            throw std::runtime_error(busy ? "CTTR setup is already running." : why);
        if (!prepare(package, disc, cache, interactive)) return 0;
    }
    if (prepare_only) launch(player, {"CTTR", "--check-iso", "--disc", disc.string()});
    auto args = arguments;
    args.insert(args.end(), {"--disc", disc.string(), "--game-dir", profile.string()});
    launch(player, std::move(args));
}
}
