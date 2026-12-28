#ifndef EDITEK_NET_STACK_H
#define EDITEK_NET_STACK_H

#include "net.h"
#include "netdev.h"
#include "net_route.h"


typedef int (*editek_net_arp_handler_fn)(
    editek_net_device_t *device, const editek_arp_packet_t *packet,
    void *context);
typedef int (*editek_net_ipv4_handler_fn)(
    editek_net_device_t *device, const editek_ipv4_packet_t *packet,
    void *context);


typedef int (*editek_net_icmp_handler_fn)(
    editek_net_device_t *device, const editek_ipv4_packet_t *ipv4,
    const editek_icmpv4_message_t *icmp, void *context);
typedef int (*editek_net_tcp_handler_fn)(
    editek_net_device_t *device, const editek_ipv4_packet_t *ipv4,
    const editek_tcp_segment_t *tcp, void *context);
typedef int (*editek_net_udp_handler_fn)(
    editek_net_device_t *device, const editek_ipv4_packet_t *ipv4,
    const editek_udp_datagram_t *udp, void *context);

typedef struct {
    editek_net_arp_handler_fn arp_handler;
    editek_net_ipv4_handler_fn ipv4_handler;
    editek_net_icmp_handler_fn icmp_handler;
    editek_net_tcp_handler_fn tcp_handler;
    editek_net_udp_handler_fn udp_handler;
    void *context;
    void *transport_context;
    uint64_t rx_frames;
    uint64_t rx_arp;
    uint64_t rx_ipv4;
    uint64_t rx_icmp;
    uint64_t rx_tcp;
    uint64_t rx_udp;
    uint64_t rx_dropped;
} editek_net_stack_t;

void editek_net_stack_init(editek_net_stack_t *stack,
                           editek_net_arp_handler_fn arp_handler,
                           editek_net_ipv4_handler_fn ipv4_handler,
                           void *context);
void editek_net_stack_set_transport_handlers(
    editek_net_stack_t *stack, editek_net_icmp_handler_fn icmp_handler,
    editek_net_tcp_handler_fn tcp_handler,
    editek_net_udp_handler_fn udp_handler);
void editek_net_stack_set_transport_context(editek_net_stack_t *stack,
                                            void *context);
int editek_net_stack_receive(editek_net_stack_t *stack,
                             editek_net_device_t *device,
                             const void *frame, size_t frame_size);

int editek_net_send_ipv4(editek_net_device_t *device,
                         const editek_net_route_table_t *routes,
                         const editek_arp_cache_t *arp_cache,
                         uint32_t destination,
                         const void *ip_packet, size_t ip_packet_size,
                         void *frame_buffer, size_t frame_capacity,
                         size_t *frame_size_out);

int editek_net_send_arp_request(editek_net_device_t *device,
                                uint32_t source_ipv4, uint32_t target_ipv4,
                                void *frame_buffer, size_t frame_capacity,
                                size_t *frame_size_out);

#endif
