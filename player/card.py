"""CTTR slot export to a standard raw 8 MiB PlayStation 2 memory card."""
from functools import lru_cache
import struct

MAGIC = b"Sony PS2 Memory Card Format "
PAGES_PER_CARD = 16384
RAW_PAGE = 528
CARD_BYTES = PAGES_PER_CARD * RAW_PAGE
BLOCK = 16
SECTOR = 512
CLUSTER = 2 * SECTOR
FAT_TABLE = 8
DATA = FAT_TABLE + 1 + 32
CAPACITY = PAGES_PER_CARD // 2 - BLOCK - DATA  # last two erase blocks reserved
END = 0xffffffff


def _parity_masks():
    # An ECC parity pair partitions all 1024 bits in a sector fragment
    # according to one bit of their column (3) or row (7) address.
    bits = (1 << 1024) - 1
    for bit in range(10):
        run = 1 << bit
        low = bits // ((1 << run) + 1)
        yield low


_MASKS = tuple(_parity_masks())


@lru_cache(maxsize=256)
def _ecc(fragment):
    bits = int.from_bytes(fragment, "little")
    odd = bits.bit_count() & 1
    parity = sum(((bits & low).bit_count() & 1) << i for i, low in enumerate(_MASKS))
    other = parity ^ (1023 if odd else 0)
    column = (parity & 7) | ((other & 7) << 4)
    return bytes((column ^ 0x77, (parity >> 3) ^ 127, (other >> 3) ^ 127))


def ecc_page(data):
    if len(data) != SECTOR:
        raise ValueError("A card page must contain 512 data bytes")
    return b"".join(_ecc(bytes(data[i:i+128])) for i in range(0, SECTOR, 128)) + bytes(4)


def make_card(when, files):
    """Lay out root, one directory per save and consecutive file extents."""
    folders = {}
    for path, content in files.items():
        names = path.split("/")
        if len(names) != 2 or any(not 1 <= len(n) <= 32 or n in (".", "..") or
                                  not n.isascii() or not n.isprintable() for n in names):
            raise ValueError(f"Unsupported card path {path!r}")
        folders.setdefault(names[0], {})[names[1]] = content
    stamp = struct.pack("<x5BH", when.tm_sec, when.tm_min, when.tm_hour, when.tm_mday, when.tm_mon, when.tm_year)

    def entry(name, mode, size=0, first=0, index=0):
        return struct.pack("<H2xI8sII8s32x32s416x", mode, size, stamp, first, index, stamp, name.encode("ascii"))

    image = bytearray(b"\xff") * CARD_BYTES

    def write(page, payload):
        for i in range(0, len(payload), SECTOR):
            data = payload[i:i+SECTOR].ljust(SECTOR, b"\0")
            pos = (page + i // SECTOR) * RAW_PAGE
            image[pos:pos+RAW_PAGE] = data + ecc_page(data)

    links = []
    def reserve(size):
        if not size:
            return END
        start = len(links)
        limit = start + (size + CLUSTER - 1) // CLUSTER
        if limit > CAPACITY:
            raise ValueError("Save files and directories do not fit on the card")
        links.extend(0x80000000 | n for n in range(start+1, limit))
        links.append(END)
        return start

    def emit(first, content):
        if content:
            padded = content + bytes(-len(content) % CLUSTER)
            write(2 * (DATA + first), padded)

    root = [entry(".", 0x8427, 2 + len(folders)), entry("..", 0xa426)]
    reserve((len(folders) + 2) * SECTOR)
    for folder, children in folders.items():
        count = len(children) + 2
        directory = reserve(count * SECTOR)
        entries = [entry(".", 0x8427, index=len(root)), entry("..", 0x8427)]
        root.append(entry(folder, 0x8427, count, directory))
        for name, content in children.items():
            first = reserve(len(content))
            entries.append(entry(name, 0x8417, len(content), first))
            emit(first, content)
        emit(directory, b"".join(entries))
    emit(0, b"".join(root))

    # FAT indices are physical, while file links are relative to DATA.
    links.extend([0x7fffffff] * (CAPACITY - len(links)))
    table = struct.pack(f"<{CAPACITY}I", *links)
    write(2 * (FAT_TABLE + 1), table.ljust(32 * CLUSTER, b"\xff"))
    indices = struct.pack("<32I", *range(FAT_TABLE + 1, DATA))
    write(2 * FAT_TABLE, indices.ljust(CLUSTER, b"\xff"))
    header = bytearray(SECTOR)
    header[:len(MAGIC)] = MAGIC
    header[28:35] = b"1.2.0.0"
    struct.pack_into("<4H6I", header, 40, SECTOR, 2, BLOCK, 0xff00, PAGES_PER_CARD//2,
                     DATA, CAPACITY, 0, 1023, 1022)
    struct.pack_into("<I", header, 80, FAT_TABLE)
    header[208:336] = b"\xff" * 128
    header[336:338] = b"\x02\x2b"
    write(0, header)
    return bytes(image)
