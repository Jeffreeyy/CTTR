"""Compile CTTR from a private ISO. All generated files stay in the build tree."""
from pathlib import Path
import sys
from binascii import crc32

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from recomp.translate import HOOKS, executable, translate


def generate(iso, folder):
    elf = executable(iso)
    if len(elf) != 4928124 or crc32(elf) != 0x8e6ed2ff:
        raise ValueError("Expected the original US SLUS_211.91 executable")
    translate(elf, folder, disc_backed=True)
    (folder / "disc").mkdir(exist_ok=True)
    (folder / "disc" / "SLUS_211.91").write_bytes(elf)


def hooks(output):
    # Keep interpreter and native control patches at the same checked sites.
    cases = ['switch (pc) {']
    for pc, (word, body) in HOOKS.items():
        cases.append(f'case {pc}u: if (instruction.word == {word}u) {{')
        cases.append(body.format(original='', redirect='return false;', unwind='{c.pc=pc|kUnwind;return false;}'))
        if '{original}' not in body:
            cases.append('return true;')
        cases.append('} break;')
    cases.append('}')
    output.write_text('\n'.join(cases) + '\n', encoding='ascii')


if __name__ == "__main__":
    if sys.argv[1] == '--hooks':
        hooks(Path(sys.argv[2]))
    else:
        generate(Path(sys.argv[1]), Path(sys.argv[2]))
