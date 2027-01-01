import { createHash } from "node:crypto"
import { execFileSync } from "node:child_process"
import { copyFileSync, existsSync, mkdirSync, mkdtempSync, readFileSync, writeFileSync } from "node:fs"
import { resolve } from "node:path"
import { root, read, targets, filename, versions } from "./versions.mjs"

if (!process.env.TAURI_SIGNING_PRIVATE_KEY && !process.env.TAURI_SIGNING_PRIVATE_KEY_PATH)
  throw Error("Set a Tauri signing key before packaging updates.")
const dir = resolve(root, "out/launcher/packages")
mkdirSync(resolve(root, "build"), { recursive: true })
const work = mkdtempSync(resolve(root, "build/cttr-sign-"))
const cli = resolve(root, "launcher/node_modules/@tauri-apps/cli/tauri.js")
function sign(path, version) {
  const args = [cli, "signer", "sign"]
  if (version) args.push("--app-version", version)
  execFileSync(process.execPath, [...args, path], {
    stdio: ["ignore", "ignore", "inherit"],
    env: { ...process.env, TAURI_SIGNING_PRIVATE_KEY_PASSWORD: "" },
  })
  return readFileSync(path + ".sig", "utf8").trim()
}
const notes = JSON.parse(read("launcher/notes.json"))
const feed = { schema: 1 }
const selected = process.argv.includes("--local")
  ? Object.keys(targets).filter((p) => existsSync(resolve(dir, filename("launcher", p))))
  : Object.keys(targets)
if (!selected.length) throw Error("No platforms to sign")
const upload = []
for (const kind of ["launcher", "game"]) {
  const release = { version: versions[kind], notes: notes[kind], platforms: {} }
  for (const platform of selected) {
    const original = filename(kind, platform)
    const source = resolve(dir, original)
    const bytes = readFileSync(source)
    if (!bytes.length) throw Error("Empty package " + original)
    const sha256 = createHash("sha256").update(bytes).digest("hex")
    const name = original.replace(platform + ".", platform + "-" + sha256.slice(0, 12) + ".")
    const asset = { name, sha256, size: bytes.length }
    copyFileSync(source, resolve(dir, name))
    if (kind === "launcher") {
      const toSign = resolve(work, original)
      copyFileSync(source, toSign)
      asset.signature = sign(toSign, release.version)
    }
    upload.push(name)
    release.platforms[platform] = asset
  }
  feed[kind] = release
}
const payload = JSON.stringify(feed)
const path = resolve(work, "channel.payload")
writeFileSync(path, payload)
writeFileSync(resolve(dir, "channel.json"), JSON.stringify({ payload, signature: sign(path) }) + "\n")
writeFileSync(resolve(root, "build/upload.txt"), upload.join("\n") + "\n")
console.log("Signed " + selected.join(", "))
