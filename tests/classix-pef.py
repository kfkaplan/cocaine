#!/usr/bin/env python3
"""Exercise Classix CFM library and symbol resolution with a synthetic PEF."""

import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile


def pef(library, symbols, *, weak_library=False, weak_symbols=False):
    strings = bytearray(library.encode("ascii") + b"\0")
    imports = bytearray()
    for symbol in symbols:
        imports += struct.pack(">I", len(strings) | (0x80000000 if weak_symbols else 0))
        strings += symbol.encode("ascii") + b"\0"

    reloc_offset = 56 + 24 + len(imports) + 12
    strings_offset = reloc_offset + 2
    hash_offset = strings_offset + len(strings)
    loader = struct.pack(">6i8I", -1, 0, -1, 0, -1, 0,
                         1, len(symbols), 1, reloc_offset, strings_offset,
                         hash_offset, 0, 0)
    loader += struct.pack(">5IBBH", 0, 0, 0, len(symbols), 0,
                          0x40 if weak_library else 0, 0, 0)
    loader += imports + struct.pack(">HHII", 1, 0, 1, 0)
    loader += struct.pack(">H", 0x4a00 | (len(symbols) - 1))
    loader += strings + bytes(4)

    code = bytes(4)
    data = bytes(4 * len(symbols))
    code_offset = 40 + 3 * 28
    data_offset = code_offset + len(code)
    loader_offset = data_offset + len(data)

    def section(size, offset, kind):
        return struct.pack(">iIIIIIBBBB", -1, 0, size, size, size, offset,
                           kind, 1, 2, 0)

    header = struct.pack(">4s4s4sIIIIIHHI", b"Joy!", b"peff", b"pwpc",
                         1, 0, 0, 0, 0, 3, 2, 0)
    return (header + section(len(code), code_offset, 0) +
            section(len(data), data_offset, 1) +
            section(len(loader), loader_offset, 4) + code + data + loader)


def main():
    executable = sys.argv[1]
    with tempfile.TemporaryDirectory(prefix="cocaine-classix-pef-") as directory:
        program = Path(directory) / "guest"
        environment = os.environ.copy()
        environment["COCAINE_CLASSIX_TRACE_SOUND"] = "0"
        for library, symbols, expected in (
            ("MathLib", ("cos", "sin", "num2dec", "pi"),
             "Classix CFM link probe: resolved"),
            ("InterfaceLib", ("SetSoundVol", "GetSoundVol"), "Classix CFM link probe: resolved"),
            ("DisplayLib", ("DMNewDisplayModeList", "DMGetIndexedDisplayModeFromList",
                            "DMGetDisplayMode", "DMDisposeList"),
             "Classix CFM link probe: resolved"),
            ("DisplayLib", ("not_a_display_symbol",), "Cannot find symbol"),
            ("MathLib", ("_FE_DFL_ENV",), "Cannot find symbol"),
            ("MathLib", ("not_a_math_symbol",), "Cannot find symbol"),
            ("NoSuchLibrary", ("cos",), "Cannot load NoSuchLibrary"),
        ):
            program.write_bytes(pef(library, symbols))
            result = subprocess.run(
                [executable, "--info", "--sysroot", directory, str(program)],
                env=environment, capture_output=True, text=True, timeout=30,
            )
            assert result.returncode == 0 and expected in result.stdout, (
                result.returncode, result.stdout, result.stderr)
            if library == "MathLib" and len(symbols) > 1:
                assert "MathLib (Classix)" in result.stdout, result.stdout
        for library, weak_library, weak_symbols, expected in (
            ("NoSuchLibrary", True, False, "Classix CFM link probe: resolved"),
            ("NoSuchLibrary", False, True, "Cannot load NoSuchLibrary"),
            ("MathLib", False, True, "Classix CFM link probe: resolved"),
            ("MathLib", True, False, "Cannot find symbol"),
        ):
            program.write_bytes(pef(library, ("not_a_symbol",),
                                    weak_library=weak_library, weak_symbols=weak_symbols))
            result = subprocess.run(
                [executable, "--info", "--sysroot", directory, str(program)],
                env=environment, capture_output=True, text=True, timeout=30,
            )
            assert result.returncode == 0 and expected in result.stdout, (
                result.returncode, result.stdout, result.stderr)
    print("Classix PEF resolver tests passed")


if __name__ == "__main__":
    main()
