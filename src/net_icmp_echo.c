#include "net_icmp_echo.h"

int editek_net_icmp_echo_init(editek_net_icmp_echo_t *endpoint,
                              editek_net_arp_endpoint_t *arp_endpoint,
                              const editek_net_route_table_t *routes,
                              uint32_t local_ipv4,
                              void *ip_buffer, size_t ip_capacity,
                              void *frame_buffer, size_t frame_capacity) {
    if (!endpoint || !arp_endpoint || !arp_endpoint->device ||
        !arp_endpoint->device->initialized || !routes ||
        local_ipv4 == 0u || local_ipv4 == 0xFFFFFFFFu ||
        (local_ipv4 >> 28) >= 0xEu || local_ipv4 != arp_endpoint->local_ipv4 ||
        !ip_buffer || ip_capacity < 28u || !frame_buffer ||
        frame_capacity < EDI_ETHERNET_MIN_FRAME_SIZE)
        return 0;
    uintptr_t ip_address = (uintptr_t)ip_buffer;
    uintptr_t frame_address = (uintptr_t)frame_buffer;
    if ((ip_address <= frame_address &&
         frame_address - ip_address < ip_capacity) ||
        (frame_address < ip_address &&
         ip_address - frame_address < frame_capacity))
        return 0;
    endpoint->arp_endpoint = arp_endpoint;
    endpoint->routes = routes;
    endpoint->local_ipv4 = local_ipv4;
    endpoint->next_identification = 1u;
    endpoint->ip_buffer = (uint8_t *)ip_buffer;
    endpoint->ip_capacity = ip_capacity;
    endpoint->frame_buffer = (uint8_t *)frame_buffer;
    endpoint->frame_capacity = frame_capacity;
    endpoint->pending_destination = 0u;
    endpoint->pending_packet_size = 0u;
    endpoint->echo_requests = 0u;
    endpoint->echo_replies = 0u;
    endpoint->pending_replies = 0u;
    endpoint->dropped = 0u;
    endpoint->pending = 0u;
    endpoint->busy = 0u;
    return 1;
}

int editek_net_icmp_echo_handle(editek_net_device_t *device,
                                const editek_ipv4_packet_t *ipv4,
                                const editek_icmpv4_message_t *icmp,
                                void *context) {
    editek_net_icmp_echo_t *endpoint = (editek_net_icmp_echo_t *)context;
    if (!endpoint || !ipv4 || !icmp || !endpoint->arp_endpoint ||
        device != endpoint->arp_endpoint->device ||
        ipv4->destination != endpoint->local_ipv4 ||
        icmp->type != 8u || icmp->code != 0u ||
        endpoint->pending || endpoint->busy) {
        if (endpoint) ++endpoint->dropped;
        return 0;
    }
    endpoint->busy = 1u;
    ++endpoint->echo_requests;
    size_t icmp_size = 0u;
    int built = editek_icmpv4_build_echo(
        endpoint->ip_buffer + 20u, endpoint->ip_capacity - 20u,
        0u, icmp->identifier, icmp->sequence,
        icmp->payload, icmp->payload_size, &icmp_size);
    size_t packet_size = 0u;
    if (built) {
        built = editek_ipv4_build_packet(
            endpoint->ip_buffer, endpoint->ip_capacity,
            endpoint->local_ipv4, ipv4->source, 1u, 64u,
            endpoint->next_identification++, 0x4000u,
            endpoint->ip_buffer + 20u, icmp_size, &packet_size);
    }
    endpoint->busy = 0u;
    if (!built) {
        ++endpoint->dropped;
        return 0;
    }
    size_t frame_size = 0u;
    int arp_pending = 0;
    if (!editek_net_arp_endpoint_send_ipv4(
            endpoint->arp_endpoint, endpoint->routes, ipv4->source,
            endpoint->ip_buffer, packet_size,
            endpoint->frame_buffer, endpoint->frame_capacity,
            &frame_size, &arp_pending)) {
        ++endpoint->dropped;
        return 0;
    }
    if (arp_pending) {
        endpoint->pending = 1u;
        endpoint->pending_destination = ipv4->source;
        endpoint->pending_packet_size = packet_size;
        ++endpoint->pending_replies;
        return 1;
    }
    ++endpoint->echo_replies;
    return 1;
}

int editek_net_icmp_echo_retry(editek_net_icmp_echo_t *endpoint) {
    if (!endpoint || !endpoint->arp_endpoint) return 0;
    if (!endpoint->pending) return 1;
    const editek_net_route_t *route =
        editek_net_route_lookup(endpoint->routes,
                                endpoint->pending_destination);
    if (!route || route->device != endpoint->arp_endpoint->device) {
        ++endpoint->dropped;
        return 0;
    }
    uint32_t next_hop = route->gateway ? route->gateway
                                       : endpoint->pending_destination;
    uint8_t neighbor_mac[6];
    if (!editek_arp_cache_lookup(endpoint->arp_endpoint->cache,
                                 next_hop, neighbor_mac))
        return 1;
    size_t frame_size = 0u;
    if (!editek_net_send_ipv4(endpoint->arp_endpoint->device,
                              endpoint->routes,
                              endpoint->arp_endpoint->cache,
                              endpoint->pending_destination,
                              endpoint->ip_buffer,
                              endpoint->pending_packet_size,
                              endpoint->frame_buffer,
                              endpoint->frame_capacity, &frame_size))
        return 0;
    endpoint->pending = 0u;
    endpoint->pending_destination = 0u;
    endpoint->pending_packet_size = 0u;
    ++endpoint->echo_replies;
    return 1;
}
