# xAPIC bring-up status

The kernel parses ACPI MADT records and uses the MADT Local APIC and I/O APIC
physical addresses. APIC device pages are explicitly mapped into a dedicated
kernel virtual range with write-through and cache-disable page attributes;
the driver does not assume that device MMIO is included in Limine's HHDM.

The xAPIC driver enables the Local APIC, reads the current APIC ID, configures
the task-priority register and spurious vector, and masks local interrupt
sources whose handlers are not installed. Every discovered I/O APIC
redirection entry is masked before external routing is considered. LINT0 is
configured for ExtINT while the legacy PIC timer is the active clock.

When Limine supplies a TSC frequency, the APIC timer is calibrated against a
20 ms TSC interval and configured for a 100 Hz periodic interrupt. A dedicated
IDT vector and interrupt stub acknowledge the Local APIC and enter the existing
preemptive scheduler. If calibration is unavailable, the PIC/PIT path remains
the fallback. QEMU boot tests verify timer ticks, preemption, and persistent
storage across two boots.

External I/O APIC interrupt routing and ACPI interrupt source override
programming are not yet enabled; all I/O APIC redirection entries remain
masked. SMP startup and per-CPU interrupt state are not implemented here.


## External interrupt routing

The xAPIC driver records each I/O APIC's redirection capacity and GSI window,
then routes legacy ISA sources through MADT interrupt-source overrides.
Conforming ISA flags default to active-high and edge-triggered; explicit
active-low and level-triggered flags are translated into I/O APIC bits.
Reserved flag encodings, duplicate overrides and ambiguous GSI matches are
rejected.

The first live device route is the PS/2 keyboard (ISA IRQ1) on vector 0x41.
Its IDT gate and assembly entry are installed before the route is unmasked.
The handler drains the controller data port, queues scan codes in a bounded
ring, and sends Local APIC EOI. The desktop consumes queued scan codes and
retains polling as a fallback. The PS/2 mouse remains polled, not routed.


MADT interrupt-source overrides retain their bus identifier; only ISA-bus
(ACPI bus 0) overrides are applied to legacy IRQ routing. Reserved override
flag bits are rejected. The QEMU smoke workflow injects a keyboard key through
the emulator monitor and requires the kernel to confirm actual IRQ delivery,
not merely successful redirection-table programming.
