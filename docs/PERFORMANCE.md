# Midway performance baseline

The [maximized mouse tests](#fast-mouse-turns-in-the-maximized-park) cover the latest local player. The [D3D12 offload tests](#d3d12-offload-tests) and [144 Hz park tests](#144-hz-park-tests) cover the preceding builds. The first comparison below records the earlier shadow and geometry changes.

Measured 29 December 2026 on the Windows accelerated player. **The optimized build submitted 12.6% more frames per second on the warmed 4K Enhanced route.** The busy bridge improved 9.1%. Across three warm runs, the number of intervals longer than 20 ms fell from 14 to 2. The simulation rate and graphics preset stayed the same.

| Warm Enhanced, median of three trials per build | Before | Optimized |
| --- | ---: | ---: |
| Renderer submissions per second, full measurement window | 94.70 | 106.60 |
| Renderer submissions per second, bridge and plaza approach | 82.17 | 89.68 |
| 95th percentile interval | 17.15 ms | 16.72 ms |
| 99th percentile interval | 18.78 ms | 17.20 ms |
| Longest interval per trial, median | 25.40 ms | 17.87 ms |
| Intervals over 20 ms per trial, median | 5 | 0 |
| Minimum audio buffer per trial, median | 65 ms | 67 ms |
| Audio underruns across all three trials | 0 | 0 |

The longest measured warm gaps across all three trials were 28.00 and 22.05 ms respectively. Individual optimized trials measured 106.41 to 106.65 submissions/s, compared with 92.54 to 96.14 before. All six replays completed 720 game frames and 718 interpolated midpoints, delivered 24.02 seconds of audio and dropped zero samples. The renderer used the saved time for additional interpolated draws.

![Median renderer submissions per second as the player crosses the bridge and rotates the camera](midway-cadence.svg)

The [trial data](midway-baseline.csv) includes the first pair, which started with an empty graphics cache for the old player and a populated cache for the new one. It is labelled `initial` and excluded from the warm comparison. The following three pairs used the same populated cache. The separate `fresh` check starts each build with its own empty graphics cache.

## First visits and other scenes

| Spot check | Original submissions/s | Optimized submissions/s | Original p99 | Optimized p99 |
| --- | ---: | ---: | ---: | ---: |
| Midway Enhanced with fresh graphics caches | 92.97 | 104.38 | 25.92 ms | 27.34 ms |
| Midway Standard | 109.80 | 112.66 | 17.17 ms | 17.22 ms |
| Tiki Turbo Enhanced after warm-up | 104.01 | 105.87 | 17.35 ms | 17.32 ms |

Each row is one matched pair. Use these as checks for side effects. More trials are needed to measure small differences.

**The first visit still stutters.** With fresh caches the number of measured gaps over 20 ms fell from 37 to 29, but the 99th percentile increased. In the optimized run, 25 of those 29 gaps occurred in seconds [2, 4). The longest gap in the first two seconds was 55.29 ms. Renderer startup took about 1.09 seconds per build with empty caches, compared with about 0.27 seconds when warm. Startup is separate from the timed route.

On Standard the optimized trial had one 20.71 ms gap. The original had none over 20 ms. Tiki Turbo used the same synthetic slot and a checkpoint with eight racers. The first pair was used to populate the race cache. The warmed pair had four gaps over 20 ms before and seven after, with nearly identical p99. All 24 sampled race images matched byte for byte.

## What changed

At the entrance the renderer selected 59,929 static shadow triangles. 54,881 lay outside the camera view. They can still cast shadows. Previously the renderer tested the camera visibility of every triangle for a diagnostic count, copied all nearby static triangles and projected the entire list for both sun maps.

* [Shadow geometry](../native/gpu_geometry.hpp) now indexes contiguous groups of up to 32 static triangles per tile once per level. Each group has world-space bounds for lamps and projected bounds for the fixed sun axes. Nearby tiles contribute ranges of original triangles. A group can be skipped only when its bounds fall wholly outside the relevant light region. Surviving faces retain their order and the original clipping tests. The 176-unit tile radius, off-camera shadows, dynamic meshes, history fallback and map resolutions remain in use.
* [The draw pass](../native/gpu_draw.hpp) reads character geometry directly. It counts off-camera triangles only for diagnostics. The [world test](../player/tests/world.cpp) checks indexed output against a full triangle walk for 302 sun projections and lamp positions, including partial groups, crossing triangles, a distant tile and level changes.
* [Geometry interpolation](../native/geometry.hpp) represents stationary scenery by one range of vertices before the on-foot shadow mask. It projects that range directly for extra draws. With matching camera poses it restricts UV matching and material scans to the actor region. A verified strip supplies the shared vertex motion without repeating UV searches across its seams. The camera fit fallback and the kart motion path remain available.

Both changes preserve the graphics settings. The visual checks sampled 24 images at 3840 × 2160 on the Midway route. Each original and optimized pair matched byte for byte.

## Test environment

* AMD Ryzen 9 5900X, 32 GB RAM, GeForce RTX 3080 Ti, Windows driver 32.0.16.1692, display reported at 144 Hz.
* Release build, D3D12, 6× scale, 3840 × 2688 GS target, 3840 × 2160 output and a hidden 1280 × 720 window surface. VSync used FIFO with uncapped geometry interpolation enabled. The surface size and display mode match the observed launcher log. The hidden window allows repeatable input without taking focus.
* [Enhanced preset](../native/gpu.psd1), 16× anisotropic filtering, world lighting, GPU shadows, texture mips, postprocessing, sound at normal speed and no time stretching. The replay uses the same disc and cached track meshes for both builds.
* The reference is the installed executable captured before the edits. The working tree already contained local changes at revision `8162c57`, so rebuilding that revision alone may give a different reference. The local backup is `local/hub-perf/before.exe` with its matching `shaderc_shared.dll`. The updated launcher binary is `local/CTTR-Windows/CTTR.exe`. To roll back this installation, close the player and copy that original executable back as `CTTR.exe`. A later build will reinstall the then-current source.

| Local artifact | SHA-256 for this measurement |
| --- | --- |
| Original player | `2ed2a344be0d4e8d2db7da4970c2a1f1ca585429af4230c9887bef8583219289` |
| Optimized player | `ba199bcc47a93342f0f2276de507da5d9cd432f47a95825903791376f361fbab` |
| PERF save | `8fbd8b5655e96241ab444b03d2e31628f2446e073d340c4201cb360d5f8bc199` |
| Midway state | `39af2b71aede19444095161f471b8b302ca3b57392ecca83cb91e5c4bce8df54` |
| Race state | `575c17a1f4edf1bc37d717543b217c5444dcb1b5a3db5705bdde820678e18c6d` |

## Repeat the test

Use the [accelerated Windows player](BUILDING.md#accelerated-windows-build), Python 3.10 or later, D3D12 and a verified US 1.00 disc. Run from the repository root. The default paths are `local/desktop-win/CTTR.exe` and `ISO/Crash Tag Team Racing (USA).iso`. Pass `--exe` or `--iso` for other locations. The script [player/tests/midway.py](../player/tests/midway.py) clears inherited CTTR and PS2 environment overrides in child processes. It does not import normal profiles, change saved graphics preferences or write to the launcher's save slots.

### Prepare once

```powershell
python player/tests/midway.py --prepare
```

Preparation boots a new game with a temporary profile, generates a synthetic save named **PERF** and boots that save twice to inspect progress and enter the park. It rebuilds the internal page checksums and PC save wrapper. The normal autosave runs in a throwaway profile. The script refuses to replace an existing fixture. If game state serialization changes, archive the old folder locally and prepare a new one. Use the same checkpoint for both builds in each comparison.

| File under `local/hub-benchmark/fixture/` | Purpose |
| --- | --- |
| `saves/slot-1.sav` | Portable PC test save for the verified US version |
| `midway.state` | Exact game state at field 5600, just inside the entrance |
| `frame_03400.ppm` | Inspect the progress board before trusting a new fixture |
| `frame_05600.ppm` | Check spawn location, camera direction and crates |

The game showed **100%** with 5/5 secrets, 34/34 Die-O-Ramas, 74/74 missions, 15/15 tracks, 4/4 arenas, 8/8 minigames, 142/142 power crystals, 24/24 vehicles, 16/16 outfits and 5/5 chicken challenges. The save includes 99,999 coins. Its synthetic flags and completion order make it suitable for a busy endgame park. Individual mission scripts, progression transitions and every unlock interaction have not been tested. Keep saves, checkpoints, screenshots, executables, disc data and logs private under `local/`.

For manual inspection, run `python player/tests/midway.py --play`. This opens the game at the checkpoint with a disposable copy of the slot. Changes in that session disappear on exit.

### Compare a change

Before rebuilding, preserve the current executable and its matching runtime DLL in a new local directory. Replace the sample directory name for each comparison.

```powershell
$before = New-Item -ItemType Directory -Path local/midway-before-01 -ErrorAction Stop
Copy-Item local/desktop-win/CTTR.exe, local/desktop-win/shaderc_shared.dll -Destination $before
# Build the candidate with the same toolchain and configuration.
./build-player.ps1 -NoLaunch -Jobs 8
$reference = Join-Path $before 'CTTR.exe'
python player/tests/midway.py --runs 1
python player/tests/midway.py --compare $reference --runs 3 --verify
```

The first run warms the graphics cache. If either build introduces new shaders, also warm that executable with `--exe`. Keep the machine idle, the same display connected and the same refresh rate, driver and power settings. For each pair the script reverses launch order from the previous pair. For a first-visit check or the other graphics preset, run the following separately.

```powershell
python player/tests/midway.py --compare $reference --cold --runs 1
python player/tests/midway.py --preset standard --runs 1
python player/tests/midway.py --compare $reference --preset standard --runs 3
```

`--cold` creates a fresh player graphics cache per trial. It leaves the driver and OS caches intact and still prepares the track meshes. Never clear a player's caches to run this check. Standard keeps 4K and interpolation, with the enhanced switches off and anisotropic filtering set to 0.

For a longer check, run `python player/tests/midway.py --extended --runs 1`. This adds four 12-second camera passes with jumps and attacks and runs to field 9920. The presentation window becomes [2, 71) seconds and the audio window becomes [5720, 9860) fields. Compare extended runs to other extended runs. Image checks still sample the original route.

Use `--visible --runs 1` to show the scripted walk in a normal window. Leave the game controls alone until the replay closes. Preparation and separate image captures stay hidden. Run both builds with the same window visibility. A visible FIFO swap chain can spend time waiting on the monitor that a hidden surface avoids.

### Check a race

```powershell
python player/tests/midway.py --scene race --runs 1
python player/tests/midway.py --scene race --compare $reference --runs 3 --verify
```

The first invocation after preparing the save uses **Drive the Tracks** to enter Tiki Turbo at normal speed with the first car. It creates `fixture/race.state` and `fixture/race.ppm`. The 24-second replay holds acceleration and sends Triangle and Circle inputs. Use `--play --scene race` to try the same starting point manually. `race_opening_s` is the [2, 9) second interval for this route. The combined baseline CSV uses `opening_s` for both that interval and the Midway bridge. It also includes the full run's additional draw count from the log.

### Read the outputs

Each run writes to `local/hub-benchmark/YYYYMMDD-HHMMSS/`. Save the CSV and the build identities with any proposed change. Raw logs can include machine paths and device names.

| Output | How to use it |
| --- | --- |
| `inputs.txt` | Preset, cache policy and SHA-256 identities for the executables, slot and state |
| `results.csv` | One row per build per trial, in execution order |
| `display.csv` | Completed flips and missed refreshes for visible D3D12 windows with valid DXGI statistics |
| `<trial>-<build>/present.txt` | Consecutive renderer presentation intervals in milliseconds, including pacing |
| `<trial>-<build>/fields.txt` | Guest refresh timing, waits and audio reserve |
| `<trial>-<build>/run.log` | Check the device, scale, state, Midway casters, geometry totals, audio and final frame |
| `captures-<build>/` | Optional unpaced PPM frames and `frames.sha256`. Allow about 1.2 GB for both builds |

* The Midway script replays fields 5600 to 7040, about 24 seconds at 59.94 Hz. It moves right, crosses the bridge, turns the camera both ways across the plaza and performs two jumps and an attack. Inputs and capture fields live at the top of the script.
* `presents_s` is 1000 divided by the mean interval ending in seconds [2, 23). `bridge_s` uses [2, 9). The first two seconds and the last second are excluded to separate initialization and shutdown. `startup_max_ms` reports the longest gap in the first two seconds separately.
* `min_presents_s` is the lowest count in any full one-second bin in the measurement window. `bridge_p95_ms` measures the 95th percentile of intervals in the busy approach. On a race the equivalent column is `race_opening_p95_ms`.
* `cpu_pct` uses the process CPU time divided by wall time in the same fields as the audio measurement. `peak_cpu_pct` takes the highest ratio in consecutive blocks of 60 fields, about one second each. The title bar uses the same units with its own one-second boundaries. A reading of 200% means the player used two CPU seconds per second across all its threads. Windows accounts for CPU in coarse increments, so individual fields can be misleading.
* `p95_ms` and `p99_ms` use the nearest rank within a trial. `max_ms` is the longest measured gap and `over20` counts gaps above 20 ms. Summarize repeated trials with the median of each column and also inspect individual maxima.
* `min_audio_ms` is the lowest reserve in fields [5720, 6980). `underruns` covers the entire replay. Check game frames, midpoints, audio duration, dropped samples and silent gaps alongside throughput.
* The timing hook in [gpu_pass.hpp](../native/gpu_pass.hpp) runs immediately before presentation. It includes interpolated draws and pacing. Actual monitor scanout, input latency and simulation speed require separate measurements. The player can reduce extra draws when audio runs low.
* `--verify` does a separate unpaced replay and compares both fields at twelve checkpoints. Capture uses a different scheduling path. The sampled images cannot verify every optional high-refresh frame, visible-window pacing or every camera angle.

## Follow-up on park CPU spikes

The 4K Enhanced Midway walk repeatedly showed high CPU usage while the camera faced the crowded bridge. With three draws for each game update, matching the geometry delayed the first draw. The renderer then submitted the next two close together. This produced a repeating 16.7, 8.3, 8.3 ms pattern even when the game clock kept up.

The [interpolator](../native/geometry.hpp) now looks up texture coordinates only when a match can affect an on-foot vertex. It still checks all copies at a material seam when a match is needed. The [display budget](../native/display.hpp) can space three draws in thirds of a game update, with the camera, characters and shadows sampled at the corresponding times. The 60 FPS setting and the low-audio safeguards remain available. On Windows the two pacing threads use independent high-resolution timers where supported. The player also [widens guest numbers directly](../recomp/numbers.hpp) and [unpacks common interleaved vertex streams](../player/runtime/src/vif_vertices.hpp) a whole vector at a time.

This comparison starts with the optimized executable from the earlier baseline (`ba199bcc…`). The updated executable is `8c5897e993a6a06771f8a97d869d9ad0faac6efc6f42de30ae72435c6ba277e8`. The builds alternated order on the same machine with the same warm cache, PERF checkpoint and controls. Compare within this set because background activity differed from the earlier measurements.

| Median of three hidden trials per build | Before | Updated |
| --- | ---: | ---: |
| CPU across the route | 181.9% | 160.3% |
| Peak CPU over 60 fields | 215.3% | 193.4% |
| Renderer submissions per second | 101.26 | 104.40 |
| Fewest submissions in a second | 83 | 89 |
| Bridge 95th percentile interval | 17.30 ms | 13.19 ms |
| Full route 99th percentile interval | 17.78 ms | 16.69 ms |

Across the three timed windows, intervals over 20 ms fell from 16 to 1. Neither build ran out of audio. The bridge still averaged about 90 submissions per second after the change. The new timing distributes the work more evenly there. It cannot guarantee the full 144 Hz in every view.

One visible pair used the same route with a 1280 × 720 window, 4K resolve and 144 Hz FIFO. Peak CPU fell from 212.3% to 181.0%, the slowest second rose from 86 to 89 submissions, and p99 fell from 17.37 to 13.61 ms. The old player had four gaps over 20 ms and the new one had none during the measurement window. Both had a roughly 26 ms gap during startup. The visible result is a single comparison and is excluded from the hidden medians.

The local trial directories under `local/hub-benchmark/` are `20261229-222322` (hidden) and `20261229-222557` (visible). The reference executable for these trials is `local/spikes/CTTR.exe`. To repeat the visible comparison, run `python player/tests/midway.py --visible --compare local/spikes/CTTR.exe --runs 1`.

The final player matched all 24 original 4K samples byte for byte in the separate capture test. That test exercises the original and midpoint images. It does not sample the optional one-third and two-thirds poses used in a paced window.

The installed player also completed the 72-second extended route (`20261229-222733`). Peak CPU was 190.3% and the slowest second had 88 submissions. One gap reached 20.52 ms during the 69-second measurement window. The audio reserve stayed at or above 67 ms with zero underruns.

## 144 Hz park tests

The bridge pushes roughly 140,000 to 156,000 packed vertices through the camera and material processing for an update. Looking away can cut that to 50,000 to 70,000. The NTSC game produces about 30 new pictures per second on foot. At 144 Hz the player renders about 4.8 pictures per update. Each goes through the GS drawing code, depth and lighting passes and the final resolve. The 6× scale in each axis gives 36 times the internal pixel count of the 640 × 448 scene.

The previous renderer divided the work into two field budgets. Matching happened in the first field and the second field could have time left over. The new path budgets the whole on-foot update at 120–150 Hz with VSync and uncapped interpolation. It carries fractional refresh slots forward and gives them back when late. Low audio reserve still suppresses extra draws. The original game clock is unchanged.

Two CPU workers overlap scene projection and directional shadow preparation with GS submission. A pair of scratch buffers lets the next pose reuse the current packet. Clipped vertices are restored from the source, and animated colors are evaluated from the two original samples. D3D12 uses a third FIFO buffer in this refresh range. This adds room for one more queued picture, which can add up to a refresh of latency. At 144 Hz a refresh takes 6.94 ms.

The title bar sums CPU time across the whole process. On the 24-thread Ryzen 9 5900X, 200% corresponds to two logical processors' worth of time, about 8.3% of total scheduling capacity. One busy submission thread can still miss a deadline. Parallel rendering uses more CPU time in a second while getting more frames onto the display.

### Measurements

These are individual warmed Enhanced trials on the same machine. The player kept the 3840 × 2688 internal target, 3840 × 2160 resolve, 16× anisotropic filtering and all Enhanced effects. The desktop window was 1280 × 720. The disposable replay leaves personal saves and settings alone.

| Renderer metric in the paired background run | Previous | New |
| --- | ---: | ---: |
| Bridge submissions/s | 84.16 | 128.04 |
| Route submissions/s | 95.23 | 135.96 |
| Slowest second | 78 | 120 |
| 99th percentile interval | 17.06 ms | 15.55 ms |
| Gaps over 20 ms | 3 | 7 |
| Peak process CPU | 210.5% | 275.6% |
| Minimum audio reserve | 62 ms | 53 ms |
| Audio underruns | 0 | 0 |

Local trial `20261229-224707` compared the previous installed executable in `local/park144/CTTR.exe` with the new accelerated build. The CPU cost per submitted frame on the route fell from about 18.7 to 17.2 ms summed across threads. Other programs were active. The 99th percentile improved, but the longest gap grew from 22.07 to 26.44 ms.

Visible tests record actual completed presentations separately because the FIFO can absorb uneven submission intervals. `CTTR_SCAN_LOG` enables DXGI counters for `--visible`. The benchmark calculates the difference between monitor refreshes and completed flips, using the monitor clock for elapsed time. Missing or incomplete statistics leave the corresponding measurement blank.

The visible comparison in `20261229-224042`, before the last packet reuse and depth checks, went from 89.73 to 143.19 bridge submissions/s. DXGI reported 143.05 FPS on the bridge and 143.53 FPS over the full measurement window. A 72-second repeat under heavier load in `20261229-224218` managed 133.90 displayed FPS on the bridge. The display counters stopped advancing for parts of that run. It had one audio underrun at field 7706 and no reliable full-route display rate. These trials show why a steady 144 FPS cannot be assumed from a short replay.

The final 72-second background replay (`20261229-224840`) averaged 133.36 submissions/s in the measured window and 120.38 on the bridge. The slowest second had 84 submissions. There were 132 intervals over 20 ms, a 36.96 ms maximum and a 45 ms minimum audio reserve. Audio never ran dry. A separate Tiki Turbo check measured 81.91 submissions/s on this build (`20261229-224954`) and 72.08 on the previous build (`20261229-225034`). Neither race run had an audio underrun. Concurrent system load varied, so the race numbers are spot checks.

### Image checks

The final accelerated executable matched the saved hashes of all 24 original and midpoint 4K captures. In two separate diagnostic runs, 625 interpolated samples also matched freshly computed poses and packet bytes at the same fractions. The comparison covered thirds, quarters and fifths. The diagnostic performed extra serial work and is excluded from all timing comparisons. Both the generic and accelerated Windows builds passed all 29 CTest checks.

To repeat the paired renderer test, run `python player/tests/midway.py --compare local/park144/CTTR.exe --runs 1`. Add `--visible` for DXGI measurements or `--extended` for the 72-second route. The previous binary predates the DXGI logging option.

## D3D12 offload tests

The 144 Hz target allows 6.94 ms between displayed frames. The original game supplies a new picture every two NTSC fields on foot, about 30 times per second. At 144 Hz, the player processes the scene about 4.8 times per original picture. Each pose has different projected positions. The CPU still decodes the game's packed draw commands, tracks texture and depth state, and submits the draws in order. The busiest view has more than twice the vertex count of several quieter views on the same route.

The CPU meter sums process time across threads. A reading of 200% means two logical processors' worth of time. A late render thread can miss a refresh even with other cores idle. Comparing CPU time per submission helps distinguish a cheaper frame from a lower rendering rate.

* [Opaque vertex lighting](../native/materials.hpp) now uses integer arithmetic in the D3D12 vertex shader when the CPU light pass does not need the intermediate colors. The adjustment happens before interpolation and preserves alpha.
* The [D3D12 renderer](../player/pcsx2-gs/pcsx2/GS/Renderers/DX12/GSDevice12.cpp) stores the static shadow mesh in GPU memory once per level. It draws adjacent active tiles together and retains off-camera casters. The [shadow vertex shader](../native/shadow_vs.inc) projects the same positions for both sun maps and projects local geometry for the six lamp views. It matches the original division rounding for the two sun spans at shadow texel boundaries.
* The [caster worker](../native/world.hpp) can stage moving geometry while the rendering thread processes opaque draws. Each mapped slot is protected by the last command fence that used it. If all slots are busy or the geometry exceeds the slot size, the regular vertex stream handles the full draw. Other backends and devices without the projection pipeline retain CPU projection.
* The [packed strip decoder](../player/pcsx2-gs/pcsx2/GS/GSState.cpp) checks fixed state and worst-case capacity once for ordinary upscaled triangle strips. Every vertex still passes through the same scissor, degeneracy and index logic. Three alternating short trials of the GPU build with and without this change measured a median of 18.57 and 19.07 ms of process CPU time per bridge submission respectively.

### Results at 144 Hz

These are median results from three paired 4K Enhanced replays on the same PC. The timed portion covers seconds 2 to 23, with the bridge measured over seconds 2 to 9. Each pair ran the previous launcher build first. The game used the same saved state, inputs, 6× scale, full shadow coverage, effects and FIFO refresh setting. Other applications were active. The trial IDs are `20261229-230536`, `20261229-230718` and `20261229-230809` under `local/hub-benchmark`.

| Metric | Previous | GPU offload |
| --- | ---: | ---: |
| Bridge submissions/s | 114.30 | 139.69 |
| Full route submissions/s | 131.23 | 142.17 |
| Slowest second, submissions | 83 | 128 |
| CPU time across threads per submission | 16.74 ms | 15.44 ms |
| Peak one-second CPU reading | 269.3% | 277.9% |
| 99th percentile submission interval | 23.80 ms | 15.84 ms |
| Intervals over 20 ms across all three runs | 143 | 29 |
| Audio underruns across all three runs | 0 | 0 |

These measurements do not establish a 144 FPS lock. The launcher can spend the saved CPU time on more poses. The three updated bridge runs measured 139.41 to 142.46 submissions/s. The worst individual second still fell to 105, and the longest gap went from 35.90 to 42.49 ms. The windows ran without taking focus. DXGI statistics repeatedly stopped advancing while the windows were covered, so these figures describe renderer submissions. A separate pair on the 60 Hz display was excluded.

The 72-second background replay `20261229-231041` averaged 142.70 submissions/s over the 69-second measurement window and 141.80 on the bridge. The slowest second had 126 submissions. The 99th percentile interval was 15.53 ms, the longest interval was 34.52 ms, and 21 intervals exceeded 20 ms. The audio buffer reached a minimum of 47 ms with no underruns.

The final accelerated executable matched all 24 Midway and all 24 Tiki Turbo reference images byte for byte at 3840 × 2160. The sample manifests are in `local/gpu144/final` and `local/gpu144/race`. Both Windows builds passed all 29 CTest checks. The [world tests](../player/tests/world.cpp) include contiguous and separated tile ranges, level changes, packed shadow data, projection parameters and insufficient upload capacity.

The previous executable is saved as `local/gpu144/CTTR.exe`. To repeat the comparison, run `python player/tests/midway.py --compare local/gpu144/CTTR.exe --runs 3 --verify`. For a scanout measurement, add `--visible` and leave the window unobstructed on the 144 Hz display.

## Fast mouse turns in the maximized park

The previous build reached **59.6 FPS** in a fast mouse turn with **78% CPU, 11% GPU and 89 ms of buffered sound** in the title bar. The camera advanced by more than 31.8° between successive game pictures. The renderer classified that change as a cut and skipped interpolation. It kept presenting at about 60 fields per second, with only about 30 new game pictures. The right stick limits turn speed, so the stick replay missed this case.

The [camera code](../native/pose.hpp) now checks whether a recent mouse movement and both camera poses describe an orbit around the same point. It checks the on-foot camera identity, level, lens, angle, radius and pivot drift. For a valid turn, the [renderer](../native/geometry.hpp) follows the arc and reprojects geometry and shadow volumes from the nearer picture when available. It restores the matching texture pages for each picture. Large jumps that fail these checks still skip interpolation.

Low audio reserve could also hold the park near 60 FPS until the queue recovered to 82 ms. At 120–150 Hz, the [park timing code](../native/menu_timing.hpp) now caps each game picture at two draws below 40 ms, three below 50 ms and four below 62 ms. Normal scheduling resumes at 62 ms. This keeps the audio safety margin while allowing faster recovery.

### Visible 4K mouse replay

One player ran at a time on the 144 Hz desktop, maximized with the FPS title bar. Windows reported a 3840 × 2053 physical client and a 2560 × 1369 logical surface at 150% scaling. The Enhanced preset used the same 3840 × 2688 GS target and 3840 × 2054 resolve in both runs. The same test save and 15-second keyboard and mouse script drove both builds, with the older build first. Input polling can vary between runs. The comparison covers seconds 2 through 14, excluding the last second.

| Metric | Previous | Mouse fix |
| --- | ---: | ---: |
| Displayed FPS from DXGI counters | 90.50 | 143.97 |
| Missed refresh intervals out of 1,727 | 642 | 1 |
| Slowest second by renderer submissions | 59 | 143 |
| 99th percentile submission gap | 28.96 ms | 14.95 ms |
| Submission gaps longer than 20 ms | 95 | 0 |
| Audio underruns | 0 | 0 |

Another maximized run of the updated executable averaged **136.29 displayed FPS** with a 57.7 ms submission gap and a temporary drop in audio reserve. A steady 144 FPS in every run remains unproven. Both Windows builds passed all 29 tests. All 24 ordinary 4K Midway reference captures matched byte for byte. Fast pans now contain new intermediate views.

The previous player is backed up as `local/pan144/CTTR.exe`. The two visible logs and title readings are under `local/pan144/pair-CTTR` and `local/pan144/pair-new`. The separate run is under `local/pan144/max1`. For a hidden submission test with the same logical dimensions, use the prepared fixture described above. The previous binary predates the hidden client size option.

```powershell
python player/tests/midway.py --mouse-pans --client 2560x1369 --runs 1
```

The hidden test measured 143.86 submissions/s. A separate hidden run using the installed executable with `--client 3840x2053` measured 143.75 submissions/s and 215.4% peak CPU without an audio underrun. These runs measure renderer throughput. Only the visible runs above establish displayed FPS.

## Next investigation

The earlier optimized player also completed a 72-second Midway run through field 9920. In its 69-second measurement window it averaged 108.07 submissions/s with a 17.26 ms p99, an 18.08 ms maximum gap and a 67 ms minimum audio reserve. Audio never ran dry. This longer run had no paired original run.

A previous launcher log recorded about 90 ms of silence around field 7738. The earlier extended replay had 75 ms of audio buffered at that field. Different inputs and session history make it difficult to identify a common cause for the two dropouts.

1. For a first-visit hitch, repeat the fresh-cache pair several times and record D3D12 shader and pipeline creation times against the presentation log. Compare field-by-field with a warmed pass. The timing pattern suggests first-use work, but the current measurements do not identify which call caused a stall.
2. For a slowdown that recurs after a long session, keep the same save, turn route and cache, then capture a checkpoint just before the visible hitch. Extend the replay through the affected area. Record visible-window presentation and audio together. Compare render time, producer waits and the minimum audio reserve before touching the interpolation budget.
3. For each optimization, keep the executable hashes and input state fixed across trials where appropriate. Change one thing at a time. Compare both the bridge and full route, the 99th percentile, counts over 20 ms, audio and sampled pixels. Treat a faster average with more long gaps or less audio reserve as a reason to investigate. Repeat borderline cases on another machine.

The regression suite passed all 29 tests on both Windows builds, including world geometry, scene animation, menu performance, presentation, saves and launch checks.

```powershell
ctest --test-dir local/desktop-win --output-on-failure
ctest --test-dir local/desktop-generic --output-on-failure
```
