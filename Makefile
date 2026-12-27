CC := clang
LD := ld.lld

BUILD := build
KERNEL := $(BUILD)/editek-kernel.elf
# GDT/TSS and exception code are linked for validation only; startup does not load them.
SOURCES := src/kernel.c src/vfs.c src/pmm.c src/kheap.c src/gdt.c src/idt.c src/interrupts.c src/block.c src/net.c src/apps.c src/security.c
ASM_SOURCES := src/gdt_load.S src/interrupt_stubs.S
OBJECTS := $(patsubst src/%.c,$(BUILD)/%.o,$(SOURCES)) \
           $(patsubst src/%.S,$(BUILD)/%.o,$(ASM_SOURCES))

CFLAGS := --target=x86_64-unknown-none-elf \
          -std=c11 -O2 -Wall -Wextra \
          -ffreestanding -fno-stack-protector -fno-pic -fno-plt \
          -mno-red-zone -mcmodel=kernel \
          -fno-asynchronous-unwind-tables -fno-unwind-tables \
          -Ivendor/limine

ASFLAGS := --target=x86_64-unknown-none-elf -ffreestanding -fno-pic -mno-red-zone
LDFLAGS := -nostdlib -static -z max-page-size=0x1000 -T linker.ld

.PHONY: all clean check-tools

all: check-tools $(KERNEL)

check-tools:
	@command -v $(CC) >/dev/null || (echo "clang is required"; exit 1)
	@command -v $(LD) >/dev/null || (echo "ld.lld is required"; exit 1)

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/%.o: src/%.c | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/%.o: src/%.S | $(BUILD)
	$(CC) $(ASFLAGS) -c $< -o $@

$(KERNEL): $(OBJECTS) linker.ld
	$(LD) $(LDFLAGS) $(OBJECTS) -o $@
	@echo "Built $(KERNEL)"

clean:
	rm -rf $(BUILD)
