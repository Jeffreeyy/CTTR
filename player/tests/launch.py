"""Non-interactive checks that run from an empty directory on any host."""
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile


def mock_disc(filename):
    # Minimal ISO9660 index and an ELF-shaped header with no instructions.
    data = bytearray(20 * 2048)
    def put(sector, offset, value):
        start = 2048 * sector + offset
        data[start:start+len(value)] = value

    def entry(name, sector, length):
        buf = bytearray(33 + len(name))
        buf[0] = len(buf)
        struct.pack_into('<I', buf, 2, sector)
        struct.pack_into('<I', buf, 10, length)
        buf[32] = len(name)
        buf[33:] = name
        return buf

    cnf = b'BOOT2 = cdrom0:\\SLUS_211.91;1\r\n'
    put(16, 0, b'\x01CD001')
    put(16, 80, struct.pack('<I', 20))
    put(16, 156, entry(b'\0', 17, 2048))
    put(17, 0, entry(b'SYSTEM.CNF;1', 18, len(cnf)) + entry(b'SLUS_211.91;1', 19, 52))
    put(18, 0, cnf)
    put(19, 0, b'\x7fELF\x01\x01')
    filename.write_bytes(data)


def test(player, iso=None):
    with tempfile.TemporaryDirectory() as temp:
        work = Path(temp)
        profile = work / 'new profile'
        env = {k: v for k, v in os.environ.items() if not k.startswith(('PS2_', 'CTTR_'))}
        env.update(SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy', CTTR_USER_DIR=str(profile))
        def check(args, status, expected):
            proc = subprocess.run([player, *args], env=env, cwd=work, stdout=subprocess.PIPE,
                                  stderr=subprocess.STDOUT, timeout=15)
            if proc.returncode != status or expected not in proc.stdout:
                raise RuntimeError((args, proc.returncode, proc.stdout[-600:]))
        check(['--check-iso'], 1, b'readable')
        check(['--frames', '1', '--game-dir', work, '--disc', work / 'missing.iso'], 1, b'readable')
        bad = work / 'disc \u00e9 \u6e2c.iso'
        bad.write_bytes(bytes(2048 * 18))
        check([bad, '--check-iso'], 1, b'Invalid PS2 disc')
        mock_disc(bad)
        check(['--check-iso', '--disc', bad], 1, b'original US disc')
        if iso:
            check([iso, '--check-iso'], 0, b'verified SLUS-21191')
        if profile.exists() or (work / 'saves').exists() or list(work.glob('*.ps2')) or (work / 'disc.txt').exists():
            raise RuntimeError('ISO validation changed the user profile')
        print('ISO validation passed without a display or save files')


if __name__ == '__main__':
    test(*(Path(name).resolve(strict=True) for name in sys.argv[1:]))
