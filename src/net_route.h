#ifndef EDITEK_NET_ROUTE_H
#define EDITEK_NET_ROUTE_H

#include "netdev.h"

#define EDI_NET_ROUTE_MAX 16u

typedef struct {
    uint32_t network;
    uint32_t netmask;
    uint32_t gateway;
    uint32_t metric;
    uint8_t prefix_length;
    uint8_t valid;
    editek_net_device_t *device;
} editek_net_route_t;

typedef struct {
    editek_net_route_t routes[EDI_NET_ROUTE_MAX];
    size_t count;
} editek_net_route_table_t;

void editek_net_route_table_init(editek_net_route_table_t *table);
int editek_net_route_add(editek_net_route_table_t *table, uint32_t network,
                         uint8_t prefix_length, uint32_t gateway,
                         uint32_t metric, editek_net_device_t *device);
int editek_net_route_remove(editek_net_route_table_t *table,
                            uint32_t network, uint8_t prefix_length,
                            editek_net_device_t *device);
const editek_net_route_t *editek_net_route_lookup(
    const editek_net_route_table_t *table, uint32_t destination);

#endif
