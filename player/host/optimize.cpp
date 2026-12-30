#include "optimize.hpp"
#include "platform/os.hpp"
#include <cstdio>
#include <fstream>
#include <stdexcept>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

namespace cttr {
namespace fs = std::filesystem;
namespace {
// Quote a single Windows argv element, including trailing backslashes.
void append(std::wstring& line, const std::wstring& arg) {
    if (!line.empty()) line += L' ';
    line += L'"';
    size_t slashes = 0;
    for (wchar_t ch : arg) {
        if (ch == L'\\') { ++slashes; continue; }
        line.append(ch == L'"' ? 2 * slashes + 1 : slashes, L'\\');
        line += ch;
        slashes = 0;
    }
    line.append(2 * slashes, L'\\');
    line += L'"';
}

int run(const fs::path& exe, const std::vector<std::wstring>& args, DWORD flags = 0) {
    std::wstring line;
    append(line, exe.wstring());
    for (const auto& arg : args) append(line, arg);
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    // The accelerated player inherits redirected diagnostics for replays.
    // Only the unpacker and setup console need different window behavior.
    if (!flags) {
        startup.dwFlags = STARTF_USESTDHANDLES;
        startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
        startup.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
        startup.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    }
    if (!CreateProcessW(exe.c_str(), line.data(), nullptr, nullptr, flags == 0,
                        flags, nullptr, nullptr, &startup, &process)) {
        const auto error = GetLastError();
        throw std::runtime_error("Cannot start " + machine::os::utf8(exe) +
                                 " (Windows error " + std::to_string(error) + ")");
    }
    CloseHandle(process.hThread);
    DWORD code = 1;
    WaitForSingleObject(process.hProcess, INFINITE);
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hProcess);
    return code == 0 ? 0 : 1;
}

// Each cold launch owns a new directory. Never reuse partial setup tools.
struct Setup {
    fs::path dir;
    explicit Setup(const fs::path& cache) {
        dir = cache / ("setup-" + std::to_string(GetCurrentProcessId()) + "-" + std::to_string(GetTickCount64()));
        if (!fs::create_directory(dir)) throw std::runtime_error("Cannot create the CTTR setup directory.");
    }
    ~Setup() {
        std::error_code ec;
        fs::remove_all(dir, ec);
    }
};

int prepare(const fs::path& base, const fs::path& archive, const fs::path& cache,
            const fs::path& disc, bool interactive) {
    Setup kit(cache);
    wchar_t system[MAX_PATH];
    const auto length = GetSystemDirectoryW(system, MAX_PATH);
    if (!length || length >= MAX_PATH) throw std::runtime_error("Cannot locate the Windows system directory.");
    const auto tar = fs::path(system) / "tar.exe";
    if (!fs::is_regular_file(tar) || run(tar, {L"-xf", archive.wstring(), L"-C", kit.dir.wstring()}, CREATE_NO_WINDOW))
        throw std::runtime_error("Windows tar.exe could not unpack optimizer.pak. Extract the full CTTR release again.");
    return run(kit.dir / "tools/python/bin/python.exe",
               {L"-I", L"-S", L"-B", L"-u", (kit.dir / "build.py").wstring(),
                disc.wstring(), cache.wstring(), base.wstring()}, interactive ? CREATE_NEW_CONSOLE : CREATE_NO_WINDOW);
}
}

int accelerate(const fs::path& base, const fs::path& disc, const fs::path& profile,
               const std::vector<std::string>& arguments, bool prepare_only, bool interactive) {
    const auto archive = base / "optimizer.pak";
    if (!interactive && !prepare_only && !fs::exists(archive)) return -1;
    // The ZIP comment is the build ID. Warm launches need only its last
    // 32 bytes and never extract the compiler or start Python.
    std::string id(32, '\0');
    std::ifstream manifest(archive, std::ios::binary);
    if (!manifest.seekg(-32, std::ios::end).read(id.data(), 32) ||
        id.find_first_not_of("0123456789abcdef") != id.npos)
        throw std::runtime_error("Missing or invalid optimizer. Extract the entire ZIP or use --interpreter.");
    const auto local = machine::os::path(machine::os::env("LOCALAPPDATA"));
    if (!local.is_absolute()) throw std::runtime_error("Cannot find the local application data folder.");
    const auto cache = local / "CTTR" / "Accelerated" / id;
    const auto player = cache / "CTTR.exe";
    if (!fs::is_regular_file(player) || !fs::is_regular_file(cache / "shaderc_shared.dll")) {
        // A headless replay may use an existing cache but never starts setup.
        if (!interactive && !prepare_only) return -1;
        fs::create_directories(cache);
        machine::os::FileLock lock;
        bool busy = false;
        std::string why;
        if (!lock.take(machine::os::utf8(cache / "setup.lock"), busy, why))
            throw std::runtime_error(busy ? "CTTR setup is already running." : why);
        const int status = prepare(base, archive, cache, disc, !prepare_only);
        if (status || !fs::is_regular_file(player))
            throw std::runtime_error("Could not prepare the accelerated player. Check the US ISO and free space. "
                                     "Use --interpreter for the slower fallback. Setup log: " +
                                     machine::os::utf8(cache / "build.log"));
    } else if (prepare_only && run(player, {L"--check-iso", L"--disc", disc.wstring()})) {
        throw std::runtime_error("The cached player could not validate the US ISO.");
    }
    if (prepare_only) {
        std::fprintf(stderr, "[cttr] accelerated player ready: %s\n", machine::os::utf8(player).c_str());
        return 0;
    }
    std::vector<std::wstring> args;
    for (size_t i = 1; i < arguments.size(); ++i)
        args.push_back(machine::os::path(arguments[i]).wstring());
    args.insert(args.end(), {L"--disc", disc.wstring(), L"--game-dir", profile.wstring()});
    return run(player, args);
}
}
