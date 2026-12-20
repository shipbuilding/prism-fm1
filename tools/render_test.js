// PRISM test bench: runs the emulator build (firmware.wasm) headless in Node,
// plays each of the 8 presets, writes WAV files + screenshots, and reports levels.
//   node render_test.js firmware.wasm OUTDIR
const fs = require("fs");
const zlib = require("zlib");
const path = require("path");

const [wasmPath, outDir] = process.argv.slice(2);
fs.mkdirSync(outDir, { recursive: true });
const inst = new WebAssembly.Instance(new WebAssembly.Module(fs.readFileSync(wasmPath)), {});
const X = inst.exports;
const mem = () => X.memory.buffer;

const SR = 44100;
const ENC_PRESETS = 6;
const KEY_C4 = 60 - 53;

function render(frames) {
  const L = new Float32Array(frames), R = new Float32Array(frames);
  for (let done = 0; done < frames; ) {
    const n = Math.min(1024, frames - done);
    X.web_render(n);
    L.set(new Float32Array(mem(), X.web_out_l(), n), done);
    R.set(new Float32Array(mem(), X.web_out_r(), n), done);
    done += n;
  }
  return [L, R];
}

function wav(file, L, R) {
  const n = L.length, b = Buffer.alloc(44 + n * 4);
  b.write("RIFF", 0); b.writeUInt32LE(36 + n * 4, 4); b.write("WAVE", 8);
  b.write("fmt ", 12); b.writeUInt32LE(16, 16); b.writeUInt16LE(1, 20); b.writeUInt16LE(2, 22);
  b.writeUInt32LE(SR, 24); b.writeUInt32LE(SR * 4, 28); b.writeUInt16LE(4, 32); b.writeUInt16LE(16, 34);
  b.write("data", 36); b.writeUInt32LE(n * 4, 40);
  // the emulator puts out the FM-1's level, 6 dB down: bring it back up for listening
  for (let i = 0; i < n; i++) {
    b.writeInt16LE(Math.max(-32767, Math.min(32767, Math.round(L[i] * 2 * 32767))), 44 + i * 4);
    b.writeInt16LE(Math.max(-32767, Math.min(32767, Math.round(R[i] * 2 * 32767))), 46 + i * 4);
  }
  fs.writeFileSync(file, b);
}

function png(file) {
  const W = 240, H = 240, fb = new Uint16Array(mem(), X.web_fb(), W * H);
  const raw = Buffer.alloc(H * (1 + W * 3));
  for (let y = 0; y < H; y++) {
    raw[y * (1 + W * 3)] = 0;
    for (let x = 0; x < W; x++) {
      let v = fb[y * W + x];
      v = ((v >> 8) & 0xff) | ((v & 0xff) << 8);
      const o = y * (1 + W * 3) + 1 + x * 3;
      raw[o] = ((v >> 11) & 31) * 255 / 31; raw[o + 1] = ((v >> 5) & 63) * 255 / 63; raw[o + 2] = (v & 31) * 255 / 31;
    }
  }
  const crcT = []; for (let n = 0; n < 256; n++) { let c = n; for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1; crcT[n] = c >>> 0; }
  const crc = (buf) => { let c = 0xffffffff; for (const x of buf) c = crcT[(c ^ x) & 255] ^ (c >>> 8); return (c ^ 0xffffffff) >>> 0; };
  const chunk = (t, d) => { const l = Buffer.alloc(4); l.writeUInt32BE(d.length); const td = Buffer.concat([Buffer.from(t), d]); const c = Buffer.alloc(4); c.writeUInt32BE(crc(td)); return Buffer.concat([l, td, c]); };
  const ihdr = Buffer.alloc(13); ihdr.writeUInt32BE(W, 0); ihdr.writeUInt32BE(H, 4); ihdr[8] = 8; ihdr[9] = 2;
  fs.writeFileSync(file, Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), chunk("IHDR", ihdr), chunk("IDAT", zlib.deflateSync(raw)), chunk("IEND", Buffer.alloc(0))]));
}

function stats(L, R) {
  let peak = 0, sum = 0, nan = 0, clip = 0;
  for (let i = 0; i < L.length; i++) for (const v of [L[i], R[i]]) {
    if (!Number.isFinite(v)) nan++;
    const a = Math.abs(v) * 2; peak = Math.max(peak, a); sum += a * a; if (a > 0.999) clip++;
  }
  const rms = Math.sqrt(sum / (2 * L.length));
  let tail = 0; // level of the last 50 ms: should be silent after the release
  for (let i = L.length - 2205; i < L.length; i++) tail = Math.max(tail, Math.abs(L[i]) * 2, Math.abs(R[i]) * 2);
  return { peak: +peak.toFixed(3), rmsDb: +(20 * Math.log10(rms + 1e-9)).toFixed(1), clipSamples: clip, nan, tail: +tail.toFixed(4) };
}

const NAMES = ["1-wave-min7", "2-supersaw-major", "3-va-bass", "4-fm-bell", "5-additive-organ", "6-warp-lead", "7-chip-arp", "8-va-sus2-pad"];
X.web_boot(); render(Math.round(44100 * 2.6)); // past the start screen
render(SR / 10);
png(path.join(outDir, "screen-boot.png"));
const report = {};
for (let p = 0; p < 8; p++) {
  if (p) { X.web_encoder(ENC_PRESETS, 1); render(SR / 20); }
  const key = p === 2 ? KEY_C4 - 12 + 12 : KEY_C4; // (the bass plays the same key; its octave is in the sound)
  X.web_keys(1 << key);
  const [a1, b1] = render(Math.round(SR * 1.4));
  png(path.join(outDir, `screen-${NAMES[p]}.png`));
  X.web_keys(0);
  const [a2, b2] = render(Math.round(SR * 2.2));
  const L = new Float32Array(a1.length + a2.length); L.set(a1); L.set(a2, a1.length);
  const R = new Float32Array(b1.length + b2.length); R.set(b1); R.set(b2, b1.length);
  wav(path.join(outDir, `${NAMES[p]}.wav`), L, R);
  report[NAMES[p]] = stats(L, R);
}
console.log(JSON.stringify(report, null, 1));
