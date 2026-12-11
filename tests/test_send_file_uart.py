import struct
import sys
import tempfile
import unittest
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from scripts.send_file_uart import ACK, BEGIN, NACK, TransferError, send_file


class FakeSerial:
    def __init__(self, response):
        self.response = bytearray(response)
        self.written = bytearray()
        self.input_reset = 0
        self.output_reset = 0

    def read(self, size):
        result = self.response[:size]
        del self.response[:size]
        return bytes(result)

    def write(self, data):
        data = bytes(data)
        self.written.extend(data)
        return len(data)

    def flush(self):
        pass

    def reset_input_buffer(self):
        self.input_reset += 1

    def reset_output_buffer(self):
        self.output_reset += 1


def ack(count=1):
    return bytes((ACK,)) * count


def encoded_chunk(data):
    return data + struct.pack("<I", zlib.crc32(data))


class SendFileTests(unittest.TestCase):
    def setUp(self):
        self.temp_dir = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp_dir.cleanup)
        self.path = Path(self.temp_dir.name) / "source.bin"

    def test_sends_file_in_negotiated_chunks_and_uses_remote_name(self):
        data = b"abcdefghij"
        self.path.write_bytes(data)
        port = FakeSerial(ack(4) + struct.pack("<H", 4) + ack(3))

        send_file(port, self.path, remote_name="target.bin")

        expected = (
            bytes((BEGIN,))
            + bytes((len(b"target.bin"),))
            + b"target.bin"
            + struct.pack("<I", len(data))
            + bytes((ACK,))
            + encoded_chunk(data[:4])
            + encoded_chunk(data[4:8])
            + encoded_chunk(data[8:])
        )
        self.assertEqual(bytes(port.written), expected)
        self.assertEqual(port.response, bytearray())
        self.assertEqual(port.input_reset, 1)
        self.assertEqual(port.output_reset, 1)

    def test_resends_chunk_after_nack(self):
        data = b"retry"
        self.path.write_bytes(data)
        port = FakeSerial(
            ack(4) + struct.pack("<H", len(data)) + bytes((NACK, ACK))
        )

        send_file(port, self.path)

        packet = encoded_chunk(data)
        self.assertEqual(bytes(port.written).count(packet), 2)

    def test_rejects_device_nack_during_metadata(self):
        self.path.write_bytes(b"data")
        port = FakeSerial(bytes((ACK, NACK)))

        with self.assertRaisesRegex(TransferError, "filename length"):
            send_file(port, self.path)

        self.assertEqual(bytes(port.written), bytes((BEGIN, 10)))

    def test_rejects_invalid_remote_filename_before_writing(self):
        self.path.write_bytes(b"data")
        port = FakeSerial(b"")

        with self.assertRaises(ValueError):
            send_file(port, self.path, remote_name="../outside")

        self.assertEqual(port.written, bytearray())

    def test_ignores_echoed_begin_before_ack(self):
        data = b"data"
        self.path.write_bytes(data)
        port = FakeSerial(bytes((BEGIN, ACK, ACK, ACK, ACK)) + struct.pack("<H", 4) + ack(1))

        send_file(port, self.path)

        self.assertEqual(port.response, bytearray())

    def test_rejects_empty_file_before_writing(self):
        self.path.write_bytes(b"")
        port = FakeSerial(b"")

        with self.assertRaisesRegex(ValueError, "empty files"):
            send_file(port, self.path)

        self.assertEqual(port.written, bytearray())

    def test_rejects_zero_chunk_size(self):
        self.path.write_bytes(b"data")
        port = FakeSerial(ack(4) + b"\x00\x00")

        with self.assertRaisesRegex(TransferError, "zero chunk size"):
            send_file(port, self.path)

        self.assertEqual(bytes(port.written)[-4:], struct.pack("<I", 4))

    def test_timeout_identifies_the_protocol_phase(self):
        self.path.write_bytes(b"data")
        port = FakeSerial(b"")

        with self.assertRaisesRegex(TimeoutError, "transfer start acknowledgement"):
            send_file(port, self.path)

        self.assertEqual(bytes(port.written), bytes((BEGIN,)))


if __name__ == "__main__":
    unittest.main()
