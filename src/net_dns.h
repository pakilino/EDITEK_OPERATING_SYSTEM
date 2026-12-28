#ifndef EDITEK_NET_DNS_H
#define EDITEK_NET_DNS_H

#include <stddef.h>
#include <stdint.h>

#define EDI_DNS_NAME_MAX 253u

typedef struct {
    uint16_t transaction_id;
    uint32_t address;
    uint32_t ttl;
    uint16_t answer_count;
    char name[EDI_DNS_NAME_MAX + 1u];
} editek_dns_a_response_t;

/* Builds a standard DNS A-record query with recursion desired. */
int editek_dns_build_a_query(void *buffer, size_t capacity,
                             uint16_t transaction_id, const char *name,
                             size_t *packet_size_out);

/* Parses a matching successful DNS response containing an A record. */
int editek_dns_parse_a_response(const void *packet, size_t packet_size,
                                uint16_t expected_transaction_id,
                                const char *expected_name,
                                editek_dns_a_response_t *out);

#endif
