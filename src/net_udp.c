#include "net_udp.h"

void editek_udp_socket_table_init(editek_udp_socket_table_t *table) {
    if (!table) return;
    table->count = 0u;
    for (size_t i = 0; i < EDI_UDP_SOCKET_MAX; ++i) {
        table->sockets[i].local_port = 0u;
        table->sockets[i].receive = 0;
        table->sockets[i].context = 0;
        table->sockets[i].bound = 0u;
    }
}

int editek_udp_socket_bind(editek_udp_socket_table_t *table,
                           uint16_t local_port,
                           editek_udp_socket_receive_fn receive,
                           void *context) {
    if (!table || !local_port || !receive) return 0;
    size_t free_slot = EDI_UDP_SOCKET_MAX;
    for (size_t i = 0; i < EDI_UDP_SOCKET_MAX; ++i) {
        editek_udp_socket_t *socket = &table->sockets[i];
        if (!socket->bound) {
            if (free_slot == EDI_UDP_SOCKET_MAX) free_slot = i;
            continue;
        }
        if (socket->local_port == local_port) return 0;
    }
    if (free_slot == EDI_UDP_SOCKET_MAX) return 0;
    editek_udp_socket_t *socket = &table->sockets[free_slot];
    socket->local_port = local_port;
    socket->receive = receive;
    socket->context = context;
    socket->bound = 1u;
    ++table->count;
    return 1;
}

int editek_udp_socket_unbind(editek_udp_socket_table_t *table,
                             uint16_t local_port) {
    if (!table || !local_port) return 0;
    for (size_t i = 0; i < EDI_UDP_SOCKET_MAX; ++i) {
        editek_udp_socket_t *socket = &table->sockets[i];
        if (!socket->bound || socket->local_port != local_port) continue;
        socket->local_port = 0u;
        socket->receive = 0;
        socket->context = 0;
        socket->bound = 0u;
        if (table->count) --table->count;
        return 1;
    }
    return 0;
}

int editek_udp_socket_dispatch(const editek_udp_socket_table_t *table,
                               const editek_ipv4_packet_t *ipv4,
                               const editek_udp_datagram_t *udp) {
    if (!table || !ipv4 || !udp || ipv4->protocol != 17u ||
        !udp->destination_port || (udp->payload_size && !udp->payload))
        return 0;
    for (size_t i = 0; i < EDI_UDP_SOCKET_MAX; ++i) {
        const editek_udp_socket_t *socket = &table->sockets[i];
        if (!socket->bound || socket->local_port != udp->destination_port)
            continue;
        if (!socket->receive) return 0;
        return socket->receive(ipv4->source, udp->source_port,
                               udp->payload, udp->payload_size,
                               socket->context) > 0;
    }
    return 0;
}
