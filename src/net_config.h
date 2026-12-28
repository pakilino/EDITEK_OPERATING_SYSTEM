#ifndef EDITEK_NET_CONFIG_H
#define EDITEK_NET_CONFIG_H

#include <stdint.h>

typedef struct {
    uint32_t address;
    uint32_t netmask;
    uint32_t gateway;
    uint32_t dns_primary;
    uint32_t dns_secondary;
    uint8_t dhcp_enabled;
} editek_net_config_t;

/* IPv4 values are stored as host-order 0xAABBCCDD integers. */
int editek_net_config_valid(const editek_net_config_t *config);

#endif
