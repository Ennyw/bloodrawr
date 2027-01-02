// The same repair maths a .rawr uses: Reed-Solomon over GF(256), 0x11d, weight 1 / ((200 + row) xor place).
(() => {
  const W = 29, H = 11, T = 32, N = W * H, HANDS = Math.ceil(N / 128), SPARES = Math.ceil(Math.ceil(N / HANDS) * .05)
  const wall = document.getElementById('wall'), say = document.getElementById('say'), button = document.getElementById('bite')
  const mouth = document.querySelector('.mouth'), still = matchMedia('(prefers-reduced-motion: reduce)').matches
  const ctx = wall.getContext('2d', { willReadFrequently: true })
  wall.width = W * T; wall.height = H * T

  const exp = new Uint8Array(512), log = new Uint8Array(256)
  for (let i = 0, x = 1; i < 255; i++) { exp[i] = exp[i + 255] = x; log[x] = i; x <<= 1; if (x & 256) x ^= 0x11d }
  const mul = (a, b) => a && b ? exp[log[a] + log[b]] : 0
  const inv = a => exp[255 - log[a]]
  const weight = (row, place) => inv((200 + row) ^ place)
  const add = (to, from, w) => { if (w) { const l = log[w]; for (let i = 0; i < to.length; i++) if (from[i]) to[i] ^= exp[log[from[i]] + l] } }
  const table = Uint32Array.from({ length: 256 }, (_, n) => { for (let k = 0; k < 8; k++) n = n & 1 ? 0xedb88320 ^ n >>> 1 : n >>> 1; return n })
  const check = b => { let c = ~0; for (let i = 0; i < b.length; i++) c = table[(c ^ b[i]) & 255] ^ c >>> 8; return ~c >>> 0 }

  let tiles, checks, spares, busy = false, wait

  function draw() {
    ctx.fillStyle = '#170408'; ctx.fillRect(0, 0, wall.width, wall.height)
    ctx.fillStyle = '#fff3e2'
    for (let i = 0; i < N; i++) { ctx.beginPath(); ctx.roundRect(i % W * T + 1.5, (i / W | 0) * T + 1.5, T - 3, T - 3, 5); ctx.fill() }
    ctx.globalCompositeOperation = 'source-atop'
    ctx.font = '800 250px Rawr, Inter, sans-serif'; ctx.textAlign = 'center'; ctx.textBaseline = 'alphabetic'
    ctx.fillStyle = '#d8152a'; ctx.fillText('.rawr', wall.width / 2 - 10, 262)
    ctx.globalCompositeOperation = 'source-over'
    ctx.strokeStyle = '#170408'; ctx.lineWidth = 3
    for (let x = 0; x <= W; x++) { ctx.beginPath(); ctx.moveTo(x * T, 0); ctx.lineTo(x * T, wall.height); ctx.stroke() }
    for (let y = 0; y <= H; y++) { ctx.beginPath(); ctx.moveTo(0, y * T); ctx.lineTo(wall.width, y * T); ctx.stroke() }
  }
  const read = i => new Uint8Array(ctx.getImageData(i % W * T, (i / W | 0) * T, T, T).data)
  const put = (i, b) => ctx.putImageData(new ImageData(new Uint8ClampedArray(b), T, T), i % W * T, (i / W | 0) * T)

  function pack() {
    draw()
    tiles = Array.from({ length: N }, (_, i) => read(i))
    checks = tiles.map(check)
    spares = Array.from({ length: HANDS }, () => Array.from({ length: SPARES }, () => new Uint8Array(T * T * 4)))
    tiles.forEach((t, i) => { for (let r = 0; r < SPARES; r++) add(spares[i % HANDS][r], t, weight(r, i / HANDS | 0)) })
  }

  // Finds the damage by its checks, then works each missing tile out from the good ones and the spares.
  function heal() {
    const bad = tiles.map((t, i) => check(t) === checks[i] ? -1 : i).filter(i => i >= 0), mended = []
    for (let h = 0; h < HANDS; h++) {
      const lost = bad.filter(i => i % HANDS === h), n = lost.length
      if (!n) continue
      if (n > SPARES) return { bad, mended: null }
      const left = Array.from({ length: n }, (_, r) => spares[h][r].slice())
      for (let i = h; i < N; i += HANDS) if (!lost.includes(i)) for (let r = 0; r < n; r++) add(left[r], tiles[i], weight(r, i / HANDS | 0))
      const m = left.map((_, r) => lost.map(i => weight(r, i / HANDS | 0)))
      for (let c = 0; c < n; c++) {
        const p = m.findIndex((row, r) => r >= c && row[c]);
        [m[c], m[p]] = [m[p], m[c]]; [left[c], left[p]] = [left[p], left[c]]
        const w = inv(m[c][c]); m[c] = m[c].map(v => mul(v, w)); const l = new Uint8Array(left[c].length); add(l, left[c], w); left[c] = l
        for (let r = 0; r < n; r++) if (r !== c && m[r][c]) { const f = m[r][c]; m[r] = m[r].map((v, k) => v ^ mul(f, m[c][k])); add(left[r], left[c], f) }
      }
      lost.forEach((i, c) => mended.push([i, left[c]]))
    }
    return { bad, mended: mended.every(([i, b]) => check(b) === checks[i]) ? mended : null }
  }

  function bite(cx, cy) {
    if (busy || !tiles) return
    clearTimeout(wait)
    mouth.classList.add('chomp'); setTimeout(() => mouth.classList.remove('chomp'), 170)
    for (let i = 0; i < N; i++) {
      const x = i % W + .5, y = (i / W | 0) + .5
      if (Math.hypot(x - cx, y - cy) < 2.05) { tiles[i] = new Uint8Array(T * T * 4); ctx.fillStyle = '#170408'; ctx.fillRect(i % W * T, (i / W | 0) * T, T, T) }
    }
    const gone = tiles.filter((t, i) => check(t) !== checks[i]).length
    say.textContent = `Chomp. ${gone} of ${N} pieces are gone.`
    wait = setTimeout(mend, still ? 300 : 1100)
  }

  function mend() {
    const { bad, mended } = heal()
    if (!mended) {
      busy = true
      say.textContent = `${bad.length} pieces is too much. It can't heal that, and it won't pretend to.`
      button.textContent = 'Start again'
      return
    }
    busy = true; button.disabled = true
    mended.sort((a, b) => a[0] - b[0])
    const done = () => { busy = false; button.disabled = false; say.textContent = `Healed. All ${bad.length} pieces were worked out from what was left, and every byte matches.` }
    const step = k => {
      if (k === mended.length) return done()
      const [i, b] = mended[k]; tiles[i] = b; put(i, b)
      still ? step(k + 1) : setTimeout(step, 55, k + 1)
    }
    step(0)
  }

  wall.addEventListener('click', e => { const r = wall.getBoundingClientRect(); bite((e.clientX - r.left) / r.width * W, (e.clientY - r.top) / r.height * H) })
  button.addEventListener('click', () => {
    if (button.textContent === 'Start again') { busy = false; button.textContent = 'Take a bite'; say.textContent = 'Good as new. Go on, then.'; pack(); return }
    bite(3 + Math.random() * (W - 6), 2.5 + Math.random() * (H - 5))
  })

  const eyes = [...document.querySelectorAll('.eye')]
  if (!still) addEventListener('pointermove', e => eyes.forEach(eye => {
    const r = eye.getBoundingClientRect(), x = e.clientX - r.left - r.width / 2, y = e.clientY - r.top - r.height / 2, d = Math.hypot(x, y) || 1, m = Math.min(1, d / 200)
    eye.firstElementChild.style.transform = `translate(${x / d * m * 38}%,${y / d * m * 26}%)`
  }), { passive: true })

  const os = navigator.userAgent, get = document.getElementById('get'), other = document.getElementById('other'), sys = document.getElementById('sys')
  if (/Android|iPhone|iPad/.test(os) || /Mac/.test(os) && navigator.maxTouchPoints > 1) sys.textContent = 'It runs on a computer, not a phone, so save this page for later.'
  else if (/Mac/.test(os)) sys.textContent = 'There isn\u2019t a Mac version yet.'
  else if (/Linux/.test(os)) { const a = [get.href, get.textContent]; get.href = other.href; get.textContent = other.textContent; other.href = a[0]; other.textContent = a[1] }

  document.fonts.load('800 250px Rawr', '.rawr').catch(() => {}).then(() => { pack(); button.disabled = false; window.__ready = true })
})()
