import test from "node:test"
import assert from "node:assert/strict"
import { readFileSync, existsSync } from "node:fs"
import { resolve } from "node:path"
import { createHash } from "node:crypto"
import { renderPage } from "../scripts/site.mjs"
import { versions, filename, read, root, targets, releaseUrl } from "../scripts/versions.mjs"

test("the download site includes only launcher packages and both release versions", () => {
  const platforms = Object.fromEntries(
    Object.keys(targets).map((p) => [p, { name: filename("launcher", p) }]),
  )
  const feed = { launcher: { version: versions.launcher, platforms } }
  const page = renderPage(feed, false)
  assert.ok(page.includes("Launcher v" + versions.launcher))
  assert.ok(page.includes("Player v" + versions.game))
  assert.doesNotMatch(page, /Private testing|GitHub CLI|CTTR-game-|{{/)
  assert.ok(page.includes('href="https://github.com/Jeffreeyy/CTTR"'))
  assert.ok(page.includes('href="https://github.com/Jeffreeyy/CTTR/blob/main/LICENSING.md"'))
  for (const { name } of Object.values(platforms)) assert.ok(page.includes(releaseUrl + "/" + name))
  assert.match(renderPage(feed, true), /Private testing/)
  platforms["linux-x86_64"].name = '" onclick="bad'
  assert.throws(() => renderPage(feed, false))
})

test(
  "signed distribution page and packages agree",
  { skip: process.env.CI_DISTRIBUTION !== "true" },
  () => {
    const html = read("out/launcher/site/index.html")
    const dir = resolve(root, "out/launcher/packages")
    const feed = JSON.parse(JSON.parse(read("out/launcher/packages/channel.json")).payload)
    assert.equal(feed.schema, 1)
    for (const kind of ["launcher", "game"]) {
      assert.equal(feed[kind].version, versions[kind])
      for (const id of Object.keys(targets)) {
        const asset = feed[kind].platforms[id]
        const bytes = readFileSync(resolve(dir, asset.name))
        assert.equal(bytes.length, asset.size)
        assert.equal(createHash("sha256").update(bytes).digest("hex"), asset.sha256)
        if (kind === "launcher") {
          assert.ok(asset.signature)
          assert.ok(html.includes(releaseUrl + "/" + asset.name))
        }
      }
    }
    for (const [, file] of html.matchAll(/(?:src|href)="([^"#]+)"/g)) {
      if (file.startsWith("https:")) continue
      assert.ok(existsSync(resolve(root, "out/launcher/site", file)), file)
    }
  },
)
