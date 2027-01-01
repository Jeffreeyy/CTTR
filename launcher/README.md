# CTTR Reimagined

The [Tauri 2](https://v2.tauri.app/start/prerequisites/) desktop app shares one Rust backend and a framework-free webview interface across Windows x64, Linux x64 and macOS on Intel and Apple silicon. The launcher version lives in [Cargo.toml](src-tauri/Cargo.toml). The player version comes from [CMake](../player/CMakeLists.txt).

## Play

Start at the [download page](https://jeffreeyy.github.io/CTTR/) or [browse all packages](https://github.com/Jeffreeyy/CTTR/releases/tag/launcher-channel). Run the Windows setup program, extract the Mac app into Applications or mark the Linux AppImage executable. To view a saved copy of the page, extract the [site ZIP](https://github.com/Jeffreeyy/CTTR/releases/download/launcher-channel/download-page.zip) and open `index.html`.

Open the launcher and choose **Install**. Select your own US SLUS-21191 disc image when prompted. The player validates the disc locally. Keep the ISO available for future launches. Windows and Linux prepare an accelerated player on first use. On Linux, install Python 3.10+ and Clang with C++ development files before choosing **Play**. See [Linux setup and fallback](../docs/BUILDING.md#linux-and-macos). macOS uses the experimental interpreter. Online and LAN rooms are Windows-only. See the [player controls](../docs/CONTROLS.md) and [save locations](../docs/SAVES.md).

Public downloads and automatic updates work without a GitHub account or CLI. The launcher checks the signed [update list](https://github.com/Jeffreeyy/CTTR/releases/download/launcher-channel/channel.json) and verifies downloaded packages before installation. If the public URL returns a 404, the launcher can also use an existing GitHub CLI login to read CTTR release metadata and assets for private testing.

For offline setup, put the signed `channel.json` and the matching CTTR-game package together, then use **Settings → Import files** and **Install**. Include the matching launcher package to update the launcher offline. The ISO and saves stay outside the installation. Installed players can run offline.

On startup and every 15 minutes while idle the app checks for both kinds of updates. **Settings → Check now** scans manually. Automatic updates are on by default and can restart the launcher. Disable them to choose when to apply available updates. Pause and resume during a transfer. HTTP downloads can resume after interruption when the host supports ranges. Private CLI transfers restart after an interruption. **Verify files** compares each installed file to its local installation checksum. **Reinstall** stages a fresh copy. Profile linking is planned.

## Build and test

Install Node 24, stable Rust and the [Tauri system prerequisites](https://v2.tauri.app/start/prerequisites/). For the player follow [Building CTTR](../docs/BUILDING.md). Run from this directory. Cargo writes to `../build/launcher` unless you override `CARGO_TARGET_DIR`.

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

## Release a launcher or player update

1. Change the relevant version, update [release highlights](notes.json) and test. Each game entry has a title, a one-line summary and three pairs of headings and details. Keep player and launcher versions increasing independently.
2. Publish a stable GitHub release from that commit with the tag `launcher-vX.Y.Z` for the launcher or `vX.Y.Z` for the player. A combined update only needs one release event. The [distribution workflow](../.github/workflows/launcher-release.yml) runs for both. You can also run **Launcher · Publish downloads and site** from main. Supply a successful **Launcher · Build packages** run ID to reuse tested packages of the same versions. Leave it empty to build all targets.
3. Check **Launcher downloads**. The workflow signs the launcher packages with their version and signs a combined update list covering both products, file sizes and SHA-256 digests. It verifies all eight uploaded files before replacing the list. The rolling prerelease does not change GitHub's latest stable release. Use the source link in its notes for the exact build revision.

The private signing key is stored in the repository secret `CTTR_LAUNCHER_SIGNING_KEY`. The corresponding public key is in [tauri.conf.json](src-tauri/tauri.conf.json). Keep a secure backup of the original key outside Git. Existing installations trust that public key. Changing it without a transition release prevents them from updating automatically.

For a local signed test, set `TAURI_SIGNING_PRIVATE_KEY_PATH` to the original key and run `node scripts/sign.mjs --local` after collection. Point `CTTR_TEST_CHANNEL` at the absolute path to `out/launcher/packages/channel.json` and run `cargo test --locked --manifest-path src-tauri/Cargo.toml signed_channel -- --ignored`. Unset `CTTR_TEST_CHANNEL` to test the live release instead. Both paths verify the installer and install the matching player under a temporary directory.

To exercise an upgrade, set `CTTR_TEST_PREVIOUS_PACKAGE` to a previous native player archive and `CTTR_TEST_PREVIOUS_VERSION` to its version without the leading `v`. The same test installs that version first, checks that the launcher detects the update, then installs and verifies the new player. Set `CTTR_TEST_ALL_TARGETS=1` to verify every launcher installer signature from one machine. This downloads all launcher packages when testing the live channel.

After publication, `node scripts/verify-public.mjs` fetches the signed list anonymously and compares it byte for byte with the one just built. It streams all eight downloads through SHA-256 and checks their sizes. The check retries while GitHub propagates the new assets. Pages deployment waits for it to pass.

## Test a full self-update

**Launcher · Publish downloads and site** automatically runs the same desktop jobs as [Launcher · Test self-update](https://github.com/Jeffreeyy/CTTR/actions/workflows/launcher-self-update.yml) after verifying public downloads. Tests start alongside the GitHub Pages deployment. They run for launcher releases, manual publishes and combined releases, including a player tag that changes the launcher version. A player-only tag skips the desktop tests when the previous channel confirms the launcher version is unchanged. If that check is inconclusive, all four tests run.

Each runner checks the signed list against the exact release digest and version before installing. Each fresh GitHub-hosted desktop builds a test copy labeled v0.0.1. The workflow changes only the version in the runner's checkout. It starts the app once with automatic updates enabled and lets it download the signed public release. No signing secret or release write access is needed.

### Hosted runner retries

[Player builds, launcher packages, releases and desktop tests](../docs/BUILDING.md#build-with-github-actions) share a [controller](scripts/monitor-actions.mjs). It uses the built-in Actions token to dispatch the jobs as the Actions bot and check GitHub's runner annotations. Native builds and tests have read-only repository access. Only the distribution job receives the signing secret. The parent stays open until the results are final and links to the jobs in its summary.

If GitHub assigns no runner, runs no steps and reports a hosted capacity failure, the controller retries **only that job** after 30 seconds, then after 90 seconds if needed. Each job gets two retries, including validation, signing and deployment. GitHub must finish the current attempt before a job can be retried. The retry uses the same source, launcher version and signed list. Since [GitHub also reruns dependent jobs](https://docs.github.com/en/rest/actions/workflow-runs#re-run-a-job-from-a-workflow-run), the controller blocks a retry if a downstream release job already ran. A manual cancellation, a capacity notice alone or an error after a runner starts does not qualify.

The bot's attempts are visible in Actions. A recovered shortage leaves the parent green. A failed job or exhausted retry budget fails the parent and leaves published downloads live. [GitHub Actions notifications](https://docs.github.com/en/actions/concepts/workflows-and-actions/notifications-for-workflow-runs) follow your account preferences. For failure alerts only, select **Only notify for failed workflows** under [Settings → Notifications → Actions](https://github.com/settings/notifications). No issue is opened.

Run `npm test` to check the retry policy locally. The tests simulate capacity failures, cancellations, exhausted retries and a delayed GitHub status update without dispatching real jobs.

To recheck the full handoff, run **Launcher · Publish downloads and site** on **main**, leave the build ID empty and select **Test the existing public downloads and self-update without publishing**. This mode expects the versions on main to match the live release and skips signing, uploads and Pages. To test only the desktop updates against the current channel, run **Launcher · Test self-update** on **main**.

The test waits for the original process to exit and a different process to keep a visible launcher window open for at least 15 seconds. It checks that the installed executable changed, verifies the Windows product version or Mac bundle version and signature, and compares the Linux AppImage with the public package digest. Linux uses an Xvfb desktop. The run summary records both process IDs and both SHA-256 digests so you can compare the original and updated executables. The runner is disposable. Do not run this installation test on a personal desktop.

## Static page

Run `npm run site` and open `../out/launcher/site/index.html`. The generator reads both versions and the prepared channel, copying only the site files and required branding. Without signed packages a local preview links to the channel release. Set `CTTR_PUBLIC=false` to preview private testing instructions.

The [distribution workflow](../.github/workflows/launcher-release.yml) rebuilds the site with each stable launcher or player release. It publishes the verified packages and signed list before deploying to [GitHub Pages](https://jeffreeyy.github.io/CTTR/). Keep the Pages source set to **GitHub Actions** and allow main and the two release tag patterns in the `github-pages` environment. Private repositories skip the deployment. The workflow also stores the page as an Actions artifact and attaches `download-page.zip` to the channel release.
