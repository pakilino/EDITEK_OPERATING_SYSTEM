#include "net_loopback.h"

static int loopback_transmit(editek_net_device_t *device,
                             const void *frame, size_t frame_size) {
    return editek_netdev_deliver(device, frame, frame_size);
}

int editek_netdev_loopback_init(editek_net_device_t *device, const char *name,
                                const uint8_t mac_address[6], uint16_t mtu,
                                editek_netdev_receive_fn receive) {
    if (!receive) return 0;
    return editek_netdev_init(device, name, mac_address, mtu, 0,
                              loopback_transmit, receive);
}
