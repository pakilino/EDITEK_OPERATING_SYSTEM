# xAPIC bring-up status

The kernel parses ACPI MADT records and uses the MADT Local APIC and I/O APIC
physical addresses. APIC device pages are explicitly mapped into a dedicated
kernel virtual range with write-through and cache-disable page attributes;
the driver does not assume that device MMIO is included in Limine's HHDM.

The xAPIC driver enables the Local APIC, reads the current APIC ID, configures
the task-priority register and spurious vector, and masks local interrupt
sources whose handlers are not installed. Every discovered I/O APIC
redirection entry is masked before external routing is considered.

ACPI interrupt source overrides are parsed but are not yet programmed into
I/O APIC redirection entries. The existing PIC/PIT timer remains the active
scheduler clock. APIC timer calibration, a dedicated timer interrupt stub,
EOI-on-interrupt scheduling, and tested external IRQ routing must land
together before switching the scheduler clock. x2APIC-only firmware
configurations retain the PIC/PIT fallback. SMP startup and per-CPU interrupt
state are not implemented here.
