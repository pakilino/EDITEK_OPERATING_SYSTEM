#include "ahci.h"

#include "pci.h"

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
#define AHCI_SSTS_IPM_ACTIVE 0x0100u
#define AHCI_SIG_ATA 0x00000101u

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

static void ahci_mmio_invalidate(void *context, uint64_t address) {
    (void)context;
    __asm__ volatile ("invlpg (%0)" :: "r"((void *)(uintptr_t)address)
                      : "memory");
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
        if ((sata_status & AHCI_SSTS_DET_MASK) == 3u &&
            (sata_status & AHCI_SSTS_IPM_MASK) == AHCI_SSTS_IPM_ACTIVE &&
            signature == AHCI_SIG_ATA) {
            info->sata_ports |= bit;
            ++info->sata_port_count;
        }
    }
    return 1;
}

int editek_ahci_initialize(vmm_space_t *kernel_space,
                           editek_ahci_info_t *info) {
    if (!kernel_space || !info) return 0;
    for (size_t i = 0; i < sizeof(*info); ++i)
        ((uint8_t *)info)[i] = 0u;

    if (!editek_ahci_probe(&info->pci)) return 0;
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
    if (!editek_ahci_parse_registers(abar, info)) return 0;
    return 1;
}
