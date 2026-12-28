// what the 1.2 tests share: the emulator, the panel, the ear
const fs = require("fs"), zlib = require("zlib"), path = require("path");
const SR = 44100;
const ENC = { SELECT: 0, ALGORITHM: 1, K1: 2, K2: 3, K3: 4, K4: 5, PRESETS: 6 };
const BTN = { OCTDN: 0, OCTUP: 1, FX: 2, SEL: 3, ENV: 4, LFO: 5, EDIT: 6, GLO: 7, HOME: 8, SAVE: 9, ARP: 10, SEQ: 11, PLAY: 12, REC: 13 };
const hz = (n) => 440 * 2 ** ((n - 69) / 12);
const rms = (a) => { let s = 0; for (const v of a) s += v * v; return Math.sqrt(s / a.length); };
const peak = (a) => { let p = 0; for (const v of a) p = Math.max(p, Math.abs(v)); return p; };
function level(a, f) {
  const w = (2 * Math.PI * f) / SR, c = 2 * Math.cos(w);
  let s1 = 0, s2 = 0;
  for (const x of a) { const s = x + c * s1 - s2; s2 = s1; s1 = s; }
  return Math.sqrt(s1 * s1 + s2 * s2 - c * s1 * s2) / a.length;
}
function machine(file, store) {
  const X = new WebAssembly.Instance(new WebAssembly.Module(fs.readFileSync(file)), {}).exports;
  const mem = () => X.memory.buffer;
  let btn = 0, keys = 0;
  const m = { X };
  m.render2 = (frames) => {
    frames = Math.round(frames);
    const L = new Float32Array(frames), R = new Float32Array(frames);
    for (let d = 0; d < frames; ) {
      const n = Math.min(1024, frames - d);
      X.web_render(n);
      L.set(new Float32Array(mem(), X.web_out_l(), n), d);
      R.set(new Float32Array(mem(), X.web_out_r(), n), d);
      d += n;
    }
    return [L, R];
  };
  m.render = (n) => m.render2(n)[0];
  m.hold = (b, on) => { btn = on ? btn | (1 << b) : btn & ~(1 << b); X.web_buttons(btn); m.render(2205); };
  m.press = (b) => { m.hold(b, 1); m.hold(b, 0); };
  m.key = (note, on) => { const k = 1 << (note - 53); keys = on ? keys | k : keys & ~k; X.web_keys(keys); m.render(441); };
  m.keyRaw = (k, on) => { keys = on ? keys | (1 << k) : keys & ~(1 << k); X.web_keys(keys); m.render(2205); };
  m.turn = (e, n) => { X.web_encoder(e, n); m.render(11025); }; // slow: 250 ms
  m.fine = (e, n) => { X.web_buttons(btn | 8); m.render(441); X.web_encoder(e, n); m.render(2205); X.web_buttons(btn); m.render(441); };
  m.fb = () => Uint16Array.from(new Uint16Array(mem(), X.web_fb(), 240 * 240), (v) => ((v >> 8) | (v << 8)) & 0xffff);
  m.area = (x0, y0, x1, y1) => { const f = m.fb(); let s = ""; for (let y = y0; y < y1; y++) for (let x = x0; x < x1; x++) s += String.fromCharCode(f[y * 240 + x]); return s; };
  m.knobs = () => [0, 1, 2, 3].map((k) => m.area(k * 60, 178, k * 60 + 60, 232));
  m.store = () => Uint8Array.from(new Uint8Array(mem(), X.web_store(), Math.max(0, X.web_store_len())));
  m.saveSound = () => { m.press(BTN.SAVE); m.press(BTN.SAVE); m.render(SR * 1.5); };
  m.shot = (file) => {
    const W = 240, f = m.fb(), raw = Buffer.alloc(W * (1 + W * 3));
    for (let y = 0; y < W; y++) for (let x = 0; x < W; x++) {
      const v = f[y * W + x], o = y * (1 + W * 3) + 1 + x * 3;
      raw[o] = ((v >> 11) & 31) * 8.23; raw[o + 1] = ((v >> 5) & 63) * 4.05; raw[o + 2] = (v & 31) * 8.23;
    }
    const T = []; for (let n = 0; n < 256; n++) { let c = n; for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1; T[n] = c >>> 0; }
    const crc = (b) => { let c = ~0; for (const x of b) c = T[(c ^ x) & 255] ^ (c >>> 8); return ~c >>> 0; };
    const ch = (t, d) => { const l = Buffer.alloc(4); l.writeUInt32BE(d.length); const td = Buffer.concat([Buffer.from(t), d]); const c = Buffer.alloc(4); c.writeUInt32BE(crc(td)); return Buffer.concat([l, td, c]); };
    const h = Buffer.alloc(13); h.writeUInt32BE(W, 0); h.writeUInt32BE(W, 4); h[8] = 8; h[9] = 2;
    fs.mkdirSync(path.dirname(file), { recursive: true });
    fs.writeFileSync(file, Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), ch("IHDR", h), ch("IDAT", zlib.deflateSync(raw)), ch("IEND", Buffer.alloc(0))]));
  };
  // the eight presets of an older version, each one step from the factory's and saved: somebody's own, so kept as they are
  m.own8 = () => { for (let p = 0; p < 8; p++) { m.press(BTN.HOME); m.fine(ENC.K2, 1); m.saveSound(); m.turn(ENC.PRESETS, 1); } m.saveSound(); };
  // a plain sine: preset 1, UNISON, MORPH 0, cutoff open, attack 0, sustain full, no LFO, no matrix, no effect
  m.dry = () => { m.press(BTN.FX); m.X.web_encoder(ENC.K1, -4); m.render(2205); m.press(BTN.HOME); };
  m.plain = () => {
    m.dry();
    m.press(BTN.HOME); m.fine(ENC.K1, -9); m.press(BTN.HOME); // LP12
    m.fine(ENC.ALGORITHM, -9);
    m.fine(ENC.K1, -127); m.fine(ENC.K3, 127); m.fine(ENC.K4, -127);
    m.press(BTN.ENV); m.fine(ENC.K1, -127); m.fine(ENC.K3, 127); m.fine(ENC.K4, -60);
    m.press(BTN.LFO); m.fine(ENC.K2, -127);
    m.press(BTN.EDIT); m.fine(ENC.K1, -7);
    for (let r = 0; r < 8; r++) { if (r) m.fine(ENC.K1, 1); m.fine(ENC.K2, -10); }
    m.press(BTN.HOME);
  };
  X.web_master(1023);
  if (store) { new Uint8Array(mem(), X.web_store(), store.length).set(store); X.web_store_set_len(store.length); }
  X.web_boot(); m.render(SR * 2.7);
  return m;
}
let fails = 0;
const check = (ok, msg) => { console.log((ok ? "ok   " : "FAIL ") + msg); if (!ok) fails++; };
const done = () => { console.log(fails ? `${fails} FAILED` : "ALL PASSED"); process.exitCode = fails ? 1 : 0; };
module.exports = { SR, ENC, BTN, hz, rms, peak, level, machine, check, done };
