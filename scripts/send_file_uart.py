#!/usr/bin/env python3
"""Send a file to EnergOS over the FILE UART transfer protocol."""

import argparse
import os
from pathlib import Path
import sys
import zlib

BEGIN = 0xAB
ACK = 0xAC
NACK = 0xAD
MAX_FILENAME_LENGTH = 0xFF
MAX_FILE_SIZE = 0xFFFFFFFF


class TransferError(Exception):
    """Raised when the device rejects or fails a transfer."""


def _read_exact(port, size, description="data"):
    result = bytearray()
    while len(result) < size:
        part = port.read(size - len(result))
        if not part:
            raise TimeoutError(f"timed out waiting for {description}")
        result.extend(part)
    return bytes(result)


def _write_all(port, data):
    written = 0
    while written < len(data):
        count = port.write(data[written:])
        if not count:
            raise TimeoutError("serial port stopped accepting data")
        written += count
    port.flush()


def _clear_serial_buffers(port):
    reset_input = getattr(port, "reset_input_buffer", None)
    reset_output = getattr(port, "reset_output_buffer", None)
    if reset_input is not None:
        reset_input()
    if reset_output is not None:
        reset_output()


def _expect_ack(port, phase):
    while True:
        response = _read_exact(port, 1, f"{phase} acknowledgement")[0]
        if response == ACK:
            return
        if response == NACK:
            raise TransferError(f"device rejected {phase}")
        if response == BEGIN:
            continue
        raise TransferError(
            f"unexpected response 0x{response:02x} during {phase}"
        )


def _encode_filename(name):
    encoded = name.encode("utf-8")
    if (
        not encoded
        or len(encoded) > MAX_FILENAME_LENGTH
        or name in (".", "..")
        or "/" in name
        or "\\" in name
        or any(ord(char) < 0x20 or ord(char) == 0x7F for char in name)
    ):
        raise ValueError("destination name must be a valid single filename")
    return encoded


def send_file(port, source, remote_name=None, chunk_retries=3):
    """Send source to an already-open serial port using the EnergOS protocol."""
    source = Path(source)
    if chunk_retries < 0:
        raise ValueError("chunk_retries must be non-negative")

    filename = _encode_filename(
        remote_name if remote_name is not None else source.name
    )
    with source.open("rb") as file:
        size = os.fstat(file.fileno()).st_size
        if size == 0:
            raise ValueError("empty files are not supported by the receiver")
        if size > MAX_FILE_SIZE:
            raise ValueError("file is too large for the 32-bit transfer size")

        _clear_serial_buffers(port)
        _write_all(port, bytes((BEGIN,)))
        _expect_ack(port, "transfer start")

        _write_all(port, bytes((len(filename),)))
        _expect_ack(port, "filename length")
        _write_all(port, filename)
        _expect_ack(port, "filename")

        _write_all(port, size.to_bytes(4, "little"))
        _expect_ack(port, "file size")

        chunk_size = int.from_bytes(
            _read_exact(port, 2, "receiver chunk size"), "little"
        )
        if chunk_size == 0:
            raise TransferError("device announced an invalid zero chunk size")
        _write_all(port, bytes((ACK,)))

        remaining = size
        chunk_number = 1
        while remaining:
            length = min(remaining, chunk_size)
            chunk = file.read(length)
            if len(chunk) != length:
                raise OSError("source file changed while it was being sent")
            packet = chunk + (zlib.crc32(chunk) & MAX_FILE_SIZE).to_bytes(
                4, "little"
            )

            for attempt in range(chunk_retries + 1):
                _write_all(port, packet)
                response = _read_exact(
                    port, 1, f"acknowledgement for chunk {chunk_number}"
                )[0]
                if response == ACK:
                    break
                if response != NACK:
                    raise TransferError(
                        f"unexpected response 0x{response:02x} for data chunk"
                    )
                if attempt == chunk_retries:
                    raise TransferError(
                        "device rejected the data chunk too many times"
                    )

            remaining -= length
            chunk_number += 1


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("file", type=Path, help="local file to send")
    parser.add_argument(
        "--port", required=True, help="serial port connected to FILE_UART"
    )
    parser.add_argument(
        "--remote-name",
        help="destination filename on the MCU (default: source filename)",
    )
    parser.add_argument("--baudrate", type=int, default=115200)
    parser.add_argument("--timeout", type=float, default=3.0)
    args = parser.parse_args(argv)
    if args.baudrate <= 0 or args.timeout <= 0:
        parser.error("--baudrate and --timeout must be positive")

    try:
        import serial
    except ImportError:
        parser.error(
            "pyserial is required; install it with: python3 -m pip install pyserial"
        )

    try:
        with serial.Serial(
            args.port,
            args.baudrate,
            timeout=args.timeout,
            write_timeout=args.timeout,
        ) as port:
            send_file(port, args.file, args.remote_name)
    except (OSError, TimeoutError, TransferError, ValueError) as error:
        print(f"Transfer failed: {error}", file=sys.stderr)
        return 1

    print(f"Sent {args.file} to {args.remote_name or args.file.name}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
