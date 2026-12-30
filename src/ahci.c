#include "ahci.h"

#include "pci.h"
#include "memory.h"

#include <stddef.h>
#include <stdint.h>

#define AHCI_MMIO_VIRTUAL_BASE 0xFFFFC00000000000ULL
#define AHCI_ABAR_BYTES 0x1100u
#define AHCI_MAP_FLAGS (VMM_PAGE_WRITABLE | VMM_PAGE_WRITE_THROUGH | \
                        VMM_PAGE_CACHE_DISABLE)
#define AHCI_CAP 0x00u
#define AHCI_GHC 0x04u
#define AHCI_VS 0x10u
#define AHCI_CAP2 0x24u
#define AHCI_BOHC 0x28u
#define AHCI_PI 0x0Cu
#define AHCI_PORT_CMD 0x18u
#define AHCI_CAP_SSS (1u << 27)
#define AHCI_CMD_SUD (1u << 1)
#define AHCI_PORT_BASE 0x100u
#define AHCI_PORT_STRIDE 0x80u
#define AHCI_PORT_SIG 0x24u
#define AHCI_PORT_SSTS 0x28u
#define AHCI_GHC_HR (1u << 0)
#define AHCI_GHC_AE (1u << 31)
#define AHCI_CAP_S64A (1u << 31)
#define AHCI_CAP2_BOH (1u << 0)
#define AHCI_BOHC_BOS (1u << 0)
#define AHCI_BOHC_OOS (1u << 1)
#define AHCI_BOHC_BB (1u << 4)
#define AHCI_SSTS_DET_MASK 0x0Fu
#define AHCI_SSTS_IPM_MASK 0x0F00u
#define AHCI_SIG_ATA 0x00000101u

static volatile uint32_t *ahci_global_registers;

static uint32_t pci_read_adapter(void *context, uint8_t bus,
                                 uint8_t device, uint8_t function,
                                 uint8_t offset) {
    (void)context;
    return editek_pci_config_read32(bus, device, function, offset);
}

static int pci_write_adapter(void *context, uint8_t bus,
                             uint8_t device, uint8_t function,
                             uint8_t offset, uint32_t value) {
    (void)context;
    return editek_pci_config_write32(bus, device, function, offset, value);
}

static int map_abar(vmm_space_t *space, uint64_t physical,
                    volatile uint32_t **registers) {
    if (!space || !registers || !physical) return 0;
    uint64_t page_base = physical & ~(VMM_PAGE_SIZE - 1u);
    uint64_t offset = physical - page_base;
    uint64_t bytes = offset + AHCI_ABAR_BYTES;
    uint64_t page_count = (bytes + VMM_PAGE_SIZE - 1u) / VMM_PAGE_SIZE;
    if (!page_count || page_count > 3u) return 0;

    for (uint64_t i = 0; i < page_count; ++i) {
        uint64_t virtual_address = AHCI_MMIO_VIRTUAL_BASE +
                                   i * VMM_PAGE_SIZE;
        uint64_t existing_physical = 0;
        if (vmm_translate(space, virtual_address, &existing_physical, 0))
            return 0;
    }

    uint64_t mapped = 0;
    for (; mapped < page_count; ++mapped) {
        if (!vmm_map_page(space,
                          AHCI_MMIO_VIRTUAL_BASE + mapped * VMM_PAGE_SIZE,
                          page_base + mapped * VMM_PAGE_SIZE,
                          AHCI_MAP_FLAGS))
            break;
    }
    if (mapped != page_count) {
        while (mapped)
            (void)vmm_unmap_page(space, AHCI_MMIO_VIRTUAL_BASE +
                                 --mapped * VMM_PAGE_SIZE);
        return 0;
    }

    *registers = (volatile uint32_t *)(uintptr_t)
        (AHCI_MMIO_VIRTUAL_BASE + offset);
    return 1;
}

int editek_ahci_parse_registers(const volatile uint32_t *abar,
                                editek_ahci_info_t *info) {
    if (!abar || !info) return 0;
    info->version = abar[AHCI_VS / 4u];
    info->capability = abar[AHCI_CAP / 4u];
    info->capability2 = abar[AHCI_CAP2 / 4u];
    info->ports_implemented = abar[AHCI_PI / 4u];
    info->sata_ports = 0u;
    info->implemented_port_count = 0u;
    info->sata_port_count = 0u;
    info->supports_64bit_dma =
        (info->capability & AHCI_CAP_S64A) != 0u;

    for (uint32_t port = 0; port < 32u; ++port) {
        uint32_t bit = 1u << port;
        if (!(info->ports_implemented & bit)) continue;
        ++info->implemented_port_count;
        uint32_t base = AHCI_PORT_BASE + port * AHCI_PORT_STRIDE;
        uint32_t sata_status = abar[(base + AHCI_PORT_SSTS) / 4u];
        uint32_t signature = abar[(base + AHCI_PORT_SIG) / 4u];
        uint32_t ipm = (sata_status & AHCI_SSTS_IPM_MASK) >> 8;
        int link_powered = ipm == 1u || ipm == 2u || ipm == 6u;
        if ((sata_status & AHCI_SSTS_DET_MASK) == 3u &&
            link_powered && signature == AHCI_SIG_ATA) {
            info->sata_ports |= bit;
            ++info->sata_port_count;
        }
    }
    return 1;
}

int editek_ahci_initialize(vmm_space_t *kernel_space,
                           const editek_ahci_controller_t *controller,
                           editek_ahci_info_t *info) {
    if (!kernel_space || !controller || !info ||
        !controller->abar_physical) return 0;
    for (size_t i = 0; i < sizeof(*info); ++i)
        ((uint8_t *)info)[i] = 0u;
    info->pci = *controller;
    if (!editek_pci_enable_mmio_decode(pci_read_adapter, pci_write_adapter,
                                      0, info->pci.bus, info->pci.device,
                                      info->pci.function))
        return 0;

    volatile uint32_t *abar = 0;
    if (!map_abar(kernel_space, info->pci.abar_physical, &abar)) return 0;

    uint32_t capability2 = abar[AHCI_CAP2 / 4u];
    if (capability2 & AHCI_CAP2_BOH) {
        uint32_t handoff = abar[AHCI_BOHC / 4u];
        abar[AHCI_BOHC / 4u] = handoff | AHCI_BOHC_OOS;
        uint32_t wait;
        for (wait = 0; wait < 1000000u; ++wait) {
            handoff = abar[AHCI_BOHC / 4u];
            if (!(handoff & (AHCI_BOHC_BOS | AHCI_BOHC_BB))) break;
            __asm__ volatile ("pause");
        }
        if (wait == 1000000u) return 0;
    }

    uint32_t ghc = abar[AHCI_GHC / 4u];
    abar[AHCI_GHC / 4u] = ghc | AHCI_GHC_HR;
    uint32_t wait;
    for (wait = 0; wait < 1000000u; ++wait) {
        if (!(abar[AHCI_GHC / 4u] & AHCI_GHC_HR)) break;
        __asm__ volatile ("pause");
    }
    if (wait == 1000000u) return 0;

    abar[AHCI_GHC / 4u] = AHCI_GHC_AE;
    if (!(abar[AHCI_GHC / 4u] & AHCI_GHC_AE)) return 0;

    /* Request staggered spin-up on HBAs that advertise the SSS capability. */
    if (abar[AHCI_CAP / 4u] & AHCI_CAP_SSS) {
        uint32_t implemented = abar[AHCI_PI / 4u];
        for (uint32_t port = 0; port < EDITEK_AHCI_MAX_PORTS; ++port) {
            if (!(implemented & (1u << port))) continue;
            uint32_t base = AHCI_PORT_BASE + port * AHCI_PORT_STRIDE;
            abar[(base + AHCI_PORT_CMD) / 4u] |= AHCI_CMD_SUD;
        }
    }

    if (!editek_ahci_parse_registers(abar, info)) return 0;
    ahci_global_registers = abar;
    return 1;
}


#define AHCI_PORT_TFD 0x20u
#define AHCI_PORT_IS 0x10u
#define AHCI_PORT_SERR 0x30u
#define AHCI_PORT_CI 0x38u
#define AHCI_CMD_ST (1u << 0)
#define AHCI_CMD_FRE (1u << 4)
#define AHCI_CMD_FR (1u << 14)
#define AHCI_CMD_CR (1u << 15)
#define AHCI_TFD_ERR (1u << 0)
#define AHCI_TFD_DRQ (1u << 3)
#define AHCI_TFD_BSY (1u << 7)
#define AHCI_IS_TFES (1u << 30)
#define AHCI_IS_ERROR_MASK ((1u << 30) | (1u << 29) | (1u << 28) | \
                            (1u << 27) | (1u << 26) | (1u << 24))
#define AHCI_CMD_IDENTIFY 0xECu
#define AHCI_CMD_READ_DMA 0xC8u
#define AHCI_CMD_WRITE_DMA 0xCAu
#define AHCI_CMD_READ_DMA_EXT 0x25u
#define AHCI_CMD_WRITE_DMA_EXT 0x35u
#define AHCI_CMD_FLUSH 0xE7u
#define AHCI_CMD_FLUSH_EXT 0xEAu
#define AHCI_DMA_PAGE_BYTES 4096u
#define AHCI_SECTOR_BYTES 512u
#define AHCI_MAX_BATCH_SECTORS 8u

typedef struct __attribute__((packed)) {
    uint16_t flags;
    uint16_t prdt_length;
    uint32_t transferred_bytes;
    uint32_t table_base;
    uint32_t table_base_upper;
    uint32_t reserved[4];
} ahci_command_header_t;

typedef struct __attribute__((packed)) {
    uint32_t data_base;
    uint32_t data_base_upper;
    uint32_t reserved;
    uint32_t byte_count;
} ahci_prdt_entry_t;

typedef struct __attribute__((packed)) {
    uint8_t fis[64];
    uint8_t atapi_command[16];
    uint8_t reserved[48];
    ahci_prdt_entry_t prdt;
} ahci_command_table_t;

typedef struct {
    volatile uint32_t *registers;
    uint64_t command_list_physical;
    uint64_t received_fis_physical;
    uint64_t command_table_physical;
    uint64_t bounce_physical;
    ahci_command_header_t *command_list;
    ahci_command_table_t *command_table;
    uint8_t *bounce;
    uint64_t sectors;
    uint8_t lba48;
    uint8_t prepared;
    uint8_t started;
    uint8_t present;
    uint8_t busy;
} ahci_port_t;

static ahci_port_t ahci_ports[EDITEK_AHCI_MAX_PORTS];
static char ahci_device_names[EDITEK_AHCI_MAX_PORTS][8];

static void ahci_zero(void *buffer, size_t length) {
    uint8_t *bytes = (uint8_t *)buffer;
    for (size_t i = 0; i < length; ++i) bytes[i] = 0u;
}

static void ahci_copy(void *destination, const void *source, size_t length) {
    uint8_t *out = (uint8_t *)destination;
    const uint8_t *in = (const uint8_t *)source;
    for (size_t i = 0; i < length; ++i) out[i] = in[i];
}

int editek_ahci_build_register_fis(uint8_t fis[20], uint8_t command,
                                   uint64_t lba, uint16_t sectors,
                                   int lba48, int identify) {
    if (!fis) return 0;
    for (size_t i = 0; i < 20u; ++i) fis[i] = 0u;
    fis[0] = 0x27u;
    fis[1] = 0x80u;
    fis[2] = command;

    if (identify) {
        if (command != AHCI_CMD_IDENTIFY || lba || sectors) return 0;
        return 1;
    }
    if (command == AHCI_CMD_FLUSH || command == AHCI_CMD_FLUSH_EXT) {
        if (lba || sectors) return 0;
        fis[7] = 0x40u;
        return 1;
    }
    if (!sectors) return 0;
    if (lba48) {
        if (lba >= (1ULL << 48)) return 0;
        fis[4] = (uint8_t)lba;
        fis[5] = (uint8_t)(lba >> 8);
        fis[6] = (uint8_t)(lba >> 16);
        fis[7] = 0x40u;
        fis[8] = (uint8_t)(lba >> 24);
        fis[9] = (uint8_t)(lba >> 32);
        fis[10] = (uint8_t)(lba >> 40);
        fis[12] = (uint8_t)sectors;
        fis[13] = (uint8_t)(sectors >> 8);
    } else {
        if (lba >= 0x10000000ULL || sectors > 255u) return 0;
        fis[4] = (uint8_t)lba;
        fis[5] = (uint8_t)(lba >> 8);
        fis[6] = (uint8_t)(lba >> 16);
        fis[7] = (uint8_t)(0x40u | ((lba >> 24) & 0x0Fu));
        fis[12] = (uint8_t)sectors;
    }
    return 1;
}

int editek_ahci_build_prdt_words(uint32_t words[4], uint64_t physical,
                                 uint32_t byte_count) {
    if (!words || !byte_count || byte_count > AHCI_DMA_PAGE_BYTES ||
        physical > UINT64_MAX - (byte_count - 1u)) return 0;
    words[0] = (uint32_t)physical;
    words[1] = (uint32_t)(physical >> 32);
    words[2] = 0u;
    words[3] = ((byte_count - 1u) & 0x003FFFFFu) | (1u << 31);
    return 1;
}

static int ahci_wait_clear(volatile uint32_t *reg, uint32_t mask) {
    for (uint32_t i = 0; i < 1000000u; ++i) {
        if (!(*reg & mask)) return 1;
        __asm__ volatile ("pause");
    }
    return 0;
}

static int ahci_wait_set(volatile uint32_t *reg, uint32_t mask) {
    for (uint32_t i = 0; i < 1000000u; ++i) {
        if ((*reg & mask) == mask) return 1;
        __asm__ volatile ("pause");
    }
    return 0;
}

static int ahci_stop_engine(ahci_port_t *port) {
    if (!port || !port->registers) return 0;
    volatile uint32_t *command = &port->registers[AHCI_PORT_CMD / 4u];
    *command &= ~AHCI_CMD_ST;
    if (!ahci_wait_clear(command, AHCI_CMD_CR)) return 0;
    *command &= ~AHCI_CMD_FRE;
    return ahci_wait_clear(command, AHCI_CMD_FR);
}

static void ahci_release_page(uint64_t *physical, void **virtual_address) {
    if (*physical) (void)pmm_free_page(*physical);
    *physical = 0;
    *virtual_address = 0;
}

static void ahci_release_port(ahci_port_t *port) {
    if (!port) return;
    /* Never free DMA memory while the controller may still own the engine. */
    if (port->prepared && !ahci_stop_engine(port)) return;
    void *command_list = port->command_list;
    void *received_fis = port->registers
        ? pmm_phys_to_virt(port->received_fis_physical) : 0;
    void *command_table = port->command_table;
    void *bounce = port->bounce;
    ahci_release_page(&port->command_list_physical, &command_list);
    ahci_release_page(&port->received_fis_physical, &received_fis);
    ahci_release_page(&port->command_table_physical, &command_table);
    ahci_release_page(&port->bounce_physical, &bounce);
    ahci_zero(port, sizeof(*port));
}

static int ahci_allocate_page(uint64_t limit, uint64_t *physical,
                              void **virtual_address) {
    *physical = pmm_alloc_page_below(limit);
    if (!*physical) return 0;
    *virtual_address = pmm_phys_to_virt(*physical);
    if (!*virtual_address) {
        (void)pmm_free_page(*physical);
        *physical = 0;
        return 0;
    }
    ahci_zero(*virtual_address, AHCI_DMA_PAGE_BYTES);
    return 1;
}

static int ahci_prepare_port(ahci_port_t *port, volatile uint32_t *registers,
                             uint64_t dma_limit) {
    if (!port || !registers) return 0;
    ahci_zero(port, sizeof(*port));
    port->registers = registers;
    if (!ahci_stop_engine(port)) return 0;

    void *command_list = 0;
    void *received_fis = 0;
    void *command_table = 0;
    void *bounce = 0;
    if (!ahci_allocate_page(dma_limit, &port->command_list_physical,
                            &command_list) ||
        !ahci_allocate_page(dma_limit, &port->received_fis_physical,
                            &received_fis) ||
        !ahci_allocate_page(dma_limit, &port->command_table_physical,
                            &command_table) ||
        !ahci_allocate_page(dma_limit, &port->bounce_physical, &bounce)) {
        port->command_list = (ahci_command_header_t *)command_list;
        port->command_table = (ahci_command_table_t *)command_table;
        port->bounce = (uint8_t *)bounce;
        ahci_release_port(port);
        return 0;
    }

    port->command_list = (ahci_command_header_t *)command_list;
    port->command_table = (ahci_command_table_t *)command_table;
    port->bounce = (uint8_t *)bounce;
    port->command_list[0].table_base =
        (uint32_t)port->command_table_physical;
    port->command_list[0].table_base_upper =
        (uint32_t)(port->command_table_physical >> 32);

    registers[0x00u / 4u] = (uint32_t)port->command_list_physical;
    registers[0x04u / 4u] = (uint32_t)(port->command_list_physical >> 32);
    registers[0x08u / 4u] = (uint32_t)port->received_fis_physical;
    registers[0x0Cu / 4u] = (uint32_t)(port->received_fis_physical >> 32);
    registers[AHCI_PORT_IS / 4u] = 0xFFFFFFFFu;
    registers[AHCI_PORT_SERR / 4u] = 0xFFFFFFFFu;
    port->prepared = 1u;
    return 1;
}

static int ahci_start_engine(ahci_port_t *port) {
    if (!port || !port->prepared) return 0;
    volatile uint32_t *command = &port->registers[AHCI_PORT_CMD / 4u];
    *command |= AHCI_CMD_FRE;
    if (!ahci_wait_set(command, AHCI_CMD_FR)) return 0;
    *command |= AHCI_CMD_ST;
    if (!ahci_wait_set(command, AHCI_CMD_CR)) return 0;
    port->started = 1u;
    return 1;
}

static int ahci_issue(ahci_port_t *port, uint8_t command, uint64_t lba,
                      uint16_t sectors, int write, uint32_t transfer_bytes,
                      int identify) {
    if (!port || !port->started || !port->command_list ||
        !port->command_table || !port->bounce) return 0;
    if (!ahci_wait_clear(&port->registers[AHCI_PORT_CI / 4u], 1u)) return 0;
    volatile uint32_t *tfd = &port->registers[AHCI_PORT_TFD / 4u];
    if (!ahci_wait_clear(tfd, AHCI_TFD_BSY | AHCI_TFD_DRQ)) return 0;

    ahci_command_header_t *header = &port->command_list[0];
    ahci_command_table_t *table = port->command_table;
    ahci_zero(table, sizeof(*table));
    header->flags = (uint16_t)(5u | (write ? (1u << 6) : 0u));
    header->prdt_length = transfer_bytes ? 1u : 0u;
    header->transferred_bytes = 0u;

    uint8_t *fis = table->fis;
    if (!editek_ahci_build_register_fis(fis, command, lba, sectors,
                                        port->lba48, identify))
        return 0;

    if (transfer_bytes) {
        uint32_t prdt_words[4];
        if (!editek_ahci_build_prdt_words(prdt_words,
                                          port->bounce_physical,
                                          transfer_bytes))
            return 0;
        table->prdt.data_base = prdt_words[0];
        table->prdt.data_base_upper = prdt_words[1];
        table->prdt.reserved = prdt_words[2];
        table->prdt.byte_count = prdt_words[3];
    }

    port->registers[AHCI_PORT_IS / 4u] = 0xFFFFFFFFu;
    port->registers[AHCI_PORT_SERR / 4u] = 0xFFFFFFFFu;
    __asm__ volatile ("mfence" ::: "memory");
    port->registers[AHCI_PORT_CI / 4u] = 1u;
    for (uint32_t wait = 0; wait < 10000000u; ++wait) {
        if (!(port->registers[AHCI_PORT_CI / 4u] & 1u)) {
            __asm__ volatile ("mfence" ::: "memory");
            if (port->registers[AHCI_PORT_IS / 4u] & AHCI_IS_ERROR_MASK)
                return 0;
            if (port->registers[AHCI_PORT_SERR / 4u] != 0u ||
                (*tfd & AHCI_TFD_ERR)) return 0;
            return 1;
        }
        if (port->registers[AHCI_PORT_IS / 4u] & AHCI_IS_ERROR_MASK)
            return 0;
        __asm__ volatile ("pause");
    }
    return 0;
}

static int ahci_identify(ahci_port_t *port) {
    if (!ahci_issue(port, AHCI_CMD_IDENTIFY, 0u, 0u, 0, AHCI_SECTOR_BYTES, 1))
        return 0;
    const uint16_t *words = (const uint16_t *)port->bounce;
    if (!(words[49] & (1u << 9))) return 0;
    uint16_t command_sets = words[83];
    uint64_t sectors28 = (uint32_t)words[60] |
                         ((uint64_t)words[61] << 16);
    uint64_t sectors48 = (uint64_t)words[100] |
                         ((uint64_t)words[101] << 16) |
                         ((uint64_t)words[102] << 32) |
                         ((uint64_t)words[103] << 48);
    int lba48 = (command_sets & 0xC000u) == 0x4000u &&
                (command_sets & (1u << 10));
    if (lba48 && sectors48 && sectors48 <= (1ULL << 48)) {
        port->lba48 = 1u;
        port->sectors = sectors48;
    } else if (sectors28 && sectors28 <= 0x10000000ULL) {
        port->lba48 = 0u;
        port->sectors = sectors28;
    } else {
        return 0;
    }
    return port->sectors != 0u;
}

static int ahci_block_transfer(block_device_t *device, uint64_t lba,
                               uint32_t count, void *buffer, int write) {
    ahci_port_t *port = device ? (ahci_port_t *)device->context : 0;
    if (!port || !port->present || !buffer || !count ||
        lba >= port->sectors || (uint64_t)count > port->sectors - lba)
        return 0;
    if (__atomic_test_and_set(&port->busy, __ATOMIC_ACQUIRE)) return 0;

    uint8_t *bytes = (uint8_t *)buffer;
    uint32_t remaining = count;
    int success = 1;
    while (remaining) {
        uint32_t batch = remaining > AHCI_MAX_BATCH_SECTORS
            ? AHCI_MAX_BATCH_SECTORS : remaining;
        uint32_t transfer_bytes = batch * AHCI_SECTOR_BYTES;
        if (write) ahci_copy(port->bounce, bytes, transfer_bytes);
        uint8_t command = port->lba48
            ? (write ? AHCI_CMD_WRITE_DMA_EXT : AHCI_CMD_READ_DMA_EXT)
            : (write ? AHCI_CMD_WRITE_DMA : AHCI_CMD_READ_DMA);
        if (!ahci_issue(port, command, lba, (uint16_t)batch, write,
                        transfer_bytes, 0)) {
            success = 0;
            break;
        }
        if (!write) ahci_copy(bytes, port->bounce, transfer_bytes);
        bytes += transfer_bytes;
        lba += batch;
        remaining -= batch;
    }
    __atomic_clear(&port->busy, __ATOMIC_RELEASE);
    return success;
}

static int ahci_block_read(block_device_t *device, uint64_t lba,
                           uint32_t count, void *buffer) {
    return ahci_block_transfer(device, lba, count, buffer, 0);
}

static int ahci_block_write(block_device_t *device, uint64_t lba,
                            uint32_t count, const void *buffer) {
    return ahci_block_transfer(device, lba, count, (void *)buffer, 1);
}

static int ahci_block_flush(block_device_t *device) {
    ahci_port_t *port = device ? (ahci_port_t *)device->context : 0;
    if (!port || !port->present) return 0;
    if (__atomic_test_and_set(&port->busy, __ATOMIC_ACQUIRE)) return 0;
    int success = ahci_issue(port,
        port->lba48 ? AHCI_CMD_FLUSH_EXT : AHCI_CMD_FLUSH,
        0u, 0u, 0, 0u, 0);
    __atomic_clear(&port->busy, __ATOMIC_RELEASE);
    return success;
}

size_t editek_ahci_start_storage(editek_ahci_info_t *info,
                                 block_device_t *devices, size_t capacity) {
    if (!info || !ahci_global_registers || !devices || !capacity) return 0;
    editek_ahci_info_t current = *info;
    if (!editek_ahci_parse_registers(ahci_global_registers, &current))
        return 0;
    *info = current;
    size_t prepared_count = 0u;
    uint64_t dma_limit = current.supports_64bit_dma
        ? PMM_MAX_PHYS_BYTES : 0x100000000ULL;

    for (uint32_t index = 0; index < EDITEK_AHCI_MAX_PORTS &&
         prepared_count < capacity; ++index) {
        if (!(current.sata_ports & (1u << index))) continue;
        volatile uint32_t *registers = ahci_global_registers +
            (AHCI_PORT_BASE + index * AHCI_PORT_STRIDE) / 4u;
        if (ahci_prepare_port(&ahci_ports[index], registers, dma_limit))
            ++prepared_count;
    }
    if (!prepared_count) return 0;

    if (!editek_pci_enable_bus_master(pci_read_adapter, pci_write_adapter,
                                      0, current.pci.bus, current.pci.device,
                                      current.pci.function)) {
        for (size_t i = 0; i < EDITEK_AHCI_MAX_PORTS; ++i)
            if (ahci_ports[i].prepared) ahci_release_port(&ahci_ports[i]);
        return 0;
    }

    size_t found = 0u;
    for (uint32_t index = 0; index < EDITEK_AHCI_MAX_PORTS &&
         found < capacity; ++index) {
        ahci_port_t *port = &ahci_ports[index];
        if (!port->prepared) continue;
        if (!ahci_start_engine(port) || !ahci_identify(port)) {
            ahci_release_port(port);
            continue;
        }
        port->present = 1u;
        char *name = ahci_device_names[index];
        name[0] = 'A'; name[1] = 'H'; name[2] = 'C'; name[3] = 'I';
        name[4] = (char)('0' + (index / 10u));
        name[5] = (char)('0' + (index % 10u));
        name[6] = 0;
        devices[found].name = name;
        devices[found].sector_count = port->sectors;
        devices[found].read = ahci_block_read;
        devices[found].write = ahci_block_write;
        devices[found].flush = ahci_block_flush;
        devices[found].context = port;
        ++found;
    }
    return found;
}
