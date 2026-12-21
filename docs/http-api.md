# Xmas Illumination HTTP API

Build with `make NOR_PROFILE=library W5500_HTTP=1 check-firmware`.
This opt-in profile includes [DHCP](w5500-spi2.md). The DHCP-only firmware
does not serve HTTP. Use a trusted, isolated LAN: port 80 has no TLS or
authentication. No strip commands or storage operations are exposed.

Import [the Postman collection](../postman_collection.json) and change
`base_url` from the loopback placeholder to `http://<controller IPv4>`
from the DHCP lease, without a trailing slash. Run the collection sequentially with a 3.5 s delay between requests so the single
socket has time to close and listen again.
Alternatively, set BASE_URL to that origin and use:

```sh
curl -i "$BASE_URL/health"
curl -I "$BASE_URL/health"
curl -i "$BASE_URL/api/v1/rtc"
postman collection run postman_collection.json --env-var "base_url=$BASE_URL" --delay-request 3500 --no-report-events
```

## GET /health

HTTP 200, application/json, no-store. Example:

```json
{"status":"ok","uptime_ms":723041,"peripherals":{"ws2812":true}}
```

`uptime_ms` is the unsigned millisecond tick (wraps after about 49.7 days).
`ws2812` means the driver is idle, transmitting or in normal reset-low.
Uninitialized, clock error or transfer-error recovery gives false and
`status:"degraded"` (still 200). This snapshot does not test the physical
strip, show validity or watchdog. HEAD returns the same headers, including
the length of the corresponding GET representation, without a body.

## GET /api/v1/rtc

HTTP 200 even before the first sync. HEAD returns the same headers without a body.

```json
{"unix_time":1709164800,"iso8601":"2024-02-29T00:00:00Z","synchronized":true,"last_sync_age_ms":142,"sync_failures":0}
```

As in [ethermometer](https://github.com/zoosmand/ethermometer#readme),
`unix_time` is whole UTC seconds since 1970, and `iso8601` represents the same
instant. Before the first sync they advance from zero at boot, `synchronized`
is false and age is zero. After success the software clock keeps advancing
through outages; check age for freshness. Age saturates at 4294967295 ms and
consecutive failures at 65535. Successful synchronization resets both.
Reset loses time. No backup-domain RTC or change to scheduler ticks.

After DHCP binds, socket 2 asks the first lease resolver for a direct
`pool.ntp.org` A record (UDP/53, no CNAME, EDNS or TCP fallback), then sends
an SNTPv4 request to UDP/123. Allow both through the LAN firewall/NAT.
Each exchange has a 5 s deadline. Retry after one minute on failure and
refresh hourly after success. The clock steps to the validated transmit
timestamp without compensating for network delay. DNS and NTP are
unauthenticated: use for display, not security decisions. GET never initiates
network traffic. For a live check, look for `synchronized:true` and compare
UTC with a trusted clock; collection assertions also allow an offline clock.

## Request limits

One request per connection, HTTP/1.0 or HTTP/1.1 with CRLF lines. Send
Host for HTTP/1.1. No bodies, transfer coding, keep-alive or pipelining.
Unknown targets (including query strings) return 404; unsupported methods
on either route return 405 with Allow. Malformed requests return 400; headers
including request line and final CRLF exceeding 768 bytes return 431.
Errors use `{"error":"reason"}`. Incomplete or stalled sessions may be
dropped without a response. Socket 1 handles one client at a time with
a 3 s total exchange deadline. Allow for reconnect after disconnect.
