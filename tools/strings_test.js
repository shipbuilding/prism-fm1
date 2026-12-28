// PLUCK BELL BOWED BLOWN: in tune, their levels against the other engines', that they sound at every setting, that a
// string and a bell ring away and a bow and a reed go on, silence after, chords, POLY, repeated notes without a jump,
// the engine changed under a held note, the icon and the scope.
//   node strings_test.js firmware.wasm [DIR for pictures]
const path = require("path");
const { machine, level, hz, peak, rms, SR, ENC, BTN, check, done } = require("./panel.js");
const [FW, OUT] = process.argv.slice(2);
const m = machine(FW);
m.dry();
m.turn(ENC.ALGORITHM, -9); // UNISON (from MIN7)
m.press(BTN.EDIT);
for (let r = 0; r < 8; r++) { m.fine(ENC.K1, -8); m.fine(ENC.K1, r); m.fine(ENC.K2, -10); }
m.press(BTN.LFO); m.fine(ENC.K2, -127); m.fine(ENC.K4, -127);
m.press(BTN.ENV); m.fine(ENC.K1, -127); m.fine(ENC.K3, 127); m.fine(ENC.K4, -127); m.fine(ENC.K4, 20);
m.press(BTN.HOME); m.fine(ENC.K3, 127); m.fine(ENC.K4, -127);
const on = (n, v = 100) => m.X.web_midi_in(0x90, n, v), off = (n) => m.X.web_midi_in(0x80, n, 0);
const play = (n, sec) => { on(n); const a = m.render(SR * sec); off(n); m.render(SR / 2); return a; };
const set = (a, b) => { m.fine(ENC.K1, -127); m.fine(ENC.K1, a); m.fine(ENC.K2, -127); m.fine(ENC.K2, b); };
// how far from f a tone is, in cents: its phase half a hop on
function cents(a, f) {
  const N = 8192, H = 512, ph = (o, fr) => { let c = 0, s = 0; for (let i = 0; i < N; i++) { const w = 0.5 - 0.5 * Math.cos(2 * Math.PI * i / N), t = 2 * Math.PI * fr * i / SR; c += a[o + i] * w * Math.cos(t); s -= a[o + i] * w * Math.sin(t); } return Math.atan2(s, c); };
  let d = ph(H, f) - ph(0, f) - 2 * Math.PI * f * H / SR; d -= 2 * Math.PI * Math.round(d / 2 / Math.PI);
  return 1200 * Math.log2(1 + d * SR / 2 / Math.PI / H / f);
}
const others = [];
for (let e = 0; e < 8; e++) { others.push(peak(play(60, 0.6))); m.turn(ENC.SELECT, 1); }
const top = Math.max(...others), low = Math.min(...others);
const NAMES = ["PLUCK", "BELL", "BOWED", "BLOWN"], held = [];
NAMES.forEach((name, e) => {
  if (OUT) { m.render(SR); m.shot(path.join(OUT, `${name}-icon.png`)); }
  if (e !== 1) {
    set(e === 0 ? 100 : 64, 64);
    const c = [48, 60, 72, 84].map((n) => cents(play(n, 0.8).subarray(15000), hz(n)));
    check(c.every((x) => Math.abs(x) < 8), `${name} in tune at C3 C4 C5 C6 (${c.map((x) => x.toFixed(1)).join(" ")} cents)`);
  } else {
    set(127, 0); // the strike note's octave above, its third partial up
    const c = [48, 60, 72].map((n) => cents(play(n, 0.8).subarray(15000), hz(n) * 2));
    check(c.every((x) => Math.abs(x) < 8), `BELL's octave partial in tune (${c.map((x) => x.toFixed(1)).join(" ")} cents)`);
  }
  let bad = 0, dead = [], hi = 0, tail = 0;
  for (const a of [0, 64, 127]) for (const b of [0, 64, 127]) {
    set(a, b);
    for (const n of [0, 24, 36, 60, 84, 108, 127]) {
      const x = play(n, 0.4), t = m.render(2205);
      if (x.some((v) => !Number.isFinite(v))) bad++;
      tail = Math.max(tail, peak(t)); hi = Math.max(hi, peak(x));
      if (n >= 36 && n <= 84 && peak(x) < 0.03) dead.push([a, b, n]);
    }
  }
  check(!bad && tail < 0.0005, `${name}: 9 settings x 7 notes, no NaN, silent after (${tail.toFixed(5)})`);
  check(!dead.length, `${name} speaks at every setting ${JSON.stringify(dead)}`);
  check(hi < 0.48, `${name}: at most ${hi.toFixed(3)} (the others ${low.toFixed(3)} .. ${top.toFixed(3)})`);
  set(64, 64);
  { const x = play(60, 3), a = rms(x.subarray(4410, 13230)), z = rms(x.subarray(SR * 2.5));
    check(e < 2 ? z < a * 0.6 : z > a * 0.6 && z < a * 2, `${name} ${e < 2 ? "rings away" : "goes on"} (${a.toFixed(3)} -> ${z.toFixed(4)})`); held.push(a); }
  { const x = play(60, 3), k = x.reduce((q, v) => q + v, 0) / x.length; check(Math.abs(k) < 0.005, `${name}: no DC (${k.toFixed(5)})`); }
  // the same note over and over: no step bigger than the wave's own
  { on(60); const one = m.render(22050); let d1 = 0; for (let i = 1; i < one.length; i++) d1 = Math.max(d1, Math.abs(one[i] - one[i - 1]));
    let d2 = 0; for (let k = 0; k < 8; k++) { on(60); const x = m.render(6000 + k * 97); for (let i = 1; i < x.length; i++) d2 = Math.max(d2, Math.abs(x[i] - x[i - 1])); }
    off(60); m.render(SR / 2); check(d2 < d1 * 1.6 + 0.02, `${name} struck again and again: biggest step ${d2.toFixed(3)} (once ${d1.toFixed(3)})`); }
  if (OUT) { on(48); m.render(SR / 2); m.shot(path.join(OUT, `${name}-scope.png`)); off(48); m.render(SR); }
  // a chord, and POLY
  set(e === 1 ? 127 : 64, e === 1 ? 0 : 64);
  m.turn(ENC.ALGORITHM, 4);
  { const x = play(48, 1).subarray(4410, 26460), f = [48, 52, 55].map((n) => level(x, hz(n) * (e === 1 ? 2 : 1))), o = level(x, hz(50) * (e === 1 ? 2 : 1));
    check(f.every((v) => v > o * 3), `${name} plays MAJOR (${f.map((v) => v.toFixed(4)).join(" ")}, beside ${o.toFixed(4)})`); check(peak(x) < 0.55, `${name} MAJOR peak ${peak(x).toFixed(3)}`); }
  m.turn(ENC.ALGORITHM, 12);
  { [48, 53, 57, 64].forEach((n) => on(n)); const x = m.render(SR); [48, 53, 57, 64].forEach((n) => off(n)); const y = m.render(SR);
    const f = [48, 53, 57, 64].map((n) => level(x.subarray(4410, 26460), hz(n) * (e === 1 ? 2 : 1)));
    const o = [48, 53, 57, 64].map((n) => level(x.subarray(4410, 26460), hz(n - 0.4) * (e === 1 ? 2 : 1)));
    check(f.every((v, i) => v > o[i] * 3) && peak(y.subarray(SR / 2)) < 0.0005, `${name} POLY: four keys, four notes (${f.map((v) => v.toFixed(4)).join(" ")}), then silence`); }
  m.turn(ENC.ALGORITHM, -16);
  m.turn(ENC.SELECT, 1);
});
{ on(48); let worst = 0;
  for (let i = 0; i < 24; i++) { m.X.web_encoder(ENC.SELECT, i < 12 ? 1 : -1); worst = Math.max(worst, peak(m.render(4410))); }
  off(48); m.render(SR); check(worst < 0.5 && peak(m.render(2205)) < 0.0005, `engines changed under a held note, all twelve and back (peak ${worst.toFixed(3)})`); }
done();
