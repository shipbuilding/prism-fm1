// The hub's card picture: a 240 x 240 PNG of the FM-1's screen, from the emulator build.
//   node card_shot.js firmware.wasm docs/card.png
const fs = require("fs"), zlib = require("zlib");
const X = new WebAssembly.Instance(new WebAssembly.Module(fs.readFileSync(process.argv[2])), {}).exports;
const mem = () => X.memory.buffer;
const render = (n) => { for (let d = 0; d < n; d += 1024) X.web_render(Math.min(1024, n - d)); };
X.web_boot();
render(4410);
X.web_keys(1 << 7); // C4: preset 1, a minor 7th, its wavetable moving with the envelope
render(44100 * 0.6);
const W = 240, f = new Uint16Array(mem(), X.web_fb(), W * W), raw = Buffer.alloc(W * (1 + W * 3));
for (let y = 0; y < W; y++) for (let x = 0; x < W; x++) {
  let v = f[y * W + x]; v = ((v >> 8) & 255) | ((v & 255) << 8);
  const o = y * (1 + W * 3) + 1 + x * 3;
  raw[o] = Math.round(((v >> 11) & 31) * 255 / 31); raw[o + 1] = Math.round(((v >> 5) & 63) * 255 / 63); raw[o + 2] = Math.round((v & 31) * 255 / 31);
}
const T = []; for (let n = 0; n < 256; n++) { let c = n; for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1; T[n] = c >>> 0; }
const crc = (b) => { let c = ~0; for (const x of b) c = T[(c ^ x) & 255] ^ (c >>> 8); return ~c >>> 0; };
const ch = (t, d) => { const l = Buffer.alloc(4); l.writeUInt32BE(d.length); const td = Buffer.concat([Buffer.from(t), d]); const c = Buffer.alloc(4); c.writeUInt32BE(crc(td)); return Buffer.concat([l, td, c]); };
const h = Buffer.alloc(13); h.writeUInt32BE(W, 0); h.writeUInt32BE(W, 4); h[8] = 8; h[9] = 2;
fs.writeFileSync(process.argv[3], Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), ch("IHDR", h), ch("IDAT", zlib.deflateSync(raw)), ch("IEND", Buffer.alloc(0))]));
console.log("card", fs.statSync(process.argv[3]).size, "bytes");
