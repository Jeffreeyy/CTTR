"""Build, test and package a desktop player. Windows defaults to build-player.ps1."""
import argparse
import os
from pathlib import Path
import platform
import re
import shutil
import subprocess
import sys
import tempfile
from zipfile import ZipFile, ZIP_DEFLATED, ZIP_STORED

ROOT = Path(__file__).resolve().parents[1]
SYSTEM = platform.system()
APP = {'Windows': 'CTTR.exe', 'Darwin': 'CTTR.app/Contents/MacOS/CTTR', 'Linux': 'CTTR'}[SYSTEM]


def run(*args):
    subprocess.run(args, check=True)


def legacy_player(root, build):
    """Backport the built-in Windows relay to v0.1.5 without editing the release checkout."""
    snapshot = build / 'v0.1.5'
    for name in ('player', 'native', 'recomp'):
        shutil.copytree(root / name, snapshot / name, dirs_exist_ok=True,
                        ignore=shutil.ignore_patterns('build', '__pycache__'))
    for name in ('LICENSE', 'saves.py'):
        shutil.copy2(root / name, snapshot / name)
    # These files differ from v0.1.5 only by the relay change and code guarded by CTTR_PORTABLE.
    for name in ('player/host/start.cpp', 'player/cmake/install.cmake'):
        shutil.copy2(ROOT / name, snapshot / name)
    menu = snapshot / 'native/game_menu.inc'
    menu.write_text(menu.read_text(encoding='utf-8').replace('Set server in lobby.txt', 'Online unavailable'),
                    encoding='utf-8')
    guide = snapshot / 'player/PLAY.txt'
    text = guide.read_text(encoding='utf-8')
    guide.write_text(text.replace(' Keep the included lobby.txt beside CTTR.exe.',
                                  ' Set CTTR_LOBBY_URL for a custom server.'), encoding='utf-8')
    return snapshot / 'player'


def notices(install, target, tools):
    """Keep the original notices together, without shipping SDK header implementations."""
    base = install / 'licenses'
    sources = {p.relative_to(base).as_posix(): p for p in base.rglob('*') if p.is_file()}
    if not {'LICENSE', 'NOTICE.txt', 'LICENSE-MIT.txt', 'SDL2/LICENSE.txt', 'Kenney/License.txt'} <= sources.keys():
        raise ValueError('Missing required license files')
    if tools:
        for name in ('LICENSE.TXT', 'python/LICENSE.txt', 'python/share/libffi/LICENSE.txt'):
            sources['LLVM-MinGW/' + name] = tools / name
    sections = {}
    for name, path in sorted(sources.items()):
        text = path.read_text(encoding='utf-8-sig').strip()
        if path.name == 'xxhash.h':
            text = text[:text.index('*/') + 2]
        elif path.name in ('IconsFontAwesome.h', 'vk_mem_alloc.h'):
            text = text[:text.index('\n\n')]
        elif path.suffix == '.h':
            raise ValueError(f'Unexpected header {path}')
        if not text:
            raise ValueError(f'Empty notice {name}')
        sections.setdefault(text, []).append(name)
    with (target / 'LICENSES.txt').open('w', encoding='utf-8', newline='\n') as out:
        for text, names in sections.items():
            print('=== ' + ' | '.join(names) + ' ===\n\n' + text + '\n', file=out)


def stage(install, target, tools, root, hardware, linux_portable=False):
    target.mkdir()
    notices(install, target, tools)
    files = ['PLAY.txt', APP.split('/')[0]]
    if SYSTEM == 'Windows' and hardware:
        files.append('shaderc_shared.dll')
    elif SYSTEM == 'Linux' and (install / 'lib/libshaderc_shared.so.1').is_file():
        files.append('lib/libshaderc_shared.so.1')
    if tools or linux_portable:
        import portable
        portable.stage(install, tools, root)
    if tools:
        files.append('optimizer.pak')
    for name in files:
        dest = target / name
        dest.parent.mkdir(exist_ok=True, parents=True)
        (install / name).rename(dest)
    # Older release guides point to the former directory of notices.
    guide = target / 'PLAY.txt'
    text = guide.read_text(encoding='utf-8')
    if 'licenses/ORIGINS.md' in text:
        guide.write_text(text.replace('licenses/ORIGINS.md', 'LICENSES.txt'), encoding='utf-8')


def archive(folder, name):
    if SYSTEM != 'Windows':
        return Path(shutil.make_archive(str(name), 'gztar', folder.parent, folder.name))
    path = Path(str(name) + '.zip')
    with ZipFile(path, 'w', compression=ZIP_DEFLATED) as out:
        for f in sorted(folder.iterdir()):
            out.write(f, 'CTTR/' + f.name, ZIP_STORED if f.name == 'optimizer.pak' else ZIP_DEFLATED)
    return path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('iso', type=Path, nargs='?', help='US disc for the private accelerated build')
    parser.add_argument('--no-launch', action='store_true', help='Skip player launch checks')
    parser.add_argument('--generic', action='store_true', help='Build the interpreter without a disc')
    parser.add_argument('--portable', type=Path, metavar='LLVM_MINGW', help='Bundle the offline Windows optimizer')
    parser.add_argument('--linux', action='store_true', help='Embed the Linux x64 optimizer')
    parser.add_argument('--source', type=Path, default=ROOT, help='Release checkout to build')
    parser.add_argument('--build', type=Path, help='Override the intermediate build directory')
    parser.add_argument('--output', type=Path, default=ROOT / 'out')
    parser.add_argument('--jobs', type=int, default=min(8, os.cpu_count() or 2))
    parser.add_argument('--sdl', type=Path, help='SDL 2.32.10 source tree')
    parser.add_argument('--shaderc', type=Path, help='Silk.NET.Shaderc.Native 2.23.0 archive')
    parser.add_argument('--wgpu', type=Path, help='wgpu-native v29.0.1.1 release on macOS')
    parser.add_argument('--software', action='store_true', help='Omit the hardware renderer')
    parser.add_argument('--recordings', type=Path, help='Optional private VU captures')
    args = parser.parse_args()
    if sum(map(bool, (args.generic, args.portable, args.linux, args.iso))) != 1 or (args.recordings and not args.iso):
        parser.error('Choose an ISO, --generic, --linux or --portable. Only private builds accept recordings.')
    if args.linux and (SYSTEM != 'Linux' or platform.machine() != 'x86_64' or args.software):
        parser.error('--linux requires Linux x64 hardware rendering')
    if args.portable and (SYSTEM != 'Windows' or args.software):
        parser.error('--portable requires Windows hardware rendering')
    root = args.source.resolve(strict=True)
    source = root / 'player'
    version = re.search(r'project\(CTTR VERSION (\d+\.\d+\.\d+)\b',
                        (source / 'CMakeLists.txt').read_text(encoding='utf-8'))[1]
    iso = args.iso.resolve(strict=True) if args.iso else None
    if (iso and not iso.is_file()) or args.jobs < 1:
        parser.error('Supply a file and at least one build job')
    # Published v0.1.5 predates the portable runtime.
    tools = args.portable.resolve(strict=True) if args.portable else None
    if tools and not (source / 'host/optimize.cpp').is_file():
        if root == ROOT:
            parser.error('Missing portable launcher source')
        print(f'v{version} predates portable support. Building the interpreter.')
        tools = None
    portable = bool(tools or args.linux)
    variant = 'private' if iso else 'portable' if portable else 'interpreter'
    build = (args.build or ROOT / 'build' / (variant if root == ROOT else 'previous')).resolve()
    if SYSTEM == 'Windows' and root != ROOT and version == '0.1.5':
        source = legacy_player(root, build)
    output = args.output.resolve()
    os.environ.setdefault('CC', 'clang')
    os.environ.setdefault('CXX', 'clang++')
    os.environ.setdefault('CMAKE_POLICY_VERSION_MINIMUM', '3.5')
    os.environ['PYTHONDONTWRITEBYTECODE'] = '1'
    config = ['cmake', '-S', source, '-B', build, '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release',
              '-DBUILD_TESTING=ON', '-DCTTR_ISO=' + (str(iso) if iso else ''),
              '-DCTTR_RECORDINGS=' + (str(args.recordings.resolve(strict=True)) if args.recordings else ''),
              '-DCTTR_PORTABLE=' + ('ON' if portable else 'OFF')]
    for option, path in [('FETCHCONTENT_SOURCE_DIR_SDL2', args.sdl), ('CTTR_SHADERC_ARCHIVE', args.shaderc),
                         ('CTTR_WGPU_ARCHIVE', args.wgpu)]:
        if path:
            config.append(f'-D{option}={path.resolve(strict=True)}')
    if args.software:
        config.extend(['-DCTTR_HARDWARE=OFF', '-DCTTR_COMPUTE=OFF'])
    else:
        config.extend(['-UCTTR_HARDWARE', '-UCTTR_COMPUTE'])
    run(*config)
    run('cmake', '--build', build, '--parallel', str(args.jobs))
    run('ctest', '--test-dir', build, '--output-on-failure', *(['-E', '^launch$'] if args.no_launch else []))

    # Only a tested, fresh install can be published. Private executables
    # have a separate destination and never produce a distributable ZIP.
    output.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output, prefix='.stage-') as tmp:
        install, folder = Path(tmp) / 'install', Path(tmp) / 'CTTR'
        run('cmake', '--install', build, '--prefix', install, *(['--strip'] if SYSTEM == 'Windows' else []))
        stage(install, folder, tools, root, not args.software, args.linux)
        if not args.no_launch:
            run(sys.executable, source / 'tests/launch.py', folder / APP, *([iso] if iso else []))
            if tools:
                run(sys.executable, ROOT / 'player/tests/portable_test.py', folder)
            if args.linux:
                run(sys.executable, ROOT / 'player/tests/linux_test.py', folder)
        if not iso:
            system = {'Windows': 'windows-x64', 'Darwin': 'macos-' + platform.machine(),
                      'Linux': 'linux-' + platform.machine()}[SYSTEM]
            suffix = '' if portable else '-interpreter'
            result = archive(folder, Path(tmp) / f'CTTR-v{version}-{system}{suffix}')
            print('Archive:', result.replace(output / result.name))
        if SYSTEM == 'Windows' or iso:
            dest = output / ('CTTR' if tools else variant)
            dest.mkdir(exist_ok=True)
            for item in folder.iterdir():
                if item.is_dir():
                    shutil.copytree(item, dest / item.name, dirs_exist_ok=True)
                else:
                    item.replace(dest / item.name)
            # Only retire the old relay file after replacing the executable.
            if SYSTEM == 'Windows':
                (dest / 'lobby.txt').unlink(missing_ok=True)
            print('Player:', dest / APP)


if __name__ == '__main__':
    main()
