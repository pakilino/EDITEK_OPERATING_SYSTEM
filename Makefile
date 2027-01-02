CC := clang
HOSTCC ?= gcc
LD := ld.lld

BUILD := build
KERNEL := $(BUILD)/editek-kernel.elf
C_SOURCES := src/kernel.c src/gdt.c src/address_space.c src/process.c src/thread.c src/heap.c src/kernel_heap.c src/paging.c src/cpu.c src/vfs.c src/memory.c src/interrupts.c src/scheduler.c src/blockdev.c src/ata_pio.c src/ahci_dma.c src/ahci_blockdev.c src/editekfs.c src/partition.c src/partition_plan.c src/gpt_edit.c src/sync.c src/pci.c src/syscall.c src/elf_loader.c src/acpi.c src/apic.c src/window_manager.c src/app_window_manager.c src/taskbar.c src/installer_flow.c src/app_package.c src/app_data.c src/fat32.c src/fat32_format.c src/install_layout.c src/install_gpt.c src/install_filesystems.c src/uefi_installer.c src/power.c
ASM_SOURCES := src/interrupt_stubs.S src/context_switch.S src/gdt_load.S src/syscall_entry.S src/user_test.S
OBJECTS := $(patsubst src/%.c,$(BUILD)/%.o,$(C_SOURCES)) \
           $(patsubst src/%.S,$(BUILD)/%.o,$(ASM_SOURCES))

CFLAGS := --target=x86_64-unknown-none-elf \
          -std=c11 -O2 -Wall -Wextra \
          -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-plt \
          -mno-red-zone -mcmodel=kernel \
          -mno-sse -mno-sse2 -mno-mmx -mno-80387 \
          -fno-asynchronous-unwind-tables -fno-unwind-tables \
          -DEDI_KERNEL_BUILD -Ivendor/limine

ASFLAGS := --target=x86_64-unknown-none-elf -ffreestanding -fno-pic -mno-red-zone

LDFLAGS := -nostdlib -static -z max-page-size=0x1000 \
           -T linker.ld

.PHONY: all clean edxpack test-edxpack edipack test-edipack test-app-package test-app-data test-fat32 sdk-hello sdk-window-demo sdk-notepad test-installer-flow test-empty-disk-install test-taskbar test-boot-mode test-partition-plan test-gpt-edit test-p0-static-analysis test-window-manager test-app-window-manager test-sdk-keyboard test-sdk-heap test-sdk-string test-syscall test-syscall-frame test-acpi test-elf-loader check-tools test-thread test-process test-gdt test-interrupt-frame test-memory test-paging test-address-space test-heap test-cpu test-vfs test-blockdev test-editekfs test-partition test-ata test-ahci test-ahci-dma test-ahci-blockdev test-power qemu-storage-test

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

test-memory:
	$(CC) -std=c11 -Wall -Wextra -Werror -fno-builtin -I src -I vendor/limine src/memory.c tests/memory_test.c -o /tmp/editek-memory-test
	/tmp/editek-memory-test
	rm -f /tmp/editek-memory-test
test-paging:
	$(CC) -std=c11 -Wall -Wextra -Werror -I src src/paging.c tests/paging_test.c -o /tmp/editek-paging-test
	/tmp/editek-paging-test
	rm -f /tmp/editek-paging-test

test-address-space:
	$(CC) -std=c11 -Wall -Wextra -Werror -I src src/paging.c src/address_space.c tests/address_space_test.c -o /tmp/editek-address-space-test
	/tmp/editek-address-space-test
	rm -f /tmp/editek-address-space-test

test-heap:
	$(CC) -std=c11 -Wall -Wextra -Werror -I src src/heap.c tests/heap_test.c -o /tmp/editek-heap-test
	/tmp/editek-heap-test
	rm -f /tmp/editek-heap-test

test-cpu:
	$(CC) -std=c11 -Wall -Wextra -Werror -I src src/paging.c src/cpu.c tests/cpu_test.c -o /tmp/editek-cpu-test
	/tmp/editek-cpu-test
	rm -f /tmp/editek-cpu-test

test-app-data:
	clang -std=c11 -Wall -Wextra -Werror -I src src/blockdev.c src/editekfs.c src/vfs.c src/app_data.c tests/app_data_test.c -o /tmp/editek-app-data-test
	/tmp/editek-app-data-test
	rm -f /tmp/editek-app-data-test

test-vfs:
	$(CC) -std=c11 -Wall -Wextra -Werror -I src src/blockdev.c src/editekfs.c src/vfs.c tests/vfs_test.c -o /tmp/editek-vfs-test
	/tmp/editek-vfs-test
	$(CC) -std=c11 -Wall -Wextra -Werror -I src src/blockdev.c src/editekfs.c src/vfs.c tests/vfs_storage_test.c -o /tmp/editek-vfs-storage-test
	/tmp/editek-vfs-storage-test
	rm -f /tmp/editek-vfs-test /tmp/editek-vfs-storage-test

clean:
	rm -rf $(BUILD)

test-power:
	$(CC) -std=c11 -Wall -Wextra -Werror -I src src/blockdev.c src/power.c tests/power_test.c -o /tmp/editek-power-test
	/tmp/editek-power-test
	rm -f /tmp/editek-power-test

test-blockdev: test-power
	$(CC) -std=c11 -Wall -Wextra -Werror -I src src/blockdev.c tests/blockdev_test.c -o /tmp/editek-blockdev-test
	/tmp/editek-blockdev-test
	rm -f /tmp/editek-blockdev-test

# Disposable QEMU image only: build a kernel that exercises real ATA sector I/O.
qemu-storage-test:
	$(MAKE) clean
	$(MAKE) CFLAGS="$(CFLAGS) -DEDITEK_QEMU_STORAGE_TEST" all

test-editekfs:
	$(CC) -std=c11 -Wall -Wextra -Werror -I src src/blockdev.c src/editekfs.c tests/editekfs_test.c -o /tmp/editek-editekfs-test
	/tmp/editek-editekfs-test
	rm -f /tmp/editek-editekfs-test

test-partition:
	$(CC) -std=c11 -Wall -Wextra -Werror -I src src/blockdev.c src/partition.c tests/partition_test.c -o /tmp/editek-partition-test
	/tmp/editek-partition-test
	rm -f /tmp/editek-partition-test

test-ata:
	$(CC) -std=c11 -Wall -Wextra -Werror -I src tests/ata_pio_test.c -o /tmp/editek-ata-pio-test
	/tmp/editek-ata-pio-test
	rm -f /tmp/editek-ata-pio-test

test-process:
	$(CC) -std=c11 -Wall -Wextra -Werror -I src src/paging.c src/address_space.c src/process.c tests/process_test.c -o /tmp/editek-process-test
	/tmp/editek-process-test
	rm -f /tmp/editek-process-test

test-gdt:
	$(CC) -std=c11 -Wall -Wextra -Werror -I src src/gdt.c tests/gdt_test.c -o /tmp/editek-gdt-test
	/tmp/editek-gdt-test
	rm -f /tmp/editek-gdt-test

test-interrupt-idt:
	$(CC) -std=c11 -Wall -Wextra -Werror -I src src/interrupts.c tests/interrupts_test.c -o /tmp/editek-interrupt-idt-test
	/tmp/editek-interrupt-idt-test
	rm -f /tmp/editek-interrupt-idt-test

test-p0-static-analysis:
	@echo "EDITEK P0 STATIC ANALYSIS: GDT/TSS, IDT/interrupt, syscall, scheduler"
	$(CC) -std=c11 -Wall -Wextra -Werror -I src -I vendor/limine --analyze -Xanalyzer -analyzer-output=text src/gdt.c src/interrupts.c src/syscall.c src/scheduler.c

test-interrupt-frame: test-interrupt-idt test-p0-static-analysis
	$(CC) -std=c11 -Wall -Wextra -Werror -I src tests/interrupt_frame_test.c -o /tmp/editek-interrupt-frame-test
	/tmp/editek-interrupt-frame-test
	rm -f /tmp/editek-interrupt-frame-test
	python3 tests/exception_entry_asm_test.py
	python3 tests/boot_init_order_test.py
test-syscall:
	$(CC) -std=c11 -Wall -Wextra -Werror -fno-builtin -DEDITEK_HOST_TEST -I src src/syscall.c src/app_window_manager.c src/app_data.c src/vfs.c src/editekfs.c src/blockdev.c tests/syscall_test.c -o /tmp/editek-syscall-test
	/tmp/editek-syscall-test
	rm -f /tmp/editek-syscall-test

test-syscall-frame:
	$(CC) -std=c11 -Wall -Wextra -Werror -I src tests/syscall_frame_test.c -o /tmp/editek-syscall-frame-test
	/tmp/editek-syscall-frame-test
	rm -f /tmp/editek-syscall-frame-test
	python3 tests/syscall_entry_asm_test.py

test-sync:
	$(CC) -std=c11 -Wall -Wextra -Werror -I src src/sync.c tests/sync_test.c -o /tmp/editek-sync-test
	/tmp/editek-sync-test
	rm -f /tmp/editek-sync-test

test-pci: test-ahci test-ahci-dma test-ahci-blockdev test-ata
	$(CC) -std=c11 -Wall -Wextra -Werror -I src src/pci.c tests/pci_test.c -o /tmp/editek-pci-test
	/tmp/editek-pci-test
	rm -f /tmp/editek-pci-test

test-thread:
	$(CC) -std=c11 -Wall -Wextra -Werror -I src src/paging.c src/address_space.c src/process.c src/thread.c tests/thread_test.c -o /tmp/editek-thread-test
	/tmp/editek-thread-test
	rm -f /tmp/editek-thread-test

test-elf-loader:
	$(CC) -std=c11 -Wall -Wextra -Werror -I src src/paging.c src/address_space.c src/elf_loader.c tests/elf_loader_test.c -o /tmp/editek-elf-loader-test
	/tmp/editek-elf-loader-test
	rm -f /tmp/editek-elf-loader-test

test-acpi:
	$(CC) -std=c11 -Wall -Wextra -Werror -I src src/acpi.c tests/acpi_test.c -o /tmp/editek-acpi-test
	/tmp/editek-acpi-test
	$(CC) -std=c11 -Wall -Wextra -Werror -I src tests/apic_route_test.c -o /tmp/editek-apic-route-test
	/tmp/editek-apic-route-test
	rm -f /tmp/editek-acpi-test /tmp/editek-apic-route-test

test-sdk-heap: | $(BUILD)
	$(HOSTCC) -std=c11 -O2 -Wall -Wextra -Werror -I sdk/include tests/sdk_heap_test.c sdk/heap.c -o $(BUILD)/sdk-heap-test
	$(BUILD)/sdk-heap-test

test-sdk-string: | $(BUILD)
	$(HOSTCC) -std=c11 -O2 -Wall -Wextra -Werror -fno-builtin -I sdk/include tests/sdk_string_test.c sdk/string.c -o $(BUILD)/sdk-string-test
	$(BUILD)/sdk-string-test

test-sdk-keyboard:
	$(CC) -std=c11 -Wall -Wextra -Werror -I sdk/include tests/sdk_keyboard_test.c -o /tmp/editek-sdk-keyboard-test
	/tmp/editek-sdk-keyboard-test
	rm -f /tmp/editek-sdk-keyboard-test

test-app-window-manager:
	$(CC) -std=c11 -Wall -Wextra -Werror -I src src/app_window_manager.c tests/app_window_manager_test.c -o /tmp/editek-app-window-manager-test
	/tmp/editek-app-window-manager-test
	rm -f /tmp/editek-app-window-manager-test

test-window-manager:
	$(CC) -std=c11 -Wall -Wextra -Werror -I src src/window_manager.c tests/window_manager_test.c -o /tmp/editek-window-manager-test
	/tmp/editek-window-manager-test
	rm -f /tmp/editek-window-manager-test

test-taskbar:
	$(CC) -std=c11 -Wall -Wextra -Werror -I src src/window_manager.c src/taskbar.c tests/taskbar_test.c -o /tmp/editek-taskbar-test
	/tmp/editek-taskbar-test
	rm -f /tmp/editek-taskbar-test

test-boot-mode:
	$(CC) -std=c11 -Wall -Wextra -Werror -I src tests/boot_mode_test.c -o /tmp/editek-boot-mode-test
	/tmp/editek-boot-mode-test
	rm -f /tmp/editek-boot-mode-test

test-installer-flow:
	$(CC) -std=c11 -Wall -Wextra -Werror -I src src/installer_flow.c tests/installer_flow_test.c -o /tmp/editek-installer-flow-test
	/tmp/editek-installer-flow-test
	rm -f /tmp/editek-installer-flow-test


$(BUILD)/edxpack: tools/edxpack.c src/executable_format.h | $(BUILD)
	$(HOSTCC) -std=c11 -O2 -Wall -Wextra -Werror -I src tools/edxpack.c -o $@

edxpack: $(BUILD)/edxpack

test-edxpack: $(BUILD)/edxpack
	python3 tests/edxpack_test.py $(BUILD)/edxpack

$(BUILD)/edipack: tools/edipack.c src/app_package.h src/process.h src/executable_format.h | $(BUILD)
	$(HOSTCC) -std=c11 -O2 -Wall -Wextra -Werror -I src tools/edipack.c -o $@

edipack: $(BUILD)/edipack

test-edipack: $(BUILD)/edipack
	python3 tests/edipack_test.py $(BUILD)/edipack

test-app-package:
	clang -std=c11 -Wall -Wextra -Werror -I src src/blockdev.c src/editekfs.c src/vfs.c src/paging.c src/address_space.c src/elf_loader.c src/fat32.c src/app_data.c src/app_package.c tests/app_package_test.c -o /tmp/editek-app-package-test
	/tmp/editek-app-package-test
	rm -f /tmp/editek-app-package-test

test-fat32:
	clang -std=c11 -Wall -Wextra -Werror -I src src/blockdev.c src/partition.c src/fat32.c src/uefi_installer.c src/editekfs.c src/vfs.c tests/fat32_test.c -o /tmp/editek-fat32-test
	/tmp/editek-fat32-test
	rm -f /tmp/editek-fat32-test

$(BUILD)/hello.o: examples/hello/hello.c sdk/include/editek/syscall.h sdk/include/stdlib.h | $(BUILD)
	$(CC) --target=x86_64-elf -std=c11 -O2 -Wall -Wextra -Werror -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-pie -mno-red-zone -mno-sse -mno-sse2 -mno-mmx -mno-80387 -fno-asynchronous-unwind-tables -fno-unwind-tables -I sdk/include -c $< -o $@

$(BUILD)/hello_start.o: sdk/runtime/start.S | $(BUILD)
	$(CC) --target=x86_64-elf -ffreestanding -fno-pic -fno-pie -mno-red-zone -c $< -o $@

$(BUILD)/sdk_heap.o: sdk/heap.c sdk/include/editek/stdlib.h | $(BUILD)
	$(CC) --target=x86_64-unknown-none-elf -std=c11 -O2 -Wall -Wextra -Werror -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-pie -mno-red-zone -mno-sse -mno-sse2 -mno-mmx -mno-80387 -fno-asynchronous-unwind-tables -fno-unwind-tables -I sdk/include -c $< -o $@

$(BUILD)/sdk_heap_brk.o: sdk/heap_brk.c sdk/include/editek/syscall.h | $(BUILD)
	$(CC) --target=x86_64-unknown-none-elf -std=c11 -O2 -Wall -Wextra -Werror -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-pie -mno-red-zone -mno-sse -mno-sse2 -mno-mmx -mno-80387 -fno-asynchronous-unwind-tables -fno-unwind-tables -I sdk/include -c $< -o $@

$(BUILD)/sdk_stdlib.o: sdk/stdlib.c sdk/include/stdlib.h sdk/include/editek/stdlib.h | $(BUILD)
	$(CC) --target=x86_64-unknown-none-elf -std=c11 -O2 -Wall -Wextra -Werror -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-pie -mno-red-zone -mno-sse -mno-sse2 -mno-mmx -mno-80387 -fno-asynchronous-unwind-tables -fno-unwind-tables -I sdk/include -c $< -o $@

$(BUILD)/sdk_string.o: sdk/string.c sdk/include/string.h | $(BUILD)
	$(CC) --target=x86_64-unknown-none-elf -std=c11 -O2 -Wall -Wextra -Werror -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-pie -mno-red-zone -mno-sse -mno-sse2 -mno-mmx -mno-80387 -fno-asynchronous-unwind-tables -fno-unwind-tables -I sdk/include -c $< -o $@

$(BUILD)/hello.elf: $(BUILD)/hello.o $(BUILD)/hello_start.o $(BUILD)/sdk_heap.o $(BUILD)/sdk_heap_brk.o $(BUILD)/sdk_stdlib.o $(BUILD)/sdk_string.o sdk/linker.ld
	$(LD) -nostdlib -static -z max-page-size=0x1000 -T sdk/linker.ld -o $@ $(BUILD)/hello_start.o $(BUILD)/hello.o $(BUILD)/sdk_heap.o $(BUILD)/sdk_heap_brk.o $(BUILD)/sdk_stdlib.o $(BUILD)/sdk_string.o

$(BUILD)/HELLO.EDX: $(BUILD)/hello.elf $(BUILD)/edxpack
	$(BUILD)/edxpack $< $@

$(BUILD)/HELLO.EDP: $(BUILD)/HELLO.EDX $(BUILD)/edipack
	$(BUILD)/edipack --id hello --name "EDITEK Hello" --version 1.0.0 --permissions file-read,file-write --executable $(BUILD)/HELLO.EDX --output $@

sdk-hello: $(BUILD)/HELLO.EDP
	test -s $(BUILD)/hello.elf
	test -s $(BUILD)/HELLO.EDX
	test -s $(BUILD)/HELLO.EDP

$(BUILD)/window_demo.o: examples/window_demo/window_demo.c sdk/include/editek/syscall.h | $(BUILD)
	$(CC) --target=x86_64-elf -std=c11 -O2 -Wall -Wextra -Werror -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-pie -mno-red-zone -mno-sse -mno-sse2 -mno-mmx -mno-80387 -fno-asynchronous-unwind-tables -fno-unwind-tables -I sdk/include -c $< -o $@

$(BUILD)/window_demo_start.o: sdk/runtime/start.S | $(BUILD)
	$(CC) --target=x86_64-elf -ffreestanding -fno-pic -fno-pie -mno-red-zone -c $< -o $@

$(BUILD)/window_demo.elf: $(BUILD)/window_demo.o $(BUILD)/window_demo_start.o sdk/linker.ld
	$(LD) -nostdlib -static -z max-page-size=0x1000 -T sdk/linker.ld -o $@ $(BUILD)/window_demo_start.o $(BUILD)/window_demo.o

$(BUILD)/WINDOW_DEMO.EDX: $(BUILD)/window_demo.elf $(BUILD)/edxpack
	$(BUILD)/edxpack $< $@

$(BUILD)/WINDOW_DEMO.EDP: $(BUILD)/WINDOW_DEMO.EDX $(BUILD)/edipack
	$(BUILD)/edipack --id window-demo --name "EDITEK Window Demo" --version 1.0.0 --permissions window --executable $(BUILD)/WINDOW_DEMO.EDX --output $@

sdk-window-demo: $(BUILD)/WINDOW_DEMO.EDP
	test -s $(BUILD)/window_demo.elf
	test -s $(BUILD)/WINDOW_DEMO.EDX
	test -s $(BUILD)/WINDOW_DEMO.EDP

$(BUILD)/notepad.o: examples/notepad/notepad.c sdk/include/editek/syscall.h sdk/include/stdlib.h | $(BUILD)
	$(CC) --target=x86_64-elf -std=c11 -O2 -Wall -Wextra -Werror -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-pie -mno-red-zone -mno-sse -mno-sse2 -mno-mmx -mno-80387 -fno-asynchronous-unwind-tables -fno-unwind-tables -I sdk/include -c $< -o $@

$(BUILD)/notepad_start.o: sdk/runtime/start.S | $(BUILD)
	$(CC) --target=x86_64-elf -ffreestanding -fno-pic -fno-pie -mno-red-zone -c $< -o $@

$(BUILD)/notepad.elf: $(BUILD)/notepad.o $(BUILD)/notepad_start.o $(BUILD)/sdk_heap.o $(BUILD)/sdk_heap_brk.o $(BUILD)/sdk_stdlib.o $(BUILD)/sdk_string.o sdk/linker.ld
	$(LD) -nostdlib -static -z max-page-size=0x1000 -T sdk/linker.ld -o $@ $(BUILD)/notepad_start.o $(BUILD)/notepad.o $(BUILD)/sdk_heap.o $(BUILD)/sdk_heap_brk.o $(BUILD)/sdk_stdlib.o $(BUILD)/sdk_string.o

$(BUILD)/NOTEPAD.EDX: $(BUILD)/notepad.elf $(BUILD)/edxpack
	$(BUILD)/edxpack $< $@

$(BUILD)/NOTEPAD.EDP: $(BUILD)/NOTEPAD.EDX $(BUILD)/edipack
	$(BUILD)/edipack --id notepad --name "EDITEK Notepad" --version 1.0.0 --permissions window,file-read,file-write,clipboard-read,clipboard-write --executable $(BUILD)/NOTEPAD.EDX --output $@

sdk-notepad: $(BUILD)/NOTEPAD.EDP
	test -s $(BUILD)/notepad.elf
	test -s $(BUILD)/NOTEPAD.EDX
	test -s $(BUILD)/NOTEPAD.EDP


test-ahci:
	$(CC) -std=c11 -Wall -Wextra -Werror -I src src/paging.c tests/ahci_test.c -o /tmp/editek-ahci-test
	/tmp/editek-ahci-test
	rm -f /tmp/editek-ahci-test

test-ahci-dma:
	$(CC) -std=c11 -Wall -Wextra -Werror -I src src/ahci_dma.c tests/ahci_dma_test.c -o /tmp/editek-ahci-dma-test
	/tmp/editek-ahci-dma-test
	rm -f /tmp/editek-ahci-dma-test

test-ahci-blockdev:
	$(CC) -std=c11 -Wall -Wextra -Werror -I src src/blockdev.c src/partition.c src/fat32.c src/ahci_dma.c src/ahci_blockdev.c tests/ahci_blockdev_test.c -o /tmp/editek-ahci-blockdev-test
	/tmp/editek-ahci-blockdev-test
	rm -f /tmp/editek-ahci-blockdev-test

.PHONY: test-installer-gpt

test-installer-gpt:
	$(HOSTCC) -std=c11 -O2 -Wall -Wextra -Werror -I src src/blockdev.c src/partition.c src/install_layout.c src/install_gpt.c tests/install_gpt_test.c -o /tmp/editek-install-gpt-test
	/tmp/editek-install-gpt-test
	rm -f /tmp/editek-install-gpt-test

test-empty-disk-pipeline:
	$(HOSTCC) -std=c11 -O2 -Wall -Wextra -Werror -I src src/blockdev.c src/partition.c src/install_layout.c src/install_gpt.c src/fat32.c src/fat32_format.c src/editekfs.c src/install_filesystems.c src/uefi_installer.c src/paging.c src/address_space.c src/elf_loader.c src/app_package.c src/vfs.c tests/empty_disk_pipeline_test.c -o /tmp/editek-empty-disk-pipeline-test
	/tmp/editek-empty-disk-pipeline-test
	rm -f /tmp/editek-empty-disk-pipeline-test

.PHONY: test-installer-layout test-install-payload test-installer-filesystems

test-installer-layout:
	$(HOSTCC) -std=c11 -O2 -Wall -Wextra -Werror -I src src/install_layout.c tests/install_layout_test.c -o /tmp/editek-install-layout-test
	/tmp/editek-install-layout-test
	rm -f /tmp/editek-install-layout-test

test-install-payload:
	python3 tests/install_payload_test.py

test-empty-disk-install:
	python3 tests/empty_disk_install_test.py

.PHONY: test-installer-filesystems
test-installer-filesystems:
	$(HOSTCC) -std=c11 -O2 -Wall -Wextra -Werror -I src src/blockdev.c src/fat32.c src/fat32_format.c tests/fat32_format_test.c -o /tmp/editek-fat32-format-test
	/tmp/editek-fat32-format-test
	rm -f /tmp/editek-fat32-format-test
	$(HOSTCC) -std=c11 -O2 -Wall -Wextra -Werror -I src src/blockdev.c src/fat32.c src/fat32_format.c src/editekfs.c src/install_filesystems.c tests/install_filesystems_test.c -o /tmp/editek-install-filesystems-test
	/tmp/editek-install-filesystems-test
	rm -f /tmp/editek-install-filesystems-test


.PHONY: test-system-seed
test-system-seed:
	python3 tests/system_seed_test.py

.PHONY: test-partition-plan
test-partition-plan:
	$(HOSTCC) -std=c11 -O2 -Wall -Wextra -Werror -I src src/partition_plan.c tests/partition_plan_test.c -o /tmp/editek-partition-plan-test
	/tmp/editek-partition-plan-test
	rm -f /tmp/editek-partition-plan-test

.PHONY: test-gpt-edit
# Exercises GPT primary/backup metadata edits against a disposable memory disk.
test-gpt-edit:
	$(HOSTCC) -std=c11 -O2 -Wall -Wextra -Werror -I src src/gpt_edit.c src/blockdev.c tests/gpt_edit_test.c -o /tmp/editek-gpt-edit-test
	/tmp/editek-gpt-edit-test
	rm -f /tmp/editek-gpt-edit-test
