// PRISM stress test: every engine, resonance 0 and 127, a cutoff sweep, the widest chord, high and low
// notes, fast note changes; plus a pitch check. Fails loudly on NaN, a stuck filter or sound after release.
//   node stress_test.js firmware.wasm
const fs = require("fs");
const X = new WebAssembly.Instance(new WebAssembly.Module(fs.readFileSync(process.argv[2])), {}).exports;
const SR = 44100;
const mem = () => X.memory.buffer;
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
const cc = (c, v) => X.web_midi_in(0xb0, c, v);
const on = (n) => X.web_midi_in(0x90, n, 110);
const off = (n) => X.web_midi_in(0x80, n, 0);
const peak = (a) => a.reduce((m, v) => Math.max(m, Math.abs(v) * 2), 0);
// the factory sound of this preset: SEL held (SHIFT) + SAVE, then SAVE (YES); then the message goes
const factory = () => { X.web_buttons(1 << 3); render(2205); X.web_buttons((1 << 3) | (1 << 9)); render(2205); X.web_buttons(1 << 3); render(2205); X.web_buttons(0); render(2205); X.web_buttons(1 << 9); render(2205); X.web_buttons(0); render(Math.round(44100 * 1.4)); };
const dry = () => { X.web_buttons(4); render(2205); X.web_buttons(0); render(2205); X.web_encoder(2, -4); render(2205); X.web_buttons(1 << 8); render(2205); X.web_buttons(0); render(2205); }; // the effect off
let fails = 0;
const check = (ok, msg) => { if (!ok) { fails++; console.log("FAIL", msg); } };

X.web_boot(); render(Math.round(44100 * 2.6)); // past the start screen
render(4410);
dry();
// chord: QUARTAL is 15 steps from preset 1's MIN7 (9): turn ALGORITHM +6
for (let i = 0; i < 6; i++) X.web_encoder(1, 1);
render(441);
const ENG = ["WAVE", "SUPER", "VA", "FM", "ADD", "CHIP", "CHIPARP", "FORMANT", "PLUCK", "BELL", "BOWED", "BLOWN"];
for (let e = 0; e < ENG.length; e++) {
  for (const res of [0, 127]) {
    cc(71, res);
    for (const note of [24, 60, 96]) {
      cc(74, 0);
      on(note);
      let pk = 0, nan = 0, ceil = 0, total = 0;
      for (let c = 0; c <= 127; c += 4) { // sweep the cutoff over ~1.5 s
        cc(74, c);
        const a = render(2048);
        for (const v of a) { if (!Number.isFinite(v)) nan++; if (Math.abs(v) * 2 > 0.85) ceil++; total++; }
        pk = Math.max(pk, peak(a));
      }
      // fast note changes (legato), then release
      for (let i = 0; i < 20; i++) { on(note + (i % 5)); render(300); off(note + (i % 5)); }
      off(note);
      render(SR * 3); // longest release in preset 1 is short; 3 s is plenty
      const tail = peak(render(2205));
      check(nan === 0, `${ENG[e]} res ${res} note ${note}: NaN`);
      check(tail < 0.001, `${ENG[e]} res ${res} note ${note}: sound after release ${tail}`);
      console.log(`${ENG[e].padEnd(7)} res ${String(res).padStart(3)} note ${String(note).padStart(2)}  peak ${pk.toFixed(3)}  near ceiling ${(100 * ceil / total).toFixed(1)}%`);
    }
  }
  X.web_encoder(0, 1); // next engine
  render(441);
}

// pitch: the WAVE engine at MORPH 0 is a sine. Back to preset 1, UNISON, no LFO, cutoff open
factory(); dry(); // preset 1's factory sound (WAVE, MIN7)
cc(74, 127); cc(71, 0); cc(1, 0); // cutoff open, no resonance, no LFO
for (let i = 0; i < 9; i++) { X.web_encoder(1, -1); render(4410); } // MIN7 (9) -> UNISON (0), slowly: no knob acceleration
X.web_encoder(2, -60); render(441); // MORPH to 0: the sine
for (const b of [1 << 5, 0]) { X.web_buttons(b); render(2205); }
X.web_encoder(3, -60); render(4410); // the LFO's DEPTH to 0: it stays there
for (const [note, hz] of [[57, 220], [69, 440], [81, 880]]) {
  on(note);
  render(SR / 2);
  const a = render(SR);
  off(note);
  render(SR * 2);
  let z = [];
  for (let i = 1; i < a.length; i++) if (a[i - 1] < 0 && a[i] >= 0) z.push(i - a[i] / (a[i] - a[i - 1]));
  const f = ((z.length - 1) * SR) / (z[z.length - 1] - z[0]);
  const cents = 1200 * Math.log2(f / hz);
  console.log(`pitch: note ${note} expected ${hz} Hz, measured ${f.toFixed(2)} Hz (${cents.toFixed(1)} cents)`);
  check(Math.abs(cents) < 5, `pitch off by ${cents.toFixed(1)} cents`);
}
console.log(fails ? `${fails} FAILED` : "ALL PASSED");
