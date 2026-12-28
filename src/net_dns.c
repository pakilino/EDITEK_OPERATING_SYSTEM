#include "net_dns.h"

static uint16_t read_be16(const uint8_t *p) {
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}

static void write_be16(uint8_t *p, uint16_t value) {
    p[0] = (uint8_t)(value >> 8);
    p[1] = (uint8_t)value;
}
static uint32_t read_be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

int editek_dns_build_a_query(void *buffer, size_t capacity,
                             uint16_t transaction_id, const char *name,
                             size_t *packet_size_out) {
    if (!buffer || !name || !packet_size_out) return 0;
    size_t name_length = 0u;
    while (name_length <= EDI_DNS_NAME_MAX && name[name_length])
        ++name_length;
    if (!name_length || name_length > EDI_DNS_NAME_MAX ||
        name[0] == '.' || name[name_length - 1u] == '.')
        return 0;

    size_t wire_length = 1u;
    size_t label_length = 0u;
    for (size_t i = 0; i < name_length; ++i) {
        char ch = name[i];
        if (ch == '.') {
            if (!label_length || label_length > 63u) return 0;
            wire_length += 1u;
            label_length = 0u;
        } else {
            uint8_t c = (uint8_t)ch;
            if (c < 0x21u || c > 0x7Eu) return 0;
            ++label_length;
            if (label_length > 63u) return 0;
            ++wire_length;
        }
    }
    if (!label_length || ++wire_length > 255u ||
        capacity < 12u + wire_length + 4u)
        return 0;

    uint8_t *bytes = (uint8_t *)buffer;
    for (size_t i = 0; i < 12u; ++i) bytes[i] = 0u;
    write_be16(bytes, transaction_id);
    write_be16(bytes + 2, 0x0100u);
    write_be16(bytes + 4, 1u);
    size_t offset = 12u;
    size_t start = 0u;
    for (size_t i = 0; i <= name_length; ++i) {
        if (i != name_length && name[i] != '.') continue;
        size_t length = i - start;
        bytes[offset++] = (uint8_t)length;
        for (size_t j = start; j < i; ++j)
            bytes[offset++] = (uint8_t)name[j];
        start = i + 1u;
    }
    bytes[offset++] = 0u;
    write_be16(bytes + offset, 1u);
    write_be16(bytes + offset + 2u, 1u);
    offset += 4u;
    *packet_size_out = offset;
    return 1;
}

static int dns_name_decode(const uint8_t *packet, size_t packet_size,
                           size_t start, char *out, size_t capacity,
                           size_t *consumed) {
    if (!packet || !out || !capacity || !consumed || start >= packet_size)
        return 0;
    size_t cursor = start;
    size_t output_length = 0u;
    size_t original_consumed = 0u;
    int jumped = 0;
    for (unsigned steps = 0; steps < 128u; ++steps) {
        if (cursor >= packet_size) return 0;
        uint8_t label = packet[cursor++];
        if ((label & 0xC0u) == 0xC0u) {
            if (cursor >= packet_size) return 0;
            uint16_t pointer = (uint16_t)(((uint16_t)(label & 0x3Fu) << 8) |
                                          packet[cursor++]);
            if (pointer >= packet_size || pointer >= cursor - 2u) return 0;
            if (!jumped) original_consumed = cursor - start;
            jumped = 1;
            cursor = pointer;
            continue;
        }
        if (label & 0xC0u) return 0;
        if (!label) {
            if (!jumped) original_consumed = cursor - start;
            if (!output_length || output_length >= capacity) return 0;
            out[output_length] = '\0';
            *consumed = original_consumed;
            return 1;
        }
        if (label > 63u || (size_t)label > packet_size - cursor)
            return 0;
        if (output_length) {
            if (output_length + 1u >= capacity) return 0;
            out[output_length++] = '.';
        }
        if ((size_t)label > capacity - output_length - 1u) return 0;
        for (size_t i = 0; i < label; ++i) {
            uint8_t ch = packet[cursor + i];
            if (ch < 0x21u || ch > 0x7Eu || ch == '.') return 0;
            out[output_length++] = (char)ch;
        }
        cursor += label;
    }
    return 0;
}

static int dns_name_equal(const char *a, const char *b) {
    if (!a || !b) return 0;
    size_t i = 0u;
    while (a[i] && b[i]) {
        char x = a[i], y = b[i];
        if (x >= 'A' && x <= 'Z') x = (char)(x - 'A' + 'a');
        if (y >= 'A' && y <= 'Z') y = (char)(y - 'A' + 'a');
        if (x != y) return 0;
        ++i;
    }
    return a[i] == b[i];
}

static int dns_ipv4_unicast(uint32_t address) {
    return address != 0u && address != 0xFFFFFFFFu &&
           (address >> 28) < 0xEu;
}

int editek_dns_parse_a_response(const void *packet, size_t packet_size,
                                uint16_t expected_transaction_id,
                                const char *expected_name,
                                editek_dns_a_response_t *out) {
    if (!packet || !expected_name || !expected_name[0] || !out ||
        packet_size < 12u)
        return 0;
    const uint8_t *bytes = (const uint8_t *)packet;
    if (read_be16(bytes) != expected_transaction_id) return 0;
    uint16_t flags = read_be16(bytes + 2);
    if (!(flags & 0x8000u) || (flags & 0x7800u) ||
        (flags & 0x0200u) || (flags & 0x000Fu))
        return 0;
    uint16_t questions = read_be16(bytes + 4);
    uint16_t answers = read_be16(bytes + 6);
    if (questions != 1u || !answers) return 0;

    size_t offset = 12u, consumed = 0u;
    char question_name[EDI_DNS_NAME_MAX + 1u];
    if (!dns_name_decode(bytes, packet_size, offset, question_name,
                         sizeof(question_name), &consumed))
        return 0;
    offset += consumed;
    if (offset > packet_size || packet_size - offset < 4u) return 0;
    uint16_t question_type = read_be16(bytes + offset);
    uint16_t question_class = read_be16(bytes + offset + 2u);
    offset += 4u;
    if (question_type != 1u || question_class != 1u ||
        !dns_name_equal(question_name, expected_name))
        return 0;

    for (uint16_t i = 0; i < answers; ++i) {
        char answer_name[EDI_DNS_NAME_MAX + 1u];
        if (!dns_name_decode(bytes, packet_size, offset, answer_name,
                             sizeof(answer_name), &consumed))
            return 0;
        if (consumed > packet_size - offset) return 0;
        offset += consumed;
        if (offset > packet_size || packet_size - offset < 10u) return 0;
        uint16_t type = read_be16(bytes + offset);
        uint16_t klass = read_be16(bytes + offset + 2u);
        uint32_t ttl = read_be32(bytes + offset + 4u);
        uint16_t data_length = read_be16(bytes + offset + 8u);
        offset += 10u;
        if ((size_t)data_length > packet_size - offset) return 0;
        if (type == 1u && klass == 1u && data_length == 4u &&
            dns_name_equal(answer_name, expected_name)) {
            uint32_t address = read_be32(bytes + offset);
            if (!dns_ipv4_unicast(address)) return 0;
            out->transaction_id = expected_transaction_id;
            out->address = address;
            out->ttl = ttl;
            out->answer_count = answers;
            size_t n = 0u;
            while (question_name[n] && n < EDI_DNS_NAME_MAX) {
                out->name[n] = question_name[n];
                ++n;
            }
            out->name[n] = '\0';
            return 1;
        }
        offset += data_length;
    }
    return 0;
}
