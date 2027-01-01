"""First-run build. The only game input is the player's own US ISO."""
from concurrent.futures import ThreadPoolExecutor
from contextlib import redirect_stdout, redirect_stderr
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import traceback

KIT = Path(__file__).resolve().parent
LIB = KIT / "lib"
WINDOWS = sys.platform == "win32"
CLANG = KIT / "tools/bin/clang++.exe" if WINDOWS else Path("/usr/bin/clang++")


def progress(message):
    print(message, flush=True)
    if sys.stdout is not sys.__stdout__:
        print(message, file=sys.__stdout__, flush=True)


PLATFORM = ("d3d11 d3d12 dxgi dxguid d3dcompiler dwmapi winmm ole32 shell32 pathcch "
            "synchronization version comdlg32 winhttp ws2_32 bcrypt imm32 oleaut32 "
            "uuid advapi32 setupapi dinput8 pthread gdi32").split()


def build(disc, cache, work, base):
    from player.generate import generate
    from recomp import vectors

    # Do not let a developer shell's compiler flags or header search paths
    # change the ABI of the objects we link into the packaged runtime.
    env = {k: v for k, v in os.environ.items()
           if k not in ("CPATH", "CPLUS_INCLUDE_PATH", "LIBRARY_PATH", "COMPILER_PATH",
                        "C_INCLUDE_PATH", "INCLUDE", "LIB", "CCC_OVERRIDE_OPTIONS")
           and not k.startswith(("CTTR_", "PS2_"))}
    env["PATH"] = (os.pathsep.join([str(CLANG.parent), str(Path(env["SYSTEMROOT"]) / "System32")])
                   if WINDOWS else "/usr/bin:/bin")
    env["TEMP"] = env["TMP"] = env["TMPDIR"] = str(work)

    def run(*cmd):
        result = subprocess.run(cmd, cwd=work, env=env, stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, creationflags=subprocess.CREATE_NO_WINDOW if WINDOWS else 0)
        if result.stdout:
            print(result.stdout.decode(errors="replace"))
        result.check_returncode()

    # Keep narrow arguments to the C++ catalog ASCII even in a Unicode profile.
    progress("Checking the disc and preparing the CPU and vector programs...")
    generate(disc, work)
    run(LIB / ("cttr_catalog.exe" if WINDOWS else "cttr_catalog"), ".", "catalog.txt", "--disc-only")
    vectors.generate(work / "catalog.txt", work)

    def compile_unit(source):
        run(CLANG, "-std=gnu++20", "-O3", "-DNDEBUG", "-msse4.1", "-ffp-contract=off",
            "-fno-strict-aliasing", "-I", KIT / "recomp", "-c", source.name,
            "-o", source.with_suffix(".obj").name)
        return source.with_suffix(".obj").name

    # Limit simultaneous compiler instances on smaller PCs.
    jobs = min(8, os.cpu_count() or 1)
    sources = sorted(work.glob("*.cpp"))
    objects = []
    progress("Optimizing CTTR on this PC. This can take several minutes.")
    with ThreadPoolExecutor(max_workers=jobs) as pool:
        try:
            for obj in pool.map(compile_unit, sources):
                objects.append(obj)
                if len(objects) % 10 == 0 or len(objects) == len(sources):
                    progress(f"  {len(objects)} / {len(sources)} files compiled")
        except BaseException:
            pool.shutdown(cancel_futures=True)
            raise

    progress("Linking and checking the accelerated player...")
    # Use the same whole-archive order as ps2_link_pcsx2_gs (SSE4.1 first).
    libraries = ["-Wl,--whole-archive", LIB / "libcttr_offline.a", LIB / "libps2pcsx2gs.a",
                 "-Wl,--no-whole-archive", LIB / "libcttr_prompts.a", LIB / "libSDL2.a"]
    if WINDOWS:
        run(CLANG, "-static", "-mwindows", "-Wl,--stack,16777216", *objects, *libraries,
            *(f"-l{name}" for name in PLATFORM), "-o", "CTTR.exe")
        runtime, player = "shaderc_shared.dll", "CTTR.exe"
    else:
        run(CLANG, *objects, *libraries, "-ldl", "-lm", "-pthread", "-Wl,-rpath,$ORIGIN/lib", "-o", "CTTR")
        runtime, player = "lib/libshaderc_shared.so.1", "CTTR"
        (work / "lib").mkdir()
        (cache / "lib").mkdir(exist_ok=True)
    shutil.copyfile(base / runtime, work / runtime)
    run(work / player, "--check-iso", "--disc", disc)
    # Publish the executable last. An interrupted or failed build must never
    # look like a warm start. Temporary disc data is removed on normal exit.
    for name in (runtime, player):
        (work / name).replace(cache / name)


def main(disc, cache, base):
    cache.mkdir(parents=True, exist_ok=True)
    with (cache / "build.log").open("w", encoding="utf-8", buffering=1) as log, \
            redirect_stdout(log), redirect_stderr(log):
        try:
            progress("CTTR  |  One-time setup. Keep this window open.")
            with tempfile.TemporaryDirectory(dir=cache) as temp:
                build(disc, cache, Path(temp), base)
            progress("CTTR is ready.")
        except Exception:
            traceback.print_exc()
            progress(f"Setup failed. See {log.name}")
            return 1
    return 0


if __name__ == "__main__":
    sys.path.insert(0, str(KIT))
    sys.exit(main(*map(Path, sys.argv[1:])))
