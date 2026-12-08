/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
 * VIBEMACHINE WAVE EDITION: the stock DX7 instrument stays linked but silent, so its 128
 * factory voices are replaced by one INIT VOICE. This frees about 10 KiB of
 * Flash and 16 KiB of RAM for the synthesizer. */
#include "fm_patch.h"

/* DX7 VMEM (packed) INIT VOICE: operators 6..1, then the global block. */
static const uint8_t init_voice[128] FM1_DSP_DATA = {
#define OP(level) 99,99,99,99, 99,0,0,0, 39,0,0, 0, 7<<3, 0, level, 1<<1, 0
    OP(0), OP(0), OP(0), OP(0), OP(0), OP(99),
#undef OP
    99,99,99,99, 50,50,50,50,   /* pitch EG */
    0, 1<<3, 35, 0, 0, 0, 1, 24, /* algorithm 1, osc sync, LFO, transpose C3 */
    'I','N','I','T',' ','V','O','I','C','E'
};
FM1_DSP_CODE const uint8_t *groove_fm_factory_raw(unsigned program)
{
    (void)program;
    return init_voice;
}
FM1_DSP_CODE void groove_fm_factory(uint8_t p[156], unsigned program)
{
    groove_fm_unpack(p, groove_fm_factory_raw(program));
}
