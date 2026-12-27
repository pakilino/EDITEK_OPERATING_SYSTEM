#ifndef EDITEK_APIC_H
#define EDITEK_APIC_H
#include <stdint.h>
#include "acpi.h"

/* Enables xAPIC mode and safely masks every discovered I/O APIC input.
 * The legacy PIC/PIT timer remains active until APIC timer calibration and
 * interrupt routing have been validated by a later boot milestone.
 */
int edi_apic_init(const edi_acpi_info_t *info, uint64_t hhdm_offset);
uint32_t edi_apic_id(void);
void edi_apic_eoi(void);
#endif
