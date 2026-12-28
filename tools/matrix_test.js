// PRISM modulation matrix test, through the panel as a player would set it up:
//  1. MODWH -> PITCH +63: the pitch rises by 11.8 semitones at full mod wheel
//  2. MODWH -> AMP -127: full mod wheel silences the sound
//  3. MODWH -> CUTOFF: full mod wheel makes a dark saw bright
//  4. ENV -> TIMBRE on WAVE: the wavetable moves while the envelope decays
//  5. every source x destination, both signs, every engine: no NaN, nothing past full scale, silence after release
//   node matrix_test.js firmware.wasm [screen.png]
const fs = require("fs");
const X = new WebAssembly.Instance(new WebAssembly.Module(fs.readFileSync(process.argv[2])), {}).exports;
const SR = 44100, FULL = 32767 / 65536;
const mem = () => X.memory.buffer;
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
const BTN = { SEL: 3, ENV: 4, LFO: 5, EDIT: 6, GLO: 7, HOME: 8 };
// 50 ms after each press and turn, as a hand would: the emulator runs loop() once a millisecond as frames are needed
const press = (b) => { X.web_buttons(1 << b); render(2205); X.web_buttons(0); render(2205); };
const turn = (e, n) => { X.web_encoder(e, n); render(2205); };
const modwh = (v) => { X.web_midi_in(0xb0, 1, v); render(441); };
const on = (n) => X.web_midi_in(0x90, n, 127), off = (n) => X.web_midi_in(0x80, n, 0);
const rms = (a) => Math.sqrt(a.reduce((s, v) => s + v * v, 0) / a.length);
const hf = (a) => { let s = 0; for (let i = 1; i < a.length; i++) s += (a[i] - a[i - 1]) ** 2; return Math.sqrt(s / a.length); };
function freq(a) {
  const z = [];
  for (let i = 1; i < a.length; i++) if (a[i - 1] < 0 && a[i] >= 0) z.push(i - a[i] / (a[i] - a[i - 1]));
  return ((z.length - 1) * SR) / (z[z.length - 1] - z[0]);
}
// the factory sound of this preset: SEL held (SHIFT) + SAVE, then SAVE (YES); then the message goes
const factory = () => { X.web_buttons(1 << 3); render(2205); X.web_buttons((1 << 3) | (1 << 9)); render(2205); X.web_buttons(1 << 3); render(2205); X.web_buttons(0); render(2205); X.web_buttons(1 << 9); render(2205); X.web_buttons(0); render(Math.round(44100 * 1.4)); };
const dry = () => { X.web_buttons(4); render(2205); X.web_buttons(0); render(2205); X.web_encoder(2, -4); render(2205); X.web_buttons(1 << 8); render(2205); X.web_buttons(0); render(2205); }; // the effect off
let fails = 0;
const check = (ok, msg) => { console.log((ok ? "ok   " : "FAIL ") + msg); if (!ok) fails++; };

X.web_boot(); render(Math.round(44100 * 2.6)); // past the start screen
render(4410);
// a plain sine: preset 1's factory sound, UNISON, MORPH 0, cutoff open, no resonance, no LFO
factory(); dry();
turn(ENC.ALGORITHM, -9); // MIN7 -> UNISON
turn(ENC.K1, -127); turn(ENC.K3, 127); turn(ENC.K4, -127);
press(BTN.LFO); turn(ENC.K2, -127);
// the matrix page: route 1 MODWH -> PITCH +63, routes 2 and 3 off
press(BTN.EDIT);
turn(ENC.K1, -7); turn(ENC.K2, -10); turn(ENC.K2, 7); turn(ENC.K3, -13); // MODWH
turn(ENC.K3, 4); // TIMBRE (0) -> PITCH (4)
turn(ENC.K4, 254); // amount +127
for (let r = 1; r < 8; r++) { turn(ENC.K1, 1); turn(ENC.K2, -10); } // the others off
turn(ENC.K1, -7); // back to route 1, for the screenshot
if (process.argv[3]) shot(process.argv[3]);

// 1. pitch
modwh(0); on(69); render(SR / 2);
const f0 = freq(render(SR));
modwh(127); render(SR / 4);
const f1 = freq(render(SR));
off(69); modwh(0); render(SR * 2);
const want = 440 * 2 ** (((32766 * 127) >> 7) * 12 / 128 / 256 / 12);
check(Math.abs(f0 - 440) < 0.5, `MODWH->PITCH, wheel 0: ${f0.toFixed(2)} Hz (440)`);
check(Math.abs(1200 * Math.log2(f1 / want)) < 5, `MODWH->PITCH, wheel 127: ${f1.toFixed(2)} Hz (${want.toFixed(2)}, +11.9 semitones)`);

// 2. amp: route 1 -> AMP, amount -127
turn(ENC.K3, 2); // PITCH (4) -> AMP (5)
turn(ENC.K4, -254); // -127
on(69); render(SR / 2);
const a0 = rms(render(SR / 2));
modwh(127); render(SR / 10);
const a1 = rms(render(SR / 2));
off(69); modwh(0); render(SR * 2);
check(a0 > 0.01 && a1 < a0 / 100, `MODWH->AMP -127: rms ${a0.toFixed(4)} -> ${a1.toFixed(6)}`);

// 3. cutoff on a dark saw: VA, cutoff 20, route 1 MODWH -> CUTOFF +63
turn(ENC.K3, -4); // AMP -> CUTOFF
turn(ENC.K4, 254);
turn(ENC.SELECT, 2); // WAVE -> VA
press(BTN.HOME); turn(ENC.K3, -107); // cutoff 20
on(45); render(SR / 2);
const h0 = hf(render(SR / 2)) / rms(render(SR / 2));
modwh(127); render(SR / 10);
const h1 = hf(render(SR / 2)) / rms(render(SR / 2));
off(45); modwh(0); render(SR * 2);
check(h1 > h0 * 3, `MODWH->CUTOFF: brightness ${h0.toFixed(3)} -> ${h1.toFixed(3)}`);

// 4. ENV -> TIMBRE on WAVE: preset 1's own route 1 (ENV -> MORPH +40), its sound as it decays
factory(); dry(); // the factory sound again
press(BTN.LFO); turn(ENC.K2, -127); press(BTN.HOME); // but the LFO, on MORPH too
press(BTN.ENV); turn(ENC.K1, -127); turn(ENC.K3, -20); press(BTN.HOME); // and an envelope that falls
on(60);
const early = render(SR / 20); render(SR / 2); const late = render(SR / 20);
off(60); render(SR * 3);
const be = hf(early) / rms(early), bl = hf(late) / rms(late);
check(Math.abs(be - bl) / bl > 0.1, `ENV->MORPH: the timbre moves as the envelope falls (${be.toFixed(3)} -> ${bl.toFixed(3)})`);

// 5. every route on every engine
press(BTN.EDIT);
turn(ENC.K1, -7); turn(ENC.K2, -10); turn(ENC.K3, -13); // route 1: OFF -> TIMBRE
let bad = 0, worst = 0, n = 0;
for (let e = 0; e < 8; e++) {
  for (let s = 1; s < 9; s++) {
    for (let d = 0; d < 13; d++) {
      for (const amt of [127, 0]) {
        turn(ENC.K2, -10); turn(ENC.K2, s);
        turn(ENC.K3, -13); turn(ENC.K3, d);
        turn(ENC.K4, amt ? 254 : -254);
        modwh(127); X.web_midi_in(0xd0, 127, 0);
        on(48 + ((s * 7 + d) % 36));
        const a = render(4410);
        off(48 + ((s * 7 + d) % 36)); modwh(0); X.web_midi_in(0xd0, 0, 0);
        render(SR * 3);
        const tail = render(1024);
        n++;
        for (const v of a) { if (!Number.isFinite(v)) bad++; worst = Math.max(worst, Math.abs(v)); }
        if (tail.some((v) => Math.abs(v) > 0.0005)) bad++;
      }
    }
  }
  turn(ENC.SELECT, 1);
}
check(bad === 0 && worst <= FULL * 1.0001, `${n} routes (8 sources x 13 destinations x 2 signs x 8 engines): no NaN, no sound after release, peak ${(20 * Math.log10(worst / FULL)).toFixed(1)} dBFS`);
console.log(fails ? `${fails} FAILED` : "ALL PASSED");

function shot(file) {
  const W = 240, fb = new Uint16Array(mem(), X.web_fb(), W * W), zlib = require("zlib");
  const raw = Buffer.alloc(W * (1 + W * 3));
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
