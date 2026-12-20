// PRISM save dialog test, through the panel:
//  1. SAVE opens the dialog on this preset ("P1", "THIS PRESET"); the knobs' area shows YES / NO
//  2. PRESETS picks another slot: it shows what's there now ("NOW: SUPER MAJOR")
//  3. SEL: no. Nothing saved, the sound still unsaved
//  4. SAVE, PRESETS to 3, SAVE: yes. Preset 3 has the sound, and is the one playing; "SAVED TO P3"; preset 1 as it was
//  5. 15 s with nothing: the dialog goes by itself, nothing saved
//  6. from the warning (unsaved, PRESETS turned): SAVE opens the dialog
//   node save_test.js firmware.wasm [OUTDIR for screenshots]
const fs = require("fs"), path = require("path"), zlib = require("zlib");
const X = new WebAssembly.Instance(new WebAssembly.Module(fs.readFileSync(process.argv[2])), {}).exports;
const OUT = process.argv[3];
const SR = 44100, mem = () => X.memory.buffer;
const render = (n) => { for (let d = 0; d < n; d += 1024) X.web_render(Math.min(1024, n - d)); };
const ENC = { SELECT: 0, K1: 2, PRESETS: 6 };
const BTN = { SEL: 3, SAVE: 9 };
const press = (b) => { X.web_buttons(1 << b); render(2205); X.web_buttons(0); render(4410); };
const turn = (e, n) => { X.web_encoder(e, n); render(8820); };
const rgb = (r, g, b) => ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3);
const px = () => { const f = new Uint16Array(mem(), X.web_fb(), 240 * 240); return (i) => { const v = f[i]; return ((v >> 8) & 255) | ((v & 255) << 8); }; };
const count = (c, y0, y1) => { const p = px(); let n = 0; for (let i = y0 * 240; i < y1 * 240; i++) if (p(i) === c) n++; return n; };
const dialog = () => count(rgb(255, 200, 80), 64, 146) > 300;  // its yellow frame
const toast = () => count(rgb(130, 255, 140), 64, 146) > 200;   // "SAVED TO": green
const answers = () => count(0xffff, 178, 200) > 100 && count(0xffff, 200, 232) < 50; // "YES: SAVE  NO: SEL", no knob digits
const engineName = () => (count(rgb(90, 200, 255), 0, 40) > 50 ? "WAVE" : count(rgb(255, 110, 190), 0, 40) > 50 ? "SUPER" : count(rgb(255, 170, 60), 0, 40) > 50 ? "VA" : "?");
const big = () => { const p = px(), a = []; for (let y = 88; y < 120; y++) for (let x = 90; x < 150; x++) a.push(p(y * 240 + x)); return a.join(","); }; // the slot number
const line = () => { const p = px(), a = []; for (let y = 124; y < 140; y++) for (let x = 0; x < 240; x++) a.push(p(y * 240 + x) === rgb(100, 100, 100) ? 1 : 0); return a.join(""); };
function shot(name) {
  if (!OUT) return;
  const W = 240, p = px(), raw = Buffer.alloc(W * (1 + W * 3));
  for (let y = 0; y < W; y++) for (let x = 0; x < W; x++) {
    const v = p(y * W + x), o = y * (1 + W * 3) + 1 + x * 3;
    raw[o] = ((v >> 11) & 31) * 8.23; raw[o + 1] = ((v >> 5) & 63) * 4.05; raw[o + 2] = (v & 31) * 8.23;
  }
  const T = []; for (let n = 0; n < 256; n++) { let c = n; for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1; T[n] = c >>> 0; }
  const crc = (b) => { let c = ~0; for (const x of b) c = T[(c ^ x) & 255] ^ (c >>> 8); return ~c >>> 0; };
  const ch = (t, d) => { const l = Buffer.alloc(4); l.writeUInt32BE(d.length); const td = Buffer.concat([Buffer.from(t), d]); const c = Buffer.alloc(4); c.writeUInt32BE(crc(td)); return Buffer.concat([l, td, c]); };
  const h = Buffer.alloc(13); h.writeUInt32BE(W, 0); h.writeUInt32BE(W, 4); h[8] = 8; h[9] = 2;
  fs.writeFileSync(path.join(OUT, name), Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), ch("IHDR", h), ch("IDAT", zlib.deflateSync(raw)), ch("IEND", Buffer.alloc(0))]));
}
let fails = 0;
const check = (ok, msg) => { console.log((ok ? "ok   " : "FAIL ") + msg); if (!ok) fails++; };

X.web_boot(); render(Math.round(44100 * 2.6)); // past the start screen
render(4410);
// an edit to save: preset 1 (WAVE) turned into VA
turn(ENC.SELECT, 2);
check(engineName() === "VA", "an unsaved sound: preset 1 turned to VA");

// 1
press(BTN.SAVE);
const p1 = big(), thisLine = line();
shot("screen-save-dialog.png");
check(dialog() && answers(), "SAVE: the dialog, YES / NO where the knobs are");
// 2
turn(ENC.PRESETS, 1);
shot("screen-save-dialog-p2.png");
check(dialog() && big() !== p1 && line() !== thisLine, "PRESETS: another slot, and what is in it now");
// 3
press(BTN.SEL);
check(!dialog() && engineName() === "VA", "SEL: no, the dialog goes, the sound stays (unsaved)");
turn(ENC.PRESETS, 1); // the unsaved warning: the sound was not saved
const warned = count(rgb(255, 70, 60), 64, 146) > 300;
check(warned, "and it was not saved: turning PRESETS warns");
render(SR * 3.5); // (the warning goes)

// 4
press(BTN.SAVE);
turn(ENC.PRESETS, 2); // P3
press(BTN.SAVE); // yes
check(toast(), "SAVE, PRESETS to 3, SAVE: \"SAVED TO P3\"");
shot("screen-saved.png");
render(Math.round(SR * 1.5));
check(!toast() && engineName() === "VA", "the message goes; the sound plays on");
turn(ENC.PRESETS, -2); // to P1: no warning, it's saved
check(engineName() === "WAVE", "preset 1 kept its own sound (WAVE)");
turn(ENC.PRESETS, 2); // P3
check(engineName() === "VA", "preset 3 has the saved sound (VA)");

// 5
turn(ENC.SELECT, 1); // an edit
press(BTN.SAVE);
render(SR * 16);
check(!dialog(), "15 s with nothing: the dialog goes by itself");
turn(ENC.PRESETS, 1);
check(count(rgb(255, 70, 60), 64, 146) > 300, "and nothing was saved (the warning)");

// 6
press(BTN.SAVE);
check(dialog(), "SAVE from the warning: the dialog");
press(BTN.SEL);
console.log(fails ? `${fails} FAILED` : "ALL PASSED");
