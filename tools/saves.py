"""Manage optional PC profiles and verified CTTR backups."""
import argparse
import contextlib
import hashlib
import io
import json
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import time
import zipfile
import zlib

ROOT = Path(__file__).resolve().parents[1]
SAVES = ROOT / "saves"
ORIGINAL = ROOT / "local/player-profile/saves"
LIMIT = 8 * 1024 * 1024
FORMAT = "CTTR-PC-1"
NAMES = tuple(f"slot-{i}.sav" for i in range(1, 6))
MAGIC = b"CTTRsav1"
RECORD_SIZE = 5681


def require(condition, message):
    if not condition:
        raise ValueError(message)


def pack(record):
    require(len(record) == RECORD_SIZE and struct.unpack_from("<I", record, 8)[0] == RECORD_SIZE-24,
            "Invalid game record")
    return MAGIC + struct.pack("<I", zlib.crc32(record)) + record


def checked_files(files):
    for name, blob in files.items():
        require(name in NAMES, f"Invalid save filename {name!r}")
        require(blob == pack(blob[12:]), f"Damaged file {name}")
    return files


def legacy(files):
    """Import progress from the previous source launcher's .cttr archives."""
    result = {}
    for i, name in enumerate(NAMES, 1):
        key = f"BASLUS-21191-C{i}"
        if f"{key}/{key}" in files:
            result[name] = pack(files[f"{key}/{key}"])
    require(result or not files, "No compatible progress in previous archive")
    return result


def read_files(folder):
    files = {}
    for name in NAMES:
        path = folder / name
        if path.exists():
            require(path.stat().st_size == RECORD_SIZE+12, f"Damaged file {path}")
            files[name] = path.read_bytes()
    return checked_files(files)


def digest(files):
    return {k: hashlib.sha256(v).hexdigest() for k, v in files.items()}


def encode(files):
    buffer = io.BytesIO()
    with zipfile.ZipFile(buffer, "w", compression=zipfile.ZIP_DEFLATED) as z:
        z.writestr("manifest.json", json.dumps({"format": FORMAT, "files": digest(checked_files(files))}))
        for name, data in files.items():
            z.writestr(name, data)
    return buffer.getvalue()


def decode(blob):
    require(len(blob) <= LIMIT + 131072, "Oversized archive")
    try:
        with zipfile.ZipFile(io.BytesIO(blob)) as z:
            names = z.namelist()
            require(len(set(names)) == len(names) <= 257 and "manifest.json" in names and
                    sum(i.file_size for i in z.infolist()) <= LIMIT+65536, "Invalid archive directory")
            manifest = json.loads(z.read("manifest.json"))
            files = {k: z.read(k) for k in names if k != "manifest.json"}
            if manifest == {"format": "CTTR-US-1", "files": digest(files)}:
                return legacy(files)
            require(manifest == {"format": FORMAT, "files": digest(files)}, "Save checksum mismatch")
            return checked_files(files)
    except (zipfile.BadZipFile, zlib.error, struct.error, RuntimeError, EOFError, OSError, UnicodeError, ValueError) as exc:
        raise ValueError(f"Unreadable save ({exc})") from exc


def atomic(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as out:
        tmp = Path(out.name)
        try:
            out.write(data)
            out.flush()
            os.fsync(out.fileno())
        except BaseException:
            out.close()
            tmp.unlink(missing_ok=True)
            raise
    try:
        os.replace(tmp, path)
    finally:
        tmp.unlink(missing_ok=True)


@contextlib.contextmanager
def locked(folder):
    folder.mkdir(parents=True, exist_ok=True)
    with (folder / ".lock").open("a+b") as lock:
        lock.seek(0)
        if os.name == "nt":
            import msvcrt
            msvcrt.locking(lock.fileno(), msvcrt.LK_NBLCK, 1)
        else:
            import fcntl
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        yield


def slot(number):
    if number == "last":
        last = SAVES / "last.txt"
        number = last.read_text().strip() if last.exists() else "1"
    require(str(number) in tuple("12345678"), "Choose slot 1 through 8 or last")
    return SAVES / f"slot-{number}"


def backups(folder):
    return sorted((folder / "backups").glob("*.cttr"), reverse=True)


def commit(folder, files):
    data = encode(files)
    require(decode(data) == files, "Save verification failed")
    current = folder / "progress.cttr"
    if current.exists():
        old = current.read_bytes()
        previous = decode(old)
        if previous == files:
            return
        history = backups(folder)
        if previous and (not history or history[0].read_bytes() != old):
            atomic(folder / "backups" / f"{time.time_ns()}.cttr", old)
    if files and not backups(folder):
        atomic(folder / "backups" / f"{time.time_ns()}.cttr", data)
    atomic(current, data)
    for older in backups(folder)[10:]:
        older.unlink()
    print(f"[save] {folder.name} committed {len(files)} game files", flush=True)


def load(folder):
    current = folder / "progress.cttr"
    if current.exists():
        try:
            return decode(current.read_bytes())
        except ValueError:
            pass
    for copy in backups(folder):
        blob = copy.read_bytes()
        try:
            files = decode(blob)
        except ValueError:
            continue
        if current.exists():
            atomic(folder / f"damaged-{time.time_ns()}.cttr", current.read_bytes())
        atomic(current, blob)
        print(f"[save] Recovered {folder.name} from {copy.name}", flush=True)
        return files
    raise ValueError("No verified save available. Existing files were left untouched.")


def run(folder, command):
    if command[:1] == ["--"]:
        command = command[1:]
    require(command and "--save-dir" not in command and "--quick-dir" not in command, "Invalid runner options")
    live = folder / "files"
    if not (folder / "progress.cttr").exists() and not backups(folder):
        commit(folder, read_files(live))
    files = load(folder)
    # First launch of a converted profile. Once initialized, the files are
    # authoritative, including changes made just before an interrupted exit.
    if not (live / ".ready").exists():
        for name, data in files.items():
            if not (live / name).exists():
                atomic(live / name, data)
        atomic(live / ".ready", b"1")
    env = dict(os.environ, CTTR_PROFILE=folder.name[-1])
    with subprocess.Popen([*command, "--save-dir", str(live), "--quick-dir", str(folder)], env=env) as child:
        atomic(SAVES / "last.txt", folder.name[-1].encode())
        while True:
            status = child.poll()
            try:
                changed = read_files(live)
                if changed != files:
                    commit(folder, changed)
                    files = changed
            except (OSError, ValueError) as exc:
                if status is not None:
                    raise ValueError(f"Check the save files at {live} ({exc})") from exc
                print(f"[save] Will retry ({exc})", file=sys.stderr, flush=True)
            if status is not None:
                return status
            time.sleep(.5)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="action", required=True)
    sub.add_parser("list")
    for name in ("import", "backup", "export", "run"):
        cmd = sub.add_parser(name)
        cmd.add_argument("slot")
        if name == "import":
            cmd.add_argument("source", nargs="?", type=Path, default=ORIGINAL)
        if name == "export":
            cmd.add_argument("destination", type=Path)
        if name == "run":
            cmd.add_argument("command", nargs=argparse.REMAINDER)
    args = parser.parse_args()
    if args.action == "list":
        for i in range(1, 9):
            folder = slot(i)
            current = folder / "progress.cttr"
            state = "empty"
            if current.exists():
                try:
                    state = f"{len(decode(current.read_bytes()))} game files"
                except ValueError:
                    state = "damaged"
            print(f"{i}  {state}, {len(backups(folder))} backups")
        return
    folder = slot(args.slot)
    with locked(folder):
        if args.action == "import":
            require(not (folder / "progress.cttr").exists() and not backups(folder)
                    and not (folder / "files").exists(), "Import requires an unused slot")
            if args.source.is_dir():
                files = read_files(args.source)
            else:
                require(args.source.stat().st_size <= LIMIT+131072, "Source too large")
                files = decode(args.source.read_bytes())
            require(files, "No CTTR saves found")
            commit(folder, files)
        elif args.action == "backup":
            path = folder / f"manual-{time.time_ns()}.cttr"
            atomic(path, encode(load(folder)))
            print(path)
        elif args.action == "export":
            data = encode(load(folder))
            with args.destination.open("xb") as out:
                out.write(data)
        else:
            return run(folder, args.command)


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, ValueError) as exc:
        sys.exit(f"[save] {exc}")
