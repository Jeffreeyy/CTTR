# CTTR · Crash Tag Team Racing

**CTTR is an unofficial, standalone desktop player for the US PlayStation 2 edition of *Crash Tag Team Racing*.** Explore the park on foot, jump into a race, and take over the turret with a mouse or controller. The player runs the original game from your own disc image and adds PC controls, widescreen rendering, and an in-game settings menu.

[Download for Windows](https://github.com/Jeffreeyy/CTTR/releases/latest) · [Build from source](docs/BUILDING.md) · [Controls](docs/CONTROLS.md) · [Saves](docs/SAVES.md) · [Roadmap](#roadmap)

## Getting started

You need a **US PS2 ISO (SLUS-21191)** made from your own copy of the game. Keep the ISO available while playing. CTTR reads assets from it throughout the game. Other regions and modified boot executables are unsupported.

1. Download the **Windows x64 interpreter ZIP** from the [release page](https://github.com/Jeffreeyy/CTTR/releases/latest) and extract the entire folder.
2. Open **CTTR.exe** and select your ISO. The player remembers the path. To change it later, run `CTTR.exe --choose`.
3. Give the first launch a moment to build the track cache. During play, open **Settings** from the pause screen. **F1** and **Guide** also open the pause screen with shortcuts.

The Windows build targets x64 CPUs with SSE4.1 and uses Direct3D 12 by default. Vulkan is also available. Linux and macOS are experimental source builds that still need native playtesting.

> **Looking for better performance?** The downloadable build interprets the game as it runs. The [accelerated build](docs/BUILDING.md#accelerated-windows-build) translates code from your ISO on your own machine. Both builds need the disc image. Keep the accelerated executable and generated files private.

## What’s in 0.1.3

- **Pause menu.** Settings now uses the game’s own menu and navigation sounds. Choose Graphics, Display, Audio, Accessibility, or Input. Under Input, you can rebind keys, mouse buttons, and controller buttons.
- **Input prompts.** Supported prompts switch automatically as you move between keyboard, mouse, and controller. The interaction marker above a vendor shows your current binding.
- **Outfit vendor.** If you already own the Classic Crash outfit and the vendor still offers it, the conversation can now finish without charging you again. The minimap and counters return after the cutscene, even if you skip it.

## Player features

- **Display and graphics.** The camera, menus, HUD and scene fades follow the window size. Videos fill the window with a proportional crop. Direct3D 12 and Vulkan support adjustable HUD size, texture filtering, lighting and shadows. Choose a 60 FPS presentation target or uncapped interpolation. The game and audio clocks keep their original pace.
- **PC inputs.** Separate bindings for platforming and racing, mouse camera control on foot, direct turret aiming, and controller tuning. Prompts follow the last active device and reflect remapped controls on supported screens.
- **Saves.** In-game saves use a virtual memory card. **F5** creates a quick save and **F8** loads the newest one. Back up your profile before updating.

| Action | On foot | Behind the wheel |
| --- | --- | --- |
| Move or drive | W A S D | W / S for throttle and brake, A / D to steer |
| Look or aim | Move the mouse | Move the mouse as gunner |
| Jump or clash | Space | Space or right click |
| Attack | Left click to spin | Left click to fire |
| Interact | E | E to swap roles |

Use **Esc** for Start or pause, **F3** to release the mouse, and **Settings → Input** to edit either keyboard layout or remap a controller. See the [full control guide](docs/CONTROLS.md) for camera settings, controller profiles, and menu navigation.

### Where are my saves?

Opening the Windows executable directly stores `cttr.ps2`, quick saves, and settings under `%APPDATA%\CTTR\Player`. The two Windows launchers in a source checkout share a separate card in `local/player-profile/`. Close the player before copying a card. See [moving progress and using save slots](docs/SAVES.md).

## Roadmap

These are development goals. Timing and implementation may change as testing progresses.

- [ ] **Full mouse and keyboard support.** Make every menu, minigame, and tutorial usable without a controller. Finish remaining click targets and prompts embedded in artwork.
- [ ] **Multiplayer.** Test local split-screen end to end, improve player and controller assignment, and investigate online play. Online multiplayer is unavailable in 0.1.3.
- [ ] **Performance and compatibility.** Reduce frame-time spikes and check graphics, audio, and save behavior across more tracks and park activities.
- [ ] **Linux and macOS.** Verify installation, input, and gameplay on real hardware before offering downloads for those platforms.

Found a problem? [Open an issue](https://github.com/Jeffreeyy/CTTR/issues) with your build type, OS, CPU, GPU, graphics API, and the steps to reproduce it. Please leave game files, saves, and private builds out of reports.

## How it works

CTTR’s [execution core](recomp/) translates and interprets the game’s CPU and vector instructions. Both modes use the same registers, memory operations and vector timing. The [desktop player](player/) reads your ISO, connects the core to the device implementations and loads the [graphics and input extensions](native/). Building and playing require no separate recompiler, emulator installation or submodule.

The player retains adapted host and device code from PS2 Native Recomp and uses the graphics subset of [PCSX2](https://github.com/PCSX2/pcsx2). See the [source credits](player/ORIGINS.md), [notices](player/NOTICE.txt) and [GNU GPL](LICENSE) for details and third-party terms.

This fan project is unaffiliated with the game’s publishers and rights holders. The release includes no game, BIOS, disc image, or extracted assets.
