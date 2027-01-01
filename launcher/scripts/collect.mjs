import { copyFileSync, mkdirSync, readdirSync } from "node:fs"
import { execFileSync } from "node:child_process"
import { resolve } from "node:path"
import { root, versions, filename, targets } from "./versions.mjs"

const system = { win32: "windows", darwin: "macos", linux: "linux" }[process.platform]
const arch = { x64: "x86_64", arm64: "aarch64" }[process.arch]
const platform = system + "-" + arch
if (!targets[platform]) throw Error("Unsupported platform " + platform)
const bundle = resolve(process.env.CARGO_TARGET_DIR || resolve(root, "build/launcher"), "release/bundle")
const output = resolve(root, "out/launcher/packages")
mkdirSync(output, { recursive: true })
const installer = resolve(output, filename("launcher", platform))
if (system === "macos") {
  execFileSync("tar", ["-czf", installer, "-C", resolve(bundle, "macos"), "CTTR Reimagined.app"])
} else {
  const location = resolve(bundle, system === "windows" ? "nsis" : "appimage")
  const candidates = readdirSync(location).filter(
    (f) => f.includes(versions.launcher) && f.endsWith("." + targets[platform][0]),
  )
  if (candidates.length !== 1) throw Error("Expected a single installer in " + location)
  copyFileSync(resolve(location, candidates[0]), installer)
}
const player =
  system === "windows"
    ? "windows-x64.zip"
    : system === "linux"
      ? "linux-x86_64.tar.gz"
      : "macos-" + (arch === "aarch64" ? "arm64" : arch) + "-interpreter.tar.gz"
copyFileSync(
  resolve(root, "out/CTTR-v" + versions.game + "-" + player),
  resolve(output, filename("game", platform)),
)
console.log("Staged " + platform + " packages in " + output)
