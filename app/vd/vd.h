/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
 * VIBEMACHINE WAVE EDITION: a three-track synthesizer groovebox for the M-VAVE
 * FM-1, built on the BEAT EDITION sequencer, sync and FX rack.
 * Shared state between the control task (UI, storage) and the audio ISR. */
#ifndef VD_H
#define VD_H
#include <stdint.h>
#include "fm1.h"
/* Control-side code is optimised for size (the firmware image is tight). */
#define VD_SMALL __attribute__((minsize))

enum {
    VD_PARTS = 3, VD_STEPS = 64, VD_PATTERNS = 16, VD_BANKS = 6,
    VD_NSOUND = 40,         /* patch library */
    VD_NKIT = 12,           /* "sets": one patch per track */
    VD_NSYN = 40, VD_STYLES = 12, VD_NWAVE = 12, VD_NSCALE = 8,
    VD_SLOTS = 11,          /* one performance FX per black key */
    VD_FX_TYPES = 29,
    VD_SONG = 32,           /* song chain entries */
    VD_UNDO = 4
};
enum { VD_BASS, VD_LEAD, VD_PAD };
/* Step flags: plain note, accent, slide (legato/tie into the next note), roll. */
enum { VD_HIT = 0, VD_ACCENT = 1, VD_SLIDE = 2, VD_RATCHET = 3 };
/* Patch parameters (uint8 0..127 unless noted). */
enum {
    SY_WAVE_A, SY_MORPH_A, SY_UNISON, SY_DETUNE,        /* unison 1..4 */
    SY_WAVE_B, SY_MORPH_B, SY_PITCH_B, SY_MIX_B,        /* pitch: 40..88 = -24..+24 st */
    SY_SUB, SY_NOISE, SY_CHORD, SY_GLIDE,               /* chord 0..7 */
    SY_FTYPE, SY_CUTOFF, SY_RESO, SY_DRIVE,             /* ftype 0..4 */
    SY_FENV, SY_FATK, SY_FDEC, SY_ENV_MORPH,            /* fenv, env_morph: 64 = 0 */
    SY_ATK, SY_DEC, SY_SUS, SY_REL,
    SY_LFO_RATE, SY_LFO_SHAPE, SY_LFO_CUT, SY_LFO_MORPH, /* lfo_cut/morph: 64 = 0 */
    SY_LFO_PITCH, SY_LFO_AMP, SY_CRUSH, SY_SPREAD,
    SY_KEYTRACK, SY_VEL_FILTER, SY_VEL_AMP, SY_ENV_PITCH, /* env_pitch: 64 = 0 */
    SY_PITCH_DEC, SY_FENV_SUS, SY_LFO_FADE, SY_LFO_MODE  /* lfo_mode: 0 free, 1 restart on each note */
};
enum { VD_FX_DIST, VD_FX_DELAY, VD_FX_REVERB, VD_FX_CRUSH, VD_FX_SHUTTER,
       VD_FX_PHASER, VD_FX_GATE, VD_FX_FILTER, VD_FX_STUTTER, VD_FX_RING,
       VD_FX_FLANGER, VD_FX_TAPESTOP, VD_FX_REVERSE, VD_FX_SCATTER, VD_FX_ROLL,
       VD_FX_FREEZE, VD_FX_OCTDOWN, VD_FX_SLICER, VD_FX_BITFLIP, VD_FX_COMB, VD_FX_MANGLE,
       VD_FX_CHORUS, VD_FX_AUTOPAN, VD_FX_PUMP, VD_FX_TAPE, VD_FX_WAH, VD_FX_SQUASH, VD_FX_PITCH, VD_FX_FORMANT };
/* Live performance modifiers (PERFORM page), not stored. */
enum { VD_PERF_HALF = 1, VD_PERF_DOUBLE = 2, VD_PERF_REVERSE = 4, VD_PERF_REPEAT = 8,
       VD_PERF_RANDOM = 16, VD_PERF_BUILD = 32, VD_PERF_DROP = 64, VD_PERF_BREAK = 128 };

/* note 0 = empty step, else MIDI note 1..127; flag = VD_HIT.. VD_RATCHET. */
typedef struct {
    uint8_t note[VD_PARTS][VD_STEPS];
    uint8_t flag[VD_PARTS][VD_STEPS];
    uint8_t len;   /* 1..64 */
    uint8_t swing; /* 50..75 % */
} vd_pattern;

typedef struct {
    uint8_t p[VD_PARTS][VD_NSYN];  /* editable patch, copied from a sound */
    uint8_t preset[VD_PARTS];      /* sound it came from */
    int8_t tune[VD_PARTS];         /* transpose, semitones -24..24 */
    uint8_t level[VD_PARTS];       /* 0..127 */
    int8_t pan[VD_PARTS];          /* -63..63 */
} vd_kit;

typedef struct { uint8_t type, a, b, c, d, wet, latch; } vd_slot;   /* four parameters per effect */
typedef struct { uint8_t pat, reps; } vd_song_entry;

/* One bank: sixteen patterns, its kit, its FX rack and its song. */
typedef struct {
    vd_pattern pat[VD_PATTERNS];
    vd_kit kit;
    vd_slot fx[VD_SLOTS];
    uint16_t bpm10;     /* tempo x10: 300..3000 */
    uint8_t synthvol;    /* master synth volume 0..127 */
    uint8_t mute, solo; /* bit per part */
    uint8_t cur;        /* playing/edited pattern */
    uint8_t gstyle, glen, gdens, gvar, gkit; /* RANDOM page */
    vd_song_entry song[VD_SONG];
    uint8_t song_len, song_loop;
    uint8_t root, scale;   /* key for RANDOM and the scale lock */
} vd_bank;

/* sync: 0 internal, 1 external (slave), 2 auto. channel 16 = omni.
 * ports: MIDI output bits (1 << FM1_MIDI_USB/BLE), 0 = stock routing.
 * apc: 0 off, 1 APC mini (mk1), 2 APC mini mk2. */
typedef struct {
    uint8_t theme, channel, sync, clock_out, notes_out, bank, thru, ports;
    uint8_t apc, song_mode, reserved[2];
} vd_prefs;

extern vd_bank vd;          /* the bank being played and edited */
extern vd_prefs vd_pref;

/* ---------- audio (vd_audio.c) ---------- */
void vd_audio_init(void);
FM1_AUDIO_CODE void vd_audio_render(int32_t *out);
void vd_play(int on);
void vd_rec(unsigned mode);
void vd_note(unsigned part, unsigned note, unsigned velocity127, int on, int record); /* live keyboard */
void vd_preview(unsigned part, unsigned note);  /* short one-shot note */
void vd_live_track(unsigned part);             /* track played by OMNI MIDI */
void vd_queue(unsigned pattern);      /* switch at next bar (now if stopped) */
void vd_jump(unsigned pattern);       /* switch now, restart the pattern */
void vd_pan_update(void);
int vd_playing(void);
unsigned vd_step(void);
unsigned vd_queued(void);
unsigned vd_beat_phase(void);
unsigned vd_ext_bpm10(void);
int vd_following(void);
int vd_armed(void);
unsigned vd_clock_source(void);        /* 0 DIN, 1 USB, 2 BLE, 3 none */
unsigned vd_midi_in_count(unsigned src);
unsigned vd_midi_out_count(void);
unsigned vd_scope(int8_t *dst, unsigned n);
float vd_meter(unsigned part);
float vd_level(void);                  /* output envelope, for the smiley */
unsigned vd_fx_active(void);           /* slots sounding (bits 0..26) */
void vd_fx_hold(uint32_t mask);        /* slots held by the panel */
void vd_perform(unsigned mask);
unsigned vd_song_pos(void);            /* entry being played */
void vd_song_restart(unsigned entry);
unsigned vd_flash_mask(void);
void vd_midi_receive(unsigned source, const uint8_t *m, unsigned n); /* routing task */
int vd_apc_pop(uint32_t *msg);         /* control task: APC mini input */
uint32_t vd_record_revision(void);

/* ---------- sounds / tables (vd_kits.c) ---------- */
extern const char *const vd_part_names[VD_PARTS];
extern const char *const vd_part_short[VD_PARTS];
const char *vd_sound_name(unsigned part, unsigned preset);
unsigned vd_sound_family(unsigned preset);   /* 0 bass 1 lead 2 pad 3 pluck 4 chip 5 fx */
const char *vd_kit_name(unsigned kit);
const char *vd_style_name(unsigned style);
int vd_kit_style(void);
void vd_set_sound(unsigned part, unsigned preset);
void vd_set_kit(unsigned kit);
void vd_style_kit(unsigned style);
unsigned vd_style_bpm10(unsigned style);
extern const char *const vd_syn_names[VD_NSYN];
unsigned vd_syn_max(unsigned k);             /* range of a parameter */
unsigned vd_syn_min(unsigned k);
void vd_syn_text(unsigned k, unsigned v, char *out);
extern const char *const vd_scale_names[VD_NSCALE];
extern const uint8_t vd_scales[VD_NSCALE][8];  /* count, then semitones */
void vd_note_name(unsigned note, char *out);
extern const char *const vd_fx_names[VD_FX_TYPES];
extern const char *const vd_fx_short[VD_FX_TYPES];
extern const char *const vd_fx_pnames[VD_FX_TYPES][4];
void vd_fx_type_defaults(vd_slot *s);  /* parameters of a freshly chosen type */
extern const uint16_t vd_fx_colors[VD_FX_TYPES];
void vd_fx_text(unsigned type, unsigned k, unsigned v, char *out);
void vd_fx_defaults(vd_slot fx[VD_SLOTS]);
void vd_bank_defaults(vd_bank *b);
void vd_pattern_clear(vd_pattern *p);

/* ---------- generator (vd_gen.c) ---------- */
void vd_generate(vd_pattern *p, unsigned style, unsigned len, unsigned density, unsigned variation);
void vd_mutate(vd_pattern *p);

/* ---------- storage (vd_store.c) ---------- */
void vd_store_init(void);
int vd_bank_load(unsigned bank);
int vd_bank_save(unsigned bank);
int vd_prefs_save(void);
int vd_prefs_load(void);

/* ---------- MIDI out helpers (midi_router.c) ---------- */
FM1_AUDIO_CODE void vd_midi_emit(unsigned status, unsigned a, unsigned b);
FM1_AUDIO_CODE void vd_midi_thru(unsigned source, unsigned status, unsigned a, unsigned b);

static inline __attribute__((always_inline)) float vd_clampf(float v, float lo, float hi)
{ return v < lo ? lo : v > hi ? hi : v; }
#endif
