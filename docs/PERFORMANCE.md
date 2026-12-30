# Performance and replay testing

Use the [portable Windows build](BUILDING.md#portable-windows-package) and complete offline setup before measuring. A headless run without a prepared cache can fall back to the interpreter. In the log, look for a loaded program table and compiled vector programs. The tested US disc produces 258 CPU pages, 137 VU1 programs and four VU0 programs.

## Race rendering

The race renderer projects track scenery with the camera and matches vehicle geometry separately. It schedules additional draws across each update on supported 120–150 Hz VSync displays. A low audio reserve reduces optional draws. The simulation and audio clocks keep their game speed.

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

## Interpreter and portable setup

Earlier matched 60 FPS checks used a hidden 1280 × 720 client, 4K Enhanced rendering, VSync off and the same disc. Each covered fields 5600 through 5840 and excluded the first 60 presentation intervals from the rates. The portable setup took 112 seconds on the test PC.

| Route | Interpreter submissions/s | Prepared portable submissions/s | Audio underruns |
| --- | ---: | ---: | ---: |
| Midway entrance | 9.41 | 59.81 | 38 → 0 |
| Tiki Turbo | 18.44 | 59.87 | 31 → 0 |

## Repeat a test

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
