// PRISM 2.0: DIR, the way a pattern plays (SEQ page, KNOB4)
//  1. the panel: KNOB4, one a detent, no wrapping; LENGTH stays; SEL held changes nothing
//  2. FWD REV PING RAND WALK, as heard; the step lit is the step heard
//  3. LENGTH 1 and 2 in every DIR
//  4. the next pattern waits for the end (PING: there and back); each pattern has its own DIR
//  5. kept over a power cycle, copied with the pattern, not touched by recording or emptying
//  6. recording: SEL is a rest; a save of 1.4 plays forward
//   node dir_test.js firmware.wasm [OUTDIR for screenshots]
const { SR, ENC, BTN, hz, level, rms, machine, check, done } = require("./panel.js");
const FW = process.argv[2], OUT = process.argv[3];
const shot = (m, n) => { if (OUT) m.shot(`${OUT}/dir-${n}.png`); };
const P = { arp: 1544, seq: 1548, pat: 1552, len: 1808 };
const NAMES = ["FWD", "REV", "PING", "RAND", "WALK"];
const flush = (m) => { m.render(SR * 12); return m.store(); };
const dirOf = (s, p) => [0, 1, 2].reduce((d, i) => d | (s[P.pat + 16 * p + i] >> 7) << i, 0);
const dir = (m, n) => { m.turn(ENC.K4, -9); if (n) m.turn(ENC.K4, n); };
const length = (m, n) => { m.turn(ENC.K2, -20); if (n > 1) m.turn(ENC.K2, n - 1); };
const pitch = (a) => { if (rms(a) < 0.003) return 0; let b = 0, bl = 0; for (let n = 36; n <= 96; n++) { const l = level(a, hz(n)); if (l > bl) bl = l, b = n; } return b; };
const lit = (m) => { const f = m.fb(), r = []; for (let i = 0; i < 16; i++) if (f[(66 + (i >> 3) * 40 + 36) * 240 + 4 + (i & 7) * 29 + 14]) r.push(i); return r.join(); };
const tap = (m) => { m.X.web_buttons(1 << BTN.PLAY); m.render(64); m.X.web_buttons(0); };
const run = (m, n) => { // n steps: what is heard, and which is lit
  const r = [], l = [];
  for (let i = 0; i < n; i++) { r.push(pitch(m.render(3500).subarray(300, 3400))); l.push(lit(m)); m.render(Math.round(SR / 8 * (i + 1)) - Math.round(SR / 8 * i) - 3500); }
  r.lit = l; return r;
};
const stop = (m) => { tap(m); m.render(SR); };
const play = (m, n) => { tap(m); const r = run(m, n); stop(m); return r; };
const P1 = [60, 67, 63, 70, 62, 67, 65, 74, 72, 70, 67, 63, 65, 62];
const P2 = [48, 0, 48, 55, 49, 0, 48, 58, 54, 51];
const rep = (a, n) => Array.from({ length: n }, (_, i) => a[i % a.length]);
const same = (a, b) => a.join(" ") === b.join(" ");
const ready = (store) => { const m = machine(FW, store); m.plain(); m.saveSound(); m.press(BTN.SEQ); return m; };

// 1
let m = ready();
shot(m, "1-page");
const rest = m.knobs();
m.hold(BTN.SEL, 1); shot(m, "2-sel");
check(m.knobs().join() === rest.join(), "SEL held: nothing changes");
m.hold(BTN.SEL, 0);
const seen = [m.knobs()[3]];
for (let i = 1; i < 5; i++) { m.X.web_encoder(ENC.K4, 1); m.render(900); m.render(900); seen.push(m.knobs()[3]); shot(m, `3-${NAMES[i]}`); }
m.turn(ENC.K4, 1);
check(new Set(seen).size === 5 && m.knobs()[3] === seen[4], "five, one a detent however fast, and the last stays");
m.turn(ENC.K4, -9);
check(m.knobs()[3] === seen[0], "back at FWD");
m.turn(ENC.K4, 1);
shot(m, "4-after");
let s = flush(m);
check(dirOf(s, 0) === 1 && 1 + Math.floor(s[P.len] * 15 / 127) === 14, "KNOB4: DIR is REV, LENGTH still 14");
m.turn(ENC.K2, -1);
s = flush(m);
check(dirOf(s, 0) === 1 && 1 + Math.floor(s[P.len] * 15 / 127) === 13, "KNOB2 alone: LENGTH 13, DIR still REV");
m.turn(ENC.K2, 1);

// 2
const want = { FWD: P1, REV: [...P1].reverse(), PING: [...P1, ...P1.slice(1, -1).reverse()] };
for (const n of ["FWD", "REV", "PING"]) {
  dir(m, NAMES.indexOf(n));
  const r = play(m, want[n].length + 4);
  check(same(r, rep(want[n], r.length)), `${n}: ${r.join(" ")}`);
  check(r.every((v, i) => P1[+r.lit[i]] === v && r.lit[i] !== ""), `${n}: the step lit is the step heard`);
}
const chi = (r) => { const c = Array(14).fill(0); r.lit.forEach((i) => c[+i]++); return c; };
dir(m, 3);
let r = play(m, 280);
check(r.every((v, i) => P1[+r.lit[i]] === v) && chi(r).every((c) => c >= 6 && c <= 40), `RAND: every step comes, about as often (280 steps: ${chi(r).join(" ")})`);
dir(m, 4);
r = play(m, 280);
const move = [0, 0, 0];
let odd = 0;
for (let i = 1; i < 280; i++) { const d = (+r.lit[i] - +r.lit[i - 1] + 14) % 14; if (d === 13) move[0]++; else if (d < 2) move[d + 1]++; else odd++; }
check(r.lit[0] === "0" && !odd && r.every((v, i) => P1[+r.lit[i]] === v), "WALK: from step 1, never further than one step");
check(move[2] > 110 && move[2] < 170 && move[0] > 45 && move[0] < 95 && move[1] > 45 && move[1] < 95, `WALK: on ${move[2]}, the same ${move[1]}, back ${move[0]} of 279`);
tap(m); m.render(SR * 0.9); shot(m, "5-walk-playing"); stop(m);

// 3
for (const len of [1, 2]) {
  length(m, len);
  const out = NAMES.map((n, i) => { dir(m, i); return play(m, 6); });
  const ok = (r) => r.every((v) => P1.slice(0, len).includes(v));
  check(out.every(ok) && (len === 1 || (same(out[0], rep([60, 67], 6)) && same(out[1], rep([67, 60], 6)) && same(out[2], rep([60, 67], 6)))), `LENGTH ${len}: ${out.map((r, i) => NAMES[i] + " " + r.join(" ")).join(", ")}`);
}
length(m, 4); dir(m, 2);

// 4: pattern 1 (4 steps, PING: 6 a round), pattern 2 REV asked for in its second step
m.turn(ENC.PRESETS, 1); dir(m, 1); m.turn(ENC.PRESETS, -1);
tap(m);
r = [...run(m, 2)];
m.X.web_encoder(ENC.PRESETS, 1);
r.push(...run(m, 16));
stop(m);
check(same(r, [60, 67, 63, 70, 63, 67, ...[...P2].reverse(), ...rep([...P2].reverse(), 2)]), `PING, then pattern 2 in REV after there and back: ${r.join(" ")}`);

// 5
s = flush(m);
check(dirOf(s, 0) === 2 && dirOf(s, 1) === 1 && dirOf(s, 2) === 0, "each pattern its own: PING, REV, FWD");
let m2 = machine(FW, s); m2.press(BTN.SEQ);
r = play(m2, 4);
check(same(r, [...P2].reverse().slice(0, 4)), `after a power cycle: pattern 2 still REV (${r.join(" ")})`);
m2.hold(BTN.SEL, 1); m2.turn(ENC.PRESETS, 1); m2.hold(BTN.SEL, 0); shot(m2, "6-copy"); m2.press(BTN.SAVE); m2.render(SR * 1.5); // 2 to 3
s = flush(m2);
check(dirOf(s, 2) === 1, "copied to pattern 3, DIR with it");
m2.hold(BTN.SEL, 1); m2.press(BTN.REC); m2.hold(BTN.SEL, 0); m2.press(BTN.SAVE); m2.render(SR * 1.5);
s = flush(m2);
check(dirOf(s, 1) === 1 && s.slice(P.pat + 16, P.pat + 32).every((v) => !(v & 127)), "emptied: no notes, DIR stays");

// 6
m2.press(BTN.REC);
const k0 = m2.knobs()[1];
for (const n of [60, 64]) { m2.key(n, 1); m2.render(4410); m2.key(n, 0); m2.render(4410); }
m2.hold(BTN.SEL, 1); const k1 = m2.knobs()[1]; m2.hold(BTN.SEL, 0); // a rest
m2.key(67, 1); m2.render(4410); m2.key(67, 0); m2.render(4410);
m2.press(BTN.REC);
s = flush(m2);
check(k0 === k1 && dirOf(s, 1) === 1 && same([...s.slice(P.pat + 16, P.pat + 20)].map((v) => v & 127), [60, 64, 0, 67]), "recording: SEL a rest");
r = play(m2, 8);
check(same(r, [67, 0, 64, 60, 67, 0, 64, 60]), `recorded, played in REV: ${r.join(" ")}`);
const bad = Uint8Array.from(s); for (let i = 0; i < 3; i++) bad[P.pat + 16 + i] |= 128; // 7: no such DIR
m2 = machine(FW, bad); m2.press(BTN.SEQ);
r = play(m2, 4);
check(same(r, [60, 64, 0, 67]), `an unknown DIR plays forward (${r.join(" ")})`);
done();
