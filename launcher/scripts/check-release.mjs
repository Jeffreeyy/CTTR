import { needsSelfUpdateTest, versions } from "./versions.mjs"
import { execFileSync } from "node:child_process"
import { appendFileSync } from "node:fs"
if (process.env.GITHUB_REPOSITORY !== "Jeffreeyy/CTTR") throw Error("Wrong repository")
const event = process.env.GITHUB_EVENT_NAME
const tag = process.env.GITHUB_REF_NAME
const verifyOnly = process.env.VERIFY_ONLY === "true"
const isPublic = process.env.CTTR_PUBLIC === "true"
if (verifyOnly && (!isPublic || process.env.BUILD_RUN || event !== "workflow_dispatch"))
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
let revision = process.env.GITHUB_SHA
const id = process.env.BUILD_RUN
if (id) {
  if (event !== "workflow_dispatch" || !/^\d+$/.test(id)) throw Error("Invalid build run")
  const run = JSON.parse(
    execFileSync("gh", ["api", "repos/Jeffreeyy/CTTR/actions/runs/" + id], { encoding: "utf8" }),
  )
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
appendFileSync(
  process.env.GITHUB_OUTPUT,
  `revision=${revision}\nlauncher_version=${versions.launcher}\ntest_launcher=${testLauncher}\n`,
)
console.log("Launcher v" + versions.launcher + " self-update test: " + (testLauncher ? "run" : "skip"))
