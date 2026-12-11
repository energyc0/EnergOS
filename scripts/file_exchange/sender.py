"""Host-to-MCU file transfer implementation."""

import os
from pathlib import Path

from .protocol import (
    ACK,
    BEGIN,
    NACK,
    MAX_FILE_SIZE,
    TransferError,
    clear_serial_buffers,
    crc32,
    encode_filename,
    expect_ack,
    read_exact,
    write_all,
)


def send_file(port, source, remote_name=None, chunk_retries=3):
    """Send a source file to an already-open serial port."""
    source = Path(source)
    if chunk_retries < 0:
        raise ValueError("chunk_retries must be non-negative")

    filename = encode_filename(
        remote_name if remote_name is not None else source.name
    )
    with source.open("rb") as file:
        size = os.fstat(file.fileno()).st_size
        if size == 0:
            raise ValueError("empty files are not supported by the receiver")
        if size > MAX_FILE_SIZE:
            raise ValueError("file is too large for the 32-bit transfer size")

        clear_serial_buffers(port)
        write_all(port, bytes((BEGIN,)))
        expect_ack(port, "transfer start")

        write_all(port, bytes((len(filename),)))
        expect_ack(port, "filename length")
        write_all(port, filename)
        expect_ack(port, "filename")

        write_all(port, size.to_bytes(4, "little"))
        expect_ack(port, "file size")

        chunk_size = int.from_bytes(
            read_exact(port, 2, "receiver chunk size"), "little"
        )
        if chunk_size == 0:
            raise TransferError("device announced an invalid zero chunk size")
        write_all(port, bytes((ACK,)))

        remaining = size
        chunk_number = 1
        while remaining:
            length = min(remaining, chunk_size)
            chunk = file.read(length)
            if len(chunk) != length:
                raise OSError("source file changed while it was being sent")
            packet = chunk + crc32(chunk).to_bytes(4, "little")

            for attempt in range(chunk_retries + 1):
                write_all(port, packet)
                response = read_exact(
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
