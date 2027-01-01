import { readFileSync, writeFileSync } from "node:fs"
import { resolve } from "node:path"
import { root, versions } from "../scripts/versions.mjs"

// Only change version metadata on an ephemeral runner. Leave the updater,
// public key, app identifier, startup UI and release URLs untouched.
if (process.env.GITHUB_ACTIONS !== "true" || process.env.CTTR_RUNNER !== "github-hosted")
  throw Error("Run this test on a hosted GitHub Actions runner")

const before = 'name = "cttr-launcher"\nversion = "' + versions.launcher + '"'
const after = 'name = "cttr-launcher"\nversion = "0.0.1"'
for (const name of ["Cargo.toml", "Cargo.lock"]) {
  const file = resolve(root, "launcher/src-tauri", name)
  const contents = readFileSync(file, "utf8").replaceAll("\r\n", "\n")
  if (!contents.includes(before)) throw Error("Missing launcher version in " + name)
  writeFileSync(file, contents.replace(before, after))
}
console.log("Testing an unpublished v0.0.1 build against the signed public channel.")
