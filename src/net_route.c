#include "net_route.h"

static uint32_t prefix_mask(uint8_t prefix_length) {
    if (!prefix_length) return 0u;
    return 0xFFFFFFFFu << (32u - prefix_length);
}

void editek_net_route_table_init(editek_net_route_table_t *table) {
    if (!table) return;
    table->count = 0u;
    for (size_t i = 0; i < EDI_NET_ROUTE_MAX; ++i) {
        table->routes[i].network = 0u;
        table->routes[i].netmask = 0u;
        table->routes[i].gateway = 0u;
        table->routes[i].metric = 0u;
        table->routes[i].prefix_length = 0u;
        table->routes[i].valid = 0u;
        table->routes[i].device = 0;
    }
}

int editek_net_route_add(editek_net_route_table_t *table, uint32_t network,
                         uint8_t prefix_length, uint32_t gateway,
                         uint32_t metric, editek_net_device_t *device) {
    if (!table || prefix_length > 32u || !device || !device->initialized)
        return 0;
    if (gateway && (gateway == 0xFFFFFFFFu || (gateway >> 28) >= 0xEu))
        return 0;
    uint32_t mask = prefix_mask(prefix_length);
    network &= mask;
    size_t free_slot = EDI_NET_ROUTE_MAX;
    for (size_t i = 0; i < EDI_NET_ROUTE_MAX; ++i) {
        editek_net_route_t *route = &table->routes[i];
        if (!route->valid) {
            if (free_slot == EDI_NET_ROUTE_MAX) free_slot = i;
            continue;
        }
        if (route->network == network &&
            route->prefix_length == prefix_length &&
            route->device == device) {
            route->netmask = mask;
            route->gateway = gateway;
            route->metric = metric;
            return 1;
        }
    }
    if (free_slot == EDI_NET_ROUTE_MAX) return 0;
    editek_net_route_t *route = &table->routes[free_slot];
    route->network = network;
    route->netmask = mask;
    route->gateway = gateway;
    route->metric = metric;
    route->prefix_length = prefix_length;
    route->device = device;
    route->valid = 1u;
    ++table->count;
    return 1;
}

int editek_net_route_remove(editek_net_route_table_t *table,
                            uint32_t network, uint8_t prefix_length,
                            editek_net_device_t *device) {
    if (!table || prefix_length > 32u || !device) return 0;
    uint32_t mask = prefix_mask(prefix_length);
    network &= mask;
    for (size_t i = 0; i < EDI_NET_ROUTE_MAX; ++i) {
        editek_net_route_t *route = &table->routes[i];
        if (!route->valid || route->network != network ||
            route->prefix_length != prefix_length || route->device != device)
            continue;
        route->valid = 0u;
        route->device = 0;
        if (table->count) --table->count;
        return 1;
    }
    return 0;
}

const editek_net_route_t *editek_net_route_lookup(
    const editek_net_route_table_t *table, uint32_t destination) {
    if (!table) return 0;
    const editek_net_route_t *best = 0;
    for (size_t i = 0; i < EDI_NET_ROUTE_MAX; ++i) {
        const editek_net_route_t *route = &table->routes[i];
        if (!route->valid ||
            (destination & route->netmask) != route->network)
            continue;
        if (!best || route->prefix_length > best->prefix_length ||
            (route->prefix_length == best->prefix_length &&
             route->metric < best->metric))
            best = route;
    }
    return best;
}
