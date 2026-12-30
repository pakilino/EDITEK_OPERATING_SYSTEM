#include "pci.h"
#include <stddef.h>
#if defined(__x86_64__)
static void out32(uint16_t port, uint32_t value) {
    __asm__ volatile("outl %0, %1" :: "a"(value), "Nd"(port));
}
static uint32_t in32(uint16_t port) {
    uint32_t value;
    __asm__ volatile("inl %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}
uint32_t editek_pci_config_read32(uint8_t bus, uint8_t device,
                                  uint8_t function, uint8_t offset) {
    if (device >= 32 || function >= 8 || (offset & 3u)) return 0xffffffffu;
    uint32_t address = 0x80000000u | ((uint32_t)bus << 16) |
                       ((uint32_t)device << 11) | ((uint32_t)function << 8) |
                       (offset & 0xfcu);
    out32(0xcf8, address);
    return in32(0xcfc);
}
int editek_pci_config_write32(uint8_t bus, uint8_t device,
                               uint8_t function, uint8_t offset,
                               uint32_t value) {
    if (device >= 32 || function >= 8 || (offset & 3u)) return 0;
    uint32_t address = 0x80000000u | ((uint32_t)bus << 16) |
                       ((uint32_t)device << 11) | ((uint32_t)function << 8) |
                       (offset & 0xfcu);
    out32(0xcf8, address);
    out32(0xcfc, value);
    return 1;
}
#else
uint32_t editek_pci_config_read32(uint8_t bus, uint8_t device,
                                  uint8_t function, uint8_t offset) {
    (void)bus; (void)device; (void)function; (void)offset;
    return 0xffffffffu;
}
int editek_pci_config_write32(uint8_t bus, uint8_t device,
                              uint8_t function, uint8_t offset,
                              uint32_t value) {
    (void)bus; (void)device; (void)function; (void)offset; (void)value;
    return 0;
}
#endif
static uint32_t read32(editek_pci_read_fn read, void *ctx,
                       uint8_t bus, uint8_t dev, uint8_t fn, uint8_t off) {
    return read(ctx, bus, dev, fn, off);
}
static int scan_function(editek_pci_read_fn read, void *rctx,
                         editek_pci_visit_fn visit, void *vctx,
                         uint8_t bus, uint8_t dev, uint8_t fn) {
    uint32_t id = read32(read,rctx,bus,dev,fn,0x00);
    uint16_t vendor = (uint16_t)id;
    if (vendor == 0xffffu || vendor == 0) return 0;
    uint32_t classreg = read32(read,rctx,bus,dev,fn,0x08);
    uint32_t command = read32(read,rctx,bus,dev,fn,0x04);
    uint32_t hdr = read32(read,rctx,bus,dev,fn,0x0c);
    uint32_t intr = read32(read,rctx,bus,dev,fn,0x3c);
    editek_pci_device_t item = {0};
    item.bus=bus; item.device=dev; item.function=fn;
    item.vendor_id=vendor; item.device_id=(uint16_t)(id>>16);
    item.command=(uint16_t)command; item.status=(uint16_t)(command>>16);
    item.revision=(uint8_t)classreg;
    item.programming_interface=(uint8_t)(classreg>>8);
    item.subclass=(uint8_t)(classreg>>16);
    item.class_code=(uint8_t)(classreg>>24);
    item.header_type=(uint8_t)(hdr>>16);
    item.interrupt_line=(uint8_t)intr; item.interrupt_pin=(uint8_t)(intr>>8);
    unsigned bars=(item.header_type&0x7fu)==0 ? 6u :
                  (item.header_type&0x7fu)==1 ? 2u : 0u;
    for(unsigned i=0;i<bars;i++)
        item.bars[i]=read32(read,rctx,bus,dev,fn,(uint8_t)(0x10u+i*4u));
    return visit(vctx,&item);
}
size_t editek_pci_enumerate(editek_pci_read_fn read, void *rctx,
                            editek_pci_visit_fn visit, void *vctx) {
    if(!read||!visit) return 0;
    size_t found=0;
    for(unsigned bus=0;bus<256;bus++) {
        for(unsigned dev=0;dev<32;dev++) {
            uint32_t id=read32(read,rctx,(uint8_t)bus,(uint8_t)dev,0,0);
            if((uint16_t)id==0xffffu || (uint16_t)id==0) continue;
            uint32_t hdr=read32(read,rctx,(uint8_t)bus,(uint8_t)dev,0,0x0c);
            unsigned functions=(hdr&(1u<<23))?8u:1u;
            for(unsigned fn=0;fn<functions;fn++) {
                if(scan_function(read,rctx,visit,vctx,(uint8_t)bus,
                                 (uint8_t)dev,(uint8_t)fn)) ++found;
            }
        }
    }
    return found;
}

static int pci_set_command_bits(editek_pci_read_fn read_config,
                                editek_pci_write_fn write_config,
                                void *context, uint8_t bus, uint8_t device,
                                uint8_t function, uint16_t bits) {
    if (!read_config || !write_config || device >= 32u || function >= 8u)
        return 0;
    uint32_t command_status = read_config(context, bus, device, function, 0x04u);
    if (command_status == 0xFFFFFFFFu) return 0;
    uint32_t command = (command_status & 0xFFFFu) | bits;
    /* Write zero to the status half: PCI status bits are write-one-to-clear. */
    if (!write_config(context, bus, device, function, 0x04u, command))
        return 0;
    uint32_t verify = read_config(context, bus, device, function, 0x04u);
    return verify != 0xFFFFFFFFu && (verify & bits) == bits;
}

int editek_pci_enable_mmio_decode(editek_pci_read_fn read_config,
                                  editek_pci_write_fn write_config,
                                  void *context, uint8_t bus,
                                  uint8_t device, uint8_t function) {
    return pci_set_command_bits(read_config, write_config, context, bus,
                                device, function, 0x0002u);
}

int editek_pci_enable_bus_master(editek_pci_read_fn read_config,
                                 editek_pci_write_fn write_config,
                                 void *context, uint8_t bus,
                                 uint8_t device, uint8_t function) {
    return pci_set_command_bits(read_config, write_config, context, bus,
                                device, function, 0x0004u);
}

int editek_pci_enable_mmio_bus_master(editek_pci_read_fn read_config,
                                      editek_pci_write_fn write_config,
                                      void *context, uint8_t bus,
                                      uint8_t device, uint8_t function) {
    return pci_set_command_bits(read_config, write_config, context, bus,
                                device, function, 0x0006u);
}
