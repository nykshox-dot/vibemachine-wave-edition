/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
 * VIBEMACHINE WAVE EDITION audio: three synthesizer tracks, the note step
 * sequencer (accents, slides, rolls, swing), MIDI clock and the FX rack.
 *
 * Everything reachable from vd_audio_render runs in the audio interrupt and
 * must stay in internal SRAM: no libc or libm calls, no double precision,
 * no 64-bit division. Helpers are forced inline into SRAM functions. */
#include "vd.h"

#define VD_SR 44100.0f
#define VD_INV_SR (1.0f / 44100.0f)
#define VD_BLOCK FM1_BLOCK_FRAMES
#define VD_INLINE static inline __attribute__((always_inline))

/* FX memory (internal RAM). Reduce these if the firmware link reports a
 * runtime heap below the SDK minimum. */
#ifndef VD_HIST
#define VD_HIST 16384  /* FX history (slicer, stutter, reverse...): 16-bit, 0.37 s */
#endif
#ifndef VD_DLY
#define VD_DLY 8192    /* delay line, half rate: 0.37 s */
#endif

/* ===================================================================== */
/*                           small fast math                              */
/* ===================================================================== */
VD_INLINE int vfloor(float x) { int i = (int)x; return x < (float)i ? i - 1 : i; }
static FM1_AUDIO_CODE __attribute__((noinline)) float vexp2(float x)
{
    if (x < -120.0f) return 0.0f;
    if (x > 120.0f) x = 120.0f;
    int i = vfloor(x);
    float f = x - (float)i;
    float p = 1.0f + f * (0.6931472f + f * (0.2402265f + f * (0.0555041f + f * (0.0096181f + f * 0.0013334f))));
    union { float f; int32_t i; } u;
    u.i = (i + 127) << 23;
    return p * u.f;
}
VD_INLINE float vexp(float x) { return vexp2(x * 1.4426950f); }
/* VibeMachine's Synth.tanh: rational, clamped at +-3. */
VD_INLINE float vtanh(float x)
{
    if (x > 3.0f) return 1.0f;
    if (x < -3.0f) return -1.0f;
    float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}
/* sin(2*pi*t) for t in [0,1). */
VD_INLINE float vsin_turn(float t)
{
    float z = 2.0f * t - 1.0f;              /* sin(2 pi t) = -sin(pi z) */
    float az = z < 0 ? -z : z;
    float y = 4.0f * z * (1.0f - az);
    float ay = y < 0 ? -y : y;
    y = 0.225f * (y * ay - y) + y;
    return -y;
}
/* tan(a) for 0 <= a < 1.5 (bilinear prewarp), via Taylor sine/cosine. */
static FM1_AUDIO_CODE __attribute__((noinline)) float vtan(float a)
{
    float a2 = a * a;
    float s = a * (1.0f - a2 / 6.0f * (1.0f - a2 / 20.0f * (1.0f - a2 / 42.0f * (1.0f - a2 / 72.0f * (1.0f - a2 / 110.0f)))));
    float c = 1.0f - a2 / 2.0f * (1.0f - a2 / 12.0f * (1.0f - a2 / 30.0f * (1.0f - a2 / 56.0f * (1.0f - a2 / 90.0f * (1.0f - a2 / 132.0f)))));
    return c > 1e-4f ? s / c : 1e4f;
}
VD_INLINE float fabsf_(float x) { return x < 0 ? -x : x; }
/* Unsigned to float through a signed conversion (no runtime helper). */
#define UF(x) ((float)(int32_t)(x))

/* ===================================================================== */
/*                     cross-task queues and requests                     */
/* ===================================================================== */
#ifdef FM1_HOST_TEST
#define VD_BARRIER() do {} while (0)
#else
#define VD_BARRIER() __asm__ volatile("csync" ::: "memory")
#endif
enum { RING = 64 };
struct ring { volatile uint32_t read, write; uint32_t data[RING]; };
static struct ring hits;   /* control task → audio: panel pads */
static struct ring midi;   /* MIDI routing task → audio: clock, transport, notes */
static void ring_push(struct ring *r, uint32_t v)
{
    uint32_t w = r->write;
    if (w - r->read >= RING) return;
    r->data[w & (RING - 1)] = v;
    VD_BARRIER();
    r->write = w + 1;
}
VD_INLINE int ring_pop(struct ring *r, uint32_t *v)
{
    uint32_t rd = r->read;
    if (rd == r->write) return 0;
    VD_BARRIER();
    *v = r->data[rd & (RING - 1)];
    VD_BARRIER();
    r->read = rd + 1;
    return 1;
}

static volatile uint8_t req_play, req_stop, queued = 255, playing, rec_mode;
static volatile uint8_t ui_step, ui_phase, perf_mask, req_jump = 255;
static volatile uint32_t held_fx;
static float out_level;
static volatile uint16_t ext_bpm10;
static volatile uint32_t flash_bits, record_revision;
static float meters[VD_PARTS];
static float fx_mix[VD_SLOTS];
static float pan_l[VD_PARTS], pan_r[VD_PARTS];

static uint8_t notes_ch = 0;
static volatile uint16_t midi_in_count[3], midi_out_count;
VD_INLINE void emit(unsigned s, unsigned a, unsigned b) { vd_midi_emit(s, a, b); midi_out_count++; }

/* ===================================================================== */
/*                             synth voices                               */
/* ===================================================================== */
/* One monophonic voice per track: oscillator A with up to four unison or
 * chord voices, oscillator B, sub and noise, a drive stage, a state
 * variable filter (12 or 24 dB), crush, two envelopes and a tempo-synced
 * LFO. Modulation runs at control rate (every CR samples). */
#define CR 16
struct voice {
    uint8_t stage, nv, wa, wb, ftype, fst, held, cur_note, out_note, live;
    int32_t gate, roll_at, crush_n, crush_len;
    /* pending note (applied inside the block at its sample offset) */
    int32_t p_delay, p_gate, p_roll;
    uint8_t p_on, p_note, p_slide, p_live;
    float p_vel;
    float vel, pitch, target, glide_c;
    float env, env_step, fenv, f_atk, f_dec, sus;
    float a_inc, d_c, r_c;
    float ph[4], ph2[4], dt[4], idt[4], aux[4];
    float phb, ph2b, dtb, idtb, auxb, phs, dts;
    float ma, mb, lfo, lfo_ph, sh, lfo_origin, lfo_amt, lfo_fade, pe, pe_c, fsus;
    float ic1[2], ic2[2], ca1, ca2, ca3, ck;
    float crush_v, crush_q, mix_a, mix_b, sub, nz, drive, inv_drive, gain, amp_mod, side_lp, cg;
    float pan_k[4];
    uint32_t seed;
};
static struct voice voices[VD_PARTS];
static float lfo_beat, lfo_beat_inc;  /* quarter-note position for synced LFOs */

static const int8_t chord_tab[9][4] FM1_AUDIO_DATA = {
    {0, 0, 0, 0}, {0, 12, 0, 0}, {0, 7, 0, 0}, {0, 7, 12, 0}, {0, 4, 7, 0},
    {0, 3, 7, 0}, {0, 3, 7, 10}, {0, 4, 7, 11}, {0, 5, 7, 0}};
static const uint8_t chord_n[9] FM1_AUDIO_DATA = {1, 2, 2, 3, 3, 3, 4, 4, 3};
static const float lfo_sync[10] FM1_AUDIO_DATA = {8.0f, 4.0f, 2.0f, 1.0f, 0.6666667f, 0.5f, 0.3333333f, 0.25f, 0.1666667f, 0.125f};

VD_INLINE float noise(struct voice *x)
{
    uint32_t s = x->seed;
    s ^= s << 13; s ^= s >> 17; s ^= s << 5;
    x->seed = s;
    return (float)(int32_t)s * (1.0f / 2147483648.0f);
}
VD_INLINE float frac(float x) { return x - (float)vfloor(x); }
#define VD_HAVE_FRAC 1
VD_INLINE float u7(uint8_t v) { return (float)v * (1.0f / 127.0f); }
/* Envelope time: 0.5 ms .. ~8 s, exponential over the knob. */
VD_INLINE float env_time(uint8_t v) { return 0.0005f * vexp2(u7(v) * 14.0f); }
VD_INLINE float blep(float t, float dt, float idt)
{
    if (t < dt) { t *= idt; return t + t - t * t - 1.0f; }
    if (t > 1.0f - dt) { t = (t - 1.0f) * idt; return t * t + t + t + 1.0f; }
    return 0.0f;
}
/* One oscillator sample. p: phase 0..1 after the increment, m: morph 0..1. */
static FM1_AUDIO_CODE __attribute__((noinline)) float osc(unsigned w, float p, float dt, float idt, float m, float *p2, float *aux, struct voice *x)
{
    switch (w) {
    case 0: /* SAW */
        return 2.0f * p - 1.0f - blep(p, dt, idt);
    case 1: { /* PULSE: width 50% .. 5% */
        float pw = 0.5f - 0.45f * m, q = p - pw; if (q < 0) q += 1.0f;
        return (p < pw ? 1.0f : -1.0f) + blep(p, dt, idt) - blep(q, dt, idt);
    }
    case 2: { /* SHAPE: sine > triangle > saw > square */
        float s3 = m * 2.999f; int seg = (int)s3; float t = s3 - (float)seg;
        float sn = vsin_turn(p), tri = p < 0.5f ? 4.0f * p - 1.0f : 3.0f - 4.0f * p;
        float saw = 2.0f * p - 1.0f - blep(p, dt, idt);
        float q = p - 0.5f; if (q < 0) q += 1.0f;
        float sq = (p < 0.5f ? 0.8f : -0.8f) + 0.8f * (blep(p, dt, idt) - blep(q, dt, idt));
        if (seg == 0) return sn + (tri - sn) * t;
        if (seg == 1) return tri + (saw - tri) * t;
        return saw + (sq - saw) * t;
    }
    case 3: { /* FOLD: wavefolded sine, the growl */
        float s = vsin_turn(p) * (1.0f + m * 7.0f);
        return vsin_turn(frac(s * 0.25f));
    }
    case 4: { /* FM: self-ratio phase modulation */
        float mod = vsin_turn(frac(p * 2.0f));
        return vsin_turn(frac(p + m * 1.8f * mod + 4.0f));
    }
    case 5: { /* SYNC: hard-synced slave saw */
        if (p < dt) *p2 = p * (1.0f + m * 7.0f);
        else { *p2 += dt * (1.0f + m * 7.0f); if (*p2 >= 1.0f) *p2 -= (float)vfloor(*p2); }
        return 2.0f * *p2 - 1.0f;
    }
    case 6: /* PHASE: resonant phase distortion */
        return vsin_turn(frac(p * (1.0f + m * 15.0f))) * (1.0f - p) * 1.6f - 0.3f;
    case 7: { /* CHIP: 12.5 / 25 / 50 % pulse, 4-bit */
        float duty = m < 0.34f ? 0.125f : m < 0.67f ? 0.25f : 0.5f;
        return p < duty ? 0.75f : -0.75f;
    }
    case 8: { /* NES TRI: 16-step triangle */
        float tri = p < 0.5f ? 4.0f * p - 1.0f : 3.0f - 4.0f * p;
        return (float)vfloor(tri * 7.5f + 0.5f) * (1.0f / 7.5f);
    }
    case 9: { /* VOWEL: two windowed formants that move with the morph (A E I O U) */
        float f0 = dt * VD_SR;
        float f1 = 800.0f - 520.0f * m, f2 = 1150.0f + 1100.0f * (m < 0.5f ? m * 2.0f : 2.0f - m * 2.0f);
        float w = 1.0f - p;
        return (vsin_turn(frac(p * f1 / f0)) * 0.9f + vsin_turn(frac(p * f2 / f0)) * 0.5f) * w * w * 1.8f;
    }
    case 10: /* NOISE: pitched sample and hold, from smooth to 1-bit */
        if (p < dt) { float r = noise(x); *aux = m > 0.5f ? (r > 0 ? 0.8f : -0.8f) : r; }
        return *aux;
    default: { /* BITS: stepped saw, fewer levels as the morph rises */
        float lv = 2.0f + (1.0f - m) * 30.0f;
        return (float)vfloor((2.0f * p - 1.0f) * lv) / lv;
    }
    }
}

/* Control rate: pitch, LFO, envelopes, filter coefficients. */
static FM1_AUDIO_CODE void voice_control(unsigned t, struct voice *x, unsigned i0)
{
    const uint8_t *p = vd.kit.p[t];
    /* glide */
    x->pitch += (x->target - x->pitch) * x->glide_c;
    /* LFO */
    unsigned r = p[SY_LFO_RATE];
    float lph;
    float now_beat = lfo_beat + lfo_beat_inc * (float)i0;
    if (r < 80) lph = frac((now_beat - (p[SY_LFO_MODE] ? x->lfo_origin : 0.0f)) / lfo_sync[r / 8U] + 64.0f);
    else {
        float hz = 0.1f * vexp2((float)(int)(r - 80) * (7.64f / 47.0f));  /* 0.1 .. 20 Hz */
        x->lfo_ph += hz * (float)CR * VD_INV_SR; if (x->lfo_ph >= 1.0f) x->lfo_ph -= 1.0f;
        lph = x->lfo_ph;
    }
    float l;
    switch (p[SY_LFO_SHAPE]) {
    case 1: l = lph < 0.5f ? 4.0f * lph - 1.0f : 3.0f - 4.0f * lph; break;
    case 2: l = 1.0f - 2.0f * lph; break;
    case 3: l = lph < 0.5f ? 1.0f : -1.0f; break;
    case 4: if (lph < x->sh) x->lfo = noise(x); x->sh = lph; l = x->lfo; break;
    case 5: l = 2.0f * lph - 1.0f; break;
    default: l = vsin_turn(lph);
    }
    if (p[SY_LFO_SHAPE] != 4) x->sh = lph;
    if (x->lfo_amt < 1.0f) { x->lfo_amt += x->lfo_fade; if (x->lfo_amt > 1.0f) x->lfo_amt = 1.0f; }
    l *= x->lfo_amt;
    /* envelopes (amp: linear attack, exponential decay/release) */
    float e0 = x->env, e = e0;
    switch (x->stage) {
    case 1: e += x->a_inc; if (e >= 1.0f) { e = 1.0f; x->stage = 2; } break;
    case 2: e = x->sus + (e - x->sus) * x->d_c; break;
    case 3: e *= x->r_c; if (e < 1e-4f) { e = 0; x->stage = 0; } break;
    default: break;
    }
    x->env = e; x->env_step = (e - e0) * (1.0f / (float)CR);
    x->env = e0;  /* interpolated per sample */
    if (x->fst) { x->fenv += x->f_atk; if (x->fenv >= 1.0f) { x->fenv = 1.0f; x->fst = 0; } }
    else { float ft = x->held ? x->fsus : 0.0f; x->fenv = ft + (x->fenv - ft) * x->f_dec; }
    x->pe *= x->pe_c;
    float fe = x->fenv;
    /* morph */
    float em = (float)((int)p[SY_ENV_MORPH] - 64) * (1.0f / 64.0f), lm = (float)((int)p[SY_LFO_MORPH] - 64) * (1.0f / 64.0f);
    x->ma = vd_clampf(u7(p[SY_MORPH_A]) + em * fe + lm * 0.5f * l, 0.0f, 1.0f);
    x->mb = vd_clampf(u7(p[SY_MORPH_B]) + em * fe * 0.5f + lm * 0.5f * l, 0.0f, 1.0f);
    /* pitch of every voice */
    float lp = u7(p[SY_LFO_PITCH]);
    float n = x->pitch + (float)vd.kit.tune[t] + l * lp * lp * 12.0f + (perf_mask & VD_PERF_BUILD ? 12.0f : 0.0f)
            + (float)((int)p[SY_ENV_PITCH] - 64) * (24.0f / 64.0f) * x->pe;
    unsigned ch = p[SY_CHORD] < 9 ? p[SY_CHORD] : 0;
    float det = u7(p[SY_DETUNE]) * 0.45f;
    unsigned nv = x->nv;
    for (unsigned k = 0; k < nv; ++k) {
        float off = ch ? (float)chord_tab[ch][k] + det * 0.2f * (k & 1U ? 1.0f : -1.0f)
                       : (nv > 1 ? det * ((float)k * 2.0f / (float)(nv - 1) - 1.0f) : 0.0f);
        float f = 440.0f * vexp2((n + off - 69.0f) * (1.0f / 12.0f)) * VD_INV_SR;
        if (f > 0.45f) f = 0.45f;
        if (f < 1e-5f) f = 1e-5f;
        x->dt[k] = f; x->idt[k] = 1.0f / f;
    }
    float fb = 440.0f * vexp2((n + (float)((int)p[SY_PITCH_B] - 64) - 69.0f) * (1.0f / 12.0f)) * VD_INV_SR;
    if (fb > 0.45f) fb = 0.45f;
    if (fb < 1e-5f) fb = 1e-5f;
    x->dtb = fb; x->idtb = 1.0f / fb;
    x->dts = 440.0f * vexp2((n - 12.0f - 69.0f) * (1.0f / 12.0f)) * VD_INV_SR;
    /* filter */
    if (x->ftype < 4) {
        float oct = u7(p[SY_CUTOFF]) * 10.0f + (float)((int)p[SY_FENV] - 64) * (1.0f / 64.0f) * 7.0f * fe
                  + (float)((int)p[SY_LFO_CUT] - 64) * (1.0f / 64.0f) * 5.0f * l
                  + (n - 60.0f) * (1.0f / 12.0f) * u7(p[SY_KEYTRACK]) + u7(p[SY_VEL_FILTER]) * 4.0f * (x->vel - 0.75f);
        float fc = 20.0f * vexp2(oct);
        if (fc > 18000.0f) fc = 18000.0f;
        if (fc < 25.0f) fc = 25.0f;
        float g = vtan(3.14159265f * fc * VD_INV_SR);
        float res = u7(p[SY_RESO]);
        x->ck = 2.0f - 1.96f * res * (x->ftype == 1 ? 0.9f : 1.0f);
        x->ca1 = 1.0f / (1.0f + g * (g + x->ck)); x->ca2 = g * x->ca1; x->ca3 = g * x->ca2;
        x->cg = g * 1.5f > 1.0f ? 1.0f : g * 1.5f;
    } else x->cg = 1.0f;
    /* amplitude modulation (tremolo / pump) */
    float la = u7(p[SY_LFO_AMP]);
    x->amp_mod = 1.0f - la * (0.5f - 0.5f * l);
}

/* Static parts of a patch, refreshed at every note. */
static FM1_AUDIO_CODE VD_SMALL void voice_patch(unsigned t, struct voice *x)
{
    const uint8_t *p = vd.kit.p[t];
    x->wa = p[SY_WAVE_A] < VD_NWAVE ? p[SY_WAVE_A] : 0;
    x->wb = p[SY_WAVE_B] < VD_NWAVE ? p[SY_WAVE_B] : 0;
    unsigned ch = p[SY_CHORD] < 9 ? p[SY_CHORD] : 0;
    unsigned u = p[SY_UNISON] < 1 ? 1 : p[SY_UNISON] > 4 ? 4 : p[SY_UNISON];
    x->nv = (uint8_t)(ch ? chord_n[ch] : u);
    x->ftype = p[SY_FTYPE] < 5 ? p[SY_FTYPE] : 0;
    float mb = u7(p[SY_MIX_B]);
    x->mix_a = (1.0f - mb) / (float)x->nv * (x->nv > 1 ? 1.6f : 1.0f);
    x->mix_b = mb;
    x->sub = u7(p[SY_SUB]); x->nz = u7(p[SY_NOISE]); x->nz *= x->nz;
    x->drive = 1.0f + u7(p[SY_DRIVE]) * u7(p[SY_DRIVE]) * 12.0f;
    x->inv_drive = 1.0f / vtanh(x->drive > 3.0f ? 3.0f : x->drive);
    x->a_inc = (float)CR * VD_INV_SR / env_time(p[SY_ATK]);
    x->d_c = vexp(-(float)CR * VD_INV_SR / env_time(p[SY_DEC]));
    x->r_c = vexp(-(float)CR * VD_INV_SR / env_time(p[SY_REL]));
    x->sus = u7(p[SY_SUS]);
    x->f_atk = (float)CR * VD_INV_SR / env_time(p[SY_FATK]);
    x->f_dec = vexp(-(float)CR * VD_INV_SR / env_time(p[SY_FDEC]));
    x->fsus = u7(p[SY_FENV_SUS]);
    x->pe_c = vexp(-(float)CR * VD_INV_SR / env_time(p[SY_PITCH_DEC]));
    x->lfo_fade = p[SY_LFO_FADE] ? (float)CR * VD_INV_SR / env_time(p[SY_LFO_FADE]) : 1.0f;
    unsigned cr = p[SY_CRUSH];
    x->crush_len = cr ? 1 + (int32_t)(cr / 12U) : 0;
    x->crush_q = cr ? 2.0f + (1.0f - u7((uint8_t)cr)) * 60.0f : 0.0f;
    float sp = u7(p[SY_SPREAD]);
    x->gain = (float)vd.synthvol * (1.0f / 127.0f) * 0.5f;
    for (unsigned k = 0; k < 4; ++k) x->pan_k[k] = x->nv > 1 ? (k & 1U ? sp : -sp) * (k >= 2 ? 0.6f : 1.0f) : 0.0f;
}

static FM1_AUDIO_CODE VD_SMALL void note_start(unsigned t, struct voice *x)
{
    unsigned legato = x->p_slide && x->held && x->stage && x->stage < 3;
    const uint8_t *p = vd.kit.p[t];
    if (x->out_note && vd_pref.notes_out && !legato) { emit(0x80U | ((notes_ch + t) & 15U), x->out_note, 0); x->out_note = 0; }
    voice_patch(t, x);
    x->cur_note = x->p_note; x->vel = x->p_vel;
    x->target = (float)x->p_note;
    float gt = env_time(p[SY_GLIDE]);
    if (legato) { if (gt < 0.06f) gt = 0.06f; }
    else if (!p[SY_GLIDE] || !x->stage) x->pitch = x->target;
    x->glide_c = 1.0f - vexp(-(float)CR * VD_INV_SR / (gt * 0.35f));
    if (!legato) {
        x->stage = 1; x->fenv = 0; x->fst = 1; x->pe = 1.0f;
        x->lfo_origin = lfo_beat; x->lfo_amt = vd.kit.p[t][SY_LFO_FADE] ? 0.0f : 1.0f;
        if (vd.kit.p[t][SY_LFO_MODE]) x->lfo_ph = 0.0f;
        if (vd_pref.notes_out) {
            unsigned muted = ((vd.mute >> t) & 1U) || (vd.solo && !((vd.solo >> t) & 1U));
            if (!muted) {
                unsigned nn = (unsigned)((int)x->p_note + vd.kit.tune[t]) & 127U;
                emit(0x90U | ((notes_ch + t) & 15U), nn, x->vel > 0.95f ? 127 : 96);
                x->out_note = (uint8_t)nn;
            }
        }
    }
    x->held = 1; x->live = x->p_live;
    x->gate = x->p_gate; x->roll_at = x->p_roll;
    x->p_on = 0;
    flash_bits |= 1U << t;
}
static FM1_AUDIO_CODE VD_SMALL void note_release(unsigned t, struct voice *x)
{
    x->held = 0;
    if (x->stage && x->stage < 3) x->stage = 3;
    if (x->out_note) { emit(0x80U | ((notes_ch + t) & 15U), x->out_note, 0); x->out_note = 0; }
}
/* Queue a note: offset in samples from the start of this block. gate < 0:
 * held until released (live keys). roll > 0: retrigger after roll samples. */
static FM1_AUDIO_CODE VD_SMALL void voice_trigger(unsigned t, unsigned note, float vel, int offset, int32_t gate, int32_t roll, unsigned slide, unsigned live)
{
    struct voice *x = &voices[t];
    x->p_on = 1; x->p_note = (uint8_t)note; x->p_vel = vel;
    x->p_delay = offset > 0 ? offset : 0; x->p_gate = gate; x->p_roll = roll;
    x->p_slide = (uint8_t)slide; x->p_live = (uint8_t)live;
}

static FM1_AUDIO_CODE float voice_render(unsigned t, struct voice *x, float *mix_l, float *mix_r, float gl, float gr)
{
    float peak = 0;
    for (unsigned i0 = 0; i0 < VD_BLOCK; i0 += CR) {
        if (x->p_on && x->p_delay < (int32_t)(i0 + CR)) note_start(t, x);
        if (x->held && x->gate >= 0) {
            x->gate -= CR;
            if (x->gate <= 0) note_release(t, x);
        }
        if (x->roll_at > 0) {
            x->roll_at -= CR;
            if (x->roll_at <= 0) { x->roll_at = -1; x->stage = 1; x->fenv = 0; x->fst = 1; x->pe = 1.0f; x->held = 1; x->gate = x->p_gate > 0 ? x->p_gate : CR * 64; }
        }
        if (!x->stage) continue;
        voice_control(t, x, i0);
        float env = x->env, es = x->env_step;
        float va = u7(vd.kit.p[t][SY_VEL_AMP]);
        float am = x->amp_mod * (1.0f - va + va * x->vel) * x->gain;
        unsigned nv = x->nv, wa = x->wa, wb = x->wb, ft = x->ftype;
        for (unsigned i = i0; i < i0 + CR; ++i) {
            float l = 0, s = 0;
            for (unsigned k = 0; k < nv; ++k) {
                float ph = x->ph[k] + x->dt[k]; if (ph >= 1.0f) ph -= 1.0f;
                x->ph[k] = ph;
                float v = osc(wa, ph, x->dt[k], x->idt[k], x->ma, &x->ph2[k], &x->aux[k], x);
                s += v; l += v * x->pan_k[k];
            }
            s *= x->mix_a; l *= x->mix_a;
            if (x->mix_b > 0.0f) {
                float ph = x->phb + x->dtb; if (ph >= 1.0f) ph -= 1.0f;
                x->phb = ph;
                s += osc(wb, ph, x->dtb, x->idtb, x->mb, &x->ph2b, &x->auxb, x) * x->mix_b;
            }
            if (x->sub > 0.0f) { x->phs += x->dts; if (x->phs >= 1.0f) x->phs -= 1.0f; s += vsin_turn(x->phs) * x->sub; }
            if (x->nz > 0.0f) s += noise(x) * x->nz;
            float y = vtanh(s * x->drive * 0.7f) * x->inv_drive;
            x->side_lp += (l * 0.5f - x->side_lp) * x->cg;   /* stereo part of the unison */
            float ws = x->side_lp;
            switch (ft) {
            case 4: break;
            default: {
                float v3 = y - x->ic2[0];
                float v1 = x->ca1 * x->ic1[0] + x->ca2 * v3;
                float v2 = x->ic2[0] + x->ca2 * x->ic1[0] + x->ca3 * v3;
                x->ic1[0] = 2.0f * v1 - x->ic1[0]; x->ic2[0] = 2.0f * v2 - x->ic2[0];
                if (ft == 1) {
                    float w3 = v2 - x->ic2[1];
                    float w1 = x->ca1 * x->ic1[1] + x->ca2 * w3;
                    float w2 = x->ic2[1] + x->ca2 * x->ic1[1] + x->ca3 * w3;
                    x->ic1[1] = 2.0f * w1 - x->ic1[1]; x->ic2[1] = 2.0f * w2 - x->ic2[1];
                    y = w2;
                } else y = ft == 2 ? v1 * 1.4f : ft == 3 ? y - x->ck * v1 - v2 : v2;
            }
            }
            if (x->crush_len) {
                if (--x->crush_n <= 0) { x->crush_n = x->crush_len; x->crush_v = (float)vfloor(y * x->crush_q + 0.5f) / x->crush_q; }
                y = x->crush_v;
            }
            float g = env * am;
            env += es;
            float yl = (y - ws) * g, yr = (y + ws) * g;
            mix_l[i] += yl * gl; mix_r[i] += yr * gr;
            float a = fabsf_(yl) + fabsf_(yr);
            if (a > peak) peak = a;
        }
        x->env = env;
    }
    return peak * 0.5f;
}

/* ===================================================================== */
/*                               sequencer                                */
/* ===================================================================== */
/* One sample-accurate step clock drives everything. With an external MIDI
 * clock it becomes a flywheel: its tempo follows the filtered pulse period
 * and its phase is pulled towards every received pulse, so jittery BLE or
 * USB timing never reaches the groove. */
static int32_t sixteenth = -1, dpos = -1;
static float to_next, step_samples = 5292.0f, pend_at = -1.0f, to_pulse, beat16;
static int32_t pend_step = -1;
static uint8_t skip_next;
static uint32_t block_clock;
enum { EXT_IDLE, EXT_WAIT, EXT_RUN };
static uint8_t ext_run = EXT_IDLE;
static int32_t ext_pulse, ext_base;
static uint32_t last_pulse_clock;
static float pulse_iv;                      /* filtered samples per MIDI clock */
static volatile uint8_t clock_src = 3;      /* 0 DIN, 1 USB, 2 BLE, 3 none */
static volatile uint32_t midi_fx;           /* FX slots held from MIDI */
static uint8_t song_idx, song_loops;
static volatile uint8_t live_track;
static uint8_t last_note[VD_PARTS] = {41, 65, 53};

VD_INLINE float internal_step_samples(void)
{
    int32_t bpm10 = vd.bpm10 < 300 ? 300 : vd.bpm10 > 3000 ? 3000 : vd.bpm10;
    return VD_SR * 600.0f / ((float)bpm10 * 4.0f);
}
VD_INLINE int following(void) { return vd_pref.sync != 0 && ext_run != EXT_IDLE; }
static FM1_AUDIO_CODE VD_SMALL void transport_stop_seq(void);
static uint32_t seq_seed = 0x1234567U;
VD_INLINE uint32_t seq_rand(void) { seq_seed ^= seq_seed << 13; seq_seed ^= seq_seed >> 17; seq_seed ^= seq_seed << 5; return seq_seed; }
static FM1_AUDIO_CODE VD_SMALL void play_step(int32_t step, int offset)
{
    const vd_pattern *p = &vd.pat[vd.cur & 15];
    if (step >= p->len) step = 0;
    unsigned pm = perf_mask;
    int32_t played = step;
    if (pm & VD_PERF_REVERSE) played = p->len - 1 - step;
    if (pm & VD_PERF_RANDOM) { uint32_t r = seq_rand() & 63U; while ((int32_t)r >= p->len) r -= (uint32_t)p->len; played = (int32_t)r; }
    if (played < 0) played = 0;
    ui_step = (uint8_t)step;
    int32_t ss = (int32_t)step_samples;
    int32_t prev = played > 0 ? played - 1 : p->len - 1;
    unsigned skip = skip_next; skip_next = 0;
    for (unsigned t = 0; t < VD_PARTS; ++t) {
        unsigned n = p->note[t][played];
        if (!n || (skip & (1U << t))) continue;
        if ((pm & VD_PERF_DROP) && t != VD_BASS) continue;   /* BASS ONLY */
        if ((pm & VD_PERF_BREAK) && t == VD_BASS) continue;  /* NO BASS */
        unsigned f = p->flag[t][played] & 3U;
        if ((pm & VD_PERF_DOUBLE) && f == VD_HIT) f = VD_RATCHET;
        unsigned legato = p->note[t][prev] && (p->flag[t][prev] & 3U) == VD_SLIDE;
        int32_t gate = f == VD_SLIDE ? ss + ss / 2 + ss / 10 : f == VD_RATCHET ? ss / 4 : ss / 2;
        voice_trigger(t, n, f == VD_ACCENT ? 1.0f : 0.78f, offset, gate, f == VD_RATCHET ? ss / 2 : 0, legato, 0);
        last_note[t] = (uint8_t)n;
    }
}
/* Song mode: move to the next chain entry when a pattern has looped. */
static FM1_AUDIO_CODE VD_SMALL void song_enter(unsigned entry)
{
    unsigned n = vd.song_len ? vd.song_len : 1;
    if (entry >= n) entry = 0;
    song_idx = (uint8_t)entry; song_loops = 0;
    vd.cur = vd.song[entry].pat & 15;
}
static FM1_AUDIO_CODE VD_SMALL void on_sixteenth(int offset)
{
    sixteenth++;
    if (req_jump != 255) { vd.cur = req_jump & 15; req_jump = 255; dpos = -1; }
    if (queued != 255 && (sixteenth & 15) == 0) { vd.cur = queued & 15; queued = 255; dpos = -1; }
    const vd_pattern *p = &vd.pat[vd.cur & 15];
    ui_phase = (uint8_t)(sixteenth & 15);
    beat16 = (float)sixteenth;
    unsigned pm = perf_mask;
    float delay = (sixteenth & 1) ? ((float)p->swing / 100.0f * 2.0f - 1.0f) * step_samples : 0.0f;
    if (pend_step >= 0) { play_step(pend_step, offset); pend_step = -1; pend_at = -1; }
    if ((pm & VD_PERF_HALF) && (sixteenth & 1)) return;      /* half time: every other sixteenth */
    if (!(pm & VD_PERF_REPEAT) || dpos < 0) dpos++;
    if (dpos >= p->len) {
        dpos = 0;
        if (vd_pref.song_mode && vd.song_len) {
            if (++song_loops >= (vd.song[song_idx].reps ? vd.song[song_idx].reps : 1)) {
                if (song_idx + 1U >= vd.song_len && !vd.song_loop) { transport_stop_seq(); return; }
                song_enter(song_idx + 1U >= vd.song_len ? 0 : song_idx + 1U);
                p = &vd.pat[vd.cur & 15];
            }
        }
    }
    if (delay <= 0.5f || (pm & VD_PERF_HALF)) play_step(dpos, offset);
    else { pend_step = dpos; pend_at = (float)offset + delay; }
}
/* Place the step clock at an absolute position (sixteenths from song start). */
static FM1_AUDIO_CODE VD_SMALL void locate(int32_t pos)
{
    const vd_pattern *p = &vd.pat[vd.cur & 15];
    int32_t len = p->len ? p->len : 16, d = pos;
    if (d > 4096) d &= 4095;
    while (d >= len) d -= len;
    sixteenth = pos - 1; dpos = d - 1;
    pend_step = -1; pend_at = -1; to_next = 0; skip_next = 0;
}
static FM1_AUDIO_CODE VD_SMALL void transport_start(unsigned emit_clock)
{
    playing = 1;
    if (queued != 255) { vd.cur = queued & 15; queued = 255; }
    if (vd_pref.song_mode && vd.song_len) song_enter(song_idx < vd.song_len ? song_idx : 0);
    locate(0);
    to_pulse = 0;
    if (emit_clock && vd_pref.clock_out) { emit(0xf2, 0, 0); emit(0xfa, 0, 0); }
}
static FM1_AUDIO_CODE VD_SMALL void transport_stop(unsigned emit_clock)
{
    if (playing && emit_clock && vd_pref.clock_out) emit(0xfc, 0, 0);
    playing = 0; pend_step = -1; pend_at = -1; song_loops = 0;
    for (unsigned t = 0; t < VD_PARTS; ++t) {
        struct voice *x = &voices[t];
        if (!x->live) { x->p_on = 0; if (x->held) note_release(t, x); }
    }
}
/* Linear song finished: stop like the PLAY button would. */
static FM1_AUDIO_CODE VD_SMALL void transport_stop_seq(void) { transport_stop(!following()); song_idx = 0; }

/* Live note from the panel keyboard or MIDI; records when REC is armed and
 * the sequencer runs (quantized to the nearest step). */
static FM1_AUDIO_CODE VD_SMALL void live_note(unsigned t, unsigned note, float vel, unsigned on, unsigned record, unsigned oneshot)
{
    if (t >= VD_PARTS || !note) return;
    struct voice *x = &voices[t];
    if (!on) {
        if (x->p_on && x->p_live && x->p_note == note) x->p_gate = CR;
        else if (x->live && x->held && x->cur_note == note && x->gate < 0) note_release(t, x);
        return;
    }
    unsigned glide = x->live && x->held && vd.kit.p[t][SY_GLIDE];
    voice_trigger(t, note, vel, 0, oneshot ? (int32_t)(VD_SR * 0.25f) : -1, 0, glide, !oneshot);
    last_note[t] = (uint8_t)note;
    if (!record || !playing || dpos < 0) return;
    vd_pattern *p = &vd.pat[vd.cur & 15];
    float elapsed = 1.0f - to_next / step_samples;
    int32_t step = dpos;
    if (elapsed > 0.5f && pend_step < 0) {
        step = dpos + 1 >= p->len ? 0 : dpos + 1;
        skip_next |= (uint8_t)(1U << t);
    }
    if (step >= VD_STEPS) return;
    p->note[t][step] = (uint8_t)note;
    p->flag[t][step] = (uint8_t)(record == 2 ? VD_ACCENT : VD_HIT);
    record_revision++;
}

/* ===================================================================== */
/*                                 FX rack                                */
/* ===================================================================== */
/* 11 slots, one per black key, in series. Only sounding slots cost CPU.
 * Every effect has four parameters (A..D) and a wet amount.
 * hist[] keeps the dry mix for the time-based effects; loops that capture
 * a fragment freeze it while they play. */
static int16_t hist[VD_HIST];
static int16_t dly[VD_DLY];
static int16_t comb_fx[1024];
static const uint16_t comb_len[4] FM1_AUDIO_DATA = {1116, 1188, 1277, 1356};
static const uint16_t ap_len[2] FM1_AUDIO_DATA = {556, 441};
static int16_t comb_buf[1116 + 1188 + 1277 + 1356];
static int16_t ap_buf[556 + 441];
static uint16_t comb_i[4], ap_i[2], comb_fx_w;
static float comb_lp[4], rev_tail, dly_tail;
static uint32_t hist_w, dly_w;
static uint8_t dly_phase;
static float dly_acc, dly_lp;
struct fxstate {
    float lp[2], lp2[2], ic1[2], ic2[2], ic3[2], ic4[2], ap[2][4], fb[2], phase, phase2, gate, held[2], ring_ph, env;
    int32_t hold_n, loop_start, loop_len, loop_pos, grain_start, grain_len, grain_pos;
    float loop_gain, pos, speed, grain_rate, ca1, ca2, ca3, ck, cb1, cb2, cb3;
    uint32_t seed;
    uint8_t was_on, looping, rev;
};
static struct fxstate fxs[VD_SLOTS];
static const float delay_beats[6] FM1_AUDIO_DATA = {0.25f, 0.5f, 0.75f, 1.0f, 1.5f, 2.0f};
static const float shut_beats[6] FM1_AUDIO_DATA = {1.0f, 0.5f, 1.0f / 3.0f, 0.25f, 1.0f / 6.0f, 0.125f};
static const float stut_beats[5] FM1_AUDIO_DATA = {1.0f, 0.5f, 0.25f, 0.125f, 0.0625f};
static const float pan_beats[6] FM1_AUDIO_DATA = {4.0f, 2.0f, 1.0f, 0.5f, 0.25f, 0.125f};
static const float pump_beats[4] FM1_AUDIO_DATA = {2.0f, 1.0f, 0.5f, 0.25f};
static const float move_beats[6] FM1_AUDIO_DATA = {0.0f, 4.0f, 2.0f, 1.0f, 0.5f, 0.25f};
static const float vowel_f[5][2] FM1_AUDIO_DATA = {{730, 1090}, {530, 1840}, {270, 2290}, {570, 840}, {300, 870}};
static const uint16_t gate_pats[8] FM1_AUDIO_DATA = {0xAAAA, 0xEEEE, 0xB6B6, 0xF0F0, 0x9249, 0xDB6D, 0x8888, 0xFAFA};
static volatile uint32_t fx_sounding;
static uint32_t hist_base;   /* hist index of sample 0 of this block */

#ifndef VD_HAVE_FRAC
VD_INLINE float frac(float x) { return x - (float)vfloor(x); }
#endif
VD_INLINE unsigned idx_of(unsigned v, unsigned n) { unsigned i = v * n / 128U; return i >= n ? n - 1 : i; }
VD_INLINE float un(unsigned v) { return UF(v) * (1.0f / 127.0f); }
VD_INLINE int16_t to16(float v) { v *= 16384.0f; return (int16_t)(v > 32767.0f ? 32767 : v < -32767.0f ? -32767 : (int32_t)v); }
VD_INLINE float from16(int16_t v) { return (float)v * (1.0f / 16384.0f); }
VD_INLINE float hist_at(uint32_t index) { return from16(hist[index & (VD_HIST - 1)]); }
/* Shared helpers stay out of line to keep the SRAM code small. */
#define VD_AUDIO_FN static FM1_AUDIO_CODE __attribute__((noinline))
VD_AUDIO_FN float hist_lerp(float index)
{
    int32_t i = vfloor(index);
    float fr = index - (float)i, a = hist_at((uint32_t)i);
    return a + (hist_at((uint32_t)i + 1U) - a) * fr;
}
VD_INLINE uint32_t fx_rand(struct fxstate *f)
{
    uint32_t x = f->seed ? f->seed : 0x6b43a9b5U;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    return f->seed = x;
}
VD_INLINE int capture_type(unsigned t)
{ return t == VD_FX_STUTTER || t == VD_FX_ROLL || t == VD_FX_REVERSE || t == VD_FX_FREEZE; }
/* State variable filter coefficients (TPT). */
VD_AUDIO_FN void svf_coef(float fc, float k, float *a1, float *a2, float *a3)
{
    if (fc > 18000.0f) fc = 18000.0f;
    if (fc < 20.0f) fc = 20.0f;
    float g = vtan(3.14159265f * fc * VD_INV_SR);
    *a1 = 1.0f / (1.0f + g * (g + k)); *a2 = g * *a1; *a3 = g * *a2;
}
/* One SVF sample; returns band, writes low to *lo. */
VD_AUDIO_FN float svf(float x, float *ic1, float *ic2, float a1, float a2, float a3, float *lo)
{
    float v3 = x - *ic2, v1 = a1 * *ic1 + a2 * v3, v2 = *ic2 + a2 * *ic1 + a3 * v3;
    *ic1 = 2 * v1 - *ic1; *ic2 = 2 * v2 - *ic2;
    *lo = v2;
    return v1;
}
VD_AUDIO_FN float lfo_shape(float ph, unsigned shape)
{
    if (shape == 1) return ph < 0.5f ? 4.0f * ph - 1.0f : 3.0f - 4.0f * ph;
    if (shape == 2) return ph < 0.5f ? 1.0f : -1.0f;
    return vsin_turn(ph);
}
/* Two-head granular pitch shifter reading hist (ratio = playback speed). */
VD_AUDIO_FN float shift_sample(struct fxstate *f, float now, float ratio, float win)
{
    f->phase += 1.0f - ratio;
    if (f->phase >= win) f->phase -= win;
    if (f->phase < 0.0f) f->phase += win;
    float d1 = f->phase, d2 = d1 + win * 0.5f; if (d2 >= win) d2 -= win;
    float w1 = 1.0f - fabsf_(2.0f * d1 / win - 1.0f), w2 = 1.0f - fabsf_(2.0f * d2 / win - 1.0f);
    return hist_lerp(now - 2.0f - d1) * w1 + hist_lerp(now - 2.0f - d2) * w2;
}

/* Out-of-line copies for the FX rack: one call per sample is cheap next to
 * the effect itself, and keeps the rack small enough for the FM-1 image. */
VD_AUDIO_FN float fx_tanh(float x) { return vtanh(x); }
VD_AUDIO_FN float fx_sin(float t) { return vsin_turn(t); }
VD_AUDIO_FN float fx_exp2(float x) { return vexp2(x); }
VD_AUDIO_FN float fx_exp(float x) { return vexp(x); }
VD_AUDIO_FN float fx_tan(float a) { return vtan(a); }
VD_AUDIO_FN float fx_hist(uint32_t index) { return hist_at(index); }
VD_AUDIO_FN float fx_edge(int32_t k, int32_t n) { return k < 32 ? (float)k / 32.0f : n - k < 32 ? (float)(n - k) / 32.0f : 1.0f; }

static FM1_AUDIO_CODE VD_SMALL void fx_slot(unsigned s, float *L, float *R, float beat0, float inc16, float bpm)
{
    const vd_slot *sl = &vd.fx[s];
    struct fxstate *f = &fxs[s];
    unsigned on = (((held_fx | midi_fx) >> s) & 1U) || sl->latch;
    float target = on ? 1.0f : 0.0f;
    float m0 = fx_mix[s], m1 = m0 + (target > m0 ? 0.25f : -0.25f);
    if (target > m0 ? m1 > target : m1 < target) m1 = target;
    fx_mix[s] = m1;
    unsigned type = sl->type < VD_FX_TYPES ? sl->type : 0;
    unsigned a = sl->a, b = sl->b, c = sl->c, d = sl->d;
    int tail_fx = type == VD_FX_DELAY || type == VD_FX_REVERB;
    if (m0 <= 0 && m1 <= 0 && !(tail_fx && (type == VD_FX_DELAY ? dly_tail : rev_tail) > 1e-4f)) {
        f->was_on = 0; f->looping = 0; return;
    }
    if (m1 > 0) fx_sounding |= 1U << s;
    float wet = UF(sl->wet) * (1.0f / 127.0f);
    float dm = (m1 - m0) * wet * (1.0f / VD_BLOCK), m = m0 * wet;
    float spb = VD_SR * 60.0f / bpm;    /* samples per beat */
    uint32_t base = hist_base;
    switch (type) {
    case VD_FX_DIST: {
        /* A drive, B tone, C type (soft, hard, fold, bite), D level */
        unsigned mode = idx_of(c, 4);
        float g = 1.0f + un(a) * 24.0f, ng = mode == 0 ? 1.0f / fx_tanh(g) : 1.0f;
        float cf = 0.08f + 0.9f * un(b), lvl = 0.3f + 1.2f * un(d);
        for (unsigned i = 0; i < VD_BLOCK; ++i, m += dm) {
            float in[2] = {L[i], R[i]}, y[2];
            for (unsigned ch = 0; ch < 2; ++ch) {
                float x = in[ch] * g;
                if (mode == 1) x = x > 0.8f ? 0.8f : x < -0.8f ? -0.8f : x;
                else if (mode == 2) x = fx_sin(frac(x * 0.125f + 1000.0f)) * 0.8f;
                else if (mode == 3) x = fx_tanh(x + 0.4f) - 0.38f;
                else x = fx_tanh(x) * ng;
                f->lp[ch] += (x - f->lp[ch]) * cf;
                y[ch] = f->lp[ch] * 0.8f * lvl;
            }
            L[i] += (y[0] - L[i]) * m; R[i] += (y[1] - R[i]) * m;
        }
        break;
    }
    case VD_FX_CRUSH: {
        /* A bits, B rate, C drive, D smooth */
        int bits = 16 - (int)(a * 14U / 127U);
        float q = fx_exp2((float)(1 - bits)), iq = 1.0f / q;
        int32_t rate = 1 + (int32_t)(b * 31U / 127U);
        float g = 1.0f + un(c) * 6.0f, sm = 1.0f - 0.95f * un(d);
        for (unsigned i = 0; i < VD_BLOCK; ++i, m += dm) {
            if (--f->hold_n <= 0) {
                f->held[0] = (float)vfloor(fx_tanh(L[i] * g) * iq + 0.5f) * q;
                f->held[1] = (float)vfloor(fx_tanh(R[i] * g) * iq + 0.5f) * q;
                f->hold_n = rate;
            }
            f->lp[0] += (f->held[0] - f->lp[0]) * sm; f->lp[1] += (f->held[1] - f->lp[1]) * sm;
            L[i] += (f->lp[0] - L[i]) * m; R[i] += (f->lp[1] - R[i]) * m;
        }
        break;
    }
    case VD_FX_SHUTTER: case VD_FX_GATE: {
        /* SHUTTER: A rhythm, B open, C smooth, D depth.
         * GATE: A pattern, B smooth, C depth, D length. */
        float duty = 0.1f + 0.8f * un(b);
        float smooth = type == VD_FX_GATE ? 0.002f + 0.05f * (1.0f - un(b)) : 0.003f + 0.1f * (1.0f - un(c));
        float depth = type == VD_FX_GATE ? un(c) : un(d);
        float glen = 0.2f + 0.78f * un(d);
        float period16 = type == VD_FX_SHUTTER ? shut_beats[idx_of(a, 6)] * 4.0f : 1.0f;
        unsigned pat = gate_pats[idx_of(a, 8)];
        for (unsigned i = 0; i < VD_BLOCK; ++i, m += dm) {
            float pos = beat0 + inc16 * UF(i);
            float open;
            if (type == VD_FX_SHUTTER) open = frac(pos / period16) < duty ? 1.0f : 0.0f;
            else {
                unsigned st = (unsigned)vfloor(pos) & 15U;
                open = ((pat >> (15U - st)) & 1U) && frac(pos) < glen ? 1.0f : 0.0f;
            }
            f->gate += (open - f->gate) * smooth;
            float g = 1.0f - m * depth + m * depth * f->gate;
            L[i] *= g; R[i] *= g;
        }
        break;
    }
    case VD_FX_FILTER: {
        /* A sweep (low <-> high), B reso, C drive, D synced 1/8 wobble */
        float wob = un(d);
        if (a >= 60 && a <= 68 && wob <= 0.0f) break;
        float base_oct = a < 60 ? 2.585f + 7.23f * UF(a) / 60.0f : a > 68 ? 8.64f * UF(a - 68) / 59.0f : 9.8f;
        float k = 2.0f - 1.9f * un(b), g = 1.0f + un(c) * 8.0f, ng = 1.0f / fx_tanh(g > 3.0f ? 3.0f : g);
        int hp = a > 68;
        for (unsigned i0 = 0; i0 < VD_BLOCK; i0 += 16) {
            float ph = frac((beat0 + inc16 * UF(i0)) * 0.5f);
            float oct = base_oct + (hp ? 1.0f : -1.0f) * wob * 3.0f * (0.5f + 0.5f * fx_sin(ph));
            float a1, a2, a3; svf_coef(20.0f * fx_exp2(oct), k, &a1, &a2, &a3);
            for (unsigned i = i0; i < i0 + 16; ++i, m += dm) {
                float *chs[2] = {&L[i], &R[i]};
                for (unsigned ch = 0; ch < 2; ++ch) {
                    float x = *chs[ch], xd = fx_tanh(x * g) * ng, lo;
                    float bp = svf(xd, &f->ic1[ch], &f->ic2[ch], a1, a2, a3, &lo);
                    float y = hp ? xd - k * bp - lo : lo;
                    *chs[ch] = x + (y - x) * m;
                }
            }
        }
        break;
    }
    case VD_FX_PHASER: {
        /* A speed, B feedback, C depth, D centre */
        float rate = 0.05f + 4.0f * un(a), fbk = 0.85f * un(b), depth = 0.5f + 3.5f * un(c);
        float centre = 150.0f * fx_exp2(un(d) * 4.0f);
        f->phase += rate * VD_BLOCK * VD_INV_SR; if (f->phase >= 1.0f) f->phase -= 1.0f;
        float lfo = 0.5f + 0.5f * fx_sin(f->phase);
        float fc = centre * fx_exp2(depth * lfo); if (fc > 16000.0f) fc = 16000.0f;
        float t = fx_tan(3.14159265f * fc * VD_INV_SR), coef = (t - 1.0f) / (t + 1.0f);
        for (unsigned i = 0; i < VD_BLOCK; ++i, m += dm) {
            float *chs[2] = {&L[i], &R[i]};
            for (unsigned ch = 0; ch < 2; ++ch) {
                float x = *chs[ch], y = x + f->fb[ch] * fbk;
                for (unsigned st = 0; st < 4; ++st) {
                    float o = coef * y + f->ap[ch][st];
                    f->ap[ch][st] = y - coef * o;
                    y = o;
                }
                f->fb[ch] = y;
                *chs[ch] = x + (0.5f * (x + y) - x) * m;
            }
        }
        break;
    }
    case VD_FX_RING: {
        /* A freq, B depth, C shape (sine > square), D drift */
        float freq = 20.0f * fx_exp(4.6052f * un(a)), depth = un(b), sq = un(c), drift = un(d);
        f->phase2 += 0.3f * VD_BLOCK * VD_INV_SR; if (f->phase2 >= 1.0f) f->phase2 -= 1.0f;
        freq *= fx_exp2(drift * 1.5f * fx_sin(f->phase2));
        for (unsigned i = 0; i < VD_BLOCK; ++i, m += dm) {
            f->ring_ph += freq * VD_INV_SR; if (f->ring_ph >= 1.0f) f->ring_ph -= 1.0f;
            float sn = fx_sin(f->ring_ph), r = sn + ((sn > 0 ? 1.0f : -1.0f) - sn) * sq;
            float g = 1.0f - m * depth + m * depth * r;
            L[i] *= g; R[i] *= g;
        }
        break;
    }
    case VD_FX_STUTTER: {
        /* A length, B decay, C pitch, D gate */
        if (on && !f->looping) {
            int32_t len = (int32_t)(stut_beats[idx_of(a, 5)] * spb);
            if (len > VD_HIST - 2048) len = VD_HIST - 2048;
            if (len < 64) len = 64;
            f->loop_len = len;
            f->loop_start = (int32_t)(base - (uint32_t)len);
            f->pos = 0; f->loop_gain = 1.0f; f->looping = 1;
        }
        float decay = 1.0f - 0.5f * (1.0f - un(b));
        float speed = fx_exp2((float)((int)c - 64) * (1.0f / 64.0f)), gl = 0.15f + 0.85f * un(d);
        for (unsigned i = 0; i < VD_BLOCK; ++i, m += dm) {
            if (!f->looping) break;
            float n = (float)f->loop_len, k = f->pos;
            float edge = k < 32.0f ? k / 32.0f : n - k < 32.0f ? (n - k) / 32.0f : 1.0f;
            float gate = k < n * gl ? 1.0f : 0.0f;
            float y = hist_lerp((float)f->loop_start + (k < n - 2.0f ? k : n - 2.0f)) * f->loop_gain * edge * gate;
            f->pos += speed;
            if (f->pos >= n) { f->pos -= n; f->loop_gain *= decay; }
            L[i] += (y - L[i]) * m; R[i] += (y - R[i]) * m;
        }
        if (!on && m1 <= 0) f->looping = 0;
        break;
    }
    case VD_FX_DELAY: {
        /* A time, B feedback, C tone, D mode (mono, wide, ping pong) */
        float beats = delay_beats[idx_of(a, 6)];
        unsigned mode = idx_of(d, 3);
        float mul = mode == 2 ? 2.0f : 1.0f;
        int32_t dd = (int32_t)(beats * spb * 0.5f);
        while ((float)dd * mul > (float)(VD_DLY - 4) && beats > 0.25f) { beats *= 0.5f; dd = (int32_t)(beats * spb * 0.5f); }
        if ((float)dd * mul > (float)(VD_DLY - 4)) dd = (int32_t)((float)(VD_DLY - 4) / mul);
        if (dd < 8) dd = 8;
        int32_t d2 = mode == 2 ? dd * 2 : mode == 1 ? dd * 3 / 4 : dd;
        float fb = 0.92f * un(b), tone = 0.1f + 0.9f * un(c), peak = 0;
        for (unsigned i = 0; i < VD_BLOCK; ++i, m += dm) {
            float w1 = from16(dly[(dly_w + VD_DLY - (uint32_t)dd) % VD_DLY]);
            float w2 = from16(dly[(dly_w + VD_DLY - (uint32_t)d2) % VD_DLY]);
            dly_acc += (L[i] + R[i]) * 0.25f * m;
            if (++dly_phase >= 2) {
                dly_phase = 0;
                float fbs = mode == 2 ? w2 : w1;
                dly_lp += (fbs - dly_lp) * tone;
                dly[dly_w] = to16(dly_acc + dly_lp * fb);
                dly_w = (dly_w + 1) % VD_DLY;
                dly_acc = 0;
            }
            L[i] += w1 * 0.55f; R[i] += w2 * 0.55f;
            float pk = fabsf_(w1) + fabsf_(w2);
            if (pk > peak) peak = pk;
        }
        dly_tail = peak;
        break;
    }
    case VD_FX_REVERB: {
        /* A size, B damp, C width, D low cut */
        float fbk = 0.7f + 0.28f * un(a), damp = 0.05f + 0.6f * un(b), width = un(c), hpc = 0.002f + 0.08f * un(d), peak = 0;
        for (unsigned i = 0; i < VD_BLOCK; ++i, m += dm) {
            float x = (L[i] + R[i]) * 0.09f * m;
            f->lp[0] += (x - f->lp[0]) * hpc;
            float in = x - f->lp[0], out = 0, side = 0;
            unsigned bb = 0;
            for (unsigned cc = 0; cc < 4; ++cc) {
                int16_t *buf = comb_buf + bb;
                float y = from16(buf[comb_i[cc]]);
                comb_lp[cc] = y + (comb_lp[cc] - y) * damp;
                buf[comb_i[cc]] = to16(in + comb_lp[cc] * fbk);
                if (++comb_i[cc] >= comb_len[cc]) comb_i[cc] = 0;
                out += y; side += (cc & 1U) ? -y : y; bb += comb_len[cc];
            }
            bb = 0;
            for (unsigned cc = 0; cc < 2; ++cc) {
                int16_t *buf = ap_buf + bb;
                float bv = from16(buf[ap_i[cc]]);
                float y = -out + bv;
                buf[ap_i[cc]] = to16(out + bv * 0.5f);
                if (++ap_i[cc] >= ap_len[cc]) ap_i[cc] = 0;
                out = y; bb += ap_len[cc];
            }
            float sd = side * 0.25f * width;
            L[i] += (out + sd) * 0.4f; R[i] += (out - sd) * 0.4f;
            if (fabsf_(out) > peak) peak = fabsf_(out);
        }
        rev_tail = peak;
        break;
    }
    case VD_FX_FLANGER: {
        /* A speed, B depth, C manual, D stereo */
        float rate = 0.05f + 3.0f * un(a), depth = 20.0f + 240.0f * un(b), manual = 2.0f + 200.0f * un(c), st = 0.5f * un(d);
        for (unsigned i = 0; i < VD_BLOCK; ++i, m += dm) {
            f->phase += rate * VD_INV_SR; if (f->phase >= 1.0f) f->phase -= 1.0f;
            float now = (float)(base + i);
            float dl = manual + depth * (0.5f + 0.5f * fx_sin(f->phase));
            float dr = manual + depth * (0.5f + 0.5f * fx_sin(frac(f->phase + st)));
            float wl = hist_lerp(now - dl), wr = hist_lerp(now - dr);
            L[i] += ((L[i] + wl) * 0.6f - L[i]) * m; R[i] += ((R[i] + wr) * 0.6f - R[i]) * m;
        }
        break;
    }
    case VD_FX_TAPESTOP: {
        /* A time, B curve, C wobble, D darken */
        if (on && !f->looping) { f->pos = (float)(base - 2048U); f->speed = 1.0f; f->looping = 1; }
        float t = 0.1f + 0.9f * un(a), curve = un(b), wob = un(c) * 0.02f, dark = un(d);
        float lin = 1.0f / (t * VD_SR), ex = 1.0f - 4.0f / (t * VD_SR);
        for (unsigned i = 0; i < VD_BLOCK; ++i, m += dm) {
            if (!f->looping) break;
            float y = f->speed > 0.002f ? hist_lerp(f->pos) * (f->speed < 0.2f ? f->speed * 5.0f : 1.0f) : 0.0f;
            float cf = 1.0f - dark * (1.0f - f->speed);
            f->lp[0] += (y - f->lp[0]) * (cf < 0.03f ? 0.03f : cf);
            f->phase += 5.0f * VD_INV_SR; if (f->phase >= 1.0f) f->phase -= 1.0f;
            f->pos += f->speed * (1.0f + wob * fx_sin(f->phase));
            f->speed = curve > 0.5f ? f->speed * ex : f->speed - lin;
            if (f->speed < 0) f->speed = 0;
            L[i] += (f->lp[0] - L[i]) * m; R[i] += (f->lp[0] - R[i]) * m;
        }
        if (!on && m1 <= 0) f->looping = 0;
        break;
    }
    case VD_FX_REVERSE: case VD_FX_ROLL: case VD_FX_FREEZE: {
        /* REVERSE: A length, B decay, C tone, D swell.
         * ROLL: A start, B accel, C tone, D shortest.
         * FREEZE: A size, B tone, C drift, D level. */
        if (on && !f->looping) {
            int32_t len = type == VD_FX_FREEZE ? 220 + (int32_t)(a * 30U) : (int32_t)(stut_beats[idx_of(a, 5)] * spb);
            if (len > VD_HIST - 2048) len = VD_HIST - 2048;
            if (len < 64) len = 64;
            f->loop_len = len; f->loop_start = (int32_t)(base - (uint32_t)len);
            f->loop_pos = 0; f->loop_gain = 1.0f; f->looping = 1; f->lp[0] = 0;
        }
        float decay = 1.0f - 0.5f * (1.0f - un(b));
        float accel = 0.95f - 0.45f * un(b);
        float tone = type == VD_FX_FREEZE ? 0.05f + 0.9f * un(b) : 0.05f + 0.95f * un(c);
        float swell = un(d), lvl = type == VD_FX_FREEZE ? 0.3f + 1.2f * un(d) : 1.0f;
        int32_t minlen = 64 + (int32_t)(d * 8U);
        float drift = un(c) * 0.03f;
        for (unsigned i = 0; i < VD_BLOCK; ++i, m += dm) {
            if (!f->looping) break;
            int32_t n = f->loop_len, k = f->loop_pos;
            float edge = fx_edge(k, n);
            float y;
            if (type == VD_FX_REVERSE) {
                y = fx_hist((uint32_t)(f->loop_start + n - 1 - k));
                float pr = (float)k / (float)n;
                y *= 1.0f - swell + swell * pr * pr;
            } else if (type == VD_FX_FREEZE) {
                f->phase += 0.7f * VD_INV_SR; if (f->phase >= 1.0f) f->phase -= 1.0f;
                y = hist_lerp((float)f->loop_start + (float)k * (1.0f + drift * fx_sin(f->phase)));
            } else y = fx_hist((uint32_t)(f->loop_start + k));
            y *= f->loop_gain * edge * lvl;
            f->lp[0] += (y - f->lp[0]) * tone; y = f->lp[0];
            if (++f->loop_pos >= n) {
                f->loop_pos = 0;
                if (type == VD_FX_ROLL) { int32_t nl = (int32_t)((float)n * accel); f->loop_len = nl < minlen ? minlen : nl; }
                else if (type == VD_FX_REVERSE) f->loop_gain *= decay;
            }
            L[i] += (y - L[i]) * m; R[i] += (y - R[i]) * m;
        }
        if (!on && m1 <= 0) f->looping = 0;
        break;
    }
    case VD_FX_SCATTER: {
        /* A grain, B reverse chance, C range, D pitch chance */
        int32_t g = 441 + (int32_t)(a * 60U);
        int32_t span = (int32_t)((float)(VD_HIST - g - 2048) * (0.1f + 0.9f * un(c)));
        if (span < 64) span = 64;
        for (unsigned i = 0; i < VD_BLOCK; ++i, m += dm) {
            if (f->pos >= (float)f->grain_len) {
                f->grain_len = g; f->pos = 0;
                uint32_t r = fx_rand(f) & 32767U;
                while ((int32_t)r >= span) r -= (uint32_t)span;
                f->grain_start = (int32_t)(base + i) - 2 * g - (int32_t)r;
                f->rev = (fx_rand(f) & 127U) < b;
                uint32_t pr = fx_rand(f) & 255U;
                f->grain_rate = pr < d ? ((pr & 1U) ? 2.0f : 0.5f) : 1.0f;
            }
            float k = f->pos, n = (float)f->grain_len;
            float edge = k < 64.0f ? k / 64.0f : n - k < 64.0f ? (n - k) / 64.0f : 1.0f;
            float at = (float)f->grain_start + (f->rev ? n - 1.0f - k : k) * f->grain_rate;
            float y = hist_lerp(at) * edge;
            f->pos += 1.0f;
            L[i] += (y - L[i]) * m; R[i] += (y - R[i]) * m;
        }
        break;
    }
    case VD_FX_SLICER: case VD_FX_MANGLE: {
        /* Beat slicer on the 1/8, 1/16 or 1/32 grid.
         * SLICER: A slice, B chaos, C reverse chance, D range.
         * MANGLE: A slice, B chaos, C gaps, D stutter. */
        static const float slice16_tab[3] FM1_AUDIO_DATA = {2.0f, 1.0f, 0.5f};
        float slice16 = slice16_tab[idx_of(a, 3)];
        int32_t slice = (int32_t)(slice16 * spb * 0.25f);
        if (slice > VD_HIST - 4096) slice = VD_HIST - 4096;
        if (slice < 256) slice = 256;
        int32_t lim = type == VD_FX_SLICER ? 1 + (int32_t)(d * 7U / 127U) : 8, maxk = 0;
        for (int32_t acc = slice; acc <= VD_HIST - 4096 && maxk < lim; acc += slice) ++maxk;
        if (maxk < 1) maxk = 1;
        for (unsigned i = 0; i < VD_BLOCK; ++i, m += dm) {
            int32_t si = vfloor((beat0 + inc16 * UF(i)) / slice16);
            if (si != f->hold_n) {
                f->hold_n = si; f->grain_pos = 0; f->grain_len = 0; f->loop_pos = 0;
                if ((int32_t)(fx_rand(f) & 127U) < (int32_t)b) {
                    uint32_t r = fx_rand(f);
                    if (type == VD_FX_SLICER) {
                        int32_t k = 1 + (int32_t)((((r >> 8) & 0xffffU) * (uint32_t)maxk) >> 16);
                        f->grain_start = (int32_t)(base + i) - k * slice;
                        f->grain_len = (int32_t)(r & 127U) < (int32_t)c ? 2 : 1;
                    } else {
                        f->grain_start = (int32_t)(base + i) - slice;
                        int32_t mode = 1 + (int32_t)((r >> 4) % 5U);
                        if (mode == 5 && (int32_t)((r >> 12) & 127U) >= (int32_t)c) mode = 1;
                        if (mode == 4 && (int32_t)((r >> 20) & 127U) >= (int32_t)d) mode = 2;
                        f->grain_len = mode;
                    }
                }
            }
            float y;
            if (!f->grain_len) y = (L[i] + R[i]) * 0.5f;
            else {
                int32_t k = f->grain_pos++, at = f->grain_start + k;
                int32_t kk = k < slice ? k : slice - 1;
                switch (f->grain_len) {
                case 2: at = f->grain_start + slice - 1 - kk; break;
                case 3: at = f->grain_start + k / 2; break;
                case 4: {
                    int32_t q = slice / 4 > 32 ? slice / 4 : 32;
                    at = f->grain_start + f->loop_pos;
                    if (++f->loop_pos >= q) f->loop_pos = 0;
                    kk = f->loop_pos < 32 ? f->loop_pos + 32 : 64;
                    break;
                }
                default: break;
                }
                float edge = fx_edge(kk, slice);
                y = f->grain_len == 5 ? 0.0f : fx_hist((uint32_t)at) * edge;
            }
            L[i] += (y - L[i]) * m; R[i] += (y - R[i]) * m;
        }
        break;
    }
    case VD_FX_OCTDOWN: case VD_FX_PITCH: {
        /* OCT DOWN: A window, B dry, C tone, D drive.
         * PITCH: A interval (-12..+12), B dry, C window, D detune. */
        float ratio, win, dry = un(b), tone = 1.0f, drv = 1.0f;
        if (type == VD_FX_OCTDOWN) { ratio = 0.5f; win = 400.0f + 3000.0f * un(a); tone = 0.05f + 0.95f * un(c); drv = 1.0f + 6.0f * un(d); }
        else {
            int st = (int)((a * 24U + 63U) / 127U) - 12;
            ratio = fx_exp2(((float)st + (float)((int)d - 64) * (0.5f / 64.0f)) * (1.0f / 12.0f));
            win = 300.0f + 3000.0f * un(c);
        }
        float ndrv = drv > 1.0f ? 1.0f / fx_tanh(drv > 3.0f ? 3.0f : drv) : 1.0f;
        for (unsigned i = 0; i < VD_BLOCK; ++i, m += dm) {
            float y = shift_sample(f, (float)(base + i), ratio, win);
            if (drv > 1.0f) y = fx_tanh(y * drv) * ndrv;
            f->lp[0] += (y - f->lp[0]) * tone; y = f->lp[0];
            L[i] += (y + L[i] * dry - L[i]) * m; R[i] += (y + R[i] * dry - R[i]) * m;
        }
        break;
    }
    case VD_FX_BITFLIP: {
        /* A bits, B amount, C rate, D mode (xor, zero, set) */
        unsigned bits = 3U + a * 10U / 127U, mode = idx_of(d, 3);
        int32_t mask = (int32_t)((1U << bits) - 1U), hold = 4 + (int32_t)((127U - c) * 2U);
        for (unsigned i = 0; i < VD_BLOCK; ++i, m += dm) {
            if (--f->hold_n <= 0) { f->hold_n = hold; f->rev = (fx_rand(f) & 127U) < b; }
            int32_t xl = to16(L[i]), xr = to16(R[i]);
            if (f->rev) {
                if (mode == 0) { xl ^= mask; xr ^= mask; }
                else if (mode == 1) { xl &= ~mask; xr &= ~mask; }
                else { xl |= mask; xr |= mask; }
            }
            float yl = from16((int16_t)xl), yr = from16((int16_t)xr);
            L[i] += (yl - L[i]) * m; R[i] += (yr - R[i]) * m;
        }
        break;
    }
    case VD_FX_COMB: {
        /* A pitch, B feedback, C damp, D stereo spread */
        float freq = 40.0f * fx_exp2(5.0f * un(a)), fb = 0.5f + 0.48f * un(b), damp = 1.0f - 0.9f * un(c);
        int32_t period = (int32_t)(VD_SR / freq);
        if (period > 1000) period = 1000;
        if (period < 2) period = 2;
        int32_t p2 = period + (int32_t)((float)period * 0.08f * un(d));
        if (p2 > 1020) p2 = 1020;
        for (unsigned i = 0; i < VD_BLOCK; ++i, m += dm) {
            float in = (L[i] + R[i]) * 0.5f;
            float t1 = from16(comb_fx[(comb_fx_w - (uint32_t)period) & 1023U]);
            float t2 = from16(comb_fx[(comb_fx_w - (uint32_t)p2) & 1023U]);
            f->lp[0] += (t1 - f->lp[0]) * damp;
            float y = in + fb * f->lp[0] * 0.98f;
            comb_fx[comb_fx_w & 1023U] = to16(y * 0.5f);
            comb_fx_w++;
            float yl = y * 0.5f, yr = (in + fb * t2 * 0.98f) * 0.5f;
            L[i] += (yl - L[i]) * m; R[i] += (yr - R[i]) * m;
        }
        break;
    }
    case VD_FX_CHORUS: {
        /* A rate, B depth, C voices (1-3), D width */
        float rate = 0.1f + 4.0f * un(a), depth = 20.0f + 400.0f * un(b), width = un(d);
        unsigned nv = 1U + idx_of(c, 3);
        for (unsigned i = 0; i < VD_BLOCK; ++i, m += dm) {
            f->phase += rate * VD_INV_SR; if (f->phase >= 1.0f) f->phase -= 1.0f;
            float now = (float)(base + i), wl = 0, wr = 0;
            for (unsigned v = 0; v < nv; ++v) {
                float ph = frac(f->phase + (float)v * 0.333f);
                float w = hist_lerp(now - 300.0f - depth * (0.5f + 0.5f * fx_sin(ph)));
                if (v & 1U) { wl += w * (1.0f - width); wr += w; } else { wl += w; wr += w * (1.0f - width); }
            }
            float g = 0.7f / (float)nv;
            L[i] += ((L[i] * 0.7f + wl * g) - L[i]) * m; R[i] += ((R[i] * 0.7f + wr * g) - R[i]) * m;
        }
        break;
    }
    case VD_FX_AUTOPAN: {
        /* A rate (synced), B depth, C shape, D phase */
        float pb = pan_beats[idx_of(a, 6)] * 4.0f, depth = un(b), off = un(d);
        unsigned shape = idx_of(c, 3);
        for (unsigned i = 0; i < VD_BLOCK; ++i, m += dm) {
            float p = lfo_shape(frac((beat0 + inc16 * UF(i)) / pb + off), shape) * depth * m;
            float gl = 1.0f - (p > 0 ? p : 0), gr = 1.0f + (p < 0 ? p : 0);
            L[i] *= gl; R[i] *= gr;
        }
        break;
    }
    case VD_FX_PUMP: {
        /* Sidechain pump. A rate, B depth, C release, D attack */
        float pb = pump_beats[idx_of(a, 4)] * 4.0f, depth = un(b), rel = 0.15f + 0.85f * un(c), att = 0.002f + 0.1f * un(d);
        for (unsigned i = 0; i < VD_BLOCK; ++i, m += dm) {
            float ph = frac((beat0 + inc16 * UF(i)) / pb);
            float duck = ph < att ? ph / att : ph < rel ? 1.0f - (ph - att) / (rel - att + 1e-4f) : 0.0f;
            if (ph >= att) duck = 1.0f - (1.0f - duck) * (1.0f - duck);
            float target_g = 1.0f - depth * (ph < att ? 1.0f : duck);
            f->gate += (target_g - f->gate) * 0.05f;
            float g = 1.0f - m + m * f->gate;
            L[i] *= g; R[i] *= g;
        }
        break;
    }
    case VD_FX_TAPE: {
        /* A wow, B flutter, C saturation, D tone */
        float wow = un(a) * 60.0f, flut = un(b) * 6.0f, sat = 1.0f + un(c) * 5.0f, tone = 0.05f + 0.95f * un(d);
        float ns = 1.0f / fx_tanh(sat > 3.0f ? 3.0f : sat);
        for (unsigned i = 0; i < VD_BLOCK; ++i, m += dm) {
            f->phase += 0.6f * VD_INV_SR; if (f->phase >= 1.0f) f->phase -= 1.0f;
            f->phase2 += 9.0f * VD_INV_SR; if (f->phase2 >= 1.0f) f->phase2 -= 1.0f;
            float dl = 80.0f + wow * (1.0f + fx_sin(f->phase)) + flut * (1.0f + fx_sin(f->phase2));
            float y = fx_tanh(hist_lerp((float)(base + i) - dl) * sat) * ns;
            f->lp[0] += (y - f->lp[0]) * tone; f->lp2[0] += (f->lp[0] - f->lp2[0]) * tone;
            y = f->lp2[0];
            L[i] += (y - L[i]) * m; R[i] += (y - R[i]) * m;
        }
        break;
    }
    case VD_FX_WAH: {
        /* A freq, B reso, C amount, D mode (LFO 1/4, 1/8, 1/16, envelope) */
        unsigned mode = idx_of(d, 4);
        float k = 1.4f - 1.3f * un(b), amt = un(c) * 3.5f, base_oct = 1.0f + 4.0f * un(a);
        for (unsigned i0 = 0; i0 < VD_BLOCK; i0 += 16) {
            float mod;
            if (mode == 3) {
                float e = fabsf_(L[i0]) + fabsf_(R[i0]);
                f->env += (e - f->env) * (e > f->env ? 0.5f : 0.05f);
                mod = f->env * 2.0f; if (mod > 1.0f) mod = 1.0f;
            } else mod = 0.5f + 0.5f * fx_sin(frac((beat0 + inc16 * UF(i0)) / (float)(4U >> mode)));
            float a1, a2, a3; svf_coef(200.0f * fx_exp2(base_oct + amt * mod - 1.0f), k, &a1, &a2, &a3);
            for (unsigned i = i0; i < i0 + 16; ++i, m += dm) {
                float lo, yl = svf(L[i], &f->ic1[0], &f->ic2[0], a1, a2, a3, &lo) * k * 1.6f;
                float yr = svf(R[i], &f->ic1[1], &f->ic2[1], a1, a2, a3, &lo) * k * 1.6f;
                L[i] += (yl - L[i]) * m; R[i] += (yr - R[i]) * m;
            }
        }
        break;
    }
    case VD_FX_SQUASH: {
        /* Compressor with automatic make-up. A amount, B ratio, C attack, D release */
        float thr = 0.5f * fx_exp2(-un(a) * 5.0f), ratio = 1.5f + 18.5f * un(b);
        float ac = 1.0f - fx_exp(-1.0f / (VD_SR * (0.0002f + 0.03f * un(c))));
        float rc = 1.0f - fx_exp(-1.0f / (VD_SR * (0.02f + 0.5f * un(d))));
        float makeup = 1.0f + un(a) * 2.5f;
        for (unsigned i = 0; i < VD_BLOCK; ++i, m += dm) {
            float e = fabsf_(L[i]) > fabsf_(R[i]) ? fabsf_(L[i]) : fabsf_(R[i]);
            f->env += (e - f->env) * (e > f->env ? ac : rc);
            float g = 1.0f;
            if (f->env > thr) g = (thr + (f->env - thr) / ratio) / f->env;
            g *= makeup;
            float yl = fx_tanh(L[i] * g), yr = fx_tanh(R[i] * g);
            L[i] += (yl - L[i]) * m; R[i] += (yr - R[i]) * m;
        }
        break;
    }
    case VD_FX_FORMANT: {
        /* Vowel filter. A vowel, B movement (synced), C reso, D drive */
        float mv = move_beats[idx_of(b, 6)], k = 0.6f - 0.55f * un(c), drv = 1.0f + 6.0f * un(d);
        float nd = 1.0f / fx_tanh(drv > 3.0f ? 3.0f : drv);
        for (unsigned i0 = 0; i0 < VD_BLOCK; i0 += 16) {
            float vpos = un(a) * 4.0f;
            if (mv > 0.0f) vpos = 2.0f + 2.0f * fx_sin(frac((beat0 + inc16 * UF(i0)) / (mv * 4.0f))) * (0.3f + 0.7f * un(a));
            if (vpos < 0) vpos = 0;
            if (vpos > 3.999f) vpos = 3.999f;
            int vi = (int)vpos; float t = vpos - (float)vi;
            float f1 = vowel_f[vi][0] + (vowel_f[vi + 1][0] - vowel_f[vi][0]) * t;
            float f2 = vowel_f[vi][1] + (vowel_f[vi + 1][1] - vowel_f[vi][1]) * t;
            float a1, a2, a3, b1, b2, b3;
            svf_coef(f1, k, &a1, &a2, &a3); svf_coef(f2, k, &b1, &b2, &b3);
            for (unsigned i = i0; i < i0 + 16; ++i, m += dm) {
                float x = fx_tanh((L[i] + R[i]) * 0.5f * drv) * nd, lo;
                float y = svf(x, &f->ic1[0], &f->ic2[0], a1, a2, a3, &lo) + 0.7f * svf(x, &f->ic3[0], &f->ic4[0], b1, b2, b3, &lo);
                y *= k * 1.4f;
                L[i] += (y - L[i]) * m; R[i] += (y - R[i]) * m;
            }
        }
        break;
    }
    }
    f->was_on = (uint8_t)on;
}

/* ===================================================================== */
/*                         MIDI input and main render                      */
/* ===================================================================== */
static float mix_l[VD_BLOCK], mix_r[VD_BLOCK];
static int8_t scope[512];
static volatile uint32_t scope_w;

static uint32_t pulse_times[64];
static uint32_t pulse_count;
static FM1_AUDIO_CODE VD_SMALL void clock_pulse(unsigned src)
{
    uint32_t now = block_clock;
    if (!last_pulse_clock || now - last_pulse_clock >= (uint32_t)VD_SR) pulse_count = 0; /* clock restarted */
    pulse_times[pulse_count & 63U] = now;
    pulse_count++;
    /* Tempo from the span of up to two beats (48 pulses). Bluetooth delivers
     * clocks in bursts (several in the same instant), so a short span means
     * nothing: wait for a full beat (24 pulses) and keep only 20..400 BPM. */
    if (pulse_count >= 25) {
        uint32_t n = pulse_count - 1 < 48 ? pulse_count - 1 : 48;
        float iv = UF(now - pulse_times[(pulse_count - 1 - n) & 63U]) / UF(n);
        const float iv_min = VD_SR * 60.0f / (400.0f * 24.0f), iv_max = VD_SR * 60.0f / (20.0f * 24.0f);
        if (iv >= iv_min && iv <= iv_max) {
            if (pulse_iv <= 0) pulse_iv = iv;
            else {
                float d = iv - pulse_iv;
                /* A real tempo change (>6 %) is followed at once; jitter is smoothed. */
                pulse_iv += (d > pulse_iv * 0.06f || d < -pulse_iv * 0.06f) ? d * 0.5f : d * 0.1f;
            }
            ext_bpm10 = (uint16_t)(int32_t)(VD_SR * 600.0f / (pulse_iv * 24.0f) + 0.5f);
        }
    }
    last_pulse_clock = now; clock_src = (uint8_t)src;
    if (vd_pref.sync == 0) return;
    if (vd_pref.thru && vd_pref.clock_out) { vd_midi_thru(src, 0xf8, 0, 0); midi_out_count++; }
    if (ext_run == EXT_IDLE && vd_pref.sync == 1 && !playing) return;
    if (pulse_iv > 0) step_samples = pulse_iv * 6.0f;
    if (ext_run == EXT_WAIT) {
        ext_run = EXT_RUN; playing = 1;
        ext_pulse = ext_base * 6;
        locate(ext_base);
        return;
    }
    if (ext_run != EXT_RUN) return;
   
    ext_pulse++;
    float ext_pos = UF(ext_pulse) * (1.0f / 6.0f);
    float int_pos = (float)(sixteenth + 1) - to_next / step_samples;
    float err = ext_pos - int_pos;
    if (err > 1.5f || err < -1.5f) {
        /* Lost the beat (or a jump): resynchronise to the next sixteenth. */
        int32_t next = vfloor(ext_pos) + 1;
        locate(next);
        to_next = ((float)next - ext_pos) * step_samples;
    } else {
        to_next -= err * step_samples * 0.06f;
        if (to_next < 0) to_next = 0;
    }
}

static FM1_AUDIO_CODE VD_SMALL void midi_in(uint32_t e)
{
    unsigned status = e & 0xffU, d1 = (e >> 8) & 0x7fU, d2 = (e >> 16) & 0x7fU, src = (e >> 24) & 3U;
    if (status >= 0xf0) {
        if (status == 0xf8) { clock_pulse(src); return; }
        if (vd_pref.sync == 0) return;
        if (vd_pref.thru && vd_pref.clock_out && (status == 0xfa || status == 0xfb || status == 0xfc || status == 0xf2))
            { vd_midi_thru(src, status, d1, d2); midi_out_count++; }
        if (status == 0xfa) { ext_base = 0; ext_run = EXT_WAIT; playing = 0; clock_src = (uint8_t)src; }
        else if (status == 0xfb) { ext_base = sixteenth + 1 > 0 ? sixteenth + 1 : 0; ext_run = EXT_WAIT; playing = 0; }
        else if (status == 0xfc) { if (following() || vd_pref.sync == 1) { transport_stop(0); ext_run = EXT_IDLE; } }
        else if (status == 0xf2) { ext_base = (int32_t)(d1 | (d2 << 7)); if (!playing) { sixteenth = ext_base - 1; } }
        return;
    }
    unsigned ch = status & 0x0fU, type = status & 0xf0U;
    /* Notes: channel N .. N+5 play tracks 1-6; OMNI plays the selected track.
     * Everything else listens on channel N. */
    unsigned trk = vd_pref.channel < 16 ? ((ch - vd_pref.channel) & 15U) : live_track;
    if (type == 0x90 || type == 0x80) {
        if (trk >= VD_PARTS) return;
        unsigned on = type == 0x90 && d2;
        live_note(trk, d1, UF(d2) / 127.0f, on, on && rec_mode ? (d2 >= 110 ? 2U : 1U) : 0U, 0);
        return;
    }
    if (vd_pref.channel < 16 && ch != vd_pref.channel) return;
    if (type == 0xc0) { unsigned pat = d1 & 15U; if (!playing) vd.cur = (uint8_t)pat; else queued = (uint8_t)pat; return; }
    if (type == 0xb0) {
        /* Remote FX: any BLE/USB controller, gamepad bridge or VIBEMACHINE. */
        if (d1 >= 20 && d1 < 20 + VD_SLOTS) {
            uint32_t bit = 1U << (d1 - 20);
            midi_fx = d2 >= 64 ? midi_fx | bit : midi_fx & ~bit;
        } else if (d1 >= 102 && d1 < 102 + VD_SLOTS) {
            if (d2 >= 64) vd.fx[d1 - 102].latch ^= 1;
        } else if (d1 == 1 || d1 == 16 || d1 == 74 || d1 == 17 || d1 == 71 || d1 == 72) {
            uint32_t active = held_fx | midi_fx;
            for (unsigned s = 0; s < VD_SLOTS; ++s)
                if (((active >> s) & 1U) || vd.fx[s].latch) {
                    if (d1 == 1 || d1 == 16) vd.fx[s].a = (uint8_t)d2;
                    else if (d1 == 74 || d1 == 17) vd.fx[s].b = (uint8_t)d2;
                    else if (d1 == 71) vd.fx[s].c = (uint8_t)d2;
                    else vd.fx[s].d = (uint8_t)d2;
                }
        } else if (d1 == 85) {
            if (d2 >= 64) { if (!playing) req_play = 1; } else if (playing) req_stop = 1;
        } else if (d1 == 120 || d1 == 123) midi_fx = 0;
        return;
    }
}

FM1_AUDIO_CODE VD_SMALL void vd_audio_render(int32_t *out)
{
    volatile float *zl = mix_l, *zr = mix_r;
    for (unsigned i = 0; i < VD_BLOCK; ++i) { zl[i] = 0; zr[i] = 0; }
    fx_sounding = 0;
    notes_ch = vd_pref.channel < 16 ? vd_pref.channel : 0;
    if (req_stop) { req_stop = 0; transport_stop(!following()); if (vd_pref.sync == 1) ext_run = EXT_IDLE; }
    if (req_play) {
        req_play = 0;
        /* Slave: arm and start on the next clock pulse. Auto without an
         * external clock (or internal): start now as the clock master. */
        int clock_alive = last_pulse_clock && block_clock - last_pulse_clock < (uint32_t)(VD_SR * 0.5f);
        if (vd_pref.sync == 1 || (vd_pref.sync == 2 && clock_alive)) { ext_base = 0; ext_run = EXT_WAIT; }
        else { ext_run = EXT_IDLE; transport_start(1); }
    }
    uint32_t e;
    while (ring_pop(&midi, &e)) midi_in(e);
    while (ring_pop(&hits, &e)) live_note(e & 7U, (e >> 3) & 0x7fU, UF((e >> 10) & 0x7fU) / 127.0f, (e >> 17) & 1U, (e >> 18) & 3U, (e >> 20) & 1U);
    if (!following()) step_samples = internal_step_samples();
    /* Clock lost: a slave stops; in AUTO the groove carries on as master. */
    if (ext_run == EXT_RUN && block_clock - last_pulse_clock > (uint32_t)(VD_SR * 0.6f)) {
       
        if (vd_pref.sync == 1) { transport_stop(0); ext_run = EXT_IDLE; }
        else {
            ext_run = EXT_IDLE;
            if (ext_bpm10 >= 300 && ext_bpm10 <= 3000) vd.bpm10 = ext_bpm10;
        }
    }

    /* Swung steps that were scheduled in an earlier block. */
    if (pend_step >= 0 && pend_at < (float)VD_BLOCK) {
        int off = (int)(pend_at < 0 ? 0 : pend_at);
        play_step(pend_step, off); pend_step = -1; pend_at = -1;
    }
    if (playing && ext_run != EXT_WAIT) {
        while (to_next < (float)VD_BLOCK) {
            int off = (int)to_next;
            on_sixteenth(off);
            if (pend_step >= 0 && pend_at < (float)VD_BLOCK) {
                play_step(pend_step, (int)pend_at); pend_step = -1; pend_at = -1;
            }
            to_next += step_samples;
        }
        to_next -= (float)VD_BLOCK;
    }
    /* Master: continuous MIDI clock, Start/Stop follow PLAY. Never while an
     * external clock is arriving (it is forwarded by CLOCK THRU instead), so
     * the outputs never carry two clocks at once. */
    int ext_alive = vd_pref.sync && last_pulse_clock && block_clock - last_pulse_clock < (uint32_t)(VD_SR * 0.5f);
    if (!following() && !(ext_alive && !playing) && vd_pref.clock_out) {
        float pulse = step_samples / 6.0f;
        while (to_pulse < (float)VD_BLOCK) { emit(0xf8, 0, 0); to_pulse += pulse; }
        to_pulse -= (float)VD_BLOCK;
    }
    if (pend_step >= 0) pend_at -= (float)VD_BLOCK;

    /* Beat grid for the synced LFOs and the FX rack. */
    float bpm = VD_SR * 15.0f / step_samples;
    float inc16 = 1.0f / step_samples;
    float b0 = playing ? beat16 + (1.0f - (to_next + (float)VD_BLOCK) / step_samples) : beat16;
    if (!playing) beat16 += (float)VD_BLOCK * inc16;
    lfo_beat = b0 * 0.25f; lfo_beat_inc = inc16 * 0.25f;

    /* Voices: level, pan, mute and solo per track. */
    unsigned any_solo = vd.solo;
    for (unsigned part = 0; part < VD_PARTS; ++part) {
        struct voice *x = &voices[part];
        float peak = 0;
        if (x->stage || x->p_on) {
            unsigned muted = ((vd.mute >> part) & 1U) || (any_solo && !((any_solo >> part) & 1U));
            float lv = muted ? 0.0f : (float)vd.kit.level[part] * (1.0f / 110.0f);
            peak = voice_render(part, x, mix_l, mix_r, lv * pan_l[part], lv * pan_r[part]) * lv;
        }
        meters[part] = meters[part] * 0.8f > peak ? meters[part] * 0.8f : peak;
    }

    /* FX rack in series. */
    unsigned frozen = 0;
    for (unsigned s = 0; s < VD_SLOTS; ++s) if (fxs[s].looping && capture_type(vd.fx[s].type)) frozen = 1;
    if (!frozen) {
        for (unsigned i = 0; i < VD_BLOCK; ++i) hist[(hist_w + i) & (VD_HIST - 1)] = to16((mix_l[i] + mix_r[i]) * 0.5f);
        hist_w += VD_BLOCK;
    }
    hist_base = frozen ? hist_w : hist_w - VD_BLOCK;
    for (unsigned s = 0; s < VD_SLOTS; ++s) fx_slot(s, mix_l, mix_r, b0, inc16, bpm);

    /* Output: soft knee, Q23, added to the instrument output. */
    uint32_t sw = scope_w;
    for (unsigned i = 0; i < VD_BLOCK; ++i) {
        float lr[2] = {mix_l[i] * 0.6f, mix_r[i] * 0.6f};
        for (unsigned c = 0; c < 2; ++c) {
            float v = lr[c], av = fabsf_(v);
            if (av > 0.8f) {
                float k = 0.8f + 0.2f * vtanh((av - 0.8f) * 5.0f);
                v = v < 0 ? -k : k;
            }
            lr[c] = v;
            int32_t s = out[2 * i + c] + (int32_t)(v * 8388000.0f);
            out[2 * i + c] = s > 8388607 ? 8388607 : s < -8388608 ? -8388608 : s;
        }
        float al = fabsf_(lr[0]) + fabsf_(lr[1]);
        out_level = al > out_level ? al : out_level * 0.9995f;
        if (i & 1U) {
            float m = (lr[0] + lr[1]) * 100.0f;
            scope[sw & 511U] = (int8_t)(m > 127.0f ? 127 : m < -127.0f ? -127 : (int32_t)m);
            sw++;
        }
    }
    scope_w = sw;
    block_clock += VD_BLOCK;
}

/* ===================================================================== */
/*                         control-side interface                         */
/* ===================================================================== */
VD_SMALL void vd_audio_init(void)
{
    for (unsigned i = 0; i < VD_PARTS; ++i) {
        voices[i].stage = 0; voices[i].p_on = 0;
        voices[i].seed = 0x9E3779B9U ^ (i * 0x85EBCA6BU) ^ 0x1234567U;
        meters[i] = 0;
    }
    vd_pan_update();
}
VD_SMALL void vd_pan_update(void)
{
    for (unsigned i = 0; i < VD_PARTS; ++i) {
        float p = ((float)vd.kit.pan[i] + 64.0f) / 128.0f; /* 0..1 */
        /* Equal power (cos/sin of a quarter turn), unity at the centre. */
        pan_l[i] = vsin_turn(0.25f + p * 0.25f) * 1.4142f;
        pan_r[i] = vsin_turn(p * 0.25f) * 1.4142f;
    }
}
VD_SMALL void vd_play(int on) { if (on) req_play = 1; else req_stop = 1; }
VD_SMALL void vd_rec(unsigned mode) { rec_mode = (uint8_t)mode; }
VD_SMALL int vd_playing(void) { return playing || ext_run == EXT_WAIT; }
VD_SMALL int vd_armed(void) { return ext_run == EXT_WAIT; }
VD_SMALL unsigned vd_step(void) { return ui_step; }
VD_SMALL unsigned vd_queued(void) { return queued; }
VD_SMALL unsigned vd_beat_phase(void) { return ui_phase; }
VD_SMALL unsigned vd_ext_bpm10(void) { return ext_bpm10; }
VD_SMALL int vd_following(void) { return following(); }
VD_SMALL unsigned vd_clock_source(void)
{
    return last_pulse_clock && block_clock - last_pulse_clock < (uint32_t)VD_SR ? clock_src : 3U;
}
VD_SMALL unsigned vd_midi_in_count(unsigned src) { return src < 3 ? midi_in_count[src] : 0; }
VD_SMALL unsigned vd_midi_out_count(void) { return midi_out_count; }
VD_SMALL float vd_level(void) { return out_level; }
VD_SMALL void vd_perform(unsigned mask) { perf_mask = (uint8_t)mask; }
VD_SMALL unsigned vd_song_pos(void) { return song_idx; }
VD_SMALL void vd_song_restart(unsigned entry) { song_idx = (uint8_t)entry; song_loops = 0; if (playing) req_jump = vd.song[entry % VD_SONG].pat & 15; }
VD_SMALL void vd_jump(unsigned pattern) { if (pattern >= VD_PATTERNS) return; if (!playing) vd.cur = (uint8_t)pattern; else req_jump = (uint8_t)pattern; }
VD_SMALL unsigned vd_scope(int8_t *dst, unsigned n)
{
    uint32_t w = scope_w;
    if (n > 512) n = 512;
    for (unsigned i = 0; i < n; ++i) dst[i] = scope[(w - n + i) & 511U];
    return n;
}
VD_SMALL float vd_meter(unsigned part) { return part < VD_PARTS ? meters[part] : 0; }
VD_SMALL unsigned vd_fx_active(void) { return fx_sounding; }
VD_SMALL void vd_fx_hold(uint32_t mask) { held_fx = mask; }
VD_SMALL uint32_t vd_record_revision(void) { return record_revision; }
VD_SMALL unsigned vd_flash_mask(void)
{
    uint32_t bits = flash_bits;
    flash_bits = 0;
    return bits;
}
VD_SMALL void vd_queue(unsigned pattern)
{
    if (pattern >= VD_PATTERNS) return;
    if (!playing) { vd.cur = (uint8_t)pattern; queued = 255; }
    else queued = (uint8_t)pattern;
}
VD_SMALL void vd_preview(unsigned part, unsigned note)
{
    if (part >= VD_PARTS || !note || note > 127) return;
    ring_push(&hits, part | (note << 3) | (100U << 10) | (1U << 17) | (1U << 20));
}
VD_SMALL void vd_live_track(unsigned part) { if (part < VD_PARTS) live_track = (uint8_t)part; }
VD_SMALL void vd_note(unsigned part, unsigned note, unsigned velocity127, int on, int record)
{
    if (part >= VD_PARTS || !note || note > 127) return;
    live_track = (uint8_t)part;
    ring_push(&hits, part | (note << 3) | ((velocity127 & 0x7fU) << 10) | ((on ? 1U : 0U) << 17) | ((unsigned)(record & 3) << 18));
}
/* APC mini (channel 1 pads, buttons and faders) goes to the control task. */
static struct ring apc_ring;
VD_SMALL int vd_apc_pop(uint32_t *msg) { return ring_pop(&apc_ring, msg); }
VD_SMALL static int apc_message(const uint8_t *m, unsigned n)
{
    if (!vd_pref.apc || n < 3 || (m[0] & 0x0fU)) return 0;
    unsigned type = m[0] & 0xf0U;
    if (type == 0xb0) return m[1] >= 48 && m[1] <= 56;
    if (type != 0x90 && type != 0x80) return 0;
    unsigned k = m[1];
    return vd_pref.apc == 1 ? (k <= 71 || (k >= 82 && k <= 89) || k == 98)
                            : (k <= 63 || (k >= 100 && k <= 107) || (k >= 112 && k <= 119) || k == 122);
}
/* MIDI routing task. Activity counters feed the CONNECT page. */
VD_SMALL void vd_midi_receive(unsigned source, const uint8_t *m, unsigned n)
{
    if (!m || !n) return;
    if (source < 3 && m[0] != 0xf8 && m[0] != 0xfe) midi_in_count[source]++;
    if (apc_message(m, n)) { ring_push(&apc_ring, m[0] | ((uint32_t)m[1] << 8) | ((uint32_t)m[2] << 16)); return; }
    uint32_t e = m[0] | (n > 1 ? (uint32_t)m[1] << 8 : 0) | (n > 2 ? (uint32_t)m[2] << 16 : 0) | ((uint32_t)(source & 3U) << 24);
    ring_push(&midi, e);
}
