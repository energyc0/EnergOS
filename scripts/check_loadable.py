#!/usr/bin/env python3
"""Verify that a loadable application imports API symbols instead of defining
local copies of them."""

import argparse
import re
import subprocess
import sys
from pathlib import Path

SYMBOL_RE = re.compile(
    r"^\s*\d+:\s+([0-9a-fA-F]+)\s+(\d+)\s+(\S+)\s+(\S+)\s+(\S+)\s+(\S+)\s+(.+)$"
)


def read_names(paths):
    names = set()
    for path in paths:
        for raw in Path(path).read_text().splitlines():
            line = raw.split("#", 1)[0].strip()
            if line:
                names.add(line)
    return names


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--readelf", required=True)
    parser.add_argument("--elf", required=True)
    parser.add_argument("--symbols", action="append", required=True)
    args = parser.parse_args(argv)

    api_names = read_names(args.symbols)
    output = subprocess.check_output([args.readelf, "-sW", args.elf], text=True)
    local_copies = []
    for line in output.splitlines():
        match = SYMBOL_RE.match(line)
        if not match:
            continue
        _value, _size, _kind, _bind, _vis, index, name = match.groups()
        name = name.strip()
        if name not in api_names:
            continue
        if index == "UND" or index == "ABS":
            continue
        local_copies.append((name, index))

    if local_copies:
        details = ", ".join(f"{name} (section {index})"
                            for name, index in local_copies)
        print(
            f"Application {args.elf} defines local copies of API symbols: "
            f"{details}",
            file=sys.stderr,
        )
        return 1

    return 0


if __name__ == "__main__":
    sys.exit(main())
