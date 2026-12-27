"""Native CTTR profiles. The game sees a private, preformatted compatibility image."""
import argparse
import contextlib
import hashlib
import io
import json
import os
from pathlib import Path
import re
import struct
import subprocess
import sys
import tempfile
import time
import zipfile
import zlib

from player import mcformat as mc

ROOT = Path(__file__).resolve().parent
SAVES = ROOT / "saves"
ORIGINAL = ROOT / "local/player-profile/cttr.ps2"

GAME = re.compile(r"BASLUS-21191(?:[-_][A-Za-z0-9_-]+)?")
NAME = re.compile(r"[A-Za-z0-9_. -]{1,32}")
LIMIT = 8 * 1024 * 1024
FORMAT = "CTTR-US-1"


def require(condition, message):
    if not condition:
        raise ValueError(message)


def checked_files(files):
    require(len(files) <= 256 and sum(map(len, files.values())) <= LIMIT, "Save too large")
    for path in files:
        folder, sep, name = path.partition("/")
        require(sep and GAME.fullmatch(folder) and NAME.fullmatch(name) and name not in (".", ".."),
                f"Invalid game path {path!r}")
    return files


def card_files(raw):
    """Read standard USA saves, following the indirect FAT and fragmented chains."""
    require(len(raw) == mc.CARD_BYTES and raw.startswith(mc.MAGIC), "Expected a formatted 8 MB PS2 card")
    def page(i):
        require(0 <= i < mc.PAGES_PER_CARD, "Page outside card")
        p = i * mc.RAW_PAGE
        data = raw[p:p+512]
        require(mc.ecc_page(data)[:12] == raw[p+512:p+524], f"Bad page checksum at {i}")
        return data

    sb = page(0)
    require(struct.unpack_from("<3H", sb, 40) == (512, 2, 16), "Unsupported card geometry")
    clusters, start, count, root, _, backup = struct.unpack_from("<6I", sb, 48)
    require(clusters == 8192 and 0 < start < clusters and 0 < count <= clusters-start and
            backup < 1024, "Invalid allocation layout")
    for i in [backup*16, backup*16+1]:
        require(raw[i*528:i*528+4] == b"\xff"*4, "Interrupted card transaction")

    def cluster(n):
        return page(2*n) + page(2*n+1)

    indirect = struct.unpack_from("<I", sb, 80)[0]
    require(0 < indirect < start, "Invalid indirect FAT")
    indices = struct.unpack("<256I", cluster(indirect))
    fat = []
    for n in indices[:(count+255)//256]:
        require(0 < n < start, "Invalid FAT")
        fat.extend(struct.unpack("<256I", cluster(n)))

    used = set()
    def chain(n, size):
        if not size:
            return b""
        blocks = []
        while n != 0xffffffff:
            require(0 <= n < count and n not in used and fat[n] & 0x80000000, "Invalid or shared cluster")
            used.add(n)
            blocks.append(cluster(start+n))
            n = fat[n] if fat[n] == 0xffffffff else fat[n] & 0x7fffffff
        require(len(blocks) == (size+1023)//1024, "Incomplete file chain")
        return b"".join(blocks)[:size]

    def directory(first, entries):
        require(2 <= entries <= 2*count, "Invalid directory length")
        data = chain(first, entries*512)
        require(data[64:66] == b".\0" and data[576:579] == b"..\0", "Invalid directory header")
        for p in range(1024, len(data), 512):
            mode, size, child = struct.unpack_from("<H2xI8xI", data, p)
            if mode & 0x8000:
                yield data[p+64:p+96].split(b"\0")[0], mode, size, child

    files = {}
    require(root < count, "Invalid root")
    length = struct.unpack_from("<I", page(2*(start+root)), 4)[0]
    for folder, mode, size, child in directory(root, length):
        folder = folder.decode("ascii", "replace")
        if not GAME.fullmatch(folder):
            continue
        require(mode & 32, "Expected game directory")
        for name, kind, length, first in directory(child, size):
            path = folder + "/" + name.decode("ascii")
            require(kind & 16 and not kind & 32 and path not in files, "Invalid game entry")
            files[path] = chain(first, length)
    return checked_files(files)


def make_card(files):
    items = [("file", name, data) for name, data in checked_files(files).items()]
    return mc.make_card(time.gmtime(time.time()+9*3600), items=items)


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
            files = checked_files({k: z.read(k) for k in names if k != "manifest.json"})
            require(manifest == {"format": FORMAT, "files": digest(files)}, "Save checksum mismatch")
            return files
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
    require(command and "--memcard" not in command and "--quick-dir" not in command, "Invalid runner options")
    if not (folder / "progress.cttr").exists() and not backups(folder):
        commit(folder, {})
    files = load(folder)
    image = make_card(files)
    require(card_files(image) == files, "Compatibility image verification failed")
    sessions = folder / "sessions"
    sessions.mkdir(exist_ok=True)
    work = Path(tempfile.mkdtemp(dir=sessions))
    card = work / "game.ps2"
    atomic(card, image)
    last = card.stat().st_mtime_ns
    cmd = [*command, "--memcard", str(card), "--quick-dir", str(folder)]
    print(f"[save] {folder.name} loaded {len(files)} game files", flush=True)
    env = os.environ.copy()
    env.setdefault("CTTR_SLOT_UI", "1")
    env["CTTR_PROFILE"] = folder.name[-1]
    with subprocess.Popen(cmd, env=env) as child:
        atomic(SAVES / "last.txt", folder.name[-1].encode())
        while True:
            status = child.poll()
            try:
                stamp = card.stat().st_mtime_ns
                if stamp != last or status is not None:
                    changed = card_files(card.read_bytes())
                    if changed != files:
                        require(card_files(make_card(changed)) == changed, "Cannot rebuild changed save")
                        commit(folder, changed)
                        files = changed
                    last = stamp
            except (OSError, ValueError) as exc:
                if status is not None:
                    raise ValueError(f"Uncommitted session preserved at {card} ({exc})") from exc
                print(f"[save] Will retry ({exc})", file=sys.stderr, flush=True)
            if status is not None:
                break
            time.sleep(.5)
    # Keep interrupted sessions and any alternate card created by the runtime.
    if status == 0 and not list(work.glob("game.*.ps2")):
        # Discard only byte-identical copies of the initial compatibility image.
        snapshots = work / "game.backups"
        for snapshot in snapshots.glob("game_*.ps2"):
            if snapshot.read_bytes() == image:
                snapshot.unlink()
        if snapshots.is_dir() and not any(snapshots.iterdir()):
            snapshots.rmdir()
        card.unlink()
        (work / "game.ps2.lock").unlink(missing_ok=True)
        if not any(work.iterdir()):
            work.rmdir()
    else:
        print(f"[save] Session retained at {work}", file=sys.stderr)
    return status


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
            pending = len(list((folder / "sessions").glob("*/game.ps2")))
            print(f"{i}  {state}, {len(backups(folder))} backups, {pending} session images")
        return
    folder = slot(args.slot)
    with locked(folder):
        if args.action == "import":
            require(not (folder / "progress.cttr").exists() and not backups(folder), "Import requires an unused slot")
            require(args.source.stat().st_size <= mc.CARD_BYTES, "Source too large")
            data = args.source.read_bytes()
            files = decode(data) if args.source.suffix.lower()==".cttr" else card_files(data)
            require(files, "No US CTTR files found")
            require(card_files(make_card(files)) == files, "Save cannot be rebuilt")
            commit(folder, files)
        elif args.action == "backup":
            path = folder / f"manual-{time.time_ns()}.cttr"
            atomic(path, encode(load(folder)))
            print(path)
        elif args.action == "export":
            files = load(folder)
            data = make_card(files)
            require(card_files(data) == files, "Export verification failed")
            with args.destination.open("xb") as out:
                out.write(data)
        else:
            return run(folder, args.command)


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, ValueError) as exc:
        sys.exit(f"[save] {exc}")
