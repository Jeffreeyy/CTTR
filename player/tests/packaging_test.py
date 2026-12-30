"""Exercise release staging and no-launch builds without a real compiler or disc."""
from pathlib import Path
import sys
import tempfile
from unittest.mock import patch
from zipfile import ZipFile

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import package


def fake_install(directory, portable):
    directory.mkdir()
    for name in ('CTTR.exe', 'PLAY.txt', 'lobby.txt', 'shaderc_shared.dll', 'private.iso', 'debug.pdb',
                 'saves/slot-1.sav', 'generated/disc/SLUS_211.91', 'old/test.log', 'training/vu0/a.bin'):
        (directory / name).parent.mkdir(parents=True, exist_ok=True)
        (directory / name).write_bytes(b'test')
    for name in ('LICENSE', 'NOTICE.txt', 'LICENSE-MIT.txt', 'SDL2/LICENSE.txt', 'Kenney/License.txt'):
        path = directory / 'licenses' / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text('original notice')
    if portable:
        (directory / 'optimizer.pak').write_bytes(b'kit')
    (directory / 'PLAY.txt').write_text('Read licenses/ORIGINS.md')


def check(root, variant):
    build = root / 'build'
    output = root / variant
    output.mkdir()
    (output / 'old.iso').touch()
    disc = root / 'dummy.iso'
    disc.touch()
    args = {'private': [str(disc)], 'portable': ['--portable', str(root)], 'interpreter': ['--generic']}
    argv = ['package.py', '--no-launch', '--build', str(build), '--output', str(output), *args[variant]]
    portable = variant == 'portable'
    folder = output / ('CTTR' if portable else variant)
    folder.mkdir()
    (folder / 'lobby.txt').write_text('wss://old.example')
    (folder / 'personal.ini').write_text('keep')
    if portable:
        for name in ('LICENSE.TXT', 'python/LICENSE.txt', 'python/share/libffi/LICENSE.txt'):
            (root / name).parent.mkdir(exist_ok=True, parents=True)
            (root / name).write_text('tool license')

    def fake(*cmd):
        if cmd[:2] == ('cmake', '--install'):
            fake_install(cmd[cmd.index('--prefix') + 1], portable)

    with patch.object(sys, 'argv', argv), patch.object(package, 'SYSTEM', 'Windows'), \
            patch.object(package, 'APP', 'CTTR.exe'), \
            patch.object(package, 'run', side_effect=fake) as run, patch('portable.stage') as stage:
        package.main()
    config, compile, tests, install = [call.args for call in run.call_args_list]
    assert config[:2] == ('cmake', '-S') and compile[:2] == ('cmake', '--build')
    assert tests[0] == 'ctest' and tests[-2:] == ('-E', '^launch$')
    assert '-DCTTR_RECORDINGS=' in config
    assert ('-DCTTR_ISO=' in config) == (variant != 'private')
    assert ('-DCTTR_PORTABLE=ON' in config) == portable and stage.called == portable
    assert not list(output.glob('.stage-*'))
    expected = {'CTTR.exe', 'PLAY.txt', 'shaderc_shared.dll', 'LICENSES.txt'}
    if portable:
        expected.add('optimizer.pak')
    assert {p.name for p in folder.iterdir()} == expected | {'personal.ini'}
    assert (folder / 'personal.ini').read_text() == 'keep'
    assert 'original notice' in (folder / 'LICENSES.txt').read_text()
    assert (folder / 'PLAY.txt').read_text() == 'Read LICENSES.txt'
    if variant == 'private':
        assert not list(output.glob('*.zip'))
    else:
        archive, = output.glob('*.zip')
        with ZipFile(archive) as z:
            assert set(z.namelist()) == {'CTTR/' + name for name in expected}


with tempfile.TemporaryDirectory() as temp:
    root = Path(temp).resolve()
    for variant in ('private', 'interpreter', 'portable'):
        check(root, variant)
    with patch.object(sys, 'argv', ['package.py', '--portable', temp, str(root / 'dummy.iso')]), \
            patch.object(package, 'run') as run:
        try:
            package.main()
        except SystemExit as exc:
            assert exc.code == 2 and not run.called
        else:
            raise AssertionError('The public build accepted an ISO')
