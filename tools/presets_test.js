// PRISM 2.0: twenty-four presets with their own filters, sixteen patterns, and what older versions saved
//   node presets_test.js firmware.wasm [OUTDIR | -] [trial 2's firmware.wasm] [trial 3's]
const { SR, ENC, BTN, rms, peak, machine, check, done } = require("./panel.js");
const [FW, OUT0, T2, T3] = process.argv.slice(2), OUT = OUT0 === "-" ? "" : OUT0;
const PRE = 24, P = { arp: 1544, seq: 1548, pat: 1552, len: 1808, cur: 1824, rng: 1825, orn: 1828 }, all = [...Array(PRE).keys()];
const preset = (st, p) => st.slice(8 + p * 64, 72 + p * 64).join(), type = (st, p) => st[8 + p * 64 + 50];
const pat = (st, p) => [...st.slice(P.pat + p * 16, P.pat + p * 16 + 16), st[P.len + p], st[P.orn + 2 * p], st[P.orn + 2 * p + 1]].join();
const flush = (m) => { m.render(SR * 12); return m.store(); };
const head = (m) => m.area(0, 0, 240, 60);
const shot = (m, n) => { if (OUT) m.shot(`${OUT}/${n}.png`); };
const factory = (() => { const x = machine(FW); x.fine(ENC.K1, 1); x.fine(ENC.K1, -1); x.saveSound(); return flush(x); })();

{
  const m = machine(FW), first = head(m), seen = new Set(), bad = [];
  for (let p = 0; p < PRE; p++) {
    if (p) m.turn(ENC.PRESETS, 1);
    seen.add(head(m));
    m.key(60, 1); const a = m.render(SR); if (p > 11) shot(m, `preset-${p + 1}`); m.key(60, 0); m.render(SR * 6);
    if (rms(a) < 0.015 || peak(a) > 0.5) bad.push(`${p + 1} (${rms(a).toFixed(3)} ${peak(a).toFixed(2)})`);
  }
  check(!bad.length, `each preset sounds, none too loud (${bad})`);
  check(seen.size === PRE, "twenty-four presets, each its own header");
  m.turn(ENC.PRESETS, 1); check(head(m) === first, "after 24 comes 1"); m.turn(ENC.PRESETS, -1);
  m.fine(ENC.K1, 9); m.saveSound(); let st = flush(m); const last = preset(st, 23);
  check(st[5] === 23 && last !== preset(factory, 23), "changed and saved in 24");
  m.press(BTN.SAVE); m.turn(ENC.PRESETS, 1); m.turn(ENC.PRESETS, 8); shot(m, "save-to-9"); m.press(BTN.SAVE); m.render(SR * 2); st = flush(m);
  check(preset(st, 8) === last && preset(st, 0) === preset(factory, 0), "SAVE: 24, 1, .. to 9");
  const n = machine(FW, st); check(n.store()[5] === 8, "after a power cycle: preset 9"); n.key(60, 1); check(rms(n.render(SR / 2)) > 0.02, "it plays"); n.key(60, 0);
}
{
  const N = ["LP12", "LP24", "BP", "HP", "COMB", "LADDER"];
  check(all.slice(0, 12).map((p) => type(factory, p)).join("") === "135052104012", `1..12: ${all.slice(0, 12).map((p) => N[type(factory, p)]).join(" ")}`);
  check(all.every((p) => factory[8 + p * 64] === p % 12), "the engines in order, twice");
  const rest = all.slice(12); check(rest.every((p) => type(factory, p) || p === 17) && rest.every((p) => factory[8 + p * 64 + 46] !== 16), `13..24: ${rest.map((p) => N[type(factory, p)]).join(" ")}, each with an effect`);
}
{ // patterns 9..16
  const m = machine(FW), ways = new Set(); m.press(BTN.SEQ); m.turn(ENC.PRESETS, 7);
  for (let p = 8; p < 16; p++) { m.turn(ENC.PRESETS, 1); m.press(BTN.SEQ); ways.add(m.knobs().join()); shot(m, `pattern-${p + 1}`); m.press(BTN.SEQ); m.X.web_buttons(1 << BTN.PLAY); m.render(64); m.X.web_buttons(0); const a = m.render(SR * 3); if (rms(a) < 0.005) check(false, `pattern ${p + 1} is silent`); m.press(BTN.PLAY); m.render(SR); }
  check(ways.size === 8, "patterns 9..16: each its own CHANCE ROTATE RATCHET OCTAVE");
  const h16 = head(m);
  m.hold(BTN.FX, 1); m.render(SR); shot(m, "keymap-9-16"); m.keyRaw(3, 1); m.keyRaw(3, 0); m.hold(BTN.FX, 0); m.render(SR / 2); let st = flush(m);
  check(st[P.cur] === 9, `FX and the second black key, from 16: ${st[P.cur] + 1}`); check(head(m) !== h16, "shown");
  m.turn(ENC.PRESETS, -2); m.hold(BTN.FX, 1); m.keyRaw(3, 1); m.keyRaw(3, 0); m.hold(BTN.FX, 0); check(flush(m)[P.cur] === 1, "and from 8: 2");
}
const own = (file, slot) => { // a preset changed by one, a pattern recorded over
  const o = machine(file); if (slot) o.turn(ENC.PRESETS, slot); o.fine(ENC.K2, 1); o.saveSound();
  o.press(BTN.SEQ); o.turn(ENC.PRESETS, 2); o.press(BTN.REC); for (const n of [60, 62, 64]) { o.key(n, 1); o.render(4410); o.key(n, 0); o.render(4410); } o.press(BTN.REC);
  return flush(o);
};
const now = (old) => { const q = machine(FW, old); q.press(BTN.SEQ); q.press(BTN.HOME); q.turn(ENC.PRESETS, 1); q.fine(ENC.K1, 1); q.fine(ENC.K1, -1); q.saveSound(); return flush(q); };
if (T3) {
  const old = own(T3, 2), st = now(old), pats3 = old.slice(784, 912);
  check(st.length === 1860 && preset(st, 2) === old.slice(8 + 128, 8 + 192).join(), "trial 3's preset 3, KNOB2 one up: kept, LP12 and all");
  check(all.every((p) => p === 2 || preset(st, p) === preset(factory, p)), "those nobody changed, and 13..24: the new ones");
  check(st.slice(P.arp, P.pat + 128).join() === old.slice(776, 912).join() && st.slice(P.len, P.len + 8).join() === old.slice(912, 920).join(), "patterns 1..8, the arpeggiator and the sequencer kept");
  check([8, 9, 10, 11, 12, 13, 14, 15].every((p) => pat(st, p) === pat(factory, p)) && pat(st, 2) !== pat(factory, 2), "patterns 9..16 are the new ones");
}
if (T2) {
  const old = own(T2, 7), st = now(old);
  check(st[8 + 7 * 64 + 3] === old[8 + 7 * 52 + 3] && type(st, 7) === 0 && all.every((p) => p === 7 || preset(st, p) === preset(factory, p)), "trial 2's (eight presets): the one changed kept, the others new");
  check(st.slice(P.arp, P.pat + 128).join() === old.slice(424, 560).join(), "with its patterns"); check(pat(st, 15) === pat(factory, 15), "and 9..16 new");
}
done();
