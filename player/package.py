"""Make an accelerated private build or an interpreter build without a disc."""
import argparse
import os
from pathlib import Path
import platform
import shutil
import subprocess
import sys
import tempfile

SOURCE = Path(__file__).resolve().parent
SYSTEM = platform.system()
APP = {'Windows': 'CTTR.exe', 'Darwin': 'CTTR.app/Contents/MacOS/CTTR', 'Linux': 'CTTR'}[SYSTEM]


def run(*args, **kwargs):
    subprocess.run(args, check=True, **kwargs)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('iso', type=Path, nargs='?', help='US disc for the accelerated build')
    parser.add_argument('--no-launch', action='store_true',
                        help='Never start the player. Skip training and launch tests.')
    parser.add_argument('--generic', action='store_true', help='Build the slower interpreter without disc data')
    parser.add_argument('--build', type=Path, default=SOURCE.parent / 'local' / ('player-' + SYSTEM))
    parser.add_argument('--jobs', type=int, default=min(8, os.cpu_count() or 2))
    parser.add_argument('--sdl', type=Path, help='Use an unpacked SDL 2.32.10 source tree offline')
    parser.add_argument('--shaderc', type=Path, help='Use a local Silk.NET.Shaderc.Native 2.23.0 archive')
    parser.add_argument('--wgpu', type=Path, help='Use a local wgpu-native v29.0.1.1 release on macOS')
    parser.add_argument('--software', action='store_true', help='Build without the hardware renderer')
    parser.add_argument('--recordings', type=Path, help='Use an existing private VU capture directory')
    args = parser.parse_args()
    if args.generic == bool(args.iso) or (args.generic and args.recordings):
        parser.error('Choose an ISO or --generic. Only accelerated builds use recordings.')
    iso = args.iso.resolve(strict=True) if args.iso else None
    build = args.build.resolve()
    if (iso and not iso.is_file()) or args.jobs < 1:
        parser.error('Supply a file and at least one build job')
    os.environ.setdefault('CC', 'clang')
    os.environ.setdefault('CXX', 'clang++')
    config = ['cmake', '-S', SOURCE, '-B', build, '-G', 'Ninja',
              '-DCMAKE_BUILD_TYPE=Release', '-DCTTR_ISO=' + (str(iso) if iso else '')]
    if args.sdl:
        config.append(f'-DFETCHCONTENT_SOURCE_DIR_SDL2={args.sdl.resolve(strict=True)}')
    if args.shaderc:
        config.append(f'-DCTTR_SHADERC_ARCHIVE={args.shaderc.resolve(strict=True)}')
    if args.wgpu:
        config.append(f'-DCTTR_WGPU_ARCHIVE={args.wgpu.resolve(strict=True)}')
    if args.software:
        config.extend(['-DCTTR_HARDWARE=OFF', '-DCTTR_COMPUTE=OFF'])
    else:
        config.extend(['-UCTTR_HARDWARE', '-UCTTR_COMPUTE'])

    def compile_player(recordings):
        run(*config, f'-DCTTR_RECORDINGS={recordings}')
        run('cmake', '--build', build, '--target', 'CTTR', '--parallel', str(args.jobs))

    recordings = args.recordings.resolve(strict=True) if args.recordings else build / 'training'
    if iso and not args.recordings and not all(any((recordings / name).glob('*.bin')) for name in ('vu0', 'vu1')):
        if args.no_launch:
            recordings = ''
        else:
            from train import capture
            compile_player('')
            capture(build / APP, iso, recordings)
    compile_player(recordings if iso else '')
    # A fresh staging directory prevents old saves, caches or recordings from
    # slipping into the archive, including when rebuilding in the same folder.
    stage = Path(tempfile.mkdtemp(prefix='package-', dir=build))
    title = 'CTTR-' + ('macOS' if SYSTEM == 'Darwin' else SYSTEM) + '-' + platform.machine()
    if args.generic:
        title += '-interpreter'
    folder = stage / title
    run('cmake', '--install', build, '--prefix', folder)
    if not args.no_launch:
        run(sys.executable, SOURCE / 'tests' / 'launch.py', folder / APP, *([iso] if iso else []))
    archive = shutil.make_archive(str(build / title), 'zip' if SYSTEM == 'Windows' else 'gztar',
                                  root_dir=stage, base_dir=title)
    print(f'Player at {folder / APP}')
    print(f'{"Private" if iso else "Interpreter"} archive at {archive}')


if __name__ == '__main__':
    main()
