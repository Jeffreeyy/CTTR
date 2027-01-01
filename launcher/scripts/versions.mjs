import { readFileSync } from "node:fs"
import { fileURLToPath } from "node:url"
import { resolve } from "node:path"

export const root = fileURLToPath(new URL("../../", import.meta.url))
export const read = (file) => readFileSync(resolve(root, file), "utf8")
export const versions = {
  launcher: read("launcher/src-tauri/Cargo.toml").match(/^version = "(\d+\.\d+\.\d+)"$/m)[1],
  game: read("player/CMakeLists.txt").match(/project\(CTTR VERSION (\d+\.\d+\.\d+)\b/)[1],
}
export const targets = {
  "windows-x86_64": ["exe", "zip"],
  "linux-x86_64": ["AppImage", "tar.gz"],
  "macos-aarch64": ["app.tar.gz", "tar.gz"],
  "macos-x86_64": ["app.tar.gz", "tar.gz"],
}
export const releaseUrl = "https://github.com/Jeffreeyy/CTTR/releases/download/launcher-channel"

// A player release can publish both products. Only skip the desktop test
// when the existing channel confirms this is a player-only update.
export async function needsSelfUpdateTest(ref, get = fetch) {
  if (ref !== "v" + versions.game) return true
  try {
    const response = await get(releaseUrl + "/channel.json", { signal: AbortSignal.timeout(12000) })
    if (!response.ok) return true
    const { payload } = await response.json()
    return JSON.parse(payload).launcher.version !== versions.launcher
  } catch {
    return true
  }
}

export function filename(kind, platform) {
  const suffix = targets[platform][kind === "launcher" ? 0 : 1]
  return "CTTR-" + kind + "-v" + versions[kind] + "-" + platform + "." + suffix
}
