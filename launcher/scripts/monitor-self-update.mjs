import { createHash } from "node:crypto"
import { appendFileSync } from "node:fs"
import { setTimeout as sleep } from "node:timers/promises"
import { fileURLToPath } from "node:url"
import { releaseUrl } from "./versions.mjs"

const repo = "Jeffreeyy/CTTR"
const worker = "launcher-platform-tests.yml"
const platforms = new Map([
  ["windows-2025", "Windows x64"],
  ["ubuntu-24.04", "Linux x64"],
  ["macos-15", "macOS (Apple silicon)"],
  ["macos-15-intel", "macOS (Intel)"],
])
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
  let launcher_version = process.env.CTTR_EXPECTED_LAUNCHER
  let channel_sha256 = process.env.CTTR_CHANNEL_SHA256
  // Standalone manual tests have no publisher. Pin the live list once for all attempts.
  if (!launcher_version && !channel_sha256 && process.env.GITHUB_EVENT_NAME === "workflow_dispatch") {
    const res = await fetch(releaseUrl + "/channel.json", { signal: AbortSignal.timeout(30_000) })
    if (!res.ok) throw Error("Cannot read the public channel: HTTP " + res.status)
    const bytes = Buffer.from(await res.arrayBuffer())
    launcher_version = JSON.parse(JSON.parse(bytes).payload).launcher.version
    channel_sha256 = createHash("sha256").update(bytes).digest("hex")
  }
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
      throw Error("Unexpected platform run attempt. Check " + run.html_url)
    if (run.run_attempt === attempt && run.status === "completed") {
      if (run.conclusion === "cancelled") throw Error("Platform workflow cancelled")
      return run
    }
    await wait(20_000)
  }
}

// GitHub creates a fresh set of job IDs at every re-run, including copies of
// the successful jobs. Use only the IDs for the latest completed attempt.
export async function monitor(id, { request = api, wait = sleep, report = console.log } = {}) {
  if (!Number.isSafeInteger(id) || id < 1) throw Error("Missing platform workflow run ID")
  const path = "/actions/runs/" + id
  const retries = new Map()
  const results = new Map()
  // A copied job can have a new check ID without the original annotations.
  const pending = new Set()
  for (let attempt = 1; ; attempt++) {
    const run = await completedRun(path, attempt, request, wait)
    const { jobs } = await request(path + "/attempts/" + attempt + "/jobs")
    const byRunner = new Map(jobs.map((job) => [job.labels[0], job]))
    if (jobs.length !== platforms.size || [...platforms.keys()].some((os) => !byRunner.has(os)))
      throw Error("Expected one desktop job per platform. Check " + run.html_url)

    let retry
    for (const [os, label] of platforms) {
      const job = byRunner.get(os)
      if (job.status !== "completed") throw Error("Incomplete platform job: " + label)
      if (results.has(os)) continue
      const count = retries.get(os) || 0
      const capacity = (pending.has(os) && unassigned(job)) || (await capacityFailure(job, request))
      if (capacity && count < backoff.length) {
        pending.add(os)
        retry ??= { os, label, job, count }
        continue
      }
      const passed = job.conclusion === "success"
      const status = capacity ? "Runner retries exhausted" : passed ? "Passed" : "Failed"
      results.set(os, passed)
      report(`[${label}](${job.html_url}) — ${status} (retries used: ${count})`, !passed)
    }

    if (!retry) {
      if (run.conclusion !== "success" || [...results.values()].includes(false))
        throw Error("Launcher self-update checks failed. See " + run.html_url)
      return
    }

    // Only one new attempt can be active on a given workflow run at a time.
    const { os, label, job, count } = retry
    retries.set(os, count + 1)
    pending.delete(os)
    report(
      `${label} had no hosted runner. Retrying in ${backoff[count] / 1000}s (${count + 1}/${backoff.length}).`,
    )
    await wait(backoff[count])
    await request("/actions/jobs/" + job.id + "/rerun", {})
  }
}

function report(message, failed = false) {
  console.log((failed ? "::error title=Launcher self-update failed::" : "") + message)
  appendFileSync(process.env.GITHUB_STEP_SUMMARY, message + "\n\n")
}

async function main() {
  if (process.env.GITHUB_REPOSITORY !== repo || !process.env.GH_TOKEN)
    throw Error("Expected a CTTR Actions run")
  const pin = await releasePin()
  // The bot owns the native attempts. Only the controller propagates the
  // final outcome to the user-triggered release or manual test run.
  const run = await api("/actions/workflows/" + worker + "/dispatches", {
    ref: process.env.GITHUB_REF_NAME,
    inputs: { parent_run: process.env.GITHUB_RUN_ID, source_revision: process.env.GITHUB_SHA, ...pin },
  })
  report(`### [Launcher v${pin.launcher_version} desktop checks](${run.html_url})`)
  await monitor(run.workflow_run_id, { report })
}

if (process.argv[1] === fileURLToPath(import.meta.url)) await main()
