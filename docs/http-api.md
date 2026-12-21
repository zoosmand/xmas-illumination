# Xmas Illumination HTTP API

Build with `make NOR_PROFILE=library W5500_HTTP=1 check-firmware`.
This opt-in profile includes [DHCP](w5500-spi2.md). The DHCP-only firmware
does not serve HTTP. Use a trusted, isolated LAN: port 80 has no TLS or
authentication. Anyone on that network can temporarily override playback.
No storage operations are exposed.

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

## POST /api/v1/strip/test

**Changes physical output.** Send a bodyless POST only when authorized.
The **Strip test** folder in the [combined collection](../postman_collection.json)
is skipped by default. To enable it for one CLI run, add
`--env-var run_strip_test=true` to the collection command above. In Postman,
set `run_strip_test` to `true` for the request, then reset it to `false`.
Alternatively, use the same `BASE_URL` as above:

```sh
curl -i -X POST -H 'X-Strip-Test: 1' "$BASE_URL/api/v1/strip/test?strip=0&pixels=20&program=rgb"
```

Send exactly one `X-Strip-Test: 1` header (included in the collection).
Missing, duplicate or invalid values return 400. This forces cross-origin
browsers to preflight the POST, which the controller does not allow.
It is not authentication. Update older clients before using this firmware.

Supply each plain query parameter exactly once, in any order:

| Parameter | Values |
| --- | --- |
| `strip` | `0` (the only installed strip) |
| `pixels` | Decimal count 1–20, starting at pixel 0. Remaining pixels are black. |
| `program` | `rgb` cycles red, green, blue for one second each. `red`, `green`, `blue` hold one color. `blink` alternates white and black every 500 ms. |

The test uses reduced brightness (32/255 per primary, 12/255 per white
channel). HTTP 202 `{"status":"accepted","duration_ms":3000}` means scheduled,
not proof of physical output. The test waits for in-flight DMA and owns
the output for up to three seconds from acceptance. At expiry it releases
the transport even during a DMA fault. It restores the last submitted
playback frame only if the driver is idle. Scenario time
continues; no selection or storage changes are made by this request.

Invalid, missing, duplicate or extra parameters return 400. An active test
returns 409 (`test_active`); unavailable output returns 503
(`output_unavailable`). There is no queue. GET and HEAD cannot start a test.

## Request limits

One request per connection, HTTP/1.0 or HTTP/1.1 with CRLF lines. Send
Host for HTTP/1.1. No bodies, transfer coding, keep-alive or pipelining.
Unknown targets (including queries on read-only routes) return 404;
unsupported methods return 405 with Allow. Malformed requests return 400; headers
including request line and final CRLF exceeding 768 bytes return 431.
Errors use `{"error":"reason"}`. Incomplete or stalled sessions may be
dropped without a response. Socket 1 handles one client at a time with
a 3 s total exchange deadline. Allow for reconnect after disconnect.
