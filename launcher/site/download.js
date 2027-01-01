const primary = document.querySelector("#primary")
const mac = document.querySelector("#mac")
const guide = document.querySelector("#guide")
document.querySelector("[data-help]").onclick = () => guide.showModal()
document.querySelector("[data-mac]").onclick = () => mac.showModal()

const ua = navigator.userAgent
if (!/Android|iPhone|iPad|Mobile/i.test(ua)) {
  const setLabel = (name) => (primary.querySelector("span").textContent = "Download for " + name)
  if (/Windows/i.test(ua)) {
    primary.href = document.querySelector("#win").href
    setLabel("Windows")
  } else if (/Macintosh/i.test(ua)) {
    setLabel("macOS")
    primary.onclick = (event) => {
      event.preventDefault()
      mac.showModal()
    }
  } else if (/Linux.*(x86_64|amd64)/i.test(ua)) {
    primary.href = document.querySelector("#linux").href
    setLabel("Linux")
  }
}
