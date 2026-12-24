import struct
import unittest
import zlib

from scripts.pack_enx import pack


class PackTests(unittest.TestCase):
    def setUp(self):
        self.payload = bytes(range(20))
        self.symbols = {
            "_start": (0x08004001, "FUNC"),
            "__text_start__": (0x08004000, "NOTYPE"),
            "__text_end__": (0x08004010, "NOTYPE"),
            "__data_load_start__": (0x08004010, "NOTYPE"),
            "__data_start__": (0x2001A000, "NOTYPE"),
            "__data_end__": (0x2001A004, "NOTYPE"),
            "__bss_end__": (0x2001A010, "NOTYPE"),
            "__stack_bottom__": (0x2001A200, "NOTYPE"),
            "__stack_top__": (0x2001C000, "NOTYPE"),
        }

    def test_header_and_crc(self):
        for privileged, flags in [(False, 0), (True, 2)]:
            image = pack(self.payload, self.symbols, privileged)
            fields = struct.unpack_from("<IHH8I", image)
            self.assertEqual(fields[:-1], (0xB0BED123, 1, flags, 0x08004000,
                                           16, 0x2001A000, 4, 12, 7680, 60))
            self.assertEqual(image[40:], self.payload)
            self.assertEqual(fields[-1], zlib.crc32(image[:36] + self.payload))

    def test_reject_inconsistent_layout(self):
        with self.assertRaises(ValueError):
            pack(self.payload[:-1], self.symbols, False)
        for key in ["_start", "__data_load_start__"]:
            with self.assertRaises(ValueError):
                pack(self.payload, dict(self.symbols, **{key: (0, "ABS")}), False)
