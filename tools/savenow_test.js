// PRISM: SAVE is in the flash before it says so, whatever plays (2.0.1)
//   node savenow_test.js firmware.wasm [2.0's firmware.wasm] [OUTDIR for screenshots]
// 1. SAVE with a key held, with SEQ, with a latched ARP playing: kept within 0.3 s, there after a restart, SEQ goes on
// 2. COPY and CLEAR of a pattern while SEQ plays: the same
// 3. the word comes only after the write; two failures: "NOT SAVED" in red, still unsaved; one failure: tried again, SAVED
// 4. ARP and SEQ settings are kept by themselves, as before: not while it plays, once it is silent
// 5. the sound: down and up again in under 60 ms in the emulator; with nothing saved, bit for bit the older version's
const { SR, ENC, BTN, rms, peak, machine, check, done } = require("./panel.js");
const args = process.argv.slice(2), W = args[0], OLD = args.find((a, i) => i && a.endsWith(".wasm")), OUT = args.find((a, i) => i && !a.endsWith(".wasm"));
const same = (a, b) => a.length === b.length && a.every((v, i) => v === b[i]);
const rgb = (r, g, b) => ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3);
const frame = (m, c) => { const f = m.fb(); let n = 0; for (let i = 64 * 240; i < 146 * 240; i++) n += f[i] === c; return n > 200; };
const green = (m) => frame(m, rgb(130, 255, 140)), red = (m) => frame(m, rgb(255, 70, 60));
const edit = (m) => { m.press(BTN.ENV); m.press(BTN.HOME); m.fine(ENC.K1, 9); m.fine(ENC.K2, -13); };
const playing = {
  "a key held": [(m) => m.key(60, 1), (m) => m.key(60, 0)],
  "SEQ": [(m) => m.press(BTN.PLAY), (m) => m.press(BTN.PLAY)],
  "a latched ARP": [(m) => { m.press(BTN.ARP); m.hold(BTN.SEL, 1); m.press(BTN.ARP); m.hold(BTN.SEL, 0); m.key(60, 1); m.key(64, 1); m.key(60, 0); m.key(64, 0); }, () => {}],
};
for (const what in playing) {
  const m = machine(W), [on, off] = playing[what];
  m.turn(ENC.PRESETS, 1); on(m); m.render(SR); edit(m);
  const was = m.store(), sound = m.knobs().join();
  m.press(BTN.SAVE); m.press(BTN.SAVE);
  m.render(SR * 0.15);
  const now = m.store(); // the power goes
  check(!same(was, now) && green(m), `SAVE, ${what}: written within 0.3 s, and SAVED`);
  if (OUT && what === "SEQ") m.shot(`${OUT}/saved.png`);
  check(rms(m.render(SR * 1.5)) > 0.003, "  and it plays on");
  off(m);
  const m2 = machine(W, now);
  m2.press(BTN.ENV); m2.press(BTN.HOME); m2.render(SR);
  check(m2.knobs().join() === sound, "  the same sound after a restart");
  const before = m2.store(); m2.press(BTN.SAVE); m2.press(BTN.SAVE); m2.render(SR);
  check(same(before.slice(0, 64), m2.store().slice(0, 64)), "  and the same slot");
}
for (const [what, go] of [["COPY", (m) => { m.hold(BTN.SEL, 1); m.turn(ENC.PRESETS, 3); m.hold(BTN.SEL, 0); m.press(BTN.SAVE); }], ["CLEAR", (m) => { m.hold(BTN.SEL, 1); m.press(BTN.REC); m.hold(BTN.SEL, 0); m.press(BTN.SAVE); }]]) {
  const m = machine(W);
  m.saveSound(); m.press(BTN.SEQ); m.press(BTN.PLAY); m.render(SR * 3);
  const was = m.store(); go(m); m.render(SR * 0.15);
  check(!same(was, m.store()) && green(m), `${what} while SEQ plays: written within 0.3 s, and said`);
}
{ // 3
  const m = machine(W);
  m.saveSound(); edit(m); const was = m.store(); m.key(60, 1);
  m.X.web_store_break(2); m.press(BTN.SAVE); m.press(BTN.SAVE); m.render(SR * 0.15);
  check(same(was, m.store()) && red(m) && !green(m), "the flash fails twice: NOT SAVED, in red");
  if (OUT) m.shot(`${OUT}/not-saved.png`);
  m.render(SR * 1.5); m.turn(ENC.PRESETS, 1);
  check(red(m), "  still unsaved: PRESETS warns"); m.render(SR * 3.5);
  m.X.web_store_break(1); m.press(BTN.SAVE); m.press(BTN.SAVE); m.render(SR * 0.15);
  check(!same(was, m.store()) && green(m), "it fails once: tried again, SAVED");
  let early = 0; edit(m); m.press(BTN.SAVE); const a = m.store(); m.X.web_buttons(1 << BTN.SAVE);
  for (let i = 0; i < 400; i++) { m.X.web_render(64); early |= green(m) && same(a, m.store()); }
  m.X.web_buttons(0); check(!early && !same(a, m.store()), "SAVED never shows before it is written");
}
{ // 4
  const m = machine(W);
  m.saveSound(); m.press(BTN.SEQ); m.press(BTN.PLAY); m.render(SR); const was = m.store();
  m.turn(ENC.K2, 1); m.render(SR * 6);
  check(same(was, m.store()), "a SEQ knob while it plays: not written yet, no gap in the sound");
  m.press(BTN.PLAY); m.render(SR * 12);
  check(!same(was, m.store()), "  written once it is silent (12 s at most)");
}
{ // 5
  const m = machine(W); m.plain(); m.saveSound(); m.fine(ENC.K2, 1); m.key(60, 1); m.render(SR); m.press(BTN.SAVE); m.X.web_buttons(1 << BTN.SAVE);
  const x = m.render(SR * 0.5); let quiet = 0, step = 0; const top = peak(m.render(SR * 0.2));
  for (let i = 32; i < x.length; i += 32) quiet += peak(x.slice(i - 32, i)) < top * 0.02;
  for (let i = 1; i < x.length; i++) step = Math.max(step, Math.abs(x[i] - x[i - 1]));
  check(quiet > 5 && (quiet * 32) / SR < 0.06, `the gap: ${((quiet * 32000) / SR).toFixed(0)} ms (the flash's own time not counted)`);
  check(step < top * 0.12, `  no click (the largest step ${(step / top).toFixed(3)} of the peak)`);
}
if (OLD) {
  const a = machine(W), b = machine(OLD); let bad = 0;
  for (let p = 0; p < 24; p++) {
    const y = [a, b].map((m) => { m.key(60, 1); m.key(67, 1); const u = m.render2(SR); m.key(60, 0); m.key(67, 0); const v = m.render2(SR * 0.5); m.turn(ENC.PRESETS, 1); return [...u, ...v]; });
    bad += !y[0].every((c, i) => same(c, y[1][i]));
  }
  check(!bad, "the 24 presets: bit for bit as before");
  for (const m of [a, b]) { m.press(BTN.SEQ); m.press(BTN.PLAY); }
  check(same(a.render(SR * 12), b.render(SR * 12)), "SEQ, 12 s: bit for bit as before");
  const s = machine(OLD); s.saveSound(); const kept = s.store(), n = machine(W, kept); n.saveSound();
  check(same(kept, n.store()), "what 2.0 saved is read, and saved the same");
  const o = machine(OLD, n.store()); check(rms(o.render(SR * 0.1)) < 1, "and 2.0 reads what this saved");
}
done();
