#ifndef EDITEK_POWER_H
#define EDITEK_POWER_H

#include <stddef.h>
#include "blockdev.h"

/* Flush every writable disk before a power transition.
 * Read-only devices need no cache flush. A writable device without a flush
 * callback is treated as an unsafe transition and causes failure.
 */
int editek_power_flush_devices(block_device_t *devices, size_t count);

#endif
