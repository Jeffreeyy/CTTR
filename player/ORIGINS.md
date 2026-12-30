# CTTR player origins

CTTR builds its own CPU and vector translators, interpreter, register model, memory bus and instruction scheduler from the repository. The generated programs use the headers in `recomp/`. The executable links these objects directly. No PS2 Native Recomp headers, library, live compiler, checkout or installation are required.

The desktop host, operating system support, device implementations and renderer integration include code adapted on 2026-12-26 from [PS2 Native Recomp](https://github.com/exoteric33/ps2-native-recomp/tree/265be956a342a7da756eff627d2e4d972e4cf1ad). The player still uses that work for services including I/O, audio, graphics, threading and save states. The arithmetic code also retains compatibility behavior and numerical constants from the previous implementation. The original authors, terms and notices remain in NOTICE.txt, LICENSE, LICENSE-MIT.txt and runtime/src/ipu/NOTICE.

The player uses a single-volume ISO reader for the US game, fixed SLUS-21191 graphics defaults and a desktop save service that writes individual game files. The GPL text is in the repository root. Packaged releases collect notices and credits in LICENSES.txt. The portable Windows edition also includes the required subset of LLVM-MinGW and Python in optimizer.pak for offline setup.

The hardware renderer uses [PCSX2](https://github.com/PCSX2/pcsx2/tree/fd9d310ccbb6b8b62c976da8886a3c8fd3a10ff3) v2.8.2 via the graphics subset in pcsx2-gs. Its VERSION.txt, CHANGES.txt, notices and third-party licenses accompany that source. The upstream NOTICE.txt also describes optional upstream components that the standalone build omits. SDL 2.32.10 is built from its release archive and linked statically. The Windows and Linux Vulkan packages include the unmodified shaderc library from Silk.NET.Shaderc.Native 2.23.0 under Apache-2.0.

On 2026-12-27 the macOS target added the compute rasterizer and WGSL shaders from the same upstream project. This path omits the experimental hardware benchmark. It uses [wgpu-native v29.0.1.1](https://github.com/gfx-rs/wgpu-native/releases/tag/v29.0.1.1) with the MIT notice in runtime/src/gs/gpu/LICENSE-wgpu-MIT. SDL provides the Metal surface. The original software rasterizer remains available.

Multiplayer uses Kenney Flag Pack 1.1 (CC0) for country icons. Game mode reads the four event icons from the player's disc. Character Select reads the portraits, equipment artwork, driver meshes, animation clips and car models from the same disc at runtime. These disc assets stay in memory and are excluded from the package.

The generated executable for an accelerated build contains translated game code. Treat those builds, any recorded programs and the contents of the build directory as private. The installer does not include the disc image, extracted PS2 executable, track meshes, save files or quick states. No rights to the game or its assets are included.
