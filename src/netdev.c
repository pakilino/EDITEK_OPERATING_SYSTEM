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
    if (!netdev_frame_valid(device, frame, frame_size) ||
        !device->transmit)
        return 0;
    return device->transmit(device, frame, frame_size) > 0;
}

int editek_netdev_deliver(editek_net_device_t *device,
                          const void *frame, size_t frame_size) {
    if (!netdev_frame_valid(device, frame, frame_size) ||
        !device->receive)
        return 0;
    device->receive(device, frame, frame_size);
    return 1;
}
