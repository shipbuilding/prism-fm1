// PRISM preset change test: with unsaved changes, the first turn of PRESETS only warns.
//  1. no changes: a turn changes the preset at once
//  2. changes, a turn: the warning, the same preset; a second turn: the next preset, the changes gone
//  3. changes, a turn, SAVE: the warning goes, the changes are kept; the next turn changes the preset
//  4. changes, a turn, 3 s: the warning goes by itself, the same preset, the changes still there
//   node preset_test.js firmware.wasm [screen.png]
const fs = require("fs"), zlib = require("zlib");
const X = new WebAssembly.Instance(new WebAssembly.Module(fs.readFileSync(process.argv[2])), {}).exports;
const SR = 44100, mem = () => X.memory.buffer;
const render = (n) => { for (let d = 0; d < n; d += 1024) X.web_render(Math.min(1024, n - d)); };
const ENC_K1 = 2, ENC_PRESETS = 6, BTN_SAVE = 9;
const press = (b) => { X.web_buttons(1 << b); render(2205); X.web_buttons(0); render(2205); };
const turn = (e, n) => { // a knob with SEL held (SHIFT): one a detent, however fast
  const knob = e >= 2 && e <= 5;
  if (knob) { X.web_buttons(8); render(441); }
  X.web_encoder(e, n); render(2205);
  if (knob) { X.web_buttons(0); render(441); }
};
const rgb = (r, g, b) => ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3);
const fb = () => { const f = new Uint16Array(mem(), X.web_fb(), 240 * 240); return (i) => { const v = f[i]; return ((v >> 8) & 255) | ((v & 255) << 8); }; };
function count(color, y0, y1) { const p = fb(); let n = 0; for (let i = y0 * 240; i < y1 * 240; i++) if (p(i) === color) n++; return n; }
const ENGINE = { WAVE: rgb(90, 200, 255), SUPER: rgb(255, 110, 190) }; // the engine name's colour: preset 1 WAVE, preset 2 SUPER
const engine = () => (count(ENGINE.WAVE, 0, 40) > 50 ? "WAVE" : count(ENGINE.SUPER, 0, 40) > 50 ? "SUPER" : "?");
const warning = () => count(rgb(255, 70, 60), 64, 146) > 300; // the red frame
const morph = () => { const p = fb(); let n = 0; for (let i = 198 * 240; i < 232 * 240; i++) if (i % 240 < 60 && p(i) === 0xffff) n++; return n; }; // KNOB1's digits
let fails = 0;
const check = (ok, msg) => { console.log((ok ? "ok   " : "FAIL ") + msg); if (!ok) fails++; };

X.web_boot(); render(Math.round(44100 * 2.6)); // past the start screen
render(4410);
check(engine() === "WAVE", "boot: preset 1 (WAVE)");
// 1
turn(ENC_PRESETS, 1);
check(engine() === "SUPER" && !warning(), "no changes: one turn goes to preset 2 at once");
turn(ENC_PRESETS, -1);
check(engine() === "WAVE", "and back to preset 1");
// 2
const m0 = morph();
turn(ENC_K1, 20);
const m1 = morph();
turn(ENC_PRESETS, 1);
check(engine() === "WAVE" && warning(), "changes + a turn: the warning, still preset 1");
if (process.argv[3]) shot(process.argv[3]);
turn(ENC_PRESETS, 1);
check(engine() === "SUPER" && !warning(), "a second turn: preset 2, the warning gone");
turn(ENC_PRESETS, -1);
check(engine() === "WAVE" && morph() === m0, "back on preset 1: its saved sound (the change was dropped)");
// 3
turn(ENC_K1, 20);
turn(ENC_PRESETS, 1);
check(warning(), "changes + a turn: the warning again");
press(BTN_SAVE); // the save dialog
press(BTN_SAVE); // YES: into this preset
render(Math.round(SR * 1.5)); // ("SAVED TO P1" goes)
check(!warning() && engine() === "WAVE", "SAVE, YES: the warning goes, still preset 1");
turn(ENC_PRESETS, 1);
check(engine() === "SUPER" && !warning(), "saved: the next turn goes to preset 2 at once");
turn(ENC_PRESETS, -1);
check(engine() === "WAVE" && morph() === m1, "preset 1 kept the saved change");
// 4
turn(ENC_K1, 20);
turn(ENC_PRESETS, 1);
check(warning(), "changes + a turn: the warning");
render(Math.round(SR * 3.2));
check(!warning() && engine() === "WAVE", "3 s later: the warning has gone by itself, still preset 1");
turn(ENC_PRESETS, 1);
check(warning() && engine() === "WAVE", "the changes are still unsaved: a turn warns again");
console.log(fails ? `${fails} FAILED` : "ALL PASSED");

function shot(file) {
  const W = 240, p = fb(), raw = Buffer.alloc(W * (1 + W * 3));
  for (let y = 0; y < W; y++) for (let x = 0; x < W; x++) {
    const v = p(y * W + x), o = y * (1 + W * 3) + 1 + x * 3;
    raw[o] = ((v >> 11) & 31) * 8.23; raw[o + 1] = ((v >> 5) & 63) * 4.05; raw[o + 2] = (v & 31) * 8.23;
  }
  const T = []; for (let n = 0; n < 256; n++) { let c = n; for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1; T[n] = c >>> 0; }
  const crc = (b) => { let c = ~0; for (const x of b) c = T[(c ^ x) & 255] ^ (c >>> 8); return ~c >>> 0; };
  const ch = (t, d) => { const l = Buffer.alloc(4); l.writeUInt32BE(d.length); const td = Buffer.concat([Buffer.from(t), d]); const c = Buffer.alloc(4); c.writeUInt32BE(crc(td)); return Buffer.concat([l, td, c]); };
  const h = Buffer.alloc(13); h.writeUInt32BE(W, 0); h.writeUInt32BE(W, 4); h[8] = 8; h[9] = 2;
  fs.writeFileSync(file, Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), ch("IHDR", h), ch("IDAT", zlib.deflateSync(raw)), ch("IEND", Buffer.alloc(0))]));
}
