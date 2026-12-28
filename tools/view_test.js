// PRISM screen test: the middle of the screen follows the page.
//  ENV: the ADSR's shape, which follows its knobs, and the level of the note playing (a meter)
//  LFO: the LFO's shape scaled by DEPTH, its rate and target; LFO2: the full shape
//  HOME: the engine's scope
//   node view_test.js firmware.wasm [OUTDIR for screenshots]
const fs = require("fs"), path = require("path"), zlib = require("zlib");
const X = new WebAssembly.Instance(new WebAssembly.Module(fs.readFileSync(process.argv[2])), {}).exports;
const OUT = process.argv[3];
const SR = 44100, mem = () => X.memory.buffer;
const render = (n) => { for (let d = 0; d < n; d += 1024) X.web_render(Math.min(1024, n - d)); };
const ENC = { K1: 2, K2: 3, K3: 4, K4: 5 };
const BTN = { ENV: 4, LFO: 5, HOME: 8 };
const press = (b) => { X.web_buttons(1 << b); render(2205); X.web_buttons(0); render(4410); };
const turn = (e, n) => { // a knob with SEL held (SHIFT): one a detent, however fast
  const knob = e >= 2 && e <= 5;
  if (knob) { X.web_buttons(8); render(441); }
  X.web_encoder(e, n); render(8820);
  if (knob) { X.web_buttons(0); render(441); }
};
const px = () => { const f = new Uint16Array(mem(), X.web_fb(), 240 * 240); return (i) => { const v = f[i]; return ((v >> 8) & 255) | ((v & 255) << 8); }; };
const middle = () => { const p = px(), a = []; for (let i = 64 * 240; i < 146 * 240; i++) a.push(p(i)); return a; };
const differ = (a, b) => a.reduce((n, v, i) => n + (v !== b[i]), 0);
const meter = () => { const p = px(); let n = 0; for (let y = 70; y < 141; y++) for (let x = 219; x < 227; x++) if (p(y * 240 + x) === 0xffff) n++; return n; };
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
const home = middle();
press(BTN.ENV);
const env = middle();
shot("screen-env.png");
check(differ(home, env) > 500, "ENV: the middle shows the envelope, not the scope");
check(meter() === 0, "ENV: nothing playing, the meter is empty");
turn(ENC.K1, 60); // a slower attack: the shape changes
const env2 = middle();
check(differ(env, env2) > 50, "ENV: turning ATTACK redraws the shape");
X.web_keys(1 << 7); render(SR / 2);
const m1 = meter();
shot("screen-env-playing.png");
check(m1 > 100, `ENV: a note held, the meter shows its level (${m1} px)`);
X.web_keys(0); render(SR * 3);
check(meter() === 0, "ENV: let go and faded, the meter is empty again");

press(BTN.LFO);
const lfo = middle();
shot("screen-lfo.png");
check(differ(env2, lfo) > 500, "LFO: the middle shows the LFO");
render(SR / 3);
check(differ(lfo, middle()) > 20, "LFO: where it is moves");
turn(ENC.K2, 97); // DEPTH 30 -> 127: the coloured shape grows
const deep = middle();
check(differ(lfo, deep) > 200, "LFO: turning DEPTH redraws the shape bigger");
press(BTN.LFO); // LFO2
// the time axis: 2 s across; RATE sets how many cycles are in it (the waveform's crossings of the middle line)
const col = (() => { const p = px(); const c = {}; for (let y = 84; y < 144; y++) for (let x = 9; x < 229; x++) { const v = p(y * 240 + x); if (v && v !== 0xffff && v !== 10565 && v !== 12710) c[v] = (c[v] || 0) + 1; } return +Object.entries(c).sort((a, b) => b[1] - a[1])[0][0]; })();
function trace() { // the middle of the coloured column in each x, and how tall it is
  const p = px(), mids = [], tall = [], lows = [], highs = [];
  for (let x = 9; x < 229; x++) { let lo = 999, hi = -1; for (let y = 82; y < 144; y++) if (p(y * 240 + x) === col) { lo = Math.min(lo, y); hi = Math.max(hi, y); } mids.push(hi < 0 ? 112 : (lo + hi) / 2); tall.push(hi < 0 ? 0 : hi - lo); lows.push(lo); highs.push(hi); }
  return { mids, tall, lows, highs };
}
const crossings = (m) => { let n = 0, last = 0; for (const v of m) { const s = Math.sign(v - 112); if (s && last && s !== last) n++; if (s) last = s; } return n; }; // (a column right on the line keeps the side it came from)
press(BTN.LFO); press(BTN.LFO); press(BTN.LFO); turn(ENC.K1, -127); turn(ENC.K1, 60); press(BTN.LFO); // RATE 60 (~1 Hz), back to LFO2
render(SR * 2.2);
const slow = crossings(trace().mids);
shot("screen-lfo2-1hz.png");
press(BTN.LFO); press(BTN.LFO); press(BTN.LFO); turn(ENC.K1, 20); press(BTN.LFO); // RATE 80 (~3.2 Hz)
render(SR * 2.2);
const fast = crossings(trace().mids);
shot("screen-lfo2-3hz.png");
check(slow >= 3 && slow <= 5 && fast >= 11 && fast <= 15, `the time axis: ~1 Hz crosses the middle ${slow} times in 2 s (4 for 2 cycles), ~3.2 Hz ${fast} times (13)`);
press(BTN.LFO); press(BTN.LFO); press(BTN.LFO); turn(ENC.K1, 40); press(BTN.LFO); // RATE 120 (~33 Hz): too fast for a pixel, a band
render(SR * 2.2);
// every 4 pixels (36 ms, more than a cycle) cover the whole swing: no slow wave that isn't there
const tr = trace();
let full = 0, groups = 0;
for (let x = 0; x + 4 <= 220; x += 4) { groups++; if (Math.max(...tr.highs.slice(x, x + 4)) - Math.min(...tr.lows.slice(x, x + 4)) > 48) full++; }
shot("screen-lfo2-33hz.png");
check(full > groups * 0.9, `a fast LFO (~33 Hz) fills its swing in every 36 ms (${full} of ${groups}): a band, not a slow wave`);
shot("screen-lfo2-view.png");
press(BTN.HOME);
check(differ(middle(), home) < 3000, "HOME: the scope again");
console.log(fails ? `${fails} FAILED` : "ALL PASSED");
