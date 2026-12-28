# PRISM

![PRISM](docs/card.png)

**Eight synth engines for the M-VAVE FM-1**, inspired by the synthesis behind legendary 80s and 90s synths:
wavetable, supersaw, virtual analog, FM, additive, 8-bit chip, chip arp and a formant voice that talks. Each has its
own pixel character on the screen. Play a chord of up to four notes with one key, or switch to POLY for a 4-voice
polysynth. A filter of five types (LP12, LP24, BP, HP, COMB), an ADSR, an LFO with seven shapes, a 4-route modulation matrix, an arpeggiator with
latch, a 16-step sequencer with 8 patterns and an effect (delay, reverb or shimmer). Eight presets, kept in flash.

Inspired by the ALM Busy Circuits MCO MkII (not affiliated with ALM).

By **oasi instruments**. Made with [foma](https://github.com/konsumer/foma) on Felucca's platform. GPL-3.0-only.

- **Try it in your browser**: <https://shipbuilding.github.io/prism-fm1/> (the same firmware, compiled to WebAssembly)
- **Watch the demo**: [PRISM 1.3 on YouTube](https://www.youtube.com/watch?v=cW9LA9aGmRk)
- **Install it**: from [The Firmware Hub](https://thefirmwarehub.com/), or from the page above, in Chrome or Edge
- **Japanese manual**: [README_ja.md](README_ja.md)
- **Cheat sheet** (one A4 page): [PNG](docs/cheatsheet.png) · [PDF](docs/cheatsheet.pdf) · Japanese: [PNG](docs/cheatsheet_ja.png) · [PDF](docs/cheatsheet_ja.pdf)

Version **1.4**. Installing firmware is at your own risk.

## The start screen

At power-on a white beam falls into a crystal and splits into the eight engines' colours, each ending in its
character (about two seconds). Any key, button or knob goes straight to HOME, and what you touched works as usual;
MIDI notes play during it too.

## The engines

`SELECT` picks the engine. `KNOB1` / `KNOB2` on the HOME page are its two timbre controls; their names change with the
engine.

| Engine  | KNOB1  | KNOB2  | What it is                                                                                     |
| ------- | ------ | ------ | ---------------------------------------------------------------------------------------------- |
| WAVE    | MORPH  | WARP   | 8 single-cycle waves morphed in a row; WARP stretches the phase 1–4x, a hard-sync-like edge     |
| SUPER   | DETUNE | MIX    | 7 detuned saws, the side saws spread left and right                                             |
| VA      | PWM    | DETUNE | an anti-aliased saw and a pulse (polyBLEP); pulse width 50–5 %, osc 2 up to +40 cents           |
| FM      | INDEX  | RATIO  | 2 operators, 12 ratios from 0.5 to 8, feedback with the index                                   |
| ADD     | BRIGHT | ODD    | 16 harmonics: how fast they fall off, how much the even ones are taken out                       |
| CHIP    | WAVE   | COLOR  | an 8-bit chip voice in the manner of the C64's sound chip (below)                               |
| CHIPARP | WAVE   | COLOR  | the same, its chord played as an arpeggio at 50 Hz, as the old games did                        |
| FORMANT | VOWEL  | SIZE   | a sung vowel on every note: A E I O U in a row; SIZE from a big voice to a small one            |

**CHIP**: WAVE picks TRI, SAW, PULSE, NOISE, TRI&SAW, SAW&PUL (the chip's combined waveforms), RING or SYNC. COLOR is
the pulse width (PULSE, SAW&PUL), the crush (fewer bits, 12 down to 4, and a lower rate, down to 1/8: TRI, SAW, NOISE,
TRI&SAW), or the partner's ratio, 1–4x (RING, SYNC). The noise is a 23-bit shift register clocked by the phase.

## Chords, MONO and POLY

`ALGORITHM` picks the chord: UNISON, OCTAVE, FIFTH, POWER, MAJOR, MINOR, SUS2, SUS4, MAJ7, MIN7, DOM7, MIN9, ADD9, DIM,
AUG, QUARTAL, and last **POLY**.

- **MONO** (every chord): one key plays the chord; the last note wins, and letting go goes back to a note still held
  (legato). INVERT (GLO page) raises the lowest notes an octave.
- **POLY**: four voices, a key each, each with its own envelope and filter (and its own ENV, VELO, KEY and RAND in the
  matrix). A fifth note takes a voice at rest, else the oldest released, else the oldest. WIDTH spreads the voices.

## The pages

| Button             | Page | KNOB1   | KNOB2   | KNOB3   | KNOB4   |
| ------------------ | ---- | ------- | ------- | ------- | ------- |
| HOME               | HOME | (engine) | (engine) | CUTOFF | RESO   |
| HOME again         | FILT | TYPE (LP12 LP24 BP HP COMB) | ENV>F | CUTOFF | RESO |
| ENV                | ENV  | ATTACK  | DECAY   | SUSTAIN | RELEASE |
| LFO                | LFO  | RATE    | DEPTH   | TARGET (TIMB COLR CUT PTCH) | ENV>F (envelope to cutoff) |
| LFO again          | LFO2 | SHAPE   | KEYSYNC (FREE KEY) | PHASE | FADE |
| GLO                | GLO  | INVERT  | WIDTH   | GLIDE   | DRIVE   |
| GLO again          | OUT  | OUTPUT (LINE MOD) | | | |
| FX (a tap)         | FX   | TYPE    | TIME / PREDLY / OCTAVE | FEEDBK / DECAY | MIX |
| EDIT               | MTX  | ROUTE   | SOURCE  | DEST    | AMOUNT (−64..+63) |
| ARP                | ARP  | MODE    | RATE    | OCTAVE  | GATE    |
| SEQ                | SEQ  | TEMPO   | LENGTH  | GATE    | SYNC (INT EXT) |

The middle of the screen follows the page: the engine's icon, moving a little, and while a note
sounds (or KNOB1 / KNOB2 turns) its waveform as the modulation moves it (HOME, GLO, ARP), the
envelope's shape and the level of the note playing (ENV), the LFO over the last 2 seconds (LFO, LFO2), the matrix's
four routes (MTX), the 16 steps (SEQ), the filter's curve (FILT), the effect's tail (FX). Two dots under a tab: its button has a second page.

A knob that picks from a list (a shape, a target, a chip wave, a length) moves one choice a detent, however fast. The
others go faster when turned faster; with `SEL` held, one a detent.

- **Filter** (HOME again), kept with the preset. CUTOFF, RESO and ENV>F are the same ones as on HOME and LFO.
  - **LP12**: low-pass, 12 dB an octave, the filter PRISM always had. RESO comes in near the end of the knob.
  - **LP24**: low-pass, twice as steep; RESO is heard from the middle of the knob on.
  - **BP**: band-pass, only what is around CUTOFF.
  - **HP**: high-pass, 24 dB an octave, takes the lows out.
  - **COMB**: a short echo tuned by CUTOFF (46 Hz to 4.2 kHz); RESO is how long it rings, up to a string-like tone.
- **LFO**: SINE, TRI, SAW+, SAW−, SQUARE, S&H, SMOOTH. KEYSYNC KEY starts it from PHASE with each note; FADE brings it
  in after the note's start, per voice (delayed vibrato).
- **Matrix**: four routes. Sources LFO, S&H, ENV, VELO, KEY, MODWH, AFTER, RAND. Destinations TIMBRE, COLOR, CUTOFF,
  RESO, PITCH (±12 semitones), AMP, WIDTH, LFORATE.

## FX: the effect, and the keys as a map

**Tap `FX`** for the effect's page. One effect at a time, kept with the preset:

- **DELAY**: TIME is a note's length at the tempo (1/32 to 1/4., halved when longer than a second); each repeat is a
  little darker.
- **REVERB**: PREDLY, DECAY.
- **SHIMMER**: a reverb whose tail comes back in an octave up; OCTAVE is how much.

**Hold `FX`** and the screen shows what the keys pick (they make no sound; a note already held goes on):

- the 16 white keys from the left: the 16 chords, UNISON to QUARTAL
- the black keys from the left: patterns 1–8, then POLY, ARP and LATCH on or off

## Arpeggiator and sequencer

- **ARP** turns the arpeggiator on (and opens its page; on its page it turns it off). UP, DOWN, UPDN, RAND, ORDER;
  1/4 to 1/32 with triplets; 1–4 octaves. The tempo is under RATE; `SEL` + `KNOB2` changes it (the same TEMPO as on
  the SEQ page). In MONO each step is the chord; in POLY each step has its own voice.
- **LATCH** (`SEL` + `ARP`): the notes play on after the keys are let go. A new chord after letting go of all
  replaces them; a key added while others are held joins.
- **SEQ**: 1–16 steps, 8 patterns. On the SEQ page `PRESETS` picks the pattern: at once when stopped, at the end of the
  pattern playing when it runs. `PLAY` starts and stops; a key held while it plays transposes it (from C4). `REC`
  records steps: each key a step, `SEL` a rest, `REC` again to end. SYNC EXT follows the MIDI clock and its start and
  stop.

## Presets and saving

`PRESETS` picks preset 1–8. With unsaved changes (a `*` after the preset number) the first turn only warns; a second
turn drops the changes, `SAVE` saves them.

`SAVE` asks where to: `PRESETS` picks the slot (it shows what is there now), `SAVE` again is yes, `SEL` is no.

## SHIFT (SEL)

`SEL` alone does nothing; held, it is SHIFT:

| With SEL held   | Does                                                         |
| --------------- | ------------------------------------------------------------ |
| SAVE            | load this preset's factory sound (it asks)                    |
| PRESETS (SEQ)   | copy the pattern to another (it asks, PRESETS picks where to) |
| REC             | empty the pattern (it asks)                                   |
| ARP             | LATCH on or off                                               |
| KNOB2 (ARP)     | the tempo, 40–240 BPM                                         |
| any other knob  | fine: one a detent, however fast                              |

## Output level, octave, MIDI

- `GLO` twice, KNOB1: the output level, **LINE** for audio gear or **MOD** (+12 dB into a stereo-linked limiter, up to
  full scale) for a modular rig. It is shown at the top left. The FM-1's own output stage sets the voltage either way: for full
  Eurorack levels put a line-to-modular interface in between.
- `OCT−` / `OCT+`: ±2 octaves.
- **MIDI in** over USB and the TRS jack: notes, pitch bend (±2), CC 74 cutoff, CC 71 resonance, CC 1 (mod wheel) and
  channel pressure for the matrix, the clock for SYNC EXT. The keys are sent out over USB MIDI.

## Factory presets

One an engine, in `SELECT`'s order, each made to sound like its icon:

1. WAVE, MIN7: the sea, a slow swell that rolls the wavetable and the filter; REVERB
2. SUPER, ADD9: the star, a bright chord that twinkles off; SHIMMER
3. VA, OCTAVE: the little synth, a round, bouncing pluck; DELAY 1/8
4. FM, MAJ7: the bell, struck once, it rings away; SHIMMER
5. ADD, POWER: the stack, harmonics piling up while the key is held; REVERB
6. CHIP, UNISON: the walking chip, short square steps with a little hop; DELAY 1/16.
7. CHIPARP, MAJOR: the stairs, a chord run up step by step; DELAY 1/8
8. FORMANT, UNISON: the talker, a syllable and another vowel each LFO cycle, the mod wheel speeds it up; REVERB, low

A preset saved as an earlier version shipped it becomes the new one; one you changed stays as it is.

## Factory patterns

An eight-part progressive rock suite, most of it in odd meters (steps are 16ths; notes as from C4):

1. Overture: a weaving Dorian line, 7/8
2. The riff: low Phrygian with a tritone, 5/8
3. Flight: Lydian arpeggios, 15/16
4. The machine: octave jumps, 13/16 (3+3+3+4)
5. Fanfare: harmonic minor, 11/16
6. The climb: voices rising over a pedal, 12/16
7. The storm: diminished runs, 9/16
8. Finale: C A♭ B♭ E♭ F, 4/4 counted 3+3+3+3+4

Coming from 1.1 or older, patterns you changed are kept; the ones you never touched become these.

## Installing, leaving, rescue

- **Install**: from The Firmware Hub or the page above (Chrome or Edge, USB), or `./fm1 flash` from a computer.
- **Leave it**: install any other firmware, or M-VAVE's V15 (the page's Rescue tab), from PRISM: it has the update
  loader.
- **Rescue**: hold `OCT−` while switching on (the USB rescue), then install from the page.
- **Flash chip**: both the first units' Puya P25Q80 (`0x856014`) and the newer UC25HQ80 (`0xB36014`) are accepted.
- **Saved data**: PRISM keeps its presets, patterns and settings in the settings area of Felucca's flash layout. Other
  firmwares that use the same area may overwrite PRISM's saved data, and PRISM theirs: back up what you want to keep
  before you switch. 1.4 reads what every earlier version saved, but 1.3 and older can't read what 1.4 has saved. When PRISM finds data that isn't its own, it starts from its factory settings.

## Building

Only Docker is needed (on Apple Silicon, turn on Docker Desktop's Rosetta for x86_64/amd64 emulation):

```sh
./fm1 dev     # http://localhost:8000: the emulator, the installer, the rescue; rebuilds on every save
./fm1 build   # build/web/ and build/prism-VERSION.fwsc
./fm1 flash   # install the build over USB (python3 on the computer)
```

The firmware is `src/main.c`; what it can call is `platform/fm1.h`. See [docs/foma.md](docs/foma.md) for the platform,
its rules (integers only, a short `audio()`, …) and the build options.

### Tests

`tools/*_test.js` run the emulator build (`build/web/firmware.wasm`) headless in Node and play PRISM through its panel:
the engines (pitch, harmonics, stability at every setting), the levels, the matrix, the LFO's shapes, POLY, the
arpeggiator and latch, the sequencer and its patterns (internal and MIDI clock), the dialogs and SHIFT, the screen, the start screen.

```sh
node tools/play_test.js build/web/firmware.wasm
```

## License and credits

GPL-3.0-only (`LICENSE`); the parts and their authors are in [LICENSING.md](LICENSING.md). PRISM's own code is
`src/main.c` and `tools/*_test.js`. It stands on foma (konsumer), Felucca's platform (Leo Kuroshita, Hügelton
Instruments), SLOOP (isod89) and Dinghy (zvenson). PRISM has no sound files: every sound is computed.

PRISM's CHIP engine is its own take on the sound of the C64's chip; no code of other chip emulators is in it.
"M-VAVE" and "FM-1" belong to their owners. This project is not made or endorsed by M-VAVE or by the makers of the
instruments it was inspired by.
