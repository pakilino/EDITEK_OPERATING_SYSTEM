#ifndef EDITEK_APIC_H
#define EDITEK_APIC_H
#include <stdint.h>
#include <stddef.h>
#include "acpi.h"
#include "paging.h"

/* Maps APIC MMIO as uncached pages, enables xAPIC, and masks all I/O APIC
 * inputs. PIC/PIT remains the scheduler clock until routing and calibration
 * have dedicated interrupt handlers and QEMU coverage.
 */
int edi_apic_gsi_ranges_valid(const uint32_t *bases, const uint32_t *counts, size_t count);
int edi_apic_find_gsi_controller(const uint32_t *bases, const uint32_t *counts,
                                 size_t count, uint32_t gsi,
                                 size_t *controller, uint32_t *pin);
int edi_apic_init(const edi_acpi_info_t *info, vmm_space_t *kernel_space, uint64_t tsc_frequency_hz);
int edi_apic_timer_start(void);
int edi_apic_route_isa_irq(uint8_t irq, uint8_t vector);
uint32_t edi_apic_id(void);
void edi_apic_eoi(void);
#endif
