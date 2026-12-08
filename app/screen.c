/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
 * VIBEMACHINE WAVE EDITION for the M-VAVE FM-1: three synthesizer tracks with
 * the BEAT EDITION sequencer, pages and panel mapping. This file replaces the stock FM1 Open user interface;
 * the stock instrument stays linked but silent. See WAVE_EDITION.md. */
#include "instrument.h"
#include "fm1_engine_control.h"
#include "vd/vd.h"
#include <string.h>

vd_bank vd;
vd_prefs vd_pref = {7, 0, 2, 1, 0, 0, 1, 0, 0, 0, {0, 0}};

/* ===================================================================== */
/*                                 panel                                   */
/* ===================================================================== */
enum { OCT_DOWN, OCT_UP, B_FX, B_SEL, B_ENV, B_LFO, B_EDIT, B_GLO, B_HOME, B_SAVE, B_ARP, B_SEQ, B_PLAY, B_REC };
enum { E_SELECT = 0, E_ALGO = 1, E_K1 = 2, E_K2 = 3, E_K3 = 4, E_K4 = 5, E_PRESETS = 6 };
#define BTN(b) (1U << (b))
#define KEYMASK 0x7ffffffU
static const uint8_t white_keys[16] = {0, 2, 4, 6, 7, 9, 11, 12, 14, 16, 18, 19, 21, 23, 24, 26};
static const uint8_t black_keys[11] = {1, 3, 5, 8, 10, 13, 15, 17, 20, 22, 25};
#define FX_ON_BLACK(pg) ((pg) == P_PAT || (pg) == P_SONG || (pg) == P_FX)
#define KB_PAGE(pg) ((pg) == P_HOME || (pg) == P_SOUND || (pg) == P_SOUNDS || (pg) == P_ENVP || (pg) == P_LFOP)
#define SYN_PAGE(pg) ((pg) == P_SOUND || (pg) == P_ENVP || (pg) == P_LFOP)
enum { BK_DOWN = 6, BK_UP = 7, BK_UNDO = 8, BK_MUTATE = 9, BK_COPY = 10 };
static const char *const key_names[27] = {"F3", "F#3", "G3", "G#3", "A3", "A#3", "B3", "C4", "C#4", "D4", "D#4",
    "E4", "F4", "F#4", "G4", "G#4", "A4", "A#4", "B4", "C5", "C#5", "D5", "D#5", "E5", "F5", "F#5", "G5"};

enum { P_HOME, P_NOTES, P_SOUND, P_MIX, P_SOUNDS, P_FX, P_RAND, P_PAT, P_SONG, P_PERF, P_SET, P_CONN, P_ENVP, P_LFOP, P_PAGES };
static const char *const page_names[P_PAGES] = {"VIBE", "NOTES", "SOUND", "MIXER", "SOUNDS", "FX", "RANDOM",
    "PATTERNS", "SONG", "PERFORM", "SETTINGS", "CONNECT", "ENVELOPES", "LFO"};
static const uint8_t page_button[P_PAGES] = {B_HOME, B_HOME, B_EDIT, B_ENV, B_LFO, B_FX, B_ARP, B_SEQ, B_SEQ, B_SEL, B_GLO, B_GLO, B_ENV, B_LFO};

/* Synthesis pages: EDIT = sound (5 pages), ENV = envelopes (3), LFO = LFO (2). */
static const uint8_t syn_sound[5][4] = {
    {SY_WAVE_A, SY_MORPH_A, SY_UNISON, SY_DETUNE}, {SY_WAVE_B, SY_MORPH_B, SY_PITCH_B, SY_MIX_B},
    {SY_SUB, SY_NOISE, SY_CHORD, SY_GLIDE}, {SY_FTYPE, SY_CUTOFF, SY_RESO, SY_DRIVE},
    {SY_KEYTRACK, SY_VEL_FILTER, SY_CRUSH, SY_SPREAD}};
static const uint8_t syn_env[3][4] = {
    {SY_ATK, SY_DEC, SY_SUS, SY_REL}, {SY_FATK, SY_FDEC, SY_FENV_SUS, SY_FENV},
    {SY_ENV_MORPH, SY_ENV_PITCH, SY_PITCH_DEC, SY_VEL_AMP}};
static const uint8_t syn_lfo[2][4] = {
    {SY_LFO_RATE, SY_LFO_SHAPE, SY_LFO_FADE, SY_LFO_MODE}, {SY_LFO_CUT, SY_LFO_MORPH, SY_LFO_PITCH, SY_LFO_AMP}};
static const char *const syn_titles[10] = {"OSC A", "OSC B", "VOICE", "FILTER", "TONE",
    "AMP ENVELOPE", "MOD ENVELOPE", "ENV ROUTING", "LFO WAVE", "LFO ROUTING"};
static unsigned env_page, lfo_page;
static unsigned page, prev_page, part, view_page, syn_page, fx_sel, set_row, kit_cursor, ble_cursor, song_cursor;
static uint32_t panel_fx, apc_fx_mask;
static unsigned fx_kpage;   /* FX knobs: 0 = A-D, 1 = wet and type */
/* keyboard (VIBE page) and step editing */
static int8_t kb_oct[VD_PARTS] = {-2, 0, -1};
static uint8_t track_note[VD_PARTS] = {41, 65, 53};
static uint8_t kb_sounding[27];
static unsigned step_cursor, step_hold = 255, step_hold_used;
/* Current synthesis group: parameter table, page count, page index. */
static const uint8_t *syn_group(unsigned *pages, unsigned **cur, unsigned *title0)
{
    if (page == P_ENVP) { *pages = 3; *cur = &env_page; *title0 = 5; return &syn_env[0][0]; }
    if (page == P_LFOP) { *pages = 2; *cur = &lfo_page; *title0 = 8; return &syn_lfo[0][0]; }
    *pages = 5; *cur = &syn_page; *title0 = 0; return &syn_sound[0][0];
}
static unsigned rec_on, boot_active, dirty, prefs_dirty, save_pending;
static uint32_t prev_keys, prev_buttons, now_ms, boot_at, edit_at, prefs_at;
static unsigned oct_down_used, oct_up_used, sel_used, pat_hold = 255, pat_hold_used;
static int8_t enc_dir[7]; static uint8_t enc_speed[7]; static uint32_t enc_time[7];
static char notice[40]; static uint32_t notice_until;
static uint32_t tap_times[4]; static unsigned tap_count;
static uint32_t flash_until[VD_PARTS];
static uint8_t led_state[41];
static unsigned perf_keys, apc_perf;
static unsigned battery_adc; static uint32_t battery_avg;

static struct { vd_pattern pat; uint8_t index; } undo[VD_UNDO];
static unsigned undo_count, undo_head;
static vd_pattern clipboard; static unsigned clip_valid;

/* ===================================================================== */
/*                                 themes                                  */
/* ===================================================================== */
static const uint32_t themes[13][8] = {
    {0x050805, 0x0B140A, 0x0F2A0B, 0x1F5E12, 0x8BE36B, 0x39FF14, 0xFF2BD6, 0xFFFFFF},
    {0x0A0614, 0x140B24, 0x261040, 0x3B1E6E, 0x9F8BD9, 0xFF2A9D, 0x00F0FF, 0xFFFFFF},
    {0xC4CFA1, 0xB3BE91, 0xA0AB80, 0x8B956D, 0x5E664A, 0x2E3328, 0x4D5A36, 0x14170F},
    {0x04060E, 0x0B1020, 0x1A1030, 0x5A2A10, 0x7FD3A0, 0xF85800, 0x20E070, 0xFFFFFF},
    {0x0E0A04, 0x18120A, 0x203010, 0x3C5A1E, 0xC8B460, 0x5CC83C, 0xFCD000, 0xFFFFFF},
    {0x020818, 0x06122E, 0x0A2050, 0x14408C, 0x8CC8F8, 0x3CBCFC, 0xFFD040, 0xFFFFFF},
    {0x000000, 0x140000, 0x2A0000, 0x550000, 0xAA0000, 0xFF0000, 0xFF5555, 0xFFFFFF},
    {0x140A28, 0x1E0F3A, 0x2E1656, 0x4A2A80, 0xB48CFF, 0x05D9E8, 0xFF2A6D, 0xFFFFFF},
    {0x0A0600, 0x140C00, 0x2A1A00, 0x553300, 0xCC8A00, 0xFFB000, 0xFFE08A, 0xFFFFFF},
    {0x0C0204, 0x180408, 0x300810, 0x5A1018, 0xC89060, 0xE0283C, 0xFFC860, 0xFFFFFF},
    {0x000000, 0x0E0E0E, 0x2A2A2A, 0x4C4C4C, 0x9C9C9C, 0xFFFFFF, 0xC8C8C8, 0xFFFFFF},
    {0xFFFFFF, 0xEEEEEE, 0xD2D2D2, 0xA4A4A4, 0x5C5C5C, 0x000000, 0x3A3A3A, 0x000000},
    {0x1C0614, 0x2E0B22, 0x52143E, 0x86286A, 0xF5A6D6, 0xFF4FB8, 0x7DF9FF, 0xFFFFFF}};
static const char *const theme_names[13] = {"ACID NEON", "NEON CITY", "POCKET LCD", "SPACE HUNTER", "FOREST QUEST",
    "BLUE ROBOT", "RED VISOR", "SYNTHWAVE", "AMBER CRT", "GOTHIC NIGHT", "MONO DARK", "MONO LIGHT", "PINK"};
static uint16_t BG, PANEL, SEL, LINE, DIM, G, A2, WHITE, KEYC, GRID, DEEP;
static uint16_t rgb(uint32_t c) { return (uint16_t)((((c >> 16) & 0xff) >> 3) << 11 | (((c >> 8) & 0xff) >> 2) << 5 | ((c & 0xff) >> 3)); }
static uint32_t mixc(uint32_t a, uint32_t b, unsigned f256)
{
    uint32_t o = 0;
    for (unsigned s = 0; s < 24; s += 8) {
        int ca = (int)((a >> s) & 0xff), cb = (int)((b >> s) & 0xff);
        o |= (uint32_t)(ca + (cb - ca) * (int)f256 / 256) << s;
    }
    return o;
}
static void apply_theme(unsigned i)
{
    const uint32_t *t = themes[i % 13];
    BG = rgb(t[0]); PANEL = rgb(t[1]); SEL = rgb(t[2]); LINE = rgb(t[3]);
    DIM = rgb(t[4]); G = rgb(t[5]); A2 = rgb(t[6]); WHITE = rgb(t[7]);
    DEEP = rgb(mixc(t[0], t[1], 154)); KEYC = rgb(mixc(t[1], t[3], 90)); GRID = rgb(mixc(t[0], t[3], 72));
}

/* ===================================================================== */
/*                       band renderer (240 x 16 strips)                    */
/* ===================================================================== */
enum { W = 240, H = 240, BAND = 16, BANDS = H / BAND };
static uint16_t band_buf[2][W * BAND];
static uint16_t *bp;
static int band_y;
static uint32_t band_hash[BANDS];
static unsigned frame_band = BANDS, frame_count, inflight = 2, band_ready;
static uint32_t frame_started;

static void fill(int x, int y, int w, int h, uint16_t c)
{
    int x1 = x + w, y1 = y + h;
    if (x < 0) x = 0;
    if (x1 > W) x1 = W;
    if (y < band_y) y = band_y;
    if (y1 > band_y + BAND) y1 = band_y + BAND;
    if (x >= x1 || y >= y1) return;
    for (int r = y; r < y1; ++r) {
        uint16_t *p = bp + (r - band_y) * W + x;
        for (int i = x; i < x1; ++i) *p++ = c;
    }
}
static inline int in_band(int y, int h) { return y < band_y + BAND && y + h > band_y; }
static void rfill(int x, int y, int w, int h, uint16_t c)
{
    fill(x + 1, y, w - 2, 1, c); fill(x, y + 1, w, h - 2, c); fill(x + 1, y + h - 1, w - 2, 1, c);
}
static void rframe(int x, int y, int w, int h, uint16_t c)
{
    fill(x + 1, y, w - 2, 1, c); fill(x + 1, y + h - 1, w - 2, 1, c); fill(x, y + 1, 1, h - 2, c); fill(x + w - 1, y + 1, 1, h - 2, c);
}
static void bar(int x, int y, int w, int h, int permille, uint16_t c)
{
    if (permille < 0) permille = 0;
    if (permille > 1000) permille = 1000;
    rframe(x, y, w, h, LINE);
    fill(x + 1, y + 1, (w - 2) * permille / 1000, h - 2, c);
}
static void disc(int cx, int cy, int r, uint16_t c)
{
    if (!in_band(cy - r, 2 * r + 1)) return;
    for (int dy = -r; dy <= r; ++dy) {
        int dx = 0;
        while ((dx + 1) * (dx + 1) + dy * dy <= r * r) ++dx;
        fill(cx - dx, cy + dy, 2 * dx + 1, 1, c);
    }
}

/* 5x7 glyphs, one byte per column, bit 0 at the top. */
static const uint8_t font_digits_letters[36][5] = {
    {0x3e, 0x51, 0x49, 0x45, 0x3e}, {0, 0x42, 0x7f, 0x40, 0},       {0x42, 0x61, 0x51, 0x49, 0x46},
    {0x21, 0x41, 0x45, 0x4b, 0x31}, {0x18, 0x14, 0x12, 0x7f, 0x10}, {0x27, 0x45, 0x45, 0x45, 0x39},
    {0x3c, 0x4a, 0x49, 0x49, 0x30}, {0x01, 0x71, 0x09, 0x05, 0x03}, {0x36, 0x49, 0x49, 0x49, 0x36},
    {0x06, 0x49, 0x49, 0x29, 0x1e}, {0x7e, 0x11, 0x11, 0x11, 0x7e}, {0x7f, 0x49, 0x49, 0x49, 0x36},
    {0x3e, 0x41, 0x41, 0x41, 0x22}, {0x7f, 0x41, 0x41, 0x22, 0x1c}, {0x7f, 0x49, 0x49, 0x49, 0x41},
    {0x7f, 0x09, 0x09, 0x09, 0x01}, {0x3e, 0x41, 0x49, 0x49, 0x7a}, {0x7f, 0x08, 0x08, 0x08, 0x7f},
    {0, 0x41, 0x7f, 0x41, 0},       {0x20, 0x40, 0x41, 0x3f, 0x01}, {0x7f, 0x08, 0x14, 0x22, 0x41},
    {0x7f, 0x40, 0x40, 0x40, 0x40}, {0x7f, 0x02, 0x0c, 0x02, 0x7f}, {0x7f, 0x04, 0x08, 0x10, 0x7f},
    {0x3e, 0x41, 0x41, 0x41, 0x3e}, {0x7f, 0x09, 0x09, 0x09, 0x06}, {0x3e, 0x41, 0x51, 0x21, 0x5e},
    {0x7f, 0x09, 0x19, 0x29, 0x46}, {0x46, 0x49, 0x49, 0x49, 0x31}, {0x01, 0x01, 0x7f, 0x01, 0x01},
    {0x3f, 0x40, 0x40, 0x40, 0x3f}, {0x1f, 0x20, 0x40, 0x20, 0x1f}, {0x3f, 0x40, 0x38, 0x40, 0x3f},
    {0x63, 0x14, 0x08, 0x14, 0x63}, {0x07, 0x08, 0x70, 0x08, 0x07}, {0x61, 0x51, 0x49, 0x45, 0x43}};
static const uint8_t font_extra[][6] = {
    {'-', 8, 8, 8, 8, 8}, {'/', 0x60, 0x18, 6, 1, 0}, {'+', 8, 8, 0x3e, 8, 8}, {'#', 0x14, 0x7f, 0x14, 0x7f, 0x14},
    {'%', 0x63, 0x13, 8, 0x64, 0x63}, {'>', 0x41, 0x22, 0x14, 8, 0}, {'<', 8, 0x14, 0x22, 0x41, 0},
    {'?', 2, 1, 0x51, 9, 6}, {'!', 0, 0, 0x5f, 0, 0}, {'.', 0, 0x60, 0x60, 0, 0}, {',', 0, 0x50, 0x30, 0, 0},
    {':', 0, 0x36, 0x36, 0, 0}, {'(', 0, 0x1c, 0x22, 0x41, 0}, {')', 0, 0x41, 0x22, 0x1c, 0},
    {'=', 0x14, 0x14, 0x14, 0x14, 0x14}, {'\'', 0, 5, 3, 0, 0}, {'*', 0x14, 8, 0x3e, 8, 0x14},
    {'_', 0x40, 0x40, 0x40, 0x40, 0x40}, {'[', 0, 0x7f, 0x41, 0x41, 0}, {']', 0, 0x41, 0x41, 0x7f, 0},
    {'|', 0, 0, 0x7f, 0, 0}, {'&', 0x36, 0x49, 0x55, 0x22, 0x50},
    {1, 0x08, 0x1c, 0x3e, 0x7f, 0}, {2, 0x7f, 0x3e, 0x1c, 0x08, 0}, {3, 0, 0, 0x1c, 0, 0},
    {4, 0x1c, 0x3e, 0x3e, 0x3e, 0x1c}, {5, 0x3e, 0x3e, 0x3e, 0x3e, 0x3e}};
static const uint8_t *glyph(char ch)
{
    static const uint8_t blank[5] = {0};
    unsigned char c = (unsigned char)ch;
    if (c >= 'a' && c <= 'z') c = (unsigned char)(c - 32);
    if (c >= '0' && c <= '9') return font_digits_letters[c - '0'];
    if (c >= 'A' && c <= 'Z') return font_digits_letters[10 + c - 'A'];
    for (unsigned i = 0; i < sizeof font_extra / sizeof font_extra[0]; ++i)
        if ((unsigned char)font_extra[i][0] == c) return font_extra[i] + 1;
    return blank;
}
static int text_w(const char *s, int scale) { return (int)strlen(s) * 6 * scale; }
static int text(int x, int y, const char *s, int scale, uint16_t c)
{
    int x0 = x;
    if (!in_band(y, 7 * scale)) return text_w(s, scale);
    for (; *s; ++s, x += 6 * scale) {
        if (x >= W) break;
        if (*s == ' ' || x + 5 * scale <= 0) continue;
        const uint8_t *g = glyph(*s);
        for (int row = 0; row < 7; ++row) {
            int py = y + row * scale;
            if (py + scale <= band_y || py >= band_y + BAND) continue;
            unsigned mask = 1U << row;
            for (int col = 0; col < 5; ++col) {
                if (!(g[col] & mask)) continue;
                int px = x + col * scale;
                if (scale == 1) { if (px >= 0 && px < W) bp[(py - band_y) * W + px] = c; }
                else fill(px, py, scale, scale, c);
            }
        }
    }
    return x - x0;
}
static void text_c(int cx, int y, const char *s, int scale, uint16_t c) { text(cx - text_w(s, scale) / 2 + scale / 2, y, s, scale, c); }
static void text_r(int rx, int y, const char *s, int scale, uint16_t c) { text(rx - text_w(s, scale) + scale, y, s, scale, c); }

static char *fmt_u(char *o, unsigned v, unsigned digits)
{
    char t[10]; unsigned n = 0;
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v || n < digits);
    while (n) *o++ = t[--n];
    *o = 0;
    return o;
}
static char *fmt_i(char *o, int v)
{
    if (v < 0) { *o++ = '-'; v = -v; } else if (v > 0) *o++ = '+';
    return fmt_u(o, (unsigned)v, 1);
}
static char *cat(char *o, const char *s) { while (*s) *o++ = *s++; *o = 0; return o; }
static char *pat_label(char *o, unsigned bank, unsigned pattern)
{
    o[0] = (char)('A' + bank); return fmt_u(o + 1, pattern + 1, 2);
}
static unsigned bpm10_now(void) { return vd_following() && vd_ext_bpm10() ? vd_ext_bpm10() : vd.bpm10; }

/* ===================================================================== */
/*                               state helpers                             */
/* ===================================================================== */
static vd_pattern *cur_pat(void) { return &vd.pat[vd.cur & 15]; }
static void say(const char *s)
{
    unsigned n = 0;
    while (s[n] && n < sizeof notice - 1) { notice[n] = s[n]; ++n; }
    notice[n] = 0;
    notice_until = now_ms + 1300U;
}
static void say2(const char *a, const char *b) { char m[40]; char *o = cat(m, a); if (b) cat(o, b); say(m); }
static void touch(void) { dirty = 1; edit_at = now_ms; }
static void touch_prefs(void) { prefs_dirty = 1; prefs_at = now_ms; }
static void push_undo_of(unsigned index)
{
    undo[undo_head].pat = vd.pat[index & 15];
    undo[undo_head].index = (uint8_t)index;
    undo_head = (undo_head + 1) % VD_UNDO;
    if (undo_count < VD_UNDO) ++undo_count;
}
static void push_undo(void) { push_undo_of(vd.cur); }
static void do_undo(void)
{
    if (!undo_count) { say("NOTHING TO UNDO"); return; }
    undo_head = (undo_head + VD_UNDO - 1) % VD_UNDO; --undo_count;
    vd.pat[undo[undo_head].index & 15] = undo[undo_head].pat;
    touch(); say("UNDONE");
}
static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static int accel(unsigned e, int delta)
{
    int dir = (delta > 0) - (delta < 0);
    if (!dir) return 0;
    enc_speed[e] = dir == enc_dir[e] && now_ms - enc_time[e] <= 45U ? (uint8_t)clampi(enc_speed[e] + 1, 1, 5) : 1;
    enc_dir[e] = (int8_t)dir; enc_time[e] = now_ms;
    return delta * (enc_speed[e] >= 4 ? 4 : enc_speed[e] >= 3 ? 2 : 1);
}
static unsigned pages_of(const vd_pattern *p) { return (p->len + 15U) / 16U; }
static void apply_kit(int k)
{
    k = (k % VD_NKIT + VD_NKIT) % VD_NKIT;
    vd_set_kit((unsigned)k);
    kit_cursor = (unsigned)k;
    vd_preview(part, track_note[part]);
    touch();
    say2("SET ", vd_kit_name((unsigned)k));
}
static void set_sound(unsigned p, int preset)
{
    preset = (preset % VD_NSOUND + VD_NSOUND) % VD_NSOUND;
    vd_set_sound(p, (unsigned)preset);
    vd_preview(p, track_note[p]);
    touch();
    say2("SOUND ", vd_sound_name(p, (unsigned)preset));
}
static void select_track(unsigned t)
{
    if (t >= VD_PARTS) return;
    part = t; vd_live_track(t);
}
static void ui_tap(uint32_t now)
{
    if (tap_count && now - tap_times[(tap_count - 1) & 3] > 2000U) tap_count = 0;
    tap_times[tap_count & 3] = now; ++tap_count;
    if (tap_count >= 2) {
        unsigned n = tap_count < 4 ? tap_count : 4;
        uint32_t span = tap_times[(tap_count - 1) & 3] - tap_times[(tap_count - n) & 3];
        if (span) { vd.bpm10 = (uint16_t)clampi((int)(600000U * (n - 1) / span), 300, 3000); touch(); }
    }
    char m[24]; fmt_u(cat(m, "TAP "), vd.bpm10 / 10U, 1); say(m);
}
static void bank_switch(unsigned bank)
{
    if (bank == vd_pref.bank) return;
    if (dirty) { if (vd_bank_save(vd_pref.bank)) { say("SAVE ERROR"); return; } dirty = 0; }
    int r = vd_bank_load(bank);
    if (r < 0) { say("MEMORY ERROR"); vd_bank_load(vd_pref.bank); return; }
    vd_pref.bank = (uint8_t)bank; touch_prefs();
    vd_pan_update(); undo_count = 0; view_page = 0; song_cursor = 0;
    char m[24]; char *o = cat(m, "BANK "); *o++ = (char)('A' + bank); *o = 0;
    if (r == 1) cat(o, " (NEW)");
    say(m);
    int k = vd_kit_style(); kit_cursor = k >= 0 ? (unsigned)k : 0;
    step_cursor = 0;
}
static void save_bank(void)
{
    int r = vd_bank_save(vd_pref.bank);
    if (r == FM1_FLASH_BUSY) { save_pending = 1; return; }
    save_pending = 0;
    if (r) { say("SAVE ERROR"); return; }
    dirty = 0;
    char m[24]; char *o = cat(m, "SAVED BANK "); *o++ = (char)('A' + vd_pref.bank); *o = 0; say(m);
}
/* Step key released (no knob turned while held): empty -> the track's last
 * note; again -> roll; again -> off. OCT- held: accent. OCT+ held: slide. */
static void cycle_step(unsigned p, unsigned s, int accent, int slide)
{
    vd_pattern *pt = cur_pat();
    if (s >= pt->len) { say("PAST PATTERN LENGTH"); return; }
    push_undo();
    uint8_t *n = &pt->note[p][s], *f = &pt->flag[p][s];
    if (!*n) { *n = track_note[p]; *f = accent ? VD_ACCENT : slide ? VD_SLIDE : VD_HIT; vd_preview(p, *n); }
    else if (accent) *f = *f == VD_ACCENT ? VD_HIT : VD_ACCENT;
    else if (slide) *f = *f == VD_SLIDE ? VD_HIT : VD_SLIDE;
    else if (*f == VD_RATCHET) { *n = 0; *f = 0; }
    else *f = VD_RATCHET;
    touch();
}
/* Knobs while a step key is held: K1 semitone, K2 octave, K3 type. */
static void edit_step(unsigned s, const int *d)
{
    vd_pattern *pt = cur_pat();
    if (s >= pt->len) return;
    uint8_t *n = &pt->note[part][s], *f = &pt->flag[part][s];
    if (!step_hold_used) push_undo();
    step_hold_used = 1;
    if (!*n) *n = track_note[part];
    int v = *n + d[0] + d[1] * 12;
    *n = (uint8_t)clampi(v, 12, 120);
    if (d[2]) *f = (uint8_t)((*f + 4 + (d[2] > 0 ? 1 : -1)) % 4);
    track_note[part] = *n;
    if (d[0] || d[1]) vd_preview(part, *n);
    touch();
}
static void transpose_track(int semis)
{
    vd_pattern *pt = cur_pat();
    push_undo();
    for (unsigned s = 0; s < VD_STEPS; ++s) if (pt->note[part][s]) pt->note[part][s] = (uint8_t)clampi(pt->note[part][s] + semis, 12, 120);
    touch();
    char m[24]; char *o = cat(m, "TRACK "); fmt_i(o, semis); cat(m + strlen(m), " ST"); say(m);
}
static unsigned key_note(unsigned k) { return (unsigned)clampi(53 + (int)k + 12 * kb_oct[part], 12, 120); }

/* ===================================================================== */
/*                          Bluetooth (CONNECT page)                        */
/* ===================================================================== */
/* CONNECT is driven by the knobs (the keys below still work):
 *   K1 BLUETOOTH on/off, K2 MODE visible/search (search starts a scan),
 *   K3 DEVICE pick a found device (SELECT too), K4 LINK right = connect,
 *   left = disconnect, ALGO right = search again, left = forget pairings. */
static unsigned scan_wanted;
static uint32_t conn_knob_at[5];
static int conn_turn(unsigned i, int delta)
{
    /* One action per gesture: a fast turn gives several detents. */
    if (!delta || now_ms - conn_knob_at[i] < 400U) return 0;
    conn_knob_at[i] = now_ms;
    return delta > 0 ? 1 : -1;
}
static void ble_service(void)
{
    if (!scan_wanted) return;
    struct fm1_ble_status st = {0};
    fm1_ble_get_status(&st);
    if (st.role != FM1_BLE_CENTRAL || st.pending || st.state != FM1_BLE_IDLE) {
        if (now_ms - conn_knob_at[1] > 6000U) scan_wanted = 0;   /* gave up: ALGO retries */
        return;
    }
    scan_wanted = 0;
    if (!fm1_ble_scan()) { ble_cursor = 0; say("SEARCHING 15 S..."); }
}
static void conn_knobs(const int16_t *enc)
{
    unsigned flags = groove_settings_radio_flags(), role = groove_settings_role_value();
    struct fm1_ble_status st = {0};
    fm1_ble_get_status(&st);
    int t;
    if ((t = conn_turn(0, enc[E_K1])) != 0) {
        unsigned on = t > 0;
        if (on != !!(flags & GROOVE_RADIO_ON)) {
            if (groove_settings_radio(on ? flags | GROOVE_RADIO_ON : flags & ~GROOVE_RADIO_ON, role)) say("BLUETOOTH BUSY");
            else say(on ? "BLUETOOTH ON" : "BLUETOOTH OFF");
        }
    }
    if ((t = conn_turn(1, enc[E_K2])) != 0) {
        unsigned want = t > 0 ? FM1_BLE_CENTRAL : FM1_BLE_PERIPHERAL;
        if (want != role || !(flags & GROOVE_RADIO_ON)) {
            if (groove_settings_radio(flags | GROOVE_RADIO_ON, want)) say("BLUETOOTH BUSY");
            else { scan_wanted = want == FM1_BLE_CENTRAL; say(want == FM1_BLE_CENTRAL ? "SEARCH MODE" : "VISIBLE AS VM-W1"); }
        } else if (want == FM1_BLE_CENTRAL) scan_wanted = 1;
    }
    if (enc[E_K3]) ble_cursor = (unsigned)clampi((int)ble_cursor + enc[E_K3], 0, st.count ? (int)st.count - 1 : 0);
    if ((t = conn_turn(2, enc[E_K4])) != 0) {
        if (t > 0) {
            if (role != FM1_BLE_CENTRAL || !st.count) say("SEARCH FIRST (MODE KNOB)");
            else say(fm1_ble_connect(ble_cursor) ? "COULD NOT CONNECT" : "CONNECTING...");
        } else say(fm1_ble_disconnect() ? "BLUETOOTH BUSY" : "DISCONNECTED");
    }
    if ((t = conn_turn(3, enc[E_ALGO])) < 0) say(fm1_ble_forget_bonds() ? "BLUETOOTH BUSY" : "PAIRINGS CLEARED");
    else if (t) {
        if (role != FM1_BLE_CENTRAL) say("TURN MODE TO SEARCH");
        else { scan_wanted = 1; conn_knob_at[1] = now_ms; }
    }
}

/* ===================================================================== */
/*                                  input                                  */
/* ===================================================================== */
static void black_key(unsigned k, uint32_t buttons)
{
    int sel = (buttons & BTN(B_SEL)) != 0;
    if (sel) sel_used = 1;
    if (page == P_CONN) return;   /* CONNECT is driven by the knobs */
    if (FX_ON_BLACK(page)) {
        /* FX, PATTERNS and SONG: black key k plays FX slot k
         * (hold = momentary, SEL+key = latch). Banks live on ALGORITHM. */
        unsigned slot = k;
        fx_sel = slot;
        if (sel) { vd.fx[slot].latch ^= 1; touch(); say(vd.fx[slot].latch ? "FX LATCHED" : "FX RELEASED"); }
        return;
    }
    if (page == P_HOME) return;            /* VIBE: black keys are notes */
    if (k == BK_DOWN || k == BK_UP) { transpose_track((k == BK_UP ? 1 : -1) * (sel ? 12 : 1)); return; }
    if (k == BK_UNDO) { do_undo(); return; }
    if (k == BK_MUTATE) { push_undo(); vd_mutate(cur_pat()); touch(); say("MUTATED"); return; }
    if (k == BK_COPY) {
        if (sel) {
            if (!clip_valid) { say("CLIPBOARD EMPTY"); return; }
            push_undo(); *cur_pat() = clipboard; touch(); say("PASTED");
        } else { clipboard = *cur_pat(); clip_valid = 1; char m[20]; pat_label(cat(m, "COPIED "), vd_pref.bank, vd.cur); say(m); }
        return;
    }
    if (k >= VD_PARTS) return;
    unsigned bit = 1U << k;
    if (page == P_MIX || page == P_PERF) {
        if (sel) { vd.solo ^= (uint8_t)bit; say(vd.solo & bit ? "SOLO" : "SOLO OFF"); }
        else vd.mute ^= (uint8_t)bit;
        select_track(k); touch();
        return;
    }
    select_track(k);
    if (page == P_SOUNDS || page == P_SOUND) say2(vd_part_names[k], NULL);
    vd_preview(k, track_note[k]);
}
static void pat_key(unsigned i, uint32_t buttons)
{
    if (buttons & BTN(B_SEL)) {
        sel_used = 1;
        push_undo_of(i);
        unsigned len = vd.pat[i].len, sw = vd.pat[i].swing;
        vd_pattern_clear(&vd.pat[i]); vd.pat[i].len = (uint8_t)len; vd.pat[i].swing = (uint8_t)sw;
        touch(); say("PATTERN CLEARED");
        return;
    }
    if (pat_hold != 255 && pat_hold != i) {
        push_undo_of(i);
        vd.pat[i] = vd.pat[pat_hold];
        pat_hold_used = 1; touch();
        char m[24]; char *o = pat_label(cat(m, "COPY "), vd_pref.bank, pat_hold); pat_label(cat(o, " > "), vd_pref.bank, i); say(m);
        return;
    }
    pat_hold = i; pat_hold_used = 0;
}
static void song_key(unsigned i)
{
    if (song_cursor >= VD_SONG) song_cursor = VD_SONG - 1;
    if (song_cursor >= vd.song_len) { song_cursor = vd.song_len < VD_SONG ? vd.song_len : VD_SONG - 1; if (vd.song_len < VD_SONG) { vd.song[vd.song_len].reps = 1; ++vd.song_len; } }
    vd.song[song_cursor].pat = (uint8_t)i;
    if (!vd.song[song_cursor].reps) vd.song[song_cursor].reps = 1;
    if (song_cursor + 1 < VD_SONG) ++song_cursor;
    touch();
}
static void song_edit(int insert)
{
    if (insert > 0 && vd.song_len < VD_SONG) {
        unsigned c = song_cursor < vd.song_len ? song_cursor : vd.song_len - 1;
        for (unsigned e = vd.song_len; e > c + 1; --e) vd.song[e] = vd.song[e - 1];
        vd.song[c + 1] = vd.song[c]; ++vd.song_len; song_cursor = c + 1;
        say("STEP INSERTED");
    } else if (insert < 0 && vd.song_len > 1 && song_cursor < vd.song_len) {
        for (unsigned e = song_cursor; e + 1 < vd.song_len; ++e) vd.song[e] = vd.song[e + 1];
        --vd.song_len; if (song_cursor >= vd.song_len) song_cursor = vd.song_len - 1;
        say("STEP DELETED");
    }
    touch();
}
static void edit_knobs(const int16_t *enc, uint32_t buttons)
{
    int sel = (buttons & BTN(B_SEL)) != 0;
    vd_pattern *p = cur_pat();
    vd_kit *k = &vd.kit;
    int d[4];
    for (unsigned i = 0; i < 4; ++i) d[i] = enc[E_K1 + i];
    if (sel && (d[0] || d[1] || d[2] || d[3])) sel_used = 1;
    switch (page) {
    case P_HOME: case P_NOTES: case P_SOUNDS:
        if (page == P_NOTES && step_hold != 255 && (d[0] || d[1] || d[2])) { edit_step(view_page * 16U + step_hold, d); break; }
        if (!sel) {
            if (d[0]) { k->level[part] = (uint8_t)clampi(k->level[part] + accel(E_K1, d[0]) * 2, 0, 127); touch(); }
            if (d[1]) { k->tune[part] = (int8_t)clampi(k->tune[part] + d[1], -24, 24); touch(); }
            if (d[2]) { k->p[part][SY_CUTOFF] = (uint8_t)clampi(k->p[part][SY_CUTOFF] + accel(E_K3, d[2]) * 2, 0, 127); touch(); }
            if (d[3]) set_sound(part, k->preset[part] + d[3]);
        } else {
            if (d[0]) { p->swing = (uint8_t)clampi(p->swing + d[0], 50, 75); touch(); }
            if (d[1]) { p->len = (uint8_t)clampi(p->len + accel(E_K2, d[1]), 1, VD_STEPS); touch(); }
            if (d[2]) { vd.bpm10 = (uint16_t)clampi(vd.bpm10 + accel(E_K3, d[2]) * 10, 300, 3000); touch(); }
            if (d[3]) { k->pan[part] = (int8_t)clampi(k->pan[part] + accel(E_K4, d[3]) * 3, -63, 63); vd_pan_update(); touch(); }
        }
        break;
    case P_SOUND: case P_ENVP: case P_LFOP: {
        unsigned np, *cp, t0; const uint8_t *g = syn_group(&np, &cp, &t0);
        for (unsigned i = 0; i < 4; ++i) if (d[i]) {
            unsigned prm = g[*cp * 4U + i], mx = vd_syn_max(prm);
            int step = mx < 20 ? (d[i] > 0 ? 1 : -1) : sel ? d[i] : accel(E_K1 + i, d[i]) * 2;
            k->p[part][prm] = (uint8_t)clampi((int)k->p[part][prm] + step, (int)vd_syn_min(prm), (int)mx);
            touch();
        }
        break;
    }
    case P_MIX:
        if (d[0]) { k->level[part] = (uint8_t)clampi(k->level[part] + accel(E_K1, d[0]) * 2, 0, 127); touch(); }
        if (d[1]) { k->pan[part] = (int8_t)clampi(k->pan[part] + accel(E_K2, d[1]) * 3, -63, 63); vd_pan_update(); touch(); }
        if (d[2]) { k->tune[part] = (int8_t)clampi(k->tune[part] + d[2], -24, 24); touch(); }
        if (d[3]) { k->p[part][SY_CUTOFF] = (uint8_t)clampi(k->p[part][SY_CUTOFF] + accel(E_K4, d[3]) * 2, 0, 127); touch(); }
        break;
    case P_FX: {
        vd_slot *s = &vd.fx[fx_sel];
        if (fx_kpage == 0) {
            uint8_t *v[4] = {&s->a, &s->b, &s->c, &s->d};
            for (unsigned i = 0; i < 4; ++i) if (d[i]) { *v[i] = (uint8_t)clampi(*v[i] + (sel ? d[i] : accel(E_K1 + i, d[i]) * 2), 0, 127); touch(); }
        } else {
            if (d[0]) { s->wet = (uint8_t)clampi(s->wet + accel(E_K1, d[0]) * 2, 0, 127); touch(); }
            if (d[1]) { s->type = (uint8_t)((s->type + VD_FX_TYPES + (d[1] > 0 ? 1 : -1)) % VD_FX_TYPES); vd_fx_type_defaults(s); touch(); }
            if (d[2]) { s->latch = d[2] > 0; touch(); }
            if (d[3]) { vd_fx_type_defaults(s); s->wet = 127; touch(); say("FX RESET"); }
        }
        break;
    }
    case P_RAND:
        if (d[0]) {
            extern const uint8_t vd_style_tab[VD_STYLES][6];
            vd.gstyle = (uint8_t)((vd.gstyle + VD_STYLES + (d[0] > 0 ? 1 : -1)) % VD_STYLES);
            vd.scale = vd_style_tab[vd.gstyle][2]; touch();
        }
        if (d[1]) { vd.glen = (uint8_t)clampi(vd.glen + (d[1] > 0 ? 1 : -1), 0, 2); touch(); }
        if (d[2]) { vd.gdens = (uint8_t)clampi(vd.gdens + d[2] * 5, 0, 100); touch(); }
        if (d[3]) { vd.gvar = (uint8_t)clampi(vd.gvar + d[3] * 5, 0, 100); touch(); }
        break;
    case P_PAT:
        if (d[0]) { p->len = (uint8_t)clampi(p->len + accel(E_K1, d[0]), 1, VD_STEPS); touch(); }
        if (d[1]) { p->swing = (uint8_t)clampi(p->swing + d[1], 50, 75); touch(); }
        if (d[2]) { vd.bpm10 = (uint16_t)clampi(vd.bpm10 + accel(E_K3, d[2]) * 10, 300, 3000); touch(); }
        if (d[3]) { vd.bpm10 = (uint16_t)clampi(vd.bpm10 + d[3], 300, 3000); touch(); }
        break;
    case P_SONG: {
        unsigned c = song_cursor < vd.song_len ? song_cursor : vd.song_len - 1;
        if (d[0]) { vd.song[c].pat = (uint8_t)clampi(vd.song[c].pat + d[0], 0, VD_PATTERNS - 1); touch(); }
        if (d[1]) { vd.song[c].reps = (uint8_t)clampi(vd.song[c].reps + d[1], 1, 16); touch(); }
        if (d[2]) song_edit(d[2]);
        if (d[3]) { vd.song_loop ^= 1; touch(); }
        break;
    }
    case P_PERF:
        if (d[0]) { p->swing = (uint8_t)clampi(p->swing + d[0], 50, 75); touch(); }
        if (d[1]) { vd.bpm10 = (uint16_t)clampi(vd.bpm10 + accel(E_K2, d[1]) * 10, 300, 3000); touch(); }
        if (d[2]) { vd.synthvol = (uint8_t)clampi(vd.synthvol + accel(E_K3, d[2]) * 2, 0, 127); touch(); }
        if (d[3]) { int ks = vd_kit_style(); apply_kit((ks >= 0 ? ks : (int)kit_cursor) + (d[3] > 0 ? 1 : -1)); }
        break;
    default: break;
    }
    if (view_page >= pages_of(p)) view_page = pages_of(p) - 1;
}
enum { SET_BPM, SET_SYNC, SET_CLOCK, SET_THRU, SET_NOTES, SET_CH, SET_PORTS, SET_APC, SET_THEME, SET_VOL, SET_ROWS };
static void set_edit(int delta)
{
    if (!delta) return;
    int dir = delta > 0 ? 1 : -1;
    switch (set_row) {
    case SET_BPM: vd.bpm10 = (uint16_t)clampi(vd.bpm10 + accel(E_K1, delta) * 10, 300, 3000); touch(); break;
    case SET_SYNC: {
        static const char *const m[3] = {"INTERNAL CLOCK (MASTER)", "FOLLOW MIDI CLOCK", "AUTO: FOLLOW IF CLOCK ARRIVES"};
        vd_pref.sync = (uint8_t)((vd_pref.sync + 3 + dir) % 3); vd_play(0); touch_prefs(); say(m[vd_pref.sync]);
        break;
    }
    case SET_CLOCK: vd_pref.clock_out ^= 1; touch_prefs(); break;
    case SET_THRU: vd_pref.thru ^= 1; touch_prefs(); break;
    case SET_NOTES: vd_pref.notes_out ^= 1; touch_prefs(); break;
    case SET_CH: vd_pref.channel = (uint8_t)((vd_pref.channel + 17 + dir) % 17); touch_prefs(); break;
    case SET_PORTS: {
        static const uint8_t opts[3] = {0, 1U << FM1_MIDI_USB, 1U << FM1_MIDI_BLE};
        unsigned i = vd_pref.ports == opts[1] ? 1 : vd_pref.ports == opts[2] ? 2 : 0;
        vd_pref.ports = opts[(i + 3 + dir) % 3]; touch_prefs(); break;
    }
    case SET_APC: vd_pref.apc = (uint8_t)((vd_pref.apc + 3 + dir) % 3); touch_prefs(); break;
    case SET_THEME: vd_pref.theme = (uint8_t)((vd_pref.theme + 13 + dir) % 13); apply_theme(vd_pref.theme); touch_prefs(); break;
    case SET_VOL: vd.synthvol = (uint8_t)clampi(vd.synthvol + accel(E_K1, delta) * 2, 0, 127); touch(); break;
    }
}
static void open_page(unsigned p) { if (page != P_PERF) prev_page = page; page = p; }
static void generate(void)
{
    static const uint8_t lens[3] = {16, 32, 64};
    push_undo();
    vd_generate(cur_pat(), vd.gstyle, lens[vd.glen % 3], vd.gdens, vd.gvar);
    if (vd.gkit) {
        vd_style_kit(vd.gstyle); int ks = vd_kit_style(); kit_cursor = ks >= 0 ? (unsigned)ks : 0;
        if (!vd_following()) vd.bpm10 = (uint16_t)vd_style_bpm10(vd.gstyle);
    }
    view_page = 0; touch();
    say2("MUSIC: ", vd_style_name(vd.gstyle));
}
static void button_down(unsigned b, uint32_t buttons)
{
    int sel = (buttons & BTN(B_SEL)) != 0 && b != B_SEL;
    if (sel) sel_used = 1;
    if (boot_active) { boot_active = 0; return; }
    switch (b) {
    case B_PLAY:
        if (sel) { vd_play(0); vd_play(1); say("FROM STEP 1"); }
        else vd_play(!vd_playing());
        return;
    case B_REC:
        if (sel) { ui_tap(now_ms); return; }
        rec_on = !rec_on; vd_rec(rec_on ? 1 : 0);
        if (rec_on && page != P_HOME && page != P_NOTES) open_page(P_HOME);
        say(rec_on ? (vd_playing() ? "REC: PLAY THE KEYS" : "STEP REC: PLAY A KEY") : "REC OFF");
        return;
    case B_SAVE:
        if (sel) { if (!vd_prefs_save()) { prefs_dirty = 0; say("SETTINGS SAVED"); } return; }
        save_bank();
        return;
    case B_HOME: open_page(page == P_HOME ? P_NOTES : P_HOME); return;
    case B_ARP:
        if (page == P_RAND) {
            if (sel) { push_undo(); vd_mutate(cur_pat()); touch(); say("MUTATED"); } else generate();
            return;
        }
        open_page(P_RAND); return;
    case B_EDIT: open_page(P_SOUND); return;
    case B_ENV: open_page(page == P_ENVP ? P_MIX : P_ENVP); return;
    case B_LFO:
        if (page != P_LFOP) { open_page(P_LFOP); return; }
        open_page(P_SOUNDS); { int k = vd_kit_style(); if (k >= 0) kit_cursor = (unsigned)k; } return;
    case B_FX: open_page(P_FX); return;
    case B_SEQ:
        if (sel) {
            vd_pref.song_mode ^= 1; touch_prefs();
            if (vd_pref.song_mode) vd_song_restart(0);
            say(vd_pref.song_mode ? "SONG MODE ON" : "PATTERN MODE");
            return;
        }
        open_page(page == P_PAT ? P_SONG : P_PAT); return;
    case B_GLO: open_page(page == P_SET ? P_CONN : P_SET); return;
    case B_SEL: sel_used = 0; return;
    case OCT_DOWN: oct_down_used = 0; return;
    case OCT_UP: oct_up_used = 0; return;
    }
}
static void button_up(unsigned b, uint32_t buttons)
{
    vd_pattern *p = cur_pat();
    unsigned pages = pages_of(p);
    if (b == B_SEL && !sel_used) {           /* SEL tapped alone: PERFORM */
        if (page == P_PERF) page = prev_page; else open_page(P_PERF);
        return;
    }
    if (b == OCT_DOWN && !oct_down_used) {
        if (buttons & BTN(OCT_UP)) { view_page = 0; oct_up_used = 1; return; }
        if (page == P_FX) fx_kpage ^= 1U;
        else if (SYN_PAGE(page)) { unsigned np, *cp, t0; (void)syn_group(&np, &cp, &t0); *cp = (*cp + np - 1) % np; }
        else if (page == P_HOME) { kb_oct[part] = (int8_t)clampi(kb_oct[part] - 1, -4, 4); char m[16]; fmt_i(cat(m, "OCTAVE "), kb_oct[part]); say(m); }
        else view_page = view_page ? view_page - 1 : pages - 1;
    }
    if (b == OCT_UP && !oct_up_used) {
        if (buttons & BTN(OCT_DOWN)) { view_page = 0; oct_down_used = 1; return; }
        if (page == P_FX) fx_kpage ^= 1U;
        else if (SYN_PAGE(page)) { unsigned np, *cp, t0; (void)syn_group(&np, &cp, &t0); *cp = (*cp + 1) % np; }
        else if (page == P_HOME) { kb_oct[part] = (int8_t)clampi(kb_oct[part] + 1, -4, 4); char m[16]; fmt_i(cat(m, "OCTAVE "), kb_oct[part]); say(m); }
        else view_page = (view_page + 1) % pages;
    }
}
static void handle_input(const struct fm1_controls *c)
{
    uint32_t buttons = c->buttons, keys = c->keys & KEYMASK;
    uint32_t bdown = buttons & ~prev_buttons, bup = prev_buttons & ~buttons;
    uint32_t kdown = keys & ~prev_keys, kup = prev_keys & ~keys;
    for (unsigned b = 0; b < 14; ++b) if (bdown & BTN(b)) button_down(b, buttons);
    for (unsigned b = 0; b < 14; ++b) if (bup & BTN(b)) button_up(b, buttons);
    prev_buttons = buttons;
    if (kdown && boot_active) { boot_active = 0; kdown = 0; }
    int sel = (buttons & BTN(B_SEL)) != 0;
    /* Keyboard pages: all 27 keys play the selected track. */
    for (unsigned k = 0; k < 27; ++k) {
        uint32_t bit = 1U << k;
        if (kb_sounding[k] && ((kup & bit) || !KB_PAGE(page))) { vd_note(part, kb_sounding[k], 0, 0, 0); kb_sounding[k] = 0; }
        if (!KB_PAGE(page) || !(kdown & bit)) continue;
        unsigned note = key_note(k);
        if (rec_on && !vd_playing() && page == P_HOME) {
            /* step record: the note goes to the cursor, SEL+key = rest */
            vd_pattern *p = cur_pat();
            if (step_cursor >= p->len) step_cursor = 0;
            push_undo();
            if (sel) { sel_used = 1; p->note[part][step_cursor] = 0; p->flag[part][step_cursor] = 0; }
            else { p->note[part][step_cursor] = (uint8_t)note; p->flag[part][step_cursor] = VD_HIT; }
            step_cursor = step_cursor + 1 >= p->len ? 0 : step_cursor + 1;
            view_page = step_cursor / 16U;
            touch();
            if (sel) continue;
        }
        track_note[part] = (uint8_t)note;
        vd_note(part, note, 100, 1, rec_on && vd_playing() ? 1 : 0);
        kb_sounding[k] = (uint8_t)note;
        if (rec_on && vd_playing()) touch();
    }
    if (KB_PAGE(page)) {
        vd_fx_hold(apc_fx_mask);
    } else {
        panel_fx = 0;
        if (FX_ON_BLACK(page) && !sel)
            for (unsigned k = 0; k < VD_SLOTS; ++k) if (keys & (1U << black_keys[k])) panel_fx |= 1U << k;
        vd_fx_hold(panel_fx | apc_fx_mask);
        unsigned perf = 0;
        for (unsigned i = 0; i < 16; ++i) {
            unsigned bit = 1U << white_keys[i];
            if (page == P_PERF) {
                if (i < 8 && (keys & bit)) perf |= 1U << i;
                if (i >= 8 && (kdown & bit)) { vd_jump(i - 8); char m[20]; pat_label(cat(m, "JUMP "), vd_pref.bank, i - 8); say(m); }
                continue;
            }
            if (!(kdown & bit)) {
                if ((kup & bit) && page == P_NOTES && step_hold == i) {
                    if (!step_hold_used) {
                        int acc = (buttons & BTN(OCT_DOWN)) != 0, sld = (buttons & BTN(OCT_UP)) != 0;
                        if (acc) oct_down_used = 1;
                        if (sld) oct_up_used = 1;
                        cycle_step(part, view_page * 16U + i, acc, sld);
                    }
                    step_hold = 255;
                }
                if ((kup & bit) && page == P_PAT && pat_hold == i) {
                    if (!pat_hold_used) {
                        vd_queue(i);
                        char m[24]; pat_label(cat(m, vd_playing() ? "NEXT: " : "PATTERN "), vd_pref.bank, i); say(m);
                        touch();
                    }
                    pat_hold = 255;
                }
                continue;
            }
            if (page == P_FX) {           /* FX page: white keys change pattern */
                vd_queue(i); view_page = 0;
                char m[24]; pat_label(cat(m, vd_playing() ? "NEXT: " : "PATTERN "), vd_pref.bank, i); say(m);
                touch();
            } else if (page == P_PAT) pat_key(i, buttons);
            else if (page == P_SONG) song_key(i);
            else if (page == P_NOTES) { step_hold = i; step_hold_used = 0; }
        }
        perf_keys = perf;
        vd_perform(perf | apc_perf);
        for (unsigned k = 0; k < 11; ++k) if (kdown & (1U << black_keys[k])) black_key(k, buttons);
    }
    prev_keys = keys;

    const int16_t *enc = c->encoders;
    if (enc[E_SELECT]) {
        if (sel) sel_used = 1;
        switch (page) {
        case P_HOME: case P_MIX: select_track((unsigned)clampi((int)part + enc[E_SELECT], 0, VD_PARTS - 1)); break;
        case P_FX: fx_sel = (unsigned)clampi((int)fx_sel + enc[E_SELECT], 0, VD_SLOTS - 1); break;
        case P_SET: set_row = (unsigned)clampi((int)set_row + enc[E_SELECT], 0, SET_ROWS - 1); break;
        case P_CONN: ble_cursor = (unsigned)clampi((int)ble_cursor + enc[E_SELECT], 0, FM1_BLE_MAX_DEVICES - 1); break;
        case P_SONG: song_cursor = (unsigned)clampi((int)song_cursor + enc[E_SELECT], 0, (int)vd.song_len - 1); break;
        case P_RAND: vd.root = (uint8_t)((vd.root + 12 + (enc[E_SELECT] > 0 ? 1 : -1)) % 12U); touch(); break;
        default: select_track((unsigned)clampi((int)part + enc[E_SELECT], 0, VD_PARTS - 1)); vd_preview(part, track_note[part]);
        }
    }
    if (page == P_CONN) conn_knobs(enc);
    else if (enc[E_ALGO]) {
        if (sel) sel_used = 1;
        switch (page) {
        case P_SOUND: case P_ENVP: case P_LFOP:
            if (sel) { set_sound(part, vd.kit.preset[part]); say("SOUND RESET"); }
            else set_sound(part, vd.kit.preset[part] + enc[E_ALGO]);
            break;
        case P_MIX: vd.synthvol = (uint8_t)clampi(vd.synthvol + accel(E_ALGO, enc[E_ALGO]) * 2, 0, 127); touch(); break;
        case P_FX: { vd_slot *s = &vd.fx[fx_sel]; s->type = (uint8_t)((s->type + VD_FX_TYPES + (enc[E_ALGO] > 0 ? 1 : -1)) % VD_FX_TYPES); vd_fx_type_defaults(s); touch(); break; }
        case P_RAND:
            if (sel) { vd.gkit ^= 1; say(vd.gkit ? "STYLE SOUNDS + TEMPO: YES" : "KEEP MY SOUNDS"); }
            else { vd.scale = (uint8_t)((vd.scale + VD_NSCALE + (enc[E_ALGO] > 0 ? 1 : -1)) % VD_NSCALE); say2("SCALE ", vd_scale_names[vd.scale]); }
            touch(); break;
        case P_SET: set_edit(enc[E_ALGO]); break;
        case P_SONG: if (vd_pref.song_mode) { vd_song_restart(song_cursor); say("SONG FROM HERE"); } break;
        case P_PAT: bank_switch((unsigned)clampi((int)vd_pref.bank + (enc[E_ALGO] > 0 ? 1 : -1), 0, VD_BANKS - 1)); break;
        case P_SOUNDS:
            if (sel) { int k = vd_kit_style(); apply_kit((k >= 0 ? k : (int)kit_cursor) + (enc[E_ALGO] > 0 ? 1 : -1)); }
            else set_sound(part, vd.kit.preset[part] + (enc[E_ALGO] > 0 ? 1 : -1));
            break;
        default: set_sound(part, vd.kit.preset[part] + (enc[E_ALGO] > 0 ? 1 : -1));
        }
    }
    if (enc[E_PRESETS]) {
        if (page == P_SET) set_edit(enc[E_PRESETS]);
        else {
            unsigned base = vd_queued() != 255 ? vd_queued() : vd.cur;
            unsigned next = (unsigned)clampi((int)base + enc[E_PRESETS], 0, VD_PATTERNS - 1);
            vd_queue(next); view_page = 0;
            char m[24]; pat_label(cat(m, vd_playing() ? "NEXT: " : "PATTERN "), vd_pref.bank, next); say(m);
            touch();
        }
    }
    if (page == P_SET) set_edit(enc[E_K1]);
    else if (page != P_CONN) edit_knobs(enc, buttons);
}

/* ===================================================================== */
/*                     Akai APC mini (mk1 / mk2) over MIDI                  */
/* ===================================================================== */
/* The APC is a USB device: it reaches the FM-1 through a host that forwards
 * its MIDI (computer, phone, Retroid with VIBEMACHINE, USB MIDI host box).
 * Pads: kick on the bottom row. Scene buttons choose the mode. */
enum { APC_STEP, APC_PATTERN, APC_FX, APC_MUTE };
static unsigned apc_mode, apc_page, apc_shift;
static uint8_t apc_sent[64 + 16];
static void apc_press(unsigned note, unsigned on)
{
    unsigned mk2 = vd_pref.apc == 2;
    unsigned track0 = mk2 ? 100 : 64, scene0 = mk2 ? 112 : 82, shift = mk2 ? 122 : 98;
    if (note == shift) { apc_shift = on; return; }
    if (note >= scene0 && note < scene0 + 8) {
        if (!on) return;
        unsigned s = note - scene0;
        if (s < 4) { apc_mode = s; static const char *const m[4] = {"APC: STEPS", "APC: PATTERNS", "APC: FX", "APC: MUTE/PERFORM"}; say(m[s]); }
        else if (s == 5) { rec_on = !rec_on; vd_rec(rec_on ? 1 : 0); }
        else if (s == 6) vd_play(0);
        else if (s == 7) vd_play(!vd_playing());
        return;
    }
    if (note >= track0 && note < track0 + 8) {
        if (!on) return;
        unsigned t = note - track0;
        if (apc_mode == APC_STEP && !apc_shift) { if (t * 8U < cur_pat()->len) apc_page = t; }
        else { vd.mute ^= (uint8_t)(1U << t); touch(); }
        return;
    }
    if (note > 63) return;
    unsigned row = note / 8U, col = note % 8U;      /* row 0 = bottom */
    if (apc_mode == APC_FX) {
        unsigned slot = (7U - row) * 8U + col;
        if (slot >= VD_SLOTS) return;
        if (apc_shift) { if (on) { vd.fx[slot].latch ^= 1; touch(); } return; }
        apc_fx_mask = on ? apc_fx_mask | (1U << slot) : apc_fx_mask & ~(1U << slot);
        fx_sel = slot;
        return;
    }
    if (apc_mode == APC_MUTE) {
        if (row == 4) { apc_perf = on ? apc_perf | (1U << col) : apc_perf & ~(1U << col); return; }
        if (!on) return;
        if (row == 7) { vd.mute ^= (uint8_t)(1U << col); touch(); }
        else if (row == 6) { vd.solo ^= (uint8_t)(1U << col); touch(); }
        else if (row == 5) vd_jump(col);
        else if (row < 4 && col < VD_PARTS) vd_preview(col, track_note[col]);   /* rows 0-3: audition */
        return;
    }
    if (!on) return;
    if (apc_mode == APC_PATTERN) {
        if (row >= 6) { unsigned p = (7U - row) * 8U + col; if (apc_shift) vd_jump(p); else vd_queue(p); }
        else if (row == 5 && col < VD_BANKS) bank_switch(col);
        else if (row == 0 && col < VD_PARTS) vd_preview(col, track_note[col]);
        return;
    }
    /* steps: row = track (bass at the bottom), column = step of the page */
    if (row >= VD_PARTS) return;
    select_track(row);
    cycle_step(row, apc_page * 8U + col, (int)apc_shift, 0);
}
static void apc_poll(void)
{
    uint32_t m;
    unsigned n = 0;
    while (n++ < 32 && vd_apc_pop(&m)) {
        unsigned st = m & 0xf0U, d1 = (m >> 8) & 0x7fU, d2 = (m >> 16) & 0x7fU;
        if (st == 0xb0) {
            if (d1 >= 48 && d1 < 48 + VD_PARTS) { vd.kit.level[d1 - 48] = (uint8_t)d2; touch(); }
            else if (d1 == 56) { vd.synthvol = (uint8_t)d2; touch(); }
        } else apc_press(d1, st == 0x90 && d2);
    }
    if (!KB_PAGE(page)) vd_fx_hold(apc_fx_mask | panel_fx);
}
static void apc_send(unsigned status, unsigned note, unsigned vel)
{
    uint8_t msg[3] = {(uint8_t)status, (uint8_t)note, (uint8_t)vel};
    unsigned ports = vd_pref.ports ? vd_pref.ports : 6U;
    for (unsigned p = 1; p < 3; ++p) if ((ports >> p) & 1U && (fm1_midi_ready_ports() >> p) & 1U) (void)fm1_midi_send_port(p, msg, 3);
}
static void apc_leds(void)
{
    if (!vd_pref.apc) return;
    unsigned mk2 = vd_pref.apc == 2;
    /* colours: 0 off, 1 green, 2 red, 3 yellow, 4 pink, 5 cyan */
    static const uint8_t mk1c[6] = {0, 1, 3, 5, 3, 1}, mk2c[6] = {0, 21, 5, 13, 53, 37};
    uint8_t want[80];
    vd_pattern *p = cur_pat();
    unsigned step = vd_step(), playing = vd_playing();
    for (unsigned note = 0; note < 64; ++note) {
        unsigned row = note / 8U, col = note % 8U, c = 0;
        if (apc_mode == APC_STEP) {
            unsigned s = apc_page * 8U + col, on = row < VD_PARTS && s < p->len && p->note[row][s], v = on ? p->flag[row][s] : 0;
            c = !on ? 0 : v == VD_ACCENT ? 4 : v == VD_RATCHET ? 3 : v == VD_SLIDE ? 5 : 1;
            if (playing && s == step && row < VD_PARTS) c = on ? 2 : 3;
        } else if (apc_mode == APC_FX) {
            unsigned slot = (7U - row) * 8U + col;
            c = slot >= VD_SLOTS ? 0 : ((vd_fx_active() >> slot) & 1U) ? 4 : vd.fx[slot].latch ? 3 : 5;
        } else if (apc_mode == APC_MUTE) {
            c = row == 7 ? (((vd.mute >> col) & 1U) ? 2 : 1) : row == 6 ? (((vd.solo >> col) & 1U) ? 3 : 0)
              : row == 5 ? (col == vd.cur ? 4 : 1) : row == 4 ? (((apc_perf >> col) & 1U) ? 4 : 5) : (row < 4 ? 1 : 0);
        } else {
            if (row >= 6) { unsigned q = (7U - row) * 8U + col; c = q == vd.cur ? 1 : q == vd_queued() ? 3 : 5; }
            else if (row == 5 && col < VD_BANKS) c = col == vd_pref.bank ? 4 : 1;
            else if (row == 0) c = 1;
        }
        want[note] = mk2 ? mk2c[c] : mk1c[c];
    }
    for (unsigned t = 0; t < 8; ++t) {
        want[64 + t] = apc_mode == APC_STEP ? (t == apc_page ? 1 : (playing && step / 8U == t) ? 2 : 0) : ((vd.mute >> t) & 1U) ? 0 : 1;
        want[72 + t] = t < 4 ? t == apc_mode : t == 5 ? rec_on : t == 7 ? (unsigned)playing : 0;
    }
    unsigned sent = 0;
    for (unsigned i = 0; i < 80 && sent < 24; ++i) {
        if (apc_sent[i] == want[i] + 1U) continue;
        apc_sent[i] = (uint8_t)(want[i] + 1U);
        if (i < 64) apc_send(mk2 ? 0x96 : 0x90, i, want[i]);
        else if (i < 72) apc_send(0x90, (mk2 ? 100 : 64) + i - 64, want[i]);
        else apc_send(0x90, (mk2 ? 112 : 82) + i - 72, want[i]);
        ++sent;
    }
}

/* ===================================================================== */
/*                                   LEDs                                  */
/* ===================================================================== */
static void led(unsigned i, unsigned on)
{
    if (i >= 41 || led_state[i] == (on ? 1 : 0)) return;
    led_state[i] = (uint8_t)(on ? 1 : 0);
    fm1_led_set(i, (int)on);
}
static unsigned pattern_used(unsigned i)
{
    const vd_pattern *q = &vd.pat[i];
    for (unsigned pp = 0; pp < VD_PARTS; ++pp)
        for (unsigned s = 0; s < q->len; ++s) if (q->note[pp][s]) return 1;
    return 0;
}
/* Keyboard pages: scale notes lit, the root blinks, a held key goes dark. */
static unsigned key_led(unsigned k, unsigned slow)
{
    unsigned rel = (unsigned)(((int)key_note(k) - (int)vd.root) % 12 + 12) % 12, in = 0;
    const uint8_t *sc = vd_scales[vd.scale % VD_NSCALE];
    for (unsigned q = 1; q <= sc[0]; ++q) if (sc[q] == rel) in = 1;
    return kb_sounding[k] ? 0 : rel == 0 ? slow : in;
}
static void update_leds(void)
{
    unsigned blink = (now_ms / 120U) & 1U, slow = (now_ms / 300U) & 1U;
    int playing = vd_playing();
    vd_pattern *p = cur_pat();
    unsigned step = vd_step();
    for (unsigned b = 0; b < 14; ++b) if (b != page_button[page] && b != B_PLAY && b != B_REC && b != B_SAVE && b != OCT_DOWN && b != OCT_UP && b != B_SEL) led(b, 0);
    led(page_button[page], 1);
    led(B_PLAY, playing ? (vd_beat_phase() % 4U) < 2U : 0);
    led(B_REC, rec_on ? (playing ? slow : 1) : 0);
    if (page != P_PERF) led(B_SEL, (prev_buttons & BTN(B_SEL)) != 0);
    led(B_SAVE, dirty && slow);
    unsigned pages = pages_of(p);
    led(OCT_DOWN, view_page > 0);
    led(OCT_UP, view_page + 1 < pages);
    uint32_t fx = vd_fx_active();
    for (unsigned i = 0; i < 16; ++i) {
        unsigned on;
        if (KB_PAGE(page)) on = key_led(white_keys[i], slow);
        else if (page == P_PAT || page == P_SONG || page == P_FX) on = i == vd.cur ? (playing ? slow : 1) : i == vd_queued() ? blink : pattern_used(i);
        else if (page == P_PERF) on = i < 8 ? (perf_keys >> i) & 1U : i - 8 == vd.cur;
        else {
            unsigned s = view_page * 16U + i;
            on = s < p->len && p->note[part][s];
            if (playing && s == step && s < p->len) on = !on;
        }
        led(14U + white_keys[i], on);
    }
    unsigned flashes = vd_flash_mask();
    for (unsigned k = 0; k < VD_PARTS; ++k) if (flashes & (1U << k)) flash_until[k] = now_ms + 70U;
    for (unsigned k = 0; k < 11; ++k) {
        unsigned on = 0;
        if (KB_PAGE(page)) on = key_led(black_keys[k], slow);
        else if (k < VD_PARTS) {
            unsigned fl = (int32_t)(flash_until[k] - now_ms) > 0;
            if (page == P_MIX || page == P_PERF) {
                unsigned audible = !((vd.mute >> k) & 1U) && (!vd.solo || ((vd.solo >> k) & 1U));
                on = ((vd.solo >> k) & 1U) ? blink : audible ^ fl;
            } else if (FX_ON_BLACK(page)) on = ((fx >> k) & 1U) || vd.fx[k].latch || (page == P_FX && k == fx_sel && blink);
            else on = (k == part) ^ fl;
        } else if (page == P_CONN) { on = 0;
        } else if (FX_ON_BLACK(page)) on = ((fx >> k) & 1U) || vd.fx[k].latch || (page == P_FX && k == fx_sel && blink);
        else on = (prev_keys >> black_keys[k]) & 1U;
        led(14U + black_keys[k], on);
    }
}

/* ===================================================================== */
/*                                  drawing                                */
/* ===================================================================== */
static int8_t scope_pts[256];
static float meter_snap[VD_PARTS], level_snap;
static unsigned snap_step, snap_playing, snap_phase;
static uint32_t snap_fx;
static void snapshot(void)
{
    int8_t raw[512];
    vd_scope(raw, 512);
    unsigned start = 0;
    for (unsigned i = 1; i < 256; ++i) if (raw[i - 1] < 0 && raw[i] >= 0) { start = i; break; }
    for (unsigned i = 0; i < 256; ++i) scope_pts[i] = raw[start + i];
    for (unsigned p = 0; p < VD_PARTS; ++p) meter_snap[p] = vd_meter(p);
    snap_step = vd_step(); snap_playing = vd_playing(); snap_fx = vd_fx_active();
    snap_phase = vd_beat_phase(); level_snap = vd_level();
}
/* The VibeMachine acid smiley: bounces with the music, shades when recording. */
static void smiley(int cx, int cy, int r, uint16_t face, uint16_t ink, int shades)
{
    disc(cx, cy, r, face);
    int e = r / 3 > 1 ? r / 3 : 1, ey = cy - r / 3;
    if (shades) {
        fill(cx - r + 2, ey - e, 2 * r - 4, e + 1, ink);
        fill(cx - r + 1, ey - e - 1, 2 * r - 2, 1, ink);
        fill(cx - r / 2, ey - e + 1, 1, 1, WHITE);
    } else {
        disc(cx - r / 3 - 1, ey, e / 2 > 0 ? e / 2 : 1, ink);
        disc(cx + r / 3 + 1, ey, e / 2 > 0 ? e / 2 : 1, ink);
    }
    int w = r * 2 / 3 + 1;
    for (int a = -w; a <= w; ++a) {
        int y = cy + r / 4 + (w * w - a * a) * (r / 3 + 1) / (w * w + 1);
        fill(cx + a, y, 1, r > 8 ? 3 : 1, ink);
    }
}
static void battery_icon(int x, int y)
{
    unsigned usb = (fm1_midi_ready_ports() >> FM1_MIDI_USB) & 1U;
    /* Assumed Li-ion divider: about 512 empty (3.3 V) to 651 full (4.2 V).
     * The raw value is shown on CONNECT for calibration. */
    int pct = ((int)battery_adc - 512) * 100 / 139;
    pct = clampi(pct, 0, 100);
    uint16_t c = pct <= 15 && !usb ? 0xF800 : G;
    rframe(x, y, 18, 10, DIM);
    fill(x + 18, y + 3, 2, 4, DIM);
    fill(x + 2, y + 2, 14 * pct / 100 + (pct ? 1 : 0), 6, c);
    if (usb) { fill(x + 7, y + 1, 2, 4, A2); fill(x + 8, y + 4, 2, 4, A2); }
}
static void top_bar(void)
{
    if (!in_band(0, 20)) return;
    fill(0, 0, W, 19, PANEL);
    fill(0, 19, W, 1, LINE);
    int bob = snap_playing && (snap_phase % 4U) == 0 ? -1 : 0;
    int r = 7 + (level_snap > 0.7f ? 1 : 0);
    smiley(9, 9 + bob, r, rec_on ? A2 : G, BG, rec_on);
    char s[24];
    if (vd_pref.song_mode) { s[0] = 'S'; fmt_u(s + 1, vd_song_pos() + 1U, 2); }
    else pat_label(s, vd_pref.bank, vd.cur);
    text(20, 3, s, 2, G);
    int x = 58;
    if (vd_queued() != 255) {
        char q[8] = {2, 0}; pat_label(q + 1, vd_pref.bank, vd_queued());
        text(x, 11, q, 1, (now_ms / 200U) & 1U ? A2 : DIM);
    } else {
        int ks = vd_kit_style();
        char kn[10]; strncpy(kn, ks >= 0 ? vd_kit_name((unsigned)ks) : "MIXED", 9); kn[9] = 0;
        text(x, 11, kn, 1, ks >= 0 ? DIM : A2);
    }
    text(x, 2, page_names[page], 1, A2);
    /* MIDI sync, always visible */
    {
        static const char *const src[4] = {"DIN", "USB", "BLE", ""};
        unsigned cs = vd_clock_source(), fol = vd_following(), arm = vd_armed();
        const char *l1 = fol ? "SYNC" : arm ? "WAIT" : vd_pref.sync == 1 ? "EXT" : "INT";
        const char *l2 = fol ? src[cs & 3] : arm ? "CLOCK" : vd_pref.clock_out ? "MSTR" : "";
        uint16_t c = fol ? A2 : arm ? ((now_ms / 250U) & 1U ? A2 : DIM) : DIM;
        text(126, 2, l1, 1, c); text(126, 11, l2, 1, c);
        if (fol) rfill(152, 6, 5, 5, (snap_phase & 3U) == 0 ? A2 : LINE);
    }
    char b[12]; fmt_u(b, bpm10_now() / 10U, 1);
    text_r(193, 3, b, 2, vd_following() ? A2 : G);
    if (snap_playing) { char pl[2] = {2, 0}; text(198, 3, pl, 2, G); }
    else { char st[2] = {5, 0}; text(198, 3, st, 2, DIM); }
    battery_icon(217, 5);
}
static void knob_bar(const char *const label[4], const char *const value[4])
{
    if (!in_band(220, 20)) return;
    fill(0, 220, W, 20, PANEL);
    fill(0, 220, W, 1, LINE);
    for (int i = 0; i < 4; ++i) {
        int x = i * 60;
        if (i) fill(x, 222, 1, 17, LINE);
        text(x + 3, 223, label[i], 1, DIM);
        text(x + 3, 232, value[i], 1, G);
    }
}
/* A step of the selected track: note bar height follows the pitch. */
static void step_cell(int x, int y, int w, int h, unsigned note, unsigned flag, unsigned beat, unsigned muted, unsigned in_len)
{
    if (!in_len) { fill(x + w / 2 - 1, y + h / 2 - 1, 2, 2, LINE); return; }
    uint16_t on = muted ? LINE : G;
    if (!note) { rfill(x, y, w, h, beat ? KEYC : PANEL); return; }
    if (flag == VD_RATCHET) { rfill(x, y, w / 2 - 1, h, on); rfill(x + w / 2 + 1, y, w - w / 2 - 1, h, on); }
    else rfill(x, y, w, h, on);
    int py = y + h - 2 - (int)((note % 24U) * (unsigned)(h - 4) / 24U);
    fill(x + 1, py, w - 2, 2, muted ? BG : BG);
    if (flag == VD_ACCENT) fill(x + 2, y + 1, w - 4, 2, muted ? BG : A2);
    if (flag == VD_SLIDE) fill(x + w - 1, y + h / 2 - 1, 3, 3, A2);
}
static void draw_grid(int top, int row_h, int label_w)
{
    vd_pattern *p = cur_pat();
    int cw = (W - label_w - 2) / 16, x0 = label_w + 1;
    if (snap_playing && snap_step / 16U == view_page) fill(x0 + (int)(snap_step % 16U) * cw - 1, top - 1, cw + 1, row_h * VD_PARTS + 1, SEL);
    for (unsigned r = 0; r < VD_PARTS; ++r) {
        int y = top + (int)r * row_h;
        if (!in_band(y, row_h)) continue;
        unsigned muted = ((vd.mute >> r) & 1U) || (vd.solo && !((vd.solo >> r) & 1U));
        if (r == part) fill(0, y, label_w - 1, row_h - 1, SEL);
        text(2, y + (row_h - 8) / 2, vd_part_names[r], 1, muted ? LINE : r == part ? G : DIM);
        float m = meter_snap[r] * 3.0f; if (m > 1) m = 1;
        fill(2, y + row_h - 3, (int)((float)(label_w - 6) * m), 1, A2);
        for (unsigned i = 0; i < 16; ++i) {
            unsigned s = view_page * 16U + i;
            step_cell(x0 + (int)i * cw, y + 1, cw - 2, row_h - 3, s < VD_STEPS ? p->note[r][s] : 0, s < VD_STEPS ? p->flag[r][s] : 0,
                      i % 4 == 0, muted, s < p->len);
        }
    }
}
static void page_dots(int rx, int y, unsigned n, unsigned cur, unsigned play_page)
{
    for (unsigned i = 0; i < n; ++i) {
        int x = rx - (int)(n - i) * 12;
        if (i == cur) rfill(x, y, 10, 6, G);
        else rframe(x, y, 10, 6, i == play_page ? A2 : LINE);
    }
}
static void part_knobs(void)
{
    vd_kit *k = &vd.kit;
    vd_pattern *p = cur_pat();
    char v[4][16]; char *o;
    if (prev_buttons & BTN(B_SEL)) {
        o = fmt_u(v[0], p->swing, 1); cat(o, "%"); fmt_u(v[1], p->len, 1); fmt_u(v[2], vd.bpm10 / 10U, 1); fmt_i(v[3], k->pan[part]);
        static const char *const lab[4] = {"SWING", "LENGTH", "BPM", "PAN"};
        const char *val[4] = {v[0], v[1], v[2], v[3]};
        knob_bar(lab, val);
        return;
    }
    if (page == P_NOTES && step_hold != 255) {
        unsigned s = view_page * 16U + step_hold;
        static const char *const fl[4] = {"NOTE", "ACCENT", "SLIDE", "ROLL"};
        vd_note_name(p->note[part][s], v[0]); cat(v[1], "+/-12");
        static const char *const lab[4] = {"NOTE", "OCTAVE", "TYPE", ""};
        const char *val[4] = {v[0], v[1], p->note[part][s] ? fl[p->flag[part][s] & 3U] : "--", ""};
        knob_bar(lab, val);
        return;
    }
    char ct[16];
    fmt_u(v[0], k->level[part], 1); o = fmt_i(v[1], k->tune[part]); cat(o, " ST");
    vd_syn_text(SY_CUTOFF, k->p[part][SY_CUTOFF], ct);
    strncpy(v[3], vd_sound_name(part, k->preset[part]), 9); v[3][9] = 0;
    static const char *const lab[4] = {"LEVEL", "TRANSPOSE", "CUTOFF", "SOUND"};
    const char *val[4] = {v[0], v[1], ct, v[3]};
    knob_bar(lab, val);
}
/* Track header: name, its sound and family colour. */
static const uint32_t fam_col[6] = {0xFF2BD6, 0x39FF14, 0x00F0FF, 0xFFB000, 0xB48CFF, 0xFF5555};
static void sound_chip(int x, int y, int w, unsigned t, uint16_t bg, uint16_t fg)
{
    unsigned pr = vd.kit.preset[t];
    rfill(x, y, w, 15, bg);
    fill(x + 2, y + 2, 3, 11, rgb(fam_col[vd_sound_family(pr) % 6]));
    char s[32]; char *o = cat(s, "\x01 "); o = cat(o, vd_sound_name(t, pr)); cat(o, " \x02");
    text_c(x + w / 2 + 2, y + 4, s, 1, fg);
}
static void draw_notes(void)
{
    draw_grid(22, 28, 40);
    vd_pattern *p = cur_pat();
    int y = 114;
    /* the selected track in detail: note names */
    for (unsigned i = 0; i < 16; ++i) {
        unsigned s = view_page * 16U + i, n = s < VD_STEPS ? p->note[part][s] : 0;
        int x = 2 + (int)i * 15;
        if (!in_band(y, 30)) break;
        unsigned held = i == step_hold, playing = snap_playing && s == snap_step;
        if (s >= p->len) { fill(x + 6, y + 13, 2, 2, LINE); continue; }
        rfill(x, y, 14, 28, held ? WHITE : playing ? SEL : n ? PANEL : BG);
        if (!n) { fill(x + 6, y + 13, 2, 2, i % 4 == 0 ? DIM : LINE); continue; }
        char nm[6]; vd_note_name(n, nm);
        char l1[3] = {nm[0], nm[1] == '#' ? '#' : 0, 0};
        const char *oc = nm[1] == '#' ? nm + 2 : nm + 1;
        uint16_t c = held ? BG : p->flag[part][s] == VD_ACCENT ? A2 : G;
        text_c(x + 7, y + 4, l1, 1, c);
        text_c(x + 7, y + 15, oc, 1, held ? BG : DIM);
        unsigned f = p->flag[part][s];
        if (f == VD_SLIDE) fill(x + 11, y + 24, 5, 2, A2);
        if (f == VD_RATCHET) { fill(x + 3, y + 24, 3, 2, G); fill(x + 8, y + 24, 3, 2, G); }
    }
    y = 148;
    text(3, y + 2, vd_part_names[part], 2, G);
    page_dots(237, y + 6, pages_of(p), view_page, snap_playing ? snap_step / 16U : 99);
    sound_chip(2, y + 20, 236, part, G, BG);
    if (rec_on) text_r(237, y + 42, snap_playing ? "\x04 RECORDING" : "\x04 STEP REC", 1, (now_ms / 300U) & 1U ? A2 : G);
    else text(3, y + 42, "HOLD STEP+K1-K3: NOTE  OCT-/+: ACC/SLIDE", 1, LINE);
    part_knobs();
}
/* VIBE: oscilloscope, track meters and the keyboard. */
static void draw_home(void)
{
    const int top = 22, h = 90, mid = top + h / 2;
    if (in_band(top, h)) {
        for (int gx = 0; gx < W; gx += 30) fill(gx, top, 1, h, GRID);
        for (int gy = top; gy < top + h; gy += 30) fill(0, gy, W, 1, GRID);
        fill(0, mid, W, 1, LINE);
        for (int pass = 0; pass < 2; ++pass) {
            int prev = mid - scope_pts[0] * (h / 2 - 4) / 127;
            for (int x = 1; x < W; ++x) {
                int y = mid - scope_pts[x] * (h / 2 - 4) / 127;
                int y0 = prev < y ? prev : y, y1 = prev < y ? y : prev;
                if (pass) fill(x - 1, y0, 2, y1 - y0 + 2, G);
                else fill(x - 2, y0 - 2, 5, y1 - y0 + 5, SEL);
                prev = y;
            }
        }
    }
    for (unsigned r = 0; r < VD_PARTS; ++r) {
        int x = 2 + (int)r * 80, y = 116;
        if (!in_band(y, 20)) break;
        float m = meter_snap[r] * 4.0f; if (m > 1) m = 1;
        unsigned muted = ((vd.mute >> r) & 1U) || (vd.solo && !((vd.solo >> r) & 1U));
        uint16_t c = muted ? PANEL : m > 0.5f ? G : m > 0.08f ? LINE : PANEL;
        rfill(x, y, 76, 20, c);
        if (r == part) rframe(x, y, 76, 20, WHITE);
        text_c(x + 38, y + 7, vd_part_names[r], 1, c == G ? BG : muted ? LINE : DIM);
    }
    /* keyboard: 16 white keys, black keys on top */
    int ky = 142;
    if (in_band(ky, 44)) {
        for (unsigned i = 0; i < 16; ++i) {
            unsigned k = white_keys[i];
            rfill((int)i * 15, ky, 14, 42, kb_sounding[k] ? G : WHITE == BG ? PANEL : DIM);
            if (((int)key_note(k) - (int)vd.root) % 12 == 0) fill((int)i * 15 + 5, ky + 34, 4, 4, A2);
        }
        static const uint8_t after[11] = {0, 1, 2, 4, 5, 7, 8, 9, 11, 12, 14};
        for (unsigned j = 0; j < 11; ++j) {
            unsigned k = black_keys[j];
            rfill(((int)after[j] + 1) * 15 - 5, ky, 10, 24, kb_sounding[k] ? A2 : BG);
        }
    }
    char t[40]; char *o = cat(t, vd_part_names[part]); o = cat(o, " \x03 "); o = cat(o, vd_sound_name(part, vd.kit.preset[part]));
    o = cat(o, "  OCT "); fmt_i(o, kb_oct[part]);
    text(4, 190, t, 1, G);
    if (rec_on && !snap_playing) {
        char c[40]; o = fmt_u(cat(c, "STEP REC: STEP "), step_cursor + 1U, 1); cat(o, "  SEL+KEY: REST");
        text(4, 203, c, 1, (now_ms / 300U) & 1U ? A2 : G);
    } else text(4, 203, "KEYS PLAY  SELECT: TRACK  HOME: NOTES", 1, LINE);
    part_knobs();
}
/* Line between two points (graphs on the ENV and LFO pages). */
static void line(int x0, int y0, int x1, int y1, uint16_t c)
{
    int dx = x1 - x0, dy = y1 - y0, n = (dx < 0 ? -dx : dx) > (dy < 0 ? -dy : dy) ? (dx < 0 ? -dx : dx) : (dy < 0 ? -dy : dy);
    if (!n) n = 1;
    for (int i = 0; i <= n; ++i) fill(x0 + dx * i / n, y0 + dy * i / n, 2, 2, c);
}
/* Envelope drawing: attack ramp, exponential decay to the sustain level, a
 * held stretch, then the release. Segment widths follow the knobs. */
static void env_graph(int x, int y, int w, int h, unsigned atk, unsigned dec, unsigned sus, unsigned rel, int sustained, uint16_t c)
{
    if (!in_band(y - 2, h + 4)) return;
    rframe(x, y - 2, w, h + 4, LINE);
    int wa = 6 + (int)atk * 50 / 127, wd = 6 + (int)dec * 50 / 127, ws = sustained ? 40 : 10, wr = 6 + (int)rel * 50 / 127;
    int tot = wa + wd + ws + wr, sc = (w - 8) * 256 / tot;
    int bx = x + 4, by = y + h - 1, top = y + 2, sy = by - (int)sus * (by - top) / 127;
    int px = bx, py = by;
    int ax = bx + wa * sc / 256; line(px, py, ax, top, c); px = ax; py = top;
    for (int k = 1; k <= 8; ++k) {   /* exponential decay */
        int xx = ax + wd * sc / 256 * k / 8;
        int yy = sy + (top - sy) * (8 - k) * (8 - k) / 64;
        line(px, py, xx, yy, c); px = xx; py = yy;
    }
    int hx = px + ws * sc / 256; line(px, py, hx, py, c); px = hx;
    for (int k = 1; k <= 8; ++k) {
        int xx = hx + wr * sc / 256 * k / 8;
        int yy = by + (sy - by) * (8 - k) * (8 - k) / 64;
        line(px, py, xx, yy, c); px = xx; py = yy;
    }
}
/* One period of the LFO with its fade-in and a moving phase dot. */
static void lfo_graph(int x, int y, int w, int h, const uint8_t *p, uint16_t c)
{
    if (!in_band(y - 2, h + 4)) return;
    rframe(x, y - 2, w, h + 4, LINE);
    fill(x + 2, y + h / 2, w - 4, 1, GRID);
    unsigned shape = p[SY_LFO_SHAPE], fade = p[SY_LFO_FADE];
    int prev = 0;
    uint32_t seed = 12345U;
    float held = 0;
    for (int i = 0; i <= w - 8; ++i) {
        float ph = (float)(i % ((w - 8) / 2 + 1)) / (float)((w - 8) / 2 + 1), v;   /* two cycles */
        switch (shape) {
        case 1: v = ph < 0.5f ? 4 * ph - 1 : 3 - 4 * ph; break;
        case 2: v = 1 - 2 * ph; break;
        case 3: v = ph < 0.5f ? 1.0f : -1.0f; break;
        case 4: if (i % ((w - 8) / 8) == 0) { seed = seed * 1664525U + 1013904223U; held = (float)(int)(seed >> 8 & 255U) / 127.5f - 1.0f; } v = held; break;
        case 5: v = 2 * ph - 1; break;
        default: { float z = 2 * ph - 1, az = z < 0 ? -z : z, yv = 4 * z * (1 - az); v = -(0.225f * (yv * (yv < 0 ? -yv : yv) - yv) + yv); }
        }
        if (fade) { float f = (float)i / ((float)(w - 8) * (0.15f + 0.85f * (float)fade / 127.0f)); if (f < 1) v *= f; }
        int yy = y + h / 2 - (int)(v * (float)(h / 2 - 3));
        if (i) line(x + 3 + i, prev, x + 4 + i, yy, c);
        prev = yy;
    }
    /* phase dot: synced rates follow the beat, free rates the clock */
    unsigned r = p[SY_LFO_RATE];
    static const uint8_t sync16[10] = {32, 16, 8, 4, 3, 2, 1, 1, 1, 1};
    float ph = r < 80 ? (float)(snap_phase % sync16[r / 8U]) / (float)sync16[r / 8U]
                      : (float)(now_ms % 1000U) / 1000.0f;
    fill(x + 3 + (int)(ph * (float)((w - 8) / 2)), y + 1, 2, h - 2, A2);
}
static void draw_synth(void)
{
    vd_kit *k = &vd.kit;
    unsigned np, *cp, t0; const uint8_t *g = syn_group(&np, &cp, &t0);
    unsigned pg = *cp % np;
    const uint8_t *p = k->p[part];
    text(3, 23, vd_part_names[part], 2, G);
    char t[28]; char *o = fmt_u(t, pg + 1U, 1); o = cat(o, "/"); o = fmt_u(o, np, 1); o = cat(o, " "); cat(o, syn_titles[t0 + pg]);
    text_r(237, 27, t, 1, A2);
    sound_chip(2, 40, 236, part, PANEL, G);
    int py = 62;
    if (page == P_ENVP) {
        if (pg == 0) env_graph(4, 60, 232, 50, p[SY_ATK], p[SY_DEC], p[SY_SUS], p[SY_REL], 1, G);
        else if (pg == 1) env_graph(4, 60, 232, 50, p[SY_FATK], p[SY_FDEC], p[SY_FENV_SUS], p[SY_FDEC], 1, A2);
        else env_graph(4, 60, 232, 50, 0, p[SY_PITCH_DEC], 0, 0, 0, A2);
        py = 118;
    } else if (page == P_LFOP) {
        lfo_graph(4, 60, 232, 50, p, A2);
        py = 118;
    }
    /* four parameters: rows (SOUND) or a 2 x 2 grid under the graph */
    for (unsigned i = 0; i < 4; ++i) {
        unsigned prm = g[pg * 4U + i];
        int x = 4, y = py + (int)i * 30, w = 232;
        if (page != P_SOUND) { x = 4 + (int)(i % 2U) * 118; y = py + (int)(i / 2U) * 24; w = 114; }
        if (!in_band(y, 22)) continue;
        unsigned v = p[prm], mn = vd_syn_min(prm), mx = vd_syn_max(prm);
        char val[16]; vd_syn_text(prm, v, val);
        char nm[20]; o = nm;
        if (page == P_SOUND) { o = fmt_u(cat(nm, "K"), i + 1U, 1); o = cat(o, " "); }
        cat(o, vd_syn_names[prm]);
        text(x, y, nm, 1, DIM);
        text_r(x + w, y, val, 1, G);
        bar(x, y + 9, w, page == P_SOUND ? 10 : 7, (int)((v - mn) * 1000U / (mx - mn ? mx - mn : 1)), page == P_SOUND ? G : A2);
    }
    if (page == P_SOUND) {
        for (unsigned q = 0; q < 20; ++q) {
            int x = 6 + (int)(q % 10) * 23, y = 186 + (int)(q / 10) * 8;
            unsigned prm = g[q], mx = vd_syn_max(prm), v = p[prm];
            fill(x, y, (int)(v * 20U / (mx ? mx : 1)) + 1, 5, q / 4 == pg ? G : LINE);
        }
    } else text(4, 168, page == P_ENVP ? "ENV AGAIN: MIXER   EDIT: OSC/FILTER" : "LFO AGAIN: SOUNDS   EDIT: OSC/FILTER", 1, LINE);
    static const char *const lab[4] = {"KEYS", "ALGORITHM", "SELECT", "OCT-/+"};
    static const char *const val[4] = {"PLAY", "SOUND", "TRACK", "PAGE"};
    knob_bar(lab, val);
}
static void draw_mix(void)
{
    vd_kit *k = &vd.kit;
    for (unsigned r = 0; r < VD_PARTS; ++r) {
        int x = 18 + (int)r * 78, top = 26, h = 118;
        unsigned muted = (vd.mute >> r) & 1U, solo = (vd.solo >> r) & 1U;
        if (r == part) rfill(x - 12, top - 3, 54, 186, SEL);
        rframe(x, top, 30, h, LINE);
        int lv = (int)k->level[r] * (h - 2) / 127;
        fill(x + 1, top + h - 1 - lv, 13, lv, muted ? LINE : G);
        float m = meter_snap[r] * 2.5f; if (m > 1) m = 1;
        int mh = (int)(m * (float)(h - 2));
        fill(x + 16, top + h - 1 - mh, 13, mh, m > 0.9f ? A2 : DIM);
        fill(x, top + h + 4, 30, 1, LINE);
        fill(x + 14 + k->pan[r] * 14 / 63, top + h + 2, 3, 5, G);
        text_c(x + 15, top + h + 11, vd_part_names[r], 1, r == part ? G : DIM);
        if (muted) { rfill(x + 5, top + h + 22, 20, 11, G); text_c(x + 15, top + h + 24, "M", 1, BG); }
        else { rframe(x + 5, top + h + 22, 20, 11, LINE); text_c(x + 15, top + h + 24, "M", 1, LINE); }
        if (solo) { rfill(x + 5, top + h + 36, 20, 11, A2); text_c(x + 15, top + h + 38, "S", 1, BG); }
        else { rframe(x + 5, top + h + 36, 20, 11, LINE); text_c(x + 15, top + h + 38, "S", 1, LINE); }
    }
    char t[32]; fmt_u(cat(t, "SYNTH VOLUME "), vd.synthvol, 1);
    text(4, 210, t, 1, DIM);
    char v[4][16]; char *o;
    fmt_u(v[0], k->level[part], 1); fmt_i(v[1], k->pan[part]); o = fmt_i(v[2], k->tune[part]); cat(o, " ST");
    vd_syn_text(SY_CUTOFF, k->p[part][SY_CUTOFF], v[3]);
    static const char *const lab[4] = {"LEVEL", "PAN", "TRANSPOSE", "CUTOFF"};
    const char *val[4] = {v[0], v[1], v[2], v[3]};
    knob_bar(lab, val);
}
/* SOUNDS: what plays on each track. SELECT track, ALGORITHM sound. */
static void draw_sounds(void)
{
    static const char *const fam[6] = {"BASS", "LEAD", "PAD", "PLUCK", "CHIP", "FX"};
    for (unsigned t = 0; t < VD_PARTS; ++t) {
        int y = 26 + (int)t * 36;
        if (!in_band(y, 19)) continue;
        unsigned sel = t == part, pr = vd.kit.preset[t];
        float m = meter_snap[t] * 4.0f; if (m > 1) m = 1;
        rfill(2, y, 236, 19, sel ? SEL : PANEL);
        if (sel) rframe(2, y, 236, 19, WHITE);
        text(6, y + 6, vd_part_names[t], 1, sel ? G : DIM);
        fill(40, y + 3, 3, 13, rgb(fam_col[vd_sound_family(pr) % 6]));
        char s[24]; char *o = fmt_u(s, pr + 1U, 2); o = cat(o, " "); cat(o, vd_sound_name(t, pr));
        text(48, y + 6, s, 1, sel ? G : WHITE);
        text_r(204, y + 6, fam[vd_sound_family(pr) % 6], 1, LINE);
        fill(212, y + 15 - (int)(m * 11.0f), 22, (int)(m * 11.0f) + 1, A2);
    }
    int ks = vd_kit_style();
    char s[40]; char *o = cat(s, "SET: "); cat(o, ks >= 0 ? vd_kit_name((unsigned)ks) : "CUSTOM");
    text(4, 154, s, 1, A2);
    text(4, 168, "SELECT: TRACK   ALGORITHM: SOUND", 1, G);
    text(4, 180, "SEL+ALGO: LOAD A SET  KEYS: PLAY", 1, DIM);
    text(4, 192, "EDIT: SHAPE THE SOUND", 1, LINE);
    part_knobs();
}
/* FX: one tile per black key. */
static void fx_tile(unsigned k, int x, int y, int w, int h)
{
    const vd_slot *sl = &vd.fx[k];
    uint16_t col = vd_fx_colors[sl->type % VD_FX_TYPES];
    unsigned on = ((snap_fx >> k) & 1U) != 0;
    rfill(x, y, w, h, on ? col : sl->latch ? SEL : PANEL);
    if (k == fx_sel) rframe(x, y, w, h, WHITE);
    else if (!on) fill(x + 1, y + h - 3, w - 2, 2, col);
    if (sl->latch) fill(x + w / 2 - 1, y + 2, 3, 3, on ? BG : A2);
    text_c(x + w / 2, y + h / 2 - 3, vd_fx_short[sl->type % VD_FX_TYPES], 1, on ? BG : DIM);
}
static void draw_fx(void)
{
    const vd_slot *sl = &vd.fx[fx_sel];
    unsigned ty = sl->type % VD_FX_TYPES;
    uint16_t col = vd_fx_colors[ty];
    text(4, 24, key_names[black_keys[fx_sel % VD_SLOTS]], 1, DIM);
    text(28, 22, vd_fx_names[ty], 2, col);
    if (sl->latch) text_r(236, 24, "LATCHED", 1, A2);
    const uint8_t pv[4] = {sl->a, sl->b, sl->c, sl->d};
    char val[4][16];
    for (unsigned k = 0; k < 4; ++k) {
        vd_fx_text(ty, k, pv[k], val[k]);
        int x = 4 + (int)(k % 2U) * 118, y = 40 + (int)(k / 2U) * 20;
        if (!in_band(y, 18)) continue;
        uint16_t lc = fx_kpage == 0 ? DIM : LINE;
        char nm[16]; char *o = fmt_u(cat(nm, "K"), k + 1U, 1); o = cat(o, " "); cat(o, vd_fx_pnames[ty][k]);
        text(x, y, nm, 1, lc);
        text_r(x + 112, y, val[k], 1, fx_kpage == 0 ? G : DIM);
        bar(x, y + 9, 112, 6, pv[k] * 1000 / 127, col);
    }
    char w[8]; fmt_u(w, sl->wet * 100U / 127U, 1); cat(w + strlen(w), "%");
    text(4, 82, "WET", 1, fx_kpage ? G : DIM); text_r(236, 82, w, 1, G); bar(26, 83, 160, 5, sl->wet * 1000 / 127, DIM);
    /* keyboard: black keys above the white ones */
    /* black keys: the 11 effects, at their keyboard positions */
    static const uint8_t after[11] = {0, 1, 2, 4, 5, 7, 8, 9, 11, 12, 14};
    for (unsigned j = 0; j < VD_SLOTS; ++j) fx_tile(j, ((int)after[j] + 1) * 15 - 8, 100, 15, 30);
    /* white keys: patterns */
    for (unsigned i = 0; i < 16; ++i) {
        int x = (int)i * 15, y = 134;
        unsigned cur = i == vd.cur, que = i == vd_queued();
        rfill(x + 1, y, 13, 36, cur ? G : PANEL);
        if (que) rframe(x + 1, y, 13, 36, (now_ms / 200U) & 1U ? A2 : WHITE);
        char n[3]; fmt_u(n, i + 1U, 1);
        text_c(x + 8, y + 14, n, 1, cur ? BG : pattern_used(i) ? G : LINE);
    }
    text(4, 180, "BLACK: FX  SEL+BLACK: LATCH  ALGO: TYPE", 1, DIM);
    text(4, 192, "WHITE: PATTERN  OCT-/+: WET, TYPE", 1, LINE);
    text(4, 204, "MIDI CC1/74/71/72: PARAMS A-D", 1, LINE);
    if (fx_kpage == 0) {
        const char *lab[4] = {vd_fx_pnames[ty][0], vd_fx_pnames[ty][1], vd_fx_pnames[ty][2], vd_fx_pnames[ty][3]};
        const char *v4[4] = {val[0], val[1], val[2], val[3]};
        knob_bar(lab, v4);
    } else {
        char wv[8]; fmt_u(wv, sl->wet, 1);
        static const char *const lab[4] = {"WET", "TYPE", "LATCH", "RESET"};
        const char *v4[4] = {wv, vd_fx_short[ty], sl->latch ? "ON" : "OFF", "TURN"};
        knob_bar(lab, v4);
    }
}
static void draw_rand(void)
{
    static const uint8_t lens[3] = {16, 32, 64};
    rfill(4, 24, 232, 26, G);
    char s[32]; char *o = cat(s, "\x01 "); o = cat(o, vd_style_name(vd.gstyle)); cat(o, " \x02");
    text_c(120, 30, s, 2, BG);
    char t[40];
    o = cat(t, "KEY "); { static const char nm[12][3] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"}; o = cat(o, nm[vd.root % 12U]); }
    o = cat(o, " "); o = cat(o, vd_scale_names[vd.scale % VD_NSCALE]); o = cat(o, "  SOUNDS: "); cat(o, vd.gkit ? "STYLE" : "MINE");
    text(4, 56, t, 1, DIM);
    text(4, 68, "DENSITY", 1, DIM); bar(64, 67, 140, 9, vd.gdens * 10, G);
    o = fmt_u(t, vd.gdens, 1); cat(o, "%"); text_r(237, 68, t, 1, G);
    text(4, 82, "VARIATION", 1, DIM); bar(64, 81, 140, 9, vd.gvar * 10, A2);
    o = fmt_u(t, vd.gvar, 1); cat(o, "%"); text_r(237, 82, t, 1, G);
    vd_pattern *p = cur_pat();
    for (unsigned r = 0; r < VD_PARTS; ++r) {
        int y = 100 + (int)r * 22;
        if (!in_band(y, 11)) continue;
        text(2, y + 2, vd_part_short[r], 1, DIM);
        for (unsigned i = 0; i < 16; ++i) {
            unsigned s = view_page * 16U + i, n = p->note[r][s];
            int x = 18 + (int)i * 14;
            if (n) { int py = (int)(n % 12U) * 8 / 12; rfill(x, y, 12, 11, p->flag[r][s] == VD_ACCENT ? A2 : G); fill(x + 2, y + 8 - py, 8, 2, BG); }
            else fill(x + 5, y + 4, 2, 2, LINE);
        }
    }
    text(4, 182, "ARP: GENERATE   SEL+ARP: MUTATE", 1, G);
    text(4, 194, "SELECT:KEY ALGO:SCALE SEL+ALGO:SOUNDS", 1, DIM);
    char v1[8], v2[8], v3[8];
    fmt_u(v1, lens[vd.glen % 3], 1); o = fmt_u(v2, vd.gdens, 1); cat(o, "%"); o = fmt_u(v3, vd.gvar, 1); cat(o, "%");
    static const char *const lab[4] = {"STYLE", "LENGTH", "DENSITY", "VARIATION"};
    const char *val[4] = {vd_style_name(vd.gstyle), v1, v2, v3};
    knob_bar(lab, val);
}
/* Black-key FX strip shown on PATTERNS and SONG. */
static void fx_strip(int y)
{
    uint32_t act = snap_fx;
    for (unsigned k = 0; k < 11; ++k) {
        unsigned slot = k;
        const vd_slot *f = &vd.fx[slot];
        unsigned on = ((act >> slot) & 1U) || f->latch;
        uint16_t col = vd_fx_colors[f->type % VD_FX_TYPES];
        int x = 2 + (int)k * 21;
        rfill(x, y, 20, 14, on ? col : PANEL);
        if (f->latch) rframe(x, y, 20, 14, WHITE);
        text_c(x + 10, y + 3, vd_fx_short[f->type % VD_FX_TYPES], 1, on ? BG : col);
    }
}
static void draw_pat(void)
{
    for (unsigned b = 0; b < VD_BANKS; ++b) {
        int bw = 234 / VD_BANKS, x = 3 + (int)b * bw;
        unsigned on = b == vd_pref.bank;
        rfill(x, 23, bw - 3, 14, on ? G : PANEL);
        if (on) rframe(x, 23, bw - 3, 14, WHITE);
        char n[2] = {(char)('A' + b), 0};
        text_c(x + (bw - 3) / 2, 26, n, 1, on ? BG : DIM);
    }
    for (unsigned i = 0; i < VD_PATTERNS; ++i) {
        int x = 3 + (int)(i % 4) * 59, y = 41 + (int)(i / 4) * 35;
        if (!in_band(y, 33)) continue;
        const vd_pattern *q = &vd.pat[i];
        unsigned hits = 0;
        for (unsigned pp = 0; pp < VD_PARTS; ++pp) for (unsigned s = 0; s < q->len; ++s) hits += q->note[pp][s] != 0;
        unsigned cur = i == vd.cur, que = i == vd_queued();
        rfill(x, y, 56, 32, cur ? G : PANEL);
        if (que) rframe(x, y, 56, 32, (now_ms / 200U) & 1U ? A2 : WHITE);
        else if (i == pat_hold) rframe(x, y, 56, 32, WHITE);
        char lbl[6]; pat_label(lbl, vd_pref.bank, i);
        text(x + 4, y + 4, lbl, 1, cur ? BG : G);
        char ln[6]; fmt_u(ln, q->len, 1);
        text_r(x + 53, y + 4, ln, 1, cur ? BG : DIM);
        int dens = (int)(hits * 48U / (q->len * 3U + 1U)); if (dens > 48) dens = 48;
        fill(x + 4, y + 23, dens + 1, 4, cur ? BG : hits ? A2 : LINE);
        if (cur && snap_playing) fill(x + 4 + (int)(snap_step * 48U / q->len), y + 14, 2, 6, BG);
    }
    fx_strip(182);
    text(4, 199, "BLACK: FX  SEL+BLACK: LATCH  ALGO: BANK", 1, DIM);
    text(4, 209, "HOLD+TAP COPY SEL+WHITE CLEAR SEQ:SONG", 1, LINE);
    vd_pattern *p = cur_pat();
    char v[4][12]; char *o;
    fmt_u(v[0], p->len, 1); o = fmt_u(v[1], p->swing, 1); cat(o, "%"); fmt_u(v[2], vd.bpm10 / 10U, 1);
    o = fmt_u(v[3], vd.bpm10 / 10U, 1); o = cat(o, "."); fmt_u(o, vd.bpm10 % 10U, 1);
    static const char *const lab[4] = {"LENGTH", "SWING", "BPM", "BPM FINE"};
    const char *val[4] = {v[0], v[1], v[2], v[3]};
    knob_bar(lab, val);
}
static void draw_song(void)
{
    char t[40]; char *o = cat(t, vd_pref.song_mode ? "SONG MODE ON" : "SONG MODE OFF (SEL+SEQ)");
    text(4, 24, t, 1, vd_pref.song_mode ? A2 : DIM);
    text_r(236, 24, vd.song_loop ? "LOOP" : "LINEAR", 1, G);
    unsigned playing_entry = vd_song_pos();
    for (unsigned e = 0; e < VD_SONG; ++e) {
        int x = 3 + (int)(e % 4) * 59, y = 36 + (int)(e / 4) * 18;
        if (!in_band(y, 16)) continue;
        unsigned used = e < vd.song_len;
        unsigned now = vd_pref.song_mode && snap_playing && e == playing_entry;
        rfill(x, y, 56, 16, now ? A2 : used ? PANEL : BG);
        if (e == song_cursor) rframe(x, y, 56, 16, WHITE);
        if (used) {
            char l[12]; o = pat_label(l, vd_pref.bank, vd.song[e].pat); o = cat(o, " X"); fmt_u(o, vd.song[e].reps, 1);
            text(x + 4, y + 5, l, 1, now ? BG : G);
        } else if (e == vd.song_len) text(x + 4, y + 5, "+", 1, LINE);
    }
    fx_strip(182);
    text(4, 199, "WHITE: SET STEP  BLACK: FX  K3: INS/DEL", 1, DIM);
    text(4, 209, "ALGO: PLAY FROM CURSOR  SEL+SEQ: ON/OFF", 1, LINE);
    unsigned c = song_cursor < vd.song_len ? song_cursor : vd.song_len - 1;
    char v0[6], v1[6];
    pat_label(v0, vd_pref.bank, vd.song[c].pat); fmt_u(v1, vd.song[c].reps, 1);
    static const char *const lab[4] = {"PATTERN", "REPEATS", "INS/DEL", "MODE"};
    const char *val[4] = {v0, v1, "+/-", vd.song_loop ? "LOOP" : "LINEAR"};
    knob_bar(lab, val);
}
static void draw_perf(void)
{
    static const char *const mods[8] = {"HALF", "ROLL ALL", "REVERSE", "REPEAT", "RANDOM", "OCT UP", "BASS ONLY", "NO BASS"};
    text(4, 24, "PERFORM: HOLD WHITE KEYS 1-8", 1, A2);
    unsigned active = perf_keys | apc_perf;
    for (unsigned i = 0; i < 8; ++i) {
        int x = 3 + (int)(i % 4) * 59, y = 36 + (int)(i / 4) * 30;
        unsigned on = (active >> i) & 1U;
        rfill(x, y, 56, 26, on ? G : PANEL);
        char n[3]; fmt_u(n, i + 1U, 1);
        text(x + 4, y + 3, n, 1, on ? BG : LINE);
        text_c(x + 28, y + 12, mods[i], 1, on ? BG : G);
    }
    text(4, 102, "KEYS 9-16: JUMP TO PATTERN 1-8", 1, DIM);
    for (unsigned i = 0; i < 8; ++i) {
        int x = 3 + (int)i * 29, y = 114;
        rfill(x, y, 27, 16, i == vd.cur ? A2 : PANEL);
        char n[4]; pat_label(n, vd_pref.bank, i);
        text_c(x + 14, y + 5, n + 1, 1, i == vd.cur ? BG : DIM);
    }
    text(4, 140, "BLACK KEYS: LIVE MUTES (SEL: SOLO)", 1, DIM);
    for (unsigned r = 0; r < VD_PARTS; ++r) {
        int x = 3 + (int)r * 79, y = 152;
        unsigned muted = (vd.mute >> r) & 1U;
        float m = meter_snap[r] * 4.0f;
        rfill(x, y, 75, 22, muted ? BG : m > 0.3f ? G : PANEL);
        rframe(x, y, 75, 22, (vd.solo >> r) & 1U ? A2 : LINE);
        text_c(x + 38, y + 8, vd_part_names[r], 1, muted ? LINE : m > 0.3f ? BG : DIM);
    }
    text(4, 182, "SEL TAP: BACK", 1, LINE);
    char v[3][12]; char *o;
    o = fmt_u(v[0], cur_pat()->swing, 1); cat(o, "%"); fmt_u(v[1], vd.bpm10 / 10U, 1); fmt_u(v[2], vd.synthvol, 1);
    int ks = vd_kit_style();
    static const char *const lab[4] = {"SWING", "BPM", "VOLUME", "SET"};
    const char *val[4] = {v[0], v[1], v[2], ks >= 0 ? vd_kit_name((unsigned)ks) : "MIXED"};
    knob_bar(lab, val);
}
static void draw_set(void)
{
    static const char *const rows[SET_ROWS] = {"BPM", "SYNC", "CLOCK OUT", "CLOCK THRU", "NOTES OUT", "MIDI CHANNEL",
                                              "MIDI OUTPUT", "APC MINI", "SKIN", "SYNTH VOLUME"};
    for (unsigned r = 0; r < SET_ROWS; ++r) {
        int y = 24 + (int)r * 19;
        if (!in_band(y - 3, 18)) continue;
        unsigned sel = r == set_row;
        if (sel) { rfill(2, y - 3, 236, 17, SEL); rframe(2, y - 3, 236, 17, G); }
        text(8, y + 2, rows[r], 1, sel ? G : DIM);
        char v[24]; char *o; v[0] = 0;
        switch (r) {
        case SET_BPM: o = fmt_u(v, vd.bpm10 / 10U, 1); o = cat(o, "."); fmt_u(o, vd.bpm10 % 10U, 1); break;
        case SET_SYNC: cat(v, vd_pref.sync == 2 ? "AUTO" : vd_pref.sync ? "EXTERNAL" : "INTERNAL"); break;
        case SET_CLOCK: cat(v, vd_pref.clock_out ? "ON" : "OFF"); break;
        case SET_THRU: cat(v, vd_pref.thru ? "ON" : "OFF"); break;
        case SET_NOTES: cat(v, vd_pref.notes_out ? "ON" : "OFF"); break;
        case SET_CH: if (vd_pref.channel >= 16) cat(v, "OMNI"); else { o = fmt_u(v, vd_pref.channel + 1U, 1); o = cat(o, "-"); fmt_u(o, (vd_pref.channel + VD_PARTS - 1U) % 16U + 1U, 1); } break;
        case SET_PORTS: cat(v, vd_pref.ports == (1U << FM1_MIDI_USB) ? "USB" : vd_pref.ports == (1U << FM1_MIDI_BLE) ? "BLE" : "ALL"); break;
        case SET_APC: cat(v, vd_pref.apc == 2 ? "MK2" : vd_pref.apc ? "MK1" : "OFF"); break;
        case SET_THEME: cat(v, theme_names[vd_pref.theme % 13]); break;
        case SET_VOL: fmt_u(v, vd.synthvol, 1); break;
        }
        char shown[28]; char *q = cat(shown, sel ? "\x01 " : ""); q = cat(q, v); cat(q, sel ? " \x02" : "");
        text_r(232, y + (sel ? -1 : 2), shown, sel && strlen(shown) <= 11 ? 2 : 1, sel ? G : DIM);
    }
    text(4, 212, "GLO AGAIN: CONNECT", 1, LINE);
    text_r(236, 212, "VIBECODED BY NAIK", 1, A2);
    static const char *const lab[4] = {"SELECT", "K1/ALGO", "SEL+SAVE", ""};
    static const char *const val[4] = {"ROW", "VALUE", "STORE", ""};
    knob_bar(lab, val);
}
static uint16_t act_seen[4]; static uint32_t act_until[4];
static void activity(unsigned i, unsigned count)
{
    if (count != act_seen[i]) { act_seen[i] = (uint16_t)count; act_until[i] = now_ms + 120U; }
}
static void draw_conn(void)
{
    unsigned ready = fm1_midi_ready_ports();
    struct fm1_ble_status st = {0};
    fm1_ble_get_status(&st);
    unsigned radio = groove_settings_radio_flags() & GROOVE_RADIO_ON;
    activity(0, vd_midi_in_count(FM1_MIDI_DIN)); activity(1, vd_midi_in_count(FM1_MIDI_USB));
    activity(2, vd_midi_in_count(FM1_MIDI_BLE)); activity(3, vd_midi_out_count());
    unsigned src = vd_clock_source();
    static const char *const names[3] = {"DIN IN", "USB MIDI", "BT MIDI"};
    for (unsigned i = 0; i < 3; ++i) {
        int y = 24 + (int)i * 14;
        unsigned up = i == FM1_MIDI_DIN ? 1 : (ready >> i) & 1U;
        text(4, y, names[i], 1, up ? G : DIM);
        text(66, y, i == FM1_MIDI_DIN ? "3.5MM INPUT" : up ? "CONNECTED" : i == FM1_MIDI_USB ? "NO CABLE" : "NO LINK", 1, up ? G : LINE);
        if (src == i) text(156, y, "CLOCK", 1, A2);
        rfill(200, y - 1, 8, 8, (int32_t)(act_until[i] - now_ms) > 0 ? A2 : PANEL);
        text(212, y, "IN", 1, DIM);
    }
    text(4, 66, "OUTPUT (CLOCK/NOTES/APC)", 1, DIM);
    rfill(200, 65, 8, 8, (int32_t)(act_until[3] - now_ms) > 0 ? G : PANEL); text(212, 66, "OUT", 1, DIM);
    static const char *const ble_state[9] = {"OFF", "READY", "VISIBLE", "SEARCHING", "CONNECTING", "CHECKING",
                                            "CONNECTED", "MIDI READY", "CLOSING"};
    fill(0, 78, W, 1, LINE);
    char t[40]; char *o = cat(t, "BLUETOOTH ");
    o = cat(o, !radio ? "OFF" : st.role == FM1_BLE_CENTRAL ? "\x03 SEARCH" : "\x03 VISIBLE AS VM-W1");
    text(4, 83, t, 1, radio ? G : DIM);
    text_r(236, 83, st.state < 9 ? ble_state[st.state] : "?", 1, st.state >= FM1_BLE_CONNECTED && st.state <= FM1_BLE_READY ? A2 : DIM);
    unsigned linked = st.state >= FM1_BLE_CONNECTED && st.state <= FM1_BLE_READY;
    if (st.role == FM1_BLE_CENTRAL) {
        for (unsigned i = 0; i < 6; ++i) {
            int y = 96 + (int)i * 11;
            if (!in_band(y - 2, 11)) continue;
            struct fm1_ble_device d;
            if (i >= st.count || fm1_ble_get_device(i, &d)) continue;
            if (i == ble_cursor) rfill(2, y - 2, 236, 10, SEL);
            char n[26]; memcpy(n, d.name, 24); n[24] = 0; if (!n[0]) cat(n, "NO NAME");
            text(8, y, n, 1, i == ble_cursor ? G : DIM);
            char r[8]; fmt_i(r, d.rssi); text_r(236, y, r, 1, LINE);
        }
    } else if (radio) {
        text(8, 98, "ABLETON, PHONES AND OTHER DEVICES", 1, DIM);
        text(8, 110, "CAN FIND THIS FM-1 AS VM-W1.", 1, DIM);
    }
    /* What to do next, one line, always in plain words. */
    const char *h1, *h2;
    if (!radio) { h1 = "TURN BT KNOB RIGHT TO SWITCH ON"; h2 = ""; }
    else if (linked) { h1 = "CONNECTED: MIDI AND CLOCK READY"; h2 = "LINK KNOB LEFT = DISCONNECT"; }
    else if (st.role != FM1_BLE_CENTRAL) { h1 = "TO LINK TWO FM-1: ON ONE OF THEM"; h2 = "TURN MODE KNOB RIGHT (SEARCH)"; }
    else if (st.state == FM1_BLE_SCANNING || scan_wanted) { h1 = "SEARCHING... THE OTHER ONE MUST"; h2 = "BE ON AND IN VISIBLE MODE"; }
    else if (!st.count) { h1 = "NOTHING FOUND. OTHER UNIT VISIBLE?"; h2 = "TURN ALGO TO SEARCH AGAIN"; }
    else { h1 = "PICK WITH DEVICE KNOB, THEN"; h2 = "TURN LINK KNOB RIGHT = CONNECT"; }
    text(4, 166, h1, 1, A2); text(4, 177, h2, 1, A2);
    char ba[24]; o = fmt_u(cat(ba, "BATTERY ADC "), battery_adc, 1); (void)o;
    text(4, 194, ba, 1, LINE);
    if (src < 3) {
        char bpm[20]; o = fmt_u(cat(bpm, "CLOCK IN "), vd_ext_bpm10() / 10U, 1); o = cat(o, "."); fmt_u(o, vd_ext_bpm10() % 10U, 1);
        text_r(236, 194, bpm, 1, A2);
    }
    static const char *const lab[4] = {"BLUETOOTH", "MODE", "DEVICE", "LINK"};
    char dev[8]; if (st.role == FM1_BLE_CENTRAL && st.count) { o = fmt_u(dev, ble_cursor + 1U, 1); o = cat(o, "/"); fmt_u(o, st.count, 1); } else cat(dev, "--");
    const char *val[4] = {radio ? "ON" : "OFF", st.role == FM1_BLE_CENTRAL ? "SEARCH" : "VISIBLE", dev,
                          linked ? "CONNECTED" : st.state == FM1_BLE_CONNECTING || st.state == FM1_BLE_DISCOVERING ? "WAIT..." : "\x03 CONNECT"};
    knob_bar(lab, val);
}
/* Boot: animated glitch logo (RGB split, torn slices, noise blocks). */
static void draw_boot(void)
{
    uint32_t f = frame_count;
    fill(0, band_y, W, BAND, BG);
    for (int y = 0; y < H; y += 4) fill(0, y, W, 1, DEEP);
    /* RGB split jitters harder on "glitch beats" */
    uint32_t h = f * 2654435761U;
    int burst = (f % 23U) < 3U, dx = burst ? 3 + (int)((h >> 27) & 7U) : 2 + (int)((f >> 1) & 1U);
    text_c(120 - dx, 84, "VIBEMACHINE", 3, A2);
    text_c(120 + dx, 84, "VIBEMACHINE", 3, rgb(0x00F0FF));
    text_c(120, 84, "VIBEMACHINE", 3, G);
    text_c(120 + dx / 2, 112, "WAVE EDITION", 2, A2);
    text_c(120, 112, "WAVE EDITION", 2, WHITE);
    /* torn horizontal slices */
    uint32_t seed = h ^ (uint32_t)band_y * 40503U;
    for (int r = 0; r < BAND; ++r) {
        seed = seed * 1664525U + 1013904223U;
        int y = band_y + r;
        if ((seed >> 27) >= (burst ? 9U : 3U)) continue;
        uint16_t *row = bp + r * W;
        int sh = (int)((seed >> 16) % 25U) - 12;
        if (sh > 0) { for (int i = W - 1; i >= sh; --i) row[i] = row[i - sh]; }
        else if (sh < 0) { for (int i = 0; i < W + sh; ++i) row[i] = row[i - sh]; }
        if (y > 60 && y < 140 && (seed & 15U) == 0) for (int i = 0; i < W; i += 2) if (row[i] == BG) row[i] = DEEP;
    }
    /* noise blocks */
    uint32_t n = h;
    for (unsigned i = 0; i < (burst ? 10U : 4U); ++i) {
        n = n * 1664525U + 1013904223U;
        int x = (int)(n % 220U), y = 40 + (int)((n >> 9) % 140U), w = 4 + (int)((n >> 18) % 28U);
        fill(x, y, w, 2 + (int)((n >> 26) & 3U), (n >> 30) & 1U ? A2 : (n >> 31) ? G : rgb(0x00F0FF));
    }
    /* sweeping scan bar */
    fill(0, (int)((f * 7U) % (unsigned)H), W, 2, LINE);
    text_c(120, 146, "SYNTH GROOVEBOX // M-VAVE FM-1", 1, DIM);
    text_c(120, 172, "VIBECODED BY NAIK", 1, A2);
    if ((f / 6U) & 1U) text_c(120, 214, "PRESS ANY KEY", 1, DIM);
}
static void draw_scene(void)
{
    if (boot_active) { draw_boot(); return; }
    fill(0, band_y, W, BAND, BG);
    top_bar();
    switch (page) {
    case P_HOME: draw_home(); break;
    case P_NOTES: draw_notes(); break;
    case P_SOUND: case P_ENVP: case P_LFOP: draw_synth(); break;
    case P_MIX: draw_mix(); break;
    case P_SOUNDS: draw_sounds(); break;
    case P_FX: draw_fx(); break;
    case P_RAND: draw_rand(); break;
    case P_PAT: draw_pat(); break;
    case P_SONG: draw_song(); break;
    case P_PERF: draw_perf(); break;
    case P_SET: draw_set(); break;
    case P_CONN: draw_conn(); break;
    }
    if ((int32_t)(notice_until - now_ms) > 0 && notice[0] && in_band(100, 26)) {
        int w = text_w(notice, 1) + 16; if (w > 236) w = 236;
        rfill(120 - w / 2, 104, w, 22, BG);
        rframe(120 - w / 2, 104, w, 22, G);
        text_c(120, 112, notice, 1, G);
    }
}
static uint32_t hash_band(const uint16_t *p)
{
    uint32_t h = 2166136261U;
    for (unsigned i = 0; i < W * BAND; ++i) { h ^= p[i]; h *= 16777619U; }
    return h;
}
static void render_frame_step(void)
{
    uint32_t t0 = fm1_millis();
    if (frame_band >= BANDS) {
        if (now_ms - frame_started < 28U) return;
        frame_started = now_ms; frame_band = 0; band_ready = 0; ++frame_count;
        snapshot();
    }
    while (frame_band < BANDS) {
        unsigned buf = frame_band & 1U;
        if (!band_ready) {
            if (inflight == buf) {
                while (fm1_screen_pending() > 0) { groove_midi_poll(); if (fm1_millis() - t0 > 12U) return; }
                inflight = 2;
            }
            bp = band_buf[buf]; band_y = (int)(frame_band * BAND);
            draw_scene();
            groove_midi_poll();   /* keep MIDI clock out steady while drawing */
            uint32_t h = hash_band(bp);
            if (h == band_hash[frame_band]) { ++frame_band; continue; }
            band_hash[frame_band] = h;
            band_ready = 1;
        }
        while (fm1_screen_pending() > 0) { groove_midi_poll(); if (fm1_millis() - t0 > 12U) return; }
        int r = fm1_screen_submit(0, (unsigned)band_y, W, BAND, band_buf[buf], W * BAND);
        if (r == 1) return;
        if (r < 0) band_hash[frame_band] = 0;
        else inflight = buf;
        band_ready = 0;
        ++frame_band;
        if (fm1_millis() - t0 > 12U) return;
    }
}

/* The SDK build verifies that the Bluetooth MIDI runtime (discovery, BLE
 * central/peripheral) stays linked; this call table never runs. */
static volatile unsigned keep_links_never;
extern int groove_project_apply_edit(const struct groove_project *, unsigned);
static void keep_sdk_links(void)
{
    if (!keep_links_never) return;
    fm1_audio_stats_read(0);
    (void)fm1_ble_connect(0);
    (void)fm1_ble_disconnect();
    (void)fm1_ble_forget_bonds();
    (void)fm1_ble_get_device(0, 0);
    fm1_ble_get_status(0);
    (void)fm1_ble_scan();
    fm1_bluetooth_get_status(0);
    fm1_engine_stats_read(0);
    (void)groove_project_apply_edit(0, 0);   /* required by the SDK image check */
}

/* ===================================================================== */
/*                           entry points (engine)                         */
/* ===================================================================== */
void groove_screen_init(void)
{
    page = P_HOME; prev_page = P_HOME; part = 0; view_page = 0; rec_on = 0;
    prev_keys = prev_buttons = 0; undo_count = undo_head = 0; clip_valid = 0;
    memset(led_state, 0xff, sizeof led_state);
    memset(band_hash, 0, sizeof band_hash);
    memset(apc_sent, 0, sizeof apc_sent);
    fm1_controls_init();
    for (unsigned key = 0; key < 41; ++key) led(key, 0);
    fm1_screen_init();
    vd_store_init();
    if (vd_prefs_load()) { vd_pref.theme = 12; vd_pref.channel = 0; vd_pref.bank = 0; }   /* tracks on MIDI channels 1-3 */
    apply_theme(vd_pref.theme);
    if (vd_bank_load(vd_pref.bank) < 0) vd_bank_defaults(&vd);
    vd_audio_init();
    int k = vd_kit_style(); kit_cursor = k >= 0 ? (unsigned)k : 0;
    now_ms = fm1_millis();
    boot_active = 1; boot_at = now_ms;
    frame_band = BANDS; frame_started = now_ms - 100U;
    dirty = 0; prefs_dirty = 0;
}
void groove_screen_control(void)
{
    struct fm1_controls controls;
    fm1_controls_read(&controls);
    now_ms = fm1_millis();
    battery_avg = battery_avg ? battery_avg - (battery_avg >> 4) + controls.battery : (uint32_t)controls.battery << 4;
    battery_adc = battery_avg >> 4;
    if (groove_master_update(controls.knob)) {
        unsigned level = fm1_engine_output_level();
        char m[24]; fmt_u(cat(m, "MASTER "), level * 100U / 127U, 1); say(m);
    }
    if (boot_active && now_ms - boot_at > 2400U) boot_active = 0;
    handle_input(&controls);
    apc_poll();
    {
        static uint32_t seen;
        if (seen != vd_record_revision()) { seen = vd_record_revision(); touch(); }
    }
    /* Autosave while stopped: a Flash write briefly silences the audio. */
    if (save_pending && !vd_playing()) save_bank();
    if (dirty && !vd_playing() && now_ms - edit_at > 8000U) {
        int r = vd_bank_save(vd_pref.bank);
        if (!r) dirty = 0; else if (r != FM1_FLASH_BUSY) edit_at = now_ms;
    }
    if (prefs_dirty && !vd_playing() && now_ms - prefs_at > 3000U) {
        int r = vd_prefs_save();
        if (!r) prefs_dirty = 0; else if (r != FM1_FLASH_BUSY) prefs_at = now_ms;
    }
    ble_service();
    update_leds();
    {
        static uint32_t apc_at;
        if (now_ms - apc_at >= 20U) { apc_at = now_ms; apc_leds(); }
    }
    render_frame_step();
    keep_sdk_links();
}
void groove_screen_tap(uint32_t now) { now_ms = now; ui_tap(now); }
void groove_screen_mmc(unsigned command) { vd_play(command == 1 ? 0 : 1); }

#ifdef FM1_HOST_TEST
/* Browser workbench hooks of the stock interface; VIBEMACHINE WAVE EDITION keeps them inert. */
void groove_screen_snapshot(uint8_t state[8])
{
    state[0] = (uint8_t)part; state[1] = (uint8_t)page; state[2] = (uint8_t)vd_step(); state[3] = (uint8_t)part;
    state[4] = (uint8_t)rec_on; state[5] = 0; state[6] = 0; state[7] = 24;
}
int groove_screen_open(unsigned target) { if (target < P_PAGES) page = target; boot_active = 0; return 0; }
int groove_screen_preset(unsigned slot) { if (slot < VD_PATTERNS) vd_queue(slot); return 0; }
unsigned groove_screen_preset_position(void) { return vd.cur; }
const char *groove_screen_web_knobs(void) { static const char none[4][2][12]; return &none[0][0][0]; }
unsigned groove_screen_web_first(void) { return view_page * 16U; }
int groove_screen_web_step(unsigned step, unsigned toggle)
{
    vd_pattern *p = cur_pat();
    if (step >= p->len) return -1;
    if (toggle) { p->note[part][step] = p->note[part][step] ? 0 : track_note[part]; p->flag[part][step] = 0; touch(); }
    return p->note[part][step] != 0;
}
const void *groove_screen_web_targets(void) { static const uint8_t none[4]; return none; }
unsigned groove_screen_web_target_count(void) { return 0; }
unsigned groove_screen_web_context(void) { return page; }
unsigned groove_screen_web_mask(void) { return 0; }
int groove_screen_web_adjust(unsigned context, unsigned action, unsigned index, unsigned owner, int delta)
{ (void)context; (void)action; (void)index; (void)owner; (void)delta; return -1; }
void groove_screen_web_fine(unsigned fine) { (void)fine; }
#endif
