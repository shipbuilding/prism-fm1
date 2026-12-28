// PRISM output level test: every preset in LINE and in MOD (GLO's second page), peak and RMS in dBFS of
// the FM-1's full scale, and a check that MOD never goes past full scale, even at full resonance.
//   node level_test.js firmware.wasm [screen.png]
const fs = require("fs");
const X = new WebAssembly.Instance(new WebAssembly.Module(fs.readFileSync(process.argv[2])), {}).exports;
const SR = 44100, FULL = 32767 / 65536; // the emulator's out_l / out_r at the DAC's full scale
const mem = () => X.memory.buffer;
X.web_master(1023); // MASTER all the way up: the level the firmware itself makes
function render(frames) {
  const L = new Float32Array(frames), R = new Float32Array(frames);
  for (let d = 0; d < frames; ) {
    const n = Math.min(1024, frames - d);
    X.web_render(n);
    L.set(new Float32Array(mem(), X.web_out_l(), n), d);
    R.set(new Float32Array(mem(), X.web_out_r(), n), d);
    d += n;
  }
  return [L, R];
}
const db = (v) => (20 * Math.log10(v / FULL + 1e-12)).toFixed(1).padStart(6);
function measure() {
  X.web_keys(1 << 7); // C4
  const [L, R] = render(Math.round(SR * 1.2));
  X.web_keys(0);
  render(SR * 2);
  let pk = 0, s = 0, nan = 0;
  for (let i = 0; i < L.length; i++) for (const v of [L[i], R[i]]) { if (!Number.isFinite(v)) nan++; pk = Math.max(pk, Math.abs(v)); s += v * v; }
  return { pk, rms: Math.sqrt(s / (2 * L.length)), nan };
}
const press = (b) => { X.web_buttons(1 << b); render(441); X.web_buttons(0); render(441); };
const BTN_GLO = 7, BTN_HOME = 8, ENC_K1 = 2, ENC_PRESETS = 6;
const output = (d) => { press(BTN_HOME); press(BTN_GLO); press(BTN_GLO); X.web_encoder(ENC_K1, d); render(2205); press(BTN_HOME); }; // GLO twice: OUTPUT, KNOB1
X.web_boot(); render(Math.round(44100 * 2.6)); // past the start screen
render(4410);
let fails = 0;
const rows = [];
for (let p = 0; p < 24; p++) {
  if (p) { X.web_encoder(ENC_PRESETS, 1); render(2205); }
  const line = measure();
  output(1); // MOD
  const mod = measure();
  output(-1); // back to LINE
  rows.push(`preset ${p + 1}  LINE peak ${db(line.pk)} rms ${db(line.rms)}   MOD peak ${db(mod.pk)} rms ${db(mod.rms)}   gain +${(20 * Math.log10(mod.rms / line.rms)).toFixed(1)} dB`);
  if (mod.rms < line.rms * 1.2) { fails++; rows.push("  FAIL: MOD is no louder"); }
  if (line.nan || mod.nan) { fails++; rows.push("  FAIL: NaN"); }
  if (mod.pk > FULL * 1.0001) { fails++; rows.push("  FAIL: MOD past full scale"); }
}
// MOD at full resonance and drive, cutoff swept: still within full scale
output(1);
X.web_midi_in(0xb0, 71, 127);
X.web_keys(1 << 7);
let pk = 0;
for (let c = 0; c <= 127; c += 8) { X.web_midi_in(0xb0, 74, c); const [L] = render(4096); for (const v of L) pk = Math.max(pk, Math.abs(v)); }
X.web_keys(0);
render(SR * 2);
rows.push(`MOD, resonance 127, cutoff swept: peak ${db(pk)} dBFS`);
if (pk > FULL * 1.0001) { fails++; rows.push("  FAIL: past full scale"); }
if (process.argv[3]) { // a screenshot in MOD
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
  fs.writeFileSync(process.argv[3], Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), ch("IHDR", h), ch("IDAT", zlib.deflateSync(raw)), ch("IEND", Buffer.alloc(0))]));
}
console.log(rows.join("\n"));
console.log(fails ? `${fails} FAILED` : "ALL PASSED");
