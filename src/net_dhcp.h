#ifndef EDITEK_NET_DHCP_H
#define EDITEK_NET_DHCP_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t transaction_id;
    uint32_t offered_address;
    uint32_t server_identifier;
    uint32_t subnet_mask;
    uint32_t router;
    uint32_t dns_primary;
    uint32_t dns_secondary;
    uint32_t lease_seconds;
    uint8_t message_type;
    uint8_t has_subnet_mask;
    uint8_t has_router;
    uint8_t has_dns;
    uint8_t has_lease;
} editek_dhcp_reply_t;

/* Parses a matching DHCP OFFER or ACK, with bounded option decoding. */
int editek_dhcp_parse_reply(const void *packet, size_t packet_size,
                            uint32_t expected_transaction_id,
                            const uint8_t expected_client_mac[6],
                            editek_dhcp_reply_t *out);

#endif
