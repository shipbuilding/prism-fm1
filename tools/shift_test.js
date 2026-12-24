// PRISM SHIFT test: SEL held is SHIFT, through the panel
//  1. SEL alone does nothing (the sound, the page, no dialog)
//  2. SEL + SAVE: "LOAD THE FACTORY SOUND"; SEL: no (the edit stays); SEL + SAVE, SAVE: yes (the factory sound)
//  3. SEL + PRESETS on the SEQ page: "COPY PATTERN"; PRESETS picks where to; SAVE: copied, the pattern shown stays
//  4. SEL + REC: "EMPTY PATTERN"; SAVE: every step a rest
//  5. SEL + a knob: fine, one a detent however fast (without SEL a fast turn counts up to 4 a detent)
//  6. still SEL: a rest while recording, NO in the save dialog
//   node shift_test.js firmware.wasm [OUTDIR for screenshots]
const fs = require("fs"), path = require("path"), zlib = require("zlib");
const X = new WebAssembly.Instance(new WebAssembly.Module(fs.readFileSync(process.argv[2])), {}).exports;
const OUT = process.argv[3];
const SR = 44100, mem = () => X.memory.buffer;
X.web_master(1023);
function render(frames) {
  const L = new Float32Array(frames);
  for (let d = 0; d < frames; ) { const n = Math.min(1024, frames - d); X.web_render(n); L.set(new Float32Array(mem(), X.web_out_l(), n), d); d += n; }
  return L;
}
const ENC = { SELECT: 0, ALGORITHM: 1, K1: 2, K2: 3, PRESETS: 6 };
const BTN = { SEL: 3, HOME: 8, SAVE: 9, SEQ: 11, PLAY: 12, REC: 13 };
let held = 0;
const hold = (b, on) => { held = on ? held | (1 << b) : held & ~(1 << b); X.web_buttons(held); render(2205); };
const press = (b) => { hold(b, 1); hold(b, 0); render(2205); };
const start = () => { X.web_buttons(held | (1 << 12)); render(64); X.web_buttons(held); }; // PLAY, a tap: the steps line up from here
const turn = (e, n) => { // a knob with SEL held (SHIFT): one a detent, however fast
  const knob = e >= 2 && e <= 5;
  if (knob) { X.web_buttons(8); render(441); }
  X.web_encoder(e, n); render(8820);
  if (knob) { X.web_buttons(0); render(441); }
};
const rgb = (r, g, b) => ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3);
const px = () => { const f = new Uint16Array(mem(), X.web_fb(), 240 * 240); return (i) => { const v = f[i]; return ((v >> 8) & 255) | ((v & 255) << 8); }; };
const count = (c, y0, y1) => { const p = px(); let n = 0; for (let i = y0 * 240; i < y1 * 240; i++) if (p(i) === c) n++; return n; };
const redDialog = () => count(rgb(255, 70, 60), 64, 146) > 300;   // FACTORY, EMPTY: red
const yellowDialog = () => count(rgb(255, 200, 80), 64, 146) > 300; // SAVE, COPY: yellow
const anyDialog = () => redDialog() || yellowDialog();
const engineName = () => (count(rgb(90, 200, 255), 0, 40) > 50 ? "WAVE" : count(rgb(255, 170, 60), 0, 40) > 50 ? "VA" : "?");
const knob1 = () => { const p = px(), a = []; for (let y = 198; y < 232; y++) for (let x = 0; x < 60; x++) a.push(p(y * 240 + x)); return a.join(","); };
const hz = (n) => 440 * 2 ** ((n - 69) / 12);
function goertzel(a, f) { const w = (2 * Math.PI * f) / SR, c = 2 * Math.cos(w); let s1 = 0, s2 = 0; for (const x of a) { const s = x + c * s1 - s2; s2 = s1; s1 = s; } return Math.sqrt(s1 * s1 + s2 * s2 - c * s1 * s2) / a.length; }
function pitch(a) { let e = 0; for (const v of a) e += v * v; if (Math.sqrt(e / a.length) < 0.003) return 0; let best = 0, bl = 0; for (let n = 36; n <= 96; n++) { const l = goertzel(a, hz(n)); if (l > bl) { bl = l; best = n; } } return best; }
const steps = (n) => { const r = []; for (let i = 0; i < n; i++) r.push(pitch(render(Math.round(SR / 8)).subarray(200, 3500))); return r; };
function shot(name) {
  if (!OUT) return;
  const W = 240, p = px(), raw = Buffer.alloc(W * (1 + W * 3));
  for (let y = 0; y < W; y++) for (let x = 0; x < W; x++) { const v = p(y * W + x), o = y * (1 + W * 3) + 1 + x * 3; raw[o] = ((v >> 11) & 31) * 8.23; raw[o + 1] = ((v >> 5) & 63) * 4.05; raw[o + 2] = (v & 31) * 8.23; }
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
turn(ENC.SELECT, 2); // an edit: WAVE -> VA
// 1
press(BTN.SEL);
check(engineName() === "VA" && !anyDialog(), "SEL alone: nothing happens (the edit stays, no dialog)");
// 2
hold(BTN.SEL, 1); press(BTN.SAVE); hold(BTN.SEL, 0);
shot("screen-shift-factory.png");
check(redDialog(), "SEL + SAVE: the factory dialog");
press(BTN.SEL);
check(!anyDialog() && engineName() === "VA", "SEL: no, the edit stays");
hold(BTN.SEL, 1); press(BTN.SAVE); hold(BTN.SEL, 0);
press(BTN.SAVE);
render(Math.round(SR * 1.4));
check(!anyDialog() && engineName() === "WAVE", "SEL + SAVE, SAVE: the factory sound (WAVE) is back");

// 3: on the SEQ page, pattern 1 copied to 4 (its 14 steps with it)
dry(); turn(ENC.ALGORITHM, -9); // UNISON: one note a step
turn(ENC.K1, -127); // MORPH 0: a sine (pitch reads cleanly)
X.web_buttons(1 << 4); render(2205); X.web_buttons(0); render(2205); // ENV: a short release, so a rest is silent
X.web_encoder(ENC.K1 + 3, -60); render(8820);
press(BTN.SEQ);
hold(BTN.SEL, 1); turn(ENC.PRESETS, 1); hold(BTN.SEL, 0); // to pattern 2 at first
check(yellowDialog(), "SEL + PRESETS on the SEQ page: the copy dialog");
turn(ENC.PRESETS, 2); // where to: 4
shot("screen-shift-copy.png");
press(BTN.SAVE);
render(Math.round(SR * 1.4));
turn(ENC.PRESETS, 3); // pattern 4
start();
let n = steps(16); // 14 steps and round again
press(BTN.PLAY); render(SR);
const P1 = [60, 67, 63, 70, 62, 67, 65, 74, 72, 70, 67, 63, 65, 62];
check(n.join(" ") === [...P1, ...P1.slice(0, 2)].join(" "), `copied: pattern 4 now plays pattern 1 (${n.join(" ")})`);

// 4: empty pattern 4
hold(BTN.SEL, 1); press(BTN.REC); hold(BTN.SEL, 0);
shot("screen-shift-empty.png");
check(redDialog(), "SEL + REC: the empty dialog (not recording)");
press(BTN.SAVE);
render(Math.round(SR * 1.4));
start();
n = steps(8);
press(BTN.PLAY); render(SR);
check(n.every((v) => v === 0), `emptied: pattern 4 is all rests (${n.join(" ")})`);
turn(ENC.PRESETS, -3); // pattern 1 untouched
start();
n = steps(4);
press(BTN.PLAY); render(SR);
check(n.join(" ") === P1.slice(0, 4).join(" "), `pattern 1 untouched (${n.join(" ")})`);

// 5: fine knobs. Two fast turns of 5 detents: without SHIFT they count up to 8x; with SHIFT 1x
press(BTN.HOME);
const fastTurn = () => { X.web_encoder(ENC.K1, 5); render(441); X.web_encoder(ENC.K1, 5); render(8820); };
turn(ENC.K1, -127); render(SR / 5);
fastTurn();
const coarse = knob1();
turn(ENC.K1, -127); render(SR / 5);
hold(BTN.SEL, 1); fastTurn(); hold(BTN.SEL, 0);
const fine = knob1();
turn(ENC.K1, -127); render(SR / 5); turn(ENC.K1, 10); // 10 by hand, slowly
const ten = knob1();
check(fine === ten && coarse !== ten, "SEL + a knob: fine, 5 + 5 = 10 however fast (without SEL more)");

// 6
press(BTN.SEQ);
turn(ENC.PRESETS, 4); // pattern 5
press(BTN.REC);
X.web_keys(1 << 7); render(4410); X.web_keys(0); render(4410);
press(BTN.SEL); // a rest
X.web_keys(1 << 14); render(4410); X.web_keys(0); render(4410);
press(BTN.REC);
start();
n = steps(3);
press(BTN.PLAY); render(SR);
check(n.join(" ") === "60 0 67", `while recording SEL is still a rest (${n.join(" ")})`);
press(BTN.SAVE);
press(BTN.SEL);
check(!anyDialog(), "and NO in the save dialog");
console.log(fails ? `${fails} FAILED` : "ALL PASSED");
