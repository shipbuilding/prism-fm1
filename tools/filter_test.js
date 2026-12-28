// PRISM 2.0 filter types test, through the panel:
//  1. HOME again: the filter's page (TYPE ENV>F CUTOFF RESO), HOME: back; TYPE stops at both ends; SEL + knob fine
//  2. what each type lets through: LP24 falls twice as fast as LP12, HP and BP cut the lows, COMB rings at its note
//  3. every type, engine, resonance and cutoff, swept: no NaN, never past full scale, and silent after the note
//  4. the type is kept by SAVE through a power cycle; the other presets stay LP12
//  5. (with the 1.3 emulator) the factory presets sound the same to the last bit; a 1.3 save is carried over
//   node filter_test.js firmware.wasm [OUTDIR for screenshots | -] [1.3's firmware.wasm]
const fs = require("fs"), path = require("path"), zlib = require("zlib");
const load = (p) => new WebAssembly.Module(fs.readFileSync(p));
const NEW = load(process.argv[2]), OUT = process.argv[3] && process.argv[3] !== "-" ? process.argv[3] : 0, OLD = process.argv[4] && load(process.argv[4]);
const SR = 44100, FULL = 32767 / 65536, T = ["LP12", "LP24", "BP", "HP", "COMB", "LADDER"], GLO = 7, HOME = 8, SAVE = 9, FX = 2, ENV = 4, LFO = 5, EDIT = 6;
let fails = 0;
const check = (ok, msg) => { console.log((ok ? "ok   " : "FAIL ") + msg); if (!ok) fails++; };
function machine(mod, saved) {
  const X = new WebAssembly.Instance(mod, {}).exports, mem = () => X.memory.buffer;
  if (saved) { new Uint8Array(mem(), X.web_store(), saved.length).set(saved); X.web_store_set_len(saved.length); }
  X.web_master(1023);
  const m = { X };
  m.render = (n) => { n = Math.round(n); const L = new Float32Array(n); for (let d = 0; d < n; ) { const k = Math.min(1024, n - d); X.web_render(k); L.set(new Float32Array(mem(), X.web_out_l(), k), d); d += k; } return L; };
  m.press = (b) => { X.web_buttons(1 << b); m.render(2205); X.web_buttons(0); m.render(2205); };
  m.turn = (e, n) => { X.web_encoder(e, n); m.render(4410); };
  m.cc = (c, v) => X.web_midi_in(0xb0, c, v);
  m.on = (n, v = 100) => X.web_midi_in(0x90, n, v);
  m.off = (n) => X.web_midi_in(0x80, n, 0);
  m.px = () => { const f = new Uint16Array(mem(), X.web_fb(), 240 * 240); return Array.from(f, (v) => ((v >> 8) & 255) | ((v & 255) << 8)); };
  m.knob = (k) => { const p = m.px(), a = []; for (let y = 178; y < 232; y++) for (let x = k * 60; x < k * 60 + 60; x++) a.push(p[y * 240 + x]); return a.join(); };
  m.mid = () => m.px().slice(64 * 240, 146 * 240).join();
  m.save = () => new Uint8Array(mem(), X.web_store(), X.web_store_len()).slice();
  m.type = (t) => { m.press(LFO); m.press(HOME); m.press(HOME); m.turn(2, -9); if (t) m.turn(2, t); };
  X.web_boot(); m.render(SR * 2.6);
  return m;
}
function shot(m, name) {
  if (!OUT) return;
  fs.mkdirSync(OUT, { recursive: true });
  const W = 240, p = m.px(), raw = Buffer.alloc(W * (1 + W * 3));
  for (let y = 0; y < W; y++) for (let x = 0; x < W; x++) { const v = p[y * W + x], o = y * (1 + W * 3) + 1 + x * 3; raw[o] = ((v >> 11) & 31) * 8.23; raw[o + 1] = ((v >> 5) & 63) * 4.05; raw[o + 2] = (v & 31) * 8.23; }
  const C = []; for (let n = 0; n < 256; n++) { let c = n; for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1; C[n] = c >>> 0; }
  const crc = (b) => { let c = ~0; for (const x of b) c = C[(c ^ x) & 255] ^ (c >>> 8); return ~c >>> 0; };
  const ch = (t, d) => { const l = Buffer.alloc(4); l.writeUInt32BE(d.length); const td = Buffer.concat([Buffer.from(t), d]); const c = Buffer.alloc(4); c.writeUInt32BE(crc(td)); return Buffer.concat([l, td, c]); };
  const h = Buffer.alloc(13); h.writeUInt32BE(W, 0); h.writeUInt32BE(W, 4); h[8] = 8; h[9] = 2;
  fs.writeFileSync(path.join(OUT, name), Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), ch("IHDR", h), ch("IDAT", zlib.deflateSync(raw)), ch("IEND", Buffer.alloc(0))]));
}
const mag = (a, f) => { const w = 2 * Math.PI * f / SR, c = 2 * Math.cos(w); let s = 0, t = 0; for (let i = 0; i < a.length; i++) { const u = a[i] * (0.5 - 0.5 * Math.cos(2 * Math.PI * i / a.length)) + c * s - t; t = s; s = u; } return Math.sqrt(s * s + t * t - c * s * t) / a.length; };
const db = (x) => 20 * Math.log10(x + 1e-12);

// 1
{
  const m = machine(NEW);
  m.press(HOME); m.turn(2, -9);
  const cut = m.knob(2), res = m.knob(3);
  shot(m, "filter-lp12.png");
  check(m.knob(2) === cut && m.knob(3) === res, "HOME again: the filter's page");
  const lp12 = m.knob(0), pics = new Set([m.mid()]);
  m.turn(2, -3);
  check(m.knob(0) === lp12, "TYPE stops at LP12");
  for (let t = 1; t < 6; t++) { m.turn(2, 1); pics.add(m.mid()); shot(m, `filter-${T[t].toLowerCase()}.png`); }
  check(pics.size === 6, "a curve of its own for each of the six");
  const comb = m.knob(0);
  m.turn(2, 3);
  check(m.knob(0) === comb, "and at LADDER");
  const c0 = m.mid(); m.turn(4, -20);
  check(m.mid() !== c0 && m.knob(2) !== cut, "CUTOFF moves the curve");
  const c1 = m.mid(); m.cc(74, 30); m.render(8820);
  check(m.mid() !== c1, "so does CC 74");
  const k2 = m.knob(2);
  m.press(HOME);
  check(m.knob(2) === k2, "HOME: back, the same CUTOFF");
  shot(m, "filter-home.png");
}
// 2: SUPER, UNISON, no mix of detuned saws, no effect, no modulation; a low, soft note (nothing clips)
function plain() {
  const m = machine(NEW);
  m.press(FX); m.turn(2, -4);
  m.turn(0, 1); m.turn(1, -9);
  m.press(HOME); m.turn(2, -127); m.turn(3, -127);
  m.press(LFO); m.turn(3, -127); m.turn(5, -127);       // DEPTH, ENV>F
  m.press(GLO); m.turn(5, -127); m.turn(3, -127);        // DRIVE, WIDTH
  m.press(EDIT); for (let r = 0; r < 8; r++) { m.turn(2, r ? 1 : -8); m.turn(3, -9); } // the matrix off
  m.press(ENV); m.turn(2, -127); m.turn(4, 127); m.turn(5, -60);
  return m;
}
{
  const f0 = 65.406;
  const at = (t, c, r) => { const m = plain(); m.type(t); m.cc(74, c); m.cc(71, r); m.render(4410); m.on(36, 20); m.render(SR / 2); return m.render(SR); };
  const open = at(0, 127, 0), rel = (a, h) => db(mag(a, h * f0)) - db(mag(open, h * f0));
  const R = T.map((_, t) => at(t, 64, 0)); // CUTOFF 64: note 69, 440 Hz, the 6.7th harmonic
  R.forEach((a, t) => console.log("     " + T[t].padEnd(5) + [1, 2, 4, 8, 16, 32, 64].map((h) => rel(a, h).toFixed(0).padStart(5)).join("") + "  dB at harmonics 1 2 4 .. 64"));
  const slope = (a) => rel(a, 16) - rel(a, 32);
  check(slope(R[0]) > 9 && slope(R[0]) < 15, `LP12: ${slope(R[0]).toFixed(1)} dB an octave`);
  check(slope(R[1]) > 20 && slope(R[1]) < 28, `LP24: ${slope(R[1]).toFixed(1)} dB an octave`);
  check(slope(R[5]) > 20 && slope(R[5]) < 30, `LADDER: ${slope(R[5]).toFixed(1)} dB an octave`);
  check(rel(R[2], 1) < -15 && rel(R[2], 32) < -15 && rel(R[2], 7) > -8, "BP: the middle stays, both sides go");
  check(rel(R[3], 1) < -40 && rel(R[3], 32) > -2, "HP: the lows go, the highs stay");
  const c = at(4, 64, 110), n = 30 + 64 * 16 * 629 / 64 / 256, fc = 440 * 2 ** ((n - 69) / 12);
  const near = Math.round(fc / f0);
  console.log(`     COMB at ${fc.toFixed(0)} Hz: harmonics 1.. ` + Array.from({ length: 16 }, (_, i) => rel(c, i + 1).toFixed(0)).join(" "));
  check(Math.max(rel(c, near), rel(c, 2 * near)) - rel(c, Math.max(1, Math.round(near / 2))) > 8, "COMB: louder at its note than between");
}
// 3
{
  let pk = 0, bad = 0, tail = 0, where = "";
  for (let t = 0; t < 6; t++) for (const poly of [0, 1]) {
    const m = machine(NEW);
    m.press(FX); m.turn(2, -4);
    m.press(ENV); m.turn(5, -127);
    m.type(t);
    m.turn(1, poly ? 7 : -1); // POLY; MIN7
    for (let e = 0; e < 8; e++) {
      for (const r of [0, 100, 127]) {
        m.cc(71, r);
        for (const n of [36, 60, 67, 96]) m.on(n, 127);
        for (let c = 0; c <= 127; c += 9) { m.cc(74, c); for (const v of m.render(1500)) { if (!Number.isFinite(v)) bad++; pk = Math.max(pk, Math.abs(v)); } }
        for (let c = 0; c < 20; c++) { m.cc(74, c & 1 ? 127 : 0); for (const v of m.render(300)) pk = Math.max(pk, Math.abs(v)); }
        for (const n of [36, 60, 67, 96]) m.off(n);
        m.render(SR / 2);
        for (const v of m.render(2000)) if (Math.abs(v) > tail) { tail = Math.abs(v); where = `${T[t]} engine ${e} reso ${r}`; }
      }
      m.turn(0, 1);
    }
  }
  check(!bad && pk <= FULL * 1.0001, `every type and engine, swept: peak ${db(pk / FULL).toFixed(1)} dBFS, no NaN`);
  check(tail < 1e-4, `silent after the notes (${tail.toExponential(1)} ${where})`);
}
// 4
{
  const m = machine(NEW);
  m.type(1); m.press(SAVE); m.press(SAVE); m.render(SR * 12);
  const kept = m.save(), n = machine(NEW, kept);
  n.press(HOME); m.press(LFO); m.press(HOME); m.press(HOME);
  check(n.knob(0) === m.knob(0), "SAVE, a power cycle: the type is still LP24");
  const lp24 = n.knob(0);
  n.turn(6, 1);
  const next = machine(NEW); next.turn(6, 1); next.press(HOME);
  check(n.knob(0) === next.knob(0) && n.knob(0) !== lp24, "the next preset: its own");
}
// 5
if (OLD) {
  const play = (m) => { const out = []; for (let p = 0; p < 8; p++) { if (p) m.turn(6, 1); for (const n of [48, 60, 67]) { m.on(n); out.push(m.render(SR * 0.6)); m.off(n); out.push(m.render(SR * 0.3)); } } return out; };
  const same = (a, b) => a.every((x, i) => x.every((v, j) => v === b[i][j]));
  check(same(play(machine(OLD)), play(machine(NEW))), "the 8 factory presets: the same as 1.3, bit for bit");
  const o = machine(OLD);
  o.turn(0, 2); o.turn(4, -30); o.turn(5, 40); o.press(SAVE); o.press(SAVE); o.render(SR * 12);
  const kept = o.save(), a = machine(OLD, kept), b = machine(NEW, kept);
  check(kept.length > 100 && same(play(a), play(b)), "a 1.3 save, carried over: every preset the same");
}
console.log(fails ? `${fails} FAILED` : "ALL PASSED");
process.exit(fails ? 1 : 0);
