#!/usr/bin/env python3
"""Regression checks for the hand-written x86-64 syscall entry ABI.

This is a source-contract test only. It does not execute privileged instructions,
perform a ring transition, or validate hardware interrupt delivery.
"""
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "src" / "syscall_entry.S"


def fail(message: str) -> None:
    print(f"FAIL: {message}", file=sys.stderr)
    raise SystemExit(1)


def function_body(source: str, label: str, next_label: str) -> str:
    start = source.find(f"{label}:")
    if start < 0:
        fail(f"missing {label} entry label")
    end = source.find(f"{next_label}:", start + len(label) + 1)
    if end < 0:
        fail(f"missing {next_label} boundary label")
    return source[start:end]


def instructions(body: str) -> list[str]:
    result = []
    for line in body.splitlines():
        line = line.split("#", 1)[0].strip()
        if not line or line.endswith(":") or line.startswith("."):
            continue
        result.append(re.sub(r"\\s+", " ", line))
    return result


source = SOURCE.read_text(encoding="utf-8")
syscall = function_body(source, "editek_syscall_stub", ".size editek_syscall_stub")
user_entry = source[source.find("editek_enter_user_mode:"):]
if not user_entry:
    fail("missing editek_enter_user_mode")

ops = instructions(syscall)
expected_pushes = [
    "pushq %rax", "pushq %rbx", "pushq %rcx", "pushq %rdx",
    "pushq %rbp", "pushq %rdi", "pushq %rsi", "pushq %r8",
    "pushq %r9", "pushq %r10", "pushq %r11", "pushq %r12",
    "pushq %r13", "pushq %r14", "pushq %r15",
]
expected_pops = [
    "popq %r15", "popq %r14", "popq %r13", "popq %r12",
    "popq %r11", "popq %r10", "popq %r9", "popq %r8",
    "popq %rsi", "popq %rdi", "popq %rbp", "popq %rdx",
    "popq %rcx", "popq %rbx", "popq %rax",
]

try:
    push_start = ops.index(expected_pushes[0])
    actual_pushes = ops[push_start:push_start + len(expected_pushes)]
    pop_start = ops.index(expected_pops[0])
    actual_pops = ops[pop_start:pop_start + len(expected_pops)]
except ValueError as exc:
    fail(f"missing expected register save/restore instruction: {exc}")

if actual_pushes != expected_pushes:
    fail(f"syscall register-save order changed: {actual_pushes}")
if actual_pops != expected_pops:
    fail(f"syscall register-restore order changed: {actual_pops}")

required_order = [
    "cld",
    "movq %rsp,%rdi",
    "movq %rsp,%r12",
    "andq $-16,%rsp",
    "sti",
    "call editek_syscall_dispatch",
    "movq %r12,%rsp",
    *expected_pops,
    "iretq",
]
positions = []
for instruction in required_order:
    try:
        positions.append(ops.index(instruction))
    except ValueError:
        fail(f"missing syscall entry instruction: {instruction}")
if positions != sorted(positions):
    fail("syscall entry stack/dispatch/return instruction order changed")

if "cli" not in instructions(user_entry):
    fail("user-mode entry must disable interrupts while building the iret frame")
for instruction in ("movw $0x1b,%ax", "pushq $0x1b", "pushq $0x202",
                    "pushq $0x23", "iretq"):
    if instruction not in instructions(user_entry):
        fail(f"user-mode entry is missing expected instruction: {instruction}")

print("PASS: syscall assembly save/restore order, stack alignment, dispatch order, and user-entry frame contract")
print("NOTE: source contract only; ring transitions and nested hardware interrupts require owner-led hardware validation")
