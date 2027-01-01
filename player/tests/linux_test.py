"""Verify an installed Linux optimizer, optionally presenting through Vulkan."""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
from zipfile import ZipFile

PLAYER = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(PLAYER))
from portable import LINUX_LIBS, PROBE


def check(folder, vulkan):
    exe = folder / "CTTR"
    shader = "lib/libshaderc_shared.so.1"
    assert {p.relative_to(folder).as_posix() for p in folder.rglob("*") if p.is_file()} == {
        "CTTR", "PLAY.txt", "LICENSES.txt", shader}
    with tempfile.TemporaryDirectory() as temp:
        work = Path(temp)
        kit = work / "test kit"
        with ZipFile(exe) as archive:
            build = archive.comment.decode("ascii")
            assert len(build) == 32 and int(build, 16)
            names = archive.namelist()
            assert {name[4:] for name in names if name.startswith("lib/")} == LINUX_LIBS
            assert all(name.startswith("lib/") or name.endswith((".py", ".h", ".hpp", ".inc"))
                       for name in names)
            archive.extractall(kit)
        env = {k: v for k, v in os.environ.items() if not k.startswith(("CTTR_", "PS2_"))}
        env.update(XDG_CACHE_HOME=str(work / "private cache"), CTTR_USER_DIR=str(work / "profile"),
                   SDL_AUDIODRIVER="dummy", PS2_GS="pcsx2", PS2_GS_API="vulkan", PS2_ONE_THREAD="1")

        def run(*cmd, status=0):
            result = subprocess.run(cmd, env=env, cwd=work, stdout=subprocess.PIPE,
                                    stderr=subprocess.STDOUT, timeout=90)
            if result.returncode != status:
                raise RuntimeError(result.stdout.decode(errors="replace")[-2000:])
            return result.stdout

        bad = work / "bad disc é.iso"
        bad.write_bytes(bytes(18 * 2048))
        cache = work / "private cache/CTTR/Accelerated" / build
        run(exe, "--frames", "1", "--disc", bad, status=1)
        assert not cache.exists()
        run(exe, "--optimize", "--disc", bad, status=1)
        assert "Expected an ISO9660 disc" in (cache / "build.log").read_text()
        assert not (cache / "CTTR").exists() and not list(cache.glob("setup-*"))

        # Compile from the kit headers alone, then link the same archives as
        # first-run setup. The test executable lives only in this test cache.
        (work / "probe.cpp").write_text(PROBE.split("int main")[0])
        run("clang++", "-std=gnu++20", "-msse4.1", "-I", kit / "recomp", "-c", "probe.cpp")
        lib = kit / "lib"
        run("clang++", "-std=gnu++20", "-msse4.1", "-I", PLAYER / "runtime/src", "-I", PLAYER / "host",
            "-I", PLAYER.parent / "recomp", PLAYER / "tests/linux_renderer.cpp", "probe.o",
            "-Wl,--wrap=main", "-Wl,--whole-archive", lib / "libcttr_offline.a", lib / "libps2pcsx2gs.a",
            "-Wl,--no-whole-archive", lib / "libcttr_prompts.a", lib / "libSDL2.a",
            "-ldl", "-lm", "-pthread", "-Wl,-rpath,$ORIGIN/lib", "-o", cache / "CTTR")
        (cache / "lib").mkdir()
        shutil.copyfile(folder / shader, cache / shader)
        run(exe, "--interpreter", "--frames", "1", "--disc", bad, status=1)
        if vulkan:
            env["CTTR_TEST_VULKAN"] = "1"
        output = run(exe, "--frames", "1", "--disc", bad)
        assert b"CTTR offline link passed" in output
        if vulkan:
            assert b"Vulkan Graphics Driver Info" in output and b"presented by PCSX2" in output, output
        print("Linux optimizer, offline link and warm launch passed" + (" with Vulkan" if vulkan else ""))


if __name__ == "__main__":
    check(Path(sys.argv[1]).resolve(), "--vulkan" in sys.argv)
