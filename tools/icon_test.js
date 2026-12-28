// The engines' icons: one each, moving while nothing sounds; the waveform while a note sounds or TIMBRE / COLOR turns;
// back to the icon after; the sound is not touched by any of it.
//   node icon_test.js firmware.wasm [DIR for pictures]
const path = require("path");
const { machine, SR, ENC, BTN } = require("./panel.js");
const [FW, OUT] = process.argv.slice(2);
let fails = 0;
const check = (ok, msg) => { console.log(ok ? "ok  " : "FAIL", msg); if (!ok) fails++; };
const NAMES = ["WAVE", "SUPER", "VA", "FM", "ADD", "CHIP", "CHIPARP", "FORMANT", "PLUCK", "BELL", "BOWED", "BLOWN"];
const m = machine(FW);
m.X.web_boot(); m.render(SR * 2.7);
const pic = () => m.area(88, 67, 152, 131);
// an icon is made of 4 x 4 px dots; a line is not
const icon = () => { const f = m.fb(); let lit = 0; for (let y = 67; y < 131; y += 4) for (let x = 88; x < 152; x += 4) { const c = f[y * 240 + x]; if (c) lit++; for (let j = 0; j < 16; j++) if (f[(y + (j >> 2)) * 240 + x + (j & 3)] !== c) return false; } return lit > 40; };
const frames = (sec) => { const s = new Set(); for (let t = 0; t < sec * 20; t++) { m.render(SR / 20); s.add(pic()); } return s; };
const shot = (n) => OUT && m.shot(path.join(OUT, n + ".png"));

check(icon(), "after the start screen: an icon");
const seen = [];
for (let e = 0; e < 12; e++) {
  const f = frames(2);
  check(icon() && f.size >= 2 && f.size <= (e === 7 ? 10 : 3), `${NAMES[e]}: an icon that moves (${f.size} pictures)`);
  seen.push(f); shot(`icon-${e}-${NAMES[e]}`);
  m.key(60, 1); m.render(SR / 4);
  const wave = !icon(); shot(`wave-${e}-${NAMES[e]}`);
  m.key(60, 0); m.render(SR * 0.2);
  const still = !icon();
  m.render(SR * 4);
  check(wave && still && icon(), `${NAMES[e]}: the waveform while it sounds, the icon again after`);
  m.turn(ENC.SELECT, 1);
}
check(new Set(seen.flatMap((s) => [...s])).size === seen.reduce((n, s) => n + s.size, 0), "every engine has its own");
m.turn(ENC.K1, 1); // (WAVE again)
check(!icon(), "TIMBRE turned in silence: the waveform");
m.render(SR); check(!icon(), "for a while");
m.render(SR); check(icon(), "then the icon");
m.turn(ENC.K3, 1); check(icon(), "CUTOFF does not call it");
m.turn(ENC.K1, 1); m.turn(ENC.SELECT, 1); check(icon(), "a new engine: its icon at once");
for (const [n, b] of [["GLO", BTN.GLO], ["ARP", BTN.ARP]]) { m.press(b); m.render(SR / 4); check(icon(), `${n}: the icon too`); }
m.press(BTN.ARP); m.render(SR / 4);
for (const [n, b] of [["ENV", BTN.ENV], ["LFO", BTN.LFO], ["MTX", BTN.EDIT], ["SEQ", BTN.SEQ]]) { m.press(b); const a = m.area(88, 67, 152, 131); m.render(SR); check(!icon(), `${n}: its own picture`); }
m.press(BTN.HOME); m.render(SR / 4); check(icon(), "HOME: back");
m.press(BTN.SAVE); { const a = m.area(0, 64, 240, 146); m.render(SR); check(a === m.area(0, 64, 240, 146), "a dialog: nothing moves over it"); }
m.press(BTN.SEL); m.render(SR * 0.3); check(icon(), "and it comes back after");
m.press(BTN.PLAY); { let bad = 0; m.render(SR / 3); for (let i = 0; i < 40; i++) { m.render(SR / 10); bad += icon(); } check(!bad, "the sequencer playing: the waveform stays, through the gaps"); }
m.press(BTN.PLAY); m.render(SR * 5); check(icon(), "stopped: the icon");
// FORMANT's mouth
m.turn(ENC.SELECT, 7 - 1);
{ const mouths = new Set(); for (const v of [0, 32, 32, 32, 32]) { m.fine(ENC.K1, v || -127); m.render(SR * 2.5); for (const p of frames(2)) mouths.add(p); shot(`mouth-${mouths.size}`); } check(mouths.size === 10, `FORMANT: five mouths, two pictures each (${mouths.size})`); }
console.log(fails ? `${fails} FAILED` : "ALL PASSED");
process.exitCode = fails ? 1 : 0;
