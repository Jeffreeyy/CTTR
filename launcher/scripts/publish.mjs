import { execFileSync } from "node:child_process"
import { resolve } from "node:path"
import { read, root, versions, targets, releaseUrl } from "./versions.mjs"

const tag = "launcher-channel"
const repo = "Jeffreeyy/CTTR"
const files = resolve(root, "out/launcher/packages")
const gh = (...args) =>
  execFileSync("gh", args, { cwd: root, encoding: "utf8", stdio: ["ignore", "pipe", "inherit"] }).trim()
const info = JSON.parse(gh("api", "repos/" + repo))
if (info.visibility !== (process.env.CTTR_PUBLIC === "true" ? "public" : "private"))
  throw Error("Repository visibility changed. Rebuild before publishing.")
const commit =
  process.env.CTTR_SOURCE_COMMIT || gh("api", "repos/" + repo + "/commits/main", "--jq", ".sha")
if (!/^[a-f0-9]{40,64}$/.test(commit)) throw Error("Invalid source revision")
const channel = JSON.parse(JSON.parse(read("out/launcher/packages/channel.json")).payload)
const names = read("build/upload.txt").trim().split(/\r?\n/)
if (names.length !== 8 || names.some((name) => !/^CTTR-[\w.-]+$/.test(name)))
  throw Error("Expected four platform pairs")
function release(...args) {
  return gh("release", ...args, "--repo", repo)
}
const labels = {
  "windows-x86_64": "Windows x64",
  "macos-aarch64": "macOS · Apple silicon",
  "macos-x86_64": "macOS · Intel",
  "linux-x86_64": "Linux x64",
}
const link = (kind, id) =>
  "[" + labels[id] + "](" + releaseUrl + "/" + channel[kind].platforms[id].name + ")"
const notes = [
  "## CTTR Reimagined",
  "**Launcher v" + versions.launcher + "** · Player v" + versions.game,
  Object.keys(targets)
    .map((id) => link("launcher", id))
    .join("  |  "),
  "Download the launcher for your system. Windows uses a setup program. On macOS, extract the app and move it to Applications. On Linux, make the AppImage executable. The Windows and Mac builds do not have publisher certificates.",
  info.private
    ? "This is a private test. Use your repository member account with [GitHub CLI](https://cli.github.com/) and run \x60gh auth login\x60 for automatic updates."
    : "[Download page and install guide](https://jeffreeyy.github.io/CTTR/) · The launcher checks for signed launcher and player updates automatically. No GitHub account is required.",
  "Choose **Install**, then select your own US SLUS-21191 disc image. Linux uses Vulkan and needs Python 3.10+ and Clang with C++ development files for offline acceleration. Windows supports online play. The macOS player is experimental.",
  "### Offline installation",
  "Save [channel.json](" +
    releaseUrl +
    "/channel.json) alongside the player archive for your system. Open **Settings → Import files**, choose channel.json and select **Install**.",
  Object.keys(targets)
    .map((id) => link("game", id))
    .join("  |  "),
  "[Launcher download page (ZIP)](" +
    releaseUrl +
    "/download-page.zip) · [Licenses](https://github.com/Jeffreeyy/CTTR/blob/main/LICENSING.md) · [Package source](https://github.com/" +
    repo +
    "/tree/" +
    commit +
    ")",
].join("\n\n")
const existing = JSON.parse(gh("api", "repos/" + repo + "/releases?per_page=100")).find(
  (r) => r.tag_name === tag,
)
if (!existing)
  release(
    "create",
    tag,
    "--prerelease",
    "--latest=false",
    "--title",
    "Launcher downloads",
    "--notes",
    "Preparing the first signed packages.",
    "--target",
    commit,
  )
else if (!existing.prerelease || existing.name !== "Launcher downloads")
  throw Error("Unexpected channel release")
const assets = new Map((existing?.assets || []).map((a) => [a.name, a]))
const upload = (name, overwrite = false) =>
  release("upload", tag, resolve(files, name), ...(overwrite ? ["--clobber"] : []))
// Content-addressed packages first. Leave the old feed usable until all platforms are ready.
for (const kind of ["launcher", "game"]) {
  for (const id of Object.keys(targets)) {
    const asset = channel[kind].platforms[id]
    if (!names.includes(asset.name)) throw Error("Unexpected filename")
    const current = assets.get(asset.name)
    if (!current) upload(asset.name)
    else if (current.digest !== "sha256:" + asset.sha256)
      throw Error("Conflicting package " + asset.name)
  }
}
const remote = JSON.parse(gh("api", "repos/" + repo + "/releases/tags/" + tag))
for (const kind of ["launcher", "game"])
  for (const asset of Object.values(channel[kind].platforms)) {
    const item = remote.assets.find((f) => f.name === asset.name)
    if (item?.digest !== "sha256:" + asset.sha256 || item?.size !== asset.size)
      throw Error("Published package failed verification")
  }
upload("download-page.zip", true)
upload("channel.json", true)
release("edit", tag, "--notes", notes, "--prerelease", "--latest=false")
console.log("Updated " + repo + " " + tag)
