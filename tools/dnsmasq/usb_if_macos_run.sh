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
readonly ADDRESS="10.121.10.1"
readonly NETMASK="255.255.255.0"
readonly PF_ANCHOR="com.apple/xmas-dhcp-$$"
readonly CONFIG_FILE="${SCRIPT_DIR}/usb_if.conf"

if [[ "$(uname -s)" != "Darwin" ]]; then
    printf 'This launcher is only for macOS.\n' >&2
    exit 1
fi
if (( EUID != 0 )); then
    printf 'Run this script as root (for example: sudo %q %q).\n' "$0" "$IFACE" >&2
    exit 1
fi

for command in ifconfig route sysctl pfctl awk grep; do
    if ! command -v "$command" >/dev/null 2>&1; then
        printf 'Required command not found: %s\n' "$command" >&2
        exit 1
    fi
done

dnsmasq_bin=""
for candidate in /opt/homebrew/sbin/dnsmasq /usr/local/sbin/dnsmasq; do
    if [[ -x "$candidate" ]]; then
        dnsmasq_bin="$candidate"
        break
    fi
done
if [[ -z "$dnsmasq_bin" ]]; then
    printf 'dnsmasq was not found. Install it with: brew install dnsmasq\n' >&2
    exit 1
fi
readonly dnsmasq_bin

if ! ifconfig "$IFACE" >/dev/null 2>&1; then
    printf 'Network interface not found: %s\n' "$IFACE" >&2
    exit 1
fi

readonly WAN_IFACE="$(route -n get default | awk '/interface:/{ print $2; exit }')"
if [[ -z "$WAN_IFACE" || "$WAN_IFACE" == "$IFACE" ]]; then
    printf 'A separate default outbound interface is required.\n' >&2
    exit 1
fi

address_added=0
pf_anchor_loaded=0
pf_token=""
forwarding_before="$(sysctl -n net.inet.ip.forwarding)"

cleanup() {
    local status=$?
    trap - EXIT INT TERM

    if (( pf_anchor_loaded )); then
        pfctl -a "$PF_ANCHOR" -F nat || true
    fi
    if [[ -n "$pf_token" ]]; then
        pfctl -X "$pf_token" || true
    fi
    if (( address_added )); then
        ifconfig "$IFACE" inet "$ADDRESS" -alias || true
    fi
    if [[ "$forwarding_before" == "0" ]]; then
        sysctl -q -w net.inet.ip.forwarding=0 || true
    fi

    exit "$status"
}
trap cleanup EXIT INT TERM

if ! ifconfig "$IFACE" | awk '$1 == "inet" { print $2 }' | grep -Fxq "$ADDRESS"; then
    ifconfig "$IFACE" inet "$ADDRESS" netmask "$NETMASK" alias
    address_added=1
fi
ifconfig "$IFACE" up

sysctl -q -w net.inet.ip.forwarding=1
printf 'nat on %s from %s to any -> (%s)\n' "$WAN_IFACE" "$NETWORK" "$WAN_IFACE" \
    | pfctl -a "$PF_ANCHOR" -f -
pf_anchor_loaded=1
pf_output="$(pfctl -E 2>&1)" || { echo "$pf_output" >&2; exit 1; }
pf_token="$(awk '/Token/ {print $NF}' <<< "$pf_output")"
[[ -n "$pf_token" ]] || { echo "$pf_output" >&2; exit 1; }

"$dnsmasq_bin" --conf-file="$CONFIG_FILE" --interface="$IFACE" \
    --except-interface=lo0 --keep-in-foreground --log-facility=-
