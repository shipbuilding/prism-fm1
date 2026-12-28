// PRISM 2.0: SEQ's second page, CHANCE, ROTATE, RATCHET and OCTAVE
//   node seq2_test.js firmware.wasm [OUTDIR | -]
const { SR, ENC, BTN, hz, level, rms, machine, check, done } = require("./panel.js");
const FW = process.argv[2], OUT = process.argv[3] === "-" ? "" : process.argv[3];
const shot = (m, n) => { if (OUT) m.shot(`${OUT}/seq2-${n}.png`); };
const P = { arpOn: 7, pat: 1552, len: 1808 };
const P1 = [60, 67, 63, 70, 62, 67, 65, 74, 72, 70, 67, 63, 65, 62];
const pitch = (a) => { if (rms(a) < 0.003) return 0; let b = 0, bl = 0; for (let n = 36; n <= 96; n++) { const l = level(a, hz(n)); if (l > bl) bl = l, b = n; } return b; };
const tap = (m) => { m.X.web_buttons(1 << BTN.PLAY); m.render(64); m.X.web_buttons(0); };
const steps = (m) => m.area(0, 64, 240, 146), stop = (m) => { tap(m); m.render(SR); };
const play = (m, n) => { tap(m); const r = []; for (let i = 0; i < n; i++) { r.push(pitch(m.render(3500).subarray(300, 3400))); m.render(Math.round(SR / 8 * (i + 1)) - Math.round(SR / 8 * i) - 3500); } stop(m); return r; };
const flush = (m) => { m.render(SR * 12); return m.store(); };
const same = (a, b) => a.join(" ") === b.join(" "), rot = (a, r) => a.map((_, i) => a[(i + r) % a.length]);
const ready = (st) => { const m = machine(FW, st); m.plain(); m.press(BTN.ENV); m.fine(ENC.K4, -127); m.saveSound(); m.press(BTN.SEQ); return m; };

const m = ready(); const one = m.knobs().join(), s0 = steps(m);
m.press(BTN.SEQ); const two = m.knobs().join(); shot(m, "1");
check(two !== one && steps(m) === s0, "SEQ again: other knobs, the same steps");
m.press(BTN.SEQ); check(m.knobs().join() === one, "and back"); m.press(BTN.SEQ);
check(same(play(m, 14), P1), "as it comes, 100 %: every step");
// ROTATE
m.turn(ENC.K2, 1); m.turn(ENC.K2, 2); shot(m, "2-rotate"); const s3 = steps(m);
let r = play(m, 16); check(s3 !== s0 && same(r, [...rot(P1, 3), ...rot(P1, 3)].slice(0, 16)), `ROTATE 3: from step 4 (${r.join(" ")})`);
let st = flush(m); check(same([...st.slice(P.pat, P.pat + 14)].map((v) => v & 127), P1), "the steps themselves are as recorded");
m.turn(ENC.K2, 99); r = play(m, 14); check(same(r, rot(P1, 13)), "no further than LENGTH - 1");
m.turn(ENC.K2, -99); check(steps(m) === s0 && same(play(m, 14), P1), "0: as before");
m.press(BTN.SEQ); m.turn(ENC.K4, 1); m.press(BTN.SEQ); m.turn(ENC.K2, 3); r = play(m, 14); check(same(r, rot(P1, 3).reverse()), "with DIR REV: the rotated steps from the end");
m.press(BTN.SEQ); m.turn(ENC.K4, -1); m.press(BTN.SEQ); m.turn(ENC.K2, -3);
// CHANCE
m.fine(ENC.K1, -50); shot(m, "3-chance"); r = play(m, 280);
const heard = r.filter((v) => v).length, runs = [0, 1].map((k) => r.slice(k * 14, k * 14 + 14).map((v) => (v ? 1 : 0)).join(""));
check(heard > 105 && heard < 175 && r.every((v, i) => !v || v === P1[i % 14]), `CHANCE 50 %: ${heard} of 280 sound, each in its own place`);
check(runs[0] !== runs[1], `another each time round (${runs.join(" ")})`);
tap(m); let lit = 0, frame = 0; const look = new Set(); for (let i = 0; i < 24; i++) { m.render(Math.round(SR / 8)); look.add(steps(m)); if (i === 9 || i === 10) shot(m, "4-playing-" + i); } stop(m);
check(look.size > 14, "the step passed over looks different from the one that sounds");
m.fine(ENC.K1, -99); check(play(m, 14).every((v) => !v), "0 %: silent"); shot(m, "5-zero");
m.fine(ENC.K1, 25); m.turn(ENC.K2, 5); const k1 = m.knobs().join();
// a pattern's own, kept, copied
m.turn(ENC.PRESETS, 1); check(m.knobs().join() === two, "pattern 2: 100 % and 0"); m.turn(ENC.PRESETS, -1); check(m.knobs().join() === k1, "pattern 1's are its own");
st = flush(m); const n = machine(FW, st); n.press(BTN.SEQ); n.press(BTN.SEQ); check(n.knobs().join() === k1, "after a power cycle");
n.hold(BTN.SEL, 1); n.turn(ENC.PRESETS, 1); n.hold(BTN.SEL, 0); n.press(BTN.SAVE); n.render(SR * 1.5); n.turn(ENC.PRESETS, -1); n.turn(ENC.PRESETS, 1); check(n.knobs().join() === k1, "copied with the pattern");
// recording
m.fine(ENC.K1, 100); m.press(BTN.REC); for (const k of [60, 64, 67]) { m.key(k, 1); m.render(4410); m.key(k, 0); m.render(4410); } m.press(BTN.REC);
r = play(m, 6); check(same(r, [60, 64, 67, 60, 64, 67]), `recorded anew: ROTATE is 0, played as recorded (${r.join(" ")})`);
// RATCHET: struck two or three times in a step; OCTAVE: a leap up or down
{
  const m = ready(); m.press(BTN.SEQ);
  // how often each step is struck: the times the level rises from (nearly) nothing
  const strikes = (n) => { tap(m); const x = m.render(SR / 8 * n), c = Array(n).fill(0); let on = 0; stop(m); for (let i = 0; i + 220 <= x.length; i += 110) { const v = rms(x.subarray(i, i + 220)); if (!on && v > 0.02) on = 1, c[Math.min(n - 1, Math.floor((i + 330) / (SR / 8)))]++; else if (on && v < 0.004) on = 0; } return c; };
  let c = strikes(28); check(c.every((v) => v === 1), `RATCHET 0 %: once a step (${c.join("")})`);
  m.fine(ENC.K3, 100); shot(m, "6-ratchet"); c = strikes(56);
  check(c.every((v) => v === 2 || v === 3) && c.includes(2) && c.includes(3), `100 %: two or three times, each step (${c.join("")})`);
  m.fine(ENC.K3, -50); c = strikes(140); const more = c.filter((v) => v > 1).length; check(more > 45 && more < 95 && c.every((v) => v), `50 %: ${more} of 140 steps`);
  m.fine(ENC.K3, -99); m.fine(ENC.K4, 100); shot(m, "7-octave"); let r = play(m, 56);
  const d = r.map((v, i) => v - P1[i % 14]); check(d.every((v) => Math.abs(v) === 12) && d.includes(12) && d.includes(-12), `OCTAVE 100 %: each an octave up or down (${d.slice(0, 14).join(" ")})`);
  m.fine(ENC.K4, -70); r = play(m, 140); const far = r.filter((v, i) => v !== P1[i % 14]).length; check(far > 20 && far < 65 && r.every((v, i) => (v - P1[i % 14]) % 12 === 0), `30 %: ${far} of 140`);
  m.fine(ENC.K3, 40); const k = m.knobs().join(); m.turn(ENC.PRESETS, 1); check(m.knobs().join() !== k, "pattern 2 has its own"); m.turn(ENC.PRESETS, -1);
  const n = machine(FW, flush(m)); n.press(BTN.SEQ); n.press(BTN.SEQ); check(n.knobs().join() === k, "after a power cycle");
  n.hold(BTN.SEL, 1); n.turn(ENC.PRESETS, 1); n.hold(BTN.SEL, 0); n.press(BTN.SAVE); n.render(SR * 1.5); n.turn(ENC.PRESETS, -1); n.turn(ENC.PRESETS, 1); check(n.knobs().join() === k, "copied with the pattern");
}
// ARP was on: SEQ picks the sequencer, no other page
m.press(BTN.HOME); m.press(BTN.SEQ); const pg = m.knobs().join(); m.hold(BTN.FX, 1); m.keyRaw(22, 1); m.keyRaw(22, 0); m.hold(BTN.FX, 0); m.render(SR / 4);
m.press(BTN.SEQ); check(m.knobs().join() === pg && !(flush(m)[P.arpOn] & 1), "ARP on: the first SEQ press only turns it off");
done();
