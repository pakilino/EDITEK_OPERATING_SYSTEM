#ifndef EDITEK_NETDEV_H
#define EDITEK_NETDEV_H

#include "net.h"

#define EDI_NETDEV_NAME_MAX 15u
#define EDI_NETDEV_MIN_MTU 576u
#define EDI_NETDEV_MAX_MTU 9000u
#define EDI_NETDEV_MAX_DEVICES 8u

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
    uint64_t tx_packets;
    uint64_t rx_packets;
    uint64_t tx_errors;
    uint64_t rx_errors;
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

/* The registry stores caller-owned descriptors and never allocates memory. */
void editek_netdev_registry_init(void);
int editek_netdev_register(editek_net_device_t *device);
int editek_netdev_unregister(editek_net_device_t *device);
editek_net_device_t *editek_netdev_find(const char *name);
size_t editek_netdev_count(void);
editek_net_device_t *editek_netdev_at(size_t index);

/* Sends one complete Ethernet frame through the driver callback. */
int editek_netdev_send(editek_net_device_t *device,
                       const void *frame, size_t frame_size);

/* Delivers one received Ethernet frame to the registered protocol callback. */
int editek_netdev_deliver(editek_net_device_t *device,
                          const void *frame, size_t frame_size);

#endif
