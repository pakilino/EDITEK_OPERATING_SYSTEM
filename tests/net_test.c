#include "net.h"
#include "netdev.h"
#include "net_route.h"
#include "net_config.h"
#include "net_dhcp.h"
#include "net_dns.h"
#include "net_stack.h"
#include "net_arp_endpoint.h"
#include "net_icmp_echo.h"
#include "net_loopback.h"
#include "net_udp.h"
#include "net_dhcp_client.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static void write_be16(uint8_t *p, uint16_t value) {
    p[0] = (uint8_t)(value >> 8);
    p[1] = (uint8_t)value;
}

static size_t netdev_tx_count;
static size_t netdev_rx_count;
static int netdev_tx_result = 1;
static uint8_t captured_frame[1600];
static size_t captured_frame_size;
static int capture_netdev_transmit(editek_net_device_t *device,
                                   const void *frame, size_t frame_size);

static int test_netdev_transmit(editek_net_device_t *device,
                                const void *frame, size_t frame_size) {
    assert(device->driver_context == (void *)(uintptr_t)0x1234u);
    assert(frame != 0);
    assert(frame_size >= EDI_ETHERNET_HEADER_SIZE);
    ++netdev_tx_count;
    return netdev_tx_result;
}

static void test_netdev_receive(editek_net_device_t *device,
                                const void *frame, size_t frame_size) {
    assert(device->driver_context == (void *)(uintptr_t)0x1234u);
    assert(frame != 0);
    assert(frame_size >= EDI_ETHERNET_HEADER_SIZE);
    ++netdev_rx_count;
}

static void test_dns_build(void) {
    uint8_t packet[64] = {0};
    size_t size = 0u;
    assert(editek_dns_build_a_query(packet, sizeof(packet), 0x1234u,
                                    "www.example.com", &size));
    assert(size == 33u);
    assert(packet[0] == 0x12u && packet[1] == 0x34u);
    assert(packet[2] == 0x01u && packet[3] == 0x00u);
    assert(packet[4] == 0u && packet[5] == 1u);
    assert(packet[12] == 3u);
    assert(packet[29] == 0u && packet[30] == 1u);
    assert(packet[31] == 0u && packet[32] == 1u);
    size_t unchanged = size;
    assert(!editek_dns_build_a_query(packet, 32u, 0x1234u,
                                     "www.example.com", &size));
    assert(size == unchanged);
    assert(!editek_dns_build_a_query(packet, sizeof(packet), 0x1234u,
                                     ".example.com", &size));
    assert(!editek_dns_build_a_query(packet, sizeof(packet), 0x1234u,
                                     "example..com", &size));
    assert(!editek_dns_build_a_query(packet, sizeof(packet), 0x1234u,
                                     "example.com.", &size));
    assert(!editek_dns_build_a_query(packet, sizeof(packet), 0x1234u,
                                     "a b.example", &size));
    assert(!editek_dns_build_a_query(packet, sizeof(packet), 0x1234u,
                                     0, &size));
}

static void test_dns(void) {
    uint8_t packet[64] = {
        0x12,0x34, 0x81,0x80, 0,1, 0,1, 0,0, 0,0,
        3,'w','w','w', 7,'e','x','a','m','p','l','e',
        3,'c','o','m',0, 0,1, 0,1,
        0xC0,0x0C, 0,1, 0,1, 0,0,0,60, 0,4,
        93,184,216,34
    };
    editek_dns_a_response_t response;
    assert(editek_dns_parse_a_response(packet, 49u, 0x1234u,
                                       "www.example.com", &response));
    assert(response.address == 0x5DB8D822u);
    assert(response.ttl == 60u);
    assert(response.answer_count == 1u);
    assert(strcmp(response.name, "www.example.com") == 0);
    assert(editek_dns_parse_a_response(packet, 49u, 0x1234u,
                                       "WWW.EXAMPLE.COM", &response));
    assert(!editek_dns_parse_a_response(packet, 49u, 0x1235u,
                                        "www.example.com", &response));
    assert(!editek_dns_parse_a_response(packet, 49u, 0x1234u,
                                        "other.example.com", &response));
    assert(!editek_dns_parse_a_response(packet, 11u, 0x1234u,
                                        "www.example.com", &response));
    packet[2] = 0x01u;
    assert(!editek_dns_parse_a_response(packet, 49u, 0x1234u,
                                        "www.example.com", &response));
    packet[2] = 0x81u;
    packet[3] = 0x83u;
    assert(!editek_dns_parse_a_response(packet, 49u, 0x1234u,
                                        "www.example.com", &response));
    packet[3] = 0x80u;
    packet[33] = 0xFFu;
    packet[34] = 0xFFu;
    assert(!editek_dns_parse_a_response(packet, 49u, 0x1234u,
                                        "www.example.com", &response));
    packet[33] = 0xC0u;
    packet[34] = 0x21u;
    assert(!editek_dns_parse_a_response(packet, 49u, 0x1234u,
                                        "www.example.com", &response));
    packet[33] = 0xC0u;
    packet[34] = 0x0Cu;
    packet[12] = 64u;
    assert(!editek_dns_parse_a_response(packet, 49u, 0x1234u,
                                        "www.example.com", &response));
    packet[12] = 3u;
    packet[30] = 2u;
    assert(!editek_dns_parse_a_response(packet, 49u, 0x1234u,
                                        "www.example.com", &response));
    packet[30] = 1u;
    packet[44] = 5u;
    assert(!editek_dns_parse_a_response(packet, 49u, 0x1234u,
                                        "www.example.com", &response));
}

static size_t build_dhcp_server_reply(uint8_t *packet, size_t capacity,
                                        uint32_t xid,
                                        const uint8_t client_mac[6],
                                        uint8_t message_type) {
    if (!packet || capacity < 300u) return 0u;
    for (size_t i = 0; i < capacity; ++i) packet[i] = 0u;
    packet[0] = 2u; packet[1] = 1u; packet[2] = 6u;
    packet[4] = (uint8_t)(xid >> 24);
    packet[5] = (uint8_t)(xid >> 16);
    packet[6] = (uint8_t)(xid >> 8);
    packet[7] = (uint8_t)xid;
    packet[16] = 192u; packet[17] = 0u; packet[18] = 2u; packet[19] = 44u;
    for (size_t i = 0; i < 6u; ++i) packet[28u+i] = client_mac[i];
    packet[236] = 99u; packet[237] = 130u;
    packet[238] = 83u; packet[239] = 99u;
    size_t p = 240u;
    packet[p++] = 53u; packet[p++] = 1u; packet[p++] = message_type;
    packet[p++] = 54u; packet[p++] = 4u;
    packet[p++] = 192u; packet[p++] = 0u; packet[p++] = 2u; packet[p++] = 1u;
    packet[p++] = 1u; packet[p++] = 4u;
    packet[p++] = 255u; packet[p++] = 255u; packet[p++] = 255u; packet[p++] = 0u;
    packet[p++] = 3u; packet[p++] = 4u;
    packet[p++] = 192u; packet[p++] = 0u; packet[p++] = 2u; packet[p++] = 1u;
    packet[p++] = 6u; packet[p++] = 8u;
    packet[p++] = 1u; packet[p++] = 1u; packet[p++] = 1u; packet[p++] = 1u;
    packet[p++] = 8u; packet[p++] = 8u; packet[p++] = 8u; packet[p++] = 8u;
    packet[p++] = 51u; packet[p++] = 4u;
    packet[p++] = 0u; packet[p++] = 0u; packet[p++] = 14u; packet[p++] = 16u;
    packet[p++] = 58u; packet[p++] = 4u;
    packet[p++] = 0u; packet[p++] = 0u; packet[p++] = 7u; packet[p++] = 8u;
    packet[p++] = 59u; packet[p++] = 4u;
    packet[p++] = 0u; packet[p++] = 0u; packet[p++] = 12u; packet[p++] = 78u;
    packet[p++] = 255u;
    return p;
}

static void test_dhcp_client_retries(void) {
    const uint8_t mac[6] = {0x02,0x10,0x20,0x30,0x40,0x51};
    editek_net_device_t device = {0};
    assert(editek_netdev_init(&device, "dhcpretry0", mac, 1500u, 0,
                              capture_netdev_transmit, 0));
    editek_net_route_table_t routes;
    editek_net_route_table_init(&routes);
    editek_arp_cache_t cache;
    editek_arp_cache_init(&cache);
    editek_net_config_t config = {0};
    uint8_t frame[512] = {0};
    editek_dhcp_client_t client;
    assert(editek_dhcp_client_init(&client, &device, &routes, &cache,
                                   &config, 0xAABBCCDDu, mac,
                                   frame, sizeof(frame)));
    assert(editek_dhcp_client_tick(&client, 1000u));
    assert(editek_dhcp_client_start(&client));
    assert(client.retry_deadline_ms == 5000u);
    assert(device.tx_packets == 1u);
    assert(editek_dhcp_client_tick(&client, 4999u));
    assert(device.tx_packets == 1u);
    assert(editek_dhcp_client_tick(&client, 5000u));
    assert(client.retry_count == 1u);
    assert(client.retry_deadline_ms == 13000u);
    assert(device.tx_packets == 2u);
    assert(editek_dhcp_client_tick(&client, 13000u));
    assert(client.retry_count == 2u);
    assert(client.retry_deadline_ms == 29000u);
    assert(device.tx_packets == 3u);
    assert(editek_dhcp_client_tick(&client, 29000u));
    assert(client.retry_count == 3u);
    assert(client.retry_deadline_ms == 61000u);
    assert(editek_dhcp_client_tick(&client, 61000u));
    assert(client.retry_count == 4u);
    assert(client.retry_deadline_ms == 93000u);
    assert(!editek_dhcp_client_tick(&client, 93000u));
    assert(client.state == EDI_DHCP_CLIENT_FAILED);
    assert(device.tx_packets == 5u);
}

static void test_dhcp_client_state_machine(void) {
    const uint8_t mac[6] = {0x02,0x10,0x20,0x30,0x40,0x50};
    editek_net_device_t device = {0};
    assert(editek_netdev_init(&device, "dhcpclient0", mac, 1500u, 0,
                              capture_netdev_transmit, 0));
    editek_net_route_table_t routes;
    editek_net_route_table_init(&routes);
    editek_arp_cache_t cache;
    editek_arp_cache_init(&cache);
    editek_net_config_t config = {0};
    uint8_t frame[512] = {0};
    editek_dhcp_client_t client;
    assert(editek_dhcp_client_init(&client, &device, &routes, &cache,
                                   &config, 0x12345678u, mac,
                                   frame, sizeof(frame)));
    assert(editek_dhcp_client_start(&client));
    assert(client.state == EDI_DHCP_CLIENT_SELECTING);
    assert(device.tx_packets == 1u);
    assert(captured_frame[0] == 0xFFu && captured_frame[6] == mac[0]);
    assert(captured_frame[12] == 0x08u && captured_frame[13] == 0u);

    uint8_t reply_bytes[300] = {0};
    size_t reply_size = build_dhcp_server_reply(reply_bytes,
                                                sizeof(reply_bytes),
                                                0x87654321u, mac, 2u);
    assert(reply_size);
    uint8_t udp_bytes[300] = {0};
    size_t udp_size = 0u;
    assert(editek_udp_build_ipv4(udp_bytes, sizeof(udp_bytes),
                                 0xC0000201u, 0xFFFFFFFFu,
                                 67u, 68u, reply_bytes, reply_size,
                                 &udp_size));
    editek_udp_datagram_t udp;
    assert(editek_udp_parse_ipv4(0xC0000201u, 0xFFFFFFFFu,
                                 udp_bytes, udp_size, &udp));
    editek_ipv4_packet_t ipv4 = {
        .source = 0xC0000201u,
        .destination = 0xFFFFFFFFu,
        .protocol = 17u
    };
    assert(!editek_dhcp_client_handle_datagram(&client, &ipv4, &udp));
    assert(client.state == EDI_DHCP_CLIENT_SELECTING);
    reply_size = build_dhcp_server_reply(reply_bytes, sizeof(reply_bytes),
                                         0x12345678u, mac, 2u);
    assert(editek_udp_build_ipv4(udp_bytes, sizeof(udp_bytes),
                                 0xC0000201u, 0xFFFFFFFFu,
                                 67u, 68u, reply_bytes, reply_size,
                                 &udp_size));
    assert(editek_udp_parse_ipv4(0xC0000201u, 0xFFFFFFFFu,
                                 udp_bytes, udp_size, &udp));
    assert(!editek_dhcp_client_udp_handler(0, &ipv4, &udp, &client));
    assert(editek_dhcp_client_udp_handler(&device, &ipv4, &udp, &client));
    assert(client.state == EDI_DHCP_CLIENT_REQUESTING);
    assert(device.tx_packets == 2u);
    assert(captured_frame[12] == 0x08u && captured_frame[13] == 0u);
    assert(captured_frame[14u + 20u + 8u + 242u] == 3u);

    reply_size = build_dhcp_server_reply(reply_bytes, sizeof(reply_bytes),
                                         0x12345678u, mac, 5u);
    assert(reply_size);
    /* T1 must precede T2, and both must precede lease expiry. */
    reply_bytes[279] = 0u; reply_bytes[280] = 0u;
    reply_bytes[281] = 12u; reply_bytes[282] = 128u; /* 3200 seconds */
    reply_bytes[285] = 0u; reply_bytes[286] = 0u;
    reply_bytes[287] = 11u; reply_bytes[288] = 184u; /* 3000 seconds */
    editek_dhcp_reply_t invalid_timers;
    assert(!editek_dhcp_parse_reply(reply_bytes, reply_size,
                                    0x12345678u, mac, &invalid_timers));
    reply_size = build_dhcp_server_reply(reply_bytes, sizeof(reply_bytes),
                                         0x12345678u, mac, 5u);
    reply_bytes[19] = 45u;
    assert(editek_udp_build_ipv4(udp_bytes, sizeof(udp_bytes),
                                 0xC0000201u, 0xFFFFFFFFu,
                                 67u, 68u, reply_bytes, reply_size,
                                 &udp_size));
    assert(editek_udp_parse_ipv4(0xC0000201u, 0xFFFFFFFFu,
                                 udp_bytes, udp_size, &udp));
    assert(!editek_dhcp_client_handle_datagram(&client, &ipv4, &udp));
    assert(client.state == EDI_DHCP_CLIENT_REQUESTING);
    reply_bytes[19] = 44u;

    /* An ACK without a lease duration, or with a zero lease, is not usable. */
    reply_bytes[271] = 255u;
    assert(editek_udp_build_ipv4(udp_bytes, sizeof(udp_bytes),
                                 0xC0000201u, 0xFFFFFFFFu,
                                 67u, 68u, reply_bytes, 272u, &udp_size));
    assert(editek_udp_parse_ipv4(0xC0000201u, 0xFFFFFFFFu,
                                 udp_bytes, udp_size, &udp));
    assert(!editek_dhcp_client_handle_datagram(&client, &ipv4, &udp));
    assert(client.state == EDI_DHCP_CLIENT_REQUESTING);

    reply_size = build_dhcp_server_reply(reply_bytes, sizeof(reply_bytes),
                                         0x12345678u, mac, 5u);
    reply_bytes[273] = reply_bytes[274] = 0u;
    reply_bytes[275] = reply_bytes[276] = 0u;
    assert(editek_udp_build_ipv4(udp_bytes, sizeof(udp_bytes),
                                 0xC0000201u, 0xFFFFFFFFu,
                                 67u, 68u, reply_bytes, reply_size,
                                 &udp_size));
    assert(editek_udp_parse_ipv4(0xC0000201u, 0xFFFFFFFFu,
                                 udp_bytes, udp_size, &udp));
    assert(!editek_dhcp_client_handle_datagram(&client, &ipv4, &udp));
    assert(client.state == EDI_DHCP_CLIENT_REQUESTING);

    /* A matching DHCPNAK ends the attempt; an unrelated server is ignored. */
    reply_size = build_dhcp_server_reply(reply_bytes, sizeof(reply_bytes),
                                         0x12345678u, mac, 6u);
    reply_bytes[16] = reply_bytes[17] = 0u;
    reply_bytes[18] = reply_bytes[19] = 0u;
    /* NAK needs only message type, server identifier, and END. */
    reply_bytes[248] = 2u;
    reply_bytes[249] = 255u;
    reply_size = 250u;
    assert(editek_udp_build_ipv4(udp_bytes, sizeof(udp_bytes),
                                 0xC0000201u, 0xFFFFFFFFu,
                                 67u, 68u, reply_bytes, reply_size,
                                 &udp_size));
    assert(editek_udp_parse_ipv4(0xC0000201u, 0xFFFFFFFFu,
                                 udp_bytes, udp_size, &udp));
    assert(!editek_dhcp_client_handle_datagram(&client, &ipv4, &udp));
    assert(client.state == EDI_DHCP_CLIENT_REQUESTING);
    reply_bytes[248] = 1u;
    assert(editek_udp_build_ipv4(udp_bytes, sizeof(udp_bytes),
                                 0xC0000201u, 0xFFFFFFFFu,
                                 67u, 68u, reply_bytes, reply_size,
                                 &udp_size));
    assert(editek_udp_parse_ipv4(0xC0000201u, 0xFFFFFFFFu,
                                 udp_bytes, udp_size, &udp));
    assert(editek_dhcp_client_handle_datagram(&client, &ipv4, &udp));
    assert(client.state == EDI_DHCP_CLIENT_FAILED);
    assert(client.lease_seconds == 0u);

    assert(editek_dhcp_client_start(&client));
    assert(client.state == EDI_DHCP_CLIENT_SELECTING);
    reply_size = build_dhcp_server_reply(reply_bytes, sizeof(reply_bytes),
                                         0x12345678u, mac, 2u);
    assert(editek_udp_build_ipv4(udp_bytes, sizeof(udp_bytes),
                                 0xC0000201u, 0xFFFFFFFFu,
                                 67u, 68u, reply_bytes, reply_size,
                                 &udp_size));
    assert(editek_udp_parse_ipv4(0xC0000201u, 0xFFFFFFFFu,
                                 udp_bytes, udp_size, &udp));
    assert(editek_dhcp_client_handle_datagram(&client, &ipv4, &udp));
    assert(client.state == EDI_DHCP_CLIENT_REQUESTING);

    reply_size = build_dhcp_server_reply(reply_bytes, sizeof(reply_bytes),
                                         0x12345678u, mac, 5u);
    assert(editek_udp_build_ipv4(udp_bytes, sizeof(udp_bytes),
                                 0xC0000201u, 0xFFFFFFFFu,
                                 67u, 68u, reply_bytes, reply_size,
                                 &udp_size));
    assert(editek_udp_parse_ipv4(0xC0000201u, 0xFFFFFFFFu,
                                 udp_bytes, udp_size, &udp));
    assert(editek_dhcp_client_handle_datagram(&client, &ipv4, &udp));
    assert(client.state == EDI_DHCP_CLIENT_BOUND);
    assert(client.lease_seconds == 3600u);
    assert(client.renewal_seconds == 1800u);
    assert(client.rebinding_seconds == 3150u);
    assert(client.renewal_deadline_ms == 1800000u);
    assert(client.rebinding_deadline_ms == 3150000u);
    assert(client.lease_deadline_ms == 3600000u);
    assert(client.lease_phase == EDI_DHCP_LEASE_PHASE_ACTIVE);
    assert(config.dhcp_enabled == 1u);
    assert(config.address == 0xC000022Cu);
    assert(config.netmask == 0xFFFFFF00u);
    assert(config.gateway == 0xC0000201u);
    assert(config.dns_primary == 0x01010101u);
    assert(config.dns_secondary == 0x08080808u);
    assert(config.dhcp_enabled && editek_net_config_valid(&config));
    assert(!editek_dhcp_client_start(&client));
    assert(editek_dhcp_client_tick(&client, 1799999u));
    assert(client.lease_phase == EDI_DHCP_LEASE_PHASE_ACTIVE);
    assert(editek_dhcp_client_tick(&client, 1800000u));
    assert(client.lease_phase == EDI_DHCP_LEASE_PHASE_RENEWAL_DUE);
    assert(editek_dhcp_client_tick(&client, 3150000u));
    assert(client.lease_phase == EDI_DHCP_LEASE_PHASE_REBINDING_DUE);
    assert(!editek_dhcp_client_tick(&client, 3600000u));
    assert(client.state == EDI_DHCP_CLIENT_FAILED);
    assert(client.lease_phase == EDI_DHCP_LEASE_PHASE_EXPIRED);
    assert(!config.dhcp_enabled && config.address == 0u);
}

static void test_dhcp_lease_timer_defaults(void) {
    const uint8_t mac[6] = {0x02,0x10,0x20,0x30,0x40,0x52};
    editek_net_device_t device = {0};
    assert(editek_netdev_init(&device, "dhcplease0", mac, 1500u, 0,
                              capture_netdev_transmit, 0));
    editek_net_route_table_t routes;
    editek_net_route_table_init(&routes);
    editek_arp_cache_t cache;
    editek_arp_cache_init(&cache);
    editek_net_config_t config = {0};
    uint8_t frame[512] = {0};
    editek_dhcp_client_t client;
    assert(editek_dhcp_client_init(&client, &device, &routes, &cache,
                                   &config, 0x10203040u, mac,
                                   frame, sizeof(frame)));
    assert(editek_dhcp_client_start(&client));
    assert(editek_dhcp_client_tick(&client, 500u));

    uint8_t reply_bytes[300] = {0};
    size_t reply_size = build_dhcp_server_reply(reply_bytes,
                                                sizeof(reply_bytes),
                                                0x10203040u, mac, 2u);
    assert(reply_size);
    reply_bytes[277] = 255u; /* Omit optional T1/T2 from the OFFER. */
    reply_size = 278u;
    uint8_t udp_bytes[300] = {0};
    size_t udp_size = 0u;
    assert(editek_udp_build_ipv4(udp_bytes, sizeof(udp_bytes),
                                 0xC0000201u, 0xFFFFFFFFu, 67u, 68u,
                                 reply_bytes, reply_size, &udp_size));
    editek_udp_datagram_t udp;
    assert(editek_udp_parse_ipv4(0xC0000201u, 0xFFFFFFFFu,
                                 udp_bytes, udp_size, &udp));
    editek_ipv4_packet_t ipv4 = {
        .source = 0xC0000201u,
        .destination = 0xFFFFFFFFu,
        .protocol = 17u
    };
    assert(editek_dhcp_client_handle_datagram(&client, &ipv4, &udp));
    assert(client.state == EDI_DHCP_CLIENT_REQUESTING);

    reply_size = build_dhcp_server_reply(reply_bytes, sizeof(reply_bytes),
                                         0x10203040u, mac, 5u);
    assert(reply_size);
    reply_bytes[277] = 255u; /* Omit optional T1/T2 from the ACK. */
    reply_size = 278u;
    assert(editek_udp_build_ipv4(udp_bytes, sizeof(udp_bytes),
                                 0xC0000201u, 0xFFFFFFFFu, 67u, 68u,
                                 reply_bytes, reply_size, &udp_size));
    assert(editek_udp_parse_ipv4(0xC0000201u, 0xFFFFFFFFu,
                                 udp_bytes, udp_size, &udp));
    assert(editek_dhcp_client_handle_datagram(&client, &ipv4, &udp));
    assert(client.state == EDI_DHCP_CLIENT_BOUND);
    assert(client.renewal_seconds == 1800u);
    assert(client.rebinding_seconds == 3150u);
    assert(client.renewal_deadline_ms == 1800500u);
    assert(client.rebinding_deadline_ms == 3150500u);
    assert(client.lease_deadline_ms == 3600500u);
}

static void test_dhcp_build(void) {
    uint8_t packet[280] = {0};
    const uint8_t mac[6] = {0x02,0x10,0x20,0x30,0x40,0x50};
    size_t size = 0u;
    assert(editek_dhcp_build_discover(packet, sizeof(packet), 0x12345678u,
                                      mac, &size));
    assert(size == 249u);
    assert(packet[0] == 1u && packet[1] == 1u && packet[2] == 6u);
    assert(packet[4] == 0x12u && packet[7] == 0x78u);
    assert(packet[10] == 0x80u && packet[11] == 0u);
    assert(packet[236] == 99u && packet[239] == 99u);
    assert(packet[240] == 53u && packet[242] == 1u);
    assert(packet[243] == 55u && packet[244] == 3u);
    assert(packet[248] == 255u);

    assert(editek_dhcp_build_request(packet, sizeof(packet), 0x12345678u,
                                     mac, 0xC000020Au, 0xC0000201u, &size));
    assert(size == 261u);
    assert(packet[242] == 3u);
    assert(packet[243] == 50u && packet[244] == 4u);
    assert(packet[249] == 54u && packet[250] == 4u);
    assert(packet[255] == 55u && packet[256] == 3u);
    assert(packet[257] == 1u && packet[258] == 3u && packet[259] == 6u);
    assert(packet[260] == 255u);

    size_t unchanged = size;
    assert(!editek_dhcp_build_discover(packet, 248u, 1u, mac, &size));
    assert(size == unchanged);
    assert(!editek_dhcp_build_request(packet, sizeof(packet), 1u, mac,
                                      0u, 0xC0000201u, &size));
    const uint8_t bad_mac[6] = {1,0,0,0,0,1};
    assert(!editek_dhcp_build_discover(packet, sizeof(packet), 1u,
                                       bad_mac, &size));
}

static void test_dhcp(void) {
    const uint8_t client_mac[6] = {0x02,0x10,0x20,0x30,0x40,0x50};
    uint8_t packet[280] = {0};
    packet[0] = 2u;
    packet[1] = 1u;
    packet[2] = 6u;
    packet[4] = 0x12u; packet[5] = 0x34u;
    packet[6] = 0x56u; packet[7] = 0x78u;
    packet[16] = 192u; packet[17] = 0u; packet[18] = 2u; packet[19] = 10u;
    for (size_t i = 0; i < 6u; ++i) packet[28u+i] = client_mac[i];
    packet[236] = 99u; packet[237] = 130u; packet[238] = 83u; packet[239] = 99u;
    size_t p = 240u;
    packet[p++] = 53u; packet[p++] = 1u; packet[p++] = 2u;
    packet[p++] = 54u; packet[p++] = 4u;
    packet[p++] = 192u; packet[p++] = 0u; packet[p++] = 2u; packet[p++] = 1u;
    packet[p++] = 1u; packet[p++] = 4u;
    packet[p++] = 255u; packet[p++] = 255u; packet[p++] = 255u; packet[p++] = 0u;
    packet[p++] = 3u; packet[p++] = 4u;
    packet[p++] = 192u; packet[p++] = 0u; packet[p++] = 2u; packet[p++] = 1u;
    packet[p++] = 6u; packet[p++] = 8u;
    packet[p++] = 1u; packet[p++] = 1u; packet[p++] = 1u; packet[p++] = 1u;
    packet[p++] = 8u; packet[p++] = 8u; packet[p++] = 8u; packet[p++] = 8u;
    packet[p++] = 51u; packet[p++] = 4u;
    packet[p++] = 0u; packet[p++] = 0u; packet[p++] = 14u; packet[p++] = 16u;
    packet[p++] = 255u;

    editek_dhcp_reply_t reply;
    assert(editek_dhcp_parse_reply(packet, p, 0x12345678u,
                                   client_mac, &reply));
    assert(reply.message_type == 2u);
    assert(reply.offered_address == 0xC000020Au);
    assert(reply.server_identifier == 0xC0000201u);
    assert(reply.subnet_mask == 0xFFFFFF00u);
    assert(reply.router == 0xC0000201u);
    assert(reply.dns_primary == 0x01010101u);
    assert(reply.dns_secondary == 0x08080808u);
    assert(reply.lease_seconds == 3600u);
    assert(reply.has_subnet_mask && reply.has_router &&
           reply.has_dns && reply.has_lease);

    packet[242] = 5u;
    assert(editek_dhcp_parse_reply(packet, p, 0x12345678u,
                                   client_mac, &reply));
    packet[242] = 2u;
    packet[251] = 255u; packet[252] = 0u;
    packet[253] = 255u; packet[254] = 0u;
    assert(!editek_dhcp_parse_reply(packet, p, 0x12345678u,
                                    client_mac, &reply));
    packet[251] = 255u; packet[252] = 255u;
    packet[253] = 255u; packet[254] = 0u;
    packet[251] = 0u; packet[252] = 0u;
    packet[253] = 0u; packet[254] = 0u;
    assert(!editek_dhcp_parse_reply(packet, p, 0x12345678u,
                                    client_mac, &reply));
    packet[251] = 255u; packet[252] = 255u;
    packet[253] = 255u; packet[254] = 0u;
    packet[257] = 224u;
    assert(!editek_dhcp_parse_reply(packet, p, 0x12345678u,
                                    client_mac, &reply));
    packet[257] = 192u;
    packet[258] = 0u; packet[259] = 3u; packet[260] = 1u;
    assert(!editek_dhcp_parse_reply(packet, p, 0x12345678u,
                                    client_mac, &reply));
    packet[258] = 0u; packet[259] = 2u; packet[260] = 1u;
    packet[263] = 224u;
    assert(!editek_dhcp_parse_reply(packet, p, 0x12345678u,
                                    client_mac, &reply));
    packet[263] = 1u;
    packet[19] = 0u;
    assert(!editek_dhcp_parse_reply(packet, p, 0x12345678u,
                                    client_mac, &reply));
    packet[19] = 10u;
    packet[19] = 255u;
    assert(!editek_dhcp_parse_reply(packet, p, 0x12345678u,
                                    client_mac, &reply));
    packet[19] = 10u;
    packet[250] = 255u;
    assert(!editek_dhcp_parse_reply(packet, p, 0x12345678u,
                                    client_mac, &reply));
    packet[250] = 4u;

    assert(!editek_dhcp_parse_reply(packet, p, 0x12345679u,
                                    client_mac, &reply));
    const uint8_t other_mac[6] = {0x02,0,0,0,0,1};
    assert(!editek_dhcp_parse_reply(packet, p, 0x12345678u,
                                    other_mac, &reply));
    assert(!editek_dhcp_parse_reply(packet, 239u, 0x12345678u,
                                    client_mac, &reply));

    uint8_t saved = packet[239];
    packet[239] = 0u;
    assert(!editek_dhcp_parse_reply(packet, p, 0x12345678u,
                                    client_mac, &reply));
    packet[239] = saved;
    uint8_t xid[4] = {packet[4], packet[5], packet[6], packet[7]};
    packet[4] = packet[5] = packet[6] = packet[7] = 0u;
    assert(editek_dhcp_parse_reply(packet, p, 0u, client_mac, &reply));
    packet[4] = xid[0]; packet[5] = xid[1];
    packet[6] = xid[2]; packet[7] = xid[3];
    packet[p-1u] = 0u;
    assert(!editek_dhcp_parse_reply(packet, p, 0x12345678u,
                                    client_mac, &reply));
}

static void test_icmp_echo_endpoint(void) {
    const uint8_t local_mac[6] = {0x02,0xA0,0xB0,0xC0,0xD0,0x01};
    const uint8_t remote_mac[6] = {0x02,0x10,0x20,0x30,0x40,0x50};
    editek_net_device_t device;
    assert(editek_netdev_init(&device, "icmp-echo", local_mac, 1500u,
                              (void *)(uintptr_t)0x1234u,
                              capture_netdev_transmit, 0));
    editek_arp_cache_t cache;
    editek_arp_cache_init(&cache);
    uint8_t arp_buffer[EDI_NET_ARP_REPLY_FRAME_SIZE];
    editek_net_arp_endpoint_t arp_endpoint;
    assert(editek_net_arp_endpoint_init(&arp_endpoint, &device, &cache,
                                        0xC0000201u, local_mac,
                                        arp_buffer, sizeof(arp_buffer)));
    editek_net_route_table_t routes;
    editek_net_route_table_init(&routes);
    assert(editek_net_route_add(&routes, 0xC0000200u, 24u, 0u, 10u,
                                &device));
    uint8_t ip_buffer[1500], frame_buffer[1600];
    editek_net_icmp_echo_t echo;
    assert(editek_net_icmp_echo_init(&echo, &arp_endpoint, &routes,
                                     0xC0000201u, ip_buffer, sizeof(ip_buffer),
                                     frame_buffer, sizeof(frame_buffer)));
    editek_net_stack_t stack;
    editek_net_stack_init(&stack, editek_net_arp_endpoint_handle, 0,
                          &arp_endpoint);
    editek_net_stack_set_transport_handlers(&stack,
        editek_net_icmp_echo_handle, 0, 0);
    editek_net_stack_set_transport_context(&stack, &echo);

    const uint8_t payload[] = {0x45u,0x44u,0x49u,0x54u,0x45u,0x4Bu};
    uint8_t icmp_request[64];
    size_t icmp_size = 0u;
    assert(editek_icmpv4_build_echo(icmp_request, sizeof(icmp_request),
                                    8u, 0x1234u, 7u, payload,
                                    sizeof(payload), &icmp_size));
    uint8_t ipv4_request[128];
    size_t ipv4_size = 0u;
    assert(editek_ipv4_build_packet(ipv4_request, sizeof(ipv4_request),
                                    0xC000020Au, 0xC0000201u, 1u, 64u,
                                    9u, 0x4000u, icmp_request, icmp_size,
                                    &ipv4_size));
    uint8_t request_frame[EDI_ETHERNET_MIN_FRAME_SIZE] = {0};
    for (size_t i = 0; i < 6u; ++i) {
        request_frame[i] = local_mac[i];
        request_frame[6u + i] = remote_mac[i];
    }
    request_frame[12] = 0x08u; request_frame[13] = 0x00u;
    for (size_t i = 0; i < ipv4_size; ++i)
        request_frame[EDI_ETHERNET_HEADER_SIZE + i] = ipv4_request[i];
    assert(editek_net_stack_receive(&stack, &device, request_frame,
                                    sizeof(request_frame)));
    assert(stack.rx_icmp == 1u && echo.pending && echo.pending_replies == 1u);
    assert(device.tx_packets == 1u && arp_endpoint.tx_requests == 1u);

    uint8_t arp_reply[EDI_NET_ARP_REPLY_FRAME_SIZE] = {0};
    for (size_t i = 0; i < 6u; ++i) {
        arp_reply[i] = local_mac[i];
        arp_reply[6u + i] = remote_mac[i];
    }
    arp_reply[12] = 0x08u; arp_reply[13] = 0x06u;
    assert(editek_arp_build_packet(arp_reply + EDI_ETHERNET_HEADER_SIZE,
                                   sizeof(arp_reply) - EDI_ETHERNET_HEADER_SIZE,
                                   2u, remote_mac, 0xC000020Au,
                                   local_mac, 0xC0000201u));
    assert(editek_net_stack_receive(&stack, &device, arp_reply,
                                    sizeof(arp_reply)));
    assert(editek_net_icmp_echo_retry(&echo));
    assert(!echo.pending && echo.echo_replies == 1u);
    assert(device.tx_packets == 2u);
    editek_ethernet_frame_t ethernet;
    assert(editek_ethernet_parse(captured_frame, captured_frame_size,
                                 &ethernet));
    assert(ethernet.ethertype == EDI_ETHERTYPE_IPV4);
    editek_ipv4_packet_t response_ip;
    assert(editek_ipv4_parse(ethernet.payload, ethernet.payload_size,
                             &response_ip));
    assert(response_ip.source == 0xC0000201u &&
           response_ip.destination == 0xC000020Au &&
           response_ip.protocol == 1u);
    editek_icmpv4_message_t response_icmp;
    assert(editek_icmpv4_parse(response_ip.payload, response_ip.payload_size,
                               &response_icmp));
    assert(response_icmp.type == 0u && response_icmp.code == 0u);
    assert(response_icmp.identifier == 0x1234u &&
           response_icmp.sequence == 7u);
    assert(response_icmp.payload_size == sizeof(payload));
    assert(memcmp(response_icmp.payload, payload, sizeof(payload)) == 0);

    /* Once the peer is cached, a subsequent echo reply is sent immediately. */
    assert(editek_icmpv4_build_echo(icmp_request, sizeof(icmp_request),
                                    8u, 0x1234u, 8u, payload,
                                    sizeof(payload), &icmp_size));
    assert(editek_ipv4_build_packet(ipv4_request, sizeof(ipv4_request),
                                    0xC000020Au, 0xC0000201u, 1u, 64u,
                                    10u, 0x4000u, icmp_request, icmp_size,
                                    &ipv4_size));
    for (size_t i = 0; i < ipv4_size; ++i)
        request_frame[EDI_ETHERNET_HEADER_SIZE + i] = ipv4_request[i];
    assert(editek_net_stack_receive(&stack, &device, request_frame,
                                    sizeof(request_frame)));
    assert(stack.rx_icmp == 2u && !echo.pending);
    assert(echo.echo_requests == 2u && echo.echo_replies == 2u);
    assert(device.tx_packets == 3u);
    assert(editek_ethernet_parse(captured_frame, captured_frame_size,
                                 &ethernet));
    assert(editek_ipv4_parse(ethernet.payload, ethernet.payload_size,
                             &response_ip));
    assert(editek_icmpv4_parse(response_ip.payload, response_ip.payload_size,
                               &response_icmp));
    assert(response_icmp.type == 0u && response_icmp.sequence == 8u);
}
static void test_arp_endpoint(void) {
    const uint8_t local_mac[6] = {0x02,0xAA,0xBB,0xCC,0xDD,0x01};
    const uint8_t remote_mac[6] = {0x02,0x11,0x22,0x33,0x44,0x55};
    const uint8_t zero_mac[6] = {0,0,0,0,0,0};
    editek_net_device_t device;
    assert(editek_netdev_init(&device, "arp-test", local_mac, 1500u,
                              (void *)(uintptr_t)0x1234u,
                              capture_netdev_transmit, 0));
    editek_arp_cache_t cache;
    editek_arp_cache_init(&cache);
    uint8_t reply_buffer[EDI_NET_ARP_REPLY_FRAME_SIZE];
    editek_net_arp_endpoint_t endpoint;
    assert(editek_net_arp_endpoint_init(&endpoint, &device, &cache,
                                        0xC0000201u, local_mac,
                                        reply_buffer, sizeof(reply_buffer)));
    editek_net_stack_t stack;
    editek_net_stack_init(&stack, editek_net_arp_endpoint_handle, 0,
                          &endpoint);

    uint8_t resolved_mac[6] = {0};
    int request_sent = 0;
    assert(editek_net_arp_endpoint_resolve(&endpoint, 0xC000020Au,
                                           resolved_mac, &request_sent));
    assert(request_sent == 1 && endpoint.tx_requests == 1u);
    assert(device.tx_packets == 1u);
    assert(editek_net_arp_endpoint_resolve(&endpoint, 0xC0000201u,
                                           resolved_mac, &request_sent));
    assert(request_sent == 0);
    for (size_t i = 0; i < 6u; ++i) assert(resolved_mac[i] == local_mac[i]);
    assert(!editek_net_arp_endpoint_resolve(&endpoint, 0u,
                                            resolved_mac, &request_sent));
    editek_arp_packet_t request;
    assert(editek_arp_parse(captured_frame + EDI_ETHERNET_HEADER_SIZE,
                            captured_frame_size - EDI_ETHERNET_HEADER_SIZE,
                            &request));
    assert(request.operation == 1u &&
           request.target_ipv4 == 0xC000020Au);

    uint8_t frame[EDI_NET_ARP_REPLY_FRAME_SIZE] = {0};
    for (size_t i = 0; i < 6u; ++i) {
        frame[i] = 0xFFu;
        frame[6u + i] = remote_mac[i];
    }
    frame[12] = 0x08u;
    frame[13] = 0x06u;
    assert(editek_arp_build_packet(frame + EDI_ETHERNET_HEADER_SIZE,
                                   sizeof(frame) - EDI_ETHERNET_HEADER_SIZE,
                                   1u, remote_mac, 0xC000020Au,
                                   zero_mac, 0xC0000201u));
    /* A reply from the target resolves the pending neighbor lookup. */
    uint8_t reply_frame[EDI_NET_ARP_REPLY_FRAME_SIZE] = {0};
    for (size_t i = 0; i < 6u; ++i) {
        reply_frame[i] = local_mac[i];
        reply_frame[6u + i] = remote_mac[i];
    }
    reply_frame[12] = 0x08u; reply_frame[13] = 0x06u;
    assert(editek_arp_build_packet(reply_frame + EDI_ETHERNET_HEADER_SIZE,
                                   sizeof(reply_frame) - EDI_ETHERNET_HEADER_SIZE,
                                   2u, remote_mac, 0xC000020Au,
                                   local_mac, 0xC0000201u));
    assert(editek_net_stack_receive(&stack, &device, reply_frame,
                                    sizeof(reply_frame)));
    assert(endpoint.rx_replies == 1u && device.tx_packets == 1u);
    assert(editek_net_arp_endpoint_resolve(&endpoint, 0xC000020Au,
                                           resolved_mac, &request_sent));
    assert(request_sent == 0);
    for (size_t i = 0; i < 6u; ++i) assert(resolved_mac[i] == remote_mac[i]);

    editek_net_route_table_t routes;
    editek_net_route_table_init(&routes);
    assert(editek_net_route_add(&routes, 0xC0000200u, 24u, 0u, 10u,
                                &device));
    uint8_t ip_packet[32] = {0};
    const uint8_t ip_payload[3] = {0x11u,0x22u,0x33u};
    size_t ip_size = 0u, ipv4_frame_size = 0u;
    assert(editek_ipv4_build_packet(ip_packet, sizeof(ip_packet),
                                    0xC0000201u, 0xC000020Au, 17u, 64u,
                                    1u, 0x4000u, ip_payload,
                                    sizeof(ip_payload), &ip_size));
    uint8_t ipv4_frame[1600] = {0};
    int arp_pending = 0;
    assert(editek_net_arp_endpoint_send_ipv4(
        &endpoint, &routes, 0xC000020Au, ip_packet, ip_size,
        ipv4_frame, sizeof(ipv4_frame), &ipv4_frame_size, &arp_pending));
    assert(!arp_pending && ipv4_frame_size == EDI_ETHERNET_MIN_FRAME_SIZE);
    assert(device.tx_packets == 2u);
    assert(ipv4_frame[12] == 0x08u && ipv4_frame[13] == 0u);

    assert(editek_net_stack_receive(&stack, &device, frame, sizeof(frame)));
    assert(stack.rx_arp == 2u && stack.rx_dropped == 0u);
    uint8_t found[6] = {0};
    assert(editek_arp_cache_lookup(&cache, 0xC000020Au, found));
    assert(endpoint.tx_replies == 1u && device.tx_packets == 3u);
    assert(captured_frame_size == EDI_NET_ARP_REPLY_FRAME_SIZE);
    assert(captured_frame[12] == 0x08u && captured_frame[13] == 0x06u);
    for (size_t i = 0; i < 6u; ++i) {
        assert(captured_frame[i] == remote_mac[i]);
        assert(captured_frame[6u + i] == local_mac[i]);
        assert(found[i] == remote_mac[i]);
    }
    editek_arp_packet_t reply;
    assert(editek_arp_parse(captured_frame + EDI_ETHERNET_HEADER_SIZE,
                            captured_frame_size - EDI_ETHERNET_HEADER_SIZE,
                            &reply));
    assert(reply.operation == 2u);
    assert(reply.sender_ipv4 == 0xC0000201u);
    assert(reply.target_ipv4 == 0xC000020Au);
    assert(editek_net_arp_endpoint_tick(&endpoint, 1000u, 100u) == 1u);
    assert(!editek_arp_cache_lookup(&cache, 0xC000020Au, found));

    /* On a cache miss the send helper starts ARP and reports a pending send. */
    assert(editek_net_arp_endpoint_send_ipv4(
        &endpoint, &routes, 0xC000020Au, ip_packet, ip_size,
        ipv4_frame, sizeof(ipv4_frame), &ipv4_frame_size, &arp_pending));
    assert(arp_pending && ipv4_frame_size == 0u);
    assert(device.tx_packets == 4u);
    assert(editek_net_stack_receive(&stack, &device, reply_frame,
                                    sizeof(reply_frame)));
    assert(editek_net_arp_endpoint_send_ipv4(
        &endpoint, &routes, 0xC000020Au, ip_packet, ip_size,
        ipv4_frame, sizeof(ipv4_frame), &ipv4_frame_size, &arp_pending));
    assert(!arp_pending && ipv4_frame_size == EDI_ETHERNET_MIN_FRAME_SIZE);
    assert(device.tx_packets == 5u);

    /* Requests for other addresses are learned but do not trigger a reply. */
    assert(editek_arp_build_packet(frame + EDI_ETHERNET_HEADER_SIZE,
                                   sizeof(frame) - EDI_ETHERNET_HEADER_SIZE,
                                   1u, remote_mac, 0xC000020Au,
                                   zero_mac, 0xC0000263u));
    assert(editek_net_stack_receive(&stack, &device, frame, sizeof(frame)));
    assert(endpoint.rx_requests == 2u && endpoint.rx_replies == 2u &&
           endpoint.tx_replies == 1u && endpoint.tx_requests == 2u);
    assert(device.tx_packets == 5u);

    /* A default route resolves the gateway, not the remote destination. */
    const uint8_t gateway_mac[6] = {0x02,0x66,0x77,0x88,0x99,0xAA};
    const uint32_t gateway_ip = 0xC00002FEu;
    editek_net_route_table_init(&routes);
    assert(editek_net_route_add(&routes, 0u, 0u, gateway_ip, 1u, &device));
    uint8_t external_packet[32] = {0};
    size_t external_size = 0u;
    assert(editek_ipv4_build_packet(external_packet, sizeof(external_packet),
                                    0xC0000201u, 0xC6336407u, 17u, 64u,
                                    2u, 0x4000u, ip_payload,
                                    sizeof(ip_payload), &external_size));
    assert(editek_net_arp_endpoint_send_ipv4(
        &endpoint, &routes, 0xC6336407u, external_packet, external_size,
        ipv4_frame, sizeof(ipv4_frame), &ipv4_frame_size, &arp_pending));
    assert(arp_pending && device.tx_packets == 6u);
    editek_arp_packet_t gateway_request;
    assert(editek_arp_parse(captured_frame + EDI_ETHERNET_HEADER_SIZE,
                            captured_frame_size - EDI_ETHERNET_HEADER_SIZE,
                            &gateway_request));
    assert(gateway_request.operation == 1u &&
           gateway_request.target_ipv4 == gateway_ip);

    uint8_t gateway_reply_frame[EDI_NET_ARP_REPLY_FRAME_SIZE] = {0};
    for (size_t i = 0; i < 6u; ++i) {
        gateway_reply_frame[i] = local_mac[i];
        gateway_reply_frame[6u + i] = gateway_mac[i];
    }
    gateway_reply_frame[12] = 0x08u; gateway_reply_frame[13] = 0x06u;
    assert(editek_arp_build_packet(
        gateway_reply_frame + EDI_ETHERNET_HEADER_SIZE,
        sizeof(gateway_reply_frame) - EDI_ETHERNET_HEADER_SIZE,
        2u, gateway_mac, gateway_ip, local_mac, 0xC0000201u));
    assert(editek_net_stack_receive(&stack, &device, gateway_reply_frame,
                                    sizeof(gateway_reply_frame)));
    assert(editek_net_arp_endpoint_send_ipv4(
        &endpoint, &routes, 0xC6336407u, external_packet, external_size,
        ipv4_frame, sizeof(ipv4_frame), &ipv4_frame_size, &arp_pending));
    assert(!arp_pending && device.tx_packets == 7u);
    assert(captured_frame_size == EDI_ETHERNET_MIN_FRAME_SIZE);
    for (size_t i = 0; i < 6u; ++i)
        assert(captured_frame[i] == gateway_mac[i]);

    editek_net_device_t other = {0};
    assert(!editek_net_arp_endpoint_handle(&other, &reply, &endpoint));
    assert(endpoint.rx_dropped == 1u);
}
static int capture_netdev_transmit(editek_net_device_t *device,
                                   const void *frame, size_t frame_size) {
    (void)device;
    if (frame_size > sizeof(captured_frame)) return 0;
    const uint8_t *bytes = (const uint8_t *)frame;
    for (size_t i = 0; i < frame_size; ++i) captured_frame[i] = bytes[i];
    captured_frame_size = frame_size;
    return 1;
}

static size_t received_arp_count;
static size_t received_ipv4_count;

static int capture_arp_packet(editek_net_device_t *device,
                              const editek_arp_packet_t *packet,
                              void *context) {
    (void)device;
    assert(context == (void *)(uintptr_t)0x55u);
    assert(packet->operation == 1u);
    ++received_arp_count;
    return 1;
}

static int capture_ipv4_packet(editek_net_device_t *device,
                               const editek_ipv4_packet_t *packet,
                               void *context) {
    (void)device;
    assert(context == (void *)(uintptr_t)0x55u);
    assert(packet->protocol == 17u);
    ++received_ipv4_count;
    return 1;
}

static editek_net_stack_t loopback_stack;
static size_t loopback_received_ipv4;

static int loopback_ipv4_handler(editek_net_device_t *device,
                                 const editek_ipv4_packet_t *packet,
                                 void *context) {
    (void)device;
    (void)context;
    assert(packet->destination == 0xC0000201u);
    ++loopback_received_ipv4;
    return 1;
}

static void loopback_receive(editek_net_device_t *device,
                             const void *frame, size_t frame_size) {
    assert(editek_net_stack_receive(&loopback_stack, device,
                                    frame, frame_size));
}

static size_t transport_icmp_count;
static size_t transport_tcp_count;
static size_t transport_udp_count;

static int receive_icmp(editek_net_device_t *device,
                        const editek_ipv4_packet_t *ipv4,
                        const editek_icmpv4_message_t *icmp, void *context) {
    (void)device; (void)context;
    assert(ipv4->protocol == 1u && icmp->type == 8u);
    ++transport_icmp_count;
    return 1;
}
static int receive_tcp(editek_net_device_t *device,
                       const editek_ipv4_packet_t *ipv4,
                       const editek_tcp_segment_t *tcp, void *context) {
    (void)device; (void)context;
    assert(ipv4->protocol == 6u && tcp->destination_port == 443u);
    ++transport_tcp_count;
    return 1;
}
static int receive_udp(editek_net_device_t *device,
                       const editek_ipv4_packet_t *ipv4,
                       const editek_udp_datagram_t *udp, void *context) {
    (void)device; (void)context;
    assert(ipv4->protocol == 17u && udp->destination_port == 53u);
    ++transport_udp_count;
    return 1;
}

static size_t udp_socket_received;
static uint8_t udp_socket_payload[8];
static size_t udp_socket_payload_size;

static int udp_socket_receive(uint32_t source_address, uint16_t source_port,
                              const uint8_t *payload, size_t payload_size,
                              void *context) {
    assert(source_address == 0xC0000201u);
    assert(source_port == 1234u);
    assert(context == (void *)(uintptr_t)0x77u);
    assert(payload_size <= sizeof(udp_socket_payload));
    for (size_t i = 0; i < payload_size; ++i)
        udp_socket_payload[i] = payload[i];
    udp_socket_payload_size = payload_size;
    ++udp_socket_received;
    return 1;
}

static void test_udp_sockets(void) {
    editek_udp_socket_table_t table;
    editek_udp_socket_table_init(&table);
    assert(table.count == 0u);
    assert(editek_udp_socket_bind(&table, 53u, udp_socket_receive,
                                  (void *)(uintptr_t)0x77u));
    assert(table.count == 1u);
    assert(!editek_udp_socket_bind(&table, 53u, udp_socket_receive, 0));
    assert(!editek_udp_socket_bind(&table, 0u, udp_socket_receive, 0));
    assert(!editek_udp_socket_bind(&table, 54u, 0, 0));

    const uint8_t payload[] = {0xAA,0xBB,0xCC};
    uint8_t bytes[16] = {0};
    size_t length = 0u;
    assert(editek_udp_build_ipv4(bytes, sizeof(bytes), 0xC0000201u,
                                 0xC000020Au, 1234u, 53u,
                                 payload, sizeof(payload), &length));
    editek_udp_datagram_t udp;
    assert(editek_udp_parse_ipv4(0xC0000201u, 0xC000020Au,
                                 bytes, length, &udp));
    editek_ipv4_packet_t ipv4 = {
        .source = 0xC0000201u,
        .destination = 0xC000020Au,
        .protocol = 17u
    };
    udp_socket_received = 0u;
    assert(editek_udp_socket_dispatch(&table, &ipv4, &udp));
    assert(udp_socket_received == 1u);
    assert(udp_socket_payload_size == sizeof(payload));
    assert(memcmp(udp_socket_payload, payload, sizeof(payload)) == 0);
    udp.destination_port = 54u;
    assert(!editek_udp_socket_dispatch(&table, &ipv4, &udp));
    udp.destination_port = 53u;
    const uint8_t *saved_payload = udp.payload;
    udp.payload = 0;
    assert(!editek_udp_socket_dispatch(&table, &ipv4, &udp));
    udp.payload = saved_payload;
    ipv4.protocol = 6u;
    assert(!editek_udp_socket_dispatch(&table, &ipv4, &udp));
    ipv4.protocol = 17u;
    assert(editek_udp_socket_unbind(&table, 53u));
    assert(table.count == 0u);
    assert(!editek_udp_socket_dispatch(&table, &ipv4, &udp));

    assert(editek_udp_socket_bind(&table, 53u, udp_socket_receive, 0));
    table.sockets[0].receive = 0;
    assert(!editek_udp_socket_dispatch(&table, &ipv4, &udp));
    assert(editek_udp_socket_unbind(&table, 53u));

    for (uint16_t port = 1000u; port < 1000u + EDI_UDP_SOCKET_MAX; ++port)
        assert(editek_udp_socket_bind(&table, port, udp_socket_receive, 0));
    assert(table.count == EDI_UDP_SOCKET_MAX);
    assert(!editek_udp_socket_bind(&table, 2000u, udp_socket_receive, 0));
}

static editek_net_stack_t dns_loopback_stack;
static editek_udp_socket_table_t dns_loopback_sockets;
static size_t dns_loopback_delivered;

static int dns_loopback_socket_receive(uint32_t source_address,
                                       uint16_t source_port,
                                       const uint8_t *payload,
                                       size_t payload_size, void *context) {
    (void)context;
    assert(source_address == 0xC000020Au);
    assert(source_port == 40000u);
    assert(payload_size >= 17u);
    assert(payload[0] == 0xBEu && payload[1] == 0xEFu);
    assert(payload[2] == 0x01u && payload[3] == 0x00u);
    ++dns_loopback_delivered;
    return 1;
}

static int dns_loopback_udp_handler(editek_net_device_t *device,
                                    const editek_ipv4_packet_t *ipv4,
                                    const editek_udp_datagram_t *udp,
                                    void *context) {
    (void)device; (void)context;
    return editek_udp_socket_dispatch(&dns_loopback_sockets, ipv4, udp);
}

static void dns_loopback_receive(editek_net_device_t *device,
                                 const void *frame, size_t frame_size) {
    assert(editek_net_stack_receive(&dns_loopback_stack, device,
                                    frame, frame_size));
}

static editek_net_stack_t dhcp_loopback_stack;
static editek_udp_socket_table_t dhcp_loopback_sockets;
static size_t dhcp_loopback_delivered;

static int dhcp_loopback_socket_receive(uint32_t source_address,
                                        uint16_t source_port,
                                        const uint8_t *payload,
                                        size_t payload_size, void *context) {
    (void)context;
    assert(source_address == 0u);
    assert(source_port == 68u);
    assert(payload_size == 249u || payload_size == 261u);
    assert(payload[0] == 1u && payload[1] == 1u && payload[2] == 6u);
    assert(payload[236] == 99u && payload[239] == 99u);
    assert(payload[240] == 53u);
    assert((payload_size == 249u && payload[242] == 1u) ||
           (payload_size == 261u && payload[242] == 3u));
    ++dhcp_loopback_delivered;
    return 1;
}

static int dhcp_loopback_udp_handler(editek_net_device_t *device,
                                     const editek_ipv4_packet_t *ipv4,
                                     const editek_udp_datagram_t *udp,
                                     void *context) {
    (void)device; (void)context;
    return editek_udp_socket_dispatch(&dhcp_loopback_sockets, ipv4, udp);
}

static void dhcp_loopback_receive(editek_net_device_t *device,
                                  const void *frame, size_t frame_size) {
    assert(editek_net_stack_receive(&dhcp_loopback_stack, device,
                                    frame, frame_size));
}

static void test_dhcp_discover_loopback(void) {
    const uint8_t mac[6] = {0x02,0,0,0,0,3};
    editek_net_device_t device = {0};
    assert(editek_netdev_loopback_init(&device, "dhcplo0", mac, 1500u,
                                       dhcp_loopback_receive));
    editek_net_stack_init(&dhcp_loopback_stack, 0, 0, 0);
    editek_net_stack_set_transport_handlers(&dhcp_loopback_stack, 0, 0,
                                            dhcp_loopback_udp_handler);
    editek_udp_socket_table_init(&dhcp_loopback_sockets);
    assert(editek_udp_socket_bind(&dhcp_loopback_sockets, 67u,
                                  dhcp_loopback_socket_receive, 0));
    dhcp_loopback_delivered = 0u;

    uint8_t dhcp[280] = {0};
    size_t dhcp_size = 0u;
    assert(editek_dhcp_build_discover(dhcp, sizeof(dhcp), 0x12345678u,
                                      mac, &dhcp_size));
    uint8_t udp[300] = {0};
    size_t udp_size = 0u;
    assert(editek_udp_build_ipv4(udp, sizeof(udp), 0u, 0xFFFFFFFFu,
                                 68u, 67u, dhcp, dhcp_size, &udp_size));
    uint8_t ip[340] = {0};
    size_t ip_size = 0u;
    assert(editek_ipv4_build_packet(ip, sizeof(ip), 0u, 0xFFFFFFFFu,
                                    17u, 128u, 9u, 0u, udp, udp_size,
                                    &ip_size));
    editek_net_route_table_t routes;
    editek_net_route_table_init(&routes);
    editek_arp_cache_t cache;
    editek_arp_cache_init(&cache);
    uint8_t frame[512] = {0};
    size_t frame_size = 0u;
    assert(editek_net_send_ipv4(&device, &routes, &cache, 0xFFFFFFFFu,
                                ip, ip_size, frame, sizeof(frame),
                                &frame_size));
    assert(dhcp_loopback_delivered == 1u);

    assert(editek_dhcp_build_request(dhcp, sizeof(dhcp), 0x12345678u,
                                     mac, 0xC000020Au, 0xC0000201u,
                                     &dhcp_size));
    assert(editek_udp_build_ipv4(udp, sizeof(udp), 0u, 0xFFFFFFFFu,
                                 68u, 67u, dhcp, dhcp_size, &udp_size));
    assert(editek_ipv4_build_packet(ip, sizeof(ip), 0u, 0xFFFFFFFFu,
                                    17u, 128u, 10u, 0u, udp, udp_size,
                                    &ip_size));
    assert(editek_net_send_ipv4(&device, &routes, &cache, 0xFFFFFFFFu,
                                ip, ip_size, frame, sizeof(frame),
                                &frame_size));
    assert(dhcp_loopback_delivered == 2u);
    assert(device.tx_packets == 2u && device.rx_packets == 2u);
    assert(dhcp_loopback_stack.rx_udp == 2u);
    assert(dhcp_loopback_stack.rx_dropped == 0u);
}

static void test_dns_over_udp_loopback(void) {
    const uint8_t mac[6] = {0x02,0,0,0,0,2};
    const uint32_t local_ip = 0xC000020Au;
    const uint32_t dns_ip = 0xC0000235u;
    editek_net_device_t device = {0};
    assert(editek_netdev_loopback_init(&device, "dnslo0", mac, 1500u,
                                       dns_loopback_receive));
    editek_net_stack_init(&dns_loopback_stack, 0, 0, 0);
    editek_net_stack_set_transport_handlers(&dns_loopback_stack, 0, 0,
                                            dns_loopback_udp_handler);
    editek_udp_socket_table_init(&dns_loopback_sockets);
    assert(editek_udp_socket_bind(&dns_loopback_sockets, 53u,
                                  dns_loopback_socket_receive, 0));
    dns_loopback_delivered = 0u;

    editek_net_route_table_t routes;
    editek_net_route_table_init(&routes);
    assert(editek_net_route_add(&routes, 0xC0000200u, 24u, 0u, 1u,
                                &device));
    editek_arp_cache_t cache;
    editek_arp_cache_init(&cache);
    assert(editek_arp_cache_update(&cache, dns_ip, mac));

    uint8_t dns_query[64] = {0};
    size_t dns_size = 0u;
    assert(editek_dns_build_a_query(dns_query, sizeof(dns_query), 0xBEEFu,
                                    "editek.test", &dns_size));
    uint8_t udp[96] = {0};
    size_t udp_size = 0u;
    assert(editek_udp_build_ipv4(udp, sizeof(udp), local_ip, dns_ip,
                                 40000u, 53u, dns_query, dns_size, &udp_size));
    uint8_t ip[128] = {0};
    size_t ip_size = 0u;
    assert(editek_ipv4_build_packet(ip, sizeof(ip), local_ip, dns_ip,
                                    17u, 64u, 7u, 0u, udp, udp_size,
                                    &ip_size));
    uint8_t frame[1600] = {0};
    size_t frame_size = 0u;
    assert(editek_net_send_ipv4(&device, &routes, &cache, dns_ip,
                                ip, ip_size, frame, sizeof(frame),
                                &frame_size));
    assert(dns_loopback_delivered == 1u);
    assert(device.tx_packets == 1u && device.rx_packets == 1u);
    assert(dns_loopback_stack.rx_udp == 1u);
    assert(dns_loopback_stack.rx_ipv4 == 1u);
    assert(dns_loopback_stack.rx_dropped == 0u);
}

static void test_net_transport_dispatch(void) {
    const uint8_t mac[6] = {0x02,0,0,0,0,1};
    editek_net_device_t device = {0};
    assert(editek_netdev_init(&device, "transport0", mac, 1500u, 0,
                              capture_netdev_transmit, 0));
    editek_net_stack_t stack;
    editek_net_stack_init(&stack, 0, 0, 0);
    editek_net_stack_set_transport_handlers(&stack, receive_icmp,
                                            receive_tcp, receive_udp);
    transport_icmp_count = transport_tcp_count = transport_udp_count = 0u;
    uint8_t frame[EDI_ETHERNET_MIN_FRAME_SIZE] = {0};
    frame[0] = 0x02u;
    frame[6] = 0x02u;
    write_be16(frame + 12u, EDI_ETHERTYPE_IPV4);
    uint8_t ip[64] = {0};
    uint8_t payload[32] = {0};
    size_t payload_size = 0u, ip_size = 0u;

    assert(editek_icmpv4_build_echo(payload, sizeof(payload), 8u, 1u, 1u,
                                    0, 0u, &payload_size));
    assert(editek_ipv4_build_packet(ip, sizeof(ip), 0xC0000201u,
                                    0xC000020Au, 1u, 64u, 1u, 0u,
                                    payload, payload_size, &ip_size));
    for (size_t i = 0; i < ip_size; ++i) frame[14u+i] = ip[i];
    assert(editek_net_stack_receive(&stack, &device, frame, sizeof(frame)));

    assert(editek_udp_build_ipv4(payload, sizeof(payload), 0xC0000201u,
                                 0xC000020Au, 1234u, 53u, 0, 0u,
                                 &payload_size));
    assert(editek_ipv4_build_packet(ip, sizeof(ip), 0xC0000201u,
                                    0xC000020Au, 17u, 64u, 2u, 0u,
                                    payload, payload_size, &ip_size));
    for (size_t i = 0; i < ip_size; ++i) frame[14u+i] = ip[i];
    assert(editek_net_stack_receive(&stack, &device, frame, sizeof(frame)));

    const uint8_t tcp_payload[] = {0x01u};
    assert(editek_tcp_build_ipv4(payload, sizeof(payload), 0xC0000201u,
                                 0xC000020Au, 1234u, 443u, 1u, 0u,
                                 0x10u, 4096u, 0u, tcp_payload,
                                 sizeof(tcp_payload), &payload_size));
    assert(editek_ipv4_build_packet(ip, sizeof(ip), 0xC0000201u,
                                    0xC000020Au, 6u, 64u, 3u, 0u,
                                    payload, payload_size, &ip_size));
    for (size_t i = 0; i < ip_size; ++i) frame[14u+i] = ip[i];
    assert(editek_net_stack_receive(&stack, &device, frame, sizeof(frame)));

    assert(transport_icmp_count == 1u);
    assert(transport_udp_count == 1u);
    assert(transport_tcp_count == 1u);
    assert(stack.rx_ipv4 == 3u && stack.rx_icmp == 1u &&
           stack.rx_udp == 1u && stack.rx_tcp == 1u);

    assert(editek_udp_build_ipv4(payload, sizeof(payload),
                                 0xC0000201u, 0xC000020Au,
                                 1234u, 53u, 0, 0u, &payload_size));
    payload[7] ^= 0x01u;
    assert(editek_ipv4_build_packet(ip, sizeof(ip), 0xC0000201u,
                                    0xC000020Au, 17u, 64u, 4u, 0u,
                                    payload, payload_size, &ip_size));
    for (size_t i = 0; i < ip_size; ++i) frame[14u+i] = ip[i];
    assert(!editek_net_stack_receive(&stack, &device, frame, sizeof(frame)));
    assert(stack.rx_dropped == 1u);

    assert(editek_tcp_build_ipv4(payload, sizeof(payload),
                                 0xC0000201u, 0xC000020Au,
                                 1234u, 443u, 1u, 0u, 0x10u,
                                 4096u, 0u, 0, 0u, &payload_size));
    payload[17] ^= 0x01u;
    assert(editek_ipv4_build_packet(ip, sizeof(ip), 0xC0000201u,
                                    0xC000020Au, 6u, 64u, 5u, 0u,
                                    payload, payload_size, &ip_size));
    for (size_t i = 0; i < ip_size; ++i) frame[14u+i] = ip[i];
    assert(!editek_net_stack_receive(&stack, &device, frame, sizeof(frame)));
    assert(stack.rx_dropped == 2u);

    assert(editek_icmpv4_build_echo(payload, sizeof(payload), 8u, 1u, 2u,
                                    0, 0u, &payload_size));
    payload[3] ^= 0x01u;
    assert(editek_ipv4_build_packet(ip, sizeof(ip), 0xC0000201u,
                                    0xC000020Au, 1u, 64u, 6u, 0u,
                                    payload, payload_size, &ip_size));
    for (size_t i = 0; i < ip_size; ++i) frame[14u+i] = ip[i];
    assert(!editek_net_stack_receive(&stack, &device, frame, sizeof(frame)));
    assert(stack.rx_dropped == 3u);
}

static void test_net_loopback_integration(void) {
    const uint8_t mac[6] = {0x02,0,0,0,0,1};
    const uint8_t payload[] = {0xAA,0xBB};
    editek_net_device_t device = {0};
    assert(editek_netdev_loopback_init(&device, "loop0", mac, 1500u,
                                       loopback_receive));
    editek_net_stack_init(&loopback_stack, 0, loopback_ipv4_handler, 0);
    loopback_received_ipv4 = 0u;

    editek_net_route_table_t routes;
    editek_net_route_table_init(&routes);
    assert(editek_net_route_add(&routes, 0xC0000200u, 24u, 0u, 1u,
                                &device));
    editek_arp_cache_t cache;
    editek_arp_cache_init(&cache);
    assert(editek_arp_cache_update(&cache, 0xC0000201u, mac));

    uint8_t ip_packet[32] = {0};
    uint8_t frame[1600] = {0};
    size_t ip_size = 0u, frame_size = 0u;
    assert(editek_ipv4_build_packet(ip_packet, sizeof(ip_packet),
                                    0xC000020Au, 0xC0000201u, 17u, 64u,
                                    0x1234u, 0u, payload, sizeof(payload),
                                    &ip_size));
    assert(editek_net_send_ipv4(&device, &routes, &cache, 0xC0000201u,
                                ip_packet, ip_size, frame, sizeof(frame),
                                &frame_size));
    assert(loopback_received_ipv4 == 1u);
    assert(device.tx_packets == 1u && device.rx_packets == 1u);
    assert(loopback_stack.rx_frames == 1u &&
           loopback_stack.rx_ipv4 == 1u &&
           loopback_stack.rx_dropped == 0u);
}

static void test_net_receive_dispatch(void) {
    const uint8_t mac[6] = {0x02,0x10,0x20,0x30,0x40,0x50};
    const uint8_t peer_mac[6] = {0x02,0xAA,0xBB,0xCC,0xDD,0xEE};
    editek_net_device_t device = {0};
    assert(editek_netdev_init(&device, "rx0", mac, 1500u, 0,
                              capture_netdev_transmit, 0));
    editek_net_stack_t stack;
    editek_net_stack_init(&stack, capture_arp_packet, capture_ipv4_packet,
                          (void *)(uintptr_t)0x55u);
    uint8_t frame[EDI_ETHERNET_MIN_FRAME_SIZE] = {0};
    for (size_t i = 0; i < 6u; ++i) {
        frame[i] = mac[i];
        frame[6u+i] = peer_mac[i];
    }
    write_be16(frame + 12u, EDI_ETHERTYPE_ARP);
    assert(editek_arp_build_packet(frame + 14u, 28u, 1u,
                                   peer_mac, 0xC0000201u,
                                   (const uint8_t[6]){0}, 0xC000020Au));
    assert(editek_net_stack_receive(&stack, &device, frame, sizeof(frame)));
    assert(stack.rx_frames == 1u && stack.rx_arp == 1u);
    assert(received_arp_count == 1u);

    uint8_t ip_packet[32] = {0};
    size_t ip_size = 0u;
    assert(editek_ipv4_build_packet(ip_packet, sizeof(ip_packet),
                                    0xC0000201u, 0xC000020Au,
                                    17u, 64u, 2u, 0u, 0, 0u, &ip_size));
    write_be16(frame + 12u, EDI_ETHERTYPE_IPV4);
    for (size_t i = 0; i < ip_size; ++i) frame[14u+i] = ip_packet[i];
    assert(editek_net_stack_receive(&stack, &device, frame, sizeof(frame)));
    assert(stack.rx_frames == 2u && stack.rx_ipv4 == 1u);
    assert(received_ipv4_count == 1u);

    assert(!editek_net_stack_receive(&stack, &device, frame, 13u));
    write_be16(frame + 12u, 0x86DDu);
    assert(!editek_net_stack_receive(&stack, &device, frame, sizeof(frame)));
    assert(!editek_net_stack_receive(&stack, &device, frame,
                                     (size_t)device.mtu +
                                     EDI_ETHERNET_HEADER_SIZE + 1u));
    assert(stack.rx_frames == 5u && stack.rx_dropped == 3u);

    editek_net_stack_init(&stack, 0, 0, 0);
    assert(!editek_net_stack_receive(&stack, &device, frame, sizeof(frame)));
    assert(stack.rx_dropped == 1u);
}

static void test_net_send_path(void) {
    const uint8_t local_mac[6] = {0x02,0x10,0x20,0x30,0x40,0x50};
    const uint8_t remote_mac[6] = {0x02,0xAA,0xBB,0xCC,0xDD,0xEE};
    const uint32_t local_ip = 0xC000020Au;
    const uint32_t remote_ip = 0xC0000201u;
    editek_net_device_t device = {0};
    assert(editek_netdev_init(&device, "stack0", local_mac, 1500u, 0,
                              capture_netdev_transmit, 0));
    editek_net_route_table_t routes;
    editek_net_route_table_init(&routes);
    assert(editek_net_route_add(&routes, 0xC0000200u, 24u, 0u, 10u,
                                &device));
    editek_arp_cache_t cache;
    editek_arp_cache_init(&cache);
    assert(editek_arp_cache_update(&cache, remote_ip, remote_mac));

    uint8_t ip_packet[32] = {0};
    const uint8_t payload[] = {0x11,0x22,0x33};
    size_t ip_size = 0u, frame_size = 0u;
    assert(editek_ipv4_build_packet(ip_packet, sizeof(ip_packet),
                                    local_ip, remote_ip, 17u, 64u, 1u,
                                    0x4000u, payload, sizeof(payload),
                                    &ip_size));
    uint8_t frame[1600] = {0};
    assert(editek_net_send_ipv4(&device, &routes, &cache, remote_ip,
                                ip_packet, ip_size, frame, sizeof(frame),
                                &frame_size));
    assert(frame_size == EDI_ETHERNET_MIN_FRAME_SIZE);
    assert(captured_frame_size == frame_size);
    assert(memcmp(frame, captured_frame, frame_size) == 0);
    assert(memcmp(frame, remote_mac, 6u) == 0);
    assert(memcmp(frame + 6u, local_mac, 6u) == 0);
    assert(frame[12] == 0x08u && frame[13] == 0u);
    assert(memcmp(frame + 14u, ip_packet, ip_size) == 0);

    size_t unchanged = frame_size;
    assert(!editek_net_send_ipv4(&device, &routes, &cache,
                                 0xC0000202u, ip_packet, ip_size,
                                 frame, sizeof(frame), &frame_size));
    assert(!editek_net_send_ipv4(&device, &routes, &cache, remote_ip,
                                 ip_packet, ip_size, ip_packet,
                                 sizeof(ip_packet), &frame_size));
    assert(!editek_net_send_ipv4(&device, &routes, &cache, remote_ip,
                                 ip_packet, (size_t)-1, frame, sizeof(frame),
                                 &frame_size));
    assert(frame_size == unchanged);
    assert(!editek_net_send_ipv4(&device, &routes, &cache, remote_ip,
                                 ip_packet, ip_size - 1u,
                                 frame, sizeof(frame), &frame_size));

    editek_net_route_table_init(&routes);
    assert(editek_net_route_add(&routes, 0u, 0u, 0xC0000201u, 1u,
                                &device));
    assert(editek_arp_cache_remove(&cache, remote_ip));
    assert(!editek_net_send_ipv4(&device, &routes, &cache, remote_ip,
                                 ip_packet, ip_size, frame, sizeof(frame),
                                 &frame_size));
    assert(editek_arp_cache_update(&cache, 0xC0000201u, remote_mac));
    assert(editek_net_send_ipv4(&device, &routes, &cache, remote_ip,
                                ip_packet, ip_size, frame, sizeof(frame),
                                &frame_size));

    editek_net_route_table_init(&routes);
    editek_arp_cache_init(&cache);
    assert(editek_ipv4_build_packet(ip_packet, sizeof(ip_packet),
                                    0u, 0xFFFFFFFFu, 17u, 64u, 8u, 0u,
                                    0, 0u, &ip_size));
    assert(editek_net_send_ipv4(&device, &routes, &cache, 0xFFFFFFFFu,
                                ip_packet, ip_size, frame, sizeof(frame),
                                &frame_size));
    for (size_t i = 0; i < 6u; ++i) assert(frame[i] == 0xFFu);

    assert(editek_net_send_arp_request(&device, local_ip, remote_ip,
                                       frame, sizeof(frame), &frame_size));
    assert(frame_size == EDI_ETHERNET_MIN_FRAME_SIZE);
    for (size_t i = 0; i < 6u; ++i) assert(frame[i] == 0xFFu);
    assert(frame[12] == 0x08u && frame[13] == 0x06u);
    editek_arp_packet_t arp;
    assert(editek_arp_parse(frame + 14u, 28u, &arp));
    assert(arp.operation == 1u);
    assert(arp.sender_ipv4 == local_ip && arp.target_ipv4 == remote_ip);
}

static void test_net_config(void) {
    editek_net_config_t config = {
        .address = 0xC000020Au,
        .netmask = 0xFFFFFF00u,
        .gateway = 0xC0000201u,
        .dns_primary = 0x01010101u,
        .dns_secondary = 0x08080808u,
        .dhcp_enabled = 0u
    };
    assert(editek_net_config_valid(&config));
    config.netmask = 0xFFFFFFFEu;
    config.gateway = 0xC000020Bu;
    assert(editek_net_config_valid(&config));
    config.netmask = 0xFFFFFFFFu;
    config.gateway = 0u;
    assert(editek_net_config_valid(&config));
    config.netmask = 0u;
    assert(!editek_net_config_valid(&config));
    config.netmask = 0xFFFFFF00u;
    config.gateway = 0xC0000201u;
    config.netmask = 0xFF00FF00u;
    assert(!editek_net_config_valid(&config));
    config.netmask = 0xFFFFFF00u;
    config.address = 0xC0000200u;
    assert(!editek_net_config_valid(&config));
    config.address = 0xC00002FFu;
    assert(!editek_net_config_valid(&config));
    config.address = 0xC000020Au;
    config.gateway = 0xC0000301u;
    assert(!editek_net_config_valid(&config));
    config.gateway = 0xC0000201u;
    config.dns_primary = 0xE0000001u;
    assert(!editek_net_config_valid(&config));
    config.dns_primary = 0x01010101u;
    config.dhcp_enabled = 1u;
    assert(editek_net_config_valid(&config));
    config.address = 0u;
    config.netmask = 0u;
    config.gateway = 0u;
    assert(editek_net_config_valid(&config));
    config.address = 0xC000020Au;
    config.netmask = 0xFFFFFF00u;
    config.gateway = 0xC0000201u;
    assert(editek_net_config_valid(&config));
    config.gateway = 0xC0000301u;
    assert(!editek_net_config_valid(&config));
    config.dhcp_enabled = 2u;
    assert(!editek_net_config_valid(&config));
}

static void test_net_routes(void) {
    const uint8_t mac[] = {0x02,0xAA,0xBB,0xCC,0xDD,0x01};
    editek_net_device_t device = {0};
    assert(editek_netdev_init(&device, "route0", mac, 1500u, 0,
                              test_netdev_transmit, test_netdev_receive));
    editek_net_route_table_t table;
    editek_net_route_table_init(&table);
    assert(table.count == 0u);
    assert(editek_net_route_add(&table, 0u, 0u, 0xC0000201u, 100u,
                                &device));
    assert(editek_net_route_add(&table, 0xC0000200u, 24u, 0u, 50u,
                                &device));
    assert(editek_net_route_add(&table, 0xC0000205u, 32u, 0u, 200u,
                                &device));
    assert(editek_net_route_add(&table, 0xC0000000u, 16u, 0xC0000201u, 10u,
                                &device));
    const uint8_t mac2[] = {0x02,0xAA,0xBB,0xCC,0xDD,0x02};
    editek_net_device_t second = {0};
    assert(editek_netdev_init(&second, "route1", mac2, 1500u, 0,
                              test_netdev_transmit, test_netdev_receive));
    assert(editek_net_route_add(&table, 0xC0000200u, 24u, 0u, 10u,
                                &second));
    assert(table.count == 5u);
    const editek_net_route_t *route =
        editek_net_route_lookup(&table, 0xC0000205u);
    assert(route && route->prefix_length == 32u);
    route = editek_net_route_lookup(&table, 0xC0000209u);
    assert(route && route->prefix_length == 24u);
    assert(route->device == &second);
    assert(editek_net_route_add(&table, 0xC0000200u, 24u, 0u, 5u,
                                &device));
    route = editek_net_route_lookup(&table, 0xC0000209u);
    assert(route && route->device == &device && route->metric == 5u);
    route = editek_net_route_lookup(&table, 0xC0000301u);
    assert(route && route->prefix_length == 16u);
    route = editek_net_route_lookup(&table, 0x08080808u);
    assert(route && route->prefix_length == 0u);
    assert(!editek_net_route_add(&table, 0u, 33u, 0u, 0u, &device));
    assert(!editek_net_route_add(&table, 0u, 24u, 0xE0000001u, 0u,
                                 &device));
    assert(!editek_net_route_add(&table, 0u, 24u, 0u, 0u, 0));
    assert(editek_net_route_remove(&table, 0xC0000200u, 24u, &second));
    assert(table.count == 4u);
    assert(editek_net_route_remove(&table, 0xC0000200u, 24u, &device));
    assert(table.count == 3u);
    route = editek_net_route_lookup(&table, 0xC0000209u);
    assert(route && route->prefix_length == 16u);
    assert(!editek_net_route_remove(&table, 0xC0000200u, 24u, &device));

    editek_net_route_table_t full;
    editek_net_route_table_init(&full);
    for (uint32_t i = 0u; i < EDI_NET_ROUTE_MAX; ++i)
        assert(editek_net_route_add(&full, 0x0A000000u + i, 32u, 0u, i,
                                    &device));
    assert(full.count == EDI_NET_ROUTE_MAX);
    assert(!editek_net_route_add(&full, 0x0A000100u, 32u, 0u, 0u,
                                 &device));
}

static void test_netdev(void) {
    const uint8_t mac[] = {0x02,0x10,0x20,0x30,0x40,0x50};
    const uint8_t multicast[] = {0x01,0,0,0,0,1};
    const uint8_t zero[] = {0,0,0,0,0,0};
    uint8_t frame[EDI_ETHERNET_HEADER_SIZE + EDI_NETDEV_MIN_MTU] = {0};
    editek_net_device_t device = {0};
    netdev_tx_count = 0u;
    netdev_rx_count = 0u;
    netdev_tx_result = 1;

    assert(editek_netdev_init(&device, "eth0", mac, 1500u,
                              (void *)(uintptr_t)0x1234u,
                              test_netdev_transmit, test_netdev_receive));
    assert(device.initialized);
    assert(strcmp(device.name, "eth0") == 0);
    assert(device.mtu == 1500u);
    assert(!editek_netdev_init(&device, "bad/name", mac, 1500u,
                               0, test_netdev_transmit, test_netdev_receive));
    assert(!editek_netdev_init(&device, "eth1", multicast, 1500u,
                               0, test_netdev_transmit, test_netdev_receive));
    assert(!editek_netdev_init(&device, "eth1", zero, 1500u,
                               0, test_netdev_transmit, test_netdev_receive));
    assert(!editek_netdev_init(&device, "eth1", mac, 575u,
                               0, test_netdev_transmit, test_netdev_receive));
    assert(!editek_netdev_init(&device, "eth1", mac, 9001u,
                               0, test_netdev_transmit, test_netdev_receive));
    assert(!editek_netdev_init(&device, "eth1", mac, 1500u, 0, 0,
                               test_netdev_receive));

    assert(!editek_netdev_send(&device, frame, 13u));
    assert(!editek_netdev_send(&device, frame,
                               EDI_ETHERNET_HEADER_SIZE + 1501u));
    assert(device.tx_errors == 2u);
    assert(editek_netdev_send(&device, frame, EDI_ETHERNET_HEADER_SIZE));
    assert(netdev_tx_count == 1u);
    assert(device.tx_packets == 1u);
    netdev_tx_result = 0;
    assert(!editek_netdev_send(&device, frame, EDI_ETHERNET_HEADER_SIZE));
    assert(netdev_tx_count == 2u);
    assert(device.tx_errors == 3u);
    assert(editek_netdev_deliver(&device, frame, EDI_ETHERNET_HEADER_SIZE));
    assert(netdev_rx_count == 1u);
    assert(device.rx_packets == 1u);
    device.receive = 0;
    assert(!editek_netdev_deliver(&device, frame, EDI_ETHERNET_HEADER_SIZE));
    assert(device.rx_errors == 1u);

    editek_net_device_t duplicate = {0};
    editek_net_device_t duplicate_mac = {0};
    assert(editek_netdev_init(&duplicate, "eth0", mac, 1500u,
                              (void *)(uintptr_t)0x1234u,
                              test_netdev_transmit, test_netdev_receive));
    assert(editek_netdev_init(&duplicate_mac, "eth1", mac, 1500u,
                              (void *)(uintptr_t)0x1234u,
                              test_netdev_transmit, test_netdev_receive));
    editek_netdev_registry_init();
    assert(editek_netdev_count() == 0u);
    assert(editek_netdev_register(&device));
    assert(editek_netdev_count() == 1u);
    assert(editek_netdev_find("eth0") == &device);
    assert(editek_netdev_at(0u) == &device);
    assert(editek_netdev_at(1u) == 0);
    assert(!editek_netdev_register(&device));
    assert(!editek_netdev_register(&duplicate));
    assert(!editek_netdev_register(&duplicate_mac));
    assert(editek_netdev_unregister(&device));
    assert(editek_netdev_count() == 0u);
    assert(!editek_netdev_find("eth0"));
    assert(!editek_netdev_unregister(&device));
}

static void test_ethernet(void) {
    uint8_t frame[18] = {
        0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,
        0x02,0x11,0x22,0x33,0x44,0x55,
        0x08,0x00, 0x45,0x00,0x00,0x14
    };
    editek_ethernet_frame_t parsed;
    assert(editek_ethernet_parse(frame, sizeof(frame), &parsed));
    assert(parsed.ethertype == EDI_ETHERTYPE_IPV4);
    assert(parsed.payload == frame + EDI_ETHERNET_HEADER_SIZE);
    assert(parsed.payload_size == 4u);
    assert(parsed.destination[0] == 0xFFu);
    assert(parsed.source[0] == 0x02u);
    assert(!editek_ethernet_parse(frame, 13u, &parsed));
    assert(!editek_ethernet_parse(frame, sizeof(frame), 0));
    write_be16(frame + 12, 1500u);
    assert(!editek_ethernet_parse(frame, sizeof(frame), &parsed));
}

static void test_arp_build(void) {
    uint8_t packet[28] = {0};
    const uint8_t sender_mac[6] = {0x02,0x10,0x20,0x30,0x40,0x50};
    const uint8_t target_mac[6] = {0x02,0xAA,0xBB,0xCC,0xDD,0xEE};
    const uint8_t zero_mac[6] = {0,0,0,0,0,0};
    const uint8_t multicast_mac[6] = {0x01,0,0,0,0,1};
    assert(editek_arp_build_packet(packet, sizeof(packet), 1u,
                                   sender_mac, 0xC000020Au,
                                   zero_mac, 0xC0000201u));
    editek_arp_packet_t parsed;
    assert(editek_arp_parse(packet, sizeof(packet), &parsed));
    assert(parsed.operation == 1u);
    assert(parsed.sender_ipv4 == 0xC000020Au);
    assert(parsed.target_ipv4 == 0xC0000201u);
    assert(editek_arp_build_packet(packet, sizeof(packet), 2u,
                                   sender_mac, 0xC000020Au,
                                   target_mac, 0xC0000201u));
    assert(editek_arp_parse(packet, sizeof(packet), &parsed));
    assert(parsed.operation == 2u);
    assert(parsed.target_mac[0] == 0x02u);
    assert(!editek_arp_build_packet(packet, 27u, 1u, sender_mac,
                                    0xC000020Au, zero_mac, 0xC0000201u));
    assert(!editek_arp_build_packet(packet, sizeof(packet), 3u, sender_mac,
                                    0xC000020Au, zero_mac, 0xC0000201u));
    assert(!editek_arp_build_packet(packet, sizeof(packet), 1u, zero_mac,
                                    0xC000020Au, zero_mac, 0xC0000201u));
    assert(!editek_arp_build_packet(packet, sizeof(packet), 2u, sender_mac,
                                    0xC000020Au, zero_mac, 0xC0000201u));
    assert(!editek_arp_build_packet(packet, sizeof(packet), 1u, sender_mac,
                                    0xC000020Au, multicast_mac, 0xC0000201u));
    assert(!editek_arp_build_packet(packet, sizeof(packet), 1u, sender_mac,
                                    0u, zero_mac, 0xC0000201u));
}

static void test_arp_cache(void) {
    editek_arp_cache_t cache;
    editek_arp_cache_init(&cache);
    assert(cache.count == 0u);
    const uint8_t mac1[] = {0x02,0,0,0,0,1};
    const uint8_t mac2[] = {0x02,0,0,0,0,2};
    const uint8_t multicast[] = {0x01,0,0,0,0,1};
    const uint8_t zero[] = {0,0,0,0,0,0};
    uint8_t found[6] = {0};
    assert(editek_arp_cache_update(&cache, 0xC0000201u, mac1));
    assert(cache.count == 1u);
    assert(editek_arp_cache_lookup(&cache, 0xC0000201u, found));
    assert(memcmp(found, mac1, sizeof(found)) == 0);
    assert(editek_arp_cache_update(&cache, 0xC0000201u, mac2));
    assert(cache.count == 1u);
    assert(editek_arp_cache_lookup(&cache, 0xC0000201u, found));
    assert(memcmp(found, mac2, sizeof(found)) == 0);
    assert(!editek_arp_cache_update(&cache, 0u, mac1));
    assert(!editek_arp_cache_update(&cache, 0xFFFFFFFFu, mac1));
    assert(!editek_arp_cache_update(&cache, 0xE0000001u, mac1));
    assert(!editek_arp_cache_update(&cache, 0xC0000202u, multicast));
    assert(!editek_arp_cache_update(&cache, 0xC0000202u, zero));

    for (uint32_t i = 1u; i < EDI_ARP_CACHE_CAPACITY; ++i) {
        uint8_t mac[6] = {0x02,0,0,0,0,(uint8_t)(i+2u)};
        assert(editek_arp_cache_update(&cache, 0xC0000300u + i, mac));
    }
    assert(cache.count == EDI_ARP_CACHE_CAPACITY);
    assert(!editek_arp_cache_update(&cache, 0xC0000400u, mac1));
    assert(editek_arp_cache_remove(&cache, 0xC0000201u));
    assert(cache.count == EDI_ARP_CACHE_CAPACITY - 1u);
    assert(!editek_arp_cache_lookup(&cache, 0xC0000201u, found));
    assert(!editek_arp_cache_remove(&cache, 0xC0000201u));
    assert(editek_arp_cache_update(&cache, 0xC0000400u, mac1));
    assert(cache.count == EDI_ARP_CACHE_CAPACITY);

    editek_arp_cache_init(&cache);
    assert(editek_arp_cache_update_at(&cache, 0xC0000201u, mac1, 100u));
    assert(editek_arp_cache_lookup_at(&cache, 0xC0000201u, found, 200u, 100u));
    assert(!editek_arp_cache_lookup_at(&cache, 0xC0000201u, found, 201u, 100u));
    assert(editek_arp_cache_expire(&cache, 201u, 100u) == 1u);
    assert(cache.count == 0u);
}

static void test_arp(void) {
    uint8_t packet[28] = {
        0x00,0x01, 0x08,0x00, 6,4, 0x00,0x01,
        0x02,0x11,0x22,0x33,0x44,0x55, 192,0,2,10,
        0,0,0,0,0,0, 192,0,2,1
    };
    editek_arp_packet_t parsed;
    assert(editek_arp_parse(packet, sizeof(packet), &parsed));
    assert(parsed.operation == 1u);
    assert(parsed.sender_mac[0] == 0x02u);
    assert(parsed.sender_ipv4 == 0xC000020Au);
    assert(parsed.target_mac[0] == 0u);
    assert(parsed.target_ipv4 == 0xC0000201u);
    write_be16(packet + 6, 2u);
    assert(editek_arp_parse(packet, sizeof(packet), &parsed));
    assert(parsed.operation == 2u);
    assert(!editek_arp_parse(packet, 27u, &parsed));
    assert(!editek_arp_parse(packet, sizeof(packet), 0));
    write_be16(packet, 2u);
    assert(!editek_arp_parse(packet, sizeof(packet), &parsed));
    write_be16(packet, 1u);
    packet[4] = 8u;
    assert(!editek_arp_parse(packet, sizeof(packet), &parsed));
    packet[4] = 6u;
    write_be16(packet + 6, 3u);
    assert(!editek_arp_parse(packet, sizeof(packet), &parsed));
}

static void test_tcp_build(void) {
    uint8_t segment[28] = {0};
    const uint8_t payload[] = {0x45,0x44,0x49,0x54};
    const uint32_t source = 0xC0000201u;
    const uint32_t destination = 0xC6336402u;
    size_t size = 0u;
    assert(editek_tcp_build_ipv4(segment, sizeof(segment),
                                 source, destination, 12345u, 443u,
                                 0x01020304u, 0x05060708u, 0x18u,
                                 8192u, 0u, payload, sizeof(payload), &size));
    assert(size == 24u);
    editek_tcp_segment_t parsed;
    assert(editek_tcp_parse_ipv4(source, destination, segment, size, &parsed));
    assert(parsed.source_port == 12345u);
    assert(parsed.destination_port == 443u);
    assert(parsed.sequence == 0x01020304u);
    assert(parsed.acknowledgement == 0x05060708u);
    assert(parsed.flags == 0x18u && parsed.window == 8192u);
    assert(parsed.payload_size == sizeof(payload));
    assert(memcmp(parsed.payload, payload, sizeof(payload)) == 0);
    assert(!editek_tcp_parse_ipv4(source, destination + 1u,
                                  segment, size, &parsed));
    size_t unchanged = size;
    assert(!editek_tcp_build_ipv4(segment, 19u, source, destination,
                                  1u, 2u, 0u, 0u, 0x10u, 4096u, 0u,
                                  payload, sizeof(payload), &size));
    assert(size == unchanged);
    assert(!editek_tcp_build_ipv4(segment, sizeof(segment), source, destination,
                                  1u, 2u, 0u, 0u, 0x200u, 4096u, 0u,
                                  payload, sizeof(payload), &size));
    assert(!editek_tcp_build_ipv4(segment, sizeof(segment), source, destination,
                                  1u, 2u, 0u, 0u, 0x10u, 4096u, 0u,
                                  0, 1u, &size));
}

static void test_tcp(void) {
    const uint32_t source = 0xC0000201u;
    const uint32_t destination = 0xC6336402u;
    uint8_t segment[21] = {
        0x30,0x39, 0x00,0x50, 0x01,0x02,0x03,0x04,
        0x05,0x06,0x07,0x08, 0x50,0x18, 0x20,0x00,
        0,0, 0,0, 0xA5
    };
    write_be16(segment + 16,
               editek_tcp_checksum_ipv4(source, destination,
                                         segment, sizeof(segment)));
    editek_tcp_segment_t parsed;
    assert(editek_tcp_parse_ipv4(source, destination, segment,
                                 sizeof(segment), &parsed));
    assert(parsed.source_port == 12345u);
    assert(parsed.destination_port == 80u);
    assert(parsed.sequence == 0x01020304u);
    assert(parsed.acknowledgement == 0x05060708u);
    assert(parsed.header_length == 20u);
    assert(parsed.flags == 0x18u);
    assert(parsed.window == 8192u);
    assert(parsed.payload_size == 1u && parsed.payload[0] == 0xA5u);

    assert(!editek_tcp_parse_ipv4(source, destination + 1u, segment,
                                  sizeof(segment), &parsed));
    segment[20] ^= 0x01u;
    assert(!editek_tcp_parse_ipv4(source, destination, segment,
                                  sizeof(segment), &parsed));
    segment[20] ^= 0x01u;
    segment[12] = 0x40u;
    assert(!editek_tcp_parse_ipv4(source, destination, segment,
                                  sizeof(segment), &parsed));
    segment[12] = 0x5Eu;
    assert(!editek_tcp_parse_ipv4(source, destination, segment,
                                  sizeof(segment), &parsed));
    segment[12] = 0x50u;
    assert(!editek_tcp_parse_ipv4(source, destination, segment, 19u,
                                  &parsed));
    assert(!editek_tcp_parse_ipv4(source, destination, segment,
                                  sizeof(segment), 0));

    uint8_t options[24] = {
        0x00,0x16, 0x01,0xBB, 0,0,0,1, 0,0,0,0,
        0x60,0x02, 0x10,0x00, 0,0, 0,0, 1,1,1,1
    };
    write_be16(options + 16,
               editek_tcp_checksum_ipv4(source, destination,
                                         options, sizeof(options)));
    assert(editek_tcp_parse_ipv4(source, destination, options,
                                 sizeof(options), &parsed));
    assert(parsed.header_length == 24u);
    assert(parsed.payload_size == 0u);
}

static void test_icmpv4_build(void) {
    uint8_t message[16] = {0};
    const uint8_t payload[] = {0x45,0x44,0x49,0x54,0x45,0x4B,0x21};
    size_t message_size = 0u;
    assert(editek_icmpv4_build_echo(message, sizeof(message), 8u,
                                    0x1234u, 7u, payload, sizeof(payload),
                                    &message_size));
    assert(message_size == 15u);
    editek_icmpv4_message_t parsed;
    assert(editek_icmpv4_parse(message, message_size, &parsed));
    assert(parsed.type == 8u && parsed.identifier == 0x1234u);
    assert(parsed.sequence == 7u && parsed.payload_size == sizeof(payload));
    assert(memcmp(parsed.payload, payload, sizeof(payload)) == 0);
    assert(editek_icmpv4_build_echo(message, sizeof(message), 0u,
                                    0x1234u, 7u, payload, sizeof(payload),
                                    &message_size));
    assert(editek_icmpv4_parse(message, message_size, &parsed));
    assert(parsed.type == 0u);
    size_t unchanged = message_size;
    assert(!editek_icmpv4_build_echo(message, 7u, 8u, 1u, 1u,
                                     payload, sizeof(payload), &message_size));
    assert(message_size == unchanged);
    assert(!editek_icmpv4_build_echo(message, sizeof(message), 3u,
                                     1u, 1u, payload, sizeof(payload),
                                     &message_size));
    assert(!editek_icmpv4_build_echo(message, sizeof(message), 8u,
                                     1u, 1u, 0, 1u, &message_size));
}

static void test_icmpv4(void) {
    uint8_t echo[9] = {
        8u,0u,0u,0u, 0x12,0x34, 0x00,0x07, 0xA5
    };
    write_be16(echo + 2, editek_ipv4_checksum(echo, sizeof(echo)));
    assert(editek_ipv4_checksum(echo, sizeof(echo)) == 0u);
    editek_icmpv4_message_t parsed;
    assert(editek_icmpv4_parse(echo, sizeof(echo), &parsed));
    assert(parsed.type == 8u && parsed.code == 0u);
    assert(parsed.identifier == 0x1234u);
    assert(parsed.sequence == 7u);
    assert(parsed.payload_size == 1u && parsed.payload[0] == 0xA5u);

    echo[8] ^= 0x01u;
    assert(!editek_icmpv4_parse(echo, sizeof(echo), &parsed));
    echo[8] ^= 0x01u;
    echo[0] = 0u;
    write_be16(echo + 2, 0u);
    write_be16(echo + 2, editek_ipv4_checksum(echo, sizeof(echo)));
    assert(editek_icmpv4_parse(echo, sizeof(echo), &parsed));
    assert(parsed.type == 0u);
    assert(!editek_icmpv4_parse(echo, 7u, &parsed));
    assert(!editek_icmpv4_parse(echo, sizeof(echo), 0));

    uint8_t generic[4] = {3u,1u,0u,0u};
    write_be16(generic + 2, editek_ipv4_checksum(generic, sizeof(generic)));
    assert(editek_icmpv4_parse(generic, sizeof(generic), &parsed));
    assert(parsed.payload_size == 0u);
}

static void test_udp_build(void) {
    uint8_t datagram[20] = {0};
    const uint8_t payload[] = {1u,2u,3u,4u,5u};
    const uint32_t source = 0xC0000201u;
    const uint32_t destination = 0xC6336402u;
    size_t size = 0u;
    assert(editek_udp_build_ipv4(datagram, sizeof(datagram),
                                 source, destination, 12345u, 53u,
                                 payload, sizeof(payload), &size));
    assert(size == 13u);
    editek_udp_datagram_t parsed;
    assert(editek_udp_parse_ipv4(source, destination, datagram, size,
                                 &parsed));
    assert(parsed.source_port == 12345u);
    assert(parsed.destination_port == 53u);
    assert(parsed.payload_size == sizeof(payload));
    assert(memcmp(parsed.payload, payload, sizeof(payload)) == 0);
    assert(!editek_udp_parse_ipv4(source, destination + 1u, datagram, size,
                                  &parsed));
    size_t unchanged = size;
    assert(!editek_udp_build_ipv4(datagram, 7u, source, destination,
                                  1u, 2u, payload, sizeof(payload), &size));
    assert(size == unchanged);
    assert(!editek_udp_build_ipv4(datagram, sizeof(datagram), source,
                                  destination, 1u, 2u, 0, 1u, &size));
    assert(!editek_udp_build_ipv4(datagram, sizeof(datagram), source,
                                  destination, 1u, 2u, payload, 65528u, &size));
}

static void test_udp(void) {
    const uint32_t source = 0xC0000201u;
    const uint32_t destination = 0xC6336402u;
    uint8_t datagram[12] = {
        0x04,0xD2, 0x00,0x35, 0x00,0x0C, 0,0,
        0xDE,0xAD,0xBE,0xEF
    };
    write_be16(datagram + 6,
               editek_udp_checksum_ipv4(source, destination,
                                        datagram, sizeof(datagram)));
    editek_udp_datagram_t parsed;
    assert(editek_udp_parse_ipv4(source, destination, datagram,
                                 sizeof(datagram), &parsed));
    assert(parsed.source_port == 1234u);
    assert(parsed.destination_port == 53u);
    assert(parsed.length == 12u);
    assert(parsed.checksum != 0u);
    assert(parsed.payload_size == 4u);
    assert(parsed.payload[0] == 0xDEu);

    datagram[7] ^= 0x01u;
    assert(!editek_udp_parse_ipv4(source, destination, datagram,
                                  sizeof(datagram), &parsed));
    datagram[7] ^= 0x01u;
    datagram[6] = 0u;
    datagram[7] = 0u;
    assert(editek_udp_parse_ipv4(source, destination, datagram,
                                 sizeof(datagram), &parsed));

    write_be16(datagram + 4, 7u);
    assert(!editek_udp_parse_ipv4(source, destination, datagram,
                                  sizeof(datagram), &parsed));
    write_be16(datagram + 4, 13u);
    assert(!editek_udp_parse_ipv4(source, destination, datagram,
                                  sizeof(datagram), &parsed));
    assert(!editek_udp_parse_ipv4(source, destination, datagram, 7u,
                                  &parsed));
    assert(!editek_udp_parse_ipv4(source, destination, datagram,
                                  sizeof(datagram), 0));

    uint8_t odd_datagram[9] = {
        0x00,0x35, 0x13,0x88, 0x00,0x09, 0,0, 0xA5
    };
    write_be16(odd_datagram + 6,
               editek_udp_checksum_ipv4(source, destination,
                                        odd_datagram, sizeof(odd_datagram)));
    assert(editek_udp_parse_ipv4(source, destination, odd_datagram,
                                 sizeof(odd_datagram), &parsed));
    assert(parsed.payload_size == 1u);
    assert(parsed.payload[0] == 0xA5u);
    assert(editek_udp_checksum_ipv4(source, destination, 0, 8u) == 0u);
}

static void test_ipv4_build(void) {
    uint8_t packet[32] = {0};
    const uint8_t payload[] = {0xDE,0xAD,0xBE,0xEF};
    size_t packet_size = 0u;
    assert(editek_ipv4_build_packet(packet, sizeof(packet),
                                    0xC0000201u, 0xC6336402u,
                                    17u, 64u, 0x1234u, 0x4000u,
                                    payload, sizeof(payload), &packet_size));
    assert(packet_size == 24u);
    editek_ipv4_packet_t parsed;
    assert(editek_ipv4_parse(packet, packet_size, &parsed));
    assert(parsed.source == 0xC0000201u);
    assert(parsed.destination == 0xC6336402u);
    assert(parsed.protocol == 17u && parsed.ttl == 64u);
    assert(parsed.identification == 0x1234u);
    assert(parsed.fragment_field == 0x4000u);
    assert(parsed.payload_size == sizeof(payload));
    assert(memcmp(parsed.payload, payload, sizeof(payload)) == 0);
    size_t unchanged = packet_size;
    assert(!editek_ipv4_build_packet(packet, 19u, 1u, 2u, 17u, 64u,
                                     0u, 0u, payload, sizeof(payload),
                                     &packet_size));
    assert(packet_size == unchanged);
    assert(!editek_ipv4_build_packet(0, sizeof(packet), 1u, 2u, 17u, 64u,
                                     0u, 0u, payload, sizeof(payload),
                                     &packet_size));
    assert(!editek_ipv4_build_packet(packet, sizeof(packet), 1u, 2u, 17u, 0u,
                                     0u, 0u, payload, sizeof(payload),
                                     &packet_size));
    assert(!editek_ipv4_build_packet(packet, sizeof(packet), 1u, 2u, 17u, 64u,
                                     0u, 0u, 0, 1u, &packet_size));
    assert(!editek_ipv4_build_packet(packet, sizeof(packet), 1u, 2u, 17u, 64u,
                                     0u, 0x8000u, 0, 0u, &packet_size));
    assert(!editek_ipv4_build_packet(packet, sizeof(packet), 1u, 2u, 17u, 64u,
                                     0u, 0x6001u, 0, 0u, &packet_size));
    packet[6] = 0x80u;
    packet[7] = 0u;
    assert(!editek_ipv4_parse(packet, 24u, &parsed));
}

static void test_ipv4(void) {
    uint8_t packet[24] = {
        0x45,0x00,0x00,0x18, 0x12,0x34,0x40,0x00,
        64,17,0,0, 192,0,2,1, 198,51,100,2,
        0xAA,0xBB,0xCC,0xDD
    };
    write_be16(packet + 10, editek_ipv4_checksum(packet, 20u));
    assert(editek_ipv4_checksum(packet, 20u) == 0u);

    editek_ipv4_packet_t parsed;
    assert(editek_ipv4_parse(packet, sizeof(packet), &parsed));
    assert(parsed.header_length == 20u);
    assert(parsed.total_length == 24u);
    assert(parsed.ttl == 64u);
    assert(parsed.protocol == 17u);
    assert(parsed.identification == 0x1234u);
    assert(parsed.fragment_field == 0x4000u);
    assert(parsed.source == 0xC0000201u);
    assert(parsed.destination == 0xC6336402u);
    assert(parsed.payload_size == 4u);
    assert(parsed.payload[0] == 0xAAu);

    assert(!editek_ipv4_parse(packet, 19u, &parsed));
    assert(!editek_ipv4_parse(packet, sizeof(packet), 0));
    uint8_t saved = packet[0];
    packet[0] = 0x65u;
    assert(!editek_ipv4_parse(packet, sizeof(packet), &parsed));
    packet[0] = saved;
    packet[0] = 0x44u;
    assert(!editek_ipv4_parse(packet, sizeof(packet), &parsed));
    packet[0] = saved;
    write_be16(packet + 2, 19u);
    assert(!editek_ipv4_parse(packet, sizeof(packet), &parsed));
    write_be16(packet + 2, 25u);
    assert(!editek_ipv4_parse(packet, sizeof(packet), &parsed));
    write_be16(packet + 2, 24u);
    packet[10] ^= 0x01u;
    assert(!editek_ipv4_parse(packet, sizeof(packet), &parsed));
    assert(editek_ipv4_checksum(0, 0u) == 0xFFFFu);

    const uint8_t odd_bytes[] = {0x01u, 0x02u, 0x03u};
    assert(editek_ipv4_checksum(odd_bytes, sizeof(odd_bytes)) == 0xFBFDu);

    uint8_t options_packet[26] = {
        0x46,0x00,0x00,0x1A, 0x00,0x01,0x00,0x00,
        32,6,0,0, 203,0,113,1, 203,0,113,2,
        1,1,1,1, 0xDE,0xAD
    };
    write_be16(options_packet + 10,
               editek_ipv4_checksum(options_packet, 24u));
    assert(editek_ipv4_parse(options_packet, sizeof(options_packet), &parsed));
    assert(parsed.header_length == 24u);
    assert(parsed.payload_size == 2u);
    assert(parsed.payload[0] == 0xDEu);
}

int main(void) {
    test_dns_build();
    test_dns();
    test_dhcp_client_retries();
    test_dhcp_client_state_machine();
    test_dhcp_lease_timer_defaults();
    test_dhcp_build();
    test_dhcp();
    test_udp_sockets();
    test_dhcp_discover_loopback();
    test_dns_over_udp_loopback();
    test_net_transport_dispatch();
    test_net_loopback_integration();
    test_net_receive_dispatch();
    test_net_send_path();
    test_net_config();
    test_net_routes();
    test_netdev();
    test_ethernet();
    test_arp_build();
    test_arp_cache();
    test_arp();
    test_arp_endpoint();
    test_icmp_echo_endpoint();
    test_tcp_build();
    test_tcp();
    test_icmpv4_build();
    test_icmpv4();
    test_udp_build();
    test_udp();
    test_ipv4_build();
    test_ipv4();
    puts("EDITEK Ethernet/IPv4 parsing tests: PASS");
    return 0;
}
