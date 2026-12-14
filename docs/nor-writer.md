# Inactive-slot W25Q64 writer (Phase 8, #112)

**Host-tested integration.** The default build compiles the writer separately
and rejects its symbols in the linked image. Only the explicit [Phase 9
builds](nor-upload.md) link the writer and restricted FV adapter. The
installed read-only firmware still permits only 03, 05 and 9F.

## FV command profile

Issue #120 targets the [reported W25Q64FVSSIG](hardware-ret6.md), not an
arbitrary chip returning `EF 40 17`. The reference is Winbond
[W25Q64FV Rev. D, 2011-12-19](https://media.digikey.com/pdf/Data%20Sheets/Winbond%20PDFs/W25Q64FV.pdf),
§§7.1, 7.2.2, 7.2.9, 7.2.20 and 8.7. Its Standard SPI command table defines
two status reads, not the JV-style SR3/WPS check. The writer and both
models use only `05 35 9F 03 06 04 02 20` (hex). Never infer an unlocked
device from an undocumented `15h` response. A part with individual locks
or a different register map needs separate qualification, not automatic
fallback to this profile. If an unrecognized lock silently blocks a write,
the erased-range check or readback detects any mismatch before the next
step. Reading an already erased sector cannot prove an erase succeeded;
verification is not permission to assume protection is absent.

The FV Page Program description permits 1–256 bytes at erased locations
without crossing the page end. Each aligned image page uses eight disjoint
32-byte commands at offsets 0, 32, …, 224. The header and commit each use
one command on their own pages. This reference gives no explicit cumulative
partial-program count. Before connecting a writable adapter, confirm revision
applicability and eight programs per erased page for the fitted part. The
model checks command boundaries and readback, not physical retention.

## Ownership and scope

This module implements one low-level operation, not a transaction manager.
A single application-task owner supplies one explicit grant per operation.
It must have exclusive access to the device and transport. No loader, probe,
other master or concurrent writer may run during an operation or recovery.
The caller retains immutable program bytes until the request is terminal.

| Grant | Permitted operation |
|---|---|
| `NOR_WRITER_REPLACE_B_KEEP_A` | Erase B or program within B only |
| `NOR_WRITER_REPLACE_A_KEEP_B` | Erase A or program within A only |
| `NOR_WRITER_PROVISION_EMPTY_A` | Program within A only, never erase |

Playback choices are not grants. The writer checks address arithmetic against
the shared [slot map](nor-slot-format.md) before any transfer. It does **not**
discover which slot is active, verify ownership or authorize provisioning.
Phase 9 must resolve both slots, reject ambiguity, handle exact backups and
confirmation, verify an empty pair for first installation, obtain stopped-black
ownership and enforce metadata/image/commit ordering. Never pass a request
that spans into the commit area when staging the payload. A verified program
operation does not by itself establish that a container is bootable.

## Wire contract

`NorWriter_Process` advances at most one asynchronous transport step per pass.
The adapter must retain CS across a pending frame and release it on completion,
failure or synchronous abort (`NULL`). A frame is rebuilt only between transfers;
RX may overwrite TX in place. The owner must use the same device throughout.

1. Poll SR1 (05) until idle. Require WEL clear and no BP bits. Require JEDEC
   `EF 40 17` (9F). Check SR2 (35) for SUS (bit 7) and CMP (bit 6);
   reject either. Refusing any BP field (SR1 bits 4:2) or CMP means TB/SEC
   cannot select a protected range we would write. QE (SR2 bit 1) is not
   array protection; leave the observed value set and use standard SPI.
2. Before programming, read (03) the **entire** requested range and require
   every byte erased. No in-place bit patching. Split on both 256-byte page
   boundaries and the 32-byte transport payload limit. One page can require
   multiple commands, each covering previously unused bytes.
3. For each program chunk (02) or single aligned 4 KiB sector erase (20),
   send WREN (06) and check SR1 again for WEL set, BUSY clear and BP clear.
   Never issue chip erase, lock/unlock or status-register writes.
4. Poll BUSY at most once per tick after a busy response. Require WEL clear,
   check SR2 for suspension and verify the programmed bytes before advancing.
   For erase verify all 4,096 bytes, including the previous commit. Check
   JEDEC again before reporting `NOR_WRITER_VERIFIED` so a disconnected MISO
   reading all ones cannot by itself pass erase verification.

## Deadlines and faults

FV Rev. D §8.7 specifies 3 ms maximum for `tPP` and 200/400 ms for
`tSE` depending on cycling (note 5). Budget for the slower erase case.
These are engineering budgets, not measurements on the board.

| Deadline | Budget | Starts at |
|---|---:|---|
| Frame | 100 ms | First transport step, including command transmission |
| Program BUSY | 10 ms | Completion of program frame, not WREN |
| Erase BUSY / initial idle | 500 ms | End of erase frame / start of operation |
| Entire request | 60 s | Accepted request, including preflight and verification |
| Explicit recovery | 1 s | Recovery request; initial idle limit also applies |

Unsigned tick subtraction tolerates rollover. The BUSY budgets include time
for status transfers and scheduling. Deadline expiry aborts any pending frame;
it **does not** stop a NOR operation. Even a partially transmitted program may
have taken effect when CS rose. Never replay a command on a missing response.

Failures latch and block new requests. Retain exclusive ownership. Explicit
`NorWriter_StartRecovery` only waits for idle, checks identity and suspend,
issues WRDI (04) if WEL remained set, then verifies BUSY and WEL both clear.
Failed recovery keeps the lockout. `NOR_WRITER_RESCAN_REQUIRED` means the bus
can be returned for read-only inspection, **not** that the operation succeeded.
Discard previous grants and rescan before issuing a fresh grant. A reset loses
RAM state; boot must make its own read-only decision. Uncertain commit durability
must be addressed by the update policy, not by rewriting an active slot here.

## Verification

Run `make test`. `Tests/test_nor_writer.c` models CS-delimited commands, enforces
page and sector limits, checks the untouched sector after each test, injects
partial program/erase, BUSY and latch faults, and drops replies after command
execution. It sweeps every reply in a two-chunk program and a sector erase,
including verification. The separate Phase 6 model tests container power cuts.
No physical NOR operation is part of these tests.
