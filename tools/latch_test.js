// PRISM arpeggiator LATCH test, through the panel (a plain sine, UNISON, ARP UP 1/16 at 120 BPM: 8 steps a second)
//  1. SEL + ARP: LATCH on (the arpeggiator too), "LATCH" top right
//  2. C4 + G4, let go: the arpeggio goes on
//  3. after letting go of all, E4 alone: a new chord, only E4
//  4. E4 held, A4 added: both, latched when let go
//  5. SEL + ARP again: LATCH off; nothing held, the arpeggio stops; held keys only
//  6. ARP off clears what was latched; ARP on again (LATCH on again): nothing plays until a key
//  7. LATCH survives a power cycle
//   node latch_test.js firmware.wasm [OUTDIR for screenshots]
const fs = require("fs"), path = require("path"), zlib = require("zlib");
const BIN = fs.readFileSync(process.argv[2]);
let X = new WebAssembly.Instance(new WebAssembly.Module(BIN), {}).exports;
const OUT = process.argv[3];
const SR = 44100, mem = () => X.memory.buffer;
function render(frames) {
  const L = new Float32Array(frames);
  for (let d = 0; d < frames; ) { const n = Math.min(1024, frames - d); X.web_render(n); L.set(new Float32Array(mem(), X.web_out_l(), n), d); d += n; }
  return L;
}
const ENC = { ALGORITHM: 1, K1: 2, K2: 3, K3: 4, K4: 5 };
const BTN = { SEL: 3, ENV: 4, LFO: 5, EDIT: 6, HOME: 8, SAVE: 9, ARP: 10 };
let held = 0, keys = 0;
const hold = (b, on) => { held = on ? held | (1 << b) : held & ~(1 << b); X.web_buttons(held); render(2205); };
const press = (b) => { hold(b, 1); hold(b, 0); render(2205); };
const turn = (e, n) => { X.web_encoder(e, n); render(8820); };
const set = (e, v) => { turn(e, -127); if (v) turn(e, v); };
const key = (note, on) => { const k = note - 53; keys = on ? keys | (1 << k) : keys & ~(1 << k); X.web_keys(keys); };
const hz = (n) => 440 * 2 ** ((n - 69) / 12);
function goertzel(a, f) { const w = (2 * Math.PI * f) / SR, c = 2 * Math.cos(w); let s1 = 0, s2 = 0; for (const x of a) { const s = x + c * s1 - s2; s2 = s1; s1 = s; } return Math.sqrt(s1 * s1 + s2 * s2 - c * s1 * s2) / a.length; }
function pitch(a) { let e = 0; for (const v of a) e += v * v; if (Math.sqrt(e / a.length) < 0.003) return 0; let best = 0, bl = 0; for (let n = 36; n <= 96; n++) { const l = goertzel(a, hz(n)); if (l > bl) { bl = l; best = n; } } return best; }
const notes = (n) => { const r = []; for (let i = 0; i < n; i++) r.push(pitch(render(Math.round(SR / 8)).subarray(1000, 4000))); return r; };
const uniq = (a) => [...new Set(a.filter((v) => v))].sort((x, y) => x - y).join(" ");
const rgb = (r, g, b) => ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3);
const topRight = () => { const f = new Uint16Array(mem(), X.web_fb(), 240 * 240); let n = 0; for (let y = 2; y < 18; y++) for (let x = 180; x < 240; x++) { const v = ((f[y * 240 + x] >> 8) & 255) | ((f[y * 240 + x] & 255) << 8); if (v === rgb(130, 255, 140)) n++; } return n; };
function shot(name) {
  if (!OUT) return;
  const W = 240, fb = new Uint16Array(mem(), X.web_fb(), W * W), raw = Buffer.alloc(W * (1 + W * 3));
  for (let y = 0; y < W; y++) for (let x = 0; x < W; x++) { let v = fb[y * W + x]; v = ((v >> 8) & 255) | ((v & 255) << 8); const o = y * (1 + W * 3) + 1 + x * 3; raw[o] = ((v >> 11) & 31) * 8.23; raw[o + 1] = ((v >> 5) & 63) * 4.05; raw[o + 2] = (v & 31) * 8.23; }
  const T = []; for (let n = 0; n < 256; n++) { let c = n; for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1; T[n] = c >>> 0; }
  const crc = (b) => { let c = ~0; for (const x of b) c = T[(c ^ x) & 255] ^ (c >>> 8); return ~c >>> 0; };
  const ch = (t, d) => { const l = Buffer.alloc(4); l.writeUInt32BE(d.length); const td = Buffer.concat([Buffer.from(t), d]); const c = Buffer.alloc(4); c.writeUInt32BE(crc(td)); return Buffer.concat([l, td, c]); };
  const h = Buffer.alloc(13); h.writeUInt32BE(W, 0); h.writeUInt32BE(W, 4); h[8] = 8; h[9] = 2;
  fs.writeFileSync(path.join(OUT, name), Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), ch("IHDR", h), ch("IDAT", zlib.deflateSync(raw)), ch("IEND", Buffer.alloc(0))]));
}
const dry = () => { X.web_buttons(4); render(2205); X.web_buttons(0); render(2205); X.web_encoder(2, -4); render(2205); X.web_buttons(1 << 8); render(2205); X.web_buttons(0); render(2205); }; // the effect off
let fails = 0;
const check = (ok, msg) => { console.log((ok ? "ok   " : "FAIL ") + msg); if (!ok) fails++; };

X.web_boot(); render(Math.round(44100 * 2.6)); // past the start screen
render(4410);
// a plain sine
dry(); turn(ENC.ALGORITHM, -9);
set(ENC.K1, 0); set(ENC.K3, 127); set(ENC.K4, 0);
press(BTN.ENV); set(ENC.K1, 0); set(ENC.K3, 127); set(ENC.K4, 40);
press(BTN.LFO); set(ENC.K2, 0);
press(BTN.EDIT); turn(ENC.K1, -3); for (let r = 0; r < 4; r++) { if (r) turn(ENC.K1, 1); set(ENC.K2, 0); }
press(BTN.HOME);

// 1
const arpOnly = topRight();
hold(BTN.SEL, 1); press(BTN.ARP); hold(BTN.SEL, 0);
const latchLabel = topRight();
shot("screen-latch.png");
check(latchLabel > 0 && latchLabel > arpOnly, `SEL + ARP: LATCH on (top right ${latchLabel} px)`);
// 2
key(60, 1); key(67, 1); render(SR / 2); key(60, 0); key(67, 0);
let n = notes(16);
check(uniq(n) === "60 67" && n.filter((v) => v).length >= 15, `C4 + G4 let go: the arpeggio goes on (${n.join(" ")})`);
// 3
key(64, 1); render(SR / 4);
n = notes(8);
check(uniq(n) === "64", `a new chord after letting go: E4 alone (${n.join(" ")})`);
// 4
key(69, 1); render(SR / 4); key(64, 0); key(69, 0);
n = notes(16);
check(uniq(n) === "64 69", `E4 held, A4 added: both, and they stay when let go (${n.join(" ")})`);
// 5
hold(BTN.SEL, 1); press(BTN.ARP); hold(BTN.SEL, 0);
render(SR / 2);
n = notes(8);
check(n.every((v) => v === 0) && topRight() < latchLabel, `SEL + ARP: LATCH off, nothing held, the arpeggio stops (${n.join(" ")})`);
key(60, 1); key(64, 1); render(SR / 4);
n = notes(8);
key(60, 0); key(64, 0); render(SR / 2);
const after = notes(4);
check(uniq(n) === "60 64" && after.every((v) => v === 0), `without LATCH: only while held (${n.join(" ")} / let go: ${after.join(" ")})`);
// 6
hold(BTN.SEL, 1); press(BTN.ARP); hold(BTN.SEL, 0); // LATCH on
key(62, 1); render(SR / 4); key(62, 0);
render(SR / 2);
press(BTN.ARP); // (on the ARP page: off)
render(SR / 2);
const off = notes(4);
press(BTN.ARP); // on again: LATCH is still on, but nothing is latched
render(SR / 2);
const empty = notes(4);
check(off.every((v) => v === 0) && empty.every((v) => v === 0) && topRight() >= latchLabel - 2, `ARP off lets the latched notes go; on again: LATCH still on, silent until a key (${off.join(" ")} / ${empty.join(" ")})`);
// 7
render(SR * 3); // the save (2 s after the last change, silent)
const saved = Uint8Array.from(new Uint8Array(mem(), X.web_store(), X.web_store_len()));
X = new WebAssembly.Instance(new WebAssembly.Module(BIN), {}).exports;
new Uint8Array(mem(), X.web_store(), saved.length).set(saved);
X.web_store_set_len(saved.length);
X.web_boot(); render(Math.round(44100 * 2.6)); // past the start screen render(4410);
check(topRight() >= latchLabel - 2, "after a power cycle: LATCH (and ARP) still on");
console.log(fails ? `${fails} FAILED` : "ALL PASSED");
