#ifndef EDITEK_NETDEV_H
#define EDITEK_NETDEV_H

#include "net.h"

#define EDI_NETDEV_NAME_MAX 15u
#define EDI_NETDEV_MIN_MTU 576u
#define EDI_NETDEV_MAX_MTU 9000u

typedef struct editek_net_device editek_net_device_t;
typedef int (*editek_netdev_transmit_fn)(
    editek_net_device_t *device, const void *frame, size_t frame_size);
typedef void (*editek_netdev_receive_fn)(
    editek_net_device_t *device, const void *frame, size_t frame_size);

struct editek_net_device {
    char name[EDI_NETDEV_NAME_MAX + 1u];
    uint8_t mac_address[6];
    uint16_t mtu;
    uint8_t initialized;
    void *driver_context;
    editek_netdev_transmit_fn transmit;
    editek_netdev_receive_fn receive;
};

/* Initializes a caller-owned network-device descriptor after validating it. */
int editek_netdev_init(editek_net_device_t *device, const char *name,
                       const uint8_t mac_address[6], uint16_t mtu,
                       void *driver_context,
                       editek_netdev_transmit_fn transmit,
                       editek_netdev_receive_fn receive);

/* Sends one complete Ethernet frame through the driver callback. */
int editek_netdev_send(editek_net_device_t *device,
                       const void *frame, size_t frame_size);

/* Delivers one received Ethernet frame to the registered protocol callback. */
int editek_netdev_deliver(editek_net_device_t *device,
                          const void *frame, size_t frame_size);

#endif
