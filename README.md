<p align="center">
  <a href="https://jeffreeyy.github.io/CTTR/"><img src="launcher/ui/assets/crest.webp" width="360" alt="CTTR Reimagined"></a>
</p>

<p align="center">
  Play <em>Crash Tag Team Racing</em> on your desktop using your own US PlayStation 2 disc image.<br>
  One launcher installs the player and keeps both up to date.
</p>

<h3 align="center"><a href="https://jeffreeyy.github.io/CTTR/">Download the launcher</a></h3>

<p align="center">
  <a href="https://github.com/Jeffreeyy/CTTR/releases/tag/launcher-channel">All downloads</a> ·
  <a href="docs/CONTROLS.md">Controls</a> ·
  <a href="docs/MULTIPLAYER.md">Multiplayer</a> ·
  <a href="docs/SAVES.md">Saves</a> ·
  <a href="docs/BUILDING.md">Build from source</a>
</p>

<p align="center">
  <img src="launcher/ui/assets/tracks/grid.webp" width="32%" alt="Pirates of the Carburetor">
  <img src="launcher/ui/assets/tracks/ice.webp" width="32%" alt="Tire and Ice">
  <img src="launcher/ui/assets/tracks/pyramid.webp" width="32%" alt="Pyramid Pass">
</p>

## Get on the grid

1. **[Download CTTR Reimagined](https://jeffreeyy.github.io/CTTR/)** for your computer. The download page includes an install guide and links for every platform.
2. Open the launcher and choose **Install** to download the player. Select your own **US PS2 ISO (SLUS-21191)** when prompted. Keep the image on your computer. The player reads it locally each time you play.
3. Choose **Play**. On Windows and Linux, allow a few minutes for the first launch to prepare the accelerated player offline. Later launches reuse that cache.

| Platform | Install | Player |
| --- | --- | --- |
| Windows x64 | Run the installer. Your CPU needs SSE4.1. | Accelerated, with Direct3D 12 or Vulkan. Supports online and LAN rooms. |
| macOS · Apple silicon or Intel | Extract the matching archive and move the app to Applications. | Experimental interpreter with Metal. The app is ad hoc signed and unnotarized. |
| Linux x64 | Make the AppImage executable in a writable folder. Requires FUSE 2 support. | Vulkan and SSE4.1. Install Python 3.10+ and Clang with C++ development files for [offline acceleration](docs/BUILDING.md#linux-and-macos). |

The launcher checks for signed **launcher and player updates** on startup and every 15 minutes while idle. Use **Settings → Check now** to check manually. No GitHub account is required. See [offline installation, verification and repair](launcher/README.md#play) or get the [standalone Windows and Linux players](https://github.com/Jeffreeyy/CTTR/releases/latest).

## Play together on Windows

<img align="right" src="launcher/ui/assets/duel.webp" width="30%" alt="Two drivers competing in CTTR">

Get **2–8 players** on the same Windows release. Open **Multiplayer → Online / LAN** from the main menu or **Pause → Multiplayer** in game. Host a room or join with its eight-digit code.

The host picks **Race**, **Grand Prix**, **Battle Arena** or **Stunt Arena**. Choose a driver and car, then **Ready up**. Switch roles with your teammate or aim with the mouse as gunner. Return to the lobby for a rematch without sharing a new code.

[Room setup and custom servers](docs/MULTIPLAYER.md) · [Race rendering and results](docs/RACE-RENDERING.md)

## Keyboard and mouse

| Action | On foot | In a race |
| --- | --- | --- |
| Move | W A S D | W / S for throttle and brake, A / D to steer |
| Look or aim | Mouse | Mouse as gunner |
| Jump or clash | Space | Space or right click |
| Attack | Left click to spin | Left click to fire |
| Interact | E | E to swap roles |

**Esc** pauses, **F1** opens settings shortcuts and **F3** releases the pointer. **F5** makes a quick save and **F8** loads the newest one. Back up your [save profile](docs/SAVES.md) before updating. See the [complete controls](docs/CONTROLS.md) and [performance guide](docs/PERFORMANCE.md).

## Build and contribute

The [execution core](recomp/) translates and interprets CPU and vector instructions. The [desktop player](player/) connects it to the disc, renderer and [native extensions](native/). The [launcher and download site](launcher/) share branding and release information. The [lobby](lobby/) handles online rooms.

- Follow the [build guide](docs/BUILDING.md) to build the player without an ISO. On Windows, `./build-player.ps1` writes the portable release to `out/`. Use [Play CTTR.cmd](Play%20CTTR.cmd) to run from source.
- See [launcher development and publishing](launcher/README.md) for native builds, the signed update channel and GitHub Pages. Read the [project guidelines](AGENTS.md) before contributing.
- [Report a gameplay issue](https://github.com/Jeffreeyy/CTTR/issues) with your version, OS, CPU, GPU, renderer and steps to reproduce it. Report [security issues privately](SECURITY.md). Keep disc data, saves, private builds and caches out of reports.

## Credits and licensing

CTTR Reimagined is an unofficial fan project, unaffiliated with the original publishers or rights holders. You supply the game. Downloads include no disc image, BIOS or extracted game executable.

[Licensing guide](LICENSING.md) · [GNU GPL](LICENSE) · [Player origins](player/ORIGINS.md) · [Player notices](player/NOTICE.txt) · [Font and icon credits](launcher/ui/assets/NOTICE.txt)
