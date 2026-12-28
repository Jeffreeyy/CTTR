"""Check the no-launch path without invoking a compiler or player."""
from pathlib import Path
import sys
import tempfile
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import package


def check(build, recordings, *options):
    argv = ["package.py", "--no-launch", "--build", str(build), *map(str, options)]
    with patch.object(sys, "argv", argv), patch.object(package.subprocess, "run") as run, \
            patch.object(package.shutil, "make_archive"), patch.dict(sys.modules, {"train": None}):
        package.main()
    calls = [call.args[0] for call in run.call_args_list]
    assert [cmd[:2] for cmd in calls] == [("cmake", "-S"), ("cmake", "--build"), ("cmake", "--install")]
    assert f"-DCTTR_RECORDINGS={recordings}" in calls[0]


with tempfile.TemporaryDirectory() as temp:
    root = Path(temp).resolve()
    disc = root / "dummy.iso"
    disc.touch()
    check(root, "", "--generic")
    check(root, "", disc)
    for unit in ["vu1", "vu0"]:
        folder = root / "training" / unit
        folder.mkdir(parents=True)
        (folder / "test.bin").touch()
        check(root, root / "training" if unit == "vu0" else "", disc)
    check(root, "", "--generic")
    check(root, root, "--recordings", root, disc)
