#include "apic_route.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>

int main(void) {
    const uint32_t bases[] = { 0, 24, 64 };
    const uint32_t counts[] = { 24, 16, 8 };
    size_t controller = 99;
    uint32_t pin = 99;

    assert(edi_apic_select_ioapic(bases, counts, 3, 0, &controller, &pin));
    assert(controller == 0 && pin == 0);
    assert(edi_apic_select_ioapic(bases, counts, 3, 23, &controller, &pin));
    assert(controller == 0 && pin == 23);
    assert(edi_apic_select_ioapic(bases, counts, 3, 24, &controller, &pin));
    assert(controller == 1 && pin == 0);
    assert(edi_apic_select_ioapic(bases, counts, 3, 39, &controller, &pin));
    assert(controller == 1 && pin == 15);
    assert(edi_apic_select_ioapic(bases, counts, 3, 64, &controller, &pin));
    assert(controller == 2 && pin == 0);
    assert(edi_apic_select_ioapic(bases, counts, 3, 71, &controller, &pin));
    assert(controller == 2 && pin == 7);

    controller = 99;
    pin = 99;
    assert(!edi_apic_select_ioapic(bases, counts, 3, 40, &controller, &pin));
    assert(controller == 99 && pin == 99);

    const uint32_t overlap_bases[] = { 0, 8 };
    const uint32_t overlap_counts[] = { 16, 16 };
    assert(!edi_apic_select_ioapic(overlap_bases, overlap_counts, 2,
                                   10, &controller, &pin));

    const uint32_t high_base[] = { UINT32_MAX - 3u };
    const uint32_t high_count[] = { 8 };
    assert(edi_apic_select_ioapic(high_base, high_count, 1,
                                  UINT32_MAX, &controller, &pin));
    assert(controller == 0 && pin == 3);

    assert(!edi_apic_select_ioapic(bases, counts, 0, 0, &controller, &pin));
    assert(!edi_apic_select_ioapic(0, counts, 3, 0, &controller, &pin));
    assert(!edi_apic_select_ioapic(bases, 0, 3, 0, &controller, &pin));
    assert(!edi_apic_select_ioapic(bases, counts, 3, 0, 0, &pin));
    assert(!edi_apic_select_ioapic(bases, counts, 3, 0, &controller, 0));

    puts("EDITEK APIC ROUTE TEST: PASS");
    return 0;
}
