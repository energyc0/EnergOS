"""MCU-to-host file transfer implementation."""

from pathlib import Path

from .protocol import (
    ACK,
    BEGIN,
    RECEIVE_BEGIN,
    NACK,
    MAX_FILENAME_LENGTH,
    MAX_FILE_SIZE,
    DEFAULT_CHUNK_SIZE,
    TransferError,
    clear_serial_buffers,
    crc32,
    encode_filename,
    expect_ack,
    read_exact,
    write_all,
)


def safe_output_path(output, filename):
    if output is not None:
        path = Path(output)
        if path.exists() and path.is_dir():
            path = path / filename
        return path
    return Path.cwd() / filename


def receive_file(port, output=None, remote_name=None,
                 chunk_size=DEFAULT_CHUNK_SIZE, request=False):
    """Receive a file on an already-open serial port."""
    if not 1 <= chunk_size <= 0xFFFF:
        raise ValueError("chunk size must be between 1 and 65535")

    clear_serial_buffers(port)
    if request:
        if remote_name is None:
            raise ValueError("remote_name is required when requesting a file")
        filename_bytes = encode_filename(remote_name)
        filename = filename_bytes.decode("utf-8", "strict")
        write_all(port, bytes((RECEIVE_BEGIN,)))
        expect_ack(port, "receive start")
        write_all(port, bytes((len(filename_bytes),)))
        expect_ack(port, "filename length")
        write_all(port, filename_bytes)
        expect_ack(port, "requested filename")
        size = int.from_bytes(read_exact(port, 4, "file size"), "little")
        if size == 0:
            raise TransferError("device sent an empty file")
        if size > MAX_FILE_SIZE:
            raise TransferError("device sent an invalid file size")
        write_all(port, bytes((ACK,)))
    else:
        begin = read_exact(port, 1, "transfer start")
        if begin[0] != BEGIN:
            raise TransferError(
                f"unexpected transfer start byte 0x{begin[0]:02x}"
            )
        write_all(port, bytes((ACK,)))
        filename_length = read_exact(
            port, 1, "filename length"
        )[0]
        if filename_length == 0:
            raise TransferError("device sent an empty filename")
        if filename_length > MAX_FILENAME_LENGTH:
            raise TransferError("device sent an invalid filename length")
        write_all(port, bytes((ACK,)))
        filename = read_exact(
            port, filename_length, "filename"
        ).decode("utf-8", "strict")
        write_all(port, bytes((ACK,)))
        size = int.from_bytes(read_exact(port, 4, "file size"), "little")
        if size == 0:
            raise TransferError("device sent an empty file")
        if size > MAX_FILE_SIZE:
            raise TransferError("device sent an invalid file size")
        write_all(port, bytes((ACK,)))

    write_all(port, chunk_size.to_bytes(2, "little"))
    expect_ack(port, "chunk size")

    path = safe_output_path(output, filename)
    path.parent.mkdir(parents=True, exist_ok=True)
    remaining = size
    with path.open("wb") as file:
        while remaining:
            length = min(remaining, chunk_size)
            chunk = read_exact(port, length, "file data")
            expected_crc = int.from_bytes(
                read_exact(port, 4, "chunk CRC"), "little"
            )
            if crc32(chunk) != expected_crc:
                write_all(port, bytes((NACK,)))
                continue
            file.write(chunk)
            remaining -= length
            write_all(port, bytes((ACK,)))
        file.flush()

    return path
