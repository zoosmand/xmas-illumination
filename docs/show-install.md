# XMUP show installation 1 — disposable host model only (#163)

This general protocol has no CLI, firmware capability or hardware permission.
The separate [controlled profile](show-provision.md) uses a subset with a
different capability, one fixed image and no replacement. Use [transfer 1](show-transfer.md) framing, N, K, F, ordered
DATA and FINISH unchanged. Require both capability bits 08 and 10 hex in
fresh INFO **before** sending anything else. This extension replaces BEGIN
only for an installation. Ordinary staging cannot be upgraded.

All fields little endian. Mode byte 0 = replace, 1 = explicitly provision.
T = K, mode, old winner side byte, old generation u32, CRC32/ISO-HDLC of
its entire [bank](show-bank-format.md) u32, F. For provisioning only use
FF, 0, 0 for absent winner; install A generation 1 without erasing. Otherwise
write the opposite side at generation + 1 modulo 2^32. No ambiguous, damaged,
unknown or playing target. A blank peer needs no erase.

| Request hex | Payload | Success hex | Payload |
|---|---|---|---|
|24 OPEN|N, show, F, mode|A4|N, T after pair audit|
|25 SAVE|K, bank offset u16|A5|K, offset, 32 bytes|
|26 CONFIRM|T|A6|T after verification and restart|

After STAGED, replacement requires all 256 SAVE responses in order from zero.
Validate the committed record and persist it exclusively (file and directory
fsync, reopen and compare) before sending CONFIRM. Provisioning forbids SAVE.
The device checks coverage and T; it cannot prove host durability. Neither
CRC nor session identity authenticates an operator. One outstanding request,
no retries. Allow 10 s for OPEN, then the original 10 s stage lease including
backup and acceptance of CONFIRM; 15 s for completion including rescan. Other
request limits as in transfer 1. Errors as there, plus 14 unsafe target or
failed installation, 15 mismatched confirmation. On uncertainty disconnect,
inspect media independently; never replay a mutation.

Independent frames (struct and zlib, minimum fixture, epoch 2, sequence 5,
show 8 blank, intervening DATA and FINISH omitted):

```text
584d555001240510000102030405060708080010026a320001db1b42a7
584d555001a4052100010203040506070801000000020000000801ff00000000000000000010026a3200ee6618c8
584d5550012605190001000000020000000801ff00000000000000000010026a3200e09d40f9
584d555001a605190001000000020000000801ff00000000000000000010026a32004ee02214
```

Replacement, same K, sequence 6, first SAVE of the mixed fixture from A42:

```
584d55500125060b000100000002000000080000953198be
584d555001a5062b000100000002000000080000584d4153020102142800040004e79ff718000900210007000212345604053412062fb3b3
```

## Model and limits

Use `make test` or build `build/Tests/test_show_library` and run
`python3 Tests/test_show_transfer.py`. With its injected transport, call
`UploadClient.install_show(id, image, path)` for replacement (new file
in an existing directory) or `install_show(id, image, provision=True)`
for first use. Client timeouts can shorten the protocol limits. Rejection
before confirmation leaves the current selection running; abandon the
connection or allow the session to expire.

[The simulator](../Tests/show_install_sim.c) keeps one request latched
through each audit or confirmation. It reuses the candidate, pauses through
completed black and the normal hold, and rereads the pair in 32-byte steps.
Compare both raw headers as well as running bank CRCs: a valid header
including its own CRC has constant CRC residue. Require every originally
blank byte of a blank bank to remain FF. The exclusive view must not change.

The simulated gate independently selects the inactive bank and consumes
ordered metadata then image erases, with a blank check after each. Program
one aligned slot per pass, skipping erased data. Verify the entire uncommitted
record, then program DONE alone. Read back, rescan, and restart the original
boot or library entry, not the installed show. Disconnect or failure with
a grant outstanding locks out further installation in that process.
Legacy storage commands remain unsupported on this test transport.

Erases are atomic array operations, not SPI or timing models. The
[bank tests](show-bank-format.md) separately exercise partial mutations.
Real protection, busy/idle handling, loss of power, restoration, stack and
DMA margins remain unqualified. No hardware use is authorized.
