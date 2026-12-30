#include "ata_pio.h"
#include <stdint.h>

#define ATA_PRIMARY_IO 0x1F0
#define ATA_PRIMARY_CTRL 0x3F6
#define ATA_SECONDARY_IO 0x170
#define ATA_SECONDARY_CTRL 0x376

#define ATA_REG_DATA       0
#define ATA_REG_ERROR      1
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
#define ATA_CMD_READ_PIO_EXT  0x24
#define ATA_CMD_WRITE_PIO_EXT 0x34
#define ATA_CMD_CACHE_FLUSH 0xE7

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
    uint64_t sectors;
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
static int wait_not_busy(uint16_t io) {
    for (uint32_t i = 0; i < 1000000; ++i) {
        uint8_t status = inb((uint16_t)(io + ATA_REG_STATUS));
        if (status == 0xFF) return 0;
        if (!(status & ATA_SR_BSY)) return !(status & (ATA_SR_ERR | ATA_SR_DF));
    }
    return 0;
}
static int wait_data(uint16_t io) {
    for (uint32_t i = 0; i < 1000000; ++i) {
        uint8_t status = inb((uint16_t)(io + ATA_REG_STATUS));
        if (status == 0xFF || (status & (ATA_SR_ERR | ATA_SR_DF))) return 0;
        if (!(status & ATA_SR_BSY) && (status & ATA_SR_DRQ)) return 1;
    }
    return 0;
}
/* A command is not complete merely because BSY cleared: DRQ must also
   clear before another command (especially CACHE FLUSH) is issued. */
static int wait_idle(uint16_t io) {
    for (uint32_t i = 0; i < 1000000; ++i) {
        uint8_t status = inb((uint16_t)(io + ATA_REG_STATUS));
        if (status == 0xFF || (status & (ATA_SR_ERR | ATA_SR_DF))) return 0;
        if (!(status & (ATA_SR_BSY | ATA_SR_DRQ))) return 1;
    }
    return 0;
}
static void select_device(const ata_device_t *d) {
    outb((uint16_t)(d->io + ATA_REG_HDDEVSEL), (uint8_t)(0xE0 | (d->drive << 4)));
    io_delay(d->control);
}
static int identify(ata_device_t *d) {
    select_device(d);
    outb((uint16_t)(d->io + ATA_REG_SECCOUNT0), 0);
    outb((uint16_t)(d->io + ATA_REG_LBA0), 0);
    outb((uint16_t)(d->io + ATA_REG_LBA1), 0);
    outb((uint16_t)(d->io + ATA_REG_LBA2), 0);
    outb((uint16_t)(d->io + ATA_REG_COMMAND), ATA_CMD_IDENTIFY);
    uint8_t status = inb((uint16_t)(d->io + ATA_REG_STATUS));
    if (status == 0 || status == 0xFF) return 0;
    if (!wait_not_busy(d->io)) return 0;
    if (inb((uint16_t)(d->io + ATA_REG_LBA1)) != 0 ||
        inb((uint16_t)(d->io + ATA_REG_LBA2)) != 0) return 0;
    if (!wait_data(d->io)) return 0;
    uint16_t identify_data[256];
    for (unsigned i = 0; i < 256; ++i)
        identify_data[i] = inw((uint16_t)(d->io + ATA_REG_DATA));
    if (!(identify_data[49] & (1u << 9))) return 0;

    /* LBA48 support is valid only when IDENTIFY word 83 has its validity
       pattern and bit 10 set. Words 100-103 then contain the 48-bit sector
       count. Fall back to LBA28 when the extended capacity is unusable. */
    uint64_t sectors = (uint32_t)identify_data[60] |
                       ((uint64_t)identify_data[61] << 16);
    uint16_t command_sets = identify_data[83];
    int lba48_supported = (command_sets & 0xC000u) == 0x4000u &&
                          (command_sets & (1u << 10));
    uint64_t sectors48 = (uint64_t)identify_data[100] |
                         ((uint64_t)identify_data[101] << 16) |
                         ((uint64_t)identify_data[102] << 32) |
                         ((uint64_t)identify_data[103] << 48);
    if (lba48_supported && sectors48 && sectors48 <= (1ULL << 48)) {
        sectors = sectors48;
        d->lba48 = 1;
    } else {
        d->lba48 = 0;
        if (!sectors || sectors > 0x10000000ULL) return 0;
    }
    if (!sectors) return 0;
    d->sectors = sectors;
    d->present = 1;
    return 1;
}
static int ata_transfer(block_device_t *bd, uint64_t lba,
                         uint32_t count, void *buffer, int write) {
    ata_device_t *d = (ata_device_t *)bd->context;
    if (!d || !d->present || !buffer || !count ||
        lba >= d->sectors || (uint64_t)count > d->sectors - lba)
        return 0;

    if (d->lba48) {
        if (lba >= (1ULL << 48) ||
            (uint64_t)count > (1ULL << 48) - lba)
            return 0;
    } else if (lba >= 0x10000000ULL ||
               (uint64_t)count > 0x10000000ULL - lba) {
        return 0;
    }

    uint16_t *read_out = (uint16_t *)buffer;
    const uint16_t *write_in = (const uint16_t *)buffer;
    while (count) {
        uint32_t batch = d->lba48
            ? (count > 65535u ? 65535u : count)
            : (count > 255u ? 255u : count);
        if (!wait_not_busy(d->io)) return 0;
        select_device(d);

        if (d->lba48) {
            /* ATA-6 LBA48 task-file order: high bytes first, then low. */
            outb((uint16_t)(d->io + ATA_REG_HDDEVSEL),
                 (uint8_t)(0x40u | (d->drive << 4)));
            outb((uint16_t)(d->io + ATA_REG_SECCOUNT0),
                 (uint8_t)(batch >> 8));
            outb((uint16_t)(d->io + ATA_REG_LBA0), (uint8_t)(lba >> 24));
            outb((uint16_t)(d->io + ATA_REG_LBA1), (uint8_t)(lba >> 32));
            outb((uint16_t)(d->io + ATA_REG_LBA2), (uint8_t)(lba >> 40));
            outb((uint16_t)(d->io + ATA_REG_SECCOUNT0), (uint8_t)batch);
            outb((uint16_t)(d->io + ATA_REG_LBA0), (uint8_t)lba);
            outb((uint16_t)(d->io + ATA_REG_LBA1), (uint8_t)(lba >> 8));
            outb((uint16_t)(d->io + ATA_REG_LBA2), (uint8_t)(lba >> 16));
            outb((uint16_t)(d->io + ATA_REG_COMMAND),
                 write ? ATA_CMD_WRITE_PIO_EXT : ATA_CMD_READ_PIO_EXT);
        } else {
            outb((uint16_t)(d->io + ATA_REG_SECCOUNT0), (uint8_t)batch);
            outb((uint16_t)(d->io + ATA_REG_LBA0), (uint8_t)lba);
            outb((uint16_t)(d->io + ATA_REG_LBA1), (uint8_t)(lba >> 8));
            outb((uint16_t)(d->io + ATA_REG_LBA2), (uint8_t)(lba >> 16));
            outb((uint16_t)(d->io + ATA_REG_HDDEVSEL),
                 (uint8_t)(0xE0u | (d->drive << 4) |
                           ((lba >> 24) & 0x0Fu)));
            outb((uint16_t)(d->io + ATA_REG_COMMAND),
                 write ? ATA_CMD_WRITE_PIO : ATA_CMD_READ_PIO);
        }

        for (uint32_t sector = 0; sector < batch; ++sector) {
            if (!wait_data(d->io)) return 0;
            for (unsigned word = 0; word < 256; ++word) {
                if (write) outw(d->io, *write_in++);
                else *read_out++ = inw(d->io);
            }
        }
        if (!wait_idle(d->io)) return 0;
        lba += batch;
        count -= batch;
    }
    return 1;
}

static int ata_read(block_device_t *bd, uint64_t lba, uint32_t count,
                    void *buffer) {
    return ata_transfer(bd, lba, count, buffer, 0);
}

static int ata_write(block_device_t *bd, uint64_t lba, uint32_t count,
                     const void *buffer) {
    return ata_transfer(bd, lba, count, (void *)buffer, 1);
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
    /* CACHE FLUSH has no data phase: ATA completion is BSY=0 with no ERR/DF.
       Use a longer deadline because rotating/virtual devices may flush slowly. */
    for (uint32_t i = 0; i < 10000000u; ++i) {
        uint8_t status = inb((uint16_t)(io + ATA_REG_STATUS));
        if (status == 0xFF || (status & (ATA_SR_ERR | ATA_SR_DF))) return 0;
        if (!(status & ATA_SR_BSY)) return 1;
        __asm__ volatile ("pause");
    }
    return 0;
}

static int ata_flush(block_device_t *bd) {
    ata_device_t *d = (ata_device_t *)bd->context;
    if (!d || !d->present) return 0;
    if (!wait_idle(d->io)) {
#ifdef EDITEK_QEMU_STORAGE_TEST
        ata_flush_diag("EDITEK ATA FLUSH PRE-STATUS", inb((uint16_t)(d->io + ATA_REG_STATUS)));
#endif
        return 0;
    }
    select_device(d);
    if (!wait_not_busy(d->io)) return 0;
    outb((uint16_t)(d->io + ATA_REG_COMMAND), ATA_CMD_CACHE_FLUSH);
    if (!wait_flush_complete(d->io)) {
#ifdef EDITEK_QEMU_STORAGE_TEST
        ata_flush_diag("EDITEK ATA FLUSH POST-STATUS", inb((uint16_t)(d->io + ATA_REG_STATUS)));
#endif
        return 0;
    }
    return 1;
}
size_t ata_pio_init(block_device_t *devices, size_t capacity) {
    static const uint16_t io_ports[2] = { ATA_PRIMARY_IO, ATA_SECONDARY_IO };
    static const uint16_t ctrl_ports[2] = { ATA_PRIMARY_CTRL, ATA_SECONDARY_CTRL };
    size_t found = 0;
    if (!devices) return 0;
    for (unsigned channel = 0; channel < 2 && found < capacity &&
         found < ATA_PIO_MAX_DEVICES; ++channel) {
        for (unsigned drive = 0; drive < 2 && found < capacity &&
             found < ATA_PIO_MAX_DEVICES; ++drive) {
            ata_device_t *d = &detected[channel * 2 + drive];
            d->io = io_ports[channel];
            d->control = ctrl_ports[channel];
            d->drive = (uint8_t)drive;
            d->present = 0;
            if (!identify(d)) continue;
            devices[found].name = channel == 0 ? (drive ? "ATA1" : "ATA0") :
                                                   (drive ? "ATA3" : "ATA2");
            devices[found].sector_count = d->sectors;
            devices[found].read = ata_read;
            devices[found].write = ata_write;
            devices[found].flush = ata_flush;
            devices[found].context = d;
            ++found;
        }
    }
    return found;
}
