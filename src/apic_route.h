#ifndef EDITEK_APIC_ROUTE_H
#define EDITEK_APIC_ROUTE_H

#include <stddef.h>
#include <stdint.h>

/* Select the unique I/O APIC range containing a GSI. Overlapping ranges are
   rejected rather than silently routing an interrupt to an arbitrary device. */
static inline int edi_apic_select_ioapic(const uint32_t *gsi_bases,
                                         const uint32_t *gsi_counts,
                                         size_t count, uint32_t gsi,
                                         size_t *controller,
                                         uint32_t *pin) {
    if (!gsi_bases || !gsi_counts || !controller || !pin || !count)
        return 0;

    size_t match = count;
    uint32_t match_pin = 0;
    for (size_t i = 0; i < count; ++i) {
        if (!gsi_counts[i]) continue;
        uint64_t end = (uint64_t)gsi_bases[i] + gsi_counts[i];
        if (gsi >= gsi_bases[i] && (uint64_t)gsi < end) {
            if (match != count) return 0;
            match = i;
            match_pin = gsi - gsi_bases[i];
        }
    }

    if (match == count) return 0;
    *controller = match;
    *pin = match_pin;
    return 1;
}

#endif
