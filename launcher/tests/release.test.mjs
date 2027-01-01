import test from "node:test"
import assert from "node:assert/strict"
import { resolve } from "node:path"
import { spawnSync } from "node:child_process"
import { mkdirSync, rmSync } from "node:fs"
import { root, versions } from "../scripts/versions.mjs"

test("only the correct player or launcher release tags can start distribution", (t) => {
  const dir = resolve(root, "build/launcher")
  mkdirSync(dir, { recursive: true })
  const output = resolve(dir, "tag-check-" + process.pid + ".txt")
  t.after(() => rmSync(output, { force: true }))
  function check(ref) {
    const env = {
      ...process.env,
      GITHUB_REPOSITORY: "Jeffreeyy/CTTR",
      GITHUB_REF_NAME: ref,
      GITHUB_EVENT_NAME: "release",
      GITHUB_SHA: "a".repeat(64),
      BUILD_RUN: "",
      GITHUB_OUTPUT: output,
    }
    return spawnSync(process.execPath, [resolve(root, "launcher/scripts/check-release.mjs")], { env })
      .status
  }
  assert.equal(check("v" + versions.game), 0)
  assert.equal(check("launcher-v" + versions.launcher), 0)
  for (const tag of ["launcher-channel", "v1", "v1.2.3-beta", "unrelated"])
    assert.notEqual(check(tag), 0)
})
