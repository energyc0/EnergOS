"""Constants and reusable serial helpers for EnergOS file exchange."""

import zlib

BEGIN = 0xAB
RECEIVE_BEGIN = 0xA0
ACK = 0xAC
NACK = 0xAD
MAX_FILENAME_LENGTH = 0xFF
MAX_FILE_SIZE = 0xFFFFFFFF
DEFAULT_CHUNK_SIZE = 1024


class TransferError(Exception):
    """Raised when the device rejects or fails a transfer."""


def read_exact(port, size, description="data"):
    result = bytearray()
    while len(result) < size:
        part = port.read(size - len(result))
        if not part:
            raise TimeoutError(f"timed out waiting for {description}")
        result.extend(part)
    return bytes(result)


def write_all(port, data):
    written = 0
    while written < len(data):
        count = port.write(data[written:])
        if not count:
            raise TimeoutError("serial port stopped accepting data")
        written += count
    port.flush()


def clear_serial_buffers(port):
    reset_input = getattr(port, "reset_input_buffer", None)
    reset_output = getattr(port, "reset_output_buffer", None)
    if reset_input is not None:
        reset_input()
    if reset_output is not None:
        reset_output()


def expect_ack(port, phase):
    while True:
        response = read_exact(port, 1, f"{phase} acknowledgement")[0]
        if response == ACK:
            return
        if response == NACK:
            raise TransferError(f"device rejected {phase}")
        if response == BEGIN:
            continue
        raise TransferError(
            f"unexpected response 0x{response:02x} during {phase}"
        )


def encode_filename(name):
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


def crc32(data):
    return zlib.crc32(data) & MAX_FILE_SIZE
