# Performance and replay testing

Use the [portable Windows build](BUILDING.md#portable-windows-package) or [Linux x64 build](BUILDING.md#linux-x64) and complete offline setup before measuring. A headless run without a prepared cache can fall back to the interpreter. In the log, look for a loaded program table and compiled vector programs. The tested US disc produces 258 CPU pages, 137 VU1 programs and four VU0 programs.

## Linux and Windows gameplay checks

The [private disc test](BUILDING.md#verification-and-cleanup) checks a fresh installation, saving, racing and resuming a race. Compare the title, save confirmation and race captures in the test directory. Frame export runs on a single thread. The final replay uses the normal threaded player without frame export. Check the process exit code as well as the frame count to catch graphics driver failures during shutdown.

The v0.3.0 Linux tests used Ubuntu 24.04 x64, X11 under Xvfb, Mesa llvmpipe Vulkan and dummy audio. A separate window run used keyboard input to create a save, then reloaded the Tiki Turbo checkpoint with enhanced graphics at 1280 × 720. Software Vulkan ran below real time with audio underruns. Physical Linux GPU performance, audio hardware and Wayland remain unverified. Windows checks used a GeForce RTX 3080 Ti with Direct3D 12 and Vulkan.

## Race rendering

The race renderer projects track scenery with the camera and matches vehicle geometry separately. It schedules additional draws across each update on supported 120–150 Hz VSync displays. A low audio reserve reduces optional draws. The simulation and audio clocks keep their game speed.

Motion samples follow display time across successive game updates. At 144 Hz a typical update has four or five display slots. The renderer carries the fractional slot into the next update. See the [race report](RACE-RENDERING.md) for verification and limits.

For vehicle QA, capture consecutive fields offline and from both network seats. Inspect wheel contact, silhouettes, turret attachment points and shadows through a turn, a clash and a shot. The renderer keeps the vehicle identity with each packet when matching repeated materials. Complete tire strips follow suspension travel. During a clash, the roster identifies the live vehicle even when the previous cars still have colliders. Floating labels and camera-facing effects use their native update rate so the track projection cannot pull them away from the car on alternate frames. Contact shadows interpolate only when the local camera, vehicle, winding and packet layout agree. Inspect motion separately from throughput because frame export changes scheduling.

On 30 December 2026, two alternating runs per portable build used the same eight-racer Tiki Turbo checkpoint. The PC had a Ryzen 9 5900X, RTX 3080 Ti and 144 Hz display. The player used D3D12, Enhanced graphics, VSync and uncapped interpolation in a hidden 2560 × 1369 client at 150% scaling. The resolved image was 3840 × 2054.

| Measured interval | Before race changes | With race changes |
| --- | ---: | ---: |
| Mean submissions per second | 110.0 | 143.5 |
| Slowest second in each run | 89, 90 | 132, 138 |
| Mean of the two p95 intervals | 16.71 ms | 14.44 ms |
| Mean of the two p99 intervals | 16.73 ms | 17.85 ms |
| Intervals over 20 ms per run | 4, 3 | 8, 7 |
| Longest measured interval | 35.20 ms | 30.32 ms |
| Audio underruns | 0 | 0 |

Submission rate includes interpolated draws. A hidden replay cannot establish the number of frames actually displayed. Long gaps still occur, especially during camera changes. The test excluded the first two seconds and last second of each 24-second run.

A separate check of the smaller portable package with a fresh test profile averaged 138.76 submissions per second. Its slowest second had 122 submissions and its longest interval was 61.08 ms. Audio never ran dry. This single run used a newly generated checkpoint, so it is separate from the paired comparison.

In a separate 960 × 540 gunner replay, the median horizontal offset between interpolated and following game frames at the turret fell from 5.5 pixels to zero across 28 fast-turn samples. During an idle check the mouse-controlled yaw held for 117 fields and changed again on keyboard input.

## Multiplayer rendering

The network player uses the host's upper camera or the guest's lower camera. Both views are still simulated. Only the local view supplies track geometry, vehicle motion and shadow casters for the full-window render. The split-screen cameras have no rearview mirror. Both single and split views skip the low-resolution speed blur. Glow, shadow and rearview passes remain separate.

Run the [local multiplayer test](MULTIPLAYER.md#verify-an-eight-player-race-on-one-machine) with two players and repeat with `--wide-guest`. To exercise interpolation, enhanced lighting and shadows, set `CTTR_RENDER`, `CTTR_GEOMETRY`, `CTTR_WORLD`, `CTTR_GPU`, `CTTR_ADVANCED` and `CTTR_SHADOWS` to `1` before launching. In each profile's `online/logs` folder, look for a `[gpu-world]` entry with a level ID and actors near the starting grid. Inspect both cameras through the countdown, acceleration, turns and a clash. Check for doubled name tags, detached wheels and shadows following the wrong vehicle. Local Split Screen should still show both views.

For timing, set `$env:CTTR_LOBBY_PERF = '1'` before the local test. This disables screenshot capture so that emulation and presentation run on separate threads as in normal play. Each seat gets its own `fields.txt` for emulated fields and `present.txt` for intervals between render submissions. Keep the speed limit enabled. Compare identical field ranges on the same route, excluding startup. A slow guest or network delay can still limit the host's rate. Clear the variable for visual tests.

A matched Deep Sea Driving run used two hidden 1920 × 1080 clients on one Ryzen 9 5900X with a GeForce RTX 3080 Ti. Both used Direct3D 12, 3× internal scale, enhanced lighting and shadows, 60 FPS pacing, VSync off and dummy audio. The tests stopped at field 9000. All 52 race state checks matched across builds. The table covers fields 6400–8960, aligning the two logs by elapsed time from the end of each run.

| Host measurement | Before | With local camera and rendering fixes |
|---|---:|---:|
| Render submissions per second | 50.75 | 59.77 |
| 95th percentile submission interval | 35.38 ms | 16.72 ms |
| 99th percentile submission interval | 45.94 ms | 19.38 ms |
| Intervals longer than 33.4 ms | 183 of 2560 | 8 of 2559 |

The longest host interval after the fixes was 75.84 ms. The guest averaged 59.78 submissions per second. These figures measure local render pacing. They do not measure display latency or performance over the internet.

## Interpreter and portable setup

Earlier matched 60 FPS checks used a hidden 1280 × 720 client, 4K Enhanced rendering, VSync off and the same disc. Each covered fields 5600 through 5840 and excluded the first 60 presentation intervals from the rates. The portable setup took 112 seconds on the test PC.

| Route | Interpreter submissions/s | Prepared portable submissions/s | Audio underruns |
| --- | ---: | ---: | ---: |
| Midway entrance | 9.41 | 59.81 | 38 → 0 |
| Tiki Turbo | 18.44 | 59.87 | 31 → 0 |

## Repeat a test

For online input timing, check each player's game log for `[grid] online input delay`. Both sides should report the same value. See [multiplayer buffering](MULTIPLAYER.md#how-synchronization-works). For stutter diagnosis, use `$env:PS2_HITCH_LOG = '24'` in the test shell. Network waits and Direct3D 12 TFX pipeline creation over one third of the threshold are logged separately. Compare the same course and settings first in a fresh test profile and then using its existing graphics cache. Keep the two sets of timing logs separate. Use `Remove-Item Env:PS2_HITCH_LOG` after profiling.

Run from the checkout with your own US ISO. The helper uses `out/CTTR/CTTR.exe` and `ISO/Crash Tag Team Racing (USA).iso` by default. Override them with `--exe` and `--iso`. Preparation generates a test save and checkpoint under `build/benchmark/fixture/`. It refuses to overwrite an existing fixture.

```powershell
./build-player.ps1
./out/CTTR/CTTR.exe --optimize --disc "ISO/Crash Tag Team Racing (USA).iso"
python -B player/tests/midway.py --prepare
python -B player/tests/midway.py --scene race --client 2560x1369 --runs 2
python -B player/tests/midway.py --runs 1
python -B player/tests/midway.py --mouse-pans --client 2560x1369 --runs 1
```

The race checkpoint is created on the first race run. Use `--compare "path/to/previous/CTTR.exe"` to alternate builds. Prepare both caches first. Use `--cold` for a fresh graphics cache per run, `--preset standard` for standard graphics, or `--extended` for a longer Midway route. Use `--play` to explore a disposable copy interactively.

Each run writes a timestamped directory under `build/benchmark/`. Check `inputs.txt` for the build and fixture hashes, `results.csv` for rates and audio, and each trial's `present.txt`, `fields.txt` and `run.log` for individual events. `--visible` enables display measurements where supported. `--verify` captures separate images and compares them byte for byte when a reference is supplied. Use it only when the image should be unchanged. Leave out `--client` for visible runs and image checks.

Keep captures, save states and generated programs private. Report hardware, settings, build ID, route, interval statistics and audio underruns with any performance claim.
