# Upload and play a scenario over HTTP

`POST /api/v1/strip/scenario/upload` replaces current playback with entry 0
of a compiled 20-pixel v1 image. The controller copies it into RAM, not NOR
or EEPROM. Reset restores normal boot playback. This is not a v2 show install.

**This changes physical output.** Use only with permission on a trusted,
isolated LAN. Port 80 has no authentication or TLS. The custom header forces
a browser preflight; it is not a password. Use only trusted scenario sources.

## 1. Compile the image

From the repository root, with Python 3:

```sh
mkdir -p build
python3 tools/scenario_compiler.py --format v1 --pixels 20 \
  -o build/scenario.bin scenarios/red-green-blue.asm
```

Substitute your own assembly file as needed. Keep the entire 512-byte output,
including padding. Do not send assembly text, JSON, multipart data or a 4096-byte
v2 show. The firmware validates the header, pixel count, CRC, directory and
bytecode before interrupting playback.

## 2. Send one request

Use the [HTTP library firmware](http-api.md) and set `BASE_URL` to the
controller's DHCP origin, e.g. `http://192.0.2.10`, without a trailing slash.
Check `GET /health` first. Allow 3.5 seconds between requests. Choose **one**
method below; each accepted request restarts playback.

### curl

```sh
curl -i -H 'X-Scenario-Upload: 1' -H 'Content-Type: application/octet-stream' \
  --data-binary @build/scenario.bin "$BASE_URL/api/v1/strip/scenario/upload"
```

### Postman

Import [postman_collection.json](../postman_collection.json), set `base_url`,
and open **Scenario upload**. Select `build/scenario.bin` as the binary body
if the local file is not resolved. Set `run_scenario_upload` to `true` only
for this request, then restore `false`. Alternatively, from the repository root:

```sh
postman collection run postman_collection.json -i 'Scenario upload' \
  --working-dir "$PWD" --env-var "base_url=$BASE_URL" \
  --env-var run_scenario_upload=true --no-report-events
```

Both clients supply `Content-Length: 512`. Send no query parameters, chunked
encoding or `Expect: 100-continue`. The [HTTP limits](http-api.md#request-limits)
apply, including the three-second deadline for the whole exchange.

## 3. Check the result

`202 Accepted` with `{"status":"accepted"}` means the image passed validation
and the black-frame transition was requested. It does not confirm visible
output. Playback starts with all 20 pixels enabled and no additional brightness
reduction. A later selection replaces the upload. To return to the original
boot source without resetting, use [strip selection](http-api.md#post-apiv1stripscenario)
with `strip=0&show=0&entry=0`.

| HTTP result | What to check |
| --- | --- |
| 400 `bad_request` | Supply exactly one upload header with value `1` and one length of `512`. Remove query parameters and transfer coding. |
| 409 `test_active` or `playback_busy` | Wait for the strip test, startup or selection to finish. |
| 415 `binary_required` | Use `application/octet-stream`. |
| 422 `invalid_scenario` | Recompile for 20 pixels and check the file contents. |
| 503 `output_unavailable` | Check the WS2812 health indication before retrying. |

An incomplete image cannot start playback. If the connection drops after the
last byte, the controller may already have accepted it. Check output before
resending.
