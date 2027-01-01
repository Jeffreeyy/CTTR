"""Private Windows/Linux release check. Supply an extracted player and your own US disc."""
import argparse
import os
from pathlib import Path
import tempfile

from midway import ROOT, SLOT, MENU, START, complete, launch, race_presses, saves, switches


def test(exe, iso):
    root = ROOT / "build"
    root.mkdir(exist_ok=True)
    work = Path(tempfile.mkdtemp(prefix="gameplay-", dir=root))
    print(f"Private test logs and captures in {work}", flush=True)
    cache = work / "test cache"
    cache.mkdir()
    options = dict(SDL_AUDIODRIVER="dummy", PS2_NO_LIMIT="1",
                   **{"LOCALAPPDATA" if os.name == "nt" else "XDG_CACHE_HOME": str(cache)})
    profile = work / "profile"
    launch(exe, iso, profile, work / "setup", ["--optimize"], **options)
    if profile.exists():
        raise RuntimeError("Offline setup wrote to the player profile")

    def play(name, end, presses, captures=(), *extra):
        folder = work / name
        args = ["--window", "--frames", str(end), *switches("--press", presses), *extra]
        if captures:
            args.extend(["--frames-dir", folder, "--frame-every", "100000", *switches("--frame-at", captures)])
        text = launch(exe, iso, profile, folder, args, **options)
        for expected in ("registered 258 EE pages", "137 VU1 programs, 4 VU0 programs",
                         "presented by PCSX2", f"stopped after {end} frames"):
            if expected not in text:
                raise RuntimeError(f"Missing {expected} in {folder}")
        for frame in captures:
            data = (folder / f"frame_{frame:05d}.ppm").read_bytes()
            if not data.startswith(b"P6\n") or len(set(data[64:])) < 32:
                raise RuntimeError(f"Blank or invalid capture in {folder} at frame {frame}")
        print(f"{name} passed", flush=True)
        return text

    first = play("new-game", 3450, (*MENU, "3220:cross:6"), (2510, 3400))
    if "[save] Saved slot 1" not in first:
        raise RuntimeError("The game did not create its first save")
    saves.atomic(profile / SLOT, complete((profile / SLOT).read_bytes()))
    state = work / "race.state"
    play("race", START + 10, race_presses(), (3130, 4400, START), "--save-state", f"{START}:{state}")
    # No frame export on this pass. Exercise the normal threaded window,
    # audio and vector unit paths after loading the checkpoint.
    replay = play("resume", START + 120, ("5601:cross:119",), (), "--load-state", state)
    if f"[state] loaded frame {START}" not in replay:
        raise RuntimeError("The race checkpoint was not loaded")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("player", type=Path)
    parser.add_argument("iso", type=Path)
    args = parser.parse_args()
    test(args.player.resolve(strict=True), args.iso.resolve(strict=True))
