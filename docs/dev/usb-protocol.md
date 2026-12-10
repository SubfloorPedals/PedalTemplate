# USB protocol

This document describes how a companion app talks to the pedal over USB: the
framing, the device identity and every message with its payload and errors.
Protocol version: **1**.

The implementation is `core/include/pedal/link.h` (dispatcher),
`core/include/pedal/frame.h` and `cobs.h` (framing). The bench tool
[`tools/pedal_link.py`](../../tools/pedal_link.py) is a working Python client
for every message; `tools/pedal_link.py --self-test` checks its framing
offline. Background and design decisions: D5, D11 and D14 in
`openspec/changes/add-pedal-firmware-template/design.md`.

## Transport

The pedal is a USB CDC ACM device (a virtual serial port) on the Pi's USB data
port:
- `/dev/cu.usbmodem*` on macOS;
- `/dev/ttyACM*` on Linux;
- a COM port on Windows.

Baud rate, parity and stop bits are ignored.

During development every pedal uses the pid.codes test IDs VID `0x1209`,
PID `0x0001`. Shipped pedals use their own product ID
([licensing](licensing.md#usb-vendor-and-product-ids)). Don't use the USB IDs to
tell pedal types apart; use the device ID.

**Opening the port.** The host must assert DTR, which most serial libraries do
when they open the port. On each rising DTR edge the pedal does three things:
1. It resets its frame decoder.
2. It drops replies still queued for the previous connection.
3. It sends a `hello` frame.

Bytes that were already on their way may still arrive before `hello`, so a
client discards everything until it sees `hello`.

## Framing

Every frame on the wire, in either direction:

```
0x00 | COBS( type u8 | flags u8 | request_id u16 | payload | crc32 u32 ) | 0x00
```

- **Byte order.** Little endian for `request_id` and `crc32`.
- **COBS** (Consistent Overhead Byte Stuffing) removes all zero bytes, so
  `0x00` only delimits frames. Both sides send a leading delimiter, so garbage
  on the line costs at most one rejected frame. Empty frames between
  delimiters are ignored.
- **CRC32** is CRC-32/ISO-HDLC, the one zlib's `crc32` computes, over header
  and payload.
- **Size.** At most 8192 bytes decoded (header, payload and CRC), so a payload
  is at most **8184 bytes**.
- **Payload.** UTF-8 JSON, except `update.chunk` (binary, below). Send `{}`
  for a request without parameters.

**Header fields.**

| Field | Meaning |
|---|---|
| `type` | Message type (table below) |
| `flags` | Bit 0 Response, bit 1 Error; a request has no flags |
| `request_id` | Chosen by the host, 1–65535; echoed in the response. 0 is reserved for unsolicited messages (`hello`) |

**Requests and responses.**
- Every request gets exactly one response, with the same type and request id
  and the Response flag set.
- An error response has the Error flag too, and an error payload (see
  [Errors](#errors)).
- Requests are handled in order, one at a time. A client may pipeline them,
  but simplest is to wait for each response.

**Rejected frames.**
- **Unreadable header.** If the pedal cannot read the header (bad CRC, broken
  COBS, too short), it can only answer when at least the header arrived. It
  then sends an error with that request id; if the type itself was unreadable,
  the response has type 0x00.
- **Oversized frame.** It is answered with `too_large` at its closing
  delimiter.

**Flow control.** The pedal processes a request only when it has room to queue
the reply. Until then incoming bytes wait in an 8 KiB USB buffer, and USB flow
control holds back the rest.

## Device identity

Every pedal type has a **64-bit device ID**: the upper 32 bits are the vendor,
the lower 32 bits the device type. It comes from the effect's `kDeviceId`.
- **Vendor 0** marks development builds.
- **Format.** It always travels as a string of `0x` plus 16 lowercase hex
  digits, for example `"0x0000000000000001"`. JSON numbers above 2^53 lose
  precision in JavaScript and other parsers that use doubles.
- **Where it appears.** The pedal announces it unsolicited in `hello` and
  repeats it in `info`. An app can identify a pedal by listening for `hello`,
  without probing every serial port.

## Message types

| Type | Name | Request payload | Response payload |
|---|---|---|---|
| 0x01 | `hello` | (sent by the pedal, request id 0) | |
| 0x10 | `info` | `{}` | device information |
| 0x20 | `settings.get` | `{}` | live settings |
| 0x21 | `settings.put` | settings | `{}` |
| 0x30 | `controls.describe` | `{}` | control declarations and values |
| 0x40 | `presets.list` | `{}` | preset summaries |
| 0x41 | `presets.get` | `{"id"}` | one preset |
| 0x42 | `presets.save` | `{"id", "name"[, "settings"]}` | `{}` |
| 0x43 | `presets.select` | `{"id"}` | `{}` |
| 0x44 | `presets.delete` | `{"id"}` | `{}` |
| 0x50 | `update.begin` | `{"size", "sha256", "version"}` | `{"slot", "max_chunk"}` |
| 0x51 | `update.chunk` | binary: offset + bytes | `{"next_offset"}` |
| 0x52 | `update.commit` | `{}` | slot, size, CRC32, version |
| 0x53 | `update.abort` | `{}` | `{}` |
| 0x54 | `update.status` | `{}` | slots, trial, last result |
| 0x60 | `log.get` | `{"file", "offset"}` | a log chunk |
| 0x70 | `reboot` | `{}` | `{}` |

An unknown type gets the error `unsupported`. Link messages use snake_case
keys. The settings sections keep the keys of the stored settings document
(camelCase in `framework`, the effect's member names in `effect`).

### hello (0x01)

Sent by the pedal when the host opens the port.

```json
{"device_id": "0x0000000000000001", "protocol": 1}
```

### info (0x10)

```json
{
  "device_id": "0x0000000000000001",
  "framework_version": "0.1.0",
  "protocol": 1,
  "effect": {"name": "passthrough", "version": "1.0.0"},
  "active_slot": "A",
  "settings_schema": 1
}
```

- **`effect`.** The effect's optional name and version; without them,
  `"effect"` and `"0.0.0"`.
- **`active_slot`** is `A` or `B`, the slot this firmware runs from. It is
  missing when the SD card is unreadable.
- **`settings_schema`** is the effect's current settings schema.

### settings.get (0x20) and settings.put (0x21)

`settings.get` returns the live settings:

```json
{
  "framework": {
    "bypass": {"powerOn": "last", "engaged": true},
    "controls": {"rate": 4.0, "boost": 0}
  },
  "effect": {"schema": 1, "depth": 0.5, "rateHz": 4.0}
}
```

**The sections.**
- **`framework.bypass.powerOn`** picks the state at power-on: `last` (the
  state saved last), `bypassed` or `engaged`. `engaged` is the state at the
  last save.
- **`framework.controls`** maps control ids to values.
- **`effect`** is the effect's settings section, with its `schema`.

`settings.put` takes the same shape. Presets are not part of it (use
`presets.*`).

**How the pedal reads it.**
- **Tolerant reading.** Missing keys keep their defaults, and unknown keys are
  ignored.
- **Effect section.** It is checked against the effect's settings type. If it
  does not read, the reply is `invalid` with a `location`, and nothing
  changes.
- **Control values** are clamped to their declared range rather than
  rejected.

**On success.** The new effect settings apply from the next audio block. The
controls take their values: potentiometers follow the pickup rule, and level
switches keep their contact position. The document is saved within about 2 s.
If a preset is active, it is marked modified.

### controls.describe (0x30)

```json
{"controls": [
  {"id": "rate", "name": "Rate", "type": "encoder",
   "min": 0.5, "max": 10.0, "step": 0.1, "default_value": 4.0, "value": 4.0},
  {"id": "boost", "name": "Boost", "type": "switch", "mode": "toggle",
   "min": 0, "max": 1, "step": 1, "default_value": 0, "value": 0}
]}
```

- **Order.** Controls appear in declaration order.
- **`type`** is `switch`, `encoder` or `potentiometer`.
- **`mode`** appears for switches only: `toggle` or `level`.
- **`step`** 0 means continuous.

### Presets (0x40–0x44)

A preset is a named snapshot of the control values and the effect section.
There are at most 32. The whole settings document, presets included, is at
most 64 KiB.

**`presets.list`** returns the presets:

```json
{"presets": [{"id": 1, "name": "Song A", "active": true, "modified": false},
             {"id": 2, "name": "Song B", "active": false, "modified": false}]}
```

- **`active`** marks the preset selected last.
- **`modified`** is true only for the active preset, when the live state
  changed after its selection.

**`presets.get {"id": 1}`** returns one preset:

```json
{"id": 1, "name": "Song A",
 "controls": {"rate": 6.0, "boost": 1},
 "effect": {"schema": 1, "depth": 0.8, "rateHz": 6.0}}
```

**`presets.save {"id": 3, "name": "Song C"}`** stores the live state as
preset 3.
- **Explicit content.** With `"settings": {"framework": {"controls": {...}},
  "effect": {...}}` (the shape of `settings.get`), the pedal stores that
  instead. It validates the body like `settings.put`.
- **Replace or add.** An existing id is replaced; a new id is appended.
- **Active preset.** Saving does not select the preset. Saving the live state
  over the active preset clears its `modified` flag.
- **Names** are 1 to 64 bytes.

**`presets.select {"id": 1}`** makes the preset the live state:
- The effect settings apply at the next audio block.
- Encoders and toggles jump to the preset's values.
- Potentiometers keep the preset's value until the knob moves.
- If the effect refuses the preset's settings, nothing changes.

**`presets.delete {"id": 2}`** removes the preset. Deleting the active preset
keeps the live state.

Preset errors:
- `invalid`: a missing `id`, a bad name, or a full list;
- `not_found`: an unknown id;
- `too_large`: the document would exceed 64 KiB.

### Firmware update (0x50–0x54)

An update writes a new `app.bin` into the inactive slot. Only after the image
has been verified does the pedal switch the boot state and reboot. The new
firmware then runs on trial: it confirms itself after 10 s of healthy audio.
If it fails three times, the bootloader returns to the previous slot.

```mermaid
sequenceDiagram
    participant H as Host
    participant P as Pedal
    H->>P: update.begin {size, sha256, version}
    Note over P: bypass, open app.bin on the inactive slot
    P-->>H: {"slot": "B", "max_chunk": 8180}
    loop until all bytes are sent
        H->>P: update.chunk (offset, bytes)
        P-->>H: {"next_offset": n}
    end
    H->>P: update.commit {}
    Note over P: read back, compare SHA-256, switch the boot state
    P-->>H: {"slot", "size", "crc32", "version", "reboot": true}
    Note over P: reboots, runs on trial, confirms after 10 s of healthy audio
    H->>P: update.status {} (after the new hello)
    P-->>H: {"last_result": "confirmed", ...}
```

| Step | Request | Response |
|---|---|---|
| 1 | `update.begin {"size": 865280, "sha256": "<64 hex digits>", "version": "1.2.0"}` | `{"slot": "B", "max_chunk": 8180}` |
| 2 | `update.chunk` (repeated) | `{"next_offset": n}` |
| 3 | `update.commit {}` | `{"slot": "B", "size": 865280, "crc32": "0x1a2b3c4d", "version": "1.2.0", "reboot": true}` |

**`update.begin`.**
- **`size`** is 1 byte to 4 MiB (`KERNEL_MAX_SIZE`).
- **`sha256`** is the digest of the whole image, in hex (either case).
- **`version`** is `major.minor.patch` (0–255, 0–255, 0–65535). It is
  informational.

The pedal switches to bypass before it answers and stays there during the
session.

**`update.chunk`** is binary:

```
offset u32 (little endian) | image bytes (1 to max_chunk)
```

- **Order.** Chunks must arrive in order: `offset` must equal the
  `next_offset` of the previous reply (0 at first).
- **Chunk size.** The bench tool sends 4 KiB chunks.

**`update.commit`.** The pedal closes the file, reads it back, and compares the
SHA-256. On a match it writes the boot-state switch and answers. It then
reboots on its own once the reply is sent, which takes a few seconds; allow
about 15 s for the reply. After the reboot, poll `update.status` until
`last_result` is `confirmed` or `rolled_back`.

**`update.abort`** ends the session and discards the partial image.

**Session end.** A session also ends when:
- the port closes (DTR drops) or is reopened;
- 30 s pass without a request.

An ended session discards the partial image and never touches the boot
state. The pedal returns to the bypass state it had before.

**Resuming.** Errors that leave the session running carry `next_offset`:
`already_active`, `unexpected_offset`, `past_end`, `incomplete`. A client
that lost a reply continues from there, or reads `session.received` from
`update.status`.

**`update.status`**:

```json
{
  "active_slot": "B",
  "previous_slot": "A",
  "trial_pending": false,
  "last_result": "confirmed",
  "slots": {"A": {"size": 859280, "crc32": "0x...", "version": "1.1.0"},
            "B": {"size": 865280, "crc32": "0x...", "version": "1.2.0"}},
  "session": {"slot": "B", "received": 40960, "size": 865280}
}
```

- **`attempts_left`** appears while a trial is pending.
- **`session`** appears only while an update runs.
- **Missing boot state.** Without a valid boot state on the card, the
  boot-state keys are missing.

`last_result` values:
- The last session of this run: `switched`, `aborted`, `link_lost`,
  `timed_out`, `verify_failed` or `storage_failed`.
- Without one, the boot state decides: `trial` (pending), `confirmed`,
  `rolled_back`, or `none`.

Update errors carry a `reason` next to `error`:

| `reason` | `error` | Meaning |
|---|---|---|
| `already_active` | `conflict` | A session already runs |
| `reboot_pending` | `conflict` | An update was committed; the pedal is about to reboot |
| `trial_pending` | `conflict` | This firmware is itself on trial; the other slot is the rollback target |
| `no_session` | `conflict` | Chunk, commit or abort without `update.begin` |
| `invalid_size` | `invalid` | Size 0 or above 4 MiB |
| `unexpected_offset` | `invalid` | Chunk not at `next_offset` |
| `past_end` | `invalid` | Chunk beyond the announced size |
| `incomplete` | `invalid` | Commit before all bytes arrived |
| `verify_failed` | `failed` | Read-back SHA-256 differs; the session ends |
| `storage` | `failed` | SD card write or read failed; the session ends |
| `unavailable` | `failed` | The boot partition is unusable |

An `update.begin` body that is not JSON gets `malformed`. A missing key, a
bad digest or a bad version gets `invalid`; neither carries a `reason`. A
chunk shorter than its 4-byte offset is `invalid` too.

### log.get (0x60)

```json
request:  {"file": "current", "offset": 0}
response: {"file": "current", "offset": 0, "size": 18234, "data": "..."}
```

- **`file`** is `current` (`pedal.log`) or `previous` (`pedal.1.log`, the file
  before the last rotation at 1 MiB).
- **`data`** holds up to 1 KiB of the file from `offset`, as a JSON string,
  with control characters escaped.
- **`size`** is the file's current size. Read until `offset` reaches it.
- **Missing file.** It reads as size 0.
- **Start of a download.** A request at offset 0 of the current file first
  writes the pending in-memory log to the card.

### reboot (0x70)

Answers `{}`. The pedal then switches to bypass, saves pending settings and
the log, and restarts. The port disappears and comes back after the boot,
with a new `hello`.

## Errors

```json
{"error": "invalid", "message": "settings.put: effect settings not readable",
 "location": {"section": "effect", "offset": 12, "line": 1, "column": 13, "reason": "expected_comma"}}
```

| `error` | Meaning |
|---|---|
| `unsupported` | Unknown message type |
| `malformed` | Unreadable frame or request: bad CRC or COBS, flags or request id 0 on a request, a body that does not parse as the request's JSON (with `location`) |
| `invalid` | A request the pedal understood but refuses: settings that do not read (with `location`), bad preset fields, bad update parameters |
| `too_large` | Frame or response above 8184 payload bytes, or a settings document above 64 KiB |
| `not_found` | Unknown preset id |
| `conflict` | An update request that does not fit the session state |
| `failed` | The pedal could not carry it out (storage, effect refused the settings) |

**`location`** comes with settings errors and unreadable request bodies:
- **`section`** names the part that failed: `settings` (the whole request
  body), `effect` (the effect object), or `request` (any other body).
- **`offset`, `line` and `column`** count within that section.
- **`reason`** is the JSON parser's error name.

Update errors add `reason` and, where the session continues, `next_offset`
(see above).

## Example exchange

Frames as `type flags request_id payload` (hex, request id little endian),
each COBS-encoded between `0x00` delimiters with its CRC32:

```mermaid
sequenceDiagram
    participant H as Host
    participant P as Pedal
    H->>P: open the port (DTR set)
    P-->>H: 01 00 0000 {"device_id":"0x0000000000000001","protocol":1}
    Note over P: hello: unsolicited, request id 0
    H->>P: 10 00 0100 {}
    Note over H: info request, request id 1
    P-->>H: 10 01 0100 {"device_id":"0x0000000000000001",...}
    Note over P: Response flag set, same type and id
```
