const pick = (items) => items[Math.floor(Math.random() * items.length)]
export function nextPhoto(photos, history = {}) {
  const tracks = [...new Set(photos.map((p) => p.track))]
  let pool = tracks.filter((id) => history.remaining?.includes(id))
  if (!pool.length) pool = tracks
  const fresh = pool.filter((id) => id !== history.last)
  const track = pick(fresh.length ? fresh : pool)
  const variants = photos.filter((p) => p.track === track)
  const unseen = variants.filter((p) => p.id !== history.picks?.[track])
  return pick(unseen.length ? unseen : variants)
}

export function rotate(select, shuffle) {
  const key = "trackside"
  const photos = Array.from(select.options, (o) => ({ track: o.dataset.track, id: o.value }))
  let history = {}
  try {
    history = JSON.parse(localStorage.getItem(key)) || {}
  } catch {}
  function show({ id, track }) {
    select.value = id
    document.documentElement.style.setProperty("--scene", "url(assets/tracks/" + id + ".webp)")
    const tracks = [...new Set(photos.map((p) => p.track))]
    const pool = history.remaining?.length ? history.remaining : tracks
    history = {
      last: track,
      remaining: pool.filter((t) => t !== track),
      picks: { ...history.picks, [track]: id },
    }
    try {
      localStorage.setItem(key, JSON.stringify(history))
    } catch {}
  }
  select.onchange = () => show(photos.find((p) => p.id === select.value))
  shuffle.onclick = () => show(nextPhoto(photos, history))
  shuffle.onclick()
}
