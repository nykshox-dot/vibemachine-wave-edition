/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
 * VIBEMACHINE: the stock sample bank is not used (VIBEMACHINE synthesizes
 * every sound), so it is neither validated at boot nor accepted from the
 * browser. Keeps the entry points the engine and transfer.c link against. */
#include "instrument.h"

void groove_samples_init(void) {}
void groove_samples_poll(void) {}
unsigned groove_samples_status(void) { return 0; }   /* empty */
unsigned groove_samples_size(void) { return 0; }
int groove_samples_begin(unsigned bytes) { (void)bytes; return GROOVE_PROJECT_INVALID; }
int groove_samples_write(unsigned offset, const uint8_t *data, unsigned bytes) { (void)offset; (void)data; (void)bytes; return GROOVE_PROJECT_INVALID; }
int groove_samples_finish(void) { return GROOVE_PROJECT_INVALID; }
void groove_samples_cancel(void) {}
int groove_samples_read(unsigned offset, uint8_t *data, unsigned bytes) { (void)offset; (void)data; (void)bytes; return GROOVE_PROJECT_INVALID; }
