#ifndef EDITEK_NET_UDP_H
#define EDITEK_NET_UDP_H

#include "net.h"

#define EDI_UDP_SOCKET_MAX 16u

typedef int (*editek_udp_socket_receive_fn)(
    uint32_t source_address, uint16_t source_port,
    const uint8_t *payload, size_t payload_size, void *context);

typedef struct {
    uint16_t local_port;
    editek_udp_socket_receive_fn receive;
    void *context;
    uint8_t bound;
} editek_udp_socket_t;

typedef struct {
    editek_udp_socket_t sockets[EDI_UDP_SOCKET_MAX];
    size_t count;
} editek_udp_socket_table_t;

void editek_udp_socket_table_init(editek_udp_socket_table_t *table);
int editek_udp_socket_bind(editek_udp_socket_table_t *table,
                           uint16_t local_port,
                           editek_udp_socket_receive_fn receive,
                           void *context);
int editek_udp_socket_unbind(editek_udp_socket_table_t *table,
                             uint16_t local_port);
int editek_udp_socket_dispatch(const editek_udp_socket_table_t *table,
                               const editek_ipv4_packet_t *ipv4,
                               const editek_udp_datagram_t *udp);

#endif
