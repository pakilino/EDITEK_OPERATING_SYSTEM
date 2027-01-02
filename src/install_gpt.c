#include "install_gpt.h"

#include <stddef.h>
#include <stdint.h>

#define GPT_HEADER_SIZE 92u
#define GPT_ENTRY_COUNT 128u
#define GPT_ENTRY_SIZE 128u
#define GPT_ENTRY_BYTES (GPT_ENTRY_COUNT * GPT_ENTRY_SIZE)
#define GPT_ENTRY_SECTORS 32u

static void gpt_zero(void *destination, size_t size) {
    uint8_t *bytes = (uint8_t *)destination;
    for (size_t i = 0; i < size; ++i) bytes[i] = 0;
}
static void gpt_copy(void *destination, const void *source, size_t size) {
    uint8_t *out = (uint8_t *)destination;
    const uint8_t *in = (const uint8_t *)source;
    for (size_t i = 0; i < size; ++i) out[i] = in[i];
}
static int gpt_equal(const void *left, const void *right, size_t size) {
    const uint8_t *a = (const uint8_t *)left;
    const uint8_t *b = (const uint8_t *)right;
    for (size_t i = 0; i < size; ++i) if (a[i] != b[i]) return 0;
    return 1;
}

/* One installer invocation at a time; retain the exact prior GPT metadata so
   a reported write/flush/readback failure can restore the previous table. */
static uint8_t old_primary_entries[GPT_ENTRY_BYTES] __attribute__((aligned(2)));
static uint8_t old_backup_entries[GPT_ENTRY_BYTES] __attribute__((aligned(2)));
static uint8_t old_mbr[BLOCKDEV_SECTOR_SIZE] __attribute__((aligned(2)));
static uint8_t old_primary_header[BLOCKDEV_SECTOR_SIZE] __attribute__((aligned(2)));
static uint8_t old_backup_header[BLOCKDEV_SECTOR_SIZE] __attribute__((aligned(2)));
static uint8_t gpt_entries_work[GPT_ENTRY_BYTES] __attribute__((aligned(2)));
static uint8_t gpt_verify_work[GPT_ENTRY_BYTES] __attribute__((aligned(2)));

static void put_le32(uint8_t *p, uint32_t v) {
    p[0]=(uint8_t)v; p[1]=(uint8_t)(v>>8); p[2]=(uint8_t)(v>>16); p[3]=(uint8_t)(v>>24);
}
static void put_le64(uint8_t *p, uint64_t v) {
    put_le32(p,(uint32_t)v); put_le32(p+4,(uint32_t)(v>>32));
}
static uint32_t crc32_bytes(const uint8_t *p, size_t n) {
    uint32_t crc=0xFFFFFFFFu;
    for (size_t i=0;i<n;++i) {
        crc^=p[i];
        for (unsigned b=0;b<8;++b)
            crc=(crc>>1)^(0xEDB88320u & (uint32_t)-(int32_t)(crc&1u));
    }
    return ~crc;
}
static int guid_valid(const uint8_t guid[16]) {
    uint8_t any=0;
    if (!guid) return 0;
    for (size_t i=0;i<16;++i) any|=guid[i];
    return any!=0;
}
static int guid_equal(const uint8_t a[16], const uint8_t b[16]) {
    return gpt_equal(a,b,16u);
}
static void set_name(uint8_t *entry, const char *name) {
    size_t i=0;
    while (name[i] && i<36u) {
        entry[56u+i*2u]=(uint8_t)name[i];
        entry[57u+i*2u]=0;
        ++i;
    }
}
static void make_header(uint8_t sector[BLOCKDEV_SECTOR_SIZE],
                        uint64_t current, uint64_t backup,
                        uint64_t first_usable, uint64_t last_usable,
                        const uint8_t disk_guid[16], uint64_t entries_lba,
                        uint32_t entries_crc) {
    gpt_zero(sector, BLOCKDEV_SECTOR_SIZE);
    gpt_copy(sector,"EFI PART",8u);
    put_le32(sector+8u,0x00010000u);
    put_le32(sector+12u,GPT_HEADER_SIZE);
    put_le64(sector+24u,current);
    put_le64(sector+32u,backup);
    put_le64(sector+40u,first_usable);
    put_le64(sector+48u,last_usable);
    gpt_copy(sector+56u,disk_guid,16u);
    put_le64(sector+72u,entries_lba);
    put_le32(sector+80u,GPT_ENTRY_COUNT);
    put_le32(sector+84u,GPT_ENTRY_SIZE);
    put_le32(sector+88u,entries_crc);
    put_le32(sector+16u,crc32_bytes(sector,GPT_HEADER_SIZE));
}
static int readback_equal(block_device_t *disk, uint64_t lba,
                           const uint8_t expected[BLOCKDEV_SECTOR_SIZE]) {
    uint8_t actual[BLOCKDEV_SECTOR_SIZE] __attribute__((aligned(2)));
    return blockdev_read(disk,lba,1u,actual) &&
           gpt_equal(actual,expected,BLOCKDEV_SECTOR_SIZE);
}

int editek_install_gpt_write(block_device_t *disk,
                             const editek_install_layout_t *layout,
                             const uint8_t disk_guid[16],
                             const uint8_t esp_unique_guid[16],
                             const uint8_t system_unique_guid[16]) {
    uint8_t primary_header[BLOCKDEV_SECTOR_SIZE] __attribute__((aligned(2)));
    uint8_t backup_header[BLOCKDEV_SECTOR_SIZE] __attribute__((aligned(2)));
    uint8_t mbr[BLOCKDEV_SECTOR_SIZE] __attribute__((aligned(2)));
    editek_install_layout_t expected;
    uint64_t backup_entries_lba;
    uint64_t esp_last, system_last;
    uint32_t entries_crc;

    if (!disk || !layout || !disk->read || !disk->write || !disk->flush ||
        disk->sector_count != layout->disk_sector_count ||
        !editek_install_layout_plan(disk->sector_count,&expected) ||
        !gpt_equal(layout,&expected,sizeof(expected)) ||
        !guid_valid(disk_guid) || !guid_valid(esp_unique_guid) ||
        !guid_valid(system_unique_guid) ||
        guid_equal(disk_guid,esp_unique_guid) ||
        guid_equal(disk_guid,system_unique_guid) ||
        guid_equal(esp_unique_guid,system_unique_guid))
        return 0;

    if (layout->esp_start_lba < layout->first_usable_lba ||
        layout->esp_sector_count == 0u ||
        layout->system_sector_count == 0u ||
        layout->esp_start_lba > UINT64_MAX-layout->esp_sector_count ||
        layout->system_start_lba > UINT64_MAX-layout->system_sector_count)
        return 0;
    esp_last=layout->esp_start_lba+layout->esp_sector_count-1u;
    system_last=layout->system_start_lba+layout->system_sector_count-1u;
    if (esp_last >= layout->system_start_lba ||
        system_last > layout->last_usable_lba)
        return 0;

    gpt_zero(gpt_entries_work, sizeof(gpt_entries_work));
    gpt_copy(gpt_entries_work,editek_install_esp_type_guid,16u);
    gpt_copy(gpt_entries_work+16u,esp_unique_guid,16u);
    put_le64(gpt_entries_work+32u,layout->esp_start_lba);
    put_le64(gpt_entries_work+40u,esp_last);
    set_name(gpt_entries_work,"EDITEK EFI");
    uint8_t *system=gpt_entries_work+GPT_ENTRY_SIZE;
    gpt_copy(system,editek_install_system_type_guid,16u);
    gpt_copy(system+16u,system_unique_guid,16u);
    put_le64(system+32u,layout->system_start_lba);
    put_le64(system+40u,system_last);
    set_name(system,"EDITEK SYSTEM");
    entries_crc=crc32_bytes(gpt_entries_work,sizeof(gpt_entries_work));

    backup_entries_lba=disk->sector_count-1u-GPT_ENTRY_SECTORS;
    make_header(primary_header,1u,disk->sector_count-1u,
                layout->first_usable_lba,layout->last_usable_lba,
                disk_guid,2u,entries_crc);
    make_header(backup_header,disk->sector_count-1u,1u,
                layout->first_usable_lba,layout->last_usable_lba,
                disk_guid,backup_entries_lba,entries_crc);

    /* Snapshot every metadata range that this transaction can overwrite.
       A read failure is a strict no-write failure. */
    if (!blockdev_read(disk,0u,1u,old_mbr) ||
        !blockdev_read(disk,1u,1u,old_primary_header) ||
        !blockdev_read(disk,2u,GPT_ENTRY_SECTORS,old_primary_entries) ||
        !blockdev_read(disk,backup_entries_lba,GPT_ENTRY_SECTORS,old_backup_entries) ||
        !blockdev_read(disk,disk->sector_count-1u,1u,old_backup_header))
        return 0;

    /* Commit backup metadata first, then primary metadata, protective MBR last. */
    if (!blockdev_write(disk,backup_entries_lba,GPT_ENTRY_SECTORS,gpt_entries_work) ||
        !blockdev_write(disk,disk->sector_count-1u,1u,backup_header) ||
        !blockdev_flush(disk) ||
        !blockdev_write(disk,2u,GPT_ENTRY_SECTORS,gpt_entries_work) ||
        !blockdev_write(disk,1u,1u,primary_header) ||
        !blockdev_flush(disk))
        goto rollback;

    gpt_zero(mbr, sizeof(mbr));
    mbr[446u+1u]=0x00u;
    mbr[446u+4u]=0xEEu;
    put_le32(mbr+446u+8u,1u);
    put_le32(mbr+446u+12u,
             disk->sector_count-1u > 0xFFFFFFFFu ?
             0xFFFFFFFFu : (uint32_t)(disk->sector_count-1u));
    mbr[510]=0x55u; mbr[511]=0xAAu;
    if (!blockdev_write(disk,0u,1u,mbr) || !blockdev_flush(disk))
        goto rollback;

    /* Read back all GPT control sectors and both entry arrays before success. */
    if (!readback_equal(disk,0u,mbr) ||
        !readback_equal(disk,1u,primary_header) ||
        !readback_equal(disk,disk->sector_count-1u,backup_header))
        goto rollback;
    {
        if (!blockdev_read(disk,2u,GPT_ENTRY_SECTORS,gpt_verify_work) ||
            !gpt_equal(gpt_verify_work,gpt_entries_work,sizeof(gpt_entries_work)) ||
            !blockdev_read(disk,backup_entries_lba,GPT_ENTRY_SECTORS,gpt_verify_work) ||
            !gpt_equal(gpt_verify_work,gpt_entries_work,sizeof(gpt_entries_work)))
            goto rollback;
    }
    return 1;

rollback:
    /* Restore backup and primary tables, then the MBR. Never report a clean
       rollback unless every write, flush, and readback verifies the snapshot. */
    {
        int restored = 1;
        if (!blockdev_write(disk,backup_entries_lba,GPT_ENTRY_SECTORS,old_backup_entries))
            restored = 0;
        if (!blockdev_write(disk,disk->sector_count-1u,1u,old_backup_header))
            restored = 0;
        if (!blockdev_flush(disk)) restored = 0;
        if (!blockdev_write(disk,2u,GPT_ENTRY_SECTORS,old_primary_entries))
            restored = 0;
        if (!blockdev_write(disk,1u,1u,old_primary_header))
            restored = 0;
        if (!blockdev_flush(disk)) restored = 0;
        if (!blockdev_write(disk,0u,1u,old_mbr)) restored = 0;
        if (!blockdev_flush(disk)) restored = 0;

        if (!readback_equal(disk,0u,old_mbr) ||
            !readback_equal(disk,1u,old_primary_header) ||
            !readback_equal(disk,disk->sector_count-1u,old_backup_header))
            restored = 0;
        if (!blockdev_read(disk,2u,GPT_ENTRY_SECTORS,gpt_verify_work) ||
            !gpt_equal(gpt_verify_work,old_primary_entries,sizeof(old_primary_entries)) ||
            !blockdev_read(disk,backup_entries_lba,GPT_ENTRY_SECTORS,gpt_verify_work) ||
            !gpt_equal(gpt_verify_work,old_backup_entries,sizeof(old_backup_entries)))
            restored = 0;
        return restored ? 0 : -1;
    }
}


static uint32_t get_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static uint64_t get_le64(const uint8_t *p) {
    return (uint64_t)get_le32(p) | ((uint64_t)get_le32(p + 4u) << 32);
}
static int guid_is_zero(const uint8_t guid[16]) {
    uint8_t value = 0;
    for (size_t i = 0; i < 16u; ++i) value |= guid[i];
    return value == 0;
}
static int gpt_header_valid(uint8_t *header, uint64_t current_lba,
                            uint64_t backup_lba) {
    uint32_t size = get_le32(header + 12u);
    uint32_t expected = get_le32(header + 16u);
    if (!gpt_equal(header, "EFI PART", 8u) ||
        get_le32(header + 8u) != 0x00010000u ||
        size < GPT_HEADER_SIZE || size > BLOCKDEV_SECTOR_SIZE ||
        get_le64(header + 24u) != current_lba ||
        get_le64(header + 32u) != backup_lba)
        return 0;
    uint8_t copy[BLOCKDEV_SECTOR_SIZE] __attribute__((aligned(2)));
    gpt_copy(copy, header, sizeof(copy));
    put_le32(copy + 16u, 0u);
    return crc32_bytes(copy, size) == expected;
}
static int gpt_entries_valid(const uint8_t *entries,
                             uint64_t first_usable, uint64_t last_usable,
                             const uint8_t disk_guid[16]) {
    for (uint32_t i = 0; i < GPT_ENTRY_COUNT; ++i) {
        const uint8_t *a = entries + (size_t)i * GPT_ENTRY_SIZE;
        if (guid_is_zero(a)) continue;
        uint64_t first = get_le64(a + 32u);
        uint64_t last = get_le64(a + 40u);
        if (guid_is_zero(a + 16u) || guid_equal(a + 16u, disk_guid) || first < first_usable ||
            last > last_usable || first > last)
            return 0;
        for (uint32_t j = i + 1u; j < GPT_ENTRY_COUNT; ++j) {
            const uint8_t *b = entries + (size_t)j * GPT_ENTRY_SIZE;
            if (guid_is_zero(b)) continue;
            if (guid_equal(a + 16u, b + 16u)) return 0;
            uint64_t b_first = get_le64(b + 32u);
            uint64_t b_last = get_le64(b + 40u);
            if (first <= b_last && b_first <= last) return 0;
        }
    }
    return 1;
}

/* Load both copies and reject split-brain, malformed, or non-standard tables.
   The editor intentionally supports the 128 x 128-byte GPT layout used by
   EDITEK and will not silently rewrite unfamiliar table geometries. */
static int gpt_edit_load(block_device_t *disk,
                         uint8_t primary_header[BLOCKDEV_SECTOR_SIZE],
                         uint8_t backup_header[BLOCKDEV_SECTOR_SIZE]) {
    uint8_t mbr[BLOCKDEV_SECTOR_SIZE] __attribute__((aligned(2)));
    uint64_t backup_lba, backup_entries_lba;
    if (!disk || !disk->read || !disk->write || !disk->flush ||
        disk->sector_count < 68u ||
        !blockdev_read(disk, 0u, 1u, mbr) ||
        mbr[510] != 0x55u || mbr[511] != 0xAAu)
        return 0;
    int protective = 0;
    for (size_t i = 0; i < 4u; ++i)
        if (mbr[446u + i * 16u + 4u] == 0xEEu) protective = 1;
    if (!protective) return 0;
    backup_lba = disk->sector_count - 1u;
    backup_entries_lba = backup_lba - GPT_ENTRY_SECTORS;
    if (!blockdev_read(disk, 1u, 1u, primary_header) ||
        !blockdev_read(disk, backup_lba, 1u, backup_header) ||
        !gpt_header_valid(primary_header, 1u, backup_lba) ||
        !gpt_header_valid(backup_header, backup_lba, 1u))
        return 0;
    if (get_le64(primary_header + 40u) !=
            get_le64(backup_header + 40u) ||
        get_le64(primary_header + 48u) !=
            get_le64(backup_header + 48u) ||
        !gpt_equal(primary_header + 56u, backup_header + 56u, 16u) ||
        guid_is_zero(primary_header + 56u) ||
        get_le64(primary_header + 72u) != 2u ||
        get_le64(backup_header + 72u) != backup_entries_lba ||
        get_le32(primary_header + 80u) != GPT_ENTRY_COUNT ||
        get_le32(backup_header + 80u) != GPT_ENTRY_COUNT ||
        get_le32(primary_header + 84u) != GPT_ENTRY_SIZE ||
        get_le32(backup_header + 84u) != GPT_ENTRY_SIZE)
        return 0;
    uint64_t first = get_le64(primary_header + 40u);
    uint64_t last = get_le64(primary_header + 48u);
    if (first < 34u || first > last || last >= backup_entries_lba)
        return 0;
    if (!blockdev_read(disk, 2u, GPT_ENTRY_SECTORS, old_primary_entries) ||
        !blockdev_read(disk, backup_entries_lba, GPT_ENTRY_SECTORS,
                       old_backup_entries) ||
        !gpt_equal(old_primary_entries, old_backup_entries, GPT_ENTRY_BYTES) ||
        crc32_bytes(old_primary_entries, GPT_ENTRY_BYTES) !=
            get_le32(primary_header + 88u) ||
        crc32_bytes(old_backup_entries, GPT_ENTRY_BYTES) !=
            get_le32(backup_header + 88u) ||
        !gpt_entries_valid(old_primary_entries, first, last,
                           primary_header + 56u))
        return 0;
    gpt_copy(gpt_entries_work, old_primary_entries, GPT_ENTRY_BYTES);
    gpt_copy(old_primary_header, primary_header, BLOCKDEV_SECTOR_SIZE);
    gpt_copy(old_backup_header, backup_header, BLOCKDEV_SECTOR_SIZE);
    return 1;
}

static void gpt_update_header_crc(uint8_t *header, uint32_t entries_crc) {
    uint32_t size = get_le32(header + 12u);
    put_le32(header + 88u, entries_crc);
    put_le32(header + 16u, 0u);
    put_le32(header + 16u, crc32_bytes(header, size));
}
static int gpt_edit_rollback(block_device_t *disk, uint64_t backup_entries_lba) {
    int restored = 1;
    if (!blockdev_write(disk, backup_entries_lba, GPT_ENTRY_SECTORS,
                        old_backup_entries)) restored = 0;
    if (!blockdev_write(disk, disk->sector_count - 1u, 1u,
                        old_backup_header)) restored = 0;
    if (!blockdev_flush(disk)) restored = 0;
    if (!blockdev_write(disk, 2u, GPT_ENTRY_SECTORS,
                        old_primary_entries)) restored = 0;
    if (!blockdev_write(disk, 1u, 1u, old_primary_header)) restored = 0;
    if (!blockdev_flush(disk)) restored = 0;
    if (!blockdev_read(disk, backup_entries_lba, GPT_ENTRY_SECTORS,
                       gpt_verify_work) ||
        !gpt_equal(gpt_verify_work, old_backup_entries, GPT_ENTRY_BYTES))
        restored = 0;
    if (!readback_equal(disk, disk->sector_count - 1u, old_backup_header) ||
        !blockdev_read(disk, 2u, GPT_ENTRY_SECTORS, gpt_verify_work) ||
        !gpt_equal(gpt_verify_work, old_primary_entries, GPT_ENTRY_BYTES) ||
        !readback_equal(disk, 1u, old_primary_header))
        restored = 0;
    return restored;
}
static int gpt_edit_commit(block_device_t *disk,
                           uint8_t primary_header[BLOCKDEV_SECTOR_SIZE],
                           uint8_t backup_header[BLOCKDEV_SECTOR_SIZE]) {
    uint64_t backup_entries_lba = disk->sector_count - 1u - GPT_ENTRY_SECTORS;
    uint32_t entries_crc = crc32_bytes(gpt_entries_work, GPT_ENTRY_BYTES);
    gpt_update_header_crc(primary_header, entries_crc);
    gpt_update_header_crc(backup_header, entries_crc);
    if (!blockdev_write(disk, backup_entries_lba, GPT_ENTRY_SECTORS,
                        gpt_entries_work) ||
        !blockdev_write(disk, disk->sector_count - 1u, 1u, backup_header) ||
        !blockdev_flush(disk) ||
        !blockdev_write(disk, 2u, GPT_ENTRY_SECTORS, gpt_entries_work) ||
        !blockdev_write(disk, 1u, 1u, primary_header) ||
        !blockdev_flush(disk))
        return gpt_edit_rollback(disk, backup_entries_lba) ? 0 : -1;
    if (!blockdev_read(disk, backup_entries_lba, GPT_ENTRY_SECTORS,
                       gpt_verify_work) ||
        !gpt_equal(gpt_verify_work, gpt_entries_work, GPT_ENTRY_BYTES) ||
        !readback_equal(disk, disk->sector_count - 1u, backup_header) ||
        !blockdev_read(disk, 2u, GPT_ENTRY_SECTORS, gpt_verify_work) ||
        !gpt_equal(gpt_verify_work, gpt_entries_work, GPT_ENTRY_BYTES) ||
        !readback_equal(disk, 1u, primary_header))
        return gpt_edit_rollback(disk, backup_entries_lba) ? 0 : -1;
    return 1;
}


int editek_gpt_find_free_extent(block_device_t *disk,
                                uint64_t minimum_sectors,
                                uint64_t alignment_sectors,
                                editek_partition_extent_t *result) {
    uint8_t primary_header[BLOCKDEV_SECTOR_SIZE] __attribute__((aligned(2)));
    uint8_t backup_header[BLOCKDEV_SECTOR_SIZE] __attribute__((aligned(2)));
    editek_partition_extent_t occupied[GPT_ENTRY_COUNT];
    size_t count = 0;
    editek_partition_extent_t candidate;
    if (!result || !minimum_sectors || !alignment_sectors ||
        !gpt_edit_load(disk, primary_header, backup_header))
        return 0;
    for (uint32_t i = 0; i < GPT_ENTRY_COUNT; ++i) {
        const uint8_t *entry = gpt_entries_work + (size_t)i * GPT_ENTRY_SIZE;
        if (guid_is_zero(entry)) continue;
        uint64_t start = get_le64(entry + 32u);
        uint64_t last = get_le64(entry + 40u);
        if (last < start) return 0;
        occupied[count].start_lba = start;
        occupied[count].sector_count = last - start + 1u;
        ++count;
    }
    if (!editek_partition_find_free_extent(
            get_le64(primary_header + 40u),
            get_le64(primary_header + 48u),
            occupied, count, minimum_sectors, alignment_sectors,
            &candidate))
        return 0;
    *result = candidate;
    return 1;
}

int editek_gpt_create_partition(block_device_t *disk,
                                const uint8_t type_guid[16],
                                const uint8_t unique_guid[16],
                                uint64_t start_lba, uint64_t sector_count,
                                const char *name, uint32_t *slot) {
    uint8_t primary_header[BLOCKDEV_SECTOR_SIZE] __attribute__((aligned(2)));
    uint8_t backup_header[BLOCKDEV_SECTOR_SIZE] __attribute__((aligned(2)));
    uint64_t first, last, end;
    uint32_t free_slot = GPT_ENTRY_COUNT;
    size_t name_length = 0;
    if (!type_guid || !unique_guid || !name || !slot ||
        guid_is_zero(type_guid) || guid_is_zero(unique_guid))
        return 0;
    while (name[name_length] && name_length < 36u) ++name_length;
    if (!name_length || name[name_length] != '\0') return 0;
    if (!gpt_edit_load(disk, primary_header, backup_header)) return 0;
    first = get_le64(primary_header + 40u);
    last = get_le64(primary_header + 48u);
    if (guid_equal(unique_guid, primary_header + 56u)) return 0;
    if (!sector_count || start_lba > UINT64_MAX - (sector_count - 1u))
        return 0;
    end = start_lba + sector_count - 1u;
    if (start_lba < first || end > last) return 0;
    for (uint32_t i = 0; i < GPT_ENTRY_COUNT; ++i) {
        uint8_t *entry = gpt_entries_work + (size_t)i * GPT_ENTRY_SIZE;
        if (guid_is_zero(entry)) {
            if (free_slot == GPT_ENTRY_COUNT) free_slot = i;
            continue;
        }
        if (guid_equal(entry + 16u, unique_guid)) return 0;
        uint64_t existing_first = get_le64(entry + 32u);
        uint64_t existing_last = get_le64(entry + 40u);
        if (start_lba <= existing_last && existing_first <= end) return 0;
    }
    if (free_slot == GPT_ENTRY_COUNT) return 0;
    uint8_t *entry = gpt_entries_work + (size_t)free_slot * GPT_ENTRY_SIZE;
    gpt_zero(entry, GPT_ENTRY_SIZE);
    gpt_copy(entry, type_guid, 16u);
    gpt_copy(entry + 16u, unique_guid, 16u);
    put_le64(entry + 32u, start_lba);
    put_le64(entry + 40u, end);
    for (size_t i = 0; i < name_length; ++i) {
        entry[56u + i * 2u] = (uint8_t)name[i];
        entry[57u + i * 2u] = 0u;
    }
    if (!gpt_entries_valid(gpt_entries_work, first, last,
                           primary_header + 56u)) return 0;
    int result = gpt_edit_commit(disk, primary_header, backup_header);
    if (result > 0) *slot = free_slot + 1u;
    return result;
}

int editek_gpt_delete_partition(block_device_t *disk, uint32_t slot) {
    uint8_t primary_header[BLOCKDEV_SECTOR_SIZE] __attribute__((aligned(2)));
    uint8_t backup_header[BLOCKDEV_SECTOR_SIZE] __attribute__((aligned(2)));
    if (!slot || slot > GPT_ENTRY_COUNT ||
        !gpt_edit_load(disk, primary_header, backup_header))
        return 0;
    uint8_t *entry = gpt_entries_work + (size_t)(slot - 1u) * GPT_ENTRY_SIZE;
    if (guid_is_zero(entry)) return 0;
    gpt_zero(entry, GPT_ENTRY_SIZE);
    return gpt_edit_commit(disk, primary_header, backup_header);
}
