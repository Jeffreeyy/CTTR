"""Import unmodified Kenney Input Prompts 1.5A PNGs, or embed the checked-in pack."""
from pathlib import Path
import struct
import sys
import zipfile
import zlib

PACK = Path(__file__).with_name('input-prompts.pak')
FLAGS = PACK.with_name('flags.pak')


def collect_flags(source):
    """Keep only two-letter 128px flag icons from Kenney Flag Pack 1.1."""
    import re
    with zipfile.ZipFile(source) as incoming, zipfile.ZipFile(FLAGS, 'w') as archive:
        for path in sorted(incoming.namelist()):
            match = re.fullmatch(r'Large [^/]+/([A-Z]{2})\.png', path)
            if match:
                entry = zipfile.ZipInfo('flag_' + match[1] + '.png')
                entry.create_system = 0
                data = incoming.read(path)
                decode(data)
                archive.writestr(entry, data)
        license_lines = incoming.read('License.txt').splitlines()
        FLAGS.with_name('Flag-License.txt').write_bytes(b'\n'.join(line.rstrip() for line in license_lines).strip(b'\n') + b'\n')


def collect(root):
    # Keep both versions, but omit controller illustrations, battery meters,
    # motion diagrams and other artwork CTTR has no corresponding input for.
    import re
    use = re.compile(
        r'keyboard(?:_.+)?|mouse_.+|flair_disabled|generic_button_square|'
        r'\w+_dpad(?:_up|_down|_left|_right|_none)?|switch_(?:buttons_)?(?:up|down|left|right)|'
        r'\w+_stick(?:_[lrc])?(?:_press)?|steam_pad(?:_center)?|'
        r'\w+_button_(?:a|b|x|y|z|c|1|2|l|r|zl|zr|l[12]|r[12]|sl|sr|cross|circle|triangle|square|'
        r'plus|minus|home|options|share|guide|view|create|back|start|menu|select|start_icon|back_icon)|'
        r'playstation_trigger_[lr][12]|gamecube_trigger_[lr]|(?:xbox|steam)_(?:lb|rb|lt|rt|guide)|'
        r'quest_(?:grip|trigger)_(?:left|right)|quest_button_meta|controller_icon|frame_icon')
    with zipfile.ZipFile(PACK, 'w') as archive:
        for path in sorted(root.glob('*/Double/*.png')):
            family = path.parents[1].name
            if family in ('Valve Index', 'Touch'):
                continue
            name = path.stem
            if not use.fullmatch(name.removesuffix('_outline')):
                continue
            if family == 'Nintendo Switch 2':
                name = name.replace('switch_', 'switch2_')
            entry = zipfile.ZipInfo(name + '.png')
            entry.create_system = 0
            archive.writestr(entry, path.read_bytes())


def decode(png):
    # The Double set is exclusively 128 x 128 indexed PNG with filter 0.
    # Preserve the palette (notably mouse highlights) and GS alpha range.
    header = struct.unpack_from('>2I5B', png, 16)
    bits = header[2]
    if header != (128, 128, bits, 3, 0, 0, 0) or bits not in (1, 2, 4, 8):
        raise ValueError('unexpected prompt format')
    chunks = {}
    pos = 8
    while pos < len(png):
        size, kind = struct.unpack_from('>I4s', png, pos)
        chunks[kind] = chunks.get(kind, b'') + png[pos+8:pos+8+size]
        pos += 12 + size
    alpha = chunks.get(b'tRNS', b'').ljust(256, b'\xff')
    palette = b''.join(bytes([r, g, b, (alpha[i]+1)//2])
                       for i, (r, g, b) in enumerate(struct.iter_unpack('BBB', chunks[b'PLTE'])))
    raw = zlib.decompress(chunks[b'IDAT'])
    stride = 16*bits + 1
    if len(raw) != 128*stride or any(raw[::stride]):
        raise ValueError('expected unfiltered scanlines')
    pixels = b''.join(raw[i+1:i+stride] for i in range(0, len(raw), stride))
    if bits < 8:
        pixels = bytes((p >> shift) & ((1 << bits)-1) for p in pixels for shift in range(8-bits, -1, -bits))
    if max(pixels)*4 >= len(palette):
        raise ValueError('bad palette index')
    return palette, pixels


def embed(target):
    # One translation unit, no PNG library or external files at runtime.
    masks, entries = {}, []
    for source in (PACK, FLAGS):
        with zipfile.ZipFile(source) as archive:
            for path in archive.namelist():
                data = decode(archive.read(path))
                index = masks.setdefault(data, len(masks))
                entries.append((path[:-4], index))
    entries.sort()
    with target.open('w', encoding='ascii', newline='\n') as out:
        out.write('#include "native/kenney/atlas.hpp"\nnamespace cttr::glyph {\n')
        for (palette, pixels), index in masks.items():
            colors = ','.join(hex(p[0]) for p in struct.iter_unpack('<I', palette))
            out.write(f'static constexpr unsigned palette{index}[] = {{{colors}}};\n')
            out.write(f'static constexpr char mask{index}[] =\n')
            for pos in range(0, len(pixels), 128):
                out.write('"' + ''.join('\\%03o' % x for x in pixels[pos:pos+128]) + '"\n')
            out.write(';\n')
        out.write('const Image* findImage(std::string_view name) {\nstatic constexpr Image images[] = {\n')
        for name, i in entries:
            out.write(f'    {{"{name}", palette{i}, mask{i}}},\n')
        out.write('''};
    auto it=std::lower_bound(std::begin(images),std::end(images),name,
        [](const Image& image,std::string_view key){return image.name<key;});
    return it!=std::end(images) && it->name==name ? it : nullptr;
}
}
''')


if __name__ == '__main__':
    if sys.argv[1] == '--import-flags':
        collect_flags(Path(sys.argv[2]))
    elif sys.argv[1] == '--import':
        collect(Path(sys.argv[2]))
    else:
        embed(Path(sys.argv[1]))
