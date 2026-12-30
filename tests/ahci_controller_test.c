#include "ahci.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

void boot_diag(const char *message) { (void)message; }

#define REGISTER_DWORDS (0x1100u / 4u)
#define PORT_BASE(p) (0x100u / 4u + (p) * (0x80u / 4u))

static void test_register_fis_builders(void) {
    uint8_t fis[20];

    assert(editek_ahci_build_register_fis(
        fis, 0x25u, 0x123456789ABCu, 8u, 1, 0));
    assert(fis[0] == 0x27u && fis[1] == 0x80u && fis[2] == 0x25u);
    assert(fis[4] == 0xBCu && fis[5] == 0x9Au && fis[6] == 0x78u);
    assert(fis[7] == 0x40u && fis[8] == 0x56u &&
           fis[9] == 0x34u && fis[10] == 0x12u);
    assert(fis[12] == 8u && fis[13] == 0u);

    assert(editek_ahci_build_register_fis(
        fis, 0xC8u, 0x0ABCDEF0u, 4u, 0, 0));
    assert(fis[4] == 0xF0u && fis[5] == 0xDEu && fis[6] == 0xBCu);
    assert(fis[7] == 0x4Au && fis[12] == 4u && fis[13] == 0u);

    assert(editek_ahci_build_register_fis(fis, 0xECu, 0u, 0u, 0, 1));
    assert(fis[2] == 0xECu && fis[7] == 0u);
    assert(editek_ahci_build_register_fis(fis, 0xEAu, 0u, 0u, 1, 0));
    assert(fis[7] == 0x40u);

    assert(!editek_ahci_build_register_fis(
        fis, 0x25u, 1ULL << 48, 1u, 1, 0));
    assert(!editek_ahci_build_register_fis(
        fis, 0xC8u, 1ULL << 28, 1u, 0, 0));
    assert(!editek_ahci_build_register_fis(
        fis, 0xC8u, 0u, 256u, 0, 0));
    assert(!editek_ahci_build_register_fis(
        fis, 0xECu, 1u, 0u, 0, 1));
}

static void test_prdt_builder(void) {
    uint32_t words[4] = {0};
    assert(editek_ahci_build_prdt_words(
        words, 0x12345678000ULL, 4096u));
    assert(words[0] == 0x45678000u);
    assert(words[1] == 0x123u);
    assert(words[2] == 0u);
    assert(words[3] == 0x80000FFFu);
    assert(!editek_ahci_build_prdt_words(words, 0x1000u, 0u));
    assert(!editek_ahci_build_prdt_words(words, 0x1000u, 4097u));
    assert(!editek_ahci_build_prdt_words(words, UINT64_MAX - 1u, 8u));
}

int main(void) {
    static uint32_t registers[REGISTER_DWORDS];
    editek_ahci_info_t info;
    memset(registers, 0, sizeof(registers));
    memset(&info, 0xA5, sizeof(info));

    registers[0x00u / 4u] = (1u << 31) | (3u << 8) | 0x1Fu;
    registers[0x10u / 4u] = 0x00010300u;
    registers[0x24u / 4u] = 1u;
    registers[0x0Cu / 4u] = (1u << 0) | (1u << 2) | (1u << 3) | (1u << 31);

    registers[PORT_BASE(0) + 0x28u / 4u] = 0x103u;
    registers[PORT_BASE(0) + 0x24u / 4u] = 0x00000101u;
    registers[PORT_BASE(2) + 0x28u / 4u] = 0x103u;
    registers[PORT_BASE(2) + 0x24u / 4u] = 0xEB140101u;
    registers[PORT_BASE(3) + 0x28u / 4u] = 0x603u; /* slumber */
    registers[PORT_BASE(3) + 0x24u / 4u] = 0x00000101u;
    registers[PORT_BASE(31) + 0x28u / 4u] = 0x101u;
    registers[PORT_BASE(31) + 0x24u / 4u] = 0x00000101u;

    assert(editek_ahci_parse_registers(registers, &info));
    assert(info.version == 0x00010300u);
    assert(info.supports_64bit_dma == 1u);
    assert(info.implemented_port_count == 4u);
    assert(info.sata_port_count == 2u);
    assert(info.sata_ports == ((1u << 0) | (1u << 3)));
    assert(!editek_ahci_parse_registers(0, &info));
    assert(!editek_ahci_parse_registers(registers, 0));

    test_register_fis_builders();
    test_prdt_builder();
    puts("EDITEK AHCI CONTROLLER REGISTER TEST: PASS");
    return 0;
}
