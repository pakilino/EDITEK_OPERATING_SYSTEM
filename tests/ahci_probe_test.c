#include "ahci_probe.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef struct { uint32_t cfg[256][32][8][16]; } mock_pci_t;

static uint32_t mock_read(void *context, uint8_t bus, uint8_t device,
                          uint8_t function, uint8_t offset) {
    mock_pci_t *mock = (mock_pci_t *)context;
    return mock->cfg[bus][device][function][offset / 4u];
}

static void add_device(mock_pci_t *mock, uint8_t bus, uint8_t device,
                       uint16_t vendor, uint16_t product,
                       uint8_t class_code, uint8_t subclass,
                       uint8_t prog_if, uint32_t bar5) {
    mock->cfg[bus][device][0][0] = (uint32_t)vendor | ((uint32_t)product << 16);
    mock->cfg[bus][device][0][2] = ((uint32_t)class_code << 24) |
                                    ((uint32_t)subclass << 16) |
                                    ((uint32_t)prog_if << 8);
    mock->cfg[bus][device][0][3] = 0;
    mock->cfg[bus][device][0][9] = bar5;
}

int main(void) {
    static mock_pci_t mock;
    editek_ahci_controller_t found;

    /* A SATA controller using AHCI with a valid 32-bit MMIO BAR5. */
    add_device(&mock, 0, 3, 0x8086, 0x2922, 0x01, 0x06, 0x01,
               0xfebf0000u);
    assert(editek_ahci_find_controller(mock_read, &mock, &found));
    assert(found.bus == 0 && found.device == 3 && found.function == 0);
    assert(found.vendor_id == 0x8086 && found.device_id == 0x2922);
    assert(found.abar_physical == 0xfebf0000ULL);

    /* IDE/AHCI-disabled SATA controllers must not be mistaken for AHCI. */
    memset(&mock, 0, sizeof(mock));
    add_device(&mock, 0, 4, 0x1234, 0x5678, 0x01, 0x06, 0x00,
               0xfebf1000u);
    assert(!editek_ahci_find_controller(mock_read, &mock, &found));
    assert(found.abar_physical == 0);

    /* Reject I/O BARs, reserved/64-bit BAR encodings and zero BARs. */
    memset(&mock, 0, sizeof(mock));
    add_device(&mock, 0, 5, 0x1234, 0x0001, 0x01, 0x06, 0x01, 0x00001001u);
    assert(!editek_ahci_find_controller(mock_read, &mock, &found));
    memset(&mock, 0, sizeof(mock));
    add_device(&mock, 0, 5, 0x1234, 0x0001, 0x01, 0x06, 0x01, 0x00001004u);
    assert(!editek_ahci_find_controller(mock_read, &mock, &found));
    memset(&mock, 0, sizeof(mock));
    add_device(&mock, 0, 5, 0x1234, 0x0001, 0x01, 0x06, 0x01, 0);
    assert(!editek_ahci_find_controller(mock_read, &mock, &found));

    assert(!editek_ahci_find_controller(NULL, &mock, &found));
    assert(!editek_ahci_find_controller(mock_read, &mock, NULL));
    puts("AHCI controller discovery tests passed");
    return 0;
}
