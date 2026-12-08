/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
 * VIBEMACHINE WAVE EDITION storage: six banks (A-F) and the device
 * preferences, each in a pair of 4 KiB sectors written alternately with a generation counter and a CRC, so an interrupted save
 * never loses the previous copy. Sectors 0..13 of the user partition: the
 * same area as BEAT EDITION, with its own magic (the editions do not read
 * each other's banks). */
#include "vd.h"
#include <string.h>

enum { MAGIC_BANK = 0x56415756U /* "VWAV" */, MAGIC_PREFS = 0x33574156U /* "VAW3" */, VERSION = 4, FX4_VERSION = 2, SLOT11_VERSION = 3, SYN40_VERSION = 4 };
enum { SPAN = 1, PREFS_SECTOR = VD_BANKS * 2 };
struct header { uint32_t magic, version, generation, bytes, crc; };

static uint8_t buffer[4096];

VD_SMALL static uint32_t crc32_update(uint32_t c, const uint8_t *d, unsigned n)
{
    while (n--) {
        c ^= *d++;
        for (unsigned k = 0; k < 8; ++k) c = (c >> 1) ^ (0xEDB88320U & (0U - (c & 1U)));
    }
    return c;
}
VD_SMALL static uint32_t crc32(const uint8_t *d, unsigned n) { return ~crc32_update(~0U, d, n); }

/* ---------- serialisation (explicit little-endian bytes) ---------- */
VD_SMALL static uint8_t *put8(uint8_t *o, unsigned v) { *o++ = (uint8_t)v; return o; }
VD_SMALL static uint8_t *put16(uint8_t *o, unsigned v) { o[0] = (uint8_t)v; o[1] = (uint8_t)(v >> 8); return o + 2; }

/* Notes: 9 bits per step (7-bit note, 2-bit flag), only the steps inside
 * the pattern length. */
VD_SMALL static unsigned pack_bank(const vd_bank *b, uint8_t *o)
{
    uint8_t *start = o;
    for (unsigned p = 0; p < VD_PATTERNS; ++p) {
        const vd_pattern *pt = &b->pat[p];
        o = put8(o, pt->len); o = put8(o, pt->swing);
        uint32_t acc = 0; unsigned bits = 0;
        for (unsigned t = 0; t < VD_PARTS; ++t)
            for (unsigned s = 0; s < pt->len; ++s) {
                acc |= (uint32_t)((pt->note[t][s] & 127U) | ((pt->flag[t][s] & 3U) << 7)) << bits;
                bits += 9;
                while (bits >= 8) { *o++ = (uint8_t)acc; acc >>= 8; bits -= 8; }
            }
        if (bits) *o++ = (uint8_t)acc;
    }
    for (unsigned t = 0; t < VD_PARTS; ++t) {
        for (unsigned k = 0; k < VD_NSYN; ++k) o = put8(o, b->kit.p[t][k]);
        o = put8(o, b->kit.preset[t]); o = put8(o, (uint8_t)b->kit.tune[t]);
        o = put8(o, b->kit.level[t]); o = put8(o, (uint8_t)b->kit.pan[t]);
    }
    for (unsigned s = 0; s < VD_SLOTS; ++s) {
        o = put8(o, b->fx[s].type); o = put8(o, b->fx[s].a); o = put8(o, b->fx[s].b);
        o = put8(o, b->fx[s].c); o = put8(o, b->fx[s].d);
        o = put8(o, b->fx[s].wet); o = put8(o, b->fx[s].latch);
    }
    o = put16(o, b->bpm10); o = put8(o, b->synthvol); o = put8(o, b->mute); o = put8(o, b->solo); o = put8(o, b->cur);
    o = put8(o, b->gstyle); o = put8(o, b->glen); o = put8(o, b->gdens); o = put8(o, b->gvar); o = put8(o, b->gkit);
    o = put8(o, b->song_len); o = put8(o, b->song_loop); o = put8(o, b->root); o = put8(o, b->scale);
    for (unsigned e = 0; e < VD_SONG; ++e) { o = put8(o, b->song[e].pat); o = put8(o, b->song[e].reps); }
    return (unsigned)(o - start);
}
VD_SMALL static unsigned clampu(unsigned v, unsigned lo, unsigned hi) { return v < lo ? lo : v > hi ? hi : v; }
static VD_SMALL void unpack_bank(vd_bank *b, const uint8_t *i, unsigned version)
{
    for (unsigned p = 0; p < VD_PATTERNS; ++p) {
        vd_pattern *pt = &b->pat[p];
        vd_pattern_clear(pt);
        pt->len = (uint8_t)clampu(*i++, 1, VD_STEPS); pt->swing = (uint8_t)clampu(*i++, 50, 75);
        uint32_t acc = 0; unsigned bits = 0;
        for (unsigned t = 0; t < VD_PARTS; ++t)
            for (unsigned s = 0; s < pt->len; ++s) {
                while (bits < 9) { acc |= (uint32_t)*i++ << bits; bits += 8; }
                pt->note[t][s] = (uint8_t)(acc & 127U); pt->flag[t][s] = (uint8_t)((acc >> 7) & 3U);
                acc >>= 9; bits -= 9;
            }
    }
    for (unsigned t = 0; t < VD_PARTS; ++t) {
        /* Banks from before 1.4 have 32 parameters: the new ones start neutral. */
        static const uint8_t added[VD_NSYN - 32] = {64, 25, 127, 64, 50, 0, 0, 0};
        unsigned stored = version >= SYN40_VERSION ? VD_NSYN : 32;
        for (unsigned k = 0; k < VD_NSYN; ++k)
            b->kit.p[t][k] = (uint8_t)clampu(k < stored ? *i++ : added[k - 32], vd_syn_min(k), vd_syn_max(k));
        b->kit.preset[t] = (uint8_t)clampu(*i++, 0, VD_NSOUND - 1);
        int tn = (int8_t)*i++; b->kit.tune[t] = (int8_t)(tn < -24 ? -24 : tn > 24 ? 24 : tn);
        b->kit.level[t] = (uint8_t)clampu(*i++, 0, 127);
        int pn = (int8_t)*i++; b->kit.pan[t] = (int8_t)(pn < -63 ? -63 : pn > 63 ? 63 : pn);
    }
    {
        /* Banks from earlier versions hold 27 slots (one per key): keep the black-key ones. */
        static const uint8_t black[VD_SLOTS] = {1, 3, 5, 8, 10, 13, 15, 17, 20, 22, 25};
        unsigned stored = version >= SLOT11_VERSION ? VD_SLOTS : 27;
        for (unsigned s = 0, out = 0; s < stored; ++s) {
            vd_slot t;
            t.type = (uint8_t)clampu(*i++, 0, VD_FX_TYPES - 1);
            vd_fx_type_defaults(&t);   /* C and D of banks saved before four-parameter FX */
            t.a = (uint8_t)clampu(*i++, 0, 127); t.b = (uint8_t)clampu(*i++, 0, 127);
            if (version >= FX4_VERSION) { t.c = (uint8_t)clampu(*i++, 0, 127); t.d = (uint8_t)clampu(*i++, 0, 127); }
            t.wet = (uint8_t)clampu(*i++, 0, 127); t.latch = (uint8_t)(*i++ ? 1 : 0);
            if (stored == VD_SLOTS || (out < VD_SLOTS && s == black[out])) b->fx[out++] = t;
        }
    }
    unsigned bpm = (unsigned)i[0] | ((unsigned)i[1] << 8); i += 2;
    b->bpm10 = (uint16_t)clampu(bpm, 300, 3000);
    b->synthvol = (uint8_t)clampu(*i++, 0, 127); b->mute = *i++; b->solo = *i++;
    b->cur = (uint8_t)clampu(*i++, 0, VD_PATTERNS - 1);
    b->gstyle = (uint8_t)clampu(*i++, 0, VD_STYLES - 1); b->glen = (uint8_t)clampu(*i++, 0, 2);
    b->gdens = (uint8_t)clampu(*i++, 0, 100); b->gvar = (uint8_t)clampu(*i++, 0, 100); b->gkit = (uint8_t)(*i++ ? 1 : 0);
    b->song_len = (uint8_t)clampu(*i++, 1, VD_SONG); b->song_loop = (uint8_t)(*i++ ? 1 : 0);
    b->root = (uint8_t)(*i++ % 12U); b->scale = (uint8_t)(*i++ % VD_NSCALE);
    for (unsigned e = 0; e < VD_SONG; ++e) {
        b->song[e].pat = (uint8_t)clampu(*i++, 0, VD_PATTERNS - 1); b->song[e].reps = (uint8_t)clampu(*i++, 1, 16);
    }
}

/* ---------- sector pairs ---------- */
static unsigned loaded_version;
VD_SMALL static int read_header(unsigned sector, struct header *h)
{
    int r = fm1_flash_read(sector * FM1_FLASH_SECTOR_BYTES, h, sizeof *h);
    return r;
}
/* CRC of a stored payload, read in small pieces (the shared buffer may hold
 * a record that is about to be written). */
VD_SMALL static int stored_crc(uint32_t address, unsigned bytes, uint32_t *crc)
{
    uint8_t piece[128];
    uint32_t c = ~0U;
    for (unsigned at = 0; at < bytes;) {
        unsigned n = bytes - at < sizeof piece ? bytes - at : (unsigned)sizeof piece;
        int r = fm1_flash_read(address + at, piece, n);
        if (r) return r;
        c = crc32_update(c, piece, n);
        at += n;
    }
    *crc = ~c;
    return 0;
}
/* Finds the newest valid sector of a pair; with load, copies its payload
 * into buffer. Returns 0 found, 1 none, <0 Flash error. */
VD_SMALL static int newest(unsigned first, uint32_t magic, unsigned *sector, uint32_t *generation, int load)
{
    unsigned span = first < PREFS_SECTOR ? SPAN : 1;
    int found = 0;
    unsigned bytes = 0;
    for (unsigned k = 0; k < 2; ++k) {
        struct header h;
        int r = read_header(first + k * span, &h);
        if (r == FM1_FLASH_BUSY) return r;
        if (r || h.magic != magic || !h.version || h.version > VERSION || h.bytes > sizeof buffer - sizeof h) continue;
        if (found && (int32_t)(h.generation - *generation) <= 0) continue;
        uint32_t crc;
        r = stored_crc((first + k * span) * FM1_FLASH_SECTOR_BYTES + sizeof h, h.bytes, &crc);
        if (r == FM1_FLASH_BUSY) return r;
        if (r || crc != h.crc) continue;
        found = 1; *sector = first + k * span; *generation = h.generation; bytes = h.bytes; loaded_version = h.version;
    }
    if (!found) return 1;
    if (load) {
        int r = fm1_flash_read(*sector * FM1_FLASH_SECTOR_BYTES + sizeof(struct header), buffer + sizeof(struct header), bytes);
        if (r) return r < 0 ? r : -1;
    }
    return 0;
}
VD_SMALL static int write_pair(unsigned first, uint32_t magic, unsigned bytes)
{
    unsigned sector = first; uint32_t generation = 0;
    int r = newest(first, magic, &sector, &generation, 0);
    if (r < 0) return r;
    unsigned span = first < PREFS_SECTOR ? SPAN : 1;
    unsigned target = r == 0 ? (sector == first ? first + span : first) : first;
    struct header h = {magic, VERSION, generation + 1U, bytes, crc32(buffer + sizeof(struct header), bytes)};
    memcpy(buffer, &h, sizeof h);
    uint32_t address = target * FM1_FLASH_SECTOR_BYTES;
    unsigned total = sizeof h + bytes;
    r = 0;
    for (unsigned k = 0; !r && k * FM1_FLASH_SECTOR_BYTES < total; ++k) r = fm1_flash_erase(address + k * FM1_FLASH_SECTOR_BYTES);
    /* one sector per write call */
    for (unsigned at = 0; !r && at < total; at += FM1_FLASH_SECTOR_BYTES) {
        unsigned n = total - at < FM1_FLASH_SECTOR_BYTES ? total - at : FM1_FLASH_SECTOR_BYTES;
        r = fm1_flash_write(address + at, buffer + at, n);
    }
    return r;
}

VD_SMALL static int store_ok(void) { return fm1_flash_size() >= (PREFS_SECTOR + 2) * FM1_FLASH_SECTOR_BYTES; }

VD_SMALL void vd_store_init(void) {}

VD_SMALL int vd_bank_load(unsigned bank)
{
    if (bank >= VD_BANKS) return -1;
    if (!store_ok()) { vd_bank_defaults(&vd); return 1; }
    unsigned sector; uint32_t generation;
    /* Read the payload before touching the live bank. */
    int r = newest(bank * 2, MAGIC_BANK, &sector, &generation, 1);
    if (r < 0) return r;
    if (r) { vd_bank_defaults(&vd); if (bank) { memset(vd.pat, 0, sizeof vd.pat);
             for (unsigned p = 0; p < VD_PATTERNS; ++p) vd_pattern_clear(&vd.pat[p]); } return 1; }
    unpack_bank(&vd, buffer + sizeof(struct header), loaded_version);
    return 0;
}
VD_SMALL int vd_bank_save(unsigned bank)
{
    if (bank >= VD_BANKS || !store_ok()) return -1;
    unsigned bytes = pack_bank(&vd, buffer + sizeof(struct header));
    return write_pair(bank * 2, MAGIC_BANK, bytes);
}
VD_SMALL int vd_prefs_save(void)
{
    if (!store_ok()) return -1;
    uint8_t *o = buffer + sizeof(struct header);
    memcpy(o, &vd_pref, sizeof vd_pref);
    return write_pair(PREFS_SECTOR, MAGIC_PREFS, sizeof vd_pref);
}
VD_SMALL int vd_prefs_load(void)
{
    if (!store_ok()) return 1;
    unsigned sector; uint32_t generation;
    int r = newest(PREFS_SECTOR, MAGIC_PREFS, &sector, &generation, 1);
    if (r) return r;
    vd_prefs p;
    memcpy(&p, buffer + sizeof(struct header), sizeof p);
    p.theme %= 13U; p.clock_out = p.clock_out ? 1 : 0;
    p.notes_out = p.notes_out ? 1 : 0; p.bank = p.bank < VD_BANKS ? p.bank : 0;
    p.channel = p.channel > 16 ? 0 : p.channel; p.apc = p.apc > 2 ? 0 : p.apc; p.song_mode = p.song_mode ? 1 : 0; p.sync = p.sync > 2 ? 2 : p.sync; p.thru = p.thru ? 1 : 0; p.ports &= 7U;
    vd_pref = p;
    return 0;
}
_Static_assert(sizeof(struct header) + VD_PATTERNS * (2 + (VD_PARTS * VD_STEPS * 9 + 7) / 8) + VD_PARTS * (VD_NSYN + 4) + VD_SLOTS * 7 + 14 + VD_SONG * 2 <= sizeof buffer, "bank record fits");
_Static_assert(PREFS_SECTOR + 2 <= 14, "user sectors");
