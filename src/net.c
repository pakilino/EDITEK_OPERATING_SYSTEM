#include "net.h"
uint16_t editek_net_checksum(const void *data, size_t length) {
    const uint8_t *p=(const uint8_t *)data;
    uint32_t sum=0;
    if (!data && length) return 0;
    while (length >= 2) {
        sum += ((uint32_t)p[0] << 8) | p[1];
        p += 2; length -= 2;
        sum = (sum & 0xFFFFu) + (sum >> 16);
    }
    if (length) sum += (uint32_t)p[0] << 8;
    while (sum >> 16) sum=(sum & 0xFFFFu)+(sum >> 16);
    return (uint16_t)~sum;
}
int editek_net_parse_ipv4(const void *frame, size_t length,
                          editek_ipv4_view_t *view) {
    const uint8_t *p=(const uint8_t *)frame;
    if (!p || !view || length < 14u+20u) return 0;
    if (p[12]!=0x08 || p[13]!=0x00) return 0;
    const uint8_t *ip=p+14;
    if ((ip[0] >> 4) != 4) return 0;
    size_t ihl=(size_t)(ip[0]&0x0Fu)*4u;
    if (ihl < 20u || length < 14u+ihl) return 0;
    size_t total=((size_t)ip[2]<<8)|ip[3];
    if (total < ihl || total > length-14u) return 0;
    if (editek_net_checksum(ip,ihl)!=0) return 0;
    view->source_address=((uint32_t)ip[12]<<24)|((uint32_t)ip[13]<<16)|
                         ((uint32_t)ip[14]<<8)|ip[15];
    view->destination_address=((uint32_t)ip[16]<<24)|((uint32_t)ip[17]<<16)|
                              ((uint32_t)ip[18]<<8)|ip[19];
    view->protocol=ip[9];
    view->payload=ip+ihl;
    view->payload_length=total-ihl;
    return 1;
}
