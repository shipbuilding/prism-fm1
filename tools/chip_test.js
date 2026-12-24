// PRISM CHIP engine test, through the panel (a plain patch: UNISON, cutoff open, no LFO, no matrix):
//  1. TRI SAW PULSE TRI&SAW SAW&PUL RING SYNC play at the note's pitch; NOISE has no pitch
//  2. the 8 waves each sound different (their harmonics)
//  3. PULSE: a square has no even harmonics; a narrow pulse has them
//  4. CRUSH: a lower rate and fewer bits put new tones above the note (aliases)
//  5. SYNC: COLOR (the ratio) changes the tone, not the pitch
//  6. CHIPARP: a MAJOR chord as an arpeggio, a note each 1/50 s: C E G C E G
//  7. every wave, COLOR 0 and 127, resonance 0 and 127, low and high notes: no NaN, within full scale, silence after
//   node chip_test.js firmware.wasm [OUTDIR for screenshots]
const fs = require("fs"), path = require("path"), zlib = require("zlib");
const X = new WebAssembly.Instance(new WebAssembly.Module(fs.readFileSync(process.argv[2])), {}).exports;
const OUT = process.argv[3];
const SR = 44100, FULL = 32767 / 65536, mem = () => X.memory.buffer;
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
const ENC = { SELECT: 0, ALGORITHM: 1, K1: 2, K2: 3, K3: 4, K4: 5 };
const BTN = { SEL: 3, ENV: 4, LFO: 5, EDIT: 6, HOME: 8 };
const press = (b) => { X.web_buttons(1 << b); render(2205); X.web_buttons(0); render(2205); };
const turn = (e, n) => { // a knob with SEL held (SHIFT): one a detent, however fast
  const knob = e >= 2 && e <= 5;
  if (knob) { X.web_buttons(8); render(441); }
  X.web_encoder(e, n); render(8820);
  if (knob) { X.web_buttons(0); render(441); }
};
const set = (e, v) => { turn(e, -127); if (v) turn(e, v); };
const hz = (n) => 440 * 2 ** ((n - 69) / 12);
function goertzel(a, f) {
  const w = (2 * Math.PI * f) / SR, c = 2 * Math.cos(w);
  let s1 = 0, s2 = 0;
  for (const x of a) { const s = x + c * s1 - s2; s2 = s1; s1 = s; }
  return Math.sqrt(s1 * s1 + s2 * s2 - c * s1 * s2) / a.length;
}
// how much of the sound's power falls on the harmonics of f (1 = it repeats exactly at f)
function periodic(a, f) {
  let m = 0; for (const v of a) m += v; m /= a.length;
  const b = a.map((v) => v - m);
  let p = 0; for (let h = 1; h * f < SR / 2 - 200; h++) p += 2 * goertzel(b, h * f) ** 2;
  const tot = b.reduce((s, v) => s + v * v, 0) / b.length;
  return p / tot;
}
const rms = (a) => Math.sqrt(a.reduce((s, v) => s + v * v, 0) / a.length);
function play(note, secs) { X.web_keys(1 << (note - 53)); render(SR / 10); const a = render(Math.round(SR * secs)); X.web_keys(0); render(SR / 2); return a; }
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

X.web_boot(); render(Math.round(44100 * 2.6)); // past the start screen
render(4410);
factory(); dry();
turn(ENC.ALGORITHM, -9); // UNISON
set(ENC.K3, 127); set(ENC.K4, 0); // cutoff open, no resonance
press(BTN.ENV); set(ENC.K1, 0); set(ENC.K3, 127); // attack 0, full sustain
press(BTN.LFO); set(ENC.K2, 0); // no LFO on its target
press(BTN.EDIT);
turn(ENC.K1, -3);
for (let r = 0; r < 4; r++) { if (r) turn(ENC.K1, 1); set(ENC.K2, 0); } // the matrix off
press(BTN.HOME);
turn(ENC.SELECT, 5); // WAVE -> CHIP
const WAVES = ["TRI", "SAW", "PULSE", "NOISE", "TRI&SAW", "SAW&PUL", "RING", "SYNC"];
const wave = (m) => { turn(ENC.K1, -8); if (m) turn(ENC.K1, m); }; // a wave a detent
const harmonics = (a) => [1, 2, 3, 4, 5, 6, 7, 8].map((h) => goertzel(a, 440 * h));

// 1 + 2
const prof = {};
for (let m = 0; m < 8; m++) {
  wave(m);
  set(ENC.K2, m === 6 || m === 7 ? 40 : 0); // RING / SYNC: a partner off the note's pitch
  if (m === 6) shot("screen-chip-ring.png");
  const a = play(69, 0.5);
  const h = harmonics(a), r = rms(a);
  prof[WAVES[m]] = h.map((v) => v / (h[0] + 1e-9));
  if (m === 3) {
    let best = 0; for (let n = 40; n < 100; n++) best = Math.max(best, goertzel(a, hz(n)));
    check(best < r * 0.15, `NOISE: no pitch (strongest note ${best.toFixed(4)} against rms ${r.toFixed(3)})`);
  } else {
    if (m === 6) { // RING: the note times the partner (1.9375x at COLOR 40): the sum and the difference, not the note
      const fp = 440 * (256 + 40 * 6) / 256, side = goertzel(a, fp - 440) + goertzel(a, fp + 440), car = goertzel(a, 440);
      check(side > car * 3 && r > 0.05, `RING: the sum and difference tones (${(fp - 440).toFixed(1)} / ${(fp + 440).toFixed(1)} Hz: ${side.toFixed(4)}) over the note (${car.toFixed(4)})`);
    } else {
      const p = periodic(a, 440);
      check(p > 0.9, `${WAVES[m]}: repeats at A4 (${(p * 100).toFixed(0)}% of its power on A4's harmonics), rms ${r.toFixed(3)}`);
    }
  }
}
const names = Object.keys(prof).filter((k) => k !== "NOISE");
let same = [];
for (let i = 0; i < names.length; i++) for (let j = i + 1; j < names.length; j++) {
  const d = prof[names[i]].reduce((s, v, k) => s + Math.abs(v - prof[names[j]][k]), 0);
  if (d < 0.15) same.push(`${names[i]}~${names[j]}`);
}
check(same.length === 0, `each wave has its own harmonics${same.length ? " (alike: " + same.join(", ") + ")" : ""}`);

// 3
wave(2);
set(ENC.K2, 0);
const sq = harmonics(play(69, 0.5));
set(ENC.K2, 100);
const nar = harmonics(play(69, 0.5));
check(sq[1] / sq[0] < 0.05 && nar[1] / nar[0] > 0.3, `PULSE: square, 2nd harmonic ${(sq[1] / sq[0]).toFixed(3)}; narrow, ${(nar[1] / nar[0]).toFixed(3)}`);

// 4
wave(1);
set(ENC.K2, 0);
const clean = play(69, 0.5);
set(ENC.K2, 127);
shot("screen-chip-crush.png");
const crushed = play(69, 0.5);
const alias = (a) => goertzel(a, SR / 8 - 440) + goertzel(a, SR / 8 + 440); // the 8x hold's images
check(alias(crushed) > alias(clean) * 5, `CRUSH: aliases at fs/8 +- the note (${alias(clean).toFixed(5)} -> ${alias(crushed).toFixed(5)})`);

// 5
wave(7);
set(ENC.K2, 0);
const s0 = play(69, 0.5);
set(ENC.K2, 80);
const s1 = play(69, 0.5);
const pitchOf = (a) => { let b = 0, bl = 0; for (let n = 40; n < 100; n++) { const l = goertzel(a, hz(n)); if (l > bl) { bl = l; b = n; } } return b; };
const h0 = harmonics(s0).map((v, i, x) => v / x[0]), h1 = harmonics(s1).map((v, i, x) => v / x[0]);
const dh = h0.reduce((s, v, k) => s + Math.abs(v - h1[k]), 0);
check(periodic(s0, 440) > 0.9 && periodic(s1, 440) > 0.9 && dh > 0.3, `SYNC: the tone moves with RATIO (${dh.toFixed(2)}), it still repeats at A4 (${(periodic(s1, 440) * 100).toFixed(0)}%)`);

// 6: CHIPARP, MAJOR, C4
turn(ENC.SELECT, 1); // CHIPARP
wave(2); set(ENC.K2, 0);
turn(ENC.ALGORITHM, 4); // UNISON -> MAJOR
X.web_keys(1 << 7);
const arp = render(Math.round(SR * 0.4));
X.web_keys(0); render(SR / 2);
const seq = [];
for (let i = 0; i + 882 <= arp.length; i += 882) {
  const a = arp.subarray(i + 220, i + 662);
  const lv = [60, 64, 67].map((n) => goertzel(a, hz(n)));
  seq.push([60, 64, 67][lv.indexOf(Math.max(...lv))]);
}
// in order, a note each 1/50 s: every next one up the chord (C E G C ...), wherever it started
const steps = seq.slice(1).map((n, i) => [60, 64, 67].indexOf(n) - [60, 64, 67].indexOf(seq[i]));
check(steps.every((d) => d === 1 || d === -2), `CHIPARP: C E G in turn, a note each 20 ms (${seq.slice(0, 12).join(" ")})`);
shot("screen-chiparp.png");
turn(ENC.ALGORITHM, -4);
turn(ENC.SELECT, -1); // CHIP

// 7
let bad = 0, worst = 0, n = 0;
for (let m = 0; m < 8; m++) {
  wave(m);
  for (const c of [0, 127]) {
    set(ENC.K2, c);
    for (const res of [0, 127]) {
      X.web_midi_in(0xb0, 71, res); render(441);
      for (const note of [24, 60, 100]) {
        X.web_midi_in(0x90, note, 127);
        const a = render(SR / 5);
        X.web_midi_in(0x80, note, 0);
        render(SR);
        const tail = render(2048);
        n++;
        for (const v of a) { if (!Number.isFinite(v)) bad++; worst = Math.max(worst, Math.abs(v)); }
        if (tail.some((v) => Math.abs(v) > 0.0005)) bad++;
      }
    }
  }
}
check(bad === 0 && worst <= FULL * 1.0001, `${n} cases (8 waves x COLOR 0/127 x resonance 0/127 x 3 notes): no NaN, silence after, peak ${(20 * Math.log10(worst / FULL)).toFixed(1)} dBFS`);
console.log(fails ? `${fails} FAILED` : "ALL PASSED");
