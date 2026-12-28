#include "netdev.h"

static size_t netdev_name_length(const char *name) {
    if (!name) return 0u;
    size_t length = 0u;
    while (length <= EDI_NETDEV_NAME_MAX && name[length]) ++length;
    return length;
}

static int netdev_name_valid(const char *name) {
    size_t length = netdev_name_length(name);
    if (!length || length > EDI_NETDEV_NAME_MAX) return 0;
    for (size_t i = 0; i < length; ++i) {
        char c = name[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_' || c == '-'))
            return 0;
    }
    return 1;
}

static int netdev_mac_valid(const uint8_t mac[6]) {
    if (!mac || (mac[0] & 1u)) return 0;
    uint8_t any = 0u;
    for (size_t i = 0; i < 6u; ++i) any |= mac[i];
    return any != 0u;
}

int editek_netdev_init(editek_net_device_t *device, const char *name,
                       const uint8_t mac_address[6], uint16_t mtu,
                       void *driver_context,
                       editek_netdev_transmit_fn transmit,
                       editek_netdev_receive_fn receive) {
    if (!device || !netdev_name_valid(name) ||
        !netdev_mac_valid(mac_address) ||
        mtu < EDI_NETDEV_MIN_MTU || mtu > EDI_NETDEV_MAX_MTU ||
        !transmit)
        return 0;

    size_t length = netdev_name_length(name);
    for (size_t i = 0; i <= length; ++i) device->name[i] = name[i];
    for (size_t i = 0; i < 6u; ++i)
        device->mac_address[i] = mac_address[i];
    device->mtu = mtu;
    device->tx_packets = 0u;
    device->rx_packets = 0u;
    device->tx_errors = 0u;
    device->rx_errors = 0u;
    device->driver_context = driver_context;
    device->transmit = transmit;
    device->receive = receive;
    device->initialized = 1u;
    return 1;
}

static int netdev_frame_valid(const editek_net_device_t *device,
                              const void *frame, size_t frame_size) {
    return device && device->initialized && frame &&
           frame_size >= EDI_ETHERNET_HEADER_SIZE &&
           frame_size <= (size_t)device->mtu + EDI_ETHERNET_HEADER_SIZE;
}

int editek_netdev_send(editek_net_device_t *device,
                       const void *frame, size_t frame_size) {
    if (!device) return 0;
    if (!netdev_frame_valid(device, frame, frame_size) ||
        !device->transmit) {
        if (device->initialized) ++device->tx_errors;
        return 0;
    }
    if (device->transmit(device, frame, frame_size) <= 0) {
        ++device->tx_errors;
        return 0;
    }
    ++device->tx_packets;
    return 1;
}

int editek_netdev_deliver(editek_net_device_t *device,
                          const void *frame, size_t frame_size) {
    if (!device) return 0;
    if (!netdev_frame_valid(device, frame, frame_size) ||
        !device->receive) {
        if (device->initialized) ++device->rx_errors;
        return 0;
    }
    device->receive(device, frame, frame_size);
    ++device->rx_packets;
    return 1;
}

static editek_net_device_t *registered_devices[EDI_NETDEV_MAX_DEVICES];
static size_t registered_count;

static int netdev_names_equal(const char *a, const char *b) {
    size_t i = 0u;
    while (a[i] && b[i] && a[i] == b[i]) ++i;
    return a[i] == b[i];
}

static int netdev_macs_equal(const uint8_t a[6], const uint8_t b[6]) {
    for (size_t i = 0; i < 6u; ++i)
        if (a[i] != b[i]) return 0;
    return 1;
}

void editek_netdev_registry_init(void) {
    for (size_t i = 0; i < EDI_NETDEV_MAX_DEVICES; ++i)
        registered_devices[i] = 0;
    registered_count = 0u;
}

int editek_netdev_register(editek_net_device_t *device) {
    if (!device || !device->initialized) return 0;
    size_t free_slot = EDI_NETDEV_MAX_DEVICES;
    for (size_t i = 0; i < EDI_NETDEV_MAX_DEVICES; ++i) {
        editek_net_device_t *current = registered_devices[i];
        if (!current) {
            if (free_slot == EDI_NETDEV_MAX_DEVICES) free_slot = i;
            continue;
        }
        if (current == device ||
            netdev_names_equal(current->name, device->name) ||
            netdev_macs_equal(current->mac_address, device->mac_address))
            return 0;
    }
    if (free_slot == EDI_NETDEV_MAX_DEVICES) return 0;
    registered_devices[free_slot] = device;
    ++registered_count;
    return 1;
}

int editek_netdev_unregister(editek_net_device_t *device) {
    if (!device) return 0;
    for (size_t i = 0; i < EDI_NETDEV_MAX_DEVICES; ++i) {
        if (registered_devices[i] != device) continue;
        registered_devices[i] = 0;
        if (registered_count) --registered_count;
        return 1;
    }
    return 0;
}

editek_net_device_t *editek_netdev_find(const char *name) {
    if (!netdev_name_valid(name)) return 0;
    for (size_t i = 0; i < EDI_NETDEV_MAX_DEVICES; ++i) {
        editek_net_device_t *device = registered_devices[i];
        if (device && netdev_names_equal(device->name, name))
            return device;
    }
    return 0;
}

size_t editek_netdev_count(void) {
    return registered_count;
}

editek_net_device_t *editek_netdev_at(size_t index) {
    if (index >= registered_count) return 0;
    size_t seen = 0u;
    for (size_t i = 0; i < EDI_NETDEV_MAX_DEVICES; ++i) {
        if (!registered_devices[i]) continue;
        if (seen == index) return registered_devices[i];
        ++seen;
    }
    return 0;
}
