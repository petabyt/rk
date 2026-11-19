#!/usr/bin/env python3
"""RAM-load an RK3588 Mask ROM device through a remote USB/IP server.

Implements only USB/IP import and synchronous endpoint-zero OUT submissions.
Does not support flashing, other Rockchip devices, or USB/IP isochronous URBs.
"""
import argparse
import binascii
import socket
import struct
import sys
import time
from pathlib import Path

VERSION = 0x0111
OP_REQ_IMPORT = 0x8003
OP_REP_IMPORT = 0x0003
USBIP_CMD_SUBMIT = 1
USBIP_RET_SUBMIT = 3


def recv_exact(sock, count):
    parts = bytearray()
    while len(parts) < count:
        chunk = sock.recv(count - len(parts))
        if not chunk:
            raise ConnectionError("USB/IP connection closed unexpectedly")
        parts.extend(chunk)
    return bytes(parts)


def import_device(sock, busid):
    name = busid.encode("ascii")
    if not name or len(name) >= 32:
        raise ValueError("bus ID must be 1 to 31 ASCII bytes")
    sock.sendall(struct.pack("!HHI32s", VERSION, OP_REQ_IMPORT, 0, name))
    version, code, status = struct.unpack("!HHI", recv_exact(sock, 8))
    if (version, code, status) != (VERSION, OP_REP_IMPORT, 0):
        raise RuntimeError(f"USB/IP import failed: version={version:#x}, "
                           f"code={code:#x}, status={status}")
    descriptor = recv_exact(sock, 312)
    actual_busid = descriptor[256:288].split(b"\0", 1)[0].decode("ascii")
    busnum, devnum, speed, vendor, product, release = struct.unpack_from(
        "!IIIHHH", descriptor, 288)
    if actual_busid != busid or (vendor, product) != (0x2207, 0x350b):
        raise RuntimeError(f"refusing unexpected device {actual_busid} "
                           f"{vendor:04x}:{product:04x}")
    print(f"Imported {actual_busid} {vendor:04x}:{product:04x} "
          f"(bus {busnum}, device {devnum}, speed {speed})", flush=True)
    return (busnum << 16) | devnum


def control_out(sock, devid, sequence, request_index, data):
    # USB/IP fields are network endian; USB setup packet fields are little endian.
    setup = struct.pack("<BBHHH", 0x40, 0x0c, 0, request_index, len(data))
    header = struct.pack("!10I8s", USBIP_CMD_SUBMIT, sequence, devid,
                         0, 0, 0, len(data), 0, 0, 0, setup)
    sock.sendall(header + data)
    reply = recv_exact(sock, 48)
    command, seq, _, _, _, status, actual = struct.unpack_from("!IIIIIii", reply)
    if command != USBIP_RET_SUBMIT or seq != sequence:
        raise RuntimeError(f"unexpected USB/IP completion: command={command}, seq={seq}")
    if status != 0 or actual != len(data):
        raise RuntimeError(f"control transfer {sequence} failed: "
                           f"status={status}, actual={actual}, expected={len(data)}")


def probe_descriptor(sock, devid):
    setup = struct.pack("<BBHHH", 0x80, 6, 0x0100, 0, 18)
    sock.sendall(struct.pack("!10I8s", USBIP_CMD_SUBMIT, 1, devid,
                            1, 0, 0, 18, 0, 0, 0, setup))
    reply = recv_exact(sock, 48)
    command, seq, _, _, _, status, actual = struct.unpack_from("!IIIIIii", reply)
    if command != USBIP_RET_SUBMIT or seq != 1 or status or actual != 18:
        raise RuntimeError(f"descriptor request failed: cmd={command}, seq={seq}, "
                           f"status={status}, actual={actual}")
    descriptor = recv_exact(sock, actual)
    vendor, product = struct.unpack_from("<HH", descriptor, 8)
    if (vendor, product) != (0x2207, 0x350b):
        raise RuntimeError(f"unexpected USB descriptor {vendor:04x}:{product:04x}")
    print(f"GET_DESCRIPTOR successful: {vendor:04x}:{product:04x}", flush=True)


def send_blob(sock, devid, seq, index, path):
    data = Path(path).read_bytes()
    print(f"Sending {path} ({len(data)} bytes), request {index:#x}", flush=True)
    crc = 0xffff
    for pos in range(0, len(data) + 1, 4096):
        chunk = data[pos:pos + 4096]
        crc = binascii.crc_hqx(chunk, crc)
        if len(chunk) < 4096:
            chunk += struct.pack(">H", crc)
        seq += 1
        control_out(sock, devid, seq, index, chunk)
        if pos + 4096 > len(data):
            break
    return seq


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--host", required=True)
    parser.add_argument("--port", type=int, default=3240)
    parser.add_argument("--busid", required=True)
    parser.add_argument("--ddr")
    parser.add_argument("--os")
    parser.add_argument("--first-only", action="store_true",
                        help="send only the first-stage image")
    parser.add_argument("--probe", action="store_true",
                        help="only read the USB device descriptor")
    args = parser.parse_args()
    if args.probe and (args.ddr or args.os or args.first_only):
        parser.error("--probe cannot be combined with --ddr/--os")
    if not args.probe and (not args.ddr or (not args.first_only and not args.os)):
        parser.error("--ddr and --os are required unless --probe or --first-only is used")
    if args.first_only and args.os:
        parser.error("--first-only cannot be combined with --os")
    # Read both paths before importing or touching the device.
    paths = () if args.probe else ((args.ddr,) if args.first_only else (args.ddr, args.os))
    for path in paths:
        if not Path(path).is_file():
            parser.error(f"file not found: {path}")
    with socket.create_connection((args.host, args.port), timeout=30) as sock:
        devid = import_device(sock, args.busid)
        if args.probe:
            probe_descriptor(sock, devid)
            return
        seq = send_blob(sock, devid, 0, 0x471, args.ddr)
        if args.first_only:
            print("First-stage transfer acknowledged; verify execution on UART/display.",
                  flush=True)
            return
        time.sleep(0.01)
        send_blob(sock, devid, seq, 0x472, args.os)
        print("Both transfers acknowledged; use UART/display to verify execution.",
              flush=True)


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, RuntimeError, ConnectionError) as exc:
        print(f"usbip-maskrom: {exc}", file=sys.stderr)
        sys.exit(1)
