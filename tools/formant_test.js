// FORMANT, the vowel engine: where its formants are, that they stay there on every note, SIZE, the pitch, no DC,
// nothing wrong or left over from the lowest note to the highest, and the change from and to the other engines.
//   node formant_test.js firmware.wasm [DIR for pictures]
const path = require("path");
const { machine, level, hz, peak, SR, ENC, BTN } = require("./panel.js");
const [FW, OUT] = process.argv.slice(2);
let fails = 0;
const check = (ok, msg) => { console.log(ok ? "ok  " : "FAIL", msg); if (!ok) fails++; };

const m = machine(FW);
m.X.web_boot(); m.render(SR * 2.7);
m.dry();
m.turn(ENC.ALGORITHM, -16); // UNISON
m.press(BTN.EDIT); // the matrix off: the vowel stays where the knob puts it
for (let r = 0; r < 8; r++) { m.fine(ENC.K1, -8); m.fine(ENC.K1, r); m.fine(ENC.K2, -10); }
m.press(BTN.LFO); m.fine(ENC.K2, -127); m.fine(ENC.K4, -127);
m.press(BTN.ENV); m.fine(ENC.K1, -127); m.fine(ENC.K3, 127); m.fine(ENC.K4, -127); m.fine(ENC.K4, 20);
m.press(BTN.HOME); m.fine(ENC.K3, 127); m.fine(ENC.K4, -127);
const others = []; // what the other engines' levels are, to compare
for (let e = 0; e < 7; e++) { m.X.web_midi_in(0x90, 60, 100); m.render(4410); others.push(peak(m.render(SR / 2))); m.X.web_midi_in(0x80, 60, 0); m.render(SR); m.turn(ENC.SELECT, 1); }
const vowel = (v) => { m.fine(ENC.K1, -127); m.fine(ENC.K1, v); };
const size = (v) => { m.fine(ENC.K2, -127); m.fine(ENC.K2, v); };
const play = (n, sec = 0.6) => { m.X.web_midi_in(0x90, n, 100); m.render(4410); const a = m.render(SR * sec); m.X.web_midi_in(0x80, n, 0); m.render(SR); return a; };
// the loudest harmonic between two frequencies
const top = (a, n, lo, hi) => { let f = 0, best = 0; for (let k = 1; k * hz(n) < hi; k++) { if (k * hz(n) < lo) continue; const l = level(a, k * hz(n)); if (l > best) best = l, f = k * hz(n); } return f; };

const V = { A: [0, 730, 1090], E: [32, 530, 1840], I: [64, 270, 2290], O: [95, 570, 840], U: [127, 300, 870] };
size(64);
for (const [name, [v, f1, f2]] of Object.entries(V)) {
  vowel(v);
  for (const n of [36, 45]) {
    const a = play(n), mid = Math.sqrt(f1 * f2), g1 = top(a, n, 100, mid), g2 = top(a, n, mid, f2 * 1.3);
    check(Math.abs(g1 - f1) <= hz(n) * 1.3 && Math.abs(g2 - f2) <= hz(n) * 1.3, `${name} on note ${n}: formants near ${f1} and ${f2} Hz (${g1.toFixed(0)}, ${g2.toFixed(0)})`);
  }
  if (OUT) m.shot(path.join(OUT, `formant-${name}.png`));
}
vowel(64);
{ const f = [0, 64, 127].map((s) => { size(s); return top(play(36), 36, 1000, 4200); });
  check(f[0] < f[1] * 0.78 && f[2] > f[1] * 1.45, `SIZE moves the formants (${f.map((x) => x.toFixed(0)).join(" ")} Hz)`); }
size(64); vowel(0);
for (const n of [48, 69, 88]) {
  const a = play(n, 4), on = level(a, hz(n)), off = Math.max(level(a, hz(n) * 1.015), level(a, hz(n) * 0.985), level(a, hz(n) / 2));
  check(on > off * 20, `note ${n} is in tune`);
}
let bad = 0, dc = 0, hi = 0, lo = 9;
for (const n of [0, 12, 24, 36, 48, 60, 72, 84, 96, 108, 120, 127]) for (const v of [0, 40, 64, 95, 127]) for (const s of [0, 64, 127]) {
  if (s === 0) vowel(v);
  size(s);
  const a = play(n, 0.4), t = m.render(2205), pk = peak(a);
  if (a.some((x) => !Number.isFinite(x)) || peak(t) > 0.0005) bad++;
  if (n >= 24) dc = Math.max(dc, Math.abs(a.reduce((q, x) => q + x, 0) / a.length) / pk);
  hi = Math.max(hi, pk); if (n >= 24 && n <= 96) lo = Math.min(lo, pk);
}
check(!bad, "12 notes x 5 vowels x 3 sizes: no NaN, silent after release");
check(dc < 0.08, `no DC to speak of (at most ${(dc * 100).toFixed(1)} % of the peak)`);
check(hi < Math.max(...others) * 1.4 && lo > Math.min(...others) * 0.7, `level: peaks ${lo.toFixed(3)} .. ${hi.toFixed(3)} (the other engines ${Math.min(...others).toFixed(3)} .. ${Math.max(...others).toFixed(3)})`);
// the engine changed under a held note, all the way round and back
m.X.web_midi_in(0x90, 48, 100); let worst = 0;
for (let i = 0; i < 16; i++) { m.X.web_encoder(ENC.SELECT, i < 8 ? 1 : -1); worst = Math.max(worst, peak(m.render(4410))); }
m.X.web_midi_in(0x80, 48, 0); m.render(SR);
check(worst < 0.45 && peak(m.render(2205)) < 0.0005, `engines changed under a held note (peak ${worst.toFixed(3)})`);
console.log(fails ? `${fails} FAILED` : "ALL PASSED");
process.exitCode = fails ? 1 : 0;
