import { rotate } from "./rotation.js"
const $ = (id) => document.getElementById(id)
const all = (selector) => document.querySelectorAll(selector)
const icon = (name) =>
  $("ico")
    .content.querySelector('[data-id="' + name + '"]')
    .cloneNode(true)
const { invoke } = window.__TAURI__.core
const { listen } = window.__TAURI__.event
const mb = (bytes) => (bytes / 1048576).toFixed(1) + " MB"
const enabled = (id) => $(id).getAttribute("aria-checked") === "true"
let state = {},
  busy = "",
  progress,
  paused = false,
  scanError = "",
  retry = "",
  focusBefore
const updating = () => state.available && state.available !== state.installed
const canAuto = () => enabled("automatic") && !state.offline && !retry && !document.hidden

rotate($("scene"), $("shuffle"))
for (const button of all(".toggle")) {
  button.setAttribute("aria-checked", localStorage.getItem(button.id) !== "false")
  button.onclick = () => {
    const value = !enabled(button.id)
    button.setAttribute("aria-checked", value)
    localStorage.setItem(button.id, value)
  }
}
function closeDialogs() {
  $("account").hidden = $("modal").hidden = true
  $("profileTab").setAttribute("aria-expanded", "false")
  if (focusBefore?.isConnected) focusBefore.focus()
  focusBefore = null
}
function page(id) {
  closeDialogs()
  for (const panel of all("main")) panel.hidden = panel.id !== id
  for (const button of all(".tabs button")) {
    const on = button.dataset.to === id
    button.classList.toggle("active", on)
    if (on) button.setAttribute("aria-current", "page")
    else button.removeAttribute("aria-current")
  }
  if (id === "changes") {
    localStorage.setItem("read", state.available || state.installed || "")
    $("app").classList.remove("new")
  }
}
function notice(title, message) {
  closeDialogs()
  focusBefore = document.activeElement
  $("modalTitle").textContent = title
  $("modalText").textContent = message
  $("modal").hidden = false
  $("modalOK").focus()
}
function primary(symbol, label, action, text, detail, mark = "circle-check") {
  const button = document.createElement("button")
  button.className = "gold" + (label.length > 6 ? " tight" : "")
  button.disabled = !action
  button.dataset.act = action
  button.append(icon(symbol), label)
  const badge = document.createElement("div")
  badge.className = "status" + (mark === "circle-check" ? "" : " warn")
  badge.append(icon(mark), text)
  if (detail) {
    const small = document.createElement("span")
    small.textContent = detail
    badge.append(small)
  }
  $("action").replaceChildren(button, badge)
}
function alternate(label, action) {
  $("alternate").hidden = false
  $("alternate").textContent = label
  $("alternate").dataset.act = action
}
function meter() {
  const { done, total, speed, verifying } = progress
  const pct = Math.floor((done / total) * 100)
  const label = paused
    ? "Download paused"
    : verifying
      ? "Verifying files"
      : busy === "upgrade"
        ? "Updating launcher"
        : "Downloading player"
  if (!$("action").querySelector(".task")) {
    $("action").innerHTML =
      '<div class="task"><div class="progress"><div class="meterhead"><span></span><b></b></div><div class="track" role="progressbar"><i></i></div><div class="meterfoot"><span></span><span></span><span></span></div></div><button class="pause" data-act="pause"></button></div>'
  }
  const task = $("action").firstChild
  task.classList.toggle("paused", paused)
  task.querySelector(".meterhead span").textContent = label
  task.querySelector(".meterhead b").textContent = pct + "%"
  const bar = task.querySelector(".track")
  bar.firstChild.style.width = pct + "%"
  bar.setAttribute("aria-valuenow", pct)
  bar.setAttribute("aria-label", label)
  const [size, rate, eta] = task.querySelectorAll(".meterfoot span")
  size.textContent = mb(done) + " / " + mb(total)
  rate.textContent = speed && !paused ? mb(speed) + "/s" : ""
  eta.textContent = paused ? "Paused" : speed ? Math.ceil((total - done) / speed) + "s left" : ""
  const control = task.querySelector("button")
  control.hidden = verifying
  control.setAttribute("aria-label", paused ? "Resume download" : "Pause download")
  control.replaceChildren(icon(paused ? "play" : "pause"))
}
function render() {
  const { available, installed, launcher, upgrade, notes, disc, offline } = state
  const version = available || installed
  const missing = !installed
  const auto = updating()
  $("app").classList.toggle(
    "new",
    !!available && localStorage.getItem("read") !== available && $("changes").hidden,
  )
  for (const tag of all(".ver")) {
    tag.hidden = !version
    tag.textContent = version ? "v" + version : ""
  }
  if (notes) {
    for (const title of all(".release h1,.news h1")) title.textContent = notes.title
    for (const summary of all(".release p,.news p")) summary.textContent = notes.summary
    all(".note").forEach((row, i) => {
      row.hidden = !notes.items[i]
      if (!row.hidden) {
        row.querySelector("h2").textContent = notes.items[i][0]
        row.querySelector("p").textContent = notes.items[i][1]
      }
    })
  }
  document.querySelector(".version b").textContent = version ? "v" + version : "—"
  $("released").textContent = auto ? "Available" : installed ? "Installed" : "Not installed"
  $("launcherVersion").textContent =
    "Launcher v" + (upgrade || launcher || "…") + (upgrade ? " available" : "")
  $("launcherNotes").textContent =
    state.launcherNotes?.summary || "Manage the player and your disc from Settings."
  $("fileStatus").textContent = disc || "Select your own US disc image · SLUS-21191"
  $("installed").textContent = installed
    ? "Version " + installed + " · " + state.platform
    : "No player installed"
  $("repair").textContent = missing ? "Install" : auto ? "Update" : "Reinstall"
  $("versions").textContent =
    "Launcher v" + (launcher || "…") + (upgrade ? " · v" + upgrade + " available" : "")
  $("scanStatus").textContent =
    busy === "scan"
      ? "Checking for updates…"
      : scanError ||
        (offline
          ? available
            ? "Using imported files"
            : "Offline"
          : "Checked at " + new Date().toLocaleTimeString([], { hour: "2-digit", minute: "2-digit" }))
  for (const b of all(".opt button[data-act]"))
    b.disabled =
      !!busy ||
      (["disc", "verify"].includes(b.dataset.act) && missing) ||
      (b.id === "repair" && !available)
  $("alternate").hidden = true
  if (progress) return meter()
  if (busy) {
    const label = {
      scan: "Checking",
      verify: "Verifying",
      play: "Playing",
      disc: "Select ISO",
      install: "Installing",
      upgrade: "Updating",
      import: "Importing",
      status: "Loading",
    }[busy]
    return primary(
      busy === "play" ? "play" : "rotate-cw",
      label,
      "",
      busy === "play" ? "Game running" : "CTTR Reimagined",
      null,
      "info",
    )
  }
  if (installed && disc && (retry || auto || upgrade)) alternate("Play installed version", "play")
  if (retry) return primary("rotate-cw", "Retry", retry, "Update interrupted", null, "alert-circle")
  if (upgrade)
    return primary(
      "download",
      "Update",
      "upgrade",
      "Launcher v" + upgrade + " available",
      null,
      "download",
    )
  if (auto)
    return primary(
      "download",
      missing ? "Install" : "Update",
      "install",
      "Player v" + available,
      mb(state.size),
      "download",
    )
  if (missing) {
    alternate("Import signed files", "import")
    return primary("rotate-cw", "Retry", "scan", "Cannot reach updates", "See Settings", "wifi-off")
  }
  if (!disc)
    return primary("disc-3", "Select ISO", "disc", "US game disc required", "SLUS-21191", "info")
  primary(
    "play",
    offline ? "Play offline" : "Play",
    "play",
    offline ? "Offline mode" : "Up to date",
    "v" + installed,
    offline ? "wifi-off" : "circle-check",
  )
}
async function run(action, quiet = false) {
  if (busy) return
  busy = action
  if (["install", "upgrade", "play", "verify"].includes(action)) page("home")
  if (!quiet) retry = ""
  render()
  try {
    const result = await invoke("execute", { action, minimize: enabled("minimize") })
    if (!result) return
    state = result
    if (["scan", "import"].includes(action)) scanError = ""
    if (action === "verify")
      notice("Files verified", "All installed player files match the original package.")
    if (action === "disc" || action === "import") page("home")
    if (action === "scan" && !quiet) {
      if (updating() || state.upgrade) page("home")
      else notice("Up to date", "You have the latest launcher and player.")
    }
  } catch (error) {
    if (action === "scan") {
      scanError = String(error)
      state = await invoke("execute", { action: "status", minimize: false })
      if (!quiet) notice("Offline", scanError)
    } else {
      if (["install", "upgrade"].includes(action)) retry = action
      notice(action === "verify" ? "Verification failed" : "Could not finish", String(error))
    }
  } finally {
    busy = ""
    progress = null
    paused = false
    render()
  }
  if (quiet && action === "scan" && canAuto()) {
    if (state.upgrade) await run("upgrade")
    else if (state.installed && updating()) await run("install")
  }
}

document.addEventListener("click", async (event) => {
  const button = event.target.closest("button")
  if (
    event.target.classList.contains("shade") ||
    button?.hasAttribute("data-close") ||
    button?.id === "modalOK"
  )
    return closeDialogs()
  if (!button) return
  if (button.dataset.to) page(button.dataset.to)
  if (button.id === "profileTab") {
    if (!$("account").hidden) return closeDialogs()
    focusBefore = button
    $("account").hidden = false
    button.setAttribute("aria-expanded", "true")
    $("account").querySelector("button").focus()
  }
  const action = button.dataset.act
  if (action === "pause") {
    paused = !paused
    await invoke("pause", { value: paused })
    if (progress) meter()
  } else if (action) await run(action)
})
document.addEventListener("keydown", (event) => {
  const dialog = document.querySelector(".shade:not([hidden])")
  if (event.key === "Escape") dialog ? closeDialogs() : page("home")
  if (event.key === "Tab" && dialog) {
    const buttons = Array.from(dialog.querySelectorAll("button:not(:disabled)"))
    const i = buttons.indexOf(document.activeElement)
    buttons[(i + (event.shiftKey ? -1 : 1) + buttons.length) % buttons.length].focus()
    event.preventDefault()
  }
})
async function start() {
  page("home")
  await listen("transfer", (event) => {
    if (["install", "upgrade"].includes(busy)) {
      progress = event.payload
      meter()
    }
  })
  await run("status")
  await run("scan", true)
  setInterval(
    () => {
      if (!busy && !retry && !document.hidden && $("modal").hidden && !state.offlineImport)
        run("scan", true)
    },
    15 * 60 * 1000,
  )
}
start().catch((e) => notice("Launcher unavailable", String(e)))
