# CTTR

CTTR is an unofficial desktop player for the US PlayStation 2 edition of *Crash Tag Team Racing*. It reads the game from your own **SLUS-21191 ISO**. Keep the ISO available while playing.

[Windows releases](https://github.com/Jeffreeyy/CTTR/releases/latest) · [Build guide](docs/BUILDING.md) · [Controls](docs/CONTROLS.md) · [Multiplayer](docs/MULTIPLAYER.md) · [Saves](docs/SAVES.md) · [Performance](docs/PERFORMANCE.md)

## CTTR Reimagined launcher

[Download the launcher](https://github.com/Jeffreeyy/CTTR/releases/tag/launcher-channel) to install the player, check for signed updates and validate your own US ISO. Windows x64, Linux x64 and macOS on Apple silicon and Intel share the same interface. See [launcher setup and builds](launcher/README.md) for private downloads, offline use and platform limitations. The existing source shortcut and direct player builds remain available.

## Play on Windows

1. Download the Windows x64 ZIP and extract the whole `CTTR` folder. Choose the portable edition when available. Older releases marked `interpreter` may run slowly.
2. Open **CTTR.exe** and select your ISO. The portable edition uses `optimizer.pak` to prepare a faster player offline. Keep the setup window open for the first few minutes. Later launches reuse the private cache.
3. Press **Esc** to pause or **F1** to open the settings shortcuts. Use `CTTR.exe --choose` to change the disc.

Windows requires an x64 CPU with SSE4.1. The default renderer uses Direct3D 12. Vulkan is also available. Linux and macOS builds are experimental.

| Action | On foot | In a race |
| --- | --- | --- |
| Move | W A S D | W / S for throttle and brake, A / D to steer |
| Look or aim | Mouse | Mouse as gunner, including Battle Arena and online play |
| Jump or clash | Space | Space or right click |
| Attack | Left click to spin | Left click to fire |
| Interact | E | E to swap roles |

**F3** releases the pointer. **F5** makes a quick save and **F8** loads the newest one. Direct Windows launches use `%APPDATA%\CTTR\Player`. The source launcher uses `local/player-profile/`. Back up your profile before updating.

## The Multiplayer Update

Play online or over LAN with two to eight people using the same Windows release on every PC. Open **Multiplayer → Online / LAN** from the main menu or **Pause → Multiplayer** during play. Set your nickname and host or join with an eight-digit room code.

Only the host can choose **Race**, **Grand Prix**, **Battle Arena** or **Stunt Arena** under **Game mode**. Open your driver and car row for **Character Select**, confirm your picks and select **Ready up**. Changing the mode clears everyone's ready marks and keeps their picks. After the match, ready up again for a rematch in the same room. See [multiplayer](docs/MULTIPLAYER.md) for rules, controls and custom servers.

The lobby, match and standings share one window. Only the host can cancel loading or end a match for the room. If a guest leaves, everyone else can keep playing. Gunner mouse aim works online, including vertical movement for ground targets.

In **Race**, the flyover runs automatically. The results show the whole field, including computer drivers and guests whose cars the computer took over. Choose **Return to lobby** when you're done. See the [race rendering and results report](docs/RACE-RENDERING.md) for the widescreen, boost, visibility and motion changes.

## Build a release

In GitHub, open **Actions → Build Windows release → Run workflow**. Choose the latest published release or the selected branch or tag. Download the ZIP from the run's **Artifacts**. The workflow never publishes a release.

For a local Windows build, run `./build-player.ps1`. The tested portable ZIP and playable `CTTR` folder appear under `out/`. The build needs no ISO. See [Building CTTR](docs/BUILDING.md) for prerequisites, test commands and private builds.

## Project

The [execution core](recomp/) translates and interprets the game's CPU and vector instructions. The [desktop player](player/) connects it to the ISO, renderer and [graphics and input extensions](native/). The optional [lobby](lobby/) handles online rooms. Contributor instructions are in [AGENTS.md](AGENTS.md).

[Report a problem](https://github.com/Jeffreeyy/CTTR/issues) with the build version, OS, CPU, GPU, renderer and steps to reproduce it. Keep game data, saves, private builds and caches out of reports.

This fan project is unaffiliated with the game's publishers and rights holders. It includes no game, BIOS or extracted game assets. See the [credits](player/ORIGINS.md), [notices](player/NOTICE.txt) and [GNU GPL](LICENSE).
