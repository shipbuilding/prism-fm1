// PRISM 1.2 effect test:
//  1. OFF: the sound is 1.1's, sample for sample (with the 1.1 firmware given)
//  2. DELAY: the echoes come a TIME apart, at any tempo
//  3. every DECAY / FEEDBACK x TIME / OCTAVE x MIX at full scale: the tail dies away, nothing runs away
//  4. changing TYPE while it sounds: no jump, nothing left of the one before
//  5. LINE and MOD with the effect, POLY and full resonance: within full scale; silence in the end
//  6. an effect is kept with the preset; saving waits for the tail
//   node fx_test.js firmware.wasm [1.1 firmware.wasm] [OUTDIR for screenshots]
const { SR, ENC, BTN, hz, rms, peak, level, machine, check, done } = require("./panel.js");
const FW = process.argv[2], OLD = process.argv.slice(3).find((a) => a.endsWith(".wasm")), OUT = process.argv.slice(3).find((a) => !a.endsWith(".wasm"));
const shot = (m, n) => { if (OUT) m.shot(`${OUT}/screen-${n}.png`); };
const FULL = 32767 / 65536;
const NAMES = ["OFF", "DELAY", "REVERB", "SHIMMER"];
// TYPE by number, then TIME, FEEDBACK, MIX as knob values (DELAY's TIME: a choice)
function effect(m, type, a, b, mix) {
  m.press(BTN.HOME); m.press(BTN.FX);
  m.fine(ENC.K1, -4); if (type) m.fine(ENC.K1, type);
  if (!type) return;
  m.fine(ENC.K2, -127); m.fine(ENC.K2, a); m.fine(ENC.K3, -127); m.fine(ENC.K3, b); m.fine(ENC.K4, -127); m.fine(ENC.K4, mix);
}

// ---- 1
if (OLD) {
  const n = machine(FW), o = machine(OLD);
  let diff = 0, heard = 0;
  for (let p = 0; p < 8; p++) {
    if (p === 3) continue; // 4 has a new sound in 1.2: past it in one turn (its LFO would leave another phase behind)
    if (p) {
      n.X.web_encoder(ENC.PRESETS, 1); n.render(4410); o.render(4410); // the effect off is a change: this turn only warns
      for (const m of [n, o]) { m.X.web_encoder(ENC.PRESETS, p === 4 ? 2 : 1); m.render(4410); }
    }
    n.dry(); o.render(2205 * 5); // the same time, without a hand on it
    for (const m of [n, o]) m.X.web_keys(1 << 7 | 1 << 11);
    const [a, a2] = n.render2(SR), [b, b2] = o.render2(SR);
    n.X.web_keys(0); o.X.web_keys(0);
    const [c, c2] = n.render2(SR * 2), [d, d2] = o.render2(SR * 2);
    for (let i = 0; i < a.length; i++) { if (a[i] !== b[i] || a2[i] !== b2[i]) diff++; }
    for (let i = 0; i < c.length; i++) { if (c[i] !== d[i] || c2[i] !== d2[i]) diff++; }
    heard += rms(a) > 0.005;
  }
  check(diff === 0 && heard === 7, `OFF: the presets (but 4, which is new) as in 1.1, sample for sample (${diff} differ)`);
}

// ---- 2
{
  const TICKS = [3, 4, 6, 8, 9, 12, 16, 18, 24, 36], NM = ["1/32", "1/16T", "1/16", "1/8T", "1/16.", "1/8", "1/4T", "1/8.", "1/4", "1/4."];
  const m = machine(FW); m.plain();
  const out = [];
  let ok = true;
  for (const [t, tempo, bpm] of [[2, 51, 120], [5, 51, 120], [7, 51, 120], [8, 51, 120], [5, 30, 87], [7, 102, 200]]) {
    m.press(BTN.HOME); m.press(BTN.SEQ); m.fine(ENC.K1, -127); m.fine(ENC.K1, tempo);
    effect(m, 1, t, 90, 100); m.render(SR);
    m.X.web_keys(1 << 19); m.render(1300); m.X.web_keys(0);
    const a = m.render(SR * 2.6), want = 60 / bpm * TICKS[t] / 24 * 2; // seen two echoes on: halved ones are told apart below
    // the first echo: the strongest likeness of the sound to itself, 40 ms and later
    const e = []; for (let i = 0; i + 64 < a.length; i += 64) e.push(rms(a.subarray(i, i + 64)));
    let best = 0, bl = 0;
    for (let l = 25; l < e.length / 2; l++) { let s = 0; for (let i = 0; i < e.length / 2; i++) s += e[i] * e[i + l]; if (s > bl * 1.02) { bl = s; best = l; } }
    const got = best * 64 / SR, sec = want / 2;
    out.push(`${NM[t]} at ${bpm}: ${(got * 1000).toFixed(0)} ms (${(sec * 1000).toFixed(0)})`);
    if (Math.abs(got - sec) > 0.006) ok = false;
    m.render(SR * 4);
  }
  check(ok, `DELAY: ${out.join(", ")}`);
}

// ---- 3
{
  const worst = { rise: 0, at: "", end: 0, endAt: "", pk: 0 };
  let n = 0, wet = true;
  const m = machine(FW);
  m.press(BTN.HOME); m.fine(ENC.K3, 127); // MIN7, cutoff open
  for (let type = 1; type < 4; type++) for (const a of type === 1 ? [0, 5, 9] : [0, 64, 127]) for (const b of [0, 64, 127]) for (const mix of [64, 127]) {
    effect(m, type, a, b, mix);
    m.X.web_keys(1 << 7); const [L1, R1] = m.render2(SR * 2); m.X.web_keys(0);
    m.render(SR * 2.5); // the sound's own release
    const t1 = rms(m.render(SR)), pk = Math.max(peak(L1), peak(R1));
    m.render(SR * 3); const t2 = rms(m.render(SR));
    m.render(SR * 14); const t3 = rms(m.render(SR));
    n++;
    const at = `${NAMES[type]} ${a} ${b} ${mix}`;
    if (t1 > 0.0005 && t2 / t1 > worst.rise) worst.rise = t2 / t1, worst.at = at;
    if ((type > 1 || b < 127) && t3 > worst.end) worst.end = t3, worst.endAt = at;
    worst.pk = Math.max(worst.pk, pk);
    if (b === 127 && t1 < 0.0003) wet = `${at}: ${t1.toFixed(5)}`;
  }
  check(worst.rise < 0.9, `${n} settings: every tail gets quieter (the slowest to ${(worst.rise * 100).toFixed(0)}% in 4 s: ${worst.at})`);
  check(worst.end < 0.002, `22 s after the key: next to nothing (DELAY at FEEDBACK 127 apart: it repeats for ~1 min) (${worst.end.toFixed(5)}, ${worst.endAt})`);
  check(wet === true, `a long tail is there 2.5 s after the key${wet === true ? "" : " (not: " + wet + ")"}`);
  check(worst.pk <= FULL * 1.0001, `and within full scale (${(20 * Math.log10(worst.pk / FULL)).toFixed(1)} dBFS)`);
}

// ---- 4
{
  const m = machine(FW); m.plain();
  m.key(60, 1); m.render(SR / 2);
  m.press(BTN.HOME); m.press(BTN.FX); m.fine(ENC.K4, 60); m.fine(ENC.K3, 40);
  // the bends of the sound: a jump is sharper than anything the effects make when left alone, past the first 60 ms
  const bend = (a) => { let b = 0; for (let i = 2; i < a.length; i++) b = Math.max(b, Math.abs(a[i] - 2 * a[i - 1] + a[i - 2])); return b; };
  const alone = [];
  for (let t = 0; t < 4; t++) { m.render(SR / 16); alone.push(bend(m.render(SR * 3))); if (t < 3) m.X.web_encoder(ENC.K1, 1); }
  let t = 3, jumps = [];
  for (const d of [-1, -1, 1, -1, -1, 1, 1, 1, -3, 3, -3]) {
    m.X.web_encoder(ENC.K1, d);
    const v = bend(m.render(SR * 0.6)), lim = Math.max(alone[t], alone[t + d]);
    if (v > lim * 1.3 + 0.0005) jumps.push(`${NAMES[t]} to ${NAMES[t + d]} ${v.toFixed(4)}`);
    t += d;
  }
  check(!jumps.length, `TYPE turned under a held sine: no jump (${jumps.join(", ") || "none sharper than the effects left alone"})`);
  m.key(60, 0); m.render(SR);
  check(peak(m.render(SR / 4)) < 0.001, "OFF: nothing left");
  effect(m, 2, 0, 127, 127);
  m.key(60, 1); m.render(SR); m.key(60, 0); m.render(SR / 2);
  const tail = rms(m.render(SR / 4));
  m.press(BTN.HOME); m.press(BTN.FX);
  m.X.web_encoder(ENC.K1, -1); m.render(SR); // REVERB -> DELAY
  const left = peak(m.render(SR));
  check(tail > 0.002 && left < 0.001, `REVERB to DELAY: the old tail is wiped (${tail.toFixed(4)} -> ${left.toFixed(5)})`);
}

// ---- 5
{
  let bad = 0, pk = 0, nan = 0;
  for (const mod of [0, 1]) for (let type = 1; type < 4; type++) {
    const m = machine(FW);
    if (mod) { m.press(BTN.GLO); m.press(BTN.GLO); m.turn(ENC.K1, 1); }
    m.fine(ENC.ALGORITHM, 7); // POLY
    effect(m, type, 5, 127, 127); m.press(BTN.HOME); m.fine(ENC.K4, 127); // RESO full
    let ks = 0;
    for (let i = 0; i < 24; i++) {
      ks = i % 6 === 5 ? 0 : ks | (1 << ((i * 7) % 27)); m.X.web_keys(ks);
      m.X.web_midi_in(0xb0, 74, (i * 37) & 127);
      const [L, R] = m.render2(SR / 6);
      for (const v of L) { if (!Number.isFinite(v)) nan++; } pk = Math.max(pk, peak(L), peak(R));
    }
    m.X.web_keys(0); m.render(SR * 25);
    if (peak(m.render(SR)) > 0.002) bad++;
  }
  check(!nan && pk <= FULL * 1.0001, `POLY, RESO 127, cutoff jumping, LINE and MOD: peak ${(20 * Math.log10(pk / FULL)).toFixed(1)} dBFS`);
  check(!bad, "and silent 25 s later");
}

// ---- 6
{
  const m = machine(FW);
  effect(m, 3, 100, 100, 77); m.render(4410);
  shot(m, "fx-shimmer");
  m.press(BTN.HOME); shot(m, "home-shimmer"); m.saveSound(); m.render(SR * 3);
  const s = m.store();
  check([...s.slice(8 + 34, 8 + 38)].join(" ") === "112 100 100 77", `saved with preset 1: ${[...s.slice(8 + 34, 8 + 38)].join(" ")}`);
  const n = machine(FW, s);
  n.press(BTN.FX); m.press(BTN.FX); m.render(SR); n.render(SR);
  check(n.knobs().join() === m.knobs().join(), "and there after a power cycle");
  n.X.web_keys(1 << 7); n.render(SR); n.X.web_keys(0); n.render(SR * 1.5);
  const dry = machine(FW); dry.dry(); dry.X.web_keys(1 << 7); dry.render(SR); dry.X.web_keys(0); dry.render(SR * 1.5);
  const wetTail = rms(n.render(SR / 4)), dryTail = rms(dry.render(SR / 4));
  check(wetTail > dryTail * 3 + 0.0003, `sounding too (1.5 s after the key ${wetTail.toFixed(5)}, without ${dryTail.toFixed(5)})`);
  effect(n, 2, 0, 127, 127);
  n.X.web_keys(1 << 7); n.render(SR);
  n.press(BTN.HOME); n.press(BTN.GLO); n.press(BTN.GLO); n.turn(ENC.K1, 1); // something to save, under the tail
  n.X.web_keys(0); n.render(SR * 4);
  const early = n.store()[6]; n.render(SR * 12);
  check(early === 0 && n.store()[6] === 1, "saving waits for the tail (8 s at most)");
  for (const [t, name] of [[1, "delay"], [2, "reverb"]]) { effect(n, t, t === 1 ? 7 : 30, 80, 60); n.render(4410); shot(n, "fx-" + name); }
}
done();
