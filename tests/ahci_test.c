#include "ahci.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>

int main(void) {
    uint64_t abar = 0;
    assert(editek_ahci_decode_abar(0xFEBF0000u, &abar));
    assert(abar == 0xFEBF0000u);
    assert(editek_ahci_decode_abar(0xFEBF0008u, &abar));
    assert(abar == 0xFEBF0000u);
    assert(!editek_ahci_decode_abar(0u, &abar));
    assert(!editek_ahci_decode_abar(0x00001001u, &abar)); /* I/O BAR */
    assert(!editek_ahci_decode_abar(0x00001002u, &abar)); /* below-1MiB BAR */
    assert(!editek_ahci_decode_abar(0x00001004u, &abar)); /* 64-bit BAR */
    assert(!editek_ahci_decode_abar(0x00001006u, &abar)); /* reserved memory type */
    assert(!editek_ahci_decode_abar(0x00001000u, 0));

    assert(EDI_AHCI_MMIO_MIN_SIZE == 0x1100u);
    assert(editek_ahci_cap_port_count(0u) == 1u);
    assert(editek_ahci_cap_port_count(31u) == 32u);
    assert(editek_ahci_cap_command_slots(0u) == 1u);
    assert(editek_ahci_cap_command_slots(7u << 8) == 8u);
    assert(editek_ahci_has_64bit_dma(EDI_AHCI_CAP_S64A));
    assert(!editek_ahci_has_64bit_dma(0));
    assert(editek_ahci_has_ncq(EDI_AHCI_CAP_SNCQ));
    assert(!editek_ahci_has_ncq(0));
    assert(editek_ahci_port_implemented(0x80000001u, 0));
    assert(editek_ahci_port_implemented(0x80000001u, 31));
    assert(!editek_ahci_port_implemented(0x80000001u, 1));
    assert(!editek_ahci_port_implemented(0xFFFFFFFFu, 32));
    puts("AHCI capability parsing tests passed");
    return 0;
}
