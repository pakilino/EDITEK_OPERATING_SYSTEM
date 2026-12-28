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
    uint32_t renewal_seconds;
    uint32_t rebinding_seconds;
    uint8_t message_type;
    uint8_t has_subnet_mask;
    uint8_t has_router;
    uint8_t has_dns;
    uint8_t has_lease;
    uint8_t has_renewal;
    uint8_t has_rebinding;
} editek_dhcp_reply_t;

/* Builds a DHCPDISCOVER with a bounded parameter request list. */
int editek_dhcp_build_discover(void *packet, size_t capacity,
                               uint32_t transaction_id,
                               const uint8_t client_mac[6],
                               size_t *packet_size_out);

/* Builds an initial DHCPREQUEST for the selected offered address/server. */
int editek_dhcp_build_request(void *packet, size_t capacity,
                              uint32_t transaction_id,
                              const uint8_t client_mac[6],
                              uint32_t requested_address,
                              uint32_t server_identifier,
                              size_t *packet_size_out);

/* Parses a matching DHCP OFFER or ACK, with bounded option decoding. */
int editek_dhcp_parse_reply(const void *packet, size_t packet_size,
                            uint32_t expected_transaction_id,
                            const uint8_t expected_client_mac[6],
                            editek_dhcp_reply_t *out);

#endif
