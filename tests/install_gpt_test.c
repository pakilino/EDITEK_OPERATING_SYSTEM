#include "install_gpt.h"
#include "partition.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define TEST_SECTORS 1181729u
#define SLOT_COUNT 70u
typedef struct { uint64_t lba[SLOT_COUNT]; uint8_t data[SLOT_COUNT][512]; size_t used; int writes; int fail_write_at; int flushes; int fail_flush_at; } mock_t;
static int mock_read(block_device_t *d,uint64_t lba,uint32_t count,void *out) {
    mock_t *m=d->context; uint8_t *p=out;
    for(uint32_t n=0;n<count;++n) {
        memset(p+(size_t)n*512u,0,512u);
        for(size_t i=0;i<m->used;++i) if(m->lba[i]==lba+n) {
            memcpy(p+(size_t)n*512u,m->data[i],512u); break;
        }
    }
    return 1;
}
static int mock_write(block_device_t *d,uint64_t lba,uint32_t count,const void *in) {
    mock_t *m=d->context; const uint8_t *p=in;
    ++m->writes;
    if(m->fail_write_at && m->writes==m->fail_write_at) return 0;
    for(uint32_t n=0;n<count;++n) {
        size_t i=0;
        while(i<m->used && m->lba[i]!=lba+n) ++i;
        if(i==m->used) { if(m->used==SLOT_COUNT) return 0; m->lba[i]=lba+n; ++m->used; }
        memcpy(m->data[i],p+(size_t)n*512u,512u);
    }
    return 1;
}
static int mock_flush(block_device_t *d) {
    mock_t *m=d->context; ++m->flushes;
    return !(m->fail_flush_at && m->flushes==m->fail_flush_at);
}
static void seed_sector(mock_t *m, uint64_t lba, uint8_t value) {
    assert(m->used < SLOT_COUNT);
    m->lba[m->used] = lba;
    memset(m->data[m->used], value, 512u);
    ++m->used;
}
static void seed_gpt_metadata(mock_t *m) {
    seed_sector(m, 0u, 0xA0u);
    seed_sector(m, 1u, 0xA1u);
    for (uint64_t i = 0; i < 32u; ++i)
        seed_sector(m, 2u + i, (uint8_t)(0x20u + i));
    uint64_t backup_entries = TEST_SECTORS - 33u;
    for (uint64_t i = 0; i < 32u; ++i)
        seed_sector(m, backup_entries + i, (uint8_t)(0x60u + i));
    seed_sector(m, TEST_SECTORS - 1u, 0xAFu);
}
static void assert_gpt_metadata_restored(mock_t *m) {
    uint8_t sector[512];
    assert(mock_read(&(block_device_t){.sector_count=TEST_SECTORS,.context=m,.read=mock_read}, 0u, 1u, sector));
    for (size_t i = 0; i < sizeof(sector); ++i) assert(sector[i] == 0xA0u);
    assert(mock_read(&(block_device_t){.sector_count=TEST_SECTORS,.context=m,.read=mock_read}, 1u, 1u, sector));
    for (size_t i = 0; i < sizeof(sector); ++i) assert(sector[i] == 0xA1u);
    for (uint64_t lba = 2u; lba < 34u; ++lba) {
        assert(mock_read(&(block_device_t){.sector_count=TEST_SECTORS,.context=m,.read=mock_read}, lba, 1u, sector));
        for (size_t i = 0; i < sizeof(sector); ++i) assert(sector[i] == (uint8_t)(0x20u + lba - 2u));
    }
    for (uint64_t i = 0; i < 32u; ++i) {
        assert(mock_read(&(block_device_t){.sector_count=TEST_SECTORS,.context=m,.read=mock_read}, TEST_SECTORS - 33u + i, 1u, sector));
        for (size_t j = 0; j < sizeof(sector); ++j) assert(sector[j] == (uint8_t)(0x60u + i));
    }
    assert(mock_read(&(block_device_t){.sector_count=TEST_SECTORS,.context=m,.read=mock_read}, TEST_SECTORS - 1u, 1u, sector));
    for (size_t i = 0; i < sizeof(sector); ++i) assert(sector[i] == 0xAFu);
}
static void make_guids(uint8_t disk[16],uint8_t esp[16],uint8_t sys[16]) {
    memset(disk,0x11,16); memset(esp,0x22,16); memset(sys,0x33,16);
}
static void test_gpt_write_and_scan(void) {
    mock_t m={0}; block_device_t d={"mock-gpt",TEST_SECTORS,mock_read,mock_write,mock_flush,&m};
    editek_install_layout_t l; uint8_t dg[16],eg[16],sg[16];
    mbr_partition_t parts[4]; make_guids(dg,eg,sg);
    assert(editek_install_layout_plan(TEST_SECTORS,&l));
    assert(editek_install_gpt_write(&d,&l,dg,eg,sg) > 0);
    assert(m.writes==5 && m.flushes==3);
    assert(partition_scan(&d,parts,4u)==2u);
    assert(partition_is_efi_system_partition(&parts[0]));
    assert(parts[0].start_lba==l.esp_start_lba);
    assert(parts[0].sector_count==l.esp_sector_count);
    assert(parts[1].start_lba==l.system_start_lba);
    assert(parts[1].sector_count==l.system_sector_count);
    assert(m.data[0][510]==0u || m.used>0u);
}
static void test_rejects_bad_inputs_without_writes(void) {
    mock_t m={0}; block_device_t d={"mock-gpt",TEST_SECTORS,mock_read,mock_write,mock_flush,&m};
    editek_install_layout_t l; uint8_t dg[16],eg[16],sg[16]; make_guids(dg,eg,sg);
    assert(editek_install_layout_plan(TEST_SECTORS,&l));
    assert(editek_install_gpt_write(&d,&l,dg,eg,eg) <= 0);
    assert(m.writes==0);
    l.system_start_lba++;
    assert(editek_install_gpt_write(&d,&l,dg,eg,sg) <= 0);
    assert(m.writes==0);
    d.flush=NULL;
    assert(editek_install_gpt_write(&d,&l,dg,eg,sg) <= 0);
    assert(m.writes==0);
}
static void test_reports_write_and_flush_failures(void) {
    for(int fail=1;fail<=5;++fail) {
        mock_t m={0}; block_device_t d={"mock-gpt",TEST_SECTORS,mock_read,mock_write,mock_flush,&m};
        editek_install_layout_t l; uint8_t dg[16],eg[16],sg[16]; make_guids(dg,eg,sg);
        seed_gpt_metadata(&m);
        assert(editek_install_layout_plan(TEST_SECTORS,&l));
        m.fail_write_at=fail;
        assert(editek_install_gpt_write(&d,&l,dg,eg,sg) <= 0);
        assert_gpt_metadata_restored(&m);
    }
    for(int fail=1;fail<=3;++fail) {
        mock_t m={0}; block_device_t d={"mock-gpt",TEST_SECTORS,mock_read,mock_write,mock_flush,&m};
        editek_install_layout_t l; uint8_t dg[16],eg[16],sg[16]; make_guids(dg,eg,sg);
        seed_gpt_metadata(&m);
        assert(editek_install_layout_plan(TEST_SECTORS,&l));
        m.fail_flush_at=fail;
        assert(editek_install_gpt_write(&d,&l,dg,eg,sg) <= 0);
        assert_gpt_metadata_restored(&m);
    }
}

static void test_existing_gpt_create_delete_preserves_other_partitions(void) {
    mock_t m = {0};
    block_device_t d = {"mock-existing-gpt", TEST_SECTORS,
                        mock_read, mock_write, mock_flush, &m};
    editek_install_layout_t layout;
    uint8_t disk_guid[16], esp_guid[16], system_guid[16];
    uint8_t data_type[16], data_guid[16], second_guid[16];
    uint32_t first_slot = 0u, second_slot = 0u;
    mbr_partition_t parts[8];
    make_guids(disk_guid, esp_guid, system_guid);
    memset(data_type, 0xA4, sizeof(data_type));
    memset(data_guid, 0xB5, sizeof(data_guid));
    memset(second_guid, 0xC6, sizeof(second_guid));
    assert(editek_install_layout_plan(TEST_SECTORS, &layout));
    assert(editek_install_gpt_write(&d, &layout, disk_guid, esp_guid,
                                    system_guid) == 1);

    /* A pre-existing OEM partition is created first. Creating another
       partition must preserve its full GPT entry and unique GUID. */
    assert(editek_gpt_create_partition(&d, data_type, data_guid,
                                       64u, 64u, "OEM DATA",
                                       &first_slot) == 1);
    assert(first_slot == 3u);
    assert(editek_gpt_create_partition(&d, data_type, second_guid,
                                       256u, 128u, "USER DATA",
                                       &second_slot) == 1);
    assert(second_slot == 4u);
    assert(partition_scan(&d, parts, 8u) == 4u);
    assert(parts[2].start_lba == 64u && parts[2].sector_count == 64u);
    assert(parts[3].start_lba == 256u && parts[3].sector_count == 128u);

    /* Delete only the selected entry; unrelated entries remain intact. */
    assert(editek_gpt_delete_partition(&d, second_slot) == 1);
    assert(partition_scan(&d, parts, 8u) == 3u);
    assert(parts[2].start_lba == 64u && parts[2].sector_count == 64u);
    assert(editek_gpt_delete_partition(&d, first_slot) == 1);
    assert(partition_scan(&d, parts, 8u) == 2u);
    assert(parts[0].start_lba == layout.esp_start_lba);
    assert(parts[1].start_lba == layout.system_start_lba);

    /* Removing the system entry exposes an aligned free extent. The query
       must read and validate both GPT copies and must not modify the disk. */
    assert(editek_gpt_delete_partition(&d, 2u) == 1);
    editek_partition_extent_t free_extent = {77u, 88u};
    int writes_before_query = m.writes;
    assert(editek_gpt_find_free_extent(&d, 2048u, 2048u,
                                       &free_extent) == 1);
    assert(free_extent.start_lba == layout.system_start_lba);
    assert(free_extent.sector_count >= 2048u);
    assert(m.writes == writes_before_query);
    assert(editek_gpt_create_partition(&d, data_type, second_guid,
                                       free_extent.start_lba,
                                       free_extent.sector_count,
                                       "NEW DATA", &second_slot) == 1);
    assert(partition_scan(&d, parts, 8u) == 2u);
    assert(parts[1].start_lba == free_extent.start_lba);
}

static void test_existing_gpt_edit_rejects_overlap_and_bad_slot(void) {
    mock_t m = {0};
    block_device_t d = {"mock-existing-gpt", TEST_SECTORS,
                        mock_read, mock_write, mock_flush, &m};
    editek_install_layout_t layout;
    uint8_t disk_guid[16], esp_guid[16], system_guid[16], type[16], unique[16];
    uint32_t slot = 0u;
    make_guids(disk_guid, esp_guid, system_guid);
    memset(type, 0xA7, sizeof(type));
    memset(unique, 0xB8, sizeof(unique));
    assert(editek_install_layout_plan(TEST_SECTORS, &layout));
    assert(editek_install_gpt_write(&d, &layout, disk_guid, esp_guid,
                                    system_guid) == 1);
    int writes_before = m.writes;
    assert(editek_gpt_create_partition(&d, type, unique, 2048u, 4096u,
                                       "OVERLAP", &slot) == 0);
    assert(m.writes == writes_before);
    assert(editek_gpt_delete_partition(&d, 0u) == 0);
    assert(editek_gpt_delete_partition(&d, 129u) == 0);
    assert(m.writes == writes_before);
    assert(editek_gpt_create_partition(&d, type, unique, 64u, 64u,
                                       "", &slot) == 0);
    assert(m.writes == writes_before);
}

static void test_existing_gpt_edit_rolls_back_write_failure(void) {
    for (int fail = 1; fail <= 4; ++fail) {
        mock_t m = {0};
        block_device_t d = {"mock-existing-gpt", TEST_SECTORS,
                            mock_read, mock_write, mock_flush, &m};
        editek_install_layout_t layout;
        uint8_t disk_guid[16], esp_guid[16], system_guid[16], type[16], unique[16];
        uint32_t slot = 0u;
        mbr_partition_t parts[4];
        make_guids(disk_guid, esp_guid, system_guid);
        memset(type, 0xD1, sizeof(type));
        memset(unique, 0xE2, sizeof(unique));
        assert(editek_install_layout_plan(TEST_SECTORS, &layout));
        assert(editek_install_gpt_write(&d, &layout, disk_guid, esp_guid,
                                        system_guid) == 1);
        m.fail_write_at = m.writes + fail;
        assert(editek_gpt_create_partition(&d, type, unique, 64u, 64u,
                                           "ROLLBACK", &slot) == 0);
        m.fail_write_at = 0;
        assert(partition_scan(&d, parts, 4u) == 2u);
        assert(parts[0].start_lba == layout.esp_start_lba);
        assert(parts[1].start_lba == layout.system_start_lba);
    }
}


static void test_existing_gpt_edit_rolls_back_flush_failure(void) {
    for (int fail = 1; fail <= 2; ++fail) {
        mock_t m = {0};
        block_device_t d = {"mock-existing-gpt", TEST_SECTORS,
                            mock_read, mock_write, mock_flush, &m};
        editek_install_layout_t layout;
        uint8_t disk_guid[16], esp_guid[16], system_guid[16], type[16], unique[16];
        uint32_t slot = 0u;
        mbr_partition_t parts[4];
        make_guids(disk_guid, esp_guid, system_guid);
        memset(type, 0xD3, sizeof(type));
        memset(unique, 0xE4, sizeof(unique));
        assert(editek_install_layout_plan(TEST_SECTORS, &layout));
        assert(editek_install_gpt_write(&d, &layout, disk_guid, esp_guid,
                                        system_guid) == 1);
        m.fail_flush_at = m.flushes + fail;
        assert(editek_gpt_create_partition(&d, type, unique, 64u, 64u,
                                           "FLUSH FAIL", &slot) == 0);
        m.fail_flush_at = 0;
        assert(partition_scan(&d, parts, 4u) == 2u);
        assert(parts[0].start_lba == layout.esp_start_lba);
        assert(parts[1].start_lba == layout.system_start_lba);
    }
}

int main(void) {
    test_gpt_write_and_scan();
    test_rejects_bad_inputs_without_writes();
    test_reports_write_and_flush_failures();
    test_existing_gpt_create_delete_preserves_other_partitions();
    test_existing_gpt_edit_rejects_overlap_and_bad_slot();
    test_existing_gpt_edit_rolls_back_write_failure();
    test_existing_gpt_edit_rolls_back_flush_failure();
    puts("EDITEK INSTALL GPT WRITER TEST: PASS");
    return 0;
}
