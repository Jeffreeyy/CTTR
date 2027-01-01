# CTTR contributor instructions

## Before changing anything

- Always read this file, [README.md](README.md) and [docs/BUILDING.md](docs/BUILDING.md). Check `git status --short` and review any existing changes in the files you touch.
- Read the applicable guides before editing a feature. Use [controls](docs/CONTROLS.md) for input and UI, [saves](docs/SAVES.md) for profiles, [multiplayer](docs/MULTIPLAYER.md) for the lobby and races, and [performance](docs/PERFORMANCE.md) for rendering and timing. For packaging, also read [PLAY.txt](player/PLAY.txt), [origins](player/ORIGINS.md) and [notices](player/NOTICE.txt).
- Respect local work. Keep the player's ISO, profiles, saves, controls, private builds and credentials intact. Treat `ISO/`, `local/` and `saves/` as private. Use disposable profiles in `build/` for automated runs.

## With every change

- For the [desktop launcher](launcher/README.md), keep its independent version in `launcher/src-tauri/Cargo.toml`. Only the approved finished Trackside headers and update thumbnail under `launcher/ui/assets/` are cleared for inclusion. Keep all raw captures and signing keys private.

- Always update the affected documentation in the same change. Keep commands, paths, defaults, controls and limitations accurate. Check the README, relevant guides, packaged quick start and these instructions. For an internal change with no visible behavior change, update the relevant testing or maintenance guidance.
- Keep generated files in `build/` and finished players in `out/`. Maintain a single release version in `player/CMakeLists.txt`. Use the same build command locally and in Actions.
- Only package declared runtime files and required notices. Never distribute disc-derived code, caches, captures, profiles, test tools or local credentials. A Windows release must build from a clean checkout without an ISO.
- Keep the default Windows relay in the executable. Use `CTTR_LOBBY_URL` for runtime overrides. Check that packaging and deployment keep server configuration files out of player folders and archives.
- Run the applicable automated tests and check the documented commands and links. For packaging changes, build the release, check the archive contents and exercise offline setup with an isolated profile when a local disc is available. Report what passed, what remains unverified and any behavior changes.
- On Linux, test the embedded optimizer and Vulkan with `bash player/tests/unix_package.sh` in a clean checkout. For both portable players, use the [private gameplay check](docs/BUILDING.md#verification-and-cleanup) with a local disc. Keep captures and compiled players out of Actions and releases.
- Do not publish a release, push source or deploy the lobby without the user's authorization.
