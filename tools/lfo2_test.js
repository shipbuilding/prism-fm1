// PRISM 2.0: the second LFO, SYNC in its new place, the filter's picture under modulation, CRUSH's picture
//   node lfo2_test.js firmware.wasm [OUTDIR | -] [a PRI8 trial's firmware.wasm]
const { SR, ENC, BTN, rms, peak, machine, check, done } = require("./panel.js");
const FW = process.argv[2], OUT = process.argv[3] === "-" ? "" : process.argv[3], OLD = process.argv[4];
const shot = (m, n) => { if (OUT) m.shot(`${OUT}/${n}.png`); };
const set = (m, k, v) => { m.fine(k, -127); m.fine(k, v); };
const tab = (m) => m.area(0, 150, 240, 172), mid = (m) => m.area(0, 64, 240, 146);
const lfo = (m, n) => { m.press(BTN.HOME); for (let i = 0; i <= n; i++) m.press(BTN.LFO); }; // 0 LFO1, 1 SHP1, 2 LFO2, 3 SHP2
const route = (m, r, src, dst, amt) => { m.press(BTN.EDIT); m.fine(ENC.K1, -8); if (r) m.fine(ENC.K1, r); m.fine(ENC.K2, -12); if (src) m.fine(ENC.K2, src); m.fine(ENC.K3, -14); if (dst) m.fine(ENC.K3, dst); m.fine(ENC.K4, -127); m.fine(ENC.K4, -127); m.fine(ENC.K4, 127 + 2 * amt); };
const env = (a, n) => { const r = []; for (let i = 0; i + n <= a.length; i += n) r.push(rms(a.subarray(i, i + n))); return r; };
const cycles = (a) => { const e = env(a, 441), mn = Math.min(...e), mx = Math.max(...e), hi = mn + (mx - mn) * 0.65, lo = mn + (mx - mn) * 0.35; let up = 0, n = 0; for (const v of e) { if (!up && v > hi) up = 1, n++; else if (up && v < lo) up = 0; } return mx > mn * 1.5 ? n : 0; };

{ // the pages
  const m = machine(FW), seen = [];
  for (let i = 0; i < 5; i++) { m.press(BTN.LFO); seen.push(tab(m)); }
  check(new Set(seen.slice(0, 4)).size === 4 && seen[4] === seen[0], "LFO: four pages, and round");
  m.hold(BTN.SEL, 1); m.press(BTN.LFO); m.hold(BTN.SEL, 0); const a = tab(m);
  m.press(BTN.LFO); const b = tab(m);
  m.hold(BTN.SEL, 1); m.press(BTN.LFO); m.hold(BTN.SEL, 0); const c = tab(m);
  check(a === seen[2] && b === seen[3] && c === seen[1], "SEL + LFO: the other LFO, the same kind of page");
  lfo(m, 0); const one = m.knobs().join(); lfo(m, 1); const shp = m.knobs().join();
  lfo(m, 2); const h = m.area(0, 0, 240, 62); set(m, ENC.K1, 80); set(m, ENC.K2, 100); m.fine(ENC.K3, 2); m.fine(ENC.K4, 4); m.render(SR * 2); shot(m, "lfo2");
  check(m.area(0, 0, 240, 62) !== h, "it is the sound's: unsaved");
  const two = m.knobs(); lfo(m, 3); m.fine(ENC.K2, 1); set(m, ENC.K3, 64); set(m, ENC.K4, 30); shot(m, "shp2"); const s2 = m.knobs();
  check(two[3].length === s2[0].length && two[3] === s2[0], "SHAPE on LFO2 is SHP2's");
  lfo(m, 0); shot(m, "lfo1"); check(m.knobs().join() === one, "LFO1's knobs stay"); lfo(m, 1); shot(m, "shp1"); check(m.knobs().join() === shp, "and its shape's");
  m.saveSound(); m.render(SR * 12);
  const n = machine(FW, m.store()); lfo(n, 2); check(n.knobs().join() === two.join(), "saved: LFO2"); lfo(n, 3); check(n.knobs().join() === s2.join(), "and SHP2");
}
{ // what it does: AMP by the matrix, each LFO at its own rate
  const mk = (s1, s2) => { const m = machine(FW); m.plain(); lfo(m, 0); set(m, ENC.K1, 60); lfo(m, 2); set(m, ENC.K1, 80); route(m, 0, s1, 6, 63); if (s2) route(m, 1, s2[0], s2[1], s2[2]); m.key(60, 1); m.render(SR); return m; };
  const c1 = cycles(mk(1).render(SR * 6)), m2 = mk(2), c2 = cycles(m2.render(SR * 6));
  route(m2, 0, 2, 6, 63); shot(m2, "mtx-lfo2");
  check(c1 >= 5 && c1 <= 8 && c2 >= 18 && c2 <= 22, `LFO1 at RATE 60: ${c1} swings in 6 s; LFO2 at 80: ${c2}`);
  const f = cycles(mk(2, [6 + 1, 9, 63]).render(SR * 6)); // MODWH at 0
  const m = mk(2, [7, 9, 40]); m.X.web_midi_in(0xb0, 1, 127); m.render(SR / 4); const g = cycles(m.render(SR));
  check(Math.abs(f - c2) < 2 && g > 15, `LFO2 HZ: the mod wheel makes it faster (${f} in 6 s; ${g} in 1 s)`);
}
{ // its own target, KEYSYNC, FADE
  const base = (i, t) => { const m = machine(FW); m.plain(); lfo(m, i ? 2 : 0); set(m, ENC.K1, 70); set(m, ENC.K2, 60); m.fine(ENC.K3, -12); if (t) m.fine(ENC.K3, t); lfo(m, i ? 3 : 1); m.fine(ENC.K1, -9); m.fine(ENC.K2, 1); if (!i) m.render(4410 * 4); m.key(60, 1); return m.render(SR * 2); };
  for (const [t, n] of [[0, "TIMBRE"], [2, "CUTOFF"], [5, "VIBRATO"]]) { const a = base(0, t), b = base(1, t); let d = 0; a.forEach((v, i) => { d = Math.max(d, Math.abs(v - b[i])); }); check(d < 2e-3 && rms(a) > 0.01, `DEST ${n}: as LFO1 does it (${d.toExponential(1)})`); }
}
{ // SYNC in GLO's second page
  const m = machine(FW); m.press(BTN.GLO); m.press(BTN.GLO); shot(m, "sys-int"); const a = m.knobs(), mm = mid(m);
  m.turn(ENC.K2, 1); shot(m, "sys-ext"); const b = m.knobs();
  check(a[1] !== b[1] && a[0] === b[0] && mid(m) === mm, "GLO, GLO: KNOB2 is SYNC, EXT");
  m.press(BTN.SEQ); shot(m, "seq-ext"); const e = m.knobs(); m.render(SR * 12); check(m.store()[1548 + 3] >= 64, "kept");
  m.press(BTN.GLO); m.press(BTN.GLO); m.turn(ENC.K2, -1); m.press(BTN.SEQ); m.fine(ENC.K4, 2); shot(m, "seq"); check(m.knobs()[0] !== e[0], "SEQ's TEMPO says EXT, and the tempo again");
}
{ // the filter's picture
  const go = (f, n) => { const m = machine(FW); m.plain(); f(m); m.press(BTN.LFO); m.press(BTN.HOME); m.press(BTN.HOME); m.fine(ENC.K1, 1); set(m, ENC.K3, 50); m.render(SR / 2); const rest = mid(m); shot(m, n + "-rest"); m.key(60, 1); const p = []; for (let i = 0; i < 12; i++) { m.render(5000); p.push(mid(m)); if (i === 1 || i === 7) shot(m, n + "-" + i); } m.key(60, 0); m.render(SR * 10); return [rest, p, mid(m)]; };
  const plain = go((m) => { m.press(BTN.LFO); set(m, ENC.K4, 0); }, "filt-plain"); check(plain[1].every((x) => x === plain[0]), "nothing on it: the curve stands still");
  const e = go((m) => { m.press(BTN.ENV); set(m, ENC.K2, 95); set(m, ENC.K3, 0); m.press(BTN.LFO); set(m, ENC.K4, 90); }, "filt-env");
  check(new Set(e[1]).size > 8 && e[2] === e[0], "ENV>F: it follows the envelope, and rests at the knob");
  const l = go((m) => { lfo(m, 2); set(m, ENC.K1, 70); route(m, 0, 2, 2, 40); route(m, 1, 2, 3, 63); }, "filt-lfo2"); check(new Set(l[1]).size > 8, "LFO2 on CUTOFF and RESO by the matrix");
  const t = go((m) => { lfo(m, 2); set(m, ENC.K1, 70); set(m, ENC.K2, 80); m.fine(ENC.K3, 2); }, "filt-target"); check(new Set(t[1]).size > 8, "LFO2's DEST CUTOFF");
}
{ // CRUSH's picture
  const m = machine(FW); m.press(BTN.FX); m.fine(ENC.K1, -12); m.fine(ENC.K1, 5); set(m, ENC.K4, 100);
  const pic = []; for (const [a, b, n] of [[0, 0, "clean"], [60, 40, "mid"], [127, 0, "bits"], [0, 127, "rate"], [127, 127, "all"]]) { set(m, ENC.K2, a); set(m, ENC.K3, b); pic.push(mid(m)); shot(m, "crush-" + n); }
  check(new Set(pic).size === 5, "CRUSH: BITS and RATE each change the picture");
}
if (OLD) {
  const E = (x) => { const r = []; for (let i = 0; i + 2205 <= x.length; i += 2205) { let s = 0, d = 0; for (let j = i + 1; j < i + 2205; j++) s += x[j] ** 2, d += (x[j] - x[j - 1]) ** 2; r.push(Math.sqrt(s / 2205), Math.sqrt(d / 2205) * 5); } return r; };
  const far = ([a, b]) => { let v = 0; a.forEach((x, i) => { const p = E(x), q = E(b[i]); p.forEach((e, k) => { if (e > 1e-3) v = Math.max(v, Math.abs(q[k] / e - 1)); }); }); return v; };
  const o = machine(OLD); o.own8(); o.press(BTN.FX); o.fine(ENC.K1, -12); o.fine(ENC.K1, 9); // PAN
  o.press(BTN.HOME); o.press(BTN.HOME); o.fine(ENC.K1, 5); o.press(BTN.ENV); o.press(BTN.ENV); o.fine(ENC.K2, 20); // LADDER, an envelope of its own
  o.press(BTN.HOME); o.saveSound(); o.render(SR * 12);
  const s = o.store(), a = machine(OLD, s), b = machine(FW, s); let same = true;
  for (let p = 0; p < 8; p++) { const r = [a, b].map((m) => { m.key(60, 1); const u = m.render2(SR); m.key(60, 0); const v = m.render2(SR); m.turn(ENC.PRESETS, 1); return [u, v].flat(); }); if (far(r) > 0.06) same = false, console.log("     preset " + (p + 1) + " differs"); }
  check(same, `a 2.0 trial's save (${s.length} bytes) is read: the eight presets sound the same (level and brightness within 6 %)`);
}
done();
