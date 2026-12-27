#ifndef EDITEK_NET_H
#define EDITEK_NET_H
#include <stddef.h>
#include <stdint.h>
typedef struct {
    const uint8_t *payload;
    size_t payload_length;
    uint32_t source_address;
    uint32_t destination_address;
    uint8_t protocol;
} editek_ipv4_view_t;
/* Validates Ethernet-II + IPv4 framing and header checksum. */
int editek_net_parse_ipv4(const void *frame, size_t length,
                          editek_ipv4_view_t *view);
uint16_t editek_net_checksum(const void *data, size_t length);
#endif
