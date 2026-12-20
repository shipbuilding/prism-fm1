// The start screen: it shows at power-on, ends by itself, and a key, a knob or MIDI during it still works.
//   node splash_test.js firmware.wasm
const fs = require("fs");
const mod = new WebAssembly.Module(fs.readFileSync(process.argv[2]));
let fails = 0;
const check = (ok, msg) => { console.log(ok ? "ok  " : "FAIL", msg); if (!ok) fails++; };
function boot() {
  const X = new WebAssembly.Instance(mod, {}).exports;
  const render = (n) => { let pk = 0; for (let d = 0; d < n; d += 1024) { const m = Math.min(1024, n - d); X.web_render(m); const L = new Float32Array(X.memory.buffer, X.web_out_l(), m); for (const v of L) pk = Math.max(pk, Math.abs(v)); } return pk; };
  const fb = () => new Uint16Array(X.memory.buffer, X.web_fb(), 240 * 240);
  const px = (x, y) => { const v = fb()[y * 240 + x]; return ((v >> 8) & 255) | ((v & 255) << 8); };
  X.web_boot();
  return { X, render, px };
}
const NAVY = ((8 >> 3) << 11) | ((10 >> 2) << 5) | (24 >> 3);
{ const { render, px } = boot();
  render(44100 * 0.3);
  check(px(2, 120) === NAVY, "power-on: the start screen's background");
  render(44100 * 1.8);
  check(px(120, 96) !== NAVY && px(120, 96) !== 0, "the crystal is drawn");
  render(44100 * 0.6);
  check(px(2, 120) !== NAVY, "after ~2.4 s: HOME by itself"); }
{ const { X, render, px } = boot();
  render(44100 * 0.5);
  X.web_keys(1 << 7);
  const pk = render(44100 * 0.3);
  check(pk > 0.01, `a key during the start screen plays (peak ${pk.toFixed(3)})`);
  check(px(2, 120) !== NAVY, "and goes to HOME at once");
  X.web_keys(0); render(44100); }
{ const { X, render, px } = boot();
  render(44100 * 0.5);
  X.web_midi_in(0x90, 60, 100);
  const pk = render(44100 * 0.3);
  check(pk > 0.01, `a MIDI note during the start screen plays (peak ${pk.toFixed(3)})`);
  check(px(2, 120) === NAVY, "and the start screen goes on"); }
{ const { X, render, px } = boot();
  render(44100 * 0.5);
  X.web_encoder(2, 1); render(2205);
  check(px(2, 120) !== NAVY, "a knob turned: HOME at once"); }
console.log(fails ? fails + " FAILED" : "ALL PASSED");
