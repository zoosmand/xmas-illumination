# Copyright (c) 2017-2026 Dmitry Slobodchikov
# SPDX-License-Identifier: GPL-3.0-only
# Sourced by the Linux and macOS launchers after read-only preflight.

address_added=0
link_raised=0
forwarding_changed=0
server_pid=''
stop_status=0
cleanup_failed=0

# Finish recording any in-flight setup change before unwinding it.
request_stop() {
    stop_status=$1
    if [[ -n "$server_pid" ]]; then
        exit "$stop_status"
    fi
}

check_stop() {
    if (( stop_status )); then
        exit "$stop_status"
    fi
}

restore() {
    if ! "$@"; then
        printf 'Cleanup failed; check manually: %s\n' "$*" >&2
        cleanup_failed=1
    fi
}

cleanup() {
    local status=$?
    trap '' HUP INT TERM
    trap - EXIT
    if (( stop_status )); then status=$stop_status; fi
    if [[ -n "$server_pid" ]]; then
        kill -TERM "$server_pid" 2>/dev/null || true
        wait "$server_pid" || true
    fi
    if (( forwarding_changed )); then
        restore sysctl -q -w "$forwarding_key=0"
    fi
    restore_network
    if (( cleanup_failed && status == 0 )); then status=1; fi
    exit "$status"
}

# Wait on a tracked child so a signal sent to the launcher alone wakes Bash.
run_server() {
    local status=0
    check_stop
    "$@" &
    server_pid=$!
    check_stop
    wait "$server_pid" || status=$?
    server_pid=''
    exit "$status"
}

trap cleanup EXIT
trap 'request_stop 129' HUP
trap 'request_stop 130' INT
trap 'request_stop 143' TERM
