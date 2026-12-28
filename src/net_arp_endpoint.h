#ifndef EDITEK_NET_ARP_ENDPOINT_H
#define EDITEK_NET_ARP_ENDPOINT_H
#include "net_stack.h"
#define EDI_NET_ARP_REPLY_FRAME_SIZE 60u
typedef struct {
    editek_net_device_t *device;
    editek_arp_cache_t *cache;
    uint32_t local_ipv4;
    uint8_t local_mac[6];
    uint8_t *frame_buffer;
    size_t frame_capacity;
    uint64_t rx_requests;
    uint64_t rx_replies;
    uint64_t tx_replies;
    uint64_t tx_requests;
    uint64_t rx_dropped;
    uint8_t busy;
    uint64_t now_ms;
} editek_net_arp_endpoint_t;
int editek_net_arp_endpoint_init(editek_net_arp_endpoint_t *endpoint,
                                 editek_net_device_t *device,
                                 editek_arp_cache_t *cache,
                                 uint32_t local_ipv4,
                                 const uint8_t local_mac[6],
                                 void *frame_buffer,
                                 size_t frame_capacity);
/* Compatible with editek_net_stack_init's ARP callback slot. */
/* Returns 1 on a cache hit or successful request send; request_sent marks a miss. */
int editek_net_arp_endpoint_resolve(editek_net_arp_endpoint_t *endpoint,
                                    uint32_t target_ipv4,
                                    uint8_t mac_out[6],
                                    int *request_sent);
/* Sends IPv4 immediately on a cache hit, or sends ARP and reports pending. */
int editek_net_arp_endpoint_send_ipv4(
    editek_net_arp_endpoint_t *endpoint,
    const editek_net_route_table_t *routes, uint32_t destination,
    const void *ip_packet, size_t ip_packet_size,
    void *frame_buffer, size_t frame_capacity, size_t *frame_size_out,
    int *arp_request_sent);
int editek_net_arp_endpoint_handle(editek_net_device_t *device,
                                   const editek_arp_packet_t *packet,
                                   void *context);
size_t editek_net_arp_endpoint_tick(editek_net_arp_endpoint_t *endpoint,
                                    uint64_t now_ms, uint64_t max_age_ms);
#endif
