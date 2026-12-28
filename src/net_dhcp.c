#include "net_dhcp.h"

static uint32_t read_be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}
static int ipv4_unicast(uint32_t address) {
    return address != 0u && address != 0xFFFFFFFFu &&
           (address >> 28) < 0xEu;
}
static int mac_equal(const uint8_t *a, const uint8_t *b) {
    uint8_t difference = 0u;
    for (size_t i = 0; i < 6u; ++i) difference |= (uint8_t)(a[i] ^ b[i]);
    return difference == 0u;
}


static int dhcp_client_mac_valid(const uint8_t mac[6]) {
    if (!mac || (mac[0] & 1u)) return 0;
    uint8_t any = 0u;
    for (size_t i = 0; i < 6u; ++i) any |= mac[i];
    return any != 0u;
}

static void write_be16(uint8_t *p, uint16_t value) {
    p[0] = (uint8_t)(value >> 8);
    p[1] = (uint8_t)value;
}
static void write_be32(uint8_t *p, uint32_t value) {
    p[0] = (uint8_t)(value >> 24);
    p[1] = (uint8_t)(value >> 16);
    p[2] = (uint8_t)(value >> 8);
    p[3] = (uint8_t)value;
}

static int dhcp_build_request_packet(void *packet, size_t capacity,
                                     uint32_t transaction_id,
                                     const uint8_t client_mac[6],
                                     uint8_t message_type,
                                     uint32_t requested_address,
                                     uint32_t server_identifier,
                                     size_t *packet_size_out) {
    size_t required = message_type == 1u ? 249u : 261u;
    if (!packet || !packet_size_out || !dhcp_client_mac_valid(client_mac) ||
        capacity < required ||
        (message_type != 1u && message_type != 3u))
        return 0;
    if (message_type == 3u &&
        (!ipv4_unicast(requested_address) ||
         !ipv4_unicast(server_identifier)))
        return 0;

    uint8_t *bytes = (uint8_t *)packet;
    for (size_t i = 0; i < required; ++i) bytes[i] = 0u;
    bytes[0] = 1u;
    bytes[1] = 1u;
    bytes[2] = 6u;
    write_be32(bytes + 4, transaction_id);
    write_be16(bytes + 10, 0x8000u);
    for (size_t i = 0; i < 6u; ++i) bytes[28u + i] = client_mac[i];
    bytes[236] = 99u;
    bytes[237] = 130u;
    bytes[238] = 83u;
    bytes[239] = 99u;

    size_t offset = 240u;
    bytes[offset++] = 53u;
    bytes[offset++] = 1u;
    bytes[offset++] = message_type;
    if (message_type == 3u) {
        bytes[offset++] = 50u;
        bytes[offset++] = 4u;
        write_be32(bytes + offset, requested_address);
        offset += 4u;
        bytes[offset++] = 54u;
        bytes[offset++] = 4u;
        write_be32(bytes + offset, server_identifier);
        offset += 4u;
    }
    bytes[offset++] = 55u;
    bytes[offset++] = 3u;
    bytes[offset++] = 1u;
    bytes[offset++] = 3u;
    bytes[offset++] = 6u;
    bytes[offset++] = 255u;
    *packet_size_out = offset;
    return offset == required;
}

int editek_dhcp_build_discover(void *packet, size_t capacity,
                               uint32_t transaction_id,
                               const uint8_t client_mac[6],
                               size_t *packet_size_out) {
    return dhcp_build_request_packet(packet, capacity, transaction_id,
                                     client_mac, 1u, 0u, 0u,
                                     packet_size_out);
}

int editek_dhcp_build_request(void *packet, size_t capacity,
                              uint32_t transaction_id,
                              const uint8_t client_mac[6],
                              uint32_t requested_address,
                              uint32_t server_identifier,
                              size_t *packet_size_out) {
    return dhcp_build_request_packet(packet, capacity, transaction_id,
                                     client_mac, 3u, requested_address,
                                     server_identifier, packet_size_out);
}

int editek_dhcp_parse_reply(const void *packet, size_t packet_size,
                            uint32_t expected_transaction_id,
                            const uint8_t expected_client_mac[6],
                            editek_dhcp_reply_t *out) {
    if (!packet || !expected_client_mac || !out || packet_size < 240u)
        return 0;
    const uint8_t *bytes = (const uint8_t *)packet;
    if (bytes[0] != 2u || bytes[1] != 1u || bytes[2] != 6u ||
        read_be32(bytes + 4) != expected_transaction_id ||
        !mac_equal(bytes + 28, expected_client_mac) ||
        read_be32(bytes + 236) != 0x63825363u)
        return 0;

    editek_dhcp_reply_t parsed = {0};
    parsed.transaction_id = expected_transaction_id;
    parsed.offered_address = read_be32(bytes + 16);

    size_t offset = 240u;
    int ended = 0;
    int has_type = 0;
    int has_server = 0;
    while (offset < packet_size) {
        uint8_t option = bytes[offset++];
        if (option == 0u) continue;
        if (option == 255u) {
            ended = 1;
            break;
        }
        if (offset >= packet_size) return 0;
        uint8_t length = bytes[offset++];
        if ((size_t)length > packet_size - offset) return 0;
        const uint8_t *value = bytes + offset;
        switch (option) {
        case 53:
            if (has_type || length != 1u) return 0;
            parsed.message_type = value[0];
            has_type = 1;
            break;
        case 54:
            if (has_server || length != 4u) return 0;
            parsed.server_identifier = read_be32(value);
            has_server = 1;
            break;
        case 1:
            if (parsed.has_subnet_mask || length != 4u) return 0;
            parsed.subnet_mask = read_be32(value);
            parsed.has_subnet_mask = 1u;
            break;
        case 3:
            if (parsed.has_router || !length || (length % 4u)) return 0;
            for (size_t i = 0u; i < length; i += 4u)
                if (!ipv4_unicast(read_be32(value + i))) return 0;
            parsed.router = read_be32(value);
            parsed.has_router = 1u;
            break;
        case 6:
            if (parsed.has_dns || length < 4u || (length % 4u)) return 0;
            for (size_t i = 0u; i < length; i += 4u)
                if (!ipv4_unicast(read_be32(value + i))) return 0;
            parsed.dns_primary = read_be32(value);
            if (length >= 8u) parsed.dns_secondary = read_be32(value + 4);
            parsed.has_dns = 1u;
            break;
        case 51:
            if (parsed.has_lease || length != 4u) return 0;
            parsed.lease_seconds = read_be32(value);
            parsed.has_lease = 1u;
            break;
        case 58:
            if (parsed.has_renewal || length != 4u) return 0;
            parsed.renewal_seconds = read_be32(value);
            parsed.has_renewal = 1u;
            break;
        case 59:
            if (parsed.has_rebinding || length != 4u) return 0;
            parsed.rebinding_seconds = read_be32(value);
            parsed.has_rebinding = 1u;
            break;
        default:
            break;
        }
        offset += length;
    }
    if (!ended || !has_type || !has_server ||
        (parsed.message_type != 2u && parsed.message_type != 5u &&
         parsed.message_type != 6u) ||
        !ipv4_unicast(parsed.server_identifier))
        return 0;
    if (parsed.message_type == 6u) {
        if (parsed.offered_address != 0u) return 0;
    } else if (!ipv4_unicast(parsed.offered_address)) {
        return 0;
    }
    if (parsed.has_subnet_mask) {
        uint32_t mask = parsed.subnet_mask;
        int saw_zero = 0;
        uint8_t prefix = 0u;
        for (unsigned i = 0; i < 32u; ++i) {
            int bit = (int)((mask >> (31u - i)) & 1u);
            if (bit && saw_zero) return 0;
            if (bit) ++prefix;
            else saw_zero = 1;
        }
        if (!prefix) return 0;
        uint32_t host_mask = ~mask;
        if (prefix <= 30u) {
            uint32_t host = parsed.offered_address & host_mask;
            if (!host || host == host_mask) return 0;
        }
        if (parsed.has_router &&
            (parsed.router & mask) != (parsed.offered_address & mask))
            return 0;
    }
    if (parsed.has_router && !ipv4_unicast(parsed.router)) return 0;
    if (parsed.has_dns &&
        (!ipv4_unicast(parsed.dns_primary) ||
         (parsed.dns_secondary && !ipv4_unicast(parsed.dns_secondary))))
        return 0;
    if (parsed.message_type == 5u && parsed.has_lease) {
        if (parsed.lease_seconds < 3u) {
            if (parsed.has_renewal || parsed.has_rebinding) return 0;
        } else {
            uint32_t renewal = parsed.has_renewal
                ? parsed.renewal_seconds : parsed.lease_seconds / 2u;
            uint32_t rebinding = parsed.has_rebinding
                ? parsed.rebinding_seconds
                : (uint32_t)(((uint64_t)parsed.lease_seconds * 7u) / 8u);
            if (!renewal || renewal >= rebinding ||
                rebinding >= parsed.lease_seconds)
                return 0;
        }
    }
    *out = parsed;
    return 1;
}
