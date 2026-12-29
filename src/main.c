/* PRISM: a multi-engine chord voice for the M-VAVE FM-1, made with foma.
 *
 * MONO: one key plays a chord of up to four notes. POLY (the last "chord"): four voices, a key each, each with
 * its own envelope and filter. Twelve engines, a resonant filter, an ADSR, two LFOs, a modulation matrix, glide,
 * drive, an arpeggiator and a 16-step sequencer. Eight presets, kept in flash.
 *
 *   keys / MIDI in   MONO: the root note (last note wins; notes held = legato). POLY: a voice a note
 *   SELECT           the engine: WAVE SUPER VA FM ADD CHIP CHIPARP (CHIP: 8-bit, its chord as a 50 Hz arpeggio) FORMANT (vowels)
 *                    PLUCK BELL BOWED BLOWN (a string, a bell, a bow, a reed: struck by each note, they ring by themselves)
 *   ALGORITHM        the chord (16 kinds), then POLY
 *   ARP or SEQ, never both: the arpeggiator on stops the sequencer; SEQ, PLAY, REC or a start over MIDI turns the arpeggiator off
 *   ARP              the arpeggiator on (and its page); on its page: off.  MODE RATE OCTAVE GATE
 *   SEQ              the sequencer's page: 16 steps.  TEMPO LENGTH GATE DIR (the way it plays: FWD REV PING RAND WALK)
 *                    SEQ again: CHANCE (how likely each step sounds, 100 %: always) ROTATE (the step it starts from)
 *                    RATCHET (how often a step is struck two or three times) OCTAVE (how often it leaps one, up or down); a pattern's own
 *   PLAY / REC       start / stop; step recording (each key a step, SEL a rest, REC to end)
 *   PRESETS          the preset slot (1..24); SAVE stores the sound in it, SEL goes back to the factory sound
 *   HOME ENV LFO GLO the page the four knobs edit
 *     HOME   TIMBRE  COLOR   CUTOFF  RESO     (TIMBRE / COLOR: what each engine calls them)
 *            HOME again: the filter, TYPE (LP12 LP24 BP HP COMB LADDER) ENV>F CUTOFF RESO
 *     ENV    ATTACK  DECAY   SUSTAIN RELEASE
 *            ENV again: the filter's own envelope, the same as ENV until a knob turns; SEL + ENV there: the same again
 *     LFO    RATE    DEPTH   DEST    ENV>F    (DEPTH DEST: the matrix's first route from this LFO)
 *            again and again: SHP1, its SHAPE KEYSYNC PHASE FADE; LFO2, RATE DEPTH DEST SHAPE; SHP2; and round
 *            SEL + LFO: straight from one LFO to the other
 *     GLO    INVERT  WIDTH   GLIDE   DRIVE
 *     MTX    ROUTE   SOURCE  DEST    AMOUNT   (EDIT: the modulation matrix, 8 routes)
 *            sources       LFO1 LFO2 S&H ENV VELO KEY MODWH AFTER RAND
 *            destinations  TIMBRE COLOR CUTOFF RESO PITCH(+-12) VIBRATO(+-2) AMP WIDTH, the LFOs' rates, the effect's three knobs
 *            GLO again: SYS, for all presets: OUTPUT, LINE (audio gear) or MOD (+12 dB, limited, for a modular rig);
 *            SYNC, INT or EXT (MIDI clock)
 *            and again: TMPO, the tempo wanders: LOW HIGH (its ends, from TEMPO) BY (OFF, WALK) EVERY (how long it takes to
 *            the next place, 1BEAT .. 8BAR); for SEQ, ARP and the effects in time
 *   OCT- OCT+        octave
 *   FX (a tap)       the effect's page: TYPE (OFF DELAY TAPE REVERB SHIMMER CRUSH PHASER CHORUS FLANGER PAN), two knobs
 *                    of its own, MIX; lit while one is on
 *   FX held + a key  white: the chord (16); black: pattern 1..8 (9..16 from there), POLY, ARP, LATCH
 *   MIDI             CC 74 cutoff, CC 71 resonance; CC 1 (mod wheel) and channel pressure feed the matrix;
 *                    pitch bend +-2
 *
 * The chip has no FPU: everything here is integers (Q15 levels, 32-bit phases). */
#include "fm1.h"

/* ================================================================ data */

enum { E_WAVE, E_SUPER, E_VA, E_FM, E_ADD, E_CHIP, E_CHIPARP, E_FORMANT,
       E_PLUCK, E_BELL, E_BOWED, E_BLOWN, E_COUNT }; /* saved by number: new ones go last */
static const char *const ENAME[E_COUNT] = {"WAVE", "SUPER", "VA", "FM", "ADD", "CHIP", "CHIPARP", "FORMANT",
                                           "PLUCK", "BELL", "BOWED", "BLOWN"};
static const uint16_t ECOLOR[E_COUNT] = {RGB(90, 200, 255),  RGB(255, 110, 190), RGB(255, 170, 60), RGB(130, 255, 140),
                                         RGB(190, 150, 255), RGB(230, 255, 90),  RGB(90, 255, 220), RGB(255, 95, 80),
                                         RGB(236, 164, 92), RGB(255, 212, 90),   RGB(244, 90, 124), RGB(128, 164, 255)};
static const char *const ELABEL[E_COUNT][2] = {{"MORPH", "WARP"},   {"DETUNE", "MIX"}, {"PWM", "DETUNE"}, {"INDEX", "RATIO"},
                                               {"BRIGHT", "ODD"},   {"WAVE", "COLOR"}, {"WAVE", "COLOR"},
                                               {"VOWEL", "SIZE"},     {"DECAY", "PICK"}, {"DECAY", "SPREAD"},
                                               {"PRESS", "POS"},      {"AIR", "TONE"}};
static int is_chip(int e) { return e == E_CHIP || e == E_CHIPARP; }
static int is_phys(int e) { return e >= E_PLUCK && e <= E_BLOWN; } /* the ones with a state of their own */

/* ---- CHIP: an 8-bit chip voice in the manner of the C64's sound chip. TIMBRE picks the waveform; COLOR is the
 * pulse width, the crush (fewer bits, a lower rate) or the partner's ratio (RING, SYNC), as the waveform takes */
enum { C_TRI, C_SAW, C_PULSE, C_NOISE, C_TRISAW, C_SAWPUL, C_RING, C_SYNC, C_COUNT };
static const char *const CNAME[C_COUNT] = {"TRI", "SAW", "PULSE", "NOISE", "TRI&SAW", "SAW&PUL", "RING", "SYNC"};
static const char *const CCOLOR[C_COUNT] = {"CRUSH", "CRUSH", "WIDTH", "CRUSH", "CRUSH", "WIDTH", "RATIO", "RATIO"};
static int chip_mode(int v) { return v * C_COUNT >> 7; }
#define CHIP_ARP_FRAMES 882 /* CHIPARP: a chord note each 1/50 s, as the old games did */

typedef struct {
  const char *name;
  uint8_t n;
  int8_t iv[4];
} chord_t;
/* the last "chord", POLY, is not one: a voice a key (4 voices), each with its own envelope and filter */
#define CHORD_COUNT 17
#define CH_POLY 16
static const chord_t CHORDS[CHORD_COUNT] = {
    {"UNISON", 1, {0}},          {"OCTAVE", 2, {0, 12}},        {"FIFTH", 2, {0, 7}},          {"POWER", 3, {0, 7, 12}},
    {"MAJOR", 3, {0, 4, 7}},     {"MINOR", 3, {0, 3, 7}},       {"SUS2", 3, {0, 2, 7}},        {"SUS4", 3, {0, 5, 7}},
    {"MAJ7", 4, {0, 4, 7, 11}},  {"MIN7", 4, {0, 3, 7, 10}},    {"DOM7", 4, {0, 4, 7, 10}},    {"MIN9", 4, {0, 3, 10, 14}},
    {"ADD9", 4, {0, 4, 7, 14}},  {"DIM", 3, {0, 3, 6}},         {"AUG", 3, {0, 4, 8}},         {"QUARTAL", 4, {0, 5, 10, 15}},
    {"POLY", 1, {0}},
};

/* PG_COUNT: the sound's pages of 4 values; then the matrix, and the arpeggiator and sequencer (kept apart from
 * the presets) */
enum { PG_MAIN, PG_ENV, PG_LFO, PG_GLO, PG_SHP1, PG_COUNT, PG_MTX = PG_COUNT, PG_ARP, PG_SEQ, PG_OUT, PG_FX, PG_FILT, PG_FENV, PG_LFOB, PG_SHPB, PG_SEQ2, PG_TMPO, NPAGES };
static const char *const PGNAME[NPAGES] = {"HOME", "ENV", "LFO1", "GLO", "SHP1", "MTX", "ARP", "SEQ", "SYS", "FX", "FILT", "FENV", "LFO2", "SHP2", "SEQ2", "TMPO"};
static const uint8_t PGBTN[NPAGES] = {BTN_HOME, BTN_ENV, BTN_LFO, BTN_GLO, BTN_LFO, BTN_EDIT, BTN_ARP, BTN_SEQ, BTN_GLO, BTN_FX, BTN_HOME, BTN_ENV, BTN_LFO, BTN_LFO, BTN_SEQ, BTN_GLO};
static int is_seq(int pg) { return pg == PG_SEQ || pg == PG_SEQ2; }
/* the tabs on the screen; the LFO's button has four pages: each LFO's own, and its shape's (SHP) */
static int is_lfo(int pg) { return pg == PG_LFO || pg == PG_SHP1 || pg == PG_LFOB || pg == PG_SHPB; }
static int lfo_of(int pg) { return pg == PG_LFOB || pg == PG_SHPB; } /* 0 LFO1, 1 LFO2 */
#define TABS 7
static const uint8_t TAB_PAGE[TABS] = {PG_MAIN, PG_ENV, PG_LFO, PG_GLO, PG_MTX, PG_ARP, PG_SEQ};

/* ---- the LFO's shapes */
enum { L_SINE, L_TRI, L_SAWUP, L_SAWDN, L_SQUARE, L_SH, L_SMOOTH, L_COUNT };
static const char *const LNAME[L_COUNT] = {"SINE", "TRI", "SAW+", "SAW-", "SQUARE", "S&H", "SMOOTH"};
static int lfo_shape(int v) { return v * L_COUNT >> 7; }

/* ---- the arpeggiator and the sequencer */
enum { A_UP, A_DOWN, A_UPDN, A_RAND, A_ORDER, A_COUNT };
static const char *const ANAME[A_COUNT] = {"UP", "DOWN", "UPDN", "RAND", "ORDER"};
#define RATES 6
static const uint8_t RATE_TICKS[RATES] = {24, 12, 8, 6, 4, 3}; /* MIDI clock ticks a step: 24 a beat */
static const char *const RATE_S[RATES] = {"1/4", "1/8", "1/8T", "1/16", "16T", "1/32"};
#define STEPS 16
static const char *const NOTE_S[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
static const char *const AL[4] = {"MODE", "RATE", "OCTAVE", "GATE"};
static const char *const SL[4] = {"TEMPO", "LENGTH", "GATE", "DIR"};
static int arp_mode(int v) { return v * A_COUNT >> 7; }
static int arp_rate(int v) { return v * RATES >> 7; }
static int arp_oct(int v) { return (v >> 5) + 1; }
static int seq_bpm(int v) { return 40 + v * 200 / 127; }
static int seq_len(int v) { return 1 + v * (STEPS - 1) / 127; }
static int len_val(int n) { return ((n - 1) * 127 + STEPS - 2) / (STEPS - 1); } /* the knob value for n steps */
/* DIR, the way a pattern plays: PING there and back (the ends once), RAND any step, WALK mostly one on, at times the
 * same again or one back. Saved by number: new ones go last */
enum { W_FWD, W_REV, W_PING, W_RAND, W_WALK, W_COUNT };
static const char *const WNAME[W_COUNT] = {"FWD", "REV", "PING", "RAND", "WALK"};
static int gate_q8(int v) { return 13 + v * 243 / 127; } /* 5 % .. 100 % (100 %: legato) */

/* the effect: TYPE TIME FEEDBACK MIX, 0..127 each, in the patch */
enum { F_OFF, F_DELAY, F_REVERB, F_SHIMMER, F_CRUSH, F_PHASER, F_CHORUS, F_FLANGER, F_TAPE, F_PAN, F_COUNT }; /* new ones go last */
static const char *const FNAME[F_COUNT] = {"OFF", "DELAY", "REVERB", "SHIMMER", "CRUSH", "PHASER", "CHORUS", "FLANGER", "TAPE", "PAN"};
/* as the knob goes through them, and as they stand on the page */
static const uint8_t FORDER[F_COUNT] = {F_OFF, F_DELAY, F_TAPE, F_REVERB, F_SHIMMER, F_CRUSH, F_PHASER, F_CHORUS, F_FLANGER, F_PAN};
static int fx_light(int t) { return t >= F_CRUSH && t != F_TAPE; } /* it takes the sound's place, the others add to it */
static const char *const FLABEL[F_COUNT][4] = {{"TYPE", "TIME", "FEEDBK", "MIX"},
                                               {"TYPE", "TIME", "FEEDBK", "MIX"},
                                               {"TYPE", "PREDLY", "DECAY", "MIX"},
                                               {"TYPE", "OCTAVE", "DECAY", "MIX"},
                                               {"TYPE", "BITS", "RATE", "MIX"},
                                               {"TYPE", "RATE", "FEEDBK", "MIX"},
                                               {"TYPE", "RATE", "DEPTH", "MIX"},
                                               {"TYPE", "RATE", "FEEDBK", "MIX"},
                                               {"TYPE", "TIME", "FEEDBK", "MIX"},
                                               {"TYPE", "RATE", "SHAPE", "MIX"}};
#define PRATES 9 /* PAN's RATE: there and back in a note's length */
static const uint8_t PR_TICKS[PRATES] = {192, 96, 48, 36, 24, 18, 12, 8, 6};
static const char *const PR_S[PRATES] = {"2BAR", "1BAR", "1/2", "1/4.", "1/4", "1/8.", "1/8", "1/8T", "1/16"};
static int pan_rate(int v) { return v * PRATES >> 7; }
#define CBITS 9 /* CRUSH's BITS */
static const uint8_t CB_N[CBITS] = {12, 10, 8, 7, 6, 5, 4, 3, 2};
static int fx_bits(int v) { return CB_N[v * CBITS >> 7]; }
#define DTIMES 10 /* DELAY's TIME: a note's length at the tempo */
static const uint8_t DT_TICKS[DTIMES] = {3, 4, 6, 8, 9, 12, 16, 18, 24, 36};
static const char *const DT_S[DTIMES] = {"1/32", "1/16T", "1/16", "1/8T", "1/16.", "1/8", "1/4T", "1/8.", "1/4", "1/4."};
/* TYPE in a patch: the first four (1.2, 1.3) a quarter of 0..127 each, the later ones 128 and up */
static int fx_type(int v) { return v < 128 ? v >> 5 : v - 124 < F_COUNT ? v - 124 : F_OFF; }
static int fx_type_val(int t) { return t < 4 ? t * 32 + 16 : t + 124; }
static int fx_dtime(int v) { return v * DTIMES >> 7; }

/* the filter's type: saved by number, new ones go last. LP12 is what every preset had up to 1.3 */
enum { FT_LP12, FT_LP24, FT_BP, FT_HP, FT_COMB, FT_LADDER, FT_COUNT };
static const char *const FTNAME[FT_COUNT] = {"LP12", "LP24", "BP", "HP", "COMB", "LADDER"};

/* ---- the modulation matrix: 8 routes, each a source, a destination and an amount (-127..127) */
enum { S_OFF, S_LFO, S_SH, S_ENV, S_VELO, S_KEY, S_MODWH, S_AFTER, S_RAND, S_LFO2, S_COUNT }; /* saved by number */
static const char *const SNAME[S_COUNT] = {"OFF", "LFO1", "S&H", "ENV", "VELO", "KEY", "MODWH", "AFTER", "RAND", "LFO2"};
enum { D_TIMBRE, D_COLOR, D_CUTOFF, D_RESO, D_PITCH, D_AMP, D_WIDTH, D_LFORATE, D_FX1, D_FX2, D_FXMIX, D_LFO2RATE, D_VIB, D_COUNT }; /* saved by number */
static const char *const DNAME[D_COUNT] = {"", "", "CUTOFF", "RESO", "PITCH", "AMP", "WIDTH", "LFO1 HZ", "", "", "FX MIX", "LFO2 HZ", "VIBRATO"};
/* as the knobs go through them */
static const uint8_t SORDER[S_COUNT] = {S_OFF, S_LFO, S_LFO2, S_SH, S_ENV, S_VELO, S_KEY, S_MODWH, S_AFTER, S_RAND};
static const uint8_t DORDER[D_COUNT] = {D_TIMBRE, D_COLOR, D_CUTOFF, D_RESO, D_PITCH, D_VIB, D_AMP, D_WIDTH, D_LFORATE, D_LFO2RATE, D_FX1, D_FX2, D_FXMIX};
static int step_in(const uint8_t *order, int n, int v, int32_t det) { /* det on from v, no wrapping */
  int was = 0;
  while (was < n - 1 && order[was] != v) {
    was++;
  }
  int c = was + det;
  return order[c < 0 ? 0 : c > n - 1 ? n - 1 : c];
}
#define ROUTES 8
#define ROUTES_V9 4 /* what there was up to "PRI9" */
static const char *const PLABEL[PG_COUNT][4] = {{"", "", "CUTOFF", "RESO"},
                                                {"ATTACK", "DECAY", "SUSTAIN", "RELEASE"},
                                                {"RATE", "DEPTH", "DEST", "ENV>F"},
                                                {"INVERT", "WIDTH", "GLIDE", "DRIVE"},
                                                {"SHAPE", "KEYSYNC", "PHASE", "FADE"}};
/* DEST on the LFO pages up to "PRI9" (and in the tables below): the first four (all there were up to 1.3) a quarter of
 * 0..127 each, the others 128 and up. PITCH was a vibrato there, +-2 semitones: VIBRATO now. lfo_routes() makes routes of them */
static int ldest(int v) {
  static const uint8_t Q[4] = {D_TIMBRE, D_COLOR, D_CUTOFF, D_VIB};
  return v < 128 ? Q[v >> 5] : v - 128 < D_COUNT ? v - 128 : D_TIMBRE;
}

typedef struct {
  uint8_t engine, chord;
  uint8_t p[PG_COUNT][4];   /* 0..127 each (SHP1: SHAPE KEYSYNC PHASE FADE); LFO's DEPTH and DEST: 0, see lfo_routes() */
  uint8_t mtx[ROUTES][3];   /* source, destination, amount (signed, 0 none) */
  uint8_t fx[4];            /* the effect: TYPE TIME FEEDBACK MIX */
  uint8_t ftype;            /* the filter's type, FT_* (0, LP12, where nothing is said) */
  uint8_t fown, fenv[4];    /* the filter's own envelope, ATTACK DECAY SUSTAIN RELEASE; fown 0: the same as ENV, fenv 0 */
  uint8_t lf2[2][4];        /* the second LFO: RATE 0 0 -, SHAPE KEYSYNC PHASE FADE */
} patch_t;
static int amt(const uint8_t *m) { return (int8_t)m[2]; }

/* the four 2-bit choices (LFO target, inversion) sit in the middle of their quarter: 16 48 80 112.
 * Matrix amounts: n -63..+63, twice that in a patch */
#define R(s, d, n) {s, d, (uint8_t)(2 * (n))}
#define LF2 {{60, 0, 16, 0}, {9, 16, 0, 0}} /* the second LFO, doing nothing: a free sine, DEPTH 0 */
#define NOFX {16, 96, 64, 50} /* OFF; what TYPE finds: 1/8., half way, a little less than half */
#define PRESETS_N 24
#define PRESETS_V10 12 /* what there was up to "PRIA" */
static const patch_t FACTORY[PRESETS_N] = { /* 1..12: one an engine, in SELECT's order, each like its icon */
    /*  engine  chord   HOME{A,B,cut,res}   ENV{a,d,s,r}       LFO{rate,depth,tgt,env>f}  GLO{inv,width,glide,drive}
     *  LFO2{shape,keysync,phase,fade}: shapes SINE 9 TRI 27 SAW+ 45 SAW- 64 SQUARE 82 S&H 100 SMOOTH 118;
     *  keysync FREE 16, KEY 100 */
    /* 1 the sea: a slow swell, the LFO rolls the wavetable and the filter together */
    {E_WAVE, 9, {{40, 0, 90, 24}, {30, 70, 100, 80}, {38, 30, 16, 10}, {16, 90, 0, 10}, {9, 16, 0, 0}},
     {R(S_ENV, D_TIMBRE, 40), R(S_MODWH, D_TIMBRE, 30), R(S_LFO, D_CUTOFF, 20)}, {80, 20, 90, 45}, .ftype = FT_LP24, .lf2 = LF2}, /* REVERB */
    /* 2 the star: a bright chord that twinkles off, thinner when played softly; the mod wheel opens the detune */
    {E_SUPER, 12, {{55, 90, 54, 10}, {0, 72, 50, 70}, {80, 10, 112, 0}, {16, 110, 0, 10}, {9, 100, 0, 60}},
     {R(S_MODWH, D_TIMBRE, 40), R(S_VELO, D_CUTOFF, -10)}, {112, 100, 90, 55}, .ftype = FT_HP, .lf2 = LF2}, /* SHIMMER */
    /* 3 the little synth: a round, bouncing pluck in octaves; velocity opens it */
    {E_VA, 1, {{25, 28, 48, 56}, {0, 50, 32, 28}, {70, 0, 80, 100}, {16, 40, 0, 30}, {27, 16, 0, 0}},
     {R(S_VELO, D_CUTOFF, 24), R(S_ENV, D_TIMBRE, 24)}, {48, 70, 40, 30}, .ftype = FT_LADDER, .lf2 = LF2}, /* DELAY 1/8 */
    /* 4 the bell: struck once, the index falls as it rings away, high notes are darker */
    {E_FM, 8, {{20, 37, 127, 0}, {0, 98, 0, 98}, {60, 3, 16, 0}, {48, 90, 0, 10}, {9, 16, 0, 0}},
     {R(S_ENV, D_TIMBRE, 14), R(S_VELO, D_TIMBRE, 8), R(S_KEY, D_TIMBRE, -20)}, {112, 60, 90, 55}, .lf2 = LF2}, /* SHIMMER */
    /* 5 the stack: harmonics pile up one on another as the note is held and the filter opens; the mod wheel takes the even ones out */
    {E_ADD, 3, {{8, 0, 10, 50}, {78, 60, 127, 45}, {84, 10, 112, 100}, {16, 60, 0, 25}, {9, 16, 0, 50}},
     {R(S_ENV, D_TIMBRE, 46), R(S_MODWH, D_COLOR, 63), R(S_AFTER, D_TIMBRE, 20)}, {80, 10, 90, 45}, .ftype = FT_LADDER, .lf2 = LF2}, /* REVERB */
    /* 6 the robot: short square steps, each with a little hop in its pitch, out of a small speaker */
    {E_CHIP, 0, {{40, 20, 76, 4}, {0, 64, 0, 24}, {70, 0, 48, 0}, {16, 0, 0, 74}, {27, 16, 0, 0}},
     {R(S_ENV, D_PITCH, 6), R(S_MODWH, D_COLOR, 50)}, {48, 57, 40, 28}, .ftype = FT_BP, .lf2 = LF2}, /* DELAY 1/16. */
    /* 7 the stairs: a major chord up its steps, a note each 1/50 s; the LFO sweeps the pulse width, the envelope the filter */
    {E_CHIPARP, 4, {{40, 30, 22, 50}, {0, 60, 90, 30}, {60, 40, 48, 96}, {16, 50, 0, 20}, {27, 16, 0, 0}},
     {R(S_MODWH, D_COLOR, 40)}, {48, 70, 55, 38}, .ftype = FT_LP24, .lf2 = LF2}, /* DELAY 1/8 */
    /* 8 the talker: a syllable each cycle of the LFO, the mouth opening as it gets louder, from another vowel
     * each time (S&H, which changes where it is quietest); the mod wheel makes it talk faster */
    {E_FORMANT, 0, {{44, 60, 127, 0}, {4, 60, 120, 45}, {80, 18, 112, 0}, {16, 0, 10, 10}, {27, 100, 0, 0}},
     {R(S_LFO, D_AMP, 46), R(S_LFO, D_TIMBRE, -24), R(S_SH, D_TIMBRE, 26), R(S_MODWH, D_LFORATE, 20)}, {80, 20, 60, 22}, .lf2 = LF2}, /* REVERB */
    /* 9 the pick: a steel string left to ring over a small body (COMB); harder is brighter, and picked nearer the end */
    {E_PLUCK, 0, {{92, 52, 100, 24}, {0, 127, 127, 78}, {60, 0, 16, 0}, {16, 0, 0, 10}, {9, 16, 0, 0}},
     {R(S_VELO, D_COLOR, 22), R(S_KEY, D_TIMBRE, -14), R(S_MODWH, D_TIMBRE, 40)}, {80, 20, 60, 34}, .ftype = FT_COMB, .lf2 = LF2}, /* REVERB */
    /* 10 the gong: a long, slowly beating bronze; the mod wheel pulls its partials apart */
    {E_BELL, 0, {{98, 34, 127, 0}, {0, 127, 127, 100}, {52, 0, 16, 0}, {16, 0, 0, 10}, {9, 16, 0, 0}},
     {R(S_MODWH, D_COLOR, 50), R(S_KEY, D_TIMBRE, -10)}, {112, 60, 80, 40}, .lf2 = LF2}, /* SHIMMER */
    /* 11 the violin: the bow leans in, the vibrato comes after a while; the mod wheel and the pressure press harder */
    {E_BOWED, 0, {{58, 44, 96, 30}, {38, 60, 112, 50}, {78, 12, 112, 0}, {16, 0, 22, 10}, {9, 100, 0, 88}},
     {R(S_ENV, D_CUTOFF, 6), R(S_MODWH, D_TIMBRE, 36), R(S_AFTER, D_TIMBRE, 24)}, {80, 20, 80, 40}, .ftype = FT_LP24, .lf2 = LF2}, /* REVERB */
    /* 12 the pipe: breath and a soft tremble, the filter goes with the note; velocity and the mod wheel blow harder */
    {E_BLOWN, 0, {{56, 58, 58, 0}, {26, 60, 116, 42}, {74, 5, 112, 0}, {16, 0, 14, 10}, {9, 100, 0, 80}},
     {R(S_VELO, D_TIMBRE, 12), R(S_MODWH, D_TIMBRE, 34), R(S_KEY, D_CUTOFF, 45)}, {48, 70, 40, 30}, .ftype = FT_BP, .lf2 = LF2}, /* DELAY 1/8 */
    /* 13..24: the engines once more, with the effects, the matrix and the filter's own envelope at work */
    /* 13 the lighthouse: a pluck of light, another wave each time, its echoes going round */
    {E_WAVE, 12, {{64, 30, 34, 44}, {0, 78, 40, 72}, {58, 0, 0, 96}, {16, 100, 0, 44}, {100, 16, 0, 0}},
     {R(S_RAND, D_TIMBRE, 58), R(S_LFO, D_COLOR, 40), R(S_VELO, D_CUTOFF, 14), R(S_LFO2, D_FXMIX, 24), R(S_MODWH, D_FX2, 36)},
     {132, 96, 76, 56}, FT_LP24, 1, {0, 70, 40, 60}, {{30, 0, 0, 0}, {9, 16, 0, 0}}}, /* TAPE 1/8. */
    /* 14 the gate: a wide chord chopped up, opening and closing over some bars, from ear to ear */
    {E_SUPER, 11, {{62, 104, 70, 46}, {20, 60, 127, 60}, {89, 0, 0, 0}, {16, 127, 0, 0}, {64, 100, 0, 0}},
     {R(S_LFO, D_AMP, 63), R(S_LFO2, D_CUTOFF, 20), R(S_LFO, D_CUTOFF, 8), R(S_MODWH, D_LFORATE, 14)},
     {133, 60, 30, 90}, FT_LADDER, 0, {0, 0, 0, 0}, {{14, 0, 0, 0}, {27, 16, 0, 0}}}, /* PAN 1/4 */
    /* 15 the acid drop: a squelch that is never the same twice, sliding */
    {E_VA, 0, {{12, 10, 40, 92}, {0, 60, 70, 24}, {60, 0, 0, 74}, {16, 30, 34, 24}, {100, 16, 0, 0}},
     {R(S_VELO, D_CUTOFF, 18), R(S_RAND, D_CUTOFF, 11), R(S_LFO2, D_TIMBRE, 30), R(S_MODWH, D_RESO, 14)},
     {48, 57, 50, 36}, FT_LADDER, 1, {0, 48, 0, 30}, {{36, 0, 0, 0}, {27, 16, 0, 0}}}, /* DELAY 1/16. */
    /* 16 the glass insects: each one tuned its own way, chirping as they land */
    {E_FM, 0, {{34, 70, 40, 10}, {0, 66, 0, 60}, {96, 0, 0, 0}, {16, 100, 0, 36}, {82, 100, 0, 0}},
     {R(S_RAND, D_COLOR, 60), R(S_LFO, D_PITCH, 10), R(S_ENV, D_TIMBRE, 26), R(S_RAND, D_WIDTH, 40), R(S_MODWH, D_LFORATE, 30)},
     {112, 90, 84, 66}, FT_HP, 0, {0, 0, 0, 0}, LF2}, /* SHIMMER */
    /* 17 the northern lights: two slow waves crossing, one hurrying the other, through a comb that wanders */
    {E_ADD, 14, {{56, 40, 58, 40}, {86, 70, 100, 96}, {34, 0, 0, 0}, {16, 120, 0, 0}, {9, 16, 0, 0}},
     {R(S_LFO, D_TIMBRE, 40), R(S_LFO2, D_CUTOFF, 34), R(S_LFO2, D_LFORATE, 40), R(S_LFO, D_COLOR, -44), R(S_AFTER, D_RESO, 20)},
     {80, 40, 104, 60}, FT_COMB, 0, {0, 0, 0, 0}, {{20, 0, 0, 0}, {27, 16, 0, 0}}}, /* REVERB */
    /* 18 the broken game: the bits fall out, somewhere else each time, the note jumping its octaves */
    {E_CHIP, 0, {{70, 40, 100, 20}, {0, 70, 60, 30}, {82, 0, 0, 0}, {16, 0, 0, 30}, {100, 100, 0, 0}},
     {R(S_SH, D_FX2, 60), R(S_SH, D_COLOR, 50), {S_LFO2, D_PITCH, 127}, R(S_ENV, D_FX1, -50), R(S_RAND, D_TIMBRE, 24)},
     {128, 60, 30, 120}, FT_LP12, 0, {0, 0, 0, 0}, {{74, 0, 0, 0}, {82, 100, 0, 0}}}, /* CRUSH */
    /* 19 the rocket: up it goes, the filter after it, stars behind */
    {E_CHIPARP, 9, {{30, 40, 50, 40}, {74, 80, 127, 70}, {92, 0, 0, 100}, {16, 90, 0, 8}, {45, 100, 0, 60}},
     {{S_ENV, D_PITCH, 127}, R(S_LFO, D_VIB, 40), R(S_ENV, D_LFORATE, 20), R(S_LFO2, D_COLOR, 40), R(S_ENV, D_FXMIX, 20)},
     {48, 96, 78, 44}, FT_LP24, 1, {78, 84, 40, 70}, {{40, 0, 0, 0}, {9, 16, 0, 0}}}, /* DELAY 1/8. */
    /* 20 the robot choir: two voices through a tube, the vowels in steps, the jet passing over */
    {E_FORMANT, 2, {{50, 54, 74, 50}, {40, 60, 120, 60}, {72, 0, 0, 0}, {16, 110, 14, 24}, {100, 100, 0, 0}},
     {R(S_LFO, D_TIMBRE, 56), R(S_LFO2, D_COLOR, 24), R(S_MODWH, D_FX2, 40), R(S_VELO, D_COLOR, -14)},
     {131, 30, 96, 72}, FT_COMB, 0, {0, 0, 0, 0}, {{28, 0, 0, 0}, {9, 16, 0, 0}}}, /* FLANGER */
    /* 21 the harp in the wind: picked here and there, the tape under it slightly worn */
    {E_PLUCK, 1, {{104, 40, 30, 20}, {0, 127, 127, 90}, {66, 0, 0, 0}, {16, 127, 0, 10}, {118, 16, 0, 0}},
     {R(S_RAND, D_COLOR, 60), R(S_LFO, D_VIB, 14), R(S_RAND, D_WIDTH, -50), R(S_LFO2, D_FXMIX, 24), R(S_KEY, D_TIMBRE, -20)},
     {132, 108, 80, 58}, FT_HP, 0, {0, 0, 0, 0}, {{44, 0, 0, 0}, {9, 16, 0, 0}}}, /* TAPE 1/4 */
    /* 22 the ice cave: struck far away, the light comes in slowly after it */
    {E_BELL, 2, {{118, 70, 20, 56}, {0, 127, 127, 104}, {40, 0, 0, 92}, {16, 127, 0, 14}, {9, 16, 0, 0}},
     {R(S_RAND, D_COLOR, 40), R(S_LFO, D_CUTOFF, 16), R(S_LFO2, D_RESO, 20), R(S_MODWH, D_FX1, 40)},
     {112, 90, 100, 66}, FT_LADDER, 1, {88, 98, 60, 100}, {{84, 0, 0, 0}, {27, 100, 0, 0}}}, /* SHIMMER */
    /* 23 the beast: a fifth down in its throat, the bow scraping, growling more the harder it is hit */
    {E_BOWED, 3, {{84, 24, 40, 60}, {24, 70, 118, 52}, {84, 0, 0, 40}, {80, 80, 40, 10}, {100, 100, 0, 0}},
     {R(S_SH, D_TIMBRE, 34), R(S_LFO2, D_AMP, -30), R(S_VELO, D_CUTOFF, 26), R(S_LFO2, D_CUTOFF, 14), R(S_MODWH, D_LFO2RATE, 24)},
     {129, 40, 100, 80}, FT_LADDER, 1, {50, 80, 50, 50}, {{104, 0, 0, 0}, {45, 16, 0, 0}}}, /* PHASER */
    /* 24 the steam train: it gets under way while the key is held; the mod wheel puts coal on */
    {E_BLOWN, 13, {{76, 74, 44, 10}, {80, 90, 127, 60}, {56, 0, 0, 0}, {16, 100, 0, 40}, {64, 100, 0, 0}},
     {R(S_LFO, D_AMP, 63), R(S_ENV, D_LFORATE, 36), R(S_LFO, D_TIMBRE, 30), R(S_ENV, D_CUTOFF, 12), R(S_MODWH, D_LFORATE, 20)},
     {130, 40, 60, 70}, FT_BP, 0, {0, 0, 0, 0}, LF2}, /* CHORUS */
};
/* 1.2's: a preset still like one of these is nobody's own, and becomes the new one */
static const patch_t FACTORY_12[8] = {
    {E_WAVE, 9, {{40, 0, 96, 30}, {20, 70, 90, 70}, {50, 30, 16, 20}, {16, 80, 0, 20}, {27, 16, 0, 0}},
     {R(S_ENV, D_TIMBRE, 40), R(S_MODWH, D_TIMBRE, 30), R(S_KEY, D_CUTOFF, 16)}, {80, 20, 70, 34}, .lf2 = LF2},
    {E_SUPER, 4, {{70, 90, 110, 10}, {10, 60, 110, 60}, {60, 10, 112, 0}, {16, 100, 10, 30}, {9, 100, 0, 70}},
     {R(S_MODWH, D_TIMBRE, 40), R(S_VELO, D_CUTOFF, 20)}, {48, 96, 50, 50}, .lf2 = LF2},
    {E_VA, 0, {{20, 30, 50, 70}, {0, 50, 40, 30}, {70, 0, 80, 90}, {16, 0, 20, 60}, {27, 16, 0, 0}},
     {R(S_VELO, D_CUTOFF, 30), R(S_ENV, D_TIMBRE, 24)}, {48, 57, 30, 24}, .lf2 = LF2},
    {E_FM, 8, {{20, 37, 127, 0}, {0, 90, 30, 90}, {60, 3, 16, 0}, {48, 90, 0, 10}, {9, 16, 0, 0}},
     {R(S_ENV, D_TIMBRE, 14), R(S_VELO, D_TIMBRE, 8), R(S_KEY, D_TIMBRE, -20)}, {112, 60, 90, 55}, .lf2 = LF2},
    {E_ADD, 3, {{60, 0, 127, 0}, {5, 60, 120, 40}, {84, 15, 112, 0}, {16, 60, 0, 25}, {9, 16, 0, 50}},
     {R(S_MODWH, D_COLOR, 63), R(S_AFTER, D_TIMBRE, 30)}, {80, 10, 100, 50}, .lf2 = LF2},
    {E_WAVE, 0, {{80, 60, 100, 50}, {0, 60, 100, 30}, {70, 60, 48, 30}, {16, 40, 40, 40}, {100, 100, 0, 0}},
     {R(S_ENV, D_COLOR, 40), R(S_SH, D_CUTOFF, 24), R(S_AFTER, D_PITCH, 5)}, {48, 108, 60, 45}, .lf2 = LF2},
    {E_CHIPARP, 4, {{40, 30, 127, 0}, {0, 60, 90, 30}, {60, 40, 48, 0}, {16, 50, 0, 20}, {27, 16, 0, 0}},
     {R(S_MODWH, D_COLOR, 40)}, {48, 70, 55, 38}, .lf2 = LF2},
    {E_VA, 6, {{90, 40, 70, 40}, {80, 90, 100, 100}, {30, 40, 16, 30}, {16, 110, 0, 20}, {118, 16, 0, 0}},
     {R(S_LFO, D_WIDTH, -40), R(S_SH, D_COLOR, 30), R(S_ENV, D_CUTOFF, 12)}, {112, 90, 110, 58}, .lf2 = LF2},
};
/* 1.3's, and 9..12 of a trial of 2.0, all through LP12: the same goes for them */
static const patch_t FACTORY_13[PRESETS_V10] = {
    {E_WAVE, 9, {{40, 0, 90, 20}, {30, 70, 100, 80}, {38, 30, 16, 10}, {16, 90, 0, 10}, {9, 16, 0, 0}},
     {R(S_ENV, D_TIMBRE, 40), R(S_MODWH, D_TIMBRE, 30), R(S_LFO, D_CUTOFF, 20)}, {80, 20, 90, 45}, .lf2 = LF2},
    {E_SUPER, 12, {{55, 90, 118, 10}, {0, 72, 50, 70}, {80, 10, 112, 20}, {16, 110, 0, 10}, {9, 100, 0, 60}},
     {R(S_MODWH, D_TIMBRE, 40), R(S_VELO, D_CUTOFF, 20)}, {112, 100, 90, 55}, .lf2 = LF2},
    {E_VA, 1, {{25, 28, 44, 50}, {0, 50, 32, 28}, {70, 0, 80, 100}, {16, 40, 0, 30}, {27, 16, 0, 0}},
     {R(S_VELO, D_CUTOFF, 24), R(S_ENV, D_TIMBRE, 24)}, {48, 70, 40, 30}, .lf2 = LF2},
    {E_FM, 8, {{20, 37, 127, 0}, {0, 98, 0, 98}, {60, 3, 16, 0}, {48, 90, 0, 10}, {9, 16, 0, 0}},
     {R(S_ENV, D_TIMBRE, 14), R(S_VELO, D_TIMBRE, 8), R(S_KEY, D_TIMBRE, -20)}, {112, 60, 90, 55}, .lf2 = LF2},
    {E_ADD, 3, {{8, 0, 127, 0}, {78, 60, 127, 45}, {84, 10, 112, 0}, {16, 60, 0, 25}, {9, 16, 0, 50}},
     {R(S_ENV, D_TIMBRE, 46), R(S_MODWH, D_COLOR, 63), R(S_AFTER, D_TIMBRE, 20)}, {80, 10, 90, 45}, .lf2 = LF2},
    {E_CHIP, 0, {{40, 20, 127, 0}, {0, 64, 0, 24}, {70, 0, 48, 0}, {16, 0, 0, 30}, {27, 16, 0, 0}},
     {R(S_ENV, D_PITCH, 6), R(S_MODWH, D_COLOR, 50)}, {48, 57, 40, 28}, .lf2 = LF2},
    {E_CHIPARP, 4, {{40, 30, 127, 0}, {0, 60, 90, 30}, {60, 40, 48, 0}, {16, 50, 0, 20}, {27, 16, 0, 0}},
     {R(S_MODWH, D_COLOR, 40)}, {48, 70, 55, 38}, .lf2 = LF2},
    {E_FORMANT, 0, {{44, 60, 127, 0}, {4, 60, 120, 45}, {80, 18, 112, 0}, {16, 0, 10, 10}, {27, 100, 0, 0}},
     {R(S_LFO, D_AMP, 46), R(S_LFO, D_TIMBRE, -24), R(S_SH, D_TIMBRE, 26), R(S_MODWH, D_LFORATE, 20)}, {80, 20, 60, 22}, .lf2 = LF2},
    {E_PLUCK, 0, {{92, 52, 127, 0}, {0, 127, 127, 78}, {60, 0, 16, 0}, {16, 0, 0, 10}, {9, 16, 0, 0}},
     {R(S_VELO, D_COLOR, 22), R(S_KEY, D_TIMBRE, -14), R(S_MODWH, D_TIMBRE, 40)}, {80, 20, 60, 34}, .lf2 = LF2},
    {E_BELL, 0, {{98, 34, 127, 0}, {0, 127, 127, 100}, {52, 0, 16, 0}, {16, 0, 0, 10}, {9, 16, 0, 0}},
     {R(S_MODWH, D_COLOR, 50), R(S_KEY, D_TIMBRE, -10)}, {112, 60, 80, 40}, .lf2 = LF2},
    {E_BOWED, 0, {{58, 44, 112, 8}, {38, 60, 112, 50}, {78, 12, 112, 0}, {16, 0, 22, 10}, {9, 100, 0, 88}},
     {R(S_ENV, D_CUTOFF, 6), R(S_MODWH, D_TIMBRE, 36), R(S_AFTER, D_TIMBRE, 24)}, {80, 20, 80, 40}, .lf2 = LF2},
    {E_BLOWN, 0, {{56, 58, 120, 0}, {26, 60, 116, 42}, {74, 5, 112, 0}, {16, 0, 14, 10}, {9, 100, 0, 80}},
     {R(S_VELO, D_TIMBRE, 12), R(S_MODWH, D_TIMBRE, 34)}, {48, 70, 40, 30}, .lf2 = LF2},
};
/* and the ones that were in a preset's place before those, or for a while after */
static const struct {
  uint8_t slot;
  patch_t p;
} FACTORY_WAS[3] = {
    /* 4, up to 1.1 */
    {3, {E_FM, 8, {{60, 70, 127, 0}, {0, 90, 30, 90}, {80, 20, 16, 0}, {48, 90, 0, 10}, {9, 16, 0, 0}},
         {R(S_ENV, D_TIMBRE, 48), R(S_VELO, D_TIMBRE, 20), R(S_KEY, D_TIMBRE, -16)}, NOFX, .lf2 = LF2}},
    /* 7, in the first saves ("PRI4") */
    {6, {E_SUPER, 2, {{40, 64, 90, 40}, {0, 40, 100, 40}, {90, 8, 112, 40}, {16, 70, 30, 50}, {27, 16, 0, 0}},
         {R(S_RAND, D_COLOR, 20), R(S_MODWH, D_LFORATE, 30)}, NOFX, .lf2 = LF2}},
    /* 8, in a trial build of 1.3 */
    {7, {E_FORMANT, 4, {{127, 68, 127, 0}, {48, 60, 120, 60}, {89, 5, 112, 0}, {16, 90, 25, 0}, {9, 100, 0, 75}},
         {R(S_ENV, D_TIMBRE, -63), R(S_MODWH, D_TIMBRE, 60)}, {80, 20, 90, 45}, .lf2 = LF2}},
};
#undef R

#define STORE_MAGIC 0x50524942u /* "PRIB": twenty-four presets, sixteen patterns ("PRI9" .. "PRI4" saves are read and carried over) */
#define STORE_MAGIC_V10 0x50524941u /* ("PRIA") */
#define STORE_MAGIC_V9 0x50524939u
#define STORE_MAGIC_V8 0x50524938u
#define STORE_MAGIC_V7 0x50524937u
#define STORE_MAGIC_V6 0x50524936u
#define STORE_MAGIC_V5 0x50524935u
#define STORE_MAGIC_V4 0x50524934u
#define PATS 16
#define PATS_V10 8 /* what there was up to "PRIA" */
static struct {
  uint32_t magic;
  int8_t octave;
  uint8_t slot;
  uint8_t outmode; /* 0 LINE (normal audio), 1 MOD (+12 dB, limited, full scale): for a modular rig */
  uint8_t arp_on;
  patch_t patches[PRESETS_N];
  uint8_t arp[4];        /* MODE RATE OCTAVE GATE, 0..127 */
  uint8_t seq[4];        /* TEMPO (LENGTH: per pattern, below) GATE SYNC, 0..127 */
  uint8_t pat[PATS][STEPS]; /* the patterns' steps: MIDI notes, 0 = rest; the top bits: DIR (3), 100 - CHANCE (7), ROTATE (4) */
  uint8_t patlen[PATS];  /* each pattern's LENGTH knob, 0..127 */
  uint8_t cur_pat;       /* the pattern at power-on */
  uint8_t rng[3];        /* TEMPO RANGE: LOW, HIGH (BPM from TEMPO, ^ 10), BY | (EVERY ^ 2) << 4 */
  uint8_t orn[PATS][2];  /* each pattern's RATCHET, OCTAVE, 0..100 */
} store;

/* "PRI4": the same, before the patch had LFO2 (read once at power-on, then carried over) */
typedef struct {
  uint8_t engine, chord;
  uint8_t p[4][4];
  uint8_t mtx[ROUTES_V9][3];
} patch_v4_t;
static struct {
  uint32_t magic;
  int8_t octave;
  uint8_t slot, outmode, arp_on;
  patch_v4_t patches[8];
  uint8_t arp[4], seq[4];
  uint8_t pat[PATS_V10][STEPS];
  uint8_t patlen[PATS_V10];
  uint8_t cur_pat;
} store_v4;
/* "PRI5" (1.0, 1.1): before the patch had the effect */
typedef struct {
  uint8_t engine, chord;
  uint8_t p[PG_COUNT][4];
  uint8_t mtx[ROUTES_V9][3];
} patch_v5_t;
static struct {
  uint32_t magic;
  int8_t octave;
  uint8_t slot, outmode, arp_on;
  patch_v5_t patches[8];
  uint8_t arp[4], seq[4];
  uint8_t pat[PATS_V10][STEPS];
  uint8_t patlen[PATS_V10];
  uint8_t cur_pat;
} store_v5;
/* "PRI6" (1.2, 1.3): before the patch had the filter's type */
typedef struct {
  uint8_t engine, chord;
  uint8_t p[PG_COUNT][4];
  uint8_t mtx[ROUTES_V9][3];
  uint8_t fx[4];
} patch_v6_t;
static struct {
  uint32_t magic;
  int8_t octave;
  uint8_t slot, outmode, arp_on;
  patch_v6_t patches[8];
  uint8_t arp[4], seq[4];
  uint8_t pat[PATS_V10][STEPS];
  uint8_t patlen[PATS_V10];
  uint8_t cur_pat;
} store_v6;
/* "PRI7" (2.0's trials): before the patch had the filter's envelope; all but that as it is now */
typedef struct {
  uint8_t engine, chord;
  uint8_t p[PG_COUNT][4];
  uint8_t mtx[ROUTES_V9][3];
  uint8_t fx[4];
  uint8_t ftype;
} patch_v7_t;
static struct {
  uint32_t magic;
  int8_t octave;
  uint8_t slot, outmode, arp_on;
  patch_v7_t patches[8];
  uint8_t arp[4], seq[4];
  uint8_t pat[PATS_V10][STEPS];
  uint8_t patlen[PATS_V10];
  uint8_t cur_pat;
} store_v7;
/* "PRI9" (2.0's trials): four routes, and the LFOs' own DEPTH and DEST beside them; all but that as it is now */
typedef struct {
  uint8_t engine, chord;
  uint8_t p[PG_COUNT][4];
  uint8_t mtx[ROUTES_V9][3];
  uint8_t fx[4];
  uint8_t ftype, fown, fenv[4];
  uint8_t lf2[2][4];
} patch_v9_t;
static struct {
  uint32_t magic;
  int8_t octave;
  uint8_t slot, outmode, arp_on;
  patch_v9_t patches[8];
  uint8_t arp[4], seq[4];
  uint8_t pat[PATS_V10][STEPS];
  uint8_t patlen[PATS_V10];
  uint8_t cur_pat, rng[3];
} store_v9;
/* "PRI8" (2.0's trials): before the patch had the second LFO, its last 8 bytes */
#define PATCH_V8 (sizeof(patch_v9_t) - 8)
static struct {
  uint32_t magic;
  int8_t octave;
  uint8_t slot, outmode, arp_on;
  uint8_t patches[8][PATCH_V8];
  uint8_t arp[4], seq[4];
  uint8_t pat[PATS_V10][STEPS];
  uint8_t patlen[PATS_V10];
  uint8_t cur_pat;
} store_v8;
static struct {
  uint32_t magic;
  int8_t octave;
  uint8_t slot, outmode, arp_on;
  patch_t patches[PRESETS_V10];
  uint8_t arp[4], seq[4];
  uint8_t pat[PATS_V10][STEPS];
  uint8_t patlen[PATS_V10];
  uint8_t cur_pat, rng[3];
  uint8_t orn[PATS_V10][2];
} store_v10;
static const uint8_t LF2_INIT[2][4] = LF2;
static void routes_v9(patch_t *d, const uint8_t m[ROUTES_V9][3]) { /* the amounts were 0..127, 64 none */
  for (int r = 0; r < ROUTES; r++) {
    int old = r < ROUTES_V9;
    d->mtx[r][0] = old ? m[r][0] : S_OFF, d->mtx[r][1] = old ? m[r][1] : D_TIMBRE;
    d->mtx[r][2] = old ? (uint8_t)((m[r][2] - 64) * 2) : 0;
  }
}
static void patch_v9(patch_t *d, const patch_v9_t *o) {
  d->engine = o->engine, d->chord = o->chord, d->ftype = o->ftype, d->fown = o->fown;
  for (int k = 0; k < 4; k++) {
    for (int q = 0; q < PG_COUNT; q++) {
      d->p[q][k] = o->p[q][k];
    }
    d->fx[k] = o->fx[k], d->fenv[k] = o->fenv[k], d->lf2[0][k] = o->lf2[0][k], d->lf2[1][k] = o->lf2[1][k];
  }
  routes_v9(d, o->mtx);
}
/* the LFO pages' own DEPTH and DEST, as up to "PRI9" (and in FACTORY), into routes: the first ones, the others after them */
static void lfo_routes(patch_t *d) {
  uint8_t m[ROUTES][3], *l[2] = {d->p[PG_LFO], d->lf2[0]};
  int n = 0, any = l[0][1] || l[1][1];
  for (int i = 0; i < 2; i++) {
    if (l[i][1]) {
      m[n][0] = i ? S_LFO2 : S_LFO, m[n][1] = (uint8_t)ldest(l[i][2]), m[n][2] = l[i][1];
      n++;
    }
    l[i][1] = l[i][2] = 0;
  }
  for (int r = 0; any && r < ROUTES && n < ROUTES; r++) {
    if (d->mtx[r][0] != S_OFF) {
      m[n][0] = d->mtx[r][0], m[n][1] = d->mtx[r][1], m[n][2] = d->mtx[r][2];
      n++;
    }
  }
  for (int r = 0; any && r < ROUTES; r++) {
    for (int k = 0; k < 3; k++) {
      d->mtx[r][k] = r < n ? m[r][k] : 0;
    }
  }
}
static int pat_note(int p, int i) { return store.pat[p][i] & 127; }
static void pat_set(int p, int i, int note) { store.pat[p][i] = (uint8_t)((store.pat[p][i] & 128) | note); }
static int pat_bits(int p, int at, int n) { /* a number in the top bits of n steps from at */
  int v = 0;
  for (int i = 0; i < n; i++) {
    v |= store.pat[p][at + i] >> 7 << i;
  }
  return v;
}
static void pat_set_bits(int p, int at, int n, int v) {
  for (int i = 0; i < n; i++) {
    store.pat[p][at + i] = (uint8_t)(pat_note(p, at + i) | (v >> i & 1) << 7);
  }
}
static int pat_dir(int p) {
  int d = pat_bits(p, 0, 3);
  return d < W_COUNT ? d : W_FWD;
}
static void pat_set_dir(int p, int d) { pat_set_bits(p, 0, 3, d); }
static int pat_chance(int p) { /* 0..100 */
  int c = 100 - pat_bits(p, 3, 7);
  return c < 0 ? 100 : c;
}
static void pat_set_chance(int p, int c) { pat_set_bits(p, 3, 7, 100 - c); }
static int pat_rot(int p) { return pat_bits(p, 10, 4) % seq_len(store.patlen[p]); }
static void pat_set_rot(int p, int r) { pat_set_bits(p, 10, 4, r); }
static uint8_t rec_on; /* step recording */
static int pat_at(int p, int i) { /* the step at place i, ROTATE in it (recording shows them as they are) */
  int len = seq_len(store.patlen[p]);
  return rec_on || i >= len ? i : (i + pat_rot(p)) % len;
}
static const uint8_t FX_INIT[4] = NOFX;
static const uint8_t LFO2_V4[4] = {27, 16, 0, 0}; /* what older presets had: a free triangle, no fade */
static const uint8_t ARP_INIT[4] = {0, 70, 16, 80};    /* UP, 1/16, 1 octave, 80 % */
static const uint8_t SEQ_INIT[4] = {51, 127, 80, 16};  /* 120 BPM, 16 steps, 80 %, INT */
/* the patterns of a new FM-1: the eight parts of a progressive rock suite, most in an odd meter (steps are 16ths) */
static const uint8_t PAT_INIT[PATS][STEPS] = {
    {60, 67, 63, 70, 62, 67, 65, 74, 72, 70, 67, 63, 65, 62},         /* 1 overture: a weaving Dorian line, 7/8 (4+4+6) */
    {48, 0, 48, 55, 49, 0, 48, 58, 54, 51},                           /* 2 the riff: low Phrygian, a tritone in its way, 5/8 */
    {60, 67, 72, 74, 66, 71, 78, 62, 69, 74, 76, 64, 71, 79, 67},     /* 3 flight: Lydian arpeggios, 15/16 (4+3+4+4) */
    {48, 0, 60, 46, 0, 58, 51, 0, 63, 53, 55, 58, 59},                /* 4 the machine: octave jumps, 13/16 (3+3+3+4) */
    {72, 0, 71, 67, 68, 0, 63, 62, 67, 65, 59},                       /* 5 fanfare: harmonic minor, 11/16 (4+4+3) */
    {48, 67, 72, 48, 68, 74, 48, 70, 75, 48, 72, 79},                 /* 6 the climb: voices rising over a pedal, 12/16 */
    {60, 63, 66, 69, 68, 65, 62, 59, 56},                             /* 7 the storm: diminished runs, 9/16 */
    {48, 60, 67, 56, 63, 72, 58, 65, 74, 51, 67, 75, 53, 69, 77, 79}, /* 8 finale: C Ab Bb Eb F, 4/4 as 3+3+3+3+4 */
    /* 9..16: for the ways a pattern plays, no two rounds the same */
    {72, 76, 79, 81, 84, 74, 79, 86},                                 /* 9 rain: C pentatonic, any drop, not every one falls */
    {60, 62, 63, 65, 67, 69, 70, 72, 74, 70, 67, 63},                 /* 10 the walk: Dorian, a step on, a step back, waiting */
    {48, 0, 0, 55, 0, 60, 0, 0, 58, 0, 63, 0, 0},                     /* 11 the wheel: 5 in 13; ROTATE turns it */
    {48, 48, 0, 48, 0, 51, 48, 0, 48, 0, 55, 53},                     /* 12 the drums: one low note, rolls in it */
    {60, 64, 66, 71, 74, 76, 78, 83, 86},                             /* 13 the mirror: up the Lydian stairs and down again */
    {55, 0, 58, 60, 0, 65, 63, 0, 60, 58, 0, 53, 48, 0, 51, 0},       /* 14 the tape: a blues line, from its end */
    {60, 0, 67, 74, 0, 81, 0, 78, 71, 0, 64, 0, 76, 0, 83, 69},       /* 15 the stars: few at a time, near and far */
    {57, 64, 60, 69, 67, 0, 62, 64, 72, 0, 69, 67, 60, 76, 74},       /* 16 the garden: all of it at once */
};
static const uint8_t PATLEN_INIT[PATS] = {14, 10, 15, 13, 11, 12, 9, 16, 8, 12, 13, 12, 9, 16, 16, 15};
static const uint8_t PATWAY_INIT[PATS][5] = { /* DIR CHANCE ROTATE RATCHET OCTAVE */
    {W_FWD, 100, 0, 0, 0},   {W_FWD, 100, 0, 0, 0},  {W_FWD, 100, 0, 0, 0},  {W_FWD, 100, 0, 0, 0},
    {W_FWD, 100, 0, 0, 0},   {W_FWD, 100, 0, 0, 0},  {W_FWD, 100, 0, 0, 0},  {W_FWD, 100, 0, 0, 0},
    {W_RAND, 60, 0, 0, 25},  {W_WALK, 90, 0, 10, 0}, {W_FWD, 100, 3, 25, 0}, {W_FWD, 90, 0, 45, 0},
    {W_PING, 100, 0, 15, 0}, {W_REV, 95, 0, 0, 30},  {W_FWD, 40, 0, 0, 50},  {W_WALK, 75, 5, 30, 30},
};
static const uint8_t PAT_V5[4][STEPS] = { /* the ones up to 1.1, 16 steps each; 5..8 were empty */
    {60, 0, 67, 60, 63, 0, 65, 67, 60, 72, 0, 70, 67, 0, 65, 63}, /* 1 a minor line */
    {48, 0, 48, 60, 0, 48, 58, 0, 48, 0, 48, 60, 0, 55, 58, 60},  /* 2 an octave bass */
    {60, 64, 67, 72, 67, 64, 60, 64, 62, 65, 69, 74, 69, 65, 62, 65}, /* 3 broken chords */
    {60, 0, 0, 0, 0, 0, 63, 0, 0, 0, 0, 0, 58, 0, 0, 0},          /* 4 sparse, for long pads */
};

static patch_t patch;           /* the sound playing: loop() writes it, audio() reads it */
static uint8_t page, modified;  /* UI */

/* shared between loop() (writer) and audio() (reader), or the other way round: one writer each */
static volatile uint8_t root = 60, vel = 100, gate;
static volatile uint32_t trig;    /* loop(): +1 on every new note */
static volatile int32_t bend;     /* loop(): -8192..8191 */
static volatile int32_t lfo_now[2]; /* audio(): the LFOs, -32767..32767 */
/* audio(): the LFOs' last 2 s, as the LFO pages draw it: the lowest and highest value in each ~9 ms (a pixel),
 * so a fast LFO shows as a band, not as a slow wave that isn't there */
#define LFO_HIST 220
#define LFO_HIST_FRAMES 401 /* 2 s / 220 px */
static volatile int16_t lfo_hist_lo[2][LFO_HIST], lfo_hist_hi[2][LFO_HIST];
static volatile uint32_t lfo_hist_w; /* the next one to write: the oldest */
static volatile int32_t fenv_now;       /* and its filter's */
static volatile int32_t env_now;        /* audio(): the lead voice's envelope, 0..32768 (the ENV page shows it) */
static volatile uint8_t env_idle = 1; /* audio(): the envelope is at rest */
static volatile uint8_t hush, hushed; /* loop(): silence, please, the flash is written; audio(): so many blocks of it */
static void hush_block(int32_t *out, uint32_t frames) { /* down over one block, up over one; else it touches nothing */
  if (hush && hushed) {
    for (uint32_t i = 0; i < 2 * frames; i++) {
      out[i] = 0;
    }
    hushed += hushed < 255;
  } else if (hush || hushed) {
    for (uint32_t i = 0; i < 2 * frames; i++) {
      out[i] = (out[i] >> 4) * (int32_t)((hush ? frames - i / 2 : i / 2) * 4096u / frames) >> 8;
    }
    hushed = hush;
  }
}
static volatile uint8_t modwh, after;  /* loop(): MIDI CC 1 and channel pressure, 0..127 */
/* audio() plays the notes: the keys straight, or through the arpeggiator or the sequencer. What sounds: */
static volatile uint8_t snd_note[4], snd_on[4]; /* audio(): each voice's note and gate */
static volatile int8_t seq_pos = -1;   /* audio(): the step playing, -1 stopped */
static volatile uint8_t seq_skip;      /* audio(): CHANCE left it out */
static volatile uint8_t seq_rat = 1;   /* audio(): RATCHET, this step struck so often */
static volatile int8_t seq_oct;        /* audio(): OCTAVE, -1, 0, 1 */
static volatile uint8_t seq_play;      /* audio(): the sequencer runs */
static volatile uint8_t pat_now;       /* audio(): the pattern playing (and shown) */
static volatile uint8_t pat_next;      /* loop(): the pattern asked for: now when stopped, at the end of the
                                        * pattern playing when it runs */
static volatile uint8_t beat_led;      /* audio(): the first 6 ticks of each beat */
static volatile uint8_t eff_a, eff_b;  /* audio(): TIMBRE and COLOR with every modulation (the ADD engine follows them) */
static volatile uint16_t eff_cut; /* audio(): CUTOFF, Q4, and RESO the same way (the FILT page draws them) */
static volatile uint8_t eff_res;

/* ================================================================ tables */

#define WT_N 8
static int16_t WT[WT_N][257];     /* single cycles, 256 + 1 guard sample */
static int16_t ADDT[2][257];      /* the additive engine's cycle, double buffered */
static volatile uint8_t add_front;
static int32_t LTAB[129];         /* LADDER's: g / (1 + g), g = tan(pi fc / fs), Q15 */
static int32_t FTAB[129];         /* filter coefficient per cutoff step, Q15 (2x oversampled) */

/* 16 harmonic amplitudes per table, Q15 */
static const int16_t HARM[WT_N][16] = {
    {32767},                                                                                    /* sine */
    {32767, 0, -3641, 0, 1311, 0, -669, 0, 405, 0, -271, 0, 194, 0, -146, 0},                    /* triangle */
    {32767, 16384, 10922, 8192, 6553, 5461, 4681, 4096, 3641, 3277, 2979, 2731, 2521, 2341, 2185, 2048}, /* saw */
    {32767, 0, 10922, 0, 6553, 0, 4681, 0, 3641, 0, 2979, 0, 2521, 0, 2185, 0},                  /* square */
    {23170, 16384, 7723, 0, -4634, -5461, -3310, 0, 2574, 3277, 2106, 0, -1782, -2341, -1544, 0}, /* pulse 25 % */
    {32767, 26000, 20000, 16000, 0, 12000, 0, 10000},                                           /* organ */
    {16000, 12000, 22000, 30000, 24000, 12000, 6000, 4000, 0, 3000, 2500},                       /* vowel */
    {20000, 6000, 0, 0, 26000, 0, 0, 0, 20000, 0, 0, 0, 16000, 0, 0, 12000},                     /* glass */
};

static int32_t gen_acc[256];
static void gen_table(int16_t *t, const int16_t *amp) {
  int32_t peak = 1;
  for (uint32_t i = 0; i < 256; i++) {
    int32_t s = 0;
    for (uint32_t h = 1; h <= 16; h++) {
      if (amp[h - 1]) {
        s += (sine((uint32_t)(i * h) << 24) * amp[h - 1]) >> 15;
      }
    }
    gen_acc[i] = s;
    int32_t a = s < 0 ? -s : s;
    if (a > peak) {
      peak = a;
    }
  }
  int32_t g = (int32_t)((30000u << 15) / (uint32_t)peak); /* Q15 gain to bring the peak to 30000 */
  for (int i = 0; i < 256; i++) {
    t[i] = (int16_t)(((int64_t)gen_acc[i] * g) >> 15);
  }
  t[256] = t[0];
}

/* the additive cycle from BRIGHT (geometric roll-off of 16 harmonics) and ODD (even harmonics down) */
static void gen_add(int16_t *t, int bright, int odd) {
  int16_t amp[16];
  int32_t a = 32767, r = bright * 250; /* 0 .. 0.97 */
  for (int h = 1; h <= 16; h++) {
    int32_t v = a;
    if (!(h & 1)) {
      v = (v * (127 - odd)) >> 7;
    }
    amp[h - 1] = (int16_t)v;
    a = (a * r) >> 15;
  }
  gen_table(t, amp);
}

/* envelope and glide times: 1 ms * 2^(p/10), p 0..127 -> 1 ms .. ~6.6 s, in samples */
static const uint16_t POW10[10] = {1024, 1097, 1176, 1261, 1351, 1448, 1552, 1663, 1783, 1911};
static uint32_t time_samples(int p) {
  uint32_t ms_q10 = (uint32_t)POW10[p % 10] << (p / 10);
  return ms_q10 * 441u / 10240u + 1u;
}

/* FM ratios, Q8 */
#define RATIO_N 12
static const uint16_t RATIO[RATIO_N] = {128, 256, 384, 512, 640, 768, 896, 1024, 1280, 1536, 1792, 2048};
static const char *const RATIO_S[RATIO_N] = {"0.5", "1", "1.5", "2", "2.5", "3", "3.5", "4", "5", "6", "7", "8"};

/* supersaw detune shape, Q16 (seven saws, the middle one in tune) */
static const int32_t SOFF[7] = {-7210, -4121, -1279, 0, 1305, 4074, 7042};

/* ================================================================ oscillators */

typedef struct {
  uint32_t ph[7];
  uint32_t inc, inc2;
  uint32_t sinc[7];
  int32_t fb;
} osc_t;

typedef struct { /* what the engines need, worked out once a block from the knobs */
  uint8_t eng;
  uint8_t wt, wm;  /* WAVE: table, morph to the next (Q8) */
  uint32_t warp;   /* WAVE: phase multiplier, Q8 */
  int32_t cg, sg;  /* SUPER: centre and side gains, Q15 */
  int32_t det;     /* SUPER: detune depth, Q15 */
  uint32_t pw;     /* VA: pulse width as a phase */
  int32_t vadet;   /* VA: osc 2 detune, Q20 */
  uint16_t ratio;  /* FM: Q8 */
  int32_t idx;     /* FM: modulation index (phase per Q15 unit) */
  int32_t fbk;     /* FM: modulator feedback */
  int32_t width;   /* 0..127 */
  const int16_t *addt;
  uint8_t cmode;   /* CHIP: the waveform */
  uint8_t cshift;  /* CHIP: bits dropped from 12 (the crush) */
  uint8_t chold;   /* CHIP: each value held this many samples (the crush's lower rate) */
  uint16_t cpw;    /* CHIP: the pulse width, 0..4095 */
  uint32_t finc[3]; /* FORMANT: each formant's frequency as a phase step */
  int32_t fa[3];    /* FORMANT: and its level, Q8 */
  uint8_t pa, pb;   /* PLUCK BELL BOWED BLOWN: the two knobs */
} coef_t;

/* ---- FORMANT: a voice's vowels, A E I O U: three formants (Hz) and their levels (Q8). Each period of the note
 * starts three sines at the formants' frequencies under a window that falls to nothing: the formants stay where
 * they are whatever the note, as a voice's do. VOWEL goes from one vowel to the next, SIZE moves all three */
#define HZ_INC 97392u /* 1 Hz as a phase step (2^32 / 44100) */
static const uint16_t VOWEL_HZ[5][3] = {{730, 1090, 2440}, {530, 1840, 2480}, {270, 2290, 3010}, {570, 840, 2410}, {300, 870, 2240}};
static const uint8_t VOWEL_LV[5][3] = {{150, 110, 50}, {170, 90, 55}, {210, 75, 55}, {180, 110, 22}, {215, 85, 14}};

static void make_coef(coef_t *k, int eng, int a, int b, int width) {
  k->eng = (uint8_t)eng;
  k->width = width;
  k->pa = (uint8_t)a, k->pb = (uint8_t)b;
  switch (eng) {
    case E_WAVE: {
      int pos = a * 7 * 256 / 127; /* Q8 over the 8 tables */
      k->wt = (uint8_t)(pos >> 8 > 6 ? 6 : pos >> 8);
      k->wm = (uint8_t)(pos >> 8 > 6 ? 255 : pos & 255);
      k->warp = 256u + (uint32_t)b * 6u; /* 1x .. ~4x */
      break;
    }
    case E_SUPER:
      k->det = a * a * 2; /* 0 .. ~1.0 */
      k->cg = 32767 - b * 150;
      k->sg = b * 40;
      break;
    case E_VA:
      k->pw = 0x80000000u - (uint32_t)a * 15222000u; /* 50 % .. 5 % */
      k->vadet = b * 189;                            /* 0 .. ~+40 cents */
      break;
    case E_FM:
      k->idx = a * a * 24;
      k->fbk = a * 256;
      k->ratio = RATIO[b * RATIO_N >> 7];
      break;
    case E_CHIP:
    case E_CHIPARP: {
      int m = chip_mode(a), crush = m == C_TRI || m == C_SAW || m == C_NOISE || m == C_TRISAW;
      k->cmode = (uint8_t)m;
      k->cshift = (uint8_t)(crush ? b * 8 / 127 : 0);        /* 12 bits .. 4 */
      k->chold = (uint8_t)(crush ? 1 + (b >> 4) : 1);         /* every sample .. every 8th */
      k->cpw = (uint16_t)(2048 - b * 15);                    /* 50 % .. ~3 % */
      k->ratio = (uint16_t)(256 + ((m == C_RING || m == C_SYNC) ? b * 6 : 0)); /* the partner: 1x .. ~4x, Q8 */
      break;
    }
    case E_FORMANT: {
      int pos = a * 4 * 256 / 127, i = pos >> 8 > 3 ? 3 : pos >> 8, m = pos - i * 256; /* Q8 over the 5 vowels */
      int size = b <= 64 ? 181 + b * 75 / 64 : 256 + (b - 64) * 144 / 63;              /* 0.71x .. 1x .. 1.56x, Q8 */
      for (int j = 0; j < 3; j++) {
        uint32_t hz = (uint32_t)(VOWEL_HZ[i][j] * (256 - m) + VOWEL_HZ[i + 1][j] * m) >> 8;
        k->finc[j] = (hz * (uint32_t)size >> 8) * HZ_INC;
        k->fa[j] = (VOWEL_LV[i][j] * (256 - m) + VOWEL_LV[i + 1][j] * m) >> 8;
      }
      break;
    }
    default:
      k->addt = ADDT[add_front];
      break;
  }
}

static void prep_osc(osc_t *o, const coef_t *k, uint32_t inc) {
  o->inc = inc;
  if (k->eng == E_SUPER) {
    for (int i = 0; i < 7; i++) {
      o->sinc[i] = inc + (uint32_t)(((int64_t)inc * SOFF[i] * k->det) >> 31);
    }
  } else if (k->eng == E_VA) {
    o->inc2 = inc + (uint32_t)(((uint64_t)inc * (uint32_t)k->vadet) >> 20);
  } else if (k->eng == E_FORMANT) {
    /* sinc[0..2]: each formant over the note, Q12, never under the note; ph[1..3]: the ones this period uses.
     * inc2: below 80 Hz the window falls faster than the period, Q8. fb: the grains' mean, taken off */
    uint32_t div = (inc >> 12) + 1, per = 0xFFFFFFFFu / div; /* one division for the three */
    int32_t mean = 0;
    o->inc2 = inc < 80 * HZ_INC ? 80 * HZ_INC / ((inc >> 8) + 1) : 256;
    for (int j = 0; j < 3; j++) {
      uint32_t r = (uint32_t)(((uint64_t)k->finc[j] * per) >> 32);
      o->sinc[j] = r < 4096 ? 4096 : r;
      mean += k->fa[j] * (int32_t)(21360000u / o->sinc[j]) >> 8; /* 32768 * 4096 / 2 pi */
    }
    o->fb = o->inc2 == 256 ? mean : mean * 256 / (int32_t)o->inc2;
    if (!o->ph[1]) {
      o->ph[1] = o->sinc[0], o->ph[2] = o->sinc[1], o->ph[3] = o->sinc[2];
    }
  } else if (k->eng == E_FM || is_chip(k->eng)) {
    o->inc2 = (uint32_t)(((uint64_t)inc * k->ratio) >> 8);
  }
}

/* CHIP: one sample. 12-bit waveforms from the phase's top bits, as the chip makes them; noise from a 23-bit
 * shift register clocked by the phase (its taps and output bits the chip's own). Kept in the oscillator:
 * ph[0] the phase, ph[1] the noise register, ph[3] the partner (RING, SYNC), sinc[0..1] the crush's hold */
static inline int32_t chip(osc_t *o, const coef_t *k) {
  uint32_t v, ph, was;
  switch (k->cmode) {
    case C_SYNC: { /* the partner at the note's pitch restarts the wave, which runs at RATIO times it */
      uint32_t m = o->ph[3];
      o->ph[3] += o->inc;
      o->ph[0] += o->inc2;
      if (o->ph[3] < m) {
        o->ph[0] = 0;
      }
      v = o->ph[0] >> 20;
      break;
    }
    case C_RING: /* the triangle folded by the partner's top bit: bell-like, metallic */
      o->ph[3] += o->inc2;
      ph = (o->ph[0] += o->inc);
      v = (((ph ^ o->ph[3]) & 0x80000000u) ? ~ph : ph) >> 19 & 0xFFFu;
      break;
    case C_NOISE:
      was = o->ph[0];
      ph = (o->ph[0] += o->inc);
      if (!o->ph[1]) {
        o->ph[1] = 0x7FFFF8u;
      }
      if ((ph ^ was) & ph & (1u << 27)) { /* a clock: bit 22 xor bit 17 in */
        uint32_t r = o->ph[1];
        o->ph[1] = ((r << 1) | (((r >> 22) ^ (r >> 17)) & 1u)) & 0x7FFFFFu;
      }
      {
        uint32_t r = o->ph[1];
        v = ((r >> 22 & 1u) << 11) | ((r >> 20 & 1u) << 10) | ((r >> 16 & 1u) << 9) | ((r >> 13 & 1u) << 8) |
            ((r >> 11 & 1u) << 7) | ((r >> 7 & 1u) << 6) | ((r >> 4 & 1u) << 5) | ((r >> 2 & 1u) << 4);
      }
      break;
    default: {
      ph = (o->ph[0] += o->inc);
      uint32_t saw = ph >> 20, tri = ((ph & 0x80000000u) ? ~ph : ph) >> 19 & 0xFFFu;
      uint32_t pul = saw >= k->cpw ? 0xFFFu : 0u;
      v = k->cmode == C_TRI      ? tri
          : k->cmode == C_SAW    ? saw
          : k->cmode == C_PULSE  ? pul
          : k->cmode == C_TRISAW ? tri & saw /* the waveforms ANDed, as the chip mixes them: thin and quieter */
                                 : saw & pul;
      break;
    }
  }
  if (k->chold > 1) { /* the crush: a lower rate */
    if (++o->sinc[0] >= k->chold) {
      o->sinc[0] = 0, o->sinc[1] = v;
    }
    v = o->sinc[1];
  }
  v = v >> k->cshift << k->cshift; /* and fewer bits */
  return (((int32_t)v - 2048) * 16 * 22937) >> 15; /* 12-bit unsigned -> +-~23000 */
}

/* sine(), here: no call */
static inline int32_t sine_in(uint32_t phase) {
  int32_t x = (int32_t)phase >> 16, ax = x < 0 ? -x : x, y, ay;
  y = (x * (32768 - ax)) >> 13;
  ay = y < 0 ? -y : y;
  y += ((((y * ay) >> 15) - y) * 7373) >> 15;
  return y > 32767 ? 32767 : y < -32767 ? -32767 : y;
}

/* ... for a product: 32768 at the very top */
static inline int32_t sine_top(uint32_t phase) {
  int32_t x = (int32_t)phase >> 16, ax = x < 0 ? -x : x, y, ay;
  y = (x * (32768 - ax)) >> 13;
  ay = y < 0 ? -y : y;
  return y + (((((y * ay) >> 15) - y) * 7373) >> 15);
}

static inline int32_t wt_read(const int16_t *t, uint32_t ph) {
  uint32_t i = ph >> 24;
  int32_t f = (int32_t)((ph >> 16) & 255), a = t[i];
  return a + (((t[i + 1] - a) * f) >> 8);
}

/* polyBLEP: the correction near a saw's wrap, Q15 */
static inline int32_t blep(uint32_t t, uint32_t dt) {
  uint32_t d = dt >> 17;
  if (!d) {
    return 0;
  }
  if (t < dt) {
    int32_t x = (int32_t)((t >> 2) / d);
    x = x > 32767 ? 32767 : x;
    return 2 * x - ((x * x) >> 15) - 32768;
  }
  if (t > ~dt) {
    int32_t x = (int32_t)((~t >> 2) / d);
    x = x > 32767 ? 32767 : x;
    return ((x * x) >> 15) - 2 * x + 32768;
  }
  return 0;
}
static inline int32_t saw(uint32_t ph, uint32_t inc) { return ((int32_t)(ph >> 16) - 32768) - blep(ph, inc); }

/* FORMANT: one sample. A new period takes the formants of now: the vowel moves without a click */
static inline int32_t formant(osc_t *o, const coef_t *k) {
  uint32_t was = o->ph[0], ph = (o->ph[0] += o->inc);
  if (ph < was) {
    o->ph[1] = o->sinc[0], o->ph[2] = o->sinc[1], o->ph[3] = o->sinc[2];
  }
  uint32_t p = (ph >> 17) * o->inc2 >> 8;
  int32_t v = 0;
  if (p < 32768u) {
    int32_t w = (int32_t)(32768u - p);
    w = w * (w >> 1) >> 14;
    v = (sine_top((uint32_t)(((uint64_t)ph * o->ph[1]) >> 12)) * k->fa[0] +
         sine_top((uint32_t)(((uint64_t)ph * o->ph[2]) >> 12)) * k->fa[1] +
         sine_top((uint32_t)(((uint64_t)ph * o->ph[3]) >> 12)) * k->fa[2]) >> 8;
    v = (int32_t)(((int64_t)v * w) >> 15);
  }
  return (v - o->fb) * 3 / 2;
}

/* one sample of one note: mono part returned, stereo difference in *d */
static inline __attribute__((always_inline)) int32_t render(osc_t *o, const coef_t *k, int eng, int32_t *d) {
  *d = 0;
  switch (eng) {
    case E_WAVE: {
      uint32_t ph = (o->ph[0] += o->inc);
      ph = (uint32_t)(((uint64_t)ph * k->warp) >> 8);
      int32_t s0 = wt_read(WT[k->wt], ph), s1 = wt_read(WT[k->wt + 1], ph);
      return s0 + (((s1 - s0) * k->wm) >> 8);
    }
    case E_SUPER: {
      int32_t s[7];
      for (int i = 0; i < 7; i++) {
        s[i] = saw(o->ph[i] += o->sinc[i], o->sinc[i]);
      }
      int32_t sa = s[0] + s[2] + s[5], sb = s[1] + s[4] + s[6];
      *d = ((((sa - sb) * k->sg) >> 15) * k->width) >> 7;
      return ((s[3] * k->cg) >> 15) + (((sa + sb) * k->sg) >> 15);
    }
    case E_VA: {
      int32_t s1 = saw(o->ph[0] += o->inc, o->inc);
      uint32_t p2 = (o->ph[1] += o->inc2);
      int32_t pulse = saw(p2, o->inc2) - saw(p2 + k->pw, o->inc2);
      return ((s1 + (pulse >> 1)) * 22937) >> 15;
    }
    case E_FM: {
      o->ph[1] += o->inc2;
      int32_t m = sine_in(o->ph[1] + (uint32_t)(((int64_t)o->fb * k->fbk) >> 2));
      o->fb = (o->fb + m) >> 1;
      o->ph[0] += o->inc;
      return sine_in(o->ph[0] + (uint32_t)((int64_t)m * k->idx));
    }
    case E_CHIP:
    case E_CHIPARP:
      return chip(o, k);
    case E_FORMANT:
      return formant(o, k);
    default:
      return wt_read(k->addt, o->ph[0] += o->inc);
  }
}

/* ================================================================ the voice */

typedef struct {
  int32_t low, band;
} svf_t;

static inline int32_t clamp(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : v > hi ? hi : v; }

/* ================================================================ PLUCK BELL BOWED BLOWN: strings, a bell, a reed
 * Four models from the "digital oscillator" of eurorack's macro oscillator (github.com/pichenettes/eurorack), reworked
 * here for 44.1 kHz, chords and a voice's pitch bending under way. They came under this licence:
 *
 *   Copyright 2012 Emilie Gillet.
 *   Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated
 *   documentation files (the "Software"), to deal in the Software without restriction, including without limitation the
 *   rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to
 *   permit persons to whom the Software is furnished to do so, subject to the following conditions:
 *   The above copyright notice and this permission notice shall be included in all copies or substantial portions of
 *   the Software.
 *   THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO
 *   THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 *   AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
 *   TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 *   SOFTWARE.
 *
 * Unlike the other engines these remember: a note strikes them, and they ring on by themselves. Four of them, one a
 * note of the chord (MONO: voice 0's) or one a voice (POLY). */
#define SUB 16 /* audio() works in blocks of this many frames */
#define NECK_N 2048 /* BOWED: the string past the bow; BLOWN: the bore; PLUCK: 1024 + 1 of it */
#define BRIDGE_N 512
#define PARTIALS 10 /* (the model's eleven, less the faintest) */
static int16_t phys_line[4][NECK_N + BRIDGE_N] POOL;
typedef struct {
  uint8_t eng, shift; /* what it is now, E_COUNT nothing yet; PLUCK: the string is 1024 >> shift long */
  uint32_t ph, w;     /* the phase, where it writes */
  int32_t d, d2;      /* BOWED, BLOWN: the delays now, Q16 */
  int32_t lp, y0, y1, dc, bow;
  uint32_t rnd;
  int32_t out, res;   /* the last sample; struck again: the step from it, which dies away */
  uint32_t inc;       /* BELL: what the steps e were worked out for */
  int32_t spread, half;
  int32_t x[PARTIALS], y[PARTIALS], e[PARTIALS]; /* each partial is a point turning round, e at a step */
} phys_t;
static phys_t phys[4];

/* the scope's picture of them: two cycles as they sound, taken by audio() when loop() asks */
#define CAP_N 220
static int8_t cap[CAP_N];
static volatile uint8_t cap_want, cap_ready; /* loop() asks; audio() has taken one */
static int cap_at, cap_cyc; /* audio(): the next to be written; the cycles begun, 0 waiting for one */
static uint32_t cap_ph;

static const uint32_t BELL_RATIO[PARTIALS] = {36715, 36731, 60314, 60341, 77971, 111368, 131072, 179519, 196563, 266678}; /* Q16 */
static const uint16_t BELL_AMP[PARTIALS] = {8192, 5488, 8192, 14745, 21872, 13680, 11960, 10895, 10895, 10895};
/* what a partial loses in 64 frames, Q24: at the longest DECAY, at the shortest */
static const uint32_t BELL_LONG[PARTIALS] = {4460, 4460, 4460, 5943, 7431, 7431, 8914, 10402, 13372, 25246};
static const uint32_t BELL_SHORT[PARTIALS] = {336007, 372506, 513499, 604531, 1009683, 938972, 1299666, 1607107, 2107383, 3949152};
/* the bow's grip on the string by their difference in speed: (|v| + 0.75)^-4 */
static const uint16_t BOW_GRIP[256] = {
    32767, 32767, 32767, 32767, 32767, 32767, 32767, 32767, 32767, 32767, 32767, 32767, 32767, 32767, 32767,
    32767, 32767, 30798, 28973, 27282, 25712, 24253, 22897, 21634, 20457, 19359, 18333, 17375, 16478, 15639,
    14852, 14114, 13422, 12771, 12159, 11584, 11042, 10532, 10050, 9596, 9167, 8762, 8379, 8017, 7674, 7349,
    7041, 6750, 6473, 6210, 5960, 5723, 5498, 5283, 5079, 4885, 4699, 4523, 4355, 4194, 4041, 3895, 3755,
    3621, 3494, 3372, 3255, 3143, 3036, 2934, 2836, 2741, 2651, 2565, 2482, 2402, 2325, 2252, 2181, 2113,
    2048, 1985, 1925, 1867, 1811, 1757, 1705, 1655, 1607, 1561, 1516, 1473, 1431, 1391, 1352, 1315, 1279,
    1244, 1210, 1177, 1146, 1115, 1086, 1057, 1030, 1003, 977, 952, 928, 905, 882, 860, 839, 818, 798, 779,
    760, 742, 724, 707, 690, 674, 658, 643, 628, 614, 600, 586, 573, 560, 548, 535, 524, 512, 501, 490, 480,
    469, 459, 450, 440, 431, 422, 413, 405, 396, 388, 380, 373, 365, 358, 351, 344, 337, 330, 324, 317, 311,
    305, 299, 294, 288, 283, 277, 272, 267, 262, 257, 253, 248, 243, 239, 235, 230, 226, 222, 218, 215, 211,
    207, 203, 200, 196, 193, 190, 187, 183, 180, 177, 174, 171, 168, 166, 163, 160, 158, 155, 153, 150, 148,
    145, 143, 141, 139, 136, 134, 132, 130, 128, 126, 124, 122, 120, 118, 117, 115, 113, 111, 110, 108, 107,
    105, 103, 102, 100, 99, 98, 96, 95, 93, 92, 91, 89, 88, 87, 86, 85, 83, 82, 81, 80, 79, 78, 77, 76, 75,
    74, 73, 72, 71, 70, 69, 68, 67, 66, 65};

/* BOWED, BLOWN: what their filters delay the wave by, Q16 samples; the levels, Q10, to match the other engines */
#define BOW_COMP 66000
#define BLOW_COMP 31000
#define BOW_GAIN 1650
#define BLOW_GAIN 1150
#define BELL_GAIN 450

static inline int32_t phys_rnd(phys_t *p) { /* -32768 .. 32767 */
  p->rnd = p->rnd * 1664525u + 1013904223u;
  return (int32_t)p->rnd >> 16;
}
static uint32_t phys_period(uint32_t inc) { return 0xFFFFFFFFu / ((inc >> 8) + 1) << 8; } /* samples, Q16 */

static const uint16_t PLUCK_G[17] = {16384, 16384, 16384, 16384, 15254, 11462, 8612, 6471, 4862, 3653, 2745, 2063, 1550, 1165, 875, 657, 494}; /* by DECAY: at most, half way to the next cell */

/* DECAY PICK: noise in a line one period long, each cell drawn toward the next as it goes by: the string. PICK is how
 * much of the string the noise takes. The line has at most a cell a sample, at least half that */
static void pluck_run(phys_t *p, int16_t *ln, int a, int b, uint32_t inc, uint32_t n, int strike, int32_t *restrict s) {
  if (strike) {
    p->shift = 0;
    while (inc >> p->shift > 1u << 22 && p->shift < 7) {
      p->shift++;
    }
    uint32_t size = 1024u >> p->shift, fill = size * (8192u + (uint32_t)b * 387u) >> 16;
    int32_t sum = 0;
    fill = fill < 2 ? 2 : fill;
    for (uint32_t i = 0; i < fill; i++) {
      ln[i] = (int16_t)(phys_rnd(p) >> 1), sum += ln[i];
    }
    int32_t mean = sum / (int32_t)fill, big = 0; /* no DC: it would never ring away */
    for (uint32_t i = 0; i < fill; i++) {
      int32_t v = ln[i] - mean;
      ln[i] = (int16_t)v, big += (v < 0 ? -v : v) >> 2;
    }
    big = 12288 * 256 / (big / (int32_t)fill * 4 + 64); /* every pluck as strong, Q8 */
    for (uint32_t i = 0; i < size; i++) {
      ln[i] = (int16_t)(i < fill ? clamp(ln[i] * big >> 8, -32767, 32767) : 0);
    }
    ln[size] = ln[0];
    p->ph = 0, p->w = 0;
  }
  uint32_t shift = p->shift, size = 1024u >> shift, mask = size - 1, sh = 22 + shift;
  /* how far toward the next cell: by DECAY, and by the cells a sample, so that high notes ring shorter evenly */
  int32_t r = (int32_t)(((uint64_t)inc << 15) >> sh); /* cells a sample, Q15 */
  r = r > 65535 ? 65535 : r;
  int32_t g = (int32_t)(PLUCK_G[a >> 3] - ((PLUCK_G[a >> 3] - PLUCK_G[(a >> 3) + 1]) * (a & 7) >> 3));
  int32_t to = (int32_t)(((int64_t)g * ((int64_t)r * r >> 15)) >> 15);
  to = to > 16384 ? 16384 : to;
  int32_t keep = a >= 40 ? 32768 : 32768 - (40 - a) * (40 - a) * 2; /* low DECAY: damped by the hand */
  inc -= (uint32_t)(((uint64_t)inc * (uint32_t)to) >> (25 - shift)); /* that pull is a little sharp */
  uint32_t ph = p->ph, w = p->w;
  for (uint32_t i = 0; i < n; i++) {
    ph += inc;
    uint32_t at = ph >> sh, end = (at + 2) & mask;
    while (w != end) {
      uint32_t next = (w + 1) & mask;
      int32_t v = ln[w];
      v = (v * 32768 + (ln[next] - v) * to + 16384) >> 15;
      v = v * keep / 32768;
      ln[w] = (int16_t)v;
      if (!w) {
        ln[size] = (int16_t)v;
      }
      w = next;
    }
    int32_t v0 = ln[at];
    s[i] = v0 + ((ln[at + 1] - v0) * (int32_t)((ph << (10 - shift)) >> 17) >> 15);
  }
  p->ph = ph, p->w = w;
}

/* DECAY SPREAD: ten partials, each a point turning round, a bell's; SPREAD puts them out of place, one up, one down.
 * DECAY all the way up: it rings for ever */
static void bell_run(phys_t *p, int a, int b, uint32_t inc, uint32_t n, int strike, int32_t *restrict s) {
  for (int j = 0; j < PARTIALS && strike; j++) {
    p->x[j] = BELL_AMP[j] << 10, p->y[j] = 0;
  }
  if (inc != p->inc || b != p->spread) { /* each one's step: 2 sin of half its angle a sample, Q28 */
    p->inc = inc, p->spread = b;
    /* the four lowest go at half the rate, the samples between drawn straight, while that can't be heard */
    p->half = inc < 0x10000000u;
    for (int j = 0; j < PARTIALS; j++) {
      uint64_t f = ((uint64_t)inc * BELL_RATIO[j]) >> 16;
      f = (f * (uint32_t)(65536 + (j & 1 ? b * 63 : b * -56))) >> (j < 4 && p->half ? 15 : 16);
      int32_t t = (int32_t)((f * 1686629713u) >> 32);
      p->e[j] = f > 0x50000000u ? 0 : /* too high to be heard */
                                  t - (int32_t)(((int64_t)t * (int32_t)(((int64_t)t * t) >> 28)) >> 28) / 24;
    }
  }
  for (uint32_t i = 0; i < n; i++) {
    s[i] = 0;
  }
  for (int j = 0; j < PARTIALS; j += 2) { /* two at a time: the sum is fetched and put back half as often */
    int32_t x = p->x[j], y = p->y[j], u = p->x[j + 1], v = p->y[j + 1];
    const int32_t ex = p->e[j], eu = p->e[j + 1];
    if ((!ex || !(x | y)) && (!eu || !(u | v))) {
      continue; /* they have rung away */
    }
    if (j < 4 && p->half) {
      int32_t was = (x + u) >> 10;
      for (uint32_t i = 0; i < n; i += 2) {
        y += (int32_t)(((int64_t)ex * x) >> 28);
        v += (int32_t)(((int64_t)eu * u) >> 28);
        x -= (int32_t)(((int64_t)ex * y) >> 28);
        u -= (int32_t)(((int64_t)eu * v) >> 28);
        int32_t now = (x + u) >> 10;
        s[i] += was, s[i + 1] += (was + now) >> 1;
        was = now;
      }
    } else {
      x = ex ? x : 0, u = eu ? u : 0;
      for (uint32_t i = 0; i < n; i++) {
        s[i] += (x + u) >> 10;
        y += (int32_t)(((int64_t)ex * x) >> 28);
        v += (int32_t)(((int64_t)eu * u) >> 28);
        x -= (int32_t)(((int64_t)ex * y) >> 28);
        u -= (int32_t)(((int64_t)eu * v) >> 28);
      }
    }
    p->x[j] = x, p->y[j] = y, p->x[j + 1] = u, p->y[j + 1] = v;
  }
  if (a < 127 && !(++p->w & 3)) { /* the loss, every 64 frames */
    int32_t bal = (127 - a) * (127 - a) * (127 - a) >> 14;
    for (int j = 0; j < PARTIALS; j++) {
      int32_t x = p->x[j], y = p->y[j], loss = (int32_t)(BELL_LONG[j] + ((BELL_SHORT[j] - BELL_LONG[j]) * (uint32_t)bal >> 7));
      x -= (int32_t)(((int64_t)x * loss) >> 24), y -= (int32_t)(((int64_t)y * loss) >> 24);
      if (x < 8192 && x > -8192 && y < 8192 && y > -8192) {
        x = y = 0; /* 8 of 32768 */
      }
      p->x[j] = x, p->y[j] = y;
    }
  }
}

/* PRESS POS: a string in two parts, from the bow to the bridge and to the nut; the bow holds it and lets it slip.
 * PRESS: how hard the bow is pressed; POS: from the bridge toward the fingers. Then the body */
static void bowed_run(phys_t *p, int16_t *ln, int a, int b, uint32_t inc, uint32_t n, int strike, int32_t *restrict s) {
  int16_t *neck = ln, *br = ln + NECK_N;
  const int32_t press = 140 - (a * 3 >> 2), pos = 12 + (b * 29 >> 6);
  int32_t d = (int32_t)phys_period(inc) - BOW_COMP, d2 = (d >> 8) * pos;
  while (d - d2 > (NECK_N - 2) << 16 || d2 > (BRIDGE_N - 2) << 16) { /* too low for the lines: an octave up */
    d >>= 1, d2 >>= 1;
  }
  d = d - d2 < 1 << 16 ? (1 << 16) + d2 : d;
  d2 = d2 < 4 << 16 ? 4 << 16 : d2; /* (closer than that a high note does not speak) */
  if (strike || !p->d) {
    p->bow = 0;
    p->d = p->d ? p->d : d - d2, p->d2 = p->d2 ? p->d2 : d2;
  }
  int32_t dn = p->d, db = p->d2, sn = (d - d2 - dn) / SUB, sb = (d2 - db) / SUB;
  uint32_t w = p->w;
  int32_t lp = p->lp, y0 = p->y0, y1 = p->y1, bow = p->bow;
  for (uint32_t i = 0; i < n; i++) {
    uint32_t at = w - ((uint32_t)db >> 16), an = w - ((uint32_t)dn >> 16);
    int32_t v0 = br[at & (BRIDGE_N - 1)], v1 = br[(at - 1) & (BRIDGE_N - 1)];
    int32_t vb = v0 + ((v1 - v0) * ((db & 0xFFFF) >> 1) >> 15);
    v0 = neck[an & (NECK_N - 1)], v1 = neck[(an - 1) & (NECK_N - 1)];
    int32_t vn = v0 + ((v1 - v0) * ((dn & 0xFFFF) >> 1) >> 15);
    dn += sn, db += sb;
    lp = (vb * 14008 + lp * 18022) >> 15;
    bow = bow < 0 ? bow + 1 : bow < 6553 * 4 ? bow + 24 : bow; /* it takes hold in 25 ms */
    int32_t dv = (bow >> 2) + lp + vn; /* the bow's speed less the string's (what comes back is turned over) */
    int32_t grip = dv * press >> 5;
    grip = grip < 0 ? -grip : grip;
    grip = grip > (1 << 17) - 1 ? (1 << 17) - 1 : grip;
    int32_t v = BOW_GRIP[grip >> 9] * (dv >> 1) >> 14;
    neck[w & (NECK_N - 1)] = (int16_t)clamp(v - lp, -32767, 32767);
    br[w & (BRIDGE_N - 1)] = (int16_t)clamp(v - vn, -32767, 32767);
    w++;
    int32_t t = (vb * 6553 >> 15) + ((y0 * 6948 - y1 * 2959) >> 12); /* the body */
    s[i] = t - y1;
    y1 = y0, y0 = t;
  }
  p->w = w, p->d = dn, p->d2 = db, p->lp = lp, p->y0 = y0, p->y1 = y1, p->bow = bow;
}

/* AIR TONE: a pipe with a reed at its end; the breath pushes it open, what comes back down the pipe closes it.
 * AIR: how much of the breath is noise; TONE: how bright the end lets it out */
static void blown_run(phys_t *p, int16_t *ln, int a, int b, uint32_t inc, uint32_t n, int strike, int32_t *restrict s) {
  const int32_t air = 1500 + a * 110;
  int32_t d = (int32_t)(phys_period(inc) >> 1) - BLOW_COMP;
  while (d > (NECK_N - 2) << 16) {
    d >>= 1;
  }
  d = d < 1 << 16 ? 1 << 16 : d;
  p->d = p->d ? p->d : d;
  uint64_t t = ((uint64_t)inc * note_inc(30 + (b * 3 >> 3))) >> 40; /* TONE, from the note's pitch */
  const int32_t g = t > 2867 ? 2867 : t < 40 ? 40 : (int32_t)t;
  int32_t dn = p->d, sn = (d - dn) / SUB, lp = p->lp, y0 = p->y0;
  uint32_t w = p->w;
  (void)strike;
  for (uint32_t i = 0; i < n; i++) {
    int32_t breath = 26214 + ((phys_rnd(p) * air >> 15) * 26214 >> 15);
    uint32_t at = w - ((uint32_t)dn >> 16);
    int32_t v0 = ln[at & (NECK_N - 1)], v1 = ln[(at - 1) & (NECK_N - 1)];
    int32_t v = (v0 + ((v1 - v0) * ((dn & 0xFFFF) >> 1) >> 15)) >> 1;
    dn += sn;
    int32_t pd = (-3891 * (v + lp) >> 12) - breath;
    lp = v;
    int32_t reed = clamp((pd * -1229 >> 12) + 22938, -32767, 32767);
    v = clamp((int32_t)(((int64_t)pd * reed) >> 15) + breath, -32767, 32767);
    ln[w & (NECK_N - 1)] = (int16_t)v;
    w++;
    y0 += (g * (v * 4 - y0)) >> 12;
    s[i] = y0 >> 2;
  }
  p->w = w, p->d = dn, p->lp = lp, p->y0 = y0;
}

/* n frames of note q's model, added to l and r. strike: a new note; wipe: from rest */
static void phys_run(int q, const coef_t *k, uint32_t inc, uint32_t n, int strike, int wipe, int show, int32_t gl, int32_t gr,
                     int32_t *restrict l, int32_t *restrict r) {
  static int32_t s[SUB + 1]; /* (static: little on the interrupt's stack) */
  phys_t *p = &phys[q];
  int16_t *ln = phys_line[q];
  const int eng = k->eng;
  inc = inc > 0x40000000u ? 0x40000000u : inc < 4096 ? 4096 : inc;
  if (p->eng != eng) { /* another engine just now: this one from the start */
    strike = wipe = 1;
    p->eng = (uint8_t)eng;
  }
  if (wipe) {
    p->inc = 0, p->ph = p->w = 0, p->d = p->d2 = 0;
    p->lp = p->y0 = p->y1 = p->dc = p->out = p->res = 0;
    if (eng >= E_BOWED) { /* empty lines: as far back as they may be read before they are written, bent down an octave */
      uint32_t back = (phys_period(inc) >> 15) + 64;
      for (uint32_t i = 1; i < back && i <= NECK_N; i++) {
        ln[NECK_N - i] = 0;
      }
      for (uint32_t i = 1; i < back && i <= BRIDGE_N; i++) {
        ln[NECK_N + BRIDGE_N - i] = 0;
      }
    }
  }
  switch (eng) {
    case E_PLUCK: pluck_run(p, ln, k->pa, k->pb, inc, n, strike, s); break;
    case E_BELL: bell_run(p, k->pa, k->pb, inc, n, strike, s); break;
    case E_BOWED: bowed_run(p, ln, k->pa, k->pb, inc, n, strike, s); break;
    default: blown_run(p, ln, k->pa, k->pb, inc, n, strike, s); break;
  }
  if (eng >= E_BOWED) { /* no DC */
    int32_t dc = p->dc, g = eng == E_BOWED ? BOW_GAIN : BLOW_GAIN;
    for (uint32_t i = 0; i < n; i++) {
      dc += (s[i] * 256 - dc) >> 9;
      s[i] = clamp((s[i] - (dc >> 8)) * g >> 10, -49151, 49151);
    }
    p->dc = dc;
  } else {
    int32_t g = eng == E_PLUCK ? 1500 + (127 - k->pb) * 12 : BELL_GAIN;
    for (uint32_t i = 0; i < n; i++) {
      s[i] = s[i] * g >> 10;
    }
    if (strike && !wipe) { /* struck while it rang: on from where it was */
      p->res = p->out - s[0];
    }
    p->out = s[n - 1];
    if (p->res) {
      int32_t e = p->res;
      for (uint32_t i = 0; i < n; i++) {
        s[i] += e, e -= e / 32;
      }
      p->res = e > 31 || e < -31 ? e : 0;
      p->out += p->res;
    }
  }
  if (show && cap_want) {
    uint32_t c = cap_ph;
    for (uint32_t i = 0; i < n && cap_want; i++) {
      uint32_t was = c;
      c += inc;
      cap_cyc += c < was; /* a cycle begins: the first two are drawn */
      if (!cap_cyc) {
        continue;
      }
      int to = cap_cyc > 2 ? CAP_N - 1 : (cap_cyc - 1) * (CAP_N / 2) + (int)((c >> 16) * (CAP_N / 2) >> 16);
      while (cap_at <= to) {
        cap[cap_at++] = (int8_t)(clamp(s[i], -32767, 32767) >> 8);
      }
      if (cap_at >= CAP_N) {
        cap_at = cap_cyc = 0, cap_want = 0, cap_ready = 1;
      }
    }
    cap_ph = c;
  }
  for (uint32_t i = 0; i < n; i++) {
    l[i] += (int32_t)(((int64_t)s[i] * gl) >> 15);
    r[i] += (int32_t)(((int64_t)s[i] * gr) >> 15);
  }
}

/* Chamberlin state-variable low-pass, run twice a sample */
static inline int32_t svf(svf_t *s, int32_t in, int32_t f, int32_t q) {
  for (int k = 0; k < 2; k++) {
    s->low += (int32_t)(((int64_t)f * s->band) >> 15);
    int32_t high = in - s->low - (int32_t)(((int64_t)q * s->band) >> 15);
    s->band += (int32_t)(((int64_t)f * high) >> 15);
    s->band = clamp(s->band, -(1 << 19), 1 << 19);
    s->low = clamp(s->low, -(1 << 19), 1 << 19);
  }
  return s->low;
}

/* the same, its band-pass and high-pass out */
static inline int32_t svf_bp(svf_t *s, int32_t in, int32_t f, int32_t q) {
  svf(s, in, f, q);
  return s->band;
}
static inline int32_t svf_hp(svf_t *s, int32_t in, int32_t f, int32_t q) {
  svf(s, in, f, q);
  return in - s->low - (int32_t)(((int64_t)q * s->band) >> 15);
}

/* the dampings of the types' two stages from RESO, Q15. LP12: one stage, as it always was. LP24, HP: the first
 * stays broad, the second rings, falling off evenly along the knob (LP12's comes in at its end). BP: both alike */
static void filt_damp(int type, int r, int32_t *q1, int32_t *q2) {
  if (type == FT_LP12) {
    *q1 = *q2 = 46341 - r * 355; /* 1.414 (no resonance) .. 0.04; with f <= 0.87 f^2 + 2fq < 4 holds: always stable */
    return;
  }
  int o = type == FT_BP ? r * 6 : r * 8; /* octaves down, Q8: to 1/8 (BP), 1/16 */
  int32_t d = (int32_t)((type == FT_BP ? 45875u : 30147u) * (uint32_t)(512 - (o & 255)) / 512u) >> (o >> 8);
  *q1 = type == FT_BP ? d : 52429 - r * 160; /* 1.6 .. 0.98 */
  *q2 = d;                                   /* 0.92 .. 0.06; BP 1.4 .. 0.18 */
}

/* LADDER: four gentle low-passes in a row, and what comes out taken from what goes in, k times (0 .. 4.1: at the end it
 * sings by itself). What goes in is driven harder the more RESO there is, and rounds off there: thick, then growling.
 * Each stage is a trapezoid one, and the loop is solved for this very sample (CUTOFF stays in tune), then rounded off */
static int32_t lad_k(int r) { return r * 264; } /* Q13 */
static inline int32_t ladder(svf_t *a, svf_t *b, int32_t in, int32_t G, int32_t k, int32_t inv, int32_t gain) {
  int32_t S = (int32_t)(((int64_t)a->low * G) >> 15) + a->band;
  S = (int32_t)(((int64_t)S * G) >> 15) + b->low;
  S = (int32_t)(((int64_t)S * G) >> 15) + b->band;
  int32_t u = (int32_t)(((int64_t)clamp(in, -(1 << 18), 1 << 18) * gain) >> 13) - (int32_t)(((int64_t)S * k) >> 13);
  u = clamp((int32_t)(((int64_t)u * inv) >> 15), -49151, 49151);
  u -= (((int32_t)((((int64_t)u * u >> 15) * u) >> 15)) * 4855) >> 15;
  int32_t v;
  v = (int32_t)(((int64_t)(u - a->low) * G) >> 15), u = v + a->low, a->low = u + v;
  v = (int32_t)(((int64_t)(u - a->band) * G) >> 15), u = v + a->band, a->band = u + v;
  v = (int32_t)(((int64_t)(u - b->low) * G) >> 15), u = v + b->low, b->low = u + v;
  v = (int32_t)(((int64_t)(u - b->band) * G) >> 15), u = v + b->band, b->band = u + v;
  return u;
}

/* COMB: what went in comes back a period of CUTOFF's note later (46 Hz .. 4.2 kHz), softer at the top each time
 * round; RESO is how much. A line a voice and side */
#define COMB_N 1024
static int32_t comb_line[4][2][COMB_N] POOL;
static int32_t comb_g(int r) { return 18000 + r * 109; } /* 0.55 .. 0.97 */
static int32_t comb_note(int32_t cq) { return 30 * 256 + ((cq * 629) >> 6); } /* CUTOFF, Q4 -> a note, Q8 */

/* Four voices, each with its oscillators (four: a chord's notes in MONO), its envelope, its filter and its
 * modulation. MONO: voice 0 plays the chord. POLY (the chord "POLY"): a voice a note. */
#define VOICES 4
#define ENV_ONE (1 << 24)
typedef struct {
  osc_t osc[4];
  int32_t cur_inc[4]; /* the glided pitch of each of its notes */
  svf_t filt[2], filt2[2];
  uint8_t ft;                /* the filter's type it last ran */
  int32_t comb_d, comb_lp[2]; /* COMB: its delay (Q16 samples), the softening */
  uint32_t comb_w, comb_fill; /* where it writes, how much of the line is its own */
  int32_t env, fenv; /* fenv: the filter's */
  uint8_t fup;       /* the filter's envelope is in its attack */
  uint8_t stage; /* 0 rest, 1 attack, 2 decay, 3 sustain, 4 release */
  uint8_t root, gate, vel, fresh;
  uint8_t strike, wipe; /* PLUCK BELL BOWED BLOWN: the notes (bits) still to be struck, and those that start from rest */
  int32_t rand;  /* the matrix's RAND, one value a note */
  int32_t fade[2]; /* the LFOs' fade-in, Q15: 0 at the note's start, 32768 once faded in */
  uint32_t carp; /* CHIPARP: frames since the note's start (which chord note sounds) */
  uint32_t age;  /* when it started: the oldest is taken first */
} voice_t;
static voice_t vo[VOICES];
static uint32_t lfo_ph[2], age_now;
static uint8_t lfo_sync[2]; /* KEYSYNC: a note asked the LFO to start again */
static int32_t lfo_rnd_prev[2], lfo_rnd_next[2]; /* S&H and SMOOTH: the random values the LFO steps or glides between */

/* the second LFO's random values: its own, so that it leaves the other's (and the noise) as they are without it */
static int32_t lfo_random(int i) {
  static uint32_t r = 0x9E3779B9u;
  if (!i) {
    return (int32_t)(random32() >> 16) - 32768;
  }
  r ^= r << 13, r ^= r >> 17, r ^= r << 5;
  return (int32_t)(r >> 16) - 32768;
}
/* LFO i's value at a phase, -32767..32767 */
static int32_t lfo_value(int i, int shape, uint32_t ph) {
  switch (shape) {
    case L_SINE:
      return sine(ph);
    case L_SAWUP:
      return (int32_t)(ph >> 16) - 32768;
    case L_SAWDN:
      return 32767 - (int32_t)(ph >> 16);
    case L_SQUARE:
      return ph < 0x80000000u ? 32767 : -32767;
    case L_SH:
      return lfo_rnd_next[i];
    case L_SMOOTH: /* from one random value to the next over a cycle, eased (a cosine's shape) */
    {
      int32_t e = (32768 - sine((ph >> 1) + 0x40000000u)) >> 1; /* 0 .. 32767 */
      return lfo_rnd_prev[i] + (int32_t)(((int64_t)(lfo_rnd_next[i] - lfo_rnd_prev[i]) * e) >> 15);
    }
    default: { /* TRI */
      int32_t v = (int32_t)(ph >> 15);
      return v < 65536 ? v - 32768 : 98303 - v;
    }
  }
}
static int lead; /* the voice started last: the scope, the ADD engine and the LFO's rate follow it */

static const int32_t NORM[5] = {0, 16000, 11500, 9500, 8000};
#define NORM_POLY 11500 /* a POLY voice: four of them sum louder than a chord, the soft clip takes the rest */
static const int32_t PAN[4] = {-32767, 32767, -16384, 16384};

/* the chord's notes for a root, with the inversion: the lowest notes go up an octave */
static int chord_notes(int r, int ch, int inv, int *out) {
  const chord_t *c = &CHORDS[ch];
  for (int i = 0; i < c->n; i++) {
    int n = r + c->iv[i] + (i < inv ? 12 : 0);
    out[i] = n < 0 ? 0 : n > 127 ? 127 : n;
  }
  return c->n;
}

/* the phase step of a note in 1/256 semitones (bend and pitch modulation already in it), Q16 factor on top */
static uint32_t pitch_inc(int32_t note_q8, int32_t factor) {
  note_q8 = clamp(note_q8, 0, 127 << 8);
  int n = note_q8 >> 8;
  uint32_t a = note_inc(n);
  if (n < 127) {
    uint32_t b = note_inc(n + 1);
    a += (uint32_t)(((uint64_t)(b - a) * (uint32_t)(note_q8 & 255)) >> 8);
  }
  return (uint32_t)(((uint64_t)a * (uint32_t)factor) >> 16);
}

/* the LFOs' own pages: RATE, and SHAPE KEYSYNC PHASE FADE */
static const uint8_t *lfo_set(const patch_t *P, int i) { return i ? P->lf2[0] : P->p[PG_LFO]; }
static const uint8_t *lfo_shp(const patch_t *P, int i) { return i ? P->lf2[1] : P->p[PG_SHP1]; }

static int32_t lfo_part(const patch_t *P, int want, const int32_t *lfo) { /* what the LFOs alone bring to a destination */
  int32_t sum = 0;
  for (int r = 0; r < ROUTES; r++) {
    const uint8_t *m = P->mtx[r];
    sum += m[1] == want && (m[0] == S_LFO || m[0] == S_LFO2) ? (lfo[m[0] == S_LFO2] * amt(m)) >> 7 : 0;
  }
  return sum;
}

/* ================================================================ the player: keys, arpeggiator, sequencer
 * It runs in audio(), at the start of each 16-frame block: the clock's ticks fall on the block they belong to.
 * From loop(): the stack of held notes (stack, nstack), root / gate / trig (MONO) and a queue of note events
 * (POLY). */

static volatile uint8_t stack[16]; /* loop(): the notes held, in the order they were pressed */
static volatile int nstack;
/* loop(): what the arpeggiator plays: the notes held, or with LATCH the notes latched (they play on after the
 * keys are let go; a new chord after letting go of all replaces them, a key added while others are held joins) */
static volatile uint8_t arp_set[16];
static volatile int arp_n_set;
#define ARP_ON 1    /* store.arp_on: bit 0 the arpeggiator, */
#define ARP_LATCH 2 /*               bit 1 its LATCH */
#define EVQ 32
static volatile uint32_t evq[EVQ]; /* loop() -> audio(): note | velocity << 8 | on << 16 */
static volatile uint32_t evq_w, evq_r;
static int32_t sh_val; /* the matrix's S&H */
static uint8_t arp_list[16 * 4];
static int arp_n, arp_i, arp_running;
static int tick_cnt, beat_cnt, seq_i; /* seq_i: the steps played since the pattern began */
/* ---- TEMPO RANGE: with BY at WALK the tempo goes from place to place between LOW and HIGH, TEMPO in the middle, each a
 * little way from the last and EVERY long on the way */
enum { TB_OFF, TB_WALK, TB_COUNT };
static const char *const TBNAME[TB_COUNT] = {"OFF", "WALK"};
#define AEVERYS 6
static const uint8_t AEVERY[AEVERYS] = {1, 2, 4, 8, 16, 32}; /* beats */
static const char *const AENAME[AEVERYS] = {"1BEAT", "2BEAT", "1BAR", "2BAR", "4BAR", "8BAR"};
#define THIST 29
static int32_t tp_pos, tp_from, tp_to; /* audio(): the place, -63 LOW .. 0 TEMPO .. 63 HIGH, Q8; where it set out, where to */
static int32_t tp_done, tp_len;        /* ticks on the way, of */
static uint32_t tp_ticks;
static volatile uint16_t tp_hist[THIST]; /* BPM * 100 at the last beats */
static volatile uint32_t tp_w;
static int range_by(void) { return store.rng[2] & 15; }
static int range_every(void) { return store.rng[2] >> 4 ^ 2; }
static int range_goes(void) { return range_by() && store.seq[3] < 64; }
static int range_lo(void) { return clamp(seq_bpm(store.seq[0]) - (store.rng[0] ^ 10), 40, 240); }
static int range_hi(void) { return clamp(seq_bpm(store.seq[0]) + (store.rng[1] ^ 10), 40, 240); }
static uint32_t range_bpm(void) { /* BPM * 100 */
  int t = seq_bpm(store.seq[0]);
  return (uint32_t)(t * 100 + tp_pos * ((tp_pos < 0 ? t - range_lo() : range_hi() - t) * 100) / (63 << 8));
}
static int bpm_now(void) { return range_goes() ? (int)(clock_bpm() + 50) / 100 : seq_bpm(store.seq[0]); }
static void tempo_home(void) { tp_pos = tp_from = tp_to = tp_done = tp_len = 0, tp_ticks = 0, tp_w = 0; } /* from TEMPO */
static void tempo_tick(void) { /* audio(), 24 a beat; the clock has it from the next block */
  if (!range_goes()) {
    tempo_home();
    return;
  }
  if (tp_done >= tp_len) {
    int to = tp_to / 256 + (int)(random32() % 65u) - 32;
    tp_from = tp_pos, tp_to = (to > 63 ? 126 - to : to < -63 ? -126 - to : to) * 256;
    tp_done = 0, tp_len = 24 * AEVERY[range_every()];
  }
  if (tp_ticks++ % 24 == 0) {
    tp_hist[tp_w % THIST] = (uint16_t)clock_bpm();
    tp_w = tp_w + 1;
  }
  tp_done++;
  tp_pos = tp_from + (tp_to - tp_from) * tp_done / tp_len;
  clock_tempo(range_bpm());
}

static int seq_at = -1; /* the step played last, -1 none yet: WALK goes on from it */
static int transpose; /* the sequencer's, from the key held (C4 = none) */
static uint32_t step_frames, gate_frames, last_step_len;
static uint8_t pan_sync; /* PLAY: PAN starts again too */
static int step_v = -1; /* the voice the arpeggiator's or sequencer's step plays on */

static int is_poly(void) { return patch.chord == CH_POLY; }

static void start_voice(int v, int note, int velocity) { /* attack from where its level is (no click) */
  voice_t *x = &vo[v];
  x->fresh = x->stage == 0; /* (from rest: no glide from whatever it played before) */
  x->root = (uint8_t)clamp(note, 0, 127);
  x->vel = (uint8_t)clamp(velocity, 1, 127);
  x->gate = 1;
  x->strike = 15, x->wipe = x->fresh ? 15 : 0;
  x->stage = 1, x->fup = 1;
  x->rand = (int32_t)(random32() >> 16) - 32768;
  x->age = ++age_now;
  x->carp = 0;
  for (int i = 0; i < 2; i++) {
    const uint8_t *l = lfo_shp(&patch, i);
    x->fade[i] = l[3] ? 0 : 32768; /* FADE: the LFO comes in from nothing */
    if (l[1] >= 64) {              /* KEYSYNC: the LFO starts again with the note */
      lfo_sync[i] = 1;
    }
  }
  lead = v;
}

/* POLY: the voice for a new note: the one with this note, else one at rest, else the oldest released, else the
 * oldest */
static int alloc_voice(int note) {
  int best = -1;
  for (int v = 0; v < VOICES; v++) {
    if (vo[v].stage && vo[v].root == note) {
      return v;
    }
  }
  for (int v = 0; v < VOICES; v++) {
    if (!vo[v].stage) {
      return v;
    }
  }
  for (int v = 0; v < VOICES; v++) {
    if (!vo[v].gate && (best < 0 || vo[v].age < vo[best].age)) {
      best = v;
    }
  }
  if (best >= 0) {
    return best;
  }
  best = 0;
  for (int v = 1; v < VOICES; v++) {
    if (vo[v].age < vo[best].age) {
      best = v;
    }
  }
  return best;
}

static void release_note(int note) {
  for (int v = 0; v < VOICES; v++) {
    if (vo[v].gate && vo[v].root == note) {
      vo[v].gate = 0;
    }
  }
}

static void all_off(void) {
  for (int v = 0; v < VOICES; v++) {
    vo[v].gate = 0;
  }
  step_v = -1;
}

/* a step of the arpeggiator or the sequencer: its gate length from the last step's, or the tempo */
static void step_start(int ticks) {
  uint32_t len = step_frames; /* the frames since the last step (none before the first: last_step_len 0) */
  if (!last_step_len || !len || len > 4u * 44100u) {
    uint32_t bpm = clock_bpm();
    len = bpm ? (uint32_t)ticks * 11025000u / bpm : 5512u; /* 44100 * 60 * 100 / 24 */
  }
  last_step_len = len;
  step_frames = 0;
  int g = gate_q8(seq_play ? store.seq[2] : store.arp[3]);
  gate_frames = g >= 256 ? 0xFFFFFFFFu : (len * (uint32_t)g) >> 8;
}

static void step_note(int note) { /* MONO: voice 0 again. POLY: a voice each step, the last one let go */
  if (is_poly()) {
    if (step_v >= 0) {
      vo[step_v].gate = 0;
    }
    step_v = alloc_voice(note);
  } else {
    step_v = 0;
  }
  start_voice(step_v, note, vel);
}

static void step_rest(void) {
  if (step_v >= 0) {
    vo[step_v].gate = 0;
  }
}

static void arp_step(void) {
  int n = arp_n_set, mode = arp_mode(store.arp[0]), oct = arp_oct(store.arp[2]);
  uint8_t held[16];
  n = n > 16 ? 16 : n;
  for (int i = 0; i < n; i++) {
    held[i] = arp_set[i];
  }
  if (mode != A_ORDER) { /* lowest first */
    for (int i = 1; i < n; i++) {
      uint8_t v = held[i];
      int j = i - 1;
      for (; j >= 0 && held[j] > v; j--) {
        held[j + 1] = held[j];
      }
      held[j + 1] = v;
    }
  }
  arp_n = 0;
  for (int o = 0; o < oct; o++) {
    for (int i = 0; i < n; i++) {
      int v = held[i] + 12 * o;
      if (v <= 127) {
        arp_list[arp_n++] = (uint8_t)v;
      }
    }
  }
  if (!arp_n) {
    return;
  }
  int idx;
  if (mode == A_RAND) {
    idx = (int)(random32() % (uint32_t)arp_n);
  } else if (mode == A_UPDN && arp_n > 1) {
    int period = 2 * arp_n - 2, p = arp_i % period;
    idx = p < arp_n ? p : period - p;
  } else {
    idx = arp_i % arp_n;
    if (mode == A_DOWN) {
      idx = arp_n - 1 - idx;
    }
  }
  arp_i++;
  step_start(RATE_TICKS[arp_rate(store.arp[1])]);
  step_note(arp_list[idx]);
}

static int seq_note;
static void seq_step(void) {
  int len = seq_len(store.patlen[pat_now]), dir = pat_dir(pat_now);
  if (seq_i >= (dir == W_PING && len > 1 ? 2 * len - 2 : len)) { /* the end of the pattern (PING: there and back; RAND,
                                                                  * WALK: as many steps): the next one, if asked for */
    seq_i = 0;
    if (pat_now != pat_next) {
      pat_now = pat_next;
      seq_at = -1;
      len = seq_len(store.patlen[pat_now]), dir = pat_dir(pat_now);
    }
  }
  int at = seq_i % len;
  if (dir == W_REV) {
    at = len - 1 - at;
  } else if (dir == W_PING) {
    at = seq_i < len ? seq_i : 2 * len - 2 - seq_i;
  } else if (dir == W_RAND) {
    at = (int)(random32() % (uint32_t)len);
  } else if (dir == W_WALK) { /* on 1/2, the same 1/4, back 1/4 */
    uint32_t r = random32() >> 30;
    at = seq_at < 0 ? 0 : (seq_at + (r > 1 ? 1 : r ? 0 : len - 1)) % len;
  }
  seq_at = at;
  int note = pat_note(pat_now, pat_at(pat_now, at)), chance = pat_chance(pat_now);
  seq_skip = note && chance < 100 && (int)(random32() % 100u) >= chance; /* not this time */
  const uint8_t *o = store.orn[pat_now];
  note = seq_skip ? 0 : note;
  seq_rat = note && o[0] && (int)(random32() % 100u) < o[0] ? (uint8_t)(2 + (random32() >> 31)) : 1; /* twice, or three times */
  seq_oct = note && o[1] && (int)(random32() % 100u) < o[1] ? (random32() >> 31 ? 1 : -1) : 0;
  seq_note = note ? note + transpose + 12 * seq_oct : 0;
  seq_pos = (int8_t)at;
  step_start(6 / seq_rat);
  if (note) {
    step_note(seq_note);
  } else {
    step_rest(); /* a rest */
  }
  seq_i++;
}

/* the start of a 16-frame block: the keys, then the clock's events that fall in it, then the gates */
static void player(uint32_t base, uint32_t n, const clock_event_t *ev, int nev) {
  static uint32_t last_trig;
  static int last_mode = -1;
  int held = nstack, new_key = trig != last_trig, poly = is_poly();
  last_trig = trig;
  int arp_act = (store.arp_on & ARP_ON) && !seq_play;
  int mode = seq_play ? 3 : arp_act ? 2 : poly; /* 0 MONO keys, 1 POLY keys, 2 arpeggiator, 3 sequencer */
  int sig = mode | poly << 2;
  if (sig != last_mode) { /* a change of how notes are played (or of MONO / POLY): let go of everything */
    all_off();
    arp_running = 0;
  }
  last_mode = sig;

  /* the POLY queue: drained in every mode, played only by the POLY keys */
  while (evq_r != evq_w) {
    uint32_t e = evq[evq_r % EVQ];
    evq_r = evq_r + 1;
    if (mode != 1) {
      continue;
    }
    int note = (int)(e & 127), velocity = (int)((e >> 8) & 127);
    if (e >> 16) {
      start_voice(alloc_voice(note), note, velocity);
    } else {
      release_note(note);
    }
  }

  if (mode == 0) { /* MONO keys: voice 0, last note wins, legato back to a note still held */
    if (new_key && gate) {
      start_voice(0, root, vel);
    } else {
      vo[0].root = root;
      vo[0].gate = gate;
    }
  } else if (mode == 2) {
    held = arp_n_set; /* the keys held, or with LATCH the notes latched */
    if (held && !arp_running) { /* the first key: a step now, the clock takes it from here */
      arp_running = 1;
      tick_cnt = 0;
      arp_i = 0;
      last_step_len = 0;
      arp_step();
    } else if (!held && arp_running) {
      arp_running = 0;
      step_rest();
    }
  }
  if (seq_play && held) {
    transpose = stack[held - 1] - 60;
  }
  if (!seq_play) {
    pat_now = pat_next;
  }
  for (int e = 0; e < nev; e++) {
    if (ev[e].at < base || ev[e].at >= base + n) {
      continue;
    }
    switch (ev[e].what) {
      case CLOCK_START:
        all_off();
        seq_play = 1, seq_i = 0, seq_at = -1, pan_sync = 1, last_step_len = 0;
        tick_cnt = beat_cnt = -1; /* (a tick comes with the start, or right after it: the first of the step's six) */
        pat_now = pat_next;
        tempo_home();
        transpose = held ? stack[held - 1] - 60 : 0; /* a start: the key held now, else none */
        last_mode = 3 | poly << 2; /* (the sequencer from here: no letting go again next block) */
        seq_step();
        break;
      case CLOCK_CONTINUE:
        seq_play = 1, tick_cnt = -1;
        break;
      case CLOCK_STOP:
        if (seq_play) {
          seq_play = 0;
          all_off();
        }
        seq_pos = -1;
        break;
      case CLOCK_TICK:
        beat_cnt = (beat_cnt + 1) % 24;
        tempo_tick();
        if (seq_play) {
          if (++tick_cnt >= 6) {
            tick_cnt = 0;
            seq_step();
          } else if (seq_rat > 1 && tick_cnt > 0 && tick_cnt % (6 / seq_rat) == 0) { /* RATCHET: again */
            step_start(6 / seq_rat);
            step_note(seq_note);
          }
        } else if (arp_running) {
          if (++tick_cnt >= RATE_TICKS[arp_rate(store.arp[1])]) {
            tick_cnt = 0;
            arp_step();
          }
        }
        break;
      default:
        break;
    }
  }
  beat_led = beat_cnt < 6;
  step_frames += n;
  if ((seq_play || arp_running) && step_v >= 0 && vo[step_v].gate && step_frames >= gate_frames) {
    vo[step_v].gate = 0; /* the step's gate is over */
  }
  for (int v = 0; v < VOICES; v++) {
    if (!vo[v].gate && vo[v].stage && vo[v].stage < 4) {
      vo[v].stage = 4;
    }
    snd_note[v] = vo[v].root;
    snd_on[v] = vo[v].gate;
  }
}

/* the matrix: each route's source now (Q15; bipolar for LFO S&H KEY RAND, 0.. for the rest) times its
 * amount, summed per destination. +-32767 there moves a destination over its whole range. ENV VELO KEY RAND are
 * the voice's own */
static void matrix(const patch_t *P, const voice_t *x, int32_t lfo, int32_t lfo2, int32_t *dst) {
  int32_t src[S_COUNT];
  src[S_OFF] = 0;
  src[S_LFO] = lfo, src[S_LFO2] = lfo2;
  src[S_SH] = sh_val;
  src[S_ENV] = x->env >> 9;
  src[S_VELO] = x->vel * 258;
  src[S_KEY] = clamp((x->root - 60) * 546, -32767, 32767); /* 0 at C4, full at +-5 octaves */
  src[S_MODWH] = modwh * 258;
  src[S_AFTER] = after * 258;
  src[S_RAND] = x->rand;
  for (int d = 0; d < D_COUNT; d++) {
    dst[d] = 0;
  }
  for (int r = 0; r < ROUTES; r++) {
    int s = P->mtx[r][0], d = P->mtx[r][1], a = amt(P->mtx[r]);
    if (s > S_OFF && s < S_COUNT && d < D_COUNT && a) {
      dst[d] += (src[s] * a) >> 7;
    }
  }
}

/* a voice's settings for this 16-frame block */
typedef struct {
  coef_t k;
  int32_t f, q, amp_mod;
  int32_t gl[4], gr[4];
  int nn;
  int only; /* CHIPARP: the one chord note sounding this block, -1 all */
  int32_t q2, comb_step; /* the filter's second stage; COMB: the delay's move a sample */
  int32_t lgain, lout;   /* LADDER: the level it goes in at, and what is given back after it (1 + k in all), Q13 */
  uint8_t ft;
} vblock_t;

/* ================================================================ the effect
 * One at a time, after DRIVE and before the output's limiter and soft clip. DELAY: mono, a note's length at the tempo,
 * its repeats a little darker each time. REVERB: at 22.05 kHz, eight combs and four all-passes a side, after a
 * pre-delay. SHIMMER: the same, and its tail comes back in an octave up. These add to the sound; the light ones take
 * its place as far as MIX says (CRUSH all of it, the others up to half, where they are deepest), left and right
 * apart. CRUSH: fewer bits, a lower rate. PHASER: four all-passes a side. CHORUS: two moving copies a side. FLANGER:
 * one, close by, fed back. PAN: from side to side in time with the tempo, from a swing to a switch (SHAPE). TAPE adds,
 * as DELAY does: its length wavers, each repeat is darker and rounder, and a new TIME winds there, pitch and all.
 * The matrix moves the two knobs and MIX, by the voice started last. They share one buffer: TYPE turned, the effect fades out, the buffer is emptied a piece at
 * a time, and the new one fades in. */
#define FXM 48000 /* 1.09 s for DELAY; the reverb needs 26 k of it */
static int16_t fxm[FXM] POOL;
static const uint16_t COMB[8] = {558, 594, 639, 678, 711, 746, 779, 809}, ALLP[4] = {278, 221, 171, 113};
#define SPREAD 23     /* the right side's lines are this much longer */
#define PRE_AT 16384  /* the pre-delay's ring, 8192 long (0.37 s at 22.05 kHz) */
#define OCT_AT 24576  /* SHIMMER's octave: 2048 */
static uint16_t cb_at[2][8], cb_n[2][8], ap_at[2][4], ap_n[2][4]; /* where each line starts, how long */
static uint16_t cb_i[2][8], ap_i[2][4];
static int32_t cb_lp[2][8];
static int fx_cur;            /* audio(): the effect running */
static int32_t fx_gain;       /* 0..32768: fading in or out */
static uint32_t fx_wipe = FXM; /* the next sample to empty; FXM: done */
static uint32_t fx_w;         /* DELAY: where it writes */
static uint32_t dl_now, dl_next, dl_x; /* DELAY's length, the one it goes to, and how far across (1024: there) */
static int32_t dl_lp, fx_k1, fx_k2, fx_mix; /* the knobs, worked out once a call; the mix glides */
static uint32_t rv_w, oct_i;
static int32_t rv_in, rv_l, rv_r, rv_pl, rv_pr, oct_dc, oct_in;
static uint8_t rv_odd;
static uint32_t fx_still;        /* frames since the effect was last heard */
static volatile uint8_t fx_idle = 1; /* audio(): nothing of it sounds (saving stalls the sound) */

static inline int32_t sat16(int32_t v) { return v < -32767 ? -32767 : v > 32767 ? 32767 : v; }

/* the light ones: an LFO, the right side a quarter behind; what it moves goes in a straight line across a block */
#define MDL 2048 /* CHORUS, FLANGER: a line a side (46 ms) */
static uint32_t md_ph, cr_ph;
static int32_t md_v[2][2], md_step[2][2]; /* CHORUS, FLANGER: the delays, Q16 samples; PHASER: the coefficient, Q15 << 12 */
static int32_t md_fb[2], ph_z[2][5], cr_y[2];
static uint8_t md_new;
static uint32_t tp_d, tp_wow, tp_flut; /* TAPE: its length now, Q16; the waver */
static int32_t tp_dv, tp_hp;
static int32_t rv_d = -1;     /* REVERB: the pre-delay now */
static int32_t fx_md[3];      /* the matrix on the two knobs and MIX, Q15 */
static uint8_t fx_moved;      /* a route goes there */
static int fx_knob(const patch_t *P, int k) { /* one of the two, the matrix in it */
  return clamp(P->fx[k] + ((fx_md[k - 1] * 127) >> 15), 0, 127);
}

static uint32_t fx_rate(int v) { return pitch_inc(7 * 256 + 195 + v * 39 * 256 / 64, 65536) >> 8; } /* 0.05 .. 4.3 Hz */
static uint32_t cr_rate(int v) { /* CRUSH's RATE over 44.1 kHz, Q16: all of it down to 1 kHz */
  uint32_t o = (uint32_t)v * 11; /* octaves down, Q8 */
  return (65536u * (512 - (o & 255)) / 512) >> (o >> 8);
}

static void md_block(const patch_t *P, uint32_t n) {
  int a = fx_knob(P, 1), b = fx_knob(P, 2);
  if (fx_cur == F_CRUSH) {
    fx_k1 = 16 - fx_bits(a), fx_k2 = (int32_t)cr_rate(b);
    return;
  }
  if (fx_cur == F_PAN) {
    uint32_t bpm = clock_bpm();
    if (pan_sync) {
      md_ph = 0;
    }
    pan_sync = 0;
    md_ph += 0xFFFFFFFFu / (PR_TICKS[pan_rate(a)] * 11025000u / (bpm ? bpm : 12000u)) * n;
    int32_t at = (clamp(sine(md_ph) * (16 + b) / 16, -32767, 32767) + 32767) / 2; /* 0 left .. 32767 right */
    for (int c = 0; c < 2; c++) { /* as loud all the way, a little up to make up for the side that is missing */
      int32_t g = (int32_t)(((int64_t)sine((uint32_t)(c ? at : 32767 - at) << 15) * 39000) >> 15);
      md_v[c][0] = md_new ? g << 12 : md_v[c][0];
      md_step[c][0] = ((g << 12) - md_v[c][0]) / (int32_t)n;
    }
    md_new = 0;
    return;
  }
  uint32_t inc = fx_rate(a);
  md_ph += inc * n;
  int32_t slow = (int32_t)(((uint64_t)inc * 44100) >> 24); /* Hz, Q8 */
  int32_t deep = (fx_cur == F_CHORUS ? 220 * 128 * b / (128 + slow) : 220 * 256 / (256 + slow)) * 32; /* the faster, the less */
  int32_t fb = fx_cur == F_FLANGER ? b * 232 : b * 193; /* the feedback, up to 90 %, 75 % */
  fx_k1 = md_new ? fb : fx_k1 + (fb - fx_k1) / 32; /* (a knob turned: there in some 12 ms) */
  fx_k2 = md_new ? deep : fx_k2 + (deep - fx_k2) / 32;
  deep = fx_k2 / 32;
  for (int c = 0; c < 2; c++) {
    uint32_t ph = md_ph - (c ? 0x40000000u : 0);
    int32_t to[2] = {0, 0}, u = sine(ph);
    if (fx_cur == F_PHASER) { /* its middle 200 Hz .. 3.2 kHz: the all-passes' coefficient, (1 - tan) / (1 + tan) */
      int32_t w = (int32_t)(((uint64_t)pitch_inc(79 * 256 + ((u * 24) >> 7), 65536) * 205887u) >> 33);
      w += (int32_t)(((int64_t)w * w >> 15) * w >> 15) / 3;
      to[0] = (int32_t)(((int64_t)(32768 - w) << 15) / (32768 + w)) << 12;
    } else if (fx_cur == F_CHORUS) { /* round 14 and 20 ms, against each other */
      int32_t d = (int32_t)(((int64_t)u * deep) >> 6); /* (deep: samples x 127) */
      to[0] = (617 << 16) + d, to[1] = (882 << 16) - d;
    } else { /* 0.3 ms and up to 5 ms more */
      to[0] = (13 << 16) + (u + 32768) * deep;
    }
    for (int t = 0; t < 2; t++) {
      if (md_new) {
        md_v[c][t] = to[t];
      }
      md_step[c][t] = (to[t] - md_v[c][t]) / (int32_t)n;
    }
  }
  md_new = 0;
}

static inline int32_t md_tap(int c, int t) { /* a moving copy */
  const int16_t *ln = &fxm[c * MDL];
  uint32_t at = fx_w - ((uint32_t)md_v[c][t] >> 16);
  int32_t a = ln[at & (MDL - 1)], z = ln[(at - 1) & (MDL - 1)];
  md_v[c][t] += md_step[c][t];
  return 2 * (a + (((z - a) * ((md_v[c][t] & 0xFFFF) >> 2)) >> 14));
}

/* one frame of a light one: the sound in (+-49151 a side), what changes in it out */
static inline void md_run(const int32_t *in, int32_t *w) {
  int hold = 1;
  if (fx_cur == F_CRUSH) {
    cr_ph += (uint32_t)fx_k2;
    hold = cr_ph < 65536;
    cr_ph &= 65535;
  }
  for (int c = 0; c < 2; c++) {
    int32_t x = in[c], y;
    if (fx_cur == F_CRUSH) {
      if (!hold) {
        cr_y[c] = ((x + (1 << fx_k1 >> 1)) >> fx_k1) << fx_k1;
      }
      w[c] = cr_y[c] - x;
      continue;
    }
    if (fx_cur == F_PAN) {
      w[c] = (int32_t)(((int64_t)x * (md_v[c][0] >> 12)) >> 15) - x;
      md_v[c][0] += md_step[c][0];
      continue;
    }
    int32_t v = x - (int32_t)(((int64_t)x * fx_k1) >> 16) + (int32_t)(((int64_t)md_fb[c] * fx_k1) >> 15);
    if (fx_cur == F_PHASER) {
      int32_t a = md_v[c][0] >> 12, *z = ph_z[c];
      md_v[c][0] += md_step[c][0];
      y = clamp(v, -(1 << 18), 1 << 18);
      for (int k = 0; k < 4; k++) {
        int32_t o = z[k] + (int32_t)(((int64_t)a * (z[k + 1] - y) + 16384) >> 15);
        z[k] = y, y = o;
      }
      z[4] = y;
      md_fb[c] = y > 2 ? y - 2 : y < -2 ? y + 2 : 0; /* (or a few units of DC could stay in it for ever) */
    } else if (fx_cur == F_FLANGER) {
      y = md_tap(c, 0);
      md_fb[c] = y;
      fxm[c * MDL + (fx_w & (MDL - 1))] = (int16_t)sat16(v * (fx_gain >> 3) / 4096 / 2);
    } else {
      y = (md_tap(c, 0) + md_tap(c, 1)) * 3 / 4;
      fxm[c * MDL + (fx_w & (MDL - 1))] = (int16_t)sat16(x * (fx_gain >> 3) / 4096 / 2);
    }
    w[c] = (y * 11 - x * 5) / 16; /* half and half, both at 0.7: about as loud as before */
  }
  fx_w++;
}

static void fx_layout(void) { /* setup(): the reverb's lines, one after the other */
  uint32_t at = 0;
  for (int c = 0; c < 2; c++) {
    for (int k = 0; k < 8; k++) {
      cb_at[c][k] = (uint16_t)at, cb_n[c][k] = (uint16_t)(COMB[k] + c * SPREAD), at += cb_n[c][k];
    }
    for (int k = 0; k < 4; k++) {
      ap_at[c][k] = (uint16_t)at, ap_n[c][k] = (uint16_t)(ALLP[k] + c * SPREAD), at += ap_n[c][k];
    }
  } /* 13,632 in all: below PRE_AT */
}

static void fx_block(const patch_t *P, uint32_t n) { /* the knobs, the changes of TYPE; n frames (up to 16) */
  int want = fx_type(P->fx[0]);
  if (want != fx_cur) {
    if (fx_gain > 0 && fx_cur != F_OFF) {
      md_step[0][0] = md_step[0][1] = md_step[1][0] = md_step[1][1] = tp_dv = 0;
      return; /* fading out (fx_run) */
    }
    if (fx_wipe >= FXM && want != F_OFF) {
      fx_wipe = 0;
    }
    fx_cur = want, fx_gain = 0;
    fx_w = rv_w = oct_i = 0, dl_now = 0, dl_x = 1024;
    dl_lp = rv_in = rv_l = rv_r = rv_pl = rv_pr = oct_dc = oct_in = 0;
    rv_d = -1, tp_d = 0, tp_dv = tp_hp = 0;
    md_new = 1, md_ph = 0, cr_ph = 65535, fx_k1 = fx_k2 = 0;
    for (int c = 0; c < 2; c++) {
      md_fb[c] = cr_y[c] = 0;
      for (int k = 0; k < 5; k++) {
        ph_z[c][k] = 0;
      }
      for (int k = 0; k < 2; k++) {
        md_v[c][k] = 64 << 16, md_step[c][k] = 0;
      }
      for (int k = 0; k < 8; k++) {
        cb_i[c][k] = 0, cb_lp[c][k] = 0;
      }
      for (int k = 0; k < 4; k++) {
        ap_i[c][k] = 0;
      }
    }
  }
  if (fx_cur == F_OFF) {
    return;
  }
  if (fx_wipe < FXM) { /* 64 a frame: all of it in 17 ms */
    uint32_t e = fx_wipe + n * 64u;
    e = e > FXM ? FXM : e;
    for (; fx_wipe < e; fx_wipe++) {
      fxm[fx_wipe] = 0;
    }
    if (fx_wipe < FXM) {
      return;
    }
  }
  if (fx_light(fx_cur)) {
    md_block(P, n);
    return;
  }
  int a = fx_knob(P, 1), b = fx_knob(P, 2);
  if (fx_cur == F_DELAY || fx_cur == F_TAPE) {
    uint32_t bpm = clock_bpm();
    uint32_t len = (uint32_t)DT_TICKS[fx_dtime(a)] * 11025000u / (bpm ? bpm : 12000u); /* 44100 * 60 * 100 / 24 */
    uint32_t most = range_goes() ? (uint32_t)DT_TICKS[fx_dtime(a)] * 110250u / (uint32_t)range_lo() : len;
    while (most > FXM - 100) { /* longer than the buffer (at LOW, so that a tempo that wanders doesn't change it) */
      most >>= 1, len >>= 1;   /* half of it is still in time */
    }
    len = len < 64 ? 64 : len;
    if (fx_cur == F_TAPE) {
      if (!tp_d) {
        tp_d = len << 16;
      }
      /* what is left in some 0.2 s, at half or one and a half times the speed at most */
      tp_dv = (int32_t)(((int64_t)len * 65536 - (int64_t)tp_d) / 8192);
      tp_dv = tp_dv > 32768 ? 32768 : tp_dv < -32768 ? -32768 : tp_dv;
      tp_wow += 58434u * n, tp_flut += 604000u * n; /* 0.6 Hz, 6.2 Hz */
      int32_t to = sine(tp_wow) * 94 + sine(tp_flut) * 4; /* 47 and 2 samples: 7 and 3 cents */
      md_v[0][0] = md_new ? to : md_v[0][0], md_new = 0;
      md_step[0][0] = (to - md_v[0][0]) / (int32_t)n;
      fx_k1 = b * 245; /* up to 95 % */
      return;
    }
    if (!dl_now) {
      dl_now = dl_next = len, dl_x = 1024;
    } else if (dl_x >= 1024) {
      uint32_t d = len > dl_now ? len - dl_now : dl_now - len;
      if (d > dl_now >> 8) { /* (a clock coming in wavers a little: that is not a new length) */
        dl_next = len, dl_x = 0;
      }
    }
    fx_k1 = b * 240; /* up to 93 % */
  } else {
    fx_k1 = 24000 + b * 62; /* the combs' feedback: ~0.7 s .. ~6 s */
    fx_k2 = fx_cur == F_SHIMMER ? ((18800 - b * b * 9 / 16) * a) >> 7 : /* 2/3 of where it would run away, at any DECAY */
                                  a * 64;
    fx_k2 = fx_k2 > 32000 ? 32000 : fx_k2;
  }
}

static void rv_step(int32_t in, int32_t *out) { /* 22.05 kHz */
  for (int c = 0; c < 2; c++) {
    int32_t sum = 0;
    for (int k = 0; k < 8; k++) {
      uint32_t i = cb_i[c][k];
      int16_t *p = &fxm[cb_at[c][k] + i];
      int32_t y = *p, lp = cb_lp[c][k];
      sum += y;
      lp += ((y - lp) * 24000) / 32768;
      cb_lp[c][k] = lp;
      *p = (int16_t)sat16(in + lp * fx_k1 / 32768);
      cb_i[c][k] = (uint16_t)(i + 1 >= cb_n[c][k] ? 0 : i + 1);
    }
    sum /= 4;
    for (int k = 0; k < 4; k++) {
      uint32_t i = ap_i[c][k];
      int16_t *p = &fxm[ap_at[c][k] + i];
      int32_t y = *p;
      *p = (int16_t)sat16(sum + y / 2);
      sum = y - sum;
      ap_i[c][k] = (uint16_t)(i + 1 >= ap_n[c][k] ? 0 : i + 1);
    }
    out[c] = sum;
  }
}

static inline int32_t octave_up(int32_t in) { /* two heads at twice the speed, half the ring apart, faded across */
  int16_t *b = &fxm[OCT_AT];
  uint32_t w = rv_w & 2047;
  b[w] = (int16_t)sat16(in);
  oct_i = (oct_i + 1) & 2047;
  int32_t g = oct_i < 1024 ? (int32_t)oct_i : 2048 - (int32_t)oct_i;
  int32_t a0 = b[(w + 1 + oct_i) & 2047], a1 = b[(w + 1 + oct_i + 1024) & 2047];
  return (a0 * g + a1 * (1024 - g)) / 1024;
}

/* one frame: the sound in (+-32767 a side; the light ones +-49151), what the effect adds to it out */
static inline void fx_run(int32_t l, int32_t r, int want, int mix, int32_t *add) {
  int32_t w[2];
  add[0] = add[1] = 0;
  if (fx_cur == F_OFF || fx_wipe < FXM) {
    return;
  }
  if (want != fx_cur) { /* TYPE turned: out in 12 ms */
    fx_gain = fx_gain < 64 ? 0 : fx_gain - 64;
  } else if (fx_gain < 32768) {
    fx_gain += 64;
  }
  int32_t to = mix - fx_mix, go = fx_moved ? 64 : 16; /* (mix: Q8) */
  fx_mix += to > go ? go : to < -go ? -go : to;
  int32_t m = (l + r) / 2 * (fx_gain >> 3) / 4096; /* a sound already on comes in softly too */
  if (fx_light(fx_cur)) {
    int32_t in[2] = {l, r};
    md_run(in, w);
  } else if (fx_cur == F_TAPE) {
    uint32_t d = tp_d + (uint32_t)md_v[0][0], at = d >> 16;
    at = fx_w >= at ? fx_w - at : fx_w + FXM - at;
    int32_t y = fxm[at], z = fxm[at ? at - 1 : FXM - 1];
    y += ((z - y) * (int32_t)((d & 0xFFFF) >> 2)) >> 14;
    tp_d += (uint32_t)tp_dv, md_v[0][0] += md_step[0][0];
    dl_lp += ((y - dl_lp) * 13000) / 32768; /* the highs go, 3.5 kHz, and the lowest lows, 110 Hz */
    tp_hp += (dl_lp * 256 - tp_hp) / 64;
    y = dl_lp - tp_hp / 256;
    int32_t v = clamp(m + (int32_t)(((int64_t)y * fx_k1) / 32768), -49151, 49151);
    fxm[fx_w] = (int16_t)sat16(v - (int32_t)(((((int64_t)v * v >> 15) * v) >> 15) * 4855 / 32768)); /* rounded off */
    fx_w = fx_w + 1 >= FXM ? 0 : fx_w + 1;
    w[0] = w[1] = y;
  } else if (fx_cur == F_DELAY) {
    uint32_t at = fx_w >= dl_now ? fx_w - dl_now : fx_w + FXM - dl_now;
    int32_t y = fxm[at];
    if (dl_x < 1024) { /* to a new length: across, no jump in pitch */
      at = fx_w >= dl_next ? fx_w - dl_next : fx_w + FXM - dl_next;
      y += (fxm[at] - y) * (int32_t)dl_x / 1024;
      if (++dl_x >= 1024) {
        dl_now = dl_next;
      }
    }
    dl_lp += ((y - dl_lp) * 20000) / 32768;
    fxm[fx_w] = (int16_t)sat16(m + dl_lp * fx_k1 / 32768);
    fx_w = fx_w + 1 >= FXM ? 0 : fx_w + 1;
    w[0] = w[1] = y;
  } else {
    if (rv_odd) {
      int32_t in = (rv_in + m) * 3 / 16, o[2];
      if (fx_cur == F_SHIMMER) {
        in = in / 2 + octave_up(oct_in) * (fx_k2 >> 1) / 16384;
      } else {
        fxm[PRE_AT + (rv_w & 8191)] = (int16_t)in;
        rv_d = rv_d < 0 ? fx_k2 : rv_d + (fx_k2 > rv_d) - (fx_k2 < rv_d); /* (it winds to a new one: no click) */
        in = fxm[PRE_AT + ((rv_w - (uint32_t)rv_d) & 8191)];
      }
      rv_w++;
      rv_step(in, o);
      rv_pl = rv_l, rv_pr = rv_r, rv_l = o[0], rv_r = o[1];
      int32_t t = sat16((o[0] + o[1]) / 4); /* what goes back up: no DC, or it would pile up */
      oct_dc += (t * 256 - oct_dc) / 64;
      oct_in = t - oct_dc / 256;
      w[0] = (rv_pl + rv_l) / 2, w[1] = (rv_pr + rv_r) / 2;
    } else {
      rv_in = m;
      w[0] = rv_l, w[1] = rv_r;
    }
    rv_odd ^= 1;
  }
  for (int c = 0; c < 2; c++) {
    int32_t v = (fx_light(fx_cur) ? clamp(w[c], -(1 << 18), 1 << 18) : sat16(w[c])) * (fx_gain >> 3) / 4096;
    if (v > 12 || v < -12) {
      fx_still = 0;
    }
    add[c] = v * (fx_mix >> 3) / 4096;
  }
}

/* n frames of a saw, added to a; its phase after them. As saw(), but away from the wrap there is nothing to correct */
static inline __attribute__((always_inline)) uint32_t saw_add(int32_t *restrict a, uint32_t ph, const uint32_t inc, uint32_t n, int neg) {
  const uint32_t top = ~inc;
  for (uint32_t i = 0; i < n; i++) {
    ph += inc;
    int32_t v = (int32_t)(ph >> 16) - 32768;
    if (__builtin_expect(ph < inc || ph > top, 0)) {
      v -= blep(ph, inc);
    }
    a[i] += neg ? -v : v;
  }
  return ph;
}
static void super_run(osc_t *o, const coef_t *k, uint32_t n, int32_t gl, int32_t gr, int32_t *restrict l, int32_t *restrict r) {
  static int32_t s[3][SUB]; /* (static, here and below: little on the interrupt's stack) */
  for (int j = 0; j < 3; j++) {
    for (uint32_t i = 0; i < n; i++) {
      s[j][i] = 0;
    }
  }
  static const uint8_t TO[7] = {0, 1, 0, 2, 1, 0, 1}; /* one side, the other, the middle */
  for (int i = 0; i < 7; i++) {
    o->ph[i] = saw_add(s[TO[i]], o->ph[i], o->sinc[i], n, 0);
  }
  const int32_t sg = k->sg, cg = k->cg, width = k->width;
  for (uint32_t i = 0; i < n; i++) {
    int32_t sa = s[0][i], sb = s[1][i], d = ((((sa - sb) * sg) >> 15) * width) >> 7;
    int32_t m = ((s[2][i] * cg) >> 15) + (((sa + sb) * sg) >> 15);
    l[i] += (int32_t)(((int64_t)m * gl) >> 15) + d;
    r[i] += (int32_t)(((int64_t)m * gr) >> 15) - d;
  }
}
static void va_run(osc_t *o, const coef_t *k, uint32_t n, int32_t gl, int32_t gr, int32_t *restrict l, int32_t *restrict r) {
  static int32_t s[SUB], p[SUB];
  for (uint32_t i = 0; i < n; i++) {
    s[i] = p[i] = 0;
  }
  o->ph[0] = saw_add(s, o->ph[0], o->inc, n, 0);
  saw_add(p, o->ph[1] + k->pw, o->inc2, n, 1);
  o->ph[1] = saw_add(p, o->ph[1], o->inc2, n, 0);
  for (uint32_t i = 0; i < n; i++) {
    int32_t m = ((s[i] + (p[i] >> 1)) * 22937) >> 15;
    l[i] += (int32_t)(((int64_t)m * gl) >> 15);
    r[i] += (int32_t)(((int64_t)m * gr) >> 15);
  }
}

/* n frames of one oscillator, added to l and r; the engine is known in each of these loops */
static inline __attribute__((always_inline)) void osc_loop(osc_t *osc, const coef_t *coef, int eng, uint32_t n, int32_t gl, int32_t gr,
                                                           int32_t *restrict l, int32_t *restrict r) {
  osc_t o = *osc; /* (here, not in memory: the compiler keeps it in registers) */
  const coef_t k = *coef;
  for (uint32_t i = 0; i < n; i++) {
    int32_t d, m = render(&o, &k, eng, &d);
    l[i] += (int32_t)(((int64_t)m * gl) >> 15) + d;
    r[i] += (int32_t)(((int64_t)m * gr) >> 15) - d;
  }
  *osc = o;
}
static void osc_run(osc_t *o, const coef_t *k, uint32_t n, int32_t gl, int32_t gr, int32_t *l, int32_t *r) {
  switch (k->eng) {
    case E_WAVE: osc_loop(o, k, E_WAVE, n, gl, gr, l, r); break;
    case E_SUPER: super_run(o, k, n, gl, gr, l, r); break;
    case E_VA: va_run(o, k, n, gl, gr, l, r); break;
    case E_FM: osc_loop(o, k, E_FM, n, gl, gr, l, r); break;
    case E_CHIP:
    case E_CHIPARP: osc_loop(o, k, E_CHIP, n, gl, gr, l, r); break;
    case E_FORMANT: osc_loop(o, k, E_FORMANT, n, gl, gr, l, r); break;
    default: osc_loop(o, k, E_ADD, n, gl, gr, l, r); break;
  }
}

/* n frames of one side through the filter, in place */
static void filter_run(voice_t *x, const vblock_t *b, int w, int c, uint32_t n, int32_t *s) {
  svf_t A = x->filt[c], B = x->filt2[c];
  const int32_t f = b->f, q = b->q, q2 = b->q2;
  switch (b->ft) {
    case FT_LP24:
      for (uint32_t i = 0; i < n; i++) {
        s[i] = svf(&B, svf(&A, s[i], f, q), f, q2);
      }
      break;
    case FT_HP:
      for (uint32_t i = 0; i < n; i++) {
        s[i] = svf_hp(&B, svf_hp(&A, s[i], f, q), f, q2);
      }
      break;
    case FT_BP: { /* the peak grows with RESO, not as fast as the band narrows */
      int32_t g = (int32_t)(((int64_t)q * ((q >> 1) + 11469)) >> 14);
      for (uint32_t i = 0; i < n; i++) {
        s[i] = (int32_t)(((int64_t)svf_bp(&B, svf_bp(&A, s[i], f, q), f, q2) * g) >> 15);
      }
      break;
    }
    case FT_COMB: {
      int32_t *ln = comb_line[w][c], lp = x->comb_lp[c], d = x->comb_d;
      uint32_t w0 = x->comb_w, fill = x->comb_fill;
      for (uint32_t i = 0; i < n; i++) {
        uint32_t at = (uint32_t)d >> 16;
        int full = fill > at + 1;
        if (full) {
          int32_t a = ln[(w0 - at) & (COMB_N - 1)], z = ln[(w0 - at - 1) & (COMB_N - 1)];
          a += (int32_t)(((int64_t)(z - a) * ((d & 0xFFFF) >> 1)) >> 15);
          lp += ((a - lp) * 3) >> 2;
        }
        int32_t y = s[i] + (int32_t)(((int64_t)lp * q) >> 15);
        ln[w0 & (COMB_N - 1)] = y = clamp(y, -(1 << 20), 1 << 20);
        s[i] = y - (y >> 2);
        w0++, fill += !full;
        d += b->comb_step;
      }
      x->comb_lp[c] = lp;
      if (c) { /* both sides are through */
        x->comb_w = w0, x->comb_fill = fill, x->comb_d = d;
      }
      return;
    }
    case FT_LADDER: {
      const int32_t gain = b->lgain, lout = b->lout;
      for (uint32_t i = 0; i < n; i++) {
        s[i] = (int32_t)(((int64_t)ladder(&A, &B, s[i], f, q, q2, gain) * lout) >> 13);
      }
      break;
    }
    default: /* LP12 */
      for (uint32_t i = 0; i < n; i++) {
        s[i] = svf(&A, s[i], f, q);
      }
      break;
  }
  x->filt[c] = A, x->filt2[c] = B;
}

/* n frames of a voice, added to L and R; how many it sounded for (its release may end in them) */
static uint32_t voice_run(voice_t *x, const vblock_t *b, int w, uint32_t n, int32_t a_inc, int32_t sus, int32_t d_coef, int32_t r_coef,
                          int32_t *restrict L, int32_t *restrict R) {
  static int32_t amp[SUB], l[SUB], r[SUB];
  int32_t env = x->env;
  for (uint32_t i = 0; i < n; i++) {
    l[i] = r[i] = 0;
  }
  uint32_t m = 0;
  int stage = x->stage;
  for (; m < n; m++) { /* its envelope */
    switch (stage) {
      case 1:
        env += a_inc;
        if (env >= ENV_ONE) {
          env = ENV_ONE, stage = 2;
        }
        break;
      case 2:
        env = sus + (int32_t)(((int64_t)(env - sus) * d_coef) >> 30);
        if (env - sus < 256) {
          env = sus, stage = 3;
        }
        break;
      case 3:
        env = sus;
        break;
      default:
        env = (int32_t)(((int64_t)env * r_coef) >> 30);
        if (env < 1024) {
          env = 0, stage = 0;
        }
        break;
    }
    if (!stage) {
      break;
    }
    amp[m] = (int32_t)(((((int64_t)(env >> 9) * (x->vel * 258)) >> 15) * b->amp_mod) >> 15);
  }
  x->env = env, x->stage = (uint8_t)stage;
  for (int j = 0; j < b->nn; j++) {
    if (is_phys(b->k.eng)) {
      if (m) {
        int bit = 1 << j;
        phys_run((w + j) & 3, &b->k, x->osc[j].inc, m, x->strike & bit, x->wipe & bit, w == lead && !j, b->gl[j], b->gr[j], l, r);
        x->strike &= (uint8_t)~bit, x->wipe &= (uint8_t)~bit;
      }
    } else if (b->only < 0 || j == b->only) {
      osc_run(&x->osc[j], &b->k, m, b->gl[j], b->gr[j], l, r);
    }
  }
  filter_run(x, b, w, 0, m, l);
  filter_run(x, b, w, 1, m, r);
  for (uint32_t i = 0; i < m; i++) {
    L[i] += (int32_t)(((int64_t)l[i] * amp[i]) >> 15);
    R[i] += (int32_t)(((int64_t)r[i] * amp[i]) >> 15);
  }
  return m;
}

static void audio_block(int32_t *out, uint32_t frames) {
  static vblock_t vb[VOICES];
  static int32_t lead_rate[2]; /* the lead voice's matrix on the LFOs' rates (the same LFOs for all) */
  const patch_t *P = &patch;
  int poly = P->chord == CH_POLY;
  int nn = poly ? 1 : CHORDS[P->chord % CHORD_COUNT].n;
  const clock_event_t *ev;
  int nev = clock_events(&ev);

  /* envelope rates for this call */
  int32_t a_inc = (int32_t)(ENV_ONE / time_samples(P->p[PG_ENV][0]));
  int32_t sus = (P->p[PG_ENV][2] * (ENV_ONE / 127));
  uint32_t td = time_samples(P->p[PG_ENV][1]) / 3u + 1u, tr = time_samples(P->p[PG_ENV][3]) / 3u + 1u;
  int32_t d_coef = (1 << 30) - (int32_t)((1u << 30) / td), r_coef = (1 << 30) - (int32_t)((1u << 30) / tr);
  /* the filter's own: once a block */
  int32_t fa = 0, fs = 0, fd = 0, fr = 0;
  if (P->fown) {
    uint32_t ta = time_samples(P->fenv[0]) / SUB, tfd = time_samples(P->fenv[1]) / (3 * SUB) + 1u;
    uint32_t tfr = time_samples(P->fenv[3]) / (3 * SUB) + 1u;
    fa = (int32_t)(ENV_ONE / (ta ? ta : 1u)), fs = P->fenv[2] * (ENV_ONE / 127);
    fd = (1 << 30) - (int32_t)((1u << 30) / tfd), fr = (1 << 30) - (int32_t)((1u << 30) / tfr);
  }
  int32_t gl = P->p[PG_GLO][2] ? (int32_t)(65536u * SUB / time_samples(P->p[PG_GLO][2])) : 65536;
  gl = gl > 65536 ? 65536 : gl < 1 ? 1 : gl;
  int32_t drive = 256 + P->p[PG_GLO][3] * 8; /* 1x .. ~5x into the soft clip */
  static int32_t lim = 32768;                /* MOD's limiter gain, Q15 */
  int modular = store.outmode == 1;
  int32_t ceiling = modular ? 32767 : 29000; /* LINE keeps 1 dB of headroom */

  for (uint32_t base = 0; base < frames; base += SUB) {
    uint32_t n = frames - base < SUB ? frames - base : SUB;
    player(base, n, ev, nev); /* the notes: keys, arpeggiator, sequencer */
    /* the matrix on the effect: the lead voice's, also while nothing sounds (its ENV is 0 then, the LFO goes on) */
    fx_moved = 0;
    for (int q = 0; q < ROUTES; q++) {
      fx_moved |= P->mtx[q][0] != S_OFF && P->mtx[q][1] >= D_FX1 && P->mtx[q][1] <= D_FXMIX && P->mtx[q][2];
    }
    fx_md[0] = fx_md[1] = fx_md[2] = 0;
    if (fx_moved) {
      int32_t to[D_COUNT];
      matrix(P, &vo[lead], (int32_t)(((int64_t)lfo_now[0] * vo[lead].fade[0]) >> 15),
             (int32_t)(((int64_t)lfo_now[1] * vo[lead].fade[1]) >> 15), to);
      for (int q = 0; q < 3; q++) {
        fx_md[q] = clamp(to[D_FX1 + q], -65535, 65535);
      }
    }
    int32_t fx_mixq = clamp(P->fx[3] * 256 + ((fx_md[2] * 127) >> 7), 0, 127 * 256);
    fx_block(P, n);
    int fx_want = fx_type(P->fx[0]);

    /* the LFOs; the first one's cycles give the matrix's S&H its new values */
    int32_t lfo[2], fstep[2];
    static uint32_t hist_frames;
    hist_frames += n;
    for (int i = 0; i < 2; i++) {
      const uint8_t *shp = lfo_shp(P, i);
      int rate = clamp(lfo_set(P, i)[0] + ((lead_rate[i] * 127) >> 15), 0, 127);
      if (lfo_sync[i]) { /* KEYSYNC: from PHASE, a new random value too */
        lfo_sync[i] = 0;
        lfo_ph[i] = (uint32_t)shp[2] << 25;
        lfo_rnd_prev[i] = lfo_rnd_next[i];
        lfo_rnd_next[i] = lfo_random(i);
      }
      uint32_t was = lfo_ph[i];
      lfo_ph[i] += (note_inc(rate) >> 8) * n;
      if (lfo_ph[i] < was) { /* a new cycle: new random values for S&H, SMOOTH and the matrix's S&H */
        if (!i) {
          sh_val = lfo_random(0);
        }
        lfo_rnd_prev[i] = lfo_rnd_next[i];
        lfo_rnd_next[i] = lfo_random(i);
      }
      int32_t v = lfo[i] = lfo_now[i] = lfo_value(i, lfo_shape(shp[0]), lfo_ph[i]);
      fstep[i] = shp[3] ? (int32_t)(32768u * SUB / time_samples(shp[3] * 7 / 8)) : 32768;
      /* the history the LFO pages draw */
      static int32_t lo[2] = {32767, 32767}, hi[2] = {-32767, -32767};
      lo[i] = v < lo[i] ? v : lo[i];
      hi[i] = v > hi[i] ? v : hi[i];
      if (hist_frames >= LFO_HIST_FRAMES) {
        uint32_t at = lfo_hist_w % LFO_HIST;
        lfo_hist_lo[i][at] = (int16_t)lo[i], lfo_hist_hi[i][at] = (int16_t)hi[i];
        lo[i] = 32767, hi[i] = -32767;
      }
    }
    if (hist_frames >= LFO_HIST_FRAMES) {
      hist_frames -= LFO_HIST_FRAMES;
      lfo_hist_w = lfo_hist_w + 1;
    }
    if (!vo[lead].stage) { /* nothing sounds: the scope still shows the LFOs' part */
      eff_a = (uint8_t)clamp(P->p[PG_MAIN][0] + ((lfo_part(P, D_TIMBRE, lfo) * 127) >> 15), 0, 127);
      eff_b = (uint8_t)clamp(P->p[PG_MAIN][1] + ((lfo_part(P, D_COLOR, lfo) * 127) >> 15), 0, 127);
      int32_t cq = P->p[PG_MAIN][2] * 16 + (lfo_part(P, D_CUTOFF, lfo) >> 4);
      eff_cut = (uint16_t)clamp(cq, 0, 127 * 16);
      eff_res = (uint8_t)clamp(P->p[PG_MAIN][3] + ((lfo_part(P, D_RESO, lfo) * 127) >> 15), 0, 127);
    }

    for (int w = 0; w < VOICES; w++) {
      voice_t *x = &vo[w];
      vblock_t *b = &vb[w];
      if (!x->stage) {
        continue;
      }
      int32_t lv[2]; /* this voice's LFOs: faded in */
      for (int i = 0; i < 2; i++) {
        x->fade[i] = x->fade[i] + fstep[i] > 32768 ? 32768 : x->fade[i] + fstep[i];
        lv[i] = (int32_t)(((int64_t)lfo[i] * x->fade[i]) >> 15);
      }
      int32_t md[D_COUNT];
      matrix(P, x, lv[0], lv[1], md);
      int32_t factor = 65536 + (md[D_VIB] >> 2);
      if (w == lead) {
        lead_rate[0] = md[D_LFORATE], lead_rate[1] = md[D_LFO2RATE];
      }
      /* the engine's knobs */
      int ta = clamp(P->p[PG_MAIN][0] + ((md[D_TIMBRE] * 127) >> 15), 0, 127);
      int tb = clamp(P->p[PG_MAIN][1] + ((md[D_COLOR] * 127) >> 15), 0, 127);
      if (w == lead) {
        eff_a = (uint8_t)ta, eff_b = (uint8_t)tb;
      }
      int width = clamp(P->p[PG_GLO][1] + ((md[D_WIDTH] * 127) >> 15), 0, 127);
      make_coef(&b->k, P->engine, ta, tb, width);
      b->nn = is_phys(P->engine) && !poly && w ? 0 : nn; /* (their four strings are the chord's) */
      b->only = -1;
      if (P->engine == E_CHIPARP && nn > 1) { /* the chord as an arpeggio: a note each 1/50 s, from the root */
        b->only = (int)((x->carp / CHIP_ARP_FRAMES) % (uint32_t)nn);
        x->carp += n;
      }
      for (int j = 0; j < nn; j++) { /* MONO: the chord's notes spread; POLY: the voices spread */
        int32_t pp = poly ? (PAN[w] * width) >> 7 : nn > 1 ? (PAN[j] * width) >> 7 : 0;
        int32_t g = poly ? NORM_POLY : b->only >= 0 ? NORM[1] : NORM[nn];
        b->gl[j] = (32768 - (pp >> 1)) * g >> 15;
        b->gr[j] = (32768 + (pp >> 1)) * g >> 15;
      }
      int reso = clamp(P->p[PG_MAIN][3] + ((md[D_RESO] * 127) >> 15), 0, 127);
      b->ft = P->ftype;
      filt_damp(b->ft, reso, &b->q, &b->q2);
      b->amp_mod = clamp(32768 + md[D_AMP], 0, 65536);

      /* pitches: the chord (or the voice's note), bend (+-2), the matrix (+-12 semitones), vibrato, glide */
      int notes[4];
      if (poly) {
        notes[0] = x->root;
      } else {
        chord_notes(x->root, P->chord % CHORD_COUNT, P->p[PG_GLO][0] >> 5, notes);
      }
      int32_t shift = (bend >> 4) + ((md[D_PITCH] * 12) >> 7); /* 1/256 semitones */
      for (int j = 0; j < nn; j++) {
        int32_t t = (int32_t)pitch_inc((notes[j] << 8) + shift, factor);
        if (!x->cur_inc[j] || x->fresh) {
          x->cur_inc[j] = t;
        } else {
          x->cur_inc[j] += (int32_t)(((int64_t)(t - x->cur_inc[j]) * gl) >> 16);
        }
        prep_osc(&x->osc[j], &b->k, (uint32_t)x->cur_inc[j]);
      }
      x->fresh = 0;

      /* the cutoff, Q4 steps: knob, the voice's envelope, LFO, matrix */
      if (!P->fown) { /* the same as ENV */
        x->fenv = x->env, x->fup = x->stage == 1;
      } else if (x->stage == 4) {
        x->fenv = (int32_t)(((int64_t)x->fenv * fr) >> 30);
      } else if (x->fup) {
        x->fenv += fa;
        if (x->fenv >= ENV_ONE) {
          x->fenv = ENV_ONE, x->fup = 0;
        }
      } else {
        x->fenv = fs + (int32_t)(((int64_t)(x->fenv - fs) * fd) >> 30);
      }
      int32_t cq = P->p[PG_MAIN][2] * 16 + ((P->p[PG_LFO][3] * (x->fenv >> 17)) >> 3);
      cq = clamp(cq + (md[D_CUTOFF] >> 4), 0, 127 * 16);
      if (w == lead) {
        eff_cut = (uint16_t)cq, eff_res = (uint8_t)reso;
      }
      b->f = FTAB[cq >> 4] + (((FTAB[(cq >> 4) + 1] - FTAB[cq >> 4]) * (cq & 15)) >> 4);
      if (b->ft == FT_COMB) {
        b->q = comb_g(reso);
        int32_t d = (int32_t)(0xFFFFFFFFu / (pitch_inc(comb_note(cq), 65536) >> 8)) << 8; /* the period, Q16 */
        if (x->ft != FT_COMB || !x->comb_d) { /* a new note, or COMB just picked: an empty line */
          x->comb_d = d, x->comb_fill = 0, x->comb_lp[0] = x->comb_lp[1] = 0;
        }
        b->comb_step = (d - x->comb_d) / SUB;
      }
      if (b->ft == FT_LADDER) {
        int32_t G = LTAB[cq >> 4] + (((LTAB[(cq >> 4) + 1] - LTAB[cq >> 4]) * (cq & 15)) >> 4), k = lad_k(reso);
        int32_t G2 = (G * G) >> 15, G4 = (G2 * G2) >> 15;
        b->f = G, b->q = (int32_t)(((int64_t)k * (32768 - G)) >> 15);
        b->q2 = (int32_t)((32768u * 8192u) / (uint32_t)(8192 + (int32_t)(((int64_t)k * G4) >> 15)));
        b->lgain = 8192 + k / 2;
        b->lout = (int32_t)((8192u + (uint32_t)k) * 8192u / (uint32_t)b->lgain);
      }
      x->ft = b->ft;
    }

    int32_t mixl[SUB] = {0}, mixr[SUB] = {0};
    uint32_t any = 0; /* the frames some voice sounds in */
    for (int w = 0; w < VOICES; w++) {
      if (vo[w].stage) {
        uint32_t m = voice_run(&vo[w], &vb[w], w, n, a_inc, sus, d_coef, r_coef, mixl, mixr);
        any = m > any ? m : any;
      }
    }
    for (uint32_t i = base; i < base + n; i++) {
      int32_t L = mixl[i - base], R = mixr[i - base];
      if (i - base >= any && !fx_cur) {
        continue; /* silent: nothing to add */
      }
      int32_t x2[2], wet[2];
      x2[0] = clamp((clamp(L, -(1 << 20), 1 << 20) * drive) >> 8, -(1 << 19), 1 << 19);
      x2[1] = clamp((clamp(R, -(1 << 20), 1 << 20) * drive) >> 8, -(1 << 19), 1 << 19);
      if (fx_cur) { /* the effect hears it as LINE would play it (the light ones before the soft clip) */
        for (int c = 0; c < 2; c++) {
          int32_t v = clamp(x2[c], -49151, 49151), v3 = (int32_t)((((int64_t)v * v >> 15) * v) >> 15);
          wet[c] = fx_light(fx_cur) ? v : v - ((v3 * 4855) >> 15);
        }
        fx_run(wet[0], wet[1], fx_want, fx_mixq, wet);
        x2[0] += wet[0], x2[1] += wet[1];
      }
      if (modular) { /* +12 dB, then a stereo-linked peak limiter keeps it clean up to full scale */
        int32_t a0 = x2[0] < 0 ? -x2[0] : x2[0], a1 = x2[1] < 0 ? -x2[1] : x2[1];
        int32_t pk = (int32_t)(((int64_t)(a0 > a1 ? a0 : a1) * 4 * lim) >> 15);
        if (pk > 41000) { /* 41000 through the soft clip: ~-0.3 dBFS */
          lim = (int32_t)(((uint32_t)lim * 41000u) / (uint32_t)pk); /* instant attack */
        } else {
          lim += (32768 - lim) >> 11; /* release ~50 ms */
        }
        for (int c = 0; c < 2; c++) {
          x2[c] = (int32_t)(((int64_t)x2[c] * 4 * lim) >> 15);
        }
      }
      for (int c = 0; c < 2; c++) {
        int32_t s = clamp(x2[c], -49151, 49151);
        int32_t s3 = (int32_t)((((int64_t)s * s >> 15) * s) >> 15);
        int32_t y = s - ((s3 * 4855) >> 15); /* soft clip: 1.5 -> 1.0 */
        out[2 * i + c] += (y * ceiling) >> 15;
      }
    }
    for (int w = 0; w < VOICES; w++) { /* a voice at rest starts its filter afresh */
      if (!vo[w].stage) {
        vo[w].filt[0].low = vo[w].filt[0].band = vo[w].filt[1].low = vo[w].filt[1].band = 0;
        vo[w].filt2[0].low = vo[w].filt2[0].band = vo[w].filt2[1].low = vo[w].filt2[1].band = 0;
        vo[w].comb_d = 0;
        vo[w].fenv = 0;
      }
    }
  }
  int idle = 1;
  for (int w = 0; w < VOICES; w++) {
    idle &= vo[w].stage == 0;
  }
  env_idle = (uint8_t)idle;
  fx_still = fx_cur ? fx_still + frames : FXM + 1; /* (a delay is silent between its repeats) */
  fx_still = fx_still > 1u << 30 ? 1u << 30 : fx_still;
  fx_idle = fx_still > FXM;
  hush_block(out, frames);
  env_now = vo[lead].stage ? vo[lead].env >> 9 : 0;
  fenv_now = vo[lead].stage ? vo[lead].fenv >> 9 : 0;
}

/* LOAD_METER 1: GLO's second page shows how much of its time audio() takes (of 256 frames' 5805 us), now and at most
 * since the page was opened. In the emulator it stays 0 */
#ifndef LOAD_METER
#define LOAD_METER 0
#endif
#if LOAD_METER
static volatile uint32_t load_now, load_max; /* us */
void audio(int32_t *out, uint32_t frames) {
  uint32_t t = micros();
  audio_block(out, frames);
  t = micros() - t;
  if (t < 100000u) { /* (micros() went round: not a time) */
    load_now = t > load_now ? t : load_now - (load_now - t) / 64;
    load_max = t > load_max ? t : load_max;
  }
}
#else
void audio(int32_t *out, uint32_t frames) { audio_block(out, frames); }
#endif

/* ================================================================ notes */

static uint8_t latch_set[16];
static int latch_n;

static int latching(void) { return (store.arp_on & (ARP_ON | ARP_LATCH)) == (ARP_ON | ARP_LATCH); }

static void arp_publish(void) { /* what the arpeggiator plays, for audio() */
  int n = latching() ? latch_n : nstack;
  for (int i = 0; i < n; i++) {
    arp_set[i] = latching() ? latch_set[i] : stack[i];
  }
  arp_n_set = n;
}

static void note_on(int note, int velocity) {
  if (latching()) { /* LATCH: after letting go of all, a new chord; else the note joins */
    if (!nstack) {
      latch_n = 0;
    }
    int there = 0;
    for (int i = 0; i < latch_n; i++) {
      there |= latch_set[i] == note;
    }
    if (!there && latch_n < 16) {
      latch_set[latch_n++] = (uint8_t)note;
    }
  }
  int j = 0;
  for (int i = 0; i < nstack; i++) { /* the same note again: take it out first */
    if (stack[i] != note) {
      stack[j++] = stack[i];
    }
  }
  nstack = j;
  if (nstack == 16) {
    for (int i = 1; i < 16; i++) {
      stack[i - 1] = stack[i];
    }
    nstack--;
  }
  stack[nstack++] = (uint8_t)note;
  root = (uint8_t)note;
  vel = (uint8_t)(velocity < 1 ? 1 : velocity > 127 ? 127 : velocity);
  gate = 1;
  trig = trig + 1;
  if (evq_w - evq_r < EVQ) { /* POLY: audio() takes the note from the queue */
    evq[evq_w % EVQ] = (uint32_t)note | (uint32_t)vel << 8 | 1u << 16;
    evq_w = evq_w + 1;
  }
  arp_publish();
}

static void note_off(int note) {
  int j = 0;
  for (int i = 0; i < nstack; i++) {
    if (stack[i] != note) {
      stack[j++] = stack[i];
    }
  }
  nstack = j;
  if (nstack) {
    root = stack[nstack - 1]; /* back to the note still held: legato */
  } else {
    gate = 0;
  }
  if (evq_w - evq_r < EVQ) {
    evq[evq_w % EVQ] = (uint32_t)note;
    evq_w = evq_w + 1;
  }
  arp_publish(); /* (with LATCH the notes stay) */
}

/* ================================================================ the screen */

#define DIM RGB(100, 100, 100)
#define GRID RGB(40, 40, 40)
#define GRID2 RGB(80, 80, 80)
#define FXCOL RGB(120, 220, 230)
#define PATCOL RGB(255, 200, 80)

static void centered(int y, const char *s, uint16_t color, int font) {
  text((SCREEN_W - text_width(s, font)) / 2, y, s, color, font);
}

static void cat(char *d, const char *s) {
  while (*d) {
    d++;
  }
  while ((*d++ = *s++)) {
  }
}

static uint8_t rec_on, rec_pos; /* step recording (loop) */
static uint8_t keymap_on;       /* FX held: what the keys do is on the screen */
static uint8_t save_dlg;        /* a dialog is up (DLG_*): the knobs' area is its own */
enum { DLG_NONE, DLG_SAVE, DLG_FACTORY, DLG_COPY, DLG_CLEAR };

static void draw_header(void) {
  char s[40] = "", num[12];
  rect(0, 0, SCREEN_W, 62, BLACK);
  centered(4, ENAME[patch.engine], ECOLOR[patch.engine], FONT_BIG);
  /* the output level (GLO's second page), top left: LINE for audio gear, MOD +12 dB for a modular rig */
  text(4, 2, store.outmode ? "MOD" : "LINE", store.outmode ? RGB(255, 80, 60) : DIM, FONT_SMALL);
  if (fx_type(patch.fx[0])) { /* and the effect */
    text(4, 18, FNAME[fx_type(patch.fx[0])], FXCOL, FONT_SMALL);
  }
  /* top right: the arpeggiator, the sequencer */
  if (store.arp_on & ARP_ON) { /* ARP, or LATCH when its notes stay */
    const char *a = store.arp_on & ARP_LATCH ? "LATCH" : "ARP";
    text(236 - text_width(a, FONT_SMALL), 2, a, RGB(130, 255, 140), FONT_SMALL);
  }
  const char *sq = rec_on ? "REC" : seq_play ? "PLAY" : 0;
  if (sq) {
    text(236 - text_width(sq, FONT_SMALL), 18, sq, rec_on ? RGB(255, 60, 60) : RGB(130, 255, 140), FONT_SMALL);
  }
  if (page == PG_MTX) { /* its eight rows need the room */
    return;
  }
  cat(s, CHORDS[patch.chord].name);
  if (!is_seq(page) && CHORDS[patch.chord].n > 1 && patch.chord != CH_POLY && patch.p[PG_GLO][0] >> 5) {
    cat(s, " INV");
    format_int(num, patch.p[PG_GLO][0] >> 5);
    cat(s, num);
  }
  cat(s, "  P");
  format_int(num, store.slot + 1);
  cat(s, num);
  if (modified) {
    cat(s, "*");
  }
  if (store.octave && !is_seq(page)) {
    cat(s, store.octave > 0 ? "  OCT+" : "  OCT");
    format_int(num, store.octave);
    cat(s, num);
  }
  if (is_seq(page)) { /* the pattern playing; and the one coming next, while it waits for the end */
    char p[16] = "  PAT";
    format_int(num, pat_now + 1);
    cat(p, num);
    if (pat_next != pat_now) {
      cat(p, ">");
      format_int(num, pat_next + 1);
      cat(p, num);
    }
    int w = text_width(s, FONT_SMALL), x = (SCREEN_W - w - text_width(p, FONT_SMALL)) / 2;
    text(x, 42, s, WHITE, FONT_SMALL);
    text(x + w, 42, p, RGB(255, 200, 80), FONT_SMALL);
  } else {
    centered(42, s, WHITE, FONT_SMALL);
  }
}

/* one engine's cycle at TIMBRE a and COLOR b (the knobs with the LFO and the matrix on them), without the
 * filter; under it two bars, TIMBRE and COLOR: the knob's place (a tick) and how far the modulation has moved it */
static int scope_a = -1, scope_b = -1; /* what the scope shows */
static uint8_t want_scope, want_all;   /* loop(): the middle, or everything, to be drawn again */

static void mod_bar(int x, int base, int now, uint16_t col) { /* 104 px for 0..127 */
  int b = x + base * 104 / 127, v = x + now * 104 / 127;
  rect(x, 138, 105, 4, GRID);
  if (v != b) {
    rect(v < b ? v : b, 138, (v < b ? b - v : v - b) + 1, 4, col);
  }
  rect(b - 1, 135, 3, 10, WHITE);
}

static void draw_scope_ab(int a, int b) {
  static osc_t o;
  coef_t k;
  int32_t d, prev = 0;
  uint16_t col = ECOLOR[patch.engine];
  rect(0, 64, SCREEN_W, 82, BLACK);
  frame(8, 64, 224, 82, GRID);
  line(9, 100, 230, 100, GRID);
  if (is_phys(patch.engine)) { /* two cycles as they sounded just now */
    for (int x = 0; x < CAP_N; x++) {
      int32_t y = 100 - cap[x] * 31 / 128;
      if (x) {
        line(9 + x, prev, 10 + x, y, col);
      }
      prev = y;
    }
    cap_ready = 0, cap_want = 1;
    mod_bar(12, patch.p[PG_MAIN][0], a, col);
    mod_bar(124, patch.p[PG_MAIN][1], b, col);
    scope_a = a, scope_b = b;
    return;
  }
  make_coef(&k, patch.engine, a, b, 0); /* (ADD: its cycle already follows the modulation, update_add) */
  for (int i = 0; i < 7; i++) {
    o.ph[i] = 0;
  }
  o.fb = 0;
  for (int j = 0; j < 3 && k.eng == E_FORMANT; j++) {
    k.finc[j] *= 3; /* the scope's cycle is 400 Hz: the formants as they sit on a 130 Hz note */
  }
  prep_osc(&o, &k, 0xFFFFFFFFu / 110u); /* two cycles over 220 px */
  for (int x = 0; x < 220; x++) {
    int32_t s = render(&o, &k, k.eng, &d);
    if (k.eng == E_SUPER) {
      s = s * 2 / 3;
    }
    int32_t y = 100 - clamp(s, -32767, 32767) * 31 / 32768;
    if (x) {
      line(9 + x, prev, 10 + x, y, col);
    }
    prev = y;
  }
  mod_bar(12, patch.p[PG_MAIN][0], a, col);
  mod_bar(124, patch.p[PG_MAIN][1], b, col);
  scope_a = a, scope_b = b;
}

/* ---- the engines' icons: 16 x 16 dots of 4 x 4 px, 2 bits each (0 the background, else ICON_COL), the leftmost in the
 * top bits. HOME, GLO and ARP show the engine's while nothing sounds, moving a little; the scope takes its place while
 * a note sounds and while TIMBRE or COLOR turns.
 * Each row is two 16-bit halves: as one 32-bit number a row can look like a register address, which the build refuses */
static const uint16_t ICON[33][16][2] = {
    { /* WAVE */
     {0x0005, 0x5400}, {0x005f, 0xf540}, {0x0170, 0x0d50}, {0x05c0, 0x00d0}, {0x0500, 0x0170}, {0x1500, 0x00c0}, {0x1540, 0x0000}, {0x5550, 0x0000},
     {0x5145, 0x0000}, {0x5145, 0x4004}, {0x5555, 0x5455}, {0x5415, 0x5555}, {0x6565, 0x6565}, {0xa9a9, 0xa9a9}, {0xaaaa, 0xaaaa}, {0xaaaa, 0xaaaa}},
    { /* WAVE */
     {0x0005, 0x5400}, {0x005f, 0xf540}, {0x0170, 0x0d50}, {0x05c0, 0x00d0}, {0x0500, 0x0170}, {0x1500, 0x00c0}, {0x1540, 0x0000}, {0x5550, 0x0000},
     {0x5145, 0x0000}, {0x5145, 0x4004}, {0x5555, 0x5455}, {0x5415, 0x5555}, {0x5656, 0x5656}, {0x9a9a, 0x9a9a}, {0xaaaa, 0xaaaa}, {0xaaaa, 0xaaaa}},
    { /* SUPER */
     {0x0003, 0xc000}, {0x0001, 0x8000}, {0x000d, 0x6000}, {0x0005, 0x6000}, {0x0035, 0x5800}, {0xf555, 0x5556}, {0x3551, 0x4558}, {0x0551, 0x4560},
     {0x0151, 0x4580}, {0x0155, 0x5580}, {0x0150, 0x0580}, {0x0554, 0x1560}, {0x0555, 0x5560}, {0x1558, 0x2558}, {0x1580, 0x0258}, {0x2800, 0x0028}},
    { /* SUPER */
     {0x0000, 0x0000}, {0x0003, 0xc000}, {0x0001, 0x8000}, {0x000d, 0x6000}, {0x0005, 0x6000}, {0xf555, 0x5556}, {0x3551, 0x4558}, {0x0551, 0x4560},
     {0x0151, 0x4580}, {0x0155, 0x5580}, {0x0150, 0x0580}, {0x0554, 0x1560}, {0x0555, 0x5560}, {0x1558, 0x2558}, {0x1580, 0x0258}, {0x2800, 0x0028}},
    { /* VA */
     {0x0000, 0x0000}, {0x1555, 0x5554}, {0x7d55, 0x5556}, {0x5555, 0x5556}, {0x7545, 0x515e}, {0x5545, 0x5156}, {0x7555, 0x555e}, {0x5545, 0x5156},
     {0x5550, 0x0556}, {0xaaaa, 0xaaaa}, {0xb33c, 0xccf2}, {0xb33c, 0xccf2}, {0xbfff, 0xfffe}, {0xbfff, 0xfffe}, {0xaaaa, 0xaaaa}, {0x2800, 0x0028}},
    { /* VA */
     {0x0000, 0x0000}, {0x0000, 0x0000}, {0x1555, 0x5554}, {0x7d55, 0x5556}, {0x7545, 0x515e}, {0x5545, 0x5156}, {0x7555, 0x555e}, {0x5545, 0x5156},
     {0x5550, 0x0556}, {0xaaaa, 0xaaaa}, {0xb33c, 0xccf2}, {0xb33c, 0xccf2}, {0xbfff, 0xfffe}, {0xbfff, 0xfffe}, {0xaaaa, 0xaaaa}, {0x2800, 0x0028}},
    { /* FM */
     {0x0003, 0xc000}, {0x000c, 0x3000}, {0x0005, 0x5000}, {0x0055, 0x5600}, {0x01d5, 0x5580}, {0x01d5, 0x5580}, {0x0751, 0x4560}, {0x0751, 0x4560},
     {0x0551, 0x4560}, {0x0555, 0x5560}, {0x0550, 0x0560}, {0x1554, 0x1558}, {0x5555, 0x5556}, {0xaaaa, 0xaaaa}, {0x0000, 0xff00}, {0x0000, 0x3c00}},
    { /* FM */
     {0x0003, 0xc000}, {0x000c, 0x3000}, {0x0005, 0x5000}, {0x0055, 0x5600}, {0x01d5, 0x5580}, {0x01d5, 0x5580}, {0x0751, 0x4560}, {0x0751, 0x4560},
     {0x0551, 0x4560}, {0x0555, 0x5560}, {0x0550, 0x0560}, {0x1554, 0x1558}, {0x5555, 0x5556}, {0xaaaa, 0xaaaa}, {0x00ff, 0x0000}, {0x003c, 0x0000}},
    { /* ADD */
     {0x000f, 0xf000}, {0x003f, 0xf400}, {0x003f, 0xf400}, {0x0005, 0x5000}, {0x0055, 0x5500}, {0x01f5, 0x5580}, {0x01d5, 0x5580}, {0x0155, 0x5580},
     {0x00aa, 0xaa00}, {0x0555, 0x5550}, {0x1f45, 0x5158}, {0x1d45, 0x5158}, {0x1545, 0x5158}, {0x1550, 0x0558}, {0x0555, 0x5560}, {0x02aa, 0xaa80}},
    { /* ADD */
     {0x0000, 0x0000}, {0x000f, 0xf000}, {0x003f, 0xf400}, {0x003f, 0xf400}, {0x0005, 0x5000}, {0x0055, 0x5500}, {0x01f5, 0x5580}, {0x01d5, 0x5580},
     {0x00aa, 0xaa00}, {0x0555, 0x5550}, {0x1f45, 0x5158}, {0x1d45, 0x5158}, {0x1545, 0x5158}, {0x1550, 0x0558}, {0x0555, 0x5560}, {0x02aa, 0xaa80}},
    { /* CHIP */
     {0x0000, 0x0000}, {0x0555, 0x5550}, {0x07d5, 0x5560}, {0xf755, 0x556f}, {0x0555, 0x5560}, {0x0541, 0x4160}, {0xf541, 0x416f}, {0x0541, 0x4160},
     {0x0555, 0x5560}, {0xf515, 0x546f}, {0x0540, 0x0160}, {0x0555, 0x5560}, {0x0aaa, 0xaaa0}, {0x00f0, 0x0f00}, {0x00f0, 0x0f00}, {0x03f0, 0x0fc0}},
    { /* CHIP */
     {0x0000, 0x0000}, {0x0555, 0x5550}, {0x07d5, 0x5560}, {0xf755, 0x556f}, {0x0555, 0x5560}, {0x0541, 0x4160}, {0xf541, 0x416f}, {0x0541, 0x4160},
     {0x0555, 0x5560}, {0xf515, 0x546f}, {0x0540, 0x0160}, {0x0555, 0x5560}, {0x0aaa, 0xaaa0}, {0x00f0, 0x0f00}, {0x00f0, 0x0fc0}, {0x03f0, 0x0000}},
    { /* CHIPARP */
     {0x0000, 0x0000}, {0x0000, 0x0000}, {0x0000, 0x0000}, {0x0000, 0x0000}, {0x0000, 0x0000}, {0x0000, 0x0000}, {0x1554, 0x0000}, {0xd147, 0x0000},
     {0x1144, 0x0000}, {0xd557, 0x0000}, {0x1414, 0x0555}, {0x1554, 0x0aaa}, {0x0c35, 0x5aaa}, {0x0c3a, 0xaaaa}, {0xffea, 0xaaaa}, {0xaaaa, 0xaaaa}},
    { /* CHIPARP */
     {0x0000, 0x0000}, {0x0000, 0x0000}, {0x0000, 0x0000}, {0x0000, 0x0000}, {0x0015, 0x5400}, {0x00d1, 0x4700}, {0x0011, 0x4400}, {0x00d5, 0x5700},
     {0x0014, 0x1400}, {0x0015, 0x5400}, {0x000c, 0x3555}, {0x000c, 0x3aaa}, {0x003f, 0xfaaa}, {0x002a, 0xaaaa}, {0x556a, 0xaaaa}, {0xaaaa, 0xaaaa}},
    { /* CHIPARP */
     {0x0000, 0x0000}, {0x0000, 0x0000}, {0x0000, 0x1554}, {0x0000, 0xd147}, {0x0000, 0x1144}, {0x0000, 0xd557}, {0x0000, 0x1414}, {0x0000, 0x1554},
     {0x0000, 0x0c30}, {0x0000, 0x0c30}, {0x0000, 0x0ffd}, {0x0000, 0x0aaa}, {0x0015, 0x5aaa}, {0x002a, 0xaaaa}, {0x556a, 0xaaaa}, {0xaaaa, 0xaaaa}},
    { /* FORMANT A */
     {0x0001, 0xc000}, {0x0005, 0x0000}, {0x0055, 0x5500}, {0x05f5, 0x5550}, {0x1755, 0x5558}, {0x1545, 0x5158}, {0x5545, 0x5156}, {0x5545, 0x5156},
     {0x7d55, 0x557e}, {0x5540, 0x0156}, {0x5540, 0x0156}, {0x554a, 0xa156}, {0x1552, 0x8558}, {0x1555, 0x5558}, {0x0555, 0x55a0}, {0x00aa, 0xaa00}},
    { /* FORMANT A */
     {0x0000, 0x0000}, {0x0001, 0xc000}, {0x0005, 0x0000}, {0x0055, 0x5500}, {0x05f5, 0x5550}, {0x1755, 0x5558}, {0x1545, 0x5158}, {0x5545, 0x5156},
     {0x5545, 0x5156}, {0x7d55, 0x557e}, {0x5540, 0x0156}, {0x5540, 0x0156}, {0x554a, 0xa156}, {0x1552, 0x8558}, {0x0555, 0x55a0}, {0x00aa, 0xaa00}},
    { /* FORMANT E */
     {0x0001, 0xc000}, {0x0005, 0x0000}, {0x0055, 0x5500}, {0x05f5, 0x5550}, {0x1755, 0x5558}, {0x1545, 0x5158}, {0x5545, 0x5156}, {0x5545, 0x5156},
     {0x7d55, 0x557e}, {0x5555, 0x5556}, {0x5540, 0x0156}, {0x5552, 0x8556}, {0x1555, 0x5558}, {0x1555, 0x5558}, {0x0555, 0x55a0}, {0x00aa, 0xaa00}},
    { /* FORMANT E */
     {0x0000, 0x0000}, {0x0001, 0xc000}, {0x0005, 0x0000}, {0x0055, 0x5500}, {0x05f5, 0x5550}, {0x1755, 0x5558}, {0x1545, 0x5158}, {0x5545, 0x5156},
     {0x5545, 0x5156}, {0x7d55, 0x557e}, {0x5555, 0x5556}, {0x5540, 0x0156}, {0x5552, 0x8556}, {0x1555, 0x5558}, {0x0555, 0x55a0}, {0x00aa, 0xaa00}},
    { /* FORMANT I */
     {0x0001, 0xc000}, {0x0005, 0x0000}, {0x0055, 0x5500}, {0x05f5, 0x5550}, {0x1755, 0x5558}, {0x1545, 0x5158}, {0x5545, 0x5156}, {0x5545, 0x5156},
     {0x7d55, 0x557e}, {0x5555, 0x5556}, {0x5540, 0x0156}, {0x5555, 0x5556}, {0x1555, 0x5558}, {0x1555, 0x5558}, {0x0555, 0x55a0}, {0x00aa, 0xaa00}},
    { /* FORMANT I */
     {0x0000, 0x0000}, {0x0001, 0xc000}, {0x0005, 0x0000}, {0x0055, 0x5500}, {0x05f5, 0x5550}, {0x1755, 0x5558}, {0x1545, 0x5158}, {0x5545, 0x5156},
     {0x5545, 0x5156}, {0x7d55, 0x557e}, {0x5555, 0x5556}, {0x5540, 0x0156}, {0x5555, 0x5556}, {0x1555, 0x5558}, {0x0555, 0x55a0}, {0x00aa, 0xaa00}},
    { /* FORMANT O */
     {0x0001, 0xc000}, {0x0005, 0x0000}, {0x0055, 0x5500}, {0x05f5, 0x5550}, {0x1755, 0x5558}, {0x1545, 0x5158}, {0x5545, 0x5156}, {0x5545, 0x5156},
     {0x7d55, 0x557e}, {0x5554, 0x1556}, {0x5550, 0x0556}, {0x5552, 0x8556}, {0x1554, 0x1558}, {0x1555, 0x5558}, {0x0555, 0x55a0}, {0x00aa, 0xaa00}},
    { /* FORMANT O */
     {0x0000, 0x0000}, {0x0001, 0xc000}, {0x0005, 0x0000}, {0x0055, 0x5500}, {0x05f5, 0x5550}, {0x1755, 0x5558}, {0x1545, 0x5158}, {0x5545, 0x5156},
     {0x5545, 0x5156}, {0x7d55, 0x557e}, {0x5554, 0x1556}, {0x5550, 0x0556}, {0x5552, 0x8556}, {0x1554, 0x1558}, {0x0555, 0x55a0}, {0x00aa, 0xaa00}},
    { /* FORMANT U */
     {0x0001, 0xc000}, {0x0005, 0x0000}, {0x0055, 0x5500}, {0x05f5, 0x5550}, {0x1755, 0x5558}, {0x1545, 0x5158}, {0x5545, 0x5156}, {0x5545, 0x5156},
     {0x7d55, 0x557e}, {0x5555, 0x5556}, {0x5554, 0x1556}, {0x5554, 0x1556}, {0x1555, 0x5558}, {0x1555, 0x5558}, {0x0555, 0x55a0}, {0x00aa, 0xaa00}},
    { /* FORMANT U */
     {0x0000, 0x0000}, {0x0001, 0xc000}, {0x0005, 0x0000}, {0x0055, 0x5500}, {0x05f5, 0x5550}, {0x1755, 0x5558}, {0x1545, 0x5158}, {0x5545, 0x5156},
     {0x5545, 0x5156}, {0x7d55, 0x557e}, {0x5555, 0x5556}, {0x5554, 0x1556}, {0x5554, 0x1556}, {0x1555, 0x5558}, {0x0555, 0x55a0}, {0x00aa, 0xaa00}},
    { /* PLUCK */
     {0x0000, 0x0000}, {0x0155, 0x5540}, {0x05d5, 0x5560}, {0x1755, 0x5558}, {0x1551, 0x5158}, {0x1551, 0x5158}, {0x1551, 0x5158}, {0x0555, 0x5560},
     {0x0554, 0x1560}, {0x0155, 0x5580}, {0x0055, 0x5600}, {0x0015, 0x5800}, {0x0005, 0x6000}, {0x0001, 0x8000}, {0xffff, 0xffff}, {0x0000, 0x0000}},
    { /* PLUCK */
     {0x0155, 0x5540}, {0x05d5, 0x5560}, {0x1755, 0x5558}, {0x1551, 0x5158}, {0x1551, 0x5158}, {0x1551, 0x5158}, {0x0555, 0x5560}, {0x0550, 0x0580},
     {0x0150, 0x0580}, {0x0055, 0x5600}, {0x0015, 0x5800}, {0x0005, 0x6000}, {0x0001, 0x8000}, {0x003f, 0xfc00}, {0x0fc0, 0x03f0}, {0xf000, 0x000f}},
    { /* BELL */
     {0x2aaa, 0xaaa8}, {0x0800, 0x0020}, {0x0c15, 0x5430}, {0x0355, 0x55e0}, {0x0175, 0x5580}, {0x05d5, 0x5560}, {0x0745, 0x5160}, {0x0545, 0x5160},
     {0x0555, 0x5560}, {0x0551, 0x4560}, {0x0554, 0x1560}, {0x0155, 0x5680}, {0x0055, 0x5a00}, {0x000a, 0xa000}, {0x0000, 0x000f}, {0x0000, 0x003f}},
    { /* BELL */
     {0x2aaa, 0xaaa8}, {0x0800, 0x0020}, {0x0c15, 0x5430}, {0x0355, 0x55e0}, {0x0175, 0x5580}, {0x05d5, 0x5560}, {0xc745, 0x5163}, {0x0545, 0x5160},
     {0xc555, 0x5563}, {0x0550, 0x0560}, {0x0550, 0x0560}, {0x0150, 0x068f}, {0x0055, 0x583f}, {0x000a, 0xa0b0}, {0x0000, 0x0200}, {0x0000, 0x0800}},
    { /* BOWED */
     {0x000a, 0xa000}, {0x0002, 0x8000}, {0x000e, 0xa000}, {0x0002, 0x8000}, {0x0056, 0x9500}, {0x01d6, 0x9580}, {0x0156, 0x9580}, {0x0056, 0x9600},
     {0xffff, 0xffff}, {0xaaaa, 0xaaaa}, {0x0115, 0x1560}, {0x0515, 0x1558}, {0x0555, 0x5558}, {0x0554, 0x1558}, {0x0155, 0x55a0}, {0x00aa, 0xaa80}},
    { /* BOWED */
     {0x000a, 0xa000}, {0x0002, 0x8000}, {0x000a, 0xb000}, {0x0002, 0x8000}, {0x0056, 0x9500}, {0x01d6, 0x9580}, {0x0156, 0x9580}, {0x0056, 0x9600},
     {0x0156, 0x9580}, {0xffff, 0xffff}, {0xaaaa, 0xaaaa}, {0x0515, 0x1558}, {0x0555, 0x5558}, {0x0550, 0x1558}, {0x0155, 0x55a0}, {0x00aa, 0xaa80}},
    { /* BLOWN */
     {0x003c, 0x0000}, {0x0030, 0x0000}, {0x03c0, 0x0000}, {0x03c0, 0x0000}, {0x3c00, 0x0000}, {0x34f0, 0x0000}, {0x34d3, 0xc000}, {0x34d3, 0x4f00},
     {0x34d3, 0x4d3c}, {0xaaaa, 0xaaaa}, {0x7555, 0x5556}, {0x5515, 0x4556}, {0x5515, 0x4556}, {0x5555, 0x5558}, {0x1541, 0x56a8}, {0x0aaa, 0xa800}},
    { /* BLOWN */
     {0x0000, 0x00f0}, {0x0000, 0x00c0}, {0x0000, 0x0f00}, {0x0000, 0x0f00}, {0x3c00, 0x0000}, {0x34f0, 0x0000}, {0x34d3, 0xc000}, {0x34d3, 0x4f00},
     {0x34d3, 0x4d3c}, {0xaaaa, 0xaaaa}, {0x7555, 0x5556}, {0x5515, 0x4556}, {0x5515, 0x4556}, {0x5541, 0x5558}, {0x1541, 0x56a8}, {0x0aaa, 0xa800}},
};
static const uint16_t ICON_COL[E_COUNT][3] = {
    {RGB(60, 188, 252), RGB(0, 88, 248), RGB(252, 252, 252)}, /* WAVE */
    {RGB(248, 120, 200), RGB(168, 0, 96), RGB(252, 252, 252)}, /* SUPER */
    {RGB(252, 160, 68), RGB(172, 80, 0), RGB(252, 252, 252)}, /* VA */
    {RGB(88, 216, 84), RGB(0, 120, 0), RGB(252, 252, 252)}, /* FM */
    {RGB(152, 120, 248), RGB(88, 40, 200), RGB(216, 184, 248)}, /* ADD */
    {RGB(248, 216, 40), RGB(172, 124, 0), RGB(252, 252, 252)}, /* CHIP */
    {RGB(0, 232, 216), RGB(0, 112, 112), RGB(252, 252, 252)}, /* CHIPARP */
    {RGB(248, 88, 60), RGB(168, 16, 0), RGB(252, 200, 176)}, /* FORMANT */
    {RGB(224, 152, 72), RGB(136, 72, 16), RGB(252, 228, 160)}, /* PLUCK */
    {RGB(248, 200, 72), RGB(160, 96, 0), RGB(252, 252, 220)}, /* BELL */
    {RGB(232, 72, 104), RGB(136, 8, 40), RGB(252, 220, 200)}, /* BOWED */
    {RGB(112, 152, 252), RGB(40, 64, 184), RGB(252, 252, 252)}, /* BLOWN */
};
#define ICON_X 88
#define ICON_Y 67
#define ICON_REST_MS 700u  /* silent for this long: the icon again (the gaps between notes keep the scope) */
#define ICON_KNOB_MS 1500u /* the scope stays this long after TIMBRE or COLOR turned */
static uint8_t icon_on = 1, icon_heard, icon_knob; /* the icon shows; a note sounded, a knob turned, not long ago */
static uint32_t icon_heard_at, icon_knob_at;
static int icon_shown; /* the picture on the screen */

static int icon_now(void) { /* the picture for now */
  uint32_t t = millis();
  if (patch.engine == E_CHIPARP) { /* up the steps and down again */
    static const uint8_t WALK[4] = {0, 1, 2, 1};
    return 12 + WALK[t / 220u & 3u];
  }
  int step = (int)(t / 400u & 1u);
  if (patch.engine >= E_PLUCK) {
    return 25 + (patch.engine - E_PLUCK) * 2 + step;
  }
  return patch.engine == E_FORMANT ? 15 + (eff_a * 4 + 63) / 127 * 2 + step : patch.engine * 2 + step; /* the mouth: the vowel */
}

static uint32_t icon_row(int pic, int y) { return (uint32_t)ICON[pic][y][0] << 16 | ICON[pic][y][1]; }

static void draw_icon_dots(int pic, int all) { /* the dots that change, or all of them */
  for (int y = 0; y < 16; y++) {
    uint32_t now = icon_row(pic, y), was = all ? 0 : icon_row(icon_shown, y);
    for (int x = 0; x < 16 && now != was; x++) {
      int s = 30 - 2 * x, c = (int)(now >> s & 3u);
      if (c != (int)(was >> s & 3u)) {
        rect(ICON_X + 4 * x, ICON_Y + 4 * y, 4, 4, c ? ICON_COL[patch.engine][c - 1] : BLACK);
      }
    }
  }
  icon_shown = pic;
}

static void draw_icon_bars(void) {
  mod_bar(12, patch.p[PG_MAIN][0], eff_a, ECOLOR[patch.engine]);
  mod_bar(124, patch.p[PG_MAIN][1], eff_b, ECOLOR[patch.engine]);
  scope_a = eff_a, scope_b = eff_b;
}

static void draw_scope(void) {
  if (!icon_on) {
    draw_scope_ab(eff_a, eff_b);
    return;
  }
  rect(0, 64, SCREEN_W, 82, BLACK);
  frame(8, 64, 224, 82, GRID);
  draw_icon_dots(icon_now(), 1);
  draw_icon_bars();
}

static void icon_update(void) { /* loop(): the icon or the scope */
  uint32_t t = millis();
  if (!env_idle) {
    icon_heard = 1, icon_heard_at = t;
  } else if (icon_heard && t - icon_heard_at > ICON_REST_MS) {
    icon_heard = 0;
  }
  if (icon_knob && t - icon_knob_at > ICON_KNOB_MS) {
    icon_knob = 0;
  }
  int on = !icon_heard && (!icon_knob || is_phys(patch.engine)); /* (these have no cycle to show at rest) */
  if (on != icon_on) {
    icon_on = (uint8_t)on;
    want_scope |= page == PG_MAIN || page == PG_GLO || page == PG_ARP;
  }
}

static void draw_tabs(void) {
  rect(0, 150, SCREEN_W, 22, BLACK);
  for (int t = 0; t < TABS; t++) {
    int p = TAB_PAGE[t], two = p == PG_MAIN || p == PG_ENV || p == PG_SEQ; /* two pages behind the button: two dots */
    int second = (p == PG_LFO && is_lfo(page) && page != p) || (p == PG_GLO && (page == PG_OUT || page == PG_TMPO)) || (p == PG_MAIN && page == PG_FILT) ||
                 (p == PG_SEQ && page == PG_SEQ2) || (p == PG_ENV && page == PG_FENV),
        on = p == page || second;
    const char *name = on ? PGNAME[page] : p == PG_LFO ? "LFO" : PGNAME[p]; /* (the page's own name while it is on) */
    int x = 1 + t * 34, w = text_width(name, FONT_SMALL);
    uint16_t c = on ? ECOLOR[patch.engine] : DIM;
    text(x + (34 - w) / 2, 152, name, c, FONT_SMALL);
    if (p == PG_LFO) { /* four pages: LFO1 SHP1 LFO2 SHP2 */
      static const uint8_t AT[4] = {PG_LFO, PG_SHP1, PG_LFOB, PG_SHPB};
      for (int i = 0; i < 4; i++) {
        rect(x + 3 + i * 7 + (i > 1) * 3, 168, 4, 4, page == AT[i] ? c : GRID2);
      }
    } else if (p == PG_GLO) { /* three: GLO SYS TMPO */
      static const uint8_t AT[3] = {PG_GLO, PG_OUT, PG_TMPO};
      for (int i = 0; i < 3; i++) {
        rect(x + 8 + i * 7, 168, 4, 4, page == AT[i] ? c : GRID2);
      }
    } else if (two) {
      rect(x + 11, 168, 4, 4, on && !second ? c : GRID2);
      rect(x + 19, 168, 4, 4, second ? c : GRID2);
    } else if (on) {
      rect(x + 4, 169, 26, 2, c);
    }
  }
}

/* ---- the LFOs' pages */
static uint32_t lfo_drawn_w = 0xFFFFFFFFu;
static int lfo_drawn_shape = -1;

/* the LFO over the last 2 s, the newest at the right: a faster RATE puts more cycles in. On the LFO page the
 * swing DEPTH gives its DEST in colour, the LFO's full swing (what the matrix gets) dim behind; SHP: full */
static const char *dname(int d);
static int lfo_route(int i) { /* the first route from an LFO, its page's own: -1 none */
  for (int r = 0; r < ROUTES; r++) {
    if (patch.mtx[r][0] == (i ? S_LFO2 : S_LFO)) {
      return r;
    }
  }
  return -1;
}

static void draw_lfo(void) {
  uint16_t col = ECOLOR[patch.engine], dim = RGB(60, 60, 60);
  int which = lfo_of(page), own = page == PG_LFO || page == PG_LFOB;
  const uint8_t *set = lfo_set(&patch, which);
  int own_r = lfo_route(which), depth = !own ? 127 : own_r < 0 ? 0 : amt(patch.mtx[own_r]), shape = lfo_shape(lfo_shp(&patch, which)[0]);
  uint32_t w = lfo_hist_w;
  /* the text on top (66..81), the LFO under it: its middle at 112, +-28 */
  int prev = 112, prev_full = 112;
  rect(0, 64, SCREEN_W, 82, BLACK);
  frame(8, 64, 224, 82, GRID);
  line(9, 112, 230, 112, GRID);
  for (int t = 1; t < 4; t++) { /* half seconds */
    for (int y = 84; y < 144; y += 6) {
      pixel(9 + t * 55, y, GRID);
    }
  }
  for (int x = 0; x < LFO_HIST; x++) {
    uint32_t i = (w + (uint32_t)x) % LFO_HIST;
    int32_t lo = lfo_hist_lo[which][i], hi = lfo_hist_hi[which][i];
    if (lo > hi) { /* (not written yet) */
      lo = hi = 0;
    }
    /* a column from the lowest to the highest value (and on from the last column: no gaps) */
    int ylo = 112 - lo * 28 / 32768, yhi = 112 - hi * 28 / 32768;
    int ylo_d = 112 - lo * depth / 127 * 28 / 32768, yhi_d = 112 - hi * depth / 127 * 28 / 32768;
    if (depth < 0) { /* upside down */
      int t = ylo_d;
      ylo_d = yhi_d, yhi_d = t;
    }
    if (depth < 127) {
      int a = yhi < prev_full ? yhi : prev_full, b = ylo > prev_full ? ylo : prev_full;
      rect(9 + x, a, 1, b - a + 1, dim);
    }
    int a = yhi_d < prev ? yhi_d : prev, b = ylo_d > prev ? ylo_d : prev;
    rect(9 + x, x ? a : yhi_d, 1, (x ? b - a : ylo_d - yhi_d) + 1, col);
    prev = (ylo_d + yhi_d) / 2, prev_full = (ylo + yhi) / 2;
  }
  int at = 56; /* after which LFO it is */
  rect(8, 64, 42, 17, col);
  text(12, 66, which ? "LFO2" : "LFO1", BLACK, FONT_SMALL);
  if (own) { /* its rate in Hz and where it goes */
    char s[32], n[12];
    uint32_t mhz = (uint32_t)(((uint64_t)(note_inc(set[0]) >> 8) * 44100000u) >> 32);
    format_int(s, (int32_t)(mhz / 1000));
    cat(s, ".");
    format_int(n, (int32_t)(mhz % 1000 / 10 + 100));
    cat(s, n + 1); /* two decimals */
    cat(s, "Hz");
    if (own_r >= 0) {
      int d = patch.mtx[own_r][1] % D_COUNT;
      cat(s, d == D_FX1 || d == D_FX2 ? " > FX " : " > ");
      cat(s, dname(d));
    }
    text(at, 67, s, DIM, FONT_SMALL);
    at += text_width(s, FONT_SMALL);
  } else { /* the shape's name */
    text(at, 67, LNAME[shape], DIM, FONT_SMALL);
  }
  if (at < 184) { /* the width of the time axis */
    text(228 - text_width("2 SEC", FONT_SMALL), 66, "2 SEC", DIM, FONT_SMALL);
  }
  lfo_drawn_w = w;
  lfo_drawn_shape = shape;
}

/* ---- the ENV page: the ADSR's shape from its knobs, and the lead voice's level now (a line and a meter) */
static int32_t env_drawn = -1;

static void env_curve(int x0, int w, int y0, int y1, uint16_t col) { /* from y0 toward y1, falling off like the
                                                                       * envelope (e^-3t) */
  static const uint8_t E[9] = {255, 176, 121, 83, 57, 39, 27, 18, 13};
  int prev = y0;
  for (int i = 1; i <= w; i++) {
    int t = i * 8 * 16 / w, a = t >> 4, f = t & 15;
    int e = a >= 8 ? E[8] : E[a] + ((E[a + 1] - E[a]) * f >> 4);
    int y = y1 + (y0 - y1) * (e - 13) / 242;
    line(x0 + i - 1, prev, x0 + i, y, col);
    prev = y;
  }
}

static void draw_env(void) { /* and FENV's page: the filter's, whose it is written over it */
  int filt = page == PG_FENV;
  const uint8_t *e = filt && patch.fown ? patch.fenv : patch.p[PG_ENV];
  uint16_t col = filt && !patch.fown ? DIM : ECOLOR[patch.engine];
  int x = 14, top = filt ? 86 : 70, bot = 140, h = bot - top;
  int wa = 4 + e[0] * 44 / 127, wd = 4 + e[1] * 44 / 127, ws = 36, wr = 4 + e[3] * 44 / 127;
  int sy = bot - e[2] * h / 127;
  int32_t lv = filt ? fenv_now : env_now;
  rect(0, 64, SCREEN_W, 82, BLACK);
  frame(8, 64, 224, 82, GRID);
  if (filt) { /* and how far it moves CUTOFF (LFO's and FILT's knob) */
    char n[16] = "ENV>F ";
    format_int(n + 6, patch.p[PG_LFO][3]);
    text(12, 66, patch.fown ? "FILTER ENV" : "SAME AS ENV", patch.fown ? col : DIM, FONT_SMALL);
    text(228 - text_width(n, FONT_SMALL), 66, n, DIM, FONT_SMALL);
  }
  line(x, bot, x + wa, top, col); /* attack */
  env_curve(x + wa, wd, top, sy, col); /* decay */
  line(x + wa + wd, sy, x + wa + wd + ws, sy, col); /* sustain */
  env_curve(x + wa + wd + ws, wr, sy, bot, col); /* release */
  for (int k = 1; k < 4; k++) { /* where each stage starts */
    int gx = x + (k > 0 ? wa : 0) + (k > 1 ? wd : 0) + (k > 2 ? ws : 0);
    for (int y = top; y < bot; y += 4) {
      pixel(gx, y, GRID);
    }
  }
  int ly = bot - (int)(lv * h / 32768);
  if (lv > 0) {
    for (int gx = 10; gx < 214; gx += 3) { /* the level now */
      pixel(gx, ly, WHITE);
    }
  }
  frame(218, top, 10, h + 1, GRID); /* the meter */
  rect(219, ly, 8, bot - ly, lv > 0 ? WHITE : BLACK);
  env_drawn = lv;
}

/* ---- the sequencer page: 16 steps where the scope is, two rows of 8 */

static void note_name(char *s, int note) {
  s[0] = 0;
  cat(s, NOTE_S[note % 12]);
  char o[12];
  format_int(o, note / 12 - 1);
  cat(s, o);
}

static void draw_step(int i) {
  int p = pat_now, x = 4 + (i & 7) * 29, y = 66 + (i >> 3) * 40, len = seq_len(store.patlen[p]);
  int now = seq_pos == i, playing = now && !seq_skip, in = i < len, note = pat_note(p, pat_at(p, i));
  uint16_t col = ECOLOR[patch.engine];
  char s[8];
  rect(x, y, 28, 38, playing ? col : BLACK);
  frame(x, y, 28, 38, rec_on && rec_pos == i ? RGB(255, 60, 60) : now ? col : in ? DIM : GRID); /* (left out by CHANCE: only the frame) */
  format_int(s, i + 1);
  text(x + 2, y + 2, s, playing ? BLACK : GRID, FONT_SMALL);
  if (playing && seq_play) { /* as it sounds: an octave off, struck so often */
    note = note ? clamp(note + 12 * seq_oct, 0, 127) : 0;
    for (int j = 0; seq_rat > 1 && j < seq_rat; j++) {
      rect(x + (seq_rat > 2 ? 4 : 7) + j * 7, y + 33, 5, 2, BLACK);
    }
  }
  if (note) {
    note_name(s, note);
  } else {
    s[0] = '-', s[1] = 0;
  }
  text(x + (28 - text_width(s, FONT_SMALL)) / 2, y + 19, s, playing ? BLACK : in && !now ? WHITE : in ? DIM : GRID, FONT_SMALL);
}

static void draw_seq(void) {
  rect(0, 64, SCREEN_W, 82, BLACK);
  for (int i = 0; i < STEPS; i++) {
    draw_step(i);
  }
}

/* ---- the matrix page: the eight routes where the scope is, the chosen one lit */
static uint8_t route; /* the row KNOB1 picked, 0.. */

static const char *dname(int d) { /* (the effect's two knobs: what it calls them) */
  return d < 2 ? ELABEL[patch.engine][d] : d == D_FX1 || d == D_FX2 ? FLABEL[fx_type(patch.fx[0])][d - D_FX1 + 1] : DNAME[d];
}

static void amount_str(char *v, int a) { /* +n, -n or 0 */
  if (a > 0) {
    v[0] = '+';
    format_int(v + 1, a);
  } else {
    format_int(v, a);
  }
}

static void draw_matrix(void) { /* (from under the name: the header leaves its second line out) */
  rect(0, 40, SCREEN_W, 106, BLACK);
  for (int r = 0; r < ROUTES; r++) {
    const uint8_t *m = patch.mtx[r];
    int y = 41 + r * 13, src = m[0] % S_COUNT, d = m[1] % D_COUNT, a = amt(m);
    uint16_t c = r == route ? ECOLOR[patch.engine] : src != S_OFF && a ? WHITE : src != S_OFF ? DIM : GRID2;
    char v[12], num[2] = {(char)('1' + r), 0};
    if (r == route) {
      rect(2, y, 236, 13, (uint16_t)((c >> 2) & 0x39E7));
    }
    text(8, y - 2, num, c, FONT_SMALL);
    text(28, y - 2, SNAME[src], c, FONT_SMALL);
    if (src == S_OFF && r != route) { /* (free: no more than that) */
      continue;
    }
    text(84, y - 2, ">", DIM, FONT_SMALL);
    int fxd = d == D_FX1 || d == D_FX2;
    if (fxd) {
      text(100, y - 2, "FX", c, FONT_SMALL);
    }
    text(fxd ? 124 : 100, y - 2, dname(d), c, FONT_SMALL);
    amount_str(v, a);
    text(230 - text_width(v, FONT_SMALL), y - 2, v, c, FONT_SMALL);
  }
}

/* the value a knob edits: the sound's pages in the patch, ARP and SEQ in the store (apart from the presets) */
static uint8_t *knob_val(int pg, int k) {
  if (pg == PG_SEQ && k == 1) {
    return &store.patlen[pat_now]; /* LENGTH: the pattern's own */
  }
  if (pg == PG_OUT) { /* OUTPUT: 0 LINE, 1 MOD; SYNC; the other two do nothing */
    return k == 0 ? &store.outmode : k == 1 ? &store.seq[3] : 0;
  }
  if (pg == PG_LFOB) { /* RATE DEPTH DEST, and SHAPE as on SHP2 */
    return k == 3 ? &patch.lf2[1][0] : &patch.lf2[0][k];
  }
  if (pg == PG_SHPB) {
    return &patch.lf2[1][k];
  }
  if (pg == PG_FX) {
    return k && !fx_type(patch.fx[0]) ? 0 : &patch.fx[k]; /* OFF: only TYPE */
  }
  if (pg == PG_FILT) { /* CUTOFF and RESO where HOME has them */
    return k == 0 ? &patch.ftype : k == 1 ? &patch.p[PG_LFO][3] : &patch.p[PG_MAIN][k];
  }
  if (pg == PG_FENV) { /* the filter's envelope: ENV's until it has its own */
    return patch.fown ? &patch.fenv[k] : &patch.p[PG_ENV][k];
  }
  return pg == PG_ARP ? &store.arp[k] : pg == PG_SEQ ? &store.seq[k] : &patch.p[pg][k];
}

static uint16_t knob_col = WHITE;
static void knob_text(int k, const char *label, const char *s, int font) {
  int x = k * 60;
  rect(x, 178, 60, 54, BLACK);
  text(x + (60 - text_width(label, FONT_SMALL)) / 2, 180, label, DIM, FONT_SMALL);
  text(x + (60 - text_width(s, font)) / 2, font == FONT_BIG ? 198 : 206, s, knob_col, font);
}

#define COL_GO RGB(110, 220, 120) /* the tempo while it wanders */
static void knob_bpm(int k) { /* the TEMPO, as it is now */
  char v[8];
  format_int(v, bpm_now());
  knob_col = range_goes() ? COL_GO : WHITE;
  knob_text(k, SL[0], v, FONT_BIG);
  knob_col = WHITE;
}

/* the ARP page with SEL held: KNOB2 is the TEMPO (the one of the SEQ page, for both) */
static uint8_t arp_tempo;

static void draw_arp_rate(int val) { /* KNOB2: RATE and under it the tempo; SEL held: TEMPO */
  int ext = store.seq[3] >= 64;
  char v[12] = "EXT";
  if (!ext) {
    format_int(v, bpm_now());
  }
  if (arp_tempo) {
    if (ext) {
      knob_text(1, SL[0], v, FONT_SMALL);
    } else {
      knob_bpm(1);
    }
    return;
  }
  cat(v, ext ? " BPM" : "BPM");
  rect(60, 178, 60, 54, BLACK);
  text(60 + (60 - text_width(AL[1], FONT_SMALL)) / 2, 180, AL[1], DIM, FONT_SMALL);
  text(60 + (60 - text_width(RATE_S[arp_rate(val)], FONT_SMALL)) / 2, 197, RATE_S[arp_rate(val)], WHITE, FONT_SMALL);
  text(60 + (60 - text_width(v, FONT_SMALL)) / 2, 215, v, range_goes() ? RGB(50, 130, 60) : DIM, FONT_SMALL);
}

static void hz_str(char *s, uint32_t v, uint32_t one) { /* v / one, one 10 or 100: with its decimals */
  char n[12];
  format_int(s, (int32_t)(v / one));
  cat(s, ".");
  format_int(n, (int32_t)(v % one + one));
  cat(s, n + 1);
}

static void draw_knob(int k) {
  char v[12];
  if (save_dlg || keymap_on) {
    return;
  }
  if (page == PG_MTX) { /* ROUTE SOURCE DEST AMOUNT, for the chosen route */
    static const char *const ML[4] = {"ROUTE", "SOURCE", "DEST", "AMOUNT"};
    const uint8_t *m = patch.mtx[route];
    if (k == 1 || k == 2) {
      knob_text(k, ML[k], k == 1 ? SNAME[m[0] % S_COUNT] : dname(m[1] % D_COUNT), FONT_SMALL);
      return;
    }
    if (k == 0) {
      format_int(v, route + 1);
    } else {
      amount_str(v, amt(m));
    }
    knob_text(k, ML[k], v, k && (amt(m) >= 100 || amt(m) <= -100) ? FONT_SMALL : FONT_BIG);
    return;
  }
  if (page == PG_TMPO) {
    static const char *const TL[4] = {"LOW", "HIGH", "BY", "EVERY"};
    format_int(v, k ? range_hi() : range_lo());
    knob_text(k, TL[k], k < 2 ? v : k == 2 ? TBNAME[range_by()] : AENAME[range_every()], k < 2 ? FONT_BIG : FONT_SMALL);
    return;
  }
  if (page == PG_SEQ2) { /* CHANCE ROTATE RATCHET OCTAVE */
    static const char *const OL[4] = {"CHANCE", "ROTATE", "RATCHET", "OCTAVE"};
    int n = k == 0 ? pat_chance(pat_now) : k == 1 ? pat_rot(pat_now) : store.orn[pat_now][k - 2];
    format_int(v, n);
    cat(v, k == 1 ? "" : "%");
    knob_text(k, OL[k], v, n < 100 ? FONT_BIG : FONT_SMALL);
    return;
  }
  if ((page == PG_LFO || page == PG_LFOB) && (k == 1 || k == 2)) { /* DEPTH DEST: this LFO's first route's */
    int r = lfo_route(lfo_of(page)), a = r < 0 ? 0 : amt(patch.mtx[r]);
    if (k == 2) {
      knob_text(k, PLABEL[PG_LFO][k], r < 0 ? "-" : dname(patch.mtx[r][1] % D_COUNT), FONT_SMALL);
    } else {
      format_int(v, a);
      knob_text(k, PLABEL[PG_LFO][k], v, a <= -100 ? FONT_SMALL : FONT_BIG);
    }
    return;
  }
  const uint8_t *kv = knob_val(page, k);
  if (!kv) {
    knob_text(k, page == PG_FX ? FLABEL[0][k] : "", page == PG_FX ? "-" : "", FONT_SMALL);
    return;
  }
  int val = *kv;
  if (page == PG_OUT) {
    knob_text(k, k ? "SYNC" : "OUTPUT", k ? (val >= 64 ? "EXT" : "INT") : val ? "MOD" : "LINE", FONT_SMALL);
    return;
  }
  if (page == PG_FX) { /* TYPE TIME FEEDBACK MIX (REVERB: PREDLY DECAY; SHIMMER: OCTAVE DECAY) */
    int ty = fx_type(patch.fx[0]);
    if (k == 0) {
      knob_text(k, FLABEL[ty][k], FNAME[ty], FONT_SMALL);
    } else if (k == 1 && ty == F_PAN) {
      knob_text(k, FLABEL[ty][k], PR_S[pan_rate(val)], FONT_SMALL);
    } else if (k == 1 && (ty == F_DELAY || ty == F_TAPE)) {
      knob_text(k, FLABEL[ty][k], DT_S[fx_dtime(val)], FONT_SMALL);
    } else if (k == 1 && ty == F_CRUSH) {
      format_int(v, fx_bits(val));
      knob_text(k, FLABEL[ty][k], v, FONT_BIG);
    } else if (k == 1 && fx_light(ty)) { /* the LFO's, in Hz */
      hz_str(v, (uint32_t)(((uint64_t)fx_rate(val) * 4410000u) >> 32), 100);
      cat(v, "Hz");
      knob_text(k, FLABEL[ty][k], v, FONT_SMALL);
    } else if (k == 2 && ty == F_CRUSH) { /* in kHz */
      hz_str(v, (cr_rate(val) * 441u) >> 16, 10);
      cat(v, "kHz");
      knob_text(k, FLABEL[ty][k], v, FONT_SMALL);
    } else {
      format_int(v, val);
      knob_text(k, FLABEL[ty][k], v, FONT_BIG);
    }
    return;
  }
  if (page == PG_FENV) { /* as ENV's */
    format_int(v, val);
    knob_text(k, PLABEL[PG_ENV][k], v, FONT_BIG);
    return;
  }
  if (page == PG_FILT) { /* TYPE ENV>F CUTOFF RESO */
    if (k == 0) {
      knob_text(k, "TYPE", FTNAME[val], FONT_SMALL);
    } else {
      format_int(v, val);
      knob_text(k, k == 1 ? PLABEL[PG_LFO][3] : PLABEL[PG_MAIN][k], v, FONT_BIG);
    }
    return;
  }
  if (page == PG_ARP) { /* MODE RATE OCTAVE GATE */
    if (k == 0) {
      knob_text(k, AL[k], ANAME[arp_mode(val)], FONT_SMALL);
    } else if (k == 1) {
      draw_arp_rate(val);
    } else {
      format_int(v, k == 2 ? arp_oct(val) : gate_q8(val) * 100 / 256);
      knob_text(k, AL[k], v, FONT_BIG);
    }
    return;
  }
  if (page == PG_SEQ) { /* TEMPO LENGTH GATE DIR */
    int ext = store.seq[3] >= 64;
    if (k == 3) {
      knob_text(k, SL[k], WNAME[pat_dir(pat_now)], FONT_SMALL);
    } else if (k == 0 && ext) {
      knob_text(k, SL[k], "EXT", FONT_SMALL); /* the tempo comes in */
    } else if (k == 0) {
      knob_bpm(k);
    } else {
      format_int(v, k == 1 ? seq_len(val) : gate_q8(val) * 100 / 256);
      knob_text(k, SL[k], v, FONT_BIG);
    }
    return;
  }
  const char *label = page == PG_MAIN && k < 2 ? ELABEL[patch.engine][k] :
                      page == PG_LFOB ? PLABEL[k == 3 ? PG_SHP1 : PG_LFO][k == 3 ? 0 : k] : PLABEL[page == PG_SHPB ? PG_SHP1 : page][k];
  if (page == PG_LFOB && k == 3) {
    knob_text(k, label, LNAME[lfo_shape(val)], FONT_SMALL);
    return;
  }
  if (page == PG_SHP1 || page == PG_SHPB) { /* SHAPE KEYSYNC PHASE FADE */
    if (k == 0) {
      knob_text(k, label, LNAME[lfo_shape(val)], FONT_SMALL);
    } else if (k == 1) {
      knob_text(k, label, val >= 64 ? "KEY" : "FREE", FONT_SMALL);
    } else if (k == 3 && !val) {
      knob_text(k, label, "OFF", FONT_SMALL);
    } else {
      format_int(v, k == 2 ? val * 360 / 128 : val); /* PHASE in degrees */
      knob_text(k, label, v, FONT_BIG);
    }
    return;
  }
  if (page == PG_MAIN && k < 2 && is_chip(patch.engine)) { /* WAVE: its name; COLOR: what it does for that wave */
    int m = chip_mode(patch.p[PG_MAIN][0]);
    if (k == 0) {
      knob_text(k, "WAVE", CNAME[m], FONT_SMALL);
    } else {
      format_int(v, val);
      knob_text(k, CCOLOR[m], v, FONT_BIG);
    }
    return;
  }
  if (page == PG_MAIN && k == 1 && patch.engine == E_FM) {
    knob_text(k, label, RATIO_S[val * RATIO_N >> 7], FONT_BIG);
    return;
  }
  format_int(v, page == PG_GLO && k == 0 ? val >> 5 : val);
  knob_text(k, label, v, FONT_BIG);
}

/* the warning over the middle: unsaved changes and a turn of PRESETS (the font has ASCII only) */
#define WARN_MS 3000u
#define FX_TAP_MS 300u /* FX held longer: the keys' map, no page */
static uint8_t warn_on;
static uint32_t warn_at;

static void draw_warn(void) {
  uint16_t red = RGB(255, 70, 60);
  rect(0, 64, SCREEN_W, 82, BLACK);
  frame(8, 66, 224, 78, red);
  frame(9, 67, 222, 76, red);
  centered(72, "SAVE?", red, FONT_BIG);
  centered(108, "SAVE: SAVE IT FIRST", WHITE, FONT_SMALL);
  centered(124, "TURN AGAIN: DISCARD", WHITE, FONT_SMALL);
}

/* ---- the dialogs: SAVE asks where to (PRESETS picks the slot); with SEL held (SHIFT), SAVE loads the factory
 * sound, PRESETS on the SEQ page copies the pattern (PRESETS picks where to), REC empties it. Each answered YES
 * (SAVE) or NO (SEL); 15 s with nothing is NO */
#define SAVE_DLG_MS 15000u
#define TOAST_MS 1200u
static uint8_t saved_to; /* where the save on its way goes */
static uint8_t save_to, toast_on, toast_bad; /* save_to: the slot (SAVE) or the pattern (COPY) */
static uint32_t save_dlg_at, toast_at;
static char toast_s[28];

static int overlay(void) { return warn_on || save_dlg || toast_on || keymap_on; } /* something over the middle */

static void draw_save_dlg(void) {
  uint16_t col = save_dlg == DLG_SAVE || save_dlg == DLG_COPY ? RGB(255, 200, 80) : RGB(255, 70, 60);
  char s[40] = "", n[12];
  rect(0, 64, SCREEN_W, 82, BLACK);
  frame(8, 66, 224, 78, col);
  frame(9, 67, 222, 76, col);
  const char *title = "", *more = "";
  switch (save_dlg) {
    case DLG_SAVE: { /* where to; what is there now, to be overwritten */
      const patch_t *t = &store.patches[save_to];
      title = "SAVE TO PRESET", more = "PRESETS: ANOTHER SLOT";
      s[0] = 'P';
      format_int(s + 1, save_to + 1);
      centered(88, s, col, FONT_BIG);
      s[0] = 0;
      if (save_to == store.slot) {
        cat(s, "THIS PRESET");
      } else {
        cat(s, "NOW: ");
        cat(s, ENAME[t->engine % E_COUNT]);
        cat(s, " ");
        cat(s, CHORDS[t->chord % CHORD_COUNT].name);
      }
      break;
    }
    case DLG_FACTORY:
      title = "LOAD THE FACTORY SOUND";
      s[0] = 'P';
      format_int(s + 1, store.slot + 1);
      centered(88, s, col, FONT_BIG);
      s[0] = 0;
      cat(s, modified ? "YOUR EDITS ARE LOST" : "(SAVE IT TO KEEP IT)");
      break;
    case DLG_COPY: { /* the pattern to the one PRESETS picks; what is there now */
      int used = 0;
      for (int i = 0; i < STEPS; i++) {
        used += pat_note(save_to, i) != 0;
      }
      title = "COPY PATTERN", more = "PRESETS: ANOTHER PATTERN";
      cat(s, "PAT");
      format_int(n, pat_now + 1);
      cat(s, n);
      cat(s, " TO ");
      format_int(n, save_to + 1);
      cat(s, n);
      centered(88, s, col, FONT_BIG);
      s[0] = 0;
      if (save_to == pat_now) {
        cat(s, "THE SAME PATTERN");
      } else if (!used) {
        cat(s, "NOW: EMPTY");
      } else {
        cat(s, "NOW: ");
        format_int(n, used);
        cat(s, n);
        cat(s, " NOTES (OVERWRITTEN)");
      }
      break;
    }
    case DLG_CLEAR:
      title = "EMPTY PATTERN";
      cat(s, "PAT");
      format_int(n, pat_now + 1);
      cat(s, n);
      centered(88, s, col, FONT_BIG);
      s[0] = 0;
      cat(s, "EVERY STEP A REST");
      break;
    default:
      break;
  }
  centered(70, title, WHITE, FONT_SMALL);
  centered(124, s, DIM, FONT_SMALL);
  /* the answers, where the knobs are */
  rect(0, 178, SCREEN_W, 54, BLACK);
  centered(182, "YES: SAVE    NO: SEL", WHITE, FONT_SMALL);
  centered(204, more, DIM, FONT_SMALL);
}

static void toast(const char *a, int num) { /* a word for a moment: "SAVED TO P3" */
  char n[12];
  toast_s[0] = 0;
  cat(toast_s, a);
  if (num) {
    format_int(n, num);
    cat(toast_s, n);
  }
  toast_on = 1, toast_bad = 0, toast_at = millis();
}

static void draw_toast(void) {
  uint16_t col = toast_bad ? RGB(255, 70, 60) : RGB(130, 255, 140);
  rect(0, 64, SCREEN_W, 82, BLACK);
  frame(8, 66, 224, 78, col);
  centered(96, toast_s, col, FONT_SMALL);
}


/* ---- GLO's second page: the output level */
#if LOAD_METER
static void draw_load(void) {
  char t[32] = "LOAD ", n[12];
  format_int(n, (int32_t)(load_now * 100u / 5805u));
  cat(t, n);
  cat(t, "%  MAX ");
  format_int(n, (int32_t)(load_max * 100u / 5805u));
  cat(t, n);
  cat(t, "%");
  rect(0, 128, SCREEN_W, 18, BLACK);
  centered(129, t, load_max > 5000u ? RGB(255, 80, 60) : DIM, FONT_SMALL);
}
#endif
/* TEMPO RANGE: the tempo now, where it is in 40..240, and at the last seven bars' beats */
static uint32_t range_drawn;
static int range_y(int bpm100) {
  int lo = range_lo() * 100, hi = range_hi() * 100;
  return 141 - (clamp(bpm100, lo, hi) - lo) * 40 / (hi - lo + (hi == lo));
}
static void draw_range_now(void) {
  int go = range_goes(), lo = range_lo(), hi = range_hi(), now = bpm_now();
  char s[8] = "EXT";
  if (store.seq[3] < 64) {
    format_int(s, now);
  }
  rect(0, 64, SCREEN_W, 30, BLACK);
  text(8, 62, s, go ? COL_GO : WHITE, FONT_BIG);
  text(64, 70, store.seq[3] < 64 ? "BPM" : "SYNC IN SYS", DIM, FONT_SMALL);
  if (store.seq[3] < 64) {
    rect(100, 74, 132, 8, GRID);
    rect(100 + (lo - 40) * 131 / 200, 74, (hi - lo) * 131 / 200 + 1, 8, go ? RGB(50, 130, 60) : DIM);
    rect(99 + (now - 40) * 131 / 200, 71, 2, 14, WHITE);
  }
}
static void draw_range(void) {
  uint32_t w = range_drawn = tp_w;
  draw_range_now();
  rect(0, 94, SCREEN_W, 52, BLACK);
  frame(8, 96, 224, 50, GRID);
  for (int x = 10; x < 230; x += 6) { /* TEMPO */
    rect(x, range_y(seq_bpm(store.seq[0]) * 100), 2, 1, GRID2);
  }
  for (int i = (int)(w < THIST ? w : THIST) - 1, px = 0, py = 0; range_goes() && i >= 0; i--) {
    int x = 229 - i * 219 / (THIST - 1), y = range_y(tp_hist[(w - 1 - (uint32_t)i) % THIST]);
    if (px) {
      line(px, py, x, y, COL_GO);
      line(px, py + 1, x, y + 1, COL_GO);
    }
    px = x, py = y;
  }
}

static void draw_out(void) {
  static const char *const N[2] = {"LINE", "MOD"}, *const M[2] = {"AUDIO GEAR", "+12dB RACK"};
  rect(0, 64, SCREEN_W, 82, BLACK);
  for (int i = 0; i < 2; i++) {
    int x = 8 + i * 114, on = store.outmode == i;
    uint16_t c = !on ? GRID2 : i ? RGB(255, 80, 60) : WHITE;
    frame(x, 66, 110, 58, c);
    text(x + (110 - text_width(N[i], FONT_BIG)) / 2, 70, N[i], c, FONT_BIG);
    text(x + (110 - text_width(M[i], FONT_SMALL)) / 2, 104, M[i], on ? WHITE : GRID2, FONT_SMALL);
  }
#if LOAD_METER
  draw_load();
#endif
}

/* ---- the effect's page: all of them, the one on lit; under them what it does. DELAY's repeats (TAPE's darken), the tail's fall
 * (SHIMMER: and the octave over it), CRUSH's stairs over the wave, PHASER's and FLANGER's notches, CHORUS's two copies
 * wandering, PAN's way over a bar */
#define FXY 142 /* the ground */
#define FXH 38
static void draw_fx(void) {
  /* four all-passes' turn, 4 octaves under their middle to 4 over it, half an octave a step; 256 a full turn */
  static const uint16_t TURN[17] = {20, 29, 41, 57, 80, 111, 151, 201, 256, 311, 361, 401, 432, 455, 471, 483, 492};
  int ty = fx_type(patch.fx[0]), h = 4 + patch.fx[3] * (FXH - 4) / 127, a = patch.fx[1], b = patch.fx[2], mix = patch.fx[3];
  rect(0, 64, SCREEN_W, 82, BLACK);
  for (int i = 0, x = 0, room = 0; i < F_COUNT; i++) {
    int t = FORDER[i], w = text_width(FNAME[t], FONT_SMALL) + 4, y = i < 5 ? 64 : 83;
    if (i % 5 == 0) { /* a row of five, over the screen's width */
      x = room = 0;
      for (int j = 0; j < 5; j++) {
        room += text_width(FNAME[FORDER[i + j]], FONT_SMALL) + 4;
      }
      room = SCREEN_W - room;
    }
    if (t == ty) {
      rect(x, y, w, 18, FXCOL);
    }
    text(x + 2, y + 1, FNAME[t], t == ty ? BLACK : DIM, FONT_SMALL);
    x += w + room * (i % 5 + 1) / 4 - room * (i % 5) / 4;
  }
  if (ty == F_CRUSH) { /* three rounds of a sine, and what is left of it: rougher than it is, to see each step of BITS
                        * (how high a stair) and RATE (how long) */
    static const uint8_t UP[CBITS] = {1, 2, 3, 4, 5, 6, 8, 10, 13};
    int q = UP[a * CBITS >> 7], hold = 1 + b * b * 12 / (127 * 127), y = 0, was = 0;
    int c = 96 + mix * 159 / 127; /* MIX: how bright */
    uint16_t col = RGB(120 * c / 255, 220 * c / 255, 230 * c / 255);
    for (int x = 0; x < 224; x++) {
      int32_t v = sine((uint32_t)x * (0xFFFFFFFFu / 224u * 3u)) * 20 / 32768;
      if (x % hold == 0) {
        y = 124 - (v < 0 ? -((-v + q / 2) / q) : (v + q / 2) / q) * q;
        y = y < 104 ? 104 : y > 144 ? 144 : y;
      }
      int lo = x && was < y ? was : y, hi = x && was > y ? was : y;
      rect(8 + x, lo, 1 + (lo != hi && x < 223), hi - lo + 2, col);
      rect(8 + x, 124 - v, 1, 1, DIM);
      was = y;
    }
    return;
  }
  if (ty == F_PAN) {
    int32_t was = 0;
    line(22, 123, 231, 123, GRID);
    text(8, 104, "L", DIM, FONT_SMALL);
    text(8, 126, "R", DIM, FONT_SMALL);
    for (int x = 0; x < 208; x++) {
      int32_t u = clamp(sine((uint32_t)x * (uint32_t)(0xFFFFFFFFu / 208u / PR_TICKS[pan_rate(a)] * 96u)) * (16 + b) / 16, -32767, 32767);
      int32_t y = 123 + u * 18 / 32768 * mix / 127, lo = x && was < y ? was : y, hi = x && was > y ? was : y;
      rect(24 + x, lo, 1, hi - lo + 2, FXCOL);
      was = y;
    }
    return;
  }
  if (ty == F_CHORUS) { /* how far the two copies are behind, over four seconds */
    line(8, 105, 231, 105, GRID);
    uint32_t inc = fx_rate(a);
    int32_t hz = (int32_t)(((uint64_t)inc * 44100) >> 24), deep = 14 * 128 * b / (128 + hz), was[2] = {0, 0};
    for (int x = 0; x < 224; x++) {
      int32_t u = sine((uint32_t)x * inc * 788u) * deep / 127 / 32768;
      for (int t = 0; t < 2; t++) {
        int32_t y = t ? 131 - u : 117 + u, lo = x && was[t] < y ? was[t] : y, hi = x && was[t] > y ? was[t] : y;
        rect(8 + x, lo, 1, hi - lo + 1 + (mix > 40) + (mix > 90), t ? WHITE : FXCOL);
        was[t] = y;
      }
    }
    return;
  }
  line(8, FXY, 231, FXY, GRID);
  if (ty == F_PHASER || ty == F_FLANGER) { /* what gets through, the lows on the left */
    int32_t k = ty == F_PHASER ? b * 193 : b * 232, was = 0;
    for (int x = 0; x < 224; x++) {
      uint32_t turn = ty == F_PHASER ? (uint32_t)(TURN[x / 14] * (14 - x % 14) + TURN[x / 14 + 1] * (x % 14)) * 256 / 14 :
                                       (uint32_t)x * 1500;
      int32_t p = (32768 + sine((turn << 16) + 0x40000000u)) / 2;
      p = (int32_t)((int64_t)p * (32768 - k) / (32768 - (int32_t)((int64_t)k * p >> 15) + 1));
      int32_t y = FXY - 2 - (FXH - 4) * (32768 - (32768 - p) / 127 * mix) / 32768;
      int32_t lo = x && was < y ? was : y, hi = x && was > y ? was : y;
      rect(8 + x, lo, 1, hi - lo + 2, FXCOL);
      was = y;
    }
  } else if (ty == F_TAPE) {
    int step = 6 + DT_TICKS[fx_dtime(a)] * 2, y = h, c = 256;
    rect(8, FXY - FXH, 4, FXH, WHITE);
    for (int i = 1, x = 8 + step; x < 228 && y > 0; x += step, i++) {
      rect(x + (i & 1 ? 1 : -1), FXY - y, 4, y, RGB(120 * c / 256, 220 * c / 256, 230 * c / 256));
      y = y * (b * 245) / 32768, c = c * 13 / 16;
    }
  } else if (ty == F_DELAY) {
    int step = 6 + DT_TICKS[fx_dtime(a)] * 2, y = h;
    rect(8, FXY - FXH, 4, FXH, WHITE);
    for (int x = 8 + step; x < 230 && y > 0; x += step) {
      rect(x, FXY - y, 4, y, FXCOL);
      y = y * (b * 240) / 32768;
    }
  } else if (ty) {
    int x0 = 14 + (ty == F_REVERB ? a / 4 : 0);
    int32_t y = h << 12, keep = 3800 + b * 2; /* of 4096 a pixel */
    rect(8, FXY - FXH, 4, FXH, WHITE);
    for (int x = x0; x < 231; x++) {
      int t = (int)(y >> 12);
      if (t > 0) {
        rect(x, FXY - t, 1, t, FXCOL);
      }
      if (ty == F_SHIMMER && t > 1 && (x & 3) == 0) { /* sparks, the higher the more OCTAVE */
        int up = t + 2 + (int)((random32() >> 24) * a >> 13);
        rect(x, FXY - (up > FXH ? FXH : up), 2, 2, WHITE);
      }
      y = (y >> 6) * keep >> 6;
    }
  }
}

/* ---- the filter's page (HOME again): what it lets through, 16 Hz .. 21 kHz across, +17 .. -31 dB up */
static int32_t log2_q8(uint64_t v) { /* of a Q16 number */
  int n = -16;
  while (v >> 17) {
    v >>= 1, n++;
  }
  while (v && !(v >> 16)) {
    v <<= 1, n--;
  }
  int32_t m = (int32_t)((v & 0xFFFF) >> 8);
  return (n + 16) * 256 + m + ((m * (256 - m) * 88) >> 16);
}

static int filt_cut = -1, filt_res = -1; /* what it shows */
static void draw_filter(void) { /* as it is now, modulation and all; the dotted line: where the knob has CUTOFF */
  int type = patch.ftype, r = filt_res = eff_res;
  int32_t cq = filt_cut = eff_cut, q1, q2, prev = 0;
  int32_t fc = type == FT_COMB ? comb_note(cq) : 12 * 256 + cq * 16 * 115 / 127; /* the note it sits on, Q8 */
  int32_t g = comb_g(r), g2 = (int32_t)(((int64_t)g * g) >> 15);
  uint32_t per = 0xFFFFFFFFu / (pitch_inc(fc, 65536) >> 8);
  filt_damp(type, r, &q1, &q2);
  rect(0, 64, SCREEN_W, 82, BLACK);
  uint16_t col = ECOLOR[patch.engine], fill = (uint16_t)((col >> 2) & 0x39E7); /* (a quarter as bright) */
  int xc = (fc - 12 * 256) * 215 / (124 * 256), xk = (patch.p[PG_MAIN][2] * 16 * 16 * 115 / 127) * 215 / (124 * 256); /* CUTOFF's column, the knob's */
  for (int x = 0; x < 216; x++) {
    /* the column's note (CUTOFF's own exactly: the peak is thin); lg: the power let through, log2, Q8 */
    int32_t note = x == xc ? fc : 12 * 256 + x * 124 * 256 / 215, lg, lo = 0;
    if (type == FT_COMB) {
      uint32_t ph = (uint32_t)(((uint64_t)pitch_inc(note - 12 * 256, 65536) * per) >> 7); /* (an octave down, twice) */
      int band = note - fc > 38 * 256; /* the teeth get closer than the columns: a band, from the lowest to the highest */
      int32_t p = 32768 + g2 - (int32_t)(((int64_t)(2 * g) * (band ? 32767 : sine(ph + 0x40000000u))) >> 15); /* 1 + g^2 - 2g cos */
      lg = -log2_q8((uint64_t)(p < 16 ? 16 : p) * 2) - 212; /* (and the level it is brought down to) */
      lo = band ? -log2_q8((uint64_t)(32768 + g2 + 2 * g) * 2) - 212 : 0;
    } else {
      int32_t e = (note - fc) * 2 / 12, hi = e > 14 * 256 ? 14 * 256 : e < -14 * 256 ? -14 * 256 : e; /* (f / fc)^2 */
      int32_t fr = hi & 255, m2 = 256 + fr - ((fr * (256 - fr) * 88) >> 16); /* 2^fr */
      uint64_t w2 = hi >= 0 ? (uint64_t)m2 << (8 + (hi >> 8)) : (uint64_t)m2 << 8 >> -(hi >> 8);
      uint64_t m = w2 > 65536 ? w2 - 65536 : 65536 - w2, sq = (m * m) >> 16;
      int32_t d1 = log2_q8(sq + ((((uint64_t)q1 * (uint32_t)q1) >> 15) * w2 >> 15));
      int32_t d2 = log2_q8(sq + ((((uint64_t)q2 * (uint32_t)q2) >> 15) * w2 >> 15));
      lg = type == FT_LP12 ? -d1 : type == FT_LP24 ? -d1 - d2 : type == FT_HP ? 4 * hi - d1 - d2 :
           2 * hi - d1 - d2 + 2 * log2_q8((((uint64_t)q1 * (uint32_t)((q1 >> 1) + 11469)) >> 15) * 4);
      if (type == FT_LADDER) { /* (1 + k) / ((1 + jw)^4 + k); far over CUTOFF only w^4 is left */
        int32_t k = lad_k(r) > 32000 ? 32000 : lad_k(r);
        lg = -4 * hi;
        if (w2 < 16 * 65536) {
          int64_t w = (int64_t)(w2 >> 4), re = 4096 - 6 * w + ((w * w) >> 12) + k / 2, im = ((4096 - w) * (4096 - w)) >> 12;
          lg = -log2_q8((uint64_t)((re * re + 16 * ((w * im) >> 0)) >> 8));
        }
        lg += 2 * log2_q8((uint64_t)(8192 + k) << 3);
      }
    }
    int32_t y = clamp(94 - ((lg * 1233) >> 16), 66, 144); /* 1.6 px a dB */
    int32_t a = x && prev < y ? prev : y, b = x && prev > y ? prev : y;
    b = lo ? clamp(94 - ((lo * 1233) >> 16), b, 144) : b;
    rect(12 + x, y, 1, 146 - y, fill);
    rect(12 + x, a, 1, b - a + 2, lo ? (uint16_t)((col >> 1) & 0x7BEF) : col);
    prev = y;
  }
  for (int y = 66; y < 146 && type != FT_COMB; y += 4) {
    rect(12 + xk, y, 1, 2, WHITE);
  }
}

/* ---- FX held: the keys pick. White: the 16 chords; black: patterns 1..8, POLY, ARP, LATCH */
static const uint8_t KEY_WHITE[16] = {0, 2, 4, 6, 7, 9, 11, 12, 14, 16, 18, 19, 21, 23, 24, 26};
static const uint8_t KEY_BLACK[11] = {1, 3, 5, 8, 10, 13, 15, 17, 20, 22, 25};
static uint32_t keymap_lit(void) { /* the keys that are what is on now */
  uint32_t m = 1u << KEY_BLACK[pat_next & 7]; /* (of 1..8 or 9..16, the half it is in) */
  m |= patch.chord == CH_POLY ? 1u << KEY_BLACK[8] : 1u << KEY_WHITE[patch.chord & 15];
  m |= store.arp_on & ARP_ON ? 1u << KEY_BLACK[9] : 0;
  m |= store.arp_on & ARP_LATCH ? 1u << KEY_BLACK[10] : 0;
  return m;
}
static void map_cell(int x, int y, int w, const char *t, int on, uint16_t c) {
  rect(x, y, w, 19, on ? c : RGB(28, 28, 32));
  text(x + (w - text_width(t, FONT_SMALL)) / 2, y + 2, t, on ? BLACK : c, FONT_SMALL);
}
static void draw_keymap(void) {
  static const char *const LAST[3] = {"POLY", "ARP", "LATCH"};
  uint16_t green = RGB(130, 255, 140), col = ECOLOR[patch.engine];
  uint32_t lit = keymap_lit();
  char n[12];
  rect(0, 62, SCREEN_W, SCREEN_H - 62, BLACK);
  for (int i = 0; i < 16; i++) {
    int on = patch.chord == i;
    rect(1 + (i & 3) * 60, 62 + (i >> 2) * 21, 58, 19, on ? col : RGB(28, 28, 32));
    text(1 + (i & 3) * 60 + (58 - text_width(CHORDS[i].name, FONT_SMALL)) / 2, 64 + (i >> 2) * 21, CHORDS[i].name,
         on ? BLACK : WHITE, FONT_SMALL);
  }
  text(4, 153, "PAT", PATCOL, FONT_SMALL);
  for (int i = 0; i < 8; i++) {
    int p = (pat_next & 8) + i;
    format_int(n, p + 1);
    map_cell(36 + i * 25, 151, 23, n, pat_next == p, PATCOL);
  }
  for (int i = 0; i < 3; i++) {
    map_cell(36 + i * 67, 174, 65, LAST[i], lit >> KEY_BLACK[8 + i] & 1, green);
  }
  for (int i = 0; i < 16; i++) {
    rect(i * 15, 200, 14, 36, lit >> KEY_WHITE[i] & 1 ? col : RGB(200, 200, 200));
  }
  for (int i = 0; i < 11; i++) {
    int k = KEY_BLACK[i], w = 0;
    while (KEY_WHITE[w] < k) { /* the white keys to its left */
      w++;
    }
    rect(w * 15 - 6, 200, 11, 21, BLACK);
    rect(w * 15 - 4, 200, 7, 19, lit >> k & 1 ? (i < 8 ? PATCOL : green) : i < 8 ? RGB(110, 85, 35) : RGB(50, 100, 55));
  }
}

/* the middle of the screen: the matrix, the steps, or the scope */
static void draw_middle(void) {
  if (page == PG_MTX) {
    draw_matrix();
  } else if (is_seq(page)) {
    draw_seq();
  } else if (is_lfo(page)) {
    draw_lfo();
  } else if (page == PG_ENV || page == PG_FENV) {
    draw_env();
  } else if (page == PG_OUT) {
    draw_out();
  } else if (page == PG_TMPO) {
    draw_range();
  } else if (page == PG_FX) {
    draw_fx();
  } else if (page == PG_FILT) {
    draw_filter();
  } else {
    draw_scope();
  }
}

static void draw_all(void) {
  clear(BLACK);
  draw_header();
  if (keymap_on) {
    draw_keymap();
    return;
  }
  if (save_dlg) {
    draw_save_dlg();
  } else if (warn_on) {
    draw_warn();
  } else if (toast_on) {
    draw_toast();
  } else {
    draw_middle();
  }
  draw_tabs();
  if (save_dlg) {
    draw_save_dlg(); /* (its answers sit where the knobs are) */
  } else {
    for (int k = 0; k < 4; k++) {
      draw_knob(k);
    }
  }
}

/* ================================================================ the start screen
 * A white beam falls into a crystal and splits into the engines' colours, each ending in its character.
 * About two seconds; any key, button or knob goes straight to HOME (and the key plays). */

#define SPL_BG RGB(8, 10, 24)
#define SPL_END 2400u /* ms */
static uint8_t splash_on;
static uint32_t splash_t0;
static uint16_t splash_drawn; /* what is on the screen already: bits of the steps below */

static const char *const SPL_BIG[5][7] = {
    {"11110", "10001", "10001", "11110", "10000", "10000", "10000"}, /* P */
    {"11110", "10001", "10001", "11110", "10100", "10010", "10001"}, /* R */
    {"11111", "00100", "00100", "00100", "00100", "00100", "11111"}, /* I */
    {"01111", "10000", "10000", "01110", "00001", "00001", "11110"}, /* S */
    {"10001", "11011", "10101", "10101", "10001", "10001", "10001"}, /* M */
};
static const char SPL_SMALL_CH[] = "oasintrume ";
static const char *const SPL_SMALL[11][7] = {
    {"0000", "0000", "0110", "1001", "1001", "1001", "0110"},           /* o */
    {"0000", "0000", "0110", "0001", "0111", "1001", "0111"},           /* a */
    {"0000", "0000", "0111", "1000", "0110", "0001", "1110"},           /* s */
    {"010", "000", "110", "010", "010", "010", "111"},                  /* i */
    {"0000", "0000", "1110", "1001", "1001", "1001", "1001"},           /* n */
    {"0100", "0100", "1110", "0100", "0100", "0100", "0011"},           /* t */
    {"0000", "0000", "1011", "1100", "1000", "1000", "1000"},           /* r */
    {"0000", "0000", "1001", "1001", "1001", "1001", "0111"},           /* u */
    {"00000", "00000", "11110", "10101", "10101", "10101", "10101"},    /* m */
    {"0000", "0000", "0110", "1001", "1111", "1000", "0111"},           /* e */
    {"0000", "0000", "0000", "0000", "0000", "0000", "0000"},           /* space */
};

static const char *const *spl_small(char ch) {
  int i = 0;
  while (SPL_SMALL_CH[i] && SPL_SMALL_CH[i] != ch) {
    i++;
  }
  return SPL_SMALL[SPL_SMALL_CH[i] ? i : 10];
}

static int spl_glyph_w(const char *const *g) {
  int w = 0;
  while (g[0][w]) {
    w++;
  }
  return w;
}

/* one letter, k pixels a dot, with its shadow k/2 (at least 1) down and right */
static void spl_letter(const char *const *g, int x, int y, int k, uint16_t color, uint16_t shadow) {
  int w = spl_glyph_w(g), s = k / 2 ? k / 2 : 1;
  for (int pass = 0; pass < 2; pass++) {
    for (int r = 0; r < 7; r++) {
      for (int q = 0; q < w; q++) {
        if (g[r][q] == '1') {
          if (pass) {
            rect(x + q * k, y + r * k, k, k, color);
          } else {
            rect(x + q * k + s, y + r * k + s, k, k, shadow);
          }
        }
      }
    }
  }
}

/* letters of PRISM up to n */
static void spl_title(int n) {
  const int k = 5, x0 = 120 - (29 * k) / 2;
  for (int i = 0; i < n && i < 5; i++) {
    spl_letter(SPL_BIG[i], x0 + i * 6 * k, 14, k, WHITE, RGB(40, 46, 110));
  }
}

static void spl_maker(void) {
  const char *s = "oasi instruments";
  int cols = -1;
  for (const char *p = s; *p; p++) {
    cols += spl_glyph_w(spl_small(*p)) + 1;
  }
  int x = 120 - cols, y = 218; /* 2 pixels a dot */
  for (const char *p = s; *p; p++) {
    const char *const *g = spl_small(*p);
    spl_letter(g, x, y, 2, RGB(150, 160, 190), RGB(30, 34, 70));
    x += (spl_glyph_w(g) + 1) * 2;
  }
}

static uint16_t spl_dim(uint16_t c, int num, int den) { /* a colour toward the background */
  int r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
  int br = 1, bg = 2, bb = 3; /* SPL_BG */
  r = br + (r - br) * num / den, g = bg + (g - bg) * num / den, b = bb + (b - bb) * num / den;
  return (uint16_t)(r << 11 | g << 5 | b);
}

/* a filled triangle, row by row */
static void spl_tri(int x0, int y0, int x1, int y1, int x2, int y2, uint16_t c) {
  int t;
#define SPL_SWAP(a, b) (t = a, a = b, b = t)
  if (y1 < y0) {
    SPL_SWAP(x0, x1), SPL_SWAP(y0, y1);
  }
  if (y2 < y0) {
    SPL_SWAP(x0, x2), SPL_SWAP(y0, y2);
  }
  if (y2 < y1) {
    SPL_SWAP(x1, x2), SPL_SWAP(y1, y2);
  }
#undef SPL_SWAP
  if (y2 == y0) {
    return;
  }
  for (int y = y0; y <= y2; y++) {
    int xa = x0 + (x2 - x0) * (y - y0) / (y2 - y0), xb;
    if (y < y1) {
      xb = x0 + (x1 - x0) * (y - y0) / (y1 - y0 ? y1 - y0 : 1);
    } else {
      xb = x1 + (x2 - x1) * (y - y1) / (y2 - y1 ? y2 - y1 : 1);
    }
    if (xa > xb) {
      t = xa, xa = xb, xb = t;
    }
    rect(xa, y, xb - xa + 1, 1, c);
  }
}

#define SPL_GX 120
#define SPL_GY 96
#define SPL_GR 36
/* the crystal: a hexagon of six facets lit from above; lit 0..8 */
static void spl_gem(int lit) {
  static const int8_t HX[6] = {0, 31, 31, 0, -31, -31}; /* 36 cos, 0.9 x 36 sin, from the top, clockwise */
  static const int8_t HY[6] = {-32, -16, 16, 32, 16, -16};
  static const uint8_t SHADE[6] = {95, 75, 45, 30, 50, 80};
  for (int i = 0; i < 6; i++) {
    int j = (i + 1) % 6, v = SHADE[i] * lit / 8;
    uint16_t c = RGB(25 + 140 * v / 100, 30 + 165 * v / 100, 26 + 229 * v / 100);
    spl_tri(SPL_GX, SPL_GY, SPL_GX + HX[i], SPL_GY + HY[i], SPL_GX + HX[j], SPL_GY + HY[j], c);
  }
  uint16_t edge = spl_dim(WHITE, 2 + lit, 14);
  for (int i = 0; i < 6; i++) {
    int j = (i + 1) % 6;
    line(SPL_GX + HX[i], SPL_GY + HY[i], SPL_GX + HX[j], SPL_GY + HY[j], edge);
    line(SPL_GX, SPL_GY, SPL_GX + HX[i], SPL_GY + HY[i], edge);
  }
}

/* the characters' centres: round the crystal's lower half, from the left */
static const uint8_t SPL_CX[E_COUNT] = {18, 18, 18, 35, 69, 103, 137, 171, 205, 222, 222, 222};
static const uint8_t SPL_CY[E_COUNT] = {72, 106, 140, 175, 191, 197, 197, 191, 175, 140, 106, 72};

/* ray i from under the crystal toward its character, the share f/64 of the way (it stops short of it) */
static void spl_ray(int i, int f) {
  int x0 = SPL_GX, y0 = SPL_GY, x1 = x0 + (SPL_CX[i] - x0) * 3 / 4, y1 = y0 + (SPL_CY[i] - y0) * 3 / 4;
  int xe = x0 + (x1 - x0) * f / 64, ye = y0 + (y1 - y0) * f / 64;
  int side = i == 0 || i == E_COUNT - 1; /* these lie flat: the glow above and below */
  uint16_t c = ECOLOR[i], glow = spl_dim(c, 1, 3);
  line(x0 - !side, y0 - side, xe - !side, ye - side, glow);
  line(x0 + !side, y0 + side, xe + !side, ye + side, glow);
  line(x0, y0, xe, ye, c);
}

/* engine e's character, 2 pixels a dot; step: its two pictures in turn (CHIPARP climbs its stairs) */
static void spl_icon(int e, int step) {
  static const uint8_t CLIMB[4] = {0, 1, 2, 1};
  int pic = e == E_CHIPARP ? 12 + CLIMB[step & 3] : e == E_FORMANT ? 15 + (step & 1) * 6 : /* FORMANT: A, O */
            e >= E_PLUCK ? 25 + (e - E_PLUCK) * 2 + (step & 1) : e * 2 + (step & 1);
  for (int y = 0; y < 16; y++) {
    uint32_t row = icon_row(pic, y);
    for (int x = 0; x < 16; x++) {
      int c = (int)(row >> (30 - 2 * x) & 3u);
      rect(SPL_CX[e] - 16 + 2 * x, SPL_CY[e] - 16 + 2 * y, 2, 2, c ? ICON_COL[e][c - 1] : SPL_BG);
    }
  }
}

/* the steps, by time (ms): letters 0..400, beam 400..550, crystal 450..700, rays 650..1300, characters
 * 1000..1350 (then they move), maker 1600 */
static void splash_frame(void) {
  uint32_t t = millis() - splash_t0;
  if (!(splash_drawn & 1)) {
    clear(SPL_BG);
    splash_drawn |= 1;
  }
  static uint8_t letters, lit, rays[E_COUNT];
  static uint8_t shown, moved;
  int n = t < 400 ? (int)(t / 80) + 1 : 5;
  if (n > letters) {
    spl_title(n);
    letters = (uint8_t)n;
  }
  if (t >= 400 && !(splash_drawn & 2)) {
    rect(119, 58, 3, 5, RGB(180, 185, 220));
    rect(120, 58, 1, 5, WHITE);
    splash_drawn |= 2;
  }
  if (t >= 450) {
    int l = t >= 700 ? 8 : (int)(t - 450) * 8 / 250;
    if (l > lit) {
      spl_gem(l);
      lit = (uint8_t)l;
    }
  }
  int grew = 0;
  for (int i = 0; i < E_COUNT; i++) {
    int start = 650 + i * 40;
    if (t < (uint32_t)start) {
      continue;
    }
    int f = t >= (uint32_t)start + 280 ? 64 : (int)(t - start) * 64 / 280;
    if (f > rays[i]) {
      spl_ray(i, f);
      rays[i] = (uint8_t)f;
      grew = 1;
    }
  }
  if (grew) {
    spl_gem(lit); /* the rays leave from under the crystal: it covers their starts */
  }
  for (int i = shown; i < E_COUNT && t >= 1000u + i * 35u; i++) {
    spl_icon(i, 0);
    shown = (uint8_t)(i + 1);
  }
  if (t >= 1500 && (t - 1500) / 220 + 1 > moved) {
    moved = (uint8_t)((t - 1500) / 220 + 1);
    for (int i = 0; i < E_COUNT; i++) {
      spl_icon(i, moved);
    }
  }
  if (t >= 1600 && !(splash_drawn & 4)) {
    spl_maker();
    splash_drawn |= 4;
  }
}

/* anything touched: the start screen is over */
static int splash_touched(void) {
  if (buttons()) {
    return 1;
  }
  for (int k = 0; k < KEY_COUNT; k++) {
    if (key_held(k)) {
      return 1;
    }
  }
  for (int e = 0; e < ENC_COUNT; e++) {
    if (encoder(e)) {
      return 1;
    }
  }
  return 0;
}

/* ================================================================ setup / loop */

/* a wide knob: one a detent when turned slowly, up to 8 when turned fast; back to one as it turns round, so that the way
 * back to a value passed is a fine one */
static int accel(int e, int32_t detents) {
  static uint32_t last[ENC_COUNT];
  static int8_t way[ENC_COUNT];
  uint32_t now = millis();
  int n = detents < 0 ? -detents : detents, w = detents < 0 ? -1 : 1;
  if (!detents) {
    return 0;
  }
  uint32_t dt = (now - last[e]) / (uint32_t)n; /* (several in one pass: the time of each) */
  int by = w != way[e] ? 1 : dt < 35 ? 8 : dt < 90 ? 4 : dt < 220 ? 2 : 1;
  last[e] = now, way[e] = (int8_t)w;
  return detents * by;
}

/* a knob that picks one of a few: how many; 0 for an amount */
static int choices(int pg, int k) {
  switch (pg) {
    case PG_MAIN: return k == 0 && is_chip(patch.engine) ? C_COUNT : k == 1 && patch.engine == E_FM ? RATIO_N : 0;
    case PG_LFOB: return k == 3 ? L_COUNT : 0;                                      /* SHAPE */
    case PG_SHP1:
    case PG_SHPB: return k == 0 ? L_COUNT : k == 1 ? 2 : 0;                         /* SHAPE KEYSYNC */
    case PG_GLO: return k == 0 ? 4 : 0;                                             /* INVERT */
    case PG_ARP: return k == 0 ? A_COUNT : k == 1 ? RATES : k == 2 ? 4 : 0;         /* MODE RATE OCTAVE */
    case PG_SEQ: return k == 1 ? STEPS : 0;                                         /* LENGTH */
    case PG_FX: return k == 0 ? F_COUNT : k != 1 ? 0 : fx_type(patch.fx[0]) == F_DELAY || fx_type(patch.fx[0]) == F_TAPE ? DTIMES :
                       fx_type(patch.fx[0]) == F_PAN ? PRATES :
                       fx_type(patch.fx[0]) == F_CRUSH ? CBITS : 0; /* TYPE TIME BITS */
    default: return 0;
  }
}

static int knob_turn(int pg, int k, int v, int32_t det, int shift) { /* the value v of a page's knob k, det detents on */
  int n = choices(pg, k);
  if (!det) {
    return v;
  }
  if (pg == PG_OUT) {
    return k ? (det > 0 ? 96 : 32) : det > 0; /* SYNC, OUTPUT */
  }
  if (pg == PG_FX && k == 0) { /* TYPE */
    int was = 0;
    while (FORDER[was] != fx_type(v)) {
      was++;
    }
    int c = clamp(was + det, 0, F_COUNT - 1);
    return c == was ? v : fx_type_val(FORDER[c]);
  }
  if (pg == PG_FILT && k == 0) { /* TYPE: the number itself */
    return clamp(v + det, 0, FT_COUNT - 1);
  }
  if (pg == PG_SEQ && k == 1) {
    int len = clamp(seq_len(v) + det, 1, STEPS);
    return len == seq_len(v) ? v : len_val(len);
  }
  if (n) { /* the next one a detent, in the middle of its share */
    int was = v * n >> 7, c = clamp(was + det, 0, n - 1);
    return c == was ? v : (2 * c + 1) * 64 / n;
  }
  return clamp(v + (shift ? det : accel(ENC_KNOB1 + k, det)), 0, 127); /* SHIFT: fine, one a detent */
}

static void load_slot(void) {
  patch = store.patches[store.slot % PRESETS_N];
  patch.engine %= E_COUNT;
  patch.chord %= CHORD_COUNT;
  for (int k = 1; k < 4; k++) {
    patch.fx[k] &= 127;
  }
  patch.ftype = patch.ftype < FT_COUNT ? patch.ftype : FT_LP12;
  patch.fown = patch.fown != 0;
  for (int k = 0; k < 4; k++) {
    patch.fenv[k] = patch.fown ? patch.fenv[k] & 127 : 0;
    patch.lf2[0][k] &= 127, patch.lf2[1][k] &= 127;
  }
  modified = 0;
}

static int add_a = -1, add_b = -1;
static void update_add(void) { /* the additive cycle follows its knobs (and the LFO, and the matrix) */
  if (patch.engine != E_ADD) {
    return;
  }
  int a = eff_a, b = eff_b; /* audio() works them out every block */
  if (a == add_a && b == add_b) {
    return;
  }
  int back = !add_front;
  gen_add(ADDT[back], a, b);
  add_front = (uint8_t)back;
  add_a = a, add_b = b;
}

/* the clock: its own tempo (INT) or the one coming in over MIDI (EXT) */
static void clock_setup(void) {
  if (store.seq[3] >= 64) {
    clock_follow(MIDI_ANY);
  } else {
    clock_follow(0);
    clock_tempo(range_goes() ? range_bpm() : (uint32_t)seq_bpm(store.seq[0]) * 100u);
  }
}

static int same_patch(const patch_t *x, const patch_t *y) {
  const uint8_t *a = (const uint8_t *)x, *b = (const uint8_t *)y;
  for (unsigned i = 0; i < sizeof(patch_t); i++) {
    if (a[i] != b[i]) {
      return 0;
    }
  }
  return 1;
}

/* a pattern as a new FM-1 has it */
static void pat_factory(int p) {
  const uint8_t *w = PATWAY_INIT[p];
  for (int i = 0; i < STEPS; i++) {
    store.pat[p][i] = PAT_INIT[p][i];
  }
  store.patlen[p] = (uint8_t)len_val(PATLEN_INIT[p]);
  pat_set_dir(p, w[0]), pat_set_chance(p, w[1]), pat_set_rot(p, w[2]);
  store.orn[p][0] = w[3], store.orn[p][1] = w[4];
}

/* a stored preset against one that was shipped: as it was, or as it was carried over from before it had its
 * LFO2 ("PRI4") or its effect ("PRI5") */
static int as_shipped(const patch_t *x, const patch_t *ship) {
  for (int v = 0; v < 4; v++) {
    patch_t was = *ship;
    for (int k = 0; k < 4; k++) {
      was.p[PG_SHP1][k] = v & 1 ? LFO2_V4[k] : was.p[PG_SHP1][k];
      was.fx[k] = v & 2 ? FX_INIT[k] : was.fx[k];
    }
    if (same_patch(x, &was)) {
      return 1;
    }
  }
  return 0;
}

void setup(void) {
  fx_layout();
  for (int t = 0; t < WT_N; t++) {
    gen_table(WT[t], HARM[t]);
  }
  for (int c = 0; c <= 127; c++) { /* cutoff 0..127 -> MIDI note 12..127, f = 2 sin(pi fc / 2fs) */
    FTAB[c] = 2 * sine(note_inc(12 + c * 115 / 127) / 4);
  }
  FTAB[128] = FTAB[127];
  for (int c = 0; c <= 127; c++) {
    uint32_t th = note_inc(12 + c * 115 / 127) / 2;
    int32_t sn = sine(th), cs = sine(th + 0x40000000u);
    LTAB[c] = (int32_t)(((int64_t)sn << 15) / (sn + cs));
  }
  LTAB[128] = LTAB[127];
  int loaded = !settings_load(&store, sizeof store) && store.magic == STORE_MAGIC, now = loaded;
  for (int i = 8; !loaded && i < PRESETS_N; i++) { /* an older save has eight, or twelve: the others are new */
    store.patches[i] = FACTORY[i];
  }
  for (int p = 0; !loaded && p < PATS; p++) { /* and the patterns after the eighth */
    pat_factory(p);
  }
  if (!loaded && !settings_load(&store_v10, sizeof store_v10) && store_v10.magic == STORE_MAGIC_V10) {
    /* "PRIA": everything carried over */
    store.magic = STORE_MAGIC;
    store.octave = store_v10.octave, store.slot = store_v10.slot;
    store.outmode = store_v10.outmode, store.arp_on = store_v10.arp_on;
    for (int i = 0; i < PRESETS_V10; i++) {
      store.patches[i] = store_v10.patches[i];
    }
    for (int k = 0; k < 4; k++) {
      store.arp[k] = store_v10.arp[k], store.seq[k] = store_v10.seq[k];
    }
    for (int p = 0; p < PATS_V10; p++) {
      for (int i = 0; i < STEPS; i++) {
        store.pat[p][i] = store_v10.pat[p][i];
      }
      store.patlen[p] = store_v10.patlen[p];
      store.orn[p][0] = store_v10.orn[p][0], store.orn[p][1] = store_v10.orn[p][1];
    }
    store.cur_pat = store_v10.cur_pat;
    for (int k = 0; k < 3; k++) {
      store.rng[k] = store_v10.rng[k];
    }
    loaded = now = 1;
  }
  if (!loaded && !settings_load(&store_v4, sizeof store_v4) && store_v4.magic == STORE_MAGIC_V4) {
    /* "PRI4": everything carried over; the presets get what they had, a free triangle with no fade */
    store.magic = STORE_MAGIC;
    store.octave = store_v4.octave, store.slot = store_v4.slot;
    store.outmode = store_v4.outmode, store.arp_on = store_v4.arp_on;
    for (int i = 0; i < 8; i++) {
      patch_t *d = &store.patches[i];
      const patch_v4_t *o = &store_v4.patches[i];
      d->engine = o->engine, d->chord = o->chord;
      for (int q = 0; q < 4; q++) {
        for (int k = 0; k < 4; k++) {
          d->p[q][k] = o->p[q][k];
        }
        d->p[PG_SHP1][q] = LFO2_V4[q];
      }
      routes_v9(d, o->mtx);
      for (int k = 0; k < 4; k++) {
        d->fx[k] = FX_INIT[k];
      }
    }
    for (int k = 0; k < 4; k++) {
      store.arp[k] = store_v4.arp[k], store.seq[k] = store_v4.seq[k];
    }
    for (int p = 0; p < PATS_V10; p++) {
      for (int i = 0; i < STEPS; i++) {
        store.pat[p][i] = store_v4.pat[p][i];
      }
      store.patlen[p] = store_v4.patlen[p];
    }
    store.cur_pat = store_v4.cur_pat;
    loaded = 2;
  }
  if (!loaded && !settings_load(&store_v5, sizeof store_v5) && store_v5.magic == STORE_MAGIC_V5) {
    /* "PRI5": everything carried over, the effect off */
    store.magic = STORE_MAGIC;
    store.octave = store_v5.octave, store.slot = store_v5.slot;
    store.outmode = store_v5.outmode, store.arp_on = store_v5.arp_on;
    for (int i = 0; i < 8; i++) {
      patch_t *d = &store.patches[i];
      const patch_v5_t *o = &store_v5.patches[i];
      d->engine = o->engine, d->chord = o->chord;
      for (int q = 0; q < PG_COUNT; q++) {
        for (int k = 0; k < 4; k++) {
          d->p[q][k] = o->p[q][k];
        }
      }
      routes_v9(d, o->mtx);
      for (int k = 0; k < 4; k++) {
        d->fx[k] = FX_INIT[k];
      }
    }
    for (int k = 0; k < 4; k++) {
      store.arp[k] = store_v5.arp[k], store.seq[k] = store_v5.seq[k];
    }
    for (int p = 0; p < PATS_V10; p++) {
      for (int i = 0; i < STEPS; i++) {
        store.pat[p][i] = store_v5.pat[p][i];
      }
      store.patlen[p] = store_v5.patlen[p];
    }
    store.cur_pat = store_v5.cur_pat;
    loaded = 2;
  }
  if (!loaded && !settings_load(&store_v6, sizeof store_v6) && store_v6.magic == STORE_MAGIC_V6) {
    /* "PRI6": everything carried over, the filter LP12 (as it was) */
    store.magic = STORE_MAGIC;
    store.octave = store_v6.octave, store.slot = store_v6.slot;
    store.outmode = store_v6.outmode, store.arp_on = store_v6.arp_on;
    for (int i = 0; i < 8; i++) {
      patch_t *d = &store.patches[i];
      const patch_v6_t *o = &store_v6.patches[i];
      d->engine = o->engine, d->chord = o->chord;
      for (int q = 0; q < PG_COUNT; q++) {
        for (int k = 0; k < 4; k++) {
          d->p[q][k] = o->p[q][k];
        }
      }
      routes_v9(d, o->mtx);
      for (int k = 0; k < 4; k++) {
        d->fx[k] = o->fx[k];
      }
      d->ftype = FT_LP12;
    }
    for (int k = 0; k < 4; k++) {
      store.arp[k] = store_v6.arp[k], store.seq[k] = store_v6.seq[k];
    }
    for (int p = 0; p < PATS_V10; p++) {
      for (int i = 0; i < STEPS; i++) {
        store.pat[p][i] = store_v6.pat[p][i];
      }
      store.patlen[p] = store_v6.patlen[p];
    }
    store.cur_pat = store_v6.cur_pat;
    loaded = 1;
  }
  if (!loaded && !settings_load(&store_v7, sizeof store_v7) && store_v7.magic == STORE_MAGIC_V7) {
    /* "PRI7": everything carried over, the filter's envelope the same as ENV (as it was) */
    store.magic = STORE_MAGIC;
    store.octave = store_v7.octave, store.slot = store_v7.slot;
    store.outmode = store_v7.outmode, store.arp_on = store_v7.arp_on;
    for (int i = 0; i < 8; i++) {
      patch_t *d = &store.patches[i];
      const patch_v7_t *o = &store_v7.patches[i];
      d->engine = o->engine, d->chord = o->chord;
      for (int q = 0; q < PG_COUNT; q++) {
        for (int k = 0; k < 4; k++) {
          d->p[q][k] = o->p[q][k];
        }
      }
      routes_v9(d, o->mtx);
      for (int k = 0; k < 4; k++) {
        d->fx[k] = o->fx[k];
      }
      d->ftype = o->ftype;
    }
    for (int k = 0; k < 4; k++) {
      store.arp[k] = store_v7.arp[k], store.seq[k] = store_v7.seq[k];
    }
    for (int p = 0; p < PATS_V10; p++) {
      for (int i = 0; i < STEPS; i++) {
        store.pat[p][i] = store_v7.pat[p][i];
      }
      store.patlen[p] = store_v7.patlen[p];
    }
    store.cur_pat = store_v7.cur_pat;
    loaded = 1;
  }
  if (!loaded && !settings_load(&store_v8, sizeof store_v8) && store_v8.magic == STORE_MAGIC_V8) {
    /* "PRI8": everything carried over */
    store.magic = STORE_MAGIC;
    store.octave = store_v8.octave, store.slot = store_v8.slot;
    store.outmode = store_v8.outmode, store.arp_on = store_v8.arp_on;
    for (int i = 0; i < 8; i++) {
      static patch_v9_t o;
      for (unsigned k = 0; k < PATCH_V8; k++) {
        ((uint8_t *)&o)[k] = store_v8.patches[i][k];
      }
      patch_v9(&store.patches[i], &o);
    }
    for (int k = 0; k < 4; k++) {
      store.arp[k] = store_v8.arp[k], store.seq[k] = store_v8.seq[k];
    }
    for (int p = 0; p < PATS_V10; p++) {
      for (int i = 0; i < STEPS; i++) {
        store.pat[p][i] = store_v8.pat[p][i];
      }
      store.patlen[p] = store_v8.patlen[p];
    }
    store.cur_pat = store_v8.cur_pat;
    loaded = 1;
  }
  if (!loaded && !settings_load(&store_v9, sizeof store_v9) && store_v9.magic == STORE_MAGIC_V9) {
    /* "PRI9": everything carried over */
    store.magic = STORE_MAGIC;
    store.octave = store_v9.octave, store.slot = store_v9.slot;
    store.outmode = store_v9.outmode, store.arp_on = store_v9.arp_on;
    for (int i = 0; i < 8; i++) {
      patch_v9(&store.patches[i], &store_v9.patches[i]);
    }
    for (int k = 0; k < 4; k++) {
      store.arp[k] = store_v9.arp[k], store.seq[k] = store_v9.seq[k];
    }
    for (int p = 0; p < PATS_V10; p++) {
      for (int i = 0; i < STEPS; i++) {
        store.pat[p][i] = store_v9.pat[p][i];
      }
      store.patlen[p] = store_v9.patlen[p];
    }
    store.cur_pat = store_v9.cur_pat;
    for (int k = 0; k < 3; k++) {
      store.rng[k] = store_v9.rng[k];
    }
    loaded = now = 1;
  }
  if (loaded && !now) { /* carried over: a second LFO that does nothing */
    for (int i = 0; i < 8; i++) {
      for (int k = 0; k < 4; k++) {
        store.patches[i].lf2[0][k] = LF2_INIT[0][k], store.patches[i].lf2[1][k] = LF2_INIT[1][k];
      }
    }
  }
  if (loaded) { /* a preset still as an earlier version shipped it: the new one */
    for (int p = 0; p < 8; p++) {
      int old = as_shipped(&store.patches[p], &FACTORY_12[p]);
      for (int i = 0; i < 3; i++) {
        old |= FACTORY_WAS[i].slot == p && as_shipped(&store.patches[p], &FACTORY_WAS[i].p);
      }
      if (old) {
        store.patches[p] = FACTORY[p];
      }
    }
  }
  if (loaded == 2) { /* from an older version: a pattern nobody changed becomes the new one */
    for (int p = 0; p < PATS_V10; p++) {
      int same = store.patlen[p] == 127;
      for (int i = 0; i < STEPS; i++) {
        same &= store.pat[p][i] == (p < 4 ? PAT_V5[p][i] : 0);
      }
      for (int i = 0; same && i < STEPS; i++) {
        store.pat[p][i] = PAT_INIT[p][i];
      }
      if (same) {
        store.patlen[p] = (uint8_t)len_val(PATLEN_INIT[p]);
      }
    }
  }
  if (!loaded) {
    store.magic = STORE_MAGIC;
    store.octave = 0;
    store.slot = 0;
    store.outmode = 0;
    store.arp_on = 0;
    for (int i = 0; i < PRESETS_N; i++) {
      store.patches[i] = FACTORY[i];
    }
    for (int k = 0; k < 4; k++) {
      store.arp[k] = ARP_INIT[k];
      store.seq[k] = SEQ_INIT[k];
    }
    for (int p = 0; p < PATS; p++) {
      pat_factory(p);
    }
    store.cur_pat = 0;
  }
  for (int i = 0; i < PRESETS_N; i++) {
    lfo_routes(&store.patches[i]);
    patch_t was = FACTORY_13[i % PRESETS_V10];
    lfo_routes(&was);
    if (i < PRESETS_V10 && same_patch(&store.patches[i], &was)) { /* still 1.3's: the new one */
      store.patches[i] = FACTORY[i];
      lfo_routes(&store.patches[i]);
    }
  }
  store.octave = (int8_t)clamp(store.octave, -2, 2);
  store.slot = store.slot < PRESETS_N ? store.slot : 0;
  store.outmode = store.outmode == 1; /* anything else: LINE */
  store.arp_on &= ARP_ON | ARP_LATCH;
  for (int k = 0; k < 4; k++) {
    store.arp[k] &= 127, store.seq[k] &= 127;
  }
  for (int p = 0; p < PATS; p++) {
    pat_set_dir(p, pat_dir(p));
    pat_set_chance(p, pat_chance(p));
    for (int k = 0; k < 2; k++) {
      store.orn[p][k] = store.orn[p][k] > 100 ? 0 : store.orn[p][k];
    }
    store.patlen[p] &= 127;
  }
  store.cur_pat &= PATS - 1;
  if ((store.rng[0] ^ 10) > 200 || (store.rng[1] ^ 10) > 200 || range_by() >= TB_COUNT || range_every() >= AEVERYS) {
    store.rng[0] = store.rng[1] = store.rng[2] = 0; /* +-10 BPM, OFF, 1BAR */
  }
  pat_now = pat_next = store.cur_pat;
  load_slot();
  eff_cut = (uint16_t)(patch.p[PG_MAIN][2] * 16), eff_res = patch.p[PG_MAIN][3];
  eff_a = patch.p[PG_MAIN][0], eff_b = patch.p[PG_MAIN][1]; /* until audio() works them out */
  update_add();
  clock_setup();
  led_backlight(1);
  splash_on = 1, splash_t0 = millis(); /* the start screen first; loop() draws it */
  print("PRISM ready");
}

static uint8_t store_dirty;
static uint32_t store_at;

static void arp_switch(void) { /* on or off (LATCH stays as it was, the notes latched go); on: the sequencer stops */
  store.arp_on ^= ARP_ON;
  if ((store.arp_on & ARP_ON) && seq_play) {
    clock_stop();
  }
  latch_n = 0;
  arp_publish();
  store_dirty = 1, store_at = millis();
}

static void arp_off(void) { /* the sequencer was picked */
  if (store.arp_on & ARP_ON) {
    arp_switch();
    want_all = 1;
  }
}

static void latch_switch(void) { /* LATCH on (and the arpeggiator with it) or off */
  store.arp_on = (uint8_t)(store.arp_on & ARP_LATCH ? store.arp_on & ~ARP_LATCH : ARP_ON | ARP_LATCH);
  if ((store.arp_on & ARP_ON) && seq_play) {
    clock_stop();
  }
  latch_n = 0; /* afresh: the keys held now, if any, are the first notes */
  for (int i = 0; i < nstack && latching() && latch_n < 16; i++) {
    latch_set[latch_n++] = stack[i];
  }
  arp_publish();
  store_dirty = 1, store_at = millis();
}

/* a key with FX held */
static void keymap_press(int key) {
  static uint8_t mono = 4; /* the chord POLY goes back to */
  for (int i = 0; i < 16; i++) {
    if (KEY_WHITE[i] == key && patch.chord != i) {
      patch.chord = (uint8_t)i;
      modified = 1;
    }
  }
  for (int i = 0; i < 11; i++) {
    if (KEY_BLACK[i] != key) {
      continue;
    }
    if (i < 8) { /* the pattern: now when stopped, at the end of the one playing when it runs */
      if (!rec_on) {
        pat_next = (uint8_t)((pat_next & 8) + i);
        store.cur_pat = pat_next;
        store_dirty = 1, store_at = millis();
      }
    } else if (i == 8) {
      if (patch.chord == CH_POLY) {
        patch.chord = mono;
      } else {
        mono = patch.chord, patch.chord = CH_POLY;
      }
      modified = 1;
    } else if (i == 9) {
      arp_switch();
    } else {
      latch_switch();
    }
  }
  want_all = 1;
}

/* step recording: the note (0: a rest) into the step marked, then the mark to the next; full: the end */
static void rec_step(int note) {
  int i = rec_pos;
  if (!i) {
    pat_set_rot(pat_now, 0); /* new steps: played as they are recorded */
  }
  pat_set(pat_now, i, note);
  if (++rec_pos >= STEPS) {
    rec_on = 0;
    store.patlen[pat_now] = 127;
    store_dirty = 1, store_at = millis();
    want_all = 1;
  } else if (is_seq(page)) {
    draw_step(i);
    draw_step(rec_pos);
  }
}

void loop(void) {
  static uint8_t held[KEY_COUNT];
  static uint8_t save_pending, save_now, shown_play = 0xFF; /* save_now: YES was pressed (DLG_*): written at once, whatever sounds */
  static int8_t shown_pos = -1;
  static uint8_t shown_skip;
  static int shown_bpm;
  static uint32_t bpm_at;
  static uint8_t shown_pat;
  static uint32_t scope_at;
  int base = KEY_FIRST_NOTE + 12 * store.octave;
  uint8_t st, d1, d2;
  int shift = button_held(BTN_SEL); /* SEL held: SHIFT (fine knobs; SAVE PRESETS REC do their other things) */

  if (splash_on) { /* the start screen: until it ends, or anything is touched (which then works as usual) */
    if (splash_touched() || millis() - splash_t0 >= SPL_END) {
      splash_on = 0;
      want_all = 1;
    } else {
      while (midi_read(&st, &d1, &d2)) { /* notes still play */
        uint8_t t = st & 0xF0;
        if (t == 0x90 && d2) {
          note_on(d1, d2);
        } else if (t == 0x80 || t == 0x90) {
          note_off(d1);
        }
      }
      splash_frame();
      return;
    }
  }

  /* FX: tapped, the effect's page; held, the keys pick (chord, pattern ...) and the screen shows which is which */
  static uint8_t fx_down, fx_used;
  static uint32_t fx_at;
  if (button_pressed(BTN_FX) && !save_dlg) {
    fx_down = 1, fx_used = 0, fx_at = millis();
  }
  if (fx_down && save_dlg) { /* SAVE while it is held: the dialog has the screen */
    fx_down = 0, keymap_on = 0, want_all = 1;
  }
  int fx_keys = fx_down; /* (a key in the pass that lets FX go still counts) */
  if (fx_down && !keymap_on && button_held(BTN_FX) && millis() - fx_at >= FX_TAP_MS) {
    keymap_on = 1, warn_on = 0, toast_on = 0, want_all = 1;
  }

  /* SEL alone, pressed and let go, is a rest while recording: not when it was SHIFT for something */
  static uint8_t sel_alone;
  if (button_pressed(BTN_SEL)) {
    sel_alone = rec_on && !save_dlg;
  }
  if (sel_alone) {
    for (int e = 0; e < ENC_COUNT; e++) {
      sel_alone = sel_alone && !encoder(e);
    }
    for (int b = 0; b < BTN_COUNT; b++) {
      sel_alone = sel_alone && (b == BTN_SEL || !button_pressed(b));
    }
    for (int k = 0; k < KEY_COUNT; k++) {
      sel_alone = sel_alone && !key_pressed(k);
    }
  }

  /* notes from the keys and MIDI; while step recording, a key is also the next step */
  for (int k = 0; k < KEY_COUNT; k++) {
    if (key_pressed(k) && fx_keys) {
      keymap_press(k);
      fx_used = 1, held[k] = 0xFF;
      if (button_held(BTN_FX) && !keymap_on) {
        keymap_on = 1, warn_on = 0, toast_on = 0;
      }
    } else if (key_pressed(k)) {
      held[k] = (uint8_t)(base + k);
      note_on(held[k], 100);
      midi_send(0x90, held[k], 100);
      if (rec_on) {
        rec_step(held[k]);
      }
    }
    if (key_released(k) && held[k] != 0xFF) {
      note_off(held[k]);
      midi_send(0x80, held[k], 0);
    }
  }
  if (fx_down && !button_held(BTN_FX)) { /* let go: nothing picked and not held for long, the effect's page */
    if (!fx_used && !keymap_on && page != PG_FX) {
      page = PG_FX;
      want_all = 1;
    }
    want_all |= keymap_on;
    fx_down = 0, keymap_on = 0;
  }
  while (midi_read(&st, &d1, &d2)) {
    uint8_t t = st & 0xF0;
    if (t == 0x90 && d2) {
      note_on(d1, d2);
    } else if (t == 0x80 || t == 0x90) {
      note_off(d1);
    } else if (t == 0xE0) {
      bend = (int32_t)((d2 << 7) | d1) - 8192;
    } else if (t == 0xD0) {
      after = d1; /* channel pressure: the matrix's AFTER */
    } else if (t == 0xB0 && d1 == 1) {
      modwh = d2; /* the mod wheel: the matrix's MODWH */
    } else if (t == 0xB0 && (d1 == 74 || d1 == 71)) {
      patch.p[PG_MAIN][d1 == 74 ? 2 : 3] = d2;
      modified = 1;
      if (page == PG_MAIN || page == PG_FILT) {
        draw_knob(d1 == 74 ? 2 : 3);
        want_scope |= page == PG_FILT;
      }
    }
  }

  /* pages; ARP also turns the arpeggiator on and off (on its own page: the press only toggles it) */
  for (int t = 0; t < TABS; t++) {
    int p = TAB_PAGE[t];
    if (!button_pressed(PGBTN[p]) || save_dlg || keymap_on) { /* (a dialog waits for its answer) */
      continue;
    }
    if (p == PG_MAIN && page == PG_MAIN) { /* HOME again: the filter; and back */
      p = PG_FILT;
    }
    if (p == PG_ENV && page == PG_FENV && shift) { /* SEL + ENV there: the same as ENV again */
      if (patch.fown) {
        patch.fown = patch.fenv[0] = patch.fenv[1] = patch.fenv[2] = patch.fenv[3] = 0;
        modified = 1;
        want_all = 1;
      }
      continue;
    }
    if (p == PG_ENV && page == PG_ENV) { /* ENV again: the filter's; and back */
      p = PG_FENV;
    }
    if (p == PG_LFO && shift) { /* SEL + LFO: the other LFO */
      p = page == PG_LFOB ? PG_LFO : page == PG_SHP1 ? PG_SHPB : page == PG_SHPB ? PG_SHP1 : PG_LFOB;
    } else if (p == PG_LFO) { /* LFO again: its shape, the second one, its shape; and round */
      p = page == PG_LFO ? PG_SHP1 : page == PG_SHP1 ? PG_LFOB : page == PG_LFOB ? PG_SHPB : PG_LFO;
    }
    if (p == PG_GLO && page == PG_GLO) { /* GLO again: the output level; and back */
      p = PG_OUT;
#if LOAD_METER
      load_max = 0;
#endif
    } else if (p == PG_GLO && page == PG_OUT) { /* and again: TEMPO RANGE */
      p = PG_TMPO;
    }
    if (p == PG_SEQ) {
      p = page == PG_SEQ && !(store.arp_on & ARP_ON) ? PG_SEQ2 : PG_SEQ; /* SEQ again: its second page; and back */
      arp_off();
    }
    if (p == PG_ARP && shift) { /* SHIFT + ARP: LATCH */
      latch_switch();
      draw_header();
    } else if (p == PG_ARP && (page == PG_ARP || !(store.arp_on & ARP_ON))) {
      arp_switch();
      draw_header();
    }
    if (p != page) {
      int scope_page = p == PG_MAIN || p == PG_GLO || p == PG_ARP, was_scope = page == PG_MAIN || page == PG_GLO || page == PG_ARP;
      int mid = !(scope_page && was_scope); /* the middle changes: the scope, ENV, LFO, the matrix or the steps */
      page = (uint8_t)p;
      if (mid) {
        want_all = 1; /* the middle changes: the scope, the matrix or the steps */
      } else {
        draw_tabs();
        for (int k = 0; k < 4; k++) {
          draw_knob(k);
        }
      }
    }
  }

  if (arp_tempo != (shift && page == PG_ARP)) { /* SEL on the ARP page: KNOB2 turns from RATE to TEMPO, and back */
    arp_tempo = !arp_tempo;
    if (page == PG_ARP) {
      draw_knob(1);
    }
  }

  /* the four knobs: on the matrix page ROUTE SOURCE DEST AMOUNT */
  if (page == PG_MTX && !save_dlg && !keymap_on) {
    int32_t e0 = encoder(ENC_KNOB1), e1 = encoder(ENC_KNOB2), e2 = encoder(ENC_KNOB3);
    int32_t e3 = shift ? encoder(ENC_KNOB4) : accel(ENC_KNOB4, encoder(ENC_KNOB4)); /* SHIFT: one a detent */
    int r = clamp(route + e0, 0, ROUTES - 1); /* the route first: turns in the same pass go to the new one */
    uint8_t *m = patch.mtx[r];
    int s = e1 ? step_in(SORDER, S_COUNT, m[0], e1) : m[0], d = e2 ? step_in(DORDER, D_COUNT, m[1], e2) : m[1];
    int a = e3 ? clamp(amt(m) + e3, -127, 127) : amt(m), edit = s != m[0] || d != m[1] || a != amt(m);
    if (r != route || edit) {
      route = (uint8_t)r;
      if (edit) {
        m[0] = (uint8_t)s, m[1] = (uint8_t)d, m[2] = (uint8_t)a;
        if (!modified) {
          modified = 1;
          draw_header();
        }
      }
      draw_matrix();
      for (int k = 0; k < 4; k++) {
        draw_knob(k);
      }
    }
  }
  for (int k = 0; k < 4 && page != PG_MTX && !save_dlg && !keymap_on; k++) {
    if (page == PG_TMPO) { /* LOW up to TEMPO, HIGH from there; BY; EVERY */
      int32_t det = encoder(ENC_KNOB1 + k);
      int t = seq_bpm(store.seq[0]), by = range_by(), ev = range_every(), was = store.rng[k > 2 ? 2 : k];
      if (k < 2) {
        det = shift ? det : accel(ENC_KNOB1 + k, det);
      }
      if (!det) {
        continue;
      }
      if (k < 2) {
        store.rng[k] = (uint8_t)((k ? clamp(range_hi() + det, t, 240) - t : t - clamp(range_lo() + det, 40, t)) ^ 10);
      } else {
        by = k == 2 ? clamp(by + det, 0, TB_COUNT - 1) : by, ev = k == 3 ? clamp(ev + det, 0, AEVERYS - 1) : ev;
        store.rng[2] = (uint8_t)(by | (ev ^ 2) << 4);
      }
      if (was != store.rng[k > 2 ? 2 : k]) {
        store_dirty = 1, store_at = millis();
        clock_setup();
        draw_knob(k);
        want_scope = 1;
      }
      continue;
    }
    if (page == PG_SEQ2) { /* CHANCE ROTATE RATCHET OCTAVE */
      int32_t det = encoder(ENC_KNOB1 + k);
      int was = k == 0 ? pat_chance(pat_now) : k == 1 ? pat_rot(pat_now) : store.orn[pat_now][k - 2];
      int to = k == 1 ? clamp(was + det, 0, seq_len(store.patlen[pat_now]) - 1) : clamp(was + (shift ? det : accel(ENC_KNOB1 + k, det)), 0, 100);
      if (det && to != was) {
        if (k == 0) {
          pat_set_chance(pat_now, to);
        } else if (k == 1) {
          pat_set_rot(pat_now, to);
          draw_seq();
        } else {
          store.orn[pat_now][k - 2] = (uint8_t)to;
        }
        store_dirty = 1, store_at = millis();
        draw_knob(k);
      }
      continue;
    }
    if ((page == PG_LFO || page == PG_LFOB) && (k == 1 || k == 2)) { /* DEPTH DEST: this LFO's first route's */
      int32_t det = encoder(ENC_KNOB1 + k);
      int w = lfo_of(page), r = lfo_route(w);
      if (!det || (r < 0 && k == 1 && det < 0)) {
        continue;
      }
      if (r < 0) { /* none yet: a free one */
        for (r = 0; r < ROUTES && patch.mtx[r][0] != S_OFF; r++) {
        }
        if (r == ROUTES) {
          toast("ALL 8 ROUTES IN USE", 0);
          want_all = 1;
          continue;
        }
        patch.mtx[r][1] = D_TIMBRE, patch.mtx[r][2] = 0, patch.mtx[r][0] = w ? S_LFO2 : S_LFO;
        det = k == 2 ? det - (det > 0) : det; /* (the first detent finds the first) */
      }
      uint8_t *m = patch.mtx[r];
      if (k == 1) { /* it stops at 0; one the matrix turned round stays so */
        int a = amt(m);
        m[2] = (uint8_t)clamp(a + (shift ? det : accel(ENC_KNOB2, det)), a < 0 ? -127 : 0, 127);
      } else {
        m[1] = (uint8_t)step_in(DORDER, D_COUNT, m[1], det);
      }
      if (!modified) {
        modified = 1;
        draw_header();
      }
      draw_knob(1), draw_knob(2);
      want_scope = 1;
      continue;
    }
    uint8_t *pv = knob_val(page, k);
    int32_t det = encoder(ENC_KNOB1 + k);
    if (arp_tempo && k == 1) { /* (EXT: the tempo comes in, nothing to turn) */
      int t = store.seq[3] >= 64 ? store.seq[0] : clamp(store.seq[0] + accel(ENC_KNOB2, det), 0, 127);
      if (t != store.seq[0]) {
        store.seq[0] = (uint8_t)t;
        store_dirty = 1, store_at = millis();
        clock_setup();
        draw_knob(1);
      }
      continue;
    }
    if (page == PG_SEQ && k == 3) { /* DIR, one a detent */
      int was = pat_dir(pat_now), d = clamp(was + det, 0, W_COUNT - 1);
      if (d != was) {
        pat_set_dir(pat_now, d);
        store_dirty = 1, store_at = millis();
        draw_knob(3);
      }
      continue;
    }
    int v = pv ? knob_turn(page, k, *pv, det, shift) : 0;
    if (!pv || v == *pv) {
      continue;
    }
    int was = *pv;
    if (page == PG_FENV && !patch.fown) { /* the first turn: its own from here, starting from ENV's */
      for (int j = 0; j < 4; j++) {
        patch.fenv[j] = patch.p[PG_ENV][j];
      }
      patch.fown = 1, pv = &patch.fenv[k];
    }
    *pv = (uint8_t)v;
    draw_knob(k);
    if (page == PG_OUT && k == 1) { /* SYNC */
      store_dirty = 1, store_at = millis();
      clock_setup();
      continue;
    }
    if (page == PG_OUT) { /* kept in flash, for every preset */
      save_pending = 1;
      draw_header();
      want_scope = 1;
      continue;
    }
    if (page == PG_ARP || page == PG_SEQ) { /* not the sound: kept by itself, a moment after the last turn */
      store_dirty = 1, store_at = millis();
      if (page == PG_SEQ) {
        if (k == 0) {
          clock_setup();
        }
        if (k == 1 && seq_len(was) != seq_len(v)) {
          draw_seq();
        }
      }
      continue;
    }
    if (!modified) {
      modified = 1;
      draw_header();
    }
    if (page == PG_MAIN && k == 0 && is_chip(patch.engine)) {
      draw_knob(1); /* COLOR's name follows the wave */
    }
    if (page == PG_MAIN && k < 2) {
      icon_knob = 1, icon_knob_at = millis();
    }
    if ((page == PG_MAIN && k < 2) || page == PG_ENV || page == PG_FENV || is_lfo(page)) {
      want_scope = 1;
    }
    if (page == PG_FILT && k != 1) {
      want_scope = 1; /* the curve */
    }
    if (page == PG_FX) {
      want_scope = 1;
      if (k == 0) { /* TYPE: the other knobs are named after it */
        draw_header();
        for (int j = 1; j < 4; j++) {
          draw_knob(j);
        }
      }
    }
    if (page == PG_GLO && k == 0 && (was >> 5) != (v >> 5)) {
      draw_header();
    }
  }

  /* engine, chord (the last one: POLY), preset, octave */
  int32_t de = encoder(ENC_SELECT), dc = encoder(ENC_ALGORITHM), dp = keymap_on ? 0 : encoder(ENC_PRESETS);
  /* every detent counts, even several in one pass */
  if (de) {
    patch.engine = (uint8_t)(((patch.engine + de) % E_COUNT + E_COUNT) % E_COUNT);
    modified = 1;
    add_a = -1;
    want_all = 1;
    icon_heard = icon_knob = 0; /* its icon, unless a note sounds */
  }
  if (dc) {
    patch.chord = (uint8_t)(((patch.chord + dc) % CHORD_COUNT + CHORD_COUNT) % CHORD_COUNT);
    modified = 1;
    draw_header();
    want_all |= keymap_on;
  }
  int sel = button_pressed(BTN_SEL);
  if (save_dlg) { /* a dialog: PRESETS picks where to (SAVE, COPY), SEL says no, 15 s with nothing says no too */
    if (dp && (save_dlg == DLG_SAVE || save_dlg == DLG_COPY)) {
      int of = save_dlg == DLG_SAVE ? PRESETS_N : PATS;
      save_to = (uint8_t)(((save_to + dp) % of + of) % of);
      save_dlg_at = millis();
      draw_save_dlg();
      dp = 0;
    }
    if (sel || millis() - save_dlg_at > SAVE_DLG_MS) {
      save_dlg = 0;
      sel = 0;
      want_all = 1;
    }
  }
  if (toast_on && millis() - toast_at > TOAST_MS) {
    toast_on = 0;
    want_all = 1;
  }
  if (dp && shift) { /* SHIFT + PRESETS: on the SEQ page, copy the pattern (where to: the dialog) */
    if (is_seq(page) && !rec_on && !save_dlg) {
      save_dlg = DLG_COPY;
      save_to = (uint8_t)((pat_now + dp) & (PATS - 1));
      save_dlg_at = millis();
      warn_on = 0, toast_on = 0;
      want_all = 1;
    }
    dp = 0;
  }
  if (dp && is_seq(page) && !rec_on) { /* on the SEQ page PRESETS picks the pattern (1..16) */
    pat_next = (uint8_t)((pat_next + dp) & (PATS - 1));
    store.cur_pat = pat_next;
    store_dirty = 1, store_at = millis();
    draw_header();
    dp = 0;
  }
  if (dp && !is_seq(page)) {
    if (modified && !warn_on) { /* unsaved: the first turn only warns (SAVE keeps the sound, a second turn drops it) */
      warn_on = 1, warn_at = millis();
      draw_warn();
    } else {
      warn_on = 0;
      store.slot = (uint8_t)(((store.slot + dp) % PRESETS_N + PRESETS_N) % PRESETS_N);
      load_slot();
      add_a = -1;
      want_all = 1;
    }
  }
  if (warn_on && millis() - warn_at >= WARN_MS) { /* not turned again: the warning goes, the sound stays */
    warn_on = 0;
    want_all = 1;
  }
  if (sel_alone && button_released(BTN_SEL)) { /* recording: a rest (else SEL alone does nothing: it is SHIFT) */
    sel_alone = 0;
    if (rec_on) {
      rec_step(0);
    }
  }
  int oct = clamp(store.octave + button_pressed(BTN_OCT_UP) - button_pressed(BTN_OCT_DOWN), -2, 2);
  if (oct != store.octave) {
    store.octave = (int8_t)oct;
    draw_header();
  }
  if (button_pressed(BTN_SAVE)) {
    if (!save_dlg) { /* the first press asks: SAVE where to (this preset unless PRESETS says another); SHIFT: the
                      * factory sound */
      save_dlg = shift ? DLG_FACTORY : DLG_SAVE;
      save_to = store.slot;
      save_dlg_at = millis();
      warn_on = 0;
      toast_on = 0;
      want_all = 1;
    } else { /* SAVE again: yes */
      switch (save_dlg) {
        case DLG_SAVE: /* the sound into the slot, which becomes the one playing */
          store.patches[save_to] = patch;
          store.slot = save_to;
          modified = 0;
          save_now = DLG_SAVE, saved_to = save_to;
          break;
        case DLG_FACTORY: /* this slot's factory sound, unsaved (SAVE keeps it) */
          patch = FACTORY[store.slot];
          lfo_routes(&patch);
          modified = 1;
          add_a = -1;
          toast("FACTORY SOUND, UNSAVED", 0);
          break;
        case DLG_COPY: /* the pattern's steps, DIR and length */
          for (int i = 0; i < STEPS; i++) {
            store.pat[save_to][i] = store.pat[pat_now][i];
          }
          store.patlen[save_to] = store.patlen[pat_now];
          store.orn[save_to][0] = store.orn[pat_now][0], store.orn[save_to][1] = store.orn[pat_now][1];
          save_now = DLG_COPY, saved_to = save_to;
          break;
        case DLG_CLEAR:
          for (int i = 0; i < STEPS; i++) {
            pat_set(pat_now, i, 0);
          }
          save_now = DLG_CLEAR;
          break;
        default:
          break;
      }
      save_dlg = 0;
      want_all = 1;
    }
  }

  /* the sequencer: PLAY starts and stops it (with EXT, the clock coming in does too); REC records steps */
  if (button_pressed(BTN_PLAY)) {
    if (rec_on) { /* (recording ends first) */
      rec_on = 0;
      if (rec_pos) {
        store.patlen[pat_now] = (uint8_t)len_val(rec_pos);
      }
      store_dirty = 1, store_at = millis();
      want_all = 1;
    }
    seq_play ? clock_stop() : clock_start();
  }
  if (button_pressed(BTN_REC) && shift && !rec_on && !save_dlg) { /* SHIFT + REC: empty the pattern (it asks) */
    save_dlg = DLG_CLEAR;
    save_dlg_at = millis();
    warn_on = 0, toast_on = 0;
    want_all = 1;
  } else if (button_pressed(BTN_REC) && !save_dlg) {
    if (!rec_on && !seq_play) { /* from step 1; each key a step, SEL a rest, REC again to end */
      rec_on = 1, rec_pos = 0;
      arp_off();
      if (page != PG_SEQ) {
        page = PG_SEQ;
      }
      want_all = 1;
    } else if (rec_on) {
      rec_on = 0;
      if (rec_pos) { /* the length: the steps entered */
        store.patlen[pat_now] = (uint8_t)len_val(rec_pos);
      }
      store_dirty = 1, store_at = millis();
      want_all = 1;
    }
  }
  if (store_dirty && millis() - store_at > 2000) { /* ARP, SEQ, the steps: kept a while after the last change */
    store_dirty = 0;
    save_pending = 1;
  }
  /* writing stalls the sound for some 60 ms, so it is faded out first. What was asked for with YES: at once. What is kept
   * by the way (ARP, SEQ, OUT, the steps): only when silent; a long tail gets 8 s to die away */
  static uint32_t save_from;
  int quiet = save_pending && env_idle && !gate && !seq_play;
  if (!quiet) {
    save_from = millis();
  }
  if (!hush && (save_now || (quiet && (fx_idle || millis() - save_from > 8000u)))) {
    hush = 1;
  } else if (hush && hushed > 3) { /* (both halves of what is sent out are silent) */
    int bad = settings_save(&store, sizeof store) || settings_check(&store, sizeof store);
    bad = bad && (settings_save(&store, sizeof store) || settings_check(&store, sizeof store)); /* once more */
    hush = 0, save_pending = store_dirty = 0;
    if (save_now) { /* only now: it is in the flash, read again */
      if (bad) {
        toast("NOT SAVED! TRY AGAIN", 0);
        toast_bad = 1;
        modified |= save_now == DLG_SAVE;
      } else if (save_now == DLG_SAVE) {
        toast("SAVED TO P", saved_to + 1);
      } else if (save_now == DLG_COPY) {
        toast("COPIED TO PAT", saved_to + 1);
      } else {
        toast("PATTERN EMPTIED", 0);
      }
      save_now = 0;
      warn_on = 0; /* (one word over the middle at a time) */
      want_all = 1;
    }
  }

  update_add();

  /* the screen: what audio() changed */
  if (shown_play != seq_play) {
    shown_play = seq_play;
    if (shown_play) { /* started by PLAY or over MIDI */
      arp_off();
    }
    draw_header();
  }
  if (shown_pat != pat_now) { /* the pattern changed (at the end of the last one): its steps, the header */
    shown_pat = pat_now;
    want_all |= keymap_on;
    if (is_seq(page) && !overlay()) {
      draw_header();
      draw_seq();
      for (int k = 0; k < 4; k++) {
        draw_knob(k);
      }
      shown_pos = seq_pos;
    }
  }
  if (is_seq(page) && !overlay() && (shown_pos != seq_pos || shown_skip != seq_skip)) {
    int8_t was = shown_pos;
    shown_skip = seq_skip;
    shown_pos = seq_pos;
    if (was >= 0) {
      draw_step(was);
    }
    if (shown_pos >= 0) {
      draw_step(shown_pos);
    }
  }
  if (range_goes() && !overlay() && !want_all && shown_bpm != bpm_now() && millis() - bpm_at > 100) { /* it wanders */
    shown_bpm = bpm_now(), bpm_at = millis();
    if (page == PG_SEQ || page == PG_ARP) {
      draw_knob(page == PG_ARP);
    } else if (page == PG_TMPO) {
      draw_range_now();
    }
  }
  icon_update();
  if (want_all) {
    want_all = want_scope = 0;
    draw_all();
    shown_pos = seq_pos;
  } else if (page == PG_FILT && !overlay() && millis() - scope_at > 50 && (want_scope || eff_cut >> 2 != filt_cut >> 2 || eff_res != filt_res)) {
    want_scope = 0;
    scope_at = millis();
    draw_filter();
  } else if ((page == PG_FX || page == PG_OUT || page == PG_TMPO) && !overlay() && (want_scope || (page == PG_TMPO && range_drawn != tp_w))) {
    want_scope = 0;
    draw_middle();
#if LOAD_METER
  } else if (page == PG_OUT && !overlay() && millis() - scope_at > 250) {
    scope_at = millis();
    draw_load();
#endif
  } else if (is_lfo(page) && !overlay() && millis() - scope_at > 70 &&
             (want_scope || lfo_drawn_w != lfo_hist_w || lfo_drawn_shape != lfo_shape(lfo_shp(&patch, lfo_of(page))[0]))) {
    want_scope = 0;
    scope_at = millis(); /* the LFO's place, ~14 times a second */
    draw_lfo();
  } else if ((page == PG_ENV || page == PG_FENV) && !overlay() && millis() - scope_at > 70 &&
             (want_scope || env_drawn != (page == PG_FENV ? fenv_now : env_now))) {
    want_scope = 0;
    scope_at = millis(); /* the envelope's level, ~14 times a second while it moves */
    draw_env();
  } else if ((page == PG_MAIN || page == PG_GLO || page == PG_ARP) && !overlay() && millis() - scope_at > 70 &&
             (want_scope || eff_a != scope_a || eff_b != scope_b || (icon_on ? icon_now() != icon_shown : is_phys(patch.engine) && cap_ready))) {
    /* the scope follows the modulation, ~14 times a second (a redraw takes ~25 ms to send) */
    scope_at = millis();
    if (icon_on && !want_scope) { /* only what moved */
      draw_icon_dots(icon_now(), 0);
      draw_icon_bars();
    } else {
      want_scope = 0;
      draw_scope();
    }
  }

  /* lights: the page, the octave, ARP, PLAY on the beat, REC, SAVE while unsaved, the keys sounding */
  for (int t = 0; t < TABS; t++) {
    int p = TAB_PAGE[t];
    led_button(PGBTN[p], p == PG_ARP ? store.arp_on & ARP_ON /* on or off, also on its own page */
                                     : p == page || (p == PG_LFO && is_lfo(page)) || (p == PG_SEQ && is_seq(page)) || (p == PG_GLO && (page == PG_OUT || page == PG_TMPO)) ||
                                           (p == PG_MAIN && page == PG_FILT) || (p == PG_ENV && page == PG_FENV));
  }
  led_button(BTN_OCT_DOWN, store.octave < 0);
  led_button(BTN_OCT_UP, store.octave > 0);
  led_button(BTN_SAVE, modified && (millis() & 512));
  led_button(BTN_FX, fx_type(patch.fx[0]) || page == PG_FX || keymap_on);
  led_button(BTN_SEL, shift || save_dlg); /* SHIFT held, or a dialog waiting for its answer */
  led_button(BTN_PLAY, seq_play ? beat_led : 0);
  led_button(BTN_REC, rec_on && (millis() & 256));
  uint32_t lit = 0;
  int poly = is_poly();
  for (int w = 0; w < VOICES; w++) {
    if (!snd_on[w]) {
      continue;
    }
    int nt[4], n = 1;
    nt[0] = snd_note[w];
    if (!poly) {
      n = chord_notes(snd_note[w], patch.chord, patch.p[PG_GLO][0] >> 5, nt);
    }
    for (int j = 0; j < n; j++) {
      if (nt[j] >= base && nt[j] < base + KEY_COUNT) {
        lit |= 1u << (nt[j] - base);
      }
    }
  }
  if (keymap_on) {
    lit = keymap_lit();
  }
  for (int k = 0; k < KEY_COUNT; k++) {
    led_key(k, lit >> k & 1);
  }
}
