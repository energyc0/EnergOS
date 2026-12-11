import struct
import sys
import tempfile
import unittest
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from scripts.receive_file_uart import receive_file
from scripts.send_file_uart import ACK, BEGIN, NACK


class FakeSerial:
    def __init__(self, response):
        self.response = bytearray(response)
        self.written = bytearray()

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
        pass

    def reset_output_buffer(self):
        pass


def packet(data):
    return data + struct.pack("<I", zlib.crc32(data))


class ReceiveFileTests(unittest.TestCase):
    def setUp(self):
        self.temp_dir = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp_dir.cleanup)

    def test_receives_passive_mcu_initiated_file(self):
        data = b"abcdefghij"
        port = FakeSerial(
            bytes((BEGIN, len(b"target.bin"))) 
            + b"target.bin"
            + struct.pack("<I", len(data))
            + bytes((ACK,))
            + packet(data[:4])
            + packet(data[4:8])
            + packet(data[8:])
        )
        output = Path(self.temp_dir.name) / "received.bin"

        received = receive_file(port, output=output, chunk_size=4)

        self.assertEqual(received, output)
        self.assertEqual(output.read_bytes(), data)
        self.assertIn(b"\x04\x00", bytes(port.written))
        self.assertIn(bytes((ACK,)), bytes(port.written))

    def test_requests_named_file_from_mcu(self):
        data = b"requested"
        port = FakeSerial(
            bytes((ACK, ACK, ACK))
            + struct.pack("<I", len(data))
            + bytes((ACK,))
            + packet(data)
        )
        output = Path(self.temp_dir.name) / "requested.bin"

        received = receive_file(
            port, output=output, remote_name="requested.bin",
            chunk_size=64, request=True
        )

        self.assertEqual(received, output)
        self.assertEqual(output.read_bytes(), data)
        written = bytes(port.written)
        self.assertIn(bytes((0xA0, len(b"requested.bin"))), written)
        self.assertIn(b"requested.bin", written)
        self.assertIn((64).to_bytes(2, "little"), written)

    def test_retries_chunk_when_crc_is_invalid(self):
        data = b"ok"
        bad = b"xx" + struct.pack("<I", zlib.crc32(b"yy"))
        port = FakeSerial(
            bytes((BEGIN, 3)) + b"bad"
            + struct.pack("<I", len(data))
            + bytes((ACK,))
            + bad
            + packet(data)
        )
        output = Path(self.temp_dir.name) / "bad.bin"

        receive_file(port, output=output, chunk_size=2)

        self.assertEqual(output.read_bytes(), b"ok")
        self.assertIn(bytes((NACK,)), bytes(port.written))


if __name__ == "__main__":
    unittest.main()
