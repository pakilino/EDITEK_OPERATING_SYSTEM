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
static void out16(uint16_t port, uint16_t value) {
    __asm__ volatile("outw %0, %1" :: "a"(value), "Nd"(port));
}
static uint16_t in16(uint16_t port) {
    uint16_t value;
    __asm__ volatile("inw %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}
static int valid_config16(uint8_t device, uint8_t function, uint8_t offset) {
    return device < 32u && function < 8u && offset <= 0xfeu &&
           (offset & 1u) == 0u;
}
static void select_config(uint8_t bus, uint8_t device, uint8_t function,
                          uint8_t offset) {
    uint32_t address = 0x80000000u | ((uint32_t)bus << 16) |
                       ((uint32_t)device << 11) | ((uint32_t)function << 8) |
                       ((uint32_t)offset & 0xfcu);
    out32(0xcf8, address);
}
uint32_t editek_pci_config_read32(uint8_t bus, uint8_t device,
                                  uint8_t function, uint8_t offset) {
    if (device >= 32u || function >= 8u || (offset & 3u)) return 0xffffffffu;
    select_config(bus, device, function, offset);
    return in32(0xcfc);
}
uint16_t editek_pci_config_read16(uint8_t bus, uint8_t device,
                                  uint8_t function, uint8_t offset) {
    if (!valid_config16(device, function, offset)) return 0xffffu;
    select_config(bus, device, function, offset);
    return in16((uint16_t)(0xcfcu + (offset & 2u)));
}
int editek_pci_config_write16(uint8_t bus, uint8_t device, uint8_t function,
                              uint8_t offset, uint16_t value) {
    if (!valid_config16(device, function, offset)) return 0;
    select_config(bus, device, function, offset);
    out16((uint16_t)(0xcfcu + (offset & 2u)), value);
    return 1;
}
#else
uint32_t editek_pci_config_read32(uint8_t bus, uint8_t device,
                                  uint8_t function, uint8_t offset) {
    (void)bus; (void)device; (void)function; (void)offset;
    return 0xffffffffu;
}
uint16_t editek_pci_config_read16(uint8_t bus, uint8_t device,
                                  uint8_t function, uint8_t offset) {
    (void)bus; (void)device; (void)function; (void)offset;
    return 0xffffu;
}
int editek_pci_config_write16(uint8_t bus, uint8_t device, uint8_t function,
                              uint8_t offset, uint16_t value) {
    (void)bus; (void)device; (void)function; (void)offset; (void)value;
    return 0;
}
#endif
int editek_pci_enable_memory_space(editek_pci_read16_fn read_config,
                                   editek_pci_write16_fn write_config,
                                   void *context, uint8_t bus, uint8_t device,
                                   uint8_t function) {
    if (!read_config || !write_config || device >= 32u || function >= 8u)
        return 0;
    uint16_t command = read_config(context, bus, device, function, 0x04u);
    if (command == 0xffffu) return 0;
    uint16_t updated = editek_pci_command_enable_memory_space(command);
    if (updated != command &&
        !write_config(context, bus, device, function, 0x04u, updated))
        return 0;
    return editek_pci_command_memory_space_enabled(
        read_config(context, bus, device, function, 0x04u));
}

static int pci_update_bus_master(editek_pci_read16_fn read_config,
                                 editek_pci_write16_fn write_config,
                                 void *context, uint8_t bus, uint8_t device,
                                 uint8_t function, int enable) {
    if (!read_config || !write_config || device >= 32u || function >= 8u)
        return 0;
    uint16_t command = read_config(context, bus, device, function, 0x04u);
    if (command == 0xffffu) return 0;
    uint16_t updated = enable
        ? editek_pci_command_enable_bus_master(command)
        : editek_pci_command_disable_bus_master(command);
    if (updated != command &&
        !write_config(context, bus, device, function, 0x04u, updated))
        return 0;
    uint16_t verified = read_config(context, bus, device, function, 0x04u);
    return verified != 0xffffu &&
        editek_pci_command_bus_master_enabled(verified) == (enable != 0);
}

int editek_pci_enable_bus_master(editek_pci_read16_fn read_config,
                                 editek_pci_write16_fn write_config,
                                 void *context, uint8_t bus, uint8_t device,
                                 uint8_t function) {
    return pci_update_bus_master(read_config, write_config, context, bus,
                                 device, function, 1);
}

int editek_pci_disable_bus_master(editek_pci_read16_fn read_config,
                                  editek_pci_write16_fn write_config,
                                  void *context, uint8_t bus, uint8_t device,
                                  uint8_t function) {
    return pci_update_bus_master(read_config, write_config, context, bus,
                                 device, function, 0);
}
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
