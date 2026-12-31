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

    uint64_t mapped_base = 0, mapped_length = 0;
    assert(editek_ahci_abar_mapping_preflight(
        0xFEBF0000u, 0xffff800000100000ull, EDI_AHCI_MMIO_MIN_SIZE,
        &mapped_base, &mapped_length));
    assert(mapped_base == 0xFEBF0000u);
    assert(mapped_length == 0x2000u);
    assert(editek_ahci_abar_mapping_preflight(
        0xFEBF0000u, 0xffff800000100000ull, 0x2000u,
        &mapped_base, &mapped_length));
    assert(!editek_ahci_abar_mapping_preflight(
        0xFEBF0000u, 0xffff800000100001ull, EDI_AHCI_MMIO_MIN_SIZE,
        &mapped_base, &mapped_length)); /* unaligned virtual address */
    assert(!editek_ahci_abar_mapping_preflight(
        0xFEBF0000u, 0xffff800000100000ull, 0x1000u,
        &mapped_base, &mapped_length)); /* undersized HBA window */
    assert(!editek_ahci_abar_mapping_preflight(
        0xFEBF0000u, 0x0000800000000000ull, EDI_AHCI_MMIO_MIN_SIZE,
        &mapped_base, &mapped_length)); /* non-canonical address */
    assert(!editek_ahci_abar_mapping_preflight(
        0xFFFFF000u, 0xffff800000100000ull, 0x2000u,
        &mapped_base, &mapped_length)); /* range crosses 4 GiB */
    uint64_t unchanged_base = 0x1234u, unchanged_length = 0x5678u;
    assert(!editek_ahci_abar_mapping_preflight(
        0u, 0xffff800000100000ull, EDI_AHCI_MMIO_MIN_SIZE,
        &unchanged_base, &unchanged_length));
    assert(unchanged_base == 0x1234u && unchanged_length == 0x5678u);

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
    assert(editek_ahci_port_link_active(0x00000103u));
    assert(!editek_ahci_port_link_active(0x00000003u)); /* interface not active */
    assert(!editek_ahci_port_link_active(0x00000101u)); /* no device */
    assert(editek_ahci_port_device_type(0x00000103u, EDI_AHCI_SIG_SATA) ==
           EDI_AHCI_DEVICE_SATA);
    assert(editek_ahci_port_device_type(0x00000103u, EDI_AHCI_SIG_ATAPI) ==
           EDI_AHCI_DEVICE_ATAPI);
    assert(editek_ahci_port_device_type(0x00000103u, EDI_AHCI_SIG_SEMB) ==
           EDI_AHCI_DEVICE_SEMB);
    assert(editek_ahci_port_device_type(0x00000103u, EDI_AHCI_SIG_PM) ==
           EDI_AHCI_DEVICE_PORT_MULTIPLIER);
    assert(editek_ahci_port_device_type(0x00000103u, 0xdeadbeefu) ==
           EDI_AHCI_DEVICE_UNKNOWN);
    assert(editek_ahci_port_device_type(0x00000003u, EDI_AHCI_SIG_SATA) ==
           EDI_AHCI_DEVICE_NONE);
    assert(editek_ahci_port_index_valid(3u, 0x05u, 0u));
    assert(!editek_ahci_port_index_valid(3u, 0x05u, 1u));
    assert(editek_ahci_port_index_valid(3u, 0x05u, 2u));
    assert(!editek_ahci_port_index_valid(3u, 0x05u, 3u));
    assert(editek_ahci_implemented_port_count(3u, 0x0fu) == 4u);
    puts("AHCI capability and port-discovery tests passed");
    return 0;
}
