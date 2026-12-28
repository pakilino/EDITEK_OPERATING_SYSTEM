#include "net_config.h"

static int ipv4_unicast(uint32_t address) {
    return address != 0u && address != 0xFFFFFFFFu &&
           (address >> 28) < 0xEu;
}

static int netmask_prefix(uint32_t mask, uint8_t *prefix) {
    int saw_zero = 0;
    uint8_t bits = 0u;
    for (unsigned i = 0; i < 32u; ++i) {
        int bit = (int)((mask >> (31u - i)) & 1u);
        if (bit) {
            if (saw_zero) return 0;
            ++bits;
        } else {
            saw_zero = 1;
        }
    }
    if (!bits) return 0;
    if (prefix) *prefix = bits;
    return 1;
}

int editek_net_config_valid(const editek_net_config_t *config) {
    if (!config || config->dhcp_enabled > 1u) return 0;
    if (config->dns_primary && !ipv4_unicast(config->dns_primary)) return 0;
    if (config->dns_secondary && !ipv4_unicast(config->dns_secondary)) return 0;

    if (config->dhcp_enabled) {
        if (config->address || config->netmask || config->gateway) return 0;
        return 1;
    }

    uint8_t prefix;
    if (!ipv4_unicast(config->address) ||
        !netmask_prefix(config->netmask, &prefix))
        return 0;
    uint32_t network = config->address & config->netmask;
    uint32_t host_mask = ~config->netmask;
    if (prefix <= 30u) {
        uint32_t host = config->address & host_mask;
        if (!host || host == host_mask) return 0;
    }
    if (config->gateway &&
        (!ipv4_unicast(config->gateway) ||
         (config->gateway & config->netmask) != network))
        return 0;
    return 1;
}
