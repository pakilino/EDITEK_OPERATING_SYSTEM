#include "fat32_format.h"
#include "fat32.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TEST_SECTORS 1048576u
#define MAX_STORED 2200u
typedef struct {
    uint64_t lba[MAX_STORED];
    uint8_t data[MAX_STORED][512];
    size_t used;
    unsigned writes, flushes;
    unsigned fail_write, fail_flush;
} mock_t;

static int mock_read(block_device_t *d, uint64_t lba, uint32_t count,
                     void *buffer) {
    mock_t *m = d->context;
    uint8_t *out = buffer;
    if (!buffer || !count || lba >= d->sector_count ||
        count > d->sector_count - lba) return 0;
    for (uint32_t n = 0; n < count; ++n) {
        memset(out + (size_t)n * 512u, 0, 512u);
        for (size_t i = 0; i < m->used; ++i)
            if (m->lba[i] == lba + n) {
                memcpy(out + (size_t)n * 512u, m->data[i], 512u);
                break;
            }
    }
    return 1;
}
static int mock_write(block_device_t *d, uint64_t lba, uint32_t count,
                      const void *buffer) {
    mock_t *m = d->context;
    const uint8_t *in = buffer;
    ++m->writes;
    if (m->fail_write && m->writes == m->fail_write) return 0;
    if (!buffer || !count || lba >= d->sector_count ||
        count > d->sector_count - lba) return 0;
    for (uint32_t n = 0; n < count; ++n) {
        size_t i = 0;
        while (i < m->used && m->lba[i] != lba + n) ++i;
        if (i == m->used) {
            if (m->used == MAX_STORED) return 0;
            m->lba[i] = lba + n;
            ++m->used;
        }
        memcpy(m->data[i], in + (size_t)n * 512u, 512u);
    }
    return 1;
}
static int mock_flush(block_device_t *d) {
    mock_t *m = d->context;
    ++m->flushes;
    return !(m->fail_flush && m->flushes == m->fail_flush);
}
static uint32_t le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static void test_format_mount_and_contents(void) {
    mock_t *m = calloc(1, sizeof(*m));
    assert(m);
    block_device_t d = {"mock-fat32", TEST_SECTORS, mock_read,
                        mock_write, mock_flush, m};
    fat32_fs_t fs;
    assert(editek_fat32_format(&d, 0xED170001u));
    assert(m->flushes >= 2u);
    uint8_t boot[512] __attribute__((aligned(2)));
    assert(mock_read(&d, 0u, 1u, boot));
    assert(boot[510] == 0x55u && boot[511] == 0xAAu);
    assert(le32(boot + 32u) == TEST_SECTORS);
    assert(le32(boot + 36u) > 0u);
    assert(fat32_mount(&fs, &d));
    assert(fs.root_cluster == 2u && fs.fat_count == 2u);
    free(m);
}
static void test_rejects_small_and_missing_flush_without_writes(void) {
    mock_t *m = calloc(1, sizeof(*m));
    assert(m);
    block_device_t d = {"small", 65536u, mock_read, mock_write,
                        mock_flush, m};
    assert(!editek_fat32_format(&d, 1u));
    assert(m->writes == 0u);
    d.sector_count = TEST_SECTORS;
    d.flush = 0;
    assert(!editek_fat32_format(&d, 1u));
    assert(m->writes == 0u);
    free(m);
}
static void test_failure_never_commits_valid_boot_sector(void) {
    for (unsigned fail_index = 0u; fail_index < 10u; ++fail_index) {
        unsigned fail = fail_index < 8u ? fail_index + 1u :
                        (fail_index == 8u ? 2059u : 2060u);
        mock_t *m = calloc(1, sizeof(*m));
        assert(m);
        block_device_t d = {"mock-fat32-fail", TEST_SECTORS, mock_read,
                            mock_write, mock_flush, m};
        m->fail_write = fail;
        int formatted = editek_fat32_format(&d, 0xED170002u);
        if (formatted) fprintf(stderr, "unexpected format success at injected write %u (actual writes %u)\\n", fail, m->writes);
        assert(!formatted);
        uint8_t boot[512] __attribute__((aligned(2)));
        assert(mock_read(&d, 0u, 1u, boot));
        assert(boot[510] != 0x55u || boot[511] != 0xAAu);
        free(m);
    }
    for (unsigned fail = 1u; fail <= 2u; ++fail) {
        mock_t *m = calloc(1, sizeof(*m));
        assert(m);
        block_device_t d = {"mock-fat32-flush-fail", TEST_SECTORS,
                            mock_read, mock_write, mock_flush, m};
        m->fail_flush = fail;
        assert(!editek_fat32_format(&d, 0xED170003u));
        uint8_t boot[512] __attribute__((aligned(2)));
        assert(mock_read(&d, 0u, 1u, boot));
        assert(boot[510] != 0x55u || boot[511] != 0xAAu);
        free(m);
    }
}
int main(void) {
    test_format_mount_and_contents();
    test_rejects_small_and_missing_flush_without_writes();
    test_failure_never_commits_valid_boot_sector();
    puts("EDITEK FAT32 FORMAT TEST: PASS");
    return 0;
}
