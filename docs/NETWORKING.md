# EDITEK Networking Foundation

## Current implementation

A small caller-owned network-device interface and fixed-size registry now validate interface names,
unicast MAC addresses, and MTU bounds, and bounds complete Ethernet frames
before invoking driver transmit or protocol receive callbacks. The registry tracks up to eight caller-owned descriptors without allocating memory. A fixed-size IPv4 route table supports direct/gateway routes and longest-prefix/metric lookup. DNS query construction and A-response parsing check transaction IDs, question names, bounded compression pointers, answer lengths, and IPv4 address validity. A DHCP client now performs the initial DISCOVER/OFFER/REQUEST/ACK state transitions and applies validated lease configuration; lease renewal, release, and persistent lease storage are still future work. Retransmission uses caller-supplied monotonic time with bounded exponential backoff. DHCPDISCOVER/DHCPREQUEST construction and OFFER/ACK parsing check transaction IDs, client hardware address, magic cookie, required options, and bounded option lengths. Network configuration validation checks contiguous netmasks, host/network/broadcast addresses, same-subnet gateways, DNS addresses, and DHCP/static mode consistency. No hardware
adapter driver is registered yet.

The initial network module is a protocol-parsing foundation in `src/net.c`
with public declarations in `src/net.h`.

- Ethernet II parsing checks the 14-byte header boundary, copies source and
  destination MAC addresses, reads the EtherType in network byte order, and
  exposes the bounded payload view. IEEE 802.3 length-field frames are not
  interpreted as Ethernet II.
- ARP request/reply construction and parsing validate Ethernet/IPv4 address layouts with validated hardware/protocol types and address lengths; a fixed-size 16-entry caller-owned ARP cache supports validated update, lookup, and removal without eviction.\n- TCP construction and parsing validate IPv4 pseudo-header checksums, variable header lengths, reserved bits, and mandatory IPv4 pseudo-header checksum.\n- ICMPv4 echo request/reply construction and parsing validate message checksums and identifiers.\n- TCP parsing validates the variable header length, reserved bits, ports, sequence fields, and mandatory IPv4 pseudo-header checksum.\n- ICMPv4 parsing validates message checksums and extracts echo request/reply identifiers.\n- UDP construction and parsing validate length bounds and IPv4 pseudo-header checksums while accepting the IPv4-defined zero-checksum case.\n- IPv4 packet construction writes bounded headers, payloads, and checksums; parsing validates the version, Internet Header Length, total packet
  length, and one's-complement header checksum. It exposes the validated
  header fields and a payload view limited to the IPv4 total length.
- Host-side regression tests cover short frames, unsupported length-field
  frames, valid IPv4 headers, options, odd-length checksum input, and malformed
  lengths/checksums. Run them with `make test-net`.

The parser and device-interface functions do not allocate memory or take ownership of packet
buffers. The returned payload pointers refer to the caller's original input
buffer and remain valid only while that buffer remains valid.

## Not implemented yet

This foundation is not a functioning network stack. EDITEK OS still needs:

- A supported Ethernet adapter driver and device-discovery integration.
- Receive/transmit queues, interrupt or polling integration, and packet-buffer
  ownership rules.
- ARP, ICMP, UDP, TCP, DHCP, DNS, routing, and socket APIs.
- Network configuration and diagnostics in Settings.
- Connectivity tests against a documented emulator or physical adapter.

No Ethernet or internet connectivity is claimed by the current parser tests.
