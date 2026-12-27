# CTTR player origins

This directory contains a maintained source fork. On 2026-12-26 the CTTR project adapted the host, device services, portions of the instruction support headers and graphics integration from the project's patched checkout of [PS2 Native Recomp](https://github.com/exoteric33/ps2-native-recomp/tree/265be956a342a7da756eff627d2e4d972e4cf1ad). The original authors, terms and notices remain in NOTICE.txt, LICENSE, LICENSE-MIT.txt and runtime/src/ipu/NOTICE.

Changes include a standalone build, ISO-only startup and validation, per-user storage, CTTR's arithmetic and dispatch, the CTTR input and enhanced graphics patches, and removal of the upstream translation, live compilation, bundle and disc-folder paths. There is no dependency on an installed copy, checkout or build of PS2 Native Recomp.

For version 0.1.0, CTTR also adapted the card formatting and ECC routines from `scripts/mcformat.py` at that same revision into `player/mcformat.py`. The optional Python save-slot tool uses them to prepare temporary cards. The GPL text is in the repository root and in the installed package's licenses folder.

The hardware renderer uses [PCSX2](https://github.com/PCSX2/pcsx2/tree/fd9d310ccbb6b8b62c976da8886a3c8fd3a10ff3) v2.8.2 via the graphics subset in pcsx2-gs. Its VERSION.txt, CHANGES.txt, notices and third-party licenses accompany that source. The upstream NOTICE.txt also describes optional upstream components that the standalone build omits. SDL 2.32.10 is built from its release archive and linked statically. The Windows and Linux Vulkan packages include the unmodified shaderc library from Silk.NET.Shaderc.Native 2.23.0 under Apache-2.0.

On 2026-12-27 the macOS target added the compute rasterizer and WGSL shaders from the same credited source fork. This path omits the experimental hardware benchmark. It uses [wgpu-native v29.0.1.1](https://github.com/gfx-rs/wgpu-native/releases/tag/v29.0.1.1) with the MIT notice in runtime/src/gs/gpu/LICENSE-wgpu-MIT. SDL provides the Metal surface. The original software rasterizer remains available.

The generated executable for an accelerated build contains translated game code. Treat those builds, any recorded programs and the contents of the build directory as private. The installer does not include the disc image, extracted PS2 executable, track meshes, memory cards or save states. No rights to the game or its assets are included.
