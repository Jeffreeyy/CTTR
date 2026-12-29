# Building CTTR

[Project overview](../README.md) · [Controls](CONTROLS.md) · [Saves](SAVES.md)

The player builds from an ordinary checkout. There are no submodules. Use Python 3.10 or later, CMake 3.24 or later, Ninja, and a C++20 Clang toolchain. CMake fetches pinned SDL and graphics dependencies on the first build. Game data always comes from your own US disc.

| Build | How it runs | What to keep private |
| --- | --- | --- |
| Interpreter | Reads the verified executable from the ISO at launch. Builds without a disc. | ISO, caches, captures, and profiles |
| Accelerated | Translates CPU code and recorded vector programs to native code at build time. | All of the above plus the executable, package, recordings, and generated source |

## Build without starting CTTR

Run `./build-player.ps1 -NoLaunch -Jobs 4` in PowerShell. Add `-Generic` for the interpreter. On other platforms use `--no-launch` with `player/package.py`. These options skip both automatic recording and the launch checks. An accelerated build reuses complete local recordings if available. Otherwise it compiles the disc programs and interprets other vector uploads as needed.

The execution core and generated programs build against the headers in `recomp/`. The desktop target supplies the device implementations. You can build both modes without a separate recompiler checkout or binary.

## Accelerated Windows build

Install Python, CMake, and Ninja. The script also looks for CMake and Ninja in Visual Studio 2022 Build Tools. It downloads and verifies a portable LLVM-MinGW compiler under `local/` if needed.

Place your US disc at `ISO/Crash Tag Team Racing (USA).iso`. Run these commands in PowerShell from the repository root.

```powershell
./build-player.ps1 -Verify
& ".\Play CTTR Enhanced.cmd"
```

For a disc elsewhere, use `./build-player.ps1 -Iso "D:\Games\CTTR.iso" -Verify` and pass the same `-Iso` argument to the launcher. Use `-Jobs 4` on the build command to reduce peak memory use.

By default, the first build runs a short headless session with a temporary card to collect vector programs. Rebuilds reuse `local/desktop-win/training/`. The script tests and installs the player in `local/CTTR-Windows/`. Keep the accelerated ZIP in `local/desktop-win/` private.

Both launchers use the same local profile. **Play CTTR.cmd** starts with the standard graphics settings. **Play CTTR Enhanced.cmd** uses the [enhanced preset](../native/gpu.psd1). Both request 3840 × 2160 with interpolation. For a lower resolution or another graphics API, try the following.

```powershell
& ".\Play CTTR Enhanced.cmd" -Resolution 1920x1080 -Api vulkan
& ".\Play CTTR.cmd" -Resolution 3440x1440 -HudPercent 85
```

## Windows interpreter build

```powershell
./build-player.ps1 -Generic
```

This runs the tests and creates an interpreter ZIP under `local/desktop-generic/` without touching your accelerated installation. Extract it and run **CTTR.exe**. Direct launches use the per-user profile described below.

## Linux and macOS

Use Clang on Linux or AppleClang with the macOS SDK. Install the Linux display, audio, and input development packages listed in the [native build workflow](../.github/workflows/player.yml). Run one of these commands on the target machine.

```sh
python3 player/package.py --generic
python3 player/package.py "/path/to/CTTR.iso"
```

The archive is under `local/player-Linux/` or `local/player-Darwin/`. Use a separate `--build` directory for each variant if you want to keep both build trees. The macOS package contains an unsigned app bundle. These platforms still need native gameplay testing.

For offline builds, pass `--sdl` with an unpacked SDL 2.32.10 source tree, plus `--shaderc` with the Silk.NET.Shaderc.Native 2.23.0 archive on Windows or Linux, or `--wgpu` with the matching wgpu-native v29.0.1.1 release ZIP on macOS.

## Direct launches

Open the player and choose the ISO. On Linux, drop it on the selection window. You can also pass the ISO as the first argument or put `CTTR.iso` beside the executable or app bundle. Use `--choose` to replace the saved path.

| Platform | Default profile | Graphics |
| --- | --- | --- |
| Windows x64 | `%APPDATA%\CTTR\Player` | Direct3D 12 or Vulkan |
| Linux x64 | `$XDG_DATA_HOME/CTTR/Player` or `~/.local/share/CTTR/Player` | Vulkan |
| macOS | `~/Library/Application Support/CTTR/Player` | Metal via wgpu-native |

Use `CTTR_USER_DIR` to override the direct launch profile. Windows and Linux x64 hardware builds target SSE4.1 or later. Set `PS2_GS_API=vulkan` to select Vulkan on Windows, or `PS2_GS=software` to try software rendering. Enhanced effects currently require Direct3D or Vulkan.

## Menu and gameplay performance

The [Midway performance report](PERFORMANCE.md) includes the 100% test save generator, replay commands, timing results and visual checks for the Windows player.

The title screen and main menus update once per game refresh. The hardware player keeps audio at normal speed by default. When the audio buffer runs low, the park and races temporarily skip extra high-refresh draws while keeping gameplay updates and the usual interpolated midpoint. Menus can also skip the midpoint until the buffer recovers. Set `PS2_AUDIO_STRETCH=1` to opt into adaptive playback throughout the game.

The Windows launchers keep logs in `local/player-profile/logs/`. With geometry interpolation enabled, look for `[menu-time]` during slow sections. Each summary reports peak game processing time, time spent submitting frames, rendering time including presentation, and the lowest audio reserve. Processing and rendering can overlap.

## Verification

The default CMake configuration builds an interpreter and the regression tests without a disc. Run from the repository root in a shell with the compiler and build tools on PATH.

```sh
cmake -S player -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
```

To keep the player closed, add `-E '^launch$'` to the CTest command. The remaining tests cover arithmetic, memory transfers, ISO parsing, program loading, vector timing and dispatch, controls, menus, presentation, world geometry, save recovery and packaging. The launch test starts the executable to check invalid disc handling. To check a real disc without opening a game window, run `CTTR.exe --check-iso --disc "D:\Games\CTTR.iso"`. Use `--prepare-cache` in place of `--check-iso` to populate the track cache.

Startup validates the US boot executable. The Windows build’s optional `-Verify` checks the entire image against the tested US 1.00 SHA-256 digest.

```text
096F5BF395C18B2A7D0B132CED56A14AD791299A4FF929EC871E81C5DB67AC12
```
