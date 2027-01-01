#include "partition.h"
#include <assert.h>
#include <stdint.h>
#include <string.h>

#define SECTORS 2048u
static uint8_t disk[SECTORS][BLOCKDEV_SECTOR_SIZE];
static int read_disk(block_device_t *d, uint64_t lba, uint32_t count, void *out) {
    (void)d;
    if (!out || !count || lba >= SECTORS || count > SECTORS - lba) return 0;
    memcpy(out, &disk[lba][0], (size_t)count * BLOCKDEV_SECTOR_SIZE);
    return 1;
}
static int write_disk(block_device_t *d, uint64_t lba, uint32_t count, const void *in) {
    (void)d;
    if (!in || !count || lba >= SECTORS || count > SECTORS - lba) return 0;
    memcpy(&disk[lba][0], in, (size_t)count * BLOCKDEV_SECTOR_SIZE);
    return 1;
}
static int flush_disk(block_device_t *d) { (void)d; return 1; }
static void put32(uint8_t *p, uint32_t value) {
    p[0]=(uint8_t)value; p[1]=(uint8_t)(value>>8);
    p[2]=(uint8_t)(value>>16); p[3]=(uint8_t)(value>>24);
}
static void put64(uint8_t *p, uint64_t value) {
    put32(p, (uint32_t)value); put32(p + 4, (uint32_t)(value >> 32));
}
static uint32_t crc32_test(const uint8_t *data, size_t length) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < length; ++i) {
        crc ^= data[i];
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ (0xEDB88320u & (uint32_t)-(int32_t)(crc & 1u));
    }
    return ~crc;
}

#define SPARSE_SECTOR_COUNT ((1ULL << 33) + 4096ULL)
static uint8_t sparse_data[4][BLOCKDEV_SECTOR_SIZE];
static uint64_t sparse_lbas[4];

static int sparse_read(block_device_t *device, uint64_t lba,
                       uint32_t count, void *buffer) {
    (void)device;
    if (!buffer || !count || lba >= SPARSE_SECTOR_COUNT ||
        count > SPARSE_SECTOR_COUNT - lba) return 0;
    uint8_t *out = (uint8_t *)buffer;
    for (uint32_t n = 0; n < count; ++n) {
        size_t slot = 0;
        while (slot < 4u && sparse_lbas[slot] != lba + n) ++slot;
        if (slot == 4u) return 0;
        memcpy(out + (size_t)n * BLOCKDEV_SECTOR_SIZE,
               sparse_data[slot], BLOCKDEV_SECTOR_SIZE);
    }
    return 1;
}

static int sparse_write(block_device_t *device, uint64_t lba,
                        uint32_t count, const void *buffer) {
    (void)device;
    if (!buffer || !count || lba >= SPARSE_SECTOR_COUNT ||
        count > SPARSE_SECTOR_COUNT - lba) return 0;
    const uint8_t *in = (const uint8_t *)buffer;
    for (uint32_t n = 0; n < count; ++n) {
        size_t slot = 0;
        while (slot < 4u && sparse_lbas[slot] != lba + n) ++slot;
        if (slot == 4u) return 0;
        memcpy(sparse_data[slot],
               in + (size_t)n * BLOCKDEV_SECTOR_SIZE,
               BLOCKDEV_SECTOR_SIZE);
    }
    return 1;
}

static int sparse_flush(block_device_t *device) {
    (void)device;
    return 1;
}


static void test_editek_system_volume_identification(void) {
    mbr_partition_t partition = {0};
    static const uint8_t system_guid[16] = {
        0x49u, 0x44u, 0x45u, 0x7Du, 0x45u, 0x54u, 0x4Fu, 0x4Bu,
        0x53u, 0x45u, 0x44u, 0x59u, 0x54u, 0x45u, 0x4Bu, 0x01u
    };
    memcpy(partition.gpt_type_guid, system_guid, sizeof(system_guid));
    assert(!partition_is_editek_system_volume(&partition));
    partition.is_gpt = 1u;
    assert(partition_is_editek_system_volume(&partition));
    partition.gpt_type_guid[15] ^= 0x01u;
    assert(!partition_is_editek_system_volume(&partition));
    partition.gpt_type_guid[15] ^= 0x01u;
    partition.is_gpt = 0u;
    partition.type = 0x83u;
    assert(!partition_is_editek_system_volume(&partition));
}

static void test_efi_system_partition_identification(void) {
    block_device_t diskdev = {"mock", SECTORS, read_disk, write_disk, flush_disk, 0};
    mbr_partition_t entries[4];
    memset(disk, 0, sizeof(disk));
    disk[0][510] = 0x55u; disk[0][511] = 0xAAu;
    disk[0][446u + 4u] = 0xEFu;
    put32(disk[0] + 446u + 8u, 10u);
    put32(disk[0] + 446u + 12u, 40u);
    assert(partition_scan_mbr(&diskdev, entries, 4u) == 1u);
    assert(partition_is_efi_system_partition(&entries[0]));
    entries[0].type = 0x0Cu;
    assert(!partition_is_efi_system_partition(&entries[0]));

    memset(disk, 0, sizeof(disk));
    disk[0][510] = 0x55u; disk[0][511] = 0xAAu;
    disk[0][446u + 4u] = 0xEEu;
    put32(disk[0] + 446u + 8u, 1u);
    put32(disk[0] + 446u + 12u, SECTORS - 1u);
    uint8_t *header = disk[1];
    memcpy(header, "EFI PART", 8u);
    put32(header + 8u, 0x00010000u);
    put32(header + 12u, 92u);
    put64(header + 24u, 1u);
    put64(header + 32u, SECTORS - 1u);
    put64(header + 40u, 34u);
    put64(header + 48u, SECTORS - 34u);
    put64(header + 72u, 2u);
    put32(header + 80u, 1u);
    put32(header + 84u, 128u);
    uint8_t *entry = disk[2];
    static const uint8_t efi_guid[16] = {
        0x28u, 0x73u, 0x2Au, 0xC1u, 0x1Fu, 0xF8u, 0xD2u, 0x11u,
        0xBAu, 0x4Bu, 0x00u, 0xA0u, 0xC9u, 0x3Eu, 0xC9u, 0x3Bu
    };
    memcpy(entry, efi_guid, sizeof(efi_guid));
    entry[16] = 0x5Au;
    put64(entry + 32u, 40u);
    put64(entry + 40u, 79u);
    put32(header + 88u, crc32_test(entry, 128u));
    put32(header + 16u, crc32_test(header, 92u));
    assert(partition_scan(&diskdev, entries, 4u) == 1u);
    assert(entries[0].is_gpt == 1u);
    assert(partition_is_efi_system_partition(&entries[0]));
    entry[0] ^= 0x01u;
    put32(header + 88u, crc32_test(entry, 128u));
    put32(header + 16u, 0u);
    put32(header + 16u, crc32_test(header, 92u));
    assert(partition_scan(&diskdev, entries, 4u) == 1u);
    assert(!partition_is_efi_system_partition(&entries[0]));
}

static void test_gpt_64bit_partition_offsets(void) {
    const uint64_t partition_start = (1ULL << 32) + 100u;
    const uint64_t partition_sectors = 64u;
    block_device_t large_disk = {
        "sparse-large-disk", SPARSE_SECTOR_COUNT,
        sparse_read, sparse_write, sparse_flush, 0
    };
    partition_blockdev_t view = {0};
    mbr_partition_t found[4];
    uint8_t payload[BLOCKDEV_SECTOR_SIZE];
    uint8_t recovered[BLOCKDEV_SECTOR_SIZE];

    memset(sparse_data, 0, sizeof(sparse_data));
    sparse_lbas[0] = 0u;
    sparse_lbas[1] = 1u;
    sparse_lbas[2] = 2u;
    sparse_lbas[3] = partition_start + 7u;

    /* Protective MBR. */
    sparse_data[0][510] = 0x55u;
    sparse_data[0][511] = 0xAAu;
    sparse_data[0][446u + 4u] = 0xEEu;
    put32(sparse_data[0] + 446u + 8u, 1u);
    put32(sparse_data[0] + 446u + 12u, 0xFFFFFFFFu);

    /* Primary GPT header and one partition whose start exceeds 32-bit LBA. */
    uint8_t *header = sparse_data[1];
    memcpy(header, "EFI PART", 8u);
    put32(header + 8u, 0x00010000u);
    put32(header + 12u, 92u);
    put64(header + 24u, 1u);
    put64(header + 32u, SPARSE_SECTOR_COUNT - 1u);
    put64(header + 40u, 34u);
    put64(header + 48u, SPARSE_SECTOR_COUNT - 34u);
    put64(header + 72u, 2u);
    put32(header + 80u, 1u);
    put32(header + 84u, 128u);

    uint8_t *entry = sparse_data[2];
    entry[0] = 0xA5u;
    entry[16] = 0x5Au;
    put64(entry + 32u, partition_start);
    put64(entry + 40u, partition_start + partition_sectors - 1u);
    put32(header + 88u, crc32_test(entry, 128u));
    put32(header + 16u, crc32_test(header, 92u));

    memset(payload, 0xC7, sizeof(payload));
    memcpy(sparse_data[3], payload, sizeof(payload));

    assert(partition_scan(&large_disk, found, 4u) == 1u);
    assert(found[0].start_lba == partition_start);
    assert(found[0].sector_count == partition_sectors);
    assert(partition_view_init(&view, &large_disk, found[0].start_lba,
                               found[0].sector_count));
    assert(view.device.sector_count == partition_sectors);
    assert(blockdev_read(&view.device, 7u, 1u, recovered));
    assert(memcmp(payload, recovered, sizeof(payload)) == 0);

    /* Writes and flushes must preserve the same 64-bit parent offset. */
    memset(payload, 0x3Du, sizeof(payload));
    assert(blockdev_write(&view.device, 7u, 1u, payload));
    assert(memcmp(payload, sparse_data[3], sizeof(payload)) == 0);
    assert(blockdev_flush(&view.device));
    memset(recovered, 0, sizeof(recovered));
    assert(blockdev_read(&view.device, 7u, 1u, recovered));
    assert(memcmp(payload, recovered, sizeof(payload)) == 0);
}

int main(void) {
    test_editek_system_volume_identification();
    block_device_t diskdev = {"mock", SECTORS, read_disk, write_disk, flush_disk, 0};
    mbr_partition_t entries[PARTITION_MAX_ENTRIES];
    partition_blockdev_t view;
    uint8_t data[BLOCKDEV_SECTOR_SIZE], out[BLOCKDEV_SECTOR_SIZE];

    memset(disk, 0, sizeof(disk));
    disk[0][510] = 0x55; disk[0][511] = 0xAA;
    disk[0][446 + 4] = 0x7F;
    put32(&disk[0][446 + 8], 10);
    put32(&disk[0][446 + 12], 20);
    disk[0][462 + 4] = 0x83;
    put32(&disk[0][462 + 8], 30);
    put32(&disk[0][462 + 12], 40);

    assert(partition_scan_mbr(&diskdev, entries, 4) == 2);
    assert(entries[0].start_lba == 10 && entries[0].sector_count == 20);
    assert(entries[1].start_lba == 30 && entries[1].sector_count == 40);
    assert(partition_view_init(&view, &diskdev, entries[0].start_lba,
                               entries[0].sector_count));

    memset(data, 0xA5, sizeof(data));
    assert(blockdev_write(&view.device, 0, 1, data));
    assert(disk[10][0] == 0xA5);
    assert(disk[0][510] == 0x55 && disk[0][511] == 0xAA);
    memset(out, 0, sizeof(out));
    assert(blockdev_read(&view.device, 0, 1, out));
    assert(memcmp(data, out, sizeof(data)) == 0);
    assert(!blockdev_read(&view.device, 20, 1, out));
    assert(!blockdev_write(&view.device, 19, 2, data));
    assert(blockdev_flush(&view.device));

    /* Read-only partition views work without parent write/flush callbacks. */
    block_device_t read_only_parent = diskdev;
    read_only_parent.write = NULL;
    read_only_parent.flush = NULL;
    assert(partition_view_init_read_only(&view, &read_only_parent, 10, 20));
    assert(view.device.write == 0);
    memset(out, 0, sizeof(out));
    assert(blockdev_read(&view.device, 0, 1, out));
    assert(memcmp(out, disk[10], sizeof(out)) == 0);
    memset(data, 0x5A, sizeof(data));
    assert(!blockdev_write(&view.device, 0, 1, data));
    assert(blockdev_flush(&view.device));
    assert(disk[10][0] == 0xA5);
    assert(!partition_view_init_read_only(&view, &read_only_parent,
                                          SECTORS - 10u, 20u));
    assert(!partition_view_init_read_only(&view, &read_only_parent, 0u, 10u));
    assert(!partition_view_init_read_only(&view, &read_only_parent, 10u, 0u));

    assert(!partition_view_init(&view, &diskdev, SECTORS - 10u, 20));
    assert(!partition_view_init(&view, &diskdev, 0, 10));

    put32(&disk[0][446 + 8], SECTORS - 10u);
    put32(&disk[0][446 + 12], 20);
    assert(partition_scan_mbr(&diskdev, entries, 4) == 0);

    /* Validate every MBR slot even when the caller can store only one.
       A later malformed entry must not leave a partial result behind. */
    memset(disk, 0, sizeof(disk));
    disk[0][510] = 0x55; disk[0][511] = 0xAA;
    disk[0][446 + 4] = 0x83;
    put32(&disk[0][446 + 8], 10);
    put32(&disk[0][446 + 12], 10);
    disk[0][462 + 4] = 0x83;
    put32(&disk[0][462 + 8], SECTORS - 10u);
    put32(&disk[0][462 + 12], 20);
    memset(entries, 0xA5, sizeof(entries));
    assert(partition_scan_mbr(&diskdev, entries, 1) == 0);
    assert(entries[0].type == 0 && entries[0].start_lba == 0 &&
           entries[0].sector_count == 0);

    disk[0][510] = 0;
    assert(partition_scan_mbr(&diskdev, entries, 4) == 0);

    /* Extended MBR partitions expose bounded logical partitions via EBRs. */
    memset(disk, 0, sizeof(disk));
    disk[0][510] = 0x55; disk[0][511] = 0xAA;
    disk[0][446 + 4] = 0x83;
    put32(&disk[0][446 + 8], 10);
    put32(&disk[0][446 + 12], 10);
    disk[0][462 + 4] = 0x0F;
    put32(&disk[0][462 + 8], 40);
    put32(&disk[0][462 + 12], 50);
    disk[40][510] = 0x55; disk[40][511] = 0xAA;
    disk[40][446 + 4] = 0x83;
    put32(&disk[40][446 + 8], 1);
    put32(&disk[40][446 + 12], 10);
    disk[40][462 + 4] = 0x0F;
    put32(&disk[40][462 + 8], 20);
    put32(&disk[40][462 + 12], 30);
    disk[60][510] = 0x55; disk[60][511] = 0xAA;
    disk[60][446 + 4] = 0x83;
    put32(&disk[60][446 + 8], 1);
    put32(&disk[60][446 + 12], 15);
    assert(partition_scan_mbr(&diskdev, entries, 4) == 3);
    assert(entries[0].start_lba == 10 && entries[0].sector_count == 10);
    assert(entries[1].start_lba == 41 && entries[1].sector_count == 10);
    assert(entries[2].start_lba == 61 && entries[2].sector_count == 15);

    /* A logical extent outside its extended container invalidates the scan. */
    put32(&disk[60][446 + 12], 40);
    memset(entries, 0xA5, sizeof(entries));
    assert(partition_scan_mbr(&diskdev, entries, 1) == 0);
    assert(entries[0].type == 0 && entries[0].start_lba == 0 &&
           entries[0].sector_count == 0);

    /* EBR cycles are rejected rather than traversed indefinitely. */
    put32(&disk[60][446 + 12], 15);
    disk[60][462 + 4] = 0x0F;
    put32(&disk[60][462 + 8], 20); /* Points back to this same EBR. */
    put32(&disk[60][462 + 12], 30);
    memset(entries, 0xA5, sizeof(entries));
    assert(partition_scan_mbr(&diskdev, entries, 4) == 0);
    assert(entries[0].type == 0 && entries[0].start_lba == 0 &&
           entries[0].sector_count == 0);

    /* EBR links cannot escape the declared extended partition. */
    put32(&disk[60][462 + 8], 60);
    put32(&disk[60][462 + 12], 10);
    assert(partition_scan_mbr(&diskdev, entries, 4) == 0);
    put32(&disk[60][462 + 8], 0);
    put32(&disk[60][462 + 12], 0);
    disk[60][510] = 0;
    assert(partition_scan_mbr(&diskdev, entries, 4) == 0);
    disk[60][510] = 0x55;

    /* Multiple extended containers are rejected as ambiguous. */
    disk[0][478 + 4] = 0x0F;
    put32(&disk[0][478 + 8], 100);
    put32(&disk[0][478 + 12], 10);
    assert(partition_scan_mbr(&diskdev, entries, 4) == 0);
    memset(&disk[0][478], 0, 16);

    /* Primary data partitions may not overlap the extended container. */
    put32(&disk[0][446 + 8], 50);
    put32(&disk[0][446 + 12], 10);
    assert(partition_scan_mbr(&diskdev, entries, 4) == 0);

    /* Valid GPT with a protective MBR and one usable partition. */
    memset(disk, 0, sizeof(disk));
    disk[0][510] = 0x55; disk[0][511] = 0xAA;
    disk[0][446 + 4] = 0xEE;
    put32(&disk[0][446 + 8], 1);
    put32(&disk[0][446 + 12], SECTORS - 1);
    uint8_t *header = disk[1];
    memcpy(header, "EFI PART", 8);
    put32(header + 8, 0x00010000u);
    put32(header + 12, 92);
    put64(header + 24, 1);
    put64(header + 32, SECTORS - 1);
    put64(header + 40, 34);
    put64(header + 48, 100);
    put64(header + 72, 2);
    put32(header + 80, 4);
    put32(header + 84, 128);
    uint8_t *entry = disk[2];
    entry[0] = 0xA2; /* non-empty type GUID */
    entry[16] = 0xB3; /* unique GUID */
    put64(entry + 32, 40);
    put64(entry + 40, 79);
    put32(header + 88, crc32_test(&disk[2][0], 4u * 128u));
    put32(header + 16, crc32_test(header, 92));
    assert(partition_scan(&diskdev, entries, 4) == 1);
    assert(entries[0].start_lba == 40 && entries[0].sector_count == 40);

    /* A primary GPT must not advertise its backup header as usable space. */
    put64(header + 48u, SECTORS - 1u);
    put32(header + 16u, 0u);
    put32(header + 16u, crc32_test(header, 92u));
    assert(partition_scan(&diskdev, entries, 4u) == 0u);
    /* The backup entry array is also reserved, not just its header sector. */
    put64(header + 48u, SECTORS - 2u);
    put32(header + 16u, 0u);
    put32(header + 16u, crc32_test(header, 92u));
    assert(partition_scan(&diskdev, entries, 4u) == 0u);
    put64(header + 48u, 100u);
    put32(header + 16u, 0u);
    put32(header + 16u, crc32_test(header, 92u));
    assert(partition_scan(&diskdev, entries, 4u) == 1u);

    /* A second invalid GPT entry is still checked with output capacity one. */
    uint8_t *bad_entry = &disk[2][128];
    bad_entry[0] = 0xC4;
    bad_entry[16] = 0xD5;
    put64(bad_entry + 32, 90);
    put64(bad_entry + 40, 110);
    put32(header + 88, crc32_test(&disk[2][0], 4u * 128u));
    put32(header + 16, 0);
    put32(header + 16, crc32_test(header, 92));
    memset(entries, 0xA5, sizeof(entries));
    assert(partition_scan(&diskdev, entries, 1) == 0);
    assert(entries[0].type == 0 && entries[0].start_lba == 0 &&
           entries[0].sector_count == 0);
    memset(bad_entry, 0, 128);
    put32(header + 88, crc32_test(&disk[2][0], 4u * 128u));
    put32(header + 16, 0);
    put32(header + 16, crc32_test(header, 92));
    assert(partition_scan(&diskdev, entries, 4) == 1);
    assert(entries[0].start_lba == 40 && entries[0].sector_count == 40);
    assert(partition_view_init(&view, &diskdev, entries[0].start_lba,
                               entries[0].sector_count));

    header[16] ^= 0x01u;
    assert(partition_scan(&diskdev, entries, 4) == 0);
    header[16] ^= 0x01u;
    disk[2][0] ^= 0x01u;
    assert(partition_scan(&diskdev, entries, 4) == 0);
    disk[2][0] ^= 0x01u;

    /* A valid backup GPT must recover partitions if the primary is damaged. */
    memcpy(&disk[SECTORS - 2u][0], &disk[2][0], BLOCKDEV_SECTOR_SIZE);
    uint8_t *backup = disk[SECTORS - 1u];
    memcpy(backup, header, BLOCKDEV_SECTOR_SIZE);
    put64(backup + 24, SECTORS - 1u);
    put64(backup + 32, 1u);
    put64(backup + 72, SECTORS - 2u);
    put32(backup + 16, 0u);
    put32(backup + 16, crc32_test(backup, 92u));

    header[16] ^= 0x01u;
    assert(partition_scan(&diskdev, entries, 4) == 1);
    assert(entries[0].start_lba == 40 && entries[0].sector_count == 40);
    header[16] ^= 0x01u;
    header[0] ^= 0x01u;
    assert(partition_scan(&diskdev, entries, 4) == 1);
    header[0] ^= 0x01u;

    backup[16] ^= 0x01u;
    header[16] ^= 0x01u;
    assert(partition_scan(&diskdev, entries, 4) == 0);

    /* Backup GPT arrays must immediately precede the backup header. */
    backup[16] ^= 0x01u; /* Restore its valid header checksum. */
    put64(backup + 72, SECTORS - 3u);
    put32(backup + 16, 0u);
    put32(backup + 16, crc32_test(backup, 92u));
    assert(partition_scan(&diskdev, entries, 4) == 0);

    /* The backup header must point back to the primary header at LBA 1. */
    put64(backup + 72, SECTORS - 2u);
    put64(backup + 32, 2u);
    put32(backup + 16, 0u);
    put32(backup + 16, crc32_test(backup, 92u));
    assert(partition_scan(&diskdev, entries, 4) == 0);

    put64(backup + 32, 1u);
    put32(backup + 16, 0u);
    put32(backup + 16, crc32_test(backup, 92u));
    assert(partition_scan(&diskdev, entries, 4) == 1);

    /* The public scan capacity supports the full 128-entry EBR bound. */
    memset(disk, 0, sizeof(disk));
    disk[0][510] = 0x55u; disk[0][511] = 0xAAu;
    disk[0][446u + 4u] = 0x0Fu;
    put32(&disk[0][446u + 8u], 40u);
    put32(&disk[0][446u + 12u], 2000u);
    for (uint32_t i = 0; i < PARTITION_MAX_ENTRIES; ++i) {
        uint32_t ebr_lba = 40u + i * 10u;
        uint8_t *ebr = disk[ebr_lba];
        ebr[510] = 0x55u; ebr[511] = 0xAAu;
        ebr[446u + 4u] = 0x83u;
        put32(ebr + 446u + 8u, 1u);
        put32(ebr + 446u + 12u, 5u);
        if (i + 1u < PARTITION_MAX_ENTRIES) {
            uint32_t next_relative = (i + 1u) * 10u;
            ebr[462u + 4u] = 0x0Fu;
            put32(ebr + 462u + 8u, next_relative);
            put32(ebr + 462u + 12u, 2000u - next_relative);
        }
    }
    assert(partition_scan_mbr(&diskdev, entries, PARTITION_MAX_ENTRIES) ==
           PARTITION_MAX_ENTRIES);
    for (uint32_t i = 0; i < PARTITION_MAX_ENTRIES; ++i) {
        assert(entries[i].start_lba == 41u + i * 10u);
        assert(entries[i].sector_count == 5u);
    }
    assert(partition_scan_mbr(&diskdev, entries, 1u) == 1u);
    uint8_t *last_ebr =
        &disk[40u + (PARTITION_MAX_ENTRIES - 1u) * 10u][0];
    put32(last_ebr + 446u + 12u, SECTORS);
    memset(entries, 0xA5, sizeof(entries));
    assert(partition_scan_mbr(&diskdev, entries, 1u) == 0u);
    assert(entries[0].type == 0u && entries[0].start_lba == 0u &&
           entries[0].sector_count == 0u);

    /* GPT entry arrays are also accepted at their full 128-entry bound. */
    memset(disk, 0, sizeof(disk));
    disk[0][510] = 0x55u; disk[0][511] = 0xAAu;
    disk[0][446u + 4u] = 0xEEu;
    put32(disk[0] + 446u + 8u, 1u);
    put32(disk[0] + 446u + 12u, SECTORS - 1u);
    header = disk[1];
    memcpy(header, "EFI PART", 8u);
    put32(header + 8u, 0x00010000u);
    put32(header + 12u, 92u);
    put64(header + 24u, 1u);
    put64(header + 32u, SECTORS - 1u);
    put64(header + 40u, 34u);
    put64(header + 48u, 1900u);
    put64(header + 72u, 2u);
    put32(header + 80u, PARTITION_MAX_ENTRIES);
    put32(header + 84u, 128u);
    uint8_t *gpt_array =
        (uint8_t *)disk + 2u * BLOCKDEV_SECTOR_SIZE;
    for (uint32_t i = 0; i < PARTITION_MAX_ENTRIES; ++i) {
        uint8_t *gpt_entry = gpt_array + i * 128u;
        gpt_entry[0] = 1u;
        gpt_entry[16] = (uint8_t)(i + 1u);
        uint64_t first = 40u + (uint64_t)i * 10u;
        put64(gpt_entry + 32u, first);
        put64(gpt_entry + 40u, first + 4u);
    }
    put32(header + 88u,
          crc32_test(gpt_array, PARTITION_MAX_ENTRIES * 128u));
    put32(header + 16u, crc32_test(header, 92u));
    assert(partition_scan(&diskdev, entries, PARTITION_MAX_ENTRIES) ==
           PARTITION_MAX_ENTRIES);
    for (uint32_t i = 0; i < PARTITION_MAX_ENTRIES; ++i) {
        assert(entries[i].start_lba == 40u + (uint64_t)i * 10u);
        assert(entries[i].sector_count == 5u);
    }

    /* A small output buffer must not hide a malformed final GPT entry. */
    assert(partition_scan(&diskdev, entries, 1u) == 1u);
    uint8_t *last_entry =
        gpt_array + (PARTITION_MAX_ENTRIES - 1u) * 128u;
    put64(last_entry + 40u, 2000u);
    put32(header + 88u,
          crc32_test(&disk[2][0], PARTITION_MAX_ENTRIES * 128u));
    put32(header + 16u, 0u);
    put32(header + 16u, crc32_test(header, 92u));
    memset(entries, 0xA5, sizeof(entries));
    assert(partition_scan(&diskdev, entries, 1u) == 0u);
    assert(entries[0].type == 0u && entries[0].start_lba == 0u &&
           entries[0].sector_count == 0u);
    test_efi_system_partition_identification();
    test_gpt_64bit_partition_offsets();
    return 0;
}
