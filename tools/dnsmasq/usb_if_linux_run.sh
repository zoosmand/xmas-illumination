#!/usr/bin/env bash
# Copyright (c) 2017-2026 Dmitry Slobodchikov
# SPDX-License-Identifier: GPL-3.0-only

set -Eeuo pipefail

readonly SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd -P)"
if [[ $# != 1 || ! $1 =~ ^[a-zA-Z][a-zA-Z0-9._-]*$ || $1 == lo || $1 == lo0 ]]; then
    printf 'Usage: sudo %s <isolated Ethernet interface>\n' "$0" >&2
    exit 1
fi
readonly IFACE="$1"
readonly NETWORK="10.121.10.0/24"
readonly ADDRESS="10.121.10.1/24"
readonly CONFIG_FILE="${SCRIPT_DIR}/usb_if.conf"

if (( EUID != 0 )); then
    printf 'Run this script as root (for example: sudo %q %q).\n' "$0" "$IFACE" >&2
    exit 1
fi

for command in ip sysctl iptables dnsmasq; do
    if ! command -v "$command" >/dev/null 2>&1; then
        printf 'Required command not found: %s\n' "$command" >&2
        exit 1
    fi
done

if ! ip link show dev "$IFACE" >/dev/null 2>&1; then
    printf 'Network interface not found: %s\n' "$IFACE" >&2
    exit 1
fi

WAN_IFACE="$(ip -4 route show default | awk 'NR == 1 {for (i=1;i<NF;i++) if ($i=="dev") print $(i+1)}')"
if [[ -z "$WAN_IFACE" || "$WAN_IFACE" == "$IFACE" ]]; then
    echo "A separate default outbound interface is required." >&2
    exit 1
fi
forwarding_before="$(sysctl -n net.ipv4.ip_forward)"
address_added=0
nat_rule_added=0

cleanup() {
    local status=$?
    trap - EXIT INT TERM

    if (( nat_rule_added )); then
        iptables -t nat -D POSTROUTING -s "$NETWORK" -o "$WAN_IFACE" \
            -m comment --comment dnsmasq-usb-if -j MASQUERADE || true
    fi
    if (( address_added )); then
        ip address del "$ADDRESS" dev "$IFACE" || true
    fi

    if [[ "$forwarding_before" == 0 ]]; then
        sysctl -q -w net.ipv4.ip_forward=0 || true
    fi
    exit "$status"
}
trap cleanup EXIT INT TERM

if ! ip -4 -o address show dev "$IFACE" | awk '{ print $4 }' | grep -Fxq "$ADDRESS"; then
    ip address add "$ADDRESS" dev "$IFACE"
    address_added=1
fi
ip link set dev "$IFACE" up

sysctl -q -w net.ipv4.ip_forward=1

if ! iptables -t nat -C POSTROUTING -s "$NETWORK" -o "$WAN_IFACE" \
    -m comment --comment dnsmasq-usb-if -j MASQUERADE 2>/dev/null; then
    iptables -t nat -A POSTROUTING -s "$NETWORK" -o "$WAN_IFACE" \
        -m comment --comment dnsmasq-usb-if -j MASQUERADE
    nat_rule_added=1
fi

dnsmasq --conf-file="$CONFIG_FILE" --interface="$IFACE" \
    --except-interface=lo --keep-in-foreground --log-facility=-
