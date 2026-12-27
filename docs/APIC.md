# xAPIC bring-up status

The kernel parses ACPI MADT records and can enable the processor's xAPIC
interface using the MADT Local APIC physical address. It reads the local APIC
ID, configures the task-priority register and spurious vector, and masks local
interrupt sources whose handlers are not installed.

Every discovered I/O APIC redirection entry is masked before external routing
is considered. Interrupt source overrides are parsed by ACPI but are not yet
programmed into I/O APIC redirection entries.

The existing PIC/PIT timer remains the active scheduler clock. This is
intentional: the APIC timer interrupt stub, calibration, EOI-on-interrupt path,
and verified I/O APIC IRQ routing must land together before switching the
scheduler clock. x2APIC-only firmware configurations retain the PIC/PIT
fallback. SMP startup and per-CPU interrupt state are not implemented here.
