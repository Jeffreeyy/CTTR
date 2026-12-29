"""Learn VU programs from the player's own headless boot in a temporary profile."""
from argparse import ArgumentParser
import os
from pathlib import Path
import subprocess
import tempfile


def capture(player, iso, output, frames=182, state=None, press=None):
    output.mkdir(parents=True, exist_ok=True)
    env = {k: v for k, v in os.environ.items() if not k.startswith(('CTTR_', 'PS2_'))}
    env.update(PS2_VU0_RECORD=str(output / 'vu0'), PS2_VU_RECORD=str(output / 'vu1'),
               PS2_PAD_NO_HARDWARE='1', SDL_AUDIODRIVER='dummy', PS2_THREADS='1',
               PS2_GS='software', CTTR_RENDER='0', PS2_NO_LOG_COPY='1')
    with tempfile.TemporaryDirectory(dir=output) as temp:
        cmd = [player, '--disc', iso, '--game-dir', temp, '--no-record', '--frames', str(frames)]
        if state:
            cmd.extend(['--load-state', state])
        if press:
            cmd.extend(['--press', press])
        result = subprocess.run(cmd, env=env, cwd=temp, stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, timeout=300)
        if result.returncode or f'stopped after {frames} frames,'.encode() not in result.stdout:
            raise RuntimeError(result.stdout.decode(errors='replace')[-2000:])
    for name in ('vu0', 'vu1'):
        count = len(list((output / name).glob('*.bin')))
        if not count:
            raise RuntimeError(f'Missing {name} recordings. Start from the disc-only build.')
        print(f'{name} has {count} recordings', flush=True)


if __name__ == '__main__':
    parser = ArgumentParser()
    parser.add_argument('player', type=Path)
    parser.add_argument('iso', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    capture(args.player.resolve(), args.iso.resolve(), args.output.resolve())
