"""Run with --native for a fresh game and PC save on each graphics API."""
import argparse
import io
import json
import os
from pathlib import Path
import struct
import sys
import tempfile
from unittest.mock import patch
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
import saves as s


def cli(*args):
    with patch.object(sys, "argv", ["saves.py", *map(str, args)]):
        return s.main()


def rejects(error, callback, *args):
    try:
        callback(*args)
    except error:
        return
    raise AssertionError(f"Expected {error} from {callback}")


def native_test(tmp, number, api):
    player = s.ROOT / "local/CTTR-Windows/CTTR.exe"
    profile = tmp / api
    env = dict(PS2_GS="pcsx2", PS2_GS_API=api, CTTR_RENDER="1", CTTR_VIEW="640x448",
               PS2_SCALE="1", CTTR_GEOMETRY="0", PS2_NO_LOG_COPY="1", PS2_NO_BEEP="1")
    with patch.dict(os.environ, env):
        status = cli("run", number, "--", player, "--disc", s.ROOT / "ISO/Crash Tag Team Racing (USA).iso",
                     "--game-dir", profile, "--frames", 3450, "--press", "2190:start:5", "--press", "2510:start:5",
                     "--press", "2730:cross:6", "--press", "3010:cross:6", "--press", "3220:cross:6")
    files = s.load(s.slot(number))
    assert status == 0 and list(files) == ["slot-1.sav"]
    assert s.read_files(s.slot(number) / "files") == files
    assert not list(tmp.rglob("*.ps2"))
    print(api, "fresh game and PC save OK")


def record(marker):
    data = bytearray(s.RECORD_SIZE)
    struct.pack_into("<I", data, 8, len(data)-24)
    data[48] = marker
    return s.pack(data)


def test(tmp, native):
    assert s.slot("last") == s.slot(1)
    rejects(ValueError, s.slot, 9)
    game = "slot-1.sav"
    files = {game: record(42)}
    rejects(ValueError, s.encode, {"../save": record(1)})
    rejects(ValueError, s.encode, {game: record(3)[:-1] + b"x"})
    rejects(ValueError, s.decode, s.encode(files)[:-10])
    source = tmp / "original"
    source.mkdir()
    (source / game).write_bytes(files[game])
    cli("import", 1, source)
    a = s.slot(1)
    assert s.load(a) == files
    rejects(ValueError, cli, "import", 1, source)
    with s.locked(a):
        rejects(OSError, cli, "backup", 1)
    cli("export", 1, tmp / "export.cttr")
    rejects(FileExistsError, cli, "export", 1, tmp / "export.cttr")
    assert s.decode((tmp / "export.cttr").read_bytes()) == files

    # Older .cttr archives contain extra files that have no role on PC.
    old = {"BASLUS-21191-C1/BASLUS-21191-C1": files[game][12:], "BASLUS-21191-C1/icon.sys": b"unused"}
    buf = io.BytesIO()
    with zipfile.ZipFile(buf, "w") as archive:
        archive.writestr("manifest.json", json.dumps({"format": "CTTR-US-1", "files": s.digest(old)}))
        for key, value in old.items():
            archive.writestr(key, value)
    assert s.decode(buf.getvalue()) == files
    cli("backup", 1)
    cli("import", 2, next(a.glob("manual-*.cttr")))
    b = s.slot(2)
    current = b / "progress.cttr"
    current.write_bytes(b"damaged")
    assert s.load(b) == files and next(b.glob("damaged-*")).read_bytes() == b"damaged"

    changed = {game: record(17)}
    replace = os.replace
    def fail(src, dest):
        if dest == current:
            raise OSError("test interrupted replacement")
        replace(src, dest)
    with patch.object(os, "replace", fail):
        rejects(OSError, s.commit, b, changed)
    assert s.load(b) == files
    (tmp / "change.sav").write_bytes(changed[game])
    child = """
import os, sys, time
from pathlib import Path
live = Path(sys.argv[sys.argv.index('--save-dir')+1]) / 'slot-1.sav'
progress = Path(sys.argv[sys.argv.index('--quick-dir')+1])/'progress.cttr'
old = progress.read_bytes()
os.replace(sys.argv[1], live)
for _ in range(100):
    if progress.read_bytes() != old:
        sys.exit(0)
    time.sleep(.05)
sys.exit(1)
"""
    assert cli("run", 2, "--", sys.executable, "-c", child, tmp / "change.sav") == 0
    assert s.slot("last") == b and s.load(b) == changed and s.load(a) == files
    assert s.read_files(b / "files") == changed
    assert not list(tmp.rglob("*.ps2"))
    for i in range(12):
        s.commit(b, {game: record(i)})
    assert len(s.backups(b)) == 10
    current.write_bytes(b"bad")
    s.backups(b)[0].write_bytes(b"bad")
    assert s.load(b) == {game: record(9)}
    broken = s.slot(3)
    s.atomic(broken / "progress.cttr", b"bad")
    rejects(ValueError, s.load, broken)
    assert (broken / "progress.cttr").read_bytes() == b"bad"
    assert cli("run", 4, "--", sys.executable, "-c", "pass") == 0
    assert s.load(s.slot(4)) == {}
    if native:
        for number, api in enumerate(("d3d12", "vulkan"), 5):
            native_test(tmp, number, api)
    assert s.read_files(source) == files
    print("Save tests passed, source unchanged")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", action="store_true")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as work:
        with patch.object(s, "SAVES", Path(work) / "saves"):
            test(Path(work), args.native)
