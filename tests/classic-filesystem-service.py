#!/usr/bin/env python3
"""Exercise the Classic filesystem service inside Leopard's PPC process."""

import contextlib
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile


def main():
    launcher, root, script = map(Path, sys.argv[1:])
    python = root / "usr/bin/python2.5"
    if not python.is_file():
        print("SKIP: Leopard Python is not installed")
        return 77

    env = os.environ.copy()
    env.update(COCAINE_NO_VIEWER="1", PYTHONDONTWRITEBYTECODE="1")
    for key in list(env):
        if key.startswith("PYTHON") and key != "PYTHONDONTWRITEBYTECODE":
            del env[key]
    with tempfile.TemporaryDirectory(prefix="cocaine-classic-fs-", dir="/tmp") as directory:
        path = Path(directory) / "data"
        path.write_bytes(b"Leopard filesystem")
        with open(str(path) + "/..namedfork/rsrc", "wb") as resource_file:
            resource_file.write(b"resource")
        command = [str(launcher), "--arch", "ppc", "--sysroot", str(root),
                   str(python), "-c", script.read_text()]
        with subprocess.Popen(command, env=env, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                              stderr=subprocess.PIPE) as process, contextlib.ExitStack() as cleanup:
            cleanup.callback(lambda: process.kill() if process.poll() is None else None)
            def read_exact(size):
                result = b""
                while len(result) < size:
                    chunk = process.stdout.read(size - len(result))
                    if not chunk:
                        stderr = process.stderr.read().decode(errors="replace")
                        raise RuntimeError("filesystem service terminated early: " + stderr)
                    result += chunk
                return result

            def request(operation, payload=b""):
                process.stdin.write(operation + struct.pack(">I", len(payload)) + payload)
                process.stdin.flush()
                error, length = struct.unpack(">hI", read_exact(6))
                if length > 1024 * 1024:
                    raise RuntimeError("oversized filesystem response")
                return error, read_exact(length)

            error, data = request(b"P", os.fsencode(path))
            assert error == 0 and len(data) == 81 and data[80] == 0, (error, data)
            file_reference = data[:80]
            error, data = request(b"O", file_reference + b"\0\3")
            assert error == 0 and len(data) == 2, (error, data)
            reference = struct.unpack(">h", data)[0]
            fork = struct.pack(">h", reference)
            error, data = request(b"G", fork)
            assert error == 0 and struct.unpack(">q", data)[0] == 18, (error, data)
            error, data = request(b"R", struct.pack(">hqI", reference, 0, 7))
            assert error == 0 and data == struct.pack(">I", 7) + b"Leopard", (error, data)
            error, data = request(b"R", struct.pack(">hqI", reference, 16, 8))
            assert error == -39 and data == struct.pack(">I", 2) + b"em", (error, data)
            error, data = request(b"W", struct.pack(">hqI", reference, 8, 10) + b"FileSystem")
            assert error == 0 and data == struct.pack(">I", 10), (error, data)
            error, data = request(b"T", fork + struct.pack(">q", 12))
            assert error == 0 and not data, (error, data)
            error, data = request(b"G", fork)
            assert error == 0 and struct.unpack(">q", data)[0] == 12, (error, data)
            error, data = request(b"C", fork)
            assert error == 0 and not data, (error, data)
            assert path.read_bytes() == b"Leopard File"
            assert request(b"C", fork)[0] != 0
            error, data = request(b"O", file_reference + b"\1\1")
            assert error == 0 and len(data) == 2, (error, data)
            resource = struct.unpack(">h", data)[0]
            error, data = request(b"R", struct.pack(">hqI", resource, 0, 8))
            assert error == 0 and data == struct.pack(">I", 8) + b"resource", (error, data)
            assert request(b"W", struct.pack(">hqI", resource, 0, 1) + b"x")[0] != 0
            assert request(b"C", struct.pack(">h", resource)) == (0, b"")
            error, data = request(b"P", os.fsencode(path) + b"-missing")
            assert error != 0 and not data, (error, data)
            assert request(b"P", b"relative")[0] == -50
            assert request(b"R", b"\0")[0] == -50
            assert request(b"?", b"")[0] == -4
            process.stdin.close()
            status = process.wait(timeout=30)
            stderr = process.stderr.read().decode(errors="replace")
            if status:
                raise RuntimeError("filesystem service exited %d: %s" % (status, stderr))
    print("PASS Leopard Classic filesystem service")
    return 0


if __name__ == "__main__":
    sys.exit(main())
