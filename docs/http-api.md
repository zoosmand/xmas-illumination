# Xmas Illumination HTTP API

Build with `make NOR_PROFILE=library W5500_HTTP=1 check-firmware`.
This opt-in profile includes [DHCP](w5500-spi2.md). The DHCP-only firmware
does not serve HTTP. Use a trusted, isolated LAN: port 80 has no TLS or
authentication. Anyone on that network can change playback until reset or another selection.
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
returns 409 (`test_active`); pending HTTP selection returns 409 (`playback_busy`);
unavailable output returns 503
(`output_unavailable`). There is no queue. GET and HEAD cannot start a test.

## POST /api/v1/strip/scenario

**Changes physical output.** Only on an authorized, isolated network:

```sh
curl -i -X POST -H 'X-Strip-Control: 1' \
  "$BASE_URL/api/v1/strip/scenario?strip=0&show=8&entry=1&brightness=128&pixels=20"
```

Use one control header (same preflight protection as the test, not authentication).
Send plain decimal fields once each in any order, without a body:

| Field | Meaning |
| --- | --- |
| `strip` | Required: `0`, the installed strip. |
| `show` | Required: library ID 1–8, or 0 to return to boot. |
| `entry` | Required: zero-based scenario 0–15; boot accepts only 0. |
| `brightness` | Optional output multiplier 0–255 (default 255). Zero blacks out playback without stopping it. |
| `pixels` | Optional visible prefix 1–20 (default 20); remaining LEDs are black. |

HTTP 202 `{"status":"accepted"}` queues a selection, not a guarantee of
playback. The [show library](show-control.md) validates storage and entry
existence asynchronously. A missing show or entry leaves playback and settings
unchanged. Check XMUP show status for the final result. For boot playback,
`PAUSED` means the fallback is paused, not a successful start; no new settings
are committed. Resubmit to restart with new settings. Output settings apply
from the first frame of the new scenario and reset on the next
successful serial selection or reboot. No bytecode or NOR writes.

Bad fields or header return 400. An active strip test returns 409 `test_active`;
other busy or unavailable selections return 409 `playback_busy`. Unavailable
output returns 503 `output_unavailable`.
The Postman request is skipped unless `run_strip_control=true`.

## POST /api/v1/strip/scenario/upload

[Upload and play a compiled scenario](http-scenario-upload.md) in RAM.
Requires a 512-byte binary v1 image and `X-Scenario-Upload: 1`. Changes
physical output without writing storage. Skipped unless `run_scenario_upload=true`.

## Request limits

One request per connection, HTTP/1.0 or HTTP/1.1 with CRLF lines. Send
Host for HTTP/1.1. Only scenario upload accepts a body.
No transfer coding, keep-alive or pipelining.
Unknown targets (including queries on read-only routes) return 404;
unsupported methods return 405 with Allow. Malformed requests return 400; headers
including request line and final CRLF exceeding 768 bytes return 431.
Errors use `{"error":"reason"}`. Incomplete or stalled sessions may be
dropped without a response. Socket 1 handles one client at a time with
a 3 s total exchange deadline. Allow for reconnect after disconnect.
