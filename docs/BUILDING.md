# Building CTTR

[Overview](../README.md) · [Controls](CONTROLS.md) · [Saves](SAVES.md) · [Performance tests](PERFORMANCE.md)

## Build with GitHub Actions

The [CTTR Reimagined launcher](../launcher/README.md) has its own native builds and a signed [update channel](https://github.com/Jeffreeyy/CTTR/releases/tag/launcher-channel). Publishing a stable game or launcher release rebuilds the downloads and deploys the [download page](https://jeffreeyy.github.io/CTTR/) to GitHub Pages. The Windows-only workflow below is still available for standalone player builds.

| GitHub Actions workflow | What it does |
| --- | --- |
| [Launcher · Build packages](../.github/workflows/launcher-build.yml) | Build and test the four launcher and player pairs without publishing. |
| [Launcher · Publish downloads and site](../.github/workflows/launcher-release.yml) | Publish signed updates, verify downloads, deploy the site and run desktop update tests for launcher releases. |
| [Launcher · Test self-update](../.github/workflows/launcher-self-update.yml) | Start and monitor desktop tests. Retry only confirmed hosted runner shortages. |
| [Build · Run native jobs](../.github/workflows/build-platforms.yml) | Internal builds for the launcher, player and release workflows. |
| [Launcher · Run release jobs](../.github/workflows/launcher-publication.yml) | Internal release validation, builds, signing, publication, deployment and update checks. |
| [Actions · Recover unassigned controllers](../.github/workflows/runner-recovery.yml) | Check whether a workflow failed before GitHub assigned a runner to its controller. |
| [Launcher · Run platform tests](../.github/workflows/launcher-platform-tests.yml) | Internal workflow started by GitHub Actions to install the public update and verify each restart. |
| [Player · Build Windows package](../.github/workflows/release.yml) | Produce a standalone Windows ZIP. |
| [Player · Test Linux and macOS](../.github/workflows/player.yml) | Test and archive the standalone interpreter builds. |

### When GitHub has no runners

Start the usual build, test or release workflow. Its Ubuntu controller links to the individual jobs and waits for the final outcome. The Actions bot runs the jobs so it can retry a confirmed [hosted runner shortage](../launcher/README.md#hosted-runner-retries) without starting the entire workflow again. The original build run still contains the downloadable packages. Use that run ID to reuse a package build.

A separate Windows workflow can retry an unassigned controller twice. It reads only GitHub metadata and runs the recovery script from the default branch. GitHub may send a failure notification before this fallback starts. If both runner pools are unavailable, check the run in Actions when capacity returns.

### Standalone Windows build

Open **Actions → Player · Build Windows package → Run workflow** on the default branch. The Windows workflow has two source choices.

| Source | Result |
| --- | --- |
| Latest published release | Uses the tag of GitHub's latest stable release. If there is no published release, it selects the highest stable `vX.Y.Z` tag. |
| Selected branch or tag | Builds the commit selected in the Run workflow menu, including unreleased changes. |

Leave **Windows runner** on `windows-2025` for normal builds. The automatic retries keep the selected image. You can also start a separate build with `windows-2022`. Both images use the same pinned compiler, build command and tests.

The runner checks out the source, builds in Release mode, runs CTest, checks the installed program and uploads a single ZIP under **Artifacts**. The summary shows its SHA-256 digest. The build job has read-only repository access. It never tags commits, publishes releases or uploads a local profile. No game files or additional secrets are needed.

The portable Windows edition starts with `v0.1.6`. For `v0.1.5`, the build applies the built-in relay change to a working copy of the tagged interpreter and produces a filename ending in `-interpreter.zip`.

To prepare a new release, set the version in `player/CMakeLists.txt`, push the commit and run **Selected branch or tag**. Verify the run's commit, ZIP contents and SHA-256 digest. Tag that exact commit as `vX.Y.Z` and attach the tested ZIP and `SHA256SUMS.txt` to the GitHub release. See [GitHub's workflow guide](https://docs.github.com/en/actions/how-tos/manage-workflow-runs/manually-run-a-workflow) for manual dispatch requirements.

## Portable Windows package

Install Python 3.10+, CMake 3.24+ and Ninja. From a Windows x64 checkout, run the same command as the Action.

```powershell
./build-player.ps1
```

The script downloads and verifies the pinned LLVM-MinGW compiler under `build/tools/`. CMake downloads SDL and shaderc on first use. Both the build and offline setup use Windows `tar.exe`. To reduce memory use, add `-Jobs 4`. The optional `-NoLaunch` switch skips checks that start the player. Run the full command before a release.

| Output | Purpose |
| --- | --- |
| `out/CTTR-vX.Y.Z-windows-x64.zip` | Public Windows package |
| `out/CTTR/` | Extracted portable player for local use |
| `build/portable/` | CMake, dependencies, test binaries and compiler output |
| `local/` | Personal settings and source launcher profile |

The portable package contains five files. Keep `CTTR.exe`, `shaderc_shared.dll`, `optimizer.pak`, `PLAY.txt` and `LICENSES.txt` together. The interpreter and private builds omit `optimizer.pak`. All three Windows builds include the default online server address in the executable. See [custom servers](MULTIPLAYER.md#online) for runtime overrides.

Packaging uses a fresh temporary install and a list of allowed files. Rebuilding an existing player folder removes the obsolete `lobby.txt`. Save any custom address before upgrading. Other files you added beside a local executable stay local. Only share the generated public ZIP.

Select your own US disc (SLUS-21191) on first launch. The player expands the kit into a temporary directory, translates CPU and vector programs from the disc, checks the executable and removes the setup tools. No compiler installation, administrator access or internet connection is needed on the player's PC. The cache under `%LOCALAPPDATA%\CTTR\Accelerated\<build ID>` is private. A changed build gets its own cache.

To prepare without playing or to diagnose a setup problem, run these separately. The setup log is `build.log` under the cache directory.

```powershell
./out/CTTR/CTTR.exe --optimize --disc "D:\Games\CTTR.iso"
./out/CTTR/CTTR.exe --check-iso --disc "D:\Games\CTTR.iso"
```

A headless replay reuses an existing cache and otherwise runs the interpreter. Use `--interpreter` to force this slower mode. ISO checks and `--prepare-cache` for track data never start compilation.

## Other Windows builds

| Command | Result |
| --- | --- |
| `./build-player.ps1 -Generic` | Interpreter folder under `out/interpreter/` and a public interpreter ZIP |
| `./build-player.ps1 -Private -Verify` | Accelerated player under `out/private/` using `ISO/Crash Tag Team Racing (USA).iso` |
| `./build-player.ps1 -Iso "D:\Games\CTTR.iso"` | Private build using another path |

Private builds read your ISO at build time and never create a release ZIP. Keep the executable, generated code and recordings private. The optional `-Verify` checks the entire tested US 1.00 image against SHA-256 `096F5BF395C18B2A7D0B132CED56A14AD791299A4FF929EC871E81C5DB67AC12`. Normal startup checks the boot executable.

### Source launcher

```powershell
& ".\Play CTTR.cmd"
& ".\Play CTTR.cmd" -Enhanced -Resolution 1920x1080 -Api vulkan
& ".\Play CTTR.cmd" -Private -Enhanced -Iso "D:\Games\CTTR.iso"
```

The launcher defaults to the portable player with standard graphics. `-Enhanced` loads [the enhanced preset](../native/gpu.psd1). `-Private` selects the local accelerated build. The launcher keeps existing saves in `local/player-profile/`, controls in `local/controls/` and shared settings in `local/preferences.txt`.

The former Enhanced shortcut and experimental graphics presets have been retired. Use `-Enhanced` with optional overrides such as `-HudPercent 85`. To keep custom settings, copy `native/gpu.psd1` to a personal file and pass it with `-GraphicsFile` instead of `-Enhanced`.

## Direct launches

Open the executable and choose your disc. On Linux, drop the ISO on the selection window. You can also pass the ISO as the first argument or put `CTTR.iso` beside the executable or app bundle. Use `--choose` to replace the saved path.

| Platform | Default profile | Graphics |
| --- | --- | --- |
| Windows x64 | `%APPDATA%\CTTR\Player` | Direct3D 12 or Vulkan |
| Linux x64 | `$XDG_DATA_HOME/CTTR/Player` or `~/.local/share/CTTR/Player` | Vulkan |
| macOS | `~/Library/Application Support/CTTR/Player` | Metal via wgpu-native |

Use `CTTR_USER_DIR` to override the direct launch profile. Windows and Linux x64 hardware builds target SSE4.1. Set `PS2_GS_API=vulkan` on Windows to select Vulkan or `PS2_GS=software` to try the software renderer.

## Linux and macOS

When modifying the window host, build with the SDL X11 backend enabled on Linux. Its system window header defines a `Status` macro that conflicts with the lobby type. Keep the macro local to the system headers.

Run **Player · Test Linux and macOS** in Actions to download the tested interpreter archives from the run's **Artifacts** section. On macOS, enable Objective-C and Objective-C++ before configuring SDL. Keep the Objective-C++ standard on the player target so SDL's Objective-C sources compile with their own flags.

Use Clang or AppleClang with C++20 support, Python 3.10+, CMake 3.24+ and Ninja. See the [native checks](../.github/workflows/player.yml) for Linux development packages. Run `python3 player/package.py --generic` to test and package the interpreter under `out/`. The macOS application is unsigned. Both systems still need native playtesting.

For local dependency archives, `player/package.py` accepts `--sdl` with an SDL 2.32.10 source tree, `--shaderc` with Silk.NET.Shaderc.Native 2.23.0 on Windows or Linux, and `--wgpu` with wgpu-native v29.0.1.1 on macOS. The Windows script also looks in `build/tools/` for `SDL2-2.32.10/` and `shaderc.zip`.

## Verification and cleanup

Run `ctest --test-dir build/portable --output-on-failure` to repeat Windows unit tests. Use the full build command for installed package and setup checks. [Performance tests](PERFORMANCE.md) use a separate generated profile. The [multiplayer guide](MULTIPLAYER.md) covers local server checks.

On Windows, the `match_surface` test starts a hidden SDL player and attaches two successive match surfaces. It checks Win32 parentage, client size after a resize, visibility during loading and host controls, and survival of the original window after each match. Keep the player linked with the pinned static SDL version and repeat the keyboard and mouse focus checks when updating SDL.

Close running builds before clearing generated files. `build/` holds replaceable intermediates and downloaded tools. `out/` holds final packages and players. Preserve any personal files you added to those folders. Keep `ISO/`, `local/`, `saves/` and the per-user profile when rebuilding or upgrading.
