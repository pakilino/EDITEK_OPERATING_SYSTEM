#!/usr/bin/env python3
"""Source-contract checks for critical kernel boot initialization ordering.

This verifies source ordering and fail-stop branches only. It does not execute
privileged instructions or prove that hardware initialization succeeds.
"""
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "src" / "kernel.c"


def fail(message: str) -> None:
    print(f"FAIL: {message}", file=sys.stderr)
    raise SystemExit(1)


source = SOURCE.read_text(encoding="utf-8")
start = source.find("void kmain(void) {")
if start < 0:
    fail("missing kmain entry point")
body = source[start:]
end = body.rfind("\n}")
if end < 0:
    fail("could not locate kmain closing brace")
body = body[:end]

ordered = [
    '__asm__ volatile ("cli"',
    'outb(0x21, 0xFF)',
    'outb(0xA1, 0xFF)',
    "editek_gdt_init()",
    "editek_idt_init()",
    "editek_cpu_detect(&cpu_info)",
    "pmm_init(memory_map, hhdm->offset)",
    "kernel_vmm_init()",
    "kernel_heap_init(&kernel_address_space)",
    "editek_as_manager_init(",
    "editek_thread_manager_init(",
    "scheduler_selftest()",
    "managed_thread_selftest()",
    "editek_timer_init()",
    "preemptive_scheduler_selftest()",
    "managed_preemptive_scheduler_selftest()",
    "user_mode_syscall_selftest()",
    "scheduler_start_preemptive()",
]
positions = []
for token in ordered:
    position = body.find(token)
    if position < 0:
        fail(f"kmain is missing required initialization step: {token}")
    positions.append(position)
if positions != sorted(positions):
    fail("critical boot initialization order changed")

# These operations must stop boot rather than continue with partially
# initialized CPU, memory, process, scheduler, or user-mode state.
for token in (
    "editek_gdt_init()",
    "editek_cpu_detect(&cpu_info)",
    "editek_cpu_enable_nx(&cpu_info)",
    "pmm_init(memory_map, hhdm->offset)",
    "kernel_vmm_init()",
    "kernel_heap_init(&kernel_address_space)",
    "editek_thread_manager_init(&kernel_thread_manager, &kernel_process_manager)",
    "scheduler_selftest()",
    "managed_thread_selftest()",
    "preemptive_scheduler_selftest()",
    "managed_preemptive_scheduler_selftest()",
    "user_mode_syscall_selftest()",
    "scheduler_start_preemptive()",
):
    position = body.find(token)
    closing = body.find("\n    }", position)
    if position < 0 or closing < 0 or "halt_forever();" not in body[position:closing]:
        fail(f"boot failure path does not halt after failed step: {token}")

print("PASS: critical GDT/IDT, CPU, memory, scheduler, timer, and user-mode boot ordering")
print("PASS: critical initialization and self-test failures retain fail-stop handling")
print("NOTE: source contract only; real hardware behavior remains owner-validated")
