#ifndef EDITEK_AHCI_H
#define EDITEK_AHCI_H

#include <stdint.h>
#include "ahci_probe.h"
#include "paging.h"
#include "blockdev.h"

#define EDITEK_AHCI_MAX_PORTS 32u

typedef struct {
    editek_ahci_controller_t pci;
    uint32_t version;
    uint32_t capability;
    uint32_t capability2;
    uint32_t ports_implemented;
    uint32_t sata_ports;
    uint8_t implemented_port_count;
    uint8_t sata_port_count;
    uint8_t supports_64bit_dma;
} editek_ahci_info_t;

/* Pure builders used by the DMA engine and host-side regression tests. */
int editek_ahci_build_register_fis(uint8_t fis[20], uint8_t command,
                                   uint64_t lba, uint16_t sectors,
                                   int lba48, int identify);
int editek_ahci_build_prdt_words(uint32_t words[4], uint64_t physical,
                                 uint32_t byte_count);

/* Parse an already mapped AHCI register block without modifying it. */
int editek_ahci_parse_registers(const volatile uint32_t *abar,
                                editek_ahci_info_t *info);

/* Take ownership, enable AHCI mode, and enumerate attached SATA links.
 * This maps MMIO but deliberately does not enable DMA or issue disk I/O.
 */
int editek_ahci_initialize(vmm_space_t *kernel_space,
                           const editek_ahci_controller_t *controller,
                           editek_ahci_info_t *info);

/* Enable DMA, initialize SATA ports, and expose identified disks as block devices. */
size_t editek_ahci_start_storage(const editek_ahci_info_t *info,
                                 block_device_t *devices, size_t capacity);

#endif
