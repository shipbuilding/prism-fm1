// PRISM 1.2 panel test:
//  1. a knob that picks moves one choice a detent, however fast; a wide knob gets faster
//  2. recording: SEL alone is a rest when let go; SEL + a knob is no rest
//  3. a dialog up: the page buttons do nothing
//  4. GLO twice: OUTPUT, KNOB1 LINE / MOD, kept over a power cycle; the FX button leaves it alone
//  5. FX: a tap opens the effect; held, the keys pick chords, patterns, POLY, ARP and LATCH, and make no sound
//  6. the factory patterns: eight, each with its own length; a save from 1.1: patterns nobody changed become the new ones
//   node ui_test.js firmware.wasm [1.1 firmware.wasm] [OUTDIR for screenshots]
const { SR, ENC, BTN, hz, rms, level, machine, check, done } = require("./panel.js");
const FW = process.argv[2], OLD = process.argv.slice(3).find((a) => a.endsWith(".wasm")), OUT = process.argv.slice(3).find((a) => !a.endsWith(".wasm"));
const shot = (m, n) => { if (OUT) m.shot(`${OUT}/screen-${n}.png`); };
const MIDDLE = (m) => m.area(0, 64, 240, 148), PAGE = (m) => m.area(0, 172, 240, 194), HEAD = (m) => m.area(0, 0, 240, 62);
const P = { magic: 0, slot: 5, out: 6, arpOn: 7, patch: 8, patchLen: 64, arp: 1544, seq: 1548, pat: 1552, len: 1808, cur: 1824 };

// ---- 1
let m = machine(FW);
const walk = (page, presses, knob, n, name) => { // from one end: how many different values in n - 1 detents, and one more changes nothing
  m.press(BTN.HOME);
  for (let i = 0; i < presses; i++) m.press(page);
  if (page === BTN.SEQ) m.turn(ENC.K1 + knob, -127); else m.fine(ENC.K1 + knob, -127); // (SEQ: SEL + KNOB2 is DIR)
  const seen = new Set([m.knobs()[knob]]);
  for (let i = 1; i < n; i++) { m.X.web_encoder(ENC.K1 + knob, 1); m.render(1300); m.render(1300); seen.add(m.knobs()[knob]); }
  m.X.web_encoder(ENC.K1 + knob, 1); m.render(2205);
  const end = m.knobs()[knob];
  check(seen.size === n && seen.has(end), `${name}: ${n} choices, one a detent (${seen.size} seen, fast turning)`);
};
walk(BTN.LFO, 1, 2, 13, "LFO DEST");
walk(BTN.LFO, 2, 0, 7, "SHP1 SHAPE");
walk(BTN.LFO, 2, 1, 2, "SHP1 KEYSYNC");
walk(BTN.GLO, 1, 0, 4, "GLO INVERT");
walk(BTN.ARP, 1, 2, 4, "ARP OCTAVE");
walk(BTN.SEQ, 1, 1, 16, "SEQ LENGTH");
m.press(BTN.HOME);
m.fine(ENC.K1, -127);
let turns = 0;
for (const top = (() => { m.fine(ENC.K1, 127); const t = m.knobs()[0]; m.fine(ENC.K1, -127); return t; })(); turns < 127 && m.knobs()[0] !== top; turns++) { m.X.web_encoder(ENC.K1, 1); m.render(882); }
check(turns > 12 && turns < 30, `a wide knob turned fast (a detent each 20 ms): end to end in ${turns}`);

// ---- 2
m = machine(FW); m.plain();
m.press(BTN.SEQ); m.press(BTN.REC);
m.key(60, 1); m.render(4410); m.key(60, 0); m.render(4410);
m.hold(BTN.SEL, 1); m.X.web_encoder(ENC.K1, 2); m.render(4410); m.hold(BTN.SEL, 0); // fine TEMPO: no rest
m.key(64, 1); m.render(4410); m.key(64, 0); m.render(4410);
m.press(BTN.SEL); // a rest
m.press(BTN.REC);
m.render(SR * 4);
let s = m.store();
check([...s.slice(P.pat, P.pat + 3)].join(" ") === "60 64 0" && 1 + Math.floor(s[P.len] * 15 / 127) === 3, `recording: SEL + a knob is no rest, SEL alone is (${[...s.slice(P.pat, P.pat + 3)].join(" ")}, ${1 + Math.floor(s[P.len] * 15 / 127)} steps)`);

// ---- 3
m = machine(FW);
m.turn(ENC.K1, 5);
m.press(BTN.SAVE);
const dlg = MIDDLE(m), pg = PAGE(m);
let same = true;
for (const b of [BTN.ENV, BTN.LFO, BTN.EDIT, BTN.GLO, BTN.HOME, BTN.ARP, BTN.SEQ, BTN.FX]) { m.press(b); same = same && MIDDLE(m) === dlg && PAGE(m) === pg; }
check(same, "the SAVE dialog up: the page buttons change nothing");
m.press(BTN.SEL);
check(MIDDLE(m) !== dlg, "SEL: NO, the dialog goes");

// ---- 4
m = machine(FW); m.plain();
const loud = () => { m.key(60, 1); m.render(SR / 4); const v = rms(m.render(SR / 4)); m.key(60, 0); m.render(SR / 2); return v; };
const line = loud();
m.press(BTN.FX);
const afterFx = loud();
check(Math.abs(afterFx / line - 1) < 0.02, `the FX button leaves the level alone (${(afterFx / line).toFixed(3)}x)`);
shot(m, "fx-off");
m.press(BTN.GLO); m.press(BTN.GLO);
shot(m, "out-line");
m.turn(ENC.K1, 1);
shot(m, "out-mod");
const mod = loud();
check(mod > line * 1.8, `GLO twice, KNOB1: MOD (${(20 * Math.log10(mod / line)).toFixed(1)} dB)`);
m.render(SR * 4);
check(m.store()[P.out] === 1, "MOD is kept");
m.turn(ENC.K1, -1);
check(Math.abs(loud() / line - 1) < 0.02, "KNOB1 back: LINE");

// ---- 5
m = machine(FW); m.plain();
const main = PAGE(m);
m.hold(BTN.FX, 1); m.render(SR / 2);
const map = MIDDLE(m);
shot(m, "keymap");
m.hold(BTN.FX, 0);
check(PAGE(m) === main && MIDDLE(m) !== map, "FX held without a key: the key map, and the page it was on after");
m.press(BTN.FX);
check(PAGE(m) !== main, "FX tapped: the effect's page");
m.press(BTN.HOME);
const WHITE = [0, 2, 4, 6, 7, 9, 11, 12, 14, 16, 18, 19, 21, 23, 24, 26], BLACK = [1, 3, 5, 8, 10, 13, 15, 17, 20, 22, 25];
const map_key = (k) => { m.hold(BTN.FX, 1); m.keyRaw(k, 1); const q = rms(m.render(4410)); m.keyRaw(k, 0); m.hold(BTN.FX, 0); return q; };
const chordNow = () => { m.key(60, 1); m.render(SR / 5); const a = m.render(SR / 2); m.key(60, 0); m.render(SR / 2); const l = []; for (let n = 40; n < 100; n++) l.push(level(a, hz(n))); const t = Math.max(...l); return l.map((v, i) => (v > t * 0.25 ? i + 40 : 0)).filter((v) => v).join(" "); };
let silent = 0, bad = [];
const byKey = [], byKnob = [];
for (let i = 0; i < 16; i++) { silent = Math.max(silent, map_key(WHITE[i])); byKey.push(HEAD(m) + chordNow()); }
map_key(WHITE[0]);
for (let i = 0; i < 16; i++) { byKnob.push(HEAD(m) + chordNow()); m.turn(ENC.ALGORITHM, 1); }
for (let i = 0; i < 16; i++) if (byKey[i] !== byKnob[i]) bad.push(i);
check(!bad.length && new Set(byKey).size === 16, `FX + the 16 white keys: the 16 chords, as ALGORITHM gives them${bad.length ? " (not: " + bad + ")" : ""}`);
check(silent < 0.001, "FX + a key makes no sound");
map_key(WHITE[4]);
const chord4 = HEAD(m);
map_key(BLACK[8]);
m.key(60, 1); m.key(64, 1); m.render(SR / 5); let a = m.render(SR / 4); m.key(60, 0); m.key(64, 0); m.render(SR / 2);
check(level(a, hz(60)) > 0.01 && level(a, hz(64)) > 0.01 && level(a, hz(67)) < 0.002, "FX + POLY: two keys, two notes");
map_key(BLACK[8]);
check(HEAD(m) === chord4, "FX + POLY again: the chord it had");
// a note held while FX goes down goes on, and stops when let go, also with FX still held
map_key(WHITE[0]);
m.key(60, 1); m.render(SR / 5);
m.hold(BTN.FX, 1); m.keyRaw(WHITE[8], 1); m.keyRaw(WHITE[8], 0);
check(level(m.render(SR / 4), hz(60)) > 0.01, "a note held goes on while FX picks a chord");
m.key(60, 0); m.render(SR);
check(rms(m.render(4410)) < 0.001, "and stops when let go with FX still held");
m.hold(BTN.FX, 0);
// a key pressed with FX, FX let go first: no note either
m.hold(BTN.FX, 1); m.keyRaw(7, 1); m.hold(BTN.FX, 0); m.render(4410);
check(rms(m.render(4410)) < 0.001, "FX let go before the key: still no note"); m.keyRaw(7, 0);
// ARP's light: the arpeggiator, whatever the page
{
  const a = machine(FW), lit = () => (a.X.web_led_buttons() >> BTN.ARP) & 1, seen = [lit()];
  a.press(BTN.ARP); seen.push(lit()); // on, and its page
  a.press(BTN.HOME); seen.push(lit()); // still on, elsewhere
  a.press(BTN.ARP); a.hold(BTN.ARP, 1); a.render(SR); a.hold(BTN.ARP, 0); seen.push(lit()); // its page, then a long press: off
  a.press(BTN.ARP); seen.push(lit());
  a.press(BTN.ARP); a.press(BTN.HOME); seen.push(lit());
  check(seen.join("") === "011010", `ARP's light is the arpeggiator's, on its page too (${seen.join(" ")})`);
}
// patterns, ARP, LATCH
for (let i = 0; i < 8; i++) { map_key(BLACK[i]); m.render(SR * 3); if (m.store()[P.cur] !== i) bad.push("P" + (i + 1)); }
check(!bad.length, `FX + the first 8 black keys: patterns 1..8${bad.length ? " (not: " + bad + ")" : ""}`);
map_key(BLACK[9]); m.render(SR * 3); const arp1 = m.store()[P.arpOn];
map_key(BLACK[9]); m.render(SR * 3); const arp0 = m.store()[P.arpOn];
map_key(BLACK[10]); m.render(SR * 3); const la1 = m.store()[P.arpOn];
map_key(BLACK[10]); m.render(SR * 3); const la0 = m.store()[P.arpOn];
check(arp1 !== arp0 && arp0 === 0 && la1 !== 0 && la1 !== arp1 && (la0 & ~arp1) === 0, `FX + ARP on, off; FX + LATCH on, off (${arp1} ${arp0} ${la1} ${la0})`);
m.press(BTN.SAVE); const d2 = MIDDLE(m), h2 = HEAD(m);
map_key(WHITE[3]);
check(MIDDLE(m) === d2 && HEAD(m) === h2, "a dialog up: FX + a key does nothing");
m.press(BTN.SEL);

// ---- 6
m = machine(FW);
m.turn(ENC.K1, 1); m.saveSound(); m.render(SR * 3);
s = m.store();
const len = (st, p) => 1 + Math.floor(st[P.len + p] * 15 / 127);
const pats = (st) => [0, 1, 2, 3, 4, 5, 6, 7].map((p) => [...st.slice(P.pat + p * 16, P.pat + p * 16 + 16)]);
const F = pats(s), LEN = F.map((_, p) => len(s, p));
check(LEN.join(" ") === "14 10 15 13 11 12 9 16", `the factory patterns' lengths: ${LEN.join(" ")}`);
check(F.every((p, i) => p.slice(LEN[i]).every((v) => v === 0) && p[LEN[i] - 1] > 0 && p[0] > 0), "each fills its length, no more");
check(F.flat().every((v) => v === 0 || (v >= 46 && v <= 79)) && new Set(F.map(String)).size === 8, "eight different ones, notes 46..79");
// presets as 1.2 shipped them, saved: the new ones; one somebody changed: kept
{
  const LEAD = [0,0,80,60,100,50,0,60,100,30,70,60,48,30,16,40,40,40,100,100,0,0,3,1,104,2,2,88,7,4,69,0,0,64,48,108,60,45], PAD = [2,6,90,40,70,40,80,90,100,100,30,40,16,30,16,110,0,20,118,16,0,0,1,6,24,2,1,94,3,2,76,0,0,64,112,90,110,58];
  const TAIL = [0, 0, 0, 0, 0, 0, 60, 0, 16, 0, 9, 16, 0, 0], other = [...PAD, ...TAIL]; other[5]++;
  const v9 = (six, eight) => Uint8Array.from([0x39, 0x49, 0x52, 0x50, ...s.slice(4, 8), ...[0, 1, 2, 3, 4, 5, 6, 7].flatMap((p) => p === 5 ? [...six, ...TAIL] : p === 7 ? [...eight, ...TAIL] : other), ...s.slice(P.arp, P.pat + 128), ...s.slice(P.len, P.len + 8), ...s.slice(P.cur, P.cur + 4)]);
  const own8 = [...PAD]; own8[4]++; // 8: cutoff one up
  const load = (w) => { const k = machine(FW, w); k.turn(ENC.K1, 1); k.saveSound(); k.render(SR * 3); return k.store(); };
  const st = load(v9(LEAD, own8)), of = (x, p) => x.slice(P.patch + p * 64, P.patch + p * 64 + 64).join();
  check(of(st, 5) === of(s, 5) && st.length === s.length, "1.2's preset 6, never changed: the new one");
  const e8 = [...st.slice(P.patch + 7 * 64, P.patch + 8 * 64)];
  check(e8.slice(0, 10).join() === own8.slice(0, 10).join() && e8.slice(10, 14).join() === "30,0,0,30" && e8.slice(22, 34).join() === [1, 0, 40, 1, 6, 176, 2, 1, 60, 3, 2, 24].join() && e8.slice(34, 46).every((v) => v === 0), "1.2's preset 8, changed: kept; the LFO's own DEST is route 1, its four after it");
  check([...Array(24).keys()].every((p) => s[P.patch + p * 64] === p % 12), "the factory presets: one an engine, in order, twice");
  // 8 as the 1.3 trial had it, and as the first saves carry it over (a free triangle, no effect); then a knob off by one
  const TRIAL = [7,4,127,68,127,0,48,60,120,60,89,5,112,0,16,90,25,0,9,100,0,75,3,0,1,6,0,124,0,0,64,0,0,64,80,20,90,45];
  const FIRST = [...PAD.slice(0, 18), 27, 16, 0, 0, ...PAD.slice(22, 34), 16, 96, 64, 50];
  check([TRIAL, FIRST].every((x) => of(load(v9(LEAD, x)), 7) === of(s, 7)), "8 as the trial and the first version shipped it: the new one");
  const own = [...TRIAL]; own[3]++;
  check(load(v9(LEAD, own)).slice(P.patch + 7 * 64, P.patch + 7 * 64 + 31).join() === [...own.slice(0, 11), 0, 0, 0, ...own.slice(14, 22), 1, 12, 5, 3, 0, 130, 6, 0, 120].join(), "the trial's 8 with SIZE one up: somebody's own, kept");
}
if (OLD) {
  const o = machine(OLD);
  o.fine(ENC.K1, 13); o.saveSound(); // preset 1 changed
  o.press(BTN.SEQ); o.press(BTN.REC); // pattern 1: recorded over
  for (const n of [60, 62]) { o.key(n, 1); o.render(4410); o.key(n, 0); o.render(4410); }
  o.press(BTN.REC); o.render(SR * 4);
  const old = o.store();
  const n = machine(FW, old);
  n.turn(ENC.K1, 1); n.saveSound(); n.render(SR * 3);
  const st = n.store(), q = pats(st);
  check(old.length === 428 && st.length === s.length, `the 1.1 save (${old.length} bytes) is read, and saved again as 1.2's (${st.length})`);
  check(q[0].slice(0, 2).join(" ") === "60 62" && len(st, 0) === 2, "a pattern recorded in 1.1 is kept");
  check(q.slice(1).join() === F.slice(1).join() && len(st, 6) === 9, "patterns 2..8, never changed: the new ones");
  let okp = true;
  for (let i = 0; i < 22; i++) if (![2, 11, 12].includes(i) && st[P.patch + i] !== old[8 + i]) okp = false; // (LFO's DEPTH and DEST are a route now)
  check(okp && st[8 + 2] === old[8 + 2] + 1, "preset 1, changed in 1.1, carried over as it was");
  const hear = (m) => { m.render(SR * 3); m.key(60, 1); const x = m.render(SR); m.key(60, 0); return x; };
  const was = hear(machine(OLD, old)), now = hear(machine(FW, old)), gap = Math.abs(20 * Math.log10(rms(now) / rms(was)));
  check(rms(was) > 0.003 && gap < 0.3, `and it is as loud as in 1.1 (${gap.toFixed(2)} dB apart)`);
  check(st.slice(P.patch + 64, P.patch + 8 * 64).join() === s.slice(P.patch + 64, P.patch + 8 * 64).join(), "2..8, never changed: the new ones");
  check(st.slice(P.patch + 3 * 64, P.patch + 4 * 64).join() === s.slice(P.patch + 3 * 64, P.patch + 4 * 64).join() && st[P.patch + 3 * 64 + 2] === 20, "but 4, the factory's FM bell never changed: the new one");
  const mine = Uint8Array.from(old); mine[8 + 3 * 34 + 2]++; // the same, INDEX one up: somebody's own
  const k = machine(FW, mine); k.turn(ENC.K1, 1); k.saveSound(); k.render(SR * 3);
  check(k.store()[P.patch + 3 * 64 + 2] === 61, "an FM preset somebody changed is kept");
  const fxOf = (x, p) => [...x.slice(P.patch + p * 64 + 46, P.patch + p * 64 + 50)].join(" ");
  check(st[P.patch + 46] === 16, "preset 1, changed in 1.1: its effect is off");
  check([1, 2, 3, 4, 5, 6, 7].every((p) => fxOf(st, p) === fxOf(s, p) && st[P.patch + p * 64 + 46] > 32), "2..8, still the factory's: with the factory's effects");
}
done();
