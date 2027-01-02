#include <stdint.h>
#include <stddef.h>
#include "limine.h"
#include "vfs.h"
#include "memory.h"
#include "ata_pio.h"
#include "ahci.h"
#include "ahci_dma.h"
#include "ahci_blockdev.h"
#include "pci.h"
#include "editekfs.h"
#include "partition.h"
#include "fat32.h"
#include "uefi_installer.h"
#include "install_layout.h"
#include "install_gpt.h"
#include "install_filesystems.h"
#include "scheduler.h"
#include "cpu.h"
#include "paging.h"
#include "heap.h"
#include "gdt.h"
#include "process.h"
#include "thread.h"
#include "sync.h"
#include "syscall.h"
#include "elf_loader.h"
#include "executable_format.h"
#include "acpi.h"
#include "apic.h"
#include "window_manager.h"
#include "app_window_manager.h"
static editek_process_manager_t kernel_process_manager;
static uint32_t desktop_process_id;
typedef struct {
    int pci_ide_found;
    uint8_t ide_compatibility_channels;
    int ahci_found;
    int ahci_device_valid;
    editek_pci_device_t ahci_device;
    int nvme_found;
} storage_controller_inventory_t;
static storage_controller_inventory_t diagnostics_controllers;
static size_t diagnostics_storage_device_count;
static int diagnostics_ahci_prepare_attempted;
static int diagnostics_ahci_hba_ready;
static editek_ahci_hba_prepare_status_t diagnostics_ahci_prepare_status =
    EDI_AHCI_HBA_PREPARE_INVALID;
static int diagnostics_ahci_sata_scan_valid;
static unsigned diagnostics_ahci_sata_port_count;
static int diagnostics_ahci_dma_ready;
static int diagnostics_ahci_identify_attempted;
static int diagnostics_ahci_identify_success;
static uint32_t diagnostics_ahci_bar5;
static uint32_t diagnostics_ahci_version;
static uint32_t diagnostics_ahci_capabilities;
static uint32_t diagnostics_ahci_ports_implemented;
static uint32_t diagnostics_ahci_sample_sata_status;
static uint32_t diagnostics_ahci_sample_signature;
static unsigned diagnostics_ahci_sample_port;
static int diagnostics_ahci_sample_port_valid;
static void storage_diag_hex32(char out[11], uint32_t value) {
    static const char digits[] = "0123456789ABCDEF";
    out[0] = '0'; out[1] = 'x';
    for (unsigned i = 0; i < 8u; ++i)
        out[2u + i] = digits[(value >> ((7u - i) * 4u)) & 0x0fu];
    out[10] = 0;
}
static editek_cpu_info_t diagnostics_cpu;
static int diagnostics_mouse_available;
static block_device_t storage_devices[ATA_PIO_MAX_DEVICES + 32];
static size_t storage_count;
static editek_ahci_port_dma_resources_t ahci_port_dma_resources[32];
static editek_ahci_blockdev_context_t ahci_blockdev_contexts[32];
static editek_ahci_port_mmio_ops_t ahci_blockdev_port_ops;
static uint8_t ahci_port_identified[32];
static uint64_t ahci_port_sector_counts[32];
static uint8_t ahci_port_flush_commands[32];
static uint8_t ahci_port_writable[32];
static char ahci_device_names[32][8];
static int power_confirm_action;
static int power_message_visible;
static const char *power_message;
static edi_acpi_power_info_t acpi_power_info;
static uint64_t storage_ahci_dma_alloc(void *context, size_t pages,
                                           uint64_t max_address) {
    (void)context;
    return pmm_alloc_contiguous_pages(pages, max_address);
}
static int storage_ahci_dma_free(void *context, uint64_t physical,
                                 size_t pages) {
    (void)context;
    return pmm_free_contiguous_pages(physical, pages);
}
static void *storage_ahci_dma_phys_to_virt(void *context, uint64_t physical) {
    (void)context;
    return pmm_phys_to_virt(physical);
}
static uint32_t storage_pci_config_read(void *context, uint8_t bus,
                                       uint8_t device, uint8_t function,
                                       uint8_t offset) {
    (void)context;
    return editek_pci_config_read32(bus, device, function, offset);
}
static uint16_t storage_pci_config_read16(void *context, uint8_t bus,
                                            uint8_t device, uint8_t function,
                                            uint8_t offset) {
    (void)context;
    return editek_pci_config_read16(bus, device, function, offset);
}
static int storage_pci_config_write16(void *context, uint8_t bus,
                                      uint8_t device, uint8_t function,
                                      uint8_t offset, uint16_t value) {
    (void)context;
    return editek_pci_config_write16(bus, device, function, offset, value);
}
static uint32_t storage_ahci_mmio_read32(void *context, uint32_t offset) {
    if (!context || (offset & 3u) || offset > EDI_AHCI_REG_BOHC)
        return UINT32_MAX;
    volatile uint32_t *registers = (volatile uint32_t *)context;
    return registers[offset / sizeof(uint32_t)];
}
static int storage_ahci_mmio_write32(void *context, uint32_t offset,
                                     uint32_t value) {
    if (!context || (offset & 3u) || offset > EDI_AHCI_REG_BOHC)
        return 0;
    volatile uint32_t *registers = (volatile uint32_t *)context;
    registers[offset / sizeof(uint32_t)] = value;
    return 1;
}
static uint32_t storage_ahci_port_read32(void *context, unsigned port,
                                          uint32_t offset) {
    if (!context || port >= 32u || (offset & 3u) ||
        offset > EDI_AHCI_PORT_REG_CI)
        return UINT32_MAX;
    volatile uint8_t *base = (volatile uint8_t *)context;
    volatile uint32_t *reg = (volatile uint32_t *)(base +
        EDI_AHCI_PORT_BASE + port * EDI_AHCI_PORT_STRIDE + offset);
    return *reg;
}
static int storage_ahci_port_write32(void *context, unsigned port,
                                     uint32_t offset, uint32_t value) {
    if (!context || port >= 32u || (offset & 3u) ||
        offset > EDI_AHCI_PORT_REG_CI)
        return 0;
    volatile uint8_t *base = (volatile uint8_t *)context;
    volatile uint32_t *reg = (volatile uint32_t *)(base +
        EDI_AHCI_PORT_BASE + port * EDI_AHCI_PORT_STRIDE + offset);
    *reg = value;
    return 1;
}
static void storage_ahci_relax(void *context) {
    (void)context;
    __asm__ volatile ("pause");
}
static int storage_controller_visit(void *context, const editek_pci_device_t *device) {
    storage_controller_inventory_t *inventory = (storage_controller_inventory_t *)context;
    if (device->class_code == 0x01u && device->subclass == 0x01u) {
        inventory->pci_ide_found = 1;
        inventory->ide_compatibility_channels |= editek_pci_ide_compatibility_channels(
            device->class_code, device->subclass, device->programming_interface);
    }
    if (editek_pci_is_ahci_controller(device->class_code, device->subclass)) {
        inventory->ahci_found = 1;
        if (!inventory->ahci_device_valid &&
            editek_pci_is_ahci_1_0_controller(device->class_code,
                                               device->subclass,
                                               device->programming_interface)) {
            inventory->ahci_device = *device;
            inventory->ahci_device_valid = 1;
        }
    }
    if (editek_pci_is_nvme_controller(device->class_code, device->subclass)) inventory->nvme_found = 1;
    return 1;
}
#include "taskbar.h"
#include "installer_flow.h"
#include "boot_mode.h"
#include "app_package.h"
#include "app_data.h"
#include "power.h"

/* EDITEK OS framebuffer desktop shell.
 * Application windows are tracked by the native window manager; input,
 * drawing order, focus, movement, resizing, minimize and close are routed
 * through its window records.
 */
__attribute__((used, section(".limine_requests_start")))
static volatile uint64_t requests_start[] = LIMINE_REQUESTS_START_MARKER;
__attribute__((used, section(".limine_requests")))
static volatile uint64_t base_revision[3] = LIMINE_BASE_REVISION(4);
__attribute__((used, section(".limine_requests")))
static volatile struct limine_rsdp_request rsdp_request = {
    .id = LIMINE_RSDP_REQUEST_ID, .revision = 0, .response = NULL
};
__attribute__((used, section(".limine_requests")))
static volatile struct limine_framebuffer_request framebuffer_request = {
    .id = LIMINE_FRAMEBUFFER_REQUEST_ID, .revision = 0, .response = NULL
};
__attribute__((used, section(".limine_requests")))
static volatile struct limine_memmap_request memmap_request = {
    .id = LIMINE_MEMMAP_REQUEST_ID, .revision = 0, .response = NULL
};
__attribute__((used, section(".limine_requests")))
static volatile struct limine_hhdm_request hhdm_request = {
    .id = LIMINE_HHDM_REQUEST_ID, .revision = 0, .response = NULL
};
__attribute__((used, section(".limine_requests")))
static volatile struct limine_tsc_frequency_request tsc_frequency_request = {
    .id = LIMINE_TSC_FREQUENCY_REQUEST_ID, .revision = 0, .response = NULL
};
__attribute__((used, section(".limine_requests")))
static volatile struct limine_executable_cmdline_request executable_cmdline_request = {
    .id = LIMINE_EXECUTABLE_CMDLINE_REQUEST_ID, .revision = 0, .response = NULL
};
__attribute__((used, section(".limine_requests")))
static volatile struct limine_executable_file_request executable_file_request = {
    .id = LIMINE_EXECUTABLE_FILE_REQUEST_ID, .revision = 0, .response = NULL
};
__attribute__((used, section(".limine_requests")))
static volatile struct limine_firmware_type_request firmware_type_request = {
    .id = LIMINE_FIRMWARE_TYPE_REQUEST_ID, .revision = 0, .response = NULL
};
static struct limine_internal_module installer_uefi_module = {
    .path = "../EFI/EDITEK/BOOTX64.EFI",
    .string = "editek-uefi-installed-bootloader",
    .flags = 0
};
static struct limine_internal_module installer_config_module = {
    .path = "../limine.conf",
    .string = "editek-limine-config",
    .flags = 0
};
static struct limine_internal_module installer_installed_config_module = {
    .path = "../limine-installed.conf",
    .string = "editek-installed-limine-config",
    .flags = 0
};
static struct limine_internal_module installer_hello_module = {
    .path = "../applications/HELLO.EDP",
    .string = "editek-app-hello",
    .flags = 0
};
static struct limine_internal_module installer_window_demo_module = {
    .path = "../applications/WINDOW_DEMO.EDP",
    .string = "editek-app-window-demo",
    .flags = 0
};
static struct limine_internal_module installer_notepad_module = {
    .path = "../applications/NOTEPAD.EDP",
    .string = "editek-app-notepad",
    .flags = 0
};
static struct limine_internal_module *installer_internal_modules[] = {
    &installer_uefi_module,
    &installer_config_module,
    &installer_installed_config_module,
    &installer_hello_module,
    &installer_window_demo_module,
    &installer_notepad_module
};
__attribute__((used, section(".limine_requests")))
static volatile struct limine_module_request installer_module_request = {
    .id = LIMINE_MODULE_REQUEST_ID,
    .revision = 1,
    .response = NULL,
    .internal_module_count = 6,
    .internal_modules = installer_internal_modules
};
static struct limine_file *installer_kernel_file;
static struct limine_file *installer_uefi_bootloader_file;
static struct limine_file *installer_limine_config_file;
static struct limine_file *installer_installed_limine_config_file;
static struct limine_file *installer_app_hello_file;
static struct limine_file *installer_app_window_demo_file;
static struct limine_file *installer_app_notepad_file;
__attribute__((used, section(".limine_requests_end")))
static volatile uint64_t requests_end[] = LIMINE_REQUESTS_END_MARKER;

static const void *acpi_phys_map(void *ctx, uint64_t pa, size_t length) {
    uint64_t offset = (uint64_t)(uintptr_t)ctx;
    if (!length || pa > UINT64_MAX - offset || pa + length < pa) return NULL;
    return (const void *)(uintptr_t)(offset + pa);
}
static int kernel_module_string_equal(const char *left,
                                        const char *right) {
    if (!left || !right) return 0;
    while (*left && *right && *left == *right) {
        ++left;
        ++right;
    }
    return *left == 0 && *right == 0;
}

static struct limine_file *kernel_find_installer_module(const char *identifier) {
    struct limine_module_response *response = installer_module_request.response;
    if (!response || !response->modules || !identifier) return NULL;
    for (uint64_t i = 0; i < response->module_count; ++i) {
        struct limine_file *file = response->modules[i];
        if (!file || !file->address || !file->size || !file->string)
            continue;
        if (kernel_module_string_equal(file->string, identifier))
            return file;
    }
    return NULL;
}

static void kernel_installer_modules_init(void) {
    struct limine_executable_file_response *executable =
        executable_file_request.response;
    installer_kernel_file = executable ? executable->executable_file : NULL;
    installer_uefi_bootloader_file =
        kernel_find_installer_module("editek-uefi-installed-bootloader");
    installer_limine_config_file =
        kernel_find_installer_module("editek-limine-config");
    installer_installed_limine_config_file =
        kernel_find_installer_module("editek-installed-limine-config");
    installer_app_hello_file =
        kernel_find_installer_module("editek-app-hello");
    installer_app_window_demo_file =
        kernel_find_installer_module("editek-app-window-demo");
    installer_app_notepad_file =
        kernel_find_installer_module("editek-app-notepad");
}

static int kernel_installer_modules_ready(void) {
    return installer_kernel_file && installer_kernel_file->address &&
           installer_kernel_file->size &&
           installer_uefi_bootloader_file && installer_limine_config_file &&
           installer_installed_limine_config_file &&
           installer_app_hello_file && installer_app_window_demo_file &&
           installer_app_notepad_file;
}

static int kernel_storage_setup_requested(void) {
    struct limine_executable_cmdline_response *response =
        executable_cmdline_request.response;
    return response &&
        editek_boot_mode_parse(response->cmdline) ==
            EDITEK_BOOT_MODE_STORAGE_SETUP;
}

/* Reject a merely mountable but incomplete volume as the installed root. */
static int kernel_installed_root_validate(void) {
    static const char *const required_files[] = {
        "/DOCUMENTS/WELCOME.TXT",
        "/SYSTEM/README.TXT"
    };
    for (size_t i = 0; i < sizeof(required_files) / sizeof(required_files[0]); ++i)
        if (vfs_find_path(required_files[i]) < 0)
            return 0;
    static const char *const required_apps[] = {
        "hello", "window-demo", "notepad"
    };
    editek_package_manifest_t manifest;
    char executable_path[128];
    static const char prefix[] = "/APPLICATIONS/";
    for (size_t i = 0; i < sizeof(required_apps) / sizeof(required_apps[0]); ++i) {
        if (!editek_package_get_manifest(required_apps[i], &manifest))
            return 0;
        size_t position = 0;
        for (size_t j = 0; j < sizeof(prefix) - 1u; ++j)
            executable_path[position++] = prefix[j];
        for (size_t j = 0; required_apps[i][j]; ++j) {
            if (position + 1u >= sizeof(executable_path)) return 0;
            executable_path[position++] = required_apps[i][j];
        }
        if (position + 1u >= sizeof(executable_path)) return 0;
        executable_path[position++] = '/';
        for (size_t j = 0; manifest.executable_name[j]; ++j) {
            if (position + 1u >= sizeof(executable_path)) return 0;
            executable_path[position++] = manifest.executable_name[j];
        }
        executable_path[position] = 0;
        int executable_node = vfs_find_path(executable_path);
        const vfs_node_t *executable = vfs_get(executable_node);
        if (!executable || executable->type != VFS_FILE ||
            executable->size < sizeof(editek_executable_header_t))
            return 0;

        /* Read the on-disk header: a filename/manifest alone is not a
           launchable application. Keep boot validation bounded and avoid
           allocating the full executable during early startup. */
        editek_executable_header_t header;
        size_t header_bytes = 0u;
        if (!vfs_read_file_data(executable_node, 0u, &header,
                                sizeof(header), &header_bytes) ||
            header_bytes != sizeof(header) ||
            header.magic[0] != 'E' || header.magic[1] != 'D' ||
            header.magic[2] != 'I' || header.magic[3] != 'T' ||
            header.magic[4] != 'E' || header.magic[5] != 'K' ||
            header.magic[6] != 'X' || header.magic[7] != '1' ||
            header.version != EDI_EXECUTABLE_VERSION ||
            header.architecture != EDI_EXECUTABLE_ARCH_X86_64 ||
            header.header_size != sizeof(header) ||
            !header.segment_count ||
            header.segment_count > EDI_EXECUTABLE_MAX_SEGMENTS ||
            header.image_size != executable->size)
            return 0;

        /* Validate checksum, segment table bounds, load addresses, overlap,
           permissions, and executable entry point using the same validator
           used by the application loader. Cap early-boot allocation at 16 MiB. */
        const size_t max_boot_app_size = 16u * 1024u * 1024u;
        if (executable->size > max_boot_app_size)
            return 0;
        size_t image_size = (size_t)executable->size;
        uint8_t *image = kmalloc(image_size);
        if (!image)
            return 0;
        size_t image_bytes = 0u;
        editek_elf_image_info_t image_info;
        int image_read = vfs_read_file_data(executable_node, 0u, image,
                                            image_size, &image_bytes);
        int image_valid = image_read && image_bytes == image_size &&
            editek_executable_validate(image, image_size, &image_info);
        kfree(image);
        if (!image_valid)
            return 0;
    }
    return 1;
}

static int kernel_uefi_firmware_active(void) {
    struct limine_firmware_type_response *response =
        firmware_type_request.response;
    return response && response->firmware_type == LIMINE_FIRMWARE_TYPE_EFI64;
}

static void halt_forever(void) {
    for (;;) __asm__ volatile ("cli; hlt");
}

static uint32_t rgb(const struct limine_framebuffer *fb,
                    uint8_t r, uint8_t g, uint8_t b) {
    uint32_t p = 0;
    if (fb->red_mask_size) p |= ((uint32_t)(r >> (8 - fb->red_mask_size))) << fb->red_mask_shift;
    if (fb->green_mask_size) p |= ((uint32_t)(g >> (8 - fb->green_mask_size))) << fb->green_mask_shift;
    if (fb->blue_mask_size) p |= ((uint32_t)(b >> (8 - fb->blue_mask_size))) << fb->blue_mask_shift;
    return p;
}

static int rect_clip_enabled;
static uint64_t rect_clip_left, rect_clip_top, rect_clip_right, rect_clip_bottom;

static void rect_clip_set(uint64_t x, uint64_t y, uint64_t width, uint64_t height) {
    rect_clip_left = x;
    rect_clip_top = y;
    rect_clip_right = x + width;
    rect_clip_bottom = y + height;
    rect_clip_enabled = 1;
}

static void rect_clip_reset(void) {
    rect_clip_enabled = 0;
}

static void rect(volatile uint32_t *p, uint64_t pitch, uint64_t sw, uint64_t sh,
                 int64_t x, int64_t y, uint64_t w, uint64_t h, uint32_t c) {
    if (x < 0 || y < 0 || (uint64_t)x >= sw || (uint64_t)y >= sh) return;
    if (w > sw - (uint64_t)x) w = sw - (uint64_t)x;
    if (h > sh - (uint64_t)y) h = sh - (uint64_t)y;
    if (rect_clip_enabled) {
        uint64_t ux = (uint64_t)x, uy = (uint64_t)y;
        if (ux >= rect_clip_right || uy >= rect_clip_bottom ||
            ux + w <= rect_clip_left || uy + h <= rect_clip_top) return;
        if (ux < rect_clip_left) { w -= rect_clip_left - ux; x = (int64_t)rect_clip_left; ux = rect_clip_left; }
        if (uy < rect_clip_top) { h -= rect_clip_top - uy; y = (int64_t)rect_clip_top; uy = rect_clip_top; }
        if (w > rect_clip_right - ux) w = rect_clip_right - ux;
        if (h > rect_clip_bottom - uy) h = rect_clip_bottom - uy;
    }
    for (uint64_t yy = 0; yy < h; ++yy)
        for (uint64_t xx = 0; xx < w; ++xx)
            p[((uint64_t)y + yy) * pitch + (uint64_t)x + xx] = c;
}


/* Small built-in 5x7 uppercase font for the first interactive shell. */
static const uint8_t *glyph(char ch) {
    static const uint8_t blank[7]={0,0,0,0,0,0,0};
    static const uint8_t font[36][7]={
      {14,17,17,31,17,17,17},{30,17,17,30,17,17,30},{14,17,16,16,16,17,14},
      {30,17,17,17,17,17,30},{31,16,16,30,16,16,31},{31,16,16,30,16,16,16},
      {14,17,16,23,17,17,15},{17,17,17,31,17,17,17},{14,4,4,4,4,4,14},
      {7,2,2,2,18,18,12},{17,18,20,24,20,18,17},{16,16,16,16,16,16,31},
      {17,27,21,21,17,17,17},{17,25,21,19,17,17,17},{14,17,17,17,17,17,14},
      {30,17,17,30,16,16,16},{14,17,17,17,21,18,13},{30,17,17,30,20,18,17},
      {15,16,16,14,1,1,30},{31,4,4,4,4,4,4},{17,17,17,17,17,17,14},
      {17,17,17,17,17,10,4},{17,17,17,21,21,21,10},{17,17,10,4,10,17,17},
      {17,17,10,4,4,4,4},{31,1,2,4,8,16,31},
      {14,17,19,21,25,17,14},{4,12,4,4,4,4,14},{14,17,1,2,4,8,31},
      {30,1,1,14,1,1,30},{2,6,10,18,31,2,2},{31,16,16,30,1,1,30},
      {14,16,16,30,17,17,14},{31,1,2,4,8,8,8},{14,17,17,14,17,17,14},
      {14,17,17,15,1,1,14}
    };
    if(ch>='a'&&ch<='z') ch=(char)(ch-'a'+'A');
    if(ch>='A'&&ch<='Z') return font[ch-'A'];
    if(ch>='0'&&ch<='9') return font[26+ch-'0'];
    if(ch=='-') { static const uint8_t g[7]={0,0,0,31,0,0,0}; return g; }
    if(ch==':') { static const uint8_t g[7]={0,4,4,0,4,4,0}; return g; }
    if(ch=='.') { static const uint8_t g[7]={0,0,0,0,0,6,6}; return g; }
    return blank;
}
static void draw_text(struct limine_framebuffer *fb, int x, int y,
                      const char *s, uint32_t color, unsigned scale) {
    volatile uint32_t *p=(volatile uint32_t *)fb->address;
    uint64_t pitch=fb->pitch/4;
    int start_x = x;
    for(;*s;s++) {
        if (*s == '\r') {
            if (s[1] == '\n') continue;
            x = start_x;
            y += (int)(9u * scale);
            continue;
        }
        if (*s == '\n') {
            x = start_x;
            y += (int)(9u * scale);
            continue;
        }
        const uint8_t *g=glyph(*s);
        for(unsigned row=0;row<7;row++) for(unsigned col=0;col<5;col++)
            if(g[row] & (1u<<(4-col)))
                rect(p,pitch,fb->width,fb->height,x+(int)(col*scale),
                     y+(int)(row*scale),scale,scale,color);
        x += (int)(6u * scale);
    }
}
static inline uint8_t inb(uint16_t port) {
    uint8_t value; __asm__ volatile ("inb %1, %0":"=a"(value):"Nd"(port)); return value;
}
static inline void outb(uint16_t port, uint8_t value) {
    __asm__ volatile ("outb %0, %1"::"a"(value),"Nd"(port));
}
static inline uint16_t inw(uint16_t port) {
    uint16_t value;
    __asm__ volatile ("inw %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}
static inline void outw(uint16_t port, uint16_t value) {
    __asm__ volatile ("outw %0, %1" :: "a"(value), "Nd"(port));
}
static int acpi_port_read16(void *context, uint16_t port, uint16_t *value) {
    (void)context;
    if (!value) return 0;
    *value = inw(port);
    return 1;
}
static int acpi_port_write16(void *context, uint16_t port, uint16_t value) {
    (void)context;
    outw(port, value);
    return 1;
}
static int acpi_port_write8(void *context, uint16_t port, uint8_t value) {
    (void)context;
    outb(port, value);
    return 1;
}
static void acpi_port_relax(void *context) {
    (void)context;
    __asm__ volatile ("pause");
}
static void serial_init(void) {
    outb(0x3F9, 0x00);
    outb(0x3FB, 0x80);
    outb(0x3F8, 0x01);
    outb(0x3F9, 0x00);
    outb(0x3FB, 0x03);
    outb(0x3FA, 0xC7);
    outb(0x3FC, 0x0B);
}
#define DIAG_LOG_LINES 12
#define DIAG_LOG_LENGTH 80
static char diag_log[DIAG_LOG_LINES][DIAG_LOG_LENGTH];
static char diag_pending[DIAG_LOG_LENGTH];
static size_t diag_pending_length;
static unsigned diag_log_next;
static unsigned diag_log_count;

static void diag_capture_char(char ch) {
    if (ch == '\r') return;
    if (ch == '\n' || diag_pending_length + 1 >= DIAG_LOG_LENGTH) {
        if (diag_pending_length) {
            diag_pending[diag_pending_length] = 0;
            size_t i = 0;
            while (i < DIAG_LOG_LENGTH) {
                diag_log[diag_log_next][i] = diag_pending[i];
                if (!diag_pending[i]) break;
                ++i;
            }
            if (i == DIAG_LOG_LENGTH) diag_log[diag_log_next][DIAG_LOG_LENGTH-1] = 0;
            diag_log_next = (diag_log_next + 1) % DIAG_LOG_LINES;
            if (diag_log_count < DIAG_LOG_LINES) ++diag_log_count;
            diag_pending_length = 0;
            diag_pending[0] = 0;
        }
        return;
    }
    diag_pending[diag_pending_length++] = ch;
    diag_pending[diag_pending_length] = 0;
}

static const char *diag_line_at(unsigned index) {
    if (index >= diag_log_count) return "";
    unsigned first = (diag_log_next + DIAG_LOG_LINES - diag_log_count) % DIAG_LOG_LINES;
    return diag_log[(first + index) % DIAG_LOG_LINES];
}

void boot_diag(const char *s) {
    while (*s) {
        diag_capture_char(*s);
        for (unsigned i = 0; i < 100000; ++i)
            if (inb(0x3FD) & 0x20) break;
        outb(0x3F8, (uint8_t)*s++);
    }
}
static int wait_input_clear(void) {
    for (unsigned i=0;i<100000;i++) if (!(inb(0x64)&2)) return 1;
    return 0;
}
static int wait_output_full(void) {
    for (unsigned i=0;i<100000;i++) if (inb(0x64)&1) return 1;
    return 0;
}
static int mouse_command(uint8_t command) {
    if (!wait_input_clear()) return 0;
    outb(0x64,0xD4);
    if (!wait_input_clear()) return 0;
    outb(0x60,command);
    if (!wait_output_full()) return 0;
    return inb(0x60)==0xFA;
}
static int mouse_init(void) {
    if (!wait_input_clear()) return 0;
    outb(0x64,0xA8);                 /* enable auxiliary device */
    if (!wait_input_clear()) return 0;
    outb(0x64,0x20);                 /* read controller command byte */
    if (!wait_output_full()) return 0;
    uint8_t command_byte=inb(0x60);
    command_byte=(uint8_t)(command_byte & ~0x20u); /* enable mouse clock */
    command_byte=(uint8_t)(command_byte & ~0x02u); /* polling, no IRQ needed */
    if (!wait_input_clear()) return 0;
    outb(0x64,0x60);
    if (!wait_input_clear()) return 0;
    outb(0x60,command_byte);
    return mouse_command(0xF4);      /* enable mouse data reporting */
}
extern int editek_mouse_read_byte(uint8_t *value);
extern uint64_t editek_mouse_irq_count_read(void);
static int mouse_irq_active;
static int mouse_irq_enable(void) {
    while (inb(0x64) & 1u) (void)inb(0x60);
    if (!wait_input_clear()) return 0;
    outb(0x64, 0x20);
    if (!wait_output_full()) return 0;
    uint8_t command = inb(0x60);
    command = (uint8_t)((command | 0x02u) & ~0x20u);
    if (!wait_input_clear()) return 0;
    outb(0x64, 0x60);
    if (!wait_input_clear()) return 0;
    outb(0x60, command);
    if (!edi_apic_route_isa_irq(12, 0x4C)) {
        if (wait_input_clear()) {
            outb(0x64, 0x60);
            if (wait_input_clear()) outb(0x60, (uint8_t)(command & ~0x02u));
        }
        return 0;
    }
    return 1;
}
static int mouse_read(uint8_t *value) {
    if (mouse_irq_active) return editek_mouse_read_byte(value);
    uint8_t status=inb(0x64);
    if ((status&0x21u)!=0x21u) return 0;
    *value=inb(0x60);
    return 1;
}
extern int editek_keyboard_read_scancode(void);
extern uint64_t editek_keyboard_irq_count_read(void);
static int keyboard_irq_active;
static int keyboard_irq_enable(void) {
    while (inb(0x64) & 1u) (void)inb(0x60);
    if (!wait_input_clear()) return 0;
    outb(0x64, 0x20);
    if (!wait_output_full()) return 0;
    uint8_t command = inb(0x60);
    command = (uint8_t)((command | 0x01u) & ~0x10u);
    if (!wait_input_clear()) return 0;
    outb(0x64, 0x60);
    if (!wait_input_clear()) return 0;
    outb(0x60, command);
    if (!edi_apic_route_isa_irq(1, 0x41)) {
        if (wait_input_clear()) {
            outb(0x64, 0x60);
            if (wait_input_clear()) outb(0x60, (uint8_t)(command & ~0x01u));
        }
        return 0;
    }
    return 1;
}
static int keyboard_read(void) {
    if (keyboard_irq_active) return editek_keyboard_read_scancode();
    uint8_t status=inb(0x64);
    if (!(status&1) || (status&0x20u)) return -1;
    return inb(0x60);
}
static void draw_cursor(struct limine_framebuffer *fb,int x,int y) {
    volatile uint32_t *p=(volatile uint32_t *)fb->address;
    uint64_t pitch=fb->pitch/4,w=fb->width,h=fb->height;
    uint32_t white=rgb(fb,255,255,255), black=rgb(fb,8,12,20);
    for(int row=0;row<14;row++) {
        int width=(row<9)?(row/2+1):2;
        for(int col=0;col<width;col++) {
            rect(p,pitch,w,h,x+col,y+row,1,1,black);
            if(col==0 || col==width-1 || row==0 || row==13)
                rect(p,pitch,w,h,x+col,y+row,1,1,white);
        }
    }
}
static void draw_start_menu(struct limine_framebuffer *fb) {
    volatile uint32_t *p=(volatile uint32_t *)fb->address;
    uint64_t pitch=fb->pitch/4, w=fb->width, h=fb->height;
    uint32_t panel=rgb(fb,24,39,62), edge=rgb(fb,55,78,108);
    uint32_t white=rgb(fb,245,248,252), muted=rgb(fb,155,177,204);
    uint64_t mw=w<360?w-16:340, mh=h<390?h-70:340;
    int x=8, y=(int)h-(int)mh-52;
    rect(p,pitch,w,h,x,y,mw,mh,edge);
    rect(p,pitch,w,h,x+2,y+2,mw-4,mh-4,panel);
    draw_text(fb,x+18,y+18,"EDITEK OS",white,2);
    draw_text(fb,x+18,y+55,"START MENU",muted,1);
    draw_text(fb,x+18,y+92,"FILES",white,2);
    draw_text(fb,x+18,y+130,"SETTINGS",white,2);
    draw_text(fb,x+18,y+168,"ABOUT",white,2);
    draw_text(fb,x+18,y+202,"INSTALL",white,2);
    draw_text(fb,x+18,y+236,"DIAGNOSTICS",white,1);
    if (mh >= 310u) draw_text(fb,x+18,y+270,"TASK MANAGER",white,1);
    draw_text(fb,x+18,y+290,"F8 SHUTDOWN  F9 RESTART",white,1);
    draw_text(fb,x+18,y+(int)mh-18,"SPACE CLOSES MENU",muted,1);
}

static void desktop(struct limine_framebuffer *fb, int active_app);

/* Built-in application state is kept with its owning window slot. */
#define FILES_EDITOR_MAX 32768u
typedef struct {
    int directory;
    int selected;
    int preview;
    int scroll;
    int mode; /* 1 folder, 2 file, 3 rename, 4 edit file */
    char input[FILES_EDITOR_MAX + 1u];
    size_t input_length;
    size_t input_cursor;
    const char *status;
} files_window_state_t;

typedef struct {
    int confirm;
    edi_installer_flow_t flow;
    const char *status;
} installer_window_state_t;

typedef struct {
    files_window_state_t files;
    installer_window_state_t installer;
} desktop_app_state_t;

static desktop_app_state_t desktop_app_state[6] = {
    [1] = {.files = {
        .directory = 0, .selected = 0, .preview = -1, .scroll = 0,
        .mode = 0, .input = {0}, .input_length = 0,
        .status = "C FOLDER  N FILE  M RENAME  D DELETE  P COPY  X CUT  V PASTE  E EDIT  R REFRESH  U UNINSTALL  F7 IMPORT  A APPS"
    }},
    [5] = {.installer = {
        .confirm = 0,
        .flow = {.mode = EDI_INSTALLER_FLOW_NORMAL, .selected = 0,
                 .scroll = 0, .source = -1, .destination = -1},
        .status = "SELECT A STORAGE PARTITION"
    }}
};

#define files_directory desktop_app_state[1].files.directory
#define files_selected desktop_app_state[1].files.selected
#define files_preview desktop_app_state[1].files.preview
#define files_scroll desktop_app_state[1].files.scroll
#define files_mode desktop_app_state[1].files.mode
#define files_input desktop_app_state[1].files.input
#define files_input_length desktop_app_state[1].files.input_length
#define files_input_cursor desktop_app_state[1].files.input_cursor
#define files_status desktop_app_state[1].files.status
static char files_editor_display[FILES_EDITOR_MAX + 2u];
static size_t files_editor_scroll_line;
static int files_is_executable_node(const vfs_node_t *entry);
static int files_is_package_node(const vfs_node_t *entry);
static int files_is_package_manifest_node(const vfs_node_t *entry);
static char files_preview_text[VFS_CONTENT_MAX];
static size_t files_preview_text_length;
static int files_preview_text_valid;
static int files_load_text_prefix(int node, char *out, size_t capacity,
                                  size_t *length) {
    const vfs_node_t *entry = vfs_get(node);
    if (!entry || entry->type != VFS_FILE || !out || !capacity || !length)
        return 0;
    size_t wanted = entry->size < capacity - 1u
        ? (size_t)entry->size : capacity - 1u;
    size_t received = 0;
    if (!vfs_read_file_data(node, 0u, out, wanted, &received) ||
        received != wanted) {
        out[0] = 0;
        *length = 0;
        return 0;
    }
    for (size_t i = 0; i < received; ++i) {
        uint8_t ch = (uint8_t)out[i];
        if (ch == 0u || (ch < 0x20u && ch != '\n' && ch != '\r' &&
                         ch != '\t') || ch > 0x7Eu) {
            out[0] = 0;
            *length = 0;
            return 0;
        }
    }
    out[received] = 0;
    *length = received;
    return 1;
}
static void files_load_preview_text(int node) {
    files_preview_text_valid = files_load_text_prefix(
        node, files_preview_text, sizeof(files_preview_text),
        &files_preview_text_length);
}
static void files_begin_edit(int node) {
    const vfs_node_t *entry = vfs_get(node);
    if (!entry || entry->type != VFS_FILE) {
        files_status = "SELECT A REGULAR FILE";
        return;
    }
    if (files_is_package_manifest_node(entry)) {
        files_status = "PACKAGE MANIFEST IS PROTECTED";
        return;
    }
    if (files_is_executable_node(entry) || files_is_package_node(entry)) {
        files_status = "EXECUTABLES AND PACKAGES CANNOT BE EDITED";
        return;
    }
    if (entry->size > FILES_EDITOR_MAX) {
        files_status = "TEXT EDIT LIMIT IS 32768 BYTES";
        return;
    }
    size_t length = 0;
    if (!files_load_text_prefix(node, files_input, sizeof(files_input), &length) ||
        length != entry->size) {
        files_status = "BINARY OR NON-PRINTABLE FILE - NOT EDITABLE";
        return;
    }
    files_preview = node;
    files_input_length = length;
    files_input_cursor = length;
    files_editor_scroll_line = 0;
    files_mode = 4;
    files_status = "ENTER NEW LINE  CTRL+S SAVE  ESC CANCEL";
}
static int files_uninstall_pending;
static char files_uninstall_app_id[EDI_PACKAGE_APP_ID_MAX + 1u];
static int files_clipboard_node = -1;
static int files_clipboard_cut;
static int files_delete_pending_node = -1;
static int files_fat_delete_pending;
#define installer_selected desktop_app_state[5].installer.flow.selected
#define installer_confirm desktop_app_state[5].installer.confirm
#define installer_migration_mode desktop_app_state[5].installer.flow.mode
#define installer_migration_source desktop_app_state[5].installer.flow.source
#define installer_migration_destination desktop_app_state[5].installer.flow.destination
#define installer_status desktop_app_state[5].installer.status

#define EDITEK_MAX_PARTITIONS (ATA_PIO_MAX_DEVICES * PARTITION_MAX_ENTRIES)
static partition_blockdev_t storage_partitions[EDITEK_MAX_PARTITIONS];
enum {
    STORAGE_FS_UNKNOWN = 0,
    STORAGE_FS_FAT32,
    STORAGE_FS_EDITEKFS_V1,
    STORAGE_FS_EDITEKFS_V2
};
static uint8_t storage_partition_types[EDITEK_MAX_PARTITIONS];
static uint32_t storage_partition_gpt_slots[EDITEK_MAX_PARTITIONS];
static uint8_t storage_partition_is_esp[EDITEK_MAX_PARTITIONS];
static uint8_t storage_partition_is_system_volume[EDITEK_MAX_PARTITIONS];
static uint8_t storage_partition_fs_types[EDITEK_MAX_PARTITIONS];
static fat32_fs_t fat32_volumes[EDITEK_MAX_PARTITIONS];
static size_t fat32_volume_count;
static size_t storage_partition_count;
/* File Manager view: 0=EDITEKFS/VFS, 1=selected disk partitions, 2=FAT32 directory, 3=physical disk inventory. */
static int files_view_mode;
static size_t files_selected_disk_index;
static size_t files_fat_volume_index;
static uint32_t files_fat_cluster_stack[16];
static size_t files_fat_depth;
static fat32_dirent_t files_fat_entries[64];
static size_t files_fat_entry_count;
static size_t files_fat_page_start;
static int files_fat_has_more;
static char files_fat_preview[64];
static int files_fat_preview_valid;
static fat32_dirent_t files_fat_clipboard_entry;
static size_t files_fat_clipboard_volume;
static int files_fat_clipboard_valid;
static int files_fat_clipboard_cut;
static int disk_vfs_ready;
static size_t disk_vfs_partition_index = EDITEK_MAX_PARTITIONS;

/* Installer selects one physical disk, previews a complete GPT layout, and
   erases it only after the user confirms the full-disk installation. */
static size_t installer_disk_selected;
static size_t installer_disk_scroll;
static int installer_disk_stage;
static int installer_boot_mode;
/* 1=create partition, 2=delete selected partition; confirmation is mandatory. */
static int installer_partition_action;
static uint64_t installer_pending_start_lba;
static uint64_t installer_pending_sector_count;
static uint32_t installer_pending_gpt_slot;

static void files_clamp_selection(void);
static void files_begin_input(int mode, const char *initial) {
    files_mode = mode;
    files_input_length = 0;
    files_input[0] = 0;
    if (initial) {
        while (initial[files_input_length] && files_input_length < sizeof(files_input)-1) {
            files_input[files_input_length] = initial[files_input_length];
            ++files_input_length;
        }
        files_input[files_input_length] = 0;
    }
    files_input_cursor = files_input_length;
    files_editor_scroll_line = 0;
}
static char files_key_char(int key) {
    static const char *const rows[] = {
        "1234567890", "QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM"
    };
    static const uint8_t codes[][10] = {
        {0x02,0x03,0x04,0x05,0x06,0x07,0x08,0x09,0x0A,0x0B},
        {0x10,0x11,0x12,0x13,0x14,0x15,0x16,0x17,0x18,0x19},
        {0x1E,0x1F,0x20,0x21,0x22,0x23,0x24,0x25,0x26,0},
        {0x2C,0x2D,0x2E,0x2F,0x30,0x31,0}
    };
    for (size_t r=0; r<4; ++r) {
        size_t n = r==0 ? 10 : (r==1 ? 10 : (r==2 ? 9 : 7));
        for (size_t i=0; i<n; ++i) if (codes[r][i] == key) return rows[r][i];
    }
    if (key == 0x34) return '.';
    if (key == 0x39) return ' ';
    if (key == 0x0C) return '-';
    return 0;
}
static int files_is_executable_node(const vfs_node_t *entry);
static int files_is_package_node(const vfs_node_t *entry);
static int files_is_package_manifest_node(const vfs_node_t *entry);
static void files_open_applications_directory(void);
static void files_load_fat_directory(void);
static void files_open_selected(void);
static void files_finish_input(int save) {
    int submitted_mode = files_mode;
    int selected = vfs_child_at(files_directory, (size_t)files_selected);
    int result = 0;
    int created_node = -1;
    int fat32_read_only = 0;
    if (save && files_view_mode == 2 &&
        (files_mode == 5 || files_mode == 6)) {
        fat32_fs_t *volume = files_fat_volume_index < storage_partition_count
            ? &fat32_volumes[files_fat_volume_index] : 0;
        fat32_dirent_t parent = {0};
        fat32_dirent_t created = {0};
        parent.attributes = 0x10u;
        if (files_fat_depth && files_fat_depth <= 16u)
            parent.first_cluster =
                files_fat_cluster_stack[files_fat_depth - 1u];
        if (volume && volume->mounted && parent.first_cluster >= 2u &&
            volume->device && volume->device->write &&
            volume->device->flush) {
            result = files_mode == 5
                ? fat32_create_directory(volume, &parent, files_input, &created)
                : fat32_create_file_lfn13(volume, &parent, files_input, &created);
        } else {
            fat32_read_only = 1;
        }
    } else if (save && files_mode == 1) {
        created_node = vfs_create_directory(files_directory, files_input);
        result = created_node >= 0;
    } else if (save && files_mode == 2) {
        created_node = vfs_create_file(files_directory, files_input, "NEW EDITEK TEXT FILE.");
        result = created_node >= 0;
    } else if (save && files_mode == 3) {
        const vfs_node_t *target = vfs_get(selected);
        if (target && !files_is_package_manifest_node(target))
            result = vfs_rename(selected, files_input);
    } else if (save && files_view_mode == 2 && files_mode == 8) {
        fat32_fs_t *volume = files_fat_volume_index < storage_partition_count
            ? &fat32_volumes[files_fat_volume_index] : 0;
        if (volume && volume->mounted && volume->device &&
            volume->device->write && volume->device->flush &&
            files_preview >= 0 &&
            (size_t)files_preview < files_fat_entry_count) {
            result = fat32_rename_entry(volume,
                files_fat_cluster_stack[files_fat_depth - 1u],
                &files_fat_entries[files_preview], files_input);
        } else {
            fat32_read_only = 1;
        }
    } else if (save && files_view_mode == 2 && files_mode == 7) {
        fat32_fs_t *volume = files_fat_volume_index < storage_partition_count
            ? &fat32_volumes[files_fat_volume_index] : 0;
        if (volume && volume->mounted && volume->device &&
            volume->device->write && volume->device->flush &&
            files_preview >= 0 &&
            (size_t)files_preview < files_fat_entry_count) {
            result = fat32_write_file(volume,
                &files_fat_entries[files_preview], files_input,
                files_input_length);
        } else {
            fat32_read_only = 1;
        }
    } else if (save && files_mode == 4) {
        const vfs_node_t *target = vfs_get(files_preview);
        if (target && target->size <= FILES_EDITOR_MAX &&
            files_input_length <= FILES_EDITOR_MAX &&
            !files_is_executable_node(target) && !files_is_package_node(target) &&
            !files_is_package_manifest_node(target))
            result = vfs_write_file_data(files_preview, files_input,
                                         files_input_length);
    }
    if (!save) {
        files_status = "INPUT CANCELLED";
        if (submitted_mode == 8) files_preview = -1;
    }
    else if (result) files_status = "CHANGES SAVED";
    else if (submitted_mode == 5 || submitted_mode == 6) {
        files_status = fat32_read_only ? "FAT32 VOLUME IS READ ONLY" :
                       "FAT32 CREATE FAILED - CHECK NAME OR SPACE";
    } else {
        files_status = submitted_mode == 4
            ? "SAVE FAILED - STORAGE OR FILESYSTEM ERROR"
            : (submitted_mode == 8
                ? (fat32_read_only ? "FAT32 VOLUME IS READ ONLY"
                                   : "RENAME FAILED - USE UNIQUE 8.3 NAME")
                : "OPERATION FAILED - CHECK NAME OR CAPACITY");
    }
    files_mode = 0;
    if (save && result && (submitted_mode == 5 || submitted_mode == 6)) {
        files_load_fat_directory();
        files_status = "FAT32 DIRECTORY UPDATED";
    } else if (save && result && submitted_mode == 8) {
        files_preview = -1;
        files_fat_preview_valid = 0;
        files_load_fat_directory();
        files_status = "FAT32 ITEM RENAMED";
    } else if (save && result && submitted_mode == 7) {
        int preview_index = files_preview;
        files_preview = -1;
        files_load_fat_directory();
        if (preview_index >= 0 &&
            (size_t)preview_index < files_fat_entry_count) {
            files_selected = preview_index;
            files_open_selected();
        }
        files_status = "FAT32 FILE SAVED";
    }
    if (result && files_preview >= 0)
        files_load_preview_text(files_preview);
    files_input_length = 0;
    files_input_cursor = 0;
    files_editor_scroll_line = 0;
    files_input[0] = 0;
    if (created_node >= 0) {
        size_t count = vfs_child_count(files_directory);
        for (size_t i=0; i<count; ++i)
            if (vfs_child_at(files_directory, i) == created_node) {
                files_selected = (int)i;
                break;
            }
    }
    files_clamp_selection();
}
static void files_insert_char(char ch) {
    size_t limit = (files_mode == 4 || files_mode == 7) ? FILES_EDITOR_MAX :
                   (files_mode == 6 ? 13u : (files_mode == 8 ? 12u : VFS_NAME_MAX));
    if (!ch || files_input_length >= limit ||
        files_input_length + 1u >= sizeof(files_input) ||
        files_input_cursor > files_input_length) return;
    for (size_t i = files_input_length; i > files_input_cursor; --i)
        files_input[i] = files_input[i - 1u];
    files_input[files_input_cursor++] = ch;
    ++files_input_length;
    files_input[files_input_length] = 0;
}
static char files_editor_key_char(int key, int shifted, int caps_lock) {
    char ch = files_key_char(key);
    int upper = shifted ^ (caps_lock != 0);
    if (ch >= 'A' && ch <= 'Z' && !upper)
        ch = (char)(ch - 'A' + 'a');
    if (key == 0x0C) return shifted ? '_' : '-';
    if (key == 0x0D) return shifted ? '+' : '=';
    if (key == 0x33) return shifted ? '<' : ',';
    if (key == 0x34) return shifted ? '>' : '.';
    if (key == 0x35) return shifted ? '?' : '/';
    if (key == 0x27) return shifted ? ':' : ';';
    if (key == 0x28) return shifted ? '"' : '\'';
    if (key == 0x2B) return shifted ? '|' : '\\';
    if (key == 0x1A) return shifted ? '{' : '[';
    if (key == 0x1B) return shifted ? '}' : ']';
    if (key == 0x29) return shifted ? '~' : '`';
    if (key >= 0x02 && key <= 0x0B && shifted) {
        static const char symbols[] = "!@#$%^&*()";
        return symbols[key - 0x02];
    }
    return ch;
}
static void files_append_key(int key, int shifted, int caps_lock) {
    files_insert_char((files_mode == 4 || files_mode == 7)
        ? files_editor_key_char(key, shifted, caps_lock)
        : files_key_char(key));
}
static void files_insert_newline(void) {
    if (files_mode == 4 || files_mode == 7) files_insert_char('\n');
}
static void files_backspace(void) {
    if (!files_input_cursor || files_input_cursor > files_input_length) return;
    for (size_t i = files_input_cursor - 1u; i < files_input_length; ++i)
        files_input[i] = files_input[i + 1u];
    --files_input_cursor;
    --files_input_length;
}
static void files_delete_at_cursor(void) {
    if (files_input_cursor >= files_input_length) return;
    for (size_t i = files_input_cursor; i < files_input_length; ++i)
        files_input[i] = files_input[i + 1u];
    --files_input_length;
}
static void files_move_cursor(int direction) {
    if (direction < 0 && files_input_cursor) --files_input_cursor;
    else if (direction > 0 && files_input_cursor < files_input_length)
        ++files_input_cursor;
}
static void files_move_cursor_vertical(int direction) {
    size_t line_start = files_input_cursor;
    while (line_start && files_input[line_start - 1u] != '\n') --line_start;
    size_t column = files_input_cursor - line_start;
    if (direction < 0) {
        if (!line_start) return;
        size_t previous_end = line_start - 1u;
        size_t previous_start = previous_end;
        while (previous_start && files_input[previous_start - 1u] != '\n')
            --previous_start;
        size_t previous_length = previous_end - previous_start;
        files_input_cursor = previous_start +
            (column < previous_length ? column : previous_length);
    } else {
        size_t next_start = files_input_cursor;
        while (next_start < files_input_length &&
               files_input[next_start] != '\n') ++next_start;
        if (next_start == files_input_length) return;
        ++next_start;
        size_t next_end = next_start;
        while (next_end < files_input_length &&
               files_input[next_end] != '\n') ++next_end;
        size_t next_length = next_end - next_start;
        files_input_cursor = next_start +
            (column < next_length ? column : next_length);
    }
}
static void files_build_editor_display(void) {
    size_t output = 0;
    for (size_t i = 0; i <= files_input_length; ++i) {
        if (i == files_input_cursor)
            files_editor_display[output++] = '|';
        if (i < files_input_length)
            files_editor_display[output++] = files_input[i];
    }
    files_editor_display[output] = 0;
}
static size_t files_editor_cursor_line(int max_width) {
    size_t line = 0, column = 0;
    size_t max_columns = max_width > 5
        ? (size_t)(max_width - 5) / 6u + 1u : 1u;
    for (size_t i = 0; i < files_input_cursor; ++i) {
        if (files_input[i] == '\n') {
            ++line;
            column = 0;
        } else {
            if (column >= max_columns) {
                ++line;
                column = 0;
            }
            ++column;
        }
    }
    return line;
}
static void draw_text_wrapped(struct limine_framebuffer *fb, int x, int y,
                              const char *s, uint32_t color, unsigned scale,
                              int max_width, int max_height, size_t skip_lines) {
    int start_x = x;
    int right = x + max_width;
    int bottom = y + max_height;
    size_t line = 0;
    for (; *s; ++s) {
        if (*s == '\r') {
            if (s[1] == '\n') continue;
            ++line;
            x = start_x;
            y += (int)(9u * scale);
            continue;
        }
        if (*s == '\n') {
            ++line;
            x = start_x;
            y += (int)(9u * scale);
            continue;
        }
        if (x + (int)(5u * scale) > right) {
            ++line;
            x = start_x;
            y += (int)(9u * scale);
        }
        if (line < skip_lines) continue;
        if (y + (int)(7u * scale) > bottom) break;
        char one[2] = {*s, 0};
        draw_text(fb, x, y, one, color, scale);
        x += (int)(6u * scale);
    }
}
static void files_clamp_selection(void) {
    size_t count = vfs_child_count(files_directory);
    if (count == 0) files_selected = 0;
    else if ((size_t)files_selected >= count) files_selected = (int)count - 1;
}
static int launch_user_app_from_vfs(int node);

static int files_names_equal(const char *left, const char *right) {
    size_t i = 0;
    if (!left || !right) return 0;
    while (left[i] && right[i] && left[i] == right[i]) ++i;
    return left[i] == right[i];
}

static int files_build_copy_name(int source, char output[VFS_NAME_MAX + 1]) {
    const vfs_node_t *entry = vfs_get(source);
    if (!entry || !entry->name) return 0;

    for (unsigned attempt = 1; attempt <= 99u; ++attempt) {
        char suffix[8];
        size_t suffix_length = 0;
        suffix[suffix_length++] = '_';
        suffix[suffix_length++] = 'C';
        suffix[suffix_length++] = 'O';
        suffix[suffix_length++] = 'P';
        suffix[suffix_length++] = 'Y';
        if (attempt > 1u) {
            unsigned value = attempt;
            char digits[3];
            size_t digit_count = 0;
            while (value && digit_count < sizeof(digits)) {
                digits[digit_count++] = (char)('0' + value % 10u);
                value /= 10u;
            }
            while (digit_count) suffix[suffix_length++] = digits[--digit_count];
        }
        size_t source_length = 0;
        while (entry->name[source_length]) ++source_length;
        size_t prefix_length = source_length;
        if (prefix_length + suffix_length > VFS_NAME_MAX)
            prefix_length = VFS_NAME_MAX - suffix_length;
        for (size_t i = 0; i < prefix_length; ++i)
            output[i] = entry->name[i];
        for (size_t i = 0; i < suffix_length; ++i)
            output[prefix_length + i] = suffix[i];
        output[prefix_length + suffix_length] = 0;

        int available = 1;
        size_t children = vfs_child_count(files_directory);
        for (size_t i = 0; i < children; ++i) {
            int child = vfs_child_at(files_directory, i);
            const vfs_node_t *candidate = vfs_get(child);
            if (candidate && files_names_equal(candidate->name, output)) {
                available = 0;
                break;
            }
        }
        if (available) return 1;
    }
    return 0;
}

static int files_node_is_in_subtree(int node, int root) {
    for (size_t depth = 0; depth < VFS_MAX_NODES && node >= 0; ++depth) {
        if (node == root) return 1;
        node = vfs_parent(node);
    }
    return 0;
}

static void files_begin_delete_selected(void) {
    int node = vfs_child_at(files_directory, (size_t)files_selected);
    const vfs_node_t *entry = vfs_get(node);
    if (!entry || files_is_package_manifest_node(entry)) {
        files_status = "SELECT A DELETABLE ITEM";
        return;
    }
    files_delete_pending_node = node;
    if (entry->type == VFS_DIRECTORY && vfs_child_count(node))
        files_status = "ENTER CONFIRM DELETE FOLDER AND CONTENTS  ESC CANCEL";
    else
        files_status = "ENTER CONFIRM DELETE  ESC CANCEL";
}

static void files_confirm_delete(void) {
    int node = files_delete_pending_node;
    const vfs_node_t *entry = vfs_get(node);
    files_delete_pending_node = -1;
    if (!entry || files_is_package_manifest_node(entry)) {
        files_status = "DELETE CANCELLED - ITEM CHANGED";
        return;
    }
    int clear_clipboard = files_clipboard_node >= 0 &&
        files_node_is_in_subtree(files_clipboard_node, node);
    if (!vfs_delete_tree(node)) {
        files_status = "DELETE FAILED - STORAGE OR FILESYSTEM ERROR";
        return;
    }
    if (clear_clipboard) {
        files_clipboard_node = -1;
        files_clipboard_cut = 0;
    }
    files_status = "ITEM DELETED";
    files_clamp_selection();
}

static void files_copy_selected(void) {
    int node = vfs_child_at(files_directory, (size_t)files_selected);
    const vfs_node_t *entry = vfs_get(node);
    if (!entry || files_is_package_manifest_node(entry)) {
        files_status = "SELECT A COPYABLE ITEM";
        return;
    }
    files_fat_clipboard_valid = 0;
    files_clipboard_node = node;
    files_clipboard_cut = 0;
    files_status = "COPIED - OPEN DESTINATION AND PRESS V";
}

static void files_cut_selected(void) {
    int node = vfs_child_at(files_directory, (size_t)files_selected);
    const vfs_node_t *entry = vfs_get(node);
    if (!entry || files_is_package_manifest_node(entry)) {
        files_status = "SELECT A MOVABLE ITEM";
        return;
    }
    files_fat_clipboard_valid = 0;
    files_clipboard_node = node;
    files_clipboard_cut = 1;
    files_status = "CUT - OPEN DESTINATION AND PRESS V";
}

static void files_paste_fat_to_vfs(void);

static void files_paste_clipboard(void) {
    if (files_fat_clipboard_valid) {
        files_paste_fat_to_vfs();
        return;
    }
    const vfs_node_t *source = vfs_get(files_clipboard_node);
    if (!source || files_clipboard_node <= 0) {
        files_clipboard_node = -1;
        files_clipboard_cut = 0;
        files_status = "CLIPBOARD ITEM NO LONGER EXISTS";
        return;
    }
    if (files_is_package_manifest_node(source)) {
        files_status = "PACKAGE MANIFEST IS PROTECTED";
        return;
    }
    if (files_clipboard_cut) {
        if (vfs_parent(files_clipboard_node) == files_directory) {
            files_status = "ITEM IS ALREADY IN THIS FOLDER";
            return;
        }
        if (!vfs_move(files_clipboard_node, files_directory)) {
            files_status = "MOVE FAILED - CHECK DESTINATION";
            return;
        }
        files_status = "ITEM MOVED";
    } else {
        char copy_name[VFS_NAME_MAX + 1];
        if (!files_build_copy_name(files_clipboard_node, copy_name)) {
            files_status = "NO AVAILABLE COPY NAME";
            return;
        }
        int copy = vfs_copy_node(files_clipboard_node, files_directory,
                                 copy_name);
        if (copy < 0) {
            files_status = "COPY FAILED - CHECK STORAGE OR CAPACITY";
            return;
        }
        files_status = "ITEM COPIED";
        size_t count = vfs_child_count(files_directory);
        for (size_t i = 0; i < count; ++i)
            if (vfs_child_at(files_directory, i) == copy) {
                files_selected = (int)i;
                break;
            }
    }
    files_clipboard_node = -1;
    files_clipboard_cut = 0;
    files_clamp_selection();
}

static int files_is_package_node(const vfs_node_t *entry) {
    if (!entry || entry->type != VFS_FILE || entry->size < 8u ||
        !entry->content) return 0;
    const uint8_t *bytes = (const uint8_t *)entry->content;
    return bytes[0] == 'E' && bytes[1] == 'D' &&
           bytes[2] == 'I' && bytes[3] == 'T' &&
           bytes[4] == 'E' && bytes[5] == 'K' &&
           bytes[6] == 'P' && bytes[7] == '1';
}

static int files_install_selected_package(int node_id) {
    const vfs_node_t *file = vfs_get(node_id);
    if (!file || file->type != VFS_FILE ||
        file->size < sizeof(editek_package_header_t) +
                     sizeof(editek_package_manifest_t) +
                     sizeof(editek_executable_header_t) ||
        file->size > EDI_PACKAGE_MAX_SIZE)
        return 0;
    uint8_t *package = (uint8_t *)kmalloc(file->size);
    if (!package) return 0;
    size_t bytes_read = 0;
    int read_ok = vfs_read_file_data(node_id, 0, package,
                                     file->size, &bytes_read) &&
                  bytes_read == file->size;
    editek_package_install_result_t installed;
    int result = read_ok &&
        editek_package_install(package, file->size, &installed);
    kfree(package);
    return result;
}

static int files_has_edp_extension(const char *name, size_t length) {
    static const char extension[4] = {'.', 'E', 'D', 'P'};
    if (!name || length < 5u) return 0;
    for (size_t i = 0; i < 4u; ++i) {
        char value = name[length - 4u + i];
        if (value >= 'a' && value <= 'z')
            value = (char)(value - 'a' + 'A');
        if (value != extension[i]) return 0;
    }
    return 1;
}

static int files_import_fat32_packages(void) {
    if (!fat32_volume_count) {
        files_status = "NO FAT32 PARTITIONS FOUND";
        return 0;
    }
    static fat32_dirent_t entries[64];
    static uint32_t directory_queue[64];
    size_t found = 0, installed = 0, failed = 0;

    for (size_t volume_index = 0;
         volume_index < storage_partition_count; ++volume_index) {
        fat32_fs_t *volume = &fat32_volumes[volume_index];
        if (!volume->mounted) continue;

        size_t directory_count = 1u;
        size_t directory_index = 0u;
        directory_queue[0] = volume->root_cluster;

        while (directory_index < directory_count) {
            uint32_t directory_cluster =
                directory_queue[directory_index++];
            size_t count = 0;
            if (!fat32_list_directory(volume, directory_cluster, entries,
                                      64u, &count)) {
                ++failed;
                continue;
            }

            for (size_t i = 0; i < count; ++i) {
                const fat32_dirent_t *entry = &entries[i];
                if (entry->attributes & 0x10u) {
                    if (entry->first_cluster < 2u ||
                        entry->first_cluster > volume->max_cluster) {
                        ++failed;
                        continue;
                    }
                    int already_queued = 0;
                    for (size_t queued = 0; queued < directory_count;
                         ++queued) {
                        if (directory_queue[queued] == entry->first_cluster) {
                            already_queued = 1;
                            break;
                        }
                    }
                    if (!already_queued) {
                        if (directory_count < 64u)
                            directory_queue[directory_count++] =
                                entry->first_cluster;
                        else
                            ++failed;
                    }
                    continue;
                }

                size_t length = 0;
                while (length < sizeof(entry->name) &&
                       entry->name[length])
                    ++length;
                if (!files_has_edp_extension(entry->name, length)) continue;
                ++found;
                if (editek_package_install_from_fat32(volume, entry, NULL))
                    ++installed;
                else
                    ++failed;
            }
        }
    }

    if (installed) {
        files_open_applications_directory();
        files_status = "PACKAGES IMPORTED - APPLICATIONS OPEN";
        boot_diag("EDITEK PACKAGE IMPORT: INSTALLS COMPLETED\r\n");
    } else if (found) {
        files_status = "NO NEW PACKAGES - CHECK DUPLICATES OR STORAGE";
        boot_diag("EDITEK PACKAGE IMPORT: NO INSTALLS\r\n");
    } else {
        files_status = "NO .EDP PACKAGES IN FAT32 VOLUMES";
        boot_diag("EDITEK PACKAGE IMPORT: NO PACKAGE FILES FOUND\r\n");
    }
    (void)failed;
    return (int)installed;
}
static int files_is_executable_node(const vfs_node_t *entry) {
    if (!entry || entry->type != VFS_FILE || entry->size < 4u ||
        !entry->content) return 0;
    const uint8_t *bytes = (const uint8_t *)entry->content;
    int elf = bytes[0] == 0x7Fu && bytes[1] == 'E' &&
              bytes[2] == 'L' && bytes[3] == 'F';
    int native = entry->size >= sizeof(EDI_EXECUTABLE_MAGIC) - 1u &&
                 bytes[0] == 'E' && bytes[1] == 'D' &&
                 bytes[2] == 'I' && bytes[3] == 'T' &&
                 bytes[4] == 'E' && bytes[5] == 'K' &&
                 bytes[6] == 'X' && bytes[7] == '1';
    return elf || native;
}
static int files_name_equal(const char *left, const char *right) {
    size_t i = 0;
    while (left && right && left[i] && right[i] && left[i] == right[i]) ++i;
    return left && right && left[i] == right[i];
}

static int files_is_package_manifest_node(const vfs_node_t *entry) {
    return entry && entry->type == VFS_FILE && entry->name &&
           files_name_equal(entry->name, EDI_PACKAGE_MANIFEST_FILE);
}

static void files_open_applications_directory(void) {
    int root = vfs_root();
    for (size_t i = 0; i < vfs_child_count(root); ++i) {
        int child = vfs_child_at(root, i);
        const vfs_node_t *node = vfs_get(child);
        if (node && node->type == VFS_DIRECTORY &&
            files_name_equal(node->name, "APPLICATIONS")) {
            files_directory = child;
            files_selected = 0;
            files_scroll = 0;
            files_preview = -1;
            files_status = "INSTALLED APPLICATIONS";
            return;
        }
    }
    files_status = "NO INSTALLED APPLICATIONS";
}

static void files_begin_uninstall_selected(void) {
    int id = vfs_child_at(files_directory, (size_t)files_selected);
    const vfs_node_t *entry = vfs_get(id);
    const vfs_node_t *parent = entry ? vfs_get(entry->parent) : NULL;
    editek_package_manifest_t manifest;
    if (!entry || entry->type != VFS_DIRECTORY || !parent ||
        !files_name_equal(parent->name, "APPLICATIONS") ||
        !entry->name || !editek_package_get_manifest(entry->name, &manifest)) {
        files_status = "SELECT AN INSTALLED APPLICATION FOLDER";
        return;
    }
    size_t length = 0;
    while (length < EDI_PACKAGE_APP_ID_MAX && entry->name[length]) {
        files_uninstall_app_id[length] = entry->name[length];
        ++length;
    }
    files_uninstall_app_id[length] = 0;
    files_uninstall_pending = 1;
    files_status = "ENTER CONFIRM UNINSTALL  ESC CANCEL";
}

static void files_confirm_uninstall(void) {
    if (!files_uninstall_pending) return;
    int success = editek_package_uninstall(files_uninstall_app_id);
    files_uninstall_pending = 0;
    files_uninstall_app_id[0] = 0;
    files_status = success ? "APPLICATION UNINSTALLED" : "APPLICATION UNINSTALL FAILED";
    files_clamp_selection();
}
static void files_partition_size_text(size_t index, char *out,
                                       size_t capacity) {
    if (!out || !capacity) return;
    out[0] = 0;
    if (index >= storage_partition_count) return;
    uint64_t mib = storage_partitions[index].sector_count / 2048u;
    char digits[20];
    size_t count = 0, pos = 0;
    do {
        digits[count++] = (char)('0' + (mib % 10u));
        mib /= 10u;
    } while (mib && count < sizeof(digits));
    while (count && pos + 1u < capacity) out[pos++] = digits[--count];
    const char suffix[] = " MiB";
    for (size_t i = 0; suffix[i] && pos + 1u < capacity; ++i)
        out[pos++] = suffix[i];
    out[pos] = 0;
}
static size_t files_disk_partition_count(size_t disk_index) {
    if (disk_index >= storage_count) return 0;
    size_t count = 0;
    for (size_t i = 0; i < storage_partition_count; ++i)
        if (storage_partitions[i].parent == &storage_devices[disk_index])
            ++count;
    return count;
}
static size_t files_disk_partition_at(size_t disk_index, size_t ordinal) {
    if (disk_index >= storage_count) return storage_partition_count;
    for (size_t i = 0; i < storage_partition_count; ++i) {
        if (storage_partitions[i].parent != &storage_devices[disk_index])
            continue;
        if (!ordinal) return i;
        --ordinal;
    }
    return storage_partition_count;
}

static int installer_refresh_disk_partitions(size_t disk_index) {
    if (disk_index >= storage_count) return 0;
    block_device_t *disk = &storage_devices[disk_index];
    /* Do not invalidate a partition currently backing the mounted system root. */
    if (disk_vfs_ready && disk_vfs_partition_index < storage_partition_count &&
        storage_partitions[disk_vfs_partition_index].parent == disk)
        return 0;

    mbr_partition_t entries[PARTITION_MAX_ENTRIES];
    size_t entry_count = partition_scan(disk, entries, PARTITION_MAX_ENTRIES);
    for (size_t i = 0; i < storage_partition_count; ++i) {
        if (storage_partitions[i].parent != disk) continue;
        storage_partitions[i].parent = NULL;
        storage_partitions[i].read_only = 1;
        storage_partition_types[i] = 0u;
        storage_partition_gpt_slots[i] = 0u;
        storage_partition_is_esp[i] = 0u;
        storage_partition_is_system_volume[i] = 0u;
        storage_partition_fs_types[i] = STORAGE_FS_UNKNOWN;
        fat32_volumes[i].mounted = 0;
        fat32_volumes[i].device = NULL;
    }

    for (size_t j = 0; j < entry_count; ++j) {
        size_t index = 0;
        while (index < storage_partition_count &&
               storage_partitions[index].parent != NULL)
            ++index;
        if (index == storage_partition_count) {
            if (storage_partition_count >= EDITEK_MAX_PARTITIONS) return 0;
            ++storage_partition_count;
        }
        partition_blockdev_t *view = &storage_partitions[index];
        if (!partition_view_init(view, disk, entries[j].start_lba,
                                 entries[j].sector_count) &&
            !partition_view_init_read_only(view, disk, entries[j].start_lba,
                                           entries[j].sector_count))
            continue;
        storage_partition_types[index] = entries[j].type;
        storage_partition_gpt_slots[index] = entries[j].gpt_entry_index;
        storage_partition_is_esp[index] =
            (uint8_t)partition_is_efi_system_partition(&entries[j]);
        storage_partition_is_system_volume[index] =
            (uint8_t)partition_is_editek_system_volume(&entries[j]);
        storage_partition_fs_types[index] = STORAGE_FS_UNKNOWN;
        if (fat32_mount(&fat32_volumes[index], &view->device))
            storage_partition_fs_types[index] = STORAGE_FS_FAT32;
        else if (editekfs_is_v1(&view->device))
            storage_partition_fs_types[index] = STORAGE_FS_EDITEKFS_V1;
        else if (editekfs_is_v2(&view->device))
            storage_partition_fs_types[index] = STORAGE_FS_EDITEKFS_V2;
    }
    fat32_volume_count = 0;
    for (size_t i = 0; i < storage_partition_count; ++i)
        if (fat32_volumes[i].mounted) ++fat32_volume_count;
    return 1;
}

static void files_disk_size_text(size_t index, char *out, size_t capacity) {
    if (!out || !capacity) return;
    out[0] = 0;
    if (index >= storage_count) return;
    uint64_t size = storage_devices[index].sector_count / 2048u;
    const char *suffix = " MiB";
    if (size >= 1024u) {
        size /= 1024u;
        suffix = " GiB";
    }
    char digits[20];
    size_t count = 0, pos = 0;
    do {
        digits[count++] = (char)('0' + (size % 10u));
        size /= 10u;
    } while (size && count < sizeof(digits));
    while (count && pos + 1u < capacity) out[pos++] = digits[--count];
    for (size_t i = 0; suffix[i] && pos + 1u < capacity; ++i)
        out[pos++] = suffix[i];
    out[pos] = 0;
}
static void files_open_disk_view(void) {
    files_view_mode = 3;
    files_selected = 0;
    files_scroll = 0;
    files_preview = -1;
    files_status = storage_count
        ? "SELECT DISK  ENTER VIEW PARTITIONS  R REFRESH  B EDITEK FILES"
        : (diagnostics_controllers.nvme_found
            ? "NO SUPPORTED DISKS - NVME DRIVER NOT AVAILABLE"
            : "NO SUPPORTED PHYSICAL DISKS DETECTED");
}
static int files_import_fat32_selected(void) {
    if (files_view_mode != 2 || files_preview < 0 ||
        (size_t)files_preview >= files_fat_entry_count) {
        files_status = "SELECT A FAT32 FILE FIRST";
        return 0;
    }
    const fat32_dirent_t *entry = &files_fat_entries[files_preview];
    if ((entry->attributes & 0x10u) || (entry->attributes & 0x08u)) {
        files_status = "ONLY REGULAR FILES CAN BE IMPORTED";
        return 0;
    }
    if (entry->size > 16u * 1024u * 1024u) {
        files_status = "IMPORT LIMIT IS 16 MIB PER FILE";
        return 0;
    }
    if (entry->size >= VFS_CONTENT_MAX && !vfs_storage_ready()) {
        files_status = "LARGE IMPORT REQUIRES AN EDITEKFS DISK";
        return 0;
    }
    size_t name_length = 0;
    while (name_length < sizeof(entry->name) && entry->name[name_length])
        ++name_length;
    if (!name_length || name_length > VFS_NAME_MAX) {
        files_status = "FILENAME TOO LONG FOR EDITEKFS";
        return 0;
    }
    size_t allocation_size = entry->size ? (size_t)entry->size : 1u;
    uint8_t *data = (uint8_t *)kmalloc(allocation_size);
    if (!data) {
        files_status = "IMPORT FAILED - NOT ENOUGH MEMORY";
        return 0;
    }
    fat32_fs_t *volume = &fat32_volumes[files_fat_volume_index];
    if (!volume->mounted || !fat32_read_file(volume, entry, 0u,
                                              data, entry->size)) {
        kfree(data);
        files_status = "FAT32 READ FAILED - NOTHING IMPORTED";
        return 0;
    }
    int created = vfs_create_file_data(files_directory, entry->name,
                                        data, entry->size);
    kfree(data);
    if (created < 0) {
        files_status = "IMPORT FAILED - NAME EXISTS OR STORAGE FULL";
        return 0;
    }
    files_status = "FILE IMPORTED INTO CURRENT EDITEKFS FOLDER";
    boot_diag("EDITEK FILE MANAGER: FAT32 FILE IMPORTED\r\n");
    return 1;
}
static void files_confirm_fat_delete(void) {
    int index = files_preview;
    files_fat_delete_pending = 0;
    if (files_view_mode != 2 || index < 0 ||
        (size_t)index >= files_fat_entry_count ||
        files_fat_volume_index >= storage_partition_count) {
        files_status = "NO FAT32 FILE SELECTED";
        return;
    }
    fat32_fs_t *volume = &fat32_volumes[files_fat_volume_index];
    const fat32_dirent_t *entry = &files_fat_entries[index];
    if (!volume->mounted || !volume->device || !volume->device->write ||
        !volume->device->flush) {
        files_status = "FAT32 VOLUME IS READ ONLY";
        return;
    }
    int deleted = (entry->attributes & 0x10u)
        ? fat32_delete_empty_directory(volume, entry)
        : fat32_delete_file(volume, entry);
    if (!deleted) {
        files_status = (entry->attributes & 0x10u)
            ? "DELETE FAILED - DIRECTORY NOT EMPTY OR STORAGE ERROR"
            : "DELETE FAILED - FILE PROTECTED OR STORAGE ERROR";
        return;
    }
    if (files_fat_clipboard_valid &&
        files_fat_clipboard_volume == files_fat_volume_index &&
        files_fat_clipboard_entry.directory_sector == entry->directory_sector &&
        files_fat_clipboard_entry.directory_offset == entry->directory_offset)
        files_fat_clipboard_valid = 0;
    files_preview = -1;
    files_fat_preview_valid = 0;
    files_load_fat_directory();
    files_status = "FAT32 ITEM DELETED";
}
static void files_load_fat_directory(void) {
    if (!files_fat_depth || files_fat_depth > 16u) {
        files_fat_entry_count = 0;
        files_status = "INVALID FAT32 DIRECTORY PATH";
        return;
    }
    fat32_fs_t *volume = &fat32_volumes[files_fat_volume_index];
    files_fat_has_more = 0;
    if (!volume->mounted || !fat32_list_directory_page(
            volume, files_fat_cluster_stack[files_fat_depth - 1u],
            files_fat_page_start, files_fat_entries, 64u,
            &files_fat_entry_count, &files_fat_has_more)) {
        files_fat_entry_count = 0;
        files_status = "FAT32 DIRECTORY READ FAILED";
        return;
    }
    files_selected = 0;
    files_scroll = 0;
    int writable = volume->device && volume->device->write &&
                   volume->device->flush;
    files_status = files_fat_has_more
        ? (writable ? "FAT32 PGDN NEXT  C DIR N FILE M RENAME P COPY X CUT V PASTE"
                    : "FAT32 READ ONLY  PGDN NEXT PAGE  ENTER OPEN")
        : (files_fat_page_start
            ? (writable ? "FAT32 PGUP PREVIOUS  P COPY X CUT V PASTE" :
                          "FAT32 READ ONLY  PGUP PREVIOUS PAGE")
            : (writable ? "FAT32 C DIR N FILE M RENAME D DELETE P COPY X CUT V PASTE"
                        : "FAT32 READ ONLY  ENTER OPEN  BACKSPACE UP"));
}
static void files_copy_fat_dirent(fat32_dirent_t *destination,
                                    const fat32_dirent_t *source) {
    for (size_t i = 0u; i <= FAT32_NAME_MAX; ++i)
        destination->name[i] = source->name[i];
    destination->attributes = source->attributes;
    destination->first_cluster = source->first_cluster;
    destination->size = source->size;
    destination->directory_sector = source->directory_sector;
    destination->directory_offset = source->directory_offset;
    destination->parent_cluster = source->parent_cluster;
}

static int files_fat_names_equal(const char *left, const char *right) {
    if (!left || !right) return 0;
    size_t i = 0u;
    while (left[i] && right[i]) {
        unsigned char a = (unsigned char)left[i];
        unsigned char b = (unsigned char)right[i];
        if (a >= 'a' && a <= 'z') a = (unsigned char)(a - 'a' + 'A');
        if (b >= 'a' && b <= 'z') b = (unsigned char)(b - 'a' + 'A');
        if (a != b) return 0;
        ++i;
    }
    return left[i] == 0 && right[i] == 0;
}

static void files_copy_fat_selected(void) {
    if (files_view_mode != 2 || files_selected < 0 ||
        (size_t)files_selected >= files_fat_entry_count) {
        files_status = "SELECT A FAT32 FILE TO COPY";
        return;
    }
    const fat32_dirent_t *entry = &files_fat_entries[files_selected];
    if (entry->attributes & 0x08u) {
        files_status = "VOLUME LABEL CANNOT BE COPIED";
        return;
    }
    files_clipboard_node = -1;
    files_clipboard_cut = 0;
    files_copy_fat_dirent(&files_fat_clipboard_entry, entry);
    files_fat_clipboard_volume = files_fat_volume_index;
    files_fat_clipboard_valid = 1;
    files_fat_clipboard_cut = 0;
    files_status = "FAT32 ITEM COPIED - OPEN DESTINATION AND PRESS V";
}

static void files_cut_fat_selected(void) {
    if (files_view_mode != 2 || files_selected < 0 ||
        (size_t)files_selected >= files_fat_entry_count) {
        files_status = "SELECT A FAT32 FILE TO MOVE";
        return;
    }
    const fat32_dirent_t *entry = &files_fat_entries[files_selected];
    if (entry->attributes & (0x01u | 0x08u)) {
        files_status = "ITEM IS PROTECTED OR NOT MOVABLE";
        return;
    }
    fat32_fs_t *volume = &fat32_volumes[files_fat_volume_index];
    if (!volume->mounted || !volume->device || !volume->device->write ||
        !volume->device->flush) {
        files_status = "SOURCE FAT32 VOLUME IS READ ONLY";
        return;
    }
    files_clipboard_node = -1;
    files_clipboard_cut = 0;
    files_copy_fat_dirent(&files_fat_clipboard_entry, entry);
    files_fat_clipboard_volume = files_fat_volume_index;
    files_fat_clipboard_valid = 1;
    files_fat_clipboard_cut = 1;
    files_status = "FAT32 ITEM CUT - OPEN DESTINATION AND PRESS V";
}

static int files_fat_current_parent(fat32_fs_t *volume,
                                    fat32_dirent_t *parent,
                                    const fat32_dirent_t **parent_pointer) {
    if (!volume || !parent || !parent_pointer ||
        !files_fat_depth || files_fat_depth > 16u)
        return 0;
    *parent_pointer = 0;
    if (files_fat_depth == 1u) return 1;
    uint32_t wanted_cluster = files_fat_cluster_stack[files_fat_depth - 1u];
    uint32_t parent_cluster = files_fat_cluster_stack[files_fat_depth - 2u];
    size_t start = 0u;
    for (size_t page = 0u; page < 4096u; ++page) {
        fat32_dirent_t entries[32];
        size_t count = 0u;
        int has_more = 0;
        if (!fat32_list_directory_page(volume, parent_cluster, start,
                                       entries, 32u, &count, &has_more))
            return 0;
        for (size_t i = 0u; i < count; ++i) {
            if ((entries[i].attributes & 0x10u) &&
                entries[i].first_cluster == wanted_cluster) {
                files_copy_fat_dirent(parent, &entries[i]);
                *parent_pointer = parent;
                return 1;
            }
        }
        if (!has_more) return 0;
        if (!count) return 0;
        start += count;
    }
    return 0;
}

static int files_fat_name_exists(fat32_fs_t *volume, uint32_t directory_cluster,
                                 const char *name) {
    size_t start = 0u;
    for (size_t page = 0u; page < 4096u; ++page) {
        fat32_dirent_t entries[32];
        size_t count = 0u;
        int has_more = 0;
        if (!fat32_list_directory_page(volume, directory_cluster, start,
                                       entries, 32u, &count, &has_more))
            return -1;
        for (size_t i = 0u; i < count; ++i)
            if (files_fat_names_equal(entries[i].name, name)) return 1;
        if (!has_more) return 0;
        if (!count) return -1;
        start += count;
    }
    return -1;
}

static int files_fat_build_copy_name(const char *source_name,
                                     unsigned attempt,
                                     char output[FAT32_NAME_MAX + 1u]) {
    if (!source_name || !output || !attempt || attempt > 9999u) return 0;
    output[0] = 'C';
    output[1] = (char)('0' + (attempt / 1000u) % 10u);
    output[2] = (char)('0' + (attempt / 100u) % 10u);
    output[3] = (char)('0' + (attempt / 10u) % 10u);
    output[4] = (char)('0' + attempt % 10u);
    output[5] = '-';
    size_t length = 0u;
    while (length < FAT32_NAME_MAX && source_name[length]) ++length;
    if (length > FAT32_NAME_MAX - 6u) length = FAT32_NAME_MAX - 6u;
    for (size_t i = 0u; i < length; ++i) output[6u + i] = source_name[i];
    output[6u + length] = 0;
    return 1;
}

static int files_vfs_name_exists(const char *name) {
    size_t count = vfs_child_count(files_directory);
    for (size_t i = 0u; i < count; ++i) {
        int child = vfs_child_at(files_directory, i);
        const vfs_node_t *entry = vfs_get(child);
        if (entry && files_fat_names_equal(entry->name, name)) return 1;
    }
    return 0;
}

static int files_vfs_build_copy_name(const char *source_name,
                                     unsigned attempt,
                                     char output[VFS_NAME_MAX + 1]) {
    if (!source_name || !output || !attempt || attempt > 9999u) return 0;
    output[0] = 'C';
    output[1] = (char)('0' + (attempt / 1000u) % 10u);
    output[2] = (char)('0' + (attempt / 100u) % 10u);
    output[3] = (char)('0' + (attempt / 10u) % 10u);
    output[4] = (char)('0' + attempt % 10u);
    output[5] = '-';
    size_t length = 0u;
    while (length < VFS_NAME_MAX && source_name[length]) ++length;
    if (length > VFS_NAME_MAX - 6u) length = VFS_NAME_MAX - 6u;
    for (size_t i = 0u; i < length; ++i) output[6u + i] = source_name[i];
    output[6u + length] = 0;
    return 1;
}

static int files_vfs_tree_can_transfer(int node, uint32_t depth) {
    const vfs_node_t *entry = vfs_get(node);
    if (!entry || files_is_package_manifest_node(entry)) return 0;
    if (entry->type == VFS_FILE)
        return entry->size <= 16u * 1024u * 1024u;
    if (entry->type != VFS_DIRECTORY || depth >= 8u) return 0;
    size_t count = vfs_child_count(node);
    for (size_t i = 0u; i < count; ++i) {
        int child = vfs_child_at(node, i);
        if (!files_vfs_tree_can_transfer(child, depth + 1u)) return 0;
    }
    return 1;
}

static int files_fat_tree_can_import(fat32_fs_t *volume,
                                     const fat32_dirent_t *entry,
                                     uint32_t depth, int root_entry) {
    if (!volume || !entry || (entry->attributes & 0x08u))
        return 0;
    size_t name_length = 0u;
    while (name_length <= VFS_NAME_MAX && entry->name[name_length])
        ++name_length;
    if ((!root_entry && name_length > VFS_NAME_MAX) ||
        entry->size > 16u * 1024u * 1024u)
        return 0;
    if (!(entry->attributes & 0x10u)) return 1;
    if (depth >= 8u) return 0;

    size_t start = 0u;
    for (;;) {
        fat32_dirent_t children[4];
        size_t count = 0u;
        int has_more = 0;
        if (!fat32_list_directory_page(volume, entry->first_cluster, start,
                                       children, 4u, &count, &has_more))
            return 0;
        for (size_t i = 0u; i < count; ++i)
            if (!files_fat_tree_can_import(volume, &children[i], depth + 1u, 0))
                return 0;
        if (!has_more) return 1;
        if (!count) return 0;
        start += count;
    }
}

static void files_fat_remove_named(fat32_fs_t *volume,
                                   uint32_t directory_cluster,
                                   const char *name) {
    size_t start = 0u;
    for (size_t page = 0u; page < 4096u; ++page) {
        fat32_dirent_t entries[4];
        size_t count = 0u;
        int has_more = 0;
        if (!fat32_list_directory_page(volume, directory_cluster, start,
                                       entries, 4u, &count, &has_more))
            return;
        for (size_t i = 0u; i < count; ++i) {
            if (files_fat_names_equal(entries[i].name, name)) {
                (void)fat32_delete_file(volume, &entries[i]);
                return;
            }
        }
        if (!has_more || !count) return;
        start += count;
    }
}

static int files_vfs_file_to_fat32(int source_node, fat32_fs_t *destination,
                                   const fat32_dirent_t *parent,
                                   const char *name) {
    const vfs_node_t *source = vfs_get(source_node);
    if (!source || source->type != VFS_FILE ||
        files_is_package_manifest_node(source) ||
        source->size > 16u * 1024u * 1024u)
        return 0;
    size_t source_size = source->size;
    uint8_t *data = (uint8_t *)kmalloc(source_size ? source_size : 1u);
    if (!data) return 0;
    size_t bytes_read = 0u;
    if (!vfs_read_file_data(source_node, 0u, data, source_size,
                            &bytes_read) || bytes_read != source_size) {
        kfree(data);
        return 0;
    }
    fat32_dirent_t created;
    int create_ok = fat32_create_file(destination, parent, name, &created);
    if (!create_ok)
        create_ok = fat32_create_file_lfn13(destination, parent, name,
                                            &created);
    if (!create_ok) {
        kfree(data);
        return 0;
    }
    if (!fat32_write_file(destination, &created, data, source_size)) {
        files_fat_remove_named(destination, created.parent_cluster, name);
        kfree(data);
        return 0;
    }
    kfree(data);
    return 1;
}

static int files_vfs_to_fat32_tree(int source_node, fat32_fs_t *destination,
                                  const fat32_dirent_t *destination_parent,
                                  const char *destination_name,
                                  fat32_dirent_t *created,
                                  uint32_t depth) {
    const vfs_node_t *source = vfs_get(source_node);
    if (!source || !created) return 0;
    if (source->type == VFS_FILE)
        return depth <= 8u && files_vfs_file_to_fat32(
            source_node, destination, destination_parent, destination_name);
    if (source->type != VFS_DIRECTORY || depth >= 8u ||
        !fat32_create_directory(destination, destination_parent,
                                destination_name, created))
        return 0;

    size_t child_count = vfs_child_count(source_node);
    for (size_t i = 0u; i < child_count; ++i) {
        int child_node = vfs_child_at(source_node, i);
        const vfs_node_t *child = vfs_get(child_node);
        if (!child) goto vfs_to_fat_failed;
        char child_name[VFS_NAME_MAX + 1u];
        size_t length = 0u;
        while (length < VFS_NAME_MAX && child->name[length]) {
            child_name[length] = child->name[length];
            ++length;
        }
        child_name[length] = 0;
        if (child->type == VFS_DIRECTORY) {
            fat32_dirent_t copied_directory;
            if (!files_vfs_to_fat32_tree(child_node, destination, created,
                                         child_name, &copied_directory,
                                         depth + 1u))
                goto vfs_to_fat_failed;
        } else if (!files_vfs_file_to_fat32(child_node, destination,
                                             created, child_name)) {
            goto vfs_to_fat_failed;
        }
    }
    return 1;

vfs_to_fat_failed:
    (void)fat32_delete_directory_recursive(destination, created);
    return 0;
}

static int files_fat_file_to_vfs(fat32_fs_t *source_volume,
                                 const fat32_dirent_t *source,
                                 int destination_parent,
                                 const char *name) {
    if (source->size > 16u * 1024u * 1024u) return -1;
    uint8_t *data = (uint8_t *)kmalloc(source->size ? source->size : 1u);
    if (!data) return -1;
    if (!fat32_read_file(source_volume, source, 0u, data, source->size)) {
        kfree(data);
        return -1;
    }
    int created = vfs_create_file_data(destination_parent, name, data,
                                       source->size);
    kfree(data);
    return created;
}

static int files_fat_to_vfs_tree(fat32_fs_t *source_volume,
                                 const fat32_dirent_t *source,
                                 int destination_parent,
                                 const char *destination_name,
                                 uint32_t depth) {
    if (!source_volume || !source || (source->attributes & 0x08u))
        return -1;
    if (!(source->attributes & 0x10u))
        return depth <= 8u ? files_fat_file_to_vfs(
            source_volume, source, destination_parent, destination_name) : -1;
    if (depth >= 8u) return -1;

    int destination_directory =
        vfs_create_directory(destination_parent, destination_name);
    if (destination_directory < 0) return -1;
    size_t start = 0u;
    for (;;) {
        fat32_dirent_t children[4];
        size_t count = 0u;
        int has_more = 0;
        if (!fat32_list_directory_page(source_volume, source->first_cluster,
                                       start, children, 4u, &count, &has_more))
            goto fat_to_vfs_failed;
        for (size_t i = 0u; i < count; ++i) {
            int copied = files_fat_to_vfs_tree(source_volume, &children[i],
                destination_directory, children[i].name, depth + 1u);
            if (copied < 0) goto fat_to_vfs_failed;
        }
        start += count;
        if (!has_more) return destination_directory;
        if (!count) goto fat_to_vfs_failed;
    }

fat_to_vfs_failed:
    (void)vfs_delete_tree(destination_directory);
    return -1;
}

static void files_paste_vfs_to_fat32(void) {
    int source_node = files_clipboard_node;
    const vfs_node_t *source = vfs_get(source_node);
    if (source_node <= 0 || !source ||
        !files_vfs_tree_can_transfer(source_node, 0u)) {
        files_status = "SOURCE TREE TOO LARGE, TOO DEEP, OR PROTECTED";
        return;
    }
    char source_name[VFS_NAME_MAX + 1u];
    size_t source_name_length = 0u;
    while (source_name_length < VFS_NAME_MAX &&
           source->name[source_name_length]) {
        source_name[source_name_length] = source->name[source_name_length];
        ++source_name_length;
    }
    source_name[source_name_length] = 0;

    fat32_fs_t *destination_volume = &fat32_volumes[files_fat_volume_index];
    if (!destination_volume->mounted || !destination_volume->device ||
        !destination_volume->device->write ||
        !destination_volume->device->flush) {
        files_status = "DESTINATION FAT32 VOLUME IS READ ONLY";
        return;
    }
    fat32_dirent_t parent = {0};
    const fat32_dirent_t *parent_pointer = 0;
    if (!files_fat_current_parent(destination_volume, &parent,
                                  &parent_pointer)) {
        files_status = "DESTINATION DIRECTORY HANDLE NOT FOUND";
        return;
    }

    char copy_name[FAT32_NAME_MAX + 1u];
    int copied = 0;
    for (unsigned attempt = 1u; attempt <= 16u; ++attempt) {
        if (!files_fat_build_copy_name(source_name, attempt, copy_name))
            break;
        int exists = files_fat_name_exists(destination_volume,
            files_fat_cluster_stack[files_fat_depth - 1u], copy_name);
        if (exists < 0) break;
        if (exists) continue;
        fat32_dirent_t created;
        if (files_vfs_to_fat32_tree(source_node, destination_volume,
                parent_pointer, copy_name, &created, 0u)) {
            copied = 1;
            break;
        }
    }
    if (!copied) {
        files_status = "COPY FAILED - CHECK DESTINATION SPACE OR NAME";
        return;
    }
    if (files_clipboard_cut && !vfs_delete_tree(source_node)) {
        files_clipboard_node = -1;
        files_clipboard_cut = 0;
        files_load_fat_directory();
        files_status = "COPIED BUT SOURCE DELETE FAILED";
        return;
    }
    files_clipboard_node = -1;
    files_clipboard_cut = 0;
    files_load_fat_directory();
    for (size_t i = 0u; i < files_fat_entry_count; ++i)
        if (files_fat_names_equal(files_fat_entries[i].name, copy_name)) {
            files_selected = (int)i;
            break;
        }
    files_status = "EDITEK FILE OR FOLDER COPIED TO FAT32";
}

static void files_paste_fat_to_vfs(void) {
    if (!files_fat_clipboard_valid ||
        files_fat_clipboard_volume >= storage_partition_count) {
        files_status = "NO FAT32 CLIPBOARD ITEM";
        return;
    }
    fat32_fs_t *source_volume =
        &fat32_volumes[files_fat_clipboard_volume];
    const fat32_dirent_t *source = &files_fat_clipboard_entry;
    if (!source_volume->mounted ||
        !files_fat_tree_can_import(source_volume, source, 0u, 1)) {
        files_status = "FAT32 TREE HAS UNSUPPORTED NAME, SIZE, OR DEPTH";
        return;
    }
    char copy_name[VFS_NAME_MAX + 1u];
    int created = -1;
    for (unsigned attempt = 1u; attempt <= 99u; ++attempt) {
        if (!files_vfs_build_copy_name(source->name, attempt, copy_name))
            break;
        if (files_vfs_name_exists(copy_name)) continue;
        created = files_fat_to_vfs_tree(source_volume, source,
                                        files_directory, copy_name, 0u);
        if (created >= 0) break;
    }
    if (created < 0) {
        files_status = "IMPORT FAILED - CHECK VFS SPACE OR NAME";
        return;
    }
    if (files_fat_clipboard_cut) {
        int removed = (source->attributes & 0x10u)
            ? fat32_delete_directory_recursive(source_volume, source)
            : fat32_delete_file(source_volume, source);
        if (!removed) {
            files_fat_clipboard_valid = 0;
            files_status = "COPIED BUT SOURCE DELETE FAILED";
            return;
        }
    }
    files_fat_clipboard_valid = 0;
    files_clamp_selection();
    files_status = "FAT32 FILE OR FOLDER COPIED INTO EDITEKFS";
}

static void files_paste_fat_clipboard(void) {
    if (!files_fat_clipboard_valid) {
        if (files_clipboard_node > 0) {
            files_paste_vfs_to_fat32();
            return;
        }
        files_status = "NO CLIPBOARD FILE";
        return;
    }
    if (files_fat_clipboard_volume >= storage_partition_count ||
        files_fat_volume_index >= storage_partition_count ||
        files_view_mode != 2 || !files_fat_depth) {
        files_status = "NO FAT32 CLIPBOARD FILE";
        return;
    }
    fat32_fs_t *source_volume =
        &fat32_volumes[files_fat_clipboard_volume];
    fat32_fs_t *destination_volume =
        &fat32_volumes[files_fat_volume_index];
    if (!source_volume->mounted || !destination_volume->mounted ||
        !destination_volume->device || !destination_volume->device->write ||
        !destination_volume->device->flush) {
        files_status = "SOURCE OR DESTINATION VOLUME UNAVAILABLE";
        return;
    }
    if (files_fat_clipboard_entry.attributes & 0x08u) {
        files_status = "VOLUME LABEL CANNOT BE COPIED";
        return;
    }
    if (files_fat_clipboard_cut &&
        (files_fat_clipboard_entry.attributes & 0x01u)) {
        files_status = "READ ONLY FILE CANNOT BE MOVED";
        return;
    }
    uint32_t destination_cluster =
        files_fat_cluster_stack[files_fat_depth - 1u];
    if (files_fat_clipboard_cut &&
        files_fat_clipboard_volume == files_fat_volume_index &&
        files_fat_clipboard_entry.parent_cluster == destination_cluster) {
        files_status = "FILE IS ALREADY IN THIS FOLDER";
        return;
    }

    fat32_dirent_t parent = {0};
    const fat32_dirent_t *parent_pointer = 0;
    if (!files_fat_current_parent(destination_volume, &parent,
                                  &parent_pointer)) {
        files_status = "DESTINATION DIRECTORY HANDLE NOT FOUND";
        return;
    }

    fat32_dirent_t copied;
    char copy_name[FAT32_NAME_MAX + 1u];
    int copied_ok = 0;
    for (unsigned attempt = 1u; attempt <= 16u; ++attempt) {
        if (!files_fat_build_copy_name(files_fat_clipboard_entry.name,
                                       attempt, copy_name))
            break;
        int exists = files_fat_name_exists(destination_volume,
                                           destination_cluster, copy_name);
        if (exists < 0) {
            files_status = "DESTINATION DIRECTORY READ FAILED";
            return;
        }
        if (exists) continue;
        int copy_result = (files_fat_clipboard_entry.attributes & 0x10u)
            ? fat32_copy_directory(source_volume,
                &files_fat_clipboard_entry, destination_volume,
                parent_pointer, copy_name, &copied)
            : fat32_copy_file(source_volume, &files_fat_clipboard_entry,
                destination_volume, parent_pointer, copy_name, &copied);
        if (copy_result) {
            copied_ok = 1;
            break;
        }
    }
    if (!copied_ok) {
        files_status = "COPY FAILED - CHECK DESTINATION SPACE OR NAME";
        return;
    }

    if (files_fat_clipboard_cut) {
        int removed = (files_fat_clipboard_entry.attributes & 0x10u)
            ? fat32_delete_directory_recursive(source_volume,
                &files_fat_clipboard_entry)
            : fat32_delete_file(source_volume, &files_fat_clipboard_entry);
        if (!removed) {
            files_fat_clipboard_valid = 0;
            files_status = "COPIED BUT SOURCE DELETE FAILED";
            files_load_fat_directory();
            return;
        }
        files_status = "FAT32 ITEM MOVED";
    } else {
        files_status = "FAT32 ITEM COPIED";
    }
    files_fat_clipboard_valid = 0;
    files_load_fat_directory();
    for (size_t i = 0u; i < files_fat_entry_count; ++i) {
        if (files_fat_names_equal(files_fat_entries[i].name, copy_name)) {
            files_selected = (int)i;
            break;
        }
    }
}

static void files_begin_fat_edit(void) {
    if (files_view_mode != 2 || files_preview < 0 ||
        (size_t)files_preview >= files_fat_entry_count) {
        files_status = "SELECT A FAT32 FILE FIRST";
        return;
    }
    const fat32_dirent_t *entry = &files_fat_entries[files_preview];
    fat32_fs_t *volume = &fat32_volumes[files_fat_volume_index];
    if ((entry->attributes & (0x01u | 0x08u | 0x10u)) ||
        entry->size > FILES_EDITOR_MAX) {
        files_status = "FAT32 FILE IS PROTECTED OR EXCEEDS 32768 BYTES";
        return;
    }
    if (!volume->mounted || !volume->device || !volume->device->write ||
        !volume->device->flush) {
        files_status = "FAT32 VOLUME IS READ ONLY";
        return;
    }
    if (entry->size && !fat32_read_file(volume, entry, 0u,
                                        files_input, entry->size)) {
        files_status = "FAT32 FILE READ FAILED";
        return;
    }
    for (size_t i = 0; i < entry->size; ++i) {
        uint8_t ch = (uint8_t)files_input[i];
        if ((ch < 0x20u && ch != '\n' && ch != '\r' && ch != '\t') ||
            ch > 0x7Eu) {
            files_status = "BINARY FILES CANNOT BE EDITED";
            return;
        }
    }
    files_input_length = entry->size;
    files_input[files_input_length] = 0;
    files_input_cursor = files_input_length;
    files_editor_scroll_line = 0;
    files_mode = 7;
    files_status = "FAT32 TEXT EDITOR  CTRL+S SAVE  ESC CANCEL";
}
static void files_open_selected(void) {
    if (files_view_mode == 3) {
        if ((size_t)files_selected >= storage_count) {
            files_status = "DISK NO LONGER AVAILABLE";
            return;
        }
        files_selected_disk_index = (size_t)files_selected;
        files_view_mode = 1;
        files_selected = 0;
        files_scroll = 0;
        files_preview = -1;
        files_status = files_disk_partition_count(files_selected_disk_index)
            ? "DISK PARTITIONS  ENTER OPEN FAT32  BACKSPACE ALL DISKS"
            : "DISK HAS NO RECOGNIZED PARTITIONS";
        return;
    }
    if (files_view_mode == 1) {
        size_t partition_index = files_disk_partition_at(
            files_selected_disk_index, (size_t)files_selected);
        if (partition_index >= storage_partition_count) {
            files_status = "PARTITION NO LONGER AVAILABLE";
            return;
        }
        if (!fat32_volumes[partition_index].mounted) {
            files_status = "UNSUPPORTED FILESYSTEM - FAT32 BROWSING ONLY";
            return;
        }
        files_fat_volume_index = partition_index;
        files_fat_depth = 1u;
        files_fat_page_start = 0;
        files_fat_cluster_stack[0] = fat32_volumes[partition_index].root_cluster;
        files_view_mode = 2;
        files_load_fat_directory();
        return;
    }
    if (files_view_mode == 2) {
        if (files_preview >= 0) { files_preview = -1; return; }
        if ((size_t)files_selected >= files_fat_entry_count) return;
        const fat32_dirent_t *entry = &files_fat_entries[files_selected];
        if (entry->attributes & 0x10u) {
            if (files_fat_depth >= 16u) {
                files_status = "MAXIMUM DIRECTORY DEPTH REACHED";
                return;
            }
            files_fat_cluster_stack[files_fat_depth++] = entry->first_cluster;
            files_fat_page_start = 0;
            files_load_fat_directory();
        } else {
            files_preview = files_selected;
            files_fat_preview[0] = 0;
            files_fat_preview_valid = 0;
            if (entry->size < sizeof(files_fat_preview)) {
                uint8_t preview_bytes[sizeof(files_fat_preview)];
                fat32_fs_t *volume = &fat32_volumes[files_fat_volume_index];
                if (volume->mounted && fat32_read_file(
                        volume, entry, 0u, preview_bytes, entry->size)) {
                    int printable = 1;
                    for (size_t i = 0; i < entry->size; ++i)
                        if (preview_bytes[i] < 0x20u ||
                            preview_bytes[i] > 0x7Eu) printable = 0;
                    if (printable) {
                        for (size_t i = 0; i < entry->size; ++i)
                            files_fat_preview[i] = (char)preview_bytes[i];
                        files_fat_preview[entry->size] = 0;
                        files_fat_preview_valid = 1;
                    }
                }
            }
            files_status = "FAT32 FILE - READ ONLY  BACKSPACE RETURN";
        }
        return;
    }
    files_uninstall_pending = 0;
    files_uninstall_app_id[0] = 0;
    if (files_preview >= 0) { files_preview = -1; return; }
    int node = vfs_child_at(files_directory, (size_t)files_selected);
    const vfs_node_t *entry = vfs_get(node);
    if (!entry) return;
    if (entry->type == VFS_DIRECTORY) {
        files_directory = node;
        files_selected = 0;
    } else if (files_is_package_node(entry)) {
        if (files_install_selected_package(node)) {
            files_status = "APPLICATION PACKAGE INSTALLED";
            boot_diag("EDITEK PACKAGE: INSTALL SUCCESS\r\n");
            files_preview = -1;
        } else {
            files_status = "PACKAGE INSTALL FAILED - CHECK FORMAT OR STORAGE";
            files_preview = node;
        }
    } else if (files_is_executable_node(entry)) {
        if (launch_user_app_from_vfs(node)) {
            files_status = "APPLICATION STARTED";
            boot_diag("EDITEK APP: NATIVE EXECUTABLE LAUNCH ACCEPTED\r\n");
            files_preview = -1;
        } else {
            files_status = "APP LAUNCH FAILED - INVALID EXECUTABLE OR RESOURCES";
            files_preview = node;
        }
    } else {
        files_preview = node;
        files_load_preview_text(node);
        files_status = "FILE PREVIEW  E EDIT (MAX 32768 BYTES)";
    }
}
static void files_refresh(void) {
    if (files_mode) return;
    if (files_view_mode == 2) {
        if (files_preview >= 0) {
            files_preview = -1;
            files_open_selected();
            if (files_preview >= 0)
                files_status = "FAT32 PREVIEW RELOADED";
            return;
        }
        int previous = files_selected;
        files_load_fat_directory();
        if (previous >= 0 && (size_t)previous < files_fat_entry_count)
            files_selected = previous;
        files_status = "FAT32 DIRECTORY REFRESHED";
        return;
    }
    if (files_view_mode == 3) {
        if (!storage_count) files_selected = 0;
        else if ((size_t)files_selected >= storage_count)
            files_selected = (int)storage_count - 1;
        files_status = "DISKS SCANNED AT BOOT - REBOOT TO RESCAN";
        return;
    }
    if (files_view_mode == 1) {
        size_t count = files_disk_partition_count(files_selected_disk_index);
        if (!count) files_selected = 0;
        else if ((size_t)files_selected >= count)
            files_selected = (int)count - 1;
        files_status = "PARTITIONS SCANNED AT BOOT - REBOOT TO RESCAN";
        return;
    }
    if (files_preview >= 0) {
        if (vfs_get(files_preview)) {
            files_load_preview_text(files_preview);
            files_status = "FILE PREVIEW REFRESHED";
        } else {
            files_preview = -1;
            files_preview_text_valid = 0;
            files_status = "FILE NO LONGER EXISTS";
        }
        return;
    }
    files_clamp_selection();
    if (files_scroll > files_selected) files_scroll = files_selected;
    files_status = "FOLDER REFRESHED";
}
static void files_go_parent(void) {
    if (files_preview >= 0) {
        files_preview = -1;
        files_preview_text_valid = 0;
        return;
    }
    if (files_view_mode == 2) {
        if (files_fat_depth > 1u) {
            --files_fat_depth;
            files_fat_page_start = 0;
            files_load_fat_directory();
        } else {
            files_view_mode = 1;
            files_selected = 0;
            files_scroll = 0;
            files_status = "DISK PARTITIONS";
        }
        return;
    }
    if (files_view_mode == 1) {
        files_view_mode = 3;
        files_selected = (int)files_selected_disk_index;
        files_scroll = 0;
        files_status = "ALL DETECTED DISKS";
        return;
    }
    if (files_view_mode == 3) {
        files_view_mode = 0;
        files_selected = 0;
        files_scroll = 0;
        files_status = "EDITEK FILESYSTEM";
        return;
    }
    int parent = vfs_parent(files_directory);
    if (parent >= 0) {
        files_directory = parent;
        files_selected = 0;
    }
}
static void files_move_selection(int direction) {
    size_t count = files_view_mode == 3 ? storage_count :
        (files_view_mode == 1
            ? files_disk_partition_count(files_selected_disk_index)
            : (files_view_mode == 2 ? files_fat_entry_count :
               vfs_child_count(files_directory)));
    if (count == 0) { files_selected = 0; return; }
    if (direction < 0) {
        if (files_selected > 0) --files_selected;
        else files_selected = (int)count - 1;
    } else {
        files_selected = (files_selected + 1) % (int)count;
    }
}

static edi_window_manager_t desktop_window_manager;
static uint32_t app_window_ids[7];
static int task_selected;
static int task_scroll_offset;
static int task_exit_confirm;
static const char *task_status = "UP/DOWN SELECT  E REQUEST EXIT";

static int app_for_window(uint32_t window_id) {
    for (int app = 1; app <= 6; ++app)
        if (app_window_ids[app] == window_id) return app;
    return 0;
}

static uint32_t window_for_app(int app) {
    return app >= 1 && app <= 6 ? app_window_ids[app] : 0;
}

static int open_app_window(struct limine_framebuffer *fb, int app) {
    if (app < 1 || app > 6) return 0;
    uint32_t id = app_window_ids[app];
    if (!id || !edi_wm_get(&desktop_window_manager, id)) {
        uint32_t width = fb->width < (app == 6 ? 580u : 520u)
            ? fb->width - 20u : (app == 6 ? 560u : 500u);
        uint32_t height = fb->height < (app == 6 ? 380u : 360u)
            ? fb->height - 20u : (app == 6 ? 320u : 300u);
        if (app == 5 && installer_boot_mode) {
            width = (uint32_t)fb->width;
            height = (uint32_t)fb->height;
        }
        if (width < 100) width = fb->width;
        if (height < 80) height = fb->height;
        uint32_t max_x = fb->width > width ? fb->width - width : 0;
        uint32_t max_y = fb->height > height ? fb->height - height : 0;
        uint32_t offset = (uint32_t)(app - 1) * 28u;
        uint32_t x = max_x / 2u + offset;
        uint32_t y = max_y / 2u + offset;
        if (x > max_x) x = max_x;
        if (y > max_y) y = max_y;
        if (!edi_wm_create(&desktop_window_manager, x, y, width, height, &id))
            return 0;
        app_window_ids[app] = id;
    }
    return edi_wm_restore(&desktop_window_manager, id) &&
           edi_wm_focus(&desktop_window_manager, id);
}

static void reset_app_window_state(int app) {
    if (app == 1) {
        files_directory = 0;
        files_view_mode = 3;
        files_selected_disk_index = 0;
        files_fat_depth = 0;
        files_fat_entry_count = 0;
        files_selected = 0;
        files_preview = -1;
        files_scroll = 0;
        files_mode = 0;
        files_fat_delete_pending = 0;
        files_fat_clipboard_valid = 0;
        files_input_length = 0;
        files_input[0] = 0;
        files_status = "C FOLDER  N FILE  M RENAME  D DELETE  P COPY  X CUT  V PASTE  E EDIT";
    } else if (app == 5) {
        installer_confirm = 0;
        installer_disk_stage = 0;
        installer_disk_selected = 0u;
        installer_disk_scroll = 0u;
        installer_partition_action = 0;
        installer_pending_start_lba = 0u;
        installer_pending_sector_count = 0u;
        installer_pending_gpt_slot = 0u;
        installer_selected = 0;
        edi_installer_flow_reset(&desktop_app_state[5].installer.flow);
        installer_status = storage_count
            ? "SELECT THE PHYSICAL DISK FOR EDITEK OS"
            : "NO SUPPORTED PHYSICAL DISKS DETECTED";
    } else if (app == 6) {
        task_selected = 0;
        task_scroll_offset = 0;
        task_exit_confirm = 0;
        task_status = "UP/DOWN SELECT  E REQUEST EXIT";
    }
}

static void close_app_window(int app) {
    uint32_t id = window_for_app(app);
    if (!id) return;
    (void)edi_wm_destroy(&desktop_window_manager, id);
    app_window_ids[app] = 0;
    reset_app_window_state(app);
}

static int focus_next_app_window(int current_app) {
    const edi_window_t *current = edi_wm_get(&desktop_window_manager,
                                               window_for_app(current_app));
    uint32_t current_z = current ? current->z_order : 0;
    const edi_window_t *next = NULL;
    const edi_window_t *lowest = NULL;
    for (size_t i = 0; i < EDI_WM_MAX_WINDOWS; ++i) {
        const edi_window_t *candidate = &desktop_window_manager.windows[i];
        if (!candidate->used || !candidate->visible || candidate->minimized ||
            !app_for_window(candidate->id)) continue;
        if (!lowest || candidate->z_order < lowest->z_order)
            lowest = candidate;
        if (candidate->z_order > current_z &&
            (!next || candidate->z_order < next->z_order))
            next = candidate;
    }
    const edi_window_t *chosen = next ? next : lowest;
    if (!chosen || !edi_wm_focus(&desktop_window_manager, chosen->id))
        return 0;
    return app_for_window(chosen->id);
}

static int focus_topmost_app_window(void) {
    return edi_taskbar_focus_topmost_app(&desktop_window_manager,
                                         app_window_ids);
}

static void format_u64_decimal(uint64_t value, char output[21]) {
    char reverse[20];
    size_t count = 0;
    do {
        reverse[count++] = (char)('0' + (value % 10u));
        value /= 10u;
    } while (value && count < sizeof(reverse));
    for (size_t i = 0; i < count; ++i)
        output[i] = reverse[count - i - 1u];
    output[count] = 0;
}

static size_t task_process_count(void) {
    size_t count = 0;
    for (size_t i = 0; i < EDI_PROCESS_MAX; ++i)
        if (kernel_process_manager.processes[i].state != EDI_PROCESS_UNUSED)
            ++count;
    return count;
}

static editek_process_t *task_process_at(size_t index) {
    for (size_t i = 0; i < EDI_PROCESS_MAX; ++i) {
        editek_process_t *process = &kernel_process_manager.processes[i];
        if (process->state == EDI_PROCESS_UNUSED) continue;
        if (!index) return process;
        --index;
    }
    return NULL;
}

static void task_move_selection(int direction) {
    task_exit_confirm = 0;
    task_status = "UP/DOWN SELECT  E REQUEST EXIT";
    size_t count = task_process_count();
    if (!count) {
        task_selected = 0;
        task_scroll_offset = 0;
        return;
    }
    if (direction < 0)
        task_selected = task_selected > 0 ? task_selected - 1 : (int)count - 1;
    else
        task_selected = (task_selected + 1) % (int)count;
    if (task_selected < task_scroll_offset)
        task_scroll_offset = task_selected;
    if (task_selected >= task_scroll_offset + 4)
        task_scroll_offset = task_selected - 3;
}

static const char *task_state_name(const editek_process_t *process) {
    if (!process) return "UNKNOWN";
    if (process->state == EDI_PROCESS_EXITED) return "EXITED";
    if (process->termination_requested) return "STOPPING";
    switch (process->state) {
        case EDI_PROCESS_CREATED: return "CREATED";
        case EDI_PROCESS_READY: return "READY";
        case EDI_PROCESS_RUNNING: return "RUNNING";
        case EDI_PROCESS_BLOCKED: return "BLOCKED";
        case EDI_PROCESS_EXITED: return "EXITED";
        default: return "UNKNOWN";
    }
}

static void task_request_exit_selected(void) {
    editek_process_t *process = task_process_count()
        ? task_process_at((size_t)task_selected) : NULL;
    if (!process) {
        task_status = "NO APPLICATION SELECTED";
        return;
    }
    if (process->pid == desktop_process_id) {
        task_status = "SYSTEM DESKTOP CANNOT BE STOPPED";
        return;
    }
    if (process->termination_requested) {
        task_status = "PROCESS ALREADY STOPPING";
        return;
    }
    if (!editek_process_request_exit(process, -1)) {
        task_status = "EXIT REQUEST FAILED";
        return;
    }
    task_status = "EXIT REQUESTED - WAITING FOR NEXT SYSCALL";
}

static const char *storage_partition_fs_name(size_t index) {
    if (index >= storage_partition_count) return "UNKNOWN";
    switch (storage_partition_fs_types[index]) {
        case STORAGE_FS_FAT32:
            if (storage_partition_is_esp[index])
                return storage_partitions[index].device.write
                    ? "EFI ESP" : "EFI ESP RO";
            return storage_partitions[index].device.write
                ? "FAT32" : "FAT32 RO";
        case STORAGE_FS_EDITEKFS_V1: return "EDITEKFS V1";
        case STORAGE_FS_EDITEKFS_V2:
            return storage_partitions[index].device.write
                ? "EDITEKFS V2" : "EDITEKFS V2 RO";
        default:
            return storage_partitions[index].device.write
                ? "UNKNOWN" : "UNKNOWN RO";
    }
}

static uint64_t installer_guid_next(uint64_t *state) {
    uint64_t value = *state;
    value ^= value >> 12;
    value ^= value << 25;
    value ^= value >> 27;
    *state = value;
    return value * 2685821657736338717ULL;
}

static void installer_make_guid(uint8_t guid[16], uint64_t *state) {
    for (size_t i = 0; i < 16u; i += 8u) {
        uint64_t value = installer_guid_next(state);
        for (size_t j = 0; j < 8u; ++j)
            guid[i + j] = (uint8_t)(value >> (j * 8u));
    }
    guid[7] = (uint8_t)((guid[7] & 0x0Fu) | 0x40u);
    guid[8] = (uint8_t)((guid[8] & 0x3Fu) | 0x80u);
}


static int installer_create_partition(size_t disk_index) {
    static const uint8_t basic_data_type_guid[16] = {
        0xA2u,0xA0u,0xD0u,0xEBu,0xE5u,0xB9u,0x33u,0x44u,
        0x87u,0xC0u,0x68u,0xB6u,0xB7u,0x26u,0x99u,0xC7u
    };
    if (disk_index >= storage_count) return 0;
    block_device_t *disk = &storage_devices[disk_index];
    if (!disk->write || !disk->flush) return 0;
    if (disk_vfs_ready && disk_vfs_partition_index < storage_partition_count &&
        storage_partitions[disk_vfs_partition_index].parent == disk)
        return 0;
    if (!installer_pending_sector_count ||
        !editek_partition_extent_valid(34u, disk->sector_count - 34u,
                                       NULL, 0u,
                                       installer_pending_start_lba,
                                       installer_pending_sector_count))
        return 0;

    uint32_t tsc_low, tsc_high;
    __asm__ volatile ("rdtsc" : "=a"(tsc_low), "=d"(tsc_high));
    uint64_t guid_state = ((uint64_t)tsc_high << 32) | tsc_low;
    guid_state ^= ((uint64_t)disk_index << 48) ^
                  installer_pending_start_lba ^
                  (installer_pending_sector_count << 1);
    if (!guid_state) guid_state = 0x9E3779B97F4A7C15ULL;
    uint8_t unique_guid[16];
    installer_make_guid(unique_guid, &guid_state);

    uint32_t created_slot = 0u;
    int result = editek_gpt_create_partition(
        disk, basic_data_type_guid, unique_guid,
        installer_pending_start_lba, installer_pending_sector_count,
        "EDITEK DATA", &created_slot);
    if (result != 1) return result;
    if (!installer_refresh_disk_partitions(disk_index)) return -1;

    size_t count = files_disk_partition_count(disk_index);
    for (size_t ordinal = 0; ordinal < count; ++ordinal) {
        size_t index = files_disk_partition_at(disk_index, ordinal);
        if (index < storage_partition_count &&
            storage_partitions[index].start_lba == installer_pending_start_lba &&
            storage_partition_gpt_slots[index] == created_slot) {
            installer_selected = (int)ordinal;
            break;
        }
    }
    return 1;
}

static int installer_delete_partition(size_t disk_index) {
    if (disk_index >= storage_count || !installer_pending_gpt_slot)
        return 0;
    block_device_t *disk = &storage_devices[disk_index];
    if (!disk->write || !disk->flush) return 0;
    if (disk_vfs_ready && disk_vfs_partition_index < storage_partition_count &&
        storage_partitions[disk_vfs_partition_index].parent == disk)
        return 0;

    /* Recheck the selected slot and extent immediately before writing. */
    mbr_partition_t current[PARTITION_MAX_ENTRIES];
    size_t count = partition_scan(disk, current, PARTITION_MAX_ENTRIES);
    int matched = 0;
    for (size_t i = 0; i < count; ++i) {
        if (current[i].gpt_entry_index == installer_pending_gpt_slot &&
            current[i].start_lba == installer_pending_start_lba &&
            current[i].sector_count == installer_pending_sector_count) {
            matched = 1;
            break;
        }
    }
    if (!matched) return 0;
    int result = editek_gpt_delete_partition(disk,
                                              installer_pending_gpt_slot);
    if (result != 1) return result;
    if (!installer_refresh_disk_partitions(disk_index)) return -1;
    size_t remaining = files_disk_partition_count(disk_index);
    if (!remaining) installer_selected = -1;
    else if (installer_selected >= (int)remaining)
        installer_selected = (int)remaining - 1;
    return 1;
}

static int kernel_install_empty_disk(size_t disk_index) {
    if (disk_index >= storage_count || !kernel_uefi_firmware_active() ||
        !kernel_installer_modules_ready())
        return 0;
    block_device_t *disk = &storage_devices[disk_index];
    editek_install_layout_t layout;
    partition_blockdev_t esp_view, system_view;
    fat32_fs_t esp_fs;
    uint8_t disk_guid[16], esp_guid[16], system_guid[16];
    uint32_t volume_id;
    uint32_t tsc_low, tsc_high;

    /* Complete every non-destructive validation before changing the disk. */
    if (!disk->read || !disk->write || !disk->flush ||
        !editek_install_layout_plan(disk->sector_count, &layout) ||
        !installer_kernel_file || !installer_kernel_file->address ||
        !installer_kernel_file->size ||
        !installer_uefi_bootloader_file || !installer_uefi_bootloader_file->address ||
        !installer_uefi_bootloader_file->size ||
        !installer_installed_limine_config_file ||
        !installer_installed_limine_config_file->address ||
        !installer_installed_limine_config_file->size ||
        !installer_app_hello_file || !installer_app_hello_file->address ||
        !installer_app_hello_file->size ||
        !installer_app_window_demo_file || !installer_app_window_demo_file->address ||
        !installer_app_window_demo_file->size ||
        !installer_app_notepad_file || !installer_app_notepad_file->address ||
        !installer_app_notepad_file->size ||
        installer_kernel_file->size > SIZE_MAX ||
        installer_uefi_bootloader_file->size > SIZE_MAX ||
        installer_installed_limine_config_file->size > SIZE_MAX ||
        installer_app_hello_file->size > SIZE_MAX ||
        installer_app_window_demo_file->size > SIZE_MAX ||
        installer_app_notepad_file->size > SIZE_MAX)
        return 0;

    editek_package_view_t hello_view, window_view, notepad_view;
    if (!editek_package_validate(installer_app_hello_file->address,
            (size_t)installer_app_hello_file->size, &hello_view) ||
        !editek_package_validate(installer_app_window_demo_file->address,
            (size_t)installer_app_window_demo_file->size, &window_view) ||
        !editek_package_validate(installer_app_notepad_file->address,
            (size_t)installer_app_notepad_file->size, &notepad_view))
        return 0;

    __asm__ volatile ("rdtsc" : "=a"(tsc_low), "=d"(tsc_high));
    uint64_t guid_state = ((uint64_t)tsc_high << 32) | tsc_low;
    guid_state ^= disk->sector_count ^ (uint64_t)(uintptr_t)disk;
    if (!guid_state) guid_state = 0x9E3779B97F4A7C15ULL;
    installer_make_guid(disk_guid, &guid_state);
    installer_make_guid(esp_guid, &guid_state);
    installer_make_guid(system_guid, &guid_state);
    volume_id = (uint32_t)installer_guid_next(&guid_state);
    if (!volume_id) volume_id = 1u;

    installer_status = "WRITING GPT PARTITION TABLE";
    int gpt_result = editek_install_gpt_write(disk, &layout, disk_guid,
                                               esp_guid, system_guid);
    if (gpt_result != 1) {
        if (gpt_result < 0)
            boot_diag("EDITEK INSTALLER: GPT ROLLBACK COULD NOT BE VERIFIED - STOP\r\n");
        return 0;
    }

    if (!partition_view_init(&esp_view, disk, layout.esp_start_lba,
                             layout.esp_sector_count) ||
        !partition_view_init(&system_view, disk, layout.system_start_lba,
                             layout.system_sector_count))
        return 0;

    installer_status = "FORMATTING EFI AND EDITEK SYSTEM VOLUMES";
    if (!editek_install_filesystems_prepare(&esp_view.device,
            &system_view.device, volume_id))
        return 0;
    if (!fat32_mount(&esp_fs, &esp_view.device) ||
        !esp_fs.mounted || !esp_fs.device ||
        !esp_fs.device->write || !esp_fs.device->flush)
        return 0;

    installer_status = "INSTALLING EDITEK SYSTEM APPLICATIONS";
    vfs_init();
    if (!vfs_attach_storage(&system_view.device))
        return 0;
    editek_package_seed_entry_t seed[3] = {
        {installer_app_hello_file->address,
         (size_t)installer_app_hello_file->size},
        {installer_app_window_demo_file->address,
         (size_t)installer_app_window_demo_file->size},
        {installer_app_notepad_file->address,
         (size_t)installer_app_notepad_file->size}
    };
    if (!editek_package_install_seed(seed, 3u))
        return 0;

    installer_status = "INSTALLING UEFI BOOT FILES";
    editek_uefi_install_payload_t boot_payload = {
        .kernel_data = installer_kernel_file->address,
        .kernel_size = (size_t)installer_kernel_file->size,
        .bootloader_data = installer_uefi_bootloader_file->address,
        .bootloader_size = (size_t)installer_uefi_bootloader_file->size,
        .config_data = installer_installed_limine_config_file->address,
        .config_size = (size_t)installer_installed_limine_config_file->size
    };
    if (!editek_uefi_install(&esp_fs, 1, &boot_payload) ||
        !blockdev_flush(disk) || !blockdev_flush(&system_view.device))
        return 0;

    /* Force a fresh mount after flushing so success is based on data
       re-read from the target system partition, not the pre-flush VFS state. */
    vfs_init();
    if (!vfs_attach_storage(&system_view.device))
        return 0;

    /* Re-read every seeded manifest through the remounted persistent VFS.
       The next boot discovers this same GPT-typed root volume. */
    editek_package_manifest_t verify_manifest;
    if (!editek_package_get_manifest(hello_view.manifest->app_id,
                                     &verify_manifest) ||
        !editek_package_get_manifest(window_view.manifest->app_id,
                                     &verify_manifest) ||
        !editek_package_get_manifest(notepad_view.manifest->app_id,
                                     &verify_manifest))
        return 0;

    return 1;
}

static void draw_partition_details(struct limine_framebuffer *fb,
                                   int x, int y, size_t index) {
    if (index >= storage_partition_count) return;
    const partition_blockdev_t *partition = &storage_partitions[index];
    char start_lba[21], sectors[21], size_mb[21];
    format_u64_decimal(partition->start_lba, start_lba);
    format_u64_decimal(partition->sector_count, sectors);
    format_u64_decimal(partition->sector_count / 2048u, size_mb);
    const char *device_name = partition->device.name
        ? partition->device.name : "UNKNOWN";
    uint32_t muted = rgb(fb,145,157,174);
    uint32_t white = rgb(fb,240,244,249);
    draw_text(fb,x,y,"DEVICE",muted,1);
    draw_text(fb,x+58,y,device_name,white,1);
    draw_text(fb,x+260,y,"SIZE MB",muted,1);
    draw_text(fb,x+322,y,size_mb,white,1);
    draw_text(fb,x,y+18,"START LBA",muted,1);
    draw_text(fb,x+90,y+18,start_lba,white,1);
    draw_text(fb,x+260,y+18,"SECTORS",muted,1);
    draw_text(fb,x+330,y+18,sectors,white,1);
    draw_text(fb,x,y+36,"FILESYSTEM",muted,1);
    draw_text(fb,x+90,y+36,storage_partition_fs_name(index),white,1);
}

static void draw_app_window(struct limine_framebuffer *fb,int app) {
    const edi_window_t *window = edi_wm_get(&desktop_window_manager,
                                             window_for_app(app));
    if (!window || !window->visible || window->minimized) return;
    volatile uint32_t *p=(volatile uint32_t *)fb->address;
    uint64_t pitch=fb->pitch/4,w=fb->width,h=fb->height;
    uint64_t ww=window->width, wh=window->height;
    int x=(int)window->x, y=(int)window->y;
    uint32_t panel=rgb(fb,24,39,62), edge=rgb(fb,55,78,108);
    uint32_t blue=rgb(fb,35,126,235), white=rgb(fb,245,248,252);
    uint32_t muted=rgb(fb,155,177,204), pale=rgb(fb,34,54,82);
    rect(p,pitch,w,h,x+4,y+6,ww,wh,rgb(fb,5,12,25));
    rect(p,pitch,w,h,x,y,ww,wh,edge);
    rect(p,pitch,w,h,x+2,y+2,ww-4,wh-4,panel);
    rect(p,pitch,w,h,x+2,y+2,ww-4,32,blue);
    draw_text(fb,x+14,y+13,app==1?"FILES":(app==2?"SETTINGS":(app==3?"ABOUT":(app==4?"DIAGNOSTICS":(app==5?"INSTALLER":"TASK MANAGER")))),white,1);
    rect(p,pitch,w,h,x+(int)ww-82,y+10,14,14,rgb(fb,70,105,145));
    rect(p,pitch,w,h,x+(int)ww-78,y+13,6,7,white);
    rect(p,pitch,w,h,x+(int)ww-54,y+10,14,14,rgb(fb,190,145,55));
    rect(p,pitch,w,h,x+(int)ww-50,y+16,6,2,white);
    rect(p,pitch,w,h,x+(int)ww-28,y+10,14,14,rgb(fb,180,55,65));
    rect(p,pitch,w,h,x+(int)ww-24,y+16,6,2,white);
    rect(p,pitch,w,h,x+(int)ww-12,y+(int)wh-12,8,8,muted);
    rect_clip_set((uint64_t)(x + 2), (uint64_t)(y + 34),
                  ww > 4 ? ww - 4 : 0, wh > 36 ? wh - 36 : 0);
    if(app==1) {
        draw_text(fb,x+20,y+52,"FILE MANAGER",white,1);
        if (files_view_mode == 2 && files_preview >= 0 &&
            files_mode != 7 && files_mode != 8) {
            const fat32_dirent_t *entry = (size_t)files_preview < files_fat_entry_count
                ? &files_fat_entries[files_preview] : 0;
            draw_text(fb,x+20,y+82,entry ? entry->name : "FAT32 FILE",muted,1);
            if (entry) {
                draw_text(fb,x+20,y+118,(entry->attributes & 0x01u)
                    ? "READ ONLY FILE" : "FAT32 FILE",muted,1);
                draw_text(fb,x+20,y+148,"SIZE (BYTES):",muted,1);
                char size_text[24];
                size_t digits = 0;
                uint32_t value = entry->size;
                do { size_text[digits++] = (char)('0' + value % 10u); value /= 10u; }
                while (value && digits < sizeof(size_text)-1u);
                for (size_t i = 0; i < digits / 2u; ++i) {
                    char t = size_text[i]; size_text[i] = size_text[digits-1u-i];
                    size_text[digits-1u-i] = t;
                }
                size_text[digits] = 0;
                draw_text(fb,x+140,y+148,size_text,white,1);
                if (files_fat_preview_valid) {
                    draw_text(fb,x+20,y+178,entry->size ? "TEXT PREVIEW:" : "EMPTY TEXT FILE",muted,1);
                    if (entry->size) draw_text(fb,x+20,y+198,files_fat_preview,white,1);
                } else if (entry->size < sizeof(files_fat_preview)) {
                    draw_text(fb,x+20,y+178,"BINARY OR NON-PRINTABLE FILE",muted,1);
                }
            }
            draw_text(fb,x+20,y+(int)wh-48,
                      files_fat_delete_pending
                        ? "DELETE THIS FAT32 ITEM? ENTER CONFIRM  ESC CANCEL"
                        : "I IMPORT  E EDIT  D DELETE  R REFRESH",muted,1);
            draw_text(fb,x+20,y+(int)wh-30,files_status,muted,1);
        } else if (files_preview >= 0 && files_view_mode != 2) {
            const vfs_node_t *entry = vfs_get(files_preview);
            draw_text(fb,x+20,y+82,entry ? entry->name : "FILE",muted,1);
            draw_text(fb,x+20,y+112,"BACKSPACE RETURNS  E EDIT  R REFRESH",muted,1);
            if (entry) {
                const char *kind = files_is_executable_node(entry)
                    ? "NATIVE EXECUTABLE"
                    : (files_is_package_node(entry) ? "EDITEK PACKAGE"
                       : (files_is_package_manifest_node(entry) ? "PACKAGE MANIFEST"
                          : (entry->size == 0u ? "EMPTY FILE"
                             : (files_preview_text_valid ? "TEXT FILE"
                                : "BINARY / UNKNOWN"))));
                draw_text(fb,x+20,y+138,kind,white,1);
                char size_text[24];
                size_t digits = 0;
                uint64_t value = entry->size;
                do {
                    size_text[digits++] = (char)('0' + value % 10u);
                    value /= 10u;
                } while (value && digits < sizeof(size_text)-1u);
                for (size_t i = 0; i < digits / 2u; ++i) {
                    char t = size_text[i];
                    size_text[i] = size_text[digits-1u-i];
                    size_text[digits-1u-i] = t;
                }
                size_text[digits] = 0;
                draw_text(fb,x+20,y+160,"SIZE (BYTES):",muted,1);
                draw_text(fb,x+140,y+160,size_text,white,1);
            }
            if (files_is_executable_node(entry)) {
                draw_text(fb,x+20,y+188,"PRESS ENTER TO LAUNCH",muted,1);
            } else if (files_is_package_node(entry)) {
                draw_text(fb,x+20,y+188,"PRESS ENTER TO INSTALL",muted,1);
            } else if (entry && entry->size == 0u) {
                draw_text(fb,x+20,y+188,"EMPTY TEXT FILE",muted,1);
            } else if (entry && files_preview_text_valid) {
                draw_text_wrapped(fb,x+20,y+188,files_preview_text,white,1,
                                  (int)ww-40,(int)wh-260,0);
                if (entry->size > FILES_EDITOR_MAX)
                    draw_text(fb,x+20,y+(int)wh-52,
                              "PREVIEW ONLY - EDIT LIMIT 32768 BYTES",muted,1);
            } else {
                draw_text(fb,x+20,y+188,"BINARY OR NON-PRINTABLE FILE",muted,1);
            }
            draw_text(fb,x+20,y+(int)wh-30,files_status,muted,1);
        } else if (files_mode == 5 || files_mode == 6) {
            draw_text(fb,x+20,y+82,
                      files_mode == 5 ? "CREATE FAT32 FOLDER" : "CREATE FAT32 FILE",
                      white,1);
            draw_text(fb,x+20,y+112,"CURRENT NAME:",muted,1);
            draw_text(fb,x+20,y+136,files_input,white,1);
            draw_text(fb,x+20,y+(int)wh-48,
                      "ENTER CREATE  ESC CANCEL  BACKSPACE EDIT",muted,1);
            if (files_mode == 6)
                draw_text(fb,x+20,y+(int)wh-30,
                          "FILE NAME: UP TO 255 PRINTABLE ASCII CHARACTERS",muted,1);
            else
                draw_text(fb,x+20,y+(int)wh-30,
                          "FOLDER NAME: UP TO 255 PRINTABLE ASCII CHARACTERS",muted,1);
        } else if (files_view_mode == 2 && files_mode == 7) {
            draw_text(fb,x+20,y+82,"FAT32 TEXT EDITOR - 32 KB (32768 BYTE) LIMIT",white,1);
            files_build_editor_display();
            size_t cursor_line = files_editor_cursor_line((int)ww-40);
            size_t visible_lines = wh > 170u ? (wh - 170u) / 9u : 1u;
            if (visible_lines == 0u) visible_lines = 1u;
            if (cursor_line < files_editor_scroll_line)
                files_editor_scroll_line = cursor_line;
            else if (cursor_line >= files_editor_scroll_line + visible_lines)
                files_editor_scroll_line = cursor_line - visible_lines + 1u;
            draw_text_wrapped(fb,x+20,y+108,files_editor_display,muted,1,
                              (int)ww-40,(int)wh-170,
                              files_editor_scroll_line);
            draw_text(fb,x+20,y+(int)wh-48,
                      "ARROWS MOVE  ENTER NEW LINE  CTRL+S SAVE  ESC CANCEL",muted,1);
            draw_text(fb,x+20,y+(int)wh-30,files_status,muted,1);
        } else if (files_view_mode == 2 && files_mode == 8) {
            const fat32_dirent_t *entry =
                (files_preview >= 0 &&
                 (size_t)files_preview < files_fat_entry_count)
                    ? &files_fat_entries[files_preview] : 0;
            draw_text(fb,x+20,y+82,"RENAME FAT32 FILE OR FOLDER",white,1);
            draw_text(fb,x+20,y+112,entry ? entry->name : "SELECTED ITEM",muted,1);
            draw_text(fb,x+20,y+148,"NEW NAME (UP TO 255 PRINTABLE ASCII):",muted,1);
            draw_text(fb,x+20,y+172,files_input,white,1);
            draw_text(fb,x+20,y+(int)wh-48,
                      "ENTER SAVE  ESC CANCEL  BACKSPACE EDIT",muted,1);
            draw_text(fb,x+20,y+(int)wh-30,
                      "PRINTABLE ASCII NAME; 255-CHARACTER MAXIMUM",muted,1);
        } else if (files_view_mode == 3 || files_view_mode == 1 || files_view_mode == 2) {
            int in_disks = files_view_mode == 3;
            int in_partitions = files_view_mode == 1;
            draw_text(fb,x+20,y+82,
                      in_disks ? "DETECTED SUPPORTED DISKS" :
                      (in_partitions ? "PARTITIONS ON SELECTED DISK" : "FAT32 DIRECTORY"),
                      muted,1);
            size_t count = in_disks ? storage_count :
                (in_partitions
                    ? files_disk_partition_count(files_selected_disk_index)
                    : files_fat_entry_count);
            if (!count) {
                const char *empty = in_disks ? "NO SUPPORTED DISKS FOUND" :
                    (in_partitions ? "NO PARTITIONS ON THIS DISK" : "NO ITEMS FOUND");
                draw_text(fb,x+28,y+126,empty,muted,1);
            }
            if ((size_t)files_selected < (size_t)files_scroll) files_scroll = files_selected;
            if (files_selected >= files_scroll + 5) files_scroll = files_selected - 4;
            for (size_t row=0; row<5 && (size_t)files_scroll+row<count; ++row) {
                size_t i=(size_t)files_scroll+row;
                int row_y=y+108+(int)row*30;
                if ((int)i==files_selected) rect(p,pitch,w,h,x+18,row_y-3,ww-36,26,pale);
                if (in_disks) {
                    char disk_number[20], size_text[24];
                    format_u64_decimal((uint64_t)i + 1u, disk_number);
                    draw_text(fb,x+30,row_y,"DISK",muted,1);
                    draw_text(fb,x+66,row_y,disk_number,muted,1);
                    const char *name = storage_devices[i].name
                        ? storage_devices[i].name : "UNKNOWN";
                    draw_text(fb,x+112,row_y,name,
                              (int)i==files_selected?white:muted,1);
                    const char *model = ata_pio_model(&storage_devices[i]);
                    if (model && model[0]) draw_text(fb,x+190,row_y,model,muted,1);
                    files_disk_size_text(i,size_text,sizeof(size_text));
                    draw_text(fb,x+360,row_y,size_text,muted,1);
                    draw_text(fb,x+(int)ww-112,row_y,
                              storage_devices[i].write ? "READ/WRITE" : "READ ONLY",
                              muted,1);
                } else if (in_partitions) {
                    size_t partition_index = files_disk_partition_at(
                        files_selected_disk_index, i);
                    char volume_name[32], size_text[24];
                    size_t pos = 0;
                    const char prefix[] = "PARTITION ";
                    while (prefix[pos] && pos < sizeof(volume_name)-1u) {
                        volume_name[pos]=prefix[pos]; ++pos;
                    }
                    unsigned number = (unsigned)i + 1u;
                    char digits[10]; size_t digit_count=0;
                    do { digits[digit_count++]=(char)('0'+number%10u); number/=10u; }
                    while(number && digit_count<sizeof(digits));
                    while(digit_count && pos<sizeof(volume_name)-1u)
                        volume_name[pos++]=digits[--digit_count];
                    volume_name[pos]=0;
                    draw_text(fb,x+30,row_y,volume_name,
                              (int)i==files_selected?white:muted,1);
                    draw_text(fb,x+190,row_y,storage_partition_fs_name(partition_index),muted,1);
                    files_partition_size_text(partition_index,size_text,sizeof(size_text));
                    draw_text(fb,x+360,row_y,size_text,muted,1);
                } else {
                    const fat32_dirent_t *entry=&files_fat_entries[i];
                    draw_text(fb,x+30,row_y,entry->name,
                              (int)i==files_selected?white:muted,1);
                    draw_text(fb,x+(int)ww-104,row_y,
                              (entry->attributes & 0x10u) ? "FOLDER" : "FILE",muted,1);
                }
            }
            const char *hint = in_disks
                ? "ARROWS SELECT  ENTER PARTITIONS  R REFRESH  B EDITEK FILES"
                : (in_partitions
                    ? "ARROWS SELECT  ENTER OPEN FAT32  BACKSPACE ALL DISKS"
                    : "ARROWS NAV  PGUP/PGDN  ENTER OPEN  C DIR  N FILE  M RENAME  D DELETE  BACKSPACE UP");
            draw_text(fb,x+20,y+(int)wh-48,hint,muted,1);
            if (in_disks && diagnostics_controllers.nvme_found)
                draw_text(fb,x+20,y+(int)wh-30,
                          "NVME CONTROLLER DETECTED - DRIVER NOT AVAILABLE",muted,1);
            else
                draw_text(fb,x+20,y+(int)wh-30,files_status,muted,1);
        } else {
            const vfs_node_t *directory = vfs_get(files_directory);
            draw_text(fb,x+20,y+82,directory ? directory->name : "EDITEK",muted,1);
            size_t count = vfs_child_count(files_directory);
            if (count == 0) {
                draw_text(fb,x+28,y+126,"THIS FOLDER IS EMPTY",muted,1);
            }
            if ((size_t)files_selected < (size_t)files_scroll) files_scroll = files_selected;
            if (files_selected >= files_scroll + 5) files_scroll = files_selected - 4;
            for (size_t row=0; row<5 && (size_t)files_scroll+row<count; ++row) {
                size_t i=(size_t)files_scroll+row;
                int node = vfs_child_at(files_directory,i);
                const vfs_node_t *entry = vfs_get(node);
                int row_y = y+108+(int)row*30;
                if ((int)i == files_selected)
                    rect(p,pitch,w,h,x+18,row_y-3,ww-36,26,pale);
                draw_text(fb,x+30,row_y,entry ? entry->name : "UNKNOWN",
                          (int)i==files_selected ? white : muted,1);
                if (entry && entry->type == VFS_DIRECTORY)
                    draw_text(fb,x+(int)ww-92,row_y,"FOLDER",muted,1);
                else if (files_is_package_node(entry))
                    draw_text(fb,x+(int)ww-92,row_y,"PACKAGE",muted,1);
                else if (files_is_executable_node(entry))
                    draw_text(fb,x+(int)ww-92,row_y,"APP",muted,1);
                else
                    draw_text(fb,x+(int)ww-92,row_y,"FILE",muted,1);
            }
            if (files_mode == 4) {
                draw_text(fb,x+20,y+82,"TEXT EDITOR - 32 KB (32768 BYTE) LIMIT",white,1);
                files_build_editor_display();
                size_t cursor_line = files_editor_cursor_line((int)ww-40);
                size_t visible_lines = wh > 170u ? (wh - 170u) / 9u : 1u;
                if (visible_lines == 0u) visible_lines = 1u;
                if (cursor_line < files_editor_scroll_line)
                    files_editor_scroll_line = cursor_line;
                else if (cursor_line >= files_editor_scroll_line + visible_lines)
                    files_editor_scroll_line = cursor_line - visible_lines + 1u;
                draw_text_wrapped(fb,x+20,y+108,files_editor_display,muted,1,
                                  (int)ww-40,(int)wh-170,
                                  files_editor_scroll_line);
                draw_text(fb,x+20,y+(int)wh-48,
                          "ARROWS MOVE  ENTER NEW LINE  CTRL+S SAVE  ESC CANCEL",muted,1);
                draw_text(fb,x+20,y+(int)wh-30,files_status,muted,1);
            } else if (files_mode) {
                draw_text(fb,x+20,y+(int)wh-78,
                    (files_mode==1 || files_mode==5)?"NEW FOLDER NAME":
                    (files_mode==2 || files_mode==6)?"NEW FILE NAME":
                    "RENAME TO",white,1);
                draw_text(fb,x+20,y+(int)wh-60,files_input,muted,1);
                draw_text(fb,x+20,y+(int)wh-42,"ENTER SAVE  ESC CANCEL  BACKSPACE EDIT",muted,1);
                if (files_mode == 6)
                    draw_text(fb,x+20,y+(int)wh-24,
                              "FAT32 FILE NAME: UP TO 255 PRINTABLE ASCII CHARACTERS",muted,1);
            } else {
                draw_text(fb,x+20,y+(int)wh-48,"ARROWS NAV  ENTER OPEN  B FAT32 VOLUMES  BACKSPACE UP  C DIR  N FILE  M RENAME  D DELETE  P COPY  X CUT  V PASTE  E EDIT",muted,1);
                draw_text(fb,x+20,y+(int)wh-30,files_status,muted,1);
            }
        }
    } else if(app==2) {
        char width_text[21], height_text[21];
        draw_text(fb,x+20,y+52,"SYSTEM SETTINGS AND DEVICE STATUS",white,1);
        draw_text(fb,x+20,y+84,"DISPLAY RESOLUTION",muted,1);
        format_u64_decimal(fb->width,width_text);
        format_u64_decimal(fb->height,height_text);
        draw_text(fb,x+210,y+84,width_text,white,1);
        draw_text(fb,x+270,y+84,"X",muted,1);
        draw_text(fb,x+292,y+84,height_text,white,1);
        draw_text(fb,x+20,y+116,"FRAMEBUFFER",muted,1);
        draw_text(fb,x+210,y+116,"32-BIT RGB",white,1);
        draw_text(fb,x+20,y+148,"KEYBOARD INPUT",muted,1);
        draw_text(fb,x+210,y+148,
                  keyboard_irq_active?"IRQ ENABLED":"POLLING FALLBACK",white,1);
        draw_text(fb,x+20,y+180,"MOUSE INPUT",muted,1);
        draw_text(fb,x+210,y+180,
                  diagnostics_mouse_available?"DETECTED":"NOT DETECTED",white,1);
        draw_text(fb,x+20,y+224,"DISPLAY MODE IS SET BY THE BOOT FIRMWARE",muted,1);
        draw_text(fb,x+20,y+248,"NO USER-ADJUSTABLE CONTROLS ARE AVAILABLE YET",muted,1);
    } else if(app==3) {
        draw_text(fb,x+20,y+58,"EDITEK OPERATING SYSTEM",white,2);
        draw_text(fb,x+20,y+104,"INDEPENDENT X86-64 OS PROJECT",muted,1);
        draw_text(fb,x+20,y+140,"GRAPHICAL SHELL PROTOTYPE",muted,1);
        draw_text(fb,x+20,y+176,"VERSION 0.1 DEVELOPMENT BUILD",muted,1);
    } else if(app==4) {
        char number[21];
        draw_text(fb,x+20,y+52,"LIVE HARDWARE AND STORAGE STATUS",white,1);
        draw_text(fb,x+20,y+78,"CPU VENDOR",muted,1);
        draw_text(fb,x+190,y+78,diagnostics_cpu.vendor,white,1);
        draw_text(fb,x+20,y+102,"CPU FAMILY / MODEL",muted,1);
        format_u64_decimal(diagnostics_cpu.family,number);
        draw_text(fb,x+190,y+102,number,white,1);
        format_u64_decimal(diagnostics_cpu.model,number);
        draw_text(fb,x+250,y+102,number,white,1);
        draw_text(fb,x+20,y+126,"NX MEMORY PROTECTION",muted,1);
        draw_text(fb,x+190,y+126,diagnostics_cpu.has_nx?"SUPPORTED":"UNAVAILABLE",
                  diagnostics_cpu.has_nx?white:muted,1);
        draw_text(fb,x+20,y+152,"STORAGE DEVICES",muted,1);
        format_u64_decimal(diagnostics_storage_device_count,number);
        draw_text(fb,x+190,y+152,number,white,1);
        draw_text(fb,x+20,y+176,"PARTITIONS",muted,1);
        format_u64_decimal(storage_partition_count,number);
        draw_text(fb,x+190,y+176,number,white,1);
        draw_text(fb,x+20,y+200,"FAT32 VOLUMES",muted,1);
        format_u64_decimal(fat32_volume_count,number);
        draw_text(fb,x+190,y+200,number,white,1);
        draw_text(fb,x+20,y+224,"EDITEKFS DATA VOLUME",muted,1);
        draw_text(fb,x+190,y+224,disk_vfs_ready?"READY":"NOT MOUNTED",
                  disk_vfs_ready?white:muted,1);
        draw_text(fb,x+20,y+248,"PCI IDE",muted,1);
        draw_text(fb,x+190,y+248,
                  !diagnostics_controllers.pci_ide_found?"NOT DETECTED":
                  (diagnostics_controllers.ide_compatibility_channels
                    ?"COMPATIBILITY MODE":"NATIVE MODE UNSUPPORTED"),white,1);
        unsigned ahci_disk_count = 0;
        for (unsigned port = 0; port < 32u; ++port)
            if (ahci_port_identified[port]) ++ahci_disk_count;
        draw_text(fb,x+20,y+272,"AHCI / NVME",muted,1);
        draw_text(fb,x+190,y+272,
                  diagnostics_controllers.ahci_found
                    ?(ahci_disk_count?"AHCI DRIVER ACTIVE":"AHCI FOUND - NO SATA DISK")
                    :(diagnostics_controllers.nvme_found
                      ?"NVME DETECTED - NO DRIVER":"NOT DETECTED"),white,1);
        draw_text(fb,x+20,y+296,"ACPI S5 TABLE / PM1",muted,1);
        int acpi_s5_metadata_ready = acpi_power_info.has_s5 &&
            acpi_power_info.pm1a_control_port &&
            acpi_power_info.pm1_control_length >= 2u;
        draw_text(fb,x+190,y+296,
                  acpi_s5_metadata_ready?"AVAILABLE":"NOT AVAILABLE",
                  acpi_s5_metadata_ready?white:muted,1);
        draw_text(fb,x+20,y+320,
                  "FIRMWARE POWER-OFF IS NOT GUARANTEED",muted,1);
    } else if(app==5) {
        draw_text(fb,x+20,y+52,"EDITEK OS INSTALLER",white,1);
        draw_text(fb,x+(int)ww-224,y+52,"SECURE BOOT STATUS: CHECK UEFI",muted,1);
        if (!storage_count) {
            draw_text(fb,x+20,y+82,"NO SUPPORTED PHYSICAL DISKS FOUND",muted,1);
            draw_text(fb,x+20,y+108,
                diagnostics_controllers.ahci_found
                    ? "PCI AHCI CONTROLLER: FOUND"
                    : "PCI AHCI CONTROLLER: NOT FOUND",muted,1);
            draw_text(fb,x+20,y+132,
                !diagnostics_controllers.ahci_device_valid
                    ? "AHCI MODE: NOT AVAILABLE"
                    : (diagnostics_ahci_hba_ready
                        ? "AHCI HBA: INITIALIZED"
                        : "AHCI HBA: INITIALIZATION FAILED"),muted,1);
            const char *prepare_detail =
                !diagnostics_ahci_prepare_attempted ? "AHCI DETAIL: NOT REACHED" :
                (diagnostics_ahci_prepare_status == EDI_AHCI_HBA_PREPARE_INVALID
                    ? "AHCI DETAIL: INVALID MMIO REGISTER READ" :
                (diagnostics_ahci_prepare_status == EDI_AHCI_HBA_PREPARE_HANDOFF_WRITE_FAILED
                    ? "AHCI DETAIL: BIOS HANDOFF WRITE FAILED" :
                (diagnostics_ahci_prepare_status == EDI_AHCI_HBA_PREPARE_HANDOFF_TIMEOUT
                    ? "AHCI DETAIL: BIOS HANDOFF TIMEOUT" :
                (diagnostics_ahci_prepare_status == EDI_AHCI_HBA_PREPARE_ENABLE_FAILED
                    ? "AHCI DETAIL: GHC ENABLE/READBACK FAILED"
                    : "AHCI DETAIL: NONE"))));
            draw_text(fb,x+20,y+156,prepare_detail,muted,1);
            draw_text(fb,x+20,y+180,
                !diagnostics_ahci_hba_ready ? "SATA PORT SCAN: NOT REACHED" :
                (!diagnostics_ahci_sata_scan_valid ? "SATA PORT SCAN: FAILED" :
                 (diagnostics_ahci_sata_port_count
                    ? "SATA DEVICE LINK: DETECTED"
                    : "SATA DEVICE LINK: NOT DETECTED")),muted,1);
            draw_text(fb,x+20,y+204,
                diagnostics_ahci_dma_ready
                    ? "AHCI DMA: READY"
                    : "AHCI DMA: NOT READY",muted,1);
            draw_text(fb,x+20,y+228,
                !diagnostics_ahci_identify_attempted
                    ? "DISK IDENTIFY: NOT REACHED"
                    : (diagnostics_ahci_identify_success
                        ? "DISK IDENTIFY: PASSED"
                        : "DISK IDENTIFY: FAILED"),muted,1);
            draw_text(fb,x+20,y+258,
                diagnostics_controllers.nvme_found
                    ? "NVME DETECTED - DRIVER NOT AVAILABLE"
                    : "CHECK VM SATA CONTROLLER AND ATTACHED DISK",muted,1);
            char diag_hex[11];
            draw_text(fb,x+20,y+286,"AHCI BAR5:",muted,1);
            storage_diag_hex32(diag_hex,diagnostics_ahci_bar5);
            draw_text(fb,x+112,y+286,diag_hex,muted,1);
            draw_text(fb,x+20,y+310,"AHCI VERSION:",muted,1);
            storage_diag_hex32(diag_hex,diagnostics_ahci_version);
            draw_text(fb,x+132,y+310,diag_hex,muted,1);
            draw_text(fb,x+20,y+334,"CAP / PI:",muted,1);
            storage_diag_hex32(diag_hex,diagnostics_ahci_capabilities);
            draw_text(fb,x+102,y+334,diag_hex,muted,1);
            storage_diag_hex32(diag_hex,diagnostics_ahci_ports_implemented);
            draw_text(fb,x+202,y+334,diag_hex,muted,1);
            draw_text(fb,x+20,y+358,"PORT SSTS / SIG:",muted,1);
            if (diagnostics_ahci_sample_port_valid) {
                storage_diag_hex32(diag_hex,diagnostics_ahci_sample_sata_status);
                draw_text(fb,x+160,y+358,diag_hex,muted,1);
                storage_diag_hex32(diag_hex,diagnostics_ahci_sample_signature);
                draw_text(fb,x+260,y+358,diag_hex,muted,1);
            } else {
                draw_text(fb,x+160,y+358,"NO IMPLEMENTED PORT",muted,1);
            }
        } else if (installer_migration_mode == 3) {
            draw_text(fb,x+20,y+82,"COPY LEGACY V1 TO NEW V2",white,1);
            draw_text(fb,x+20,y+104,"DESTINATION WILL BE FORMATTED",muted,1);
            draw_text(fb,x+20,y+126,"SOURCE PARTITION",muted,1);
            char source_number[21];
            format_u64_decimal((uint64_t)installer_migration_source + 1u,source_number);
            draw_text(fb,x+180,y+126,source_number,white,1);
            draw_partition_details(fb,x+20,y+144,(size_t)installer_migration_source);
            draw_text(fb,x+20,y+188,"DESTINATION PARTITION",muted,1);
            char destination_number[21];
            format_u64_decimal((uint64_t)installer_migration_destination + 1u,destination_number);
            draw_text(fb,x+180,y+188,destination_number,white,1);
            draw_partition_details(fb,x+20,y+206,(size_t)installer_migration_destination);
            draw_text(fb,x+20,y+250,"ENTER CONFIRM  ESC CANCEL",muted,1);
        } else if (installer_migration_mode == 1 ||
                   installer_migration_mode == 2) {
            draw_text(fb,x+20,y+82,
                installer_migration_mode == 1 ? "SELECT LEGACY V1 SOURCE"
                                               : "SELECT SEPARATE V2 DESTINATION",muted,1);
            size_t visible = storage_partition_count < EDI_INSTALLER_FLOW_VISIBLE_ROWS
                ? storage_partition_count : EDI_INSTALLER_FLOW_VISIBLE_ROWS;
            size_t first = edi_installer_flow_first_visible(
                &desktop_app_state[5].installer.flow,storage_partition_count);
            for (size_t i=0;i<visible;++i) {
                size_t index=first+i;
                int row_y=y+112+(int)i*28;
                if ((int)index==installer_selected)
                    rect(p,pitch,w,h,x+16,row_y-3,ww-32,24,pale);
                char number[21];
                format_u64_decimal((uint64_t)index+1u,number);
                draw_text(fb,x+28,row_y,"PARTITION",index==(size_t)installer_selected?white:muted,1);
                draw_text(fb,x+112,row_y,number,index==(size_t)installer_selected?white:muted,1);
                draw_text(fb,x+(int)ww-180,row_y,storage_partition_fs_name(index),muted,1);
            }
            if (installer_selected>=0 && (size_t)installer_selected<storage_partition_count)
                draw_partition_details(fb,x+20,y+198,(size_t)installer_selected);
            draw_text(fb,x+20,y+(int)wh-48,
                installer_migration_mode==1?"UP DOWN  ENTER CHECK SOURCE":"UP DOWN  ENTER CHOOSE DESTINATION",muted,1);
        } else if (installer_disk_stage == 0) {
            draw_text(fb,x+20,y+82,"STEP 1 - SELECT THE PHYSICAL INSTALLATION DISK",white,1);
            size_t visible = storage_count < EDI_INSTALLER_FLOW_VISIBLE_ROWS
                ? storage_count : EDI_INSTALLER_FLOW_VISIBLE_ROWS;
            if (installer_disk_selected < installer_disk_scroll)
                installer_disk_scroll = installer_disk_selected;
            if (installer_disk_selected >= installer_disk_scroll + visible)
                installer_disk_scroll = installer_disk_selected - visible + 1u;
            for (size_t row=0;row<visible;++row) {
                size_t index=installer_disk_scroll+row;
                int row_y=y+112+(int)row*30;
                if (index==installer_disk_selected)
                    rect(p,pitch,w,h,x+16,row_y-3,ww-32,26,pale);
                const char *name=storage_devices[index].name
                    ? storage_devices[index].name : "UNKNOWN DISK";
                draw_text(fb,x+28,row_y,name,index==installer_disk_selected?white:muted,1);
                char capacity[24];
                format_u64_decimal(storage_devices[index].sector_count/2048u,capacity);
                draw_text(fb,x+(int)ww-156,row_y,capacity,muted,1);
                draw_text(fb,x+(int)ww-92,row_y,"MB",muted,1);
            }
            draw_text(fb,x+20,y+(int)wh-48,"UP/DOWN SELECT DISK  ENTER VIEW PARTITIONS",muted,1);
            draw_text(fb,x+20,y+(int)wh-30,
                "NO DISK IS ERASED OR FORMATTED BY THIS STEP",muted,1);
        } else if (installer_disk_stage == 1) {
            draw_text(fb,x+20,y+82,"STEP 2 - WHERE DO YOU WANT TO INSTALL EDITEK OS?",white,1);
            if (installer_disk_selected < storage_count) {
                const char *disk_name=storage_devices[installer_disk_selected].name
                    ? storage_devices[installer_disk_selected].name : "UNKNOWN DISK";
                draw_text(fb,x+20,y+106,"DRIVE",muted,1);
                draw_text(fb,x+76,y+106,disk_name,white,1);
                size_t count=files_disk_partition_count(installer_disk_selected);
                size_t visible=count<EDI_INSTALLER_FLOW_VISIBLE_ROWS
                    ? count : EDI_INSTALLER_FLOW_VISIBLE_ROWS;
                if (installer_selected<0 || (size_t)installer_selected>=count)
                    installer_selected=count ? 0 : -1;
                size_t selected_row=installer_selected<0 ? 0u : (size_t)installer_selected;
                size_t first=selected_row>=visible && visible ? selected_row-visible+1u : 0u;
                for (size_t row=0;row<visible && first+row<count;++row) {
                    size_t ordinal=first+row;
                    size_t index=files_disk_partition_at(installer_disk_selected,ordinal);
                    int row_y=y+136+(int)row*27;
                    if ((int)ordinal==installer_selected)
                        rect(p,pitch,w,h,x+16,row_y-3,ww-32,24,pale);
                    char number[21],size_mb[21];
                    format_u64_decimal((uint64_t)ordinal+1u,number);
                    format_u64_decimal(storage_partitions[index].sector_count/2048u,size_mb);
                    draw_text(fb,x+28,row_y,"PARTITION",muted,1);
                    draw_text(fb,x+112,row_y,number,white,1);
                    draw_text(fb,x+170,row_y,storage_partition_fs_name(index),muted,1);
                    draw_text(fb,x+(int)ww-112,row_y,size_mb,white,1);
                    draw_text(fb,x+(int)ww-48,row_y,"MB",muted,1);
                }
                if (!count)
                    draw_text(fb,x+28,y+142,"UNALLOCATED SPACE - NEW PARTITION SUPPORT PENDING",muted,1);
                if (installer_selected>=0 && (size_t)installer_selected<count) {
                    size_t index=files_disk_partition_at(installer_disk_selected,
                                                         (size_t)installer_selected);
                    draw_partition_details(fb,x+20,y+330,index);
                }
                if (installer_partition_action == 1) {
                    char new_size[21];
                    format_u64_decimal(installer_pending_sector_count / 2048u,
                                       new_size);
                    draw_text(fb,x+20,y+(int)wh-48,
                        "CREATE EDITEK DATA PARTITION IN FREE SPACE?",white,1);
                    draw_text(fb,x+20,y+(int)wh-30,
                        "ENTER CREATE  BACKSPACE CANCEL",muted,1);
                    draw_text(fb,x+(int)ww-112,y+(int)wh-48,new_size,white,1);
                } else if (installer_partition_action == 2) {
                    char delete_number[21];
                    format_u64_decimal((uint64_t)installer_selected + 1u,
                                       delete_number);
                    draw_text(fb,x+20,y+(int)wh-48,
                        "DELETE SELECTED PARTITION? ALL DATA WILL BE LOST",white,1);
                    draw_text(fb,x+20,y+(int)wh-30,
                        "ENTER DELETE  BACKSPACE CANCEL",muted,1);
                    draw_text(fb,x+(int)ww-52,y+(int)wh-48,
                        delete_number,white,1);
                } else {
                    draw_text(fb,x+20,y+(int)wh-48,
                        "UP/DOWN SELECT  N NEW  D DELETE  ENTER REVIEW",muted,1);
                    draw_text(fb,x+20,y+(int)wh-30,
                        "F FORMAT NOT AVAILABLE YET  BACKSPACE BACK",muted,1);
                }
            }
        } else if (installer_disk_stage == 2) {
            draw_text(fb,x+20,y+82,"STEP 3 - REVIEW EMPTY-DISK INSTALL PLAN",white,1);
            if (installer_disk_selected<storage_count) {
                char capacity[24];
                format_u64_decimal(storage_devices[installer_disk_selected].sector_count/2048u,capacity);
                draw_text(fb,x+20,y+116,"TARGET DISK",muted,1);
                draw_text(fb,x+112,y+116,storage_devices[installer_disk_selected].name
                    ? storage_devices[installer_disk_selected].name : "UNKNOWN",white,1);
                draw_text(fb,x+20,y+140,"CAPACITY MB",muted,1);
                draw_text(fb,x+112,y+140,capacity,white,1);
            }
            draw_text(fb,x+20,y+176,"PARTITION 1: 512 MB EFI SYSTEM (FAT32)",muted,1);
            draw_text(fb,x+20,y+198,"PARTITION 2: EDITEK SYSTEM (EDITEKFS)",muted,1);
            draw_text(fb,x+20,y+220,"WARNING: CURRENT INSTALL STILL REPARTITIONS THE ENTIRE DISK",muted,1);
            draw_text(fb,x+20,y+(int)wh-48,"ENTER REVIEW FINAL WARNING  BACKSPACE GO BACK",white,1);
        } else if (installer_confirm) {
            draw_text(fb,x+20,y+82,"FINAL CONFIRMATION - ERASE ENTIRE DISK",white,1);
            draw_text(fb,x+20,y+108,"ALL EXISTING PARTITIONS AND FILES WILL BE DESTROYED",muted,1);
            if (installer_disk_selected<storage_count) {
                draw_text(fb,x+20,y+136,"TARGET DISK",muted,1);
                draw_text(fb,x+112,y+136,storage_devices[installer_disk_selected].name
                    ? storage_devices[installer_disk_selected].name : "UNKNOWN",white,1);
                char capacity[24];
                format_u64_decimal(storage_devices[installer_disk_selected].sector_count/2048u,capacity);
                draw_text(fb,x+20,y+160,"CAPACITY MB",muted,1);
                draw_text(fb,x+112,y+160,capacity,white,1);
            }
            draw_text(fb,x+20,y+194,"NEW GPT + 512 MB EFI + EDITEK SYSTEM VOLUME",muted,1);
            draw_text(fb,x+20,y+222,"UEFI INSTALL ONLY - SECURE BOOT VIA SIGNED LIMINE",muted,1);
            draw_text(fb,x+20,y+244,"ENTER ERASE AND INSTALL  BACKSPACE CANCEL",white,1);
        } else {
            draw_text(fb,x+20,y+82,"STEP 2 - REVIEW EMPTY-DISK INSTALL PLAN",white,1);
            if (installer_disk_selected<storage_count) {
                char capacity[24];
                format_u64_decimal(storage_devices[installer_disk_selected].sector_count/2048u,capacity);
                draw_text(fb,x+20,y+116,"TARGET DISK",muted,1);
                draw_text(fb,x+112,y+116,storage_devices[installer_disk_selected].name
                    ? storage_devices[installer_disk_selected].name : "UNKNOWN",white,1);
                draw_text(fb,x+20,y+140,"CAPACITY MB",muted,1);
                draw_text(fb,x+112,y+140,capacity,white,1);
            }
            draw_text(fb,x+20,y+176,"PARTITION 1: 512 MB EFI SYSTEM (FAT32)",muted,1);
            draw_text(fb,x+20,y+198,"PARTITION 2: EDITEK SYSTEM (EDITEKFS)",muted,1);
            draw_text(fb,x+20,y+220,"EXISTING PARTITION TABLE AND FILES WILL BE ERASED",muted,1);
            draw_text(fb,x+20,y+(int)wh-48,"ENTER REVIEW FINAL WARNING  BACKSPACE GO BACK",white,1);
        }
        draw_text(fb,x+20,y+(int)wh-12,installer_status,muted,1);
    } else if(app==6) {
        draw_text(fb,x+20,y+52,"RUNNING APPLICATION PROCESSES",white,1);
        draw_text(fb,x+28,y+80,"PID",muted,1);
        draw_text(fb,x+88,y+80,"APPLICATION",muted,1);
        draw_text(fb,x+300,y+80,"STATE",muted,1);
        draw_text(fb,x+(int)ww-92,y+80,"HEAP KB",muted,1);
        size_t count = task_process_count();
        if (!count) {
            draw_text(fb,x+24,y+120,"NO APPLICATION PROCESSES",muted,1);
            task_selected = 0;
            task_scroll_offset = 0;
        } else {
            if (task_selected < 0) task_selected = 0;
            if ((size_t)task_selected >= count) task_selected = (int)count - 1;
            if (task_selected < task_scroll_offset)
                task_scroll_offset = task_selected;
            if (task_selected >= task_scroll_offset + 4)
                task_scroll_offset = task_selected - 3;
            for (size_t row = 0; row < 4; ++row) {
                size_t index = (size_t)(task_scroll_offset + (int)row);
                if (index >= count) break;
                editek_process_t *process = task_process_at(index);
                if (!process) continue;
                int row_y = y+96+(int)row*14;
                if ((int)index == task_selected)
                    rect(p,pitch,w,h,x+18,row_y-3,ww-36,22,pale);
                char pid_text[21], heap_text[21];
                uint64_t heap_bytes = process->user_heap_break >= process->user_heap_base
                    ? process->user_heap_break - process->user_heap_base : 0;
                format_u64_decimal(process->pid, pid_text);
                format_u64_decimal(heap_bytes / 1024u, heap_text);
                draw_text(fb,x+28,row_y,pid_text,
                          (int)index == task_selected ? white : muted,1);
                draw_text(fb,x+88,row_y,process->name,
                          (int)index == task_selected ? white : muted,1);
                draw_text(fb,x+300,row_y,task_state_name(process),muted,1);
                draw_text(fb,x+(int)ww-92,row_y,heap_text,muted,1);
            }
            editek_process_t *selected = task_process_at((size_t)task_selected);
            if (selected && wh >= 270u) {
                draw_text(fb,x+20,y+214,"SELECTED PROCESS",muted,1);
                draw_text(fb,x+20,y+232,selected->name,white,1);
                draw_text(fb,x+20,y+250,"PRIVATE DATA ROOT",muted,1);
                draw_text(fb,x+150,y+250,"/HOME/",muted,1);
                draw_text(fb,x+204,y+250,selected->name,muted,1);
            }
        }
        draw_text(fb,x+20,y+(int)wh-28,task_status,muted,1);
    } else {
        draw_text(fb,x+20,y+52,"RECENT BOOT EVENTS",white,1);
        draw_text(fb,x+20,y+70,"VOLATILE LOG - CLEARED ON REBOOT",muted,1);
        unsigned first = diag_log_count > 8 ? diag_log_count - 8 : 0;
        for (unsigned i=first; i<diag_log_count; ++i)
            draw_text(fb,x+20,y+94+(int)(i-first)*22,diag_line_at(i),muted,1);
        draw_text(fb,x+20,y+(int)wh-28,"F4 OPENS THIS VIEW  ESC CLOSES",white,1);
    }
    rect_clip_reset();
}
static void draw_user_windows(struct limine_framebuffer *fb) {
    volatile uint32_t *pixels = (volatile uint32_t *)fb->address;
    uint64_t pitch = fb->pitch / 4u;
    static uint32_t row_pixels[640];
    for (size_t i = 0; i < EDITEK_WINDOW_MAX; ++i) {
        editek_window_snapshot_t window;
        if (!editek_window_get_snapshot(i, &window)) continue;
        uint64_t frame_width = (uint64_t)window.width + 16u;
        uint64_t frame_height = (uint64_t)window.height + 42u;
        int x = window.x;
        int y = window.y;
        if (frame_width < fb->width &&
            (uint64_t)x + frame_width > fb->width)
            x = (int)(fb->width - frame_width);
        if (frame_height < fb->height &&
            (uint64_t)y + frame_height > fb->height)
            y = (int)(fb->height - frame_height);
        if (x < 0) x = 0;
        if (y < 0) y = 0;

        rect(pixels, pitch, fb->width, fb->height, x + 5, y + 6,
             frame_width, frame_height, rgb(fb, 4, 9, 18));
        rect(pixels, pitch, fb->width, fb->height, x, y,
             frame_width, frame_height, rgb(fb, 86, 112, 145));
        rect(pixels, pitch, fb->width, fb->height, x + 1, y + 1,
             frame_width - 2u, frame_height - 2u,
             rgb(fb, 22, 36, 57));
        rect(pixels, pitch, fb->width, fb->height, x + 2, y + 2,
             frame_width - 4u, 28u, rgb(fb, 35, 108, 190));
        draw_text(fb, x + 10, y + 10, window.title,
                  rgb(fb, 248, 250, 255), 1);
        rect(pixels, pitch, fb->width, fb->height,
             x + (int)frame_width - 24, y + 7, 16, 16,
             rgb(fb, 190, 55, 66));
        rect(pixels, pitch, fb->width, fb->height,
             x + (int)frame_width - 20, y + 14, 8, 2,
             rgb(fb, 255, 255, 255));
        rect(pixels, pitch, fb->width, fb->height, x + 8, y + 34,
             window.width, window.height, rgb(fb, 24, 36, 56));

        for (uint32_t row = 0; row < window.height; ++row) {
            uint64_t screen_y = (uint64_t)y + 34u + row;
            if (screen_y >= fb->height) break;
            uint64_t lock_flags = editek_window_snapshot_lock();
            for (uint32_t col = 0; col < window.width; ++col)
                row_pixels[col] = window.pixels[(size_t)row *
                                                 window.width + col];
            editek_window_snapshot_unlock(lock_flags);
            for (uint32_t col = 0; col < window.width; ++col) {
                uint64_t screen_x = (uint64_t)x + 8u + col;
                if (screen_x >= fb->width) break;
                uint32_t color = row_pixels[col];
                pixels[screen_y * pitch + screen_x] =
                    rgb(fb, (uint8_t)(color >> 16),
                        (uint8_t)(color >> 8), (uint8_t)color);
            }
        }
        uint32_t grip_color = rgb(fb, 145, 164, 188);
        rect(pixels, pitch, fb->width, fb->height,
             x + (int)window.width + 8, y + (int)window.height + 35,
             7u, 1u, grip_color);
        rect(pixels, pitch, fb->width, fb->height,
             x + (int)window.width + 10, y + (int)window.height + 37,
             5u, 1u, grip_color);
        rect(pixels, pitch, fb->width, fb->height,
             x + (int)window.width + 12, y + (int)window.height + 39,
             3u, 1u, grip_color);
        editek_window_release_snapshot(window.handle);
    }
}

static void draw_power_dialog(struct limine_framebuffer *fb) {
    if (!power_message_visible || !power_message) return;
    volatile uint32_t *p = (volatile uint32_t *)fb->address;
    uint64_t pitch = fb->pitch / 4, w = fb->width, h = fb->height;
    uint64_t dw = w < 380u ? w - 8u : 360u;
    uint64_t dh = h < 116u ? h - 8u : 108u;
    int x = (int)((w - dw) / 2u), y = (int)((h - dh) / 2u);
    uint32_t edge = rgb(fb, 75, 105, 145);
    uint32_t panel = rgb(fb, 20, 32, 52);
    uint32_t white = rgb(fb, 245, 248, 252);
    uint32_t muted = rgb(fb, 165, 185, 210);
    rect(p, pitch, w, h, x, y, dw, dh, edge);
    rect(p, pitch, w, h, x + 2, y + 2, dw - 4, dh - 4, panel);
    draw_text(fb, x + 16, y + 16, "POWER CONTROL", white, 1);
    draw_text(fb, x + 16, y + 42, power_message, white, 1);
    draw_text(fb, x + 16, y + 62, "SAVE OPEN FILES BEFORE CONTINUING", muted, 1);
    draw_text(fb, x + 16, y + (int)dh - 22,
              power_confirm_action ? "ENTER CONFIRM  ESC CANCEL" : "ESC CLOSE", muted, 1);
}

static int desktop_context_menu_open;
static int desktop_context_menu_x;
static int desktop_context_menu_y;

static void draw_desktop_context_menu(struct limine_framebuffer *fb) {
    if (!desktop_context_menu_open) return;
    volatile uint32_t *p = (volatile uint32_t *)fb->address;
    uint64_t pitch = fb->pitch / 4, w = fb->width, h = fb->height;
    const int mw = 184, mh = 132, row_h = 30;
    int x = desktop_context_menu_x, y = desktop_context_menu_y;
    uint32_t edge = rgb(fb, 83, 112, 150);
    uint32_t panel = rgb(fb, 24, 39, 62);
    uint32_t white = rgb(fb, 245, 248, 252);
    uint32_t muted = rgb(fb, 155, 177, 204);
    rect(p, pitch, w, h, x, y, mw, mh, edge);
    rect(p, pitch, w, h, x + 1, y + 1, mw - 2, mh - 2, panel);
    draw_text(fb, x + 12, y + 10, "DESKTOP", muted, 1);
    draw_text(fb, x + 12, y + 34, "Refresh", white, 1);
    draw_text(fb, x + 12, y + 64, "Open Files", white, 1);
    draw_text(fb, x + 12, y + 94, "Settings", white, 1);
    draw_text(fb, x + 12, y + 114, "About", muted, 1);
    (void)row_h;
}

static void redraw(struct limine_framebuffer *fb,int menu_open,int app,int mx,int my) {
    if (installer_boot_mode) {
        volatile uint32_t *pixels = (volatile uint32_t *)fb->address;
        rect(pixels, fb->pitch / 4u, fb->width, fb->height,
             0, 0, fb->width, fb->height, rgb(fb, 10, 22, 43));
        draw_app_window(fb, 5);
        draw_cursor(fb, mx, my);
        return;
    }
    desktop(fb, app);
    uint32_t last_z = 0;
    for (size_t pass = 0; pass < EDI_WM_MAX_WINDOWS; ++pass) {
        const edi_window_t *next = NULL;
        for (size_t i = 0; i < EDI_WM_MAX_WINDOWS; ++i) {
            const edi_window_t *candidate = &desktop_window_manager.windows[i];
            if (!candidate->used || !candidate->visible || candidate->minimized ||
                candidate->z_order <= last_z) continue;
            if (!next || candidate->z_order < next->z_order) next = candidate;
        }
        if (!next) break;
        int window_app = app_for_window(next->id);
        if (window_app) draw_app_window(fb, window_app);
        last_z = next->z_order;
    }
    draw_user_windows(fb);
    (void)app;
    if(menu_open) draw_start_menu(fb);
    draw_desktop_context_menu(fb);
    draw_power_dialog(fb);
    draw_cursor(fb,mx,my);
}
static void desktop(struct limine_framebuffer *fb, int active_app) {
    volatile uint32_t *p = (volatile uint32_t *)fb->address;
    uint64_t pitch = fb->pitch / 4, w = fb->width, h = fb->height;
    uint32_t navy = rgb(fb, 10, 22, 43);
    uint32_t blue = rgb(fb, 35, 126, 235);
    uint32_t light = rgb(fb, 225, 235, 248);
    uint32_t panel = rgb(fb, 24, 39, 62);
    uint32_t panel2 = rgb(fb, 34, 54, 82);
    uint32_t white = rgb(fb, 245, 248, 252);
    uint32_t muted = rgb(fb, 130, 157, 190);

    rect(p,pitch,w,h,0,0,w,h,navy);

    /* Soft geometric wallpaper motif. */
    rect(p,pitch,w,h,(int64_t)(w*2/3),(int64_t)(h/8),w/3,h/2,rgb(fb,13,39,70));
    rect(p,pitch,w,h,(int64_t)(w*3/4),(int64_t)(h/5),w/4,h/3,rgb(fb,17,51,88));
    rect(p,pitch,w,h,(int64_t)(w/2),(int64_t)(h/3),w/3,h/3,rgb(fb,12,31,57));

    draw_text(fb, (int)(w/2)-105, 24, "EDITEK OS", white, 2);
    /* Desktop shortcuts: clickable launch targets. */
    draw_text(fb, 24, 22, "EDITEK OS", white, 2);
    /* Files */
    rect(p,pitch,w,h,24,58,42,42,blue);
    rect(p,pitch,w,h,33,68,24,4,white);
    rect(p,pitch,w,h,33,77,24,4,white);
    rect(p,pitch,w,h,33,86,17,4,white);
    draw_text(fb, 20, 108, "FILES", white, 1);
    /* Settings */
    rect(p,pitch,w,h,24,150,42,42,rgb(fb,24,166,126));
    rect(p,pitch,w,h,33,160,24,5,white);
    rect(p,pitch,w,h,33,170,24,5,white);
    rect(p,pitch,w,h,33,180,24,5,white);
    draw_text(fb, 20, 200, "SETTINGS", white, 1);
    /* About */
    rect(p,pitch,w,h,24,242,42,42,rgb(fb,221,155,55));
    rect(p,pitch,w,h,43,251,5,22,white);
    rect(p,pitch,w,h,43,277,5,5,white);
    draw_text(fb, 20, 292, "ABOUT", white, 1);

    draw_text(fb, 12, (int)h-30, "EDITEK", white, 1);
    /* Bottom taskbar with Start, pinned apps, and system label. */
    uint64_t barh = h < 300 ? 28 : 44;
    int64_t by = (int64_t)(h-barh);
    rect(p,pitch,w,h,0,by,w,barh,rgb(fb,18,29,47));
    rect(p,pitch,w,h,0,by,w,1,rgb(fb,55,78,108));
    rect(p,pitch,w,h,10,by+7,62,barh-14,blue);
    draw_text(fb,19,(int)by+(int)(barh/2)-3,"START",white,1);
    /* Pinned Files, Settings and About shortcuts. */
    rect(p,pitch,w,h,88,by+10,22,22,panel2);
    rect(p,pitch,w,h,93,by+15,12,3,white);
    rect(p,pitch,w,h,93,by+21,12,3,white);
    draw_text(fb,116,(int)by+(int)(barh/2)-3,"FILES",white,1);
    rect(p,pitch,w,h,174,by+10,22,22,rgb(fb,24,166,126));
    rect(p,pitch,w,h,179,by+15,12,3,white);
    rect(p,pitch,w,h,179,by+21,12,3,white);
    draw_text(fb,202,(int)by+(int)(barh/2)-3,"SETTINGS",white,1);
    rect(p,pitch,w,h,278,by+10,22,22,rgb(fb,221,155,55));
    draw_text(fb,306,(int)by+(int)(barh/2)-3,"ABOUT",white,1);
    /* One taskbar entry per open built-in window, including minimized ones. */
    static const char *const task_labels[7] = {"","F","S","A","D","I","T"};
    uint64_t task_start = EDI_TASKBAR_START_X;
    uint64_t task_width = EDI_TASKBAR_TILE_WIDTH;
    uint64_t task_gap = EDI_TASKBAR_GAP;
    size_t task_capacity = edi_taskbar_capacity((uint32_t)w);
    size_t task_index = 0;
    for (int app = 1; app <= 6 && task_index < task_capacity; ++app) {
        uint32_t id = window_for_app(app);
        const edi_window_t *window = edi_wm_get(&desktop_window_manager, id);
        if (!window) continue;
        uint64_t tx = task_start + task_index * (task_width + task_gap);
        uint32_t tile = app == 1 ? blue :
                        app == 2 ? rgb(fb,24,166,126) :
                        app == 3 ? rgb(fb,221,155,55) :
                        app == 4 ? rgb(fb,100,115,145) :
                                   rgb(fb,150,90,175);
        if (window->minimized) tile = panel2;
        if (active_app == app && window->visible && !window->minimized)
            tile = blue;
        rect(p,pitch,w,h,(int64_t)tx,by+8,task_width,barh-16,tile);
        draw_text(fb,(int)tx+12,(int)by+(int)(barh/2)-3,
                  task_labels[app],white,1);
        if (active_app == app && window->visible && !window->minimized)
            rect(p,pitch,w,h,(int64_t)tx+4,by+barh-4,task_width-8,2,white);
        ++task_index;
    }
    draw_text(fb,(int)w-78,(int)by+(int)(barh/2)-3,"EDITEK",muted,1);
}

#ifdef EDITEK_QEMU_STORAGE_TEST
/* Writes only to LBA 100 of the disposable disk attached by the QEMU CI job. */
static int qemu_storage_selftest(block_device_t *device) {
    static uint8_t expected[BLOCKDEV_SECTOR_SIZE] __attribute__((aligned(2)));
    static uint8_t actual[BLOCKDEV_SECTOR_SIZE] __attribute__((aligned(2)));
    for (unsigned i = 0; i < BLOCKDEV_SECTOR_SIZE; ++i)
        expected[i] = (uint8_t)(i * 37u + 11u);
    boot_diag("EDITEK STORAGE TEST: WRITE BEGIN\r\n");
    if (!blockdev_write(device, 100, 1, expected)) {
        boot_diag("EDITEK STORAGE TEST: WRITE FAILED\r\n");
        return 0;
    }
    boot_diag("EDITEK STORAGE TEST: WRITE COMPLETE\r\n");
    if (!blockdev_flush(device)) {
        boot_diag("EDITEK STORAGE TEST: FLUSH FAILED\r\n");
        return 0;
    }
    boot_diag("EDITEK STORAGE TEST: FLUSH COMPLETE\r\n");
    if (!blockdev_read(device, 100, 1, actual)) {
        boot_diag("EDITEK STORAGE TEST: READ FAILED\r\n");
        return 0;
    }
    boot_diag("EDITEK STORAGE TEST: READ COMPLETE\r\n");
    for (unsigned i = 0; i < BLOCKDEV_SECTOR_SIZE; ++i)
        if (actual[i] != expected[i]) return 0;
    return 1;
}

static int qemu_text_equal(const char *a, const char *b) {
    size_t i = 0;
    while (a[i] && b[i] && a[i] == b[i]) ++i;
    return a[i] == b[i];
}

static void qemu_put_le32(uint8_t *p, uint32_t value) {
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16);
    p[3] = (uint8_t)(value >> 24);
}
static void qemu_put_le64(uint8_t *p, uint64_t value) {
    qemu_put_le32(p, (uint32_t)value);
    qemu_put_le32(p + 4, (uint32_t)(value >> 32));
}
static uint32_t qemu_crc32(const uint8_t *data, size_t length) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < length; ++i) {
        crc ^= data[i];
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ (0xEDB88320u & (uint32_t)-(int32_t)(crc & 1u));
    }
    return ~crc;
}

/* CI creates and uses a GPT partition only on its disposable test disk. */
static int qemu_create_gpt_partition(block_device_t *disk) {
    uint8_t entries[BLOCKDEV_SECTOR_SIZE] __attribute__((aligned(2))) = {0};
    uint8_t header[BLOCKDEV_SECTOR_SIZE] __attribute__((aligned(2))) = {0};
    uint8_t mbr[BLOCKDEV_SECTOR_SIZE] __attribute__((aligned(2))) = {0};

    entries[0] = 0x7Fu;       /* non-empty partition type GUID */
    entries[16] = 0x31u;      /* unique partition GUID */
    qemu_put_le64(&entries[32], 2048u);
    qemu_put_le64(&entries[40], 6143u);

    for (size_t i = 0; i < 8; ++i) header[i] = "EFI PART"[i];
    qemu_put_le32(&header[8], 0x00010000u);
    qemu_put_le32(&header[12], 92u);
    qemu_put_le64(&header[24], 1u);
    qemu_put_le64(&header[32], disk->sector_count - 1u);
    qemu_put_le64(&header[40], 34u);
    qemu_put_le64(&header[48], disk->sector_count - 34u);
    header[56] = 0x42u;
    qemu_put_le64(&header[72], 2u);
    qemu_put_le32(&header[80], 4u);
    qemu_put_le32(&header[84], 128u);
    qemu_put_le32(&header[88], qemu_crc32(entries, sizeof(entries)));
    qemu_put_le32(&header[16], qemu_crc32(header, 92u));

    mbr[446u + 4u] = 0xEEu;
    qemu_put_le32(&mbr[446u + 8u], 1u);
    qemu_put_le32(&mbr[446u + 12u],
                  disk->sector_count > 1u ? (uint32_t)(disk->sector_count - 1u) : 0u);
    mbr[510] = 0x55u;
    mbr[511] = 0xAAu;

    if (!blockdev_write(disk, 2u, 1u, entries) ||
        !blockdev_write(disk, 1u, 1u, header) ||
        !blockdev_write(disk, 0u, 1u, mbr) ||
        !blockdev_flush(disk)) return 0;
    return 1;
}

static int qemu_editekfs_persistence_test(block_device_t *disk,
                                           partition_blockdev_t *view) {
    mbr_partition_t partitions[MBR_PRIMARY_PARTITIONS];
    size_t count = partition_scan(disk, partitions, MBR_PRIMARY_PARTITIONS);
    if (!count) {
        if (!qemu_create_gpt_partition(disk)) return 0;
        count = partition_scan(disk, partitions, MBR_PRIMARY_PARTITIONS);
    }
    if (!count || !partition_view_init(view, disk, partitions[0].start_lba,
                                        partitions[0].sector_count)) {
        boot_diag("EDITEK PERSISTENCE TEST: GPT PARTITION FAIL\r\n");
        return 0;
    }

    editekfs_node_t node = {0};
    if (editekfs_mount(&view->device)) {
        if (!editekfs_read_node(7, &node) || node.type != 2u ||
            node.parent != 0 || !qemu_text_equal(node.name, "PERSIST.TXT") ||
            !qemu_text_equal(node.content, "DATA SURVIVES REBOOT")) {
            boot_diag("EDITEK PERSISTENCE TEST: SECOND BOOT FAIL\r\n");
            return 0;
        }
        boot_diag("EDITEK PERSISTENCE TEST: SECOND BOOT PASS\r\n");
        return 1;
    }
    if (!editekfs_install(&view->device)) {
        boot_diag("EDITEK PERSISTENCE TEST: INSTALL FAIL\r\n");
        return 0;
    }
    node = (editekfs_node_t){0};
    node.type = 2u;
    node.parent = 0;
    for (size_t i = 0; i < sizeof("PERSIST.TXT"); ++i) node.name[i] = "PERSIST.TXT"[i];
    for (size_t i = 0; i < sizeof("DATA SURVIVES REBOOT"); ++i)
        node.content[i] = "DATA SURVIVES REBOOT"[i];
    if (!editekfs_write_node(7, &node)) return 0;
    boot_diag("EDITEK PERSISTENCE TEST: FIRST BOOT DATA WRITTEN\r\n");
    return 1;
}
#endif

extern void editek_idt_init(void);
extern void editek_timer_init(void);
extern uint64_t editek_timer_ticks(void);
static volatile uint32_t preempt_test_a;
static volatile uint32_t preempt_test_b;
static volatile uint32_t preempt_test_failed;
static void preempt_test_worker_a(void *argument) {
    (void)argument;
    while (!preempt_test_b) ++preempt_test_a;
}
static void preempt_test_worker_b(void *argument) {
    (void)argument;
    if (!preempt_test_a) preempt_test_failed=1;
    preempt_test_b=1;
}
static int preemptive_scheduler_selftest(void) {
    if (!scheduler_init()) return 0;
    preempt_test_a=preempt_test_b=preempt_test_failed=0;
    if (!scheduler_create(preempt_test_worker_a,0) ||
        !scheduler_create(preempt_test_worker_b,0)) return 0;
    if (!scheduler_start_preemptive()) return 0;
    return preempt_test_a>0 && preempt_test_b==1 && !preempt_test_failed &&
           scheduler_all_done();
}
static editek_thread_manager_t kernel_thread_manager;

#define EDITEK_USER_STACK_TOP 0x00007FFFFFFF0000ULL
#define EDITEK_MAX_EXECUTABLE_SIZE (64u * 1024u * 1024u)

static void user_app_thread_entry(void *argument) {
    editek_app_thread_context_t *context =
        (editek_app_thread_context_t *)argument;
    if (!context) return;
    uint64_t entry = context->entry;
    uint64_t stack_top = context->stack_top;
    kfree(context);
    editek_enter_user_mode(entry, stack_top);
}

static void *app_heap_allocate(void *context, size_t size) {
    (void)context;
    return kmalloc(size);
}
static void app_heap_deallocate(void *context, void *memory) {
    (void)context;
    kfree(memory);
}
static int app_vfs_read(void *context, int node_id, uint64_t offset,
                        void *buffer, size_t length, size_t *bytes_read) {
    (void)context;
    return vfs_read_file_data(node_id,offset,buffer,length,bytes_read);
}
static editek_process_t *app_process_create(void *context,uint32_t parent,
                                             const char *name) {
    (void)context;
    if (!editek_app_data_root_ensure(name)) return 0;
    editek_process_t *process =
        editek_process_create(&kernel_process_manager,parent,name);
    if (!process) return 0;
    (void)editek_package_apply_manifest_capabilities(name, process);
    return process;
}
static int app_elf_load(void *context,editek_process_t *process,
                        const void *image,size_t size,uint64_t stack_top,
                        editek_elf_loaded_image_t *loaded) {
    (void)context;
    return editek_executable_load(process,image,size,stack_top,loaded);
}
static int app_thread_create(void *context,uint32_t process_id,
                             const char *name,void (*entry)(void *),
                             void *argument) {
    (void)context;
    uint64_t interrupt_flags;
    __asm__ volatile("pushfq; popq %0; cli"
                     : "=r"(interrupt_flags) :: "memory");
    editek_thread_t *thread=scheduler_create_thread(
        process_id,name,entry,argument);
    if (interrupt_flags & (1ULL << 9))
        __asm__ volatile("sti" ::: "memory");
    return thread!=0;
}
static int app_process_exit(void *context,editek_process_t *process,
                            int32_t code) {
    (void)context;
    return editek_process_exit(process,code);
}
static int app_process_reap(void *context,uint32_t process_id) {
    (void)context;
    return editek_process_reap(&kernel_process_manager,process_id);
}

static int launch_user_app_from_vfs(int node_id) {
    const vfs_node_t *file=vfs_get(node_id);
    if(!file||file->type!=VFS_FILE||!files_is_executable_node(file)||
       !desktop_process_id) return 0;
    const vfs_node_t *parent = vfs_get(file->parent);
    const vfs_node_t *grandparent = parent ? vfs_get(parent->parent) : 0;
    const char *process_name = file->name;
    if (parent && grandparent && grandparent->type == VFS_DIRECTORY &&
        files_name_equal(grandparent->name, "APPLICATIONS"))
        process_name = parent->name;

    editek_app_launch_ops_t operations={0};
    operations.allocate=app_heap_allocate;
    operations.deallocate=app_heap_deallocate;
    operations.read_file=app_vfs_read;
    operations.create_process=app_process_create;
    operations.load_image=app_elf_load;
    operations.create_thread=app_thread_create;
    operations.exit_process=app_process_exit;
    operations.reap_process=app_process_reap;

    editek_app_launch_config_t config={
        .parent_pid=desktop_process_id,
        .max_image_size=EDITEK_MAX_EXECUTABLE_SIZE,
        .stack_top=EDITEK_USER_STACK_TOP,
        .process_name=process_name,
        .thread_name="user-application",
        .thread_entry=user_app_thread_entry
    };
    uint32_t process_id=0;
    return editek_app_launch(&operations,&config,node_id,file->size,&process_id);
}

static void reap_exited_user_processes(void) {
    uint64_t interrupt_flags;
    __asm__ volatile("pushfq; popq %0; cli"
                     : "=r"(interrupt_flags) :: "memory");
    for (size_t i = 0; i < EDI_PROCESS_MAX; ++i) {
        editek_process_t *process = &kernel_process_manager.processes[i];
        if (process->state == EDI_PROCESS_EXITED &&
            process->pid != desktop_process_id) {
            uint32_t pid = process->pid;
            (void)editek_process_reap(&kernel_process_manager, pid);
        }
    }
    if (interrupt_flags & (1ULL << 9))
        __asm__ volatile("sti" ::: "memory");
}
static volatile uint32_t managed_preempt_test_a;
static volatile uint32_t managed_preempt_test_b;
static volatile uint32_t managed_preempt_test_failed;
static volatile uint32_t managed_preempt_waiter_done;
static volatile uint64_t managed_preempt_tick_target;
static editek_semaphore_t managed_preempt_sem;
static void managed_preempt_worker_a(void *argument) {
    (void)argument;
    while(!managed_preempt_test_b) ++managed_preempt_test_a;
}
static void managed_preempt_worker_b(void *argument) {
    (void)argument;
    if(!managed_preempt_test_a) managed_preempt_test_failed=1;
    managed_preempt_test_b=1;
}
static void managed_preempt_waiter(void *argument) {
    (void)argument;
    if(editek_semaphore_wait(&managed_preempt_sem)) ++managed_preempt_waiter_done;
    else managed_preempt_test_failed=1;
}
static void managed_preempt_producer(void *argument) {
    (void)argument;
    while(editek_timer_ticks()<managed_preempt_tick_target)
        ++managed_preempt_test_a;
    if(!editek_semaphore_post(&managed_preempt_sem))
        managed_preempt_test_failed=1;
}
static int managed_preemptive_scheduler_selftest(void) {
    if(!scheduler_init()) return 0;
    managed_preempt_test_a=managed_preempt_test_b=managed_preempt_test_failed=0;
    editek_process_t *process=editek_process_create(&kernel_process_manager,0,"managed-preempt-test");
    if(!process || !scheduler_bind_thread_manager(&kernel_thread_manager)) return 0;
    if(!scheduler_create_thread(process->pid,"managed-preempt-a",managed_preempt_worker_a,0) ||
       !scheduler_create_thread(process->pid,"managed-preempt-b",managed_preempt_worker_b,0)) return 0;
    if(!scheduler_start_preemptive()) return 0;
    int ok=managed_preempt_test_a>0 && managed_preempt_test_b==1 &&
           !managed_preempt_test_failed && editek_thread_count(&kernel_thread_manager)==0;
    if(!editek_semaphore_init(&managed_preempt_sem,0,1)) ok=0;
    managed_preempt_test_failed=0;
    managed_preempt_test_a=0;
    managed_preempt_waiter_done=0;
    managed_preempt_tick_target=editek_timer_ticks()+3;
    if(!scheduler_create_thread(process->pid,"managed-waiter",managed_preempt_waiter,0) ||
       !scheduler_create_thread(process->pid,"managed-producer",managed_preempt_producer,0))
        ok=0;
    else if(!scheduler_start_preemptive()) ok=0;
    if(managed_preempt_waiter_done!=1 || managed_preempt_test_failed ||
       editek_thread_count(&kernel_thread_manager)!=0) ok=0;
    if(process->state!=EDI_PROCESS_EXITED && !editek_process_exit(process,0)) ok=0;
    if(!editek_process_reap(&kernel_process_manager,process->pid)) ok=0;
    return ok;
}




static uint8_t user_test_elf_image[8192] __attribute__((aligned(4096)));
static uint64_t user_test_elf_entry,user_test_elf_stack;
static volatile uint32_t user_yield_worker_ran;
static void user_mode_test_entry(void *argument){(void)argument;editek_enter_user_mode(user_test_elf_entry,user_test_elf_stack);}
static void user_yield_worker(void *argument) {
    (void)argument;
    ++user_yield_worker_ran;
}
static int build_user_test_elf(editek_process_t *process){
 typedef struct __attribute__((packed)){uint8_t ident[16];uint16_t type,machine;uint32_t version;uint64_t entry,phoff,shoff;uint32_t flags;uint16_t ehsize,phentsize,phnum,shentsize,shnum,shstrndx;} eh_t;
 typedef struct __attribute__((packed)){uint32_t type,flags;uint64_t offset,vaddr,paddr,filesz,memsz,align;} ph_t;
 extern const uint8_t editek_user_test_start[],editek_user_test_end[];
 size_t n=(size_t)(editek_user_test_end-editek_user_test_start);if(!n||n>4096)return 0;
 for(size_t i=0;i<sizeof(user_test_elf_image);i++)user_test_elf_image[i]=0;
 eh_t*e=(eh_t*)user_test_elf_image;e->ident[0]=127;e->ident[1]='E';e->ident[2]='L';e->ident[3]='F';e->ident[4]=2;e->ident[5]=1;e->ident[6]=1;e->type=2;e->machine=62;e->version=1;e->entry=0x400000;e->phoff=sizeof(*e);e->ehsize=sizeof(*e);e->phentsize=sizeof(ph_t);e->phnum=1;
 ph_t*p=(ph_t*)(user_test_elf_image+e->phoff);p->type=1;p->flags=5;p->offset=4096;p->vaddr=0x400000;p->filesz=n;p->memsz=4096;p->align=4096;
 for(size_t i=0;i<n;i++)user_test_elf_image[4096+i]=editek_user_test_start[i];
 editek_elf_loaded_image_t loaded;if(!editek_elf_load(process,user_test_elf_image,4096+n,0x410000,&loaded))return 0;
 user_test_elf_entry=loaded.entry;user_test_elf_stack=loaded.stack_top;return 1;
}
static int user_mode_syscall_selftest(void) {
    if(!scheduler_init()) return 0;
    editek_syscall_test_reset();
    editek_syscall_test_require_window(1);
    user_yield_worker_ran=0;
    editek_process_t *process=editek_process_create(&kernel_process_manager,0,"user-syscall-test");
    if(!process) return 0;
    process->capabilities = EDI_PROCESS_CAP_WINDOW;
    if(!scheduler_bind_thread_manager(&kernel_thread_manager)) return 0;
    if(!build_user_test_elf(process) ||
       !scheduler_create_thread(process->pid,"user-mode-test",user_mode_test_entry,0) ||
       !scheduler_create_thread(process->pid,"yield-worker",user_yield_worker,0))
        return 0;
    if(!scheduler_start_preemptive()) return 0;
    int ok=editek_syscall_test_passed() && user_yield_worker_ran==1 &&
           editek_thread_count(&kernel_thread_manager)==0;
    if(process->state!=EDI_PROCESS_EXITED && !editek_process_exit(process,0)) ok=0;
    if(!editek_process_reap(&kernel_process_manager,process->pid)) ok=0;
    return ok;
}

static volatile uint32_t scheduler_test_a;
static volatile uint32_t scheduler_test_b;

static void scheduler_test_worker_a(void *argument) {
    (void)argument;
    for (unsigned i = 0; i < 5; ++i) {
        ++scheduler_test_a;
        scheduler_yield();
    }
}

static void scheduler_test_worker_b(void *argument) {
    (void)argument;
    for (unsigned i = 0; i < 5; ++i) {
        ++scheduler_test_b;
        scheduler_yield();
    }
}

static int scheduler_selftest(void) {
    scheduler_test_a = 0;
    scheduler_test_b = 0;
    if (!scheduler_init() ||
        !scheduler_create(scheduler_test_worker_a, 0) ||
        !scheduler_create(scheduler_test_worker_b, 0))
        return 0;
    unsigned guard = 0;
    while (!scheduler_all_done() && guard++ < 1000)
        scheduler_yield();
    scheduler_yield();
    return scheduler_all_done() &&
           scheduler_test_a == 5 && scheduler_test_b == 5 &&
           scheduler_task_count() == 2;
}



static vmm_space_t kernel_address_space;
static editek_as_manager_t kernel_address_spaces;
static editek_thread_manager_t kernel_thread_manager;

/* The address-space manager uses this only when a process address space is
   explicitly activated. The kernel root remains active during boot. */
static int kernel_activate_address_space(void *context, uint64_t root_physical) {
    (void)context;
    if (!root_physical || (root_physical & 4095u) ||
        (root_physical & ~0x000ffffffffff000ULL)) return 0;
    __asm__ volatile ("mov %0, %%cr3" :: "r"(root_physical) : "memory");
    return 1;
}

static volatile uint32_t managed_thread_test_a, managed_thread_test_b;
static uint32_t managed_thread_test_a_tid;
static volatile uint32_t managed_thread_test_order;
static void managed_thread_worker_a(void *argument) {
    (void)argument;
    ++managed_thread_test_a;
    managed_thread_test_order=1;
    if(!scheduler_block_current()) managed_thread_test_order=99;
    if(managed_thread_test_order==2) ++managed_thread_test_a;
}
static void managed_thread_worker_b(void *argument) {
    (void)argument;
    ++managed_thread_test_b;
    if(managed_thread_test_order!=1 || !scheduler_wake_thread(managed_thread_test_a_tid))
        managed_thread_test_order=99;
    else managed_thread_test_order=2;
}
static int managed_thread_selftest(void) {
    if(!scheduler_init()) return 0;
    managed_thread_test_a=0; managed_thread_test_b=0;
    managed_thread_test_order=0;
    editek_process_t *p=editek_process_create(&kernel_process_manager,0,"thread-test");
    if(!p || !scheduler_bind_thread_manager(&kernel_thread_manager)) return 0;
    editek_thread_t *a=scheduler_create_thread(p->pid,"managed-a",managed_thread_worker_a,0);
    if(!a) return 0;
    managed_thread_test_a_tid=a->tid;
    if(!scheduler_create_thread(p->pid,"managed-b",managed_thread_worker_b,0)) return 0;
    unsigned guard=0;
    while(!scheduler_all_done() && guard++<1000) scheduler_yield();
    scheduler_yield(); /* reap the final thread after returning to the bootstrap stack */
    if(!scheduler_all_done() || managed_thread_test_a!=2 ||
       managed_thread_test_b!=1 || editek_thread_count(&kernel_thread_manager)!=0)
        return 0;
    if(p->state!=EDI_PROCESS_EXITED && !editek_process_exit(p,0)) return 0;
    return editek_process_reap(&kernel_process_manager,p->pid);
}


static editek_semaphore_t managed_sync_sem;
static editek_ipc_queue_t managed_sync_queue;
static volatile uint32_t managed_sync_result_a, managed_sync_result_b;
static const char managed_sync_payload[] = "EDITEK IPC WAKE TEST";

static void managed_sync_sem_waiter(void *argument) {
    (void)argument;
    if (editek_semaphore_wait(&managed_sync_sem)) ++managed_sync_result_a;
    else managed_sync_result_a = 99;
}
static void managed_sync_sem_poster(void *argument) {
    (void)argument;
    if (editek_semaphore_post(&managed_sync_sem)) ++managed_sync_result_b;
    else managed_sync_result_b = 99;
}
static void managed_sync_ipc_receiver(void *argument) {
    (void)argument;
    editek_ipc_message_t message;
    if (!editek_ipc_receive_wait(&managed_sync_queue, &message) ||
        message.sender != 71 || message.length != sizeof(managed_sync_payload)) {
        managed_sync_result_a = 99;
        return;
    }
    for (size_t i=0; i<sizeof(managed_sync_payload); ++i)
        if (message.bytes[i] != (uint8_t)managed_sync_payload[i]) {
            managed_sync_result_a = 99;
            return;
        }
    ++managed_sync_result_a;
}
static void managed_sync_ipc_sender(void *argument) {
    (void)argument;
    if (editek_ipc_send_wait(&managed_sync_queue, 71, managed_sync_payload,
                             sizeof(managed_sync_payload))) ++managed_sync_result_b;
    else managed_sync_result_b = 99;
}
static void managed_sync_full_sender(void *argument) {
    (void)argument;
    if (editek_ipc_send_wait(&managed_sync_queue, 72, managed_sync_payload,
                             sizeof(managed_sync_payload))) ++managed_sync_result_a;
    else managed_sync_result_a = 99;
}
static void managed_sync_one_receiver(void *argument) {
    (void)argument;
    editek_ipc_message_t message;
    if (editek_ipc_receive_wait(&managed_sync_queue, &message) &&
        message.sender == 1) ++managed_sync_result_b;
    else managed_sync_result_b = 99;
}
static void managed_sync_close_receiver(void *argument) {
    (void)argument;
    editek_ipc_message_t message;
    if (!editek_ipc_receive_wait(&managed_sync_queue, &message))
        ++managed_sync_result_a;
    else managed_sync_result_a = 99;
}
static void managed_sync_close_sender(void *argument) {
    (void)argument;
    if (!editek_ipc_send_wait(&managed_sync_queue, 73, managed_sync_payload,
                              sizeof(managed_sync_payload)))
        ++managed_sync_result_a;
    else managed_sync_result_a = 99;
}
static void managed_sync_closer(void *argument) {
    (void)argument;
    if (editek_ipc_close(&managed_sync_queue)) ++managed_sync_result_b;
    else managed_sync_result_b = 99;
}
static int managed_sync_run_pair(const char *name,
                                 editek_task_entry_t first,
                                 editek_task_entry_t second) {
    if (!scheduler_init()) return 0;
    editek_process_t *process=editek_process_create(&kernel_process_manager,0,name);
    if (!process || !scheduler_bind_thread_manager(&kernel_thread_manager)) return 0;
    if (!scheduler_create_thread(process->pid,"sync-first",first,0) ||
        !scheduler_create_thread(process->pid,"sync-second",second,0)) return 0;
    unsigned guard=0;
    while (!scheduler_all_done() && guard++<2000) scheduler_yield();
    scheduler_yield();
    int ok=scheduler_all_done() && editek_thread_count(&kernel_thread_manager)==0;
    if (process->state!=EDI_PROCESS_EXITED && !editek_process_exit(process,0)) ok=0;
    if (!editek_process_reap(&kernel_process_manager,process->pid)) ok=0;
    return ok;
}
static int managed_sync_selftest(void) {
    managed_sync_result_a=managed_sync_result_b=0;
    if (!editek_semaphore_init(&managed_sync_sem,0,1) ||
        !managed_sync_run_pair("sem-block-wake",managed_sync_sem_waiter,
                               managed_sync_sem_poster) ||
        managed_sync_result_a!=1 || managed_sync_result_b!=1) return 0;

    managed_sync_result_a=managed_sync_result_b=0;
    if (!editek_ipc_queue_init(&managed_sync_queue) ||
        !managed_sync_run_pair("ipc-recv-wake",managed_sync_ipc_receiver,
                               managed_sync_ipc_sender) ||
        managed_sync_result_a!=1 || managed_sync_result_b!=1) return 0;

    managed_sync_result_a=managed_sync_result_b=0;
    if (!editek_ipc_queue_init(&managed_sync_queue)) return 0;
    for (uint32_t i=0;i<EDI_IPC_CAPACITY;i++)
        if (!editek_ipc_send(&managed_sync_queue,i+1,managed_sync_payload,
                             sizeof(managed_sync_payload))) return 0;
    if (!managed_sync_run_pair("ipc-send-wake",managed_sync_full_sender,
                               managed_sync_one_receiver) ||
        managed_sync_result_a!=1 || managed_sync_result_b!=1) return 0;

    managed_sync_result_a=managed_sync_result_b=0;
    if (!editek_ipc_queue_init(&managed_sync_queue) ||
        !managed_sync_run_pair("ipc-close-recv",managed_sync_close_receiver,
                               managed_sync_closer) ||
        managed_sync_result_a!=1 || managed_sync_result_b!=1) return 0;

    managed_sync_result_a=managed_sync_result_b=0;
    if (!editek_ipc_queue_init(&managed_sync_queue)) return 0;
    for (uint32_t i=0;i<EDI_IPC_CAPACITY;i++)
        if (!editek_ipc_send(&managed_sync_queue,i+1,managed_sync_payload,
                             sizeof(managed_sync_payload))) return 0;
    if (!managed_sync_run_pair("ipc-close-send",managed_sync_close_sender,
                               managed_sync_closer) ||
        managed_sync_result_a!=1 || managed_sync_result_b!=1) return 0;
    return 1;
}

static uint64_t kernel_vmm_alloc(void *context) { (void)context; return pmm_alloc_page(); }
static void kernel_vmm_free(void *context, uint64_t physical) { (void)context; (void)pmm_free_page(physical); }
static void *kernel_vmm_phys_to_virt(void *context, uint64_t physical) { (void)context; return pmm_phys_to_virt(physical); }
static void kernel_vmm_invalidate(void *context, uint64_t address) {
    (void)context;
    __asm__ volatile ("invlpg (%0)" :: "r"((void *)(uintptr_t)address) : "memory");
}
static int kernel_vmm_init(void) {
    uint64_t cr3;
    __asm__ volatile ("mov %%cr3, %0" : "=r"(cr3));
    cr3 &= 0x000ffffffffff000ULL;
    return vmm_space_init(&kernel_address_space, cr3, 0,
                          kernel_vmm_alloc, kernel_vmm_free,
                          kernel_vmm_phys_to_virt, kernel_vmm_invalidate);
}

static void desktop_task(void *argument) {
    struct limine_framebuffer *fb = (struct limine_framebuffer *)argument;
    boot_diag("EDITEK BOOT: RAM FILESYSTEM READY\r\n");
    uint32_t taskbar_height = fb->height < 300 ? 28u : 44u;
    uint32_t usable_height = fb->height > taskbar_height
        ? (uint32_t)fb->height - taskbar_height : (uint32_t)fb->height;
    edi_wm_init(&desktop_window_manager, (uint32_t)fb->width,
                usable_height);
    for (size_t i = 0; i < 7; ++i) app_window_ids[i] = 0;
    int mouse_x=(int)(fb->width/2), mouse_y=(int)(fb->height/2);
    int menu_open=0, active_app=0, mouse_available=mouse_init(), packet_index=0;
    diagnostics_mouse_available = mouse_available;
    kernel_installer_modules_init();
    installer_boot_mode = kernel_storage_setup_requested();
    if (installer_boot_mode) {
        if (kernel_installer_modules_ready())
            boot_diag("EDITEK INSTALLER: UEFI BOOT FILES AVAILABLE\r\n");
        else
            boot_diag("EDITEK INSTALLER: REQUIRED BOOT FILES UNAVAILABLE\r\n");
        open_app_window(fb,5);
        active_app=5;
    }
    keyboard_irq_active = keyboard_irq_enable();
    boot_diag(keyboard_irq_active
        ? "EDITEK IOAPIC: ISA IRQ1 KEYBOARD ROUTED TO VECTOR 0x41\r\n"
        : "EDITEK IOAPIC: KEYBOARD IRQ ROUTING UNAVAILABLE - POLLING FALLBACK\r\n");
    mouse_irq_active = mouse_available && mouse_irq_enable();
    boot_diag(mouse_irq_active
        ? "EDITEK IOAPIC: ISA IRQ12 MOUSE ROUTED TO VECTOR 0x4C\r\n"
        : "EDITEK IOAPIC: MOUSE IRQ ROUTING UNAVAILABLE - POLLING FALLBACK\r\n");
    uint64_t keyboard_irq_reported = 0, mouse_irq_reported = 0;
    int mouse_packet_reported = 0;
    int window_dragging=0, drag_offset_x=0, drag_offset_y=0;
    uint8_t packet[3]={0,0,0}, previous_buttons=0;
    redraw(fb,menu_open,active_app,mouse_x,mouse_y);
    boot_diag("EDITEK_KERNEL_READY\r\n");
    for (;;) {
        if (keyboard_irq_active && !keyboard_irq_reported &&
            editek_keyboard_irq_count_read()) {
            keyboard_irq_reported = 1;
            boot_diag("EDITEK IOAPIC: KEYBOARD INTERRUPT DELIVERED\r\n");
        }
        if (mouse_irq_active && !mouse_irq_reported &&
            editek_mouse_irq_count_read()) {
            mouse_irq_reported = 1;
            boot_diag("EDITEK IOAPIC: MOUSE INTERRUPT DELIVERED\r\n");
        }
        uint8_t byte;
        if(mouse_available && mouse_read(&byte)) {
            if(packet_index==0 && !(byte&0x08u)) continue;
            packet[packet_index++]=byte;
            if(packet_index==3) {
                packet_index=0;
                if(!(packet[0]&0xC0u)) {
                    if (!mouse_packet_reported) {
                        mouse_packet_reported = 1;
                        boot_diag(mouse_irq_active
                            ? "EDITEK INPUT: PS/2 MOUSE PACKET RECEIVED VIA IRQ\r\n"
                            : "EDITEK INPUT: PS/2 MOUSE PACKET RECEIVED VIA POLLING\r\n");
                    }
                    int dx=(int)(int8_t)packet[1], dy=(int)(int8_t)packet[2];
                    mouse_x+=dx; mouse_y-=dy;
                    if(mouse_x<0) mouse_x=0;
                    if(mouse_y<0) mouse_y=0;
                    if(mouse_x>=(int)fb->width) mouse_x=(int)fb->width-1;
                    if(mouse_y>=(int)fb->height) mouse_y=(int)fb->height-1;
                    uint8_t buttons=packet[0]&7u;
                    if (window_dragging && (buttons&1u) && active_app) {
                        uint32_t id = window_for_app(active_app);
                        const edi_window_t *window = edi_wm_get(&desktop_window_manager, id);
                        if (window) {
                            if (window_dragging == 1) {
                                int nx = mouse_x - drag_offset_x;
                                int ny = mouse_y - drag_offset_y;
                                if (nx < 0) nx = 0;
                                if (ny < 0) ny = 0;
                                (void)edi_wm_move(&desktop_window_manager, id,
                                                  (uint32_t)nx, (uint32_t)ny);
                            } else {
                                int nw = mouse_x - (int)window->x;
                                int nh = mouse_y - (int)window->y;
                                if (nw < 1) nw = 1;
                                if (nh < 1) nh = 1;
                                (void)edi_wm_resize(&desktop_window_manager, id,
                                                    (uint32_t)nw, (uint32_t)nh);
                            }
                        }
                    }
                    if (!(buttons&1u)) window_dragging=0;
                    if ((buttons & 2u) && !(previous_buttons & 2u)) {
                        int over_user_window = editek_window_focus_at(mouse_x, mouse_y);
                        int32_t over_builtin_window = edi_wm_hit_test(
                            &desktop_window_manager, (uint32_t)mouse_x,
                            (uint32_t)mouse_y);
                        if (!menu_open && !over_user_window &&
                            over_builtin_window < 0) {
                            const int mw = 184, mh = 132;
                            desktop_context_menu_x = mouse_x;
                            desktop_context_menu_y = mouse_y;
                            if (desktop_context_menu_x + mw > (int)fb->width)
                                desktop_context_menu_x = (int)fb->width - mw;
                            if (desktop_context_menu_y + mh > (int)fb->height)
                                desktop_context_menu_y = (int)fb->height - mh;
                            if (desktop_context_menu_x < 0) desktop_context_menu_x = 0;
                            if (desktop_context_menu_y < 0) desktop_context_menu_y = 0;
                            desktop_context_menu_open = 1;
                        } else {
                            desktop_context_menu_open = 0;
                        }
                    }
                    if ((buttons & 1u) && !(previous_buttons & 1u) &&
                        desktop_context_menu_open) {
                        int rx = mouse_x - desktop_context_menu_x;
                        int ry = mouse_y - desktop_context_menu_y;
                        desktop_context_menu_open = 0;
                        if (rx >= 0 && rx < 184 && ry >= 28 && ry < 58) {
                            /* Refresh redraws the desktop without changing files. */
                        } else if (rx >= 0 && rx < 184 && ry >= 58 && ry < 88) {
                            (void)open_app_window(fb, 1);
                            active_app = 1;
                            menu_open = 0;
                        } else if (rx >= 0 && rx < 184 && ry >= 88 && ry < 112) {
                            (void)open_app_window(fb, 2);
                            active_app = 2;
                            menu_open = 0;
                        } else if (rx >= 0 && rx < 184 && ry >= 112 && ry < 132) {
                            (void)open_app_window(fb, 3);
                            active_app = 3;
                            menu_open = 0;
                        }
                    } else if ((buttons & 1u) && !(previous_buttons & 1u)) {
                        desktop_context_menu_open = 0;
                        int user_window_hit = menu_open ? 0 :
                            editek_window_focus_at(mouse_x, mouse_y);
                        if (user_window_hit) {
                            active_app = 0;
                            window_dragging = 0;
                        }
                        int32_t hit_id = (menu_open || user_window_hit) ? -1 :
                            edi_wm_hit_test(&desktop_window_manager,
                                            (uint32_t)mouse_x,
                                            (uint32_t)mouse_y);
                        if (hit_id >= 0) {
                            int hit_app = app_for_window((uint32_t)hit_id);
                            if (hit_app) {
                                active_app = hit_app;
                                (void)edi_wm_focus(&desktop_window_manager,
                                                   (uint32_t)hit_id);
                            }
                        }
                        if(active_app && hit_id >= 0) {
                            const edi_window_t *active_window =
                                edi_wm_get(&desktop_window_manager,
                                           window_for_app(active_app));
                            int ww=active_window ? (int)active_window->width : 0;
                            int wh=active_window ? (int)active_window->height : 0;
                            int wx=active_window ? (int)active_window->x : 0;
                            int wy=active_window ? (int)active_window->y : 0;
                            if(mouse_x>=wx+ww-34 && mouse_x<=wx+ww-10 &&
                               mouse_y>=wy+5 && mouse_y<=wy+30) { close_app_window(active_app);
                                active_app=focus_topmost_app_window();
                                window_dragging=0; }
                            else if(mouse_x>=wx+ww-88 && mouse_x<=wx+ww-64 &&
                                    mouse_y>=wy+5 && mouse_y<=wy+30) {
                                if (active_window && active_window->maximized)
                                    (void)edi_wm_restore(&desktop_window_manager,
                                                         window_for_app(active_app));
                                else
                                    (void)edi_wm_maximize(&desktop_window_manager,
                                                          window_for_app(active_app));
                                window_dragging=0;
                            }
                            else if(mouse_x>=wx+ww-60 && mouse_x<=wx+ww-36 &&
                                    mouse_y>=wy+5 && mouse_y<=wy+30) {
                                (void)edi_wm_minimize(&desktop_window_manager,
                                                      window_for_app(active_app));
                                active_app=focus_topmost_app_window();
                                window_dragging=0;
                            }
                            else if(mouse_x>=wx+ww-18 && mouse_x<=wx+ww-2 &&
                                    mouse_y>=wy+wh-18 && mouse_y<=wy+wh-2) {
                                window_dragging=2;
                            }
                            else if(mouse_x>=wx+4 && mouse_x<wx+ww-34 &&
                                    mouse_y>=wy+2 && mouse_y<=wy+34) {
                                window_dragging=1;
                                drag_offset_x=mouse_x-wx;
                                drag_offset_y=mouse_y-wy;
                            }
                            else if(active_app==1 && files_preview<0 &&
                                    mouse_x>=wx+18 && mouse_x<wx+(int)ww-18 &&
                                    mouse_y>=wy+105 && mouse_y<wy+255) {
                                int row=(mouse_y-(wy+108))/30;
                                size_t count=vfs_child_count(files_directory);
                                if(row>=0 && (size_t)row<count && row<5) {
                                    files_selected=files_scroll+row;
                                    files_open_selected();
                                }
                            } else if(active_app==1 && files_preview>=0 &&
                                      mouse_x>=wx+18 && mouse_x<wx+(int)ww-18 &&
                                      mouse_y>=wy+75 && mouse_y<wy+140) {
                                files_preview=-1;
                            } else if(active_app==6 &&
                                      mouse_x>=wx+18 && mouse_x<wx+(int)ww-18 &&
                                      mouse_y>=wy+94 && mouse_y<wy+154) {
                                int row=(mouse_y-(wy+96))/14;
                                int index=task_scroll_offset+row;
                                size_t count=task_process_count();
                                if(row>=0 && row<4 && index>=0 &&
                                   (size_t)index<count) {
                                    task_selected=index;
                                    task_exit_confirm=0;
                                    task_status="UP/DOWN SELECT  E REQUEST EXIT";
                                }
                            }
                        } else if(user_window_hit) {
                            /* The focused user window receives pointer events. */
                        } else if(menu_open) {
                            uint64_t mh=fb->height<390?fb->height-70:340;
                            int my0=(int)fb->height-(int)mh-52;
                            if(mouse_x>=8 && mouse_x<=348) {
                                if(mouse_y>=my0+82 && mouse_y<=my0+116) { open_app_window(fb,1); active_app=1; }
                                else if(mouse_y>=my0+120 && mouse_y<=my0+154) { open_app_window(fb,2); active_app=2; }
                                else if(mouse_y>=my0+158 && mouse_y<=my0+192) { open_app_window(fb,3); active_app=3; }
                                else if(mouse_y>=my0+194 && mouse_y<=my0+226) { open_app_window(fb,5); active_app=5; }
                                else if(mouse_y>=my0+228 && mouse_y<=my0+258) { open_app_window(fb,4); active_app=4; }
                                else if(mh>=310u && mouse_y>=my0+264 && mouse_y<=my0+296) { open_app_window(fb,6); active_app=6; }
                                if(active_app) menu_open=0;
                            }
                        } else {
                            active_app = 0;
                            uint64_t barh=fb->height<300?28:44;
                            if(mouse_y >= (int)fb->height-(int)barh) {
                                if(mouse_x>=8 && mouse_x<=76) menu_open=1;
                                else if(mouse_x>=86 && mouse_x<=164) { open_app_window(fb,1); active_app=1; }
                                else if(mouse_x>=170 && mouse_x<=270) { open_app_window(fb,2); active_app=2; }
                                else if(mouse_x>=274 && mouse_x<=370) { open_app_window(fb,3); active_app=3; }
                                else if(mouse_x >= (int)EDI_TASKBAR_START_X) {
                                    int task_app = edi_taskbar_app_at(
                                        &desktop_window_manager, app_window_ids,
                                        (uint32_t)fb->width, (uint32_t)mouse_x);
                                    if (task_app && open_app_window(fb, task_app))
                                        active_app = task_app;
                                }
                            } else if(mouse_x>=12 && mouse_x<=112) {
                                if(mouse_y>=48 && mouse_y<=126) { open_app_window(fb,1); active_app=1; }
                                else if(mouse_y>=140 && mouse_y<=218) { open_app_window(fb,2); active_app=2; }
                                else if(mouse_y>=232 && mouse_y<=310) { open_app_window(fb,3); active_app=3; }
                            }
                        }
                    }
                    editek_window_post_mouse_event(mouse_x, mouse_y,
                        buttons, buttons != previous_buttons);
                    previous_buttons=buttons;
                    redraw(fb,menu_open,active_app,mouse_x,mouse_y);
                }
            }
        }
        static int keyboard_extended_prefix;
        static uint32_t keyboard_modifier_keys;
        static uint32_t keyboard_caps_lock;
        static int keyboard_caps_lock_down;
        int task_manager_shortcut = 0;
        int key=keyboard_read();
        int power_execute_request = 0;
        if (key == 0xE0) {
            keyboard_extended_prefix = 1;
            key = -1;
        } else if (key >= 0) {
            int extended = keyboard_extended_prefix;
            keyboard_extended_prefix = 0;
            int released = (key & 0x80) != 0;
            uint32_t key_code = (uint32_t)(key & 0x7F) |
                                (extended ? 0x100u : 0u);
            uint32_t base_code = key_code & 0xFFu;
            uint32_t modifier_key = 0;
            if (!extended && base_code == 0x2Au) modifier_key = 1u;
            else if (!extended && base_code == 0x36u) modifier_key = 2u;
            else if (base_code == 0x1Du) modifier_key = extended ? 8u : 4u;
            else if (base_code == 0x38u) modifier_key = extended ? 32u : 16u;
            if (modifier_key) {
                if (released) keyboard_modifier_keys &= ~modifier_key;
                else keyboard_modifier_keys |= modifier_key;
            }
            if (!released && !extended && base_code == 0x42u) {
                power_confirm_action = 1;
                power_message = "CONFIRM SHUTDOWN?";
                power_message_visible = 1;
                menu_open = 0;
                key = -1;
            } else if (!released && !extended && base_code == 0x43u) {
                power_confirm_action = 2;
                power_message = "CONFIRM RESTART?";
                power_message_visible = 1;
                menu_open = 0;
                key = -1;
            }
            if (!extended && base_code == 0x3Au) {
                if (released) keyboard_caps_lock_down = 0;
                else if (!keyboard_caps_lock_down) {
                    keyboard_caps_lock ^= 1u;
                    keyboard_caps_lock_down = 1;
                }
            }

            uint32_t modifiers = 0;
            if (keyboard_modifier_keys & (1u | 2u))
                modifiers |= EDITEK_KEY_MOD_SHIFT;
            if (keyboard_modifier_keys & (4u | 8u))
                modifiers |= EDITEK_KEY_MOD_CTRL;
            if (keyboard_modifier_keys & (16u | 32u))
                modifiers |= EDITEK_KEY_MOD_ALT;
            if (keyboard_caps_lock)
                modifiers |= EDITEK_KEY_MOD_CAPS_LOCK;
            if (!released && !extended && base_code == 0x01u &&
                (modifiers & (EDITEK_KEY_MOD_CTRL | EDITEK_KEY_MOD_SHIFT)) ==
                (EDITEK_KEY_MOD_CTRL | EDITEK_KEY_MOD_SHIFT))
                task_manager_shortcut = 1;

            if (power_confirm_action) {
                if (!released && !extended && base_code == 0x1Cu) {
                    power_execute_request = 1;
                    key = -1;
                } else if (!released && !extended && base_code == 0x01u) {
                    power_confirm_action = 0;
                    power_message = "POWER ACTION CANCELLED";
                    power_message_visible = 1;
                    key = -1;
                } else {
                    key = -1;
                }
            } else if (power_message_visible && !released && !extended) {
                power_message_visible = 0;
                power_message = NULL;
                key = -1;
            }

            if (power_execute_request) {
                int requested_action = power_confirm_action;
                power_confirm_action = 0;
                __asm__ volatile ("cli" ::: "memory");
                if (!editek_power_flush_devices(storage_devices, storage_count)) {
                    __asm__ volatile ("sti" ::: "memory");
                    power_message = "DISK FLUSH FAILED - ACTION BLOCKED";
                    power_message_visible = 1;
                } else if (requested_action == 1) {
                    edi_acpi_io_t acpi_io = {
                        .context = 0,
                        .read16 = acpi_port_read16,
                        .write16 = acpi_port_write16,
                        .write8 = acpi_port_write8,
                        .relax = acpi_port_relax
                    };
                    if (edi_acpi_request_soft_off(&acpi_power_info, &acpi_io,
                                                  100000u)) {
                        /* Give firmware a bounded opportunity to complete S5. */
                        for (unsigned wait = 0; wait < 1000000u; ++wait)
                            __asm__ volatile ("pause");
                        power_message = "ACPI POWER-OFF REQUESTED - USE POWER BUTTON IF STILL ON";
                    } else {
                        power_message = "ACPI POWER-OFF UNAVAILABLE - USE POWER BUTTON";
                    }
                    power_message_visible = 1;
                    redraw(fb, menu_open, active_app, mouse_x, mouse_y);
                    halt_forever();
                } else {
                    if (wait_input_clear()) {
                        outb(0x64, 0xFE);
                        for (unsigned wait = 0; wait < 1000000u; ++wait)
                            __asm__ volatile ("pause");
                    }
                    __asm__ volatile ("sti" ::: "memory");
                    power_message = "RESET UNAVAILABLE - SAFE TO POWER OFF";
                    power_message_visible = 1;
                }
                redraw(fb, menu_open, active_app, mouse_x, mouse_y);
            }

            if (power_confirm_action || power_message_visible) {
                key = -1;
            } else if (task_manager_shortcut) {
                key = -1;
            } else {
                int routed = editek_window_post_key_event(key_code, released,
                                                           modifiers);
                if (routed || released || extended || modifier_key ||
                    (!extended && base_code == 0x3Au))
                    key = -1;
                /* The installer consumes the conventional navigation
                   scan codes, while real arrow keys arrive with an E0 prefix.
                   Preserve those key-down events for installer disk/partition
                   selection instead of dropping them as generic extended keys. */
                if (active_app == 5 && extended && !released &&
                    (base_code == 0x48u || base_code == 0x50u))
                    key = (int)base_code;
            }
        }
        if (task_manager_shortcut) {
            (void)open_app_window(fb,6);
            active_app = 6;
            menu_open = 0;
            key = -1;
        }
        if (active_app==6) {
            if (key==0x48) task_move_selection(-1);
            if (key==0x50) task_move_selection(1);
            if (key==0x12) {
                if (!task_process_count()) task_status="NO APPLICATION SELECTED";
                else if (task_exit_confirm)
                    task_status="PRESS ENTER TO CONFIRM EXIT";
                else {
                    task_exit_confirm=1;
                    task_status="ENTER CONFIRM EXIT  ESC CANCEL";
                }
            }
            if (key==0x1C && task_exit_confirm) {
                task_request_exit_selected();
                task_exit_confirm=0;
            }
        }
        if (key==0x0F && !files_mode && !menu_open) {
            int next_app = focus_next_app_window(active_app);
            if (next_app) active_app = next_app;
        }
        if (key==0x39 && !active_app) {
            menu_open=!menu_open;
            if (menu_open) (void)editek_window_focus_at(-1, -1);
        }
        if (key==0x01) {
            if (active_app==1 && files_fat_delete_pending) {
                files_fat_delete_pending = 0;
                files_preview = -1;
                files_status = "FAT32 DELETE CANCELLED";
            } else if (active_app==1 && files_uninstall_pending) {
                files_uninstall_pending = 0;
                files_uninstall_app_id[0] = 0;
                files_status = "UNINSTALL CANCELLED";
            } else if (active_app==1 && files_delete_pending_node >= 0) {
                files_delete_pending_node = -1;
                files_status = "DELETE CANCELLED";
            } else if (active_app==1 && files_mode) files_finish_input(0);
            else if (active_app==5 &&
                     installer_migration_mode!=EDI_INSTALLER_FLOW_NORMAL) {
                edi_installer_flow_cancel(
                    &desktop_app_state[5].installer.flow);
                installer_status="MIGRATION CANCELLED";
            } else if (active_app==5 && installer_confirm) {
                installer_confirm=0;
                installer_status="INSTALLATION CANCELLED";
            } else if (active_app==6 && task_exit_confirm) {
                task_exit_confirm=0;
                task_status="EXIT REQUEST CANCELLED";
            } else if(menu_open) menu_open=0;
            else if(active_app) {
                if (active_app==6) {
                    task_exit_confirm=0;
                    task_status="UP/DOWN SELECT  E REQUEST EXIT";
                }
                close_app_window(active_app);
                active_app=focus_topmost_app_window();
            }
        }
        if (active_app==5 && storage_count) {
            if (installer_migration_mode != EDI_INSTALLER_FLOW_NORMAL) {
                if (key==0x48 && !installer_confirm &&
                    installer_migration_mode!=EDI_INSTALLER_FLOW_CONFIRM)
                    edi_installer_flow_move(&desktop_app_state[5].installer.flow,
                                            storage_partition_count,-1);
                if (key==0x50 && !installer_confirm &&
                    installer_migration_mode!=EDI_INSTALLER_FLOW_CONFIRM)
                    edi_installer_flow_move(&desktop_app_state[5].installer.flow,
                                            storage_partition_count,1);
                if (key==0x32 && !installer_confirm &&
                    installer_migration_mode==EDI_INSTALLER_FLOW_NORMAL) {
                    edi_installer_flow_begin(&desktop_app_state[5].installer.flow);
                    installer_status="SELECT A LEGACY V1 SOURCE";
                }
                if (key==0x1C) {
                    if (installer_migration_mode==EDI_INSTALLER_FLOW_SOURCE) {
                        int is_v1=installer_selected>=0 &&
                            (size_t)installer_selected<storage_partition_count &&
                            editekfs_is_v1(&storage_partitions[installer_selected].device);
                        if(edi_installer_flow_select_source(&desktop_app_state[5].installer.flow,
                            storage_partition_count,is_v1))
                            installer_status="SELECT A DIFFERENT V2 DESTINATION";
                        else installer_status="SELECTED PARTITION IS NOT A V1 VOLUME";
                    } else if(installer_migration_mode==EDI_INSTALLER_FLOW_DESTINATION) {
                        if(edi_installer_flow_select_destination(&desktop_app_state[5].installer.flow,
                            storage_partition_count))
                            installer_status="CONFIRM DESTINATION FORMATTING";
                        else installer_status="DESTINATION MUST BE DIFFERENT";
                    } else if(installer_migration_mode==EDI_INSTALLER_FLOW_CONFIRM) {
                        if(!edi_installer_flow_can_confirm(&desktop_app_state[5].installer.flow,
                            storage_partition_count)) {
                            installer_status="INVALID MIGRATION SELECTION";
                        } else {
                            installer_status="MIGRATING LEGACY V1 VOLUME";
                            if(editekfs_migrate_v1(
                                &storage_partitions[installer_migration_source].device,
                                &storage_partitions[installer_migration_destination].device)) {
                                vfs_init();
                                if(vfs_attach_storage(&storage_partitions[installer_migration_destination].device)) {
                                    disk_vfs_ready=1; files_directory=0; files_selected=0;
                                    files_preview=-1; files_status="V1 DATA MIGRATED - V2 STORAGE READY";
                                    installer_status="MIGRATION COMPLETE";
                                    edi_installer_flow_reset(&desktop_app_state[5].installer.flow);
                                    open_app_window(fb,1); active_app=1;
                                } else installer_status="MIGRATION DONE - VFS MOUNT FAILED";
                            } else installer_status="MIGRATION FAILED - SOURCE PRESERVED";
                            edi_installer_flow_reset(&desktop_app_state[5].installer.flow);
                        }
                    }
                }
            } else if (!installer_confirm && installer_disk_stage==0) {
                if (key==0x48 && installer_disk_selected>0u) --installer_disk_selected;
                if (key==0x50 && installer_disk_selected+1u<storage_count) ++installer_disk_selected;
                if (key==0x1C) {
                    installer_selected=0;
                    installer_disk_stage=1;
                    installer_status="SELECT AN EXISTING PARTITION TO REVIEW";
                }
            } else if (!installer_confirm && installer_disk_stage==1) {
                size_t partition_count=files_disk_partition_count(installer_disk_selected);
                if (installer_partition_action) {
                    if (key==0x0E) {
                        installer_partition_action=0;
                        installer_pending_gpt_slot=0u;
                        installer_pending_start_lba=0u;
                        installer_pending_sector_count=0u;
                        installer_status="PARTITION OPERATION CANCELLED - NO CHANGES";
                    } else if (key==0x1C) {
                        int result = installer_partition_action == 1
                            ? installer_create_partition(installer_disk_selected)
                            : installer_delete_partition(installer_disk_selected);
                        installer_partition_action=0;
                        installer_pending_gpt_slot=0u;
                        installer_pending_start_lba=0u;
                        installer_pending_sector_count=0u;
                        if (result == 1)
                            installer_status="PARTITION TABLE UPDATED SUCCESSFULLY";
                        else if (result < 0)
                            installer_status="GPT ROLLBACK/RESCAN ERROR - STOP USING DISK";
                        else
                            installer_status="GPT OPERATION REJECTED - NO CHANGE CONFIRMED";
                    }
                } else {
                    if (key==0x48 && installer_selected>0) --installer_selected;
                    if (key==0x50 && installer_selected>=0 &&
                        (size_t)installer_selected+1u<partition_count) ++installer_selected;
                    if (key==0x0E) {
                        installer_disk_stage=0;
                        installer_status="SELECT THE PHYSICAL DISK FOR EDITEK OS";
                    } else if (key==0x31) {
                        editek_partition_extent_t free_extent;
                        if (installer_disk_selected>=storage_count ||
                            !storage_devices[installer_disk_selected].write ||
                            !storage_devices[installer_disk_selected].flush) {
                            installer_status="SELECTED DISK IS NOT SAFELY WRITABLE";
                        } else if (disk_vfs_ready &&
                            disk_vfs_partition_index<storage_partition_count &&
                            storage_partitions[disk_vfs_partition_index].parent==
                                &storage_devices[installer_disk_selected]) {
                            installer_status="CANNOT EDIT THE CURRENT SYSTEM DISK";
                        } else if (!editek_gpt_find_free_extent(
                                &storage_devices[installer_disk_selected],
                                2048u, 2048u, &free_extent)) {
                            installer_status="NO ALIGNED GPT FREE SPACE AVAILABLE";
                        } else {
                            installer_pending_start_lba=free_extent.start_lba;
                            installer_pending_sector_count=free_extent.sector_count;
                            installer_partition_action=1;
                            installer_status="CONFIRM NEW DATA PARTITION";
                        }
                    } else if (key==0x20) {
                        size_t index = installer_selected>=0
                            ? files_disk_partition_at(installer_disk_selected,
                                                      (size_t)installer_selected)
                            : storage_partition_count;
                        if (index>=storage_partition_count ||
                            !storage_partition_gpt_slots[index]) {
                            installer_status="SELECT A GPT PARTITION TO DELETE";
                        } else if (disk_vfs_ready &&
                            disk_vfs_partition_index<storage_partition_count &&
                            storage_partitions[disk_vfs_partition_index].parent==
                                &storage_devices[installer_disk_selected]) {
                            installer_status="CANNOT EDIT THE CURRENT SYSTEM DISK";
                        } else {
                            installer_pending_gpt_slot=storage_partition_gpt_slots[index];
                            installer_pending_start_lba=storage_partitions[index].start_lba;
                            installer_pending_sector_count=storage_partitions[index].sector_count;
                            installer_partition_action=2;
                            installer_status="CONFIRM DELETE - ALL PARTITION DATA LOST";
                        }
                    } else if (key==0x21) {
                        installer_status="FORMAT NOT AVAILABLE YET - NO DISK CHANGES";
                    } else if (key==0x1C) {
                        installer_disk_stage=2;
                        installer_status="REVIEW WHOLE-DISK INSTALL PLAN";
                    }
                }
            } else if (!installer_confirm && installer_disk_stage==2) {
                if (key==0x0E) {
                    installer_disk_stage=1;
                    installer_status="SELECT AN EXISTING PARTITION TO REVIEW";
                } else if (key==0x1C) {
                    editek_install_layout_t preview;
                    if (installer_disk_selected>=storage_count ||
                        !editek_install_layout_plan(
                            storage_devices[installer_disk_selected].sector_count,
                            &preview)) {
                        installer_status="SELECTED DISK IS TOO SMALL OR UNSUPPORTED";
                    } else if (!storage_devices[installer_disk_selected].write ||
                               !storage_devices[installer_disk_selected].flush) {
                        installer_status="SELECTED DISK IS NOT SAFELY WRITABLE";
                    } else if (!kernel_uefi_firmware_active()) {
                        installer_status="BOOT THE INSTALLER ISO IN UEFI MODE";
                    } else if (!kernel_installer_modules_ready()) {
                        installer_status="INSTALLER PAYLOAD MODULES ARE UNAVAILABLE";
                    } else {
                        installer_confirm=1;
                        installer_status="CONFIRM ERASE AND INSTALL ON SELECTED DISK";
                    }
                }
            } else if (installer_confirm && key==0x0E) {
                installer_confirm=0;
                installer_status="INSTALL CANCELLED - DISK NOT MODIFIED";
            } else if (installer_confirm && key==0x1C) {
                installer_status="STARTING FULL EDITEK OS INSTALLATION";
                if (kernel_install_empty_disk(installer_disk_selected)) {
                    installer_status="INSTALL COMPLETE - RESTART AND SELECT THE EDITEK DRIVE";
                    boot_diag("EDITEK INSTALLER: COMPLETE SYSTEM INSTALLED\r\n");
                } else {
                    installer_status="INSTALL FAILED - DO NOT REBOOT FROM THIS DISK";
                    boot_diag("EDITEK INSTALLER: FULL DISK INSTALL FAILED\r\n");
                }
                installer_confirm=0;
            }
        }
        if(active_app==1) {
            if (files_mode) {
                if ((files_mode == 4 || files_mode == 7) && key == 0x1F &&
                    (keyboard_modifier_keys & (4u | 8u)))
                    files_finish_input(1);
                else if ((files_mode == 4 || files_mode == 7) && key == 0x4B)
                    files_move_cursor(-1);
                else if ((files_mode == 4 || files_mode == 7) && key == 0x4D)
                    files_move_cursor(1);
                else if ((files_mode == 4 || files_mode == 7) && key == 0x48)
                    files_move_cursor_vertical(-1);
                else if ((files_mode == 4 || files_mode == 7) && key == 0x50)
                    files_move_cursor_vertical(1);
                else if ((files_mode == 4 || files_mode == 7) && key == 0x53)
                    files_delete_at_cursor();
                else if (key == 0x1C) {
                    if (files_mode == 4 || files_mode == 7) files_insert_newline();
                    else files_finish_input(1);
                } else if (key == 0x0E) files_backspace();
                else files_append_key(key,
                    (keyboard_modifier_keys & (1u | 2u)) != 0,
                    keyboard_caps_lock);
            } else {
                if (key == 0x13) files_refresh(); /* R: refresh current File Manager view */
                if (files_uninstall_pending && key != 0x1C) {
                    files_uninstall_pending = 0;
                    files_uninstall_app_id[0] = 0;
                    files_status = "UNINSTALL CANCELLED";
                }
                if (files_delete_pending_node >= 0 &&
                    key != 0x1C && key != 0x20) {
                    files_delete_pending_node = -1;
                    files_status = "DELETE CANCELLED";
                }
                if (key==0x30 && files_preview<0 && files_view_mode==0)
                    files_open_disk_view(); /* B: open physical disk inventory */
                else if (key==0x30 && files_preview<0 && files_view_mode==3) {
                    files_view_mode = 0;
                    files_preview = -1;
                    files_selected = 0;
                    files_scroll = 0;
                    files_status = "EDITEK FILESYSTEM";
                } /* B: return to EDITEKFS from disk inventory */
                if (files_view_mode == 2 && files_preview < 0 &&
                    key == 0x51 && files_fat_has_more) {
                    files_fat_page_start += files_fat_entry_count;
                    files_load_fat_directory();
                } else if (files_view_mode == 2 && files_preview < 0 &&
                           key == 0x49 && files_fat_page_start) {
                    files_fat_page_start = files_fat_page_start > 64u
                        ? files_fat_page_start - 64u : 0u;
                    files_load_fat_directory();
                }
                if(key==0x48 && files_preview<0) files_move_selection(-1);
                if(key==0x50 && files_preview<0) files_move_selection(1);
                if(key==0x1C) {
                    if (files_fat_delete_pending) files_confirm_fat_delete();
                    else if (files_delete_pending_node >= 0) files_confirm_delete();
                    else if (files_uninstall_pending) files_confirm_uninstall();
                    else files_open_selected();
                }
                if(key==0x0E) files_go_parent();
                if(files_view_mode == 0 && files_preview<0 && key==0x2E) files_begin_input(1,0); /* C */
                if(files_view_mode == 2 && files_preview<0 && key==0x2E)
                    files_begin_input(5,0); /* C: create FAT32 directory */
                if(files_view_mode==0 && files_preview<0 && key==0x19) files_copy_selected(); /* P */
                if(files_view_mode==0 && files_preview<0 && key==0x2D) files_cut_selected(); /* X */
                if(files_view_mode==0 && files_preview<0 && key==0x2F) files_paste_clipboard(); /* V */
                if(files_view_mode==2 && files_preview<0 && key==0x19)
                    files_copy_fat_selected(); /* P: copy FAT32 file */
                if(files_view_mode==2 && files_preview<0 && key==0x2D)
                    files_cut_fat_selected(); /* X: move FAT32 file */
                if(files_view_mode==2 && files_preview<0 && key==0x2F)
                    files_paste_fat_clipboard(); /* V: paste to FAT32 directory */
                if(files_view_mode==0 && files_preview<0 && key==0x31) files_begin_input(2,0); /* N */
                if(files_view_mode==2 && files_preview<0 && key==0x31)
                    files_begin_input(6,0); /* N: create FAT32 file */
                if(files_view_mode==0 && files_preview<0 && key==0x16) files_begin_uninstall_selected(); /* U */
                if(files_view_mode==0 && files_preview<0 && key==0x41) files_import_fat32_packages(); /* F7 */
                if(files_view_mode==0 && files_preview<0 && key==0x1E) files_open_applications_directory(); /* A */
                if(files_view_mode==0 && files_preview<0 && key==0x32) {
                    int id=vfs_child_at(files_directory,(size_t)files_selected);
                    const vfs_node_t *entry=vfs_get(id);
                    if (entry && !files_is_package_manifest_node(entry))
                        files_begin_input(3,entry->name);
                    else
                        files_status = "PACKAGE MANIFEST IS PROTECTED";
                }
                if(files_view_mode==0 && files_preview<0 && key==0x20)
                    files_begin_delete_selected(); /* D: confirm before recursive delete */
                if(files_view_mode==2 && files_preview>=0 && key==0x17)
                    files_import_fat32_selected(); /* I: import FAT32 file */
                if(files_view_mode==2 && files_preview<0 && key==0x32 &&
                   files_selected>=0 &&
                   (size_t)files_selected<files_fat_entry_count) {
                    const fat32_dirent_t *entry = &files_fat_entries[files_selected];
                    if (entry->attributes & (0x01u | 0x08u))
                        files_status = "FAT32 ITEM IS PROTECTED";
                    else {
                        files_preview = files_selected;
                        files_begin_input(8, entry->name); /* M: rename short 8.3 entry */
                    }
                }
                if(files_view_mode==2 && files_preview>=0 && key==0x12)
                    files_begin_fat_edit(); /* E: edit writable FAT32 text */
                if(files_view_mode==2 && files_preview<0 && key==0x20 &&
                   files_selected>=0 &&
                   (size_t)files_selected<files_fat_entry_count) {
                    files_preview = files_selected;
                    files_fat_delete_pending = 1;
                    files_status = (files_fat_entries[files_preview].attributes & 0x10u)
                        ? "DELETE EMPTY DIRECTORY? ENTER CONFIRM  ESC CANCEL"
                        : "DELETE FAT32 FILE? ENTER CONFIRM  ESC CANCEL";
                } else if(files_view_mode==2 && files_preview>=0 && key==0x20) {
                    files_fat_delete_pending = 1;
                    files_status = (files_fat_entries[files_preview].attributes & 0x10u)
                        ? "DELETE EMPTY DIRECTORY? ENTER CONFIRM  ESC CANCEL"
                        : "DELETE FAT32 FILE? ENTER CONFIRM  ESC CANCEL";
                }
                if(files_view_mode==0 && files_preview>=0 && key==0x12)
                    files_begin_edit(files_preview);
            }
        }
        if (key == 0x01) desktop_context_menu_open = 0; /* Escape closes desktop context menu. */
        if(key==0x3B) { open_app_window(fb,1); active_app=1; menu_open=0; } /* F1 opens Files */
        if(key==0x3C) { open_app_window(fb,2); active_app=2; menu_open=0; } /* F2 opens Settings */
        if(key==0x3D) { open_app_window(fb,3); active_app=3; menu_open=0; } /* F3 opens About */
        if(key==0x3E) { open_app_window(fb,4); active_app=4; menu_open=0; } /* F4 opens Diagnostics */
        if(key==0x3F) { open_app_window(fb,5); active_app=5; menu_open=0; installer_confirm=0; edi_installer_flow_reset(&desktop_app_state[5].installer.flow); } /* F5 opens Installer */
        int user_window_redraw = editek_window_take_redraw_request();
        if(key>=0 || user_window_redraw)
            redraw(fb,menu_open,active_app,mouse_x,mouse_y);
        reap_exited_user_processes();
        scheduler_yield();
    }
}

void kmain(void) {
    /* Keep legacy PIC IRQs masked until the kernel installs a timer source. */
    __asm__ volatile ("cli" ::: "memory");
    outb(0x21, 0xFF);
    outb(0xA1, 0xFF);
    serial_init();
    boot_diag("EDITEK BOOT: KMAIN ENTERED\r\n");
    if (!editek_gdt_init()) {
        boot_diag("EDITEK BOOT ERROR: GDT/TSS INITIALIZATION FAILED\r\n");
        halt_forever();
    }
    boot_diag("EDITEK CPU: EDITEK GDT AND TSS LOADED\r\n");
    editek_idt_init();
    boot_diag("EDITEK CPU: IDT EXCEPTION GATES READY\r\n");
    editek_cpu_info_t cpu_info;
    if (!editek_cpu_detect(&cpu_info)) {
        boot_diag("EDITEK BOOT ERROR: REQUIRED X86_64 CPU FEATURES NOT PRESENT\r\n");
        halt_forever();
    }
    diagnostics_cpu = cpu_info;
    editek_cpu_report(&cpu_info);
    if (cpu_info.has_nx) {
        if (!editek_cpu_enable_nx(&cpu_info)) {
            boot_diag("EDITEK BOOT ERROR: FAILED TO ENABLE CPU NX PROTECTION\r\n");
            halt_forever();
        }
        boot_diag("EDITEK MEMORY: NX PAGE PROTECTION ENABLED\r\n");
    } else {
        vmm_set_nx_enabled(0);
        boot_diag("EDITEK MEMORY WARNING: CPU DOES NOT SUPPORT NX\r\n");
    }
    if (!LIMINE_BASE_REVISION_SUPPORTED(base_revision)) {
        boot_diag("EDITEK BOOT ERROR: LIMINE BASE REVISION UNSUPPORTED\r\n");
        halt_forever();
    }
    boot_diag("EDITEK BOOT: LIMINE REVISION OK\r\n");
    struct limine_framebuffer_response *r = framebuffer_request.response;
    if (!r || !r->framebuffer_count) {
        boot_diag("EDITEK BOOT ERROR: NO FRAMEBUFFER RESPONSE\r\n");
        halt_forever();
    }
    struct limine_framebuffer *fb = r->framebuffers[0];
    if (!fb || !fb->address || fb->bpp != 32 ||
        fb->memory_model != LIMINE_FRAMEBUFFER_RGB ||
        fb->width < 64 || fb->height < 64) {
        boot_diag("EDITEK BOOT ERROR: INVALID FRAMEBUFFER\r\n");
        halt_forever();
    }
    boot_diag("EDITEK BOOT: FRAMEBUFFER OK\r\n");
    struct limine_memmap_response *memory_map = memmap_request.response;
    struct limine_hhdm_response *hhdm = hhdm_request.response;
    if (!hhdm || !hhdm->offset || !pmm_init(memory_map, hhdm->offset)) {
        boot_diag("EDITEK BOOT ERROR: PHYSICAL MEMORY MANAGER FAILED\r\n");
        halt_forever();
    }
    if (!kernel_vmm_init()) {
        boot_diag("EDITEK BOOT ERROR: VIRTUAL MEMORY MANAGER FAILED\r\n");
        halt_forever();
    }
    boot_diag("EDITEK VMM: EXISTING FOUR-LEVEL ADDRESS SPACE ATTACHED\r\n");
    if (rsdp_request.response && rsdp_request.response->address) {
        edi_acpi_info_t acpi;
        /* Limine base revision 4 returns the RSDP as an HHDM virtual
           address. Only addresses inside ACPI tables (XSDT/RSDT entries)
           are physical and are translated by acpi_phys_map(). */
        const void *rsdp = rsdp_request.response->address;
        if (rsdp && edi_acpi_discover(rsdp, acpi_phys_map,
                                      (void *)(uintptr_t)hhdm->offset, &acpi)) {
            acpi_power_info = acpi.power;
            boot_diag(acpi.used_xsdt ? "EDITEK ACPI: XSDT VALIDATED\r\n" : "EDITEK ACPI: RSDT VALIDATED\r\n");
            boot_diag(acpi.has_madt
                ? "EDITEK ACPI: MADT DISCOVERED\r\n"
                : "EDITEK ACPI: MADT NOT PRESENT\r\n");
            boot_diag(acpi.has_fadt ? "EDITEK ACPI: FADT DISCOVERED\r\n" : "EDITEK ACPI: FADT NOT PRESENT\r\n");
            uint64_t tsc_hz = tsc_frequency_request.response
                ? tsc_frequency_request.response->frequency : 0;
            if (cpu_info.has_apic && acpi.has_madt &&
                edi_apic_init(&acpi, &kernel_address_space, tsc_hz)) {
                boot_diag("EDITEK APIC: LOCAL APIC ENABLED; IOAPIC INPUTS MASKED\r\n");
                boot_diag("EDITEK APIC: PIC EXTINT FALLBACK READY; APIC TIMER CALIBRATION DEFERRED\r\n");
            } else {
                boot_diag("EDITEK APIC: INITIALIZATION UNAVAILABLE - PIC/PIT FALLBACK\r\n");
            }
        } else boot_diag("EDITEK ACPI: INVALID OR UNSUPPORTED TABLES - PIC FALLBACK\r\n");
    } else boot_diag("EDITEK ACPI: RSDP NOT PROVIDED - PIC FALLBACK\r\n");
    if (!kernel_heap_init(&kernel_address_space)) {
        boot_diag("EDITEK BOOT ERROR: KERNEL HEAP INITIALIZATION FAILED\r\n");
        halt_forever();
    }
    editek_window_manager_init();
    editek_window_manager_set_screen_size((uint32_t)fb->width,
                                           (uint32_t)fb->height);
    boot_diag("EDITEK HEAP: PAGE-BACKED KERNEL ALLOCATOR READY\r\n");
    if (!editek_as_manager_init(&kernel_address_spaces, &kernel_address_space,
                                kernel_activate_address_space, 0) ||
        !editek_process_manager_init(&kernel_process_manager, &kernel_address_spaces) ||
        !editek_thread_manager_init(&kernel_thread_manager, &kernel_process_manager)) {
        boot_diag("EDITEK BOOT ERROR: PROCESS/ADDRESS-SPACE MANAGER INITIALIZATION FAILED\r\n");
        halt_forever();
    }
    boot_diag("EDITEK PROCESS: ADDRESS-SPACE AND PROCESS MANAGERS READY\r\n");
    vfs_init();
    boot_diag("EDITEK BOOT: RAM FILESYSTEM READY\r\n");
    storage_controller_inventory_t controller_inventory = {0};
    (void)editek_pci_enumerate(storage_pci_config_read, NULL,
                               storage_controller_visit, &controller_inventory);
    diagnostics_controllers = controller_inventory;
    int ahci_mmio_mapped = 0;
    int ahci_hba_enabled = 0;
    if (controller_inventory.ahci_device_valid) {
        uint64_t checked_physical = 0, checked_length = 0;
        uint32_t bar5 = controller_inventory.ahci_device.bars[5];
        diagnostics_ahci_bar5 = bar5;
        if (editek_ahci_abar_mapping_preflight(
                bar5, EDI_AHCI_MMIO_VIRTUAL_BASE, EDI_AHCI_MMIO_MIN_SIZE,
                &checked_physical, &checked_length) &&
            editek_pci_enable_memory_space(
                storage_pci_config_read16, storage_pci_config_write16, NULL,
                controller_inventory.ahci_device.bus,
                controller_inventory.ahci_device.device,
                controller_inventory.ahci_device.function)) {
            editek_ahci_hba_regs_t *hba = NULL;
            uint64_t mapped_length = 0;
            if (editek_ahci_map_abar(&kernel_address_space, bar5,
                    EDI_AHCI_MMIO_VIRTUAL_BASE, &hba, &mapped_length)) {
                /* Read identification registers only. No HBA reset, port start,
                   bus mastering, or DMA is enabled in this mapping stage. */
                volatile uint32_t version = hba->version;
                diagnostics_ahci_version = version;
                diagnostics_ahci_capabilities = hba->capabilities;
                diagnostics_ahci_ports_implemented = hba->ports_implemented;
                (void)mapped_length;
                (void)checked_physical;
                (void)checked_length;
                ahci_mmio_mapped = 1;
                if (version != 0u && version != UINT32_MAX) {
                    editek_ahci_mmio_ops_t mmio_ops = {
                        .context = hba,
                        .read32 = storage_ahci_mmio_read32,
                        .write32 = storage_ahci_mmio_write32,
                        .relax = storage_ahci_relax
                    };
                    diagnostics_ahci_prepare_attempted = 1;
                    /* Virtual firmware may need a much longer bounded
                       ownership handoff than a short CPU-loop budget. */
                    diagnostics_ahci_prepare_status =
                        editek_ahci_hba_prepare(&mmio_ops, version, 1000000000u);
                    ahci_hba_enabled =
                        diagnostics_ahci_prepare_status == EDI_AHCI_HBA_PREPARE_OK;
                    diagnostics_ahci_hba_ready = ahci_hba_enabled;
                    if (ahci_hba_enabled) {
                        unsigned sata_count = 0;
                        uint32_t sata_mask = 0;
                        if (editek_ahci_scan_sata_ports(
                                hba, &sata_mask, &sata_count)) {
                            diagnostics_ahci_sata_scan_valid = 1;
                            /* Preserve raw port registers for the installer
                               diagnostic screen. Prefer a port reporting DET=3. */
                            unsigned sample_limit =
                                editek_ahci_cap_port_count(hba->capabilities);
                            for (unsigned sample = 0; sample < sample_limit; ++sample) {
                                if (!editek_ahci_port_implemented(
                                        hba->ports_implemented, sample))
                                    continue;
                                uint32_t sample_status =
                                    hba->ports[sample].sata_status;
                                if (!diagnostics_ahci_sample_port_valid ||
                                    (sample_status & EDI_AHCI_PORT_SSTS_DET_MASK) ==
                                        EDI_AHCI_PORT_SSTS_DET_PRESENT) {
                                    diagnostics_ahci_sample_port = sample;
                                    diagnostics_ahci_sample_sata_status = sample_status;
                                    diagnostics_ahci_sample_signature =
                                        hba->ports[sample].signature;
                                    diagnostics_ahci_sample_port_valid = 1;
                                }
                                if ((sample_status & EDI_AHCI_PORT_SSTS_DET_MASK) ==
                                    EDI_AHCI_PORT_SSTS_DET_PRESENT)
                                    break;
                            }
                            diagnostics_ahci_sata_port_count = sata_count;
                            boot_diag(sata_count
                                ? "EDITEK AHCI: ACTIVE SATA PORTS DISCOVERED\r\n"
                                : "EDITEK AHCI: NO ACTIVE SATA PORTS\r\n");
                            if (sata_count) {
                                editek_ahci_dma_allocator_t dma_allocator = {
                                    .context = NULL,
                                    .alloc_pages = storage_ahci_dma_alloc,
                                    .free_pages = storage_ahci_dma_free,
                                    .phys_to_virt = storage_ahci_dma_phys_to_virt
                                };
                                int dma_ready = 1;
                                int retain_dma_resources = 0;
                                int fis_dma_active = 0;
                                editek_ahci_port_mmio_ops_t port_ops = {
                                    .context = hba,
                                    .read32 = storage_ahci_port_read32,
                                    .write32 = storage_ahci_port_write32,
                                    .relax = storage_ahci_relax
                                };
                                ahci_blockdev_port_ops = port_ops;
                                /* First stop every implemented port, including
                                   unsupported device types. Do this before
                                   allocating or publishing any OS DMA buffers. */
                                unsigned port_limit =
                                    editek_ahci_cap_port_count(hba->capabilities);
                                for (unsigned port = 0; port < port_limit; ++port) {
                                    if (!editek_ahci_port_implemented(
                                            hba->ports_implemented, port))
                                        continue;
                                    if (editek_ahci_port_quiesce(
                                            &port_ops, port, 100000u) !=
                                        EDI_AHCI_PORT_DMA_PROGRAM_OK) {
                                        dma_ready = 0;
                                        break;
                                    }
                                }
                                /* Firmware may have left PCI bus mastering set.
                                   Once all ports are quiescent, clear and verify
                                   it before allocating/programming OS DMA memory. */
                                if (dma_ready &&
                                    !editek_pci_disable_bus_master(
                                        storage_pci_config_read16,
                                        storage_pci_config_write16, NULL,
                                        controller_inventory.ahci_device.bus,
                                        controller_inventory.ahci_device.device,
                                        controller_inventory.ahci_device.function))
                                    dma_ready = 0;
                                if (dma_ready) {
                                    for (unsigned port = 0; port < 32u; ++port) {
                                        if (!(sata_mask & (1u << port))) continue;
                                        if (!editek_ahci_port_dma_prepare(
                                                &ahci_port_dma_resources[port],
                                                hba->capabilities,
                                                &dma_allocator)) {
                                            dma_ready = 0;
                                            break;
                                        }
                                    }
                                }
                                if (dma_ready) {
                                    for (unsigned port = 0; port < 32u; ++port) {
                                        if (!(sata_mask & (1u << port))) continue;
                                        if (editek_ahci_port_dma_program(
                                                &port_ops, port,
                                                &ahci_port_dma_resources[port],
                                                100000u) !=
                                            EDI_AHCI_PORT_DMA_PROGRAM_OK) {
                                            dma_ready = 0;
                                            break;
                                        }
                                    }
                                }
                                if (dma_ready) {
                                    if (editek_pci_enable_bus_master(
                                            storage_pci_config_read16,
                                            storage_pci_config_write16, NULL,
                                            controller_inventory.ahci_device.bus,
                                            controller_inventory.ahci_device.device,
                                            controller_inventory.ahci_device.function)) {
                                        int start_ok = 1;
                                        for (unsigned port = 0; port < 32u; ++port) {
                                            if (!(sata_mask & (1u << port))) continue;
                                            if (editek_ahci_port_fis_start(
                                                    &port_ops, port, 100000u) !=
                                                EDI_AHCI_FIS_ENGINE_OK) {
                                                start_ok = 0;
                                                break;
                                            }
                                        }
                                        if (start_ok) {
                                            fis_dma_active = 1;
                                        } else {
                                            int all_stopped = 1;
                                            for (unsigned port = 0; port < 32u; ++port) {
                                                if (!(sata_mask & (1u << port))) continue;
                                                if (editek_ahci_port_fis_stop(
                                                        &port_ops, port, 100000u) !=
                                                    EDI_AHCI_FIS_ENGINE_OK)
                                                    all_stopped = 0;
                                            }
                                            if (all_stopped &&
                                                editek_pci_disable_bus_master(
                                                    storage_pci_config_read16,
                                                    storage_pci_config_write16, NULL,
                                                    controller_inventory.ahci_device.bus,
                                                    controller_inventory.ahci_device.device,
                                                    controller_inventory.ahci_device.function)) {
                                                dma_ready = 0;
                                            } else {
                                                dma_ready = 0;
                                                retain_dma_resources = 1;
                                            }
                                        }
                                    } else {
                                        /* A failed enable/read-back does not prove
                                           bus mastering is off. Verify disable before
                                           freeing any memory the HBA may have reached. */
                                        dma_ready = 0;
                                        if (!editek_pci_disable_bus_master(
                                                storage_pci_config_read16,
                                                storage_pci_config_write16, NULL,
                                                controller_inventory.ahci_device.bus,
                                                controller_inventory.ahci_device.device,
                                                controller_inventory.ahci_device.function))
                                            retain_dma_resources = 1;
                                    }
                                }

                                if (!dma_ready && !retain_dma_resources) {
                                    for (unsigned port = 0; port < 32u; ++port) {
                                        if (ahci_port_dma_resources[port].command_list_physical)
                                            (void)editek_ahci_port_dma_release(
                                                &ahci_port_dma_resources[port],
                                                &dma_allocator);
                                    }
                                }
                                if (retain_dma_resources) {
                                    boot_diag("EDITEK AHCI: FIS ENGINE STOP UNCERTAIN - DMA BUFFERS RETAINED\r\n");
                                } else if (fis_dma_active) {
                                    boot_diag("EDITEK AHCI: FIS RECEIVE DMA ACTIVE - COMMAND ENGINE STOPPED\r\n");
                                } else {
                                    boot_diag("EDITEK AHCI: DMA/FIS START FAILED - ATA FALLBACK\r\n");
                                }
                                diagnostics_ahci_dma_ready = fis_dma_active;
                                if (fis_dma_active) {
                                    for (unsigned port = 0; port < 32u; ++port) {
                                        if (!(sata_mask & (1u << port))) continue;
                                        diagnostics_ahci_identify_attempted = 1;
                                        editek_ahci_identify_status_t identify_status =
                                            editek_ahci_identify_device(
                                                &port_ops, port,
                                                &ahci_port_dma_resources[port],
                                                1000000u);
                                        if (identify_status == EDI_AHCI_IDENTIFY_OK) {
                                            uint64_t sectors = 0;
                                            if (editek_ahci_identify_sector_count(
                                                    (const uint16_t *)
                                                        ahci_port_dma_resources[port].data_buffer,
                                                    &sectors)) {
                                                (void)sectors;
                                                uint16_t *identify_words =
                                                    (uint16_t *)ahci_port_dma_resources[port].data_buffer;
                                                if (ata_pio_identify_512byte_sectors_valid(
                                                        identify_words[106],
                                                        identify_words[117],
                                                        identify_words[118]) &&
                                                    ata_pio_identify_lba48_supported(
                                                        identify_words[83]) &&
                                                    sectors <= ATA_PIO_LBA48_SECTOR_LIMIT) {
                                                    uint16_t command_sets = identify_words[83];
                                                    uint8_t flush_command = 0;
                                                    if (ata_pio_identify_flush_ext_supported(
                                                            command_sets, 1))
                                                        flush_command = EDI_AHCI_CMD_FLUSH_CACHE_EXT;
                                                    else if (ata_pio_identify_flush_supported(
                                                                 command_sets, 1))
                                                        flush_command = EDI_AHCI_CMD_FLUSH_CACHE;
                                                    int cache_may_be_enabled =
                                                        ata_pio_identify_write_cache_may_be_enabled(
                                                            identify_words[83],
                                                            identify_words[82],
                                                            identify_words[85],
                                                            identify_words[87]);
                                                    ahci_port_sector_counts[port] = sectors;
                                                    ahci_port_flush_commands[port] = flush_command;
                                                    ahci_port_writable[port] =
                                                        (uint8_t)(flush_command != 0 ||
                                                                  !cache_may_be_enabled);
                                                    ahci_port_identified[port] = 1u;
                                                    diagnostics_ahci_identify_success = 1;
                                                    boot_diag("EDITEK AHCI: IDENTIFY PASSED - LBA48 BLOCK DEVICE READY\r\n");
                                                } else {
                                                    boot_diag("EDITEK AHCI: UNSUPPORTED SECTOR SIZE OR LBA MODE\r\n");
                                                }
                                            } else {
                                                boot_diag("EDITEK AHCI: IDENTIFY PASSED - CAPACITY UNAVAILABLE\r\n");
                                            }
                                        } else {
                                            boot_diag("EDITEK AHCI: IDENTIFY COMMAND FAILED - DMA BUFFERS RETAINED\r\n");
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    uint8_t legacy_ata_channels = controller_inventory.pci_ide_found
        ? controller_inventory.ide_compatibility_channels : 0x03u;
    if (controller_inventory.pci_ide_found)
        boot_diag(legacy_ata_channels
            ? "EDITEK PCI: IDE COMPATIBILITY CHANNELS AVAILABLE\r\n"
            : "EDITEK PCI: IDE NATIVE MODE NOT SUPPORTED\r\n");
    if (controller_inventory.ahci_found)
        boot_diag(ahci_hba_enabled
            ? "EDITEK AHCI: HBA INITIALIZED - STORAGE PROBE CONTINUES\r\n"
            : (ahci_mmio_mapped
                ? "EDITEK AHCI: MMIO MAPPED - HBA NOT READY\r\n"
                : "EDITEK AHCI: CONTROLLER FOUND - MMIO UNAVAILABLE\r\n"));
    if (controller_inventory.nvme_found)
        boot_diag("EDITEK PCI: NVME FOUND - DRIVER NOT AVAILABLE\r\n");
    if (!controller_inventory.pci_ide_found)
        boot_diag("EDITEK PCI: NO PCI IDE - TRY LEGACY ISA PORTS\r\n");
    storage_count = ata_pio_init(storage_devices, ATA_PIO_MAX_DEVICES,
                                        legacy_ata_channels);
    for (unsigned port = 0; port < 32u; ++port) {
        if (!ahci_port_identified[port] ||
            storage_count >= sizeof(storage_devices) / sizeof(storage_devices[0]))
            continue;
        char *name = ahci_device_names[port];
        name[0]='A'; name[1]='H'; name[2]='C'; name[3]='I';
        name[4]='-'; name[5]=(char)('0'+(port/10u));
        name[6]=(char)('0'+(port%10u)); name[7]=0;
        if (editek_ahci_blockdev_init(
                &storage_devices[storage_count],
                &ahci_blockdev_contexts[port], name,
                &ahci_blockdev_port_ops, port,
                &ahci_port_dma_resources[port],
                ahci_port_sector_counts[port],
                ahci_port_flush_commands[port],
                ahci_port_writable[port])) {
            ++storage_count;
            boot_diag("EDITEK STORAGE: AHCI SATA BLOCK DEVICE REGISTERED\r\n");
        }
    }
    diagnostics_storage_device_count = storage_count;
    if (storage_count) boot_diag("EDITEK STORAGE: BLOCK DEVICE(S) READY\r\n");
    else boot_diag("EDITEK STORAGE: NO SUPPORTED DISK DETECTED\r\n");
    for (size_t i = 0; i < storage_count; ++i)
        if (!storage_devices[i].write)
            boot_diag("EDITEK STORAGE: READ-ONLY - CACHE FLUSH NOT GUARANTEED\r\n");
    disk_vfs_ready = 0;
    disk_vfs_partition_index = EDITEK_MAX_PARTITIONS;
    storage_partition_count = 0;
    for (size_t i = 0; i < EDITEK_MAX_PARTITIONS; ++i) {
        storage_partition_fs_types[i] = STORAGE_FS_UNKNOWN;
        storage_partition_is_system_volume[i] = 0u;
    }
    fat32_volume_count = 0;
    for (size_t i = 0; i < storage_count; ++i) {
        mbr_partition_t entries[PARTITION_MAX_ENTRIES];
        size_t entry_count = partition_scan(&storage_devices[i], entries,
                                             PARTITION_MAX_ENTRIES);
        for (size_t j = 0; j < entry_count; ++j) {
            if (storage_partition_count >= EDITEK_MAX_PARTITIONS)
                break;
            size_t partition_index = storage_partition_count;
            partition_blockdev_t *view = &storage_partitions[partition_index];
            if (!partition_view_init(view, &storage_devices[i],
                                     entries[j].start_lba,
                                     entries[j].sector_count) &&
                !partition_view_init_read_only(view, &storage_devices[i],
                                               entries[j].start_lba,
                                               entries[j].sector_count))
                continue;
            storage_partition_types[partition_index] = entries[j].type;
            storage_partition_gpt_slots[partition_index] =
                entries[j].gpt_entry_index;
            storage_partition_is_esp[partition_index] =
                (uint8_t)partition_is_efi_system_partition(&entries[j]);
            storage_partition_is_system_volume[partition_index] =
                (uint8_t)partition_is_editek_system_volume(&entries[j]);
            storage_partition_fs_types[partition_index] = STORAGE_FS_UNKNOWN;
            ++storage_partition_count;

            if (fat32_mount(&fat32_volumes[partition_index], &view->device)) {
                storage_partition_fs_types[partition_index] = STORAGE_FS_FAT32;
                ++fat32_volume_count;
                boot_diag("EDITEK STORAGE: READ-ONLY FAT32 PARTITION FOUND\r\n");
            } else if (editekfs_is_v1(&view->device)) {
                storage_partition_fs_types[partition_index] = STORAGE_FS_EDITEKFS_V1;
            } else if (editekfs_is_v2(&view->device)) {
                storage_partition_fs_types[partition_index] = STORAGE_FS_EDITEKFS_V2;
            }
        }
    }
    /* Prefer the explicitly typed EDITEK system partition, regardless of
       disk enumeration order. Never silently mount another EDITEKFS volume
       as the installed root when an EDITEK root partition is present but bad. */
    int editek_root_partition_present = 0;
    for (size_t i = 0; i < storage_partition_count; ++i)
        if (storage_partition_is_system_volume[i])
            editek_root_partition_present = 1;

    if (editek_root_partition_present) {
        for (size_t i = 0; i < storage_partition_count; ++i) {
            if (!storage_partition_is_system_volume[i]) continue;
            if (storage_partition_fs_types[i] != STORAGE_FS_EDITEKFS_V2)
                continue;
            if (vfs_attach_storage(&storage_partitions[i].device)) {
                if (!kernel_installed_root_validate()) {
                    boot_diag("EDITEK ROOT ERROR: INSTALLED SYSTEM CONTENTS INCOMPLETE\r\n");
                    vfs_init();
                    continue;
                }
                disk_vfs_ready = 1;
                disk_vfs_partition_index = i;
                boot_diag("EDITEK ROOT: EDITEK SYSTEM VOLUME VALIDATED AND MOUNTED\r\n");
                break;
            }
        }
        if (!disk_vfs_ready)
            boot_diag("EDITEK ROOT ERROR: SYSTEM VOLUME FOUND BUT MOUNT FAILED\r\n");
    } else {
        /* Preserve the legacy/live-desktop behavior when no typed install
           volume exists; installed systems always take the explicit path. */
        for (size_t i = 0; i < storage_partition_count; ++i) {
            if (storage_partition_fs_types[i] != STORAGE_FS_EDITEKFS_V2)
                continue;
            if (vfs_attach_storage(&storage_partitions[i].device)) {
                disk_vfs_ready = 1;
                disk_vfs_partition_index = i;
                boot_diag("EDITEK VFS: LEGACY DISK FILESYSTEM MOUNTED\r\n");
                break;
            }
        }
    }

    if (fat32_volume_count)
        boot_diag("EDITEK STORAGE: FAT32 PACKAGE IMPORT SOURCE READY\r\n");
    if (!disk_vfs_ready)
        boot_diag("EDITEK VFS: USING RAM FILESYSTEM - NO VALID EDITEKFS PARTITION\r\n");
#ifdef EDITEK_QEMU_STORAGE_TEST
    if (storage_count && qemu_storage_selftest(&storage_devices[0])) {
        boot_diag("EDITEK STORAGE TEST: PASS\r\n");
    } else {
        boot_diag("EDITEK STORAGE TEST: FAIL\r\n");
        halt_forever();
    }
    if (!storage_count || !qemu_editekfs_persistence_test(&storage_devices[0], &storage_partitions[0]))
        halt_forever();
#endif
    boot_diag("EDITEK SCHEDULER TEST: BEGIN (TIMER DISABLED)\r\n");
    if (scheduler_selftest())
        boot_diag("EDITEK SCHEDULER TEST: PASS\r\n");
    else {
        boot_diag("EDITEK SCHEDULER TEST: FAIL\r\n");
        halt_forever();
    }
    boot_diag("EDITEK THREAD SCHEDULER TEST: BEGIN\r\n");
    if (!managed_thread_selftest()) {
        boot_diag("EDITEK THREAD SCHEDULER TEST: FAIL\r\n");
        halt_forever();
    }
    boot_diag("EDITEK THREAD SCHEDULER TEST: PASS\r\n");
    boot_diag("EDITEK BLOCKING SYNC TEST: BEGIN\r\n");
    if (!managed_sync_selftest()) {
        boot_diag("EDITEK BLOCKING SYNC TEST: FAIL\r\n");
        halt_forever();
    }
    boot_diag("EDITEK BLOCKING SYNC TEST: PASS\r\n");
    editek_timer_init();
    boot_diag("EDITEK TIMER: CLOCK SOURCE INITIALIZED\r\n");
    for (unsigned wait = 0; editek_timer_ticks() < 5 && wait < 50000000u; ++wait)
        __asm__ volatile ("pause");
    if (editek_timer_ticks() >= 5) boot_diag("EDITEK TIMER TEST: PASS\r\n");
    else { boot_diag("EDITEK TIMER TEST: FAIL\r\n"); halt_forever(); }
    boot_diag("EDITEK PREEMPTIVE SCHEDULER TEST: BEGIN\r\n");
    if (!preemptive_scheduler_selftest()) {
        boot_diag("EDITEK PREEMPTIVE SCHEDULER TEST: FAIL\r\n");
        halt_forever();
    }
    boot_diag("EDITEK PREEMPTIVE SCHEDULER TEST: PASS\r\n");
    boot_diag("EDITEK MANAGED PREEMPTION TEST: BEGIN\r\n");
    if (!managed_preemptive_scheduler_selftest()) {
        boot_diag("EDITEK MANAGED PREEMPTION TEST: FAIL\r\n");
        halt_forever();
    }
    boot_diag("EDITEK MANAGED PREEMPTION TEST: PASS\r\n");
    boot_diag("EDITEK USER MODE SYSCALL TEST: BEGIN\r\n");
    if (!user_mode_syscall_selftest()) {
        boot_diag("EDITEK USER MODE SYSCALL TEST: FAIL\r\n");
        halt_forever();
    }
    boot_diag("EDITEK USER MODE SYSCALL TEST: PASS\r\n");



    boot_diag("EDITEK BOOT: RAM FILESYSTEM READY\r\n");
    editek_process_t *desktop_process = editek_process_create(
        &kernel_process_manager, 0, "EDITEK DESKTOP");
    if (!desktop_process) {
        boot_diag("EDITEK DESKTOP ERROR: PROCESS CREATION FAILED\r\n");
        halt_forever();
    }
    desktop_process_id = desktop_process->pid;
    if (!scheduler_create_thread(desktop_process_id, "desktop-shell",
                                 desktop_task, fb)) {
        boot_diag("EDITEK DESKTOP ERROR: THREAD CREATION FAILED\r\n");
        (void)editek_process_exit(desktop_process, -1);
        (void)editek_process_reap(&kernel_process_manager, desktop_process_id);
        halt_forever();
    }
    boot_diag("EDITEK SCHEDULER: STARTING MANAGED DESKTOP\r\n");
    if (!scheduler_start_preemptive()) {
        boot_diag("EDITEK SCHEDULER ERROR: MANAGED DESKTOP START FAILED\r\n");
        halt_forever();
    }
    halt_forever();
}
