"""Build formatted memory cards for CTTR save slots.

Adapted from PS2 Native Recomp's scripts/mcformat.py (GPL-3.0-or-later).
See ORIGINS.md and NOTICE.txt for credits and the source revision.

Where each rule comes from (public documentation and permissive sources only; no GPL code was read or used):
  [mymc]   mymc by Ross Ridge, public domain: ps2mc.py (superblock, indirect FAT, FAT, format), ps2mc_dir.py (directory
           entries, date format), ps2mc_ecc.py (the ECC). https://github.com/ps2dev/mymc
  [mcman]  mcman, the memory card module of ps2sdk (Academic Free License 2.0): iop/memorycard/mcman/src/main.c (McReadPage,
           McDataChecksum, mcman_correctdata, mcman_setdevinfos, mcman_checkBackupBlocks, McCreateDirentry),
           ps2mc_fio.c (mcman_format2), mcman-internal.h (MCDevInfo, flags). https://github.com/ps2dev/ps2sdk
Both sources agree on every number below. The card 8 MB layout (superblock at page 0, indirect FAT in cluster 8, FAT in clusters
9 to 40, root directory at cluster 41) is the one a console writes: [mymc] format() derives it from the page and block sizes.
"""

import struct

# Card geometry. [mymc] PS2MC_STANDARD_PAGE_SIZE, PS2MC_STANDARD_PAGES_PER_CARD, PS2MC_STANDARD_PAGES_PER_ERASE_BLOCK,
# PS2MC_CLUSTER_SIZE; [mcman] the card answers command 0x26 with the same three numbers (page 512, block 16 pages, 16384 pages).
PAGE_SIZE = 512
SPARE_SIZE = ((PAGE_SIZE + 127) // 128) * 4  # [mymc] _calculate_derived: 4 bytes per 128 bytes; [mcman] mcman_sparesize: page/32
RAW_PAGE = PAGE_SIZE + SPARE_SIZE
PAGES_PER_CARD = 16384
PAGES_PER_BLOCK = 16
CLUSTER_SIZE = 1024
PAGES_PER_CLUSTER = CLUSTER_SIZE // PAGE_SIZE
CLUSTERS_PER_CARD = PAGES_PER_CARD // PAGES_PER_CLUSTER
CLUSTERS_PER_BLOCK = PAGES_PER_BLOCK // PAGES_PER_CLUSTER
BLOCKS_PER_CARD = PAGES_PER_CARD // PAGES_PER_BLOCK
CARD_BYTES = PAGES_PER_CARD * RAW_PAGE

# [mymc] constants at the top of ps2mc.py; [mcman] SUPERBLOCK_MAGIC and SUPERBLOCK_VERSION in main.c
MAGIC = b"Sony PS2 Memory Card Format "
VERSION = b"1.2.0.0"
FAT_ALLOCATED_BIT = 0x80000000
FAT_CHAIN_END = 0xFFFFFFFF            # in use, last cluster of its chain
FAT_FREE = 0x7FFFFFFF                 # [mymc] PS2MC_FAT_CLUSTER_MASK; mcman writes the same value for an unused cluster
MAX_INDIRECT_FAT_CLUSTERS = 32
INDIRECT_FAT_OFFSET = 0x2000
ENTRIES_PER_CLUSTER = CLUSTER_SIZE // 4

# [mymc] ps2mc_dir.py
DIRENT_LENGTH = 512
DF_READ, DF_WRITE, DF_EXECUTE, DF_DIR, DF_0400, DF_HIDDEN, DF_EXISTS = 0x0001, 0x0002, 0x0004, 0x0020, 0x0400, 0x2000, 0x8000
DF_FILE = 0x0010
MODE_DOT = DF_READ | DF_WRITE | DF_EXECUTE | DF_DIR | DF_0400 | DF_EXISTS   # 0x8427, [mcman] McCreateDirentry says so too
MODE_DOTDOT = DF_WRITE | DF_EXECUTE | DF_DIR | DF_0400 | DF_HIDDEN | DF_EXISTS  # 0xA426 for the root directory's ".."
SUPERBLOCK_FORMAT = "<28s12sHHHHLLLLLL8x128s128sbbxx"  # [mymc] pack_superblock; 340 bytes, [mcman] MCDevInfo up to cardtype/cardflags
SUPERBLOCK_BYTES = struct.calcsize(SUPERBLOCK_FORMAT)
CARD_TYPE_PS2 = 2      # [mymc] write_superblock; the only type a PS2 card may have
CARD_FLAGS = 0x2B      # [mymc] write_superblock; the card reports the same byte for command 0x26 ([mcman] McGetCardSpec: flags = p[2])


# ---------------------------------------------------------------------------------------------------------------------
# ECC. [mymc] ps2mc_ecc.py _ecc_calculate and [mcman] McDataChecksum compute the same three bytes for each 128 bytes of data:
#   column parity starts at 0x77 and takes, for every data byte, the parity of the byte's bits under the masks
#   0x55 0x33 0x0F (bits 0 to 2) and 0xAA 0xCC 0xF0 (bits 4 to 6); line parity starts at 0x7F and, for every byte whose bits
#   have odd parity, takes the byte's index (~index for the first line byte, index for the second).
_PARITY = [bin(b).count("1") & 1 for b in range(256)]
_COLUMN_MASKS = (0x55, 0x33, 0x0F, 0x00, 0xAA, 0xCC, 0xF0)
_COLUMN = [sum(_PARITY[b & m] << i for i, m in enumerate(_COLUMN_MASKS)) for b in range(256)]


_PARITY_TABLE = bytes(_PARITY)
_popcount = int.bit_count if hasattr(int, "bit_count") else (lambda n: bin(n).count("1"))  # int.bit_count needs Python 3.10
# for each bit j of the byte index: a 128-byte mask with 0x01 where the index has that bit set
_INDEX_MASKS = [int.from_bytes(bytes((i >> j) & 1 for i in range(128)), "little") for j in range(7)]


def ecc_chunk(chunk):
    """Compute the three ECC bytes of a 128-byte chunk."""
    folded = int.from_bytes(chunk, "little")
    for shift in (512, 256, 128, 64, 32, 16, 8):
        folded ^= folded >> shift
    folded &= 0xFF  # XOR of all 128 bytes
    odd = int.from_bytes(chunk.translate(_PARITY_TABLE), "little")  # byte i is 1 where data byte i has odd parity
    line1 = 0x7F
    for j in range(7):
        if _popcount(odd & _INDEX_MASKS[j]) & 1:
            line1 ^= 1 << j
    total = _PARITY[folded]  # parity of the number of odd-parity bytes
    line0 = 0x7F
    for j in range(7):
        # ~i has bit j set where i does not, so the byte count with odd parity enters as well
        if (total ^ (_popcount(odd & _INDEX_MASKS[j]) & 1)):
            line0 ^= 1 << j
    return bytes((0x77 ^ _COLUMN[folded], line0, line1))


def ecc_page(data):
    """The 12 ECC bytes of one 512-byte page (4 chunks of 3 bytes) followed by the 4 spare bytes the console leaves 0."""
    return b"".join(ecc_chunk(data[i:i + 128]) for i in range(0, PAGE_SIZE, 128)) + bytes(SPARE_SIZE - 12)


def tod(when):
    """A date as the 8 bytes of a directory entry: [mymc] ps2mc_dir.py _tod_fmt "<xBBBBBH" = zero, second, minute, hour, day,
    month, year. The console clock runs on Japan time (UTC+9)."""
    return struct.pack("<xBBBBBH", when.tm_sec, when.tm_min, when.tm_hour, when.tm_mday, when.tm_mon, when.tm_year)


def dirent(mode, length, cluster, parent_entry, created, name):
    """One 512-byte directory entry. [mymc] ps2mc_dir.py _dirent_fmt "<HHL8sLL8sL28x448s":
    mode, 0, length (entries for a directory), created, first cluster, entry number in the parent, modified, attribute, name."""
    return struct.pack("<HHL8sLL8sL28x448s", mode, 0, length, created, cluster, parent_entry, created, 0, name)


def layout():
    """The numbers [mymc] format() works out for a 16384-page card with 512-byte pages."""
    first_ifc = -(-INDIRECT_FAT_OFFSET // CLUSTER_SIZE)                        # indirect FAT starts at 0x2000 = cluster 8
    allocatable = CLUSTERS_PER_CARD - (first_ifc + 2)
    fat_clusters = -(-allocatable // ENTRIES_PER_CLUSTER)
    ifc_clusters = min(-(-fat_clusters // ENTRIES_PER_CLUSTER), MAX_INDIRECT_FAT_CLUSTERS)
    if ifc_clusters == MAX_INDIRECT_FAT_CLUSTERS:
        fat_clusters = ifc_clusters * ENTRIES_PER_CLUSTER
    fat_entries = fat_clusters * ENTRIES_PER_CLUSTER
    alloc_offset = first_ifc + ifc_clusters + fat_clusters                     # 41: the first cluster the files may use
    backup1, backup2 = BLOCKS_PER_CARD - 1, BLOCKS_PER_CARD - 2
    alloc_end = backup2 * CLUSTERS_PER_BLOCK - alloc_offset                    # 8135
    return dict(first_ifc=first_ifc, fat_clusters=fat_clusters, ifc_clusters=ifc_clusters, fat_entries=fat_entries,
                alloc_offset=alloc_offset, alloc_end=alloc_end, backup1=backup1, backup2=backup2)


# ---------------------------------------------------------------------------------------------------------------------
# Files and folders on a new card (--put, --folder). Each entry and each cluster is made when [mymc] would make it, so the card
# looks like one mymc writes from an empty card with the same steps:
#  - [mymc] create_dir_entry: a new entry goes after the folder's last one. A folder takes its first cluster before its entry is
#    written and gets "." (its parent's first cluster and its own index there) and ".." (cluster 0). A file starts empty (length
#    0, cluster 0xFFFFFFFF) and gets its clusters as its bytes are written ([mymc] ps2mc_file.write), each cluster padded with 0.
#  - [mymc] allocate_cluster: the lowest free cluster first. A folder holds two entries per cluster and takes another cluster
#    when an entry does not fit.
#  - The entry count of the top folder is in its "." entry, the count of any other folder in its entry in the parent (the way
#    check_file_system below reads them).
# Modes: [mymc] open() makes files DF_FILE | DF_RWX | DF_0400 and mkdir() folders DF_DIR | DF_RWX | DF_0400, both DF_EXISTS.
MODE_FILE = DF_READ | DF_WRITE | DF_EXECUTE | DF_FILE | DF_0400 | DF_EXISTS     # 0x8417
MODE_FOLDER = DF_READ | DF_WRITE | DF_EXECUTE | DF_DIR | DF_0400 | DF_EXISTS    # 0x8427, also the mode of a folder's "." and ".."
MAX_NAME = 31  # [mymc] create_dir_entry keeps name[:32]; one byte less keeps the 0 that ends a name inside those 32 bytes


class CardTree:
    """The files and folders of a new card, laid out as they are added."""

    def __init__(self, alloc_end, created):
        self.alloc_end = alloc_end
        self.created = created
        self.fat = [FAT_FREE] * alloc_end
        self.fat[0] = FAT_CHAIN_END   # the top folder's first cluster [mymc] format()
        self.lowest = 1               # no cluster below this one is free (nothing is freed here)
        self.data = {}                # allocatable cluster -> the bytes of a file there
        self.root = self._folder("/", None, 0, [0])
        self.folders = [self.root]
        self.files = 0

    @staticmethod
    def _folder(path, parent, index, chain):
        if parent is None:   # the top folder as format() writes it
            entries = [[MODE_DOT, 2, 0, 0, "."], [MODE_DOTDOT, 0, 0, 0, ".."]]
        else:
            entries = [[MODE_FOLDER, 0, parent["chain"][0], index, "."], [MODE_FOLDER, 0, 0, 0, ".."]]
        return {"path": path, "parent": parent, "index": index, "entries": entries, "chain": chain, "names": {}}

    def _take(self):
        while self.lowest < self.alloc_end and self.fat[self.lowest] & FAT_ALLOCATED_BIT:
            self.lowest += 1
        if self.lowest >= self.alloc_end:
            raise ValueError("the files and folders do not fit on the card (%d clusters of %d bytes)" % (self.alloc_end, CLUSTER_SIZE))
        self.fat[self.lowest] = FAT_CHAIN_END
        return self.lowest

    def _grow(self, chain):
        cluster = self._take()
        if chain:
            self.fat[chain[-1]] = FAT_ALLOCATED_BIT | cluster
        chain.append(cluster)
        return cluster

    def _add_entry(self, folder, entry):
        folder["entries"].append(entry)
        if len(folder["entries"]) * DIRENT_LENGTH > len(folder["chain"]) * CLUSTER_SIZE:
            self._grow(folder["chain"])
        count = len(folder["entries"])
        if folder["parent"] is None:
            folder["entries"][0][1] = count
        else:
            folder["parent"]["entries"][folder["index"]][1] = count
        return count - 1

    def _mkdir(self, parent, name):
        cluster = self._take()   # [mymc] create_dir_entry takes the folder's cluster before it writes the folder's entry
        index = self._add_entry(parent, [MODE_FOLDER, 2, cluster, 0, name])
        folder = self._folder(_card_join(parent["path"], name), parent, index, [cluster])
        parent["names"][name] = folder
        self.folders.append(folder)
        return folder

    def _put(self, parent, name, data):
        index = self._add_entry(parent, [MODE_FILE, 0, FAT_CHAIN_END, 0, name])
        chain = []
        for start in range(0, len(data), CLUSTER_SIZE):
            self.data[self._grow(chain)] = data[start:start + CLUSTER_SIZE]
        parent["entries"][index][1] = len(data)
        if chain:
            parent["entries"][index][2] = chain[0]
        parent["names"][name] = None
        self.files += 1

    def add(self, kind, path, data=b""):
        """Puts a file ("file", path, bytes) or a folder ("folder", path) on the card, making the folders of its path that are
        not there yet. Raises ValueError, in words, for a path that cannot be made."""
        names = [name for name in path.split("/") if name]   # [mymc] pathname_split
        if not names:
            raise ValueError("%r names no file or folder" % path)
        for name in names:
            if name in (".", "..") or len(name) > MAX_NAME or any(not " " <= ch <= "~" or ch in "?*" for ch in name):
                raise ValueError("%s: the name %r cannot be used on a card (1 to %d printable ASCII characters, no ? or *, not . or ..)"
                                 % (path, name, MAX_NAME))
        folder = self.root
        for name in names[:-1]:
            if name not in folder["names"]:
                folder = self._mkdir(folder, name)
            elif folder["names"][name] is None:
                raise ValueError("%s is a file, not a folder" % _card_join(folder["path"], name))
            else:
                folder = folder["names"][name]
        name = names[-1]
        there = folder["names"].get(name, False)
        if kind == "folder":
            if there is None:
                raise ValueError("%s is a file, not a folder" % _card_join(folder["path"], name))
            if there is False:
                self._mkdir(folder, name)
        elif there is not False:
            raise ValueError("%s is on the card already" % _card_join(folder["path"], name))
        else:
            self._put(folder, name, data)

    def clusters(self):
        """(allocatable cluster, its bytes) for every cluster the files and folders fill, each padded with 0 to a whole cluster."""
        for cluster, content in self.data.items():
            yield cluster, content + bytes(CLUSTER_SIZE - len(content))
        for folder in self.folders:
            packed = b"".join(dirent(mode, length, cluster, index, self.created, name.encode("ascii"))
                              for mode, length, cluster, index, name in folder["entries"])
            packed += bytes(len(folder["chain"]) * CLUSTER_SIZE - len(packed))
            for n, cluster in enumerate(folder["chain"]):
                yield cluster, packed[n * CLUSTER_SIZE:(n + 1) * CLUSTER_SIZE]


def _card_join(folder, name):
    return ("" if folder == "/" else folder) + "/" + name


def make_card(when, items=()):
    """Returns the bytes of a formatted card, following [mymc] ps2mc.format() and [mcman] mcman_format2(), empty or holding
    `items`: ("file", card path, bytes) and ("folder", card path) in the order they are made (CardTree)."""
    lay = layout()
    created = tod(when)
    tree = CardTree(lay["alloc_end"], created)
    for item in items:
        tree.add(*item)
    data = bytearray(PAGES_PER_CARD * PAGE_SIZE)
    used = bytearray(PAGES_PER_CARD)  # 1 for the pages the format writes; every other page is left erased

    def put_cluster(cluster, content):
        start = cluster * CLUSTER_SIZE
        data[start:start + len(content)] = content
        for page in range(start // PAGE_SIZE, -(-(start + len(content)) // PAGE_SIZE)):
            used[page] = 1

    # indirect FAT (cluster 8): it lists the FAT clusters 9 to 40, the rest is 0xFFFFFFFF [mymc] format()
    ifc = [lay["first_ifc"] + lay["ifc_clusters"] + i for i in range(lay["fat_clusters"])]
    ifc += [0xFFFFFFFF] * (ENTRIES_PER_CLUSTER - len(ifc))
    put_cluster(lay["first_ifc"], struct.pack("<%dL" % ENTRIES_PER_CLUSTER, *ifc))

    # FAT: cluster 0 is the root directory (in use, end of chain), then whatever the files and folders use; the other clusters up
    # to alloc_end are free, the ones after that (the two backup blocks and the rounding of the table) are marked in use so
    # nothing is put there [mymc] format()
    fat = tree.fat + [FAT_CHAIN_END] * (lay["fat_entries"] - lay["alloc_end"])
    for n in range(lay["fat_clusters"]):
        put_cluster(ifc[n], struct.pack("<%dL" % ENTRIES_PER_CLUSTER, *fat[n * ENTRIES_PER_CLUSTER:(n + 1) * ENTRIES_PER_CLUSTER]))

    # root directory: "." and ".." in the first allocatable cluster [mymc] format(), [mcman] McCreateDirentry; then the clusters
    # of the files and folders
    for cluster, content in tree.clusters():
        put_cluster(lay["alloc_offset"] + cluster, content)
    # superblock (page 0) [mymc] pack_superblock/write_superblock
    ifc_list = [lay["first_ifc"] + i for i in range(lay["ifc_clusters"])] + [0] * (MAX_INDIRECT_FAT_CLUSTERS - lay["ifc_clusters"])
    superblock = struct.pack(SUPERBLOCK_FORMAT, MAGIC, VERSION, PAGE_SIZE, PAGES_PER_CLUSTER, PAGES_PER_BLOCK, 0xFF00,
                             CLUSTERS_PER_CARD, lay["alloc_offset"], lay["alloc_end"], 0, lay["backup1"], lay["backup2"],
                             struct.pack("<32L", *ifc_list), struct.pack("<32L", *([0xFFFFFFFF] * 32)), CARD_TYPE_PS2, CARD_FLAGS)
    data[0:PAGE_SIZE] = superblock + bytes(PAGE_SIZE - len(superblock))
    used[0] = 1

    # raw pages: data + ECC for the pages the format wrote; all the others are erased, 0xFF in the data and in the spare bytes,
    # which is how a card looks after a console formats it: [mcman] mcman_format2 tests every block of the card with
    # mcman_writecluster, which ends by erasing the block and checking for 0xFF. The second backup block must be erased too
    # [mymc] write_superblock, [mcman] mcman_checkBackupBlocks reads its first two pages and expects 0xFFFFFFFF there.
    # (mymc fills the whole card with zero pages that have the ECC of zeros instead; a console accepts both.)
    erased_first = lay["backup2"] * PAGES_PER_BLOCK
    assert not any(used[erased_first:erased_first + PAGES_PER_BLOCK])
    out = bytearray()
    for page in range(PAGES_PER_CARD):
        if not used[page]:
            out += b"\xFF" * RAW_PAGE
        else:
            chunk = bytes(data[page * PAGE_SIZE:(page + 1) * PAGE_SIZE])
            out += chunk + ecc_page(chunk)
    return bytes(out)
