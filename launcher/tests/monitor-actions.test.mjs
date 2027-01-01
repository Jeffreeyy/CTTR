import test from "node:test"
import assert from "node:assert/strict"
import { monitor, recoverController } from "../scripts/monitor-actions.mjs"

const platforms = ["windows-2025", "ubuntu-24.04", "macos-15", "macos-15-intel"]
const shortage = {
  annotation_level: "failure",
  message: "The job was not acquired by Runner of type hosted even after multiple attempts",
}
const unavailable = { runner_id: 0, runner_name: "", steps: [], conclusion: "cancelled" }

// Each row models one completed attempt. GitHub renumbers all four job IDs
// even when only one job ran. No test makes network requests or sleeps.
function fixture(rows, task = "self-update", targets = platforms) {
  let index = 0
  const writes = [],
    delays = [],
    failures = [],
    checks = []
  async function request(path, body) {
    const row = rows[index]
    if (body) {
      writes.push(path)
      index++
      return {}
    }
    if (path === "/actions/runs/77")
      return {
        status: "completed",
        run_attempt: index + 1,
        conclusion: row.cancelled ? "cancelled" : row.jobs && !row.success ? "failure" : "success",
      }
    if (path === `/actions/runs/77/attempts/${index + 1}/jobs`)
      return {
        jobs: targets.map((os, i) => ({
          id: 100 * (index + 1) + i,
          labels: [os],
          name: os === "windows-2025" ? "Windows x64" : os === "macos-15" ? "macOS (Apple silicon)" : os,
          status: "completed",
          conclusion: "success",
          runner_id: 12,
          runner_name: "hosted",
          steps: [{ name: "Set up job" }],
          ...row.jobs?.[os],
        })),
      }
    if (path.startsWith("/check-runs/")) {
      checks.push(path)
      return row.annotations ?? [shortage]
    }
    throw Error("Unexpected request " + path)
  }
  return {
    writes,
    delays,
    failures,
    checks,
    run: () =>
      monitor(77, {
        task,
        request,
        wait: async (ms) => delays.push(ms),
        report: (message, failed) => {
          if (failed) failures.push(message)
        },
      }),
  }
}

test("only the unclaimed Apple silicon job retries and recovery leaves no failure", async () => {
  const f = fixture([{ jobs: { "macos-15": unavailable } }, {}])
  await f.run()
  assert.deepEqual(f.writes, ["/actions/jobs/102/rerun"])
  assert.deepEqual(f.delays, [30000])
  assert.deepEqual(f.failures, [])
})

test("an empty 201 and a stale run status after requeue never cause a duplicate POST", async (t) => {
  const writes = [],
    delays = []
  let polls = 0
  t.mock.method(globalThis, "fetch", async (url, options) => {
    const path = new URL(url).pathname.replace("/repos/Jeffreeyy/CTTR", "")
    if (options.method === "POST") {
      writes.push(path)
      return new Response(null, { status: 201 })
    }
    if (path === "/actions/runs/77") {
      const current = ++polls >= 3
      return Response.json({
        status: "completed",
        run_attempt: current ? 2 : 1,
        conclusion: current ? "success" : "failure",
      })
    }
    if (path === "/check-runs/102/annotations") return Response.json([shortage])
    assert.equal(path, `/actions/runs/77/attempts/${polls === 1 ? 1 : 2}/jobs`)
    return Response.json({
      jobs: platforms.map((os, i) => ({
        id: 100 + i,
        labels: [os],
        name: os === "windows-2025" ? "Windows x64" : os === "macos-15" ? "macOS (Apple silicon)" : os,
        status: "completed",
        conclusion: "success",
        ...(polls === 1 && os === "macos-15" ? unavailable : {}),
      })),
    })
  })
  await monitor(77, { wait: async (ms) => delays.push(ms), report: () => {} })
  assert.deepEqual(writes, ["/actions/jobs/102/rerun"])
  assert.deepEqual(delays, [30000, 20000])
})

test("a persistent shortage exhausts two retries per platform", async () => {
  const row = { jobs: { "windows-2025": unavailable } }
  const f = fixture([row, row, row])
  await assert.rejects(f.run(), /self-update checks failed/)
  assert.deepEqual(f.writes, ["/actions/jobs/100/rerun", "/actions/jobs/200/rerun"])
  assert.deepEqual(f.delays, [30000, 90000])
  assert.match(f.failures[0], /Windows x64.*exhausted/)
})

test("multiple shortages reuse the latest IDs and keep separate retry counts", async () => {
  const f = fixture([
    { jobs: { "ubuntu-24.04": unavailable, "macos-15-intel": unavailable } },
    { jobs: { "macos-15-intel": unavailable }, annotations: [] },
    {},
  ])
  await f.run()
  assert.deepEqual(f.writes, ["/actions/jobs/101/rerun", "/actions/jobs/203/rerun"])
  assert.deepEqual(f.delays, [30000, 30000])
  assert.deepEqual(f.failures, [])
})

test("a test failure after a shortage ends retries immediately", async () => {
  const f = fixture([
    { jobs: { "macos-15": unavailable } },
    { jobs: { "macos-15": { conclusion: "failure" } } },
  ])
  await assert.rejects(f.run(), /self-update checks failed/)
  assert.equal(f.writes.length, 1)
  assert.equal(f.checks.length, 1)
  assert.match(f.failures[0], /Apple silicon.*Failed/)
})

test("no retry for a started job, a cancellation, a capacity notice alone or an unrelated outage", async () => {
  for (const row of [
    { jobs: { "macos-15": { conclusion: "failure" } } },
    { jobs: { "macos-15": { ...unavailable, steps: [{ name: "Set up job" }] } } },
    { jobs: { "macos-15": unavailable }, cancelled: true },
    { jobs: { "macos-15": unavailable }, annotations: [] },
    { jobs: { "macos-15": unavailable }, annotations: [{ ...shortage, annotation_level: "notice" }] },
    { jobs: { "macos-15": unavailable }, annotations: [{ ...shortage, message: "Billing disabled" }] },
  ]) {
    const f = fixture([row])
    await assert.rejects(f.run(), /self-update checks failed|workflow cancelled/)
    assert.deepEqual(f.writes, [])
  }
})
test("Windows packages and both standalone player platforms recover independently", async () => {
  for (const [task, targets] of [
    ["windows", ["windows-2025"]],
    ["player", ["ubuntu-24.04", "macos-15"]],
    ["packages", platforms],
  ]) {
    const f = fixture([{ jobs: { [targets[0]]: unavailable } }, {}], task, targets)
    await f.run()
    assert.deepEqual(f.writes, ["/actions/jobs/100/rerun"])
  }
  await assert.rejects(fixture([{}], "packages", ["ubuntu-24.04"]).run(), /Missing required/)
})

const validation = "Release · Validate source"
const packaging = "Release · Build packages / Linux x64 · Build packages"
const signing = "Release · Publish signed downloads"
const pages = "Release · Deploy GitHub Pages"
const stages = [validation, packaging, signing, pages]
const skipped = { conclusion: "skipped" }

test("four consecutive Ubuntu shortages are tracked by release job, including newly unblocked jobs", async () => {
  const rows = stages.map((stage, i) => ({
    jobs: Object.fromEntries(
      stages.map((name, j) => [
        name,
        {
          labels: ["ubuntu-24.04"],
          ...(j > i ? skipped : j === i ? unavailable : {}),
        },
      ]),
    ),
  }))
  const f = fixture([...rows, {}], "publish", stages)
  await f.run()
  assert.deepEqual(f.delays, [30000, 30000, 30000, 30000])
  assert.deepEqual(
    f.writes,
    stages.map((_, i) => "/actions/jobs/" + (100 + i * 101) + "/rerun"),
  )
})

test("reused packages stay skipped when a Pages runner is retried after publication", async () => {
  const f = fixture(
    [
      { jobs: { [packaging]: skipped, [pages]: unavailable } },
      { jobs: { [packaging]: skipped }, success: true },
    ],
    "publish",
    stages,
  )
  await f.run()
  assert.deepEqual(f.writes, ["/actions/jobs/103/rerun"])
})

test("a started signing job or previously executed dependent blocks a publication retry", async () => {
  const started = fixture(
    [{ jobs: { [signing]: { conclusion: "failure" }, [pages]: skipped } }],
    "publish",
    stages,
  )
  await assert.rejects(started.run(), /publish checks failed/)
  assert.deepEqual(started.writes, [])
  const unsafe = fixture([{ jobs: { [packaging]: unavailable } }], "publish", stages)
  await assert.rejects(unsafe.run(), /Refusing to repeat/)
  assert.deepEqual(unsafe.writes, [])
})

test("one backup listener retries only controllers that never started, even if the second event is suppressed", async () => {
  for (const [scenario, expected] of [
    ["two shortages", [30000, 20000, 90000]],
    ["second started", [30000, 20000]],
    ["cancelled", [30000, 20000]],
    ["started", []],
    ["foreign", []],
    ["manual rerun", []],
    ["duplicate listener", [30000]],
  ]) {
    const writes = [],
      delays = []
    async function request(path, body) {
      if (body) return writes.push(path)
      if (path === "/actions/runs/99") {
        const active = writes.length && scenario === "second started"
        const concurrent =
          scenario === "manual rerun" || (delays.length && scenario === "duplicate listener")
        return {
          html_url: "https://github.com/Jeffreeyy/CTTR/actions/runs/99",
          head_repository: { full_name: scenario === "foreign" ? "other/CTTR" : "Jeffreeyy/CTTR" },
          path: ".github/workflows/launcher-release.yml",
          event: "release",
          run_attempt: concurrent ? 2 : writes.length + 1,
          status: active ? "in_progress" : "completed",
          conclusion: active
            ? null
            : writes.length && scenario === "cancelled"
              ? "cancelled"
              : "failure",
        }
      }
      if (path.includes("/check-runs/")) return [shortage]
      const n = Number(path.split("/").at(-2))
      const assigned = scenario === "started" || (n === 2 && scenario === "second started")
      return { jobs: [{ id: n, ...unavailable, runner_id: assigned ? 55 : 0 }] }
    }
    await recoverController(99, request, async (ms) => delays.push(ms))
    assert.deepEqual(delays, expected)
    const retries = expected.includes(90000) ? 2 : expected.includes(20000) ? 1 : 0
    assert.deepEqual(writes, ["/actions/jobs/1/rerun", "/actions/jobs/2/rerun"].slice(0, retries))
  }
})
