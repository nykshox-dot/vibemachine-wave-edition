/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
 * VIBEMACHINE WAVE EDITION: the RANDOM page. Writes a whole idea for the
 * three tracks (bass, lead, and chords or an arpeggio) in the bank's key and
 * scale, with a chord progression and a groove per style. Control task. */
#include "vd.h"
#include <string.h>

extern const uint8_t vd_style_tab[VD_STYLES][6];

static uint32_t seed = 0x2545F491U;
VD_SMALL static uint32_t vd_random(void)
{
    seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5;
    seed += fm1_millis() * 0x9E3779B9U >> 7;
    return seed;
}
VD_SMALL static unsigned rnd(unsigned n) { return n ? vd_random() % n : 0; }
VD_SMALL static int chance(unsigned percent) { return rnd(100) < percent; }

/* Scale degree (any integer, wraps into octaves) to a MIDI note. */
VD_SMALL static unsigned deg_note(int deg, int octave)
{
    const uint8_t *sc = vd_scales[vd.scale % VD_NSCALE];
    int n = sc[0], o = deg >= 0 ? deg / n : -((-deg + n - 1) / n);
    int d = deg - o * n;
    int note = 12 * (octave + o + 1) + (int)(vd.root % 12U) + sc[1 + d];
    return (unsigned)(note < 12 ? 12 : note > 120 ? 120 : note);
}
VD_SMALL static void put(vd_pattern *p, unsigned t, unsigned s, unsigned note, unsigned flag)
{
    if (s >= p->len || s >= VD_STEPS) return;
    p->note[t][s] = (uint8_t)note; p->flag[t][s] = (uint8_t)flag;
}
/* A held note: one step per sixteenth tied with slides. */
VD_SMALL static void hold(vd_pattern *p, unsigned t, unsigned s, unsigned n, unsigned note)
{
    for (unsigned k = 0; k < n; ++k) put(p, t, s + k, note, k + 1 < n ? VD_SLIDE : VD_HIT);
}

/* Progressions as scale degrees (0 = tonic). */
static const int8_t progs[6][4] = {{0, 5, 2, 6}, {0, 3, 4, 0}, {0, 6, 5, 6}, {0, 4, 5, 3}, {0, 2, 5, 4}, {0, 0, 5, 3}};
/* Groove masks, step 0 = bit 0. */
static const uint16_t bass_masks[6][2] = {
    {0x0101, 0x1111},   /* half-time hits (held, the wobble does the rest) */
    {0x4444, 0xCCCC},   /* off-beat */
    {0xFFFF, 0xB6DB},   /* acid sixteenths */
    {0x5555, 0x5555},   /* eighths, octave jumps */
    {0x2949, 0x0A49},   /* syncopated groove */
    {0x0401, 0x0441}};  /* rolling: long notes */

VD_SMALL void vd_generate(vd_pattern *p, unsigned style, unsigned len, unsigned density, unsigned variation)
{
    if (style >= VD_STYLES) style = 0;
    const uint8_t *st = vd_style_tab[style];
    if (len != 16 && len != 32 && len != 64) len = 16;
    memset(p->note, 0, sizeof p->note);
    memset(p->flag, 0, sizeof p->flag);
    p->len = (uint8_t)len;
    p->swing = st[1];
    unsigned bm = st[3], lm = st[4], pm = st[5];
    const int8_t *prog = progs[rnd(6)];
    unsigned unit = len >= 64 ? 16 : 8;            /* steps per chord */
    unsigned nch = len / unit;
    /* ---- bass ---- */
    uint16_t mask = bass_masks[bm % 6][chance(variation) ? 1 : 0];
    for (unsigned s = 0; s < len; ++s) {
        int deg = prog[(s / unit) % 4];
        if (!((mask >> (s & 15U)) & 1U)) continue;
        if (bm == 2 && !chance(40 + density / 2)) continue;
        unsigned note = deg_note(deg, 2);
        unsigned flag = VD_HIT;
        switch (bm) {
        case 0: {   /* wobble: hold until the next hit */
            unsigned n = 1;
            while (s + n < len && !((mask >> ((s + n) & 15U)) & 1U) && n < 8) ++n;
            if (chance(variation / 2)) note = deg_note(deg + (chance(50) ? 4 : -3), 2);
            hold(p, VD_BASS, s, n, note);
            if ((s & 15U) == 0) p->flag[VD_BASS][s] = n > 1 ? VD_SLIDE : VD_ACCENT;
            s += n - 1;
            continue;
        }
        case 2:     /* acid: wandering line, slides and accents */
            note = deg_note(deg + (int)rnd(5) - 1, chance(25) ? 3 : 2);
            flag = chance(25) ? VD_SLIDE : chance(30) ? VD_ACCENT : VD_HIT;
            break;
        case 3: note = deg_note(deg, (s & 2U) ? 3 : 2); break;
        case 4: note = deg_note(deg + (chance(30) ? 4 : chance(20) ? 7 : 0), 2); flag = chance(15) ? VD_SLIDE : VD_HIT; break;
        case 5: {
            unsigned n = 2 + rnd(5);
            hold(p, VD_BASS, s, n, note);
            s += n - 1;
            continue;
        }
        default: break;
        }
        if ((s & 3U) == 0 && flag == VD_HIT && chance(35)) flag = VD_ACCENT;
        put(p, VD_BASS, s, note, flag);
    }
    /* ---- lead: a motif per chord, repeated with variations ---- */
    {
        int motif[8]; uint8_t on[8];
        int walk = 2;
        for (unsigned k = 0; k < 8; ++k) {
            walk += (int)rnd(5) - 2; if (walk < 0) walk = 1; if (walk > 7) walk = 6;
            motif[k] = walk;
            on[k] = (uint8_t)(lm == 3 ? k == 0 : lm == 0 ? (k == 0 || chance(density / 4)) : (k % 2 == 0 ? chance(50 + density / 2) : chance(density / 3)));
        }
        for (unsigned s = 0; s < len; ++s) {
            unsigned k = s % 8U, c = s / unit;
            int deg = prog[c % 4];
            if (lm == 2) {          /* riff: sixteenth arpeggio of the chord */
                static const int8_t riff[8] = {0, 2, 4, 7, 4, 2, 0, 4};
                if (chance(55 + density / 3)) put(p, VD_LEAD, s, deg_note(deg + riff[(s + c) % 8U], 4), k == 0 ? VD_ACCENT : VD_HIT);
                continue;
            }
            if (lm == 3) {          /* long sung notes */
                if (s % unit == 0) hold(p, VD_LEAD, s, unit, deg_note(deg + motif[c % 8U] % 3 * 2, 4));
                continue;
            }
            if (!on[k]) continue;
            int m = motif[k] + ((c & 1U) && chance(variation) ? (int)rnd(3) - 1 : 0);
            unsigned flag = chance(18) ? VD_SLIDE : (k == 0 ? VD_ACCENT : VD_HIT);
            if (lm == 0 && (s % 16U) < 8U && len >= 32 && (s / 16U) % 2U == 0) continue;   /* call and response */
            put(p, VD_LEAD, s, deg_note(deg + m, 4), flag);
        }
    }
    /* ---- third track: chords (the patch's CHORD voices them) or an arpeggio ---- */
    if (pm <= 2) {
        for (unsigned c = 0; c < nch; ++c) {
            unsigned s0 = c * unit, note = deg_note(prog[c % 4], 3);
            if (pm == 0) hold(p, VD_PAD, s0, unit, note);
            else if (pm == 1) { for (unsigned k = 0; k < unit; ++k) if (k == 0 || k == 3 || k == 6 || (k == 10 && chance(50))) put(p, VD_PAD, s0 + k, note, k ? VD_HIT : VD_ACCENT); }
            else for (unsigned k = 0; k < unit; k += 4) hold(p, VD_PAD, s0 + k, 3, note);
        }
    } else {
        static const int8_t up[4] = {0, 2, 4, 7};
        for (unsigned s = 0; s < len; ++s) {
            int deg = prog[(s / unit) % 4];
            unsigned i = s % 8U;
            if (pm == 4) {           /* computer bleeps: random notes, sparse */
                if (chance(25 + density / 3)) put(p, VD_PAD, s, deg_note(deg + (int)rnd(8), 5), chance(25) ? VD_RATCHET : VD_HIT);
                continue;
            }
            if (!chance(75 + density / 4)) continue;
            put(p, VD_PAD, s, deg_note(deg + up[i < 4 ? i : 7 - i], (s & 8U) && chance(variation) ? 5 : 4), (s % 4U) == 0 ? VD_ACCENT : VD_HIT);
        }
    }
}

/* Small changes: move notes along the scale, add or remove a few. */
VD_SMALL void vd_mutate(vd_pattern *p)
{
    unsigned changes = 4 + rnd(4), len = p->len ? p->len : 16;
    const uint8_t *sc = vd_scales[vd.scale % VD_NSCALE];
    for (unsigned c = 0; c < changes; ++c) {
        unsigned t = rnd(VD_PARTS), s = rnd(len);
        unsigned n = p->note[t][s];
        if (!n) {
            /* copy a neighbour, an octave or a fifth away */
            unsigned src = s ? s - 1 : len - 1;
            if (p->note[t][src]) { p->note[t][s] = (uint8_t)(p->note[t][src] + (chance(50) ? 12 : 7)); p->flag[t][s] = VD_HIT; }
            continue;
        }
        if (chance(25)) { p->note[t][s] = 0; continue; }
        if (chance(30)) { p->flag[t][s] = (uint8_t)rnd(4); continue; }
        /* step to the next or previous scale note */
        int dir = chance(50) ? 1 : -1;
        int m = (int)n + dir;
        for (unsigned k = 0; k < 3; ++k, m += dir) {
            int rel = ((m - (int)vd.root) % 12 + 12) % 12, ok = 0;
            for (unsigned i = 1; i <= sc[0]; ++i) if (sc[i] == rel) ok = 1;
            if (ok) break;
        }
        if (m > 12 && m < 120) p->note[t][s] = (uint8_t)m;
    }
}
