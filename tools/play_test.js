// PRISM play test: POLY (4 voices, own envelopes, stealing), the arpeggiator, the sequencer (internal clock,
// step recording, transposing, external MIDI clock) and the scope following the LFO. Driven through the panel.
//   node play_test.js firmware.wasm [OUTDIR for screenshots]
const fs = require("fs"), path = require("path"), zlib = require("zlib");
const X = new WebAssembly.Instance(new WebAssembly.Module(fs.readFileSync(process.argv[2])), {}).exports;
const OUT = process.argv[3];
const SR = 44100, mem = () => X.memory.buffer;
X.web_master(1023);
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
const BTN = { SEL: 3, ENV: 4, LFO: 5, EDIT: 6, GLO: 7, HOME: 8, ARP: 10, SEQ: 11, PLAY: 12, REC: 13 };
const press = (b) => { X.web_buttons(1 << b); render(2205); X.web_buttons(0); render(2205); };
const turn = (e, n) => { // a knob with SEL held (SHIFT): one a detent, however fast
  const knob = e >= 2 && e <= 5;
  if (knob) { X.web_buttons(8); render(441); }
  X.web_encoder(e, n); render(2205);
  if (knob) { X.web_buttons(0); render(441); }
};
let keys = 0;
const key = (note, on) => { const k = note - 53; keys = on ? keys | (1 << k) : keys & ~(1 << k); X.web_keys(keys); };
const hz = (n) => 440 * 2 ** ((n - 69) / 12);
function goertzel(a, f) { // the level of one frequency
  const w = (2 * Math.PI * f) / SR, c = 2 * Math.cos(w);
  let s1 = 0, s2 = 0;
  for (const x of a) { const s = x + c * s1 - s2; s2 = s1; s1 = s; }
  return Math.sqrt(s1 * s1 + s2 * s2 - c * s1 * s2) / a.length;
}
function pitch(a) { // the strongest note 36..96 of a sine, or 0 when it's quiet
  let e = 0; for (const v of a) e += v * v;
  if (Math.sqrt(e / a.length) < 0.003) return 0;
  let best = 0, bl = 0;
  for (let n = 36; n <= 96; n++) { const l = goertzel(a, hz(n)); if (l > bl) { bl = l; best = n; } }
  return best;
}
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
const fbSnap = () => Uint16Array.from(new Uint16Array(mem(), X.web_fb(), 240 * 240).subarray(64 * 240, 146 * 240));
// the factory sound of this preset: SEL held (SHIFT) + SAVE, then SAVE (YES); then the message goes
const factory = () => { X.web_buttons(1 << 3); render(2205); X.web_buttons((1 << 3) | (1 << 9)); render(2205); X.web_buttons(1 << 3); render(2205); X.web_buttons(0); render(2205); X.web_buttons(1 << 9); render(2205); X.web_buttons(0); render(Math.round(44100 * 1.4)); };
const dry = () => { X.web_buttons(4); render(2205); X.web_buttons(0); render(2205); X.web_encoder(2, -4); render(2205); X.web_buttons(1 << 8); render(2205); X.web_buttons(0); render(2205); }; // the effect off
let fails = 0;
const check = (ok, msg) => { console.log((ok ? "ok   " : "FAIL ") + msg); if (!ok) fails++; };

X.web_boot(); render(Math.round(44100 * 2.6)); // past the start screen
render(4410);
// a plain sine: preset 1's factory sound, MORPH 0, cutoff open, no resonance, no LFO, no matrix, sustain full
factory(); dry();
turn(ENC.K1, -127); turn(ENC.K3, 127); turn(ENC.K4, -127);
press(BTN.ENV); turn(ENC.K1, -127); turn(ENC.K3, 127); turn(ENC.K4, -60); // attack 0, sustain 127, release ~quick
press(BTN.LFO); turn(ENC.K2, -127);
press(BTN.EDIT);
for (let r = 0; r < 8; r++) { turn(ENC.K1, r === 0 ? -7 : 1); turn(ENC.K2, -10); }
press(BTN.HOME);

// ---- 1. POLY: ALGORITHM to the end of the list
turn(ENC.ALGORITHM, 16 - 9); // MIN7 (9) -> POLY (16)
shot("screen-poly.png");
key(60, 1); render(SR / 10); key(64, 1); render(SR / 10); key(67, 1); render(SR / 4);
let a = render(SR / 2);
const lv = (a, n) => goertzel(a, hz(n));
const c1 = lv(a, 60), e1 = lv(a, 64), g1 = lv(a, 67), d1 = lv(a, 62);
check(c1 > 0.01 && e1 > 0.01 && g1 > 0.01 && d1 < c1 / 20, `POLY: C4 E4 G4 held, all three sound (${c1.toFixed(3)} ${e1.toFixed(3)} ${g1.toFixed(3)}; D4 ${d1.toFixed(4)})`);
key(64, 0); render(SR / 2);
a = render(SR / 2);
check(lv(a, 64) < e1 / 30 && lv(a, 60) > c1 * 0.8 && lv(a, 67) > g1 * 0.8, `POLY: E4 let go fades on its own, C4 and G4 hold (${lv(a, 64).toFixed(4)} / ${lv(a, 60).toFixed(3)} ${lv(a, 67).toFixed(3)})`);
key(64, 1); render(SR / 10); key(71, 1); render(SR / 10); key(74, 1); render(SR / 2); // 5 held: the oldest (C4) goes
a = render(SR / 2);
check(lv(a, 60) < c1 / 30 && lv(a, 74) > 0.01 && lv(a, 71) > 0.01, `POLY: a 5th note takes the oldest voice (C4 ${lv(a, 60).toFixed(4)}, D5 ${lv(a, 74).toFixed(3)})`);
for (const n of [60, 64, 67, 71, 74]) key(n, 0);
render(SR);
check(Math.max(...render(4410).map(Math.abs)) < 0.001, "POLY: silence after all keys are let go");
turn(ENC.ALGORITHM, -16); // POLY -> UNISON: MONO again

// ---- 2. the arpeggiator: ARP on, UP 1/16 at 120 BPM (8 steps a second), C4 and G4 held
press(BTN.ARP);
shot("screen-arp.png");
key(60, 1); key(67, 1);
let notes = [];
for (let i = 0; i < 16; i++) notes.push(pitch(render(Math.round(SR / 8)).subarray(1000, 4000)));
key(60, 0); key(67, 0);
render(SR);
const alt = notes.slice(1).every((n, i) => (n === 60 || n === 67) && n !== notes[i]);
check(alt, `ARP UP 1/16: C4 G4 alternate, one a 16th (${notes.join(" ")})`);
// 2 octaves, UPDN
press(BTN.ARP); // (on its own page: off)
press(BTN.ARP); // on again
turn(ENC.K1, 2); // MODE: UP -> DOWN -> UPDN, one a detent
turn(ENC.K3, 1); // OCTAVE: 2
key(60, 1); key(64, 1);
notes = [];
for (let i = 0; i < 12; i++) notes.push(pitch(render(Math.round(SR / 8)).subarray(1000, 4000)));
key(60, 0); key(64, 0);
render(SR);
check(notes.slice(0, 7).join(" ") === "60 64 72 76 72 64 60", `ARP UPDN 2 octaves: ${notes.join(" ")}`);
// in POLY the steps overlap: each on its own voice
turn(ENC.ALGORITHM, 16);
key(60, 1); key(67, 1);
render(SR / 2);
const ov = render(SR / 2);
key(60, 0); key(67, 0);
check(lv(ov, 60) > 0.003 && lv(ov, 67) > 0.003, `ARP in POLY: the notes overlap (C4 ${lv(ov, 60).toFixed(3)}, G4 ${lv(ov, 67).toFixed(3)})`);
turn(ENC.ALGORITHM, -16);
press(BTN.ARP); // off
render(SR);

// ---- 3. the sequencer: the factory pattern at 120 BPM, a step a 16th
const PAT = [60, 67, 63, 70, 62, 67, 65, 74, 72, 70, 67, 63, 65, 62];
press(BTN.SEQ);
X.web_buttons(1 << BTN.PLAY); render(64); X.web_buttons(0);
notes = [];
for (let i = 0; i < PAT.length; i++) notes.push(pitch(render(Math.round(SR / 8)).subarray(200, 3500)));
shot("screen-seq.png");
check(notes.join(" ") === PAT.join(" "), `SEQ plays the pattern: ${notes.join(" ")}`);
key(62, 1); render(SR / 4); // transpose +2 (D4), latched after letting go
key(62, 0);
const tr = [];
for (let i = 0; i < 32; i++) tr.push(pitch(render(Math.round(SR / 8)).subarray(200, 3500)));
const nz = tr.filter((n) => n);
check(nz.length > 10 && nz.every((n) => PAT.includes(n - 2)), `SEQ transposed +2 by D4: ${tr.slice(16).join(" ")}`);
press(BTN.PLAY); // stop
render(SR);
check(Math.max(...render(4410).map(Math.abs)) < 0.001, "SEQ stopped: silence");

// ---- 4. step recording: REC, C4 E4 G4, SEL (a rest), REC: 4 steps; then it plays them
press(BTN.REC);
for (const n of [60, 64, 67]) { key(n, 1); render(4410); key(n, 0); render(4410); }
press(BTN.SEL);
shot("screen-rec.png");
press(BTN.REC);
X.web_buttons(1 << BTN.PLAY); render(64); X.web_buttons(0);
notes = [];
for (let i = 0; i < 8; i++) notes.push(pitch(render(Math.round(SR / 8)).subarray(200, 3500)));
press(BTN.PLAY);
render(SR);
check(notes.join(" ") === "60 64 67 0 60 64 67 0", `REC: 4 steps recorded and played: ${notes.join(" ")}`);

// ---- 5. external clock: SYNC EXT, 24 ticks a beat at 150 BPM from MIDI, START: a step every 6 ticks
press(BTN.GLO); press(BTN.GLO);
turn(ENC.K2, 1); // SYNC: EXT
press(BTN.SEQ);
render(4410);
const tickFrames = (SR * 60) / 150 / 24;
let ticks = [], acc = 0;
X.web_midi_in(0xfa, 0, 0);
const ext = [];
for (let t = 0; t < 24 * 4; t++) {
  X.web_midi_in(0xf8, 0, 0);
  acc += tickFrames;
  const n = Math.round(acc); ext.push(render(n)); acc -= n;
}
X.web_midi_in(0xfc, 0, 0);
render(SR);
const all = Float32Array.from(ext.flatMap((b) => Array.from(b)));
const stepLen = tickFrames * 6, en = [];
for (let i = 0; i < 16; i++) en.push(pitch(all.subarray(Math.round(i * stepLen + 400), Math.round(i * stepLen + 2800))));
check(en.join(" ") === "60 64 67 0 60 64 67 0 60 64 67 0 60 64 67 0", `SEQ on MIDI clock (150 BPM): ${en.join(" ")}`);
press(BTN.GLO); press(BTN.GLO); turn(ENC.K2, -1); // SYNC: INT

// ---- 6. the scope follows the LFO on MORPH
factory(); dry(); // the factory sound: LFO -> MORPH depth 30
press(BTN.ENV); press(BTN.HOME); // (HOME twice is the filter's page)
key(60, 1); render(SR * 3); // (at rest the engine's icon is there) the envelope at its sustain
const s1 = fbSnap(); shot("screen-scope-a.png");
render(Math.round(SR * 0.7));
const s2 = fbSnap(); shot("screen-scope-b.png");
key(60, 0);
let diff = 0; for (let i = 0; i < s1.length; i++) if (s1[i] !== s2[i]) diff++;
check(diff > 200, `the scope moves with the LFO (${diff} pixels changed in 0.7 s)`);
console.log(fails ? `${fails} FAILED` : "ALL PASSED");
