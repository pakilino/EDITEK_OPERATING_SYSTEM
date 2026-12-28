#include "net.h"

static uint16_t read_be16(const uint8_t *bytes) {
    return (uint16_t)(((uint16_t)bytes[0] << 8) | bytes[1]);
}

static uint32_t read_be32(const uint8_t *bytes) {
    return ((uint32_t)bytes[0] << 24) |
           ((uint32_t)bytes[1] << 16) |
           ((uint32_t)bytes[2] << 8) |
           (uint32_t)bytes[3];
}

int editek_ethernet_parse(const void *frame, size_t frame_size,
                          editek_ethernet_frame_t *out) {
    if (!frame || !out || frame_size < EDI_ETHERNET_HEADER_SIZE)
        return 0;
    const uint8_t *bytes = (const uint8_t *)frame;
    uint16_t type = read_be16(bytes + 12);
    if (type < 0x0600u) return 0;

    for (size_t i = 0; i < 6u; ++i) {
        out->destination[i] = bytes[i];
        out->source[i] = bytes[6u + i];
    }
    out->ethertype = type;
    out->payload = bytes + EDI_ETHERNET_HEADER_SIZE;
    out->payload_size = frame_size - EDI_ETHERNET_HEADER_SIZE;
    return 1;
}


int editek_arp_parse(const void *packet, size_t packet_size,
                     editek_arp_packet_t *out) {
    if (!packet || !out || packet_size < 28u) return 0;
    const uint8_t *bytes = (const uint8_t *)packet;
    if (read_be16(bytes) != 1u || read_be16(bytes + 2) != EDI_ETHERTYPE_IPV4 ||
        bytes[4] != 6u || bytes[5] != 4u)
        return 0;
    uint16_t operation = read_be16(bytes + 6);
    if (operation != 1u && operation != 2u) return 0;

    out->operation = operation;
    for (size_t i = 0; i < 6u; ++i) {
        out->sender_mac[i] = bytes[8u + i];
        out->target_mac[i] = bytes[18u + i];
    }
    out->sender_ipv4 = read_be32(bytes + 14);
    out->target_ipv4 = read_be32(bytes + 24);
    return 1;
}

uint16_t editek_ipv4_checksum(const void *data, size_t length) {
    if (!data && length) return 0xFFFFu;
    const uint8_t *bytes = (const uint8_t *)data;
    uint32_t sum = 0;
    size_t i = 0;
    while (i + 1u < length) {
        sum += read_be16(bytes + i);
        i += 2u;
    }
    if (i < length) sum += (uint16_t)((uint16_t)bytes[i] << 8);
    while (sum >> 16) sum = (sum & 0xFFFFu) + (sum >> 16);
    return (uint16_t)~sum;
}

int editek_ipv4_parse(const void *packet, size_t packet_size,
                      editek_ipv4_packet_t *out) {
    if (!packet || !out || packet_size < 20u) return 0;
    const uint8_t *bytes = (const uint8_t *)packet;
    if ((bytes[0] >> 4) != 4u) return 0;
    uint8_t header_length = (uint8_t)((bytes[0] & 0x0Fu) * 4u);
    if (header_length < 20u || header_length > packet_size) return 0;

    uint16_t total_length = read_be16(bytes + 2);
    if (total_length < header_length || total_length > packet_size)
        return 0;
    if (editek_ipv4_checksum(bytes, header_length) != 0u) return 0;

    out->header_length = header_length;
    out->ttl = bytes[8];
    out->protocol = bytes[9];
    out->total_length = total_length;
    out->identification = read_be16(bytes + 4);
    out->fragment_field = read_be16(bytes + 6);
    out->source = read_be32(bytes + 12);
    out->destination = read_be32(bytes + 16);
    out->payload = bytes + header_length;
    out->payload_size = (size_t)total_length - header_length;
    return 1;
}
