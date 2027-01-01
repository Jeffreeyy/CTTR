"""Entry point of the Linux player's embedded, disc-free setup archive."""
from pathlib import Path
import sys
import tempfile
from zipfile import ZipFile


def setup(executable, disc, cache):
    if sys.version_info < (3, 10):
        sys.exit("CTTR setup requires Python 3.10 or later")
    with tempfile.TemporaryDirectory(prefix="setup-", dir=cache) as temp:
        kit = Path(temp)
        with ZipFile(executable) as archive:
            archive.extractall(kit)
        (kit / "lib/cttr_catalog").chmod(0o700)
        sys.path.insert(0, temp)
        from build import main
        return main(disc, cache, executable.parent)


if __name__ == "__main__":
    sys.exit(setup(*map(Path, sys.argv)))
