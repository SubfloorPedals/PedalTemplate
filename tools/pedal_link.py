#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Bench tool for the pedal's USB link (design D11, tasks 18.12, 19.10, 20.10).

Talks to the pedal over its CDC serial port: framing, requests, replies.
Needs pyserial (pip install pyserial) for everything except --self-test.

Frame: 0x00 | COBS(type u8 | flags u8 | request_id u16 LE | payload |
crc32 u32 LE) | 0x00. Payloads are JSON, except update.chunk (offset u32 LE,
then the image bytes). A request has a request id above 0 and no flags; its
response has the same type and id and the Response flag (plus the Error flag
for {"error", "message"[, "location"][, "reason", "next_offset"]}).

Examples:
    tools/pedal_link.py /dev/cu.usbmodem1101 info
    tools/pedal_link.py /dev/cu.usbmodem1101 settings-get > settings.json
    tools/pedal_link.py /dev/cu.usbmodem1101 settings-put settings.json
    tools/pedal_link.py /dev/cu.usbmodem1101 controls
    tools/pedal_link.py /dev/cu.usbmodem1101 log -o pedal.log
    tools/pedal_link.py /dev/cu.usbmodem1101 log --previous
    tools/pedal_link.py /dev/cu.usbmodem1101 reboot
    tools/pedal_link.py /dev/cu.usbmodem1101 presets list
    tools/pedal_link.py /dev/cu.usbmodem1101 presets save 1 "Song A"    # the live state
    tools/pedal_link.py /dev/cu.usbmodem1101 presets save 2 "Song B" --file song_b.json
    tools/pedal_link.py /dev/cu.usbmodem1101 presets get 1
    tools/pedal_link.py /dev/cu.usbmodem1101 presets select 1
    tools/pedal_link.py /dev/cu.usbmodem1101 presets delete 2
    tools/pedal_link.py /dev/cu.usbmodem1101 update build/app/passthrough/app.bin 1.0.0
    tools/pedal_link.py /dev/cu.usbmodem1101 update-status
    tools/pedal_link.py /dev/cu.usbmodem1101 update-abort
    tools/pedal_link.py /dev/cu.usbmodem1101 raw 0x40 '{}'
    tools/pedal_link.py --self-test
"""

from __future__ import annotations

import argparse
import hashlib
import itertools
import json
import struct
import sys
import time
import zlib

FLAG_RESPONSE = 0x01
FLAG_ERROR = 0x02
MAX_FRAME_SIZE = 8 * 1024  # decoded: header, payload, CRC
HEADER = struct.Struct("<BBH")

TYPE_HELLO = 0x01
TYPE_INFO = 0x10
TYPE_SETTINGS_GET = 0x20
TYPE_SETTINGS_PUT = 0x21
TYPE_CONTROLS_DESCRIBE = 0x30
TYPE_PRESETS_LIST = 0x40
TYPE_PRESETS_GET = 0x41
TYPE_PRESETS_SAVE = 0x42
TYPE_PRESETS_SELECT = 0x43
TYPE_PRESETS_DELETE = 0x44
TYPE_UPDATE_BEGIN = 0x50
TYPE_UPDATE_CHUNK = 0x51
TYPE_UPDATE_COMMIT = 0x52
TYPE_UPDATE_ABORT = 0x53
TYPE_UPDATE_STATUS = 0x54
TYPE_LOG_GET = 0x60
TYPE_REBOOT = 0x70

HELLO_TIMEOUT = 2.0
REPLY_TIMEOUT = 3.0
COMMIT_TIMEOUT = 15.0  # closes, reads app.bin back and switches the boot state
UPDATE_CHUNK = 4096  # image bytes per update.chunk; the pedal takes up to max_chunk
CHUNK_RETRIES = 3  # resumes at the pedal's next_offset before giving up
REBOOT_TIMEOUT = 60.0  # bootloader, startup and, on trial, the confirmation
TRIAL_POLL_INTERVAL = 2.0


class LinkError(Exception):
    """An error response from the pedal, or no response."""

    def __init__(self, text: str, data: dict | None = None):
        super().__init__(text)
        self.data = data or {}


# --- Framing -------------------------------------------------------------------


def cobs_encode(data: bytes) -> bytes:
    out = bytearray()
    block = bytearray()
    for byte in data:
        if byte == 0:
            out.append(len(block) + 1)
            out += block
            block.clear()
        else:
            block.append(byte)
            if len(block) == 254:
                out.append(255)
                out += block
                block.clear()
    out.append(len(block) + 1)
    out += block
    return bytes(out)


def cobs_decode(data: bytes) -> bytes:
    out = bytearray()
    index = 0
    while index < len(data):
        code = data[index]
        if code == 0:
            raise ValueError("zero byte inside a COBS frame")
        end = index + code
        if end > len(data):
            raise ValueError("COBS block runs past the frame")
        out += data[index + 1 : end]
        index = end
        if code != 255 and index < len(data):
            out.append(0)
    return bytes(out)


def encode_frame(msg_type: int, flags: int, request_id: int, payload: bytes) -> bytes:
    body = HEADER.pack(msg_type, flags, request_id) + payload
    body += struct.pack("<I", zlib.crc32(body) & 0xFFFFFFFF)
    if len(body) > MAX_FRAME_SIZE:
        raise ValueError(f"frame of {len(body)} bytes exceeds {MAX_FRAME_SIZE}")
    return b"\x00" + cobs_encode(body) + b"\x00"


def decode_frame(encoded: bytes) -> tuple[int, int, int, bytes]:
    raw = cobs_decode(encoded)
    if len(raw) < HEADER.size + 4:
        raise ValueError("frame shorter than header and CRC")
    (crc,) = struct.unpack("<I", raw[-4:])
    if zlib.crc32(raw[:-4]) & 0xFFFFFFFF != crc:
        raise ValueError("CRC32 mismatch")
    msg_type, flags, request_id = HEADER.unpack(raw[: HEADER.size])
    return msg_type, flags, request_id, raw[HEADER.size : -4]


def parse_json(payload: bytes):
    # Log chunks may carry bytes that are not UTF-8 (or a character cut at the
    # chunk boundary): surrogateescape keeps them, encode() restores them.
    return json.loads(payload.decode("utf-8", "surrogateescape"))


# --- Link ----------------------------------------------------------------------


class Link:
    def __init__(self, port: str, verbose: bool = False):
        import serial  # pyserial; imported here so --self-test works without it

        self.verbose = verbose
        self.serial = serial.Serial(port, timeout=0.1)
        self.serial.dtr = True  # the pedal sends hello on the rising DTR edge
        self.buffer = bytearray()
        self.ids = itertools.cycle(range(1, 0x10000))
        self.hello = None

    def close(self):
        self.serial.close()

    def frames(self, timeout: float):
        """Yields decoded frames until the timeout passes without a new one."""
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            chunk = self.serial.read(4096)
            if chunk:
                self.buffer += chunk
            while b"\x00" in self.buffer:
                encoded, _, rest = bytes(self.buffer).partition(b"\x00")
                self.buffer = bytearray(rest)
                if not encoded:
                    continue
                try:
                    frame = decode_frame(encoded)
                except ValueError as error:
                    self.log(f"dropped an unreadable frame: {error}")
                    continue
                self.log(f"<- type 0x{frame[0]:02x} flags 0x{frame[1]:02x} id {frame[2]}")
                yield frame
                deadline = time.monotonic() + timeout

    def wait_for_hello(self) -> dict | None:
        # Frames queued before the port opened come first: skip to hello.
        for msg_type, _, request_id, payload in self.frames(HELLO_TIMEOUT):
            if msg_type == TYPE_HELLO and request_id == 0:
                self.hello = parse_json(payload)
                return self.hello
        return None

    def request(self, msg_type: int, body=None, timeout: float = REPLY_TIMEOUT, payload=None):
        """Sends body as JSON (or payload as raw bytes) and returns the JSON reply."""
        request_id = next(self.ids)
        if payload is None:
            payload = json.dumps({} if body is None else body).encode()
        self.log(f"-> type 0x{msg_type:02x} id {request_id}: {payload[:200]!r}")
        self.serial.write(encode_frame(msg_type, 0, request_id, payload))
        for reply_type, flags, reply_id, reply in self.frames(timeout):
            if reply_id != request_id or not flags & FLAG_RESPONSE:
                continue  # hello, or a reply to an earlier request
            data = parse_json(reply)
            if flags & FLAG_ERROR or reply_type != msg_type:
                raise LinkError(describe_error(data), data)
            return data
        raise LinkError(f"no response to request {request_id} within {timeout} s")

    def log(self, text: str):
        if self.verbose:
            print(text, file=sys.stderr)


def describe_error(data: dict) -> str:
    text = f"{data.get('error', '?')}: {data.get('message', '')}"
    location = data.get("location")
    if location:
        text += (
            f" (in {location.get('section', '?')}, line {location.get('line')}, "
            f"column {location.get('column')}: {location.get('reason')})"
        )
    if "reason" in data:
        text += f" [{data['reason']}]"
    if "next_offset" in data:
        text += f" (next offset {data['next_offset']})"
    return text


# --- Commands ------------------------------------------------------------------


def print_json(data):
    json.dump(data, sys.stdout, indent=2, ensure_ascii=False)
    print()


def download_log(link: Link, previous: bool, output: str | None):
    name = "previous" if previous else "current"
    data = bytearray()
    offset = 0
    while True:
        chunk = link.request(TYPE_LOG_GET, {"file": name, "offset": offset})
        piece = chunk["data"].encode("utf-8", "surrogateescape")
        data += piece
        offset += len(piece)
        print(f"\r{offset} / {chunk['size']} bytes", end="", file=sys.stderr)
        if not piece or offset >= chunk["size"]:
            break
    print(file=sys.stderr)
    if output:
        with open(output, "wb") as file:
            file.write(data)
    else:
        sys.stdout.buffer.write(bytes(data))


def read_json_file(name: str):
    source = sys.stdin if name == "-" else open(name, encoding="utf-8")
    with source:
        return json.load(source)


def presets(link: Link, args):
    action = args.action
    if action == "list":
        reply = link.request(TYPE_PRESETS_LIST)
        for preset in reply["presets"]:
            flags = ""
            if preset["active"]:
                flags = " (active, modified)" if preset["modified"] else " (active)"
            print(f"{preset['id']:>5}  {preset['name']}{flags}")
    elif action == "get":
        print_json(link.request(TYPE_PRESETS_GET, {"id": args.id}))
    elif action == "save":
        body = {"id": args.id, "name": args.name}
        if args.file:
            # The shape of settings-get: {"framework": {"controls": ...}, "effect": ...}
            body["settings"] = read_json_file(args.file)
        link.request(TYPE_PRESETS_SAVE, body)
        print("saved", file=sys.stderr)
    elif action == "select":
        link.request(TYPE_PRESETS_SELECT, {"id": args.id})
        print("selected", file=sys.stderr)
    elif action == "delete":
        link.request(TYPE_PRESETS_DELETE, {"id": args.id})
        print("deleted", file=sys.stderr)


def describe_status(status: dict) -> str:
    if "active_slot" not in status:
        return f"no boot state; last result {status.get('last_result')}"
    slots = status.get("slots", {})
    text = (
        f"active slot {status['active_slot']} "
        f"({slots.get(status['active_slot'], {}).get('version', '?')}), "
        f"last result {status['last_result']}"
    )
    if status.get("trial_pending"):
        text += f", on trial ({status.get('attempts_left')} boot attempts left)"
    return text


def send_image(link: Link, image: bytes, version: str, chunk_size: int) -> dict:
    """Streams the image and commits it; returns the commit reply."""
    begin = link.request(
        TYPE_UPDATE_BEGIN,
        {"size": len(image), "sha256": hashlib.sha256(image).hexdigest(), "version": version},
    )
    print(f"writing slot {begin['slot']}", file=sys.stderr)
    chunk_size = max(1, min(chunk_size, begin["max_chunk"]))
    offset = 0
    retries = CHUNK_RETRIES
    while offset < len(image):
        part = image[offset : offset + chunk_size]
        try:
            reply = link.request(TYPE_UPDATE_CHUNK, payload=struct.pack("<I", offset) + part)
        except LinkError as error:
            # A rejected offset or a lost reply: resume where the pedal stands.
            if retries == 0:
                raise
            retries -= 1
            if "next_offset" in error.data:
                offset = error.data["next_offset"]
            else:
                session = link.request(TYPE_UPDATE_STATUS).get("session")
                if session is None:
                    raise  # the session ended
                offset = session["received"]
            link.log(f"resuming at {offset}: {error}")
            continue
        offset = reply["next_offset"]
        retries = CHUNK_RETRIES
        print(f"\r{offset} / {len(image)} bytes", end="", file=sys.stderr)
    print(file=sys.stderr)
    return link.request(TYPE_UPDATE_COMMIT, timeout=COMMIT_TIMEOUT)


def wait_after_update(port: str, verbose: bool, slot: str) -> bool:
    """Reconnects after the reboot and waits until the trial ends."""
    import serial  # pyserial

    deadline = time.monotonic() + REBOOT_TIMEOUT
    time.sleep(1.0)  # the pedal flushes, fades to bypass and resets
    while time.monotonic() < deadline:
        try:
            link = Link(port, verbose=verbose)
        except serial.SerialException:
            time.sleep(0.5)  # not enumerated yet
            continue
        try:
            if link.wait_for_hello() is None:
                continue
            status = link.request(TYPE_UPDATE_STATUS)
            print(describe_status(status), file=sys.stderr)
            if not status.get("trial_pending"):
                return status.get("active_slot") == slot and status["last_result"] == "confirmed"
            time.sleep(TRIAL_POLL_INTERVAL)
        except (LinkError, serial.SerialException):
            pass  # a reset during the trial: reconnect
        finally:
            link.close()
    print("the pedal did not finish its trial in time", file=sys.stderr)
    return False


def update(link: Link, args) -> int:
    with open(args.image, "rb") as file:
        image = file.read()
    try:
        commit = send_image(link, image, args.version, args.chunk)
    except (LinkError, KeyboardInterrupt):
        try:
            link.request(TYPE_UPDATE_ABORT)  # leaves the boot state as it was
        except LinkError:
            pass
        raise
    print(
        f"slot {commit['slot']} verified (CRC32 {commit['crc32']}, version {commit['version']}), "
        "rebooting",
        file=sys.stderr,
    )
    if args.no_wait:
        return 0
    link.close()
    if wait_after_update(args.port, args.verbose, commit["slot"]):
        print("update confirmed", file=sys.stderr)
        return 0
    return 1


def run(args) -> int:
    link = Link(args.port, verbose=args.verbose)
    try:
        hello = link.wait_for_hello()
        if hello is None:
            print("no hello from the pedal (port already open elsewhere?)", file=sys.stderr)
        else:
            print(
                f"pedal {hello.get('device_id')}, protocol {hello.get('protocol')}",
                file=sys.stderr,
            )
        if args.command == "hello":
            return 0 if hello is not None else 1
        if args.command == "info":
            print_json(link.request(TYPE_INFO))
        elif args.command == "settings-get":
            print_json(link.request(TYPE_SETTINGS_GET))
        elif args.command == "settings-put":
            link.request(TYPE_SETTINGS_PUT, read_json_file(args.file))
            print("applied", file=sys.stderr)
        elif args.command == "controls":
            print_json(link.request(TYPE_CONTROLS_DESCRIBE))
        elif args.command == "log":
            download_log(link, args.previous, args.output)
        elif args.command == "reboot":
            link.request(TYPE_REBOOT)
            print("rebooting", file=sys.stderr)
        elif args.command == "presets":
            presets(link, args)
        elif args.command == "update":
            return update(link, args)
        elif args.command == "update-status":
            status = link.request(TYPE_UPDATE_STATUS)
            print(describe_status(status), file=sys.stderr)
            print_json(status)
        elif args.command == "update-abort":
            link.request(TYPE_UPDATE_ABORT)
            print("aborted", file=sys.stderr)
        elif args.command == "raw":
            print_json(link.request(int(args.type, 0), json.loads(args.body)))
        return 0
    except LinkError as error:
        print(f"error: {error}", file=sys.stderr)
        return 1
    finally:
        link.close()


def self_test() -> int:
    for sample in (b"", b"\x00", b"\x11\x00\x22", bytes(range(1, 256)) * 3, bytes(600)):
        assert cobs_decode(cobs_encode(sample)) == sample, sample[:16]
    frame = encode_frame(TYPE_INFO, 0, 7, b'{"a":1}')
    assert frame[0] == 0 and frame[-1] == 0 and b"\x00" not in frame[1:-1]
    assert decode_frame(frame[1:-1]) == (TYPE_INFO, 0, 7, b'{"a":1}')
    corrupted = bytearray(frame[1:-1])
    corrupted[3] ^= 0x01
    try:
        decode_frame(bytes(corrupted))
    except ValueError:
        pass
    else:
        raise AssertionError("corrupted frame accepted")
    assert zlib.crc32(b"123456789") == 0xCBF43926  # the CRC of core/src/crc32.cpp
    chunk = struct.pack("<I", 0x01020304) + bytes(range(256)) * 16
    framed = encode_frame(TYPE_UPDATE_CHUNK, 0, 9, chunk)
    assert b"\x00" not in framed[1:-1] and decode_frame(framed[1:-1])[3] == chunk
    print("self-test passed")
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--self-test", action="store_true", help="check the framing offline")
    parser.add_argument("-v", "--verbose", action="store_true", help="trace frames on stderr")
    parser.add_argument("port", nargs="?", help="serial port of the pedal")
    commands = parser.add_subparsers(dest="command")
    commands.add_parser("hello", help="wait for the hello frame")
    commands.add_parser("info", help="device information")
    commands.add_parser("settings-get", help="live settings (framework and effect)")
    put = commands.add_parser("settings-put", help="apply settings from a JSON file")
    put.add_argument("file", help="JSON file, - for stdin")
    commands.add_parser("controls", help="control declarations and values")
    log = commands.add_parser("log", help="download the log file")
    log.add_argument("--previous", action="store_true", help="the previous log file")
    log.add_argument("-o", "--output", help="write to a file instead of stdout")
    commands.add_parser("reboot", help="save settings and reboot")
    preset_parser = commands.add_parser("presets", help="list, get, save, select, delete")
    preset_actions = preset_parser.add_subparsers(dest="action", required=True)
    preset_actions.add_parser("list", help="id, name, active, modified")
    for action in ("get", "select", "delete"):
        preset_actions.add_parser(action, help=f"{action} a preset").add_argument("id", type=int)
    save = preset_actions.add_parser("save", help="save the live state or a JSON file")
    save.add_argument("id", type=int)
    save.add_argument("name")
    save.add_argument("--file", help="settings JSON (settings-get shape), - for stdin")
    upd = commands.add_parser("update", help="write an app.bin to the inactive slot and reboot")
    upd.add_argument("image", help="app.bin")
    upd.add_argument("version", help="version stored in the boot state, major.minor.patch")
    upd.add_argument("--chunk", type=int, default=UPDATE_CHUNK, help="bytes per chunk")
    upd.add_argument("--no-wait", action="store_true", help="do not wait for the trial")
    commands.add_parser("update-status", help="slots, versions, trial, last result")
    commands.add_parser("update-abort", help="abort a running update session")
    raw = commands.add_parser("raw", help="send any request type")
    raw.add_argument("type", help="message type, e.g. 0x40")
    raw.add_argument("body", nargs="?", default="{}", help="JSON body")
    args = parser.parse_args()

    if args.self_test:
        return self_test()
    if not args.port or not args.command:
        parser.error("a port and a command are needed")
    return run(args)


if __name__ == "__main__":
    sys.exit(main())
