#include "net_stack.h"

static void write_be16(uint8_t *bytes, uint16_t value) {
    bytes[0] = (uint8_t)(value >> 8);
    bytes[1] = (uint8_t)value;
}

int editek_net_send_ipv4(editek_net_device_t *device,
                         const editek_net_route_table_t *routes,
                         const editek_arp_cache_t *arp_cache,
                         uint32_t destination,
                         const void *ip_packet, size_t ip_packet_size,
                         void *frame_buffer, size_t frame_capacity,
                         size_t *frame_size_out) {
    if (!device || !device->initialized || !routes || !arp_cache ||
        !ip_packet || !frame_buffer || !frame_size_out ||
        ip_packet_size > device->mtu)
        return 0;
    size_t raw_frame_size = EDI_ETHERNET_HEADER_SIZE + ip_packet_size;
    size_t frame_size = raw_frame_size < EDI_ETHERNET_MIN_FRAME_SIZE
        ? EDI_ETHERNET_MIN_FRAME_SIZE : raw_frame_size;
    if (frame_capacity < frame_size) return 0;
    uintptr_t frame_address = (uintptr_t)frame_buffer;
    uintptr_t packet_address = (uintptr_t)ip_packet;
    if ((frame_address <= packet_address &&
         packet_address - frame_address < frame_size) ||
        (packet_address < frame_address &&
         frame_address - packet_address < ip_packet_size))
        return 0;

    editek_ipv4_packet_t parsed;
    if (!editek_ipv4_parse(ip_packet, ip_packet_size, &parsed) ||
        parsed.destination != destination)
        return 0;
    const editek_net_route_t *route =
        editek_net_route_lookup(routes, destination);
    if (!route || route->device != device) return 0;
    uint32_t next_hop = route->gateway ? route->gateway : destination;
    uint8_t destination_mac[6];
    if (!editek_arp_cache_lookup(arp_cache, next_hop, destination_mac))
        return 0;

    uint8_t *frame = (uint8_t *)frame_buffer;
    for (size_t i = 0; i < 6u; ++i) {
        frame[i] = destination_mac[i];
        frame[6u + i] = device->mac_address[i];
    }
    write_be16(frame + 12u, EDI_ETHERTYPE_IPV4);
    const uint8_t *source = (const uint8_t *)ip_packet;
    for (size_t i = 0; i < ip_packet_size; ++i)
        frame[EDI_ETHERNET_HEADER_SIZE + i] = source[i];
    for (size_t i = raw_frame_size; i < frame_size; ++i) frame[i] = 0u;
    if (!editek_netdev_send(device, frame, frame_size)) return 0;
    *frame_size_out = frame_size;
    return 1;
}

int editek_net_send_arp_request(editek_net_device_t *device,
                                uint32_t source_ipv4, uint32_t target_ipv4,
                                void *frame_buffer, size_t frame_capacity,
                                size_t *frame_size_out) {
    if (!device || !device->initialized || !frame_buffer || !frame_size_out ||
        frame_capacity < EDI_ETHERNET_MIN_FRAME_SIZE || 28u > device->mtu)
        return 0;
    uint8_t *frame = (uint8_t *)frame_buffer;
    for (size_t i = 0; i < 6u; ++i) {
        frame[i] = 0xFFu;
        frame[6u + i] = device->mac_address[i];
    }
    write_be16(frame + 12u, EDI_ETHERTYPE_ARP);
    uint8_t zero_mac[6] = {0};
    if (!editek_arp_build_packet(frame + EDI_ETHERNET_HEADER_SIZE, 28u, 1u,
                                 device->mac_address, source_ipv4,
                                 zero_mac, target_ipv4))
        return 0;
    for (size_t i = EDI_ETHERNET_HEADER_SIZE + 28u;
         i < EDI_ETHERNET_MIN_FRAME_SIZE; ++i)
        frame[i] = 0u;
    size_t frame_size = EDI_ETHERNET_MIN_FRAME_SIZE;
    if (!editek_netdev_send(device, frame, frame_size)) return 0;
    *frame_size_out = frame_size;
    return 1;
}

void editek_net_stack_init(editek_net_stack_t *stack,
                           editek_net_arp_handler_fn arp_handler,
                           editek_net_ipv4_handler_fn ipv4_handler,
                           void *context) {
    if (!stack) return;
    stack->arp_handler = arp_handler;
    stack->ipv4_handler = ipv4_handler;
    stack->context = context;
    stack->rx_frames = 0u;
    stack->rx_arp = 0u;
    stack->rx_ipv4 = 0u;
    stack->rx_dropped = 0u;
}

int editek_net_stack_receive(editek_net_stack_t *stack,
                             editek_net_device_t *device,
                             const void *frame, size_t frame_size) {
    if (!stack || !device || !device->initialized || !frame) return 0;
    ++stack->rx_frames;
    if (frame_size < EDI_ETHERNET_HEADER_SIZE ||
        frame_size > (size_t)device->mtu + EDI_ETHERNET_HEADER_SIZE) {
        ++stack->rx_dropped;
        return 0;
    }
    editek_ethernet_frame_t ethernet;
    if (!editek_ethernet_parse(frame, frame_size, &ethernet)) {
        ++stack->rx_dropped;
        return 0;
    }
    if (ethernet.ethertype == EDI_ETHERTYPE_ARP) {
        editek_arp_packet_t arp;
        if (!stack->arp_handler ||
            !editek_arp_parse(ethernet.payload, ethernet.payload_size, &arp) ||
            !stack->arp_handler(device, &arp, stack->context)) {
            ++stack->rx_dropped;
            return 0;
        }
        ++stack->rx_arp;
        return 1;
    }
    if (ethernet.ethertype == EDI_ETHERTYPE_IPV4) {
        editek_ipv4_packet_t ipv4;
        if (!stack->ipv4_handler ||
            !editek_ipv4_parse(ethernet.payload, ethernet.payload_size,
                               &ipv4) ||
            !stack->ipv4_handler(device, &ipv4, stack->context)) {
            ++stack->rx_dropped;
            return 0;
        }
        ++stack->rx_ipv4;
        return 1;
    }
    ++stack->rx_dropped;
    return 0;
}
