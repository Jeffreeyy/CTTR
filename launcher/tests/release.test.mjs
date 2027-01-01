import test from "node:test"
import assert from "node:assert/strict"
import { checkRelease } from "../scripts/check-release.mjs"
import { needsSelfUpdateTest, versions } from "../scripts/versions.mjs"

test("only the correct player or launcher release tags can start distribution", async () => {
  function check(ref, overrides = {}, parent = {}) {
    const env = {
      GITHUB_REPOSITORY: "Jeffreeyy/CTTR",
      GITHUB_REF_NAME: ref,
      GITHUB_SHA: "a".repeat(64),
      CTTR_PARENT_RUN: "77",
      BUILD_RUN: "",
      CTTR_PUBLIC: "false",
      VERIFY_ONLY: "false",
      ...overrides,
    }
    const mode = env.VERIFY_ONLY === "true" ? "Verify live release" : "Publish downloads and site"
    return checkRelease(env, (id) => {
      assert.equal(id, "77")
      return {
        head_repository: { full_name: env.GITHUB_REPOSITORY },
        path: ".github/workflows/launcher-release.yml",
        head_sha: env.GITHUB_SHA,
        head_branch: ref,
        status: "in_progress",
        event: "release",
        display_title: `Launcher · ${mode} · ${ref}`,
        ...parent,
      }
    })
  }
  assert.equal((await check("v" + versions.game)).testLauncher, false)
  assert.equal(
    (await check("launcher-v" + versions.launcher, { CTTR_PUBLIC: "true" })).testLauncher,
    true,
  )
  for (const tag of ["launcher-channel", "v1", "v1.2.3-beta", "unrelated"])
    await assert.rejects(check(tag), /Publish from/)
  const verify = { CTTR_PUBLIC: "true", VERIFY_ONLY: "true" }
  const manual = { event: "workflow_dispatch" }
  assert.equal((await check("main", verify, manual)).testLauncher, true)
  await assert.rejects(check("other", verify, manual), /from main/)
  await assert.rejects(
    check(
      "main",
      { ...verify, BUILD_RUN: "123" },
      { ...manual, display_title: "Launcher · Verify live release · main · Build 123" },
    ),
    /without a build run/,
  )
  await assert.rejects(check("main", { ...verify, CTTR_PUBLIC: "false" }, manual), /live public channel/)
  for (const invalid of [
    { status: "completed" },
    { head_sha: "other" },
    { path: ".github/workflows/player.yml" },
    { display_title: "Launcher · Publish downloads and site · main" },
  ])
    await assert.rejects(check("main", verify, { ...manual, ...invalid }), /Mismatch/)
  await assert.rejects(check("main", { CTTR_PARENT_RUN: "" }, manual), /Expected a release controller/)
})

test("only a successful main build matching the requested run can supply release packages", async () => {
  const request = {
    GITHUB_REPOSITORY: "Jeffreeyy/CTTR",
    GITHUB_REF_NAME: "main",
    GITHUB_SHA: "a".repeat(64),
    CTTR_PARENT_RUN: "77",
    BUILD_RUN: "88",
    CTTR_PUBLIC: "true",
    VERIFY_ONLY: "false",
  }
  const mainRun = {
    head_repository: { full_name: request.GITHUB_REPOSITORY },
    head_branch: "main",
    event: "workflow_dispatch",
  }
  const controller = {
    ...mainRun,
    path: ".github/workflows/launcher-release.yml",
    status: "in_progress",
    head_sha: request.GITHUB_SHA,
    display_title: "Launcher · Publish downloads and site · main · Build 88",
  }
  const build = {
    ...mainRun,
    path: ".github/workflows/launcher-build.yml",
    conclusion: "success",
    head_sha: "b".repeat(64),
  }
  function check(env = {}, change = {}) {
    return checkRelease({ ...request, ...env }, (id) => {
      if (id === "77") return controller
      assert.equal(id, "88")
      return { ...build, ...change }
    })
  }
  assert.deepEqual(await check(), { revision: build.head_sha, testLauncher: true })
  await assert.rejects(check({ BUILD_RUN: "89" }), /Mismatch/)
  for (const invalid of [
    { conclusion: "failure" },
    { head_branch: "topic" },
    { path: ".github/workflows/build-platforms.yml" },
  ])
    await assert.rejects(check({}, invalid), /successful native package run/)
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
