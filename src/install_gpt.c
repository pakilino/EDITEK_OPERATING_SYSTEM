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
    return gpt_equal(a,b,16u)==0;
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
    gpt_zero(sector,0,BLOCKDEV_SECTOR_SIZE);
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
           gpt_equal(actual,expected,BLOCKDEV_SECTOR_SIZE)==0;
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
        gpt_equal(layout,&expected,sizeof(expected))!=0 ||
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

    gpt_zero(gpt_entries_work,0,sizeof(gpt_entries_work));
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

    gpt_zero(mbr,0,sizeof(mbr));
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
            gpt_equal(gpt_verify_work,gpt_entries_work,sizeof(gpt_entries_work))!=0 ||
            !blockdev_read(disk,backup_entries_lba,GPT_ENTRY_SECTORS,gpt_verify_work) ||
            gpt_equal(gpt_verify_work,gpt_entries_work,sizeof(gpt_entries_work))!=0)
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
            gpt_equal(gpt_verify_work,old_primary_entries,sizeof(old_primary_entries))!=0 ||
            !blockdev_read(disk,backup_entries_lba,GPT_ENTRY_SECTORS,gpt_verify_work) ||
            gpt_equal(gpt_verify_work,old_backup_entries,sizeof(old_backup_entries))!=0)
            restored = 0;
        return restored ? 0 : -1;
    }
}
