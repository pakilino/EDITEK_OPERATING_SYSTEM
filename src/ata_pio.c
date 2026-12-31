#include "ata_pio.h"
#include <stdint.h>

#define ATA_PRIMARY_IO 0x1F0
#define ATA_PRIMARY_CTRL 0x3F6
#define ATA_SECONDARY_IO 0x170
#define ATA_SECONDARY_CTRL 0x376

#define ATA_REG_DATA       0
#define ATA_REG_ERROR      1
#define ATA_REG_FEATURES   1
#define ATA_REG_SECCOUNT0  2
#define ATA_REG_LBA0       3
#define ATA_REG_LBA1       4
#define ATA_REG_LBA2       5
#define ATA_REG_HDDEVSEL   6
#define ATA_REG_COMMAND    7
#define ATA_REG_STATUS     7

#define ATA_CMD_IDENTIFY   0xEC
#define ATA_CMD_READ_PIO   0x20
#define ATA_CMD_WRITE_PIO  0x30
#define ATA_CMD_CACHE_FLUSH 0xE7
#define ATA_CMD_READ_PIO_EXT 0x24
#define ATA_CMD_WRITE_PIO_EXT 0x34
#define ATA_CMD_CACHE_FLUSH_EXT 0xEA

#define ATA_SR_ERR  0x01
#define ATA_SR_DRQ  0x08
#define ATA_SR_DF   0x20
#define ATA_SR_BSY  0x80

typedef struct {
    uint16_t io;
    uint16_t control;
    uint8_t drive;
    uint8_t present;
    uint8_t lba48;
    uint8_t flush_supported;
    uint8_t flush_ext;
    uint8_t write_cache_may_be_enabled;
    uint64_t sectors;
    char model[41];
} ata_device_t;

static ata_device_t detected[ATA_PIO_MAX_DEVICES];

static inline void outb(uint16_t port, uint8_t value) {
    __asm__ volatile ("outb %0, %1" :: "a"(value), "Nd"(port));
}
static inline uint8_t inb(uint16_t port) {
    uint8_t value;
    __asm__ volatile ("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}
static inline uint16_t inw(uint16_t port) {
    uint16_t value;
    __asm__ volatile ("inw %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}
static inline void outw(uint16_t port, uint16_t value) {
    __asm__ volatile ("outw %0, %1" :: "a"(value), "Nd"(port));
}
static void io_delay(uint16_t control) {
    (void)inb(control);
    (void)inb(control);
    (void)inb(control);
    (void)inb(control);
}
static int wait_data(uint16_t io) {
    for (uint32_t i = 0; i < 1000000; ++i) {
        uint8_t status = inb((uint16_t)(io + ATA_REG_STATUS));
        if (!ata_pio_status_valid(status) ||
            (status & (ATA_SR_ERR | ATA_SR_DF))) return 0;
        if (!(status & ATA_SR_BSY) && (status & ATA_SR_DRQ)) return 1;
    }
    return 0;
}
/* A command is not complete merely because BSY cleared: DRQ must also
   clear before another command (especially CACHE FLUSH) is issued. */
static int wait_idle(uint16_t io) {
    for (uint32_t i = 0; i < 1000000; ++i) {
        uint8_t status = inb((uint16_t)(io + ATA_REG_STATUS));
        if (!ata_pio_status_valid(status) ||
            (status & (ATA_SR_ERR | ATA_SR_DF))) return 0;
        if (!(status & (ATA_SR_BSY | ATA_SR_DRQ))) return 1;
    }
    return 0;
}
static int wait_not_busy(uint16_t io) {
    for (uint32_t i = 0; i < 1000000; ++i) {
        uint8_t status = inb((uint16_t)(io + ATA_REG_STATUS));
        if (!ata_pio_status_valid(status) ||
            (status & (ATA_SR_ERR | ATA_SR_DF))) return 0;
        if (!(status & ATA_SR_BSY)) return 1;
    }
    return 0;
}
static void select_device(const ata_device_t *d, int lba48) {
    uint8_t value = (uint8_t)((lba48 ? 0x40u : 0xE0u) |
                              (d->drive << 4));
    outb((uint16_t)(d->io + ATA_REG_HDDEVSEL), value);
    io_delay(d->control);
}
static int identify(ata_device_t *d) {
    select_device(d, 0);
    if (!wait_idle(d->io)) return 0;
    outb((uint16_t)(d->io + ATA_REG_SECCOUNT0), 0);
    outb((uint16_t)(d->io + ATA_REG_LBA0), 0);
    outb((uint16_t)(d->io + ATA_REG_LBA1), 0);
    outb((uint16_t)(d->io + ATA_REG_LBA2), 0);
    outb((uint16_t)(d->io + ATA_REG_COMMAND), ATA_CMD_IDENTIFY);
    uint8_t status = inb((uint16_t)(d->io + ATA_REG_STATUS));
    if (!ata_pio_status_valid(status)) return 0;
    if (!wait_not_busy(d->io)) return 0;
    if (inb((uint16_t)(d->io + ATA_REG_LBA1)) != 0 ||
        inb((uint16_t)(d->io + ATA_REG_LBA2)) != 0) return 0;
    if (!wait_data(d->io)) return 0;
    uint16_t identify_data[256];
    for (unsigned i = 0; i < 256; ++i)
        identify_data[i] = inw((uint16_t)(d->io + ATA_REG_DATA));
    if (!wait_idle(d->io)) return 0;
    /* Reject logical sector sizes the 512-byte block layer cannot represent. */
    if (!ata_pio_identify_512byte_sectors_valid(identify_data[106],
                                                 identify_data[117],
                                                 identify_data[118])) return 0;
    if (!(identify_data[49] & (1u << 9))) return 0;

    /* LBA48 support is valid only when IDENTIFY word 83 has valid command
       set bits and advertises 48-bit addressing. */
    uint16_t command_sets = identify_data[83];
    int supports_lba48 = ata_pio_identify_lba48_supported(command_sets);
    d->flush_supported =
        (uint8_t)ata_pio_identify_flush_supported(command_sets,
                                                   supports_lba48);
    d->flush_ext =
        (uint8_t)ata_pio_identify_flush_ext_supported(command_sets,
                                                       supports_lba48);
    d->write_cache_may_be_enabled =
        (uint8_t)ata_pio_identify_write_cache_may_be_enabled(
            identify_data[83], identify_data[82], identify_data[85],
            identify_data[87]);
    uint64_t sectors48 = ata_pio_identify_lba48_sector_count(
        identify_data[100], identify_data[101],
        identify_data[102], identify_data[103]);
    uint32_t sectors28 = (uint32_t)identify_data[60] |
                         ((uint32_t)identify_data[61] << 16);
    if (supports_lba48 &&
        ata_pio_identify_lba48_capacity_valid(sectors48)) {
        d->lba48 = 1;
        d->sectors = sectors48;
    } else {
        if (!sectors28) return 0;
        d->lba48 = 0;
        d->sectors = sectors28 > ATA_PIO_LBA28_SECTOR_LIMIT
            ? ATA_PIO_LBA28_SECTOR_LIMIT : sectors28;
    }
    ata_pio_identify_string(&identify_data[27], 20u,
                            d->model, sizeof(d->model));
    d->present = 1;
    return 1;
}
static int ata_read(block_device_t *bd, uint64_t lba, uint32_t count,
                     void *buffer) {
    ata_device_t *d = (ata_device_t *)bd->context;
    uint8_t *out = (uint8_t *)buffer;
    if (!d || !d->present || !buffer ||
        !(d->lba48
            ? ata_pio_lba48_range_valid(lba, count, d->sectors)
            : ata_pio_lba28_range_valid(lba, count, d->sectors)))
        return 0;
    while (count) {
        uint32_t batch = d->lba48
            ? (count > 65535u ? 65535u : count)
            : (count > 255u ? 255u : count);
        if (!wait_idle(d->io)) return 0;
        select_device(d, d->lba48);
        if (!wait_idle(d->io)) return 0;
        if (d->lba48) {
            /* ATA LBA48 task-file writes send the high-order bytes first. */
            outb((uint16_t)(d->io + ATA_REG_FEATURES), 0);
            outb((uint16_t)(d->io + ATA_REG_SECCOUNT0), (uint8_t)(batch >> 8));
            outb((uint16_t)(d->io + ATA_REG_LBA0), (uint8_t)(lba >> 24));
            outb((uint16_t)(d->io + ATA_REG_LBA1), (uint8_t)(lba >> 32));
            outb((uint16_t)(d->io + ATA_REG_LBA2), (uint8_t)(lba >> 40));
            outb((uint16_t)(d->io + ATA_REG_FEATURES), 0);
            outb((uint16_t)(d->io + ATA_REG_SECCOUNT0), (uint8_t)batch);
            outb((uint16_t)(d->io + ATA_REG_LBA0), (uint8_t)lba);
            outb((uint16_t)(d->io + ATA_REG_LBA1), (uint8_t)(lba >> 8));
            outb((uint16_t)(d->io + ATA_REG_LBA2), (uint8_t)(lba >> 16));
            outb((uint16_t)(d->io + ATA_REG_COMMAND), ATA_CMD_READ_PIO_EXT);
        } else {
            outb((uint16_t)(d->io + ATA_REG_SECCOUNT0), (uint8_t)batch);
            outb((uint16_t)(d->io + ATA_REG_LBA0), (uint8_t)lba);
            outb((uint16_t)(d->io + ATA_REG_LBA1), (uint8_t)(lba >> 8));
            outb((uint16_t)(d->io + ATA_REG_LBA2), (uint8_t)(lba >> 16));
            outb((uint16_t)(d->io + ATA_REG_HDDEVSEL),
                 (uint8_t)(0xE0 | (d->drive << 4) | ((lba >> 24) & 0x0F)));
            io_delay(d->control);
            if (!wait_idle(d->io)) return 0;
            outb((uint16_t)(d->io + ATA_REG_COMMAND), ATA_CMD_READ_PIO);
        }
        for (uint32_t sector = 0; sector < batch; ++sector) {
            if (!wait_data(d->io)) return 0;
            for (unsigned word = 0; word < 256; ++word) {
                uint16_t value = inw(d->io);
                *out++ = (uint8_t)value;
                *out++ = (uint8_t)(value >> 8);
            }
        }
        if (!wait_idle(d->io)) return 0;
        lba += batch;
        count -= batch;
    }
    return 1;
}
static int ata_write(block_device_t *bd, uint64_t lba, uint32_t count,
                      const void *buffer) {
    ata_device_t *d = (ata_device_t *)bd->context;
    const uint8_t *in = (const uint8_t *)buffer;
    if (!d || !d->present || !buffer ||
        !(d->lba48
            ? ata_pio_lba48_range_valid(lba, count, d->sectors)
            : ata_pio_lba28_range_valid(lba, count, d->sectors)))
        return 0;
    while (count) {
        uint32_t batch = d->lba48
            ? (count > 65535u ? 65535u : count)
            : (count > 255u ? 255u : count);
        if (!wait_idle(d->io)) return 0;
        select_device(d, d->lba48);
        if (!wait_idle(d->io)) return 0;
        if (d->lba48) {
            outb((uint16_t)(d->io + ATA_REG_FEATURES), 0);
            outb((uint16_t)(d->io + ATA_REG_SECCOUNT0), (uint8_t)(batch >> 8));
            outb((uint16_t)(d->io + ATA_REG_LBA0), (uint8_t)(lba >> 24));
            outb((uint16_t)(d->io + ATA_REG_LBA1), (uint8_t)(lba >> 32));
            outb((uint16_t)(d->io + ATA_REG_LBA2), (uint8_t)(lba >> 40));
            outb((uint16_t)(d->io + ATA_REG_FEATURES), 0);
            outb((uint16_t)(d->io + ATA_REG_SECCOUNT0), (uint8_t)batch);
            outb((uint16_t)(d->io + ATA_REG_LBA0), (uint8_t)lba);
            outb((uint16_t)(d->io + ATA_REG_LBA1), (uint8_t)(lba >> 8));
            outb((uint16_t)(d->io + ATA_REG_LBA2), (uint8_t)(lba >> 16));
            outb((uint16_t)(d->io + ATA_REG_COMMAND), ATA_CMD_WRITE_PIO_EXT);
        } else {
            outb((uint16_t)(d->io + ATA_REG_SECCOUNT0), (uint8_t)batch);
            outb((uint16_t)(d->io + ATA_REG_LBA0), (uint8_t)lba);
            outb((uint16_t)(d->io + ATA_REG_LBA1), (uint8_t)(lba >> 8));
            outb((uint16_t)(d->io + ATA_REG_LBA2), (uint8_t)(lba >> 16));
            outb((uint16_t)(d->io + ATA_REG_HDDEVSEL),
                 (uint8_t)(0xE0 | (d->drive << 4) | ((lba >> 24) & 0x0F)));
            io_delay(d->control);
            if (!wait_idle(d->io)) return 0;
            outb((uint16_t)(d->io + ATA_REG_COMMAND), ATA_CMD_WRITE_PIO);
        }
        for (uint32_t sector = 0; sector < batch; ++sector) {
            if (!wait_data(d->io)) return 0;
            for (unsigned word = 0; word < 256; ++word) {
                uint16_t value = (uint16_t)in[0] | ((uint16_t)in[1] << 8);
                outw(d->io, value);
                in += 2;
            }
        }
        if (!wait_idle(d->io)) return 0;
        lba += batch;
        count -= batch;
    }
    return 1;
}
#ifdef EDITEK_QEMU_STORAGE_TEST
extern void boot_diag(const char *message);
static void ata_flush_diag(const char *prefix, uint8_t status) {
    static const char hex[] = "0123456789ABCDEF";
    char message[48];
    size_t i = 0;
    while (prefix[i] && i < 32u) { message[i] = prefix[i]; ++i; }
    message[i++] = ' ';
    message[i++] = '0';
    message[i++] = 'x';
    message[i++] = hex[(status >> 4) & 0x0Fu];
    message[i++] = hex[status & 0x0Fu];
    message[i++] = '\r';
    message[i++] = '\n';
    message[i] = 0;
    boot_diag(message);
}
#endif

static int wait_flush_complete(uint16_t io) {
    /* CACHE FLUSH has no data phase: completion requires BSY=DRQ=ERR=DF=0.
       Delay after command issue before polling so stale pre-command DRDY is
       not mistaken for completion. Allow extra time for slow devices. */
    for (uint32_t i = 0; i < 10000000u; ++i) {
        uint8_t status = inb((uint16_t)(io + ATA_REG_STATUS));
        if (ata_pio_status_idle(status)) return 1;
        if (!ata_pio_status_valid(status) ||
            (status & (ATA_SR_ERR | ATA_SR_DF))) return 0;
        __asm__ volatile ("pause");
    }
    return 0;
}

static int ata_flush(block_device_t *bd) {
    ata_device_t *d = (ata_device_t *)bd->context;
    if (!d || !d->present) return 0;
    /* A disabled/absent write cache needs no flush. Never claim persistence
       when a possibly active write cache has no supported flush command. */
    if (!d->flush_supported) return !d->write_cache_may_be_enabled;
    if (!wait_idle(d->io)) {
#ifdef EDITEK_QEMU_STORAGE_TEST
        ata_flush_diag("EDITEK ATA FLUSH PRE-STATUS", inb((uint16_t)(d->io + ATA_REG_STATUS)));
#endif
        return 0;
    }
    select_device(d, d->lba48);
    if (!wait_idle(d->io)) return 0;
    outb((uint16_t)(d->io + ATA_REG_COMMAND),
         d->flush_ext ? ATA_CMD_CACHE_FLUSH_EXT : ATA_CMD_CACHE_FLUSH);
    io_delay(d->control);
    if (!wait_flush_complete(d->io)) {
#ifdef EDITEK_QEMU_STORAGE_TEST
        ata_flush_diag("EDITEK ATA FLUSH POST-STATUS", inb((uint16_t)(d->io + ATA_REG_STATUS)));
#endif
        return 0;
    }
    return 1;
}
const char *ata_pio_model(const block_device_t *device) {
    if (!device || !device->context) return "";
    const ata_device_t *d = (const ata_device_t *)device->context;
    return d->present ? d->model : "";
}

size_t ata_pio_init(block_device_t *devices, size_t capacity, uint8_t channel_mask) {
    static const uint16_t io_ports[2] = { ATA_PRIMARY_IO, ATA_SECONDARY_IO };
    static const uint16_t ctrl_ports[2] = { ATA_PRIMARY_CTRL, ATA_SECONDARY_CTRL };
    size_t found = 0;
    if (!devices || !capacity) return 0;
    channel_mask &= 0x03u;
    for (unsigned channel = 0; channel < 2 && found < capacity &&
         found < ATA_PIO_MAX_DEVICES; ++channel) {
        if (!(channel_mask & (1u << channel))) continue;
        for (unsigned drive = 0; drive < 2 && found < capacity &&
             found < ATA_PIO_MAX_DEVICES; ++drive) {
            ata_device_t *d = &detected[channel * 2 + drive];
            d->io = io_ports[channel];
            d->control = ctrl_ports[channel];
            d->drive = (uint8_t)drive;
            d->present = 0;
            d->lba48 = 0;
            d->flush_supported = 0;
            d->flush_ext = 0;
            d->write_cache_may_be_enabled = 0;
            d->model[0] = 0;
            if (!identify(d)) continue;
            devices[found].name = channel == 0 ? (drive ? "ATA1" : "ATA0") :
                                                   (drive ? "ATA3" : "ATA2");
            devices[found].sector_count = d->sectors;
            devices[found].read = ata_read;
            devices[found].write =
                ata_pio_write_persistence_supported(
                    d->flush_supported, d->write_cache_may_be_enabled)
                    ? ata_write : 0;
            devices[found].flush = ata_flush;
            devices[found].context = d;
            ++found;
        }
    }
    return found;
}
