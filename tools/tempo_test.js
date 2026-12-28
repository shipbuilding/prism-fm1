// PRISM 2.0: TEMPO RANGE, the tempo wandering between LOW and HIGH
//   node tempo_test.js firmware.wasm [OUTDIR | -]
const { SR, ENC, BTN, machine, check, done, peak } = require("./panel.js");
const FW = process.argv[2], OUT = process.argv[3] === "-" ? "" : process.argv[3];
const shot = (m, n) => { if (OUT) m.shot(`${OUT}/tempo-${n}.png`); };
const page = (m) => { m.press(BTN.HOME); for (let i = 0; i < 3; i++) m.press(BTN.GLO); };
const tap = (m) => { m.X.web_buttons(1 << BTN.PLAY); m.render(64); m.X.web_buttons(0); };
const RNG = 1825;
// the steps' lengths, heard: each onset of a short note
const onsets = (a) => { const r = []; let q = 9999; for (let i = 0; i < a.length; i++) { if (Math.abs(a[i]) > 0.02) { if (q > 1200) r.push(i); q = 0; } else q++; } return r; };
const bpms = (m, sec) => { tap(m); const o = onsets(m.render(SR * sec)).slice(1); // (the first step is one tick short, as in 1.3)
  tap(m); m.render(SR); return o.slice(1).map((v, i) => 60 * SR / (v - o[i]) / 4).filter((v) => v > 35); };
const ready = (st) => { const m = machine(FW, st); m.plain(); m.press(BTN.ENV); m.fine(ENC.K2, -127); m.fine(ENC.K3, -127); m.fine(ENC.K4, -127); m.press(BTN.SEQ); m.fine(ENC.K3, -127); m.turn(ENC.PRESETS, 7); return m; };
const span = (b) => `${Math.min(...b).toFixed(1)} .. ${Math.max(...b).toFixed(1)}`;

const m = ready(), glo = (() => { m.press(BTN.GLO); return m.knobs().join(); })();
let b = bpms(m, 8); check(b.length > 40 && Math.max(...b) - Math.min(...b) < 1.5, `as it comes: one tempo (${span(b)})`);
page(m); shot(m, "1-off"); const first = m.knobs().join(); m.press(BTN.GLO); check(first !== glo && m.knobs().join() === glo, "GLO SYS TMPO, and round");
page(m); m.fine(ENC.K1, -20); m.fine(ENC.K2, 20); b = bpms(m, 4); check(Math.max(...b) - Math.min(...b) < 1.5, "LOW and HIGH alone move nothing");
m.turn(ENC.K3, 1); shot(m, "2-walk"); tap(m); m.render(SR * 13); shot(m, "3-going"); tap(m); m.render(SR);
b = bpms(m, 60); const lo = Math.min(...b), hi = Math.max(...b), jump = Math.max(...b.slice(1).map((v, i) => Math.abs(v - b[i])));
check(lo > 89 && hi < 151 && hi - lo > 25, `WALK: between LOW 90 and HIGH 150 (${span(b)})`);
check(Math.abs(b[0] - 120) < 4 && jump < 5, `it sets out from TEMPO, a little a step (${b[0].toFixed(1)}, at most ${jump.toFixed(1)})`);
const slow = (e) => { page(m); m.turn(ENC.K4, e); const x = bpms(m, 30); let v = 0; for (let i = 1; i < x.length; i++) v += Math.abs(x[i] - x[i - 1]); return v / x.length; };
const f1 = slow(-2), f8 = slow(5); shot(m, "4-8bar"); check(f1 > 4 * f8, `EVERY: 1BEAT restless, 8BAR slow (${f1.toFixed(2)}, ${f8.toFixed(2)} BPM a step)`); page(m); m.turn(ENC.K4, -3);
// the numbers follow
for (const [btn, k, n] of [[BTN.SEQ, 0, "SEQ"], [BTN.ARP, 1, "ARP"]]) { m.press(btn); const seen = new Set(); if (n === "ARP") m.key(60, 1); for (let i = 0; i < 40; i++) { m.render(SR / 4); seen.add(m.knobs()[k]); } if (n === "ARP") m.key(60, 0); shot(m, "5-" + n); check(seen.size > 5, `${n}: the BPM shown moves (${seen.size} in 10 s)`); }
m.press(BTN.ARP); m.render(SR);
// kept; EXT; off again
m.render(SR * 12); const st = m.store(), n = machine(FW, st); page(m); page(n); check(st.slice(RNG, RNG + 3).join() !== "0,0,0" && n.knobs().join() === m.knobs().join(), "after a power cycle");
const bad = st.slice(); bad[RNG + 2] = 255; const g = machine(FW, bad); page(g); check(g.knobs().join() === first, "nonsense there: as it comes");
m.press(BTN.HOME); m.press(BTN.GLO); m.press(BTN.GLO); m.turn(ENC.K2, 1); m.press(BTN.GLO); shot(m, "6-ext"); m.press(BTN.SEQ); const e = m.knobs()[0]; m.render(SR * 5); check(m.knobs()[0] === e, "SYNC EXT: no range");
m.press(BTN.HOME); m.press(BTN.GLO); m.press(BTN.GLO); m.turn(ENC.K2, -1); page(m); m.turn(ENC.K3, -1); b = bpms(m, 6); check(Math.max(...b) - Math.min(...b) < 1.5 && Math.abs(b[3] - 120) < 1, `OFF: TEMPO again (${span(b)})`);
// the effects in time: a held sine through them while it wanders fast; a click is a jump of the 3rd difference
for (const [ty, name] of [[1, "DELAY"], [2, "TAPE"], [9, "PAN"]]) for (const time of [2, 9]) {
  const run = (walk) => { const q = machine(FW); q.plain(); q.press(BTN.FX); q.turn(ENC.K1, ty); q.fine(ENC.K2, -127); q.fine(ENC.K2, time); q.fine(ENC.K3, -127); q.fine(ENC.K3, 60); q.fine(ENC.K4, 127);
    page(q); q.fine(ENC.K1, -70); q.fine(ENC.K2, 110); q.turn(ENC.K4, -2); if (walk) q.turn(ENC.K3, 1); q.press(BTN.HOME); q.key(60, 1); q.render(SR * 6); const a = q.render(SR * 20); let v = 0; for (let i = 3; i < a.length; i++) v = Math.max(v, Math.abs(a[i] - 3 * a[i - 1] + 3 * a[i - 2] - a[i - 3])); return [v, peak(a)]; };
  const [c0, p0] = run(0), [c1, p1] = run(1); check(c1 < Math.max(c0 * 1.5, 0.0015) && p1 < 0.5, `${name} (TIME ${time}): no click (${c1.toFixed(5)}, steady ${c0.toFixed(5)}; peak ${p1.toFixed(2)}, ${p0.toFixed(2)})`);
}
done();
