#include "net_arp_endpoint.h"

static int endpoint_ipv4_valid(uint32_t address) {
    return address != 0u && address != 0xFFFFFFFFu &&
           (address >> 28) < 0xEu;
}
static int endpoint_mac_valid(const uint8_t mac[6]) {
    if (!mac || (mac[0] & 1u)) return 0;
    uint8_t any = 0u;
    for (size_t i = 0; i < 6u; ++i) any |= mac[i];
    return any != 0u;
}
static int endpoint_mac_equal(const uint8_t a[6], const uint8_t b[6]) {
    for (size_t i = 0; i < 6u; ++i)
        if (a[i] != b[i]) return 0;
    return 1;
}

int editek_net_arp_endpoint_init(editek_net_arp_endpoint_t *endpoint,
                                 editek_net_device_t *device,
                                 editek_arp_cache_t *cache,
                                 uint32_t local_ipv4,
                                 const uint8_t local_mac[6],
                                 void *frame_buffer,
                                 size_t frame_capacity) {
    if (!endpoint || !device || !device->initialized || !cache ||
        !endpoint_ipv4_valid(local_ipv4) ||
        !endpoint_mac_valid(local_mac) ||
        !endpoint_mac_equal(device->mac_address, local_mac) ||
        !frame_buffer ||
        frame_capacity < EDI_NET_ARP_REPLY_FRAME_SIZE)
        return 0;
    endpoint->device = device;
    endpoint->cache = cache;
    endpoint->local_ipv4 = local_ipv4;
    for (size_t i = 0; i < 6u; ++i) endpoint->local_mac[i] = local_mac[i];
    endpoint->frame_buffer = (uint8_t *)frame_buffer;
    endpoint->frame_capacity = frame_capacity;
    endpoint->rx_requests = 0u;
    endpoint->rx_replies = 0u;
    endpoint->tx_replies = 0u;
    endpoint->tx_requests = 0u;
    endpoint->rx_dropped = 0u;
    endpoint->busy = 0u;
    endpoint->now_ms = 0u;
    return 1;
}

int editek_net_arp_endpoint_resolve(editek_net_arp_endpoint_t *endpoint,
                                    uint32_t target_ipv4,
                                    uint8_t mac_out[6],
                                    int *request_sent) {
    if (request_sent) *request_sent = 0;
    if (!endpoint || !endpoint->device || !endpoint->cache ||
        !endpoint_ipv4_valid(target_ipv4) || !mac_out || !request_sent)
        return 0;
    if (target_ipv4 == endpoint->local_ipv4) {
        for (size_t i = 0; i < 6u; ++i) mac_out[i] = endpoint->local_mac[i];
        return 1;
    }
    if (editek_arp_cache_lookup(endpoint->cache, target_ipv4, mac_out))
        return 1;
    if (endpoint->busy) return 0;

    endpoint->busy = 1u;
    uint8_t *frame = endpoint->frame_buffer;
    const uint8_t zero_mac[6] = {0,0,0,0,0,0};
    for (size_t i = 0; i < 6u; ++i) {
        frame[i] = 0xFFu;
        frame[6u + i] = endpoint->local_mac[i];
        mac_out[i] = 0u;
    }
    frame[12] = 0x08u;
    frame[13] = 0x06u;
    int built = editek_arp_build_packet(
        frame + EDI_ETHERNET_HEADER_SIZE,
        endpoint->frame_capacity - EDI_ETHERNET_HEADER_SIZE,
        1u, endpoint->local_mac, endpoint->local_ipv4,
        zero_mac, target_ipv4);
    if (!built) {
        endpoint->busy = 0u;
        return 0;
    }
    for (size_t i = EDI_ETHERNET_HEADER_SIZE + 28u;
         i < EDI_NET_ARP_REPLY_FRAME_SIZE; ++i)
        frame[i] = 0u;
    int sent = editek_netdev_send(endpoint->device, frame,
                                  EDI_NET_ARP_REPLY_FRAME_SIZE);
    endpoint->busy = 0u;
    if (!sent) return 0;
    ++endpoint->tx_requests;
    *request_sent = 1;
    return 1;
}

int editek_net_arp_endpoint_handle(editek_net_device_t *device,
                                   const editek_arp_packet_t *packet,
                                   void *context) {
    editek_net_arp_endpoint_t *endpoint =
        (editek_net_arp_endpoint_t *)context;
    if (!endpoint || !packet || device != endpoint->device ||
        !device || !device->initialized ||
        (packet->operation != 1u && packet->operation != 2u)) {
        if (endpoint) ++endpoint->rx_dropped;
        return 0;
    }
    if (!endpoint_mac_valid(packet->sender_mac)) {
        ++endpoint->rx_dropped;
        return 0;
    }
    if (packet->operation == 1u) ++endpoint->rx_requests;
    else ++endpoint->rx_replies;

    if (packet->sender_ipv4 != 0u) {
        if (!endpoint_ipv4_valid(packet->sender_ipv4)) {
            ++endpoint->rx_dropped;
            return 0;
        }
        /* A full cache must not prevent answering a request for our address. */
        (void)editek_arp_cache_update_at(endpoint->cache, packet->sender_ipv4,
                                         packet->sender_mac, endpoint->now_ms);
    }

    if (packet->operation != 1u ||
        packet->target_ipv4 != endpoint->local_ipv4 ||
        packet->sender_ipv4 == 0u)
        return 1;
    if (endpoint->busy) {
        ++endpoint->rx_dropped;
        return 0;
    }
    endpoint->busy = 1u;
    uint8_t *frame = endpoint->frame_buffer;
    for (size_t i = 0; i < 6u; ++i) {
        frame[i] = packet->sender_mac[i];
        frame[6u + i] = endpoint->local_mac[i];
    }
    frame[12] = 0x08u;
    frame[13] = 0x06u;
    const size_t arp_size = 28u;
    int built = editek_arp_build_packet(
        frame + EDI_ETHERNET_HEADER_SIZE,
        endpoint->frame_capacity - EDI_ETHERNET_HEADER_SIZE,
        2u, endpoint->local_mac, endpoint->local_ipv4,
        packet->sender_mac, packet->sender_ipv4);
    if (!built || EDI_ETHERNET_HEADER_SIZE + arp_size >
                  EDI_NET_ARP_REPLY_FRAME_SIZE) {
        endpoint->busy = 0u;
        ++endpoint->rx_dropped;
        return 0;
    }
    size_t frame_size = EDI_NET_ARP_REPLY_FRAME_SIZE;
    for (size_t i = EDI_ETHERNET_HEADER_SIZE + arp_size;
         i < frame_size; ++i)
        frame[i] = 0u;
    int sent = editek_netdev_send(device, frame, frame_size);
    endpoint->busy = 0u;
    if (!sent) return 0;
    ++endpoint->tx_replies;
    return 1;
}

int editek_net_arp_endpoint_send_ipv4(
    editek_net_arp_endpoint_t *endpoint,
    const editek_net_route_table_t *routes, uint32_t destination,
    const void *ip_packet, size_t ip_packet_size,
    void *frame_buffer, size_t frame_capacity, size_t *frame_size_out,
    int *arp_request_sent) {
    if (frame_size_out) *frame_size_out = 0u;
    if (arp_request_sent) *arp_request_sent = 0;
    if (!endpoint || !endpoint->device || !endpoint->cache || !routes ||
        !ip_packet || !frame_buffer || !frame_size_out || !arp_request_sent ||
        !endpoint->device->initialized ||
        ip_packet_size > endpoint->device->mtu)
        return 0;

    size_t raw_frame_size = EDI_ETHERNET_HEADER_SIZE + ip_packet_size;
    size_t required_frame_size = raw_frame_size < EDI_ETHERNET_MIN_FRAME_SIZE
        ? EDI_ETHERNET_MIN_FRAME_SIZE : raw_frame_size;
    if (frame_capacity < required_frame_size) return 0;
    uintptr_t frame_address = (uintptr_t)frame_buffer;
    uintptr_t packet_address = (uintptr_t)ip_packet;
    if ((frame_address <= packet_address &&
         packet_address - frame_address < required_frame_size) ||
        (packet_address < frame_address &&
         frame_address - packet_address < ip_packet_size))
        return 0;

    editek_ipv4_packet_t parsed;
    if (!editek_ipv4_parse(ip_packet, ip_packet_size, &parsed) ||
        parsed.destination != destination)
        return 0;
    if (destination == 0xFFFFFFFFu)
        return editek_net_send_ipv4(endpoint->device, routes,
                                    endpoint->cache, destination,
                                    ip_packet, ip_packet_size, frame_buffer,
                                    frame_capacity, frame_size_out);

    const editek_net_route_t *route =
        editek_net_route_lookup(routes, destination);
    if (!route || route->device != endpoint->device) return 0;
    uint32_t next_hop = route->gateway ? route->gateway : destination;
    uint8_t next_hop_mac[6];
    int request_sent = 0;
    if (!editek_net_arp_endpoint_resolve(endpoint, next_hop,
                                         next_hop_mac, &request_sent))
        return 0;
    if (request_sent) {
        *arp_request_sent = 1;
        return 1;
    }
    return editek_net_send_ipv4(endpoint->device, routes, endpoint->cache,
                                destination, ip_packet, ip_packet_size,
                                frame_buffer, frame_capacity, frame_size_out);
}

size_t editek_net_arp_endpoint_tick(editek_net_arp_endpoint_t *endpoint,
                                    uint64_t now_ms, uint64_t max_age_ms) {
    if (!endpoint || !endpoint->cache) return 0u;
    endpoint->now_ms = now_ms;
    return editek_arp_cache_expire(endpoint->cache, now_ms, max_age_ms);
}
