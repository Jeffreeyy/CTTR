"""Build the disc-free first-run kit. Use only declared inputs."""
import hashlib
from pathlib import Path
import re
import subprocess
from zipfile import ZipFile, ZIP_DEFLATED

from optimizer.build import PLATFORM

# Include every entry point emitted by the two translators. Let Clang
# resolve the transitive SDK and project headers for this target.
PROBE = '''#include "guest.hpp"
#include "disc_input.hpp"
#include "../native/camera.hpp"
#include "ee_mmi.hpp"
#include "program.hpp"
#include "vector.hpp"
#include <cstdio>
int main() { return 0; }
'''
LIBS = {"cttr_catalog.exe", "libcttr_offline.a", "libcttr_prompts.a",
        "libps2pcsx2gs.a", "libSDL2.a"}
LINUX_LIBS = LIBS - {"cttr_catalog.exe"} | {"cttr_catalog"}


def headers(root, tools):
    compiler = tools / "bin/clang++.exe" if tools else "clang++"
    result = subprocess.run([compiler, "-std=gnu++20", "-msse4.1", "-O3",
                             "-DNDEBUG", "-I", root / "recomp", "-H", "-E", "-x", "c++", "-"],
                            input=PROBE.encode(), stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
    if result.returncode:
        raise RuntimeError(result.stderr.decode(errors="replace"))
    for name in sorted(set(re.findall(r"^\.+ (.+)$", result.stderr.decode(), re.M))):
        path = Path(name.strip()).resolve(strict=True)
        if tools and path.is_relative_to(tools):
            yield "tools/" + path.relative_to(tools).as_posix(), path
        elif path.is_relative_to(root) and path.relative_to(root).parts[0] in ("native", "recomp", "player"):
            if path.suffix not in {".hpp", ".h", ".inc"}:
                raise ValueError(f"Unexpected project dependency {path}")
            yield path.relative_to(root).as_posix(), path
        elif tools or not path.is_relative_to("/usr"):
            raise ValueError(f"Unexpected external header {path}")


def runtime(tools):
    for name in ("clang++.exe", "clang-23.exe", "ld.lld.exe", "libLLVM-23.dll",
                 "mingw32-common.cfg", "x86_64-w64-windows-gnu.cfg", "libclang-cpp.dll",
                 "libc++.dll", "libunwind.dll", "libwinpthread-1.dll"):
        yield tools / "bin" / name
    yield tools / "lib/clang/23/lib/windows/libclang_rt.builtins-x86_64.a"
    lib = tools / "x86_64-w64-mingw32/lib"
    for obj in ("crt2.o", "crtbegin.o", "crtend.o"):
        yield lib / obj
    for name in (*PLATFORM, "c++", "mingw32", "unwind", "moldname", "mingwex", "msvcrt", "user32", "kernel32"):
        yield lib / f"lib{name}.a"

    for name in ("python.exe", "libpython3.14.dll", "libffi-8.dll"):
        yield tools / "python/bin" / name
    std = tools / "python/lib/python3.14"
    # Keep locale support on non-English installations. Exclude pip, GUI
    # tools, sample programs, networking, other architectures and tests.
    for package in ("collections", "compression", "concurrent", "encodings", "importlib",
                    "logging", "pathlib", "re", "string"):
        yield from (std / package).rglob("*.py")
    for module in ("__future__ _collections_abc _colorize _opcode_metadata _py_warnings _weakrefset "
                   "abc annotationlib ast bisect codecs codeop contextlib copy copyreg dataclasses dis "
                   "enum fnmatch functools genericpath glob heapq inspect io keyword linecache locale "
                   "ntpath opcode operator os posixpath queue random reprlib shutil signal stat struct "
                   "subprocess tempfile textwrap threading token tokenize traceback types warnings weakref").split():
        yield std / (module + ".py")
    for module in "_bisect _heapq _interpreters _queue _random _struct binascii math".split():
        extension, = (std / "lib-dynload").glob(module + ".*.pyd")
        yield extension


def stage(folder, tools, root):
    files = dict(headers(root, tools))
    if tools:
        for path in runtime(tools):
            files["tools/" + path.relative_to(tools).as_posix()] = path
    else:
        files["__main__.py"] = root / "player/optimizer/linux.py"
    for name in ("player/generate.py", "recomp/translate.py", "recomp/operations.py",
                 "recomp/ee_opcodes.inc", "recomp/vectors.py", "recomp/vector_ops.py"):
        files[name] = root / name
    files["build.py"] = root / "player/optimizer/build.py"
    for name in LIBS if tools else LINUX_LIBS:
        files["lib/" + name] = folder / "optimizer/lib" / name
    digest = hashlib.sha256()
    for name in (("CTTR.exe", "shaderc_shared.dll") if tools else ("CTTR", "lib/libshaderc_shared.so.1")):
        digest.update(hashlib.sha256((folder / name).read_bytes()).digest())
    # Linux embeds a Python zip application after the ELF image. This keeps
    # the kit inside the executable verified by existing launchers.
    output = folder / ("optimizer.pak" if tools else "CTTR")
    with ZipFile(output, "w" if tools else "a", ZIP_DEFLATED, compresslevel=5) as archive:
        for name, path in sorted(files.items()):
            data = path.read_bytes()
            archive.writestr(name, data)
            digest.update(name.encode())
            digest.update(hashlib.sha256(data).digest())
        archive.comment = digest.hexdigest()[:32].encode("ascii")
