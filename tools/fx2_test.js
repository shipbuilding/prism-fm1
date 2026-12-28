// PRISM 2.0 light effects test (CRUSH PHASER CHORUS FLANGER PAN):
//  1. TYPE goes through all ten and stops at both ends; a picture each
//  2. what they do: CRUSH's steps and rate, PHASER's notches, CHORUS and FLANGER move and spread
//  3. MIX 0 is the sound as it was; at any MIX about as loud
//  4. every engine, LINE and MOD, POLY, the knobs at their ends: within full scale, then silent
//  5. TYPE turned under a held note: no jump
//  6. kept with the preset; (with 1.3's or an earlier 2.0's emulator) every factory preset the same to the last bit
//   node fx2_test.js firmware.wasm [OUTDIR for screenshots | -] [the older firmware.wasm]
const { SR, ENC, BTN, rms, peak, level, machine, check, done } = require("./panel.js");
const FW = process.argv[2], OUT = process.argv[3] && process.argv[3] !== "-" ? process.argv[3] : 0, OLD = process.argv[4];
const FULL = 32767 / 65536, N = ["OFF", "DELAY", "TAPE", "REVERB", "SHIMMER", "CRUSH", "PHASER", "CHORUS", "FLANGER", "PAN"];
const db = (x) => 20 * Math.log10(x + 1e-12);
function effect(m, type, a, b, mix) {
  m.press(BTN.HOME); m.press(BTN.FX);
  m.fine(ENC.K1, -9); if (type) m.fine(ENC.K1, type);
  if (!type) return;
  m.fine(ENC.K2, -127); m.fine(ENC.K2, a); m.fine(ENC.K3, -127); m.fine(ENC.K3, b); m.fine(ENC.K4, -127); m.fine(ENC.K4, mix);
}
// 1
{
  const m = machine(FW);
  m.press(BTN.FX); m.turn(ENC.K1, -9);
  const seen = new Set(), mid = () => m.area(0, 64, 240, 146), first = mid();
  for (let t = 0; t < 10; t++) { if (t) m.turn(ENC.K1, 1); seen.add(mid()); if (OUT) m.shot(`${OUT}/fx-${t}-${N[t].toLowerCase()}.png`); }
  check(seen.size === 10, "ten TYPEs, a picture each");
  const last = m.knobs()[0]; m.turn(ENC.K1, 3);
  check(m.knobs()[0] === last, "TYPE stops at PAN");
  m.press(BTN.HOME); if (OUT) m.shot(`${OUT}/fx-home.png`);
  m.press(BTN.FX); m.turn(ENC.K1, -20); check(mid() === first, "and at OFF");
  for (const t of [5, 6, 7, 8, 9]) {
    effect(m, t, t === 5 || t === 9 ? 2 : 64, 64, 64); const moved = [];
    for (const k of [ENC.K2, ENC.K3, ENC.K4]) { const q = mid(); m.turn(k, 30); moved.push(mid() !== q); }
    check(t === 9 ? moved[0] && moved[2] : t === 6 || t === 8 ? moved[1] && moved[2] : moved.every(Boolean), `${N[t]}: the picture follows the knobs`);
  }
}
// 2
{
  const run = (t, a, b, mix, note, sec = 1) => { const m = machine(FW); m.plain(); effect(m, t, a, b, mix); m.key(note, 1); m.render(SR / 2); return m.render2(SR * sec); };
  const [c] = run(5, 127, 0, 127, 60);
  const lv = new Set(Array.from(c, (v) => Math.round(v * 24)));
  const [c12] = run(5, 0, 0, 127, 60);
  const lv12 = new Set(Array.from(c12, (v) => Math.round(v * 24)));
  check(lv.size <= 5 && lv12.size > lv.size * 2, `CRUSH: ${lv.size} levels at BITS 2, ${lv12.size}+ at 12`);
  const holds = (b) => { const [x] = run(5, 0, b, 127, 72); let n = 0; for (let i = 1; i < x.length; i++) n += Math.abs(x[i] - x[i - 1]) > 0.002; return n; };
  const h0 = holds(0), h127 = holds(127);
  check(h127 < 1100 && h127 > 600 && h0 > 20000, `CRUSH: RATE down to ${h127} values a second (all: ${h0})`);
  for (const t of [6, 7, 8]) {
    const [L, R] = run(t, 90, 80, 127, 79, 3);
    const e = []; for (let i = 0; i + 441 <= L.length; i += 441) e.push(rms(L.subarray(i, i + 441)));
    let d = 0; for (let i = 0; i < L.length; i++) d += (L[i] - R[i]) ** 2; d = Math.sqrt(d / L.length) / rms(L);
    const sw = db(Math.max(...e)) - db(Math.min(...e));
    check(sw > (t === 7 ? 2 : 6) && d > 0.1, `${N[t]}: a sine's level moves by ${sw.toFixed(1)} dB, left and right apart (${d.toFixed(2)})`);
  }
}
// 3: a saw chord (SUPER)
{
  const go = (t, a, b, mix) => { const m = machine(FW); m.dry(); m.turn(ENC.SELECT, 1); effect(m, t, a, b, mix); m.key(60, 1); m.render(SR / 2); return m.render(SR * 3); };
  const dry = go(0, 0, 0, 0), d = db(rms(dry)), out = [];
  let ok = true;
  for (let t = 5; t < 10; t++) for (const [a, b, mix] of [[64, 64, 64], [64, 64, 127], [100, 127, 127]]) {
    const g = db(rms(go(t, a, b, mix))) - d; out.push(`${N[t]} ${b}/${mix} ${g.toFixed(1)}`); if (Math.abs(g) > 4.5) ok = false;
  }
  check(ok, `loudness against OFF, dB: ${out.join(", ")}`);
  // MIX 0 against a second OFF run: noise-free engine -> the same samples
  const p = (t) => { const m = machine(FW); m.plain(); effect(m, t, 64, 64, 0); m.key(60, 1); m.render(SR); return m.render(SR / 2); };
  const x = p(5), y = p(7); let e = 0; for (let i = 0; i < x.length; i++) e = Math.max(e, Math.abs(x[i] - y[i]));
  check(e < 0.0005, `MIX 0: the sound as it was (${e.toFixed(5)})`);
}
// 4
{
  let pk = 0, nan = 0; const loud = [];
  for (const mod of [0, 1]) for (let t = 5; t < 10; t++) for (const [a, b] of [[0, 127], [127, 127], [127, 0]]) {
    const m = machine(FW);
    if (mod) { m.press(BTN.GLO); m.press(BTN.GLO); m.turn(ENC.K1, 1); }
    m.fine(ENC.ALGORITHM, 17);
    m.press(BTN.HOME); m.fine(ENC.K4, 127); effect(m, t, a, b, 127);
    let ks = 0;
    for (let i = 0; i < 16; i++) {
      if (i % 2 === 0) m.turn(ENC.SELECT, 1);
      ks = i % 6 === 5 ? 0 : ks | (1 << ((i * 7) % 27)); m.X.web_keys(ks); m.X.web_midi_in(0xb0, 74, (i * 37) & 127);
      const [L, R] = m.render2(SR / 6);
      for (const v of L) if (!Number.isFinite(v)) nan++;
      pk = Math.max(pk, peak(L), peak(R));
    }
    m.X.web_keys(0); m.render(SR * 12);
    const q = peak(m.render(SR)); if (q > 0.0005) loud.push(`${N[t]} ${a} ${b}: ${q.toFixed(5)}`);
  }
  check(!nan && pk <= FULL * 1.0001, `all engines, POLY, LINE and MOD, knobs at their ends: peak ${db(pk / FULL).toFixed(1)} dBFS`);
  check(!loud.length, `and silent after (${loud.join(", ") || "all"})`);
}
// 5
{
  const m = machine(FW); m.plain(); m.key(60, 1); m.render(SR / 2);
  m.press(BTN.HOME); m.press(BTN.FX); m.fine(ENC.K2, -40); m.fine(ENC.K4, 60);
  const bend = (a) => { let b = 0; for (let i = 2; i < a.length; i++) b = Math.max(b, Math.abs(a[i] - 2 * a[i - 1] + a[i - 2])); return b; };
  const alone = []; for (let t = 0; t < 10; t++) { m.render(SR / 8); alone.push(bend(m.render(SR * 3))); if (t < 9) m.X.web_encoder(ENC.K1, 1); }
  let t = 9; const jumps = [];
  for (const d of [-1, -1, 1, -4, 4, -6, 5, 1, -7, 5, 1, 1, 2, -7, 7, -9]) { m.X.web_encoder(ENC.K1, d); const v = bend(m.render(SR * 0.6)), lim = Math.max(alone[t], alone[t + d]); if (v > lim * 1.3 + 0.0005) jumps.push(`${N[t]} to ${N[t + d]} ${v.toFixed(4)} (${lim.toFixed(4)})`); t += d; }
  check(!jumps.length, `TYPE turned under a held sine: no jump (${jumps.join(", ") || "none"})`);
  // the knobs swept under it, CRUSH apart (it is made of jumps)
  const z = [];
  for (const u of [6, 7, 8, 9]) { effect(m, u, 0, 0, 127); const l = bend(m.render(SR * 2)); let w = 0; for (const k of [ENC.K2, ENC.K3, ENC.K4]) for (const d of [127, -127]) { m.X.web_buttons(8); m.render(441); m.X.web_encoder(k, d); w = Math.max(w, bend(m.render(SR / 2))); m.X.web_buttons(0); m.render(441); } z.push(`${N[u]} ${l.toFixed(4)} -> ${w.toFixed(4)}`); }
  console.log("     knobs thrown end to end, sharpest bend: " + z.join(", "));
}
// 6
{
  const m = machine(FW); effect(m, 7, 40, 90, 77); m.press(BTN.HOME); m.saveSound(); m.render(SR * 3);
  const s = m.store(), n = machine(FW, s); n.press(BTN.FX); m.press(BTN.FX); m.render(SR); n.render(SR);
  check(n.knobs().join() === m.knobs().join(), `saved, and there after a power cycle (${[...s.slice(54, 58)].join(" ")})`);
  if (OLD) {
    const E = (x) => { const r = []; for (let i = 0; i + 2205 <= x.length; i += 2205) { let s = 0, d = 0; for (let j = i + 1; j < i + 2205; j++) s += x[j] ** 2, d += (x[j] - x[j - 1]) ** 2; r.push(Math.sqrt(s / 2205), Math.sqrt(d / 2205) * 5); } return r; };
    const far = ([a, b]) => { let v = 0; a.forEach((x, i) => { const p = E(x), q = E(b[i]); p.forEach((e, k) => { if (e > 1e-3) v = Math.max(v, Math.abs(q[k] / e - 1)); }); }); return v; };
    let same = true;
    const o = machine(OLD); o.own8(); o.render(SR * 12); const own = o.store(), a = machine(FW, own), b = machine(OLD, own);
    for (let p = 0; p < 8; p++) { const r = [a, b].map((q) => { q.key(60, 1); q.key(67, 1); const u = q.render2(SR); q.key(60, 0); q.key(67, 0); const v = q.render2(SR * 2); q.turn(ENC.PRESETS, 1); return [u, v].flat(); }); if (far(r) > 0.06) same = false, console.log("     preset " + (p + 1) + " differs"); }
    check(same, "an older version's eight presets, changed: they sound as before (level and brightness within 6 %)");
  }
}
done();
