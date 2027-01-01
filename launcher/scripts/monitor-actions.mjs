import { createHash } from "node:crypto"
import { appendFileSync } from "node:fs"
import { setTimeout as sleep } from "node:timers/promises"
import { fileURLToPath } from "node:url"
import { releaseUrl } from "./versions.mjs"

const repo = "Jeffreeyy/CTTR"
const workers = {
  "self-update": "launcher-platform-tests.yml",
  packages: "build-platforms.yml",
  player: "build-platforms.yml",
  windows: "build-platforms.yml",
  publish: "launcher-publication.yml",
}
const backoff = [30_000, 90_000]

async function api(path, body) {
  const method = body === undefined ? "GET" : "POST"
  for (let attempt = 0; ; attempt++) {
    try {
      const result = await fetch("https://api.github.com/repos/" + repo + path, {
        method,
        headers: {
          Accept: "application/vnd.github+json",
          Authorization: "Bearer " + process.env.GH_TOKEN,
          "X-GitHub-Api-Version": "2026-03-10",
          "Content-Type": "application/json",
        },
        body: JSON.stringify(body),
        signal: AbortSignal.timeout(30_000),
      })
      if (!result.ok) throw Error(method + " " + path + " returned HTTP " + result.status)
      // Re-running a job can return 201 with an empty body.
      const text = await result.text()
      return text ? JSON.parse(text) : null
    } catch (error) {
      // Never replay a write with an unknown outcome.
      if (method !== "GET" || attempt >= 3) throw error
      await sleep(5000 * (attempt + 1))
    }
  }
}

async function releasePin() {
  const res = await fetch(releaseUrl + "/channel.json", { signal: AbortSignal.timeout(30_000) })
  if (!res.ok) throw Error("Cannot read the public channel: HTTP " + res.status)
  const bytes = Buffer.from(await res.arrayBuffer())
  const launcher_version = JSON.parse(JSON.parse(bytes).payload).launcher.version
  const channel_sha256 = createHash("sha256").update(bytes).digest("hex")
  if (!/^\d+\.\d+\.\d+$/.test(launcher_version) || !/^[0-9a-f]{64}$/.test(channel_sha256))
    throw Error("Missing launcher version or channel digest")
  return { launcher_version, channel_sha256 }
}

function unassigned(job) {
  return (
    ["cancelled", "failure", "timed_out"].includes(job.conclusion) &&
    !job.runner_id &&
    !job.runner_name &&
    job.steps?.length === 0
  )
}

async function capacityFailure(job, request) {
  if (!unassigned(job)) return false
  const annotations = await request("/check-runs/" + job.id + "/annotations?per_page=100")
  return annotations.some(
    ({ annotation_level, message }) =>
      annotation_level === "failure" &&
      /job was not acquired by runner of type hosted|no (?:github-)?hosted runners (?:are |were )?available|(?:insufficient|unavailable) (?:github-)?hosted runner capacity/i.test(
        message,
      ),
  )
}

async function completedRun(path, attempt, request, wait) {
  for (let poll = 0; ; poll++) {
    const run = await request(path)
    if (run.run_attempt > attempt || (run.run_attempt < attempt && poll >= 10))
      throw Error("Unexpected worker run attempt. Check " + run.html_url)
    if (run.run_attempt === attempt && run.status === "completed") {
      if (run.conclusion === "cancelled") throw Error("Worker workflow cancelled")
      return run
    }
    await wait(20_000)
  }
}

// GitHub re-runs dependent jobs too. Never request a retry that could
// repeat a started publication, deployment or installation.
function phase(job) {
  if (job.name === "Release · Validate source") return 0
  if (job.name.startsWith("Release · Build packages / ")) return 1
  if (job.name === "Release · Publish signed downloads") return 2
  if (
    job.name === "Release · Deploy GitHub Pages" ||
    job.name.startsWith("Release · Test self-update / ")
  )
    return 3
  throw Error("Unexpected release job: " + job.name)
}

function validateSuccess(task, jobs, verifyOnly) {
  const desktop = ["windows-2025", "ubuntu-24.04", "macos-15", "macos-15-intel"]
  const expected =
    task === "player"
      ? ["ubuntu-24.04", "macos-15"]
      : task === "windows"
        ? [process.env.WINDOWS_RUNNER || "windows-2025"]
        : desktop
  if (task === "publish") {
    if (!jobs.some((job) => phase(job) === 0) || jobs.some((job) => phase(job) === 2) === verifyOnly)
      throw Error("Unexpected release jobs for the requested mode")
    const tests = jobs.filter((job) => job.name.startsWith("Release · Test self-update / "))
    if (verifyOnly || tests.length) validateSuccess("self-update", tests)
    return
  }
  if (
    jobs.length !== expected.length ||
    expected.some((os) => !jobs.some((job) => job.labels.includes(os)))
  )
    throw Error("Missing required platform jobs for " + task)
}

// GitHub creates new IDs even for jobs copied into the next attempt.
// Match by job name since several independent jobs can use the same OS.
export async function monitor(
  id,
  { task = "self-update", verifyOnly = false, request = api, wait = sleep, report = console.log } = {},
) {
  if (!Number.isSafeInteger(id) || id < 1) throw Error("Missing worker run ID")
  const path = "/actions/runs/" + id
  const retries = new Map()
  const results = new Map()
  // Copied failures may lose their original check annotations.
  const pending = new Set()
  for (let attempt = 1; ; attempt++) {
    const run = await completedRun(path, attempt, request, wait)
    const response = await request(path + "/attempts/" + attempt + "/jobs")
    const jobs = response.jobs.filter((job) => job.conclusion !== "skipped")
    if (
      response.total_count > response.jobs.length ||
      !jobs.length ||
      new Set(jobs.map((job) => job.name)).size !== jobs.length
    )
      throw Error("Unexpected job list. Check " + run.html_url)
    let retry
    for (const job of jobs) {
      const label = job.name
      if (job.status !== "completed") throw Error("Incomplete job: " + label)
      if (results.has(label)) continue
      const count = retries.get(label) || 0
      const capacity = (pending.has(label) && unassigned(job)) || (await capacityFailure(job, request))
      if (capacity && count < backoff.length) {
        if (task === "publish" && jobs.some((other) => phase(other) > phase(job)))
          throw Error("Refusing to repeat downstream release jobs. Check " + run.html_url)
        pending.add(label)
        retry ??= { label, job, count }
        continue
      }
      const passed = job.conclusion === "success"
      const status = capacity ? "Runner retries exhausted" : passed ? "Passed" : "Failed"
      results.set(label, passed)
      report(`[${label}](${job.html_url}) — ${status} (retries used: ${count})`, !passed)
    }

    if (!retry) {
      if (
        run.conclusion !== "success" ||
        [...results.values()].includes(false) ||
        jobs.some((job) => job.conclusion !== "success")
      )
        throw Error(task + " checks failed. See " + run.html_url)
      validateSuccess(task, jobs, verifyOnly)
      return
    }

    // Only one new attempt can be active on a given workflow run at a time.
    const { label, job, count } = retry
    retries.set(label, count + 1)
    pending.delete(label)
    report(
      `${label} had no hosted runner. Retrying in ${backoff[count] / 1000}s (${count + 1}/${backoff.length}).`,
    )
    await wait(backoff[count])
    await request("/actions/jobs/" + job.id + "/rerun", {})
  }
}

// The controller cannot retry its own initial runner. A workflow_run listener
// on a different OS handles just this case, never running the target's code.
export async function recoverController(id, request = api, wait = sleep) {
  if (!Number.isSafeInteger(id) || id < 1) return
  const path = "/actions/runs/" + id
  const run = await request(path)
  if (
    run.head_repository?.full_name !== repo ||
    !/^\.github\/workflows\/(?:launcher-(?:build|release|self-update)|player|release)\.yml$/.test(
      run.path,
    ) ||
    !["workflow_dispatch", "release"].includes(run.event) ||
    run.conclusion !== "failure" ||
    run.run_attempt !== 1
  )
    return

  // Keep the first listener alive through the next assignment. Do not rely
  // on another workflow_run event following a GITHUB_TOKEN-initiated retry.
  for (let attempt = 1; attempt <= backoff.length; attempt++) {
    const { jobs } = await request(path + "/attempts/" + attempt + "/jobs")
    if (jobs.length !== 1 || !(await capacityFailure(jobs[0], request))) return
    await wait(backoff[attempt - 1])
    const latest = await request(path)
    if (latest.run_attempt !== attempt || latest.conclusion !== "failure") return
    console.log("Retrying unassigned controller for " + run.html_url)
    await request("/actions/jobs/" + jobs[0].id + "/rerun", {})
    if (attempt === backoff.length) return
    for (;;) {
      await wait(20_000)
      const current = await request(path)
      if (current.run_attempt > attempt + 1) return
      if (current.run_attempt !== attempt + 1) continue
      if (current.status === "completed") {
        if (current.conclusion !== "failure") return
        break
      }
      if (current.status === "in_progress") {
        const { jobs: active } = await request(path + "/attempts/" + (attempt + 1) + "/jobs")
        if (active.some((job) => job.runner_id || job.runner_name || job.steps?.length)) return
      }
    }
  }
}

function report(message, failed = false) {
  console.log((failed ? "::error title=CTTR workflow failed::" : "") + message)
  appendFileSync(process.env.GITHUB_STEP_SUMMARY, message + "\n\n")
}

async function main(task) {
  if (process.env.GITHUB_REPOSITORY !== repo || !process.env.GH_TOKEN)
    throw Error("Expected a CTTR Actions run")
  if (task === "recover") return recoverController(Number(process.env.CTTR_RUN_ID))
  if (!Object.hasOwn(workers, task)) throw Error("Unknown workflow task")
  const verifyOnly = process.env.VERIFY_ONLY === "true"
  const inputs = { parent_run: process.env.GITHUB_RUN_ID, source_revision: process.env.GITHUB_SHA }
  if (task === "self-update") Object.assign(inputs, await releasePin())
  else if (task === "publish") {
    const build = process.env.BUILD_RUN || ""
    if (build && (!/^\d+$/.test(build) || verifyOnly)) throw Error("Invalid build run")
    Object.assign(inputs, { verify_only: verifyOnly, build_run: build })
  } else {
    inputs.task = task
    if (task === "windows")
      Object.assign(inputs, { runner: process.env.WINDOWS_RUNNER, source: process.env.WINDOWS_SOURCE })
  }
  const run = await api("/actions/workflows/" + workers[task] + "/dispatches", {
    ref: process.env.GITHUB_REF_NAME,
    inputs,
  })
  report(`### [View ${task} jobs](${run.html_url})`)
  const id = run.workflow_run_id
  if (!Number.isSafeInteger(id) || id < 1) throw Error("Missing worker run ID")
  process.once("SIGINT", async () => {
    await api("/actions/runs/" + id + "/cancel", {})
    process.exit(1)
  })
  await monitor(id, { task, verifyOnly, report })
  appendFileSync(process.env.GITHUB_OUTPUT, "child_run=" + id + "\n")
}

if (process.argv[1] === fileURLToPath(import.meta.url)) await main(process.argv[2])
