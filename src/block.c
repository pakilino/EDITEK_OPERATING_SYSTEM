#include "block.h"
static int valid_request(const editek_block_device_t *d, uint64_t lba,
                         uint32_t count, const void *buffer) {
    if (!d || !buffer || !count || !d->sector_size || !d->sector_count)
        return 0;
    if (lba >= d->sector_count || (uint64_t)count > d->sector_count - lba)
        return 0;
    if ((uint64_t)count > (uint64_t)-1 / d->sector_size)
        return 0;
    return 1;
}
int editek_block_read(editek_block_device_t *d, uint64_t lba,
                      uint32_t count, void *buffer) {
    return valid_request(d,lba,count,buffer) && d->read
        ? d->read(d->context,lba,count,buffer) : 0;
}
int editek_block_write(editek_block_device_t *d, uint64_t lba,
                       uint32_t count, const void *buffer) {
    return valid_request(d,lba,count,buffer) && d->write
        ? d->write(d->context,lba,count,buffer) : 0;
}
