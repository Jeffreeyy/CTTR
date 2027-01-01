import test from "node:test"
import assert from "node:assert/strict"
import { resolve } from "node:path"
import { spawnSync } from "node:child_process"
import { mkdirSync, readFileSync, rmSync } from "node:fs"
import { needsSelfUpdateTest, root, versions } from "../scripts/versions.mjs"

test("only the correct player or launcher release tags can start distribution", (t) => {
  const dir = resolve(root, "build/launcher")
  mkdirSync(dir, { recursive: true })
  const output = resolve(dir, "tag-check-" + process.pid + ".txt")
  t.after(() => rmSync(output, { force: true }))
  function check(ref, overrides = {}) {
    const env = {
      ...process.env,
      GITHUB_REPOSITORY: "Jeffreeyy/CTTR",
      GITHUB_REF_NAME: ref,
      GITHUB_EVENT_NAME: "release",
      GITHUB_SHA: "a".repeat(64),
      BUILD_RUN: "",
      CTTR_PUBLIC: "false",
      VERIFY_ONLY: "false",
      GITHUB_OUTPUT: output,
      ...overrides,
    }
    return spawnSync(process.execPath, [resolve(root, "launcher/scripts/check-release.mjs")], { env })
      .status
  }
  assert.equal(check("v" + versions.game), 0)
  assert.equal(check("launcher-v" + versions.launcher, { CTTR_PUBLIC: "true" }), 0)
  const outputs = () => readFileSync(output, "utf8")
  assert.ok(outputs().endsWith(`launcher_version=${versions.launcher}\ntest_launcher=true\n`))
  for (const tag of ["launcher-channel", "v1", "v1.2.3-beta", "unrelated"])
    assert.notEqual(check(tag), 0)
  const verify = { CTTR_PUBLIC: "true", GITHUB_EVENT_NAME: "workflow_dispatch", VERIFY_ONLY: "true" }
  assert.equal(check("main", verify), 0)
  assert.ok(outputs().endsWith("test_launcher=true\n"))
  assert.notEqual(check("other", verify), 0)
  assert.notEqual(check("main", { ...verify, BUILD_RUN: "123" }), 0)
  assert.notEqual(check("main", { ...verify, CTTR_PUBLIC: "false" }), 0)
})

test("launcher, combined and manual releases test the updater, player-only releases skip it", async () => {
  const game = "v" + versions.game
  const channel = (version) => async () => ({
    ok: true,
    json: async () => ({ payload: JSON.stringify({ launcher: { version } }) }),
  })
  const current = channel(versions.launcher)
  assert.equal(await needsSelfUpdateTest("launcher-v" + versions.launcher, current), true)
  assert.equal(await needsSelfUpdateTest("main", current), true)
  assert.equal(await needsSelfUpdateTest(game, current), false)
  assert.equal(await needsSelfUpdateTest(game, channel("0.0.1")), true)
  assert.equal(await needsSelfUpdateTest(game, async () => ({ ok: false })), true)
  assert.equal(await needsSelfUpdateTest(game, async () => Promise.reject(Error("offline"))), true)
})
