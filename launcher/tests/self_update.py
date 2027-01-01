"""Observe a real desktop self-update on a fresh GitHub-hosted runner."""

import hashlib
import json
import os
from pathlib import Path
import platform
import plistlib
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / "build" / "update test"
BUNDLES = ROOT / "build" / "launcher" / "release" / "bundle"
APP = "CTTR Reimagined"
START = "0.0.1"
CHANNEL = "https://github.com/Jeffreeyy/CTTR/releases/download/launcher-channel/channel.json"
SYSTEM = {"win32": "windows", "darwin": "macos", "linux": "linux"}[sys.platform]
ARCH = {"amd64": "x86_64", "arm64": "aarch64"}.get(platform.machine().lower(), platform.machine().lower())
TARGET = f"{SYSTEM}-{ARCH}"


def output(*args):
    return subprocess.check_output(args, text=True, timeout=30).strip()


def digest(path):
    with path.open("rb") as stream:
        return hashlib.sha256(stream.read()).hexdigest()


def install_baseline():
    if SYSTEM == "windows":
        setup, = (BUNDLES / "nsis").glob(f"*_{START}_*-setup.exe")
        subprocess.run([setup, "/S"], check=True, timeout=120)
        return Path(os.environ["LOCALAPPDATA"]) / APP / "cttr-launcher.exe"
    if SYSTEM == "macos":
        bundle = WORK / (APP + ".app")
        subprocess.run(["ditto", BUNDLES / "macos" / bundle.name, bundle], check=True)
        return bundle / "Contents" / "MacOS" / "cttr-launcher"
    import shutil
    image, = (BUNDLES / "appimage").glob(f"*_{START}_*.AppImage")
    path = WORK / (APP + ".AppImage")
    shutil.copy2(image, path)
    path.chmod(0o755)
    return path


def version(path):
    if SYSTEM == "windows":
        return output("powershell.exe", "-NoProfile", "-NonInteractive", "-Command",
                      "(Get-Item -LiteralPath $env:CTTR_PATH).VersionInfo.ProductVersion")
    if SYSTEM == "macos":
        with (path.parents[1] / "Info.plist").open("rb") as stream:
            return plistlib.load(stream)["CFBundleShortVersionString"]
    raise ValueError("Check AppImages by release digest")


def windows(path):
    """Return only visible, matching application windows, excluding installer helpers."""
    if SYSTEM == "windows":
        pids = output("powershell.exe", "-NoProfile", "-NonInteractive", "-Command",
                      "Get-Process -Name cttr-launcher -ErrorAction SilentlyContinue | "
                      "Where-Object { $_.Path -eq $env:CTTR_PATH -and $_.MainWindowHandle -ne 0 "
                      "-and $_.Responding -and $_.MainWindowTitle -eq 'CTTR Reimagined' } | "
                      "Select-Object -ExpandProperty Id; exit 0")
        return set(map(int, pids.split()))
    if SYSTEM == "macos":
        found = output(ROOT / "build" / "observe-windows")
        return {int(pid) for pid, exe in (line.split("\t", 1) for line in found.splitlines())
                if Path(exe).resolve() == path.resolve()}
    ids = subprocess.run(["xdotool", "search", "--onlyvisible", "--name", "^CTTR Reimagined$"],
                         capture_output=True, text=True, timeout=10).stdout.split()
    matches = set()
    for window in ids:
        try:
            pid = int(output("xdotool", "getwindowpid", window))
            proc = Path("/proc") / str(pid)
            env = (proc / "environ").read_bytes().split(b"\0")
            if b"APPIMAGE=" + os.fsencode(path) in env and (proc / "exe").resolve().name == "cttr-launcher":
                matches.add(pid)
        except (FileNotFoundError, ProcessLookupError, subprocess.CalledProcessError):
            continue  # The old window may close while we are reading it.
    return matches


def expected_release(channel, expected_version, expected_digest):
    if expected_version or expected_digest:
        if not expected_version or hashlib.sha256(channel).hexdigest() != expected_digest:
            raise RuntimeError("The live update list differs from the verified release")
    release = json.loads(json.loads(channel)["payload"])["launcher"]
    if expected_version and release["version"] != expected_version:
        raise RuntimeError(f"Expected launcher v{expected_version}, got v{release['version']}")
    return release


def main():
    if os.getenv("GITHUB_ACTIONS") != "true" or os.getenv("CTTR_RUNNER") != "github-hosted":
        sys.exit("This installs software. Use the hosted self-update workflow.")
    WORK.mkdir(parents=True)
    # This request identifies the expected result only. The app performs its own
    # fetch, signature verification, installation and restart through the normal UI.
    channel = subprocess.check_output(["curl", "-fsSL", "--retry", "3", CHANNEL], timeout=60)
    release = expected_release(channel, os.getenv("CTTR_EXPECTED_LAUNCHER"), os.getenv("CTTR_CHANNEL_SHA256"))
    expected = release["version"]
    package = release["platforms"][TARGET]
    path = install_baseline()
    os.environ["CTTR_PATH"] = str(path)
    before = digest(path)
    if SYSTEM != "linux" and version(path) != START:
        raise RuntimeError(f"Unexpected initial version {version(path)}")
    if expected == START or windows(path):
        raise RuntimeError("Need a newer release and no pre-existing launcher window")
    print(f"{TARGET} | installed test build {START} | expecting {expected} | {package['name']}")
    print(f"Before SHA-256 {before}")

    # This is the only application start in the entire test.
    first = subprocess.Popen([path], cwd=WORK)
    print(f"Started old launcher PID {first.pid}")
    deadline = time.monotonic() + 180
    last = None
    stable_since = None
    while time.monotonic() < deadline:
        status = first.poll()
        visible = windows(path)
        if (status, visible) != last:
            print(f"Original exit code {status}, visible launcher PIDs {sorted(visible)}")
            last = (status, visible)
            stable_since = None
        if status is not None and status != 0:
            raise RuntimeError(f"Old launcher exited with {status}")
        if status == 0 and len(visible) == 1 and first.pid not in visible:
            if stable_since is None:
                stable_since = time.monotonic()
            if time.monotonic() - stable_since >= 15:
                break
        time.sleep(0.5)
    else:
        raise RuntimeError("No stable replacement window within 180 seconds")

    after = digest(path)
    print(f"After SHA-256  {after}")
    if after == before:
        raise RuntimeError("The installed executable was not replaced")
    if SYSTEM == "linux":
        if after != package["sha256"] or path.stat().st_size != package["size"]:
            raise RuntimeError("AppImage differs from the signed release")
    elif version(path) != expected:
        raise RuntimeError(f"Installed version {version(path)} differs from {expected}")
    if SYSTEM == "macos":
        subprocess.run(["codesign", "--verify", "--deep", "--strict", path.parents[2]], check=True)
    if windows(path) != visible:
        raise RuntimeError("Replacement window did not survive the final check")
    message = (f"{TARGET} | v{START} to v{expected} | original PID {first.pid} exited | "
               f"new PID {next(iter(visible))} kept its window open for at least 15 seconds")
    print(message)
    with open(os.environ["GITHUB_STEP_SUMMARY"], "a", encoding="utf-8") as summary:
        summary.write(f"### Passed on {TARGET}\n\n{message}\n\n")
        summary.write(f"Original SHA-256 `{before}`\n\nInstalled SHA-256 `{after}`\n")


if __name__ == "__main__":
    main()
