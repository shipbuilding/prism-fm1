// PRISM 2.0: eight routes in the matrix, the LFO pages' DEPTH and DEST the first one from that LFO
//   node routes_test.js firmware.wasm [OUTDIR | -] [a PRI9 trial's firmware.wasm]
const { SR, ENC, BTN, rms, machine, check, done } = require("./panel.js");
const FW = process.argv[2], OUT = process.argv[3] === "-" ? "" : process.argv[3], OLD = process.argv[4];
const shot = (m, n) => { if (OUT) m.shot(`${OUT}/${n}.png`); };
const lfo = (m, n) => { m.press(BTN.HOME); for (let i = 0; i <= n; i++) m.press(BTN.LFO); };
const mtx = (m, r) => { m.press(BTN.HOME); m.press(BTN.EDIT); m.fine(ENC.K1, -8); m.fine(ENC.K1, r); };
const pic = (m, k) => m.area(k * 60, 200, k * 60 + 60, 232);
const route = (m, r, s, d, a) => { mtx(m, r); m.fine(ENC.K2, -12); if (s) m.fine(ENC.K2, s); m.fine(ENC.K3, -14); if (d) m.fine(ENC.K3, d); m.turn(ENC.K4, 1); m.fine(ENC.K4, -127); m.fine(ENC.K4, -127); m.fine(ENC.K4, 127 + a); };
const patch = (m) => { m.saveSound(); m.render(SR * 12); return m.store().slice(8, 8 + 64); }, R = (p) => [0, 1, 2, 3, 4, 5, 6, 7].map((r) => [...p.slice(22 + r * 3, 25 + r * 3)].join(","));
{ // the list
  const m = machine(FW); m.plain(); shot(m, "routes-empty");
  for (let r = 0; r < 8; r++) route(m, r, r + 1, r + 1, r % 2 ? -100 - r : 20 * r + 7);
  shot(m, "routes-full"); const eight = R(patch(m));
  check(new Set(eight).size === 8 && eight.every((x) => x[0] !== "0"), `eight routes, each its SOURCE, DEST and AMOUNT (${eight.join(" ")})`);
  const n = machine(FW, m.store()); mtx(m, 7); mtx(n, 7); check(m.area(0, 40, 240, 232) === n.area(0, 40, 240, 232), "saved");
  mtx(m, 7); const k = m.knobs().join(); m.fine(ENC.K1, 3); check(m.knobs().join() === k, "8 is the last");
}
{ // every one of them sounds
  const go = (r) => { const m = machine(FW); m.plain(); if (r >= 0) route(m, r, 1, 6, 127); lfo(m, 0); m.fine(ENC.K1, 40); m.press(BTN.LFO); m.fine(ENC.K2, 1); m.press(BTN.HOME); m.key(60, 1); return m.render(SR * 2); };
  const a = go(0), none = go(-1); check([3, 4, 7].every((r) => { const b = go(r); return a.every((v, i) => v === b[i]); }) && a.some((v, i) => Math.abs(v - none[i]) > 0.05), "a route does the same in place 1, 4, 5 and 8");
}
for (const w of [0, 1]) { // an LFO's page
  const m = machine(FW), pg = w * 2, src = w ? 2 : 1; m.plain(); lfo(m, pg); shot(m, `routes-lfo${w + 1}-none`); const none = m.knobs().join();
  m.fine(ENC.K2, -5); check(m.knobs().join() === none, `LFO${w + 1}, no route from it: DEPTH 0, DEST -`);
  route(m, 0, 4, 0, 30); lfo(m, pg); m.fine(ENC.K2, 77); m.fine(ENC.K3, 6); shot(m, `routes-lfo${w + 1}`); const [d, t] = [pic(m, 1), pic(m, 2)];
  mtx(m, 1); const s = pic(m, 1); shot(m, `routes-from-lfo${w + 1}`); check(pic(m, 2) === t && s !== "", "DEPTH turned: the first free route is its, DEST the same");
  m.fine(ENC.K4, -20); m.fine(ENC.K3, -2); const t2 = pic(m, 2); lfo(m, pg); check(pic(m, 1) !== d && pic(m, 2) === t2, "turned in the matrix: the page follows");
  m.fine(ENC.K2, -99); m.fine(ENC.K2, -9); m.fine(ENC.K2, 1); m.fine(ENC.K2, -1); mtx(m, 1); const z = pic(m, 3); m.fine(ENC.K4, -1); check(pic(m, 3) !== z, "DEPTH stops at 0"); m.fine(ENC.K4, -39);
  lfo(m, pg); shot(m, `routes-lfo${w + 1}-minus`); const neg = pic(m, 1); m.fine(ENC.K2, -1); check(pic(m, 1) !== neg, "a minus from the matrix shows there, and turns");
  route(m, 3, src, 2, 50); lfo(m, pg); check(pic(m, 2) === t2, "a second route from it: the page keeps the first");
  mtx(m, 1); m.fine(ENC.K2, -12); lfo(m, pg); const c = pic(m, 2); mtx(m, 3); check(pic(m, 2) === c, "the first one gone: the page has the next");
  for (let r = 0; r < 8; r++) route(m, r, w ? 1 : 2, 0, 9); lfo(m, pg); const f = m.knobs().join(); m.fine(ENC.K2, 9); shot(m, "routes-none-free"); m.render(SR * 3); check(m.knobs().join() === f && f === none, "none free: it says so, nothing changes");
}
if (OLD) { // a save from before
  const o = machine(OLD); o.plain(); lfo(o, 0); o.fine(ENC.K2, 51); o.fine(ENC.K3, -12); o.fine(ENC.K3, 4); lfo(o, 2); o.fine(ENC.K2, 33); o.fine(ENC.K3, -12); o.fine(ENC.K3, 9);
  o.press(BTN.HOME); o.press(BTN.EDIT); o.fine(ENC.K1, -5); o.fine(ENC.K1, 2); o.fine(ENC.K2, 5); o.fine(ENC.K3, -12); o.fine(ENC.K3, 2); o.fine(ENC.K4, -9); o.saveSound(); o.render(SR * 12);
  const st = o.store(), a = machine(OLD, st), b = machine(FW, st); for (const q of [a, b]) q.key(60, 1); const x = a.render(SR * 3), y = b.render(SR * 3);
  check(x.every((v, i) => v === y[i]) && rms(x) > 0.01, "a save with four routes, LFO1 on PITCH, LFO2 on FX: the same to the last bit");
  b.key(60, 0); b.render(SR); mtx(b, 0); shot(b, "routes-carried"); b.press(BTN.HOME); b.fine(ENC.K1, 1); b.fine(ENC.K1, -1); const r = R(patch(b)); check(r.slice(0, 3).join(" ") === "1,12,51 9,8,33 4,2,22" && r.slice(3).every((v) => v === "0,0,0"), `they are routes 1 to 3 now (${r.slice(0, 4).join(" ")})`);
}
done();
