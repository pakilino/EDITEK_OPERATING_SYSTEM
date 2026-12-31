#ifndef EDITEK_ACPI_H
#define EDITEK_ACPI_H
#include <stddef.h>
#include <stdint.h>
#define EDI_ACPI_MAX_CPUS 64
#define EDI_ACPI_MAX_IOAPICS 8
#define EDI_ACPI_MAX_OVERRIDES 16
typedef const void *(*edi_acpi_map_fn)(void *,uint64_t,size_t);
typedef struct{uint8_t bus,source;uint32_t gsi;uint16_t flags;}edi_acpi_irq_override_t;
typedef struct {
    uint16_t pm1a_control_port;
    uint16_t pm1b_control_port;
    uint16_t smi_command_port;
    uint8_t acpi_enable_command;
    uint8_t pm1_control_length;
    uint8_t sleep_type_a;
    uint8_t sleep_type_b;
    int has_s5;
} edi_acpi_power_info_t;
typedef struct{uint64_t local_apic_address;uint32_t lapic_flags;uint32_t cpu_apic_ids[EDI_ACPI_MAX_CPUS];size_t cpu_count;struct{uint8_t id;uint32_t address,gsi_base;}ioapics[EDI_ACPI_MAX_IOAPICS];size_t ioapic_count;edi_acpi_irq_override_t overrides[EDI_ACPI_MAX_OVERRIDES];size_t override_count;edi_acpi_power_info_t power;int has_madt,has_fadt,used_xsdt;}edi_acpi_info_t;
int edi_acpi_discover(const void*,edi_acpi_map_fn,void*,edi_acpi_info_t*);
/* Parse static AML _S5_ sleep types without executing AML bytecode. */
int edi_acpi_parse_s5(const void*,size_t,uint8_t*,uint8_t*);
typedef struct {
    void *context;
    int (*read16)(void *, uint16_t, uint16_t *);
    int (*write16)(void *, uint16_t, uint16_t);
    int (*write8)(void *, uint16_t, uint8_t);
    void (*relax)(void *);
} edi_acpi_io_t;
/* Issue an ACPI S5 request through supplied I/O callbacks; never performs
   privileged port I/O itself. poll_limit bounds SCI_EN activation polling. */
int edi_acpi_request_soft_off(const edi_acpi_power_info_t *,
                              const edi_acpi_io_t *, uint32_t poll_limit);
#endif