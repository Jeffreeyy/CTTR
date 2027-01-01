import { createHash } from "node:crypto"
import { appendFileSync } from "node:fs"
import { setTimeout as delay } from "node:timers/promises"
import { read, releaseUrl, targets, versions } from "./versions.mjs"

// Use the same URLs as an unauthenticated launcher. The GitHub API can see
// uploads before the public download URL serves the new release.
async function check({ name, size, sha256 }) {
  if (!/^[\w.-]+$/.test(name)) throw Error("Invalid package name")
  for (const wait of [0, 2000, 5000, 10000, 20000, 40000]) {
    await delay(wait)
    try {
      const response = await fetch(releaseUrl + "/" + name, {
        signal: AbortSignal.timeout(120000),
        headers: { "User-Agent": "CTTR-Reimagined" },
      })
      if (!response.ok) {
        await response.body?.cancel()
        throw Error("HTTP " + response.status)
      }
      const hash = createHash("sha256")
      let received = 0
      for await (const chunk of response.body) {
        received += chunk.length
        if (received > size) throw Error("Unexpected size")
        hash.update(chunk)
      }
      if (received !== size || hash.digest("hex") !== sha256) throw Error("Unexpected content")
      console.log("Verified public download " + name)
      return
    } catch (error) {
      console.warn(name + " failed verification (" + error.message + ")")
    }
  }
  throw Error("Public download unavailable or outdated: " + name)
}

// Pin the desktop tests to the exact signed envelope checked by this run.
const signed = read("out/launcher/packages/channel.json")
const digest = createHash("sha256").update(signed).digest("hex")
await check({
  name: "channel.json",
  size: Buffer.byteLength(signed),
  sha256: digest,
})
const feed = JSON.parse(JSON.parse(signed).payload)
for (const kind of ["launcher", "game"]) {
  if (feed[kind].version !== versions[kind]) throw Error("Unexpected version for " + kind)
  await Promise.all(Object.keys(targets).map((id) => check(feed[kind].platforms[id])))
}
if (process.env.GITHUB_OUTPUT)
  appendFileSync(process.env.GITHUB_OUTPUT, "channel_sha256=" + digest + "\n")
