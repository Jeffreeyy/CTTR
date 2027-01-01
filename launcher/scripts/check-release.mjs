import { needsSelfUpdateTest, versions } from "./versions.mjs"
import { execFileSync } from "node:child_process"
import { appendFileSync } from "node:fs"
import { fileURLToPath } from "node:url"

function getRun(id) {
  return JSON.parse(
    execFileSync("gh", ["api", "repos/Jeffreeyy/CTTR/actions/runs/" + id], { encoding: "utf8" }),
  )
}

export async function checkRelease(env, readRun = getRun) {
  if (env.GITHUB_REPOSITORY !== "Jeffreeyy/CTTR") throw Error("Wrong repository")

  const tag = env.GITHUB_REF_NAME
  // The worker dispatch is internal. Bind it to the original release or
  // manual run before it can request a build or make any changes.
  const parentId = env.CTTR_PARENT_RUN
  if (!/^\d+$/.test(parentId)) throw Error("Expected a release controller")
  const parent = readRun(parentId)
  const event = parent.event
  const verifyOnly = env.VERIFY_ONLY === "true"
  const mode = verifyOnly ? "Verify live release" : "Publish downloads and site"
  const build = env.BUILD_RUN ? " · Build " + env.BUILD_RUN : ""
  if (
    parent.head_repository?.full_name !== "Jeffreeyy/CTTR" ||
    parent.path !== ".github/workflows/launcher-release.yml" ||
    parent.head_sha !== env.GITHUB_SHA ||
    (event === "workflow_dispatch" && parent.head_branch !== tag) ||
    parent.status !== "in_progress" ||
    parent.display_title.trim() !== `Launcher · ${mode} · ${tag}${build}` ||
    !["release", "workflow_dispatch"].includes(event)
  )
    throw Error("Mismatch between release request and active controller")
  const isPublic = env.CTTR_PUBLIC === "true"
  if (verifyOnly && (!isPublic || env.BUILD_RUN || event !== "workflow_dispatch"))
    throw Error("Verify the live public channel from main without a build run ID.")
  if (event === "release" && !["v" + versions.game, "launcher-v" + versions.launcher].includes(tag))
    throw Error(
      "Publish from v" +
        versions.game +
        " or launcher-v" +
        versions.launcher +
        " for this source revision.",
    )
  if (event === "workflow_dispatch" && tag !== "main")
    throw Error("Dispatch a distribution build from main.")
  let revision = env.GITHUB_SHA
  const id = env.BUILD_RUN
  if (id) {
    if (event !== "workflow_dispatch" || !/^\d+$/.test(id)) throw Error("Invalid build run")
    const run = readRun(id)
    if (
      run.event !== "workflow_dispatch" ||
      run.head_branch !== "main" ||
      run.head_repository.full_name !== "Jeffreeyy/CTTR" ||
      run.path !== ".github/workflows/launcher-build.yml" ||
      run.conclusion !== "success"
    )
      throw Error("Use a successful native package run from main.")
    revision = run.head_sha
  }
  const testLauncher = isPublic && (await needsSelfUpdateTest(tag))
  return { revision, testLauncher }
}

if (process.argv[1] === fileURLToPath(import.meta.url)) {
  const { revision, testLauncher } = await checkRelease(process.env)
  appendFileSync(
    process.env.GITHUB_OUTPUT,
    `revision=${revision}\nlauncher_version=${versions.launcher}\ntest_launcher=${testLauncher}\n`,
  )
  console.log("Launcher v" + versions.launcher + " self-update test: " + (testLauncher ? "run" : "skip"))
}
