# XMUP show transfer 1 — host model only

Use [XMUP v1 framing](upload-protocol.md) unchanged, including the 520-byte
limit, sequence echo and ERROR (code, request). Before **each** attempt require
a fresh GET_INFO response: version 1, bit 3 (`08` hex) set, maximum 520,
legacy size 512, reserved zero. No shipped firmware advertises this. The [controlled first-use profile](show-provision.md)
uses DATA, FINISH and CANCEL under a separate capability, without BEGIN. The
installation simulator also advertises [bit 4](show-install.md), but no
legacy storage commands. This is not
v1 STAGE, BACKUP, ABORT or confirmation. No bank, write, selection or playback
rights follow from success.

Unsigned little endian. N = fresh nonzero 8-byte host nonce. K = device
serial u32 (increment from 1, refuse exhaustion), connection epoch u32
(nonzero, supplied by owner, never reused across resets), logical show u8
(1..8). The simulator models one connection per process; fixtures inject the
epoch. These correlation values are not authentication. F = extent u16
(always 4096), CRC32/ISO-HDLC u32 over **all** file bytes including padding.

| Request (hex) | Payload | Direct success (hex) | Payload |
|---|---|---|---|
|20 BEGIN|N, show, F|A0|N, K|
|21 DATA|K, offset u16, 1..256 bytes|A1|K, next offset u16|
|22 FINISH|K, F|A2 STAGED|K, F|
|23 CANCEL|K|A3|K|

BEGIN reserves only the non-playing candidate at a stable library boundary;
exclude scans, selection, NEXT and maintenance until release. Require exact
next offset starting at zero, no replay, holes or overrun. FINISH requires
exact coverage and the original F. Delay the sole response through a fresh
32-byte/pass RAM CRC walk and cooperative [v2 validation](show-image-v2.md).
STAGED holds the immutable candidate until CANCEL or expiry. Never promote
it to a playback binding. Continue servicing playback on every pass.

One request outstanding, no retries. Host deadline from send through reply:
1 s (5 s FINISH); 10 s total from BEGIN, including validation. Device expires
at 1 s without an accepted DATA after BEGIN or DATA while receiving, or 10 s
from BEGIN in **any** state, including STAGED. Use elapsed unsigned ms. Reset
incomplete framing after 20 ms between bytes; malformed frames are silent.
On ambiguous failure stop sending, allow expiry and reconnect with fresh
identity. Disconnect, ownership loss or playback fault discards RAM staging.

ERROR: 1 unsupported, 2 malformed size/extent, 3 busy/wrong phase or ID out
of range on BEGIN, 4 invalid v2, 5 zero nonce, 6 absent/stale K (including
wrong show), 11 offset/coverage, 12 file CRC, 13 expired/lost during pending
FINISH. Rejected requests do not advance or refresh a session. A failed RAM
check releases it. CANCEL accepts receiving or staged K; v1 ABORT does not.

## Running the model

Run `make test`, or `make build/Tests/test_show_library` followed by
`python3 Tests/test_show_transfer.py`. The latter injects a virtual UART
into `UploadClient.stage_show(show, image)`, using 16 full chunks and
checking every receipt. The returned key names a temporary RAM session;
there is no serial CLI operation. Keep the connection exclusive. After
success let it expire or disconnect. A real port would need a trusted
epoch source, measured service margins and separately reviewed integration.

## Independent full frames

Using the [minimum fixture](../Tests/test_show_image_v2_vectors.py), zlib
file CRC `00326a02`, epoch 2, serial 1, show 8. DATA shows the first four
bytes only; FINISH assumes the other 4092 arrived (sequences illustrative).
Each request is followed by its success response.

```text
584d55500120010f000102030405060708080010026a32008fba4419
584d555001a00111000102030405060708010000000200000008986af418
584d55500121020f000100000002000000080000584d41534b6501e7
584d555001a1020b00010000000200000008040052eea307
584d55500122030f000100000002000000080010026a3200595727a4
584d555001a2030f000100000002000000080010026a3200098f363e
584d5550012304090001000000020000000861752b59
584d555001a3040900010000000200000008765041f9
```
