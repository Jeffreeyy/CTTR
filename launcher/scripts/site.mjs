import { copyFileSync, existsSync, mkdirSync, writeFileSync } from "node:fs"
import { resolve } from "node:path"
import { fileURLToPath } from "node:url"
import { root, read, versions, targets, releaseUrl } from "./versions.mjs"

const site = resolve(root, "out/launcher/site")
const channel = resolve(root, "out/launcher/packages/channel.json")
const published = existsSync(channel) ? JSON.parse(JSON.parse(read(channel)).payload) : null
const members = process.env.CTTR_PUBLIC === "false"
const files = [
  "apple-touch-icon.png",
  "favicon.ico",
  "win.svg",
  "mac.svg",
  "linux.svg",
  "github.svg",
  "download.css",
  "download.js",
]
const assets = [
  "NOTICE.txt",
  "icon.webp",
  "crest.webp",
  "barlow.woff2",
  "inter.woff2",
  "tracks/grid.webp",
]
export function renderPage(published, members) {
  let html = read("launcher/site/index.html")
    .replace("{{launcher}}", versions.launcher)
    .replace("{{game}}", versions.game)
    .replace(
      "{{members}}",
      members
        ? "<h3>Private testing</h3><p>Sign in to GitHub with a CTTR member account to download. Sign in to GitHub CLI for automatic updates, or import channel.json alongside your player archive in Settings.</p>"
        : "",
    )
  for (const platform of Object.keys(targets)) {
    const name =
      published?.launcher.version === versions.launcher
        ? published.launcher.platforms[platform]?.name
        : undefined
    if (name && !/^[\w.-]+$/.test(name)) throw Error("Invalid download name")
    const link = name
      ? releaseUrl + "/" + name
      : "https://github.com/Jeffreeyy/CTTR/releases/tag/launcher-channel"
    html = html.replaceAll("{{" + platform + "}}", link)
  }
  if (html.includes("{{")) throw Error("Unresolved site template")
  return html
}
if (process.argv[1] === fileURLToPath(import.meta.url)) {
  const html = renderPage(published, members)
  mkdirSync(site, { recursive: true })
  for (const file of files) copyFileSync(resolve(root, "launcher/site", file), resolve(site, file))
  for (const file of assets)
    copyFileSync(resolve(root, "launcher/ui/assets", file), resolve(site, file.split("/").pop()))
  writeFileSync(resolve(site, "index.html"), html)
  writeFileSync(resolve(site, ".nojekyll"), "")
  console.log("Built " + site + " for launcher " + versions.launcher + " / game " + versions.game)
}
