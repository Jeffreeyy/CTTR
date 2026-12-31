# Multiplayer online or on a LAN (Windows)

## Get everyone into the same room

Use the same updated Windows player on each PC with your own supported US disc. Use the [portable player](BUILDING.md#portable-windows-package) and finish offline setup before joining. The interpreter is slower and a race waits for its slowest participant.

1. Open **Multiplayer → Online / LAN** from the main menu, or **Pause → Multiplayer** during play. The original Split Screen mode remains available.
2. Select **Nickname** before hosting or joining. Type up to eight letters or digits and press Enter, or use the name grid with the mouse, arrow keys, D-pad or left stick. Select a key with a click, Enter, Space or the bottom face button. **Back**, Backspace or the left face button removes a character. **CLR** or Delete clears the field. Select **Done** or press controller Start to save. Esc or the right face button cancels. Names appear in uppercase. A blank name gets an automatic name. Each name must be unique in the room.
3. Choose the same **Network** on every PC. **Online** uses the configured lobby service. **LAN** works on a trusted local network.
4. One player selects **Host lobby**. Use **Room options → Copy room code** or **Ctrl+C**. Share all eight digits privately. Up to seven other players can join.
5. Guests choose **Join lobby**, type the digits or press **Ctrl+V**, then press Enter. A space or dash between groups of digits is fine. A controller can select digits with Left and Right, change them with Up and Down and confirm with the bottom face button.

## Choose a game mode

New rooms start in **Race**. Only the host can open the **Game mode** row above **Ready up**. Move between the four icons with the arrows, WASD, D-pad or left stick, or cycle with the mouse wheel. Confirm with Enter, Space or the bottom face button, or click an icon. Back cancels. Everyone sees the selected mode in the room. A change keeps driver and car picks and clears all ready marks. The mode stays locked from launch until the group returns.

| Mode | Host settings | Result |
|---|---|---|
| Race | Track, laps, difficulty and speed | Finish order in one race |
| Grand Prix | Cup, difficulty and speed | Total placement payouts and knockout bonuses over the cup's three tracks |
| Battle Arena | Arena, points target, default weapon, difficulty and speed | Team points when a team reaches the target. Teammates share their place. |
| Stunt Arena | Arena, time limit and speed | Stunt points when time runs out. Only lobby players compete. |

## Choose a driver and start

- The room board lists everyone. **HOST** identifies the host, white highlights your seat and **OK** marks a ready player. Open **Room options** to see everyone's current driver and car number.
- Open your driver and car row for **Character Select**. Browse the eight portraits with the arrow keys, D-pad, left stick or mouse wheel. Each driver plays their selection animations beside their turret. Press Enter, Space or the bottom face button to move to the car preview. With a mouse, click a portrait to highlight it, then click it again or click the model.
- Browse the driver's three rotating cars with the same controls or click the orange arrows. Confirm the car to send both choices to the room and return to the roster. **Back** from a car returns to the portraits. **Back** from the portraits discards unconfirmed changes. The right side shows other players' confirmed choices in white or green for ready players.
- The artwork, models and animations come from your own disc. All eight drivers and all 24 cars are available regardless of single-player progress. If a preview cannot load, use the same keys, controller or wheel to choose by name and number.
- All players including the host choose **Ready up**. Choose **Mark not ready** to edit a selection. When all two to eight people are ready, the host selects **Start** followed by the mode name.
- The lobby, setup, match and standings share one window. Only the host controls the track, cup or arena browser and settings. Use the directions and confirm with Enter or the bottom face button. The loading board stays up while the game applies the lobby picks. You only choose your driver and car once.
- The intro flyover plays automatically for the whole room. Each player gets a full-window view from the game's split-screen cameras. These cameras omit the single-player rearview mirror.
- **F11** toggles fullscreen. Use **W** to accelerate, **A / D** to steer, **S** to brake, **Space** to clash or separate, **E** to swap roles and **left click** to fire. As gunner, aim with the mouse, stick or keys. Move the mouse up to place a ground target farther away and down to bring it closer. See [controls](CONTROLS.md).

## Finish and play again

1. Race and Grand Prix wait for every connected human driver to finish each track, including racers a lap behind. In Grand Prix the host shares all eight placement payouts and knockout bonuses after each race. Everyone confirms the same amounts before the game advances through results and loads the next track automatically. In arenas keep playing until the points target or time limit ends the match.
2. **Final standings** opens automatically. In **Race**, the host shares all eight places even if only one person remains. Finishers keep their places. The game scores any computer drivers still racing by their position at the end of the finish animation. **CPU** identifies computer entrants and **AI -** marks a guest whose car the computer took over. Teammates can share a place. Your result appears in green. The board stays open until you dismiss it.
3. Choose **Return to lobby** with Enter, left click or the bottom face button. Back also takes you to the room. Keep your room code, mode, nickname, driver and car. Everyone starts unready. The host can change modes before the group readies up again.

**Only the host can cancel for everyone.** On the loading board select **Cancel loading**, then **Confirm for everyone**. During setup or play the host can press **Esc** or controller **Start** to open the board. Back on the first track, cup or arena screen also opens it. Choose **Resume** to continue or **End match** and confirm to return everyone to the lobby without standings. The match keeps running while the host uses this board. A guest who disconnects leaves the others playing. Closing the host's window closes the room.

## How synchronization works

The temporary match process on each Windows PC enables the 15 race tracks, five cups, arenas, eight drivers, 24 cars and three speed settings without changing a player's normal saves. Quick saves and loads are disabled in this process. Each PC renders its own camera and HUD.

All players should use the same release. The Windows clients use the v3 relay routes with `X-CTTR-Netplay: 4` and CTTR4 for LAN. Each mode change increments a revision so delayed ready messages from the previous selection cannot ready a player in the new mode. The updated relay keeps earlier clients in separate rooms.

The players exchange numbered controller samples at about 30 steps per second, including sticks, buttons and trigger pressures. LAN uses two samples. Online play starts with four during setup. While the host chooses a track or arena, guests echo the last host sample in their unused menu input. The host subtracts each guest's turnaround time to measure round trips without synchronizing clocks or sending extra messages.

At the first grid the host picks a common gameplay buffer using the slowest guest's 95th percentile from up to 64 recent echoes. The buffer stays fixed through the match, including all three tracks of a cup. The host keeps four samples when any guest supplies fewer than 24 usable echoes or lacks support. An older host also keeps four. A change in latency during a match can still cause stalls.

| Round trip | Gameplay buffer | Additional delay over LAN |
|---|---:|---:|
| Up to 30 ms | 2 samples | None |
| Above 30 through 60 ms | 3 samples | About 33 ms |
| Above 60 ms or insufficient data | 4 samples | About 67 ms |

After loading, clients wait for the full native grid and use the same simulation timestep. The host supplies vehicle orientation, position, velocity and spin at each step to keep camera-dependent impact effects from accumulating into different trajectories. The host also resolves clash eligibility, partners, merge timing and driver and gunner changes. Network delay and slower PCs can still affect the entire room.

Use the same player version throughout a room. Starting with 0.2.2, the host also sends each computer driver's decision to request a clash. Guests still run the native pairing and separation actions. Earlier hosts leave those requests to each PC. For diagnostic runs, set `PS2_GRID_TRACE=1` on a guest to log missing vehicle updates and disagreements about which drivers share a car. This does not disable the normal simulation checks.

On LAN and the updated relay, only the host can cancel for everyone. If a guest leaves during loading or play, the other players keep their original grid positions and controls. After the last received sample the game takes over the missing driver in Race, Grand Prix and Battle Arena. The CPU also handles a vacant turret when the level has a valid targeting profile. Otherwise the turret stays idle. Stunt Arena has no CPU drivers, so the controls are released. A disconnected guest's car can still appear on the course. The room stops waiting for that guest to finish or acknowledge results. Race keeps the driver's place on the board. Even a lone host can continue.

Older v3 relays stop the shared session on any disconnect. A host left alone can continue locally, but keeping multiple players together requires the updated relay.

When all remaining human drivers finish, the host sends the final places in one last numbered message. Guests acknowledge the result before the host ends the match. The lobby connection stays open. Nicknames, selections, controls, results and car positions travel through the relay when playing online. Disc images, saves, video and audio stay on your PC.

### LAN

No server or account is needed. The host listens on UDP port 21191. Discovery uses an IPv4 broadcast with the first four digits, then the PCs exchange the full code, ready status and race inputs directly. Recent samples are repeated to recover from dropped packets. LAN messages are unencrypted. Use a trusted private network. A guest Wi-Fi network or router that isolates clients can prevent discovery. Only one LAN lobby can be hosted per PC. If prompted, allow CTTR on the private network you intend to use. No router port forwarding is required.

### Online

The Windows player connects to `wss://cttr-lobby.cttr-lobby.workers.dev` by default. The address is [built into the executable](../player/host/start.cpp). No setup, player account or API key is required. Only the server owner needs a Cloudflare account. LAN play works independently of the relay.

**Country flags** appear before names in the roster and Room options when both players and the relay support them. The updated relay shares the [two-letter country code supplied by Cloudflare](https://developers.cloudflare.com/workers/runtime-apis/request/#incomingrequestcfproperties) with the room. It reflects the network connection and may differ from a player's location, especially with a VPN. The relay sends no IP address or coordinates to other players. LAN games, older servers and missing or unsupported country codes show names without flags.

The host can see their own flag as soon as the online room opens, even before anyone joins. After a server update, create a new room and have everyone reconnect. Country codes are read when each player connects.

To use a custom relay, open PowerShell in the folder containing `CTTR.exe`. Replace the example address with your public server address and run both commands on each PC.

```powershell
$env:CTTR_LOBBY_URL = 'wss://cttr-lobby.example.workers.dev'
./CTTR.exe
```

The override applies to players started from that PowerShell session. Close the player, run `Remove-Item Env:CTTR_LOBBY_URL` and launch it again to restore the default. Older `lobby.txt` files are ignored. If you previously used a custom address, copy it into the command above before rebuilding.

## Deploy an internet server once

The [Worker](../lobby/worker.js) uses one SQLite-backed Durable Object per eight-digit invitation. It stores room state on the players' WebSockets through [hibernation](https://developers.cloudflare.com/durable-objects/best-practices/websockets/). It has no persistent player database. Room codes are sent in the join header. Keep them private.

Use a **Workers Free** account. The [Worker](https://developers.cloudflare.com/workers/platform/pricing/) and [Durable Object](https://developers.cloudflare.com/durable-objects/platform/pricing/) free quotas are separate. At the time of writing, each includes 100,000 requests per day. Incoming WebSocket messages count at 20 per Durable Object request, with a separate daily duration limit. Free-tier requests can fail once quotas run out. A paid plan raises the limits if the owner chooses to upgrade. The deployment script does not change plans.

Install Node.js 22.19 or later. Run these PowerShell commands from the repository root. The first command installs the pinned tooling if needed, runs local tests and checks the deployment bundle without publishing.

```powershell
./lobby/deploy.ps1 -DryRun
./lobby/node_modules/.bin/wrangler.cmd login
./lobby/deploy.ps1
```

Sign in to the intended account and check the account and Worker name before publishing. The final command creates or updates `cttr-lobby` at the account's [workers.dev address](https://developers.cloudflare.com/workers/configuration/routing/workers-dev/). It prints the PowerShell command to set `CTTR_LOBBY_URL`. Share that command with your players. Deployment leaves installed copies and future builds unchanged. Keep your Wrangler credentials and accelerated builds private.

The Worker limits connection attempts to 30 per minute per source IP per Cloudflare location and caps each connection at 120 commands per ten seconds in the lobby and 450 messages per ten seconds during a race. At full speed an eight-player race uses about 43,200 Durable Object request units per hour for inputs alone, before heartbeats and room setup. These [edge limits](https://developers.cloudflare.com/workers/runtime-apis/bindings/rate-limit/) are approximate. Clients send a heartbeat every 15 seconds in the lobby and every three seconds during a match. The server checks for stale sockets whenever a room is accessed. After a network loss, the updated relay allows ten seconds without traffic during a match and 65 seconds in the lobby. A LAN host drops a silent guest after seven seconds.

## Verify the protocol without opening the game

Use `./build-player.ps1 -Generic -NoLaunch -Jobs 4` to build the interpreter and standalone checks. The following commands run the LAN protocol over loopback and the native Windows clients against a temporary local Worker. The tests need UDP 21191 and TCP 8787 free on loopback. No Cloudflare login is needed.

```powershell
./build/interpreter/cttr_lobby.exe loopback
Push-Location lobby
try {
    npm.cmd ci
    $env:CTTR_LOBBY_TEST = (Resolve-Path ../build/interpreter/cttr_lobby.exe).Path
    npm.cmd test
} finally {
    Remove-Item Env:CTTR_LOBBY_TEST -ErrorAction SilentlyContinue
    Pop-Location
}
```

After deployment, the same standalone check accepts `wss://` followed by the deployed hostname as its argument. It creates temporary rooms on that server. The eight-seat test sends three track boundaries and a final table twice in the same Grand Prix room. It replays different knockout credits recorded on two cameras, verifies the same eight running totals on every client and checks acknowledgements, retained picks, cleared ready marks and fresh match state. It then verifies host-only cancellation, a missing middle seat, a seven-player restart and a host finishing alone. This tests the network protocol only. Gameplay and lap checks require the disc-backed run below.

To develop locally, run `npm.cmd run dev` in `lobby/` and set `CTTR_LOBBY_URL` to `ws://127.0.0.1:8787`. This is the only supported plaintext WebSocket endpoint.

## Verify the model previews

To check the four mode icons, eight drivers and 24 car previews directly from the US disc, run the following after a private build. The test checks the selector artwork, animated driver poses, rotating car models, mode selection, portrait clicks and car arrows on both the main board and the pause screen.

```powershell
$env:CTTR_RENDER = '1'
$env:CTTR_VIEW = '3840x2160'
./build/private/cttr_menu.exe 'ISO/Crash Tag Team Racing (USA).iso'
```

## Verify an eight-player race on one machine

After running `./build-player.ps1 -Private`, run this from a fresh PowerShell window in the repository root. It opens eight hidden copies with temporary saves and individual cameras. The host chooses Deep Sea Driving. All eight players send separate inputs including steering, clash, weapon and swap commands. The test saves screenshots for each driver and checks for matching simulation state. It requires your own US disc. Change the player count to any number from 2 to 8. Use `--players=2` to check a partially filled room.

```powershell
$env:PS2_WINDOW_HIDDEN = '1'
$env:PS2_PAD_NO_HARDWARE = '1'
$env:SDL_AUDIODRIVER = 'dummy'
$env:CTTR_VIEW = '960x540'
$env:PS2_SCALE = '2'
./build/private/cttr_lobby.exe loopback ./out/private/CTTR.exe 'ISO/Crash Tag Team Racing (USA).iso' ./build/online-test/grid --players=8
```

Append `--mode=race` (default), `--mode=grand-prix`, `--mode=battle` or `--mode=stunt`. Use a fresh output directory for each run. Replace `loopback` with the server's public `wss://` address to test the live relay. Leave the normal speed limit enabled for online tests. To check a different Windows build on the guest side, insert its `CTTR.exe` path before the flags. Use `--wide-guest` to test an ultrawide guest at 1280×540 with 80% HUD size against the 960×540 host.

Add `--full` for a longer timed drive or `--finish` to test finishing, agreeing on results, returning to the same room and starting another match. The fixed driving script can get stuck. Finish tests stop after 60,000 fields (180,000 for Grand Prix) or one hour. A run with eight accelerated players on one PC can take about half an hour. Live races have no finish deadline. Close the test shell afterwards to discard the hidden-window and muted-audio settings.

Add `--drop-guest` to disconnect the final guest during loading before they submit any input. In Race the test checks that the missing driver's autopilot takes the car off the start line. Add `--players=2 --finish` to check a lone host receives eight places. The scripted driver makes periodic recovery inputs after field 12500. With `--players=2 --mode=stunt --drop-guest --finish`, the host plays through the arena timer and reports the result alone. This check skips the rematch.

### Verify Battle Arena mouse aim

Use the hidden-window settings above and fresh output folders. Both players start as gunners on different teams. The scripts move their mice in opposite directions, fire with left click, release capture with F3, move while released and resume with F3. The tests compare the turret updates consumed by both machines and check both directions of each axis. The first run tests regular elevation and the second tests ground marker distance.

```powershell
./build/private/cttr_lobby.exe loopback ./out/private/CTTR.exe 'ISO/Crash Tag Team Racing (USA).iso' ./build/online-test/turret --players=2 --mode=battle --mouse=turret
./build/private/cttr_lobby.exe loopback ./out/private/CTTR.exe 'ISO/Crash Tag Team Racing (USA).iso' ./build/online-test/ground --players=2 --mode=battle --mouse=ground
```

### Verify a Grand Prix and rematch

Use the hidden-window settings above and the same player build on both sides. Run each command with an empty capture folder. With `--finish` alone, the test drives one full Mystery Island cup, then checks that the lobby can start a fresh match without launching new players. Adding `--rematch` explicitly launches both players again and drives the second cup with controller inputs at normal speed. Its screenshots go in the `rematch` subfolder. Allow up to an hour per cup.

```powershell
$env:PS2_NO_LIMIT = '0'
./build/private/cttr_lobby.exe loopback ./out/private/CTTR.exe 'ISO/Crash Tag Team Racing (USA).iso' ./build/online-test/cup-lan --players=2 --mode=grand-prix --finish --rematch
./build/private/cttr_lobby.exe wss://cttr-lobby.cttr-lobby.workers.dev ./out/private/CTTR.exe 'ISO/Crash Tag Team Racing (USA).iso' ./build/online-test/cup-online --players=2 --mode=grand-prix --finish --rematch
```

The test logs placement payouts, knockout bonuses and cumulative totals in grid order, including computer drivers. It verifies all three lap crossings for every player on each track, adds the two parts of the payout independently, compares the resulting ranks with the places received by every client and checks the room code, mode, picks and ready marks after each cup.
