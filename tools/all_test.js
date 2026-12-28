// PRISM 2.0: the filter's own envelope, LADDER, TAPE, PAN, the matrix on the effect
//  1. ENV again: the filter's envelope, the same as ENV until a knob turns; SEL + ENV: the same again; kept by SAVE
//  2. it does its own thing: a held note closes while the level stays; the same values sound the same
//  3. LADDER: thicker and ringing with RESO, in tune with CUTOFF, silent after the note at any RESO
//  4. TAPE: repeats a TIME apart, each darker, wavering; a new TIME winds the pitch; it dies away
//  5. PAN: side to side at the tempo's rate, as loud all the way; PLAY starts it again
//  6. the matrix on the effect: LFO on MIX, MODWH on the knobs, for every TYPE, within full scale; nothing after
//  7. (with an earlier 2.0 trial) its save is read: the same sound, the effect and DIR with it
//  8. ARP or SEQ: the one picked last, whichever way
//   node all_test.js firmware.wasm [OUTDIR for screenshots | -] [the trial's firmware.wasm]
const { SR, ENC, BTN, hz, rms, peak, level, machine, check, done } = require("./panel.js");
const FW = process.argv[2], OUT = process.argv[3] && process.argv[3] !== "-" ? process.argv[3] : 0, OLD = process.argv[4];
const shot = (m, n) => { if (OUT) m.shot(`${OUT}/${n}.png`); };
const FULL = 32767 / 65536, db = (x) => 20 * Math.log10(x + 1e-12);
const N = ["OFF", "DELAY", "TAPE", "REVERB", "SHIMMER", "CRUSH", "PHASER", "CHORUS", "FLANGER", "PAN"];
function effect(m, type, a, b, mix) {
  m.press(BTN.HOME); m.press(BTN.FX); m.fine(ENC.K1, -12); if (type) m.fine(ENC.K1, type);
  if (!type) return;
  m.fine(ENC.K2, -127); m.fine(ENC.K2, a); m.fine(ENC.K3, -127); m.fine(ENC.K3, b); m.fine(ENC.K4, -127); m.fine(ENC.K4, mix);
}
const set = (m, k, v) => { m.fine(k, -127); m.fine(k, v); };
const bright = (a) => { let d = 0, e = 0; for (let i = 1; i < a.length; i++) d += (a[i] - a[i - 1]) ** 2, e += a[i] ** 2; return Math.sqrt(d / (e + 1e-12)); };
const env = (a, w) => { const r = []; for (let i = 0; i + w <= a.length; i += w) r.push(rms(a.subarray(i, i + w))); return r; };
function saw() { // SUPER as one bright saw, UNISON, no modulation, no effect, attack 0, sustain full
  const m = machine(FW); m.plain(); m.turn(ENC.SELECT, 1); m.press(BTN.LFO); m.press(BTN.HOME); m.fine(ENC.K1, -127); m.fine(ENC.K2, -127); m.fine(ENC.K3, 127); return m;
}
const envf = (m, v) => { m.press(BTN.LFO); set(m, ENC.K4, v); m.press(BTN.HOME); };
// 1
{
  const m = machine(FW);
  m.press(BTN.ENV); const k0 = m.knobs().join(), pic = m.area(0, 64, 240, 146);
  m.press(BTN.ENV); shot(m, "fenv-same");
  check(m.knobs().join() === k0 && m.area(0, 64, 240, 146) !== pic, "ENV again: the filter's envelope, showing ENV's values");
  const same = m.area(0, 64, 240, 146);
  m.turn(ENC.K3, -20); shot(m, "fenv-own");
  check(m.knobs().join() !== k0 && m.area(0, 64, 240, 146) !== same, "a knob turns: its own");
  const own = m.knobs().join();
  m.press(BTN.ENV); check(m.knobs().join() === k0, "ENV's own values are as they were");
  m.press(BTN.ENV); m.saveSound(); m.render(SR * 12);
  const n = machine(FW, m.store()); n.press(BTN.ENV); n.press(BTN.ENV);
  check(n.knobs().join() === own, "kept by SAVE through a power cycle");
  m.hold(BTN.SEL, 1); m.press(BTN.ENV); m.hold(BTN.SEL, 0);
  check(m.knobs().join() === k0 && m.area(0, 64, 240, 146) === same, "SEL + ENV: the same as ENV again");
}
// 2
{
  const go = (own) => {
    const m = saw(); m.press(BTN.HOME); set(m, ENC.K3, 30); envf(m, 100);
    if (own) { m.press(BTN.ENV); m.press(BTN.ENV); set(m, ENC.K1, 0); set(m, ENC.K2, own === 2 ? 95 : 0); set(m, ENC.K3, own === 2 ? 0 : 127); }
    m.key(60, 1); return m.render(SR * 2);
  };
  const a = go(0), b = go(2), h = SR / 10, B = (x, s) => bright(x.subarray(s * SR, s * SR + h));
  check(B(b, 0) > B(b, 1.5) * 2.5 && B(a, 1.5) > B(a, 0) * 0.8, `a held note: the filter closes by itself (${B(b, 0).toFixed(3)} -> ${B(b, 1.5).toFixed(3)}), without it stays (${B(a, 0).toFixed(3)} -> ${B(a, 1.5).toFixed(3)})`);
  check(rms(b.subarray(SR * 1.5)) > 0.003, "and the note is still there");
  const two = (own) => { const m = saw(); m.press(BTN.ENV); set(m, ENC.K1, 50); set(m, ENC.K2, 60); set(m, ENC.K3, 40); set(m, ENC.K4, 60); set((m.press(BTN.HOME), m), ENC.K3, 20); envf(m, 110); if (own) { m.press(BTN.ENV); m.press(BTN.ENV); m.fine(ENC.K1, 1); m.fine(ENC.K1, -1); } m.key(60, 1); const u = m.render(SR); m.key(60, 0); return [u, m.render(SR / 2)]; };
  const [p, pr] = two(0), [q, qr] = two(1), diff = (x, y) => Math.max(...env(x, 2205).map((v, i) => Math.abs(db(v + 1e-3) - db(env(y, 2205)[i] + 1e-3))));
  check(diff(p, q) < 1.5 && diff(pr, qr) < 4, `the same four values: the same shape (within ${diff(p, q).toFixed(1)}, ${diff(pr, qr).toFixed(1)} dB)`);
  const m = saw(); set(m, ENC.K3, 10); envf(m, 127); m.press(BTN.ENV); m.press(BTN.ENV); set(m, ENC.K1, 0); set(m, ENC.K2, 40); set(m, ENC.K3, 0); set(m, ENC.K4, 0);
  m.press(BTN.SEQ); m.press(BTN.PLAY); m.render(SR); check(peak(m.render(SR)) <= FULL, "and in the sequencer"); m.press(BTN.PLAY);
}
// 3
{
  const go = (cut, res, note, vel) => { const m = vel ? machine(FW) : saw(); if (vel) m.plain(); envf(m, 0); m.press(BTN.LFO); m.press(BTN.HOME); m.press(BTN.HOME); m.fine(ENC.K1, -9); m.fine(ENC.K1, 5); set(m, ENC.K3, cut); set(m, ENC.K4, res); m.render(4410); if (cut === 64 && res === 90) shot(m, "ladder"); m.X.web_midi_in(0x90, note, vel || 100); m.render(SR / 2); return m; };
  const loud = [0, 40, 80, 110, 127].map((r) => rms(go(64, r, 40).render(SR)));
  check(loud.every((v) => Math.abs(db(v / loud[0])) < 9), `RESO 0 40 80 110 127: the level stays, dB ${loud.map((v) => db(v / loud[0]).toFixed(1)).join(" ")}`);
  const out = []; let ok = true;
  for (const c of [40, 64, 90, 110]) { // it sings at CUTOFF's own pitch
    const m = go(c, 127, 24, 60), f = hz(12 + Math.floor(c * 115 / 127)), a = m.render(SR); let b = 0, bl = 0;
    for (let k = -80; k <= 80; k++) { const g = f * 2 ** (k / 240), l = level(a, g); if (l > bl) bl = l, b = k * 5; }
    out.push(`${f.toFixed(0)} Hz ${b > 0 ? "+" : ""}${b}`); if (Math.abs(b) > 60) ok = false;
  }
  check(ok, `at RESO 127 it sings at CUTOFF, cents off: ${out.join(", ")}`);
  let q = 0; for (const r of [100, 127]) for (const c of [10, 64, 127]) { const m = go(c, r, 60); m.X.web_midi_in(0x80, 60, 0); m.render(SR * 2); q = Math.max(q, peak(m.render(SR / 4))); }
  check(q < 1e-4, `silent after the note (${q.toExponential(1)})`);
}
// 4
{
  const burst = (m) => { m.key(72, 1); m.render(2000); m.key(72, 0); };
  const pick = (m) => { m.press(BTN.ENV); set(m, ENC.K4, 0); };
  const m = saw(); pick(m); effect(m, 2, 5, 100, 127); m.render(SR); shot(m, "fx-tape");
  burst(m); const a = m.render(SR * 2), e = env(a, 441), at = [];
  const T = 0.25, B = []; let ok = true;
  for (let k = 1; k <= 5; k++) { const i0 = Math.round((k * T - 0.0554 - 0.03) * SR), s = a.subarray(i0, i0 + Math.round(0.09 * SR)); B.push(bright(s)); at.push(rms(s)); }
  const gap = rms(a.subarray(Math.round((1.5 * T - 0.0554 - 0.02) * SR), Math.round((1.5 * T - 0.0554 + 0.03) * SR)));
  check(at[0] > gap * 5 && at.every((v, i) => !i || v < at[i - 1]), `TAPE 1/8 at 120: repeats 250 ms apart, each softer (${at.map((v) => db(v).toFixed(0)).join(" ")} dB)`);
  check(B.every((v, i) => !i || v < B[i - 1]), `each darker (${B.map((v) => v.toFixed(2)).join(" ")})`);
  const pitchAt = (x) => { const f0 = hz(72); let b = 0, bl = 0; for (let k = -1200; k <= 1200; k += 10) { const l = level(x, f0 * 2 ** (k / 1200)); if (l > bl) bl = l, b = k; } return b; };
  const n = machine(FW); n.plain(); effect(n, 2, 8, 0, 127); n.key(72, 1); n.render(SR * 2); n.key(72, 0); n.render(SR * 0.12);
  const still = pitchAt(n.render(4410)); n.X.web_buttons(8); n.render(441); n.X.web_encoder(ENC.K2, -3); const wind = pitchAt(n.render(4410)); n.X.web_buttons(0);
  check(Math.abs(still) < 20 && wind > 150, `a shorter TIME winds the pitch up (${still} -> ${wind} cents)`);
}
// 5
{
  const m = machine(FW); m.plain(); effect(m, 9, 4, 0, 127); m.render(4410); shot(m, "fx-pan"); // 1/4 at 120: twice a second
  m.key(60, 1); m.render(SR / 4);
  const [L, R] = m.render2(SR * 4), l = env(L, 2205), r = env(R, 2205), side = l.map((v, i) => (r[i] - v) / (r[i] + v)), pw = l.map((v, i) => Math.hypot(v, r[i]));
  let turns = 0; for (let i = 1; i < side.length; i++) turns += side[i - 1] < 0 && side[i] >= 0;
  check(Math.max(...side) > 0.85 && Math.min(...side) < -0.85 && turns === 8, `PAN 1/4 at 120: all the way across, ${turns} times in 4 s`);
  check(db(Math.max(...pw) / Math.min(...pw)) < 1, `as loud all the way (within ${db(Math.max(...pw) / Math.min(...pw)).toFixed(2)} dB)`);
  effect(m, 9, 4, 127, 127); shot(m, "fx-pan-square");
  const [A, B] = m.render2(SR * 2); const s2 = env(A, 882).map((v, i) => { const w = env(B.subarray(i * 882, i * 882 + 882), 882)[0]; return Math.abs(w - v) / (w + v); });
  check(s2.filter((v) => v > 0.8).length > s2.length * 0.8, "SHAPE 127: a switch, nearly always on one side");
}
// 6
{
  const route = (m, src, dst, amt) => { m.press(BTN.EDIT); m.fine(ENC.K1, -7); m.fine(ENC.K2, -10); m.fine(ENC.K2, src); m.fine(ENC.K3, -13); m.fine(ENC.K3, dst); m.fine(ENC.K4, -127); m.fine(ENC.K4, -127); m.fine(ENC.K4, 127 + 2 * amt); };
  const m = machine(FW); m.plain(); effect(m, 5, 8, 100, 0); m.press(BTN.LFO); set(m, ENC.K1, 60);
  route(m, 1, 12, 63); m.fine(ENC.K1, 1); shot(m, "mtx-fx-mix");
  m.key(60, 1); m.render(SR / 2);
  const e = env(m.render(SR * 4), 1024).length, b = []; for (let i = 0; i < 60; i++) b.push(bright(m.render(1470)));
  check(e && Math.max(...b) > Math.min(...b) * 2, `LFO on MIX: CRUSH comes and goes (${Math.min(...b).toFixed(3)} .. ${Math.max(...b).toFixed(3)})`);
  let pk = 0, bad = 0; const left = [];
  for (let t = 1; t < 10; t++) for (const dst of [9, 10, 11]) {
    const q = machine(FW); q.fine(ENC.ALGORITHM, 17); effect(q, t, 64, 80, 80); q.press(BTN.LFO); set(q, ENC.K1, 110); route(q, 1, dst, 63); if (dst === 10 && t === 2) shot(q, "mtx-fx-time");
    for (const k of [48, 60, 67, 74]) q.X.web_midi_in(0x90, k, 127);
    for (const x of q.render2(SR * 1.5)) for (const v of x) { if (!Number.isFinite(v)) bad++; pk = Math.max(pk, Math.abs(v)); }
    for (const k of [48, 60, 67, 74]) q.X.web_midi_in(0x80, k, 0);
    q.render(SR * 14); const z = peak(q.render(SR)); if (z > 0.002) left.push(`${N[t]} ${dst} ${z.toFixed(4)}`);
  }
  check(!bad && pk <= FULL * 1.0001, `a fast LFO on each knob of each TYPE: peak ${db(pk / FULL).toFixed(1)} dBFS`);
  check(!left.length, `and silent after (${left.join(", ") || "all"})`);
}
// 7
if (OLD) {
  const o = machine(OLD); o.own8(); o.press(BTN.FX); o.fine(ENC.K1, -9); o.fine(ENC.K1, 6); o.fine(ENC.K3, 20); // CHORUS there
  o.press(BTN.HOME); o.press(BTN.HOME); o.fine(ENC.K1, 1); // LP24
  o.press(BTN.SEQ); o.hold(BTN.SEL, 1); o.turn(ENC.K2, 1); o.hold(BTN.SEL, 0); // REV
  o.press(BTN.HOME); o.saveSound(); o.render(SR * 12);
  const s = o.store(), a = machine(OLD, s), b = machine(FW, s);
  const E = (x) => { const r = []; for (let i = 0; i + 2205 <= x.length; i += 2205) { let s = 0, d = 0; for (let j = i + 1; j < i + 2205; j++) s += x[j] ** 2, d += (x[j] - x[j - 1]) ** 2; r.push(Math.sqrt(s / 2205), Math.sqrt(d / 2205) * 5); } return r; };
  const far = ([a, b]) => { let v = 0; a.forEach((x, i) => { const p = E(x), q = E(b[i]); p.forEach((e, k) => { if (e > 1e-3) v = Math.max(v, Math.abs(q[k] / e - 1)); }); }); return v; };
    let same = true;
  for (let p = 0; p < 8; p++) { const r = [a, b].map((m) => { m.key(60, 1); const u = m.render2(SR); m.key(60, 0); const v = m.render2(SR); m.turn(ENC.PRESETS, 1); return [u, v].flat(); }); if (far(r) > 0.06) same = false, console.log("     preset " + (p + 1) + " differs"); }
  check(same, `a trial's save (${s.length} bytes) is read: the eight presets sound the same (level and brightness within 6 %)`);
  for (const m of [a, b]) { m.press(BTN.HOME); m.press(BTN.SEQ); }
  const d = b.knobs()[3]; b.turn(ENC.K4, -9); const fwd = b.knobs()[3]; b.turn(ENC.K4, 1); check(d !== fwd && d === b.knobs()[3], "DIR with it");
}
// 8
{
  const m = machine(FW), on = () => { m.render(SR * 5); return m.store()[7] & 1; }, head = () => m.area(0, 0, 240, 62), plays = () => m.fb().slice(0, 62 * 240).join() !== quiet;
  const start = (b) => m.X.web_midi_in(b, 0, 0);
  m.press(BTN.SEQ); m.press(BTN.HOME); const quiet = m.fb().slice(0, 62 * 240).join();
  m.press(BTN.ARP); m.press(BTN.HOME); check(plays(), "ARP: on");
  m.press(BTN.SEQ); m.press(BTN.HOME); check(!plays(), "SEQ: ARP goes, on the screen too");
  m.press(BTN.ARP); m.press(BTN.HOME); m.press(BTN.PLAY); const pl = head(); m.render(SR);
  m.press(BTN.PLAY); m.render(4410); check(!plays() && !on(), "PLAY: ARP goes, and stays off after a stop");
  const ways = [["ARP", () => m.press(BTN.ARP)], ["SEL + ARP (LATCH)", () => { m.hold(BTN.SEL, 1); m.press(BTN.ARP); m.hold(BTN.SEL, 0); }], ["FX + the ARP key", () => { m.hold(BTN.FX, 1); m.keyRaw(22, 1); m.keyRaw(22, 0); m.hold(BTN.FX, 0); }]];
  for (const [n, f] of ways) {
    m.press(BTN.SEQ); m.press(BTN.HOME); m.press(BTN.PLAY); m.render(SR / 2); const was = head();
    f(); m.press(BTN.HOME); m.render(SR * 3);
    const q = peak(m.render(SR)); check(head() !== was && q < 0.01 && on() === 1, `${n} while SEQ plays: SEQ stops (${q.toFixed(4)}), ARP is on`);
    m.hold(BTN.SEL, 1); if (n[0] === "S") m.press(BTN.ARP); m.hold(BTN.SEL, 0);
  }
  m.press(BTN.HOME); m.key(60, 1); m.render(SR / 2); check(peak(m.render(SR)) > 0.02, "and plays the key held"); m.key(60, 0);
  m.press(BTN.REC); m.press(BTN.REC); check(!on(), "REC: ARP goes");
}
done();
