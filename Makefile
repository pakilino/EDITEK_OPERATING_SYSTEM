CC := clang
LD := ld.lld
HOSTCC ?= cc

BUILD := build
KERNEL := $(BUILD)/editek-kernel.elf
C_SOURCES := src/kernel.c src/fpu.c src/gdt.c src/address_space.c src/process.c src/thread.c src/heap.c src/kernel_heap.c src/paging.c src/cpu.c src/vfs.c src/memory.c src/interrupts.c src/scheduler.c src/blockdev.c src/ata_pio.c src/editekfs.c src/fat32.c src/partition.c src/sync.c src/pci.c src/net.c src/netdev.c src/net_route.c src/net_config.c src/net_dhcp.c src/net_dns.c src/net_stack.c src/net_arp_endpoint.c src/net_icmp_echo.c src/net_loopback.c src/net_udp.c src/net_dhcp_client.c src/syscall.c src/window_manager.c src/elf_loader.c src/app_package.c src/acpi.c src/apic.c src/apic_routes.c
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

.PHONY: all clean edipack edxpack test-edxpack test-edipack example-hello example-hello-package example-notepad example-notepad-package test-notepad-package test-notepad-editor test-sdk test-sdk-heap test-sdk-string test-sdk-ui test-app-package test-fat32 test-apic-routes test-acpi test-elf-loader check-tools test-thread test-fpu-context test-process test-gdt test-interrupt-frame test-memory test-paging test-address-space test-heap test-cpu test-vfs test-blockdev test-editekfs test-partition test-window-manager test-net qemu-storage-test

all: check-tools $(KERNEL)

$(BUILD)/hello.o: examples/hello/hello.c sdk/include/editek/syscall.h | $(BUILD)
	$(CC) --target=x86_64-elf -std=c11 -O2 -Wall -Wextra -Werror -ffreestanding -fno-stack-protector -fno-pic -fno-pie -mno-red-zone -mno-sse -mno-sse2 -mno-mmx -mno-80387 -I sdk/include -c $< -o $@

$(BUILD)/notepad.o: examples/notepad/notepad.c examples/notepad/editor.h sdk/include/editek/syscall.h sdk/include/stdlib.h sdk/include/string.h | $(BUILD)
	$(CC) --target=x86_64-elf -std=c11 -O2 -Wall -Wextra -Werror -ffreestanding -fno-stack-protector -fno-pic -fno-pie -mno-red-zone -mno-sse -mno-sse2 -mno-mmx -mno-80387 -I sdk/include -c $< -o $@

$(BUILD)/sdk_heap.o: sdk/heap.c sdk/include/editek/stdlib.h | $(BUILD)
	$(CC) --target=x86_64-elf -std=c11 -O2 -Wall -Wextra -Werror -ffreestanding -fno-stack-protector -fno-pic -fno-pie -mno-red-zone -mno-sse -mno-sse2 -mno-mmx -mno-80387 -I sdk/include -c $< -o $@

$(BUILD)/sdk_heap_brk.o: sdk/heap_brk.c sdk/include/editek/syscall.h | $(BUILD)
	$(CC) --target=x86_64-elf -std=c11 -O2 -Wall -Wextra -Werror -ffreestanding -fno-stack-protector -fno-pic -fno-pie -mno-red-zone -mno-sse -mno-sse2 -mno-mmx -mno-80387 -I sdk/include -c $< -o $@

$(BUILD)/sdk_string.o: sdk/string.c sdk/include/string.h | $(BUILD)
	$(CC) --target=x86_64-elf -std=c11 -O2 -Wall -Wextra -Werror -ffreestanding -fno-stack-protector -fno-pic -fno-pie -mno-red-zone -mno-sse -mno-sse2 -mno-mmx -mno-80387 -fno-builtin -I sdk/include -c $< -o $@

$(BUILD)/sdk_stdlib.o: sdk/stdlib.c sdk/include/stdlib.h sdk/include/editek/stdlib.h | $(BUILD)
	$(CC) --target=x86_64-elf -std=c11 -O2 -Wall -Wextra -Werror -ffreestanding -fno-stack-protector -fno-pic -fno-pie -mno-red-zone -mno-sse -mno-sse2 -mno-mmx -mno-80387 -fno-builtin -I sdk/include -c $< -o $@

$(BUILD)/notepad.ELF: $(BUILD)/start.o $(BUILD)/notepad.o $(BUILD)/sdk_heap.o $(BUILD)/sdk_heap_brk.o $(BUILD)/sdk_string.o $(BUILD)/sdk_stdlib.o sdk/linker.ld
	$(CC) --target=x86_64-elf -nostdlib -static -no-pie -fuse-ld=lld -Wl,-T,sdk/linker.ld -Wl,--build-id=none -Wl,-z,max-page-size=0x1000 -Wl,-z,noexecstack -o $@ $(BUILD)/start.o $(BUILD)/notepad.o $(BUILD)/sdk_heap.o $(BUILD)/sdk_heap_brk.o $(BUILD)/sdk_string.o $(BUILD)/sdk_stdlib.o

$(BUILD)/notepad.EDX: $(BUILD)/notepad.ELF $(BUILD)/edxpack
	$(BUILD)/edxpack $< $@

example-notepad: $(BUILD)/notepad.EDX

$(BUILD)/notepad.EDP: $(BUILD)/notepad.EDX $(BUILD)/edipack
	$(BUILD)/edipack --id notepad --name "EDITEK Notepad" --version 1.0.0 --permissions window,file-read,file-write,clipboard-read,clipboard-write --executable $(BUILD)/notepad.EDX --output $@

example-notepad-package: $(BUILD)/notepad.EDP

test-notepad-package: $(BUILD)/notepad.EDP
	python3 tests/sdk_hello_test.py $(BUILD)/notepad.EDP notepad "EDITEK Notepad" "NOTEPAD.EDX" 31

$(BUILD)/start.o: sdk/runtime/start.S | $(BUILD)
	$(CC) --target=x86_64-elf -c $< -o $@

$(BUILD)/hello.ELF: $(BUILD)/start.o $(BUILD)/hello.o $(BUILD)/sdk_heap.o $(BUILD)/sdk_heap_brk.o $(BUILD)/sdk_string.o $(BUILD)/sdk_stdlib.o sdk/linker.ld
	$(CC) --target=x86_64-elf -nostdlib -static -no-pie -fuse-ld=lld -Wl,-T,sdk/linker.ld -Wl,--build-id=none -Wl,-z,max-page-size=0x1000 -Wl,-z,noexecstack -o $@ $(BUILD)/start.o $(BUILD)/hello.o $(BUILD)/sdk_heap.o $(BUILD)/sdk_heap_brk.o $(BUILD)/sdk_string.o $(BUILD)/sdk_stdlib.o

$(BUILD)/hello.EDX: $(BUILD)/hello.ELF $(BUILD)/edxpack
	$(BUILD)/edxpack $< $@

example-hello: $(BUILD)/hello.EDX

$(BUILD)/hello.EDP: $(BUILD)/hello.EDX $(BUILD)/edipack
	$(BUILD)/edipack --id hello --name "EDITEK Hello" --version 1.0.0 --executable $(BUILD)/hello.EDX --output $@

example-hello-package: $(BUILD)/hello.EDP

test-sdk: example-hello-package
	python3 tests/sdk_hello_test.py $(BUILD)/hello.EDP

test-notepad-editor: | $(BUILD)
	$(HOSTCC) -std=c11 -O2 -Wall -Wextra -Werror -I examples/notepad tests/notepad_editor_test.c -o $(BUILD)/notepad-editor-test
	$(BUILD)/notepad-editor-test

test-sdk-heap: | $(BUILD)
	$(HOSTCC) -std=c11 -O2 -Wall -Wextra -Werror -I sdk/include tests/sdk_heap_test.c sdk/heap.c -o $(BUILD)/sdk-heap-test
	$(BUILD)/sdk-heap-test

test-sdk-string: | $(BUILD)
	$(HOSTCC) -std=c11 -O2 -Wall -Wextra -Werror -fno-builtin -I sdk/include tests/sdk_string_test.c sdk/string.c -o $(BUILD)/sdk-string-test
	$(BUILD)/sdk-string-test

test-sdk-ui: | $(BUILD)
	$(HOSTCC) -std=c11 -O2 -Wall -Wextra -Werror -I sdk/include tests/sdk_ui_test.c -o $(BUILD)/sdk-ui-test
	$(BUILD)/sdk-ui-test

$(BUILD)/edxpack: tools/edxpack.c src/executable_format.h | $(BUILD)
	$(HOSTCC) -std=c11 -O2 -Wall -Wextra -Werror -I src tools/edxpack.c -o $@

edxpack: $(BUILD)/edxpack

test-edxpack: $(BUILD)/edxpack
	python3 tests/edxpack_test.py $(BUILD)/edxpack

$(BUILD)/edipack: tools/edipack.c src/app_package.h src/executable_format.h | $(BUILD)
	$(HOSTCC) -std=c11 -O2 -Wall -Wextra -Werror -I src tools/edipack.c -o $@

edipack: $(BUILD)/edipack

test-edipack: $(BUILD)/edipack
	python3 tests/edipack_test.py $(BUILD)/edipack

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

test-vfs:
	$(CC) -std=c11 -Wall -Wextra -Werror -I src src/blockdev.c src/editekfs.c src/vfs.c tests/vfs_test.c -o /tmp/editek-vfs-test
	/tmp/editek-vfs-test
	$(CC) -std=c11 -Wall -Wextra -Werror -I src src/blockdev.c src/editekfs.c src/vfs.c tests/vfs_storage_test.c -o /tmp/editek-vfs-storage-test
	/tmp/editek-vfs-storage-test
	rm -f /tmp/editek-vfs-test /tmp/editek-vfs-storage-test

clean:
	rm -rf $(BUILD)

test-blockdev:
	$(CC) -std=c11 -Wall -Wextra -Werror -I src src/blockdev.c tests/blockdev_test.c -o /tmp/editek-blockdev-test
	/tmp/editek-blockdev-test
	rm -f /tmp/editek-blockdev-test

# Disposable QEMU image only: build a kernel that exercises real ATA sector I/O.
qemu-storage-test:
	$(MAKE) clean
	$(MAKE) $(BUILD)/notepad.EDP
	$(MAKE) CFLAGS="$(CFLAGS) -DEDITEK_QEMU_STORAGE_TEST" all

test-editekfs:
	$(CC) -std=c11 -Wall -Wextra -Werror -I src src/blockdev.c src/editekfs.c tests/editekfs_test.c -o /tmp/editek-editekfs-test
	/tmp/editek-editekfs-test
	rm -f /tmp/editek-editekfs-test

test-partition:
	$(CC) -std=c11 -Wall -Wextra -Werror -I src src/blockdev.c src/partition.c tests/partition_test.c -o /tmp/editek-partition-test
	/tmp/editek-partition-test
	rm -f /tmp/editek-partition-test

test-process:
	$(CC) -std=c11 -Wall -Wextra -Werror -I src src/paging.c src/address_space.c src/process.c tests/process_test.c -o /tmp/editek-process-test
	/tmp/editek-process-test
	rm -f /tmp/editek-process-test

test-gdt:
	$(CC) -std=c11 -Wall -Wextra -Werror -I src src/gdt.c tests/gdt_test.c -o /tmp/editek-gdt-test
	/tmp/editek-gdt-test
	rm -f /tmp/editek-gdt-test

test-interrupt-frame:
	$(CC) -std=c11 -Wall -Wextra -Werror -I src tests/interrupt_frame_test.c -o /tmp/editek-interrupt-frame-test
	/tmp/editek-interrupt-frame-test
	rm -f /tmp/editek-interrupt-frame-test
test-syscall-frame:
	$(CC) -std=c11 -Wall -Wextra -Werror -I src tests/syscall_frame_test.c -o /tmp/editek-syscall-frame-test
	/tmp/editek-syscall-frame-test
	rm -f /tmp/editek-syscall-frame-test

test-sync:
	$(CC) -std=c11 -Wall -Wextra -Werror -I src src/sync.c tests/sync_test.c -o /tmp/editek-sync-test
	/tmp/editek-sync-test
	rm -f /tmp/editek-sync-test

test-pci:
	$(CC) -std=c11 -Wall -Wextra -Werror -I src src/pci.c tests/pci_test.c -o /tmp/editek-pci-test
	/tmp/editek-pci-test
	rm -f /tmp/editek-pci-test

test-fpu-context: | $(BUILD)
	$(HOSTCC) -std=c11 -O2 -Wall -Wextra -Werror -I src tests/fpu_context_switch_test.c src/fpu.c src/context_switch.S -o $(BUILD)/fpu-context-test
	$(BUILD)/fpu-context-test

test-thread:
	$(CC) -std=c11 -Wall -Wextra -Werror -I src src/paging.c src/address_space.c src/process.c src/thread.c src/fpu.c tests/thread_test.c -o /tmp/editek-thread-test
	/tmp/editek-thread-test
	rm -f /tmp/editek-thread-test

test-elf-loader:
	$(CC) -std=c11 -Wall -Wextra -Werror -I src src/paging.c src/address_space.c src/process.c src/elf_loader.c tests/elf_loader_test.c -o /tmp/editek-elf-loader-test
	/tmp/editek-elf-loader-test
	rm -f /tmp/editek-elf-loader-test

test-fat32:
	$(CC) -std=c11 -Wall -Wextra -Werror -I src src/blockdev.c src/fat32.c tests/fat32_test.c -o /tmp/editek-fat32-test
	/tmp/editek-fat32-test
	rm -f /tmp/editek-fat32-test

test-app-package:
	$(CC) -std=c11 -Wall -Wextra -Werror -I src src/blockdev.c src/editekfs.c src/fat32.c src/vfs.c src/paging.c src/address_space.c src/process.c src/thread.c src/fpu.c src/elf_loader.c src/app_package.c tests/app_package_test.c -o /tmp/editek-app-package-test
	/tmp/editek-app-package-test
	rm -f /tmp/editek-app-package-test

test-window-manager:
	$(CC) -std=c11 -Wall -Wextra -Werror -I src src/window_manager.c tests/window_manager_test.c -o /tmp/editek-window-manager-test
	/tmp/editek-window-manager-test
	rm -f /tmp/editek-window-manager-test

test-acpi:
	$(CC) -std=c11 -Wall -Wextra -Werror -I src src/acpi.c tests/acpi_test.c -o /tmp/editek-acpi-test
	/tmp/editek-acpi-test
	rm -f /tmp/editek-acpi-test


test-apic-routes:
	$(CC) -std=c11 -Wall -Wextra -Werror -I src src/apic_routes.c tests/apic_routes_test.c -o /tmp/editek-apic-routes-test
	/tmp/editek-apic-routes-test
	rm -f /tmp/editek-apic-routes-test


test-net:
	$(CC) -std=c11 -Wall -Wextra -Werror -I src src/net.c src/netdev.c src/net_route.c src/net_config.c src/net_dhcp.c src/net_dns.c src/net_stack.c src/net_arp_endpoint.c src/net_icmp_echo.c src/net_loopback.c src/net_udp.c src/net_dhcp_client.c tests/net_test.c -o /tmp/editek-net-test
	/tmp/editek-net-test
	rm -f /tmp/editek-net-test
