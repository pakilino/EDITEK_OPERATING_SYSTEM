# EDITEK Networking Foundation

## Current implementation

EDITEK OS has a bounded network protocol and device abstraction foundation.
It does not yet have a supported physical Ethernet adapter driver, so these
interfaces and host-side tests do not claim real hardware or Internet
connectivity.

The network layer currently includes:

- A caller-owned network-device interface and fixed-size registry with
  validated interface names, unicast MAC addresses, MTU bounds, and frame
  length checks.
- Ethernet II parsing and frame transmission.
- A fixed-size IPv4 route table with direct and gateway routes and
  longest-prefix/metric lookup.
- IPv4 packet construction/parsing and ICMPv4, UDP, and TCP packet
  construction/parsing with their applicable checksums and bounds.
- DHCP discovery/offer/request/acknowledgement state transitions, validated
  lease configuration, bounded retransmission backoff, parsing of renewal and
  rebinding timers, and lease-expiry enforcement.
- DNS query construction and bounded A-response parsing.
- A 16-entry ARP cache with timestamped updates, explicit expiration, and
  lookup-by-age.
- An ARP endpoint that learns neighbors, replies to requests for the local
  address, and sends ARP requests when a next-hop MAC is unknown.
- An ARP-aware IPv4 send helper. It sends immediately when the next-hop MAC is
  cached; otherwise it initiates ARP and reports that the caller must retry
  the IPv4 send after neighbor resolution.
- An ICMP echo responder that builds checksummed echo replies. It can hold one
  reply while ARP resolution completes and retry it after the neighbor cache
  has been updated.

## Stack handler contexts

The receive stack supports ARP, IPv4, ICMP, TCP, and UDP handlers. The ARP and
generic IPv4 handlers use the original stack context. Transport handlers can
use a separate context through editek_net_stack_set_transport_context,
allowing an ARP endpoint and an ICMP endpoint to be registered on the same
stack.

## ARP endpoint lifecycle

Initialize editek_net_arp_endpoint_t with a network device, ARP cache, local
IPv4 address and MAC address, and a caller-owned transmit buffer of at least
60 bytes.

- Pass editek_net_arp_endpoint_handle as the stack's ARP callback.
- Call editek_net_arp_endpoint_tick periodically with monotonic milliseconds
  and a chosen maximum cache age. This expires stale entries.
- editek_net_arp_endpoint_resolve returns a cached MAC address or sends an
  ARP request. Its request_sent output distinguishes a cache miss from an
  already-resolved address.
- editek_net_arp_endpoint_send_ipv4 sends a packet when the route's next-hop
  MAC is known. On a miss it sends ARP and reports a pending send. It does not
  retain arbitrary IPv4 packets; the caller must retry after ARP learning.

The endpoint uses one caller-owned ARP transmit buffer. Callers must serialize
access to it.

## ICMP echo responder lifecycle

Initialize editek_net_icmp_echo_t with an ARP endpoint, route table, local
IPv4 address, and separate caller-owned IPv4 and Ethernet frame buffers.
Register editek_net_icmp_echo_handle as the stack's ICMP handler and set the
transport context to the ICMP endpoint.

The responder accepts ICMP echo requests addressed to its local IPv4 address.
It constructs a checksummed echo reply and sends it through the ARP-aware IPv4
path. If the sender's MAC is unknown, it retains one pending reply while ARP
resolution completes. Call editek_net_icmp_echo_retry after the neighbor
cache has been updated. While a reply is pending, additional echo requests are
rejected rather than overwriting the pending packet.

## Current limitations

- No physical Ethernet adapter driver is registered yet.
- Receive/transmit queues and hardware interrupt/polling integration remain
  future work.
- ARP aging requires caller-driven timer ticks.
- An IPv4 send that triggers ARP resolution is not automatically queued; the
  caller must retry after neighbor learning.
- The ICMP echo responder supports one pending reply at a time.
- TCP packet parsing exists, but a full TCP connection/socket implementation
  is not available.
- DHCP exposes T1/T2 renewal and rebinding deadlines and expires a lease, but
  automatic DHCPREQUEST renewal/rebinding transmission is not yet implemented.
- DHCP and DNS protocol/client primitives do not by themselves provide
  general Internet connectivity.
- Settings integration and connectivity validation on a documented emulator
  or physical adapter remain future milestones.

Run the host-side network regression suite with make test-net.