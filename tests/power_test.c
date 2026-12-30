#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include "power.h"

static int flush_calls;
static int flush_result;

static int fake_flush(block_device_t *device) {
    (void)device;
    ++flush_calls;
    return flush_result;
}
static int fake_write(block_device_t *device, uint64_t lba,
                      uint32_t count, const void *buffer) {
    (void)device; (void)lba; (void)count; (void)buffer;
    return 1;
}

int main(void) {
    block_device_t devices[3] = {0};

    assert(editek_power_flush_devices(NULL, 0));
    assert(!editek_power_flush_devices(NULL, 1));

    /* Read-only media do not require a flush callback. */
    devices[0].write = NULL;
    assert(editek_power_flush_devices(devices, 1));
    assert(flush_calls == 0);

    /* A writable disk without a flush implementation blocks power-off. */
    devices[0].write = fake_write;
    assert(!editek_power_flush_devices(devices, 1));
    assert(flush_calls == 0);

    /* Successful writable-device flush permits the transition. */
    devices[0].flush = fake_flush;
    flush_result = 1;
    assert(editek_power_flush_devices(devices, 1));
    assert(flush_calls == 1);

    /* A failed flush blocks the transition. */
    flush_result = 0;
    assert(!editek_power_flush_devices(devices, 1));
    assert(flush_calls == 2);

    /* Every writable disk is attempted even when an earlier flush fails. */
    devices[1].write = fake_write;
    devices[1].flush = fake_flush;
    devices[2].write = NULL;
    flush_result = 0;
    assert(!editek_power_flush_devices(devices, 3));
    assert(flush_calls == 4);

    puts("power flush tests passed");
    return 0;
}
