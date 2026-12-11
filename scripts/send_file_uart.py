#!/usr/bin/env python3
"""Send a file to EnergOS over the FILE UART transfer protocol."""

import argparse
from pathlib import Path
import sys

try:
    from .file_exchange.protocol import (
        ACK,
        BEGIN,
        NACK,
        TransferError,
    )
    from .file_exchange.sender import send_file
except ImportError:
    sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
    from scripts.file_exchange.protocol import (
        ACK,
        BEGIN,
        NACK,
        TransferError,
    )
    from scripts.file_exchange.sender import send_file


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
