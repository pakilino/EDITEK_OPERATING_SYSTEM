#include "apic.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>

int main(void) {
    const uint32_t adjacent_bases[] = {0u, 24u, 64u};
    const uint32_t adjacent_counts[] = {24u, 40u, 16u};
    assert(edi_apic_gsi_ranges_valid(adjacent_bases, adjacent_counts, 3));

    const uint32_t overlap_bases[] = {0u, 20u};
    const uint32_t overlap_counts[] = {24u, 24u};
    assert(!edi_apic_gsi_ranges_valid(overlap_bases, overlap_counts, 2));

    const uint32_t overflow_bases[] = {0xFFFFFFF0u};
    const uint32_t overflow_counts[] = {32u};
    assert(!edi_apic_gsi_ranges_valid(overflow_bases, overflow_counts, 1));

    const uint32_t empty_counts[] = {0u};
    assert(!edi_apic_gsi_ranges_valid(overflow_bases, empty_counts, 1));
    assert(!edi_apic_gsi_ranges_valid(0, adjacent_counts, 1));
    assert(!edi_apic_gsi_ranges_valid(adjacent_bases, adjacent_counts,
                                      EDI_ACPI_MAX_IOAPICS + 1u));

    puts("EDITEK APIC GSI RANGE TEST: PASS");
    return 0;
}
