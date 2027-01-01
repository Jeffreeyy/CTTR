# Saves and recovery

Choose **Save Game** from the pause menu or let the game autosave. The five positions in **Save Files** correspond to `saves/slot-1.sav` through `saves/slot-5.sav` in your profile. The game loads your latest progress at startup. Choose **Resume Game** to continue or **Load Game** to pick another file.

| How you start CTTR | Profile folder |
| --- | --- |
| Windows executable | `%APPDATA%\CTTR\Player` |
| [Windows source launcher](BUILDING.md#source-launcher) | `local/player-profile/` |
| Linux executable | `$XDG_DATA_HOME/CTTR/Player` or `~/.local/share/CTTR/Player` |
| macOS app | `~/Library/Application Support/CTTR/Player` |

### Updating and moving progress

CTTR Reimagined uses the direct player's profile on each OS. Reinstalling or updating through the desktop launcher leaves that profile and your original ISO in place. The Windows source shortcut has a separate profile.

Start the updated player the same way you started the previous version. The first launch imports previous progress from that profile, leaving the original untouched. Existing PC files take priority. You can keep playing on the new files alone.

To move progress, close both players, back up both profiles and copy the `saves/` folder. Copy an individual file to the same numbered position if you want to move just one game. Check for an existing file before replacing it.

Each file has a checksum. The player writes a complete temporary file before replacing a save. It keeps a recovery copy in `saves/backups/`, starting with the first save and then the previous version. If a file fails verification, the player preserves the damaged file and restores a verified backup when available. To undo a deletion, close the game and copy the corresponding backup back into `saves/`.

**F5** creates a quick save under `states/` and **F8** loads the newest one. Loading a quick save leaves the regular files in place. Subsequent gameplay can still trigger autosaves. Quick saves can depend on the player version. Keep regular saves when updating.

### Optional profiles in a source checkout

The standard and enhanced presets share the default profile. Portable setup uses a separate compiler cache and leaves the profile in place. With Python 3.10 or later you can also use eight separate profiles, each with its own five game files and quick saves. Controls stay shared. Start an unused profile directly for a fresh game, or import your default progress before its first launch.

```powershell
python -B ./tools/saves.py list
python -B ./tools/saves.py import 1
& ".\Play CTTR.cmd" -Enhanced -SaveSlot 1
& ".\Play CTTR.cmd" -SaveSlot last
```

The optional profile's files live in `saves/slot-1/files/` for profile 1. The launcher also snapshots changes to a verified `progress.cttr` archive and keeps up to ten automatic backups. Older archives are converted on first use. Manual backups stay in the profile directory.

```powershell
python -B ./tools/saves.py backup 1
python -B ./tools/saves.py export 1 ./my-copy.cttr
python -B ./tools/saves.py import 3 ./my-copy.cttr
```

Export requires a new filename. Import accepts a backup archive or a folder of PC files and requires an unused profile. Close the game before managing profiles. Frame tests use an isolated profile.

Run `python player/tests/saves_test.py` for archive, recovery and locking checks. On Windows, add `--native` to create saves in temporary profiles using the [portable player](BUILDING.md#portable-windows-package), your local disc image and each graphics API. Complete offline setup before running this check.
