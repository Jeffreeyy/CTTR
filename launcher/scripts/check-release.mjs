import { versions } from "./versions.mjs"
import { execFileSync } from "node:child_process"
import { appendFileSync } from "node:fs"
if (process.env.GITHUB_REPOSITORY !== "Jeffreeyy/CTTR") throw Error("Wrong repository")
const event = process.env.GITHUB_EVENT_NAME
const tag = process.env.GITHUB_REF_NAME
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
appendFileSync(process.env.GITHUB_OUTPUT, "revision=" + revision + "\n")
