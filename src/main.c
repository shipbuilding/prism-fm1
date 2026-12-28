/* PRISM: a multi-engine chord voice for the M-VAVE FM-1, made with foma.
 *
 * MONO: one key plays a chord of up to four notes. POLY (the last "chord"): four voices, a key each, each with
 * its own envelope and filter. Eight engines, a resonant filter, an ADSR, an LFO, a modulation matrix, glide,
 * drive, an arpeggiator and a 16-step sequencer. Eight presets, kept in flash.
 *
 *   keys / MIDI in   MONO: the root note (last note wins; notes held = legato). POLY: a voice a note
 *   SELECT           the engine: WAVE SUPER VA FM ADD CHIP CHIPARP (CHIP: 8-bit, its chord as a 50 Hz arpeggio) FORMANT (vowels)
 *   ALGORITHM        the chord (16 kinds), then POLY
 *   ARP              the arpeggiator on (and its page); on its page: off.  MODE RATE OCTAVE GATE
 *   SEQ              the sequencer's page: 16 steps.  TEMPO LENGTH GATE SYNC (INT / EXT: MIDI clock)
 *   PLAY / REC       start / stop; step recording (each key a step, SEL a rest, REC to end)
 *   PRESETS          the preset slot (1..8); SAVE stores the sound in it, SEL goes back to the factory sound
 *   HOME ENV LFO GLO the page the four knobs edit
 *     HOME   TIMBRE  COLOR   CUTOFF  RESO     (TIMBRE / COLOR: what each engine calls them)
 *            HOME again: the filter, TYPE (LP12 LP24 BP HP COMB) ENV>F CUTOFF RESO
 *     ENV    ATTACK  DECAY   SUSTAIN RELEASE
 *     LFO    RATE    DEPTH   TARGET  ENV>F    (TARGET: timbre, color, cutoff, pitch)
 *     GLO    INVERT  WIDTH   GLIDE   DRIVE
 *     MTX    ROUTE   SOURCE  DEST    AMOUNT   (EDIT: the modulation matrix, 4 routes)
 *            sources       LFO S&H ENV VELO KEY MODWH AFTER RAND
 *            destinations  TIMBRE COLOR CUTOFF RESO PITCH(+-12) AMP WIDTH LFORATE
 *            GLO again: OUTPUT, LINE (audio gear) or MOD (+12 dB, limited, for a modular rig)
 *   OCT- OCT+        octave
 *   FX (a tap)       the effect's page: TYPE (OFF DELAY REVERB SHIMMER), TIME, FEEDBACK / DECAY, MIX; lit while one is on
 *   FX held + a key  white: the chord (16); black: pattern 1..8, POLY, ARP, LATCH
 *   MIDI             CC 74 cutoff, CC 71 resonance; CC 1 (mod wheel) and channel pressure feed the matrix;
 *                    pitch bend +-2
 *
 * The chip has no FPU: everything here is integers (Q15 levels, 32-bit phases). */
#include "fm1.h"

/* ================================================================ data */

enum { E_WAVE, E_SUPER, E_VA, E_FM, E_ADD, E_CHIP, E_CHIPARP, E_FORMANT, E_COUNT }; /* saved by number: new ones go last */
static const char *const ENAME[E_COUNT] = {"WAVE", "SUPER", "VA", "FM", "ADD", "CHIP", "CHIPARP", "FORMANT"};
static const uint16_t ECOLOR[E_COUNT] = {RGB(90, 200, 255),  RGB(255, 110, 190), RGB(255, 170, 60), RGB(130, 255, 140),
                                         RGB(190, 150, 255), RGB(230, 255, 90),  RGB(90, 255, 220), RGB(255, 95, 80)};
static const char *const ELABEL[E_COUNT][2] = {{"MORPH", "WARP"},   {"DETUNE", "MIX"}, {"PWM", "DETUNE"}, {"INDEX", "RATIO"},
                                               {"BRIGHT", "ODD"},   {"WAVE", "COLOR"}, {"WAVE", "COLOR"},
                                               {"VOWEL", "SIZE"}};
static int is_chip(int e) { return e == E_CHIP || e == E_CHIPARP; }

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
enum { PG_MAIN, PG_ENV, PG_LFO, PG_GLO, PG_LFO2, PG_COUNT, PG_MTX = PG_COUNT, PG_ARP, PG_SEQ, PG_OUT, PG_FX, PG_FILT, NPAGES };
static const char *const PGNAME[NPAGES] = {"HOME", "ENV", "LFO", "GLO", "LFO2", "MTX", "ARP", "SEQ", "OUT", "FX", "FILT"};
static const uint8_t PGBTN[NPAGES] = {BTN_HOME, BTN_ENV, BTN_LFO, BTN_GLO, BTN_LFO, BTN_EDIT, BTN_ARP, BTN_SEQ, BTN_GLO, BTN_FX, BTN_HOME};
/* the tabs on the screen: LFO2 is the LFO's second page (LFO again), on the LFO tab */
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
static const char *const SL[4] = {"TEMPO", "LENGTH", "GATE", "SYNC"};
static int arp_mode(int v) { return v * A_COUNT >> 7; }
static int arp_rate(int v) { return v * RATES >> 7; }
static int arp_oct(int v) { return (v >> 5) + 1; }
static int seq_bpm(int v) { return 40 + v * 200 / 127; }
static int seq_len(int v) { return 1 + v * (STEPS - 1) / 127; }
static int len_val(int n) { return ((n - 1) * 127 + STEPS - 2) / (STEPS - 1); } /* the knob value for n steps */
static int gate_q8(int v) { return 13 + v * 243 / 127; } /* 5 % .. 100 % (100 %: legato) */

/* the effect: TYPE TIME FEEDBACK MIX, 0..127 each, in the patch */
enum { F_OFF, F_DELAY, F_REVERB, F_SHIMMER, F_COUNT };
static const char *const FNAME[F_COUNT] = {"OFF", "DELAY", "REVERB", "SHIMMER"};
static const char *const FLABEL[F_COUNT][4] = {{"TYPE", "TIME", "FEEDBK", "MIX"},
                                               {"TYPE", "TIME", "FEEDBK", "MIX"},
                                               {"TYPE", "PREDLY", "DECAY", "MIX"},
                                               {"TYPE", "OCTAVE", "DECAY", "MIX"}};
#define DTIMES 10 /* DELAY's TIME: a note's length at the tempo */
static const uint8_t DT_TICKS[DTIMES] = {3, 4, 6, 8, 9, 12, 16, 18, 24, 36};
static const char *const DT_S[DTIMES] = {"1/32", "1/16T", "1/16", "1/8T", "1/16.", "1/8", "1/4T", "1/8.", "1/4", "1/4."};
static int fx_type(int v) { return v * F_COUNT >> 7; }
static int fx_dtime(int v) { return v * DTIMES >> 7; }

/* the filter's type: saved by number, new ones go last. LP12 is what every preset had up to 1.3 */
enum { FT_LP12, FT_LP24, FT_BP, FT_HP, FT_COMB, FT_COUNT };
static const char *const FTNAME[FT_COUNT] = {"LP12", "LP24", "BP", "HP", "COMB"};

/* ---- the modulation matrix: 4 routes, each a source, a destination and an amount (64 = none) */
enum { S_OFF, S_LFO, S_SH, S_ENV, S_VELO, S_KEY, S_MODWH, S_AFTER, S_RAND, S_COUNT };
static const char *const SNAME[S_COUNT] = {"OFF", "LFO", "S&H", "ENV", "VELO", "KEY", "MODWH", "AFTER", "RAND"};
enum { D_TIMBRE, D_COLOR, D_CUTOFF, D_RESO, D_PITCH, D_AMP, D_WIDTH, D_LFORATE, D_COUNT };
static const char *const DNAME[D_COUNT] = {"", "", "CUTOFF", "RESO", "PITCH", "AMP", "WIDTH", "LFORATE"};
#define ROUTES 4
static const char *const PLABEL[PG_COUNT][4] = {{"", "", "CUTOFF", "RESO"},
                                                {"ATTACK", "DECAY", "SUSTAIN", "RELEASE"},
                                                {"RATE", "DEPTH", "TARGET", "ENV>F"},
                                                {"INVERT", "WIDTH", "GLIDE", "DRIVE"},
                                                {"SHAPE", "KEYSYNC", "PHASE", "FADE"}};
enum { T_TIMBRE, T_COLOR, T_CUTOFF, T_PITCH };
static const char *const TNAME[4] = {"TIMB", "COLR", "CUT", "PTCH"};

typedef struct {
  uint8_t engine, chord;
  uint8_t p[PG_COUNT][4];   /* 0..127 each (LFO2: SHAPE KEYSYNC PHASE FADE) */
  uint8_t mtx[ROUTES][3];   /* source, destination, amount (0..127, 64 = none) */
  uint8_t fx[4];            /* the effect: TYPE TIME FEEDBACK MIX */
  uint8_t ftype;            /* the filter's type, FT_* (0, LP12, where nothing is said) */
} patch_t;

/* the four 2-bit choices (LFO target, inversion) sit in the middle of their quarter: 16 48 80 112.
 * Matrix amounts: 64 + n, n -64..+63 */
#define R(s, d, n) {s, d, 64 + (n)}
#define NONE R(S_OFF, D_TIMBRE, 0)
#define NOFX {16, 96, 64, 50} /* OFF; what TYPE finds: 1/8., half way, a little less than half */
static const patch_t FACTORY[8] = { /* one an engine, in SELECT's order, each like its icon */
    /*  engine  chord   HOME{A,B,cut,res}   ENV{a,d,s,r}       LFO{rate,depth,tgt,env>f}  GLO{inv,width,glide,drive}
     *  LFO2{shape,keysync,phase,fade}: shapes SINE 9 TRI 27 SAW+ 45 SAW- 64 SQUARE 82 S&H 100 SMOOTH 118;
     *  keysync FREE 16, KEY 100 */
    /* 1 the sea: a slow swell, the LFO rolls the wavetable and the filter together */
    {E_WAVE, 9, {{40, 0, 90, 20}, {30, 70, 100, 80}, {38, 30, 16, 10}, {16, 90, 0, 10}, {9, 16, 0, 0}},
     {R(S_ENV, D_TIMBRE, 40), R(S_MODWH, D_TIMBRE, 30), R(S_LFO, D_CUTOFF, 20), NONE}, {80, 20, 90, 45}}, /* REVERB */
    /* 2 the star: a bright chord that twinkles off, the mod wheel opens the detune */
    {E_SUPER, 12, {{55, 90, 118, 10}, {0, 72, 50, 70}, {80, 10, 112, 20}, {16, 110, 0, 10}, {9, 100, 0, 60}},
     {R(S_MODWH, D_TIMBRE, 40), R(S_VELO, D_CUTOFF, 20), NONE, NONE}, {112, 100, 90, 55}}, /* SHIMMER */
    /* 3 the little synth: a round, bouncing pluck in octaves; velocity opens it */
    {E_VA, 1, {{25, 28, 44, 50}, {0, 50, 32, 28}, {70, 0, 80, 100}, {16, 40, 0, 30}, {27, 16, 0, 0}},
     {R(S_VELO, D_CUTOFF, 24), R(S_ENV, D_TIMBRE, 24), NONE, NONE}, {48, 70, 40, 30}}, /* DELAY 1/8 */
    /* 4 the bell: struck once, the index falls as it rings away, high notes are darker */
    {E_FM, 8, {{20, 37, 127, 0}, {0, 98, 0, 98}, {60, 3, 16, 0}, {48, 90, 0, 10}, {9, 16, 0, 0}},
     {R(S_ENV, D_TIMBRE, 14), R(S_VELO, D_TIMBRE, 8), R(S_KEY, D_TIMBRE, -20), NONE}, {112, 60, 90, 55}}, /* SHIMMER */
    /* 5 the stack: harmonics pile up one on another as the note is held; the mod wheel takes the even ones out */
    {E_ADD, 3, {{8, 0, 127, 0}, {78, 60, 127, 45}, {84, 10, 112, 0}, {16, 60, 0, 25}, {9, 16, 0, 50}},
     {R(S_ENV, D_TIMBRE, 46), R(S_MODWH, D_COLOR, 63), R(S_AFTER, D_TIMBRE, 20), NONE}, {80, 10, 90, 45}}, /* REVERB */
    /* 6 the robot: short square steps, each with a little hop in its pitch */
    {E_CHIP, 0, {{40, 20, 127, 0}, {0, 64, 0, 24}, {70, 0, 48, 0}, {16, 0, 0, 30}, {27, 16, 0, 0}},
     {R(S_ENV, D_PITCH, 6), R(S_MODWH, D_COLOR, 50), NONE, NONE}, {48, 57, 40, 28}}, /* DELAY 1/16. */
    /* 7 the stairs: a major chord up its steps, a note each 1/50 s; the LFO sweeps the pulse width */
    {E_CHIPARP, 4, {{40, 30, 127, 0}, {0, 60, 90, 30}, {60, 40, 48, 0}, {16, 50, 0, 20}, {27, 16, 0, 0}},
     {R(S_MODWH, D_COLOR, 40), NONE, NONE, NONE}, {48, 70, 55, 38}}, /* DELAY 1/8 */
    /* 8 the talker: a syllable each cycle of the LFO, the mouth opening as it gets louder, from another vowel
     * each time (S&H, which changes where it is quietest); the mod wheel makes it talk faster */
    {E_FORMANT, 0, {{44, 60, 127, 0}, {4, 60, 120, 45}, {80, 18, 112, 0}, {16, 0, 10, 10}, {27, 100, 0, 0}},
     {R(S_LFO, D_AMP, 46), R(S_LFO, D_TIMBRE, -24), R(S_SH, D_TIMBRE, 26), R(S_MODWH, D_LFORATE, 20)}, {80, 20, 60, 22}}, /* REVERB */
};
/* 1.2's: a preset still like one of these is nobody's own, and becomes the new one */
static const patch_t FACTORY_12[8] = {
    {E_WAVE, 9, {{40, 0, 96, 30}, {20, 70, 90, 70}, {50, 30, 16, 20}, {16, 80, 0, 20}, {27, 16, 0, 0}},
     {R(S_ENV, D_TIMBRE, 40), R(S_MODWH, D_TIMBRE, 30), R(S_KEY, D_CUTOFF, 16), NONE}, {80, 20, 70, 34}},
    {E_SUPER, 4, {{70, 90, 110, 10}, {10, 60, 110, 60}, {60, 10, 112, 0}, {16, 100, 10, 30}, {9, 100, 0, 70}},
     {R(S_MODWH, D_TIMBRE, 40), R(S_VELO, D_CUTOFF, 20), NONE, NONE}, {48, 96, 50, 50}},
    {E_VA, 0, {{20, 30, 50, 70}, {0, 50, 40, 30}, {70, 0, 80, 90}, {16, 0, 20, 60}, {27, 16, 0, 0}},
     {R(S_VELO, D_CUTOFF, 30), R(S_ENV, D_TIMBRE, 24), NONE, NONE}, {48, 57, 30, 24}},
    {E_FM, 8, {{20, 37, 127, 0}, {0, 90, 30, 90}, {60, 3, 16, 0}, {48, 90, 0, 10}, {9, 16, 0, 0}},
     {R(S_ENV, D_TIMBRE, 14), R(S_VELO, D_TIMBRE, 8), R(S_KEY, D_TIMBRE, -20), NONE}, {112, 60, 90, 55}},
    {E_ADD, 3, {{60, 0, 127, 0}, {5, 60, 120, 40}, {84, 15, 112, 0}, {16, 60, 0, 25}, {9, 16, 0, 50}},
     {R(S_MODWH, D_COLOR, 63), R(S_AFTER, D_TIMBRE, 30), NONE, NONE}, {80, 10, 100, 50}},
    {E_WAVE, 0, {{80, 60, 100, 50}, {0, 60, 100, 30}, {70, 60, 48, 30}, {16, 40, 40, 40}, {100, 100, 0, 0}},
     {R(S_ENV, D_COLOR, 40), R(S_SH, D_CUTOFF, 24), R(S_AFTER, D_PITCH, 5), NONE}, {48, 108, 60, 45}},
    {E_CHIPARP, 4, {{40, 30, 127, 0}, {0, 60, 90, 30}, {60, 40, 48, 0}, {16, 50, 0, 20}, {27, 16, 0, 0}},
     {R(S_MODWH, D_COLOR, 40), NONE, NONE, NONE}, {48, 70, 55, 38}},
    {E_VA, 6, {{90, 40, 70, 40}, {80, 90, 100, 100}, {30, 40, 16, 30}, {16, 110, 0, 20}, {118, 16, 0, 0}},
     {R(S_LFO, D_WIDTH, -40), R(S_SH, D_COLOR, 30), R(S_ENV, D_CUTOFF, 12), NONE}, {112, 90, 110, 58}},
};
/* and the ones that were in a preset's place before those, or for a while after */
static const struct {
  uint8_t slot;
  patch_t p;
} FACTORY_WAS[3] = {
    /* 4, up to 1.1 */
    {3, {E_FM, 8, {{60, 70, 127, 0}, {0, 90, 30, 90}, {80, 20, 16, 0}, {48, 90, 0, 10}, {9, 16, 0, 0}},
         {R(S_ENV, D_TIMBRE, 48), R(S_VELO, D_TIMBRE, 20), R(S_KEY, D_TIMBRE, -16), NONE}, NOFX}},
    /* 7, in the first saves ("PRI4") */
    {6, {E_SUPER, 2, {{40, 64, 90, 40}, {0, 40, 100, 40}, {90, 8, 112, 40}, {16, 70, 30, 50}, {27, 16, 0, 0}},
         {R(S_RAND, D_COLOR, 20), R(S_MODWH, D_LFORATE, 30), NONE, NONE}, NOFX}},
    /* 8, in a trial build of 1.3 */
    {7, {E_FORMANT, 4, {{127, 68, 127, 0}, {48, 60, 120, 60}, {89, 5, 112, 0}, {16, 90, 25, 0}, {9, 100, 0, 75}},
         {R(S_ENV, D_TIMBRE, -63), R(S_MODWH, D_TIMBRE, 60), NONE, NONE}, {80, 20, 90, 45}}},
};
#undef R
#undef NONE

#define STORE_MAGIC 0x50524937u /* "PRI7": the filter's type in the patch ("PRI6" .. "PRI4" saves are read and carried over) */
#define STORE_MAGIC_V6 0x50524936u
#define STORE_MAGIC_V5 0x50524935u
#define STORE_MAGIC_V4 0x50524934u
#define PATS 8
static struct {
  uint32_t magic;
  int8_t octave;
  uint8_t slot;
  uint8_t outmode; /* 0 LINE (normal audio), 1 MOD (+12 dB, limited, full scale): for a modular rig */
  uint8_t arp_on;
  patch_t patches[8];
  uint8_t arp[4];        /* MODE RATE OCTAVE GATE, 0..127 */
  uint8_t seq[4];        /* TEMPO (LENGTH: per pattern, below) GATE SYNC, 0..127 */
  uint8_t pat[PATS][STEPS]; /* the patterns' steps: MIDI notes, 0 = rest */
  uint8_t patlen[PATS];  /* each pattern's LENGTH knob, 0..127 */
  uint8_t cur_pat;       /* the pattern at power-on */
} store;

/* "PRI4": the same, before the patch had LFO2 (read once at power-on, then carried over) */
typedef struct {
  uint8_t engine, chord;
  uint8_t p[4][4];
  uint8_t mtx[ROUTES][3];
} patch_v4_t;
static struct {
  uint32_t magic;
  int8_t octave;
  uint8_t slot, outmode, arp_on;
  patch_v4_t patches[8];
  uint8_t arp[4], seq[4];
  uint8_t pat[PATS][STEPS];
  uint8_t patlen[PATS];
  uint8_t cur_pat;
} store_v4;
/* "PRI5" (1.0, 1.1): before the patch had the effect */
typedef struct {
  uint8_t engine, chord;
  uint8_t p[PG_COUNT][4];
  uint8_t mtx[ROUTES][3];
} patch_v5_t;
static struct {
  uint32_t magic;
  int8_t octave;
  uint8_t slot, outmode, arp_on;
  patch_v5_t patches[8];
  uint8_t arp[4], seq[4];
  uint8_t pat[PATS][STEPS];
  uint8_t patlen[PATS];
  uint8_t cur_pat;
} store_v5;
/* "PRI6" (1.2, 1.3): before the patch had the filter's type */
typedef struct {
  uint8_t engine, chord;
  uint8_t p[PG_COUNT][4];
  uint8_t mtx[ROUTES][3];
  uint8_t fx[4];
} patch_v6_t;
static struct {
  uint32_t magic;
  int8_t octave;
  uint8_t slot, outmode, arp_on;
  patch_v6_t patches[8];
  uint8_t arp[4], seq[4];
  uint8_t pat[PATS][STEPS];
  uint8_t patlen[PATS];
  uint8_t cur_pat;
} store_v6;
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
};
static const uint8_t PATLEN_INIT[PATS] = {14, 10, 15, 13, 11, 12, 9, 16};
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
static volatile int32_t lfo_now;  /* audio(): the LFO, -32767..32767 */
static volatile uint32_t lfo_phase_now; /* audio(): its phase */
/* audio(): the LFO's last 2 s, as the LFO pages draw it: the lowest and highest value in each ~9 ms (a pixel),
 * so a fast LFO shows as a band, not as a slow wave that isn't there */
#define LFO_HIST 220
#define LFO_HIST_FRAMES 401 /* 2 s / 220 px */
static volatile int16_t lfo_hist_lo[LFO_HIST], lfo_hist_hi[LFO_HIST];
static volatile uint32_t lfo_hist_w; /* the next one to write: the oldest */
static volatile int32_t env_now;        /* audio(): the lead voice's envelope, 0..32768 (the ENV page shows it) */
static volatile uint8_t env_idle = 1; /* audio(): the envelope is at rest */
static volatile uint8_t modwh, after;  /* loop(): MIDI CC 1 and channel pressure, 0..127 */
/* audio() plays the notes: the keys straight, or through the arpeggiator or the sequencer. What sounds: */
static volatile uint8_t snd_note[4], snd_on[4]; /* audio(): each voice's note and gate */
static volatile int8_t seq_pos = -1;   /* audio(): the step playing, -1 stopped */
static volatile uint8_t seq_play;      /* audio(): the sequencer runs */
static volatile uint8_t pat_now;       /* audio(): the pattern playing (and shown) */
static volatile uint8_t pat_next;      /* loop(): the pattern asked for: now when stopped, at the end of the
                                        * pattern playing when it runs */
static volatile uint8_t beat_led;      /* audio(): the first 6 ticks of each beat */
static volatile uint8_t eff_a, eff_b;  /* audio(): TIMBRE and COLOR with every modulation (the ADD engine follows them) */

/* ================================================================ tables */

#define WT_N 8
static int16_t WT[WT_N][257];     /* single cycles, 256 + 1 guard sample */
static int16_t ADDT[2][257];      /* the additive engine's cycle, double buffered */
static volatile uint8_t add_front;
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
    uint32_t div = (inc >> 12) + 1;
    int32_t mean = 0;
    o->inc2 = inc < 80 * HZ_INC ? 80 * HZ_INC / ((inc >> 8) + 1) : 256;
    for (int j = 0; j < 3; j++) {
      uint32_t r = k->finc[j] / div;
      o->sinc[j] = r < 4096 ? 4096 : r;
      mean += k->fa[j] * (int32_t)(21360000u / o->sinc[j]) >> 8; /* 32768 * 4096 / 2 pi */
    }
    o->fb = mean * 256 / (int32_t)o->inc2;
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
    for (int j = 0; j < 3; j++) {
      v += sine((uint32_t)(((uint64_t)ph * o->ph[1 + j]) >> 12)) * k->fa[j] >> 8;
    }
    v = (int32_t)(((int64_t)v * w) >> 15);
  }
  return (v - o->fb) * 3 / 2;
}

/* one sample of one note: mono part returned, stereo difference in *d */
static inline int32_t render(osc_t *o, const coef_t *k, int32_t *d) {
  *d = 0;
  switch (k->eng) {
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
      int32_t m = sine(o->ph[1] + (uint32_t)(((int64_t)o->fb * k->fbk) >> 2));
      o->fb = (o->fb + m) >> 1;
      o->ph[0] += o->inc;
      return sine(o->ph[0] + (uint32_t)((int64_t)m * k->idx));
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
  int32_t env;
  uint8_t stage; /* 0 rest, 1 attack, 2 decay, 3 sustain, 4 release */
  uint8_t root, gate, vel, fresh;
  int32_t rand;  /* the matrix's RAND, one value a note */
  int32_t fade;  /* the LFO's fade-in, Q15: 0 at the note's start, 32768 once faded in */
  uint32_t carp; /* CHIPARP: frames since the note's start (which chord note sounds) */
  uint32_t age;  /* when it started: the oldest is taken first */
} voice_t;
static voice_t vo[VOICES];
static uint32_t lfo_ph, age_now;
static uint8_t lfo_sync; /* KEYSYNC: a note asked the LFO to start again */
static int32_t lfo_rnd_prev, lfo_rnd_next; /* S&H and SMOOTH: the random values the LFO steps or glides between */

/* the LFO's value at a phase, -32767..32767 */
static int32_t lfo_value(int shape, uint32_t ph) {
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
      return lfo_rnd_next;
    case L_SMOOTH: /* from one random value to the next over a cycle, eased (a cosine's shape) */
    {
      int32_t e = (32768 - sine((ph >> 1) + 0x40000000u)) >> 1; /* 0 .. 32767 */
      return lfo_rnd_prev + (int32_t)(((int64_t)(lfo_rnd_next - lfo_rnd_prev) * e) >> 15);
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

static int eff_param(int base, int target, int want, int32_t lfo, int depth) {
  return target == want ? clamp(base + ((lfo * depth) >> 15), 0, 127) : base;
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
static int tick_cnt, beat_cnt, seq_i;
static int transpose; /* the sequencer's, from the key held (C4 = none) */
static uint32_t step_frames, gate_frames, last_step_len;
static int step_v = -1; /* the voice the arpeggiator's or sequencer's step plays on */

static int is_poly(void) { return patch.chord == CH_POLY; }

static void start_voice(int v, int note, int velocity) { /* attack from where its level is (no click) */
  voice_t *x = &vo[v];
  x->fresh = x->stage == 0; /* (from rest: no glide from whatever it played before) */
  x->root = (uint8_t)clamp(note, 0, 127);
  x->vel = (uint8_t)clamp(velocity, 1, 127);
  x->gate = 1;
  x->stage = 1;
  x->rand = (int32_t)(random32() >> 16) - 32768;
  x->age = ++age_now;
  x->carp = 0;
  x->fade = patch.p[PG_LFO2][3] ? 0 : 32768; /* FADE: the LFO comes in from nothing */
  if (patch.p[PG_LFO2][1] >= 64) {          /* KEYSYNC: the LFO starts again with the note */
    lfo_sync = 1;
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

static void seq_step(void) {
  if (seq_i >= seq_len(store.patlen[pat_now])) { /* the end of the pattern: the next one, if one was asked for */
    seq_i = 0;
    pat_now = pat_next;
  }
  seq_pos = (int8_t)seq_i;
  int note = store.pat[pat_now][seq_i];
  step_start(6);
  if (note) {
    step_note(note + transpose);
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
        seq_play = 1, seq_i = 0, tick_cnt = 0, beat_cnt = 0, last_step_len = 0;
        pat_now = pat_next;
        transpose = held ? stack[held - 1] - 60 : 0; /* a start: the key held now, else none */
        last_mode = 3 | poly << 2; /* (the sequencer from here: no letting go again next block) */
        seq_step();
        break;
      case CLOCK_CONTINUE:
        seq_play = 1, tick_cnt = 0;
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
        if (seq_play) {
          if (++tick_cnt >= 6) {
            tick_cnt = 0;
            seq_step();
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
static void matrix(const patch_t *P, const voice_t *x, int32_t lfo, int32_t *dst) {
  int32_t src[S_COUNT];
  src[S_OFF] = 0;
  src[S_LFO] = lfo;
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
    int s = P->mtx[r][0], d = P->mtx[r][1], a = P->mtx[r][2] - 64;
    if (s > S_OFF && s < S_COUNT && d < D_COUNT && a) {
      dst[d] += (src[s] * a) >> 6;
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
  uint8_t ft;
} vblock_t;

/* ================================================================ the effect
 * One at a time, after DRIVE and before the output's limiter and soft clip. DELAY: mono, a note's length at the tempo,
 * its repeats a little darker each time. REVERB: at 22.05 kHz, eight combs and four all-passes a side, after a
 * pre-delay. SHIMMER: the same, and its tail comes back in an octave up. They share one buffer: TYPE turned, the
 * effect fades out, the buffer is emptied a piece at a time, and the new one fades in. */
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
      return; /* fading out (fx_run) */
    }
    if (fx_wipe >= FXM && want != F_OFF) {
      fx_wipe = 0;
    }
    fx_cur = want, fx_gain = 0;
    fx_w = rv_w = oct_i = 0, dl_now = 0, dl_x = 1024;
    dl_lp = rv_in = rv_l = rv_r = rv_pl = rv_pr = oct_dc = oct_in = 0;
    for (int c = 0; c < 2; c++) {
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
    return;
  }
  int b = P->fx[2];
  if (fx_cur == F_DELAY) {
    uint32_t bpm = clock_bpm();
    uint32_t len = (uint32_t)DT_TICKS[fx_dtime(P->fx[1])] * 11025000u / (bpm ? bpm : 12000u); /* 44100 * 60 * 100 / 24 */
    while (len > FXM - 1) {
      len >>= 1; /* longer than the buffer: half of it is still in time */
    }
    len = len < 64 ? 64 : len;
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
    fx_k2 = fx_cur == F_SHIMMER ? ((18800 - b * b * 9 / 16) * P->fx[1]) >> 7 : /* 2/3 of where it would run away, at any DECAY */
                                  P->fx[1] * 64;
    fx_k2 = fx_k2 > 32000 ? 32000 : fx_k2;
  }
}

static inline int32_t sat16(int32_t v) { return v < -32767 ? -32767 : v > 32767 ? 32767 : v; }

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

/* one frame: the sound in (+-32767 a side), what the effect adds to it out */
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
  fx_mix += mix * 256 > fx_mix ? 16 : mix * 256 < fx_mix ? -16 : 0;
  int32_t m = (l + r) / 2 * (fx_gain >> 3) / 4096; /* a sound already on comes in softly too */
  if (fx_cur == F_DELAY) {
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
        in = fxm[PRE_AT + ((rv_w - (uint32_t)fx_k2) & 8191)];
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
    int32_t v = sat16(w[c]) * (fx_gain >> 3) / 4096;
    if (v > 12 || v < -12) {
      fx_still = 0;
    }
    add[c] = v * (fx_mix >> 3) / 4096;
  }
}

#define SUB 16
static void audio_block(int32_t *out, uint32_t frames) {
  static vblock_t vb[VOICES];
  static int32_t lead_rate; /* the lead voice's matrix on the LFO's rate (one LFO for all) */
  const patch_t *P = &patch;
  int poly = P->chord == CH_POLY;
  int nn = poly ? 1 : CHORDS[P->chord % CHORD_COUNT].n;
  int tgt = P->p[PG_LFO][2] >> 5, depth = P->p[PG_LFO][1];
  const clock_event_t *ev;
  int nev = clock_events(&ev);

  /* envelope rates for this call */
  int32_t a_inc = (int32_t)(ENV_ONE / time_samples(P->p[PG_ENV][0]));
  int32_t sus = (P->p[PG_ENV][2] * (ENV_ONE / 127));
  uint32_t td = time_samples(P->p[PG_ENV][1]) / 3u + 1u, tr = time_samples(P->p[PG_ENV][3]) / 3u + 1u;
  int32_t d_coef = (1 << 30) - (int32_t)((1u << 30) / td), r_coef = (1 << 30) - (int32_t)((1u << 30) / tr);
  int32_t gl = P->p[PG_GLO][2] ? (int32_t)(65536u * SUB / time_samples(P->p[PG_GLO][2])) : 65536;
  gl = gl > 65536 ? 65536 : gl < 1 ? 1 : gl;
  int32_t drive = 256 + P->p[PG_GLO][3] * 8; /* 1x .. ~5x into the soft clip */
  static int32_t lim = 32768;                /* MOD's limiter gain, Q15 */
  int modular = store.outmode == 1;
  int32_t ceiling = modular ? 32767 : 29000; /* LINE keeps 1 dB of headroom */

  for (uint32_t base = 0; base < frames; base += SUB) {
    uint32_t n = frames - base < SUB ? frames - base : SUB;
    player(base, n, ev, nev); /* the notes: keys, arpeggiator, sequencer */
    fx_block(P, n);
    int fx_want = fx_type(P->fx[0]);

    /* the LFO, a triangle; S&H takes a new random value at each of its cycles */
    int rate = clamp(P->p[PG_LFO][0] + ((lead_rate * 127) >> 15), 0, 127);
    if (lfo_sync) { /* KEYSYNC: from PHASE, a new random value too */
      lfo_sync = 0;
      lfo_ph = (uint32_t)P->p[PG_LFO2][2] << 25;
      lfo_rnd_prev = lfo_rnd_next;
      lfo_rnd_next = (int32_t)(random32() >> 16) - 32768;
    }
    uint32_t was = lfo_ph;
    lfo_ph += (note_inc(rate) >> 8) * n;
    if (lfo_ph < was) { /* a new cycle: new random values for S&H, SMOOTH and the matrix's S&H */
      sh_val = (int32_t)(random32() >> 16) - 32768;
      lfo_rnd_prev = lfo_rnd_next;
      lfo_rnd_next = (int32_t)(random32() >> 16) - 32768;
    }
    int32_t lfo = lfo_value(lfo_shape(P->p[PG_LFO2][0]), lfo_ph);
    lfo_now = lfo;
    lfo_phase_now = lfo_ph;
    { /* the history the LFO pages draw */
      static int32_t lo = 32767, hi = -32767;
      static uint32_t frames_in;
      lo = lfo < lo ? lfo : lo;
      hi = lfo > hi ? lfo : hi;
      frames_in += n;
      if (frames_in >= LFO_HIST_FRAMES) {
        frames_in -= LFO_HIST_FRAMES;
        uint32_t i = lfo_hist_w % LFO_HIST;
        lfo_hist_lo[i] = (int16_t)lo, lfo_hist_hi[i] = (int16_t)hi;
        lfo_hist_w = lfo_hist_w + 1;
        lo = 32767, hi = -32767;
      }
    }
    int32_t fstep = P->p[PG_LFO2][3] ? (int32_t)(32768u * SUB / time_samples(P->p[PG_LFO2][3] * 7 / 8)) : 32768;
    if (!vo[lead].stage) { /* nothing sounds: the scope still shows the LFO's part */
      eff_a = (uint8_t)eff_param(P->p[PG_MAIN][0], tgt, T_TIMBRE, lfo, depth);
      eff_b = (uint8_t)eff_param(P->p[PG_MAIN][1], tgt, T_COLOR, lfo, depth);
    }

    for (int w = 0; w < VOICES; w++) {
      voice_t *x = &vo[w];
      vblock_t *b = &vb[w];
      if (!x->stage) {
        continue;
      }
      x->fade = x->fade + fstep > 32768 ? 32768 : x->fade + fstep;
      int32_t lv = (int32_t)(((int64_t)lfo * x->fade) >> 15); /* this voice's LFO: faded in */
      int32_t factor = tgt == T_PITCH ? 65536 + ((lv * depth) >> 9) : 65536;
      int32_t md[D_COUNT];
      matrix(P, x, lv, md);
      if (w == lead) {
        lead_rate = md[D_LFORATE];
      }
      /* the engine's knobs: the LFO page's target, then the matrix */
      int ta = clamp(eff_param(P->p[PG_MAIN][0], tgt, T_TIMBRE, lv, depth) + ((md[D_TIMBRE] * 127) >> 15), 0, 127);
      int tb = clamp(eff_param(P->p[PG_MAIN][1], tgt, T_COLOR, lv, depth) + ((md[D_COLOR] * 127) >> 15), 0, 127);
      if (w == lead) {
        eff_a = (uint8_t)ta, eff_b = (uint8_t)tb;
      }
      int width = clamp(P->p[PG_GLO][1] + ((md[D_WIDTH] * 127) >> 15), 0, 127);
      make_coef(&b->k, P->engine, ta, tb, width);
      b->nn = nn;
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
      int32_t cq = P->p[PG_MAIN][2] * 16 + ((P->p[PG_LFO][3] * (x->env >> 17)) >> 3);
      if (tgt == T_CUTOFF) {
        cq += (lv * depth) >> 11;
      }
      cq = clamp(cq + (md[D_CUTOFF] >> 4), 0, 127 * 16);
      b->f = FTAB[cq >> 4] + (((FTAB[(cq >> 4) + 1] - FTAB[cq >> 4]) * (cq & 15)) >> 4);
      if (b->ft == FT_COMB) {
        b->q = comb_g(reso);
        int32_t d = (int32_t)(0xFFFFFFFFu / (pitch_inc(comb_note(cq), 65536) >> 8)) << 8; /* the period, Q16 */
        if (x->ft != FT_COMB || !x->comb_d) { /* a new note, or COMB just picked: an empty line */
          x->comb_d = d, x->comb_fill = 0, x->comb_lp[0] = x->comb_lp[1] = 0;
        }
        b->comb_step = (d - x->comb_d) / SUB;
      }
      x->ft = b->ft;
    }

    for (uint32_t i = base; i < base + n; i++) {
      int32_t L = 0, R = 0, any = 0;
      for (int w = 0; w < VOICES; w++) {
        voice_t *x = &vo[w];
        if (!x->stage) {
          continue;
        }
        /* the voice's envelope */
        switch (x->stage) {
          case 1:
            x->env += a_inc;
            if (x->env >= ENV_ONE) {
              x->env = ENV_ONE, x->stage = 2;
            }
            break;
          case 2:
            x->env = sus + (int32_t)(((int64_t)(x->env - sus) * d_coef) >> 30);
            if (x->env - sus < 256) {
              x->env = sus, x->stage = 3;
            }
            break;
          case 3:
            x->env = sus;
            break;
          default:
            x->env = (int32_t)(((int64_t)x->env * r_coef) >> 30);
            if (x->env < 1024) {
              x->env = 0, x->stage = 0;
            }
            break;
        }
        if (!x->stage) {
          continue;
        }
        any = 1;
        const vblock_t *b = &vb[w];
        int32_t l = 0, r = 0;
        for (int j = 0; j < b->nn; j++) {
          if (b->only >= 0 && j != b->only) {
            continue;
          }
          int32_t d, m = render(&x->osc[j], &b->k, &d);
          l += (int32_t)(((int64_t)m * b->gl[j]) >> 15) + d;
          r += (int32_t)(((int64_t)m * b->gr[j]) >> 15) - d;
        }
        switch (b->ft) {
          case FT_LP24:
            l = svf(&x->filt2[0], svf(&x->filt[0], l, b->f, b->q), b->f, b->q2);
            r = svf(&x->filt2[1], svf(&x->filt[1], r, b->f, b->q), b->f, b->q2);
            break;
          case FT_HP:
            l = svf_hp(&x->filt2[0], svf_hp(&x->filt[0], l, b->f, b->q), b->f, b->q2);
            r = svf_hp(&x->filt2[1], svf_hp(&x->filt[1], r, b->f, b->q), b->f, b->q2);
            break;
          case FT_BP: { /* the peak grows with RESO, not as fast as the band narrows */
            int32_t g = (int32_t)(((int64_t)b->q * ((b->q >> 1) + 11469)) >> 14);
            l = svf_bp(&x->filt2[0], svf_bp(&x->filt[0], l, b->f, b->q), b->f, b->q2);
            r = svf_bp(&x->filt2[1], svf_bp(&x->filt[1], r, b->f, b->q), b->f, b->q2);
            l = (int32_t)(((int64_t)l * g) >> 15), r = (int32_t)(((int64_t)r * g) >> 15);
            break;
          }
          case FT_COMB: {
            uint32_t at = (uint32_t)x->comb_d >> 16, w0 = x->comb_w;
            int32_t fr = (x->comb_d & 0xFFFF) >> 1, io[2] = {l, r};
            int full = x->comb_fill > at + 1;
            for (int c = 0; c < 2; c++) {
              int32_t *ln = comb_line[w][c];
              if (full) {
                int32_t a = ln[(w0 - at) & (COMB_N - 1)], z = ln[(w0 - at - 1) & (COMB_N - 1)];
                a += (int32_t)(((int64_t)(z - a) * fr) >> 15);
                x->comb_lp[c] += ((a - x->comb_lp[c]) * 3) >> 2;
              }
              int32_t y = io[c] + (int32_t)(((int64_t)x->comb_lp[c] * b->q) >> 15);
              ln[w0 & (COMB_N - 1)] = y = clamp(y, -(1 << 20), 1 << 20);
              io[c] = y - (y >> 2);
            }
            l = io[0], r = io[1];
            x->comb_w++, x->comb_fill += !full;
            x->comb_d += b->comb_step;
            break;
          }
          default: /* LP12 */
            l = svf(&x->filt[0], l, b->f, b->q);
            r = svf(&x->filt[1], r, b->f, b->q);
            break;
        }
        int32_t amp = (int32_t)(((((int64_t)(x->env >> 9) * (x->vel * 258)) >> 15) * b->amp_mod) >> 15);
        L += (int32_t)(((int64_t)l * amp) >> 15);
        R += (int32_t)(((int64_t)r * amp) >> 15);
      }
      if (!any && !fx_cur) {
        continue; /* silent: nothing to add */
      }
      int32_t x2[2], wet[2];
      x2[0] = clamp((clamp(L, -(1 << 20), 1 << 20) * drive) >> 8, -(1 << 19), 1 << 19);
      x2[1] = clamp((clamp(R, -(1 << 20), 1 << 20) * drive) >> 8, -(1 << 19), 1 << 19);
      if (fx_cur) { /* the effect hears it as LINE would play it */
        for (int c = 0; c < 2; c++) {
          int32_t v = clamp(x2[c], -49151, 49151), v3 = (int32_t)((((int64_t)v * v >> 15) * v) >> 15);
          wet[c] = v - ((v3 * 4855) >> 15);
        }
        fx_run(wet[0], wet[1], fx_want, P->fx[3], wet);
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
  env_now = vo[lead].stage ? vo[lead].env >> 9 : 0;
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
  cat(s, CHORDS[patch.chord].name);
  if (page != PG_SEQ && CHORDS[patch.chord].n > 1 && patch.chord != CH_POLY && patch.p[PG_GLO][0] >> 5) {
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
  if (store.octave && page != PG_SEQ) {
    cat(s, store.octave > 0 ? "  OCT+" : "  OCT");
    format_int(num, store.octave);
    cat(s, num);
  }
  if (page == PG_SEQ) { /* the pattern playing; and the one coming next, while it waits for the end */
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
    int32_t s = render(&o, &k, &d);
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
static const uint16_t ICON[25][16][2] = {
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
  int on = !icon_heard && !icon_knob;
  if (on != icon_on) {
    icon_on = (uint8_t)on;
    want_scope |= page == PG_MAIN || page == PG_GLO || page == PG_ARP;
  }
}

static void draw_tabs(void) {
  rect(0, 150, SCREEN_W, 22, BLACK);
  for (int t = 0; t < TABS; t++) {
    int p = TAB_PAGE[t], two = p == PG_MAIN || p == PG_LFO || p == PG_GLO; /* two pages behind the button: two dots */
    int second = (p == PG_LFO && page == PG_LFO2) || (p == PG_GLO && page == PG_OUT) || (p == PG_MAIN && page == PG_FILT),
        on = p == page || second;
    const char *name = on ? PGNAME[page] : PGNAME[p]; /* the LFO tab says LFO2 on the second page */
    int x = 1 + t * 34, w = text_width(name, FONT_SMALL);
    uint16_t c = on ? ECOLOR[patch.engine] : DIM;
    text(x + (34 - w) / 2, 152, name, c, FONT_SMALL);
    if (two) {
      rect(x + 11, 168, 4, 4, on && !second ? c : GRID2);
      rect(x + 19, 168, 4, 4, second ? c : GRID2);
    } else if (on) {
      rect(x + 4, 169, 26, 2, c);
    }
  }
}

/* ---- the LFO2 page: the LFO's shape over two cycles where the scope is, and where the LFO is now */
static uint32_t lfo_drawn_w = 0xFFFFFFFFu;
static int lfo_drawn_shape = -1;

/* the LFO over the last 2 s, the newest at the right: a faster RATE puts more cycles in. On the LFO page the
 * swing DEPTH gives its TARGET in colour, the LFO's full swing (what the matrix gets) dim behind; LFO2: full */
static void draw_lfo(void) {
  uint16_t col = ECOLOR[patch.engine], dim = RGB(60, 60, 60);
  int depth = page == PG_LFO ? patch.p[PG_LFO][1] : 127;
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
    int32_t lo = lfo_hist_lo[i], hi = lfo_hist_hi[i];
    if (lo > hi) { /* (not written yet) */
      lo = hi = 0;
    }
    /* a column from the lowest to the highest value (and on from the last column: no gaps) */
    int ylo = 112 - lo * 28 / 32768, yhi = 112 - hi * 28 / 32768;
    int ylo_d = 112 - lo * depth / 127 * 28 / 32768, yhi_d = 112 - hi * depth / 127 * 28 / 32768;
    if (depth < 127) {
      int a = yhi < prev_full ? yhi : prev_full, b = ylo > prev_full ? ylo : prev_full;
      rect(9 + x, a, 1, b - a + 1, dim);
    }
    int a = yhi_d < prev ? yhi_d : prev, b = ylo_d > prev ? ylo_d : prev;
    rect(9 + x, x ? a : yhi_d, 1, (x ? b - a : ylo_d - yhi_d) + 1, col);
    prev = (ylo_d + yhi_d) / 2, prev_full = (ylo + yhi) / 2;
  }
  text(228 - text_width("2 SEC", FONT_SMALL), 66, "2 SEC", DIM, FONT_SMALL); /* the width of the time axis */
  if (page == PG_LFO) { /* its rate in Hz and where it goes */
    char s[24], n[12];
    uint32_t mhz = (uint32_t)(((uint64_t)(note_inc(patch.p[PG_LFO][0]) >> 8) * 44100000u) >> 32);
    format_int(s, (int32_t)(mhz / 1000));
    cat(s, ".");
    format_int(n, (int32_t)(mhz % 1000 / 10 + 100));
    cat(s, n + 1); /* two decimals */
    cat(s, "Hz > ");
    cat(s, TNAME[patch.p[PG_LFO][2] >> 5]);
    text(12, 67, s, DIM, FONT_SMALL);
  } else { /* LFO2: the shape's name */
    text(12, 67, LNAME[lfo_shape(patch.p[PG_LFO2][0])], DIM, FONT_SMALL);
  }
  lfo_drawn_w = w;
  lfo_drawn_shape = lfo_shape(patch.p[PG_LFO2][0]);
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

static void draw_env(void) {
  const uint8_t *e = patch.p[PG_ENV];
  uint16_t col = ECOLOR[patch.engine];
  int x = 14, top = 70, bot = 140, h = bot - top;
  int wa = 4 + e[0] * 44 / 127, wd = 4 + e[1] * 44 / 127, ws = 36, wr = 4 + e[3] * 44 / 127;
  int sy = bot - e[2] * h / 127;
  int32_t lv = env_now;
  rect(0, 64, SCREEN_W, 82, BLACK);
  frame(8, 64, 224, 82, GRID);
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
  int playing = seq_pos == i, in = i < len;
  uint16_t col = ECOLOR[patch.engine];
  char s[8];
  rect(x, y, 28, 38, playing ? col : BLACK);
  frame(x, y, 28, 38, rec_on && rec_pos == i ? RGB(255, 60, 60) : in ? DIM : GRID);
  format_int(s, i + 1);
  text(x + 2, y + 2, s, playing ? BLACK : GRID, FONT_SMALL);
  if (store.pat[p][i]) {
    note_name(s, store.pat[p][i]);
  } else {
    s[0] = '-', s[1] = 0;
  }
  text(x + (28 - text_width(s, FONT_SMALL)) / 2, y + 19, s, playing ? BLACK : in ? WHITE : GRID, FONT_SMALL);
}

static void draw_seq(void) {
  rect(0, 64, SCREEN_W, 82, BLACK);
  for (int i = 0; i < STEPS; i++) {
    draw_step(i);
  }
}

/* ---- the matrix page: the four routes where the scope is, the chosen one lit */
static uint8_t route; /* the route KNOB1 picked, 0..3 */

static const char *dname(int d) { return d < 2 ? ELABEL[patch.engine][d] : DNAME[d]; }

static void amount_str(char *v, int a) { /* +n, -n or 0 */
  if (a > 0) {
    v[0] = '+';
    format_int(v + 1, a);
  } else {
    format_int(v, a);
  }
}

static void draw_matrix(void) {
  rect(0, 64, SCREEN_W, 82, BLACK);
  for (int r = 0; r < ROUTES; r++) {
    const uint8_t *m = patch.mtx[r];
    int y = 66 + r * 20, on = m[0] != S_OFF && m[2] != 64;
    uint16_t c = r == route ? ECOLOR[patch.engine] : on ? WHITE : DIM;
    char s[40] = "", num[12];
    if (r == route) {
      frame(4, y - 1, 232, 19, c);
    }
    num[0] = (char)('1' + r), num[1] = 0;
    text(10, y + 1, num, c, FONT_SMALL);
    text(30, y + 1, SNAME[m[0] % S_COUNT], c, FONT_SMALL);
    text(84, y + 1, ">", DIM, FONT_SMALL);
    text(100, y + 1, dname(m[1] % D_COUNT), c, FONT_SMALL);
    amount_str(s, m[2] - 64);
    text(228 - text_width(s, FONT_SMALL), y + 1, s, c, FONT_SMALL);
  }
}

/* the value a knob edits: the sound's pages in the patch, ARP and SEQ in the store (apart from the presets) */
static uint8_t *knob_val(int pg, int k) {
  if (pg == PG_SEQ && k == 1) {
    return &store.patlen[pat_now]; /* LENGTH: the pattern's own */
  }
  if (pg == PG_OUT) { /* OUTPUT: 0 LINE, 1 MOD; the other three do nothing */
    return k ? 0 : &store.outmode;
  }
  if (pg == PG_FX) {
    return k && !fx_type(patch.fx[0]) ? 0 : &patch.fx[k]; /* OFF: only TYPE */
  }
  if (pg == PG_FILT) { /* CUTOFF and RESO where HOME has them */
    return k == 0 ? &patch.ftype : k == 1 ? &patch.p[PG_LFO][3] : &patch.p[PG_MAIN][k];
  }
  return pg == PG_ARP ? &store.arp[k] : pg == PG_SEQ ? &store.seq[k] : &patch.p[pg][k];
}

static void knob_text(int k, const char *label, const char *s, int font) {
  int x = k * 60;
  rect(x, 178, 60, 54, BLACK);
  text(x + (60 - text_width(label, FONT_SMALL)) / 2, 180, label, DIM, FONT_SMALL);
  text(x + (60 - text_width(s, font)) / 2, font == FONT_BIG ? 198 : 206, s, WHITE, font);
}

/* the ARP page with SEL held: KNOB2 is the TEMPO (the one of the SEQ page, for both) */
static uint8_t arp_tempo;

static void draw_arp_rate(int val) { /* KNOB2: RATE and under it the tempo; SEL held: TEMPO */
  int ext = store.seq[3] >= 64;
  char v[12] = "EXT";
  if (!ext) {
    format_int(v, seq_bpm(store.seq[0]));
  }
  if (arp_tempo) {
    knob_text(1, SL[0], v, ext ? FONT_SMALL : FONT_BIG);
    return;
  }
  cat(v, ext ? " BPM" : "BPM");
  rect(60, 178, 60, 54, BLACK);
  text(60 + (60 - text_width(AL[1], FONT_SMALL)) / 2, 180, AL[1], DIM, FONT_SMALL);
  text(60 + (60 - text_width(RATE_S[arp_rate(val)], FONT_SMALL)) / 2, 197, RATE_S[arp_rate(val)], WHITE, FONT_SMALL);
  text(60 + (60 - text_width(v, FONT_SMALL)) / 2, 215, v, DIM, FONT_SMALL);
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
      amount_str(v, m[2] - 64);
    }
    knob_text(k, ML[k], v, FONT_BIG);
    return;
  }
  const uint8_t *kv = knob_val(page, k);
  if (!kv) {
    knob_text(k, page == PG_FX ? FLABEL[0][k] : "", page == PG_FX ? "-" : "", FONT_SMALL);
    return;
  }
  int val = *kv;
  if (page == PG_OUT) {
    knob_text(k, "OUTPUT", val ? "MOD" : "LINE", FONT_SMALL);
    return;
  }
  if (page == PG_FX) { /* TYPE TIME FEEDBACK MIX (REVERB: PREDLY DECAY; SHIMMER: OCTAVE DECAY) */
    int ty = fx_type(patch.fx[0]);
    if (k == 0) {
      knob_text(k, FLABEL[ty][k], FNAME[ty], FONT_SMALL);
    } else if (k == 1 && ty == F_DELAY) {
      knob_text(k, FLABEL[ty][k], DT_S[fx_dtime(val)], FONT_SMALL);
    } else {
      format_int(v, val);
      knob_text(k, FLABEL[ty][k], v, FONT_BIG);
    }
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
  if (page == PG_SEQ) { /* TEMPO LENGTH GATE SYNC */
    int ext = store.seq[3] >= 64;
    if (k == 3) {
      knob_text(k, SL[k], ext ? "EXT" : "INT", FONT_SMALL);
    } else if (k == 0 && ext) {
      knob_text(k, SL[k], "EXT", FONT_SMALL); /* the tempo comes in */
    } else {
      format_int(v, k == 0 ? seq_bpm(val) : k == 1 ? seq_len(val) : gate_q8(val) * 100 / 256);
      knob_text(k, SL[k], v, FONT_BIG);
    }
    return;
  }
  const char *label = page == PG_MAIN && k < 2 ? ELABEL[patch.engine][k] : PLABEL[page][k];
  if (page == PG_LFO && k == 2) {
    knob_text(k, label, TNAME[val >> 5], FONT_SMALL);
    return;
  }
  if (page == PG_LFO2) { /* SHAPE KEYSYNC PHASE FADE */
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
static uint8_t save_to, toast_on; /* save_to: the slot (SAVE) or the pattern (COPY) */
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
        used += store.pat[save_to][i] != 0;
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
  toast_on = 1, toast_at = millis();
}

static void draw_toast(void) {
  uint16_t col = RGB(130, 255, 140);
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

/* ---- the effect's page: the four, the one on lit; under them how it dies away: DELAY's repeats, the tail's fall
 * (SHIMMER: and the octave over it) */
static void draw_fx(void) {
  static const uint8_t X[F_COUNT + 1] = {4, 36, 84, 140, 204};
  int ty = fx_type(patch.fx[0]), h = 4 + patch.fx[3] * 42 / 127, b = patch.fx[2];
  rect(0, 64, SCREEN_W, 82, BLACK);
  for (int i = 0; i < F_COUNT; i++) {
    int x = X[i] + i * 4, w = text_width(FNAME[i], FONT_SMALL) + 4;
    if (i == ty) {
      rect(x, 66, w, 18, FXCOL);
    }
    text(x + 2, 67, FNAME[i], i == ty ? BLACK : DIM, FONT_SMALL);
  }
  line(8, 142, 231, 142, GRID);
  if (ty == F_DELAY) {
    int step = 6 + DT_TICKS[fx_dtime(patch.fx[1])] * 2, y = h;
    rect(8, 94, 4, 48, WHITE);
    for (int x = 8 + step; x < 230 && y > 0; x += step) {
      rect(x, 142 - y, 4, y, FXCOL);
      y = y * (b * 240) / 32768;
    }
  } else if (ty) {
    int x0 = 14 + (ty == F_REVERB ? patch.fx[1] / 4 : 0);
    int32_t y = h << 12, keep = 3800 + b * 2; /* of 4096 a pixel */
    rect(8, 94, 4, 48, WHITE);
    for (int x = x0; x < 231; x++) {
      int t = (int)(y >> 12);
      if (t > 0) {
        rect(x, 142 - t, 1, t, FXCOL);
      }
      if (ty == F_SHIMMER && t > 1 && (x & 3) == 0) { /* sparks, the higher the more OCTAVE */
        rect(x, 142 - t - 2 - (int)((random32() >> 24) * patch.fx[1] >> 13), 2, 2, WHITE);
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

static void draw_filter(void) {
  int type = patch.ftype, r = patch.p[PG_MAIN][3];
  int32_t cq = patch.p[PG_MAIN][2] * 16, q1, q2, prev = 0;
  int32_t fc = type == FT_COMB ? comb_note(cq) : 12 * 256 + cq * 16 * 115 / 127; /* the note it sits on, Q8 */
  int32_t g = comb_g(r), g2 = (int32_t)(((int64_t)g * g) >> 15);
  uint32_t per = 0xFFFFFFFFu / (pitch_inc(fc, 65536) >> 8);
  filt_damp(type, r, &q1, &q2);
  rect(0, 64, SCREEN_W, 82, BLACK);
  uint16_t col = ECOLOR[patch.engine], fill = (uint16_t)((col >> 2) & 0x39E7); /* (a quarter as bright) */
  int xc = (fc - 12 * 256) * 215 / (124 * 256);                                /* CUTOFF's column */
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
    }
    int32_t y = clamp(94 - ((lg * 1233) >> 16), 66, 144); /* 1.6 px a dB */
    int32_t a = x && prev < y ? prev : y, b = x && prev > y ? prev : y;
    b = lo ? clamp(94 - ((lo * 1233) >> 16), b, 144) : b;
    rect(12 + x, y, 1, 146 - y, fill);
    rect(12 + x, a, 1, b - a + 2, lo ? (uint16_t)((col >> 1) & 0x7BEF) : col);
    prev = y;
  }
  for (int y = 66; y < 146 && type != FT_COMB; y += 4) {
    rect(12 + xc, y, 1, 2, WHITE);
  }
}

/* ---- FX held: the keys pick. White: the 16 chords; black: patterns 1..8, POLY, ARP, LATCH */
static const uint8_t KEY_WHITE[16] = {0, 2, 4, 6, 7, 9, 11, 12, 14, 16, 18, 19, 21, 23, 24, 26};
static const uint8_t KEY_BLACK[11] = {1, 3, 5, 8, 10, 13, 15, 17, 20, 22, 25};
static uint32_t keymap_lit(void) { /* the keys that are what is on now */
  uint32_t m = 1u << KEY_BLACK[pat_next & 7];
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
  char n[2] = "1";
  rect(0, 62, SCREEN_W, SCREEN_H - 62, BLACK);
  for (int i = 0; i < 16; i++) {
    int on = patch.chord == i;
    rect(1 + (i & 3) * 60, 62 + (i >> 2) * 21, 58, 19, on ? col : RGB(28, 28, 32));
    text(1 + (i & 3) * 60 + (58 - text_width(CHORDS[i].name, FONT_SMALL)) / 2, 64 + (i >> 2) * 21, CHORDS[i].name,
         on ? BLACK : WHITE, FONT_SMALL);
  }
  text(4, 153, "PAT", PATCOL, FONT_SMALL);
  for (int i = 0; i < 8; i++) {
    n[0] = (char)('1' + i);
    map_cell(36 + i * 25, 151, 23, n, pat_next == i, PATCOL);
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
  } else if (page == PG_SEQ) {
    draw_seq();
  } else if (page == PG_LFO2 || page == PG_LFO) {
    draw_lfo();
  } else if (page == PG_ENV) {
    draw_env();
  } else if (page == PG_OUT) {
    draw_out();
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
static const uint8_t SPL_CX[E_COUNT] = {20, 24, 59, 99, 141, 181, 216, 220};
static const uint8_t SPL_CY[E_COUNT] = {94, 134, 170, 186, 186, 170, 134, 94};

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
  int pic = e == E_CHIPARP ? 12 + CLIMB[step & 3] : e == E_FORMANT ? 15 + (step & 1) * 6 : e * 2 + (step & 1); /* FORMANT: A, O */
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
    int start = 650 + i * 60;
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
  for (int i = shown; i < E_COUNT && t >= 1000u + i * 50u; i++) {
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
    case PG_LFO: return k == 2 ? 4 : 0;                                             /* TARGET */
    case PG_LFO2: return k == 0 ? L_COUNT : k == 1 ? 2 : 0;                         /* SHAPE KEYSYNC */
    case PG_GLO: return k == 0 ? 4 : 0;                                             /* INVERT */
    case PG_ARP: return k == 0 ? A_COUNT : k == 1 ? RATES : k == 2 ? 4 : 0;         /* MODE RATE OCTAVE */
    case PG_SEQ: return k == 1 ? STEPS : k == 3 ? 2 : 0;                            /* LENGTH SYNC */
    case PG_FX: return k == 0 ? F_COUNT : k == 1 && fx_type(patch.fx[0]) == F_DELAY ? DTIMES : 0; /* TYPE TIME */
    default: return 0;
  }
}

static int knob_turn(int pg, int k, int v, int32_t det, int shift) { /* the value v of a page's knob k, det detents on */
  int n = choices(pg, k);
  if (!det) {
    return v;
  }
  if (pg == PG_OUT) {
    return det > 0;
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
  patch = store.patches[store.slot & 7];
  patch.engine %= E_COUNT;
  patch.chord %= CHORD_COUNT;
  for (int k = 0; k < 4; k++) {
    patch.fx[k] &= 127;
  }
  patch.ftype = patch.ftype < FT_COUNT ? patch.ftype : FT_LP12;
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
    clock_tempo((uint32_t)seq_bpm(store.seq[0]) * 100u);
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

/* a stored preset against one that was shipped: as it was, or as it was carried over from before it had its
 * LFO2 ("PRI4") or its effect ("PRI5") */
static int as_shipped(const patch_t *x, const patch_t *ship) {
  for (int v = 0; v < 4; v++) {
    patch_t was = *ship;
    for (int k = 0; k < 4; k++) {
      was.p[PG_LFO2][k] = v & 1 ? LFO2_V4[k] : was.p[PG_LFO2][k];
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
  int loaded = !settings_load(&store, sizeof store) && store.magic == STORE_MAGIC;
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
        d->p[PG_LFO2][q] = LFO2_V4[q];
      }
      for (int r = 0; r < ROUTES; r++) {
        for (int k = 0; k < 3; k++) {
          d->mtx[r][k] = o->mtx[r][k];
        }
      }
      for (int k = 0; k < 4; k++) {
        d->fx[k] = FX_INIT[k];
      }
    }
    for (int k = 0; k < 4; k++) {
      store.arp[k] = store_v4.arp[k], store.seq[k] = store_v4.seq[k];
    }
    for (int p = 0; p < PATS; p++) {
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
      for (int r = 0; r < ROUTES; r++) {
        for (int k = 0; k < 3; k++) {
          d->mtx[r][k] = o->mtx[r][k];
        }
      }
      for (int k = 0; k < 4; k++) {
        d->fx[k] = FX_INIT[k];
      }
    }
    for (int k = 0; k < 4; k++) {
      store.arp[k] = store_v5.arp[k], store.seq[k] = store_v5.seq[k];
    }
    for (int p = 0; p < PATS; p++) {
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
      for (int r = 0; r < ROUTES; r++) {
        for (int k = 0; k < 3; k++) {
          d->mtx[r][k] = o->mtx[r][k];
        }
      }
      for (int k = 0; k < 4; k++) {
        d->fx[k] = o->fx[k];
      }
      d->ftype = FT_LP12;
    }
    for (int k = 0; k < 4; k++) {
      store.arp[k] = store_v6.arp[k], store.seq[k] = store_v6.seq[k];
    }
    for (int p = 0; p < PATS; p++) {
      for (int i = 0; i < STEPS; i++) {
        store.pat[p][i] = store_v6.pat[p][i];
      }
      store.patlen[p] = store_v6.patlen[p];
    }
    store.cur_pat = store_v6.cur_pat;
    loaded = 1;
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
    for (int p = 0; p < PATS; p++) {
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
    for (int i = 0; i < 8; i++) {
      store.patches[i] = FACTORY[i];
    }
    for (int k = 0; k < 4; k++) {
      store.arp[k] = ARP_INIT[k];
      store.seq[k] = SEQ_INIT[k];
    }
    for (int p = 0; p < PATS; p++) {
      for (int i = 0; i < STEPS; i++) {
        store.pat[p][i] = PAT_INIT[p][i];
      }
      store.patlen[p] = (uint8_t)len_val(PATLEN_INIT[p]);
    }
    store.cur_pat = 0;
  }
  store.octave = (int8_t)clamp(store.octave, -2, 2);
  store.slot &= 7;
  store.outmode = store.outmode == 1; /* anything else: LINE */
  store.arp_on &= ARP_ON | ARP_LATCH;
  for (int k = 0; k < 4; k++) {
    store.arp[k] &= 127, store.seq[k] &= 127;
  }
  for (int p = 0; p < PATS; p++) {
    for (int i = 0; i < STEPS; i++) {
      store.pat[p][i] &= 127;
    }
    store.patlen[p] &= 127;
  }
  store.cur_pat &= PATS - 1;
  pat_now = pat_next = store.cur_pat;
  load_slot();
  eff_a = patch.p[PG_MAIN][0], eff_b = patch.p[PG_MAIN][1]; /* until audio() works them out */
  update_add();
  clock_setup();
  led_backlight(1);
  splash_on = 1, splash_t0 = millis(); /* the start screen first; loop() draws it */
  print("PRISM ready");
}

static uint8_t store_dirty;
static uint32_t store_at;

static void arp_switch(void) { /* on or off (LATCH stays as it was, the notes latched go) */
  store.arp_on ^= ARP_ON;
  latch_n = 0;
  arp_publish();
  store_dirty = 1, store_at = millis();
}

static void latch_switch(void) { /* LATCH on (and the arpeggiator with it) or off */
  store.arp_on = (uint8_t)(store.arp_on & ARP_LATCH ? store.arp_on & ~ARP_LATCH : ARP_ON | ARP_LATCH);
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
        pat_next = (uint8_t)i;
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
  store.pat[pat_now][i] = (uint8_t)note;
  if (++rec_pos >= STEPS) {
    rec_on = 0;
    store.patlen[pat_now] = 127;
    store_dirty = 1, store_at = millis();
    want_all = 1;
  } else if (page == PG_SEQ) {
    draw_step(i);
    draw_step(rec_pos);
  }
}

void loop(void) {
  static uint8_t held[KEY_COUNT];
  static uint8_t save_pending, shown_play = 0xFF;
  static int8_t shown_pos = -1;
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
    if (p == PG_LFO && page == PG_LFO) { /* LFO again: its second page; and back */
      p = PG_LFO2;
    }
    if (p == PG_GLO && page == PG_GLO) { /* GLO again: the output level; and back */
      p = PG_OUT;
#if LOAD_METER
      load_max = 0;
#endif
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
    int s = clamp(m[0] + e1, 0, S_COUNT - 1), d = clamp(m[1] + e2, 0, D_COUNT - 1), a = clamp(m[2] + e3, 0, 127);
    int edit = s != m[0] || d != m[1] || a != m[2];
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
    int v = pv ? knob_turn(page, k, *pv, det, shift) : 0;
    if (!pv || v == *pv) {
      continue;
    }
    int was = *pv;
    *pv = (uint8_t)v;
    draw_knob(k);
    if (page == PG_OUT) { /* kept in flash, for every preset */
      save_pending = 1;
      draw_header();
      want_scope = 1;
      continue;
    }
    if (page == PG_ARP || page == PG_SEQ) { /* not the sound: kept by itself, a moment after the last turn */
      store_dirty = 1, store_at = millis();
      if (page == PG_SEQ) {
        if (k == 0 || k == 3) {
          clock_setup();
        }
        if (k == 3) {
          draw_knob(0); /* the tempo shows EXT */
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
    if ((page == PG_MAIN && k < 2) || page == PG_ENV || page == PG_LFO || page == PG_LFO2) {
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
      save_to = (uint8_t)((save_to + dp) & 7);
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
    if (page == PG_SEQ && !rec_on && !save_dlg) {
      save_dlg = DLG_COPY;
      save_to = (uint8_t)((pat_now + dp) & (PATS - 1));
      save_dlg_at = millis();
      warn_on = 0, toast_on = 0;
      want_all = 1;
    }
    dp = 0;
  }
  if (dp && page == PG_SEQ && !rec_on) { /* on the SEQ page PRESETS picks the pattern (1..8) */
    pat_next = (uint8_t)((pat_next + dp) & (PATS - 1));
    store.cur_pat = pat_next;
    store_dirty = 1, store_at = millis();
    draw_header();
    dp = 0;
  }
  if (dp && page != PG_SEQ) {
    if (modified && !warn_on) { /* unsaved: the first turn only warns (SAVE keeps the sound, a second turn drops it) */
      warn_on = 1, warn_at = millis();
      draw_warn();
    } else {
      warn_on = 0;
      store.slot = (uint8_t)((store.slot + dp) & 7);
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
          save_pending = 1;
          toast("SAVED TO P", save_to + 1);
          break;
        case DLG_FACTORY: /* this slot's factory sound, unsaved (SAVE keeps it) */
          patch = FACTORY[store.slot];
          modified = 1;
          add_a = -1;
          toast("FACTORY SOUND, UNSAVED", 0);
          break;
        case DLG_COPY: /* the pattern's steps and length */
          for (int i = 0; i < STEPS; i++) {
            store.pat[save_to][i] = store.pat[pat_now][i];
          }
          store.patlen[save_to] = store.patlen[pat_now];
          store_dirty = 1, store_at = millis();
          toast("COPIED TO PAT", save_to + 1);
          break;
        case DLG_CLEAR:
          for (int i = 0; i < STEPS; i++) {
            store.pat[pat_now][i] = 0;
          }
          store_dirty = 1, store_at = millis();
          toast("PATTERN EMPTIED", 0);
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
  static uint32_t save_from; /* saving stalls the sound: only when silent; a long tail gets 8 s to die away */
  if (!save_pending || !env_idle || gate || seq_play) {
    save_from = millis();
  } else if (fx_idle || millis() - save_from > 8000u) {
    settings_save(&store, sizeof store);
    save_pending = 0;
  }

  update_add();

  /* the screen: what audio() changed */
  if (shown_play != seq_play) {
    shown_play = seq_play;
    draw_header();
  }
  if (shown_pat != pat_now) { /* the pattern changed (at the end of the last one): its steps, the header */
    shown_pat = pat_now;
    want_all |= keymap_on;
    if (page == PG_SEQ && !overlay()) {
      draw_header();
      draw_seq();
      draw_knob(1);
      shown_pos = seq_pos;
    }
  }
  if (page == PG_SEQ && !overlay() && shown_pos != seq_pos) {
    int8_t was = shown_pos;
    shown_pos = seq_pos;
    if (was >= 0) {
      draw_step(was);
    }
    if (shown_pos >= 0) {
      draw_step(shown_pos);
    }
  }
  icon_update();
  if (want_all) {
    want_all = want_scope = 0;
    draw_all();
    shown_pos = seq_pos;
  } else if (page == PG_FILT && !overlay() && want_scope && millis() - scope_at > 50) {
    want_scope = 0;
    scope_at = millis();
    draw_filter();
  } else if ((page == PG_FX || page == PG_OUT) && !overlay() && want_scope) {
    want_scope = 0;
    draw_middle();
#if LOAD_METER
  } else if (page == PG_OUT && !overlay() && millis() - scope_at > 250) {
    scope_at = millis();
    draw_load();
#endif
  } else if ((page == PG_LFO2 || page == PG_LFO) && !overlay() && millis() - scope_at > 70 &&
             (want_scope || lfo_drawn_w != lfo_hist_w || lfo_drawn_shape != lfo_shape(patch.p[PG_LFO2][0]))) {
    want_scope = 0;
    scope_at = millis(); /* the LFO's place, ~14 times a second */
    draw_lfo();
  } else if (page == PG_ENV && !overlay() && millis() - scope_at > 70 && (want_scope || env_drawn != env_now)) {
    want_scope = 0;
    scope_at = millis(); /* the envelope's level, ~14 times a second while it moves */
    draw_env();
  } else if ((page == PG_MAIN || page == PG_GLO || page == PG_ARP) && !overlay() && millis() - scope_at > 70 &&
             (want_scope || eff_a != scope_a || eff_b != scope_b || (icon_on && icon_now() != icon_shown))) {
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
                                     : p == page || (p == PG_LFO && page == PG_LFO2) || (p == PG_GLO && page == PG_OUT) ||
                                           (p == PG_MAIN && page == PG_FILT));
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
