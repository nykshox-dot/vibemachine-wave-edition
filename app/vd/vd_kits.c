/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
 * VIBEMACHINE WAVE EDITION: patch library, sets, scales, parameter names
 * and the FX rack tables (control task). */
#include "vd.h"
#include <string.h>

#include "vd_sounds.inc"
extern const uint8_t vd_style_tab[VD_STYLES][6];

const char *const vd_part_names[VD_PARTS] = {"BASS", "LEAD", "KEYS"};
const char *const vd_part_short[VD_PARTS] = {"BS", "LD", "KY"};

VD_SMALL const char *vd_sound_name(unsigned part, unsigned preset) { (void)part; return preset < VD_NSOUND ? vd_sound_names_tab[preset] : "?"; }
VD_SMALL unsigned vd_sound_family(unsigned preset) { return preset < VD_NSOUND ? vd_sound_family_tab[preset] : 0; }
VD_SMALL const char *vd_kit_name(unsigned kit) { return kit < VD_NKIT ? vd_kit_names_tab[kit] : "MIXED"; }
VD_SMALL const char *vd_style_name(unsigned style) { return style < VD_STYLES ? vd_style_names_tab[style] : "?"; }
VD_SMALL unsigned vd_style_bpm10(unsigned style) { return style < VD_STYLES ? vd_style_tab[style][0] * 10U : 1200; }

VD_SMALL void vd_set_sound(unsigned part, unsigned preset)
{
    if (part >= VD_PARTS || preset >= VD_NSOUND) return;
    memcpy(vd.kit.p[part], vd_sounds[preset], VD_NSYN);
    vd.kit.preset[part] = (uint8_t)preset;
}
VD_SMALL void vd_set_kit(unsigned kit)
{
    if (kit >= VD_NKIT) return;
    for (unsigned i = 0; i < VD_PARTS; ++i) vd_set_sound(i, vd_kit_tab[kit][i]);
}
/* The set whose sounds are all loaded (edits allowed), or -1. */
VD_SMALL int vd_kit_style(void)
{
    for (unsigned k = 0; k < VD_NKIT; ++k) {
        unsigned i = 0;
        while (i < VD_PARTS && vd.kit.preset[i] == vd_kit_tab[k][i]) ++i;
        if (i == VD_PARTS) return (int)k;
    }
    return -1;
}
VD_SMALL void vd_style_kit(unsigned style) { vd_set_kit(style < VD_NKIT ? style : 0); }

/* ---------- scales ---------- */
const char *const vd_scale_names[VD_NSCALE] = {"MINOR", "MAJOR", "DORIAN", "PHRYGIAN", "HARMONIC", "PENTA MIN", "PENTA MAJ", "LYDIAN"};
const uint8_t vd_scales[VD_NSCALE][8] = {
    {7, 0, 2, 3, 5, 7, 8, 10}, {7, 0, 2, 4, 5, 7, 9, 11}, {7, 0, 2, 3, 5, 7, 9, 10}, {7, 0, 1, 3, 5, 7, 8, 10},
    {7, 0, 2, 3, 5, 7, 8, 11}, {5, 0, 3, 5, 7, 10, 0, 0}, {5, 0, 2, 4, 7, 9, 0, 0}, {7, 0, 2, 4, 6, 7, 9, 11}};
VD_SMALL void vd_note_name(unsigned note, char *out)
{
    static const char nm[12][3] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    if (!note || note > 127) { strcpy(out, "--"); return; }
    strcpy(out, nm[note % 12U]);
    unsigned o = note / 12U;
    char d[3] = {o ? (char)('0' + o - 1) : '-', o ? 0 : '1', 0};
    strcat(out, d);
}

/* ---------- the 32 patch parameters ---------- */
const char *const vd_syn_names[VD_NSYN] = {
    "WAVE A", "MORPH A", "UNISON", "DETUNE", "WAVE B", "MORPH B", "PITCH B", "MIX B",
    "SUB", "NOISE", "CHORD", "GLIDE", "FILTER", "CUTOFF", "RESONANCE", "DRIVE",
    "FILTER ENV", "F ATTACK", "F DECAY", "ENV>MORPH", "ATTACK", "DECAY", "SUSTAIN", "RELEASE",
    "LFO RATE", "LFO SHAPE", "LFO>CUTOFF", "LFO>MORPH", "LFO>PITCH", "LFO>AMP", "CRUSH", "SPREAD",
    "KEY TRACK", "VEL>FILTER", "VEL>AMP", "PITCH ENV", "PITCH DECAY", "F SUSTAIN", "LFO FADE IN", "LFO MODE"};
VD_SMALL unsigned vd_syn_max(unsigned k)
{
    switch (k) {
    case SY_WAVE_A: case SY_WAVE_B: return VD_NWAVE - 1;
    case SY_UNISON: return 4;
    case SY_CHORD: return 8;
    case SY_FTYPE: return 4;
    case SY_LFO_SHAPE: return 5;
    case SY_LFO_MODE: return 1;
    case SY_PITCH_B: return 88;
    default: return 127;
    }
}
VD_SMALL unsigned vd_syn_min(unsigned k) { return k == SY_UNISON ? 1 : k == SY_PITCH_B ? 40 : 0; }
VD_SMALL static void put_int(char *out, int v)
{
    char tmp[12]; unsigned n = 0, neg = v < 0; unsigned u = neg ? (unsigned)-v : (unsigned)v;
    do { tmp[n++] = (char)('0' + u % 10); u /= 10; } while (u);
    if (neg) *out++ = '-';
    while (n) *out++ = tmp[--n];
    *out = 0;
}
VD_SMALL static void put_ms(char *out, unsigned v)
{
    /* same curve as the engine: 0.5 ms * 2^(v/127*14) */
    unsigned ms10 = 5, e = v * 14U;
    for (unsigned i = 0; i < e / 127U; ++i) ms10 *= 2U;
    ms10 += ms10 * (e % 127U) / 127U * 7U / 10U;
    if (ms10 < 10000) { put_int(out, (int)(ms10 / 10U)); strcat(out, " MS"); }
    else { put_int(out, (int)(ms10 / 10000U)); strcat(out, "."); char d[2] = {(char)('0' + ms10 / 1000U % 10U), 0}; strcat(out, d); strcat(out, " S"); }
}
VD_SMALL void vd_syn_text(unsigned k, unsigned v, char *out)
{
    static const char *const wave[VD_NWAVE] = {"SAW", "PULSE", "SHAPE", "FOLD", "FM", "SYNC", "PHASE", "CHIP", "NES TRI", "VOWEL", "NOISE", "BITS"};
    static const char *const filt[5] = {"LP 12", "LP 24", "BAND", "HIGH", "OFF"};
    static const char *const chord[9] = {"OFF", "OCTAVE", "FIFTH", "OCT+5", "MAJOR", "MINOR", "MINOR 7", "MAJOR 7", "SUS 4"};
    static const char *const shape[6] = {"SINE", "TRIANGLE", "SAW DOWN", "SQUARE", "RANDOM", "RAMP UP"};
    static const char *const sync[10] = {"2 BARS", "1 BAR", "1/2", "1/4", "1/4T", "1/8", "1/8T", "1/16", "1/16T", "1/32"};
    switch (k) {
    case SY_WAVE_A: case SY_WAVE_B: strcpy(out, wave[v < VD_NWAVE ? v : 0]); return;
    case SY_FTYPE: strcpy(out, filt[v < 5 ? v : 0]); return;
    case SY_CHORD: strcpy(out, chord[v < 9 ? v : 0]); return;
    case SY_LFO_SHAPE: strcpy(out, shape[v < 6 ? v : 0]); return;
    case SY_UNISON: put_int(out, (int)v); strcat(out, v == 1 ? " VOICE" : " VOICES"); return;
    case SY_PITCH_B: put_int(out, (int)v - 64); strcat(out, " ST"); return;
    case SY_FENV: case SY_ENV_MORPH: case SY_LFO_CUT: case SY_LFO_MORPH: case SY_ENV_PITCH: put_int(out, (int)v - 64); return;
    case SY_LFO_MODE: strcpy(out, v ? "RESTART" : "FREE"); return;
    case SY_KEYTRACK: case SY_VEL_FILTER: case SY_VEL_AMP: case SY_FENV_SUS: put_int(out, (int)(v * 100U / 127U)); strcat(out, "%"); return;
    case SY_FATK: case SY_FDEC: case SY_ATK: case SY_DEC: case SY_REL: case SY_GLIDE: case SY_PITCH_DEC: case SY_LFO_FADE:
        if ((k == SY_GLIDE || k == SY_LFO_FADE) && !v) { strcpy(out, "OFF"); return; }
        put_ms(out, v); return;
    case SY_LFO_RATE:
        if (v < 80) { strcpy(out, sync[v / 8U]); return; }
        { unsigned hz10 = 1; for (unsigned i = 0; i < (v - 80U) * 764U / 4700U; ++i) hz10 *= 2U; put_int(out, (int)(hz10 / 10U)); strcat(out, "."); char d[2] = {(char)('0' + hz10 % 10U), 0}; strcat(out, d); strcat(out, " HZ"); }
        return;
    case SY_CUTOFF: {
        unsigned hz = 20, e = v * 10U;
        for (unsigned i = 0; i < e / 127U; ++i) hz *= 2U;
        hz += hz * (e % 127U) / 127U * 7U / 10U;
        if (hz < 1000) { put_int(out, (int)hz); strcat(out, " HZ"); }
        else { put_int(out, (int)(hz / 1000U)); strcat(out, "."); char d[2] = {(char)('0' + hz / 100U % 10U), 0}; strcat(out, d); strcat(out, " KHZ"); }
        return;
    }
    default: put_int(out, (int)v);
    }
}

/* ---------- FX rack ---------- */
const char *const vd_fx_names[VD_FX_TYPES] = {"DIST", "DELAY", "REVERB", "CRUSH", "SHUTTER", "PHASER", "GATE",
    "FILTER", "STUTTER", "RING", "FLANGER", "TAPE STOP", "REVERSE", "SCATTER", "ROLL", "FREEZE", "OCT DOWN",
    "SLICER", "BITFLIP", "COMB", "MANGLE", "CHORUS", "AUTO PAN", "PUMP", "TAPE", "WAH", "SQUASH", "PITCH", "FORMANT"};
const char *const vd_fx_short[VD_FX_TYPES] = {"DS", "DL", "RV", "CR", "SH", "PH", "GT", "FL", "ST", "RG",
    "FG", "TS", "RE", "SC", "RO", "FZ", "OC", "SL", "BF", "CB", "MG", "CH", "AP", "PU", "TP", "WA", "SQ", "PT", "FO"};
const char *const vd_fx_pnames[VD_FX_TYPES][4] = {
    {"DRIVE", "TONE", "TYPE", "LEVEL"}, {"TIME", "FEEDBACK", "TONE", "MODE"}, {"SIZE", "DAMP", "WIDTH", "LOW CUT"},
    {"BITS", "RATE", "DRIVE", "SMOOTH"}, {"RHYTHM", "OPEN", "SMOOTH", "DEPTH"}, {"SPEED", "FEEDBACK", "DEPTH", "CENTER"},
    {"PATTERN", "SMOOTH", "DEPTH", "LENGTH"}, {"SWEEP", "RESO", "DRIVE", "WOBBLE"}, {"LENGTH", "DECAY", "PITCH", "GATE"},
    {"FREQ", "DEPTH", "SHAPE", "DRIFT"}, {"SPEED", "DEPTH", "MANUAL", "STEREO"}, {"TIME", "CURVE", "WOBBLE", "DARKEN"},
    {"LENGTH", "DECAY", "TONE", "SWELL"}, {"GRAIN", "REVERSE", "RANGE", "PITCH"}, {"START", "ACCEL", "TONE", "SHORTEST"},
    {"SIZE", "TONE", "DRIFT", "LEVEL"}, {"WINDOW", "DRY", "TONE", "DRIVE"}, {"SLICE", "CHAOS", "REVERSE", "RANGE"},
    {"BITS", "AMOUNT", "RATE", "MODE"}, {"PITCH", "FEEDBACK", "DAMP", "SPREAD"}, {"SLICE", "CHAOS", "GAPS", "STUTTER"},
    {"RATE", "DEPTH", "VOICES", "WIDTH"}, {"RATE", "DEPTH", "SHAPE", "PHASE"}, {"RATE", "DEPTH", "RELEASE", "ATTACK"},
    {"WOW", "FLUTTER", "SATURATE", "TONE"}, {"FREQ", "RESO", "AMOUNT", "MODE"}, {"AMOUNT", "RATIO", "ATTACK", "RELEASE"},
    {"INTERVAL", "DRY", "WINDOW", "DETUNE"}, {"VOWEL", "MOVE", "RESO", "DRIVE"}};
#define RGB(r, g, b) (uint16_t)((((r) >> 3) << 11) | (((g) >> 2) << 5) | ((b) >> 3))
const uint16_t vd_fx_colors[VD_FX_TYPES] = {RGB(255, 59, 31), RGB(255, 159, 28), RGB(61, 123, 255),
    RGB(255, 232, 31), RGB(255, 43, 214), RGB(31, 244, 255), RGB(230, 255, 77), RGB(163, 92, 255),
    RGB(255, 31, 110), RGB(214, 31, 255), RGB(31, 255, 176), RGB(255, 179, 71), RGB(124, 255, 31),
    RGB(240, 240, 240), RGB(255, 90, 160), RGB(120, 200, 255), RGB(200, 120, 255), RGB(255, 210, 120),
    RGB(255, 60, 60), RGB(60, 255, 120), RGB(255, 255, 0), RGB(130, 255, 255), RGB(255, 150, 230),
    RGB(255, 110, 40), RGB(200, 170, 120), RGB(180, 255, 90), RGB(255, 200, 200), RGB(150, 160, 255), RGB(255, 120, 255)};
/* Parameters shown as names: key = type * 4 + parameter, then the choices
 * separated by '|' (a knob is split evenly between them). */
static const struct { uint8_t key; const char *list; } fx_enums[] = {
    {VD_FX_DIST * 4 + 2, "SOFT|HARD|FOLD|BITE"},
    {VD_FX_DELAY * 4, "1/16|1/8|3/16|1/4|3/8|1/2"}, {VD_FX_DELAY * 4 + 3, "MONO|WIDE|PING PONG"},
    {VD_FX_SHUTTER * 4, "1/4|1/8|1/8T|1/16|1/16T|1/32"},
    {VD_FX_GATE * 4, "P1|P2|P3|P4|P5|P6|P7|P8"},
    {VD_FX_STUTTER * 4, "1/4|1/8|1/16|1/32|1/64"}, {VD_FX_REVERSE * 4, "1/4|1/8|1/16|1/32|1/64"},
    {VD_FX_ROLL * 4, "1/4|1/8|1/16|1/32|1/64"},
    {VD_FX_SLICER * 4, "1/8|1/16|1/32"}, {VD_FX_MANGLE * 4, "1/8|1/16|1/32"},
    {VD_FX_BITFLIP * 4 + 3, "XOR|ZERO|SET"}, {VD_FX_CHORUS * 4 + 2, "1|2|3"},
    {VD_FX_AUTOPAN * 4, "1 BAR|1/2|1/4|1/8|1/16|1/32"}, {VD_FX_AUTOPAN * 4 + 2, "SINE|TRIANGLE|SQUARE"},
    {VD_FX_PUMP * 4, "1/2|1/4|1/8|1/16"}, {VD_FX_WAH * 4 + 3, "LFO 1/4|LFO 1/8|LFO 1/16|ENVELOPE"},
    {VD_FX_FORMANT * 4, "A|A-E|E|E-I|I|I-O|O|O-U|U"}, {VD_FX_FORMANT * 4 + 1, "OFF|1 BAR|1/2|1/4|1/8|1/16"},
};
VD_SMALL static void fx_int(char *out, int v, const char *unit)
{
    char tmp[12]; unsigned n = 0, neg = v < 0; unsigned u = neg ? (unsigned)-v : (unsigned)v;
    do { tmp[n++] = (char)('0' + u % 10); u /= 10; } while (u);
    if (neg) *out++ = '-';
    while (n) *out++ = tmp[--n];
    *out = 0;
    strcat(out, unit);
}
VD_SMALL void vd_fx_text(unsigned type, unsigned k, unsigned v, char *out)
{
    unsigned key = type * 4U + k;
    for (unsigned e = 0; e < sizeof fx_enums / sizeof fx_enums[0]; ++e) {
        if (fx_enums[e].key != key) continue;
        const char *l = fx_enums[e].list;
        unsigned n = 1;
        for (const char *c = l; *c; ++c) n += *c == '|';
        unsigned want = v * n / 128U;
        while (want--) { while (*l != '|') ++l; ++l; }
        unsigned len = 0;
        while (l[len] && l[len] != '|') { out[len] = l[len]; ++len; }
        out[len] = 0;
        return;
    }
    switch (key) {
    case VD_FX_CRUSH * 4: fx_int(out, 16 - (int)(v * 14U / 127U), " BIT"); return;
    case VD_FX_FILTER * 4: strcpy(out, v < 60 ? "LOWPASS" : v > 68 ? "HIPASS" : "OPEN"); return;
    case VD_FX_STUTTER * 4 + 2: fx_int(out, ((int)v - 64) * 12 / 64, " ST"); return;
    case VD_FX_SQUASH * 4 + 1: fx_int(out, 1 + (int)(v * 19U / 127U), ":1"); return;
    case VD_FX_PITCH * 4: { int st = (int)((v * 24U + 63U) / 127U) - 12; if (st > 0) *out++ = '+'; fx_int(out, st, " ST"); return; }
    case VD_FX_PITCH * 4 + 3: fx_int(out, ((int)v - 64) * 50 / 64, " CT"); return;
    default: fx_int(out, (int)v, "");
    }
}
/* Sensible starting values for every type (A, B, C, D). */
static const uint8_t fx_type_def[VD_FX_TYPES][4] = {
    {70, 60, 0, 80}, {70, 60, 90, 0}, {80, 50, 90, 20}, {90, 60, 30, 20}, {80, 50, 70, 127},
    {40, 60, 80, 50}, {40, 30, 127, 100}, {25, 80, 20, 0}, {64, 110, 64, 127}, {60, 90, 0, 0},
    {30, 80, 10, 60}, {60, 60, 40, 80}, {40, 120, 100, 60}, {50, 60, 60, 20}, {30, 80, 100, 40},
    {30, 80, 30, 80}, {60, 20, 100, 0}, {64, 90, 30, 60}, {70, 70, 60, 0}, {50, 90, 40, 40},
    {64, 100, 50, 80}, {40, 60, 64, 100}, {50, 90, 0, 0}, {50, 110, 60, 10}, {50, 40, 60, 90},
    {40, 90, 90, 32}, {70, 60, 30, 50}, {85, 40, 60, 64}, {30, 70, 90, 30}};
VD_SMALL void vd_fx_type_defaults(vd_slot *s)
{
    unsigned t = s->type < VD_FX_TYPES ? s->type : 0;
    s->a = fx_type_def[t][0]; s->b = fx_type_def[t][1]; s->c = fx_type_def[t][2]; s->d = fx_type_def[t][3];
}
/* One effect per black key (F#3 ... F#5). Any slot can take any type. */
VD_SMALL void vd_fx_defaults(vd_slot fx[VD_SLOTS])
{
    static const uint8_t def[VD_SLOTS] = {VD_FX_FILTER, VD_FX_SLICER, VD_FX_MANGLE, VD_FX_STUTTER, VD_FX_ROLL,
        VD_FX_DELAY, VD_FX_REVERB, VD_FX_PUMP, VD_FX_DIST, VD_FX_TAPESTOP, VD_FX_WAH};
    for (unsigned s = 0; s < VD_SLOTS; ++s) {
        fx[s].type = def[s]; vd_fx_type_defaults(&fx[s]); fx[s].wet = 127; fx[s].latch = 0;
    }
}

VD_SMALL void vd_pattern_clear(vd_pattern *p)
{
    memset(p->note, 0, sizeof p->note);
    memset(p->flag, 0, sizeof p->flag);
    p->len = 16; p->swing = 50;
}
VD_SMALL void vd_bank_defaults(vd_bank *b)
{
    static const uint8_t level[VD_PARTS] = {110, 90, 82};
    static const int8_t pan[VD_PARTS] = {0, -6, 6};
    memset(b, 0, sizeof *b);
    vd_fx_defaults(b->fx);
    for (unsigned i = 0; i < VD_PATTERNS; ++i) vd_pattern_clear(&b->pat[i]);
    for (unsigned i = 0; i < VD_PARTS; ++i) {
        memcpy(b->kit.p[i], vd_sounds[vd_kit_tab[0][i]], VD_NSYN);
        b->kit.preset[i] = vd_kit_tab[0][i];
        b->kit.level[i] = level[i]; b->kit.pan[i] = pan[i];
    }
    b->bpm10 = 1400; b->synthvol = 100; b->cur = 0;
    b->gstyle = 0; b->glen = 1; b->gdens = 55; b->gvar = 30; b->gkit = 1;
    b->root = 5; b->scale = 0;   /* F minor */
    b->song[0].pat = 0; b->song[0].reps = 2; b->song_len = 1; b->song_loop = 1;
    if (b == &vd) vd_generate(&b->pat[0], 0, 32, 55, 0);   /* starter idea */
}
