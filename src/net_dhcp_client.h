#ifndef EDITEK_NET_DHCP_CLIENT_H
#define EDITEK_NET_DHCP_CLIENT_H

#include "net_config.h"
#include "net_dhcp.h"
#include "net_stack.h"

typedef enum {
    EDI_DHCP_CLIENT_IDLE = 0,
    EDI_DHCP_CLIENT_SELECTING,
    EDI_DHCP_CLIENT_REQUESTING,
    EDI_DHCP_CLIENT_BOUND,
    EDI_DHCP_CLIENT_FAILED
} editek_dhcp_client_state_t;

typedef enum {
    EDI_DHCP_LEASE_PHASE_NONE = 0,
    EDI_DHCP_LEASE_PHASE_ACTIVE,
    EDI_DHCP_LEASE_PHASE_RENEWAL_DUE,
    EDI_DHCP_LEASE_PHASE_REBINDING_DUE,
    EDI_DHCP_LEASE_PHASE_EXPIRED
} editek_dhcp_lease_phase_t;

typedef struct {
    editek_net_device_t *device;
    const editek_net_route_table_t *routes;
    const editek_arp_cache_t *arp_cache;
    editek_net_config_t *configuration;
    uint8_t client_mac[6];
    uint32_t transaction_id;
    uint32_t offered_address;
    uint32_t server_identifier;
    uint32_t lease_seconds;
    uint32_t renewal_seconds;
    uint32_t rebinding_seconds;
    uint64_t lease_deadline_ms;
    uint64_t renewal_deadline_ms;
    uint64_t rebinding_deadline_ms;
    editek_dhcp_lease_phase_t lease_phase;
    uint64_t now_ms;
    uint64_t retry_deadline_ms;
    uint8_t retry_count;
    editek_dhcp_client_state_t state;
    void *frame_buffer;
    size_t frame_capacity;
    size_t last_frame_size;
} editek_dhcp_client_t;

/* Initializes a caller-owned client and lease timing state. */
int editek_dhcp_client_init(editek_dhcp_client_t *client,
                            editek_net_device_t *device,
                            const editek_net_route_table_t *routes,
                            const editek_arp_cache_t *arp_cache,
                            editek_net_config_t *configuration,
                            uint32_t transaction_id,
                            const uint8_t client_mac[6],
                            void *frame_buffer, size_t frame_capacity);

/* Sends DHCPDISCOVER and moves the client to SELECTING. */
int editek_dhcp_client_start(editek_dhcp_client_t *client);

/* Advances retransmission and lease phase/expiry timers using monotonic ms. */
int editek_dhcp_client_tick(editek_dhcp_client_t *client, uint64_t now_ms);

/* Processes OFFER/ACK/NAK datagrams; sends REQUEST, applies ACK, or fails on matching NAK. */
int editek_dhcp_client_handle_datagram(editek_dhcp_client_t *client,
                                       const editek_ipv4_packet_t *ipv4,
                                       const editek_udp_datagram_t *udp);

/* Direct adapter for editek_net_stack_set_transport_handlers(..., udp_handler). */
int editek_dhcp_client_udp_handler(editek_net_device_t *device,
                                   const editek_ipv4_packet_t *ipv4,
                                   const editek_udp_datagram_t *udp,
                                   void *context);

#endif
