#include "partition_plan.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static void test_first_fit_and_alignment(void) {
    mbr_partition_t p[2];
    memset(p, 0, sizeof(p));
    p[0].start_lba = 2048u; p[0].sector_count = 4096u;
    p[1].start_lba = 12288u; p[1].sector_count = 2048u;
    edi_partition_extent_t e = {0};
    assert(edi_partition_find_free_extent(34u, 32767u, p, 2u,
                                           2048u, 2048u, &e));
    assert(e.start_lba == 6144u && e.sector_count == 2048u);
}
static void test_rejects_overlap_and_out_of_bounds(void) {
    mbr_partition_t p;
    memset(&p, 0, sizeof(p));
    p.start_lba = 4096u; p.sector_count = 4096u;
    assert(!edi_partition_extent_is_available(34u, 16383u, &p, 1u,
                                               6144u, 2048u));
    assert(!edi_partition_extent_is_available(34u, 16383u, &p, 1u,
                                               16000u, 1024u));
    assert(edi_partition_extent_is_available(34u, 16383u, &p, 1u,
                                              8192u, 2048u));
}
static void test_rejects_malformed_existing_entries(void) {
    mbr_partition_t p;
    memset(&p, 0, sizeof(p));
    p.start_lba = UINT64_MAX - 4u;
    p.sector_count = 16u;
    edi_partition_extent_t e = {0};
    assert(!edi_partition_find_free_extent(34u, 16383u, &p, 1u,
                                            2048u, 2048u, &e));
}
int main(void) {
    test_first_fit_and_alignment();
    test_rejects_overlap_and_out_of_bounds();
    test_rejects_malformed_existing_entries();
    puts("EDITEK PARTITION PLANNING TEST: PASS");
    return 0;
}
