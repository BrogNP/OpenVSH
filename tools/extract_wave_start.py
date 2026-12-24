#!/usr/bin/env python3
"""Copies out where the wave's lines start.

The firmware keeps their positions and velocities inside custom_render_plugin.sprx
(4.93), which has to be decrypted first:

    scetool -d custom_render_plugin.sprx custom_render_plugin.sprx.elf
    python tools/extract_wave_start.py custom_render_plugin.sprx.elf custom_render_plugin.wave

Put the result next to the built custom_render_plugin library, or point CMake's
OPENVSH_WAVE_START at it. It is firmware data: do not share it.
"""
import argparse
import struct
from pathlib import Path

POSITIONS = 0x97C18
VELOCITIES = 0x98D04
SIZE = 19 * 19 * 3 * 4


def read(elf: bytes, address: int, size: int) -> bytes:
    table, = struct.unpack_from(">Q", elf, 32)
    count, = struct.unpack_from(">H", elf, 56)
    for i in range(count):
        kind, _, offset, start, _, length = struct.unpack_from(">IIQQQQ", elf, table + i * 56)
        if kind == 1 and start <= address and address + size <= start + length:
            at = offset + address - start
            return elf[at:at + size]
    raise SystemExit(f"nothing is loaded at {address:#x}: is this the 4.93 plugin?")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("elf", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    elf = args.elf.read_bytes()
    if elf[:4] != b"\x7fELF":
        raise SystemExit("not an ELF file: decrypt the .sprx first")
    args.output.write_bytes(read(elf, POSITIONS, SIZE) + read(elf, VELOCITIES, SIZE))


if __name__ == "__main__":
    main()
