import test from "node:test"
import assert from "node:assert/strict"
import { existsSync } from "node:fs"
import { resolve } from "node:path"
import { nextPhoto } from "../ui/rotation.js"
import { root, read } from "../scripts/versions.mjs"

test("Trackside has all 17 headers and rotates through 15 tracks without repeats", () => {
  const photos = Array.from(
    read("launcher/ui/index.html").matchAll(/value="(\w+)"\s+data-track="(\d+)"/g),
    (m) => ({ id: m[1], track: m[2] }),
  )
  assert.equal(photos.length, 17)
  for (const p of photos)
    assert.ok(existsSync(resolve(root, "launcher/ui/assets/tracks", p.id + ".webp")))
  const all = [...new Set(photos.map((p) => p.track))]
  assert.equal(all.length, 15)
  const history = { picks: {} }
  for (let round = 0; round < 10; round++) {
    history.remaining = [...all]
    for (let i = 0; i < 15; i++) {
      const { id, track } = nextPhoto(photos, history)
      assert.notEqual(track, history.last)
      assert.ok(history.remaining.includes(track))
      if (track === "0") assert.notEqual(id, history.picks[track])
      history.picks[track] = id
      history.remaining = history.remaining.filter((t) => t !== track)
      history.last = track
    }
  }
})
