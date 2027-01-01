# CTTR Reimagined

The [Tauri 2](https://v2.tauri.app/start/prerequisites/) desktop app shares one Rust backend and a framework-free webview interface across Windows x64, Linux x64 and macOS on Intel and Apple silicon. The launcher version lives in [Cargo.toml](src-tauri/Cargo.toml). The player version comes from [CMake](../player/CMakeLists.txt).

## Play

Open the launcher and choose **Install**. Select your own US SLUS-21191 disc image when prompted. The player validates the disc locally. Keep the ISO available for future launches. Windows prepares an accelerated player on first use. Linux and macOS use the experimental interpreter. Online and LAN rooms are Windows-only. See the [player controls](../docs/CONTROLS.md) and [save locations](../docs/SAVES.md).

While CTTR is private, repository members can install [GitHub CLI](https://cli.github.com/) and run `gh auth login --hostname github.com`. Restart the launcher after installing the CLI. The app first tries the public release URL. On a 404 it uses `gh api` to read only CTTR release metadata and assets. It never asks for a password or embeds a GitHub token. The public route works without the CLI when the repo opens.

For offline setup, put the signed `channel.json` and the matching CTTR-game package together, then use **Settings → Import files** and **Install**. Include the matching launcher package to update the launcher offline. The ISO and saves stay outside the installation. Installed players can run offline.

On startup and every 15 minutes while idle the app checks for both kinds of updates. **Settings → Check now** scans manually. Automatic updates are on by default and can restart the launcher. Disable them to choose when to apply available updates. Pause and resume during a transfer. HTTP downloads can resume after interruption when the host supports ranges. Private CLI transfers restart after an interruption. **Verify files** compares each installed file to its local installation checksum. **Reinstall** stages a fresh copy. Profile linking is planned.

## Build and test

Install Node 24, stable Rust and the [Tauri system prerequisites](https://v2.tauri.app/start/prerequisites/). For the player follow [Building CTTR](../docs/BUILDING.md). Run from this directory. Use `$env:CARGO_TARGET_DIR = "$PWD/../build/launcher"` in PowerShell or `export CARGO_TARGET_DIR="$PWD/../build/launcher"` on Unix.

```sh
npm ci
npm test
cargo test --locked --manifest-path src-tauri/Cargo.toml
npm run dev
npm run build -- --ci --bundles nsis
```

Substitute `app` on macOS and `appimage` on Linux. Use a writable AppImage location for self-updates. After a player build run `node scripts/collect.mjs`. Set `CTTR_TEST_PACKAGE` to an absolute path to the native player archive and optionally set `CTTR_TEST_ISO` to a local disc. Run `cargo test --locked --manifest-path src-tauri/Cargo.toml packaged_player -- --ignored` to exercise installation, verification and repair in a disposable directory.

The [native workflow](../.github/workflows/launcher-build.yml) builds and tests all four combinations. Release signing authenticates updates. Windows publisher signing and Apple notarization are separate and have not been configured.

The approved final brand pack supplies all app icons, the crest and favicons. Trackside uses the 17 approved, finished WebP headers and one thumbnail. Keep originals, raw captures and all private data out of builds. See [font and icon licenses](ui/assets/NOTICE.txt) and the [project license](../LICENSE).
