// PRISM 2.0: the tempo on the ARP page
//  1. SEL + KNOB2 is the TEMPO of the SEQ page; RATE stays; KNOB2 alone is RATE and leaves the tempo
//  2. the arpeggio follows: twice the tempo, twice the notes
//  3. the display: TEMPO while SEL is held, RATE and the tempo after; the same on entering the page
//  4. SYNC EXT: SEL + KNOB2 changes nothing
//  5. from end to end: 40 and 240, no wrapping; kept over a power cycle
//  6. recording: SEL + KNOB2 is no rest; SEL + ARP is still LATCH; other pages keep SEL + KNOB2 as the fine turn
//   node arp_tempo_test.js firmware.wasm [OUTDIR for screenshots]
const { SR, ENC, BTN, hz, level, machine, check, done } = require("./panel.js");
const FW = process.argv[2], OUT = process.argv[3];
const shot = (m, n) => { if (OUT) m.shot(`${OUT}/arp-${n}.png`); };
const P = { arpOn: 7, arp: 1544, seq: 1548, pat: 1552 };
const flush = (m) => { m.render(SR * 12); return m.store(); };
const bpm = (v) => 40 + Math.floor((v * 200) / 127);
const selTurn = (m, e, n) => { m.hold(BTN.SEL, 1); m.turn(e, n); m.hold(BTN.SEL, 0); };

let m = machine(FW); m.plain();
m.press(BTN.ARP);
const s0 = flush(m);
shot(m, "1-page");
const rest = m.knobs();
m.hold(BTN.SEL, 1);
shot(m, "2-sel");
const held = m.knobs();
check(held[1] !== rest[1] && [0, 2, 3].every((k) => held[k] === rest[k]), "SEL held: only KNOB2's place changes");
m.turn(ENC.K2, 1); m.turn(ENC.K2, 1); m.turn(ENC.K2, 1);
shot(m, "3-turned");
check(m.knobs()[1] !== held[1], "the TEMPO shown follows the turn");
m.hold(BTN.SEL, 0);
shot(m, "4-after");
const after = m.knobs();
check(after[1] !== rest[1] && after[1] !== held[1], "let go: RATE again, with the new tempo");
let s = flush(m);
check(s[P.seq] === s0[P.seq] + 3 && s[P.arp + 1] === s0[P.arp + 1], `SEL + KNOB2, 3 detents: TEMPO ${bpm(s0[P.seq])} -> ${bpm(s[P.seq])}, RATE the same`);
const tempo = s[P.seq];
m.turn(ENC.K2, 1);
s = flush(m);
check(s[P.seq] === tempo && s[P.arp + 1] !== s0[P.arp + 1], "KNOB2 alone: RATE, the tempo stays");
m.turn(ENC.K2, -1);
const onArp = m.knobs()[1];
m.press(BTN.HOME); m.press(BTN.ARP);
check(m.knobs()[1] === onArp, "the page opened again: the same picture");

// 2: note onsets of C4 / C5 in turn (OCTAVE 2), counted
const count = (bpmV) => {
  const m = machine(FW); m.plain();
  m.press(BTN.ARP);
  m.fine(ENC.K3, -4); m.turn(ENC.K3, 1);
  m.hold(BTN.SEL, 1); m.X.web_encoder(ENC.K2, -127); m.render(8820);
  for (let i = 0; i < bpmV; i++) { m.X.web_encoder(ENC.K2, 1); m.render(11025); }
  m.hold(BTN.SEL, 0);
  m.key(60, 1);
  let n = 0, was = 0;
  for (let i = 0; i < 600; i++) {
    const a = m.render(441), hi = level(a, hz(72)) > level(a, hz(60)) ? 1 : 2;
    if (Math.max(level(a, hz(72)), level(a, hz(60))) < 0.002) continue;
    if (hi !== was) n++, was = hi;
  }
  return n;
};
const slow = count(26), fast = count(103); // 80 and 202 BPM
const want = [80, 202].map((b) => (b / 60) * 4 * 6);
check(Math.abs(slow - want[0]) <= 2 && Math.abs(fast - want[1]) <= 3, `6 s of 1/16: ${slow} notes at 80 BPM (${want[0]}), ${fast} at 202 (${want[1].toFixed(0)})`);

// 4
m = machine(FW);
m.press(BTN.GLO); m.press(BTN.GLO); m.fine(ENC.K2, 1);
m.press(BTN.ARP);
s = flush(m);
shot(m, "5-ext");
m.hold(BTN.SEL, 1); shot(m, "6-ext-sel");
const ext = m.knobs()[1]; m.turn(ENC.K2, 5);
check(m.knobs()[1] === ext, "SYNC EXT: the picture stays");
m.hold(BTN.SEL, 0);
let s2 = flush(m);
check(s[P.seq + 3] >= 64 && s2[P.seq] === s[P.seq] && s2[P.arp + 1] === s[P.arp + 1], "SYNC EXT: neither TEMPO nor RATE moves");

// 5
m = machine(FW); m.press(BTN.ARP);
selTurn(m, ENC.K2, -127); selTurn(m, ENC.K2, -5);
shot(m, "7-min");
check(bpm(flush(m)[P.seq]) === 40, "the lowest: 40");
selTurn(m, ENC.K2, 127); selTurn(m, ENC.K2, 5);
shot(m, "8-max");
s = flush(m);
check(bpm(s[P.seq]) === 240, "the highest: 240");
const m2 = machine(FW, s);
check(flush(m2)[P.seq] === s[P.seq], "kept over a power cycle");

// 6
m = machine(FW); m.plain();
m.press(BTN.SEQ); m.press(BTN.REC);
m.key(60, 1); m.render(4410); m.key(60, 0); m.render(4410);
m.press(BTN.ARP); selTurn(m, ENC.K2, 2);
m.key(64, 1); m.render(4410); m.key(64, 0); m.render(4410);
m.press(BTN.REC);
s = flush(m);
check([...s.slice(P.pat, P.pat + 2)].join(" ") === "60 64", "recording: SEL + KNOB2 on the ARP page is no rest");
m = machine(FW); m.press(BTN.ARP);
const a0 = flush(m)[P.arpOn];
m.hold(BTN.SEL, 1); m.press(BTN.ARP); m.hold(BTN.SEL, 0);
check(flush(m)[P.arpOn] !== a0, "SEL + ARP: still LATCH");
m = machine(FW); m.press(BTN.ARP); s = flush(m); // (the first save)
m.press(BTN.HOME); selTurn(m, ENC.K2, 3);
m.press(BTN.SEQ); selTurn(m, ENC.K2, -1);
check(flush(m)[P.seq] === s[P.seq], "HOME and SEQ: SEL + KNOB2 leaves the tempo");
done();
