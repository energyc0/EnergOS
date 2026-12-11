#!/usr/bin/env python3
"""Receive a file from EnergOS over the FILE UART transfer protocol."""

import argparse
from pathlib import Path
import sys

try:
    from .file_exchange.protocol import TransferError
    from .file_exchange.receiver import receive_file
except ImportError:
    sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
    from scripts.file_exchange.protocol import TransferError
    from scripts.file_exchange.receiver import receive_file


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", required=True, help="serial port")
    parser.add_argument("--output", type=Path,
                        help="destination file or directory")
    parser.add_argument("--request", metavar="REMOTE_NAME",
                        help="ask the MCU to send this existing MCU filename")
    parser.add_argument("--baudrate", type=int, default=115200)
    parser.add_argument("--timeout", type=float, default=3.0)
    args = parser.parse_args(argv)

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
            path = receive_file(
                port, args.output, args.request, request=args.request is not None
            )
    except (OSError, TimeoutError, TransferError, UnicodeDecodeError,
            ValueError) as error:
        print(f"Receive failed: {error}", file=sys.stderr)
        return 1

    print(f"Received {path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
