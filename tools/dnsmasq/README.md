# Isolated W5500 DHCP and NAT bench

Adapted from [stmf4-heath-check, 623cb22](https://github.com/zoosmand/stmf4-heath-check/tree/623cb223ac5a5d5be2ad24f5e7336cd21bfe4bd2/test/dnsmasq).
The launchers share one configuration without host-specific reservations.

Use a dedicated Ethernet adapter connected directly to the board or an
isolated switch. **Never select a shared LAN:** this is an authoritative
DHCP server. Do not run the config alone; the launcher restricts the
interface. Check that 10.121.10.0/24 is unused, including VPN routes, and
that the default route is the intended separate uplink. Disable other
sharing/DHCP services on the test interface. Run one instance at a time.

From the repository root, replace the example interface with yours:

```sh
# macOS: Homebrew dnsmasq and the standard com.apple/* PF NAT anchor
brew install dnsmasq
networksetup -listallhardwareports
sudo ./tools/dnsmasq/usb_if_macos_run.sh en5
```

```sh
# Linux: install dnsmasq, iproute2, procps and iptables first
ip -br link
sudo ./tools/dnsmasq/usb_if_linux_run.sh enp3s0
```

The host serves DHCP and DNS at **10.121.10.1/24**, advertises itself as
router and DNS server and leases **10.121.10.50–199** for 24 hours. DNS
uses the host resolver configuration. Watch for DHCPACK in the foreground
or inspect `/var/run/xmas-dnsmasq.leases`. Ping the leased IP from the host.
To verify NAT separately, use a test client on the isolated link to reach
an external address. The scripts do not override firewall filter policy;
it must permit DHCP, DNS and forwarding for this test.

These scripts enable host-wide IPv4 forwarding and add outbound NAT on the
default uplink. Use a trusted test host. Stop with **Ctrl-C** and wait for
the launcher to exit before restarting. On Ctrl-C, TERM or HUP, the launcher
stops its own dnsmasq process and waits for it before restoring the network.
On server exit or setup failure it also rolls back completed changes. It
removes only its own NAT and address additions, restores forwarding if it
enabled it, and brings the interface down if it was initially down. The
lease file is retained.

After a forced kill or cleanup error, check the server process, interface,
forwarding and PF/iptables manually before restarting.
