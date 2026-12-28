#include "apic.h"
#include <stdint.h>

int edi_apic_gsi_ranges_valid(const uint32_t *bases,
                              const uint32_t *counts, size_t count) {
    if (!bases || !counts || !count || count > EDI_ACPI_MAX_IOAPICS)
        return 0;

    for (size_t i = 0; i < count; ++i) {
        if (!counts[i]) return 0;
        uint64_t end_i = (uint64_t)bases[i] + counts[i];
        if (end_i > (uint64_t)UINT32_MAX + 1u) return 0;
        for (size_t j = 0; j < i; ++j) {
            uint64_t end_j = (uint64_t)bases[j] + counts[j];
            if ((uint64_t)bases[i] < end_j &&
                (uint64_t)bases[j] < end_i)
                return 0;
        }
    }
    return 1;
}

int edi_apic_find_gsi_controller(const uint32_t *bases,
                                 const uint32_t *counts, size_t count,
                                 uint32_t gsi, size_t *controller,
                                 uint32_t *pin) {
    if (!controller || !pin ||
        !edi_apic_gsi_ranges_valid(bases, counts, count))
        return 0;
    for (size_t i = 0; i < count; ++i) {
        uint64_t end = (uint64_t)bases[i] + counts[i];
        if ((uint64_t)gsi >= bases[i] && (uint64_t)gsi < end) {
            *controller = i;
            *pin = gsi - bases[i];
            return 1;
        }
    }
    return 0;
}
