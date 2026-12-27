# Saves and recovery

Use the game's save menu to write progress to `cttr.ps2`. **F5** creates a quick save under `states/` and **F8** loads the newest one. Keep a backup of your card as quick saves can depend on the player version.

| How you start CTTR | Profile folder |
| --- | --- |
| Windows executable | `%APPDATA%\CTTR\Player` |
| Windows scripts in a checkout | `local/player-profile/` |
| Linux executable | `$XDG_DATA_HOME/CTTR/Player` or `~/.local/share/CTTR/Player` |
| macOS app | `~/Library/Application Support/CTTR/Player` |

To move progress, close both players, back up both profiles, and copy `cttr.ps2` to the destination profile. Keep the original until you have loaded and checked your save. To bring over quick saves, copy the entire `states/` directory, including companion files. Never open the same card in two running players.

## Optional PC slots for source builds

The Windows launchers use the shared card unless you pass `-SaveSlot`. The optional slot tool requires Python 3.10 or later. Run the following commands from the project root with the game closed.

### Bring existing progress into slot 1

Import **before** launching that slot. Import reads `local/player-profile/cttr.ps2` by default and refuses to replace an occupied slot. You can also give it the path to another card as the last argument.

```powershell
python ./saves.py list
python ./saves.py import 1
./play.ps1 -Renderer native -GraphicsFile native/gpu.psd1 -Fps60 -SaveSlot 1
```

The two copies progress independently. To start fresh, launch an unused slot directly. Use `last` on subsequent launches to select the most recently launched PC slot. It defaults to 1 if none has been launched.

```powershell
./play.ps1 -SaveSlot 2
./play.ps1 -Renderer native -GraphicsFile native/gpu.psd1 -Api vulkan -Fps60 -SaveSlot last
```

Each of the eight PC slots has separate progress and quick states. Controls remain shared. Frame tests use a test card and reject `-SaveSlot`.

## Saving and recovery

Use the game's save command or its normal autosave triggers. Wait for saving to finish before closing the game. The launcher checks for a flushed card every half second and again on exit. It cannot save gameplay that the game has yet to write. A manual backup copies the last committed progress and excludes quick states.

```powershell
python ./saves.py backup 1
python ./saves.py export 1 ./my-copy.ps2
python ./saves.py import 3 ./my-copy.ps2
```

Export requires a new filename. To restore a specific backup, use its exact path as the import source and choose an unused slot. Both manual and automatic `.cttr` backups can be imported. A slot lock prevents concurrent launches and changes.

- `saves/slot-1/progress.cttr` is a ZIP containing US CTTR files and a SHA-256 manifest. Writes use a verified temporary archive and atomic replacement. The first nonempty save also gets a recovery copy.
- `backups/` holds up to ten automatic snapshots. Manual backups stay in the slot directory. If the current archive fails verification, the launcher preserves it as `damaged-*.cttr` and restores the newest verified automatic copy. If none verifies, launch stops.
- After an interrupted session, check `python ./saves.py list` and inspect the slot's `sessions/` directory. Recover a retained `game.ps2` or crash image by importing it into an unused slot. Verify progress in-game before deleting any copies.

## Compatibility and checks

The launcher supplies a private preformatted image per session. With a PC slot active, the USA 1.00 startup screen shows "Loading profile..." and automatically acknowledges a successful load. The runner checks the active message and OK button on consecutive frames before sending one short confirmation. Other dialogs, including errors and overwrite decisions, require player input. Unrecognized layouts fall back to the original behavior. Set `$env:CTTR_SLOT_UI='0'` before launching to disable the startup changes.

The game still uses its card protocol and in-game file selection. Console wording may appear outside startup. Import supports formatted 8 MB cards with 528-byte pages and US BASLUS-21191 save folders. It skips unrelated titles and regenerates card metadata and timestamps. Checks cover card structure, checksums and file integrity. They cannot detect every invalid gameplay value.

Run `python player/tests/saves_test.py` for isolated round-trip, live sync, locking, backup and recovery tests. On Windows, add `--native` to boot the installed standalone build from the default ISO for 220 frames each on Direct3D 12 and Vulkan and check its test card write. These checks use temporary slots.
