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

readonly forwarding_key=net.inet.ip.forwarding
link_info="$(ifconfig "$IFACE")"
addresses="$(awk '$1 == "inet" { print $2 }' <<< "$link_info")"
pf_anchor_loaded=0
pf_token=""

restore_network() {
    if (( pf_anchor_loaded )); then restore pfctl -a "$PF_ANCHOR" -F nat; fi
    if [[ -n "$pf_token" ]]; then restore pfctl -X "$pf_token"; fi
    if (( address_added )); then restore ifconfig "$IFACE" inet "$ADDRESS" -alias; fi
    if (( link_raised )); then restore ifconfig "$IFACE" down; fi
}

forwarding_before="$(sysctl -n "$forwarding_key")"
[[ "$forwarding_before" =~ ^[01]$ ]] || { echo "Unknown forwarding state" >&2; exit 1; }
source "${SCRIPT_DIR}/usb_if_session.sh"

up_flag='[<,]UP[,>]'
if [[ ! $link_info =~ $up_flag ]]; then
    ifconfig "$IFACE" up
    link_raised=1
fi
check_stop
if ! grep -Fxq "$ADDRESS" <<< "$addresses"; then
    ifconfig "$IFACE" inet "$ADDRESS" netmask "$NETMASK" alias
    address_added=1
fi
check_stop
if [[ "$forwarding_before" == 0 ]]; then
    sysctl -q -w "$forwarding_key=1"
    forwarding_changed=1
fi
check_stop

printf 'nat on %s from %s to any -> (%s)\n' "$WAN_IFACE" "$NETWORK" "$WAN_IFACE" \
    | pfctl -a "$PF_ANCHOR" -f -
pf_anchor_loaded=1
check_stop
pf_output="$(pfctl -E 2>&1)" || { echo "$pf_output" >&2; exit 1; }
pf_token="$(awk '/Token/ {print $NF}' <<< "$pf_output")"
[[ -n "$pf_token" ]] || { echo "$pf_output" >&2; exit 1; }

run_server "$dnsmasq_bin" --conf-file="$CONFIG_FILE" --interface="$IFACE" \
    --except-interface=lo0 --keep-in-foreground --log-facility=-
