#ifndef EDITEK_NET_LOOPBACK_H
#define EDITEK_NET_LOOPBACK_H

#include "netdev.h"

/* Initializes a synchronous software-only Ethernet loopback test device. */
int editek_netdev_loopback_init(editek_net_device_t *device, const char *name,
                                const uint8_t mac_address[6], uint16_t mtu,
                                editek_netdev_receive_fn receive);

#endif
