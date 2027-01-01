#include "install_filesystems.h"

#include "editekfs.h"
#include "fat32_format.h"

int editek_install_filesystems_prepare(block_device_t *esp_partition,
                                       block_device_t *system_partition,
                                       uint32_t esp_volume_id) {
    if (!esp_partition || !system_partition ||
        esp_partition == system_partition ||
        !esp_partition->read || !esp_partition->write ||
        !esp_partition->flush || !system_partition->read ||
        !system_partition->write || !system_partition->flush ||
        !esp_volume_id)
        return 0;

    /* Both operations are intentionally explicit and destructive. They run
       only after the caller has confirmed the exact target partitions. */
    if (!editek_fat32_format(esp_partition, esp_volume_id))
        return 0;
    if (!editekfs_install(system_partition))
        return 0;
    return 1;
}
