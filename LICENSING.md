# CTTR Reimagined licensing and credits

The original CTTR code is distributed under the **GNU General Public License, version 3 or later**. The [full GPL text](LICENSE), [player notice](player/NOTICE.txt) and [launcher manifest](launcher/src-tauri/Cargo.toml) describe the terms. Files with their own notices retain those terms. Some ARM files in the graphics code specify GPL version 3 only.

The project includes contributions from several upstream projects. Keep their copyright and license notices with copies. The [origins document](player/ORIGINS.md) records the source revisions and describes the adaptations.

## Player and runtime

| Component | Terms and attribution |
| --- | --- |
| PS2 Native Recomp and earlier recompiler, runtime and tools | [Authors and GPL notice](player/NOTICE.txt). The [original MIT grant](player/LICENSE-MIT.txt) remains in effect for the versions distributed under it. |
| PCSX2 graphics subset | [GPL v3](player/pcsx2-gs/COPYING.GPLv3), [version](player/pcsx2-gs/VERSION.txt), [changes](player/pcsx2-gs/CHANGES.txt) and [individual third-party licenses](player/pcsx2-gs/3rdparty/) |
| Play! MPEG tables | Jean-Philip Desjardins, [BSD 2-Clause](player/runtime/src/ipu/NOTICE) |
| Decompression code adapted from puff | Mark Adler, [zlib notice in the source](player/runtime/src/gs/gpu/gpu.cpp) |
| Legacy memory card import | Based on Ross Ridge's public domain mymc, credited in the [player notice](player/NOTICE.txt) |
| wgpu-native | [MIT notice](player/runtime/src/gs/gpu/LICENSE-wgpu-MIT) |
| Kenney Input Prompts and Flag Pack | CC0, [input prompts](native/kenney/License.txt) and [flags](native/kenney/Flag-License.txt) |

The player package includes `LICENSES.txt` with notices for the components shipped on that platform. These can include SDL, shaderc, wgpu-native and the LLVM-MinGW and Python components used for offline Windows setup.

## Launcher and download page

The launcher uses Tauri 2. The [Rust manifest](launcher/src-tauri/Cargo.toml) lists the direct dependencies. The [Cargo lockfile](launcher/src-tauri/Cargo.lock) and [CLI lockfile](launcher/package-lock.json) pin the versions used for builds. Dependencies retain their upstream licenses.

| Component | Terms |
| --- | --- |
| Tauri, its plugins and build helpers, anyhow, base64, flate2, reqwest, semver, serde, serde_json, sha2, tar and tempfile | MIT or Apache-2.0 |
| minisign-verify and zip | MIT |
| Barlow, Barlow Condensed and Inter | SIL Open Font License 1.1 |
| Lucide and the Feather icons it derives from | ISC and MIT |
| Font Awesome Free brand icons | CC BY 4.0. Brand marks belong to their respective owners. |

See the [font and icon notices](launcher/ui/assets/NOTICE.txt) for attribution and full terms. The download page ships the same notices under **Credits**.

## Game content and source

The code license grants no rights to the original game, its characters, artwork, screenshots, music or trademarks. These belong to their respective rights holders. CTTR is an independent fan project. Players must supply their own US PlayStation 2 disc image. Keep extracted game data, translated game executables and personal caches out of distributions.

The [launcher downloads](https://github.com/Jeffreeyy/CTTR/releases/tag/launcher-channel) include a source link for the exact revision used to build the packages. See [player build instructions](docs/BUILDING.md) and [launcher build instructions](launcher/README.md#build-and-test). If you redistribute GPL-covered binaries, include the required notices and provide the complete corresponding source under the terms of the [GPL](LICENSE).
