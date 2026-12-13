#!/usr/bin/env python3
"""Exercise the actual persistent Leopard helper over its descriptor transport."""
import array
import os
import socket
import struct
import subprocess
import sys
import time
from pathlib import Path

launcher, root = map(os.path.abspath, sys.argv[1:3])
repo = Path(__file__).resolve().parent.parent
fs = (repo / "src/kernel/classic_filesystem_guest.py").read_text()
qt = (repo / "src/kernel/classix_quicktime_guest.py").read_text()
# Fail one controller disposal without disposing it, then use real QuickTime
# for the retry. This exercises the helper's failure ownership path.
dispose_line = "            error = self.qt.DisposeMovieController(controller)"
assert qt.count(dispose_line) == 1
qt = qt.replace(dispose_line, """\
            if not hasattr(self, "_test_dispose_failed"):
                self._test_dispose_failed = True
                error = -50
            else:
                error = self.qt.DisposeMovieController(controller)""")
request_line = "    def request(self, payload, descriptor):\n"
assert qt.count(request_line) == 1
qt = qt.replace(request_line, request_line + """\
        if payload == "!" and descriptor < 0:
            for fd in self.retired_files.values():
                os.fstat(fd)
            return 0, struct.pack(">II", len(self.retired_files), len(self.movie_files))
""")
script = fs.replace("# CLASSIX_QUICKTIME_SERVICE", qt)
assert script != fs
movie_path = Path(root) / "System/Library/Compositions/Fish.mov"
if not movie_path.is_file():
    print("skip: Fish.mov not installed")
    sys.exit(77)

parent, child = socket.socketpair()
parent.settimeout(45)
env = dict(os.environ, COCAINE_NO_VIEWER="1")
process = subprocess.Popen(
    [launcher, "--arch", "ppc", "--sysroot", root,
     "--env", "COCAINE_FILESYSTEM_SOCKET=1", "--env", "PYTHONDONTWRITEBYTECODE=1",
     "--", root + "/usr/bin/python2.5", "-c", script],
    stdin=child, stdout=child, env=env)
child.close()


def exact(size):
    parts = []
    while size:
        part = parent.recv(size)
        if not part:
            raise RuntimeError("helper disconnected")
        parts.append(part)
        size -= len(part)
    return b"".join(parts)


def request(command, data=b"", descriptor=None):
    payload = command + data
    header = b"x" + struct.pack(">I", len(payload))
    if descriptor is None:
        parent.sendall(header)
    else:
        sent = parent.sendmsg([header[:1]], [(socket.SOL_SOCKET, socket.SCM_RIGHTS,
                                               array.array("i", [descriptor]))])
        assert sent == 1
        parent.sendall(header[1:])
    parent.sendall(payload)
    error, size = struct.unpack(">hI", exact(6))
    assert size <= 1024 * 1024
    return error, exact(size)


def ok(command, data=b"", descriptor=None):
    error, result = request(command, data, descriptor)
    assert error == 0, (command, error)
    return result


def word(number):
    return struct.pack(">I", number)


try:
    ok(b"I")
    assert request(b"O", b"\x01")[0] == -50
    fd = os.open(movie_path, os.O_RDONLY)
    try:
        file_id, = struct.unpack(">I", ok(b"O", b"\x01", fd))
    finally:
        os.close(fd)
    assert request(b"E")[0] == -47
    created = ok(b"N", struct.pack(">Ihh", file_id, 0, 1))
    movie, resource_id, changed = struct.unpack(">IhB", created[:7])
    assert movie and len(created) == 8 + created[7]
    second, = struct.unpack(">I", ok(b"N", struct.pack(">Ihh", file_id, 0, 1))[:4])
    ok(b"F", word(file_id))
    assert request(b"F", word(file_id))[0] == -51
    assert struct.unpack(">II", ok(b"!")) == (1, 2)
    ok(b"X", word(second))
    assert struct.unpack(">II", ok(b"!")) == (1, 1)
    box = ok(b"B", word(movie))
    assert struct.unpack(">hhhh", box) == (0, 0, 480, 640)
    controller_rect = struct.pack(">hhhh", 30, 20, 510, 660)
    controller, = struct.unpack(">I", ok(b"C", word(movie) + controller_rect + word(0)))
    assert controller
    top, left, bottom, right = struct.unpack(">hhhh", ok(b"B", word(movie)))
    assert 30 <= top < bottom <= 510 and 20 <= left < right <= 660
    assert request(b"X", word(movie))[0] == -47
    assert request(b"P", word(movie) + struct.pack(">II", 0, 1))[0] == -50
    ok(b"p", word(movie) + struct.pack(">ii", 0, 0x10000))
    ok(b"s", word(movie) + word(3000))
    ok(b"U", word(movie))
    ok(b"M", word(movie) + word(0))

    def frame():
        chunks = []
        info = ok(b"V", word(movie))
        width, height, rowbytes = struct.unpack(">III", info)
        assert (width, height) == (640, 480) and rowbytes >= width * 4
        total, offset = rowbytes * height, 0
        while offset < total:
            size = min(65536, total - offset)
            data = ok(b"P", word(movie) + struct.pack(">II", offset, size))
            assert struct.unpack(">III", data[:12]) == (width, height, rowbytes)
            assert len(data) == 12 + size
            chunks.append(data[12:])
            offset += size
        return b"".join(chunks)

    first = frame()
    assert len(set(first[i:i + 4] for i in range(0, len(first), 4))) > 100
    start, = struct.unpack(">i", ok(b"t", word(movie)))
    ok(b"S", word(movie))
    advanced = False
    for _ in range(30):
        time.sleep(0.1)
        ok(b"M", word(movie) + word(0))
        now, = struct.unpack(">i", ok(b"t", word(movie)))
        if now > start and frame() != first:
            advanced = True
            break
    assert advanced, "time or pixels did not advance"
    ok(b"T", word(movie))
    assert struct.unpack(">i", ok(b"H", word(controller))) == (-50,)
    assert request(b"X", word(movie))[0] == -47
    assert request(b"E")[0] == -47
    assert struct.unpack(">i", ok(b"H", word(controller))) == (0,)
    ok(b"X", word(movie))
    assert struct.unpack(">II", ok(b"!")) == (0, 0)
    assert request(b"B", word(movie))[0] == -50
    ok(b"E")
    print("Classix QuickTime helper ok")
finally:
    parent.close()
    try:
        process.wait(timeout=15)
    except subprocess.TimeoutExpired:
        process.kill()
        process.wait()
