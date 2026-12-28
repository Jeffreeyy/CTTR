"""Run with --native for a 4K boot and card flush on each graphics API."""
import argparse
import hashlib
import os
from pathlib import Path
import sys
import tempfile
import time
from unittest.mock import patch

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


def native_test(tmp, files, api):
    player = s.ROOT / "local/CTTR-Windows/CTTR.exe"
    folder = s.slot(1)
    original_reader = s.card_files
    flushed = []

    def inspect(raw):
        if raw.startswith(b"CTTR card flush test, frame 100", 4000*528):
            flushed.append(True)
        return original_reader(raw)

    env = dict(PS2_GS="pcsx2", PS2_GS_API=api, CTTR_RENDER="1", CTTR_VIEW="3840x2160",
               PS2_SCALE="6", CTTR_GEOMETRY="1", PS2_TEST_CARD_DIRTY="100",
               PS2_GS_CACHE=str(tmp / "cache"), CTTR_CASTERS=str(s.ROOT / "local/player-profile/tracks"),
               CTTR_GPU="1", CTTR_WORLD="1", CTTR_MAPS="1", CTTR_LAMPS="1")
    (tmp / "cache").mkdir(exist_ok=True)
    with patch.dict(os.environ, env), patch.object(s, "card_files", inspect):
        status = cli("run", 1, "--", player,
                     "--disc", s.ROOT / "ISO/Crash Tag Team Racing (USA).iso", "--game-dir", tmp,
                     "--frames", 220)
    assert status == 0 and flushed and s.load(folder) == files
    assert not list((folder / "sessions").rglob("*.ps2"))
    print(api, "4K boot and native card flush OK")


def test(tmp, native):
    assert s.slot("last") == s.slot(1)
    rejects(ValueError, s.slot, 9)
    assert s.card_files(s.make_card({})) == {}
    game = "BASLUS-21191-C1/BASLUS-21191-C1"
    files = {game: b"original"*300}
    timestamp = time.gmtime(1700000000)
    assert hashlib.sha256(s.mc.make_card(timestamp, {})).hexdigest() == (
        "4cbce2538d3fc87dfb57a84ba2f98297d2f95423af1b710b0f03cd60fb8b5444")
    page = bytes((i*i+17*i+7)%251 for i in range(512))
    assert s.mc.ecc_page(page).hex() == "253d42072f5025730c22707000000000"
    multiple = {f"BASLUS-21191-C{i//5}/data{i}": bytes([i])*(i*513) for i in range(12)}
    assert s.card_files(s.make_card(multiple)) == multiple
    rejects(ValueError, s.make_card, {game: bytes(s.LIMIT)})
    raw = s.mc.make_card(timestamp, {"OTHER/secret": b"private", **files})
    assert s.card_files(raw) == files
    rejects(ValueError, s.card_files, raw[:-1])
    rejects(ValueError, s.card_files, raw[:200]+bytes([raw[200]^1])+raw[201:])
    rejects(ValueError, s.encode, {"../save": b"data"})
    rejects(ValueError, s.decode, s.encode(files)[:-10])
    source = tmp / "input.ps2"
    source.write_bytes(raw)
    cli("import", 1, source)
    a = s.slot(1)
    assert s.load(a) == files
    rejects(ValueError, cli, "import", 1, source)
    with s.locked(a):
        rejects(OSError, cli, "backup", 1)
    cli("export", 1, tmp / "export.ps2")
    rejects(FileExistsError, cli, "export", 1, tmp / "export.ps2")
    assert s.card_files((tmp / "export.ps2").read_bytes()) == files
    cli("backup", 1)
    cli("import", 2, next(a.glob("manual-*.cttr")))
    b = s.slot(2)
    current = b / "progress.cttr"
    current.write_bytes(b"damaged")
    assert s.load(b) == files and next(b.glob("damaged-*")).read_bytes() == b"damaged"

    changed = {**files, game: b"changed"*500}
    replace = os.replace
    def fail(src, dest):
        if dest == current:
            raise OSError("test interrupted replacement")
        replace(src, dest)
    with patch.object(os, "replace", fail):
        rejects(OSError, s.commit, b, changed)
    assert s.load(b) == files
    (tmp / "change.ps2").write_bytes(s.make_card(changed))
    child = """
import os, sys, time
from pathlib import Path
card = Path(sys.argv[sys.argv.index('--memcard')+1])
progress = Path(sys.argv[sys.argv.index('--quick-dir')+1])/'progress.cttr'
old = progress.read_bytes()
os.replace(sys.argv[1], card)
for _ in range(100):
    if progress.read_bytes() != old:
        sys.exit(0)
    time.sleep(.05)
sys.exit(1)
"""
    assert cli("run", 2, "--", sys.executable, "-c", child, tmp / "change.ps2") == 0
    assert s.slot("last") == b and s.load(b) == changed and s.load(a) == files
    for i in range(12):
        s.commit(b, {game: bytes([i])})
    assert len(s.backups(b)) == 10
    current.write_bytes(b"bad")
    s.backups(b)[0].write_bytes(b"bad")
    assert s.load(b) == {game: bytes([9])}
    broken = s.slot(3)
    s.atomic(broken / "progress.cttr", b"bad")
    rejects(ValueError, s.load, broken)
    assert (broken / "progress.cttr").read_bytes() == b"bad"
    assert cli("run", 4, "--", sys.executable, "-c", "pass") == 0
    assert s.load(s.slot(4)) == {}
    if native:
        for api in ("d3d12", "vulkan"):
            native_test(tmp, files, api)
    assert source.read_bytes() == raw
    print("Save tests passed, source unchanged")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", action="store_true")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as work:
        with patch.object(s, "SAVES", Path(work) / "saves"):
            test(Path(work), args.native)
