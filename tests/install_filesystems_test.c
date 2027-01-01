#include "install_filesystems.h"
#include "fat32.h"
#include "editekfs.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ESP_SECTORS 1048576u
#define SYSTEM_SECTORS 131072u
#define SLOT_COUNT 2200u
typedef struct {
    uint64_t lba[SLOT_COUNT];
    uint8_t data[SLOT_COUNT][512];
    size_t used;
} sparse_disk_t;

static int sparse_read(block_device_t *d, uint64_t lba, uint32_t count,
                       void *buffer) {
    sparse_disk_t *s = d->context;
    uint8_t *out = buffer;
    if (!buffer || !count || lba >= d->sector_count ||
        count > d->sector_count - lba) return 0;
    for (uint32_t n = 0; n < count; ++n) {
        memset(out + (size_t)n * 512u, 0, 512u);
        for (size_t i = 0; i < s->used; ++i)
            if (s->lba[i] == lba + n) {
                memcpy(out + (size_t)n * 512u, s->data[i], 512u);
                break;
            }
    }
    return 1;
}
static int sparse_write(block_device_t *d, uint64_t lba, uint32_t count,
                         const void *buffer) {
    sparse_disk_t *s = d->context;
    const uint8_t *in = buffer;
    if (!buffer || !count || lba >= d->sector_count ||
        count > d->sector_count - lba) return 0;
    for (uint32_t n = 0; n < count; ++n) {
        size_t i = 0;
        while (i < s->used && s->lba[i] != lba + n) ++i;
        if (i == s->used) {
            if (s->used == SLOT_COUNT) return 0;
            s->lba[i] = lba + n;
            ++s->used;
        }
        memcpy(s->data[i], in + (size_t)n * 512u, 512u);
    }
    return 1;
}
static int sparse_flush(block_device_t *d) { (void)d; return 1; }

static void test_prepare_both_partitions(void) {
    sparse_disk_t *esp_store = calloc(1, sizeof(*esp_store));
    sparse_disk_t *sys_store = calloc(1, sizeof(*sys_store));
    assert(esp_store && sys_store);
    block_device_t esp = {"esp", ESP_SECTORS, sparse_read,
                          sparse_write, sparse_flush, esp_store};
    block_device_t system = {"system", SYSTEM_SECTORS, sparse_read,
                             sparse_write, sparse_flush, sys_store};
    assert(editek_install_filesystems_prepare(&esp, &system, 0xED170101u));

    fat32_fs_t fat;
    assert(fat32_mount(&fat, &esp));
    assert(fat.fat_count == 2u && fat.root_cluster == 2u);

    assert(editekfs_mount(&system));
    assert(editekfs_is_mounted());
    editekfs_node_t root;
    assert(editekfs_read_node(0u, &root));
    assert(root.type == 1u && strcmp(root.name, "EDITEK") == 0);

    free(esp_store);
    free(sys_store);
}
static void test_rejects_unsafe_arguments_before_writes(void) {
    sparse_disk_t *store = calloc(1, sizeof(*store));
    assert(store);
    block_device_t disk = {"mock", ESP_SECTORS, sparse_read,
                           sparse_write, sparse_flush, store};
    assert(!editek_install_filesystems_prepare(&disk, &disk, 1u));
    assert(store->used == 0u);
    assert(!editek_install_filesystems_prepare(&disk, &disk, 0u));
    assert(store->used == 0u);
    free(store);
}
int main(void) {
    test_prepare_both_partitions();
    test_rejects_unsafe_arguments_before_writes();
    puts("EDITEK INSTALL FILESYSTEM PREPARATION TEST: PASS");
    return 0;
}
