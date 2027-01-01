#!/usr/bin/env bash
# Shared by the clean standalone and launcher package jobs.
set -euo pipefail
if [[ $(uname -s) == Linux ]]; then
    python3 -B player/package.py --linux --jobs 3
    tar -xzf out/CTTR-v*-linux-x86_64.tar.gz -C out
    python3 -B player/tests/launch.py out/CTTR/CTTR
    xvfb-run -a python3 -B player/tests/linux_test.py out/CTTR --vulkan
else
    python3 -B player/package.py --generic --jobs 3
    tar -xzf out/CTTR-v*-macos-*-interpreter.tar.gz -C out
    python3 -B player/tests/launch.py out/CTTR/CTTR.app/Contents/MacOS/CTTR
fi
test -s out/CTTR/LICENSES.txt
