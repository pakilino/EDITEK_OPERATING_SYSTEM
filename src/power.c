#include "power.h"

int editek_power_flush_devices(block_device_t *devices, size_t count) {
    if (count && !devices) return 0;
    int success = 1;
    for (size_t i = 0; i < count; ++i) {
        block_device_t *device = &devices[i];
        if (!device->write) continue;
        if (!device->flush || !blockdev_flush(device)) success = 0;
    }
    return success;
}
