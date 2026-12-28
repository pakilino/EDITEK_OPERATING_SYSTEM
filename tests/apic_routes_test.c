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

    size_t controller = 99u;
    uint32_t pin = 99u;
    assert(edi_apic_find_gsi_controller(adjacent_bases, adjacent_counts,
                                        3, 0u, &controller, &pin));
    assert(controller == 0u && pin == 0u);
    assert(edi_apic_find_gsi_controller(adjacent_bases, adjacent_counts,
                                        3, 24u, &controller, &pin));
    assert(controller == 1u && pin == 0u);
    assert(edi_apic_find_gsi_controller(adjacent_bases, adjacent_counts,
                                        3, 63u, &controller, &pin));
    assert(controller == 1u && pin == 39u);
    assert(edi_apic_find_gsi_controller(adjacent_bases, adjacent_counts,
                                        3, 64u, &controller, &pin));
    assert(controller == 2u && pin == 0u);
    assert(!edi_apic_find_gsi_controller(adjacent_bases, adjacent_counts,
                                         3, 80u, &controller, &pin));
    assert(!edi_apic_find_gsi_controller(adjacent_bases, adjacent_counts,
                                         3, 24u, 0, &pin));

    puts("EDITEK APIC GSI RANGE TEST: PASS");
    return 0;
}
