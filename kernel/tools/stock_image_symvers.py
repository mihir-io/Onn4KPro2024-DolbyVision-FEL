#!/usr/bin/env python3
"""Read export versions from an arm64 Image and verify them against stock modules."""

import argparse
from pathlib import Path
import re
import struct
import subprocess


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("image", type=Path)
    parser.add_argument("symbols", type=Path, help="llvm-nm output for the reconstructed stock ELF")
    parser.add_argument("modules", type=Path, nargs="+")
    args = parser.parse_args()

    image = args.image.read_bytes()
    symbols = {}
    for line in args.symbols.read_text().splitlines():
        address, _, name = line.split(maxsplit=2)
        if name == "_text" or name.startswith(("__start___k", "__stop___k")):
            symbols[name] = int(address, 16)
    base = symbols["_text"]

    def file_offset(name):
        return symbols[name] - base

    def string_at(offset):
        if not 0 <= offset < len(image):
            raise ValueError("Export string is outside the stock image")
        end = image.index(b"\0", offset)
        return image[offset:end].decode("ascii")

    exports = {}
    for suffix in ("", "_gpl"):
        first = file_offset("__start___ksymtab" + suffix)
        last = file_offset("__stop___ksymtab" + suffix)
        crcs = file_offset("__start___kcrctab" + suffix)
        crcs_end = file_offset("__stop___kcrctab" + suffix)
        if last - first != 3 * (crcs_end - crcs) or (last - first) % 12:
            raise ValueError("The stock export and CRC tables have different lengths")
        for index, entry in enumerate(range(first, last, 12)):
            _, name_relative, namespace_relative = struct.unpack_from("<iii", image, entry)
            name = string_at(entry + 4 + name_relative)
            namespace = string_at(entry + 8 + namespace_relative) if namespace_relative else ""
            crc, = struct.unpack_from("<I", image, crcs + 4 * index)
            if name in exports:
                raise ValueError(f"Duplicate export {name}")
            exports[name] = (crc, "EXPORT_SYMBOL" + suffix.upper(), namespace)

    verified = set()
    for module in args.modules:
        sections = subprocess.check_output(["llvm-readelf", "-SW", module], text=True)
        versions = re.search(r"\s__versions\s+PROGBITS\s+\S+\s+(\S+)\s+(\S+)", sections)
        if not versions:
            raise ValueError(f"Missing symbol versions in {module}")
        offset, size = (int(value, 16) for value in versions.groups())
        data = module.read_bytes()[offset:offset + size]
        for crc, raw_name in struct.iter_unpack("<Q56s", data):
            name = raw_name.split(b"\0", 1)[0].decode("ascii")
            if name in exports:
                if exports[name][0] != crc:
                    raise ValueError(f"Stock CRC mismatch for {name} in {module}")
                verified.add(name)
    if "module_layout" not in verified or len(verified) < 32:
        raise ValueError("Too few stock CRCs agree to verify this image")

    for name, (crc, export, namespace) in sorted(exports.items()):
        print(f"0x{crc:08x}\t{name}\tvmlinux\t{export}\t{namespace}")


if __name__ == "__main__":
    main()
