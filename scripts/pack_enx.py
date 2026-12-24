"""Pack an SDK fixed-slot binary into an EnergOS ENX v1 image."""

import argparse
import struct
import subprocess
import zlib
from pathlib import Path

if __package__:
    from .gen_export_symbols import read_symbols
else:
    from gen_export_symbols import read_symbols

HEADER = struct.Struct("<IHH8I")
MAGIC = 0xB0BED123
VERSION = 1
KERNEL = 2


def pack(payload, symbols, privileged):
    def addr(name):
        return symbols[name][0]

    text = addr("__text_start__")
    data = addr("__data_start__")
    text_size = addr("__text_end__") - text
    data_size = addr("__data_end__") - data
    bss_size = addr("__bss_end__") - addr("__data_end__")
    stack_size = addr("__stack_top__") - addr("__stack_bottom__")
    if (addr("_start") != (text | 1) or text_size + data_size != len(payload)
            or (data_size and addr("__data_load_start__") != text + text_size)
            or (text_size | data_size) & 3):
        raise ValueError("unexpected ENX entry point or section layout")
    header = HEADER.pack(MAGIC, VERSION, KERNEL if privileged else 0,
                         text, text_size, data, data_size, bss_size, stack_size,
                         HEADER.size + len(payload), 0)
    crc = zlib.crc32(payload, zlib.crc32(header[:-4]))
    return header[:-4] + struct.pack("<I", crc) + payload


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--readelf", required=True)
    parser.add_argument("--elf", required=True)
    parser.add_argument("--binary", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--privilege", choices=("USER", "PRIV"), required=True)
    args = parser.parse_args()

    def readelf(*flags):
        return subprocess.check_output(
            [args.readelf, *flags], text=True)

    image = pack(args.binary.read_bytes(), read_symbols(readelf, args.elf),
                 args.privilege == "PRIV")
    args.output.write_bytes(image)


if __name__ == "__main__":
    main()
