/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
 * VIBEMACHINE: the stock FM1 factory arrangements are not used (the stock
 * instrument stays silent), so this unit only keeps the entry points that
 * project.c and the browser simulator link against. Removing the tables frees about 5 KiB of Flash. */
#include "instrument.h"

const char *groove_factory_name(unsigned index) { (void)index; return ""; }

int groove_factory_build(unsigned index, struct groove_project *p)
{
    (void)index; (void)p;
    return GROOVE_PROJECT_INVALID;
}
