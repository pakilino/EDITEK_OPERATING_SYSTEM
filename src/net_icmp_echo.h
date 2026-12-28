#ifndef EDITEK_NET_ICMP_ECHO_H
#define EDITEK_NET_ICMP_ECHO_H
#include "net_arp_endpoint.h"
typedef struct {
    editek_net_arp_endpoint_t *arp_endpoint;
    const editek_net_route_table_t *routes;
    uint32_t local_ipv4;
    uint16_t next_identification;
    uint8_t *ip_buffer;
    size_t ip_capacity;
    uint8_t *frame_buffer;
    size_t frame_capacity;
    uint32_t pending_destination;
    size_t pending_packet_size;
    uint64_t echo_requests;
    uint64_t echo_replies;
    uint64_t pending_replies;
    uint64_t dropped;
    uint8_t pending;
    uint8_t busy;
} editek_net_icmp_echo_t;
int editek_net_icmp_echo_init(editek_net_icmp_echo_t *endpoint,
                              editek_net_arp_endpoint_t *arp_endpoint,
                              const editek_net_route_table_t *routes,
                              uint32_t local_ipv4,
                              void *ip_buffer, size_t ip_capacity,
                              void *frame_buffer, size_t frame_capacity);
int editek_net_icmp_echo_handle(editek_net_device_t *device,
                                const editek_ipv4_packet_t *ipv4,
                                const editek_icmpv4_message_t *icmp,
                                void *context);
/* Retry a queued echo reply after ARP has learned the peer or gateway. */
int editek_net_icmp_echo_retry(editek_net_icmp_echo_t *endpoint);
#endif
