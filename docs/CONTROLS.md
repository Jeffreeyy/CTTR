# PC controls

The player switches layouts automatically when it loads an on-foot level or a driving course. The defaults below apply to **CTTR.exe** and both Windows launchers. Commands using `play.ps1` are for a [source checkout](BUILDING.md).

| Input | Platforming | Racing |
| --- | --- | --- |
| W / S | Move forward / back | Accelerate / brake and reverse |
| A / D | Move left / right | Steer |
| Mouse motion | Turn and pitch the camera | Aim turret directly as gunner |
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

In the original front end, scroll or use the arrow keys to select a row. Enter or left click confirms. Backspace or right click goes back. On the recognized seven-row US pause menu, click the row directly. The pointer follows the game's highlight and waits for each selection to be acknowledged before confirming. Clicking a disabled entry or outside the menu does nothing. Other menus still use the current selection.

Supported face-button text uses the primary keyboard or mouse binding. If the widget is too short for the binding, a footer shows the mapping while the original glyph stays visible. Controller use restores the original glyphs. Artwork and unknown button codes stay original.

**F3** releases the pointer and disables gameplay clicks. Press F3 again to resume. Opening F1 or switching away releases mouse capture and clears pending motion.

## Adjust the camera and rebind controls

Open **F1 → Keyboard & mouse** in the mode you want to configure. Click the left or right half of a setting to decrease or increase it, or use the arrow keys. Select an action below the settings and press a key or mouse button. Esc cancels a rebind. Restore default keys resets the active layout including its camera settings.

- **Direct** sends mouse counts to the on-foot orbit before the game calculates the camera position, collision and visibility. At 100% sensitivity each count changes the angle by 0.0024 radians. Wall collision still shortens the boom. A shorter position filter during mouse movement keeps turns responsive.
- **Auto recenter** is off by default. Switch it on for the game's following behavior. R, middle click, manual stick input or releasing capture lets the game control the camera again. The right-stick mode is available for compatibility. Cameras outside the on-foot orbit use the game's stick input.
- **FOV offset** adds −15 to +25 degrees to the game lens, including the original zoom changes. **Camera distance** scales the on-foot orbit from 75% to 150%. The lens offset is saved per profile.
- **Gunner mouse aim** turns the turret directly while you are the gunner. Move right to aim right and up to aim up. Left click fires the turret. Sensitivity and Reverse X/Y apply. At 100% sensitivity each mouse count changes the angle by 0.0024 radians, independent of the stick dead zone and acceleration. Swapping back restores driving controls. Middle mouse is an optional left-stick override while driving. Turn this setting off to disable both automatic gunner controls and the manual override.

On foot, perpendicular movement keys such as W+A send full deflection on both axes. Opposite keys on one axis cancel each other. Relative mouse motion ignores display scaling and system pointer acceleration. The camera eases back to its walking response after a turn.

The player creates `controls/onfoot.ini` and `controls/race.ini` under your [profile](BUILDING.md#direct-launches). The Windows scripts use `local/controls/` and share the files across PC save slots. To edit them by hand, change a line and return focus to the game. The files name the raw PS2 inputs, so `mouse_invert = both` on foot corresponds to normal PC look directions. `mouse_speed = 2.4` is the menu's 100% setting, and `mouse_deadzone = 28` applies in stick modes only. The optional generated `# cttr-camera` line stores direct mode, field of view offset, distance, automatic recentering and gunner aim in that order. Multiple bindings on one line are comma-separated.

Use `./play.ps1 -Controls Legacy` to use the previous keys.ini layout. A pre-existing PS2_KEYS environment variable also selects that layout unless you explicitly pass `-Controls PC`. The PC profiles leave keys.ini untouched.

## Controller settings

The default layout works without a profile. SDL recognizes Xbox, PlayStation and mapped generic controllers. Keyboard and mouse share player 1. The first two connected gamepads are assigned automatically. The Windows scripts accept `-FourPlayers` to enable experimental multitap input for up to four pads. Local multiplayer still needs end-to-end testing.

## Pause menu

Open the menu with **F1**, **Guide**, or Back followed by Start. Opening it pauses the game. Use the arrow keys, WASD, the D-pad or a mouse. Left and right adjust values. Enter or the bottom face button selects a row. Esc or the right face button goes back. Start or F1 resumes play.

- **Graphics & display** shows the current render resolution and allows fullscreen switching. A native launch exposes HUD size and VSync. Presets with an active post-processing pass, including `native/gpu.psd1`, also expose edge smoothing, subpixel AA, sharpening and color grading. These four toggles persist when the launch preset uses the same starting combination of effects.
  - The native renderer follows the window or fullscreen aspect ratio. The [launch resolution](BUILDING.md#accelerated-windows-build) sets the maximum render dimensions. Resizing keeps menus and prompts in proportion. Scene fades span the whole window.
  - **HUD size** adjusts gameplay indicators. The radar, counters and race gauges stay near the sides. The title and pause menus keep their own size.
  - Intro videos and story scenes scale uniformly to fill the window. When the aspect ratios differ, the player crops the outer edges of the footage. The wider the window, the less of the top and bottom is visible.
  - Set **Frame rate** to **Uncapped** for extra interpolated frames during gameplay. The title bar counts presented frames. The game and audio keep their original pace. Menus, movies, transitions and demanding scenes can still run at 60 FPS or below.
  - Turn on **VSync** to synchronize presentation with the display. The menu shows the detected refresh rate when available. If you haven’t chosen a frame rate, VSync enables uncapped interpolation. An explicit **60 FPS** choice keeps the cap even with VSync on. Both settings take effect when you resume and are saved with your preferences.
- **Audio & accessibility** controls master volume, high contrast on the new panels, the controller icon style and optional pause on focus loss. When enabled, switching away opens the menu. Resume manually after switching back.
- **Controllers** selects a player and adjusts dead zones, sensitivity, Y inversion and vibration. With a controller file loaded, these changes last until the file reloads or the game exits. Edit the file to keep them.
- **Keyboard & mouse** changes individual key bindings. **Binding reference** shows the current assignments. **Quit to desktop** requires confirmation and flushes pending card writes.

The player stores volume, accessibility, HUD size and default controller tuning in `preferences.txt` under your profile when the menu closes. The scripts use `local/preferences.txt` for all PC slots. A launch with an explicit `-HudPercent` takes precedence for that session. An active controller file takes precedence over saved gamepad tuning. To reset the menu preferences, rename the preferences file while the game is closed.

Menu hints follow keyboard, mouse or controller input. Auto mode uses Xbox, PlayStation, Switch Pro or generic button positions as reported by SDL. Menu navigation uses physical positions regardless of gameplay remaps. On the US title screen the Start prompt uses the first keyboard binding or player 1 controller mapping when it fits. Other original in-game artwork and tutorial prompts remain unchanged.

## Customize a layout

Run these commands from the project directory. The copy command refuses to overwrite an existing profile.

```powershell
[System.IO.File]::Copy("$PWD/native/controllers.ini", "$PWD/local/controllers.ini", $false)
./play.ps1 -Renderer native -GraphicsFile native/gpu.psd1 -Fps60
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

Omitted settings use the existing behavior. The legacy keyboard layout is kept in `local/player-profile/keys.ini`. Use F1 for the quick menu and keyboard bindings. The physical Guide button and Back + Start shortcut remain reserved for the quick menu. For devices SDL does not recognize, add an SDL2 mapping to `gamecontrollerdb.txt` beside `CTTR.exe`.
