// PRISM sequencer patterns test, through the panel:
//  1. on the SEQ page PRESETS picks the pattern, not the preset; stopped, at once
//  2. while it plays, the next pattern waits for the end of the one playing ("PAT2>3" on the screen)
//  3. LENGTH is each pattern's own; step recording goes into the pattern shown
//  4. the patterns survive a power cycle (settings saved, then a new boot)
//   node pattern_test.js firmware.wasm [OUTDIR for screenshots]
const fs = require("fs"), path = require("path"), zlib = require("zlib");
const BIN = fs.readFileSync(process.argv[2]);
const OUT = process.argv[3];
let X = new WebAssembly.Instance(new WebAssembly.Module(BIN), {}).exports;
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
const BTN = { SEL: 3, ENV: 4, LFO: 5, EDIT: 6, HOME: 8, SEQ: 11, PLAY: 12, REC: 13 };
const press = (b) => { X.web_buttons(1 << b); render(2205); X.web_buttons(0); render(2205); };
const tap = (b) => { X.web_buttons(1 << b); render(64); X.web_buttons(0); };
const turn = (e, n) => { // a knob with SEL held (SHIFT): one a detent, however fast
  const knob = e >= 2 && e <= 5;
  if (knob) { X.web_buttons(8); render(441); }
  X.web_encoder(e, n); render(2205);
  if (knob) { X.web_buttons(0); render(441); }
};
let keys = 0;
const key = (note, on) => { const k = note - 53; keys = on ? keys | (1 << k) : keys & ~(1 << k); X.web_keys(keys); };
const hz = (n) => 440 * 2 ** ((n - 69) / 12);
function goertzel(a, f) {
  const w = (2 * Math.PI * f) / SR, c = 2 * Math.cos(w);
  let s1 = 0, s2 = 0;
  for (const x of a) { const s = x + c * s1 - s2; s2 = s1; s1 = s; }
  return Math.sqrt(s1 * s1 + s2 * s2 - c * s1 * s2) / a.length;
}
function pitch(a) {
  let e = 0; for (const v of a) e += v * v;
  if (Math.sqrt(e / a.length) < 0.003) return 0;
  let best = 0, bl = 0;
  for (let n = 36; n <= 96; n++) { const l = goertzel(a, hz(n)); if (l > bl) { bl = l; best = n; } }
  return best;
}
const steps = (n) => { const r = []; for (let i = 0; i < n; i++) r.push(pitch(render(Math.round(SR / 8)).subarray(200, 3500))); return r; };
const rgb = (r, g, b) => ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3);
const engineIsWave = () => { const f = new Uint16Array(mem(), X.web_fb(), 240 * 240); let n = 0; for (let i = 0; i < 40 * 240; i++) { const v = ((f[i] >> 8) & 255) | ((f[i] & 255) << 8); if (v === rgb(90, 200, 255)) n++; } return n > 50; };
function shot(name) {
  if (!OUT) return;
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
  fs.writeFileSync(path.join(OUT, name), Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), ch("IHDR", h), ch("IDAT", zlib.deflateSync(raw)), ch("IEND", Buffer.alloc(0))]));
}
// the factory sound of this preset: SEL held (SHIFT) + SAVE, then SAVE (YES); then the message goes
const factory = () => { X.web_buttons(1 << 3); render(2205); X.web_buttons((1 << 3) | (1 << 9)); render(2205); X.web_buttons(1 << 3); render(2205); X.web_buttons(0); render(2205); X.web_buttons(1 << 9); render(2205); X.web_buttons(0); render(Math.round(44100 * 1.4)); };
const dry = () => { X.web_buttons(4); render(2205); X.web_buttons(0); render(2205); X.web_encoder(2, -4); render(2205); X.web_buttons(1 << 8); render(2205); X.web_buttons(0); render(2205); }; // the effect off
let fails = 0;
const check = (ok, msg) => { console.log((ok ? "ok   " : "FAIL ") + msg); if (!ok) fails++; };
const P1 = [60, 67, 63, 70, 62, 67, 65, 74, 72, 70, 67, 63, 65, 62];
const P2 = [48, 0, 48, 55, 49, 0, 48, 58, 54, 51];
const P3 = [60, 67, 72, 74, 66, 71, 78, 62, 69, 74, 76, 64, 71, 79, 67];

function boot() {
  X.web_boot(); render(Math.round(44100 * 2.6)); // past the start screen
  render(4410);
}
boot();
// a plain sine (preset 1's sound, MORPH 0, cutoff open, no LFO, no matrix, full sustain, a short release)
factory(); dry();
turn(ENC.ALGORITHM, -9); // MIN7 -> UNISON: one note a step
turn(ENC.K1, -127); turn(ENC.K3, 127); turn(ENC.K4, -127);
press(BTN.ENV); turn(ENC.K1, -127); turn(ENC.K3, 127); turn(ENC.K4, -60);
press(BTN.LFO); turn(ENC.K2, -127);
press(BTN.EDIT);
for (let r = 0; r < 8; r++) { turn(ENC.K1, r === 0 ? -7 : 1); turn(ENC.K2, -10); }
press(BTN.HOME);
press(9); press(9); // SAVE, YES: the sine into preset 1, so no warning gets in the way

// 1
press(BTN.SEQ);
turn(ENC.PRESETS, 1); // pattern 2
check(engineIsWave(), "on the SEQ page PRESETS leaves the preset alone (still WAVE)");
tap(BTN.PLAY);
let n = steps(P2.length + 1); // (and the first again: into the next round)
check(n.join(" ") === [...P2, P2[0]].join(" "), `pattern 2 plays: ${n.join(" ")}`);

// 2
X.web_encoder(ENC.PRESETS, 1); // ask for pattern 3 while 2 plays (no pause: the steps stay in line)
const rest = [...steps(3)];
shot("screen-pattern-queued.png");
rest.push(...steps(29));
// pattern 2 to its end, then pattern 3: find the switch
const flat = [...n, ...rest];
let ok = true;
const start = 16; // the steps heard after the turn: pattern 2 finishes, then 3
const at = rest.findIndex((v, i) => rest.slice(i, i + P3.length).join(" ") === P3.join(" "));
const tail2 = rest.slice(0, at);
ok = at > 0 && tail2.every((v, i) => v === P2[P2.length - at + i]);
check(ok, `pattern 3 waits for the end of 2: ${tail2.length} more steps of 2, then 3 (${rest.slice(0, at + 4).join(" ")} ...)`);
tap(BTN.PLAY); render(SR);

// 3: pattern 3 is 4 steps long; pattern 1 stays 14
X.web_encoder(ENC.K2, -15); render(2205); X.web_encoder(ENC.K2, 3); render(2205); // LENGTH: 1, then 4 steps, one a detent
tap(BTN.PLAY);
n = steps(8);
tap(BTN.PLAY); render(SR);
check(n.join(" ") === [...P3.slice(0, 4), ...P3.slice(0, 4)].join(" "), `pattern 3, 4 steps: ${n.join(" ")}`);
turn(ENC.PRESETS, -2); // pattern 1
tap(BTN.PLAY);
n = steps(P1.length);
tap(BTN.PLAY); render(SR);
check(n.join(" ") === P1.join(" "), `pattern 1 kept its 14 steps: ${n.join(" ")}`);
// record 3 notes into pattern 5 (over what it had)
turn(ENC.PRESETS, 4);
press(BTN.REC);
for (const k of [62, 65, 69]) { key(k, 1); render(4410); key(k, 0); render(4410); }
press(BTN.REC);
shot("screen-pattern-5.png");
tap(BTN.PLAY);
n = steps(6);
tap(BTN.PLAY); render(SR);
check(n.join(" ") === "62 65 69 62 65 69", `recorded into pattern 5: ${n.join(" ")}`);
turn(ENC.PRESETS, -4); // pattern 1 untouched
tap(BTN.PLAY);
n = steps(4);
tap(BTN.PLAY); render(SR);
check(n.join(" ") === P1.slice(0, 4).join(" "), `pattern 1 untouched by recording 5: ${n.join(" ")}`);

// 4: wait for the save (2 s after the last change, when silent), then a new boot with the same flash
turn(ENC.PRESETS, 4); // pattern 5 at power-on
render(SR * 4);
const store = X.web_store_len(), saved = Uint8Array.from(new Uint8Array(mem(), X.web_store(), store));
X = new WebAssembly.Instance(new WebAssembly.Module(BIN), {}).exports;
new Uint8Array(mem(), X.web_store(), saved.length).set(saved);
X.web_store_set_len(saved.length);
boot();
press(BTN.SEQ);
tap(BTN.PLAY);
n = steps(6);
tap(BTN.PLAY); render(SR);
check(n.join(" ") === "62 65 69 62 65 69", `after a power cycle: pattern 5, as recorded (${n.join(" ")})`);
turn(ENC.PRESETS, -2); // pattern 3: 4 steps still
tap(BTN.PLAY);
n = steps(8);
tap(BTN.PLAY);
check(n.join(" ") === [...P3.slice(0, 4), ...P3.slice(0, 4)].join(" "), `after a power cycle: pattern 3 still 4 steps (${n.join(" ")})`);
console.log(fails ? `${fails} FAILED` : "ALL PASSED");
