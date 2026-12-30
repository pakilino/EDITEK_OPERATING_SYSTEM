#!/usr/bin/env python3
"""Source-contract checks for x86-64 exception stub/frame consistency.

This does not trigger CPU exceptions or validate real interrupt delivery.
"""
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "src" / "interrupt_stubs.S"


def fail(message: str) -> None:
    print(f"FAIL: {message}", file=sys.stderr)
    raise SystemExit(1)


source = SOURCE.read_text(encoding="utf-8")
no_error = {int(v) for v in re.findall(r"^ISR_NOERR\s+(\d+)\s*$", source, re.M)}
with_error = {int(v) for v in re.findall(r"^ISR_ERR\s+(\d+)\s*$", source, re.M)}
expected_error = {8, 10, 11, 12, 13, 14, 17, 21, 29, 30}
expected_all = set(range(32))

if no_error & with_error:
    fail(f"exception vectors assigned to both stub types: {sorted(no_error & with_error)}")
if no_error | with_error != expected_all:
    missing = sorted(expected_all - (no_error | with_error))
    extra = sorted((no_error | with_error) - expected_all)
    fail(f"exception stub coverage mismatch; missing={missing}, extra={extra}")
if with_error != expected_error:
    fail(f"hardware-error-code vector classification changed: {sorted(with_error)}")

start = source.find("isr_common:")
end = source.find("editek_irq0_stub:", start)
if start < 0 or end < 0:
    fail("missing common exception entry or boundary")
body = source[start:end]
ops = []
for raw in body.splitlines():
    line = raw.split("#", 1)[0].strip()
    if not line or line.endswith(":") or line.startswith("."):
        continue
    line = re.sub(r"\s+", " ", line)
    line = re.sub(r"\s*,\s*", ",", line)
    ops.append(line)

pushes = [
    "pushq %rax", "pushq %rbx", "pushq %rcx", "pushq %rdx",
    "pushq %rbp", "pushq %rdi", "pushq %rsi", "pushq %r8",
    "pushq %r9", "pushq %r10", "pushq %r11", "pushq %r12",
    "pushq %r13", "pushq %r14", "pushq %r15",
]
pops = [
    "popq %r15", "popq %r14", "popq %r13", "popq %r12",
    "popq %r11", "popq %r10", "popq %r9", "popq %r8",
    "popq %rsi", "popq %rdi", "popq %rbp", "popq %rdx",
    "popq %rcx", "popq %rbx", "popq %rax",
]
try:
    push_at = ops.index(pushes[0])
    pop_at = ops.index(pops[0])
except ValueError as exc:
    fail(f"common exception stub is missing register save/restore: {exc}")
if ops[push_at:push_at + len(pushes)] != pushes:
    fail("common exception register-save order differs from editek_exception_frame_t")
if ops[pop_at:pop_at + len(pops)] != pops:
    fail("common exception register-restore order differs from frame layout")

required = ["cld", "movq %rsp,%rdi", "movq %rsp,%r12",
            "andq $-16,%rsp", "call editek_exception_handler",
            "movq %r12,%rsp", *pops, "addq $16,%rsp", "iretq"]
positions = []
for instruction in required:
    try:
        positions.append(ops.index(instruction))
    except ValueError:
        fail(f"common exception stub missing instruction: {instruction}")
if positions != sorted(positions):
    fail("common exception stack alignment, dispatch, or return order changed")

print("PASS: all 32 exception vectors, hardware error-code classification, and common frame/return contract")
print("NOTE: source contract only; actual exception delivery remains owner-led hardware validation")
