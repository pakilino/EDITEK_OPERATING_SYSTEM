#include "ahci.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

void boot_diag(const char *message) { (void)message; }

#define REGISTER_DWORDS (0x1100u / 4u)
#define PORT_BASE(p) (0x100u / 4u + (p) * (0x80u / 4u))

int main(void) {
    static uint32_t registers[REGISTER_DWORDS];
    editek_ahci_info_t info;
    memset(registers, 0, sizeof(registers));
    memset(&info, 0xA5, sizeof(info));

    registers[0x00u / 4u] = (1u << 31) | (3u << 8) | 0x1Fu;
    registers[0x10u / 4u] = 0x00010300u;
    registers[0x24u / 4u] = 1u;
    registers[0x0Cu / 4u] = (1u << 0) | (1u << 2) | (1u << 31);

    registers[PORT_BASE(0) + 0x28u / 4u] = 0x103u;
    registers[PORT_BASE(0) + 0x24u / 4u] = 0x00000101u;
    registers[PORT_BASE(2) + 0x28u / 4u] = 0x103u;
    registers[PORT_BASE(2) + 0x24u / 4u] = 0xEB140101u;
    registers[PORT_BASE(31) + 0x28u / 4u] = 0x101u;
    registers[PORT_BASE(31) + 0x24u / 4u] = 0x00000101u;

    assert(editek_ahci_parse_registers(registers, &info));
    assert(info.version == 0x00010300u);
    assert(info.supports_64bit_dma == 1u);
    assert(info.implemented_port_count == 3u);
    assert(info.sata_port_count == 1u);
    assert(info.sata_ports == 1u);
    assert(!editek_ahci_parse_registers(0, &info));
    assert(!editek_ahci_parse_registers(registers, 0));

    puts("EDITEK AHCI CONTROLLER REGISTER TEST: PASS");
    return 0;
}
