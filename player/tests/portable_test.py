"""Exercise an installed Windows optimizer without access to a game disc."""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
from zipfile import ZipFile

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from portable import LIBS, PROBE


def check(folder):
    assert {p.name for p in folder.iterdir()} == {
        "CTTR.exe", "optimizer.pak", "shaderc_shared.dll", "LICENSES.txt", "PLAY.txt"}
    with tempfile.TemporaryDirectory() as temp:
        work = Path(temp)
        kit = work / "test kit"
        tools = kit / "tools"
        with ZipFile(folder / "optimizer.pak") as archive:
            build = archive.comment.decode("ascii")
            assert len(build) == 32 and int(build, 16)
            names = archive.namelist()
            assert {name[4:] for name in names if name.startswith("lib/")} == LIBS
            assert all(Path(name).name.lower() != "lobby.txt" for name in names)
            assert not any(name.endswith((".iso", ".bin", ".sav", ".cpp", ".obj", ".pyc")) or
                           "site-packages" in name or "SLUS_" in name for name in names)
            archive.extractall(kit)
        env = dict(os.environ, LOCALAPPDATA=str(work), CTTR_USER_DIR=str(work / "profile"),
                   PATH=str(Path(os.environ["SYSTEMROOT"]) / "System32"))

        def run(*cmd, status=0):
            result = subprocess.run(cmd, env=env, cwd=work, stdout=subprocess.PIPE,
                                    stderr=subprocess.STDOUT, timeout=60)
            if result.returncode != status:
                raise RuntimeError(result.stdout.decode(errors="replace")[-2000:])
            return result.stdout

        # A bad disc must fail before any executable is published or profile touched.
        bad = work / "bad disc.iso"
        bad.write_bytes(bytes(18 * 2048))
        run(folder / "CTTR.exe", "--optimize", "--disc", bad, status=1)
        cache = work / "CTTR/Accelerated" / build
        assert "Expected an ISO9660 disc" in (cache / "build.log").read_text(encoding="utf-8")
        assert not (cache / "CTTR.exe").exists() and not (work / "profile").exists()
        assert not list(cache.glob("setup-*"))

        # Verify the bundled compiler configuration, runtime libraries and
        # headers. This must work without the developer's compiler on PATH.
        (work / "probe.cpp").write_text(PROBE.replace("return 0;", 'std::puts("warm launch"); return 0;'))
        run(tools / "bin/clang++.exe", "-std=gnu++20", "-msse4.1", "-O3", "-static",
            "-DNDEBUG", "-I", kit / "recomp", "probe.cpp", "-o", "probe.exe")
        run(work / "probe.exe")
        # A warm launch must pass the child's diagnostics back to the
        # invoking process. A silent replay cannot report frame timing.
        shutil.copyfile(work / "probe.exe", cache / "CTTR.exe")
        shutil.copyfile(folder / "shaderc_shared.dll", cache / "shaderc_shared.dll")
        assert b"warm launch" in run(folder / "CTTR.exe", "--frames", "1", "--disc", bad)
        assert b"warm launch" in run(folder / "CTTR.exe", "--optimize", "--disc", bad)


if __name__ == "__main__":
    check(Path(sys.argv[1]).resolve())
