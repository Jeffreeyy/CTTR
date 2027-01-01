"""Disc-backed Midway benchmark. See docs/PERFORMANCE.md. Never use a live profile."""
import argparse
import csv
import hashlib
import math
import os
from pathlib import Path
import re
import statistics
import struct
import subprocess
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import saves

BASE = ROOT / "build/benchmark"
FIXTURE = BASE / "fixture"
SLOT = Path("saves/slot-1.sav")
START, END = 5600, 7040
MENU = ("2190:start:5", "2510:start:6", "2730:cross:6", "3010:cross:6")
AXES = ("5630:lx:255:63", "5693:ly:0:377", "6080:rx:225:335",
        "6450:rx:40:240", "6700:rx:255:335")
BUTTONS = ("6250:cross:8", "6490:square:6", "6880:cross:8")
# Mouse deltas use the on-foot orbit, unlike the bounded right stick.
MOUSE_PANS = """5630 key 0 D 63
5693 key 0 W 105
5745 motion 0 x 44 31
5785 motion 0 x 135 100
5890 motion 0 x -135 100
6000 motion 0 x 165 80
6090 motion 0 x -165 80
6180 motion 0 x 200 62
6250 motion 0 x -200 67
6330 motion 0 x 55 78
6415 motion 0 x -25 80
"""
# Sample both fields at each checkpoint to exercise interpolation as well.
CHECKPOINTS = (5677, 5795, 5989, 6101, 6201, 6349, 6577, 6651, 6753, 6801, 6947, 7039)
CAPTURES = tuple(t for n in CHECKPOINTS for t in (n-1, n))


def page_crc(data):
    # CRC-32/MPEG-2 inside each game page. The PC wrapper has its own CRC.
    c = 0xffffffff
    for byte in data:
        c ^= byte << 24
        for _ in range(8):
            c = ((c << 1) ^ (0x04c11db7 if c >> 31 else 0)) & 0xffffffff
    return struct.pack("<I", c)


def pages(data):
    for i in range(0, len(data), 1020):
        page = data[i:i+1020]
        yield page + page_crc(page)


def identifier(name):
    value = 0
    for c in name.encode("ascii"):
        value = (value*31 + c) & 0xffffffff
    return value


def complete(blob):
    """Build a synthetic fixture from the US player's own new-game record."""
    saves.checked_files({"slot-1.sav": blob})
    record = blob[12:]
    data = bytearray(b"".join(record[i:i+1024][:-4] for i in range(0, len(record), 1024)))
    if (b"".join(pages(data)) != record or record[:8] != bytes.fromhex("791b86a31aec275e")
            or data[0x698:0x69c] != bytes.fromhex("90118f94")):
        raise ValueError("Unexpected game record or bad page checksum")

    def word(offset, value):
        struct.pack_into("<I", data, offset, value)

    # All offsets below exclude page checksums. Retain the game's own IDs,
    # settings, conversation table and sound data. Zero means available in
    # the 66-entry multiplayer lock table.
    data[20:56] = b"PERF".ljust(36, b"\0")
    data[60:69] = bytes(9)
    for offset, value in ((0x58, 99999), (0x5c, 142), (0x60, 99999), (0x64, 142), (0x9c, 1)):
        word(offset, value)
    for i in range(42):
        struct.pack_into("<II", data, 0x2f8+8*i, 0, 1)
    for i in range(72):
        word(0x44c+8*i, 1)
    data[0xad8:0xad8+248] = bytes([1])*248  # named flags including track secrets
    word(0xbe8, 74)
    for rank, mission in enumerate(i for i in range(75) if i != 62):  # unused ID
        struct.pack_into("BB", data, 0xbec+rank*2, mission, rank)
    areas = ("adventure", "fairy", "dino", "egypt", "solar")
    for i, area in enumerate((*areas, "bonus1")):
        word(0xc8c+4*i, identifier(area+"_arena"))
    drivers = ("crash", "neocortex", "coco", "crunch", "nina", "ngin", "pasadena", "vonclutch")
    for i, driver in enumerate(drivers):
        for start, mask in ((0xcac, 7), (0xd30, 6)):  # three cars and both weapon upgrades
            struct.pack_into("<II", data, start+8*i, identifier(driver), mask)
    data[0xcec:0xcf1] = bytes.fromhex("ffffffff03")  # 34 Die-O-Ramas
    for i, area in enumerate(areas):
        for j in range(3):
            word(0xcf4+4*(i*3+j), identifier(area+str(j+1)))
        word(0xd70+i*4, 1)  # chicken challenge
    data[0xd84:0xd84+498] = bytes([255])*498  # completed objective cursors
    data[0xfb8] = 255  # minigames
    for i in range(45):
        data[0xfd8+i*4:0xfda+i*4] = b"\1\1"  # owned, leave the equipped skin alone
    word(0x15e0, 633)  # Midway entrance
    return saves.pack(b"".join(pages(data)))


def switches(flag, values):
    return [arg for value in values for arg in (flag, str(value))]


def launch(exe, iso, profile, folder, args, *, interactive=False, **extra):
    folder.mkdir(parents=True, exist_ok=True)
    env = {k: v for k, v in os.environ.items() if not k.startswith(("CTTR_", "PS2_"))}
    env.update(CTTR_USER_DIR=str(profile), PS2_NO_LOG_COPY="1", PS2_NO_BEEP="1",
               PS2_GS="pcsx2", PS2_GS_API="vulkan" if sys.platform == "linux" else "d3d12",
               CTTR_RENDER="1", CTTR_GEOMETRY="0",
               CTTR_VIEW="640x448", PS2_SCALE="1")
    if not interactive:
        env.update(PS2_PAD_NO_HARDWARE="1", PS2_WINDOW_HIDDEN="1")
    env.update(extra)
    log = folder / "run.log"
    command = [exe, "--game-dir", profile, "--disc", iso, "--no-record", *args]
    with log.open("wb") as out:
        result = subprocess.run(command, env=env, cwd=folder, stdout=out,
                                stderr=subprocess.STDOUT, timeout=None if interactive else 1200 if "--optimize" in args else 300)
    text = log.read_text(errors="replace")
    if result.returncode or ("--frames" in args and "frame limit reached" not in text):
        raise RuntimeError(f"Player failed. See {log}")
    return text


def prepare(exe, iso):
    # Stage in a new directory. No profile imports, quick loads or writes to
    # a real player's saves. Only publish after the game enters the park.
    if FIXTURE.exists():
        raise FileExistsError(f"Move the old fixture aside before rebuilding it at {FIXTURE}")
    with tempfile.TemporaryDirectory(dir=BASE) as tmp:
        tmp = Path(tmp)
        stage = tmp / "fixture"
        stage.mkdir()

        def boot(name, buttons, end, capture=None, state=False):
            args = ["--frames", str(end), *switches("--press", buttons)]
            if capture:
                args += ["--frames-dir", stage, "--frame-every", "100000", "--frame-at", str(capture)]
            if state:
                args += ["--save-state", f"{START}:{stage/'midway.state'}"]
            return launch(exe, iso, tmp/name, BASE/name, args, PS2_NO_LIMIT="1")

        boot("new-game", (*MENU, "3220:cross:6"), 3450)
        fixture = complete((tmp/"new-game"/SLOT).read_bytes())
        for name in ("progress", "enter", "fixture"):
            saves.atomic(tmp/name/SLOT, fixture)
        boot("progress", (*MENU, "3150:down:6", "3190:down:6", "3220:cross:6"), 3450, 3400)
        text = boot("enter", (*MENU, "3220:cross:6", "3320:right:6", "3380:cross:6"),
                    START+10, START, True)
        if "[save] Saved slot 1" not in text or not (stage/"midway.state").is_file():
            raise RuntimeError("The park did not autosave or create a checkpoint")
        stage.rename(FIXTURE)
    print(f"Check the progress and entrance captures in {FIXTURE}", flush=True)


def race_presses():
    # Drive the Tracks -> Race -> Tiki Turbo, normal speed, first car.
    # Start on the same field as the park so both runs use the same clocks.
    return (*MENU, "3150:down:6", *(f"{n}:cross:8" for n in range(3210, 3990, 110)),
            "4090:right:7", "4150:cross:8", "4360:cross:13", "4490:cross:15",
            "4580:cross:1021")


def prepare_race(exe, iso, slot, state):
    with tempfile.TemporaryDirectory(dir=BASE) as tmp:
        tmp = Path(tmp)
        saves.atomic(tmp/SLOT, slot)
        launch(exe, iso, tmp, BASE/"race-start",
               ["--frames", str(START+10), *switches("--press", race_presses()),
                "--frames-dir", tmp, "--frame-every", "100000", "--frame-at", str(START),
                "--save-state", f"{START}:{tmp/state.name}"], PS2_NO_LIMIT="1")
        (tmp/f"frame_{START:05d}.ppm").replace(FIXTURE/"race.ppm")
        (tmp/state.name).rename(state)


def timings(folder, text, race=False, end=END):
    # CTTR_PRESENT_LOG measures submission intervals, including pacing.
    # A guest refresh is not a displayed frame. Keep the two clocks separate.
    cutoff = (end-START)//60*1000 - 1000
    elapsed = 0.
    gaps, opening, startup = [], [], []
    per_second = [0] * (cutoff//1000 - 2)
    for line in (folder/"present.txt").read_text().splitlines():
        gap = float(line)
        elapsed += gap
        if elapsed < 2000:
            startup.append(gap)
        elif elapsed < cutoff:
            gaps.append(gap)
            per_second[int(elapsed//1000)-2] += 1
            if elapsed < 9000:
                opening.append(gap)
    fields = [line.split() for line in (folder/"fields.txt").read_text().splitlines()[1:]]
    measured = [row for row in fields if START+120 <= int(row[0]) < end-60]
    audio = [float(row[7]) for row in measured]
    dry = re.search(r"queue ran dry (\d+) times", text)
    if (not dry or not audio or not startup or not opening or elapsed < cutoff
            or int(fields[-1][0]) != end):
        raise ValueError(f"Incomplete timing data in {folder}")
    gaps.sort()
    opening.sort()

    # Process time includes all player threads, like the title bar. Windows
    # reports it in coarse ticks, so measure a full second of guest fields.
    def cpu(rows):
        return 100 * sum(float(r[2]) for r in rows) / sum(float(r[1]) for r in rows)

    peak = max(cpu(measured[i:i+60]) for i in range(0, len(measured)-59, 60))
    segment = "race_opening" if race else "bridge"
    return dict(presents_s=round(1000*len(gaps)/sum(gaps), 2),
                **{segment+"_s": round(1000*len(opening)/sum(opening), 2),
                   segment+"_p95_ms": opening[math.ceil(.95*len(opening))-1]},
                min_presents_s=min(per_second), cpu_pct=round(cpu(measured), 1), peak_cpu_pct=round(peak, 1),
                p95_ms=gaps[math.ceil(.95*len(gaps))-1], p99_ms=gaps[math.ceil(.99*len(gaps))-1],
                max_ms=max(gaps), over20=sum(x > 20 for x in gaps),
                min_audio_ms=min(audio), underruns=int(dry[1]), startup_max_ms=max(startup))


def display_stats(text, end):
    # DXGI may return the same completed flip more than once, or skip
    # records. Compare counter deltas, never the number of log lines.
    samples = [(int(p), int(r), int(sync), float(t)) for p,r,sync,t in
               re.findall(r"^\[scan\] (\d+) (\d+) (\d+) ([\d.]+)$", text, re.M)]
    if not samples:
        return {}
    first = samples[0][3]
    stats = {}
    for label, stop in (("opening", 9), ("route", (end-START)//60-1)):
        window = [s for s in samples if 2 <= s[3]-first < stop]
        if len(window) < 2:
            continue
        # SyncQPCTime is the clock for SyncRefreshCount. The last flip
        # can be older, so use PresentRefreshCount to count held frames.
        a,b = window[0], window[-1]
        flips, refreshes = b[0]-a[0], b[1]-a[1]
        if b[3]-a[3] < stop-2.1 or not 0 < flips <= refreshes or b[2] <= a[2]:
            continue
        hz = (b[2]-a[2])/(b[3]-a[3])
        stats.update({label+"_fps": round(hz*flips/refreshes, 2),
                      label+"_refreshes": refreshes, label+"_missed": refreshes-flips})
    return stats


def check_output(text, folder, client, visible):
    surface = re.search(r"^\[surface\] (\d+x\d+)$", text, re.M)
    if client and (not surface or surface[1] != client):
        raise ValueError(f"Player did not use the requested window size in {folder}")
    expected = "3840x2160"
    if client or (visible and surface):
        # A maximized window loses height to the taskbar and title bar.
        # Match the aspect-preserving 4K resolve in native/view.hpp.
        w, h = map(int, surface[1].split("x"))
        expected = f"3840x{int(3840*h/w+.5)}" if w*9>h*16 else f"{int(2160*w/h+.5)}x2160"
    if f"output={expected}" not in text:
        raise ValueError(f"Expected a {expected} resolve in {folder}")


def benchmark(args):
    mouse_pans = getattr(args, "mouse_pans", False)
    client = getattr(args, "client", None)
    iso, exe = args.iso.resolve(), args.exe.resolve()
    profile = BASE/"replay"
    profile.mkdir(exist_ok=True)
    launch(exe, iso, profile, BASE/"cache", ["--prepare-cache"])
    settings = dict(CTTR_AF="16" if args.preset == "enhanced" else "0",
                    CTTR_VIEW="3840x2160", PS2_SCALE="6", CTTR_GEOMETRY="1",
                    CTTR_UNCAPPED="1", CTTR_VSYNC="1", CTTR_CASTERS=str(profile/"tracks"))
    for name in "MIPS WORLD GPU ADVANCED LIGHT SHADOWS FXAA SUBPIXEL DETAIL GRADE".split():
        settings["CTTR_"+name] = "1" if args.preset == "enhanced" else "0"
    race = args.scene == "race"
    level = "adventure1" if race else "onfoot_midway"
    state = FIXTURE/f"{args.scene}.state"
    slot = (FIXTURE/SLOT).read_bytes()
    saves.checked_files({"slot-1.sav": slot})
    if race and not state.is_file():
        print("Preparing the Tiki Turbo checkpoint...", flush=True)
        prepare_race(exe, iso, slot, state)
    if args.play:
        # Keep interactive autosaves, controls and configuration disposable.
        with tempfile.TemporaryDirectory(dir=BASE) as tmp:
            saves.atomic(Path(tmp)/SLOT, slot)
            launch(exe, iso, Path(tmp), BASE/"play", ["--load-state", state, "--window"],
                   interactive=True, **settings)
        return
    builds = [("current", exe)]
    if args.compare:
        builds.insert(0, ("before", args.compare.resolve()))
    axes = () if race else AXES
    buttons = ("5601:cross:1439", "5830:triangle:10", "5970:circle:10") if race else BUTTONS
    end = END
    if args.extended:
        # Stay in the plaza and keep NPCs, shadows and the camera moving.
        for n in range(4):
            t = END+720*n
            axes += (f"{t}:rx:225:350", f"{t+360}:rx:30:350")
            buttons += (f"{t+120}:cross:8", f"{t+500}:square:6")
        end += 4*720
    if mouse_pans:
        axes, buttons, end = (), (), 6500
    command = ["--load-state", state, "--frames", str(end),
               *switches("--axis", axes), *switches("--press", buttons)]
    results = BASE/time.strftime("%Y%m%d-%H%M%S")
    results.mkdir()
    print(results, flush=True)
    if mouse_pans:
        (results/"controls").mkdir()
        (results/"motion.txt").write_text(MOUSE_PANS, encoding="ascii")
        settings.update(PS2_PAD_SCRIPT=str(results/"motion.txt"), CTTR_PC_CONTROLS=str(results/"controls"))
    if client:
        settings["CTTR_TEST_CLIENT"] = client

    def digest(path):
        return hashlib.sha256(path.read_bytes()).hexdigest()

    with (results/"inputs.txt").open("w") as out:
        print(args.preset, args.scene, START, end,
              "visible" if args.visible else "hidden",
              "fresh GS cache per run" if args.cold else "shared GS cache", file=out)
        if mouse_pans:
            print("fast mouse orbit", digest(results/"motion.txt"), file=out)
        if client:
            print("requested client", client, file=out)
        for label, path in [*builds, ("save", FIXTURE/SLOT), ("state", state)]:
            print(label, digest(path), path, file=out)
    rows = []
    scans = []
    hashes = {}
    for trial in range(1, args.runs+1):
        for label, binary in (builds if trial % 2 else reversed(builds)):
            folder = results/f"{trial}-{label}"
            trial_profile = folder/"profile" if args.cold else profile
            saves.atomic(trial_profile/SLOT, slot)
            scan = {"CTTR_SCAN_LOG": "1"} if args.visible else {}
            text = launch(binary, iso, trial_profile, folder, [*command, "--window"], **settings, **scan,
                          PS2_WINDOW_HIDDEN="0" if args.visible else "1",
                          PS2_FRAME_LOG=str(folder/"fields.txt"), CTTR_PRESENT_LOG=str(folder/"present.txt"))
            check_output(text, folder, client, args.visible)
            if (f"[state] loaded frame {START}" not in text or "vsync=1 fifo=1 uncapped=1" not in text
                    or (args.preset == "enhanced" and not re.search(fr"level={level} static=[1-9]", text))):
                raise ValueError(f"Wrong state, display mode or missing track cache in {folder}")
            row = dict(build=label, trial=trial, **timings(folder, text, race, end))
            if mouse_pans:
                if f"[pad] playing {len(MOUSE_PANS.splitlines())} steps" not in text or "mode=onfoot" not in text:
                    raise ValueError(f"Missing mouse script or camera in {folder}")
                turns = re.search(r"\[orbit\] interpolated (\d+) fast mouse turns", text)
                row["fast_turns"] = int(turns[1]) if turns else 0
            rows.append(row)
            print(row, flush=True)
            display = display_stats(text, end)
            if display:
                print("DXGI", display, flush=True)
                scans.append(dict(build=label, trial=trial, **display))
                with (results/"display.csv").open("w", newline="") as out:
                    keys = list(dict.fromkeys(k for s in scans for k in s))
                    writer = csv.DictWriter(out, fieldnames=keys)
                    writer.writeheader()
                    writer.writerows(scans)
            with (results/"results.csv").open("w", newline="") as out:
                writer = csv.DictWriter(out, fieldnames=row)
                writer.writeheader()
                writer.writerows(rows)
    for label, _ in builds:
        group = [row for row in rows if row["build"] == label]
        print(label, "medians", {k: statistics.median(r[k] for r in group)
                                 for k in group[0] if k not in ("build", "trial")}, flush=True)
    if args.verify:
        for label, binary in builds:
            folder = results/f"captures-{label}"
            saves.atomic(profile/SLOT, slot)
            text = launch(binary, iso, profile, folder,
                          [*command, "--frames-dir", folder, "--frame-every", "100000",
                           *switches("--frame-at", CAPTURES)], **settings, PS2_NO_LIMIT="1")
            if not re.search(r"game frames, [1-9]\d* midpoints", text):
                raise ValueError(f"No interpolated frames in {folder}")
            hashes[label] = [digest(folder/f"frame_{n:05d}.ppm") for n in CAPTURES]
            with (folder/"frames.sha256").open("w") as out:
                for n, value in zip(CAPTURES, hashes[label]):
                    print(f"{value}  frame_{n:05d}.ppm", file=out)
        if args.compare:
            changed = [n for n, a, b in zip(CAPTURES, hashes["before"], hashes["current"]) if a != b]
            if changed:
                raise ValueError(f"Different frames: {changed}")
            print(f"All {len(CAPTURES)} captures match byte for byte.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", type=Path, default=ROOT/"out/CTTR/CTTR.exe")
    parser.add_argument("--iso", type=Path, default=ROOT/"ISO/Crash Tag Team Racing (USA).iso")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--play", action="store_true", help="open a disposable copy at the selected checkpoint")
    mode.add_argument("--prepare", action="store_true", help="create the fixture, then exit")
    mode.add_argument("--visible", action="store_true", help="show the window during scripted timing runs")
    parser.add_argument("--compare", type=Path, help="also run a previous player, alternating order")
    parser.add_argument("--runs", type=int, default=3, help="timed trials per build")
    parser.add_argument("--scene", choices=("midway", "race"), default="midway")
    parser.add_argument("--preset", choices=("enhanced", "standard"), default="enhanced")
    parser.add_argument("--extended", action="store_true", help="add four 12-second camera passes in Midway")
    parser.add_argument("--mouse-pans", action="store_true", help="walk onto the bridge and reverse the mouse rapidly")
    parser.add_argument("--client", help="hidden window dimensions, e.g. 2560x1369 on a scaled 4K desktop")
    parser.add_argument("--cold", action="store_true", help="start every timed run with a fresh GS cache")
    parser.add_argument("--verify", action="store_true", help="capture separate deterministic frames")
    options = parser.parse_args()
    if options.mouse_pans and (options.scene != "midway" or options.extended or options.play or options.prepare or options.verify):
        parser.error("--mouse-pans is a timed Midway route with window input")
    if options.client and (options.visible or options.play or options.prepare or options.verify or
                           not re.fullmatch(r"[1-9]\d{2,3}x[1-9]\d{2,3}", options.client)):
        parser.error("--client needs WIDTHxHEIGHT and a hidden timed replay")
    if options.client:
        width, height = map(int, options.client.split("x"))
        if not (640 <= width <= 8192 and 360 <= height <= 8192):
            parser.error("--client must be between 640x360 and 8192x8192")
    if options.extended and (options.scene != "midway" or options.play or options.prepare):
        parser.error("--extended applies to timed Midway runs")
    if options.runs < 1:
        parser.error("--runs must be positive")
    BASE.mkdir(parents=True, exist_ok=True)
    with saves.locked(BASE):
        if options.prepare:
            prepare(options.exe.resolve(), options.iso.resolve())
        elif not (FIXTURE/"midway.state").is_file():
            parser.error("run with --prepare once before benchmarking")
        else:
            benchmark(options)
