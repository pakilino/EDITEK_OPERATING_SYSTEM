#include "net.h"

static uint16_t read_be16(const uint8_t *bytes) {
    return (uint16_t)(((uint16_t)bytes[0] << 8) | bytes[1]);
}

static void write_be16(uint8_t *bytes, uint16_t value) {
    bytes[0] = (uint8_t)(value >> 8);
    bytes[1] = (uint8_t)value;
}

static uint32_t read_be32(const uint8_t *bytes) {
    return ((uint32_t)bytes[0] << 24) |
           ((uint32_t)bytes[1] << 16) |
           ((uint32_t)bytes[2] << 8) |
           (uint32_t)bytes[3];
}

static uint32_t checksum_add_bytes(uint32_t sum, const uint8_t *bytes,
                                   size_t length);
static uint16_t checksum_finish(uint32_t sum);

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





static uint32_t tcp_checksum_sum(uint32_t source, uint32_t destination,
                                 const uint8_t *segment, size_t length) {
    uint32_t sum = (source >> 16) + (source & 0xFFFFu) +
                   (destination >> 16) + (destination & 0xFFFFu) +
                   6u + (uint32_t)length;
    return checksum_add_bytes(sum, segment, length);
}

uint16_t editek_tcp_checksum_ipv4(uint32_t source, uint32_t destination,
                                  const void *segment, size_t length) {
    if (!segment || length < 20u || length > 0xFFFFu) return 0u;
    return checksum_finish(tcp_checksum_sum(
        source, destination, (const uint8_t *)segment, length));
}


int editek_tcp_build_ipv4(void *buffer, size_t capacity,
                          uint32_t source, uint32_t destination,
                          uint16_t source_port, uint16_t destination_port,
                          uint32_t sequence, uint32_t acknowledgement,
                          uint16_t flags, uint16_t window,
                          uint16_t urgent_pointer,
                          const void *payload, size_t payload_size,
                          size_t *segment_size_out) {
    if (!buffer || !segment_size_out || (flags & ~0x01FFu) ||
        (payload_size && !payload) || payload_size > 65515u ||
        capacity < 20u + payload_size)
        return 0;
    uint8_t *bytes = (uint8_t *)buffer;
    write_be16(bytes, source_port);
    write_be16(bytes + 2, destination_port);
    bytes[4] = (uint8_t)(sequence >> 24);
    bytes[5] = (uint8_t)(sequence >> 16);
    bytes[6] = (uint8_t)(sequence >> 8);
    bytes[7] = (uint8_t)sequence;
    bytes[8] = (uint8_t)(acknowledgement >> 24);
    bytes[9] = (uint8_t)(acknowledgement >> 16);
    bytes[10] = (uint8_t)(acknowledgement >> 8);
    bytes[11] = (uint8_t)acknowledgement;
    bytes[12] = (uint8_t)(0x50u | ((flags >> 8) & 1u));
    bytes[13] = (uint8_t)flags;
    write_be16(bytes + 14, window);
    bytes[16] = 0u;
    bytes[17] = 0u;
    write_be16(bytes + 18, urgent_pointer);
    if (payload_size) {
        const uint8_t *source_bytes = (const uint8_t *)payload;
        for (size_t i = 0; i < payload_size; ++i)
            bytes[20u + i] = source_bytes[i];
    }
    write_be16(bytes + 16, editek_tcp_checksum_ipv4(
        source, destination, bytes, 20u + payload_size));
    *segment_size_out = 20u + payload_size;
    return 1;
}

int editek_tcp_parse_ipv4(uint32_t source, uint32_t destination,
                          const void *segment, size_t segment_size,
                          editek_tcp_segment_t *out) {
    if (!segment || !out || segment_size < 20u || segment_size > 0xFFFFu)
        return 0;
    const uint8_t *bytes = (const uint8_t *)segment;
    uint8_t header_length = (uint8_t)((bytes[12] >> 4) * 4u);
    if (header_length < 20u || header_length > segment_size ||
        (bytes[12] & 0x0Eu) != 0u)
        return 0;
    uint32_t sum = tcp_checksum_sum(source, destination, bytes, segment_size);
    while (sum >> 16) sum = (sum & 0xFFFFu) + (sum >> 16);
    if (sum != 0xFFFFu) return 0;

    out->source_port = read_be16(bytes);
    out->destination_port = read_be16(bytes + 2);
    out->sequence = read_be32(bytes + 4);
    out->acknowledgement = read_be32(bytes + 8);
    out->header_length = header_length;
    out->flags = (uint16_t)(((uint16_t)(bytes[12] & 1u) << 8) | bytes[13]);
    out->window = read_be16(bytes + 14);
    out->checksum = read_be16(bytes + 16);
    out->urgent_pointer = read_be16(bytes + 18);
    out->payload = bytes + header_length;
    out->payload_size = segment_size - header_length;
    return 1;
}


int editek_icmpv4_build_echo(void *buffer, size_t capacity, uint8_t type,
                             uint16_t identifier, uint16_t sequence,
                             const void *payload, size_t payload_size,
                             size_t *message_size_out) {
    if (!buffer || !message_size_out ||
        (type != 0u && type != 8u) ||
        (payload_size && !payload) || payload_size > 65527u ||
        capacity < 8u + payload_size)
        return 0;
    uint8_t *bytes = (uint8_t *)buffer;
    bytes[0] = type;
    bytes[1] = 0u;
    bytes[2] = 0u;
    bytes[3] = 0u;
    write_be16(bytes + 4, identifier);
    write_be16(bytes + 6, sequence);
    if (payload_size) {
        const uint8_t *source = (const uint8_t *)payload;
        for (size_t i = 0; i < payload_size; ++i)
            bytes[8u + i] = source[i];
    }
    write_be16(bytes + 2, editek_ipv4_checksum(bytes, 8u + payload_size));
    *message_size_out = 8u + payload_size;
    return 1;
}

int editek_icmpv4_parse(const void *message, size_t message_size,
                        editek_icmpv4_message_t *out) {
    if (!message || !out || message_size < 4u) return 0;
    const uint8_t *bytes = (const uint8_t *)message;
    if (editek_ipv4_checksum(bytes, message_size) != 0u) return 0;
    uint8_t type = bytes[0];
    size_t header_size = 4u;
    uint16_t identifier = 0u;
    uint16_t sequence = 0u;
    if (type == 0u || type == 8u) {
        if (message_size < 8u) return 0;
        header_size = 8u;
        identifier = read_be16(bytes + 4);
        sequence = read_be16(bytes + 6);
    }
    out->type = type;
    out->code = bytes[1];
    out->checksum = read_be16(bytes + 2);
    out->identifier = identifier;
    out->sequence = sequence;
    out->payload = bytes + header_size;
    out->payload_size = message_size - header_size;
    return 1;
}

static uint32_t checksum_add_bytes(uint32_t sum, const uint8_t *bytes,
                                   size_t length) {
    size_t i = 0;
    while (i + 1u < length) {
        sum += read_be16(bytes + i);
        i += 2u;
    }
    if (i < length) sum += (uint16_t)((uint16_t)bytes[i] << 8);
    return sum;
}

static uint32_t udp_checksum_sum(uint32_t source, uint32_t destination,
                                 const uint8_t *datagram, size_t length) {
    uint32_t sum = (source >> 16) + (source & 0xFFFFu) +
                   (destination >> 16) + (destination & 0xFFFFu) +
                   17u + (uint32_t)length;
    return checksum_add_bytes(sum, datagram, length);
}

static uint16_t checksum_finish(uint32_t sum) {
    while (sum >> 16) sum = (sum & 0xFFFFu) + (sum >> 16);
    return (uint16_t)~sum;
}

uint16_t editek_udp_checksum_ipv4(uint32_t source, uint32_t destination,
                                  const void *datagram, size_t length) {
    if (!datagram || length < 8u || length > 0xFFFFu) return 0u;
    uint16_t checksum = checksum_finish(udp_checksum_sum(
        source, destination, (const uint8_t *)datagram, length));
    return checksum ? checksum : 0xFFFFu;
}


int editek_udp_build_ipv4(void *buffer, size_t capacity,
                          uint32_t source, uint32_t destination,
                          uint16_t source_port, uint16_t destination_port,
                          const void *payload, size_t payload_size,
                          size_t *datagram_size_out) {
    if (!buffer || !datagram_size_out || (payload_size && !payload) ||
        payload_size > 65527u || capacity < 8u + payload_size)
        return 0;
    uint8_t *bytes = (uint8_t *)buffer;
    write_be16(bytes, source_port);
    write_be16(bytes + 2, destination_port);
    write_be16(bytes + 4, (uint16_t)(8u + payload_size));
    bytes[6] = 0u;
    bytes[7] = 0u;
    if (payload_size) {
        const uint8_t *source_bytes = (const uint8_t *)payload;
        for (size_t i = 0; i < payload_size; ++i)
            bytes[8u + i] = source_bytes[i];
    }
    write_be16(bytes + 6, editek_udp_checksum_ipv4(
        source, destination, bytes, 8u + payload_size));
    *datagram_size_out = 8u + payload_size;
    return 1;
}

int editek_udp_parse_ipv4(uint32_t source, uint32_t destination,
                          const void *datagram, size_t datagram_size,
                          editek_udp_datagram_t *out) {
    if (!datagram || !out || datagram_size < 8u) return 0;
    const uint8_t *bytes = (const uint8_t *)datagram;
    uint16_t length = read_be16(bytes + 4);
    if (length < 8u || length > datagram_size) return 0;
    uint16_t checksum = read_be16(bytes + 6);
    if (checksum) {
        uint32_t sum = udp_checksum_sum(source, destination, bytes, length);
        while (sum >> 16) sum = (sum & 0xFFFFu) + (sum >> 16);
        if (sum != 0xFFFFu) return 0;
    }
    out->source_port = read_be16(bytes);
    out->destination_port = read_be16(bytes + 2);
    out->length = length;
    out->checksum = checksum;
    out->payload = bytes + 8u;
    out->payload_size = (size_t)length - 8u;
    return 1;
}



int editek_arp_build_packet(void *buffer, size_t capacity, uint16_t operation,
                            const uint8_t sender_mac[6], uint32_t sender_ipv4,
                            const uint8_t target_mac[6], uint32_t target_ipv4) {
    if (!buffer || capacity < 28u ||
        (operation != 1u && operation != 2u) ||
        !sender_mac || !target_mac ||
        !sender_ipv4 || sender_ipv4 == 0xFFFFFFFFu ||
        (sender_ipv4 >> 28) >= 0xEu ||
        !target_ipv4 || target_ipv4 == 0xFFFFFFFFu ||
        (target_ipv4 >> 28) >= 0xEu ||
        (sender_mac[0] & 1u))
        return 0;
    uint8_t sender_any = 0u, target_any = 0u;
    for (size_t i = 0; i < 6u; ++i) {
        sender_any |= sender_mac[i];
        target_any |= target_mac[i];
    }
    if (!sender_any || (target_any && (target_mac[0] & 1u)) ||
        (operation == 2u && !target_any))
        return 0;

    uint8_t *bytes = (uint8_t *)buffer;
    write_be16(bytes, 1u);
    write_be16(bytes + 2, EDI_ETHERTYPE_IPV4);
    bytes[4] = 6u;
    bytes[5] = 4u;
    write_be16(bytes + 6, operation);
    for (size_t i = 0; i < 6u; ++i) {
        bytes[8u + i] = sender_mac[i];
        bytes[18u + i] = target_mac[i];
    }
    bytes[14] = (uint8_t)(sender_ipv4 >> 24);
    bytes[15] = (uint8_t)(sender_ipv4 >> 16);
    bytes[16] = (uint8_t)(sender_ipv4 >> 8);
    bytes[17] = (uint8_t)sender_ipv4;
    bytes[24] = (uint8_t)(target_ipv4 >> 24);
    bytes[25] = (uint8_t)(target_ipv4 >> 16);
    bytes[26] = (uint8_t)(target_ipv4 >> 8);
    bytes[27] = (uint8_t)target_ipv4;
    return 1;
}

static int arp_cache_address_valid(uint32_t ipv4, const uint8_t mac[6]) {
    if (!ipv4 || ipv4 == 0xFFFFFFFFu || !mac || (mac[0] & 1u) ||
        (ipv4 >> 28) >= 0xEu)
        return 0;
    uint8_t any = 0u;
    for (size_t i = 0; i < 6u; ++i) any |= mac[i];
    return any != 0u;
}

void editek_arp_cache_init(editek_arp_cache_t *cache) {
    if (!cache) return;
    cache->count = 0u;
    for (size_t i = 0; i < EDI_ARP_CACHE_CAPACITY; ++i) {
        cache->entries[i].ipv4 = 0u;
        cache->entries[i].valid = 0u;
        cache->entries[i].last_seen_ms = 0u;
        for (size_t j = 0; j < 6u; ++j) cache->entries[i].mac[j] = 0u;
    }
}

int editek_arp_cache_update_at(editek_arp_cache_t *cache, uint32_t ipv4,
                                const uint8_t mac[6], uint64_t now_ms) {
    if (!cache || !arp_cache_address_valid(ipv4, mac)) return 0;
    size_t free_slot = EDI_ARP_CACHE_CAPACITY;
    for (size_t i = 0; i < EDI_ARP_CACHE_CAPACITY; ++i) {
        editek_arp_cache_entry_t *entry = &cache->entries[i];
        if (!entry->valid) {
            if (free_slot == EDI_ARP_CACHE_CAPACITY) free_slot = i;
            continue;
        }
        if (entry->ipv4 == ipv4) {
            for (size_t j = 0; j < 6u; ++j) entry->mac[j] = mac[j];
            entry->last_seen_ms = now_ms;
            return 1;
        }
    }
    if (free_slot == EDI_ARP_CACHE_CAPACITY) return 0;
    editek_arp_cache_entry_t *entry = &cache->entries[free_slot];
    entry->ipv4 = ipv4;
    for (size_t j = 0; j < 6u; ++j) entry->mac[j] = mac[j];
    entry->valid = 1u;
    entry->last_seen_ms = now_ms;
    ++cache->count;
    return 1;
}

int editek_arp_cache_update(editek_arp_cache_t *cache, uint32_t ipv4,
                            const uint8_t mac[6]) {
    return editek_arp_cache_update_at(cache, ipv4, mac, 0u);
}

int editek_arp_cache_lookup_at(const editek_arp_cache_t *cache, uint32_t ipv4,
                               uint8_t mac_out[6], uint64_t now_ms,
                               uint64_t max_age_ms) {
    if (!cache || !ipv4 || !mac_out) return 0;
    for (size_t i = 0; i < EDI_ARP_CACHE_CAPACITY; ++i) {
        const editek_arp_cache_entry_t *entry = &cache->entries[i];
        if (!entry->valid || entry->ipv4 != ipv4) continue;
        if (now_ms >= entry->last_seen_ms &&
            now_ms - entry->last_seen_ms > max_age_ms)
            return 0;
        for (size_t j = 0; j < 6u; ++j) mac_out[j] = entry->mac[j];
        return 1;
    }
    return 0;
}

int editek_arp_cache_lookup(const editek_arp_cache_t *cache, uint32_t ipv4,
                            uint8_t mac_out[6]) {
    return editek_arp_cache_lookup_at(cache, ipv4, mac_out, 0u, UINT64_MAX);
}

size_t editek_arp_cache_expire(editek_arp_cache_t *cache, uint64_t now_ms,
                               uint64_t max_age_ms) {
    if (!cache) return 0u;
    size_t expired = 0u;
    for (size_t i = 0; i < EDI_ARP_CACHE_CAPACITY; ++i) {
        editek_arp_cache_entry_t *entry = &cache->entries[i];
        if (!entry->valid || now_ms < entry->last_seen_ms ||
            now_ms - entry->last_seen_ms <= max_age_ms)
            continue;
        entry->valid = 0u;
        entry->ipv4 = 0u;
        entry->last_seen_ms = 0u;
        for (size_t j = 0; j < 6u; ++j) entry->mac[j] = 0u;
        if (cache->count) --cache->count;
        ++expired;
    }
    return expired;
}

int editek_arp_cache_remove(editek_arp_cache_t *cache, uint32_t ipv4) {
    if (!cache || !ipv4) return 0;
    for (size_t i = 0; i < EDI_ARP_CACHE_CAPACITY; ++i) {
        editek_arp_cache_entry_t *entry = &cache->entries[i];
        if (!entry->valid || entry->ipv4 != ipv4) continue;
        entry->valid = 0u;
        entry->ipv4 = 0u;
        entry->last_seen_ms = 0u;
        for (size_t j = 0; j < 6u; ++j) entry->mac[j] = 0u;
        if (cache->count) --cache->count;
        return 1;
    }
    return 0;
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


int editek_ipv4_build_packet(void *buffer, size_t capacity,
                             uint32_t source, uint32_t destination,
                             uint8_t protocol, uint8_t ttl,
                             uint16_t identification, uint16_t fragment_field,
                             const void *payload, size_t payload_size,
                             size_t *packet_size_out) {
    if (!buffer || !packet_size_out || !ttl ||
        (payload_size && !payload) || payload_size > 65515u ||
        capacity < 20u + payload_size ||
        (fragment_field & 0x8000u) ||
        ((fragment_field & 0x4000u) &&
         (fragment_field & (0x2000u | 0x1FFFu))))
        return 0;
    uint8_t *bytes = (uint8_t *)buffer;
    bytes[0] = 0x45u;
    bytes[1] = 0u;
    write_be16(bytes + 2, (uint16_t)(20u + payload_size));
    write_be16(bytes + 4, identification);
    write_be16(bytes + 6, fragment_field);
    bytes[8] = ttl;
    bytes[9] = protocol;
    bytes[10] = 0u;
    bytes[11] = 0u;
    bytes[12] = (uint8_t)(source >> 24);
    bytes[13] = (uint8_t)(source >> 16);
    bytes[14] = (uint8_t)(source >> 8);
    bytes[15] = (uint8_t)source;
    bytes[16] = (uint8_t)(destination >> 24);
    bytes[17] = (uint8_t)(destination >> 16);
    bytes[18] = (uint8_t)(destination >> 8);
    bytes[19] = (uint8_t)destination;
    if (payload_size) {
        const uint8_t *source_bytes = (const uint8_t *)payload;
        for (size_t i = 0; i < payload_size; ++i)
            bytes[20u + i] = source_bytes[i];
    }
    write_be16(bytes + 10, editek_ipv4_checksum(bytes, 20u));
    *packet_size_out = 20u + payload_size;
    return 1;
}

int editek_ipv4_parse(const void *packet, size_t packet_size,
                      editek_ipv4_packet_t *out) {
    if (!packet || !out || packet_size < 20u) return 0;
    const uint8_t *bytes = (const uint8_t *)packet;
    if ((bytes[0] >> 4) != 4u) return 0;
    uint8_t header_length = (uint8_t)((bytes[0] & 0x0Fu) * 4u);
    if (header_length < 20u || header_length > packet_size) return 0;

    uint16_t total_length = read_be16(bytes + 2);
    uint16_t fragment_field = read_be16(bytes + 6);
    if (total_length < header_length || total_length > packet_size ||
        (fragment_field & 0x8000u) ||
        ((fragment_field & 0x4000u) &&
         (fragment_field & (0x2000u | 0x1FFFu))))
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
