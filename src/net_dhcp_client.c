#include "net_dhcp_client.h"

static int dhcp_client_mac_valid(const uint8_t mac[6]) {
    if (!mac || (mac[0] & 1u)) return 0;
    uint8_t any = 0u;
    for (size_t i = 0; i < 6u; ++i) any |= mac[i];
    return any != 0u;
}

static int dhcp_client_send(editek_dhcp_client_t *client,
                            const void *dhcp_payload, size_t dhcp_size) {
    uint8_t udp[300];
    uint8_t ipv4[320];
    size_t udp_size = 0u, ipv4_size = 0u;
    if (!editek_udp_build_ipv4(udp, sizeof(udp), 0u, 0xFFFFFFFFu,
                               68u, 67u, dhcp_payload, dhcp_size, &udp_size) ||
        !editek_ipv4_build_packet(ipv4, sizeof(ipv4), 0u, 0xFFFFFFFFu,
                                  17u, 128u, (uint16_t)client->transaction_id,
                                  0u, udp, udp_size, &ipv4_size))
        return 0;
    return editek_net_send_ipv4(client->device, client->routes,
                                client->arp_cache, 0xFFFFFFFFu,
                                ipv4, ipv4_size, client->frame_buffer,
                                client->frame_capacity,
                                &client->last_frame_size);
}


static uint64_t dhcp_retry_delay(uint8_t retries) {
    uint64_t delay = 4000u;
    while (retries-- && delay < 32000u) delay *= 2u;
    return delay > 32000u ? 32000u : delay;
}

static uint64_t dhcp_deadline(uint64_t now_ms, uint64_t delay) {
    return now_ms > UINT64_MAX - delay ? UINT64_MAX : now_ms + delay;
}

static int dhcp_client_send_current(editek_dhcp_client_t *client) {
    uint8_t dhcp[280];
    size_t dhcp_size = 0u;
    int built = 0;
    if (client->state == EDI_DHCP_CLIENT_SELECTING) {
        built = editek_dhcp_build_discover(dhcp, sizeof(dhcp),
                                           client->transaction_id,
                                           client->client_mac, &dhcp_size);
    } else if (client->state == EDI_DHCP_CLIENT_REQUESTING) {
        built = editek_dhcp_build_request(dhcp, sizeof(dhcp),
                                          client->transaction_id,
                                          client->client_mac,
                                          client->offered_address,
                                          client->server_identifier,
                                          &dhcp_size);
    }
    return built && dhcp_client_send(client, dhcp, dhcp_size);
}

int editek_dhcp_client_init(editek_dhcp_client_t *client,
                            editek_net_device_t *device,
                            const editek_net_route_table_t *routes,
                            const editek_arp_cache_t *arp_cache,
                            editek_net_config_t *configuration,
                            uint32_t transaction_id,
                            const uint8_t client_mac[6],
                            void *frame_buffer, size_t frame_capacity) {
    if (!client || !device || !device->initialized || !routes || !arp_cache ||
        !configuration || !dhcp_client_mac_valid(client_mac) ||
        !frame_buffer || frame_capacity < EDI_ETHERNET_MIN_FRAME_SIZE)
        return 0;
    client->device = device;
    client->routes = routes;
    client->arp_cache = arp_cache;
    client->configuration = configuration;
    for (size_t i = 0; i < 6u; ++i) client->client_mac[i] = client_mac[i];
    client->transaction_id = transaction_id;
    client->offered_address = 0u;
    client->server_identifier = 0u;
    client->lease_seconds = 0u;
    client->renewal_seconds = 0u;
    client->rebinding_seconds = 0u;
    client->lease_deadline_ms = 0u;
    client->renewal_deadline_ms = 0u;
    client->rebinding_deadline_ms = 0u;
    client->lease_phase = EDI_DHCP_LEASE_PHASE_NONE;
    client->now_ms = 0u;
    client->retry_deadline_ms = 0u;
    client->retry_count = 0u;
    client->state = EDI_DHCP_CLIENT_IDLE;
    client->frame_buffer = frame_buffer;
    client->frame_capacity = frame_capacity;
    client->last_frame_size = 0u;
    return 1;
}

int editek_dhcp_client_start(editek_dhcp_client_t *client) {
    if (!client || (client->state != EDI_DHCP_CLIENT_IDLE &&
                    client->state != EDI_DHCP_CLIENT_FAILED))
        return 0;
    client->offered_address = 0u;
    client->server_identifier = 0u;
    client->lease_seconds = 0u;
    client->renewal_seconds = 0u;
    client->rebinding_seconds = 0u;
    client->lease_deadline_ms = 0u;
    client->renewal_deadline_ms = 0u;
    client->rebinding_deadline_ms = 0u;
    client->lease_phase = EDI_DHCP_LEASE_PHASE_NONE;
    *client->configuration = (editek_net_config_t){0};
    client->state = EDI_DHCP_CLIENT_SELECTING;
    uint8_t dhcp[280];
    size_t dhcp_size = 0u;
    if (!editek_dhcp_build_discover(dhcp, sizeof(dhcp),
                                    client->transaction_id,
                                    client->client_mac, &dhcp_size) ||
        !dhcp_client_send(client, dhcp, dhcp_size)) {
        client->state = EDI_DHCP_CLIENT_FAILED;
        return 0;
    }
    client->retry_count = 0u;
    client->retry_deadline_ms = dhcp_deadline(client->now_ms, 4000u);
    return 1;
}

int editek_dhcp_client_handle_datagram(editek_dhcp_client_t *client,
                                       const editek_ipv4_packet_t *ipv4,
                                       const editek_udp_datagram_t *udp) {
    if (!client || !ipv4 || !udp || ipv4->protocol != 17u ||
        udp->source_port != 67u || udp->destination_port != 68u ||
        (client->state != EDI_DHCP_CLIENT_SELECTING &&
         client->state != EDI_DHCP_CLIENT_REQUESTING))
        return 0;
    editek_dhcp_reply_t reply;
    if (!editek_dhcp_parse_reply(udp->payload, udp->payload_size,
                                 client->transaction_id,
                                 client->client_mac, &reply))
        return 0;

    if (client->state == EDI_DHCP_CLIENT_SELECTING) {
        if (reply.message_type != 2u || !reply.has_subnet_mask) return 0;
        client->offered_address = reply.offered_address;
        client->server_identifier = reply.server_identifier;
        client->state = EDI_DHCP_CLIENT_REQUESTING;
        uint8_t dhcp[280];
        size_t dhcp_size = 0u;
        if (!editek_dhcp_build_request(dhcp, sizeof(dhcp),
                                       client->transaction_id,
                                       client->client_mac,
                                       client->offered_address,
                                       client->server_identifier,
                                       &dhcp_size) ||
            !dhcp_client_send(client, dhcp, dhcp_size)) {
            client->state = EDI_DHCP_CLIENT_FAILED;
            return 0;
        }
        client->retry_count = 0u;
        client->retry_deadline_ms = dhcp_deadline(client->now_ms, 4000u);
        return 1;
    }

    if (reply.message_type == 6u) {
        if (reply.server_identifier != client->server_identifier)
            return 0;
        client->offered_address = 0u;
        client->server_identifier = 0u;
        client->lease_seconds = 0u;
        client->renewal_seconds = 0u;
        client->rebinding_seconds = 0u;
        client->lease_deadline_ms = 0u;
        client->renewal_deadline_ms = 0u;
        client->rebinding_deadline_ms = 0u;
        client->lease_phase = EDI_DHCP_LEASE_PHASE_NONE;
        *client->configuration = (editek_net_config_t){0};
        client->retry_deadline_ms = 0u;
        client->retry_count = 0u;
        client->state = EDI_DHCP_CLIENT_FAILED;
        return 1;
    }
    if (reply.message_type != 5u ||
        reply.offered_address != client->offered_address ||
        reply.server_identifier != client->server_identifier ||
        !reply.has_subnet_mask || !reply.has_lease ||
        !reply.lease_seconds)
        return 0;
    editek_net_config_t configuration = {
        .address = reply.offered_address,
        .netmask = reply.subnet_mask,
        .gateway = reply.has_router ? reply.router : 0u,
        .dns_primary = reply.has_dns ? reply.dns_primary : 0u,
        .dns_secondary = reply.has_dns ? reply.dns_secondary : 0u,
        .dhcp_enabled = 1u
    };
    if (!editek_net_config_valid(&configuration)) {
        client->state = EDI_DHCP_CLIENT_FAILED;
        return 0;
    }
    *client->configuration = configuration;
    client->lease_seconds = reply.lease_seconds;
    if (reply.lease_seconds >= 3u) {
        client->renewal_seconds = reply.has_renewal
            ? reply.renewal_seconds : reply.lease_seconds / 2u;
        client->rebinding_seconds = reply.has_rebinding
            ? reply.rebinding_seconds
            : (uint32_t)(((uint64_t)reply.lease_seconds * 7u) / 8u);
    } else {
        client->renewal_seconds = 0u;
        client->rebinding_seconds = 0u;
    }
    client->renewal_deadline_ms = dhcp_deadline(
        client->now_ms, (uint64_t)client->renewal_seconds * 1000u);
    client->rebinding_deadline_ms = dhcp_deadline(
        client->now_ms, (uint64_t)client->rebinding_seconds * 1000u);
    client->lease_deadline_ms = reply.lease_seconds == UINT32_MAX
        ? UINT64_MAX
        : dhcp_deadline(client->now_ms,
                        (uint64_t)reply.lease_seconds * 1000u);
    client->lease_phase = EDI_DHCP_LEASE_PHASE_ACTIVE;
    client->state = EDI_DHCP_CLIENT_BOUND;
    client->retry_deadline_ms = 0u;
    client->retry_count = 0u;
    return 1;
}

int editek_dhcp_client_udp_handler(editek_net_device_t *device,
                                   const editek_ipv4_packet_t *ipv4,
                                   const editek_udp_datagram_t *udp,
                                   void *context) {
    editek_dhcp_client_t *client = (editek_dhcp_client_t *)context;
    if (!client || device != client->device) return 0;
    return editek_dhcp_client_handle_datagram(client, ipv4, udp);
}

int editek_dhcp_client_tick(editek_dhcp_client_t *client, uint64_t now_ms) {
    if (!client) return 0;
    client->now_ms = now_ms;
    if (client->state == EDI_DHCP_CLIENT_IDLE)
        return 1;
    if (client->state == EDI_DHCP_CLIENT_BOUND) {
        if (client->lease_deadline_ms != UINT64_MAX &&
            now_ms >= client->lease_deadline_ms) {
            *client->configuration = (editek_net_config_t){0};
            client->lease_phase = EDI_DHCP_LEASE_PHASE_EXPIRED;
            client->state = EDI_DHCP_CLIENT_FAILED;
            return 0;
        }
        if (client->rebinding_deadline_ms &&
            now_ms >= client->rebinding_deadline_ms)
            client->lease_phase = EDI_DHCP_LEASE_PHASE_REBINDING_DUE;
        else if (client->renewal_deadline_ms &&
                 now_ms >= client->renewal_deadline_ms)
            client->lease_phase = EDI_DHCP_LEASE_PHASE_RENEWAL_DUE;
        else
            client->lease_phase = EDI_DHCP_LEASE_PHASE_ACTIVE;
        return 1;
    }
    if (client->state != EDI_DHCP_CLIENT_SELECTING &&
        client->state != EDI_DHCP_CLIENT_REQUESTING)
        return 0;
    if (now_ms < client->retry_deadline_ms) return 1;
    if (client->retry_count >= 4u) {
        client->state = EDI_DHCP_CLIENT_FAILED;
        client->retry_deadline_ms = 0u;
        return 0;
    }
    if (!dhcp_client_send_current(client)) {
        client->state = EDI_DHCP_CLIENT_FAILED;
        client->retry_deadline_ms = 0u;
        return 0;
    }
    ++client->retry_count;
    client->retry_deadline_ms =
        dhcp_deadline(now_ms, dhcp_retry_delay(client->retry_count));
    return 1;
}

