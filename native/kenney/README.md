# Kenney Input Prompts and Flag Pack

`flags.pak` contains the 128 × 128 two-letter country icons from Kenney Flag Pack 1.1, under [CC0](Flag-License.txt). To refresh it from the supplied archive, run `python native/kenney/pack.py --import-flags path/to/kenney_flag-pack_1.1.zip`. Only the country icons and license are imported.

`input-prompts.pak` is a deterministic ZIP of unmodified 128 × 128 indexed PNG files from [Kenney Input Prompts](https://kenney.nl/assets/input-prompts) 1.5A. Kenney released the artwork under [CC0](License.txt). The import used [this mirror](https://github.com/Maaack/Kenney-Input-Prompts/tree/68c6f1b4f08d23d966d8ba92eb058cb15cdd54f6).

The player builds offline from the checked-in pack. CMake runs `pack.py` with the project's Python interpreter to embed the palettes and pixel indices in a static library. The game reads the compiled artwork directly.

To refresh the pack, run `python native/kenney/pack.py --import path/to/unpacked-pack` from the repository root. The input directory should contain the device folders with their `Double` subdirectories. Keep the matching license alongside the archive. The importer distinguishes the two Nintendo Switch sets by renaming the second set's prefix to `switch2_`. From the repository root, run `./build-player.ps1` to rebuild and test the artwork mappings. The release embeds the prompts and includes the attribution in `LICENSES.txt`. Keep the separate artwork checkout outside the release folder.
