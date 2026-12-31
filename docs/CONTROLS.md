# PC controls

The player switches layouts automatically when it loads an on-foot level or a driving course, including split-screen races and arenas. The defaults below apply to **CTTR.exe** and the [Windows source launcher](BUILDING.md#source-launcher).

| Input | Platforming | Racing |
| --- | --- | --- |
| W / S | Move forward / back | Accelerate / brake and reverse |
| A / D | Move left / right | Steer |
| Mouse motion | Turn and pitch the camera | Aim the turret or set drop distance as gunner |
| Space | Jump, press again to double jump | Clash |
| Left click | Spin | Fire weapon or turret |
| Right click | Zoom in first person | Clash |
| E | Interact | Swap roles |
| Q | Toggle first-person view | Zoom |
| R | Recenter camera | Reset car |
| Left Ctrl or mouse side button 1 | Body slam in midair | |
| Middle click | Recenter camera | Manual aim override |
| Left Shift | Zoom | Alternate brake |
| F | Spin | Turret fire |
| Tab | Show HUD | |
| I / J / K / L | Camera up / left / down / right | I / K aim vertically |
| X | R2 | Taunt |
| V | Select / skip tutorials | |
| Esc | Start or pause | Start or pause |

In the original front end, scroll or use the arrow keys to select a row. Enter or left click confirms. Backspace or right click goes back. On the main pause screen, right click, Backspace or Start resumes play. Click a row directly on the US pause menu. On Windows, **Multiplayer** sits between **Save Game** and **Settings**. Disabled rows and clicks outside the menu do nothing.

Choose **Settings → Input → Icon style** to switch between **Filled** (default) and **Outline**. The preview changes as soon as you adjust it. Close Settings to save your choice. Both styles use [Kenney Input Prompts](https://kenney.nl/assets/input-prompts). Some drawings, including stick motion, have one version shared by both styles.

**OR** means either input works on its own. For example, left click or F triggers a spin. Long lists of alternatives continue on another line. A single arrow between buttons shows the order of a move, such as **Space → Ctrl** for a belly flop. The arrows beside steering keys point in the direction each key turns the car.

The last active device determines the prompts. Mouse movement, clicks, the wheel, keyboard presses, controller buttons, both sticks and triggers count. Small stick movements near the center are ignored. The title screen, menus, tutorial buttons and park markers follow your bindings. Tutorial arrow keys show their direction, and the Disable and Continue keys use the same scale. For example, the marker above a vendor shows your on-foot Interact binding, which defaults to E. **Extras → Controller** shows the on-foot, driver and gunner layouts. Prerecorded video stays unchanged.

**F3** releases the pointer and disables gameplay clicks. Press F3 again to resume. Opening the player menu or switching away releases mouse capture and clears pending motion.

## Adjust the camera and rebind controls

Open **Settings → Input** from the pause menu or press **F1 → Settings → Input**. Select **On-foot bindings** or **Racing bindings** in either mode. Scroll through actions with Up and Down or the mouse wheel. Use Page Up and Page Down or the controller shoulder buttons to jump between pages. Select an action and press the new key, mouse button or wheel direction. Esc cancels. An existing assignment on another action swaps with the old binding. The camera options follow the bindings. Click the left or right half of a camera row to decrease or increase its value, or use the arrow keys. **Restore defaults** resets the selected layout and its camera options after confirmation.

- **Direct** sends mouse counts to the on-foot orbit before the game calculates the camera position, collision and visibility. At 100% sensitivity each count changes the angle by 0.0024 radians. Wall collision still shortens the boom. A shorter position filter during mouse movement keeps turns responsive.
- **Auto recenter** is off by default. Switch it on for the game's following behavior. R, middle click, manual stick input or releasing capture lets the game control the camera again. The right-stick mode is available for compatibility. Cameras outside the on-foot orbit use the game's stick input.
- **FOV offset** adds −15 to +25 degrees to the game lens, including the original zoom changes. **Camera distance** scales the on-foot orbit from 75% to 150%. The lens offset is saved per profile.
- **Gunner mouse aim** works offline, online and on LAN, including Battle Arena. Move right to aim right and up to aim up. For a weapon with a ground marker, move up to place it farther away or down to bring it closer. Stop moving to hold the target. Left click fires. Move the left stick or use A/D and I/K to return to stick controls. Swapping back to the driver restores steering.
- Sensitivity and Reverse X/Y apply to both kinds of aiming. At 100% sensitivity each mouse count turns the turret by 0.0024 radians, independent of stick dead zone and acceleration. Online players receive each gunner’s movement with the same delay as other race inputs. Middle mouse is an optional left-stick override while driving. Turn off **Gunner mouse aim** to disable automatic aiming and the manual override.

On foot, perpendicular movement keys such as W+A send full deflection on both axes. Opposite keys on one axis cancel each other. Relative mouse motion ignores display scaling and system pointer acceleration. The camera eases back to its walking response after a turn.

The player creates `controls/onfoot.ini` and `controls/race.ini` under your [profile](BUILDING.md#direct-launches). The Windows source launcher uses `local/controls/` and share the files across PC save slots. To edit them by hand, change a line and return focus to the game. The files name the raw PS2 inputs, so `mouse_invert = both` on foot corresponds to normal PC look directions. `mouse_speed = 2.4` is the menu's 100% setting, and `mouse_deadzone = 28` applies in stick modes only. The optional generated `# cttr-camera` line stores direct mode, field of view offset, distance, automatic recentering and gunner aim in that order. Multiple bindings on one line are comma-separated.

Use `& ".\Play CTTR.cmd" -Controls Legacy` to use the previous keys.ini layout. A pre-existing PS2_KEYS environment variable also selects that layout unless you explicitly pass `-Controls PC`. The PC profiles leave keys.ini untouched.

## Controller settings

The default layout works without a profile. SDL recognizes Xbox, PlayStation and mapped generic controllers. Keyboard and mouse share player 1. The first two connected gamepads are assigned automatically. The original local Split Screen menu shows each player's own Join, name and Ready buttons. The Windows source launcher accepts `-FourPlayers` to enable experimental multitap input for up to four pads. The US game still showed two join slots when tested with four virtual pads.

Under **Settings → Input**, choose the player, then **Controller bindings**. Select an action and press the new button or trigger on that player’s controller. The previous button takes over the displaced action. Esc, right click or Guide cancels capture. **Restore defaults** resets that player’s button assignments. **Controller tuning** adjusts stick dead zones, sensitivity, Y inversion, trigger threshold and vibration.

## Pause menu

Press **Esc** or **Start** during play and select **Settings** on the original pause screen. During play, **F1**, **Guide** and **Back then Start** request the game’s pause screen and show shortcuts for **Settings**, quick saves and Quit to desktop. The PC settings pages use the pause screen’s own text and button icons. Menu shortcuts are available when the game can pause. Quick save and load still work directly with F5 and F8. Use the arrow keys, WASD, the D-pad or a mouse. Left and right adjust values. Enter or the bottom face button selects a row. Esc, right click or the right face button returns one level. Start resumes play. F1 closes Settings.

- **Graphics** controls HUD size and post-processing on the native renderer. Edge smoothing, subpixel AA, sharpening and color grading are saved for the launch preset’s starting combination of effects. The classic renderer offers its picture and text filters.
- **Display** shows the current render resolution and controls fullscreen. On native builds, adjust VSync and frame rate here. Choose **Uncapped** for extra interpolated frames during gameplay. With no explicit frame rate choice, VSync enables uncapped interpolation up to the monitor’s refresh rate. Choosing **60 FPS** keeps the cap. The game and audio clocks keep their original pace.
- **Audio** adjusts master volume. **Game sound settings** leads to the game’s dialogue, music and sound effects mixer.
- **Accessibility** controls high contrast, pause on focus loss and the controller family used for prompts. If pause on focus loss is enabled, the game waits until you return to its window. **Game preferences** leads to the original gameplay, camera and HUD options.
- **Input** changes icon style, keyboard, mouse and controller bindings, and controller tuning. Navigation inside Settings uses the original SDL buttons even after a gameplay remap.
- Open [racing for two to eight players](MULTIPLAYER.md) from **Pause → Multiplayer** or **Multiplayer → Online / LAN** on the Windows main menu. F1 or Guide also opens the lobby controls from the Multiplayer board.
- In **Nickname**, type and press Enter, click the letters, or move around the name grid with the arrow keys, D-pad or left stick. Enter, Space or the bottom face button picks a key. **Back** removes a character, **CLR** clears the name and **Done** saves. Controller Start also saves. Esc, right click or the right face button cancels.
- Choose **Host lobby** or **Join lobby**. Ctrl+C copies the eight-digit room code. Ctrl+V pastes it on the join screen. With a controller, move between digits with Left and Right, change a digit with Up and Down, and use the bottom face button to confirm.
- Only the host can open **Game mode** above **Ready up**. Choose Race, Grand Prix, Battle Arena or Stunt Arena with the arrows, WASD, D-pad, left stick or mouse wheel. Confirm with Enter, Space or the bottom face button, or click a mode directly. Back cancels the selection. Guests see the current mode. Changing it clears all ready marks.
- Open your driver and car row. In **Character Select**, use the arrow keys, WASD, D-pad, left stick or mouse wheel to browse. Enter, Space or the bottom face button confirms the driver, then the car. You can also click a portrait, click the highlighted driver to advance, use the car arrows and click the car to confirm. Back returns to the driver, then cancels the draft. Once everyone chooses **Ready up**, the host starts the selected mode and chooses the track, cup or arena and its settings.
- Each player has a full-window camera. Use **W** to accelerate, **A / D** to steer and **S** to brake. **F11** toggles fullscreen. Local quick saves, quick loads and settings are unavailable during a network race.
- Online and LAN flyovers run automatically. The offline **Start Now** shortcut is unchanged.
- After finishing, wait for the other connected players. In Race, **Final standings** shows all eight places, including computer drivers and replacements for disconnected players. Select **Return to lobby** or press Back to rejoin the same room. Ready up again for the next race.
- Only the host sees **Cancel loading**. During setup or play the host can press **Esc** or controller **Start** and choose **Resume** or **End match**. Cancellation always requires **Confirm for everyone**. The match keeps running while this menu is open.

The native renderer follows the window or fullscreen aspect ratio. The [launch resolution](BUILDING.md#source-launcher) sets the maximum render dimensions. HUD size keeps the radar, counters and race gauges near the sides. The title and pause menus keep their own size. Videos scale uniformly to fill the window and crop at the edges.

The player stores volume, accessibility, HUD size, display choices and controller mappings and tuning in `preferences.txt` under your profile when the menu closes. The source launcher uses `local/preferences.txt` for all PC slots. An explicit `-HudPercent` takes precedence for that session. An external controller file takes precedence over saved gamepad settings. With one loaded, controller edits last until the file reloads or the game exits.

**Settings → Accessibility → Pad icons** defaults to **Auto**. The player checks SDL's controller type, name and hardware IDs. Choose a family manually if Steam Input or an adapter hides the model. Keyboard and mouse prompts still switch automatically.

| Family | Available artwork |
| --- | --- |
| Microsoft | Xbox, Xbox 360 |
| Sony | PS2 / PS3, PS4, PS5 |
| Nintendo | Switch, Switch 2, Joy-Con L or R, GameCube, Wii Classic, Wii U, Wii Remote with Nunchuk |
| Valve | Steam Deck, Steam Controller, Steam Controller 2, Steam Frame |
| Other | Meta Quest, Playdate, generic face-button positions |

These are artwork choices for devices exposed as SDL gamepads. They do not install drivers or change assignments. Recognized Nintendo pads use SDL's button-label setting. Choosing Nintendo artwork for an Xbox-style adapter uses the corresponding physical positions. A crossed-out circle means an action is unbound or the selected device lacks that control. Uncommon keys use a labeled keycap.

Quest and Steam Frame artwork assumes a pair mapped as one SDL gamepad. Quest uses A/B/X/Y, both sticks and triggers, grips as shoulder buttons, Menu as Start and Meta as Guide. The player has no input mapping for touch gestures or native VR hand tracking.

## Customize a layout

Run these commands from the project directory. The copy command refuses to overwrite an existing profile.

```powershell
New-Item -ItemType Directory -Force -Path local | Out-Null
[System.IO.File]::Copy("$PWD/native/controllers.ini", "$PWD/local/controllers.ini", $false)
& ".\Play CTTR.cmd" -Enhanced
```

The launcher picks up `local/controllers.ini` automatically. To use a different file for a session, pass `-ControllerFile .\native\controllers.ini`. Add `-FourPlayers` for three or four devices. Edit the active file and return focus to the game to reload it. An invalid edit keeps the prior layout. An invalid file at launch stops startup and logs the line number.

Use sections `[1]` through `[4]` for player positions. A replacement gamepad inherits that position's settings. Disconnecting a gamepad leaves other players in place and frees its position for the next available device. No port selection is needed.

In each section the left side names an SDL button or trigger, and the right side names a game button. The example file lists every name. SDL `a`, `b`, `x` and `y` correspond to the bottom, right, left and top face buttons on Xbox and PlayStation layouts. Use `none` to unbind a control. For example, to swap the bottom and right buttons for player 2 only, use this complete file.

```ini
[2]
a = circle
b = cross
```

| Setting | Range | Effect |
| --- | --- | --- |
| left_deadzone, right_deadzone | 0–80 | Percent of stick radius ignored around center |
| left_sensitivity, right_sensitivity | 25–200 | 100 gives a linear response. Higher values produce more movement near center. Full travel stays available. |
| invert_left_y, invert_right_y | 0 or 1 | Reverse vertical movement on the selected stick |
| trigger_deadzone | 0–90 | Percent of travel ignored before activating a trigger. The remaining range controls pressure when mapped to L2 or R2. |
| vibration | 0–100 | Percent strength for both motors on supported hardware |

Omitted settings use the existing behavior. The legacy keyboard layout is kept in `local/player-profile/keys.ini`. Use F1 for the quick menu and keyboard bindings. During ordinary play, Guide and Back + Start open the quick menu. For devices SDL does not recognize, add an SDL2 mapping to `gamecontrollerdb.txt` beside `CTTR.exe`.
