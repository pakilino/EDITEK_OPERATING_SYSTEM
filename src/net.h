#ifndef EDITEK_NET_H
#define EDITEK_NET_H

#include <stddef.h>
#include <stdint.h>

#define EDI_ETHERNET_HEADER_SIZE 14u
#define EDI_ETHERNET_MIN_FRAME_SIZE 60u
#define EDI_ETHERTYPE_IPV4 0x0800u
#define EDI_ETHERTYPE_ARP 0x0806u

typedef struct {
    uint8_t destination[6];
    uint8_t source[6];
    uint16_t ethertype;
    const uint8_t *payload;
    size_t payload_size;
} editek_ethernet_frame_t;

typedef struct {
    uint16_t source_port;
    uint16_t destination_port;
    uint32_t sequence;
    uint32_t acknowledgement;
    uint8_t header_length;
    uint16_t flags;
    uint16_t window;
    uint16_t checksum;
    uint16_t urgent_pointer;
    const uint8_t *payload;
    size_t payload_size;
} editek_tcp_segment_t;

typedef struct {
    uint8_t type;
    uint8_t code;
    uint16_t checksum;
    uint16_t identifier;
    uint16_t sequence;
    const uint8_t *payload;
    size_t payload_size;
} editek_icmpv4_message_t;

typedef struct {
    uint16_t source_port;
    uint16_t destination_port;
    uint16_t length;
    uint16_t checksum;
    const uint8_t *payload;
    size_t payload_size;
} editek_udp_datagram_t;

#define EDI_ARP_CACHE_CAPACITY 16u

typedef struct {
    uint32_t ipv4;
    uint8_t mac[6];
    uint8_t valid;
    uint64_t last_seen_ms;
} editek_arp_cache_entry_t;

typedef struct {
    editek_arp_cache_entry_t entries[EDI_ARP_CACHE_CAPACITY];
    size_t count;
} editek_arp_cache_t;

typedef struct {
    uint16_t operation;
    uint8_t sender_mac[6];
    uint32_t sender_ipv4;
    uint8_t target_mac[6];
    uint32_t target_ipv4;
} editek_arp_packet_t;

typedef struct {
    uint8_t header_length;
    uint8_t ttl;
    uint8_t protocol;
    uint16_t total_length;
    uint16_t identification;
    uint16_t fragment_field;
    uint32_t source;
    uint32_t destination;
    const uint8_t *payload;
    size_t payload_size;
} editek_ipv4_packet_t;

/* Parses an Ethernet II frame. Length-field 802.3 frames are not accepted. */
int editek_ethernet_parse(const void *frame, size_t frame_size,
                          editek_ethernet_frame_t *out);

/* Computes the IPv4 TCP checksum; the segment checksum field must be zero. */
uint16_t editek_tcp_checksum_ipv4(uint32_t source, uint32_t destination,
                                  const void *segment, size_t length);

/* Builds a 20-byte-header TCP segment with an IPv4 pseudo-header checksum. */
int editek_tcp_build_ipv4(void *buffer, size_t capacity,
                          uint32_t source, uint32_t destination,
                          uint16_t source_port, uint16_t destination_port,
                          uint32_t sequence, uint32_t acknowledgement,
                          uint16_t flags, uint16_t window,
                          uint16_t urgent_pointer,
                          const void *payload, size_t payload_size,
                          size_t *segment_size_out);

/* Validates TCP header bounds and its mandatory IPv4 pseudo-header checksum. */
int editek_tcp_parse_ipv4(uint32_t source, uint32_t destination,
                          const void *segment, size_t segment_size,
                          editek_tcp_segment_t *out);

/* Builds an ICMPv4 echo request (type 8) or reply (type 0). */
int editek_icmpv4_build_echo(void *buffer, size_t capacity, uint8_t type,
                             uint16_t identifier, uint16_t sequence,
                             const void *payload, size_t payload_size,
                             size_t *message_size_out);

/* Validates the ICMPv4 message checksum and parses echo identifiers. */
int editek_icmpv4_parse(const void *message, size_t message_size,
                        editek_icmpv4_message_t *out);

/* Computes an IPv4 UDP checksum; the datagram checksum field must be zero. */
uint16_t editek_udp_checksum_ipv4(uint32_t source, uint32_t destination,
                                  const void *datagram, size_t length);

/* Builds a UDP datagram with an IPv4 pseudo-header checksum. */
int editek_udp_build_ipv4(void *buffer, size_t capacity,
                          uint32_t source, uint32_t destination,
                          uint16_t source_port, uint16_t destination_port,
                          const void *payload, size_t payload_size,
                          size_t *datagram_size_out);

/* Parses a UDP datagram and validates a nonzero IPv4 UDP checksum. */
int editek_udp_parse_ipv4(uint32_t source, uint32_t destination,
                          const void *datagram, size_t datagram_size,
                          editek_udp_datagram_t *out);

/* Fixed-size caller-owned ARP cache; a full cache rejects new entries. */
void editek_arp_cache_init(editek_arp_cache_t *cache);
int editek_arp_cache_update_at(editek_arp_cache_t *cache, uint32_t ipv4,
                               const uint8_t mac[6], uint64_t now_ms);
int editek_arp_cache_update(editek_arp_cache_t *cache, uint32_t ipv4,
                            const uint8_t mac[6]);
int editek_arp_cache_lookup_at(const editek_arp_cache_t *cache, uint32_t ipv4,
                               uint8_t mac_out[6], uint64_t now_ms,
                               uint64_t max_age_ms);
int editek_arp_cache_lookup(const editek_arp_cache_t *cache, uint32_t ipv4,
                            uint8_t mac_out[6]);
size_t editek_arp_cache_expire(editek_arp_cache_t *cache, uint64_t now_ms,
                               uint64_t max_age_ms);
int editek_arp_cache_remove(editek_arp_cache_t *cache, uint32_t ipv4);

/* Builds a 28-byte Ethernet/IPv4 ARP request or reply payload. */
int editek_arp_build_packet(void *buffer, size_t capacity, uint16_t operation,
                            const uint8_t sender_mac[6], uint32_t sender_ipv4,
                            const uint8_t target_mac[6], uint32_t target_ipv4);

/* Parses Ethernet/IPv4 ARP requests and replies with validated field sizes. */
int editek_arp_parse(const void *packet, size_t packet_size,
                     editek_arp_packet_t *out);

/* Returns the one's-complement checksum; a valid complete header returns 0. */
uint16_t editek_ipv4_checksum(const void *data, size_t length);

/* Builds a bounded IPv4 packet with a 20-byte header and caller payload. */
int editek_ipv4_build_packet(void *buffer, size_t capacity,
                             uint32_t source, uint32_t destination,
                             uint8_t protocol, uint8_t ttl,
                             uint16_t identification, uint16_t fragment_field,
                             const void *payload, size_t payload_size,
                             size_t *packet_size_out);

/* Validates IPv4 version, IHL, total length, flags, and header checksum. */
int editek_ipv4_parse(const void *packet, size_t packet_size,
                      editek_ipv4_packet_t *out);

#endif
