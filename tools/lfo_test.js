// PRISM LFO test, through the panel. The LFO drives the level (matrix LFO -> AMP +63) of a plain sine, so the
// sound's envelope is the LFO's shape:
//  1. the 7 shapes: SINE TRI SAW+ SAW- SQUARE S&H SMOOTH, each told apart by its shape
//  2. KEYSYNC KEY: two notes start the LFO from the same place; FREE: they don't
//  3. FADE: the LFO comes in after the note's start
//  4. a save from the version before (PRI4) is read and carried over (node lfo_test.js new.wasm old.wasm)
//   node lfo_test.js firmware.wasm [old firmware.wasm] [screen.png]
const fs = require("fs"), zlib = require("zlib");
const NEW = fs.readFileSync(process.argv[2]);
const OLD = process.argv[3] && process.argv[3].endsWith(".wasm") ? fs.readFileSync(process.argv[3]) : null;
const SHOT = process.argv.find((a) => a.endsWith(".png"));
let X = new WebAssembly.Instance(new WebAssembly.Module(NEW), {}).exports;
const SR = 44100, mem = () => X.memory.buffer;
function render(frames) {
  const L = new Float32Array(frames);
  for (let d = 0; d < frames; ) {
    const n = Math.min(1024, frames - d);
    X.web_render(n);
    L.set(new Float32Array(mem(), X.web_out_l(), n), d);
    d += n;
  }
  return L;
}
const ENC = { SELECT: 0, ALGORITHM: 1, K1: 2, K2: 3, K3: 4, K4: 5, PRESETS: 6 };
const BTN = { SEL: 3, ENV: 4, LFO: 5, EDIT: 6, HOME: 8, SAVE: 9 };
const press = (b) => { X.web_buttons(1 << b); render(2205); X.web_buttons(0); render(2205); };
const turn = (e, n) => { // a knob with SEL held (SHIFT): one a detent, however fast
  const knob = e >= 2 && e <= 5;
  if (knob) { X.web_buttons(8); render(441); }
  X.web_encoder(e, n); render(8820);
  if (knob) { X.web_buttons(0); render(441); }
};
const set = (e, v) => { turn(e, -127); turn(e, v); }; // a knob to a value from 0
const note = (on) => X.web_keys(on ? 1 << 26 : 0); // G5: 56.25 samples a cycle, 4 of them a window
// the level every 5 ms over a stretch, 0..1 of its own range
function envelope(secs) {
  const a = render(Math.round(SR * secs)), w = 225, e = [];
  for (let i = 0; i + w <= a.length; i += w) { let s = 0; for (let j = i; j < i + w; j++) s += a[j] * a[j]; e.push(Math.sqrt(s / w)); }
  const lo = Math.min(...e), hi = Math.max(...e);
  return { raw: e, n: e.map((v) => (v - lo) / (hi - lo + 1e-9)), range: hi - lo };
}
// the factory sound of this preset: SEL held (SHIFT) + SAVE, then SAVE (YES); then the message goes
const factory = () => { X.web_buttons(1 << 3); render(2205); X.web_buttons((1 << 3) | (1 << 9)); render(2205); X.web_buttons(1 << 3); render(2205); X.web_buttons(0); render(2205); X.web_buttons(1 << 9); render(2205); X.web_buttons(0); render(Math.round(44100 * 1.4)); };
const dry = () => { X.web_buttons(4); render(2205); X.web_buttons(0); render(2205); X.web_encoder(2, -4); render(2205); X.web_buttons(1 << 8); render(2205); X.web_buttons(0); render(2205); }; // the effect off
let fails = 0;
const check = (ok, msg) => { console.log((ok ? "ok   " : "FAIL ") + msg); if (!ok) fails++; };

function plain() { // a plain sine, LFO -> AMP +63 (route 1), the LFO at ~1 Hz, nothing else moving
  X.web_master(1023);
  X.web_boot(); render(Math.round(44100 * 2.6)); // past the start screen render(4410);
  factory(); dry();
  turn(ENC.ALGORITHM, -9); // UNISON
  set(ENC.K1, 0); set(ENC.K3, 127); set(ENC.K4, 0); // MORPH 0, cutoff open, no resonance
  press(BTN.ENV); set(ENC.K1, 0); set(ENC.K3, 127); // attack 0, sustain full
  press(BTN.LFO); set(ENC.K1, 60); set(ENC.K2, 0); // RATE 60 (~1 Hz), no DEPTH on its own target
  press(BTN.EDIT);
  turn(ENC.K1, -7); set(ENC.K2, 1); set(ENC.K3, 6); turn(ENC.K4, 254); // route 1: LFO -> AMP +127
  for (let r = 1; r < 8; r++) { turn(ENC.K1, 1); set(ENC.K2, 0); } // routes 2..4 off
  press(BTN.LFO); press(BTN.LFO); // the LFO2 page
}

// ---- 1. the shapes
plain();
const SHAPES = ["SINE", "TRI", "SAW+", "SAW-", "SQUARE", "S&H", "SMOOTH"];
const VAL = [0, 1, 2, 3, 4, 5, 6]; // a shape a detent
const res = {};
note(1);
for (let s = 0; s < 7; s++) {
  set(ENC.K1, VAL[s]);
  render(SR / 2);
  const e = envelope(4).n;
  const d = e.slice(1).map((v, i) => v - e[i]);
  const top = e.filter((v) => v > 0.9).length / e.length;
  const mid = e.filter((v) => v > 0.2 && v < 0.8).length / e.length;
  const up = d.filter((v) => v > 0.002).length / d.length, down = d.filter((v) => v < -0.002).length / d.length;
  const jumpsDn = d.filter((v) => v < -0.5).length, jumpsUp = d.filter((v) => v > 0.5).length;
  const flat = d.filter((v) => Math.abs(v) < 0.003).length / d.length;
  const moving = d.filter((v) => Math.abs(v) > 0.0003).length / d.length;
  res[SHAPES[s]] = { top, mid, up, down, jumpsDn, jumpsUp, flat, moving };
  if (s === 5 && SHOT) shot(SHOT);
}
note(0); render(SR);
const r = res;
check(r.SINE.top > 0.17 && r.SINE.top < 0.26 && r.SINE.jumpsDn + r.SINE.jumpsUp === 0, `SINE: smooth, ${(r.SINE.top * 100).toFixed(0)}% near the top (a sine: ~20%)`);
check(r.TRI.top > 0.06 && r.TRI.top < 0.17 && r.TRI.top < r.SINE.top - 0.05 && r.TRI.jumpsDn + r.TRI.jumpsUp === 0, `TRI: smooth, ${(r.TRI.top * 100).toFixed(0)}% near the top (a triangle: ~10%; clearly less than the sine's ${(r.SINE.top * 100).toFixed(0)}%)`);
check(r["SAW+"].up > 0.8 && r["SAW+"].jumpsDn >= 3 && r["SAW+"].jumpsUp === 0, `SAW+: rises (${(r["SAW+"].up * 100).toFixed(0)}% of the time), drops at once ${r["SAW+"].jumpsDn} times in 4 s`);
check(r["SAW-"].down > 0.8 && r["SAW-"].jumpsUp >= 3 && r["SAW-"].jumpsDn === 0, `SAW-: falls (${(r["SAW-"].down * 100).toFixed(0)}%), jumps up at once ${r["SAW-"].jumpsUp} times`);
check(r.SQUARE.mid < 0.05 && r.SQUARE.jumpsUp >= 3 && r.SQUARE.jumpsDn >= 3, `SQUARE: two levels (${(r.SQUARE.mid * 100).toFixed(1)}% in between), ${r.SQUARE.jumpsUp} ups ${r.SQUARE.jumpsDn} downs`);
check(r["S&H"].flat > 0.9, `S&H: steps, flat ${(r["S&H"].flat * 100).toFixed(0)}% of the time`);
check(r.SMOOTH.moving > 0.5 && r.SMOOTH.jumpsUp + r.SMOOTH.jumpsDn === 0, `SMOOTH: glides, no jumps (moving ${(r.SMOOTH.moving * 100).toFixed(0)}% of the time; S&H ${(r['S&H'].moving * 100).toFixed(0)}%)`);

// ---- 2. KEYSYNC: SAW+, two notes a while apart
function twoNotes() {
  note(1); const a = envelope(0.4).raw; note(0); render(Math.round(SR * 0.73));
  note(1); const b = envelope(0.4).raw; note(0); render(SR);
  let diff = 0; for (let i = 0; i < a.length; i++) diff += Math.abs(a[i] - b[i]);
  return diff / a.length / (Math.max(...a) + 1e-9);
}
set(ENC.K1, VAL[2]);
set(ENC.K2, 0); // FREE
const free = twoNotes();
set(ENC.K2, 127); // KEY
const key = twoNotes();
check(key < 0.03 && free > 0.1, `KEYSYNC: KEY starts both notes alike (${key.toFixed(3)}), FREE doesn't (${free.toFixed(3)})`);
// PHASE 180: a KEY note starts half way up the saw: louder at the start than from PHASE 0
const startLevel = () => { note(1); const e = envelope(0.05).raw; note(0); render(SR); return e[3]; };
const p0 = startLevel();
set(ENC.K3, 64);
const p180 = startLevel();
set(ENC.K3, 0);
check(p180 > p0 * 3, `PHASE 180: the note starts half way up the saw (level ${p180.toFixed(4)} against ${p0.toFixed(4)} from PHASE 0)`);

// ---- 3. FADE: SINE, FREE, a fade of ~1 s: the LFO's swing in the first 0.3 s is small, after 2 s full
set(ENC.K1, VAL[0]); set(ENC.K2, 0); set(ENC.K4, 110); // FADE 110: ~0.8 s
note(1);
render(441); // (past the note's own attack)
const early = envelope(0.15).range;
render(SR * 2);
const late = envelope(1.2).range;
note(0); render(SR);
check(early < late * 0.35, `FADE: the LFO's swing grows (first 0.15 s ${early.toFixed(4)}, after 2 s ${late.toFixed(4)})`);

// ---- 4. an older save
if (OLD) {
  let O = new WebAssembly.Instance(new WebAssembly.Module(OLD), {}).exports;
  const omem = () => O.memory.buffer;
  const orender = (n) => { for (let d = 0; d < n; d += 1024) O.web_render(Math.min(1024, n - d)); };
  O.web_boot(); orender(Math.round(44100 * 2.6)); // past the start screen
  const op = (b) => { O.web_buttons(1 << b); orender(2205); O.web_buttons(0); orender(2205); };
  O.web_encoder(ENC.K1, 33); orender(4410); // preset 1: MORPH 40 -> 73
  op(BTN.SAVE); op(BTN.SAVE); // the dialog, YES
  O.web_buttons(1 << 11); orender(2205); O.web_buttons(0); orender(2205); // SEQ page
  O.web_encoder(ENC.PRESETS, 4); orender(4410); // pattern 5 at power-on
  orender(SR * 4); // the saves
  const saved = Uint8Array.from(new Uint8Array(omem(), O.web_store(), O.web_store_len()));
  X = new WebAssembly.Instance(new WebAssembly.Module(NEW), {}).exports;
  new Uint8Array(mem(), X.web_store(), saved.length).set(saved);
  X.web_store_set_len(saved.length);
  X.web_boot(); render(Math.round(44100 * 2.6)); // past the start screen render(4410);
  // MORPH on the HOME page shows 73: the white digits of KNOB1, compared with a fresh boot set to 73 by hand
  const digits = () => { const f = new Uint16Array(mem(), X.web_fb(), 240 * 240); const out = []; for (let y = 198; y < 232; y++) for (let x = 0; x < 60; x++) out.push(f[y * 240 + x]); return out.join(","); };
  const carried = digits();
  const store1 = Uint8Array.from(new Uint8Array(mem(), X.web_store(), X.web_store_len()));
  X.web_buttons(1 << 11); render(2205); X.web_buttons(0); render(4410);
  const rgb = (r, g, b) => ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3);
  const f = new Uint16Array(mem(), X.web_fb(), 240 * 240);
  let pat5 = 0; for (let i = 40 * 240; i < 60 * 240; i++) { const v = ((f[i] >> 8) & 255) | ((f[i] & 255) << 8); if (v === rgb(255, 200, 80)) pat5++; }
  X = new WebAssembly.Instance(new WebAssembly.Module(NEW), {}).exports;
  X.web_boot(); render(Math.round(44100 * 2.6)); // past the start screen render(4410);
  turn(ENC.K1, 33); render(4410);
  const byHand = digits();
  check(carried === byHand, "an older save: preset 1's MORPH 73 carried over");
  check(pat5 > 20, "an older save: the SEQ page shows the pattern it had (PAT5, in the header)");
  check(store1.length === saved.length, "the older save was read as it was (left for the next save to rewrite)");
}
console.log(fails ? `${fails} FAILED` : "ALL PASSED");

function shot(file) {
  const W = 240, fb = new Uint16Array(mem(), X.web_fb(), W * W), raw = Buffer.alloc(W * (1 + W * 3));
  for (let y = 0; y < W; y++) for (let x = 0; x < W; x++) {
    let v = fb[y * W + x]; v = ((v >> 8) & 255) | ((v & 255) << 8);
    const o = y * (1 + W * 3) + 1 + x * 3;
    raw[o] = ((v >> 11) & 31) * 8.23; raw[o + 1] = ((v >> 5) & 63) * 4.05; raw[o + 2] = (v & 31) * 8.23;
  }
  const T = []; for (let n = 0; n < 256; n++) { let c = n; for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1; T[n] = c >>> 0; }
  const crc = (b) => { let c = ~0; for (const x of b) c = T[(c ^ x) & 255] ^ (c >>> 8); return ~c >>> 0; };
  const ch = (t, d) => { const l = Buffer.alloc(4); l.writeUInt32BE(d.length); const td = Buffer.concat([Buffer.from(t), d]); const c = Buffer.alloc(4); c.writeUInt32BE(crc(td)); return Buffer.concat([l, td, c]); };
  const h = Buffer.alloc(13); h.writeUInt32BE(W, 0); h.writeUInt32BE(W, 4); h[8] = 8; h[9] = 2;
  fs.writeFileSync(file, Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), ch("IHDR", h), ch("IDAT", zlib.deflateSync(raw)), ch("IEND", Buffer.alloc(0))]));
}
